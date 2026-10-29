#include "Lyric/core/MediaMetadata.hpp"

#include "Lyric/core/InputStreams.hpp"
#include "Lyric/core/PathUtil.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
}

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <system_error>

namespace lyric::core {

namespace {

constexpr int kIoBufferSize = 32 * 1024;

// Same bridge between FFmpeg and IInputStream as the decoder uses, so a file
// is opened the same way (and unusual locations work the same way) for both.
int readPacket(void* opaque, std::uint8_t* buffer, int size) {
    auto* stream = static_cast<IInputStream*>(opaque);
    const std::size_t got = stream->read(buffer, static_cast<std::size_t>(size));
    return got == 0 ? AVERROR_EOF : static_cast<int>(got);
}

std::int64_t seekPacket(void* opaque, std::int64_t offset, int whence) {
    auto* stream = static_cast<IInputStream*>(opaque);
    if (whence & AVSEEK_SIZE) {
        return stream->getLength();
    }
    SeekOrigin origin = SeekOrigin::Begin;
    switch (whence & ~AVSEEK_FORCE) {
        case SEEK_SET: origin = SeekOrigin::Begin; break;
        case SEEK_CUR: origin = SeekOrigin::Current; break;
        case SEEK_END: origin = SeekOrigin::End; break;
        default: return -1;
    }
    return stream->seek(offset, origin) ? stream->tell() : -1;
}

// An opened container; everything is released in the destructor.
struct OpenedMedia {
    std::unique_ptr<FileInputStream> input;
    AVFormatContext* format = nullptr;
    AVIOContext* io = nullptr;

    OpenedMedia() = default;
    OpenedMedia(const OpenedMedia&) = delete;
    OpenedMedia& operator=(const OpenedMedia&) = delete;

    ~OpenedMedia() {
        if (format) {
            avformat_close_input(&format);
        }
        if (io) {
            av_freep(&io->buffer);  // FFmpeg may have swapped the buffer, so free ITS pointer
            avio_context_free(&io);
        }
    }

    bool open(const std::string& path) {
        input = FileInputStream::open(pathFromUtf8(path));
        if (!input) {
            return false;
        }
        auto* buffer = static_cast<std::uint8_t*>(av_malloc(kIoBufferSize));
        if (!buffer) {
            return false;
        }
        io = avio_alloc_context(buffer, kIoBufferSize, 0, input.get(), readPacket, nullptr,
                                input->isSeekable() ? seekPacket : nullptr);
        if (!io) {
            av_free(buffer);
            return false;
        }
        format = avformat_alloc_context();
        if (!format) {
            return false;
        }
        format->pb = io;
        if (avformat_open_input(&format, path.c_str(), nullptr, nullptr) != 0) {
            return false;  // avformat_open_input frees `format` itself on failure
        }
        return avformat_find_stream_info(format, nullptr) >= 0;
    }
};

// First tag found among `keys`, looking at the container's tags and then at
// each stream's (Ogg/Opus keep theirs on the stream). Case-insensitive.
std::string findTag(const AVFormatContext* format, std::initializer_list<const char*> keys, bool prefixMatch = false) {
    const int flags = prefixMatch ? AV_DICT_IGNORE_SUFFIX : 0;
    for (const char* key : keys) {
        if (const AVDictionaryEntry* entry = av_dict_get(format->metadata, key, nullptr, flags)) {
            if (entry->value && *entry->value) {
                return entry->value;
            }
        }
        for (unsigned i = 0; i < format->nb_streams; ++i) {
            if (const AVDictionaryEntry* entry = av_dict_get(format->streams[i]->metadata, key, nullptr, flags)) {
                if (entry->value && *entry->value) {
                    return entry->value;
                }
            }
        }
    }
    return {};
}

// Leading integer of strings like "3", "03" or "3/12"; 0 if there isn't one.
int leadingInt(const std::string& s) {
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) {
        ++i;
    }
    int value = 0;
    bool any = false;
    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i])) && value < 100000) {
        value = value * 10 + (s[i] - '0');
        any = true;
        ++i;
    }
    return any ? value : 0;
}

// Year from "2024", "2024-05-17" or "2024-05-17T10:00:00".
int parseYear(const std::string& date) {
    if (date.size() < 4) {
        return 0;
    }
    for (int i = 0; i < 4; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(date[static_cast<std::size_t>(i)]))) {
            return 0;
        }
    }
    return std::stoi(date.substr(0, 4));
}

