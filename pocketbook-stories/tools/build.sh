#!/bin/bash
# tools/build.sh host (для перевірки на комп'ютері) або arm (для PocketBook, потрібна змінна PB_SDK=/шлях/до/SDK-B288).
# Історію story/the-intercept-uk.json складають tools/make_story.py і tools/build_story.js, див. README.
set -euo pipefail
cd "$(dirname "$0")/.."
T=${1:-host}; OUT=build/$T; mkdir -p "$OUT"
python3 - >"$OUT/story.c" <<'P'
b = open('story/the-intercept-uk.json', 'rb').read()
print('const char BUILTIN[] = {' + ','.join(map(str, (c - 256 if c > 127 else c for c in b))) + ',0};')
P
W="-std=gnu99 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-clobbered"
if [ "$T" = arm ]; then
  : "${PB_SDK:?вкажіть PB_SDK=/шлях/до/SDK-B288}"
  SYS=$PB_SDK/usr/arm-obreey-linux-gnueabi/sysroot; mkdir -p build/sdklib
  for l in mpfr mpc gmp isl; do for f in "$PB_SDK"/usr/lib/lib$l.so.*; do [ -e "$f" ] && ln -sf "$f" build/sdklib/; done; done
  export LD_LIBRARY_PATH=$PWD/build/sdklib; P=$PB_SDK/usr/bin/arm-obreey-linux-gnueabi
  F="-O2 -march=armv7-a -mfpu=neon -mfloat-abi=softfp -fsigned-char"
  $P-gcc $F $W -I"$SYS/usr/local/include" src/*.c "$OUT/story.c" -L"$SYS/usr/local/lib" -linkview -lm -o "$OUT/Prygody.app"
  $P-strip "$OUT/Prygody.app"
  $P-gcc $F $W tests/ink_cli.c src/ink.c -lm -o "$OUT/ink_cli"
else
  S="-O1 -g -fsanitize=address,undefined"
  gcc $S $W -Itests/shim $(pkg-config --cflags freetype2) src/*.c tests/shim/shim.c "$OUT/story.c" $(pkg-config --libs freetype2) -lm -o "$OUT/Prygody.app"
  gcc $S $W tests/ink_cli.c src/ink.c -lm -o "$OUT/ink_cli"
fi
ls -l "$OUT/Prygody.app"
