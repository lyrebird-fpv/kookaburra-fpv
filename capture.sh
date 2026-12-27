#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles: 128 MB of raw samples (about 3 s; KOOKA_MB sets another size, KOOKA_SECS how long it may take, KOOKA_SIEVE keeps only parts of it: see keep.h, KOOKA_NEED the space in MB that it then takes, KOOKA_RING the memory buffer) of one channel into /data/local/tmp, received by the OpenOFDM mod's own viewer. Receives only.
# 27cp: the radio's second core makes the 27 MS/s. Plain 27 can ask for a radio mode that never starts (OpenOFDM's own finding, 2026-12-23).
# "kooka-core keep" takes the samples through a memory buffer, because the viewer stops receiving while the storage is busy. Without it the viewer writes the file itself.
# Goes on to its end when the cable is pulled, so that the radio is always given back. kooka-stop (from remove.sh) ends it at any point. kooka-result says how it ended.
trap '' HUP PIPE
D=${KOOKA_DIR:-/data/local/tmp}; F=${1:-5805}; SZ=${KOOKA_MB:-128}; NEED=${KOOKA_NEED:-$SZ}; L=${KOOKA_SECS:-45}; O=$D/kooka.iqp; G=$D/kooka-capture.log; P=$D/kooka-capture.pid; X=$D/kooka-stop; Q=$D/kooka-pipe; E=$D/kooka-result
V=${KOOKA_VIEW:-/vendor/tinkerglass/current/mods/open_ofdm/bin/open_ofdm_view}
rm -f "$E"; echo $$ >"$P"; trap 'rm -f "$P"' EXIT          # from here on remove.sh waits for this script
fail() { echo "$1"; echo "failed: $1" >"$E"; exit 1; }
[ -x "$V" ] || fail "OpenOFDM is not installed: add it on the tinkerglass page first"
[ -z "$(pidof open_ofdm_view)" ] || fail "OpenOFDM is open on the goggles: leave it with BACK first"
rm -f "$O" "$G" "$Q"
set -- $(df -k "$D" 2>/dev/null | tail -n 1)
case "$4" in ''|*[!0-9]*) ;; *) [ "$4" -gt $((NEED*1024+70000)) ] || fail "not enough free space on the goggles: $((NEED+70)) MB needed";; esac
[ ! -e "$X" ] || fail "stopped before it began"
K=; T=$O
if [ -x "$D/kooka-core" ]; then
  nice -n -5 "$D/kooka-core" keep "$Q" "$O" ${KOOKA_RING:-24} >"$D/kooka-keep.log" 2>&1 & K=$!
  i=0; while [ $i -lt 8 ] && ! grep -q "keep: ready" "$D/kooka-keep.log" 2>/dev/null; do sleep 1; i=$((i+1)); done
  if [ -p "$Q" ] && kill -0 $K 2>/dev/null; then T=$Q; else kill -KILL $K 2>/dev/null; K=; rm -f "$Q" "$O"; fi
fi
[ -z "$KOOKA_SIEVE" ] || [ "$T" = "$Q" ] || fail "the recorder did not start"      # without it the whole of it would go onto the storage
# The viewer writes its log in the loop that receives. On the storage each line can wait until the recording is written, so the log goes to memory (/dev) meanwhile.
M=${KOOKA_MEM:-/dev}/kooka-capture.log; ( : >"$M" ) 2>/dev/null; [ -f "$M" ] || M=$G
if [ "$M" != "$G" ]; then trap 'rm -f "$P" "$M"' EXIT; fi
OFDM_DUMP="$T" OFDM_DUMP_MB=$SZ "$V" -f "$F" --engine hook --band wide --bw 27cp --osd 0 >"$M" 2>&1 &
N=$!; echo "$$ $N" >"$P"
i=0; R=1
while [ $i -lt $L ] && [ ! -e "$X" ]; do sleep 1; i=$((i+1)); if grep -q "dump done" "$M"; then R=0; break; fi; kill -0 $N 2>/dev/null || break; done
kill -TERM $N 2>/dev/null; i=0
while kill -0 $N 2>/dev/null && [ $i -lt 45 ]; do sleep 1; i=$((i+1)); done
[ "$M" = "$G" ] || cat "$M" >"$G"
B=1
if kill -0 $N 2>/dev/null; then kill -KILL $N; sleep 1; "$V" stock >>"$G" 2>&1 || B=0      # it did not end by itself: give the radio back here
elif ! grep -q "restoring stock O4" "$G"; then "$V" stock >>"$G" 2>&1 || B=0
elif [ "$(getprop init.svc.dji_sdrs_agent)" != running ] || grep -q "it did not come back" "$G"; then "$V" stock >>"$G" 2>&1 || B=0; fi
if [ $B = 1 ]; then W="radio: back to normal"; else W="radio: NOT back to normal, restart the goggles"; fi
echo "$W"
if [ -n "$K" ]; then i=0; [ $R = 0 ] || kill -KILL $K 2>/dev/null; while kill -0 $K 2>/dev/null && [ $i -lt 30 ]; do sleep 1; i=$((i+1)); done; kill -KILL $K 2>/dev/null; tail -n 2 "$D/kooka-keep.log" | tee -a "$G"; rm -f "$Q"; fi
if [ $R = 0 ] && [ -s "$O" ]; then ls -l "$O"; { echo "$W"; echo ok; } >"$E"; exit 0; fi
Y="no recording was made. If nothing else is wrong, the signal may be too weak"
grep -q "no tinkerglass session" "$G" && Y="the goggles are still starting, or another app is open on them. Wait until the tinkerglass menu shows, then record again"
tail -n 15 "$G"; echo "$W" >"$E"; echo "failed: $Y" >>"$E"; echo "$Y"; exit 1
