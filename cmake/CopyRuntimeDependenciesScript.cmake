# Invoked as `cmake -P CopyRuntimeDependenciesScript.cmake` from a POST_BUILD
# step (see CopyRuntimeDependencies.cmake) with TARGET_EXE, SEARCH_DIR and
# OUTPUT_DIR passed in via -D. Not meant to be included or run directly.

# All three of our executables share one output folder (bin/). Once the
# first one copies, say, libc++.dll into bin/, the NEXT target's dependency
# resolution sees two candidates for that same DLL name - the copy that's
# now sitting in its own output folder, and the original in SEARCH_DIR -
# and refuses to guess which is "correct" (even though they're identical
# files), failing with "Multiple conflicting paths found". Wiping any DLLs
# we previously placed here before each resolve guarantees there's only
# ever one candidate per name, every time this runs.
file(GLOB existingDlls "${OUTPUT_DIR}/*.dll")
if(existingDlls)
    file(REMOVE ${existingDlls})
endif()

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${TARGET_EXE}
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
