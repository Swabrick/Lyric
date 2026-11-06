#include "Lyric/core/HttpInputStream.hpp"

extern "C" {
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>

namespace lyric::core {

namespace {

void initNetworkOnce() {
    static std::once_flag once;
    std::call_once(once, [] { avformat_network_init(); });
}

std::string errorText(int code) {
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buffer, sizeof(buffer));
    return buffer;
}

} // namespace

HttpInputStream::HttpInputStream(Options options) : options_(std::move(options)) {}

bool HttpInputStream::httpsAvailable() {
    initNetworkOnce();
    void* opaque = nullptr;
    while (const char* name = avio_enum_protocols(&opaque, 0)) {
        if (std::strcmp(name, "https") == 0 || std::strcmp(name, "tls") == 0) {
            return true;
        }
    }
    return false;
}

std::vector<std::uint8_t> HttpInputStream::fetchAll(const std::string& url, std::int64_t maxBytes, int timeoutSeconds, std::string* error,
                                                    const std::string& extraHeaders) {
    initNetworkOnce();
    AVDictionary* dict = nullptr;
    av_dict_set(&dict, "user_agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0 Safari/537.36", 0);
    if (!extraHeaders.empty()) {
        av_dict_set(&dict, "headers", extraHeaders.c_str(), 0);
    }
    av_dict_set_int(&dict, "rw_timeout", static_cast<std::int64_t>(timeoutSeconds) * 1000000, 0);
    av_dict_set(&dict, "reconnect", "1", 0);
    AVIOContext* io = nullptr;
    const int code = avio_open2(&io, url.c_str(), AVIO_FLAG_READ, nullptr, &dict);
    av_dict_free(&dict);
    if (code < 0) {
        if (error) *error = errorText(code);
        return {};
    }
    std::vector<std::uint8_t> data;
    std::uint8_t buffer[16 * 1024];
    for (;;) {
        const int got = avio_read(io, buffer, sizeof(buffer));
        if (got <= 0) {
            break;
        }
        data.insert(data.end(), buffer, buffer + got);
        if (static_cast<std::int64_t>(data.size()) > maxBytes) {
            avio_closep(&io);
            if (error) *error = "the file is bigger than expected";
            return {};
        }
    }
    avio_closep(&io);
    if (data.empty() && error) *error = "nothing was received";
    return data;
}

// One range request. A helper thread fills `data` while the reader (the decode thread) consumes it,
// so the reader gets bytes as they arrive and nothing waits for the whole piece.
struct HttpInputStream::Piece {
    std::int64_t from = 0;
    std::int64_t size = 0;  // what was asked for; the real end is limited by the file's length
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<std::uint8_t> data;
    bool headersDone = false;  // the server answered (or failed)
    bool done = false;         // the thread has finished
    bool failed = false;
    std::int64_t totalLength = -1;
    std::string error;
    std::atomic<bool> cancel{false};
    std::atomic<bool> finished{false};
};

namespace {

int interruptCallback(void* opaque) {
    return static_cast<std::atomic<bool>*>(opaque)->load() ? 1 : 0;
}

struct FetchConfig {
    std::string url;
    std::string userAgent;
    std::string headers;  // "Key: value\r\n..."
    int timeoutSeconds = 15;
    std::int64_t knownLength = -1;
};

}  // namespace

static void fetchPiece(const std::shared_ptr<HttpInputStream::Piece>& piece, const FetchConfig& config) {
    auto finish = [&](bool failed, const std::string& error) {
        std::lock_guard<std::mutex> lock(piece->mutex);
        piece->headersDone = true;
        piece->done = true;
        piece->failed = failed;
        if (failed && piece->error.empty()) piece->error = error;
        piece->finished = true;
        piece->changed.notify_all();
    };

    AVDictionary* dict = nullptr;
    if (!config.userAgent.empty()) av_dict_set(&dict, "user_agent", config.userAgent.c_str(), 0);
    if (!config.headers.empty()) av_dict_set(&dict, "headers", config.headers.c_str(), 0);
    av_dict_set_int(&dict, "offset", piece->from, 0);
    std::int64_t end = piece->from + piece->size;
    if (config.knownLength > 0) end = std::min(end, config.knownLength);
    av_dict_set_int(&dict, "end_offset", end, 0);
    av_dict_set_int(&dict, "rw_timeout", static_cast<std::int64_t>(config.timeoutSeconds) * 1000000, 0);
    av_dict_set(&dict, "reconnect", "1", 0);
    av_dict_set(&dict, "reconnect_delay_max", "4", 0);

    AVIOInterruptCB interrupt{interruptCallback, &piece->cancel};
    AVIOContext* io = nullptr;
    const int code = avio_open2(&io, config.url.c_str(), AVIO_FLAG_READ, &interrupt, &dict);
    av_dict_free(&dict);
    if (code < 0) {
        finish(true, errorText(code));
        return;
    }
    const std::int64_t total = avio_size(io);
    std::int64_t expected = piece->size;
    {
        std::lock_guard<std::mutex> lock(piece->mutex);
        piece->totalLength = total;
        piece->headersDone = true;
        if (total > 0) expected = std::min(piece->size, total - piece->from);
        piece->data.reserve(static_cast<std::size_t>(std::max<std::int64_t>(expected, 0)));
        piece->changed.notify_all();
    }
    std::uint8_t buffer[32 * 1024];
    // Read exactly what was asked for and no further: asking FFmpeg for more after the end of a range
    // makes it "reconnect" (it believes the file ended early) and wait several seconds for nothing.
    std::int64_t received = 0;
    while (!piece->cancel.load() && received < expected) {
        const int want = static_cast<int>(std::min<std::int64_t>(static_cast<std::int64_t>(sizeof(buffer)), expected - received));
        const int got = avio_read(io, buffer, want);
        if (got <= 0) break;
        received += got;
        std::lock_guard<std::mutex> lock(piece->mutex);
        piece->data.insert(piece->data.end(), buffer, buffer + got);
        piece->changed.notify_all();
    }
    avio_closep(&io);
    bool shortRead = false;
    {
        std::lock_guard<std::mutex> lock(piece->mutex);
        shortRead = static_cast<std::int64_t>(piece->data.size()) < expected;
    }
    finish(shortRead && !piece->cancel.load(), shortRead ? std::string("the connection ended early") : std::string());
}

std::unique_ptr<HttpInputStream> HttpInputStream::open(const Options& options, std::string* error) {
    initNetworkOnce();
    if (options.url.empty()) {
        if (error) *error = "no address";
        return nullptr;
    }
    std::unique_ptr<HttpInputStream> stream(new HttpInputStream(options));
    stream->options_.chunkBytes = std::max<std::int64_t>(options.chunkBytes, 4096);
    stream->options_.firstChunkBytes = options.firstChunkBytes > 0 ? std::max<std::int64_t>(options.firstChunkBytes, 4096) : 0;
    stream->length_ = options.length;
    const std::int64_t firstSize = stream->options_.firstChunkBytes > 0 ? stream->options_.firstChunkBytes : stream->options_.chunkBytes;
    stream->current_ = stream->startPiece(0, firstSize);

    // Wait for the server's answer: it tells us the file's size and whether the address works at all.
    auto& piece = *stream->current_;
    std::unique_lock<std::mutex> lock(piece.mutex);
    const bool answered = piece.changed.wait_for(lock, std::chrono::seconds(options.timeoutSeconds + 3), [&] { return piece.headersDone; });
    if (!answered) {
        lock.unlock();
        if (error) *error = "the server did not answer in time";
        return nullptr;
    }
    if (piece.failed && piece.data.empty()) {
        if (error) *error = piece.error;
        return nullptr;
    }
    if (stream->length_ <= 0) stream->length_ = piece.totalLength;
    lock.unlock();
    if (stream->length_ <= 0) {
        if (error) *error = "the server did not say how big the file is";
        return nullptr;
    }
    return stream;
}

HttpInputStream::~HttpInputStream() {
    for (auto& entry : threads_) entry.first->cancel = true;
    for (auto& entry : threads_) {
        if (entry.second.joinable()) entry.second.join();
    }
}

std::shared_ptr<HttpInputStream::Piece> HttpInputStream::startPiece(std::int64_t from, std::int64_t size) {
    reapThreads();
    auto piece = std::make_shared<Piece>();
    piece->from = from;
    piece->size = size;
    FetchConfig config;
    config.url = options_.url;
    config.userAgent = options_.userAgent;
    for (const auto& [key, value] : options_.headers) config.headers += key + ": " + value + "\r\n";
    config.timeoutSeconds = options_.timeoutSeconds;
    config.knownLength = length_;
    threads_.emplace_back(piece, std::thread([piece, config] { fetchPiece(piece, config); }));
    return piece;
}

void HttpInputStream::reapThreads() {
    // Pieces nobody uses any more are told to stop, and finished threads are joined.
    for (auto it = threads_.begin(); it != threads_.end();) {
        const bool inUse = it->first == current_ || it->first == next_;
        if (!inUse) it->first->cancel = true;
        if (!inUse && it->first->finished.load()) {
            if (it->second.joinable()) it->second.join();
            it = threads_.erase(it);
        } else {
            ++it;
        }
    }
}

std::int64_t HttpInputStream::pieceEnd(const Piece& piece) const {
    std::int64_t end = piece.from + piece.size;
    if (length_ > 0) end = std::min(end, length_);
    return end;
}

bool HttpInputStream::covers(const Piece& piece, std::int64_t position) const {
    return position >= piece.from && position < pieceEnd(piece);
}

void HttpInputStream::ensureCovering(std::int64_t position) {
    if (current_ && covers(*current_, position)) return;
    if (next_ && covers(*next_, position)) {
        current_ = std::move(next_);
        next_.reset();
        return;
    }
    // Not fetched yet: a jump (seek) starts a small piece so playback resumes quickly; carrying on
    // from the end of the current piece asks for a normal one.
    const bool contiguous = current_ && position == pieceEnd(*current_);  // (read before current_ is dropped)
    const std::int64_t small = options_.firstChunkBytes > 0 ? options_.firstChunkBytes : options_.chunkBytes;
    current_.reset();
    next_.reset();
    reapThreads();  // the pieces we are leaving stop downloading
    current_ = startPiece(position, contiguous ? options_.chunkBytes : small);
}

void HttpInputStream::maybeStartNext() {
    if (!options_.readAhead || next_ || !current_) return;
    const std::int64_t end = pieceEnd(*current_);
    if (end >= length_) return;
    const std::int64_t half = current_->from + (end - current_->from) / 2;
    if (position_ >= half) {
        next_ = startPiece(end, options_.chunkBytes);
    }
}

bool HttpInputStream::preload(int timeoutMs) {
    if (!current_) return false;
    Piece& piece = *current_;
    std::unique_lock<std::mutex> lock(piece.mutex);
    piece.changed.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return piece.done; });
    return piece.done && !piece.failed;
}

