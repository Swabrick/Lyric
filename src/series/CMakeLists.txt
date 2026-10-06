# lyric_series: Module 4 - filename parsing, show/season/episode
# cataloguing, gap detection. Pure logic, no FFmpeg/mpv dependency yet
# (container-metadata quality checks arrive in the next batch).

add_library(lyric_series STATIC
    FilenameParser.cpp
    SeriesCatalogue.cpp
)

target_include_directories(lyric_series
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)
