#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lyric::core {

/// Small facts that can be read straight out of a video site's stream address, so nothing has to be
/// asked of the network (or of yt-dlp) to know them. Pure functions, no I/O.
///
/// A googlevideo address looks like
///   https://rr3---sn-x.googlevideo.com/videoplayback?expire=1767225600&ip=...&clen=3412345&mime=audio%2Fwebm&...
/// where `expire` is when the address stops working (seconds since 1970) and `clen` is the size of
/// the audio file in bytes.
namespace streamlink {

/// The value of query parameter `key` in `url` ("" if absent). Not percent-decoded.
std::string queryParameter(std::string_view url, std::string_view key);

/// `expire=` as seconds since 1970, if the address carries one.
std::optional<std::int64_t> expiryEpoch(std::string_view url);

/// `clen=` (the file's size in bytes), if the address carries one.
std::optional<std::int64_t> contentLength(std::string_view url);

/// True while the address will still work for at least `marginSeconds` more at time `nowEpoch`.
/// An address without an `expire` is trusted for `fallbackSeconds` after `resolvedAtEpoch`.
bool stillUsable(std::string_view url, std::int64_t resolvedAtEpoch, std::int64_t nowEpoch,
                 std::int64_t marginSeconds = 600, std::int64_t fallbackSeconds = 2 * 60 * 60);

} // namespace streamlink
} // namespace lyric::core
