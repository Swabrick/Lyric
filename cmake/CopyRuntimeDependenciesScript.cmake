# Invoked as `cmake -P CopyRuntimeDependenciesScript.cmake` from the
# `copy_runtime_dlls` custom target (see CopyRuntimeDependencies.cmake)
# with TARGET_EXES (a "|"-joined list), SEARCH_DIR and OUTPUT_DIR passed
# in via -D. Not meant to be included or run directly.

if(POLICY CMP0207) # newer than the declared minimum CMake, so only set where it exists
    cmake_policy(SET CMP0207 NEW) # silences a harmless path-normalization dev warning
endif()

string(REPLACE "|" ";" targetExeList "${TARGET_EXES}")

file(GLOB existingDlls "${OUTPUT_DIR}/*.dll")
if(existingDlls)
    file(REMOVE ${existingDlls})
endif()

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${targetExeList}
    RESOLVED_DEPENDENCIES_VAR resolvedDeps
    UNRESOLVED_DEPENDENCIES_VAR unresolvedDeps
    DIRECTORIES ${SEARCH_DIR}
    PRE_EXCLUDE_REGEXES "api-ms-" "ext-ms-"
    POST_EXCLUDE_REGEXES ".*[Ss]ystem32.*"
)

foreach(dep ${resolvedDeps})
    file(COPY ${dep} DESTINATION ${OUTPUT_DIR})
endforeach()

if(unresolvedDeps)
    message(WARNING "CopyRuntimeDependencies: could not resolve: ${unresolvedDeps}")
endif()
