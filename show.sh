#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles: shows kooka-show.hevc through tinkerglass's own PC Display, which gives the screen back when it ends.
trap '' HUP PIPE
D=${KOOKA_DIR:-/data/local/tmp}; V=$D/kooka-show.hevc; P=$D/kooka-show.pid; M=${KOOKA_MEM:-/dev}/kooka-bridge.log
B=${KOOKA_BRIDGE:-/vendor/tinkerglass/current/mods/pcdisplay/bin/pcdisplay_bridge}
[ -x "$B" ] || { echo "failed: tinkerglass's PC Display is not installed"; exit 1; }
[ -z "$(pidof pcdisplay_bridge)" ] || { echo "failed: PC Display is open on the goggles, leave it with BACK first"; exit 1; }
[ -z "$(pidof open_ofdm_view)" ] || { echo "failed: OpenOFDM is open on the goggles, leave it with BACK first"; exit 1; }
[ ! -e "$D/kooka-stop" ] || { echo "failed: stopped before it began"; exit 1; }
rm -f "$M"; "$B" -1 -H -s 1280x720 -p 5599 -l "$M" $KOOKA_BRIDGE_ARGS >/dev/null 2>&1 &
N=$!; echo "$N" >"$P"
"$D/kooka-core" show "$V" -p 5599 -F 60 -n ${1:-4}; R=$?
i=0; while kill -0 $N 2>/dev/null && [ $i -lt 8 ]; do sleep 1; i=$((i+1)); done      # it ends with its client
kill -TERM $N 2>/dev/null; i=0; while kill -0 $N 2>/dev/null && [ $i -lt 5 ]; do sleep 1; i=$((i+1)); done; kill -KILL $N 2>/dev/null
[ -f "$M" ] && { echo "the display said:"; grep -vE "desc\+0x" "$M" | tail -n 40; }
rm -f "$P" "$M" "$V"; exit $R
