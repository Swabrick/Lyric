# lyric_core: the reusable engine pieces (decode, DSP, output, shuffle,
# etc.) - linked by the main app, the test suite, and any throwaway
# command-line smoke tests, so none of them duplicate this logic.

add_library(lyric_core STATIC
    AudioDecoder.cpp
    AudioOutput.cpp
    Equalizer.cpp
    BS2B.cpp
    Crossfader.cpp
    LoudnessMeter.cpp
    InputStreams.cpp
    PluginLoader.cpp
    Fft.cpp
    TempoAnalyzer.cpp
    KeyAnalyzer.cpp
    Energy.cpp
    Lyrics.cpp
    LibraryDatabase.cpp
    LibraryScanner.cpp
    TextFold.cpp
    MediaMetadata.cpp
    TrackAnalyzer.cpp
    TrackAnalysisCache.cpp
    TransitionPlanner.cpp
    SkipRegions.cpp
    RecordingIdentity.cpp
    DuplicateResolver.cpp
    TrackFeatureSet.cpp
    TasteProfile.cpp
    RecommendationRanker.cpp
    RadioPlanner.cpp
    PlaylistGenerator.cpp
    PulseStore.cpp
    AudioEngine.cpp
    Sha256.cpp
    TrackIdentity.cpp
    LocalBrowse.cpp
    ShuffleDatabase.cpp
    ShuffleEngine.cpp
    ContextDeck.cpp
    PluginManager.cpp
    InputStreamRegistry.cpp
    HttpInputStream.cpp
    StreamLink.cpp
    QueueFeeder.cpp
    PlayHistory.cpp
    MoodClassifier.cpp
    ListeningLog.cpp
    DiscoverPlanner.cpp
    SimilarityRanker.cpp
    SettingsStore.cpp
    ${CMAKE_SOURCE_DIR}/third_party/miniaudio/miniaudio_impl.cpp
)

# miniaudio is third-party code: it keeps its own warnings to itself.
if(MSVC)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/third_party/miniaudio/miniaudio_impl.cpp PROPERTIES COMPILE_OPTIONS "/W0")
else()
    set_source_files_properties(${CMAKE_SOURCE_DIR}/third_party/miniaudio/miniaudio_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")
endif()

lyric_enable_warnings(lyric_core)

target_include_directories(lyric_core
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/third_party/miniaudio
)

target_link_libraries(lyric_core
    PUBLIC
        PkgConfig::AVCODEC
        PkgConfig::AVFORMAT
        PkgConfig::AVUTIL
        PkgConfig::SWRESAMPLE
        SQLite::SQLite3
        ${CMAKE_DL_LIBS}   # dlopen() on Linux; empty on Windows
)

# miniaudio talks to WASAPI directly, but on some MinGW/Clang setups still
# needs these two system libraries linked explicitly.
if(WIN32)
    target_link_libraries(lyric_core PUBLIC ole32 winmm)
endif()
