#!/bin/sh
set -eu
cd ffmpeg-7.1.3
./configure --disable-everything --disable-autodetect --disable-doc --disable-debug \
    --disable-network --disable-ffprobe --disable-x86asm --enable-ffmpeg --enable-protocol=pipe \
    --enable-demuxer=ogg,pcm_s16le --enable-decoder=vorbis,pcm_s16le \
    --enable-encoder=pcm_s16le,adpcm_ima_wav --enable-muxer=pcm_s16le,wav \
    --enable-filter=atrim,afade,aresample,aformat,anull "$@"
make -j4 ffmpeg