std::size_t HttpInputStream::read(void* buffer, std::size_t byteCount) {
    if (byteCount == 0 || position_ >= length_) {
        return 0;
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
        ensureCovering(position_);
        Piece& piece = *current_;
        std::unique_lock<std::mutex> lock(piece.mutex);
        const std::int64_t offset = position_ - piece.from;
        piece.changed.wait(lock, [&] { return static_cast<std::int64_t>(piece.data.size()) > offset || piece.done; });
        if (static_cast<std::int64_t>(piece.data.size()) > offset) {
            const std::size_t available = piece.data.size() - static_cast<std::size_t>(offset);
            const std::size_t count = std::min(byteCount, available);
            std::memcpy(buffer, piece.data.data() + offset, count);
            lock.unlock();
            position_ += static_cast<std::int64_t>(count);
            maybeStartNext();
            return count;
        }
        // The piece ended before our position: the network dropped. Ask again from here, once.
        lock.unlock();
        current_.reset();
        next_.reset();
        reapThreads();
        current_ = startPiece(position_, options_.firstChunkBytes > 0 ? options_.firstChunkBytes : options_.chunkBytes);
    }
    return 0;
}

bool HttpInputStream::seek(std::int64_t offset, SeekOrigin origin) {
    std::int64_t target = offset;
    if (origin == SeekOrigin::Current) {
        target = position_ + offset;
    } else if (origin == SeekOrigin::End) {
        target = length_ + offset;
    }
    if (target < 0 || target > length_) {
        return false;
    }
    position_ = target;  // the next read finds (or fetches) the piece that holds it
    return true;
}

} // namespace lyric::core
