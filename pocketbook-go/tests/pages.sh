#!/bin/bash
# Гортає пояснення до всіх задач і шукає текст, що не вміщається. Потрібна особиста збірка.
cd "$(dirname "$0")/.."; A=${BUILD_DIR:-build}/host/personal/Go.app; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
one() { mkdir "$D/$1"; { printf 'press Меню\npress Задачі\npress %s\n' "$2"
  for _ in $(seq "$3"); do printf 'press Пояснення\npress Пояснення\n'; for _ in $(seq "$4"); do echo 'press Далі'; done; printf 'press До задачі\npress Далі\n'; done; echo quit; } \
  | GO_DATA_DIR=$D/$1 "$A" | sort | uniq -c | sort -rn | head -12 | cut -c1-300 | sed "s/^/[$2] /"; }
one 1 "Легкі: 1 хід" 113 25 & one 2 "Середні: 2 ходи" 94 25 & one 3 "Складні: 3 ходи" 91 30 &
one 4 "легкі (140)" 140 40 & one 5 "середні (140)" 140 40 & one 6 "складні (140)" 140 40 &
wait
