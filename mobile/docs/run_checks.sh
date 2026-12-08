#!/bin/bash
# Runs every check Claude can run without a phone. After sandbox_setup.sh:
#   REPO=/path/to/unzipped/Lyric bash mobile/docs/run_checks.sh
# Prints one line per stage. Expected at the end of chat 4: 176 C++ tests, TSAN clean (114 mobile tests),
# 115 Dart checks, 0 analyzer errors or warnings (the "issues found" count is only the material.dart deprecation note).
TOOLS=${TOOLS:-/home/claude/tools}
R=${REPO:?set REPO to the unzipped Lyric repo}
B=$TOOLS/build
GT=$TOOLS/gt/googletest-1.17.0/googletest
export PATH=$PATH:$TOOLS/mamba/envs/dart/bin
INC="-I$R/include -I$R/tests -I$R/mobile/core/src -I$TOOLS/sqlite/package/deps/sqlite3 -I$GT/include"
CORE="$R/src/core/ContextDeck.cpp $R/src/core/QueueFeeder.cpp $R/src/core/PlayHistory.cpp $R/src/core/LibraryDatabase.cpp $R/src/core/TextFold.cpp $R/src/core/Lyrics.cpp"
MOBILE="$R/mobile/core/src/queue_controller.cpp $R/mobile/core/src/library_rpc.cpp $R/mobile/core/src/library_sync.cpp $R/mobile/core/src/backup.cpp $R/mobile/core/src/sound_rpc.cpp"
MTESTS="$R/mobile/core/tests/queue_controller_test.cpp $R/mobile/core/tests/library_rpc_test.cpp $R/mobile/core/tests/sound_rpc_test.cpp $R/mobile/core/tests/library_sync_test.cpp $R/mobile/core/tests/backup_test.cpp $R/mobile/core/tests/taste_test.cpp"
DTESTS="$R/tests/core/QueueFeederTest.cpp $R/tests/core/QueueFeederDedupeTest.cpp $R/tests/core/QueueFeederRewindTest.cpp $R/tests/core/ContextDeckTest.cpp $R/tests/core/PlayHistoryTest.cpp"
cd "$B"

echo "== C++: mobile tests plus the desktop queue tests it builds on"
g++ -std=c++23 -O1 -g -w $INC $CORE $MOBILE $DTESTS $MTESTS sqlite3.o gtest-all.o gtest_main.o -lpthread -ldl -o all_tests \
  && ./all_tests 2>&1 | tail -2

echo "== C++ ThreadSanitizer (mobile tests)"
g++ -std=c++23 -O1 -g -fsanitize=thread -w $INC -I$GT $CORE $MOBILE $MTESTS $GT/src/gtest-all.cc $GT/src/gtest_main.cc sqlite3.o -lpthread -ldl -o tsan_tests \
  && ./tsan_tests 2>&1 | grep -E "WARNING|PASSED|FAILED" | head -3

echo "== C++ desktop LibraryTest (shared LibraryDatabase). One failure is expected: PathUtilTest...NonAscii needs the real tag reader"
g++ -std=c++23 -O1 -w $INC $R/src/core/LibraryDatabase.cpp $R/src/core/TextFold.cpp $R/src/core/LibraryScanner.cpp rm_stub.cpp $R/tests/core/LibraryTest.cpp sqlite3.o gtest-all.o gtest_main.o -lpthread -ldl -o libdb_tests \
  && ./libdb_tests --gtest_filter='-*Scanner*' 2>&1 | tail -3

echo "== C layer compiles against the real headers (no linking: FFmpeg is not here)"
g++ -std=c++23 -fsyntax-only -Wall -Wextra -I$R/include -I$R/mobile/core/include -I$R/mobile/core/src -I$R/third_party/miniaudio $R/mobile/core/src/lyric_c.cpp $R/mobile/core/src/library_scan.cpp 2>&1 | head -5

echo "== Dart logic checks (3 runs, they must all say OK)"
cd "$R/mobile/app" && for i in 1 2 3; do dart run tool/core_checks.dart 2>&1 | tail -1; done

echo "== Flutter analysis against the real framework (errors and warnings must be 0)"
REPO=$R bash "$TOOLS/an.sh" lib | tail -1
cd "$TOOLS/fw/proj" && echo "errors+warnings: $(dart analyze lib 2>&1 | grep -cE '^\s+(error|warning)')"
