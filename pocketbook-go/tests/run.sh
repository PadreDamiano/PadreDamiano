#!/bin/bash
# Усі перевірки на комп'ютері: правила, партії рушія проти себе, сценарії екранів.
set -u
cd "$(dirname "$0")/.."
B=${BUILD_DIR:-build}/host; OUT=${SHOTS:-build/shots}; mkdir -p "$OUT"; OUT=$(realpath "$OUT")
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
ui() { sed "s#OUT/#$OUT/#" "tests/ui/$1.txt" | GO_DATA_DIR=$2 "$B/Go.app" | sed "s/^/[$1] /"; return "${PIPESTATUS[1]}"; }
"$B/test_go" & P="$!"
for a in "9 1 0" "9 5 4" "9 10 0" "13 3 5" "19 1 0"; do "$B/test_go" $a & P="$P $!"; done
(ui two_players "$D/a" && ui engine "$D/a" && ui restart "$D/a" && ui restart2 "$D/a") & P="$P $!"
ui lessons "$D/b" & P="$P $!"
R=0; for p in $P; do wait "$p" || R=1; done
[ $R = 0 ] && echo "УСЕ ДОБРЕ" || echo "Є ПОМИЛКИ"; exit $R
