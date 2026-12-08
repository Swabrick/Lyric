# Every test source file gets added to this one executable. As the project
# grows, this list mirrors src/'s folder structure (core/, video/, etc.)

add_executable(lyric_tests
    core/RingBufferTest.cpp
    core/RingBufferBulkTest.cpp
    core/RecentListTest.cpp
    core/VideoQueueTest.cpp
    core/CrossfadeIntelligenceTest.cpp
    core/AnalysisStoreTest.cpp
    core/AnalysisPoolTest.cpp
    core/PhraseAnalysisTest.cpp
    core/AudioEngineIntelligentTransitionTest.cpp
    core/AudioEngineTransitionSmoothnessTest.cpp
    core/SoundDspTest.cpp
    core/LoudnessAnalysisTest.cpp
    core/AudioDeviceTest.cpp
    core/AudioEngineSoundTest.cpp
    core/EqualizerTest.cpp
    core/CrossfadeDspTest.cpp
    core/CrossfadeTimingTest.cpp
    core/LoudnessMeterTest.cpp
    core/InputStreamTest.cpp
    core/PluginLoaderTest.cpp
    core/TempoAnalyzerTest.cpp
    core/KeyAnalyzerTest.cpp
    core/TrackAnalyzerTest.cpp
    core/TransitionPlannerTest.cpp
    core/TrackAnalysisCacheTest.cpp
    core/AudioEngineTest.cpp
    core/AudioEngineTransportTest.cpp
    core/AudioDecoderSeekTest.cpp
    core/LyricsTest.cpp
    core/EnergyTest.cpp
    core/MediaMetadataTest.cpp
    core/LibraryTest.cpp
    core/EqualizerLowSampleRateTest.cpp
    core/Sha256Test.cpp
    core/TrackIdentityTest.cpp
    core/LocalBrowseTest.cpp
    core/ShuffleDatabaseTest.cpp
    core/ShuffleEngineTest.cpp
    core/ContextDeckTest.cpp
    core/QueueFeederTest.cpp
    core/QueueFeederDedupeTest.cpp
    core/QueueFeederRewindTest.cpp
    core/PlayHistoryTest.cpp
    core/MoodClassifierTest.cpp
    core/ListeningLogTest.cpp
    core/DiscoverPlannerTest.cpp
    core/VariableSpeedReaderTest.cpp
    core/TransitionPlannerTempoTest.cpp
    core/SimilarityRankerTest.cpp
    core/SettingsStoreTest.cpp
    core/IdleTimerTest.cpp
    core/AudioEngineQueueEditTest.cpp
    core/AudioEngineDspControlTest.cpp
    core/AudioEngineGaplessMonoTest.cpp
    core/AudioEngineTempoSyncTest.cpp
    core/AudioFormatNormalizationTest.cpp
    core/LibraryScannerSafetyTest.cpp
    core/SqliteTransactionTest.cpp
    core/PluginManagerTest.cpp
    core/InputStreamRegistryTest.cpp
    core/HttpInputStreamTest.cpp
    core/StreamLinkTest.cpp
    core/FeedMixTest.cpp
    core/SkipRegionsTest.cpp
    core/PulseIdentityTest.cpp
    core/PulseEngineTest.cpp
    video/PlaybackStateStoreTest.cpp
    video/VideoSessionTest.cpp
    video/MpvStreamsTest.cpp
    video/OverlayVisibilityTest.cpp
    series/FilenameParserTest.cpp
    series/SeriesCatalogueTest.cpp
    series/QualityAnalyzerTest.cpp
    series/MediaProbeTest.cpp
    series/SeriesLibraryTest.cpp
    visual/KMeansTest.cpp
    visual/SpectrumAnalyzerTest.cpp
    visual/BarResamplerTest.cpp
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

# Lets tests write `#include "support/WavWriter.hpp"`.
target_include_directories(lyric_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ---- Example plugins used by PluginLoaderTest ----
# Two shared libraries built from the same source: a normal one, and one
# that lies about its API version so the host's version check can be tested.
lyric_enable_warnings(lyric_tests)

add_library(lyric_test_plugin MODULE plugin/TestGainPlugin.cpp)
add_library(lyric_test_plugin_badversion MODULE plugin/TestGainPlugin.cpp)
lyric_enable_warnings(lyric_test_plugin)
lyric_enable_warnings(lyric_test_plugin_badversion)
target_compile_definitions(lyric_test_plugin_badversion PRIVATE LYRIC_TEST_PLUGIN_BAD_VERSION)
# They get their OWN output folder, not bin/: the DLL-deployment step at the
# end of the root CMakeLists.txt deletes every *.dll in bin/ before copying
# the runtime DLLs back in (to clear out stale ones), which would delete the
# plugins too. A loaded plugin still finds libc++ etc. in bin/ because
# Windows searches the host executable's folder for a DLL's dependencies.
foreach(plugin_target lyric_test_plugin lyric_test_plugin_badversion)
    target_include_directories(${plugin_target} PRIVATE ${CMAKE_SOURCE_DIR}/include)
    set_target_properties(${plugin_target} PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/test_plugins"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/test_plugins"
    )
endforeach()
add_dependencies(lyric_tests lyric_test_plugin lyric_test_plugin_badversion)

# Tell the tests where the plugins (and a text file that is NOT a plugin) are.
target_compile_definitions(lyric_tests PRIVATE
    LYRIC_TEST_PLUGIN_PATH="$<TARGET_FILE:lyric_test_plugin>"
    LYRIC_TEST_PLUGIN_BAD_VERSION_PATH="$<TARGET_FILE:lyric_test_plugin_badversion>"
    LYRIC_TEST_NOT_A_PLUGIN_PATH="${CMAKE_CURRENT_SOURCE_DIR}/plugin/not_a_plugin.txt"
)

# NOTE: DLL deployment for this target is handled once, for all
# executables together, at the end of the root CMakeLists.txt - see
# cmake/CopyRuntimeDependencies.cmake for why it's done that way.

# Registers each TEST()/TEST_F() as its own CTest test, so `ctest` and
# VS Code's Test Explorer both see them individually instead of as one
# opaque "lyric_tests passed/failed" blob.
# PRE_TEST: the test list is read when ctest runs, not at the end of the build.
# The default (run lyric_tests.exe after linking, 5 s limit) fails the BUILD if
# the first launch of the freshly linked exe is slow - it loads the FFmpeg and
# mpv DLLs, and a busy parallel build or a virus scanner can easily take >5 s.
gtest_discover_tests(lyric_tests
    DISCOVERY_MODE PRE_TEST
    DISCOVERY_TIMEOUT 120
)
