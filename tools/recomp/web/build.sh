#!/usr/bin/env bash
# Web build of the translated game (docs/recomp.md step 4): emcc compiles local/recomp/gen/rc_*.c and tools/recomp/runtime/*.c
# and links rc.mjs + rc.wasm (ES module, Asyncify fibers, NODERAWFS host paths for node) into OUT. Then run boot_web.mjs under node.
# usage: tools/recomp/web/build.sh [OUT]     (default local/recomp/web; objects go to OUT/obj)
# Needs local/recomp/gen (tools/recomp/translate.py) and the emsdk at local/tools/emsdk (or set EMSDK).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../.." && pwd)
OUT=${1:-$ROOT/local/recomp/web}
mkdir -p "$OUT/obj"
OUT=$(cd "$OUT" && pwd)
EMSDK=${EMSDK:-$ROOT/local/tools/emsdk}
# local/ can be a junction: emcc resolves its paths with realpath, so emsdk must be the real path everywhere.
REAL=$("$EMSDK/python/3.13.3_64bit/python.exe" -c 'import os,sys; print(os.path.realpath(sys.argv[1]).replace("\\", "/"))' "$EMSDK")
BASH_REAL=$(cygpath -u "$REAL")
export EM_CONFIG="$REAL/.emscripten"
export EMSDK_PYTHON="$REAL/python/3.13.3_64bit/python.exe"
export PATH="$BASH_REAL/python/3.13.3_64bit:$BASH_REAL/upstream/emscripten:$BASH_REAL/upstream/bin:$PATH"
cd "$ROOT"
[ -d local/recomp/gen ] || { echo "missing local/recomp/gen: run tools/recomp/translate.py first" >&2; exit 1; }
# Same arithmetic contract as rcbackend.py CFLAGS; -msse -msimd128 for the SSE intrinsics in the runtime.
export OUT EMFLAGS="-O2 -ffp-contract=off -fno-fast-math -fno-strict-aliasing -fwrapv -w -msse -msimd128 -Itools/recomp/runtime -Ilocal/recomp/gen"
{ ls local/recomp/gen/rc_*.c; ls tools/recomp/runtime/*.c; } | xargs -P "${JOBS:-4}" -I{} bash -c 'emcc $EMFLAGS -c "$1" -o "$OUT/obj/$(basename "$1" .c).o"' _ {}
echo "compiled $(ls "$OUT"/obj/*.o | wc -l) objects"
EXPORTS=$(tr -d '\r\n' < tools/recomp/web/exports.txt),_malloc
emcc -O2 -msse -msimd128 "$OUT"/obj/*.o -o "$OUT/rc.mjs" \
  -sASYNCIFY=1 -sALLOW_TABLE_GROWTH=1 -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1 -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=RcModule \
  "-sEXPORTED_FUNCTIONS=$EXPORTS" -sEXPORTED_RUNTIME_METHODS=ccall,addFunction,HEAPU8
echo "linked $OUT/rc.wasm"
