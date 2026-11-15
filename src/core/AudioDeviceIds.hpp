#pragma once

#include <cstddef>
#include <string>

namespace lyric::core {

// Device ids are the raw bytes of miniaudio's id union, as lower-case hex with the trailing zero bytes dropped.
// Private to the audio layer (AudioDeviceManager.cpp / AudioOutput.cpp).
std::string encodeDeviceId(const void* idBytes, std::size_t size);
bool decodeDeviceId(const std::string& text, void* idBytes, std::size_t size);

}  // namespace lyric::core
