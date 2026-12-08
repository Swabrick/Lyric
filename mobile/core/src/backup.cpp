#include "backup.hpp"

#include "json_min.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>

namespace lyric_mobile {

namespace {

constexpr const char* kMagic = "LYRICBACKUP 1\n";
constexpr std::size_t kMaxBytes = 1024ull * 1024ull * 1024ull;  // a library database is far smaller than this

std::filesystem::path fsPath(const std::string& utf8) {
    return std::filesystem::path(reinterpret_cast<const char8_t*>(utf8.c_str()));
}

bool readAll(const std::string& path, std::string& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return false;
    char buffer[1 << 16];
    std::size_t n = 0;
    out.clear();
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) {
        out.append(buffer, n);
        if (out.size() > kMaxBytes) {
            std::fclose(f);
            return false;
        }
    }
    std::fclose(f);
    return true;
}

std::string hex8(std::uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%08x", v);
    return buf;
}

std::string failJson(const std::string& message) {
    std::string out = "{\"ok\":false,\"error\":";
    jsonQuote(out, message);
    return out + "}";
}

}  // namespace

std::uint32_t crc32(const std::string& bytes) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const unsigned char byte : bytes) crc = table[(crc ^ byte) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

bool writeBackupFile(const std::string& path, const BackupInfo& info, const std::vector<BackupFile>& files,
                     std::string& error) {
    std::string header = "{\"createdAt\":" + std::to_string(info.createdAt) + ",\"songs\":" + std::to_string(info.songs) +
                         ",\"playlists\":" + std::to_string(info.playlists) + ",\"liked\":" + std::to_string(info.liked) +
                         ",\"files\":[";
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (i > 0) header += ',';
        header += "{\"name\":";
        jsonQuote(header, files[i].name);
        header += ",\"size\":" + std::to_string(files[i].bytes.size()) + "}";
    }
    header += "]}\n";

    std::string body = std::string(kMagic) + header;
    for (const BackupFile& f : files) body += f.bytes;
    body += "CRC " + hex8(crc32(body)) + "\n";

    const std::string temp = path + ".tmp";
    std::FILE* f = std::fopen(temp.c_str(), "wb");
    if (f == nullptr) {
        error = "the backup file could not be created";
        return false;
    }
    const bool wrote = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    const bool closed = std::fclose(f) == 0;
    std::error_code ec;
    if (!wrote || !closed) {
        std::filesystem::remove(fsPath(temp), ec);
        error = "the backup file could not be written (is the storage full?)";
        return false;
    }
    std::filesystem::rename(fsPath(temp), fsPath(path), ec);
    if (ec) {
        std::filesystem::remove(fsPath(temp), ec);
        error = "the backup file could not be saved";
        return false;
    }
    return true;
}

bool readBackupFile(const std::string& path, BackupInfo& info, std::vector<BackupFile>& files, std::string& error) {
    std::string all;
    if (!readAll(path, all)) {
        error = "the backup file could not be read";
        return false;
    }
    const std::string magic = kMagic;
    if (all.compare(0, magic.size(), magic) != 0) {
        error = "this is not a Lyric backup";
        return false;
    }
    // The last line is "CRC xxxxxxxx\n" (13 bytes).
    if (all.size() < magic.size() + 13 || all.compare(all.size() - 13, 4, "CRC ") != 0 || all.back() != '\n') {
        error = "the backup is cut short or damaged";
        return false;
    }
    const std::string body = all.substr(0, all.size() - 13);
    if (hex8(crc32(body)) != all.substr(all.size() - 9, 8)) {
        error = "the backup is damaged (its checksum does not match)";
        return false;
    }
    const std::size_t headerEnd = body.find('\n', magic.size());
    if (headerEnd == std::string::npos) {
        error = "the backup is damaged";
        return false;
    }
    const auto header = parseJson(body.substr(magic.size(), headerEnd - magic.size()));
    if (!header || header->type != Json::Type::Object) {
        error = "the backup is damaged";
        return false;
    }
    info = BackupInfo{};
    info.createdAt = header->integer("createdAt");
    info.songs = static_cast<int>(header->integer("songs"));
    info.playlists = static_cast<int>(header->integer("playlists"));
    info.liked = static_cast<int>(header->integer("liked"));
    files.clear();
    std::size_t at = headerEnd + 1;
    const Json* list = header->find("files");
    if (list == nullptr || list->type != Json::Type::Array) {
        error = "the backup is damaged";
        return false;
    }
    for (const Json& item : list->array) {
        const auto size = static_cast<std::size_t>(std::max<std::int64_t>(0, item.integer("size")));
        if (at + size > body.size()) {
            error = "the backup is cut short";
            return false;
        }
        files.push_back(BackupFile{item.str("name"), body.substr(at, size)});
        info.files.emplace_back(item.str("name"), size);
        at += size;
    }
    if (at != body.size()) {
        error = "the backup is damaged";
        return false;
    }
    return true;
}

