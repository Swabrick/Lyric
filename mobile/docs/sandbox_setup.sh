#!/bin/bash
# Rebuilds Claude's verification toolkit in a fresh sandbox (about 5 minutes). Used in chats 3 to 5; it is what let
# Claude run the C++ tests, the Dart logic checks and a REAL Flutter analysis without a phone or a Flutter install.
#
#   bash mobile/docs/sandbox_setup.sh            (run once per chat, from anywhere; needs network to github, npm, conda)
#
# Afterwards (REPO = the unzipped Lyric repo, mobile/ included):
#   C++ tests : see section "How Claude verifies" in HANDOFF.md (g++ lines against $TOOLS/build/*.o)
#   Dart logic: cd $REPO/mobile/app && PATH=$PATH:$TOOLS/mamba/envs/dart/bin dart run tool/core_checks.dart
#   Flutter   : REPO=$REPO bash $TOOLS/an.sh lib        (analyzes a copy of mobile/app/lib against the real framework)
set -e
TOOLS=${TOOLS:-/home/claude/tools}
mkdir -p "$TOOLS" && cd "$TOOLS"

echo "== 1/4 SQLite (real amalgamation from the better-sqlite3 npm package) and GoogleTest 1.17.0"
mkdir -p sqlite && (cd sqlite && npm pack better-sqlite3 >/dev/null 2>&1 && tar xzf better-sqlite3-*.tgz)
curl -sL -o gtest.tgz https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
mkdir -p gt && tar xzf gtest.tgz -C gt
mkdir -p build && cd build
GT=../gt/googletest-1.17.0/googletest
gcc -O1 -w -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION -c ../sqlite/package/deps/sqlite3/sqlite3.c -o sqlite3.o
g++ -std=c++20 -O1 -w -I$GT/include -I$GT -c $GT/src/gtest-all.cc -o gtest-all.o
g++ -std=c++20 -O1 -w -I$GT/include -I$GT -c $GT/src/gtest_main.cc -o gtest_main.o
# a stand-in for the FFmpeg tag reader, so the desktop LibraryTest suite can be linked (scanner tests need real tags)
cat > rm_stub.cpp <<'EOS'
#include "Lyric/core/MediaMetadata.hpp"
namespace lyric::core { std::optional<TrackMetadata> readMetadata(const std::string&) { return std::nullopt; } }
EOS
cd "$TOOLS"

echo "== 2/4 Dart SDK (conda-forge) via micromamba"
curl -sL -o mm.tar.bz2 https://conda.anaconda.org/conda-forge/linux-64/micromamba-2.0.5-0.tar.bz2
mkdir -p mm && tar -xjf mm.tar.bz2 -C mm bin/micromamba
export MAMBA_ROOT_PREFIX="$TOOLS/mamba"
./mm/bin/micromamba create -y -q -n dart -c conda-forge dart-sdk
DART_ENV="$TOOLS/mamba/envs/dart"
# the analyzer crashes without this file (the conda package does not ship it)
"$DART_ENV/bin/dart" --version 2>&1 | grep -o '[0-9]*\.[0-9]*\.[0-9]*' | head -1 > "$DART_ENV/version"

echo "== 3/4 Flutter framework sources (pub.dev and Google storage are NOT reachable, GitHub is)"
mkdir -p fw && cd fw
git clone --depth 1 --filter=blob:none --sparse https://github.com/flutter/flutter.git flutter
(cd flutter && git sparse-checkout set packages/flutter engine/src/flutter/lib/ui engine/src/flutter/sky/packages/sky_engine bin/internal)
git clone --depth 1 https://github.com/google/vector_math.dart.git vector_math
git clone --depth 1 https://github.com/dart-lang/core.git core
git clone --depth 1 --filter=blob:none --sparse https://github.com/dart-lang/sdk.git sdk
(cd sdk && git sparse-checkout set pkg/meta)
git clone --depth 1 https://github.com/material-foundation/material-color-utilities.git mcu

