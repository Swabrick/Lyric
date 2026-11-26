#!/usr/bin/env bash
# Minimal, LGPL-only, decode-only FFmpeg for Android arm64-v8a (static, position independent).
# Run from the MSYS2 CLANG64 shell.
set -euo pipefail

FFMPEG_VERSION="9.0.1"
NDK_VERSION="28.2.13676358"
API="29"
ROOT="/c/dev/lyric-native"
SRC="$ROOT/src/ffmpeg-$FFMPEG_VERSION"
BUILD="$ROOT/build/ffmpeg-android-arm64-v8a"
OUT="$ROOT/out/ffmpeg-android-arm64-v8a"
SDK="$(cygpath -u "$LOCALAPPDATA")/Android/Sdk"
TC="$SDK/ndk/$NDK_VERSION/toolchains/llvm/prebuilt/windows-x86_64/bin"

[ -f "$SRC/configure" ] || { echo "FFmpeg source not found at $SRC"; exit 1; }
[ -f "$TC/clang.exe" ]  || { echo "NDK clang not found at $TC"; exit 1; }

# Formats the scanner accepts: mp3 flac wav ogg opus m4a aac wma aiff ape alac mka wv
DECODERS="mp3float,mp3,aac,aac_latm,alac,flac,vorbis,opus,wmav1,wmav2,ape,wavpack,pcm_u8,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_s32be,pcm_f32le,pcm_f32be,pcm_f64le"
DEMUXERS="mp3,flac,wav,ogg,matroska,mov,aac,asf,aiff,ape,wv"
PARSERS="mpegaudio,aac,aac_latm,flac,vorbis,opus"

mkdir -p "$BUILD" "$OUT"
cd "$BUILD"

"$SRC/configure" \
  --prefix="$OUT" \
  --enable-cross-compile --target-os=android --arch=aarch64 --cpu=armv8-a \
  --cc="$TC/clang.exe --target=aarch64-linux-android$API" \
  --cxx="$TC/clang++.exe --target=aarch64-linux-android$API" \
  --ar="$TC/llvm-ar.exe" --nm="$TC/llvm-nm.exe" \
  --ranlib="$TC/llvm-ranlib.exe" --strip="$TC/llvm-strip.exe" \
  --host-cc=clang \
  --disable-everything --disable-autodetect --disable-network \
  --disable-programs --disable-doc --disable-debug \
  --disable-avdevice --disable-avfilter --disable-swscale \
  --enable-static --disable-shared --enable-pic \
  --enable-protocol=file \
  --enable-decoder="$DECODERS" \
  --enable-demuxer="$DEMUXERS" \
  --enable-parser="$PARSERS" \
  --extra-cflags="-O2 -fPIC -ffunction-sections -fdata-sections" \
  --extra-ldflags="-Wl,-z,max-page-size=16384"

echo "---- licence flags (all three must be 0) ----"
grep -E "define CONFIG_(GPL|NONFREE|VERSION3) " "$BUILD/config.h"

make -j"$(nproc)"
make install

echo "---- DONE: $OUT ----"
ls -la "$OUT/lib"/*.a
