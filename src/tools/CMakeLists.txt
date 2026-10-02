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

copy_runtime_dependencies(lyric_audio_smoketest)
