#pragma once

// A tiny JSON reader for the requests the app sends to the core (flat objects with strings, numbers, booleans
// and arrays of strings), plus the string quoting the core's answers use. Not a general-purpose library: it
// rejects anything it does not understand instead of guessing.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lyric_mobile {

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Json> array;
    std::vector<std::pair<std::string, Json>> object;

    const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& kv : object) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }
    std::string str(const std::string& key, const std::string& fallback = "") const {
        const Json* v = find(key);
        return v != nullptr && v->type == Type::String ? v->string : fallback;
    }
    std::int64_t integer(const std::string& key, std::int64_t fallback = 0) const {
        const Json* v = find(key);
        return v != nullptr && v->type == Type::Number ? static_cast<std::int64_t>(std::llround(v->number)) : fallback;
    }
    bool flag(const std::string& key, bool fallback = false) const {
        const Json* v = find(key);
        return v != nullptr && v->type == Type::Bool ? v->boolean : fallback;
    }
    std::vector<std::string> strings(const std::string& key) const {
        std::vector<std::string> out;
        const Json* v = find(key);
        if (v != nullptr && v->type == Type::Array) {
            for (const Json& item : v->array) {
                if (item.type == Type::String) out.push_back(item.string);
            }
        }
        return out;
    }
};

namespace json_detail {

class Parser {
public:
    explicit Parser(const std::string& text) : s_(text) {}

    std::optional<Json> parseDocument() {
        skipSpace();
        auto value = parseValue(0);
        if (!value) return std::nullopt;
        skipSpace();
        if (i_ != s_.size()) return std::nullopt;
        return value;
    }

private:
    void skipSpace() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) ++i_;
    }
    bool consume(char c) {
        if (i_ < s_.size() && s_[i_] == c) {
            ++i_;
            return true;
        }
        return false;
    }
    bool literal(const char* word) {
        std::size_t n = 0;
        while (word[n] != '\0') ++n;
        if (s_.compare(i_, n, word) == 0) {
            i_ += n;
            return true;
        }
        return false;
    }

    std::optional<Json> parseValue(int depth) {
        if (depth > 32 || i_ >= s_.size()) return std::nullopt;
        Json v;
        const char c = s_[i_];
        if (c == '{') {
            ++i_;
            v.type = Json::Type::Object;
            skipSpace();
            if (consume('}')) return v;
            while (true) {
                skipSpace();
                auto key = parseString();
                if (!key) return std::nullopt;
                skipSpace();
                if (!consume(':')) return std::nullopt;
                skipSpace();
                auto value = parseValue(depth + 1);
                if (!value) return std::nullopt;
                v.object.emplace_back(std::move(*key), std::move(*value));
                skipSpace();
                if (consume(',')) continue;
                if (consume('}')) return v;
                return std::nullopt;
            }
        }
        if (c == '[') {
            ++i_;
            v.type = Json::Type::Array;
            skipSpace();
            if (consume(']')) return v;
            while (true) {
                skipSpace();
                auto value = parseValue(depth + 1);
                if (!value) return std::nullopt;
                v.array.push_back(std::move(*value));
                skipSpace();
                if (consume(',')) continue;
                if (consume(']')) return v;
                return std::nullopt;
            }
        }
        if (c == '"') {
            auto text = parseString();
            if (!text) return std::nullopt;
            v.type = Json::Type::String;
            v.string = std::move(*text);
            return v;
        }
        if (literal("true")) {
            v.type = Json::Type::Bool;
            v.boolean = true;
            return v;
        }
        if (literal("false")) {
            v.type = Json::Type::Bool;
            return v;
        }
        if (literal("null")) return v;
        if (c == '-' || (c >= '0' && c <= '9')) {
            const char* start = s_.c_str() + i_;
            char* end = nullptr;
            const double number = std::strtod(start, &end);
            if (end == start) return std::nullopt;
            i_ += static_cast<std::size_t>(end - start);
            v.type = Json::Type::Number;
            v.number = number;
            return v;
        }
        return std::nullopt;
    }

    static void appendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    std::optional<unsigned> hex4() {
        if (i_ + 4 > s_.size()) return std::nullopt;
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s_[i_ + static_cast<std::size_t>(k)];
            v <<= 4;
            if (h >= '0' && h <= '9') v |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') v |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') v |= static_cast<unsigned>(h - 'A' + 10);
            else return std::nullopt;
        }
        i_ += 4;
        return v;
    }

    std::optional<std::string> parseString() {
        if (!consume('"')) return std::nullopt;
        std::string out;
        while (i_ < s_.size()) {
            const char c = s_[i_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= s_.size()) return std::nullopt;
            const char e = s_[i_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    auto cp = hex4();
                    if (!cp) return std::nullopt;
                    if (*cp >= 0xD800 && *cp < 0xDC00) {  // a surrogate pair
                        if (!(i_ + 1 < s_.size() && s_[i_] == '\\' && s_[i_ + 1] == 'u')) return std::nullopt;
                        i_ += 2;
                        auto low = hex4();
                        if (!low || *low < 0xDC00 || *low > 0xDFFF) return std::nullopt;
                        *cp = 0x10000 + ((*cp - 0xD800) << 10) + (*low - 0xDC00);
                    }
                    appendUtf8(out, *cp);
                    break;
                }
                default: return std::nullopt;
            }
        }
        return std::nullopt;
    }

    const std::string& s_;
    std::size_t i_ = 0;
};

}  // namespace json_detail

inline std::optional<Json> parseJson(const std::string& text) {
    return json_detail::Parser(text).parseDocument();
}

/// Appends `s` as a quoted JSON string (control characters escaped; UTF-8 passes through).
inline void jsonQuote(std::string& out, const std::string& s) {
    out += '"';
    for (const unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

}  // namespace lyric_mobile
