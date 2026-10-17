#!/usr/bin/env bash
# Prepares a fresh Ubuntu 24.04 sandbox to build and test Lyric (everything except Windows/Qt>=6.5/libmpv/audio devices).
# Run as root:   bash tools/sandbox/setup.sh
set -e
apt-get update -qq || true      # a failing third-party repo is harmless
apt-get install -y -qq cmake ninja-build pkg-config g++ git \
  libgtest-dev libgmock-dev \
  libavformat-dev libavcodec-dev libavutil-dev libswresample-dev libfftw3-dev libsqlite3-dev \
  qt6-base-dev qt6-declarative-dev qt6-declarative-dev-tools \
  qml6-module-qtquick qml6-module-qtquick-layouts qml6-module-qtquick-window qml6-module-qtquick-templates \
  qml6-module-qtqml-workerscript qml6-module-qtquick-controls qml6-module-qtquick-shapes \
  fonts-dejavu-core
echo "optional, for video work:  apt-get install -y libmpv-dev"
echo "optional, to try the folder-dialog code path:  apt-get install -y qml6-module-qtquick-dialogs"
echo "Next: export LYRIC_SRC=<project root>   then see tools/sandbox/README.md"
