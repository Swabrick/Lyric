# Every test source file gets added to this one executable. As the project
# grows, this list mirrors src/'s folder structure (core/, video/, etc.)

add_executable(lyric_tests
    core/RingBufferTest.cpp
)

target_include_directories(lyric_tests
    PRIVATE
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(lyric_tests
    PRIVATE
        GTest::gtest
        GTest::gtest_main
)

# Registers each TEST()/TEST_F() as its own CTest test, so `ctest` and
# VS Code's Test Explorer both see them individually instead of as one
# opaque "lyric_tests passed/failed" blob.
gtest_discover_tests(lyric_tests)