const char* mimeForCodec(AVCodecID id) {
    switch (id) {
        case AV_CODEC_ID_MJPEG: return "image/jpeg";
        case AV_CODEC_ID_PNG: return "image/png";
        case AV_CODEC_ID_BMP: return "image/bmp";
        case AV_CODEC_ID_GIF: return "image/gif";
        case AV_CODEC_ID_WEBP: return "image/webp";
        default: return "application/octet-stream";
    }
}

std::string lowerCase(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// A `cover.jpg`-style image next to the audio file.
std::optional<CoverArt> findFolderArt(const std::string& audioPath) {
    namespace fs = std::filesystem;
    static const char* const kNames[] = {"cover", "folder", "front", "albumart", "album"};  // best first
    static const struct { const char* extension; const char* mime; } kTypes[] = {
        {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".png", "image/png"}, {".webp", "image/webp"}};

    std::error_code ec;
    const fs::path folder = pathFromUtf8(audioPath).parent_path();
    fs::directory_iterator it(folder.empty() ? fs::path(".") : folder, ec);
    if (ec) {
        return std::nullopt;
    }

    int bestRank = -1;
    fs::path bestPath;
    const char* bestMime = nullptr;
    for (const fs::directory_entry& entry : it) {
        std::error_code entryEc;
        if (!entry.is_regular_file(entryEc)) {
            continue;
        }
        const std::string stem = lowerCase(pathToUtf8(entry.path().stem()));
        const std::string extension = lowerCase(pathToUtf8(entry.path().extension()));
        for (std::size_t n = 0; n < std::size(kNames); ++n) {
            if (stem != kNames[n]) {
                continue;
            }
            for (const auto& type : kTypes) {
                if (extension == type.extension) {
                    const int rank = static_cast<int>(std::size(kNames) - n);  // earlier name = higher rank
                    if (rank > bestRank) {
                        bestRank = rank;
                        bestPath = entry.path();
                        bestMime = type.mime;
                    }
                }
            }
        }
    }
    if (bestRank < 0) {
        return std::nullopt;
    }
    std::ifstream file(bestPath, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    CoverArt art;
    art.bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    art.mimeType = bestMime;
    if (art.bytes.empty()) {
        return std::nullopt;
    }
    return art;
}

const AVStream* attachedPicture(const AVFormatContext* format) {
    for (unsigned i = 0; i < format->nb_streams; ++i) {
        const AVStream* stream = format->streams[i];
        if ((stream->disposition & AV_DISPOSITION_ATTACHED_PIC) && stream->attached_pic.size > 0) {
            return stream;
        }
    }
    return nullptr;
}

} // namespace

std::optional<TrackMetadata> readMetadata(const std::string& path) {
    OpenedMedia media;
    if (!media.open(path)) {
        return std::nullopt;
    }
    const AVFormatContext* format = media.format;

    TrackMetadata meta;
    meta.title = findTag(format, {"title"});
    if (meta.title.empty()) {
        meta.title = pathToUtf8(pathFromUtf8(path).stem());
    }
    meta.artist = findTag(format, {"artist"});
    meta.album = findTag(format, {"album"});
    meta.albumArtist = findTag(format, {"album_artist", "albumartist"});
    meta.genre = findTag(format, {"genre"});
    meta.year = parseYear(findTag(format, {"date", "year", "originaldate"}));
    meta.trackNumber = leadingInt(findTag(format, {"track", "tracknumber"}));
    meta.embeddedLyrics = findTag(format, {"lyrics", "unsyncedlyrics"}, /*prefixMatch=*/true);  // also "lyrics-eng"
    meta.hasEmbeddedCoverArt = attachedPicture(format) != nullptr;

    if (format->duration > 0) {
        meta.durationSeconds = static_cast<double>(format->duration) / AV_TIME_BASE;
    } else {
        for (unsigned i = 0; i < format->nb_streams; ++i) {
            const AVStream* stream = format->streams[i];
            if (stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && stream->duration > 0) {
                meta.durationSeconds = static_cast<double>(stream->duration) * av_q2d(stream->time_base);
                break;
            }
        }
    }
    return meta;
}

std::optional<CoverArt> readCoverArt(const std::string& path) {
    {
        OpenedMedia media;
        if (media.open(path)) {
            if (const AVStream* stream = attachedPicture(media.format)) {
                CoverArt art;
                art.bytes.assign(stream->attached_pic.data, stream->attached_pic.data + stream->attached_pic.size);
                art.mimeType = mimeForCodec(stream->codecpar->codec_id);
                return art;
            }
        }
    }
    return findFolderArt(path);
}

} // namespace lyric::core
