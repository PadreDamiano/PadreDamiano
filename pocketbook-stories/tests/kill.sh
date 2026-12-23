#!/bin/bash
# Раптове вимкнення: програму вбито одразу після вибору, місце має лишитися.
cd "$(dirname "$0")/.."; D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; export ASAN_OPTIONS=detect_leaks=0 STORY_DATA_DIR=$D
mkfifo "$D/in"; build/host/Prygody.app <"$D/in" >"$D/out" & P=$!; exec 3>"$D/in"
printf 'press Перехоплення\npress Барак 14\npress Подумати\n' >&3
for i in $(seq 50); do grep -q ' 2$' "$D/system/prygody/the-intercept.save" 2>/dev/null && break; sleep 0.1; done
kill -9 $P; wait $P 2>/dev/null; exec 3>&-
printf 'press Меню\nsee Кроків: 2\nquit\n' | build/host/Prygody.app | sed 's/^/[вимкнення] /'; exit "${PIPESTATUS[1]}"
