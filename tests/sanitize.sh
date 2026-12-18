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
for test in room route dialogue flow packed travel background; do
    build_checked "tests/${test}_test.cpp" $objects -o "$out/$test"
done
build_checked -c source/foley.cpp -o "$out/foley.o"
build_checked tests/audio_test.cpp source/mixer.cpp -o "$out/audio"
"$out/room" build/data/room.bin build/data/panel.bin >"$out/room.log"
for test in route background flow packed; do
    "$out/$test" build/data >"$out/$test.log"
done
"$out/audio" >"$out/audio.log"
"$out/dialogue" >"$out/dialogue.log"
for n in room route background flow audio dialogue; do tail -n 1 "$out/$n.log"; done
cmp "$host/crc.txt" "$out/packed.log"
echo 'OK: geometry and texture CRCs of 33 scenes match normal build'
"$out/background" build/data --edges
for n in four three mixed turnpiece rearjump shadow prologue expedition rotor facades delivery secrets overlays preview idle gold shard; do
    route="tests/$n.txt"
    case "$n" in
        four|three|mixed|turnpiece|rearjump) route="$host/$n.txt" ;;
    esac
    if [ "$n" = four ]; then
        FEZ_SNAPSHOTS="$out/snapshots" "$out/travel" build/data "$route" "$out/$n.bin" "$out/dot.csv" >"$out/$n.log"
        cmp "$host/dot.csv" "$out/dot.csv"
    else
        "$out/travel" build/data "$route" "$out/$n.bin" >"$out/$n.log"
    fi
    cmp "$out/$n.bin" "$host/$n.bin"
    cmp "$out/$n.bin.txt" "$host/$n.bin.txt"
    printf 'OK: %s %d ticks, identical inputs and labels\n' "$n" "$((($(wc -c <"$host/$n.bin")-8)/4))"
done
FEZ_SNAPSHOTS="$out/snapshots" "$out/travel" build/data --roof-save "$host/roof-save.bin"
serial=1
while [ "$serial" -le 104 ]; do
    cmp "$host/snapshots/$serial.bin" "$out/snapshots/$serial.bin"
    serial=$((serial+1))
done
for serial in 12 13 14; do
    cmp "$host/snapshots/roof-$serial.bin" "$out/snapshots/roof-$serial.bin"
done
echo 'OK: 104 autosaves plus 3 rooftop saves match the regular run byte for byte'
if [ "$#" -gt 0 ]; then
    build_checked tests/dot_film_test.cpp -o "$out/dot-film"
    "$out/dot-film" "$out/dot.csv" "$1/fez-film.bin" >"$out/dot-lcd.csv"
    cmp "$out/dot-lcd.csv" "$1/fez-dot-samples.csv"
    python3 -B tests/check_journal.py "$1" "$out/snapshots"
    echo 'OK: all 5714 pairs of Dot readings match the regular decoder'
fi
