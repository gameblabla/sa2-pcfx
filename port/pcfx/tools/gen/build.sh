#!/bin/sh
# build.sh OUT: the native converters and site packer.
# build.sh --wasm OUT: the module the web builder runs.
set -e
here=$(cd "$(dirname "$0")" && pwd)
# The same sources in both, and no fused or reordered floating point, so that
# the browser produces the native build's bytes.
common="util.c math.c objects.c tiling.c terrain.c pack.c screens.c acts.c actors.c title.c charsel.c
    coursesel.c menus.c race.c scenes.c sfx.c sha1.c disc.c"
flags="-O3 -std=gnu11 -ffp-contract=off -fno-fast-math -fno-math-errno -Wall -Wno-misleading-indentation
    -Wno-unknown-warning-option -I$here"
wasm=
[ "$1" != --wasm ] || { wasm=1; shift; }
out=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
cd "$here"
if [ "$wasm" ]; then
    ${WASM_CC:-clang} --target=wasm32 -mbulk-memory -mnontrapping-fptoint -ffreestanding -nostdlib $flags \
        -Wl,--no-entry -Wl,-z,stack-size=1048576 -Wl,--max-memory=2147483648 $common web.c -o "$out"
else
    ${CC:-cc} $flags $common host.c packer.c -o "$out" -lz
fi
