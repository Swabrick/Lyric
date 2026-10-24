# lyric_video: Module 3's video playback pieces (libmpv wrapper, crash-
# recovery resume state). Kept as its own library, separate from
# lyric_core, to mirror the handout's own module boundaries.

add_library(lyric_video STATIC
    MpvPlayer.cpp
    PlaybackStateStore.cpp
    VideoSession.cpp
)

lyric_enable_warnings(lyric_video)

target_include_directories(lyric_video
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(lyric_video
    PUBLIC
        PkgConfig::MPV
        SQLite::SQLite3
)
