# copy_runtime_dependencies_for_targets(<target1> [<target2> ...])
#
# After ALL given targets are built, resolves every DLL any of them
# depend on (by walking their import tables, restricted to
# C:/msys64/clang64/bin) and copies each one into the first target's
# output folder - since all our executables share one output folder,
# copying there once makes every target runnable.
#
# WHY A SINGLE COMBINED STEP (not one per target): doing this per-target
# let several targets' POST_BUILD copy steps race each other - they all
# write into the same shared output folder, and a multi-core build runs
# some of them in parallel, so one target's copy could be mid-write when
# another checked the folder, intermittently producing CMake's "Multiple
# conflicting paths found" error. Resolving every target together, in one
# custom target that only runs once ALL of them are built, removes the
# race entirely - there's nothing left to run concurrently.
function(copy_runtime_dependencies_for_targets)
    if(NOT ARGC)
        message(FATAL_ERROR "copy_runtime_dependencies_for_targets: no targets given")
    endif()

    set(targetFileExprs "")
    foreach(target IN LISTS ARGV)
        list(APPEND targetFileExprs "$<TARGET_FILE:${target}>")
    endforeach()
    list(JOIN targetFileExprs "|" targetFilesJoined)

    list(GET ARGV 0 firstTarget)
    if(NOT LYRIC_MSYS2_ROOT)
        set(LYRIC_MSYS2_ROOT "C:/msys64")  # the default install place (the cache variable is set in the top CMakeLists)
    endif()

    add_custom_target(copy_runtime_dlls ALL
        COMMAND ${CMAKE_COMMAND}
            "-DTARGET_EXES=${targetFilesJoined}"
            -DSEARCH_DIR=${LYRIC_MSYS2_ROOT}/clang64/bin
            "-DOUTPUT_DIR=$<TARGET_FILE_DIR:${firstTarget}>"
            -P ${CMAKE_SOURCE_DIR}/cmake/CopyRuntimeDependenciesScript.cmake
        DEPENDS ${ARGV}
        COMMENT "Copying runtime DLLs for: ${ARGV}"
        VERBATIM
    )
endfunction()
