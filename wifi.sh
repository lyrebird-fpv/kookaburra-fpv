#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles: their Wi-Fi chip sends the signal that GX goggles send, inside ordinary Wi-Fi packets on channels 157 and 161 together (40 MHz wide around 5795 MHz),
# while their main radio records it at 5805 MHz (capture.sh). At a low power setting, for about 3 seconds.
# This is the only part of the helper that transmits. A small program on the chip sends three packets, then 504 at exact times and then ends by itself (2.6 s), even if this script is killed. It is only in the chip's memory.
# kooka-wifi.sh call: the VTX test. The chip calls a VTX in bind mode instead, every 7.163 ms for 30 seconds at most, and the main radio records what comes back.
# kooka-wifi.sh bind 1234abcd: the bind test. The same calls, then the ones that make the VTX with this ID belong to these goggles, for about 50 seconds. OpenOFDM records 13 seconds at most, so the recording begins in step 3, and step 4 waits for it. It keeps 17 ms of every quarter second, and everything from second 9 on.
# kooka-wifi.sh watch 1234abcd / kooka-wifi.sh watch-bind 1234abcd: the live picture. kooka-rx receives without an end, kooka-core decodes while it comes in, tinkerglass's PC Display shows it, and the chip calls the VTX
# all the while, for KOOKA_LIVE seconds (300) at most; from the goggles' menu without a limit, until no VTX was there for KOOKA_IDLE seconds (600). The chip has leave for 3 seconds at a time only: when the program that renews it is gone, it falls silent by itself.
# kooka-wifi.sh watch-both 1234abcd: as from the goggles' own menu: looks for a bound VTX and one in bind mode by turns. With KOOKA_MENU=1 BACK on the goggles ends it, and KOOKA_BIN says where the programs are.
# The ID "-": none belongs to these goggles yet. One in bind mode says its ID, which is kept in KOOKA_KEEP/vtx then.
# None of the commands that write permanent settings are used. The chip's program and memory come fresh from a file, so a restart undoes everything.
trap '' HUP PIPE
JOB=wifi-timing; READY="is in the chip"; SENT="signal sent"; MB=192; [ "$1" != call ] || { JOB=wifi-call; READY="ms: calling"; SENT="all calls done"; MB=256; }
ID=; [ "$1" != bind ] || { JOB=wifi-bind; READY="ms: step 3"; SENT="all calls done"; MB=512; ID=$2; export KOOKA_SIEVE="250 17 9000" KOOKA_SECS=${KOOKA_SECS:-80} KOOKA_NEED=240 KOOKA_RING=36; }
D=${KOOKA_DIR:-/data/local/tmp}; B=${KOOKA_BIN:-$D}; KEEP=${KOOKA_KEEP:-$B}; Z=${KOOKA_ROOT:-}; P=$D/kooka-wifi.pid; E=$D/kooka-wifi-result; X=$D/kooka-stop; O=$D/kooka.iqp; G=$D/kooka-wifi.log; C=161; MID=159; F=5805
I=${KOOKA_NPI:-/system/bin/iwnpi}; W=$Z/data/misc/wifi/wifi_board_config.ini; N=$Z/sys/class/net/wlan0; UP=; MADE=; STOPPED=
rm -f "$E" "$G" "$O"; echo $$ >"$P"
nap() { sleep "$1" 2>/dev/null || sleep 1; }
say() { echo "$1"; echo "$1" >>"$G"; }
T=; command -v timeout >/dev/null 2>&1 && T="timeout 8"
npi() { A=$($T "$I" wlan0 "$@" 2>&1); say "iwnpi $*: $(echo "$A" | tr '\r\n' '  ')"; case "$A" in *"status 0 "*) return 0;; esac; return 1; }
quiet() {                                               # whatever happened: nothing goes on sending
  if [ -n "$UP" ]; then npi tx_stop; npi stop; ip link set wlan0 down 2>>"$G"; UP=; fi
  [ -z "$MADE" ] || rm -f "$W"; MADE=; }
