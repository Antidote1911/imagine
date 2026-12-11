#!/bin/sh
# Construit posterize.wasm (et la copie de test d'Imagine, tests/fixtures/posterize.wasm).
set -e
cd "$(dirname "$0")"
clang --target=wasm32 -O2 -nostdlib -ffreestanding -Wl,--no-entry -Wl,--strip-all -Wl,--initial-memory=131072 \
      -Wl,--export-memory -o posterize.wasm posterize.c
cp posterize.wasm ../../../tests/fixtures/posterize.wasm
echo "posterize.wasm : $(wc -c < posterize.wasm) octets"
