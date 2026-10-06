# Throwaway command-line smoke tests for verifying engine pieces in
# isolation without the full Qt UI running. Not shipped in the final app -
# just development scaffolding to prove each piece works before it's wired
# into the real UI.

add_executable(lyric_audio_smoketest
    audio_smoketest.cpp
)

target_link_libraries(lyric_audio_smoketest
    PRIVATE
        lyric_core
)

add_executable(lyric_video_smoketest
    video_smoketest.cpp
)

target_link_libraries(lyric_video_smoketest
    PRIVATE
        lyric_video
)

add_executable(lyric_series_smoketest
    series_smoketest.cpp
)

target_link_libraries(lyric_series_smoketest
    PRIVATE
        lyric_series
)

# NOTE: DLL deployment for these targets is handled once, for all
# executables together, at the end of the root CMakeLists.txt - see
# cmake/CopyRuntimeDependencies.cmake for why it's done that way.
