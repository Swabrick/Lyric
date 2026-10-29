# This started as a smoke-test executable for Qt6 alone. It's still that,
# plus now pulls in the reusable engine libraries (core/, video/) and
# throwaway command-line test harnesses (tools/). Real module sources get
# added to the `lyric` target itself as the UI grows to actually use them.

add_subdirectory(core)
add_subdirectory(video)
add_subdirectory(series)
add_subdirectory(visual)
add_subdirectory(tools)

qt_add_executable(lyric
    main.cpp
)
lyric_enable_warnings(lyric)

target_include_directories(lyric
    PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/assets/icon   # where lyric.rc finds lyric.ico
)

# The application icon inside lyric.exe (what Explorer and the taskbar show).
# Compiling a Windows resource needs an RC compiler (windres / llvm-rc); if the
# toolchain has none the build still works - the running window's icon comes
# from the Qt resource set in main.cpp - and only the .exe's file icon is missing.
if(WIN32)
    include(CheckLanguage)
    check_language(RC)
    if(CMAKE_RC_COMPILER)
        enable_language(RC)
        target_sources(lyric PRIVATE ${CMAKE_SOURCE_DIR}/assets/lyric.rc)
    else()
        message(STATUS "No resource compiler found: lyric.exe will have no embedded icon")
    endif()
endif()

target_link_libraries(lyric
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        lyric_core
        lyric_visual
        lyric_video
        lyric_series
)

# Where Qt's QML modules and plugins live, so main.cpp can find them even
# though the runtime-DLL copy step only copies DLLs (see main.cpp).
if(DEFINED QT6_INSTALL_PREFIX AND DEFINED QT6_INSTALL_QML)
    target_compile_definitions(lyric PRIVATE
        LYRIC_QT_QML_DIR="${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}")
endif()
if(DEFINED QT6_INSTALL_PREFIX AND DEFINED QT6_INSTALL_PLUGINS)
    target_compile_definitions(lyric PRIVATE
        LYRIC_QT_PLUGIN_DIR="${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}")
endif()

# The user interface (QML module "Lyric.UI"). include(), not add_subdirectory():
# see the note at the top of ui/UiModule.cmake.
include(ui/UiModule.cmake)

# NOTE: DLL deployment for this target is handled once, for all
# executables together, at the end of the root CMakeLists.txt - see
# cmake/CopyRuntimeDependencies.cmake for why it's done that way.

# On Windows lyric.exe is a GUI program: double-clicking it opens only the Lyric
# window, no console. Started from a terminal it still prints there (main.cpp
# attaches to the parent console). For a developer build that always shows a
# console of its own, configure with  -DLYRIC_CONSOLE_WINDOW=ON.
option(LYRIC_CONSOLE_WINDOW "Windows: give lyric.exe its own console window" OFF)
if(WIN32 AND NOT LYRIC_CONSOLE_WINDOW)
    set_target_properties(lyric PROPERTIES WIN32_EXECUTABLE ON)
endif()
