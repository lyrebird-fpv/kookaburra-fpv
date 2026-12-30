#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# KOOKABURRA in the goggles' Select Aircraft menu: tinkerglass's core.menu starts this. The live picture (wifi.sh watch-both) without a PC, until BACK, or until no VTX was there for 10 minutes.
# If it does not work, a message says so in the goggles for 8 seconds. What happened is in kooka-menu.log, .1, .2, .3 for the helper.
# Every session is also kept as a file of its own, the last 30, in kooka-logs (they stay after a restart), and on the SD card in Kookaburra/logs.
trap '' HUP PIPE
B=${0%/*}; KEEP=${KOOKA_KEEP:-$B}; D=${KOOKA_DIR:-/data/local/tmp}; M=${KOOKA_MEM:-/dev}; L=$D/kooka-menu.log; P=$D/kooka-wifi.pid; W=$M/kooka-menu.wait; K=$M/kooka-menu.pid
PATH=/system/bin:/vendor/bin:/sbin:$PATH; export PATH; unset TG_MOD_ID TG_RUN_DIR TG_DATA_DIR TG_CONFIG_FILE TG_RUN_ROOT TG_LAUNCHED_BY LD_PRELOAD
alive() { [ -f "$1" ] && read N _ <"$1" && [ -n "$N" ] && [ "$N" != $$ ] && grep -qE "kooka-wifi|kookaburra" "/proc/$N/cmdline" 2>/dev/null; }
alive "$K" && read _ T <"$K" && [ $(($(date +%s)-${T:-0})) -lt 5 ] && exit 0      # pressed twice in a row
alive "$W" && exit 0                                    # pressed twice: one waits already
echo $$ >"$W"; i=0; while { alive "$P" || alive "$K" || [ -n "$(pidof pcdisplay_bridge)" ]; } && [ $i -lt 45 ]; do sleep 1; i=$((i+1)); done      # the one before is still tidying up
rm -f "$W"; { alive "$P" || alive "$K"; } && exit 0
echo "$$ $(date +%s)" >"$K"; trap 'rm -f "$K"' EXIT              # until the message at the end is gone as well
keep() {                                                # FILE WHAT: into kooka-logs with the next number, and onto the card
  Q=$D/kooka-logs; mkdir -p "$Q" 2>/dev/null; NO=$(cat "$Q/number" 2>/dev/null); case "$NO" in ''|*[!0-9]*) NO=0;; esac; NO=$((NO+1)); echo $NO >"$Q/number"; NAME=$(printf '%04d' $NO)-$(date +%Y%m%d-%H%M%S)$2.log; cp "$1" "$Q/$NAME" 2>/dev/null
  I_=0; for f_ in $(ls -r "$Q"/*.log 2>/dev/null); do I_=$((I_+1)); [ $I_ -le 30 ] || rm -f "$f_"; done
  SD=${KOOKA_SDCARD:-/mnt/media_rw/sdcard0}; if grep -q " $SD " "${KOOKA_MOUNTS:-/proc/mounts}" 2>/dev/null; then mkdir -p "$SD/Kookaburra/logs" 2>/dev/null && cp "$1" "$SD/Kookaburra/logs/$NAME" 2>/dev/null; fi; sync; }
[ ! -f "$D/kooka-now.log" ] || keep "$D/kooka-now.log" -cut-off
[ ! -f "$D/kooka-now.log" ] || { { echo "-- cut off: what it had said until then"; cat "$D/kooka-now.log"; } >>"$L"; rm -f "$D/kooka-now.log"; }
for i in 2 1; do [ ! -f "$L.$i" ] || mv -f "$L.$i" "$L.$((i+1))"; done; [ ! -f "$L" ] || mv -f "$L" "$L.1"; rm -f "$D/kooka-stop"
# As a mod, nobody has tested the full-screen add-on on these goggles yet: once for each version. It tests itself, on memory of its own, without the radio or the panel.
if [ -n "$KOOKA_KEEP" ] && [ "$(cat "$KEEP/wide-for" 2>/dev/null)" != "$KOOKA_PACK_ID" ]; then
  rm -f "$KEEP/wide-ok"; timeout 20 sh -c 'KOOKA_WIDE_TEST=1 LD_PRELOAD=$1 exec "$0" -h' "${KOOKA_BRIDGE:-/vendor/tinkerglass/current/mods/pcdisplay/bin/pcdisplay_bridge}" "$B/wide.so" >"$D/kooka-wide-test" 2>&1
  US=$(sed -n 's/^wide-test: \([0-9]*\) us a picture.* 0 of [0-9]* places wrong.*/\1/p' "$D/kooka-wide-test"); [ -z "$US" ] || [ "$US" -ge 9000 ] || : >"$KEEP/wide-ok"; echo "$KOOKA_PACK_ID" >"$KEEP/wide-for"
fi
ID=; read ID <"$KEEP/vtx" 2>/dev/null; ID=${ID:--}; { date; echo "from the goggles' menu, VTX $ID"; grep -E "Cpus_allowed_list|Groups|Seccomp" /proc/self/status; cat /proc/self/cgroup; grep -E "MemAvail" /proc/meminfo; cat /proc/loadavg; [ -z "$KOOKA_KEEP" ] || { echo "mod $KOOKA_PACK_ID, firmware $(getprop ro.build.version.incremental)"; head -n 6 "$D/kooka-wide-test" 2>/dev/null | cut -c1-200; }; } >"$L" 2>&1
KOOKA_MENU=1 KOOKA_BIN=$B ${KOOKA_SH:-sh} "$B/kooka-wifi.sh" watch-both "$ID" >>"$L" 2>&1; R=$?
echo "ended: $R: $(tr '\n' ';' <"$D/kooka-wifi-result")" >>"$L"; cat "$D/kooka-wifi.log" >>"$L" 2>/dev/null; keep "$L"
# A new VTX is paired by the Wi-Fi chip. Then the same once more, with the main radio
if [ $R = 0 ] && grep -q "^next" "$D/kooka-wifi-result" && read ID <"$KEEP/vtx"; then mv -f "$L" "$L.1"; { date; echo "after pairing, VTX $ID"; } >"$L"; rm -f "$D/kooka-stop"
  KOOKA_MENU=1 KOOKA_BIN=$B ${KOOKA_SH:-sh} "$B/kooka-wifi.sh" watch-both "$ID" >>"$L" 2>&1; R=$?
  echo "ended: $R: $(tr '\n' ';' <"$D/kooka-wifi-result")" >>"$L"; cat "$D/kooka-wifi.log" >>"$L" 2>/dev/null; keep "$L"; fi
[ $R = 0 ] && exit 0
F=$(sed -n 's/^failed: //p' "$D/kooka-wifi-result" | head -n 1); case "$F" in stopped*) exit 0;; *"their Wi-Fi"*) F=wifi;; *"is open on the goggles"*) F=busy;; *"memory free"*) F=memory;; *"too hot"*|*"too warm"*) F=hot;; *"half an hour"*) F=time;; *) F=fail; ! grep -q "^restart needed" "$D/kooka-wifi.log" || F=restart;; esac
"${KOOKA_BRIDGE:-/vendor/tinkerglass/current/mods/pcdisplay/bin/pcdisplay_bridge}" -1 -H -b -s 1280x720 -p 5599 -l "$M/kooka-bridge.log" $KOOKA_BRIDGE_ARGS & BP=$!
KOOKA_NOTES=$B/notes.bin "$B/kooka-core" note $F -p 5599 >>"$L" 2>&1
i=0; while kill -0 $BP 2>/dev/null && [ $i -lt 5 ]; do sleep 1; i=$((i+1)); done; kill -TERM $BP 2>/dev/null; rm -f "$M/kooka-bridge.log"; echo "message: $F" >>"$L"
