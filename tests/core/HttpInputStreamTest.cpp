#include "Lyric/core/AudioDecoder.hpp"
#include "Lyric/core/HttpInputStream.hpp"
#include "Lyric/core/InputStreamRegistry.hpp"

#include <gtest/gtest.h>

// The tests talk to a tiny HTTP server that lives inside the test process and understands
// "Range:" requests, like a video site does. It uses POSIX sockets, so on Windows these tests
// are compiled out (the stream itself is built on FFmpeg and is the same code on both).
#ifndef _WIN32

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using lyric::core::HttpInputStream;
using lyric::core::SeekOrigin;

class RangeServer {
public:
    explicit RangeServer(std::vector<std::uint8_t> payload) : payload_(std::move(payload)) {
        listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
        int yes = 1;
        ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        ::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address));
        socklen_t size = sizeof(address);
        ::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &size);
        port_ = ntohs(address.sin_port);
        ::listen(listener_, 16);
        acceptor_ = std::thread([this] { acceptLoop(); });
    }

    ~RangeServer() {
        stopping_ = true;
        ::shutdown(listener_, SHUT_RDWR);
        ::close(listener_);
        if (acceptor_.joinable()) acceptor_.join();
        for (auto& t : handlers_) {
            if (t.joinable()) t.join();
        }
    }

    std::string url(const std::string& path = "/song.webm") const { return "http://127.0.0.1:" + std::to_string(port_) + path; }
    int requests() const { return requests_; }
    std::string lastRequest() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return lastRequest_;
    }
    std::int64_t biggestRangeAsked() const { return biggest_; }

private:
    void acceptLoop() {
        while (!stopping_) {
            const int client = ::accept(listener_, nullptr, nullptr);
            if (client < 0) break;
            handlers_.emplace_back([this, client] { handle(client); });
        }
    }

    void handle(int client) {
        std::string request;
        char buf[2048];
        while (request.find("\r\n\r\n") == std::string::npos) {
            const ssize_t n = ::recv(client, buf, sizeof(buf), 0);
            if (n <= 0) { ::close(client); return; }
            request.append(buf, static_cast<std::size_t>(n));
        }
        ++requests_;
        { std::lock_guard<std::mutex> lock(mutex_); lastRequest_ = request; }
        if (request.find("/missing") != std::string::npos) {
            const char* notFound = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            ::send(client, notFound, std::strlen(notFound), 0);
            ::close(client);
            return;
        }
        const std::int64_t total = static_cast<std::int64_t>(payload_.size());
        std::int64_t from = 0, to = total - 1;
        bool ranged = false;
        const auto at = request.find("Range: bytes=");
        if (at != std::string::npos) {
            ranged = true;
            from = std::atoll(request.c_str() + at + 13);
            const auto dash = request.find('-', at + 13);
            if (dash != std::string::npos && std::isdigit(static_cast<unsigned char>(request[dash + 1]))) {
                to = std::atoll(request.c_str() + dash + 1);
            }
            to = std::min(to, total - 1);
            biggest_ = std::max<std::int64_t>(biggest_, to - from + 1);
        }
        const std::int64_t length = (to >= from) ? to - from + 1 : 0;
        std::string head = ranged ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
        head += "Accept-Ranges: bytes\r\nContent-Type: audio/webm\r\nContent-Length: " + std::to_string(length) + "\r\n";
        if (ranged) head += "Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(to) + "/" + std::to_string(total) + "\r\n";
        head += "Connection: close\r\n\r\n";
        ::send(client, head.data(), head.size(), MSG_NOSIGNAL);
        std::int64_t sent = 0;
        while (sent < length) {
            const ssize_t n = ::send(client, payload_.data() + from + sent, static_cast<std::size_t>(length - sent), MSG_NOSIGNAL);
            if (n <= 0) break;
            sent += n;
        }
        ::shutdown(client, SHUT_RDWR);
        ::close(client);
    }

    std::vector<std::uint8_t> payload_;
    int listener_ = -1;
    int port_ = 0;
    std::atomic<bool> stopping_{false};
    std::atomic<int> requests_{0};
    std::atomic<std::int64_t> biggest_{0};
    mutable std::mutex mutex_;
    std::string lastRequest_;
    std::thread acceptor_;
    std::vector<std::thread> handlers_;
};

