#!/bin/bash
# Усі перевірки на комп'ютері: правила, задачі, партії рушія проти себе, сценарії екранів.
set -u
cd "$(dirname "$0")/.."
B=${BUILD_DIR:-build}/host; OUT=${SHOTS:-build/shots}; mkdir -p "$OUT"; OUT=$(realpath "$OUT")
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
ui() { sed "s#OUT/#$OUT/#" "tests/ui/$1.txt" | GO_DATA_DIR=$2 "$B/Go.app" | sed "s/^/[$1] /"; return "${PIPESTATUS[1]}"; }
# Рідер «вимикається» посеред гри (kill -9): партія має лишитися на останньому ході.
killed() {
  mkdir -p "$D/k"
  { printf 'press Меню\npress Нова гра\npress Удвох\npress Почати\n'
    for m in E5 E4 D4 F5; do printf 'cell %s\ncell %s\n' $m $m; done; sleep 2; } | GO_DATA_DIR=$D/k "$B/Go.app" >/dev/null &
  sleep 1; pkill -9 -P $$ -f "$B/Go.app" 2>/dev/null; for p in $(pgrep -f "^$B/Go.app"); do grep -qz "GO_DATA_DIR=$D/k" /proc/$p/environ && kill -9 $p; done
  # і сам файл зіпсовано під час запису: лишається запасна копія
  cp "$D/k/system/go-game/autosave.sgf" "$D/k/system/go-game/autosave.sgf.bak"
  printf 'see Хід 4\ncell C3\ncell C3\nsee Хід 5\nquit\n' > "$D/k1"
  GO_DATA_DIR=$D/k "$B/Go.app" < "$D/k1" | sed 's/^/[kill -9] /' || return 1
  head -c 90 "$D/k/system/go-game/autosave.sgf" > "$D/k/x"; mv "$D/k/x" "$D/k/system/go-game/autosave.sgf"
  sed 's/C3/C6/' "$D/k1" > "$D/k2"
  cp "$D/k/system/go-game/autosave.sgf" "$D/k/system/go-game/autosave.sgf.tmp"
  [ -f "$D/k/system/go-game/autosave.sgf.bak" ] || { printf '(;SZ[9]XM[1];B[aa];W[bb];B[cc];W[dd])' > "$D/k/system/go-game/autosave.sgf.bak"; }
  GO_DATA_DIR=$D/k "$B/Go.app" < "$D/k2" | sed 's/^/[зіпсований файл] /'; return "${PIPESTATUS[0]}"
}
mkdir -p "$D/p/Go" "$D/r/Go"; cp -r dist/Go/problems "$D/p/Go/"
echo '(;SZ[19]KM[7.5]PB[Lee]PW[Gu]RE[W+Resign];B[pd];W[dd](;B[pp];W[dp];B[cf];W[fc])(;B[qq]))' > "$D/r/Go/Demo.sgf"
"$B/test_go" & P="$!"
for f in dist/Go/problems/*.sgf; do "$B/test_go" "$f" & P="$P $!"; done
for a in "9 1 0" "9 5 4" "9 10 0" "13 3 5" "19 1 0"; do "$B/test_go" $a & P="$P $!"; done
(ui two_players "$D/a" && ui engine "$D/a" && ui restart "$D/a" && ui restart2 "$D/a") & P="$P $!"
ui lessons "$D/b" & P="$P $!"
(ui problems "$D/p" && ui problems2 "$D/p") & P="$P $!"
ui review "$D/r" & P="$P $!"
killed & P="$P $!"
# Особиста збірка (якщо зібрана): ті самі задачі без файлів, поступ спільний із файловою версією.
if [ -x "$B/personal/Go.app" ]; then
  (mkdir -p "$D/g"; B=$B/personal; ui problems "$D/g" && ui problems2 "$D/g" && cp -r dist/Go "$D/g/" && ui personal "$D/g") & P="$P $!"
fi
R=0; for p in $P; do wait "$p" || R=1; done
[ $R = 0 ] && echo "УСЕ ДОБРЕ" || echo "Є ПОМИЛКИ"; exit $R
