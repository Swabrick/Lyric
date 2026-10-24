# Sandbox-only harnesses that run the REAL Qt UI + controllers + engine (not part of the product build).
#   cmake -S tools/sandbox/ui -B /tmp/ui_<name> -G Ninja -DHARNESS=<name>
# <name> is one of: np_shot np_interact lib_shot lib_interact
# Needs LYRIC_SRC=<path to the project root> in the environment.
cmake_minimum_required(VERSION 3.22)
project(LyricSandboxUi LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(L $ENV{LYRIC_SRC})
if(NOT L)
  message(FATAL_ERROR "Set the LYRIC_SRC environment variable to the project root")
endif()
set(HARNESS "np_shot" CACHE STRING "which harness to build")

find_package(PkgConfig REQUIRED)
find_package(SQLite3 REQUIRED)
pkg_check_modules(FF REQUIRED IMPORTED_TARGET libavcodec libavformat libavutil libswresample fftw3)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Qml Quick Test OPTIONAL_COMPONENTS DBus)
qt_standard_project_setup()

# The engine libraries, compiled straight from the project sources.
file(GLOB CORE ${L}/src/core/*.cpp)
file(GLOB VIS ${L}/src/visual/*.cpp)
add_library(lyric_core STATIC ${CORE} ${L}/third_party/miniaudio/miniaudio_impl.cpp)
target_include_directories(lyric_core PUBLIC ${L}/include ${L}/third_party/miniaudio)
target_link_libraries(lyric_core PUBLIC PkgConfig::FF SQLite::SQLite3 ${CMAKE_DL_LIBS} pthread)
add_library(lyric_visual STATIC ${VIS})
target_link_libraries(lyric_visual PUBLIC lyric_core)
file(GLOB SER ${L}/src/series/*.cpp)
add_library(lyric_series STATIC ${SER})
target_link_libraries(lyric_series PUBLIC lyric_core)
file(GLOB VID ${L}/src/video/*.cpp)
add_library(lyric_video STATIC ${VID})
target_include_directories(lyric_video PUBLIC ${L}/include)
target_link_libraries(lyric_video PUBLIC PkgConfig::MPV SQLite::SQLite3)

# The harness is the executable; the real QML module (src/ui) is compiled into it.
qt_add_executable(lyric ${CMAKE_CURRENT_SOURCE_DIR}/${HARNESS}.cpp)
target_include_directories(lyric PRIVATE ${L}/tests ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(lyric PRIVATE Qt6::Core Qt6::Gui Qt6::Quick Qt6::Test lyric_core lyric_visual lyric_series lyric_video)
include(${L}/src/ui/UiModule.cmake)
