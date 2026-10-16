#include "Lyric/core/TrackIdentity.hpp"
#include "Lyric/core/PathUtil.hpp"
#include "Lyric/core/Sha256.hpp"

#include <algorithm>
#include <fstream>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace lyric::core {

namespace {

constexpr std::size_t kHeaderBytesToHash = 65536; // 64 KiB - enough to fingerprint without reading whole files

#ifdef _WIN32
std::uint64_t queryWindowsFileId(const std::string& path) {
    const std::filesystem::path widePath = pathFromUtf8(path);  // UTF-8 in, wide characters out
    HANDLE handle = CreateFileW(widePath.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return 0;
    }

    BY_HANDLE_FILE_INFORMATION info{};
    std::uint64_t fileId = 0;
    if (GetFileInformationByHandle(handle, &info)) {
        fileId = (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
    }
    CloseHandle(handle);
    return fileId;
}
#endif

} // namespace

std::optional<TrackIdentity> computeTrackIdentity(const std::string& path) {
    std::ifstream file(pathFromUtf8(path), std::ios::binary | std::ios::ate);
    if (!file) {
        return std::nullopt;
    }

    const auto fileSize = static_cast<std::uint64_t>(file.tellg());
    file.seekg(0, std::ios::beg);

    const std::size_t bytesToRead =
        static_cast<std::size_t>(std::min<std::uint64_t>(fileSize, kHeaderBytesToHash));

    std::vector<char> header(bytesToRead);
    if (bytesToRead > 0) {
        file.read(header.data(), static_cast<std::streamsize>(bytesToRead));
    }

    Sha256 hasher;
    hasher.update(header.data(), header.size());
    // Fold the size into the hash too, so a truncated-but-otherwise-
    // identical header doesn't collide with the real file.
    hasher.update(&fileSize, sizeof(fileSize));

    TrackIdentity identity;
    identity.contentHash = hasher.finalizeHex();
    identity.fileSize = fileSize;

#ifdef _WIN32
    identity.fileId = queryWindowsFileId(path);
#endif

    return identity;
}

} // namespace lyric::core
