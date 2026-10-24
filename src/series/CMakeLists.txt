# lyric_series: Module 4 - filename parsing, show/season/episode
# cataloguing, gap detection, and container-metadata quality checks.

add_library(lyric_series STATIC
    FilenameParser.cpp
    SeriesCatalogue.cpp
    MediaProbe.cpp
    QualityAnalyzer.cpp
    SeriesLibrary.cpp
)

lyric_enable_warnings(lyric_series)

target_include_directories(lyric_series
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

# FFmpeg is only used inside MediaProbe.cpp (no FFmpeg types appear in our
# public headers), so it stays a PRIVATE dependency.
target_link_libraries(lyric_series
    PRIVATE
        PkgConfig::AVFORMAT
        PkgConfig::AVCODEC
        PkgConfig::AVUTIL
)