std::string backupCall(lyric::core::LibraryDatabase& db, const std::string& requestJson) {
    const auto req = parseJson(requestJson);
    if (!req || req->type != Json::Type::Object) {
        return failJson("the request is not a JSON object");
    }
    const std::string op = req->str("op");
    const std::string path = req->str("path");
    if (path.empty()) {
        return failJson("a backup needs a file path");
    }
    std::error_code ec;

    if (op == "create") {
        const std::string snapshot = path + ".snapshot.db";
        if (!db.backupTo(snapshot)) {
            return failJson("the library could not be copied");
        }
        BackupFile library{"library.db", {}};
        const bool read = readAll(snapshot, library.bytes);
        std::filesystem::remove(fsPath(snapshot), ec);
        if (!read) {
            return failJson("the library copy could not be read");
        }
        std::vector<BackupFile> files;
        files.push_back(std::move(library));
        if (const Json* extras = req->find("extras"); extras != nullptr && extras->type == Json::Type::Object) {
            for (const auto& [name, value] : extras->object) {
                if (value.type == Json::Type::String && !name.empty() && name != "library.db") {
                    files.push_back(BackupFile{name, value.string});
                }
            }
        }
        BackupInfo info;
        info.createdAt = req->integer("now", static_cast<std::int64_t>(std::time(nullptr)));
        info.songs = db.trackCount();
        info.playlists = static_cast<int>(db.playlists().size());
        info.liked = db.likedCount();
        std::string error;
        if (!writeBackupFile(path, info, files, error)) {
            return failJson(error);
        }
        std::size_t bytes = 0;
        for (const auto& f : files) bytes += f.bytes.size();
        return "{\"ok\":true,\"bytes\":" + std::to_string(bytes) + ",\"songs\":" + std::to_string(info.songs) +
               ",\"playlists\":" + std::to_string(info.playlists) + "}";
    }

    BackupInfo info;
    std::vector<BackupFile> files;
    std::string error;
    if (!readBackupFile(path, info, files, error)) {
        return failJson(error);
    }

    if (op == "inspect") {
        std::string out = "{\"ok\":true,\"createdAt\":" + std::to_string(info.createdAt) + ",\"songs\":" +
                          std::to_string(info.songs) + ",\"playlists\":" + std::to_string(info.playlists) +
                          ",\"liked\":" + std::to_string(info.liked) + ",\"files\":[";
        for (std::size_t i = 0; i < info.files.size(); ++i) {
            if (i > 0) out += ',';
            jsonQuote(out, info.files[i].first);
        }
        return out + "]}";
    }

    if (op == "restore") {
        const BackupFile* library = nullptr;
        for (const auto& f : files) {
            if (f.name == "library.db") library = &f;
        }
        if (library == nullptr) {
            return failJson("this backup has no library in it");
        }
        const std::string staging = path + ".restore.db";
        {
            std::FILE* f = std::fopen(staging.c_str(), "wb");
            if (f == nullptr) return failJson("the backup could not be unpacked");
            const bool ok = std::fwrite(library->bytes.data(), 1, library->bytes.size(), f) == library->bytes.size();
            std::fclose(f);
            if (!ok) {
                std::filesystem::remove(fsPath(staging), ec);
                return failJson("the backup could not be unpacked (is the storage full?)");
            }
        }
        const bool restored = db.restoreFrom(staging);
        std::filesystem::remove(fsPath(staging), ec);
        if (!restored) {
            return failJson("the backup is not a usable Lyric library; nothing was changed");
        }
        std::string out = "{\"ok\":true,\"songs\":" + std::to_string(db.trackCount()) + ",\"playlists\":" +
                          std::to_string(db.playlists().size()) + ",\"extras\":{";
        bool first = true;
        for (const auto& f : files) {
            if (f.name == "library.db") continue;
            if (!first) out += ',';
            first = false;
            jsonQuote(out, f.name);
            out += ':';
            jsonQuote(out, f.bytes);
        }
        return out + "}}";
    }
    return failJson("unknown operation: " + op);
}

}  // namespace lyric_mobile
