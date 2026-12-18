#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
python3 -B tests/check_package.py
host=build/test-objects
mkdir -p "$host"
build_test() {
    "$CXX" -std=c++17 -Wall -Wextra -Werror -O2 -ffp-contract=off -Isource "$@"
}
CXX=${CXX:-c++}
build_test tests/storage_test.cpp source/storage.cpp -o "$host/storage"
python3 -B tests/import_test.py "$host/storage"
if [ "$#" -eq 0 ] || [ "$1" = --public ]; then exit 0; fi
if [ "$1" = --game ]; then shift; fi
python3 -B tools/import_game.py --verify --output build/data
"$host/storage" build/data ready
objects=""
for unit in room panel story game adventure elders warp flow save menu; do
    build_test -c "source/$unit.cpp" -o "$host/$unit.o"
    objects="$objects $host/$unit.o"
done
for test in room route dialogue flow packed travel background; do
    build_test "tests/${test}_test.cpp" $objects -o "build/$test-test"
done
build/room-test build/data/room.bin build/data/panel.bin
build/route-test build/data
build/background-test build/data
build_test tests/dot_film_test.cpp -o build/dot-film-test
build/flow-test build/data
build/packed-test build/data >build/test-objects/crc.txt
printf 'OK: packed scene geometry and textures in %s levels\n' "$(wc -l <"$host/crc.txt" | tr -d ' ')"
build/travel-test build/data tests/secrets.txt "$host/secrets.bin" >"$host/secrets.log"
tail -1 "$host/secrets.log"
for path in delivery idle overlays preview rotor shard facades gold shadow prologue; do
    build/travel-test build/data "tests/$path.txt" "$host/$path.bin" >"$host/$path.log"
    if [ "$path" = prologue ]; then tail -4 "$host/$path.log"; else tail -1 "$host/$path.log"; fi
done
build/travel-test build/data tests/expedition.txt "$host/expedition.bin" >"$host/world.log"
cp "$host/expedition.bin" build/fez-run.bin
cp "$host/expedition.bin.txt" build/fez-run.bin.txt
tail -1 "$host/world.log"
python3 -B tests/routes.py "$host"
mkdir -p "$host/snapshots"
FEZ_TRACE=1 FEZ_SNAPSHOTS="$host/snapshots" build/travel-test build/data "$host/four.txt" "$host/four.bin" "$host/dot.csv" >"$host/four.log"
tail -4 "$host/four.log"
python3 -B tests/check_resume.py --build "$host"
FEZ_SNAPSHOTS="$host/snapshots" build/travel-test build/data --roof-save "$host/roof-save.bin"
for path in three mixed turnpiece rearjump; do
    build/travel-test build/data "$host/$path.txt" "$host/$path.bin" >"$host/$path.log"
    tail -1 "$host/$path.log"
done

build_test tests/audio_test.cpp source/mixer.cpp -o build/audio-test
build/audio-test
build/dialogue-test
case "${1:-}" in
    --reports)
        reports=${2:-build/reports}
        cmp "$host/crc.txt" "$reports/loading/fez-arm-crc.txt"
        echo 'OK: ARM and host decoded all scene files with matching CRCs'
        build/background-test build/data --edges
        for check in prologue expedition startup rotor facades shadow rearjump; do
            python3 -B "tests/check_$check.py" "$reports/$check"
        done
        for interval in 0 2; do
            FEZ_DOT_INTERVAL=$interval build/travel-test build/data tests/prologue.txt \
                "$host/pace-$interval.bin" "$host/pace-$interval.csv" >"$host/pacing.log"
            python3 -B tests/check_dot.py --paced "$reports/pace-$interval" "$host/pace-$interval.csv"
        done
        python3 -B tests/check_replays.py "$host" "$reports"
        python3 -B tests/routes.py "$host" --gates
        python3 -B tests/check_gold.py "$reports/gold" "$reports/turnpiece"
        python3 -B tests/check_four.py "$reports/four" "$reports/three" "$reports/mixed"
        python3 -B tests/check_resume.py "$reports/four" "$reports/continue" "$host/four.log"
        python3 -B tests/check_journal.py "$reports/four" "$host/snapshots"
        python3 -B tests/check_shadow.py --reboot "$reports/roof-save" "$reports/roof-resume"
        python3 -B tests/check_shadow.py --compare "$reports/shadow" "$reports/roof-resume"
        build/dialogue-test --pages "$reports/pages/fez-pages.txt"
        ;;
    --sanitize)
        shift
        sh tests/sanitize.sh "$@"
        ;;
    --pacing)
        # 0 selects a variable interval. Keep the two stress tapes for
        # playing back in Azahar, and only the measurements for the rest.
        interval=0
        while [ "$interval" -le 600 ]; do
            set --
            if [ "$interval" -le 2 ]; then
                set -- "$host/pace-$interval.bin" "$host/pace-$interval.csv"
            fi
            FEZ_DOT_INTERVAL=$interval build/travel-test build/data tests/prologue.txt "$@" >"$host/pacing.log"
            grep '^OK: B interval' "$host/pacing.log"
            if [ "$interval" = 0 ]; then interval=2; else interval=$((interval+1)); fi
        done
        ;;
    --landings)
        for path in four three mixed shadow; do
            commands="$host/$path.txt"
            if [ "$path" = shadow ]; then commands=tests/shadow.txt; fi
            FEZ_CHECK_LANDINGS=1 build/travel-test build/data "$commands" "$host/check-$path.bin" >"$host/check-$path.log"
            cmp "$host/$path.bin" "$host/check-$path.bin"
            printf '%s ' "$path"
            tail -1 "$host/check-$path.log"
        done
        ;;
    --story)
        shift
        if [ -f "$1/fez-run.bin" ]; then
            python3 -B tests/check_prologue.py "$@"
        else
            build/dialogue-test "$1"
            python3 -B tests/check_story.py "$@"
        fi
        ;;
    --pages) build/dialogue-test --pages "$2/fez-pages.txt" ;;
    --world) python3 -B tests/check_expedition.py "$2" ;;
    --startup) python3 -B tests/check_startup.py "$2" ;;
    --prologue) shift; python3 -B tests/check_prologue.py "$@" ;;
    --rotor) python3 -B tests/check_rotor.py "$2" ;;
    --facades) python3 -B tests/check_facades.py "$2" ;;
    --gold) shift; python3 -B tests/check_gold.py "$@" ;;
    --shadow) python3 -B tests/check_shadow.py "$2" ;;
    --rear-continue) python3 -B tests/check_shadow.py --reboot "$2" "$3" ;;
    --rearjump) python3 -B tests/check_rearjump.py "$2" ;;
    --continue) python3 -B tests/check_resume.py "$2" "$3" "$host/four.log" ;;
    --four) shift; python3 -B tests/check_four.py "$@" ;;
    --ceremony) python3 -B tests/check_ceremony.py "$2" ;;
    --letter) shift; python3 -B tests/check_letter.py "$@" ;;
    "") ;;
    *) python3 -B tests/check_frame.py "$@" ;;
esac
