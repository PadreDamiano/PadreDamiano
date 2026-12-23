#!/bin/bash
# Усі перевірки на комп'ютері. Потрібні tools/build.sh host і npm-пакет inkjs (NODE_PATH). INK_TESTS=папка з .ink із набору inkjs додає сумісність.
set -u
cd "$(dirname "$0")/.."; B=build/host; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; mkdir -p build/shots; export ASAN_OPTIONS=detect_leaks=0
ui() { sed "s#OUT/#build/shots/#" "tests/ui/$1.txt" | STORY_DATA_DIR=$2 $B/Prygody.app | sed "s/^/[$1] /"; return "${PIPESTATUS[1]}"; }
monkey() { mkdir -p "$D/m$1/system/prygody"; printf 'size=%d\nlast=\n' $(($1 % 5)) >"$D/m$1/system/prygody/settings.txt"
  printf 'monkey 1500 %d\nshot build/shots/m%d.pgm\n' "$1" "$1" | STORY_DATA_DIR=$D/m$1 $B/Prygody.app | sed "s/^/[мавпа $1] /"; return "${PIPESTATUS[1]}"; }
damaged() {  # зіпсоване збереження не заважає читати
  local x=$D/x; mkdir -p "$x/system/prygody"; printf 'size=9\nlast=the-intercept\n' >"$x/system/prygody/settings.txt"
  for t in '' 'ink1 zzz' 'ink1 00000001 5 2\n0 0\n' "$(printf 'ink1 %s 5 9\n0 60 3' "$H")" "$(printf 'ink1 %s 5 3\n0 0 60' "$H")"; do
    printf "$t" >"$x/system/prygody/the-intercept.save"; printf 'monkey 6 3\nquit\n' | STORY_DATA_DIR=$x $B/Prygody.app >"$D/o" || { cat "$D/o"; return 1; }; done; }
P=""; r() { "$@" & P="$P $!"; }
mkdir -p "$D/a/Prygody"; node tools/build_story.js tests/ui/demo.ink "$D/a/Prygody/demo.ink.json"; echo '{"inkVersion":21,"root":[[' >"$D/a/Prygody/Broken.json"
printf '{"inkVersion":21,"root":[["ev",{"list":{"a.b":1}},"out","/ev","\\n",null],"done",null],"listDefs":{}}' >"$D/a/Prygody/Lists.json"
(ui first "$D/a" && ui again "$D/a") & P="$P $!"; wait $!; H=$(head -c 13 "$D/a/system/prygody/the-intercept.save" | cut -d' ' -f2)
r damaged; r tests/kill.sh; for i in 1 2 3 4 5; do r monkey $i; done
r node tests/translation.js 700; for i in 1 2; do SEED=$i r node tests/fuzz.js $B/ink_cli 300 story/the-intercept-uk.ink; done
[ -n "${INK_TESTS:-}" ] && r node tests/fuzz.js $B/ink_cli 10 $(find "$INK_TESTS" -name '*.ink')
R=0; for p in $P; do wait "$p" || R=1; done; [ $R = 0 ] && echo "УСЕ ДОБРЕ" || echo "Є ПОМИЛКИ"; exit $R
