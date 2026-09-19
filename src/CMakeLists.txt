# This is a smoke-test executable for now - just enough to prove Qt6 links
# and runs correctly. Real module sources (core/, video/, catalog/, ui/,
# platform/) get added to this target as we build them out.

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

# NOTE: we are NOT setting WIN32_EXECUTABLE here yet, so a console window
# stays open alongside the app - useful for seeing std::cerr/qDebug output
# while we're still building things out. We'll turn this into a proper
# windowed app (no console) once logging is routed somewhere else.
