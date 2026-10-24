# Warning policy (handout section 5): the code base builds with zero warnings under
# -Wall -Wextra -Wpedantic (GCC/Clang) or /W4 (MSVC).
#
#   lyric_enable_warnings(<target>)
#
# is applied to every first-party target. Third-party code (miniaudio) is not ours
# to fix, so it is compiled by a target that does not call this function.
# Set -DLYRIC_WARNINGS_AS_ERRORS=ON (e.g. in CI) to turn any new warning into a failure.
option(LYRIC_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

function(lyric_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 $<$<BOOL:${LYRIC_WARNINGS_AS_ERRORS}>:/WX>)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic
            $<$<BOOL:${LYRIC_WARNINGS_AS_ERRORS}>:-Werror>)
    endif()
endfunction()
