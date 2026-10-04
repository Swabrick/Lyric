#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace lyric::core {

/// A fingerprint used to recognize "this is probably the same audio file"
/// even if it gets renamed or moved - built from a SHA-256 hash of the
/// file's first chunk of bytes plus its size (not the whole file; hashing
/// an entire library of large audio files would be needlessly slow), plus
/// the filesystem's own unique file identifier where available.
///
/// NOTE ON "INODE": the handout specifies pairing the hash with a
/// filesystem inode identifier, which is a POSIX/Linux concept. On
/// Windows (our current target), the equivalent is the NTFS File ID -
/// that's what `fileId` holds here. It's 0 if unavailable.
struct TrackIdentity {
    std::string contentHash;   // SHA-256 hex of (first N bytes + file size)
    std::uint64_t fileId = 0;  // NTFS File ID - Windows' rough equivalent of a POSIX inode
    std::uint64_t fileSize = 0;
};

/// Computes a TrackIdentity for the file at `path`. Returns std::nullopt
/// if the file can't be opened at all.
std::optional<TrackIdentity> computeTrackIdentity(const std::string& path);

} // namespace lyric::core
