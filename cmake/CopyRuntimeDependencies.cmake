# copy_runtime_dependencies(<target>)
#
# After <target> is built, resolves every DLL it actually depends on (by
# walking its import table, restricted to C:/msys64/clang64/bin) and
# copies each one into the same folder as the .exe.
#
# WHY THIS EXISTS: Windows always checks an executable's own folder for
# DLLs before it checks PATH. This machine has two MSYS2 environments
# (ucrt64 and clang64) both on PATH, and ucrt64 wins the search order,
# handing our clang64-built executables incompatible DLLs and crashing
# them before main() even runs. Copying the correct DLLs next to each
# .exe makes PATH order irrelevant. This also isn't just a workaround -
# a real Windows release build has to ship its DLLs alongside the .exe
# anyway, so this is doing real, necessary work either way.
function(copy_runtime_dependencies target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DTARGET_EXE=$<TARGET_FILE:${target}>
            -DSEARCH_DIR=C:/msys64/clang64/bin
            -DOUTPUT_DIR=$<TARGET_FILE_DIR:${target}>
            -P ${CMAKE_SOURCE_DIR}/cmake/CopyRuntimeDependenciesScript.cmake
        COMMENT "Copying runtime DLLs for ${target}"
        VERBATIM
    )
endfunction()
