#include "Lyric/core/HttpInputStream.hpp"

extern "C" {
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
}

#include <algorithm>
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

HttpInputStream::~HttpInputStream() {
    closePiece();
}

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
    std::string reason;
    if (!stream->openPiece(0, &reason)) {
        if (error) *error = reason;
        return nullptr;
    }
    if (stream->length_ <= 0) {
        if (error) *error = "the server did not say how big the file is";
        return nullptr;
    }
    return stream;
}

void HttpInputStream::closePiece() {
    if (piece_ != nullptr) {
        avio_closep(&piece_);
    }
    pieceEnd_ = 0;
}

bool HttpInputStream::openPiece(std::int64_t from, std::string* error) {
    closePiece();
    AVDictionary* dict = nullptr;
    if (!options_.userAgent.empty()) {
        av_dict_set(&dict, "user_agent", options_.userAgent.c_str(), 0);
    }
    if (!options_.headers.empty()) {
        std::string joined;
        for (const auto& [key, value] : options_.headers) {
            joined += key + ": " + value + "\r\n";
        }
        av_dict_set(&dict, "headers", joined.c_str(), 0);
    }
    av_dict_set_int(&dict, "offset", from, 0);
    const std::int64_t pieceSize = (from == 0 && options_.firstChunkBytes > 0) ? options_.firstChunkBytes : options_.chunkBytes;
    std::int64_t end = from + pieceSize;
    if (length_ > 0) {
        end = std::min(end, length_);
    }
    av_dict_set_int(&dict, "end_offset", end, 0);
    av_dict_set_int(&dict, "rw_timeout", static_cast<std::int64_t>(options_.timeoutSeconds) * 1000000, 0);
    av_dict_set(&dict, "reconnect", "1", 0);
    av_dict_set(&dict, "reconnect_delay_max", "4", 0);

    const int code = avio_open2(&piece_, options_.url.c_str(), AVIO_FLAG_READ, nullptr, &dict);
    av_dict_free(&dict);
    if (code < 0) {
        piece_ = nullptr;
        if (error) *error = errorText(code);
        return false;
    }
    if (length_ <= 0) {
        length_ = avio_size(piece_);  // the whole file's size (from "Content-Range: bytes a-b/total")
    }
    pieceEnd_ = (length_ > 0) ? std::min(end, length_) : end;
    return true;
}

std::size_t HttpInputStream::read(void* buffer, std::size_t byteCount) {
    if (byteCount == 0 || position_ >= length_) {
        return 0;
    }
    auto* out = static_cast<std::uint8_t*>(buffer);
    std::size_t total = 0;
    while (total < byteCount && position_ < length_) {
        if (piece_ == nullptr || position_ >= pieceEnd_) {
            if (!openPiece(position_, nullptr)) {
                break;  // the network is gone (after FFmpeg's own retries)
            }
        }
        const std::int64_t room = pieceEnd_ - position_;
        const int want = static_cast<int>(std::min<std::int64_t>({static_cast<std::int64_t>(byteCount - total), room, 1 << 20}));
        const int got = avio_read(piece_, out + total, want);
        if (got <= 0) {
            // The piece ended early or the connection dropped: ask again from where we are, once.
            closePiece();
            if (!openPiece(position_, nullptr)) {
                break;
            }
            const int again = avio_read(piece_, out + total, want);
            if (again <= 0) {
                break;
            }
            total += static_cast<std::size_t>(again);
            position_ += again;
            continue;
        }
        total += static_cast<std::size_t>(got);
        position_ += got;
        if (total > 0) {
            break;  // a short read is fine for a network stream; the caller asks again
        }
    }
    return total;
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
    if (target != position_) {
        position_ = target;
        // Inside the open piece we could keep it, but its internal position would then differ
        // from ours; starting a new piece at the target is simple and costs one request.
        closePiece();
    }
    return true;
}

} // namespace lyric::core
