#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace lyric::core {

enum class SeekOrigin {
    Begin,    ///< offset counts from the first byte
    Current,  ///< offset counts from the current position (may be negative)
    End,      ///< offset counts from the end (usually zero or negative)
};

/// A source of bytes the media engine can decode from - the abstraction
/// that keeps local file paths out of the playback engine.
///
/// Today the only real sources are a local file (FileInputStream) and an
/// in-memory buffer (MemoryInputStream). The same four operations are all
/// that an HLS/DASH downloader, a web socket, or a torrent block fetcher
/// (the handout's Phase 2 and 3) need to provide, so adding them later
/// means writing a new subclass - not touching the decoder.
///
/// Threading: a stream is used by ONE thread at a time (the decode
/// thread). Implementations need no internal locking.
class IInputStream {
public:
    virtual ~IInputStream() = default;

    /// Reads up to `byteCount` bytes into `buffer` and returns how many were
    /// actually read. May return fewer than requested (network streams do
    /// that all the time). Returns 0 at the end of the data or on error.
    virtual std::size_t read(void* buffer, std::size_t byteCount) = 0;

    /// Moves the read position. Returns false (and leaves the position
    /// unchanged) if the target is outside the data or the stream can't seek.
    virtual bool seek(std::int64_t offset, SeekOrigin origin = SeekOrigin::Begin) = 0;

    /// Current read position in bytes from the start.
    virtual std::int64_t tell() const = 0;

    /// Total size in bytes, or -1 if unknown (e.g. a live stream).
    virtual std::int64_t getLength() const = 0;

    /// False for sources that can only be read forward (live streams).
    /// Some container formats (e.g. MP4 with its index at the end) need
    /// seeking, so decoding them from a non-seekable source may fail.
    virtual bool isSeekable() const { return true; }

    /// Short label for logs and format detection - normally the file name,
    /// so the extension can hint at the container format.
    virtual std::string name() const { return {}; }
};

} // namespace lyric::core
