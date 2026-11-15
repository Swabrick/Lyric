#include "Lyric/core/AudioDeviceManager.hpp"

#include "AudioDeviceIds.hpp"

#include "miniaudio.h"

#include <algorithm>
#include <cstdio>

namespace lyric::core {

std::string encodeDeviceId(const void* idBytes, std::size_t size) {
    const auto* b = static_cast<const unsigned char*>(idBytes);
    std::size_t used = size;
    while (used > 0 && b[used - 1] == 0) {
        --used;
    }
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(used * 2);
    for (std::size_t i = 0; i < used; ++i) {
        out.push_back(hex[b[i] >> 4]);
        out.push_back(hex[b[i] & 15]);
    }
    return out;
}

bool decodeDeviceId(const std::string& text, void* idBytes, std::size_t size) {
    std::fill_n(static_cast<unsigned char*>(idBytes), size, static_cast<unsigned char>(0));
    if (text.empty() || text.size() % 2 != 0 || text.size() / 2 > size) {
        return false;
    }
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    auto* out = static_cast<unsigned char*>(idBytes);
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int hi = nibble(text[i]);
        const int lo = nibble(text[i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i / 2] = static_cast<unsigned char>(hi * 16 + lo);
    }
    return true;
}

namespace {

std::string formatName(ma_format f) {
    switch (f) {
    case ma_format_f32: return "f32";
    case ma_format_s32: return "s32";
    case ma_format_s24: return "s24";
    case ma_format_s16: return "s16";
    case ma_format_u8: return "u8";
    default: return "";
    }
}

void addUnique(std::vector<int>& list, int value) {
    if (value > 0 && std::find(list.begin(), list.end(), value) == list.end()) {
        list.push_back(value);
    }
}

}  // namespace

AudioDeviceManager::Listing AudioDeviceManager::listPlaybackDevices(bool queryFormats, bool forceNullBackend) {
    Listing out;
    ma_context context;
    ma_result r;
    if (forceNullBackend) {
        const ma_backend only[] = {ma_backend_null};
        r = ma_context_init(only, 1, nullptr, &context);
    } else {
        r = ma_context_init(nullptr, 0, nullptr, &context);
    }
    if (r != MA_SUCCESS) {
        out.error = "No audio backend could be started.";
        return out;
    }
    out.backend = ma_get_backend_name(context.backend);

    ma_device_info* playback = nullptr;
    ma_uint32 count = 0;
    ma_device_info* capture = nullptr;
    ma_uint32 captureCount = 0;
    if (ma_context_get_devices(&context, &playback, &count, &capture, &captureCount) != MA_SUCCESS) {
        out.error = "The audio devices could not be listed.";
        ma_context_uninit(&context);
        return out;
    }
    for (ma_uint32 i = 0; i < count; ++i) {
        AudioDeviceInfo d;
        d.id = encodeDeviceId(&playback[i].id, sizeof(ma_device_id));
        d.name = playback[i].name;
        d.backend = out.backend;
        d.isDefault = playback[i].isDefault != 0;
        if (queryFormats) {
            ma_device_info detail{};
            if (ma_context_get_device_info(&context, ma_device_type_playback, &playback[i].id, &detail) == MA_SUCCESS) {
                for (ma_uint32 f = 0; f < detail.nativeDataFormatCount; ++f) {
                    addUnique(d.sampleRates, static_cast<int>(detail.nativeDataFormats[f].sampleRate));
                    addUnique(d.channelCounts, static_cast<int>(detail.nativeDataFormats[f].channels));
                    const std::string name = formatName(detail.nativeDataFormats[f].format);
                    if (!name.empty() && std::find(d.formats.begin(), d.formats.end(), name) == d.formats.end()) {
                        d.formats.push_back(name);
                    }
                }
                std::sort(d.sampleRates.begin(), d.sampleRates.end());
                std::sort(d.channelCounts.begin(), d.channelCounts.end());
            }
        }
        out.devices.push_back(std::move(d));
    }
    ma_context_uninit(&context);
    return out;
}

const AudioDeviceInfo* AudioDeviceManager::findById(const Listing& listing, const std::string& id) {
    for (const AudioDeviceInfo& d : listing.devices) {
        if (d.id == id) return &d;
    }
    return nullptr;
}

const AudioDeviceInfo* AudioDeviceManager::defaultDevice(const Listing& listing) {
    for (const AudioDeviceInfo& d : listing.devices) {
        if (d.isDefault) return &d;
    }
    return listing.devices.empty() ? nullptr : &listing.devices.front();
}

std::string AudioDeviceManager::describeFormat(int sampleRate, int channels) {
    char rate[32];
    if (sampleRate % 1000 == 0) {
        std::snprintf(rate, sizeof rate, "%d kHz", sampleRate / 1000);
    } else {
        std::snprintf(rate, sizeof rate, "%.1f kHz", sampleRate / 1000.0);
    }
    const char* layout = channels == 1 ? "Mono" : channels == 2 ? "Stereo" : nullptr;
    char tail[24];
    if (!layout) {
        std::snprintf(tail, sizeof tail, "%d channels", channels);
        layout = tail;
    }
    return std::string(rate) + " \u00B7 " + layout;
}

}  // namespace lyric::core