std::vector<std::uint8_t> pattern(std::size_t n) {
    std::vector<std::uint8_t> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<std::uint8_t>((i * 31 + i / 251) & 0xFF);
    return v;
}

HttpInputStream::Options optionsFor(const RangeServer& server, std::int64_t chunk) {
    HttpInputStream::Options o;
    o.url = server.url();
    o.chunkBytes = chunk;
    o.timeoutSeconds = 5;
    o.label = "test.webm";
    return o;
}

std::vector<std::uint8_t> readAll(HttpInputStream& s) {
    std::vector<std::uint8_t> out;
    std::uint8_t buf[3000];
    for (;;) {
        const std::size_t n = s.read(buf, sizeof(buf));
        if (n == 0) break;
        out.insert(out.end(), buf, buf + n);
    }
    return out;
}

} // namespace

TEST(HttpInputStreamTest, ReadsAWholeFileAcrossSeveralRangeRequests) {
    const auto data = pattern(50000);
    RangeServer server(data);
    std::string error;
    auto stream = HttpInputStream::open(optionsFor(server, 8192), &error);
    ASSERT_NE(stream, nullptr) << error;
    EXPECT_EQ(stream->getLength(), 50000);
    EXPECT_TRUE(stream->isSeekable());
    EXPECT_EQ(readAll(*stream), data);
    EXPECT_GE(server.requests(), 6) << "50 000 bytes in 8 192-byte pieces is at least seven requests";
}

TEST(HttpInputStreamTest, NoRequestAsksForMoreThanOnePiece) {
    RangeServer server(pattern(40000));
    auto stream = HttpInputStream::open(optionsFor(server, 5000));
    ASSERT_NE(stream, nullptr);
    readAll(*stream);
    EXPECT_LE(server.biggestRangeAsked(), 5000) << "pieces keep a site from throttling one huge request";
}

TEST(HttpInputStreamTest, SeekingJumpsStraightToThePlaceWithoutReadingTheRest) {
    const auto data = pattern(60000);
    RangeServer server(data);
    auto stream = HttpInputStream::open(optionsFor(server, 4096));
    ASSERT_NE(stream, nullptr);
    ASSERT_TRUE(stream->seek(33333));
    EXPECT_EQ(stream->tell(), 33333);
    std::uint8_t buf[100];
    ASSERT_EQ(stream->read(buf, sizeof(buf)), sizeof(buf));
    EXPECT_EQ(std::vector<std::uint8_t>(buf, buf + 100), std::vector<std::uint8_t>(data.begin() + 33333, data.begin() + 33433));
    ASSERT_TRUE(stream->seek(-50, SeekOrigin::End));
    EXPECT_EQ(stream->tell(), 59950);
    const auto tail = readAll(*stream);
    EXPECT_EQ(tail, std::vector<std::uint8_t>(data.begin() + 59950, data.end()));
    EXPECT_LE(server.requests(), 6) << "a seek must not re-download the file";
}

TEST(HttpInputStreamTest, SeekingOutsideTheFileIsRefusedAndKeepsThePosition) {
    RangeServer server(pattern(10000));
    auto stream = HttpInputStream::open(optionsFor(server, 4096));
    ASSERT_NE(stream, nullptr);
    ASSERT_TRUE(stream->seek(100));
    EXPECT_FALSE(stream->seek(-1));
    EXPECT_FALSE(stream->seek(10001));
    EXPECT_EQ(stream->tell(), 100);
    EXPECT_TRUE(stream->seek(10000));  // exactly the end is allowed: it just reads nothing
    std::uint8_t b;
    EXPECT_EQ(stream->read(&b, 1), 0u);
}

