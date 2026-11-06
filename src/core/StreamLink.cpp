#include "Lyric/core/StreamLink.hpp"

#include <charconv>

namespace lyric::core::streamlink {

std::string queryParameter(std::string_view url, std::string_view key) {
    const auto question = url.find('?');
    if (question == std::string_view::npos) {
        return {};
    }
    std::string_view rest = url.substr(question + 1);
    const auto hash = rest.find('#');
    if (hash != std::string_view::npos) {
        rest = rest.substr(0, hash);
    }
    while (!rest.empty()) {
        const auto amp = rest.find('&');
        const std::string_view pair = rest.substr(0, amp);
        const auto equals = pair.find('=');
        const std::string_view name = pair.substr(0, equals);
        if (name == key) {
            return equals == std::string_view::npos ? std::string() : std::string(pair.substr(equals + 1));
        }
        if (amp == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(amp + 1);
    }
    return {};
}

namespace {

std::optional<std::int64_t> number(const std::string& text) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size() || value < 0) {
        return std::nullopt;
    }
    return value;
}

}  // namespace

std::optional<std::int64_t> expiryEpoch(std::string_view url) {
    return number(queryParameter(url, "expire"));
}

std::optional<std::int64_t> contentLength(std::string_view url) {
    const auto value = number(queryParameter(url, "clen"));
    return value && *value > 0 ? value : std::nullopt;
}

bool stillUsable(std::string_view url, std::int64_t resolvedAtEpoch, std::int64_t nowEpoch, std::int64_t marginSeconds,
                 std::int64_t fallbackSeconds) {
    if (const auto expires = expiryEpoch(url)) {
        return nowEpoch + marginSeconds < *expires;
    }
    return nowEpoch < resolvedAtEpoch + fallbackSeconds;
}

} // namespace lyric::core::streamlink