trap 'quiet; rm -f "$P"' EXIT
fail() { quiet; say "$1"; echo "failed: $1" >>"$E"; exit 1; }
case "$1" in watch) JOB=wifi-live; ID=$2;; watch-bind) JOB=wifi-live-bind; ID=$2;; watch-both) JOB=wifi-live-both; ID=$2;; esac; WATCH=; case $JOB in wifi-live*) WATCH=1;; esac
[ $JOB != wifi-bind ] && [ -z "$WATCH" ] || case "$ID" in -) [ $JOB = wifi-live-both ] || fail "the VTX's ID has 8 digits";; ????????) case "$ID" in *[!0-9a-f]*) fail "the VTX's ID has 8 digits";; esac;; *) fail "the VTX's ID has 8 digits";; esac
# From the goggles' menu the main radio transmits as well as it receives (Sparrow, 4 dBm at most, with its own protections), unless the menu says Wi-Fi. It looks for all VTXs that belong to these goggles (KOOKA_KEEP/vtxs, the last one first), and for one in bind mode. If the radio's programs are another version than the one that was measured, it is the Wi-Fi chip.
MAIN=; CORE=$B/kooka-core; RXP=$B/kooka-rx; SEND=$(sed -n 's/^transmitter=//p' "$KEEP/settings" 2>/dev/null); SEND=${SEND:-0}
if [ -n "$KOOKA_MENU" ] && [ "$SEND" = 0 ] && [ -x "$B/kooka-main-rx" ]; then H_=$(sha256sum "$Z/vendor/modem_firmware/sparrow2/za530_pro/scp.img" 2>/dev/null)
  if [ "${H_%% *}" = ${KOOKA_SCP:-0d657898803c000be759d0dd84d4c01bb9e3d3cfa3500a09168e4df65e20ee29} ]; then MAIN=1; CORE=$B/kooka-main-core; RXP=$B/kooka-main-rx; else say "these goggles have another version of the radio's sensor program, so the Wi-Fi chip sends"; fi; fi
if [ -n "$MAIN" ]; then say "transmitting: main radio"; else
[ -x "$I" ] || fail "the goggles have no iwnpi tool"
[ -n "$KOOKA_HOOK" ] || [ -x "${KOOKA_VIEW:-/vendor/tinkerglass/current/mods/open_ofdm/bin/open_ofdm_view}" ] || fail "OpenOFDM is not installed: add it on the tinkerglass page first"
[ -z "$(pidof open_ofdm_view)" ] || fail "OpenOFDM is open on the goggles: leave it with BACK first"
[ -z "$(pidof hostapd)$(pidof wpa_supplicant)" ] || fail "the goggles are using their Wi-Fi. Turn off the hotspot, Screen Cast or Wi-Fi on them first"; fi
[ ! -e "$X" ] || fail "stopped before it began"
BR=${KOOKA_BRIDGE:-/vendor/tinkerglass/current/mods/pcdisplay/bin/pcdisplay_bridge}; RX=; LV=; BP=; SN=; CODE=; FED=; LOGS="kooka-live.log kooka-rx.log kooka-wifi-send.log"
closed() { [ -n "$KOOKA_MENU" ] && [ -n "$BP" ] && [ -z "$CODE" ] && ! kill -0 $BP 2>/dev/null && { wait $BP; CODE=$?; say "the display ended: $CODE"; }; [ -n "$CODE" ]; }      # BACK on the goggles ends the display, and with it everything
gone() { i=0; while kill -0 $1 2>/dev/null && [ $i -lt $2 ]; do sleep 1; i=$((i+1)); done; ! kill -0 $1 2>/dev/null; }
unwatch() {                                             # the parts of the live picture, in the order that leaves nothing on: first the calls, then the radio, then the screen
  closed; [ -z "$SN" ] || { [ -e "$X" ] || { : >"$X"; STOPPED=1; }; gone $SN 20 || kill -KILL $SN 2>/dev/null; SN=; }
  if [ -n "$RX" ]; then kill -TERM $RX 2>/dev/null; if ! gone $RX 60; then kill -KILL $RX; fi; if ! grep -qE "^radio: (back|NOT)" "$D/kooka-rx.log"; then "$RXP" stock >>"$D/kooka-rx.log" 2>&1; fi; grep "^radio: " "$D/kooka-rx.log" | tail -n 1 >"$D/kooka-radio"; RX=; fi
  [ -z "$LV" ] || { [ -n "$FED" ] || kill -TERM $LV 2>/dev/null; gone $LV 10 || kill -KILL $LV 2>/dev/null; LV=; }
  [ -z "$BP" ] || { gone $BP 4 || kill -TERM $BP 2>/dev/null; gone $BP 5 || kill -KILL $BP 2>/dev/null; BP=; rm -f "$D/kooka-show.pid"; }
  rm -f "$D/kooka-pipe"; [ -z "$STOPPED" ] || { rm -f "$X"; STOPPED=; }; }
