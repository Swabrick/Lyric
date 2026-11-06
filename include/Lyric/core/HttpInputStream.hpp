#pragma once

#include "Lyric/core/IInputStream.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct AVIOContext;

namespace lyric::core {

/// Reads a file over HTTP(S) in pieces ("range requests"), so it can be decoded while it downloads
/// and seeked without fetching everything. The transport is FFmpeg's own HTTP client (the same
/// library that decodes the audio), so TLS comes with the FFmpeg build.
///
/// The file is fetched `chunkBytes` at a time, each piece with its own "Range: bytes=a-b"
/// request: video sites throttle a connection that asks for a whole file in one go, and a piece
/// that fails can be asked for again from where it stopped.
///
/// Read-ahead: every piece is downloaded by a small helper thread into memory while the decoder
/// reads from it, and once the decoder is half way through a piece the next one is already being
/// fetched. So the pause that a new request (connection, TLS, headers) would cause in the middle
/// of a song never reaches the speakers, and a piece that was fetched in advance (`preload`) is
/// ready the instant the song is played.
///
/// Like every IInputStream it is used by one thread (the decode thread) at a time.
class HttpInputStream final : public IInputStream {
public:
    struct Options {
        std::string url;
        /// Extra request headers, e.g. {"Referer", "https://..."}.
        std::vector<std::pair<std::string, std::string>> headers;
        std::string userAgent;
        /// Size of the file if already known (a stream resolver often reports it); -1 = ask the server.
        std::int64_t length = -1;
        /// How much each request asks for.
        std::int64_t chunkBytes = 1 * 1024 * 1024;
        /// The very first request (the start of the file) is this small, so the song can begin sooner;
        /// 0 = same as `chunkBytes`.
        std::int64_t firstChunkBytes = 0;
        /// Seconds to wait for the network before giving up on a read or connect.
        int timeoutSeconds = 15;
        /// Shown in logs; its extension can hint at the container format.
        std::string label;
        /// Fetch the next piece in the background once the current one is half read.
        bool readAhead = true;
    };

    /// Opens the first piece. Returns nullptr and fills `error` (if given) when the server cannot
    /// be reached, refuses, or the size cannot be found out.
    static std::unique_ptr<HttpInputStream> open(const Options& options, std::string* error = nullptr);

    /// True if this FFmpeg build can fetch "https://" addresses.
    static bool httpsAvailable();

    /// Downloads a whole (small) file in one go, e.g. a cover picture: blocks until it is all here
    /// or `timeoutSeconds` pass without data. Returns an empty vector and fills `error` on failure,
    /// or when the file is bigger than `maxBytes`. Needs no event loop, so any thread may call it.
    /// `extraHeaders` is raw header text ("Accept: image/jpeg\r\nReferer: https://...\r\n").
    static std::vector<std::uint8_t> fetchAll(const std::string& url, std::int64_t maxBytes = 8 * 1024 * 1024,
                                              int timeoutSeconds = 10, std::string* error = nullptr,
                                              const std::string& extraHeaders = std::string());

    ~HttpInputStream() override;

    /// Waits (up to `timeoutMs`) until the first piece is completely in memory, so that reading the
    /// start of the song needs no network at all. True if it is. Used to get the next song ready.
    bool preload(int timeoutMs = 5000);

    std::size_t read(void* buffer, std::size_t byteCount) override;
    bool seek(std::int64_t offset, SeekOrigin origin = SeekOrigin::Begin) override;
    std::int64_t tell() const override { return position_; }
    std::int64_t getLength() const override { return length_; }
    std::string name() const override { return options_.label.empty() ? options_.url : options_.label; }

    struct Piece;  // one range request, filled by its own thread (defined in the .cpp)

private:
    explicit HttpInputStream(Options options);

    std::shared_ptr<Piece> startPiece(std::int64_t from, std::int64_t size);
    std::int64_t pieceEnd(const Piece& piece) const;
    bool covers(const Piece& piece, std::int64_t position) const;
    void ensureCovering(std::int64_t position);
    void maybeStartNext();
    void reapThreads();

    Options options_;
    std::shared_ptr<Piece> current_;  // the piece being read
    std::shared_ptr<Piece> next_;     // the piece fetched ahead (may still be arriving)
    std::vector<std::pair<std::shared_ptr<Piece>, std::thread>> threads_;
    std::int64_t position_ = 0;
    std::int64_t length_ = -1;
};

} // namespace lyric::core
