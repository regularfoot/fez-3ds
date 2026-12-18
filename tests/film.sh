#!/bin/sh
# Replay the optional diagnostic framebuffer + mix capture without tapping
# the desktop. For example, "world-film3d" writes both upper LCD views.
# To encode ticks [a,b) from an existing capture, set FEZ_START=a FEZ_TICKS=b.
# At half rate (FZM1), a must be even. Ticks are relative to the file.
set -eu
cd "$(dirname "$0")/.."
input=${1:?fez-film.bin from test SD}
output=${2:?output .mp4}
work=$(mktemp -d "${TMPDIR:-/tmp}/fez-film.XXXXXXXX")
trap 'rm -f "$work/sound" "$work/film" && rmdir "$work"' EXIT
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -O3 -Isource tests/film.cpp source/mixer.cpp -o "$work/film"
read -r samples eyes <<EOF
$(od -An -tu4 -j4 -N8 "$input")
EOF
views=$eyes
fps=12000
if [ "$(head -c 4 "$input")" = FZM2 ]; then fps=24000; fi
case "${FEZ_EYE:-both}" in
    left)  views=1 ;;
    right) [ "$eyes" = 2 ] || { echo "Right eye missing" >&2; exit 1; }
           views=1 ;;
    both) ;;
    *) echo "FEZ_EYE must be left, right or both" >&2; exit 1 ;;
esac
# A full stereo run expands to 35 GB. Mix the audio in a first pass, then
# stream only the requested LCD views to the encoder without a raw video file.
decode() {
    "$work/film" "$input" "$bank" "$work/sound" "$1" ${FEZ_TICKS:+"$FEZ_TICKS"}
}
bank=${3:-build/data/audio.bin}
decode --sound
decode --video | ffmpeg -v error -y -nostdin -f rawvideo -pix_fmt bgr24 -s "240x$((400*views))" \
    -framerate "$fps/$samples" -i pipe:0 -f s16le -ar 24000 -ac 2 -i "$work/sound" \
    -vf "transpose=2,scale=$((1200*views)):720:flags=${FEZ_UPSCALE:-neighbor},setsar=1" -threads 4 \
    -c:v libx264 -preset fast -crf 15 -pix_fmt yuv420p -c:a aac -b:a 144k \
    -ar 48000 -movflags +faststart -shortest "$output"
samples_total=$(wc -c <"$work/sound")
bytes_per_frame=$((4*samples*24000/fps))
expected=$(((samples_total+bytes_per_frame-1)/bytes_per_frame))
frames=$(ffprobe -v error -select_streams v:0 -show_entries stream=nb_frames -of csv=p=0 "$output")
[ "$frames" = "$expected" ] || { echo "Expected $expected frames, found $frames" >&2; exit 1; }
ffprobe -v error -show_entries stream=codec_name,width,height,avg_frame_rate,duration -of csv "$output"
