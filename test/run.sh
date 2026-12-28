#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Simulated goggles recordings: every modulation, noise, lost frames, repeats and a real H.265 picture stream. Needs ffmpeg for the last.
set -e; cd "$(dirname "$0")/.."; B=${1:-bin/kooka-core-linux}; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
share() { $RUN $B -j 2 decode "$1" 2>/dev/null | sed -n 's/^blocks.*(\([0-9]*\)\..*/\1/p'; }
need() { [ "$2" -ge "$3" ] && echo "ok   $1: $2 %" || { echo "FAIL $1: $2 %, need $3"; exit 1; }; }
g++ -std=c++20 -O1 -Isrc -o $T/armed test/armed_test.cpp && $T/armed | grep -q "arming tests ok" && echo "ok   arming: status, screen and noise" || { echo "FAIL arming"; exit 1; }
for x in "2 9" "4 14" "6 20"; do set -- $x; bin/kooka-core-linux make $T/a.iqp -m $1 -s $2 -n 12 >/dev/null; need "$1 bits per carrier at $2 dB" "$(share $T/a.iqp)" 99; done
for x in "2 9" "4 14" "6 20"; do set -- $x; bin/kooka-core-linux make $T/a.iqp -m $1 -s $2 -n 12 -a 2 >/dev/null; need "two-antenna pilots, $1 bits per carrier" "$(share $T/a.iqp)" 99; done
for f in -900 -533 471 1100; do bin/kooka-core-linux make $T/a.iqp -m 4 -s 16 -n 14 -f $f >/dev/null; need "receiver $f kHz beside the channel" "$(share $T/a.iqp)" 99; done
bin/kooka-core-linux make $T/a.iqp -s 15 -n 60 -d 0.03 >/dev/null; need "3 % of the frames lost" "$(share $T/a.iqp)" 60
bin/kooka-core-linux make $T/a.iqp -s 15 -n 60 -c 0.05 >/dev/null; need "5 % of the frames cut short by pauses" "$(share $T/a.iqp)" 60
(head -c 5000 /dev/urandom; cat $T/a.iqp) >$T/b.iqp; need "starts in the middle of a frame" "$(share $T/b.iqp)" 60
bin/kooka-core-linux make $T/n.iqp -s -60 -n 8 >/dev/null; if $RUN $B decode $T/n.iqp 2>/dev/null | grep -q "RESULT: no WS"; then echo "ok   noise alone: nothing found"; else echo "FAIL noise"; exit 1; fi
if command -v ffmpeg >/dev/null; then
  ffmpeg -v error -f lavfi -i testsrc2=s=1280x720:r=60:d=1 -c:v libx265 -x265-params log-level=none:slices=12 -b:v 2500k -f hevc $T/v.hevc
  bin/kooka-core-linux make $T/v.iqp -s 12 -n 160 -r 3 -V $T/v.hevc >/dev/null; $RUN $B decode $T/v.iqp -R 1 -o $T/o.hevc >/dev/null 2>&1
  if cmp -s $T/v.hevc $T/o.hevc; then echo "ok   one second of 720p60 H.265 through the air format, every byte the same"; else echo "FAIL video"; ls -l $T; exit 1; fi; [ -z "$KEEP" ] || cp $T/o.hevc "$KEEP"; fi

for x in "mixed 30 -500 72 fixed" "counter 28 480 90 counter" "random 22 -600 200 random" "none 20 0 1 none"; do set -- $x; python3 test/wifi_make.py $T/w.iqp $1 $2 $3 $4 >/dev/null; if $RUN $B wifi $T/w.iqp -n 1011 | grep -q "RESULT: wifi $5"; then echo "ok   Wi-Fi self-test reads: $5"; else echo "FAIL Wi-Fi self-test: $5"; exit 1; fi; done
for x in "long 17813" "longcut 8000"; do set -- $x; python3 test/wifi_make.py $T/w.iqp $1 33 -500 6 >/dev/null; $RUN $B wifi-long $T/w.iqp -n 20 | grep -q "RESULT: long 20 heard 17813 whole $2 " && echo "ok   long packets: $1" || { echo "FAIL long packets: $1"; exit 1; }; done
bin/kooka-core-linux wifi-packet $T/p.bin; python3 test/signal_make.py $T/s.iqp $T/p.bin 25 ok; $RUN $B wifi-hear $T/s.iqp | grep -q "RESULT: signal packets 8 hits 3 wrong [0-2][.]" && echo "ok   the goggles' signal is in the packets" || { echo "FAIL signal"; exit 1; }
for x in "beat 20 0" "beattrial 20 0" "beatbad 15 4"; do set -- $x; python3 test/signal_make.py $T/s.iqp $T/p.bin 25 $1; $RUN $B wifi-beat $T/s.iqp | grep -q "RESULT: beat tried 12 found 1 heard 20 right $2 late $3 " && echo "ok   timing: $1" || { echo "FAIL timing $1"; exit 1; }; done
bin/kooka-core-linux wifi-calls $T/c.bin
for x in "answers test/bind3.i8 -20 16 1900beef" "silence - 0 0 00000000"; do set -- $x; python3 test/answer_make.py $T/a.iqp $T/c.bin $2 $3 35 24; $RUN $B wifi-answer $T/a.iqp | grep -q "RESULT: answer calls 24 right 24 order 23 of 23 windows 24 loud [0-9]* synced $4 read $4 vtx $5 " && echo "ok   VTX test: $1" || { echo "FAIL VTX test $1"; exit 1; }; done
# The bind test, without the AVATAR-OPENRF signals it needs: BOUND=DIR with calls.bin any.cf32 us.cf32 vid.cf32 (see bound_make.py)
if [ -n "$BOUND" ]; then VTX=${VTX:-1234abcd}; bin/kooka-core-linux wifi-calls $BOUND/calls.bin $VTX; for x in "good found 27 silent 8 mine 28 2 linked [0-9]* of 196 blocks 6" "stays found 25[0-9] silent 4 mine 0 0 linked 193 of 196 blocks 0" "lost found 27 silent 36 mine 0 0 linked 0 of 196 blocks 0" "none found 0 silent 36 mine 0 0 linked 0 of 196 blocks 0"; do c=${x%% *}; python3 test/bound_make.py $T/b.iqp $BOUND/calls.bin $BOUND/any.cf32 $BOUND/us.cf32 $BOUND/vid.cf32 $c; $RUN $B wifi-bound $T/b.iqp $VTX | grep -q "RESULT: bound calls 268 right 26[0-9] order 260 of 260 .* ${x#* }" && echo "ok   bind test: $c" || { echo "FAIL bind test $c"; exit 1; }; [ $c != good ] || cp $T/b.iqp $BOUND/good.iqp; done; fi
