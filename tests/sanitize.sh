#!/bin/sh
# Called by tests/run.sh --sanitize after the native reference recordings
# have been built. An optional full stereo recording also exercises the
# framebuffer decoder with untrusted run lengths and projection bounds.
set -eu
cd "$(dirname "$0")/.."
host=build/test-objects
out=$host/sanitized
mkdir -p "$out/snapshots"
CXX=${CXX:-c++}
build_checked() {
    "$CXX" -std=c++17 -Wall -Wextra -Werror -O1 -g -Isource -ffp-contract=off \
        -fno-omit-frame-pointer -fsanitize=address,undefined,float-cast-overflow \
        -fno-sanitize-recover=all "$@"
}
echo 'AddressSanitizer, UndefinedBehaviorSanitizer, float-cast-overflow, -ffp-contract=off'
objects=""
for unit in room panel story game adventure elders warp flow save menu; do
    build_checked -c "source/$unit.cpp" -o "$out/$unit.o"
    objects="$objects $out/$unit.o"
done
scene_tests="route flow packed background world mechanisms blocks hazards vines owls wildlife first_person ending warp endfilm"
for test in room dialogue travel collection $scene_tests; do
    build_checked "tests/${test}_test.cpp" $objects -o "$out/$test"
done
build_checked -c source/foley.cpp -o "$out/foley.o"
build_checked -c source/mixer.cpp -o "$out/mixer.o"
build_checked tests/audio_test.cpp "$out/mixer.o" -o "$out/audio"
for test in environment soundtrack; do
    build_checked "tests/${test}_test.cpp" "$out/mixer.o" "$out/foley.o" $objects -o "$out/$test"
done
"$out/room" build/data/room.bin build/data/panel.bin >"$out/room.log"
for test in $scene_tests environment; do
    "$out/$test" build/data >"$out/$test.log"
done
"$out/audio" >"$out/audio.log"
"$out/dialogue" >"$out/dialogue.log"
for n in room $scene_tests environment audio dialogue; do tail -n 1 "$out/$n.log"; done
cmp "$host/crc.txt" "$out/packed.log"
echo 'OK: geometry and texture CRCs of 156 scenes match normal build'
"$out/background" build/data --edges
for n in four three mixed turnpiece rearjump shadow prologue expedition rotor facades delivery secrets overlays preview idle gold shard holes atlas; do
    route="tests/$n.txt"
    case "$n" in
        four|three|mixed|turnpiece|rearjump|holes|atlas) route="$host/$n.txt" ;;
    esac
    if [ "$n" = four ]; then
        FEZ_SNAPSHOTS="$out/snapshots" "$out/travel" build/data "$route" "$out/$n.bin" "$out/dot.csv" >"$out/$n.log"
        cmp "$host/dot.csv" "$out/dot.csv"
    elif [ "$n" = atlas ]; then
        mkdir -p "$out/atlas-snapshots"
        FEZ_TRACE=1 FEZ_SNAPSHOTS="$out/atlas-snapshots" "$out/travel" build/data \
            "$route" "$out/$n.bin" >"$out/$n.log"
        python3 -B - "$host" "$out" <<'PY'
from pathlib import Path
import sys
a, b = [Path(p)/"atlas-snapshots" for p in sys.argv[1:]]
writes = sum(line.startswith("Autosave ") for line in (a.parent/"atlas.log").open())
assert writes > 900
for serial in range(1, writes+1):
    name = f"{serial}.bin"
    assert (a/name).read_bytes() == (b/name).read_bytes(), f"atlas save {serial}"
print(f"OK: all {writes} campaign saves match the regular run byte for byte")
PY
        "$out/collection" build/data "$out/atlas-snapshots" "$(grep -c '^Autosave ' "$out/atlas.log")" "$out/collection.csv"
        cmp "$host/collection.csv" "$out/collection.csv"
        "$out/soundtrack" build/data "$out/$n.bin"
    else
        "$out/travel" build/data "$route" "$out/$n.bin" >"$out/$n.log"
    fi
    cmp "$out/$n.bin" "$host/$n.bin"
    cmp "$out/$n.bin.txt" "$host/$n.bin.txt"
    printf 'OK: %s %d ticks, identical inputs and labels\n' "$n" "$((($(wc -c <"$host/$n.bin")-8)/4))"
done
FEZ_SNAPSHOTS="$out/snapshots" "$out/travel" build/data --roof-save "$host/roof-save.bin"
serial=1
while [ "$serial" -le 111 ]; do
    cmp "$host/snapshots/$serial.bin" "$out/snapshots/$serial.bin"
    serial=$((serial+1))
done
for serial in 12 13 14; do
    cmp "$host/snapshots/roof-$serial.bin" "$out/snapshots/roof-$serial.bin"
done
echo 'OK: 111 autosaves plus 3 rooftop saves match the regular run byte for byte'
if [ "$#" -gt 0 ]; then
    build_checked tests/dot_film_test.cpp -o "$out/dot-film"
    "$out/dot-film" "$out/dot.csv" "$1/fez-film.bin" >"$out/dot-lcd.csv"
    cmp "$out/dot-lcd.csv" "$1/fez-dot-samples.csv"
    python3 -B tests/check_journal.py "$1" "$out/snapshots"
    echo 'OK: all recorded pairs of Dot readings match the regular decoder'
fi