echo "== 4/4 stand-ins for packages that cannot be downloaded, and the package config"
mkdir -p stubs/listen/lib stubs/sky_engine/lib /tmp/stubs/ffi/lib
# package:listen (ChangeNotifier and friends moved there in recent Flutter): API shape only
printf 'name: listen\nenvironment:\n  sdk: ^3.0.0\n' > stubs/listen/pubspec.yaml
cat > stubs/listen/lib/listen.dart <<'EOS'
import 'package:meta/meta.dart';
export 'package:meta/meta.dart';
typedef VoidCallback = void Function();
abstract class Listenable {
  const Listenable();
  factory Listenable.merge(Iterable<Listenable?> listenables) = _MergingListenable;
  void addListener(VoidCallback listener);
  void removeListener(VoidCallback listener);
}
class _MergingListenable extends Listenable {
  _MergingListenable(this._children);
  final Iterable<Listenable?> _children;
  @override void addListener(VoidCallback listener) {}
  @override void removeListener(VoidCallback listener) {}
}
abstract class ValueListenable<T> extends Listenable { const ValueListenable(); T get value; }
mixin class ChangeNotifier implements Listenable {
  bool get hasListeners => false;
  @override void addListener(VoidCallback listener) {}
  @override void removeListener(VoidCallback listener) {}
  @mustCallSuper void dispose() {}
  @protected @visibleForTesting void notifyListeners() {}
}
class ValueNotifier<T> extends ChangeNotifier implements ValueListenable<T> {
  ValueNotifier(this._value);
  T _value;
  @override T get value => _value;
  set value(T v) { _value = v; notifyListeners(); }
}
EOS
# package:ffi (the app uses Utf8, malloc, toNativeUtf8, toDartString)
printf 'name: ffi\nenvironment:\n  sdk: ^3.0.0\n' > /tmp/stubs/ffi/pubspec.yaml
cat > /tmp/stubs/ffi/lib/ffi.dart <<'EOS'
import 'dart:ffi';
final class Utf8 extends Opaque {}
extension StringUtf8Pointer on String { Pointer<Utf8> toNativeUtf8() => throw UnimplementedError(); }
extension Utf8Pointer on Pointer<Utf8> { String toDartString() => ''; }
class _Alloc { void free(Pointer<NativeType> p) {} }
final malloc = _Alloc();
EOS
# dart:ui comes from the engine sources through an "embedder" map; it must also map every SDK library
printf 'name: sky_engine\nenvironment:\n  sdk: ^3.0.0\n' > stubs/sky_engine/pubspec.yaml
ln -sfn "$TOOLS/fw/flutter/engine/src/flutter/lib/ui" stubs/sky_engine/lib/ui
python3 - "$DART_ENV" "$TOOLS/fw/stubs/sky_engine/lib/_embedder.yaml" <<'EOS'
import os, sys
env, out = sys.argv[1], sys.argv[2]
lib = env + "/lib"
libs = {"async":"async/async.dart","collection":"collection/collection.dart","convert":"convert/convert.dart",
        "core":"core/core.dart","developer":"developer/developer.dart","ffi":"ffi/ffi.dart","io":"io/io.dart",
        "isolate":"isolate/isolate.dart","math":"math/math.dart","typed_data":"typed_data/typed_data.dart",
        "_internal":"internal/internal.dart"}
lines = ["embedded_libs:"]
for k, v in libs.items():
    if os.path.exists(lib + "/" + v):
        lines.append('  "dart:%s": "%s/%s"' % (k, lib, v))
lines.append('  "dart:ui": "ui/ui.dart"')
open(out, "w").write("\n".join(lines) + "\n")
EOS
mkdir -p proj/.dart_tool
cat > proj/.dart_tool/package_config.json <<EOS
{"configVersion":2,"packages":[
{"name":"flutter","rootUri":"file://$TOOLS/fw/flutter/packages/flutter","packageUri":"lib/","languageVersion":"3.13"},
{"name":"sky_engine","rootUri":"file://$TOOLS/fw/stubs/sky_engine","packageUri":"lib/","languageVersion":"3.0"},
{"name":"listen","rootUri":"file://$TOOLS/fw/stubs/listen","packageUri":"lib/","languageVersion":"3.0"},
{"name":"characters","rootUri":"file://$TOOLS/fw/core/pkgs/characters","packageUri":"lib/","languageVersion":"3.4"},
{"name":"collection","rootUri":"file://$TOOLS/fw/core/pkgs/collection","packageUri":"lib/","languageVersion":"3.4"},
{"name":"meta","rootUri":"file://$TOOLS/fw/sdk/pkg/meta","packageUri":"lib/","languageVersion":"3.4"},
{"name":"vector_math","rootUri":"file://$TOOLS/fw/vector_math","packageUri":"lib/","languageVersion":"3.0"},
{"name":"material_color_utilities","rootUri":"file://$TOOLS/fw/mcu/dart","packageUri":"lib/","languageVersion":"3.0"},
{"name":"ffi","rootUri":"file:///tmp/stubs/ffi","packageUri":"lib/","languageVersion":"3.0"},
{"name":"lyric","rootUri":"../","packageUri":"lib/","languageVersion":"3.13"}
]}
EOS
printf 'name: lyric\nenvironment:\n  sdk: ^3.13.0\n' > proj/pubspec.yaml
cd "$TOOLS"
cat > an.sh <<EOS
#!/bin/bash
# Analyzes a COPY of \$REPO/mobile/app/lib against the real Flutter sources (the package config only applies inside
# the proj folder). The deprecation note about package:flutter/material.dart is filtered out: it is expected.
export PATH=\$PATH:$DART_ENV/bin
cd $TOOLS/fw/proj && rm -rf lib && mkdir lib && cp -r "\${REPO:?set REPO to the unzipped Lyric repo}"/mobile/app/lib/. lib/
timeout 280 dart analyze "\$@" 2>&1 | grep -v "deprecated_member_use\|^Analyzing\|^\$"
EOS
chmod +x an.sh
echo "toolkit ready in $TOOLS"
