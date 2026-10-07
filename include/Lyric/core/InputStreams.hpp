#pragma once

#include "Lyric/core/IInputStream.hpp"

#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace lyric::core {

/// Reads a local file. Create one with FileInputStream::open().
class FileInputStream final : public IInputStream {
public:
    /// Opens `path` for reading. Returns nullptr if the file can't be opened.
    static std::unique_ptr<FileInputStream> open(const std::filesystem::path& path);

    std::size_t read(void* buffer, std::size_t byteCount) override;
    bool seek(std::int64_t offset, SeekOrigin origin = SeekOrigin::Begin) override;
    std::int64_t tell() const override { return position_; }
    std::int64_t getLength() const override { return length_; }
    std::string name() const override { return name_; }

private:
    FileInputStream() = default;

    std::ifstream file_;
    std::int64_t position_ = 0;
    std::int64_t length_ = 0;
    std::string name_;
};

/// Reads from a buffer the stream owns. Used by tests, and later by
/// anything that has already downloaded or extracted its data.
class MemoryInputStream final : public IInputStream {
public:
    explicit MemoryInputStream(std::vector<std::uint8_t> data, std::string name = {});

    std::size_t read(void* buffer, std::size_t byteCount) override;
    bool seek(std::int64_t offset, SeekOrigin origin = SeekOrigin::Begin) override;
    std::int64_t tell() const override { return static_cast<std::int64_t>(position_); }
    std::int64_t getLength() const override { return static_cast<std::int64_t>(data_.size()); }
    std::string name() const override { return name_; }

private:
    std::vector<std::uint8_t> data_;
    std::size_t position_ = 0;
    std::string name_;
};

} // namespace lyric::core