store() { for f in $LOGS; do [ ! -L "$D/$f" ] || { rm -f "$D/$f"; [ ! -f "$M/$f" ] || { cat "$M/$f" >"$D/$f"; rm -f "$M/$f"; }; }; done; rm -f "$D/kooka-now.log" "$M/kooka-osd" "$M/kooka-ask" "$M/kooka-heat"; }      # from memory to the storage
if [ -n "$WATCH" ]; then
  [ -x "$BR" ] || fail "tinkerglass's PC Display is not installed"
  [ -z "$(pidof pcdisplay_bridge)" ] || fail "PC Display is open on the goggles: leave it with BACK first"
  FREE=$(sed -n 's/^MemAvailable: *\([0-9]*\).*/\1/p' /proc/meminfo); [ "${FREE:-999999}" -gt $([ -n "$MAIN" ] && echo 74000 || echo 70000) ] || fail "the goggles have only $((FREE/1000)) MB of memory free. Restart them first"
fi
if [ -n "$WATCH" ]; then                                 # the display first: it says what is going on while the rest starts
  trap 'unwatch; quiet; store; rm -f "$P"' EXIT; fail() { unwatch; quiet; store; say "$1"; cat "$D/kooka-radio" >>"$E" 2>/dev/null; echo "failed: $1" >>"$E"; exit 1; }
  M=${KOOKA_MEM:-/dev}; rm -f "$D/kooka-pipe" "$D/kooka-radio" "$M/kooka-link"; echo start >"$M/kooka-state"; mkfifo "$D/kooka-pipe" || fail "no pipe could be made"
  PL=; rm -f "$M/kooka-wide.log"; [ ! -f "$KEEP/wide-ok" ] || [ "${FREE:-999999}" -lt $([ -n "$MAIN" ] && echo 80000 || echo 74000) ] || PL=$B/wide.so      # the whole panel, where add.sh found that it works
  # What the three programs say goes into memory while they run: a write to the storage can take a third of a second, and the samples do not wait. Copied every 20 s while there is no picture, for the case that the goggles stop.
  for f in $LOGS; do rm -f "$D/$f" "$M/$f"; ln -s "$M/$f" "$D/$f"; done; rm -f "$M/kooka-osd" "$M/kooka-ask"; TRY=1
  while :; do
    if [ -n "$PL" ]; then export LD_PRELOAD=$PL; fi; KOOKA_OSD=$M/kooka-osd KOOKA_FONT=$B/font.bin nice -n $([ -n "$MAIN" ] && echo -16 || echo -10) "$BR" -1 -H ${KOOKA_MENU:+-b} -s 1280x720 -p 5599 -l "$M/kooka-bridge.log" $KOOKA_BRIDGE_ARGS >/dev/null 2>&1 & BP=$!; unset LD_PRELOAD; echo "$BP" >"$D/kooka-show.pid"
    KOOKA_CARD=${KOOKA_MENU:+${KOOKA_SDCARD:-/mnt/media_rw/sdcard0}} KOOKA_SET=${KOOKA_MENU:+$KEEP/settings} KOOKA_ASK=$M/kooka-ask KOOKA_GOGGLES=$SEND KOOKA_HEAT=${MAIN:+$M/kooka-heat} KOOKA_ENDS=${MAIN:+${KOOKA_LAST:-1790}} KOOKA_SHOW=$(cat "$KEEP/show" 2>/dev/null || echo ro) KOOKA_OSD=$M/kooka-osd KOOKA_LINK=$M/kooka-link KOOKA_STATE=$M/kooka-state KOOKA_SAMPLE=${KOOKA_MENU:+$D/kooka-logs/video.sample} KOOKA_NOTES=$B/notes.bin nice -n -8 "$CORE" live "$D/kooka-pipe" -p 5599 -j 4 >"$D/kooka-live.log" 2>&1 & LV=$!
    i=0; while kill -0 $LV 2>/dev/null && [ $i -lt 40 ] && ! closed && ! grep -q "ready for the radio" "$D/kooka-live.log"; do sleep 1; i=$((i+1)); done
    # The first start after the goggles' menu has begun anew can be too slow for the display: once more, unless it was BACK
    [ $TRY = 1 ] && [ ! -e "$X" ] && grep -q "PC Display did not answer" "$D/kooka-live.log" && ! grep -q "Back clicked" "$M/kooka-bridge.log" 2>/dev/null || break
    say "watch: the display did not answer, once more"; cat "$D/kooka-live.log" >>"$G"; TRY=2; kill -KILL $LV 2>/dev/null; gone $BP 3 || kill -TERM $BP 2>/dev/null; gone $BP 5 || kill -KILL $BP 2>/dev/null; wait $LV $BP 2>/dev/null; LV=; BP=; CODE=; rm -f "$M/kooka-bridge.log" "$M/kooka-osd"; sleep 2
  done
  grep -q "ready for the radio" "$D/kooka-live.log" || { cat "$D/kooka-live.log" >>"$G"; ! closed || fail "stopped"; fail "$(sed -n 's/^failed: //p' "$D/kooka-live.log" | head -n 1 | grep . || echo "the display did not start")"; }
