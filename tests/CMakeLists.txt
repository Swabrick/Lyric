# Every test source file gets added to this one executable. As the project
# grows, this list mirrors src/'s folder structure (core/, video/, etc.)

add_executable(lyric_tests
    core/RingBufferTest.cpp
    core/EqualizerTest.cpp
    core/CrossfadeDspTest.cpp
    core/CrossfadeTimingTest.cpp
    core/LoudnessMeterTest.cpp
    core/Sha256Test.cpp
    core/TrackIdentityTest.cpp
    core/ShuffleDatabaseTest.cpp
    core/ShuffleEngineTest.cpp
    video/PlaybackStateStoreTest.cpp
    series/FilenameParserTest.cpp
    series/SeriesCatalogueTest.cpp
    series/QualityAnalyzerTest.cpp
    series/MediaProbeTest.cpp
    visual/KMeansTest.cpp
    visual/SpectrumAnalyzerTest.cpp
)

target_link_libraries(lyric_tests
    PRIVATE
        lyric_core
        lyric_video
        lyric_series
        lyric_visual
        GTest::gtest
        GTest::gtest_main
)

# NOTE: DLL deployment for this target is handled once, for all
# executables together, at the end of the root CMakeLists.txt - see
# cmake/CopyRuntimeDependencies.cmake for why it's done that way.

# Registers each TEST()/TEST_F() as its own CTest test, so `ctest` and
# VS Code's Test Explorer both see them individually instead of as one
# opaque "lyric_tests passed/failed" blob.
gtest_discover_tests(lyric_tests)
