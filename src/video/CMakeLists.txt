# lyric_video: Module 3's video playback pieces (libmpv wrapper, and
# eventually the series/subtitle-adjacent bits that belong with video
# rather than audio). Kept as its own library, separate from lyric_core,
# to mirror the handout's own module boundaries.

add_library(lyric_video STATIC
    MpvPlayer.cpp
)

target_include_directories(lyric_video
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(lyric_video
    PUBLIC
        PkgConfig::MPV
)
