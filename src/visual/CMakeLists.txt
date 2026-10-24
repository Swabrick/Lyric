# lyric_visual: the non-Qt logic behind Module 5 - album-art palette
# extraction (K-Means) and the FFT spectrum analyser for the idle canvas.
# Kept free of Qt so it is fast to build and fully unit-testable.

add_library(lyric_visual STATIC
    KMeans.cpp
    SpectrumAnalyzer.cpp
    BarResampler.cpp
)

lyric_enable_warnings(lyric_visual)

target_include_directories(lyric_visual
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

# FFTW only appears inside SpectrumAnalyzer.cpp, so it stays PRIVATE.
target_link_libraries(lyric_visual
    PRIVATE
        PkgConfig::FFTW3
)
