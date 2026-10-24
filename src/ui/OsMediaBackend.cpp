#include "OsMediaBackend.hpp"

#if defined(__linux__) && defined(LYRIC_HAVE_DBUS)
#include "MprisBackend.hpp"
#endif

namespace lyric::ui {

std::unique_ptr<IOsMediaBackend> createPlatformMediaBackend() {
#if defined(_WIN32)
    return createWindowsMediaKeysBackend();
#elif defined(__linux__) && defined(LYRIC_HAVE_DBUS)
    return std::make_unique<MprisBackend>();
#else
    return nullptr;
#endif
}

} // namespace lyric::ui