fi
if [ -z "$MAIN" ]; then
if [ ! -e "$N" ]; then                                   # the driver, as tinkerglass's Network mod loads it
  [ -e "$W" ] || { cp "$Z/vendor/firmware/wifi_board_ww.ini" "$W" 2>>"$G" && chmod 644 "$W" && MADE=1; }
  [ -d "$Z/sys/module/cfg80211" ] || insmod "$Z/system/lib/modules/cfg80211.ko" 2>>"$G"
  [ -d "$Z/sys/module/sprdwl_ng" ] || insmod "$Z/system/lib/modules/sprdwl_ng.ko" 2>>"$G"
  i=0; while [ ! -e "$N" ] && [ $i -lt 12 ]; do sleep 1; i=$((i+1)); done
  [ -e "$N" ] || fail "the Wi-Fi driver did not start"
fi
UP=1; ip link set wlan0 up 2>>"$G" || fail "the Wi-Fi did not switch on"
nap 0.5
npi start || fail "the Wi-Fi chip did not enter its test mode"
npi set_channel $C $MID || fail "the Wi-Fi chip did not take channel $C"
npi get_channel; case "$A" in *primary_channel:$C,center_channel:$MID*) ;; *) fail "the Wi-Fi chip is not on channel $C, so nothing was sent";; esac
POW=5; [ -z "$KOOKA_MENU" ] || case "$SEND" in 10) POW=10;; 15) POW=15;; 20) POW=20;; esac      # chosen in the goggles' own menu; low is where it starts
npi set_tx_power $POW || fail "the Wi-Fi chip did not take the power setting, so nothing was sent"
for c in set_cbw set_sbw set_gi; do npi $c 1 || fail "the Wi-Fi chip did not take the width of 40 MHz, so nothing was sent"; done
fi
[ -x "$CORE" ] || fail "the helper's program is missing"
[ ! -e "$X" ] || fail "stopped before anything was sent"
if [ -n "$WATCH" ]; then
  LONG=$((${KOOKA_LIVE:-300}+90)); if [ -n "$KOOKA_MENU" ] && [ -z "$KOOKA_LIVE" ]; then KOOKA_IDLE=${KOOKA_IDLE:-600}; export KOOKA_IDLE; LONG=90000; else unset KOOKA_IDLE; fi
  say "watch: starting the radio"; R0=$(sed -n 's/^live: ring //p' "$D/kooka-live.log")
  if [ -n "$MAIN" ]; then CALLS=; for v in $(cat "$KEEP/vtx" "$KEEP/vtxs" 2>/dev/null); do case "$v" in *[!0-9a-f]*) continue;; ????????) ;; *) continue;; esac; case "$CALLS" in *"calls-$v.bin"*|*bin*bin*bin*bin*bin*) continue;; esac      # five at most: each costs 4 MB
      [ -s "$B/calls-$v.bin" ] || "$CORE" sparrow-calls "$B/calls-$v.bin" "$v" >>"$G" 2>&1 || { rm -f "$B/calls-$v.bin"; fail "the calls could not be made"; }; CALLS="$CALLS $B/calls-$v.bin"; done
    [ -s "$B/calls-any.bin" ] || "$CORE" sparrow-calls "$B/calls-any.bin" any >>"$G" 2>&1 || { rm -f "$B/calls-any.bin"; fail "the calls could not be made"; }; say "known VTXs: $(echo "$CALLS" | grep -o "calls-[0-9a-f]*" | cut -c7- | tr '\n' ' ')"
    SPARROW_FW=$B SPARROW_CALLS=$CALLS SPARROW_ANY=$B/calls-any.bin SPARROW_MAKE=$CORE SPARROW_KEEP=$KEEP SPARROW_STATE=$M/kooka-state SPARROW_LINK=$M/kooka-link SPARROW_HEAT=$M/kooka-heat SPARROW_IDLE=${KOOKA_IDLE:-600} KOOKA_RING=$R0 "$RXP" $F ${KOOKA_GAIN:-10} "$D/kooka-pipe" $LONG "$X" >"$D/kooka-rx.log" 2>&1 & RX=$!
  else KOOKA_RING=$R0 "$RXP" $F ${KOOKA_GAIN:--28} "$D/kooka-pipe" $LONG "$X" >"$D/kooka-rx.log" 2>&1 & RX=$!; fi
  i=0; while kill -0 $RX 2>/dev/null && [ $i -lt 60 ] && [ ! -e "$X" ] && ! closed && ! grep -q "the radio sends" "$D/kooka-live.log"; do sleep 1; i=$((i+1)); done
  if ! grep -q "the radio sends" "$D/kooka-live.log"; then MSG=$(sed -n 's/^failed: //p' "$D/kooka-rx.log" | head -n 1); cat "$D/kooka-rx.log" >>"$G"; [ ! -e "$X" ] || fail "stopped"; ! closed || fail "stopped"; fail "${MSG:-the radio did not start}"; fi
  FED=1; if [ -n "$MAIN" ]; then echo "the main radio sends the calls itself: see rx" >"$D/kooka-wifi-send.log"; else KOOKA_DIR=$D KOOKA_ASK=$M/kooka-ask KOOKA_STATE=$M/kooka-state KOOKA_VTX=$KEEP/vtx nice -n -5 "$B/kooka-core" $JOB "$M/kooka-link" $ID >"$D/kooka-wifi-send.log" 2>&1 & SN=$!; fi; WAS=; NOW=; n=0
  # Written down every 20 s while there is no picture, and as soon as one is gone, unless the craft was armed (writing can hold everything up): if the goggles are switched off then, the flight is still in the logs
  flying() { case "$(grep -E "^live: [0-9.]+ s: (not )?armed" "$M/kooka-live.log" 2>/dev/null | tail -n 1)" in *"not armed"*|"") return 1;; esac; }
  while { [ -n "$MAIN" ] || kill -0 $SN 2>/dev/null; } && kill -0 $RX 2>/dev/null && kill -0 $LV 2>/dev/null; do sleep 1; n=$((n+1)); BEFORE=$NOW; NOW=$(cat "$M/kooka-state" 2>/dev/null); { [ "$NOW" = on ] || { [ $((n%20)) != 0 ] && { [ "$BEFORE" != on ] || flying; }; }; } || (for f in $LOGS; do echo "-- $f"; cat "$M/$f"; done >"$D/kooka-now.log" 2>/dev/null) & [ -z "$KOOKA_MENU" ] || continue; NEW=$(grep -o "state: .*" "$D/kooka-wifi-send.log" | tail -n 1); [ "$NEW" = "$WAS" ] || { [ -z "$NEW" ] || echo "$NEW"; WAS=$NEW; }; NEW=$(tail -n 1 "$D/kooka-live.log"); case "$NEW" in "live "*s:*) echo "$NEW";; esac; done
  ASKED=; [ ! -e "$X" ] || ASKED=yes; if closed; then ASKED=yes; [ -e "$X" ] || { : >"$X"; STOPPED=1; }; fi      # Stop ends all three at about the same time: none of them has failed then
  Y=; [ -n "$ASKED" ] || kill -0 $RX 2>/dev/null || { Y=$(sed -n 's/^failed: //p' "$D/kooka-rx.log" | head -n 1); [ -n "$Y" ] || { [ -n "$MAIN" ] && grep -q "^state: no VTX for a long time" "$D/kooka-rx.log"; } || Y="the radio stopped"; }; [ -n "$ASKED" ] || kill -0 $LV 2>/dev/null || Y=${Y:-the display stopped}; [ -z "$Y" ] || { : >"$X"; STOPPED=1; }
  unwatch; for f in wifi-send live rx; do echo "-- $f"; cat "$D/kooka-$f.log"; done >>"$G"; echo "-- display" >>"$G"; grep -vE "desc\\+0x" "$M/kooka-bridge.log" 2>/dev/null | tail -n 30 >>"$G"; cat "$M/kooka-wide.log" >>"$G" 2>/dev/null; rm -f "$M/kooka-wide.log" "$M/kooka-bridge.log" "$M/kooka-link" "$M/kooka-state"
  [ -n "$MAIN" ] || grep -qE "^all calls done|^failed: " "$D/kooka-wifi-send.log" || { echo "failed: the calling program was ended from outside" >>"$D/kooka-wifi-send.log"; HURT=1; }
  if [ -n "$HURT" ] || grep -qE "no answer|got stuck|NOT as before" "$D/kooka-wifi-send.log"; then say "restart needed"; { echo "-- what the chip and its driver said"; dmesg 2>/dev/null | grep -iE "sprd|WCN|sc2355|sdiohal" | grep -vE "iwnpi\]|NPI_MSG|loopcheck" | tail -n 120; } >>"$G"; fi
  quiet; cat "$D/kooka-wifi-send.log"; grep -vE "^live +[0-9]" "$D/kooka-live.log"; grep -E "^(failed|radio):" "$D/kooka-rx.log"; cat "$D/kooka-radio" >>"$E"
  if grep -q "^RESULT: live" "$D/kooka-live.log"; then [ "$ASKED" != yes ] || echo "ended by Stop"; fi
  L=$(sed -n 's/^failed: [0-9]* ms: //p;s/^failed: //p' "$D/kooka-wifi-send.log" | head -n 1); [ -z "$Y" ] || fail "$Y"; [ -z "$L" ] || [ "$ASKED" = yes ] || fail "$L"; [ "$ASKED" != yes ] || { echo stopped >>"$E"; }
  echo ok >>"$E"; exit 0
