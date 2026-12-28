#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
# Image-only checks can run on a Mac with a copied SD directory.
if [ "${1:-}" = --views ]; then
    shift
    exec python3 -B tests/check_views.py "$@"
fi
python3 -B tests/check_package.py ${FEZ_PRIVATE_COVER:+--private-cover "$FEZ_PRIVATE_COVER"}
python3 -B tests/beam_test.py
python3 -B tests/biomes_test.py
python3 -B tests/glasses_mesh_test.py
host=build/test-objects
mkdir -p "$host"
build_test() {
    "$CXX" -std=c++17 -Wall -Wextra -Werror -O2 -ffp-contract=off -Isource "$@"
}
CXX=${CXX:-c++}
build_test tests/rift_bounds_test.cpp -o "$host/rift-bounds"
"$host/rift-bounds"
build_test tests/frame_budget_test.cpp -o "$host/frame-budget"
"$host/frame-budget"
build_test tests/title_test.cpp -o "$host/title"
"$host/title"
build_test tests/selection_test.cpp -o "$host/selection"
"$host/selection"
build_test tests/sky_crop_test.cpp -o "$host/sky-crop"
"$host/sky-crop"
build_test tests/terrain_filter_test.cpp -o "$host/terrain-filter"
"$host/terrain-filter"
build_test tests/input_tape_test.cpp -o "$host/input-tape"
"$host/input-tape" "$host/test-input.bin"
python3 -B tools/boot_art.py "$host/public.bgr"
if [ -z "${FEZ_PRIVATE_COVER:-}" ]; then cmp "$host/public.bgr" build/loading.bgr; fi
build_test ${FEZ_PRIVATE_COVER:+-DFEZ_PRIVATE_COVER} tests/boot_test.cpp -o "$host/boot"
"$host/boot"
build_test tests/lcd_sample_test.cpp -o "$host/lcd-sample"
"$host/lcd-sample" "$host/test-lcd.bin"
python3 -B tests/lcd_test.py "$host/test-lcd.bin"
build_test tests/storage_test.cpp source/storage.cpp -o "$host/storage"
python3 -B tests/import_test.py "$host/storage"
if [ "$#" -eq 0 ] || [ "$1" = --public ]; then exit 0; fi
if [ "$1" = --game ]; then shift; fi
python3 -B tools/import_game.py --verify --output build/data
"$host/storage" build/data ready
objects=""
for unit in room panel language story game adventure elders warp flow save menu; do
    build_test -c "source/$unit.cpp" -o "$host/$unit.o"
    objects="$objects $host/$unit.o"
done
for test in room fall route dialogue language flow packed travel background world collection mechanisms blocks hazards vines owls wildlife first_person ending endfilm explore warp physics footing; do
    build_test "tests/${test}_test.cpp" $objects -o "build/$test-test"
done
build/room-test build/data/room.bin build/data/panel.bin
build/fall-test build/data
build/route-test build/data
build/world-test build/data
build/physics-test build/data > "$host/physics.log"
tail -n 1 "$host/physics.log"
build/footing-test build/data
build/mechanisms-test build/data
build/blocks-test build/data
build/hazards-test build/data
build/vines-test build/data
build/first_person-test build/data
build/owls-test build/data
build/wildlife-test build/data
build/ending-test build/data
build_test tests/ending_clock.cpp $objects -o "$host/ending-clock"
"$host/ending-clock" build/data "$host/ending-times.csv"
build/warp-test build/data
build/endfilm-test build/data
build/explore-test build/data --verify tests/approaches.txt
build_test tests/environment_test.cpp source/mixer.cpp source/foley.cpp $objects -o build/environment-test
build/environment-test build/data
build_test tests/foley_test.cpp source/mixer.cpp source/foley.cpp $objects -o build/foley-test
build/background-test build/data
build_test tests/dot_film_test.cpp -o build/dot-film-test
build/flow-test build/data
build/language-test build/data
build/packed-test build/data >build/test-objects/crc.txt
printf 'OK: packed scene geometry and textures in %s levels\n' "$(wc -l <"$host/crc.txt" | tr -d ' ')"
build/travel-test build/data tests/secrets.txt "$host/secrets.bin" >"$host/secrets.log"
tail -1 "$host/secrets.log"
for path in delivery idle overlays preview rotor shard facades gold shadow prologue; do
    build/travel-test build/data "tests/$path.txt" "$host/$path.bin" >"$host/$path.log"
    if [ "$path" = prologue ]; then tail -4 "$host/$path.log"; else tail -1 "$host/$path.log"; fi
done
build/foley-test build/data "$host/prologue.bin"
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
for path in three mixed turnpiece rearjump holes atlas; do
    if [ "$path" = atlas ]; then
        mkdir -p "$host/atlas-snapshots"
        FEZ_TRACE=1 FEZ_SNAPSHOTS="$host/atlas-snapshots" build/travel-test build/data \
            "$host/$path.txt" "$host/$path.bin" >"$host/$path.log"
    else
        FEZ_TRACE=1 build/travel-test build/data "$host/$path.txt" "$host/$path.bin" >"$host/$path.log"
    fi
    tail -1 "$host/$path.log"
done

build/collection-test build/data "$host/atlas-snapshots" "$(grep -c '^Autosave ' "$host/atlas.log")" "$host/collection.csv"
build_test tests/audio_test.cpp source/mixer.cpp -o build/audio-test
build/audio-test
build_test tests/soundtrack_test.cpp source/mixer.cpp source/foley.cpp $objects -o build/soundtrack-test
build/soundtrack-test build/data "$host/atlas.bin"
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
    --titles) python3 -B tests/check_titles.py "$2" ;;
    --speed) shift; python3 -B tests/check_speed.py "$@" ;;
    --atlas)
        python3 -B tests/check_atlas.py "$host" "${2:-build/reports/atlas}"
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
