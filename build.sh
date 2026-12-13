#!/bin/bash
set -euo pipefail

TYPE=debug

if [ "${1:-}" = "--release" ]; then
  TYPE=release
fi

if [ -d build ]; then
  meson setup build --reconfigure \
    --prefix "${PWD}/build"       \
    --buildtype "$TYPE"
else
  meson setup build               \
    --prefix "${PWD}/build"       \
    --buildtype "$TYPE"
fi

meson compile -C build