fi
KOOKA_DIR=$D "$B/kooka-core" $JOB "$O" $ID >"$D/kooka-wifi-send.log" 2>&1 & S=$!       # loads the signal, waits for the recording, sends, tidies up
i=0; while kill -0 $S 2>/dev/null && [ $i -lt 90 ] && ! grep -q "$READY" "$D/kooka-wifi-send.log"; do sleep 1; i=$((i+1)); done
R=1
[ $JOB = wifi-timing ] || { i=0; while kill -0 $S 2>/dev/null && [ $i -lt 4 ] && [ ! -e "$X" ]; do sleep 1; i=$((i+1)); done; }      # a VTX looks through its channels first
if grep -q "$READY" "$D/kooka-wifi-send.log" && [ ! -e "$X" ] && { [ $JOB != wifi-call ] || kill -0 $S 2>/dev/null; }; then KOOKA_MB=$MB sh "$D/kooka-capture.sh" $F >"$D/kooka-wifi-cap.log" 2>&1; R=$?; else : >"$D/kooka-wifi-cap.log"; fi
[ $R = 0 ] || [ -e "$X" ] || { : >"$X"; STOPPED=1; }      # no recording: the sender need not wait for one
i=0; while kill -0 $S 2>/dev/null && [ $i -lt 45 ]; do sleep 1; i=$((i+1)); done; kill -KILL $S 2>/dev/null
[ -z "$STOPPED" ] || rm -f "$X"
cat "$D/kooka-wifi-send.log" >>"$G"; cat "$D/kooka-wifi-send.log"
if grep -qE "no answer|got stuck|NOT " "$D/kooka-wifi-send.log"; then say "restart needed"
  { echo "-- what the chip and its driver said"; dmesg 2>/dev/null | grep -iE "sprd|WCN|sc2355|sdiohal" | grep -vE "iwnpi\]|NPI_MSG|loopcheck" | tail -n 120; } >>"$G"      # before anything restarts the chip
fi
quiet
cat "$D/kooka-wifi-cap.log"; grep "^radio: " "$D/kooka-wifi-cap.log" | tail -n 1 >"$E"
[ ! -e "$X" ] || fail "stopped"
L=$(sed -n 's/^failed: //p' "$D/kooka-wifi-send.log" | head -n 1); C=$(sed -n 's/^failed: //p' "$D/kooka-result" 2>/dev/null)
if [ $R != 0 ]; then [ -n "$(cat "$D/kooka-wifi-cap.log")" ] && fail "${C:-the recording did not work}"; fail "${L:-the signal did not get into the Wi-Fi chip}"; fi
grep -q "$SENT" "$D/kooka-wifi-send.log" || fail "${L:-the Wi-Fi chip did not send the signal}"
echo ok >>"$E"