TEST(HttpInputStreamTest, SendsTheHeadersItWasGiven) {
    RangeServer server(pattern(5000));
    auto options = optionsFor(server, 4096);
    options.userAgent = "LyricTest/1.0";
    options.headers = {{"X-Check", "abc123"}};
    auto stream = HttpInputStream::open(options);
    ASSERT_NE(stream, nullptr);
    EXPECT_NE(server.lastRequest().find("User-Agent: LyricTest/1.0"), std::string::npos) << server.lastRequest();
    EXPECT_NE(server.lastRequest().find("X-Check: abc123"), std::string::npos) << server.lastRequest();
}

TEST(HttpInputStreamTest, AKnownLengthSavesAskingTheServer) {
    const auto data = pattern(7000);
    RangeServer server(data);
    auto options = optionsFor(server, 4096);
    options.length = 7000;
    auto stream = HttpInputStream::open(options);
    ASSERT_NE(stream, nullptr);
    EXPECT_EQ(stream->getLength(), 7000);
    EXPECT_EQ(readAll(*stream), data);
}

TEST(HttpInputStreamTest, FetchAllDownloadsASmallFileInOneGo) {
    const auto data = pattern(30000);
    RangeServer server(data);
    std::string error;
    EXPECT_EQ(HttpInputStream::fetchAll(server.url("/picture.jpg"), 1 << 20, 5, &error), data) << error;
}

TEST(HttpInputStreamTest, FetchAllRefusesAFileBiggerThanAllowedAndReportsAMissingOne) {
    RangeServer server(pattern(50000));
    std::string error;
    EXPECT_TRUE(HttpInputStream::fetchAll(server.url(), 10000, 5, &error).empty());
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_TRUE(HttpInputStream::fetchAll(server.url("/missing"), 1 << 20, 5, &error).empty());
    EXPECT_FALSE(error.empty());
}

TEST(HttpInputStreamTest, TheFirstPieceCanBeSmallerSoASongStartsSooner) {
    const auto data = pattern(60000);
    RangeServer server(data);
    auto options = optionsFor(server, 30000);
    options.firstChunkBytes = 5000;
    auto stream = HttpInputStream::open(options);
    ASSERT_NE(stream, nullptr);
    EXPECT_LE(server.biggestRangeAsked(), 5000) << "the first request is the small one";
    std::vector<std::uint8_t> head(5000);
    std::size_t got = 0;
    while (got < head.size()) {
        const std::size_t n = stream->read(head.data() + got, head.size() - got);
        ASSERT_GT(n, 0u);
        got += n;
    }
    EXPECT_EQ(head, std::vector<std::uint8_t>(data.begin(), data.begin() + 5000));
    std::uint8_t one;
    ASSERT_EQ(stream->read(&one, 1), 1u);
    EXPECT_EQ(one, data[5000]);
    EXPECT_GE(server.requests(), 2) << "the next piece is a normal-sized one";
    EXPECT_LE(server.biggestRangeAsked(), 30000);
}

