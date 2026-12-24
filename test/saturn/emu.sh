#!/bin/bash
# emu.sh name disc.cue MAIN.BIN seconds [mednafen options] : runs a disc in Mednafen with the stand-in start-up ROM
# and films its 320x240 picture, dot for dot, to /tmp/emu/name/v.mkv
D=/tmp/emu/$1; rm -rf $D; mkdir -p $D/home; HERE=$(cd $(dirname $0); pwd)
python3 $HERE/mkbios.py $3 $D/bios.bin || exit 1
export MEDNAFEN_HOME=$D/home SDL_AUDIODRIVER=dummy; n=$((90 + $$ % 900)); S=$4; CUE=$(realpath $2); shift 4
cd $D; Xvfb :$n -screen 0 320x240x24 >/dev/null 2>&1 & XP=$!
sleep 0.7; export DISPLAY=:$n
/usr/games/mednafen -ss.bios_sanity 0 -ss.cd_sanity 0 -ss.bios_jp $D/bios.bin -ss.bios_na_eu $D/bios.bin -ss.region_autodetect 0 -ss.region_default jp \
  -ss.cart none -ss.slstart 0 -ss.slend 239 -ss.h_overscan 0 -ss.correct_aspect 0 -ss.xscale 1 -ss.yscale 1 -ss.videoip 0 -ss.stretch 0 \
  -sound 0 -video.driver softfb -video.fs 0 -video.blit_timesync 0 "$@" $CUE > $D/log 2>&1 & P=$!
sleep 0.5
kill -0 $P 2>/dev/null || { kill $XP; tail -3 $D/log; exit 1; }
if [ -n "$KEYS" ]; then ( sleep 1; bash -c "$KEYS" ) >/dev/null 2>&1 & fi
ffmpeg -v error -f x11grab -draw_mouse 0 -framerate 60 -video_size 320x240 -i :$n -t $S -c:v ffv1 -y v.mkv < /dev/null
kill -TERM $P; wait $P 2>/dev/null; kill $XP; tail -${LOGN:-1} $D/log
