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

target_include_directories(lyric
    PRIVATE
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(lyric
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
)

# NOTE: DLL deployment for this target is handled once, for all
# executables together, at the end of the root CMakeLists.txt - see
# cmake/CopyRuntimeDependencies.cmake for why it's done that way.

# NOTE: we are NOT setting WIN32_EXECUTABLE here yet, so a console window
# stays open alongside the app - useful for seeing std::cerr/qDebug output
# while we're still building things out. We'll turn this into a proper
# windowed app (no console) once logging is routed somewhere else.
