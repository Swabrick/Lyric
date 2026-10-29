#include "Lyric/core/InputStreams.hpp"
#include "Lyric/core/PathUtil.hpp"

#include <algorithm>
#include <cstring>

namespace lyric::core {

namespace {

// Shared by both streams: turns (offset, origin) into an absolute position,
// or -1 if the target falls outside [0, length].
std::int64_t resolveSeekTarget(std::int64_t offset, SeekOrigin origin, std::int64_t current,
                               std::int64_t length) {
    std::int64_t base = 0;
    switch (origin) {
        case SeekOrigin::Begin:   base = 0; break;
        case SeekOrigin::Current: base = current; break;
        case SeekOrigin::End:     base = length; break;
    }
    const std::int64_t target = base + offset;
    return (target < 0 || target > length) ? -1 : target;
}

} // namespace

// ---------------------------------------------------------------- File

std::unique_ptr<FileInputStream> FileInputStream::open(const std::filesystem::path& path) {
    // Private constructor, so make_unique can't be used here.
    std::unique_ptr<FileInputStream> stream(new FileInputStream());

    stream->file_.open(path, std::ios::binary);
    if (!stream->file_) {
        return nullptr;
    }

    stream->file_.seekg(0, std::ios::end);
    const auto end = stream->file_.tellg();
    if (end < 0) {
        return nullptr;
    }
    stream->length_ = static_cast<std::int64_t>(end);
    stream->file_.seekg(0, std::ios::beg);

    stream->name_ = pathToUtf8(path.filename());
    return stream;
}

std::size_t FileInputStream::read(void* buffer, std::size_t byteCount) {
    file_.read(static_cast<char*>(buffer), static_cast<std::streamsize>(byteCount));
    const auto got = static_cast<std::size_t>(file_.gcount());
    position_ += static_cast<std::int64_t>(got);

    // Hitting the end sets eof/fail flags; clear them so a later seek back
    // into the file works.
    file_.clear();
    return got;
}

bool FileInputStream::seek(std::int64_t offset, SeekOrigin origin) {
    const std::int64_t target = resolveSeekTarget(offset, origin, position_, length_);
    if (target < 0) {
        return false;
    }
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(target), std::ios::beg);
    if (!file_) {
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(position_), std::ios::beg);
        return false;
    }
    position_ = target;
    return true;
}

// -------------------------------------------------------------- Memory

MemoryInputStream::MemoryInputStream(std::vector<std::uint8_t> data, std::string name)
    : data_(std::move(data)), name_(std::move(name)) {}

std::size_t MemoryInputStream::read(void* buffer, std::size_t byteCount) {
    const std::size_t available = data_.size() - position_;
    const std::size_t count = std::min(byteCount, available);
    if (count > 0) {
        std::memcpy(buffer, data_.data() + position_, count);
        position_ += count;
    }
    return count;
}

bool MemoryInputStream::seek(std::int64_t offset, SeekOrigin origin) {
    const std::int64_t target = resolveSeekTarget(offset, origin, tell(), getLength());
    if (target < 0) {
        return false;
    }
    position_ = static_cast<std::size_t>(target);
    return true;
}

} // namespace lyric::core
