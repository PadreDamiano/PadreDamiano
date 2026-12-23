#!/bin/bash
# Збирає гру: tools/build.sh host (для перевірки на комп'ютері) або arm (для PocketBook).
# З другим словом personal вбудовує задачі Go Game Guru; такий файл не можна поширювати.
# Для arm потрібен SDK: git clone --depth 1 -b 6.5 https://github.com/pocketbook/SDK_6.3.0
# і змінна PB_SDK=/шлях/до/SDK-B288
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TARGET=${1:-host}
WORK=${BUILD_DIR:-$ROOT/build}
SRC=$WORK/gnugo-3.8
OUT=$WORK/$TARGET
URL=https://archive.ubuntu.com/ubuntu/pool/universe/g/gnugo/gnugo_3.8.orig.tar.gz
SUM=da68d7a65f44dcf6ce6e4e630b6f6dd9897249d34425920bfdd4e07ff1866a72
mkdir -p "$OUT/obj"

if [ ! -f "$SRC/.ready" ]; then
  curl -sfL "$URL" -o "$WORK/gnugo.tar.gz"
  echo "$SUM  $WORK/gnugo.tar.gz" | sha256sum -c -
  tar xzf "$WORK/gnugo.tar.gz" -C "$WORK"
  # Перша збірка генерує бази шаблонів (файли .c), спільні для обох платформ.
  (cd "$SRC" && ./configure --without-curses --disable-color CFLAGS="-O1 -fcommon -w" && make -j"$(nproc)") >"$WORK/gnugo.log" 2>&1
  touch "$SRC/.ready"
fi

if [ "$TARGET" = arm ]; then
  : "${PB_SDK:?вкажіть PB_SDK=/шлях/до/SDK-B288}"
  SYS=$PB_SDK/usr/arm-obreey-linux-gnueabi/sysroot
  # Компілятору бракує старих libmpfr/libmpc/libgmp; решту бібліотек SDK не чіпаємо.
  mkdir -p "$WORK/sdklib"
  for l in mpfr mpc gmp isl; do for f in "$PB_SDK"/usr/lib/lib$l.so.*; do [ -e "$f" ] && ln -sf "$f" "$WORK/sdklib/"; done; done
  export LD_LIBRARY_PATH=$WORK/sdklib
  CC=$PB_SDK/usr/bin/arm-obreey-linux-gnueabi-gcc
  STRIP=$PB_SDK/usr/bin/arm-obreey-linux-gnueabi-strip
  FLAGS="-O2 -march=armv7-a -mfpu=neon -mfloat-abi=softfp -fsigned-char -I$SYS/usr/local/include"
  LIBS="-L$SYS/usr/local/lib -linkview -lm"
  EXTRA=
else
  CC=gcc; STRIP=true
  FLAGS="-O2 -g -I$ROOT/tests/shim $(pkg-config --cflags freetype2)"
  LIBS="$(pkg-config --libs freetype2) -lm"
  EXTRA=$ROOT/tests/shim/shim.c
fi

# config.h залежить від розміру типів, тож у кожної платформи свій.
mkdir -p "$OUT/inc"
sed -E "s/(#define SIZEOF_LONG) .*/\1 $([ "$TARGET" = arm ] && echo 4 || echo 8)/" "$SRC/config.h" >"$OUT/inc/config.h"

G=$SRC
GSRC=$(ls "$G"/engine/*.c "$G"/sgf/*.c "$G"/utils/*.c \
  "$G"/patterns/{apatterns,dpatterns,handipat,influence,barriers,endgame,conn,fusekipat,aa_attackpat,owl_vital_apat,owl_attackpat,owl_defendpat,fuseki9,fuseki13,fuseki19,josekidb,patterns,eyes,mcpat,connections,helpers,transform}.c \
  "$G"/interface/{main,play_ascii,play_gtp,play_gmp,play_solo,play_test,gtp,gmp}.c)
GFLAGS="$FLAGS -std=gnu99 -w -fcommon -fvisibility=hidden -DHAVE_CONFIG_H -Dmain=gnugo_main -I$OUT/inc -I$G/engine -I$G/patterns -I$G/sgf -I$G/utils -I$G/interface"
if [ ! -f "$OUT/libgnugo.a" ]; then
  export CC GFLAGS OUT
  # shellcheck disable=SC2016
  echo "$GSRC" | xargs -P "$(nproc)" -I{} bash -c '$CC $GFLAGS -c "$1" -o "$OUT/obj/$(basename "$(dirname "$1")")_$(basename "$1" .c).o"' _ {}
  ar rcs "$OUT/libgnugo.a.tmp" "$OUT"/obj/*.o
  mv "$OUT/libgnugo.a.tmp" "$OUT/libgnugo.a"
fi

W="-std=gnu99 -D_GNU_SOURCE -Wall -Wextra -Wno-missing-field-initializers -Wno-unused-parameter"
if [ "$TARGET" = host ]; then
  $CC $FLAGS $W -I"$ROOT/src" "$ROOT"/tests/test_go.c "$ROOT"/src/{go,engine,lessons,problems,bank,weak,explain}.c "$OUT/libgnugo.a" -lm -o "$OUT/test_go"
fi
if [ -f "$ROOT/src/main.c" ]; then
  APP=$OUT/Go.app
  if [ "${2:-}" = personal ]; then
    mkdir -p "$OUT/personal"; APP=$OUT/personal/Go.app
    python3 "$ROOT/tools/embed_ggg.py" "$ROOT/dist/Go/problems" >"$OUT/ggg.c"
    EXTRA="$EXTRA -DWITH_GGG $OUT/ggg.c"
  fi
  $CC $FLAGS $W "$ROOT"/src/*.c $EXTRA "$OUT/libgnugo.a" $LIBS -o "$APP"
  $STRIP "$APP"
  ls -l "$APP"
fi
