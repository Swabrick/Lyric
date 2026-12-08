cmake_minimum_required(VERSION 3.28)
project(lyric_core_mobile LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

get_filename_component(LYRIC_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

set(LYRIC_NATIVE_ROOT "C:/dev/lyric-native" CACHE PATH "Folder holding native sources and built libraries")
set(LYRIC_SQLITE_DIR "${LYRIC_NATIVE_ROOT}/src/sqlite-amalgamation-3530400" CACHE PATH "SQLite amalgamation")
set(LYRIC_GTEST_DIR "${LYRIC_NATIVE_ROOT}/src/googletest-1.17.0" CACHE PATH "GoogleTest source")
set(LYRIC_FFMPEG_DIR "${LYRIC_NATIVE_ROOT}/out/ffmpeg-android-${ANDROID_ABI}" CACHE PATH "Built FFmpeg")

foreach(required "${LYRIC_SQLITE_DIR}/sqlite3.c" "${LYRIC_GTEST_DIR}/CMakeLists.txt" "${LYRIC_FFMPEG_DIR}/lib/libavcodec.a")
  if(NOT EXISTS "${required}")
    message(FATAL_ERROR "Missing required file: ${required}")
  endif()
endforeach()

# ---- SQLite (public domain), compiled from the amalgamation ----
add_library(lyric_sqlite STATIC "${LYRIC_SQLITE_DIR}/sqlite3.c")
target_include_directories(lyric_sqlite PUBLIC "${LYRIC_SQLITE_DIR}")
target_compile_definitions(lyric_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION)
target_compile_options(lyric_sqlite PRIVATE -w -O2)

# ---- FFmpeg (LGPL, decode only), prebuilt static libraries ----
add_library(lyric_ffmpeg INTERFACE)
target_include_directories(lyric_ffmpeg INTERFACE "${LYRIC_FFMPEG_DIR}/include")
target_link_libraries(lyric_ffmpeg INTERFACE
  "${LYRIC_FFMPEG_DIR}/lib/libavformat.a"
  "${LYRIC_FFMPEG_DIR}/lib/libavcodec.a"
  "${LYRIC_FFMPEG_DIR}/lib/libswresample.a"
  "${LYRIC_FFMPEG_DIR}/lib/libavutil.a"
  m)

# ---- The shared core: the desktop sources, minus what mobile does not build ----
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS "${LYRIC_ROOT}/src/core/*.cpp")
list(FILTER CORE_SOURCES EXCLUDE REGEX ".*/(HttpInputStream|StreamLink|VideoQueue)\\.cpp$")

set(MINIAUDIO_IMPL "${LYRIC_ROOT}/third_party/miniaudio/miniaudio_impl.cpp")
set_source_files_properties("${MINIAUDIO_IMPL}" PROPERTIES COMPILE_OPTIONS "-w")

add_library(lyric_core STATIC ${CORE_SOURCES} "${MINIAUDIO_IMPL}")
target_include_directories(lyric_core PUBLIC
  "${LYRIC_ROOT}/include"
  "${LYRIC_ROOT}/third_party/miniaudio")
target_compile_options(lyric_core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(lyric_core PUBLIC lyric_ffmpeg lyric_sqlite ${CMAKE_DL_LIBS} log)

# ---- GoogleTest ----
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
add_subdirectory("${LYRIC_GTEST_DIR}" gtest EXCLUDE_FROM_ALL)

# ---- On-device test program (pushed to the phone with adb) ----
file(GLOB CORE_TESTS CONFIGURE_DEPENDS "${LYRIC_ROOT}/tests/core/*Test.cpp")
list(FILTER CORE_TESTS EXCLUDE REGEX ".*/(HttpInputStream|StreamLink|VideoQueue|PluginLoader|PluginManager|AudioEngineDspControl)Test\\.cpp$")

add_executable(lyric_core_tests ${CORE_TESTS})
target_include_directories(lyric_core_tests PRIVATE "${LYRIC_ROOT}/tests")
target_link_libraries(lyric_core_tests PRIVATE lyric_core gtest gtest_main)
target_link_options(lyric_core_tests PRIVATE -Wl,-z,max-page-size=16384)

# ---- Command-line player for trying the engine on a phone ----
add_executable(lyric_play tools/lyric_play.cpp)
target_link_libraries(lyric_play PRIVATE lyric_core)
target_link_options(lyric_play PRIVATE -Wl,-z,max-page-size=16384)

# ---- The shared library the app loads: the C interface over the engine ----
add_library(lyric_engine SHARED src/lyric_c.cpp src/lyric_jni.cpp src/library_scan.cpp src/library_sync.cpp src/backup.cpp src/library_rpc.cpp src/sound_rpc.cpp src/queue_controller.cpp)
target_include_directories(lyric_engine PUBLIC "${CMAKE_CURRENT_LIST_DIR}/include")
target_link_libraries(lyric_engine PRIVATE lyric_core)
target_compile_options(lyric_engine PRIVATE -fvisibility=hidden -Wall -Wextra -Wpedantic)
target_link_options(lyric_engine PRIVATE -Wl,-z,max-page-size=16384 -Wl,--exclude-libs,ALL)

# ---- Tests of the mobile layer (queue controller), pushed to the phone like lyric_core_tests ----
add_executable(lyric_mobile_tests tests/queue_controller_test.cpp tests/library_rpc_test.cpp tests/sound_rpc_test.cpp tests/library_sync_test.cpp tests/backup_test.cpp tests/taste_test.cpp src/queue_controller.cpp src/library_rpc.cpp src/library_sync.cpp src/backup.cpp src/sound_rpc.cpp)
target_include_directories(lyric_mobile_tests PRIVATE src)
target_link_libraries(lyric_mobile_tests PRIVATE lyric_core gtest gtest_main)
target_link_options(lyric_mobile_tests PRIVATE -Wl,-z,max-page-size=16384)
