#include "lyric_c.h"

#include "Lyric/core/AudioEngine.hpp"

#include <exception>
#include <string>

struct lyric_engine {
    lyric::core::AudioEngine engine;
    std::string lastError;
    bool prepared = false;
};

namespace {

using lyric::core::TransportSnapshot;

int32_t fail(lyric_engine* e, int32_t code, const char* message) {
    if (e != nullptr) {
        e->lastError = message;
    }
    return code;
}

}  // namespace

extern "C" {

int32_t lyric_abi_version(void) {
    return LYRIC_ABI_VERSION;
}

lyric_engine* lyric_create(void) {
    try {
        auto* e = new lyric_engine();
        e->prepared = e->engine.prepare(48000.0, 2);
        if (!e->prepared) {
            e->lastError = "audio engine could not be prepared";
        }
        return e;
    } catch (...) {
        return nullptr;
    }
}

void lyric_destroy(lyric_engine* engine) {
    try {
        delete engine;  // the engine's destructor stops playback
    } catch (...) {
    }
}

int32_t lyric_play_uri(lyric_engine* engine, const char* path_utf8) {
    if (engine == nullptr || path_utf8 == nullptr) {
        return LYRIC_ERR_ARGUMENT;
    }
    if (!engine->prepared) {
        return fail(engine, LYRIC_ERR_PREPARE, "engine is not prepared");
    }
    try {
        if (!engine->engine.playNow(path_utf8)) {
            return fail(engine, LYRIC_ERR_START, "playback could not start");
        }
        return LYRIC_OK;
    } catch (const std::exception& ex) {
        return fail(engine, LYRIC_ERR_INTERNAL, ex.what());
    } catch (...) {
        return fail(engine, LYRIC_ERR_INTERNAL, "unknown error");
    }
}

void lyric_pause(lyric_engine* engine) {
    if (engine != nullptr) {
        try { engine->engine.pause(); } catch (...) {}
    }
}

void lyric_resume(lyric_engine* engine) {
    if (engine != nullptr) {
        try { engine->engine.resume(); } catch (...) {}
    }
}

void lyric_stop(lyric_engine* engine) {
    if (engine != nullptr) {
        try { engine->engine.stop(); } catch (...) {}
    }
}

int32_t lyric_seek_ms(lyric_engine* engine, int64_t position_ms) {
    if (engine == nullptr || position_ms < 0) {
        return LYRIC_ERR_ARGUMENT;
    }
    try {
        return engine->engine.seek(static_cast<double>(position_ms) / 1000.0)
                   ? LYRIC_OK
                   : fail(engine, LYRIC_ERR_START, "engine is not running");
    } catch (...) {
        return LYRIC_ERR_INTERNAL;
    }
}

int32_t lyric_get_state(lyric_engine* engine) {
    if (engine == nullptr) {
        return LYRIC_STATE_IDLE;
    }
    try {
        switch (engine->engine.snapshot().state) {
            case TransportSnapshot::State::Playing: return LYRIC_STATE_PLAYING;
            case TransportSnapshot::State::Paused: return LYRIC_STATE_PAUSED;
            case TransportSnapshot::State::Finished: return LYRIC_STATE_FINISHED;
            default: return LYRIC_STATE_IDLE;
        }
    } catch (...) {
        return LYRIC_STATE_IDLE;
    }
}

int64_t lyric_get_position_ms(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try {
        return static_cast<int64_t>(engine->engine.snapshot().positionSeconds * 1000.0);
    } catch (...) {
        return 0;
    }
}

int64_t lyric_get_duration_ms(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try {
        return static_cast<int64_t>(engine->engine.snapshot().durationSeconds * 1000.0);
    } catch (...) {
        return 0;
    }
}

uint64_t lyric_get_starvations(lyric_engine* engine) {
    if (engine == nullptr) {
        return 0;
    }
    try {
        return engine->engine.telemetry().engineStarvations;
    } catch (...) {
        return 0;
    }
}

const char* lyric_last_error(lyric_engine* engine) {
    return engine != nullptr ? engine->lastError.c_str() : "no engine";
}

void lyric_set_volume(lyric_engine* engine, float volume) {
    if (engine != nullptr) {
        try { engine->engine.setVolume(volume); } catch (...) {}
    }
}

}  // extern "C"