namespace {
bool waitForRequests(const RangeServer& server, int count, int milliseconds = 3000) {
    for (int waited = 0; waited < milliseconds; waited += 10) {
        if (server.requests() >= count) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
} // namespace

TEST(HttpInputStreamTest, TheNextPieceIsFetchedBeforeTheReaderNeedsIt) {
    const auto data = pattern(40000);
    RangeServer server(data);
    auto stream = HttpInputStream::open(optionsFor(server, 10000));
    ASSERT_NE(stream, nullptr);
    std::vector<std::uint8_t> part(6000);  // past the half way mark of the first piece
    std::size_t got = 0;
    while (got < part.size()) {
        const std::size_t n = stream->read(part.data() + got, part.size() - got);
        ASSERT_GT(n, 0u);
        got += n;
    }
    EXPECT_TRUE(waitForRequests(server, 2)) << "the second piece should already be on its way";
    std::vector<std::uint8_t> all(part.begin(), part.end());
    const auto rest = readAll(*stream);
    all.insert(all.end(), rest.begin(), rest.end());
    EXPECT_EQ(all, data) << "read-ahead must not change a single byte";
}

TEST(HttpInputStreamTest, ReadAheadCanBeSwitchedOff) {
    RangeServer server(pattern(40000));
    auto options = optionsFor(server, 10000);
    options.readAhead = false;
    auto stream = HttpInputStream::open(options);
    ASSERT_NE(stream, nullptr);
    std::vector<std::uint8_t> part(7000);
    std::size_t got = 0;
    while (got < part.size()) {
        const std::size_t n = stream->read(part.data() + got, part.size() - got);
        ASSERT_GT(n, 0u);
        got += n;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(server.requests(), 1);
}

TEST(HttpInputStreamTest, PreloadPutsTheStartOfTheSongInMemory) {
    const auto data = pattern(50000);
    RangeServer server(data);
    auto options = optionsFor(server, 20000);
    options.firstChunkBytes = 8000;
    auto stream = HttpInputStream::open(options);
    ASSERT_NE(stream, nullptr);
    EXPECT_TRUE(stream->preload(3000));
    std::vector<std::uint8_t> head(8000);
    std::size_t got = 0;
    while (got < head.size()) {
        const std::size_t n = stream->read(head.data() + got, head.size() - got);
        ASSERT_GT(n, 0u);
        got += n;
    }
    EXPECT_EQ(head, std::vector<std::uint8_t>(data.begin(), data.begin() + 8000));
}

TEST(HttpInputStreamTest, SeekingBackIntoAPieceAlreadyHeldNeedsNoNewRequest) {
    const auto data = pattern(20000);
    RangeServer server(data);
    auto options = optionsFor(server, 20000);
    options.readAhead = false;
    auto stream = HttpInputStream::open(options);
    ASSERT_NE(stream, nullptr);
    std::vector<std::uint8_t> sink(15000);
    std::size_t got = 0;
    while (got < sink.size()) {
        const std::size_t n = stream->read(sink.data() + got, sink.size() - got);
        ASSERT_GT(n, 0u);
        got += n;
    }
    ASSERT_TRUE(stream->seek(100));
    std::uint8_t buf[100];
    ASSERT_EQ(stream->read(buf, sizeof(buf)), sizeof(buf));
    EXPECT_EQ(std::vector<std::uint8_t>(buf, buf + 100), std::vector<std::uint8_t>(data.begin() + 100, data.begin() + 200));
    EXPECT_EQ(server.requests(), 1);
}

TEST(HttpInputStreamTest, ASeekWhileTheNextPieceIsArrivingStillReadsTheRightBytes) {
    const auto data = pattern(80000);
    RangeServer server(data);
    auto stream = HttpInputStream::open(optionsFor(server, 10000));
    ASSERT_NE(stream, nullptr);
    std::uint8_t buf[6000];
    ASSERT_GT(stream->read(buf, sizeof(buf)), 0u);
    for (const std::int64_t target : {70000, 20000, 0, 45000, 79990}) {
        ASSERT_TRUE(stream->seek(target));
        std::uint8_t one[8];
        const std::size_t n = stream->read(one, sizeof(one));
        ASSERT_GT(n, 0u);
        EXPECT_EQ(std::vector<std::uint8_t>(one, one + n), std::vector<std::uint8_t>(data.begin() + target, data.begin() + target + static_cast<std::int64_t>(n)));
    }
}

TEST(HttpInputStreamTest, AMissingFileAndAnUnreachableServerBothFailWithAReason) {
    RangeServer server(pattern(100));
    auto options = optionsFor(server, 4096);
    options.url = server.url("/missing");
    std::string error;
    EXPECT_EQ(HttpInputStream::open(options, &error), nullptr);
    EXPECT_FALSE(error.empty());

    options.url = "http://127.0.0.1:1/none.webm";  // nothing listens on port 1
    error.clear();
    EXPECT_EQ(HttpInputStream::open(options, &error), nullptr);
    EXPECT_FALSE(error.empty());
}


namespace {

/// A 16-bit mono PCM WAV of a sine wave: `seconds` long at 16 kHz.
std::vector<std::uint8_t> sineWav(double seconds) {
    const int rate = 16000;
    const int frames = static_cast<int>(seconds * rate);
    std::vector<std::uint8_t> w;
    auto u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) w.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
    auto u16 = [&](std::uint16_t v) { for (int i = 0; i < 2; ++i) w.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
    auto tag = [&](const char* t) { for (int i = 0; i < 4; ++i) w.push_back(static_cast<std::uint8_t>(t[i])); };
    tag("RIFF"); u32(36 + frames * 2); tag("WAVE"); tag("fmt "); u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    tag("data"); u32(frames * 2);
    for (int i = 0; i < frames; ++i) u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(12000.0 * std::sin(2.0 * 3.14159265 * 440.0 * i / rate))));
    return w;
}

} // namespace

TEST(HttpInputStreamTest, TheDecoderPlaysASongStraightFromAnAddress) {
    RangeServer server(sineWav(3.0));
    lyric::core::InputStreamRegistry registry;
    registry.registerScheme("http", [](const std::string& uri) -> std::unique_ptr<lyric::core::IInputStream> {
        HttpInputStream::Options o;
        o.url = uri;
        o.chunkBytes = 20000;
        o.timeoutSeconds = 5;
        o.label = "song.wav";
        return HttpInputStream::open(o);
    });
    lyric::core::AudioDecoder::setStreamRegistry(&registry);

    lyric::core::AudioDecoder decoder;
    lyric::core::AudioDecoder::StreamInfo info;
    long long frames = 0;
    ASSERT_TRUE(decoder.decode(server.url("/song.wav"), info, [&](const float*, int n) { frames += n; }));
    EXPECT_EQ(info.sampleRate, 16000);
    EXPECT_NEAR(static_cast<double>(frames), 3.0 * 16000, 200);
    EXPECT_GE(server.requests(), 3) << "the song arrives in pieces";

    // Starting in the middle jumps there instead of reading from the start.
    frames = 0;
    ASSERT_TRUE(decoder.decode(server.url("/song.wav"), info, [&](const float*, int n) { frames += n; }, [] { return true; }, 2.0));
    EXPECT_NEAR(static_cast<double>(frames), 1.0 * 16000, 400);

    lyric::core::AudioDecoder::setStreamRegistry(nullptr);
}

TEST(HttpInputStreamTest, AnAddressNobodyKnowsHowToOpenFailsInsteadOfBeingTreatedAsAFile) {
    lyric::core::InputStreamRegistry registry;  // knows only local files
    lyric::core::AudioDecoder::setStreamRegistry(&registry);
    lyric::core::AudioDecoder decoder;
    lyric::core::AudioDecoder::StreamInfo info;
    EXPECT_FALSE(decoder.decode("yt://abc", info, [](const float*, int) {}));
    EXPECT_TRUE(lyric::core::AudioDecoder::isRemote("yt://abc"));
    EXPECT_FALSE(lyric::core::AudioDecoder::isRemote("C:\\Music\\a.mp3"));
    EXPECT_FALSE(lyric::core::AudioDecoder::isRemote("file:///home/a.mp3"));
    lyric::core::AudioDecoder::setStreamRegistry(nullptr);
}

#endif // _WIN32

TEST(HttpInputStreamTest, WithoutAnAddressItRefusesToOpen) {
    lyric::core::HttpInputStream::Options options;
    std::string error;
    EXPECT_EQ(lyric::core::HttpInputStream::open(options, &error), nullptr);
    EXPECT_FALSE(error.empty());
}
