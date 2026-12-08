#include "sound_rpc.hpp"

#include "json_min.hpp"

#include <algorithm>
#include <cmath>

namespace lyric_mobile {

namespace {

std::string fail(const std::string& message) {
    std::string out = "{\"ok\":false,\"error\":";
    jsonQuote(out, message);
    return out + "}";
}

}  // namespace

std::string soundCall(ISoundTarget& target, const std::string& requestJson) {
    const auto parsed = parseJson(requestJson);
    if (!parsed || parsed->type != Json::Type::Object) {
        return fail("the request is not a JSON object");
    }
    const Json& req = *parsed;
    if (req.str("op") != "apply") {
        return fail("unknown operation: " + req.str("op"));
    }

    // ---- check everything first ----
    std::vector<double> eq;
    if (const Json* v = req.find("eq")) {
        if (v->type != Json::Type::Array || static_cast<int>(v->array.size()) != kEqBands) {
            return fail("eq needs exactly 10 numbers");
        }
        for (const Json& item : v->array) {
            if (item.type != Json::Type::Number || !std::isfinite(item.number)) {
                return fail("eq needs exactly 10 numbers");
            }
            eq.push_back(std::clamp(item.number, -kEqMaxGainDb, kEqMaxGainDb));
        }
    }
    std::string loudness;
    if (const Json* v = req.find("loudness")) {
        loudness = v->type == Json::Type::String ? v->string : "";
        if (loudness != "off" && loudness != "balanced" && loudness != "strong" && loudness != "night") {
            return fail("unknown loudness mode");
        }
    }
    int crossfeed = -1;
    if (const Json* v = req.find("crossfeed")) {
        if (v->type != Json::Type::Number) return fail("crossfeed needs a number");
        crossfeed = static_cast<int>(std::clamp<std::int64_t>(static_cast<std::int64_t>(std::llround(v->number)), 0, 3));
    }
    double crossfade = -1.0;
    if (const Json* v = req.find("crossfadeSeconds")) {
        if (v->type != Json::Type::Number || !std::isfinite(v->number)) return fail("crossfadeSeconds needs a number");
        crossfade = std::clamp(v->number, 0.0, kMaxCrossfadeSeconds);
    }

    // ---- apply ----
    for (std::size_t i = 0; i < eq.size(); ++i) {
        target.setEqBand(static_cast<int>(i), eq[i]);
    }
    if (!loudness.empty()) target.setLoudness(loudness);
    if (crossfeed >= 0) target.setCrossfeed(crossfeed);
    if (crossfade >= 0.0) target.setCrossfadeSeconds(crossfade);
    if (const Json* v = req.find("mono"); v != nullptr && v->type == Json::Type::Bool) target.setMono(v->boolean);
    if (const Json* v = req.find("gapless"); v != nullptr && v->type == Json::Type::Bool) target.setGapless(v->boolean);
    return "{\"ok\":true}";
}

}  // namespace lyric_mobile
