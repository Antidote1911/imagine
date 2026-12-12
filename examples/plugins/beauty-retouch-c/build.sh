#!/bin/sh
set -eu
cd "$(dirname "$0")"
clang --target=wasm32 -O3 -Wall -Wextra -Werror -nostdlib -ffreestanding \
    -Wl,--no-entry -Wl,--strip-all -Wl,--export-memory -Wl,--max-memory=67108864 \
    -o beauty-retouch.wasm beauty-retouch.c
