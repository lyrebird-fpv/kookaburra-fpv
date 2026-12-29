#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles: the tests of Kookaburra's other way to transmit, through the goggles' main radio. Everything it uses is in the folder that it lies in; it leaves nothing running.
#   sparrow.sh check         the radio's protections and a practice run; the amplifier stays off
#   sparrow.sh listen ID     the picture through the new radio program, which cannot transmit; the VTX is called by the Wi-Fi chip, as Kookaburra does it otherwise, at its low setting.
#                            It looks for the VTX with this ID and for one in bind mode by turns, as KOOKABURRA in the goggles' menu does. ID "-": none is known yet. The one that it found is in the file vtx.
#   sparrow.sh send ID SECS [FREEZE]  the picture, and the calls through the main radio at 4 dBm at most
# ID: of the VTX that belongs to these goggles. Every way out gives the radio back.
trap '' HUP PIPE
B=${0%/*}; D=$B; M=${KOOKA_MEM:-/dev}; X=$D/stop; E=$D/result; P=$D/pid; G=$D/log; I=${KOOKA_NPI:-/system/bin/iwnpi}; Z=${KOOKA_ROOT:-}; W=$Z/data/misc/wifi/wifi_board_config.ini; N=$Z/sys/class/net/wlan0
V=${KOOKA_VENDOR:-/vendor/tinkerglass/current/mods}; BR=${KOOKA_BRIDGE:-$V/pcdisplay/bin/pcdisplay_bridge}; UP=; MADE=; RX=; LV=; BP=; SN=; LOGS="live rx calls"; export SPARROW_FW=$B; SECS=${3:-20}; [ "$1" != listen ] || { SECS=170; SEEN=40; }
rm -f "$E" "$G"; say() { echo "$1"; echo "$1" >>"$G"; }
if [ -f "$P" ] && read O <"$P" && [ -n "$O" ] && grep -q "sparrow" "/proc/$O/cmdline" 2>/dev/null; then echo "failed: another test is still running"; exit 1; fi; echo $$ >"$P"
T=; command -v timeout >/dev/null 2>&1 && T="timeout 8"
npi() { A=$($T "$I" wlan0 "$@" 2>&1); echo "iwnpi $*: $(echo "$A" | tr '\r\n' '  ')" >>"$G"; case "$A" in *"status 0 "*) return 0;; esac; return 1; }
gone() { i=0; while kill -0 $1 2>/dev/null && [ $i -lt $2 ]; do sleep 1; i=$((i+1)); done; ! kill -0 $1 2>/dev/null; }
# whatever happened: first the calls end, then the radio is given back, then the screen
tidy() { trap '' INT TERM
  [ -z "$SN" ] || { : >"$X"; gone $SN 20 || kill -KILL $SN 2>/dev/null; SN=; }
  if [ -n "$RX" ]; then kill -TERM $RX 2>/dev/null; if ! gone $RX 60; then kill -KILL $RX; "$B/sparrow-rx" stock >>"$D/rx.log" 2>&1; fi; grep -E "^radio: (back|NOT)" "$D/rx.log" | tail -n 1 >"$D/radio"; RX=; fi
  [ -z "$LV" ] || { gone $LV 10 || kill -KILL $LV 2>/dev/null; LV=; }; [ -z "$BP" ] || { gone $BP 4 || kill -TERM $BP 2>/dev/null; gone $BP 5 || kill -KILL $BP 2>/dev/null; BP=; }
  if [ -n "$UP" ]; then npi tx_stop; npi stop; ip link set wlan0 down 2>>"$G"; UP=; fi; [ -z "$MADE" ] || rm -f "$W"; MADE=
  for f in $LOGS; do [ ! -L "$D/$f.log" ] || { rm -f "$D/$f.log"; [ ! -f "$M/sparrow-$f.log" ] || { cat "$M/sparrow-$f.log" >"$D/$f.log"; rm -f "$M/sparrow-$f.log"; }; }; done; rm -f "$D/pipe" "$M"/sparrow-*; }
done_() { tidy; rm -f "$P" "$X"; }; trap done_ EXIT; trap 'exit 1' INT TERM
fail() { tidy; for f in $LOGS; do [ ! -f "$D/$f.log" ] || { echo "-- $f"; cat "$D/$f.log"; } >>"$G"; done; say "$1"; cat "$D/radio" 2>/dev/null; echo "failed: $1" >>"$E"; echo "failed: $1"; exit 1; }
[ ! -e "$X" ] || fail "stopped before it began"; rm -f "$D"/*.log.old "$D/radio"; for f in $LOGS; do rm -f "$D/$f.log"; done
# Nothing else may have the radio
for p in open_ofdm_view fpvos_view kooka-rx; do [ -z "$(pidof $p)" ] || fail "another program is using the goggles' radio ($p). Leave it with BACK first, and wait half a minute"; done
[ -z "$(pidof pcdisplay_bridge)" ] || fail "PC Display or KOOKABURRA is open on the goggles: leave it with BACK first"
# Where the temperatures are is known for one version of the radio's sensor program only
sensors_known() { S_=$(sha256sum "$Z/vendor/modem_firmware/sparrow2/za530_pro/scp.img" 2>/dev/null); [ "${S_%% *}" = ${KOOKA_SCP:-0d657898803c000be759d0dd84d4c01bb9e3d3cfa3500a09168e4df65e20ee29} ] || fail "these goggles have another version of the radio's sensor program, so nothing is sent"; }
if [ "$1" = check ]; then sensors_known
  say "check: the radio's protections, amplifier off"; "$B/sparrow-rx" audit >"$D/rx.log" 2>&1; R=$?; cat "$D/rx.log" | tee -a "$G"; [ ! -e "$X" ] || fail "stopped"; BAD=; [ $R = 0 ] || BAD=$(sed -n 's/^failed: //p' "$D/rx.log" | head -n 1 | grep . || echo "the check did not finish")
  # Where do these goggles keep their temperatures? Read for a minute, beside what the goggles' own system says
  if grep -q "^calibration tables" "$D/rx.log"; then say "check: reading the temperature sensors, amplifier off"; rm -f "$D/sensors.bin" "$D/sensors.txt"
    { getprop ro.build.version.incremental; for q in $Z/vendor/modem_firmware/sparrow2/scp.img $Z/vendor/modem_firmware/sparrow2/*/scp.img; do [ -f "$q" ] && sha256sum "$q"; done; ls -l $Z/vendor/modem_firmware/sparrow2 $Z/vendor/modem_firmware/sparrow2/*/; logcat -d 2>/dev/null | grep -iE "temp|therm" | tail -n 60; } >"$D/sensors.txt" 2>/dev/null
    ( while [ ! -e "$X" ] && [ -e "$P" ] && [ ! -e "$D/sensors.end" ]; do cat /proc/uptime; for q in $Z/sys/class/thermal/thermal_zone*; do echo "$(cat $q/type) $(cat $q/temp)"; done; for q in $Z/sys/class/hwmon/hwmon*; do for t in $q/temp*_input; do [ -f "$t" ] && echo "$(cat $q/name) ${t##*/} $(cat $t)"; done; done; sleep 4; done ) >>"$D/sensors.txt" 2>/dev/null & TZ_=$!
    "$B/sparrow-rx" sensors "$D/sensors.bin" "$X" 4 >"$D/rx2.log" 2>&1; : >"$D/sensors.end"; wait $TZ_ 2>/dev/null; rm -f "$D/sensors.end"; cat "$D/rx2.log" | tee -a "$G"; sed -n '1,40p' "$D/sensors.txt" >>"$G"; [ ! -e "$X" ] || fail "stopped"; fi
  [ -z "$BAD" ] || fail "$BAD"
  say "check: the practice run, amplifier off"; "$B/sparrow-core" sparrow-calls "$D/calls.bin" 12345678 >>"$G" 2>&1 || fail "the calls could not be made"
  "$B/sparrow-rx" dry "$D/calls.bin" >"$D/rx.log" 2>&1; R=$?; rm -f "$D/calls.bin"; cat "$D/rx.log" | tee -a "$G"; [ ! -e "$X" ] || fail "stopped"; [ $R = 0 ] || fail "$(sed -n 's/^failed: //p' "$D/rx.log" | head -n 1 | grep . || echo "the practice run did not finish")"
  grep -q "^radio: back to normal" "$D/rx.log" && echo ok >"$E"; say "check: all good"; exit 0; fi
case "$1" in listen|send) ;; *) fail "check, listen or send";; esac
case "$2" in -) [ "$1" = listen ] || fail "no VTX is known yet: do step 1 first";; ????????) case "$2" in *[!0-9a-f]*) fail "the VTX's ID has 8 digits";; esac;; *) fail "the VTX's ID has 8 digits";; esac; ID=$2
[ -x "$BR" ] || fail "tinkerglass's PC Display is not installed"
FREE=$(sed -n 's/^MemAvailable: *\([0-9]*\).*/\1/p' /proc/meminfo); [ "${FREE:-999999}" -gt ${KOOKA_NEED_KB:-74000} ] || fail "the goggles have only $((FREE/1000)) MB of memory free. Restart them first"
if [ "$1" = listen ]; then [ -x "$I" ] || fail "the goggles have no iwnpi tool"; [ -z "$(pidof hostapd)$(pidof wpa_supplicant)" ] || fail "the goggles are using their Wi-Fi. Turn off the hotspot, Screen Cast or Wi-Fi on them first"; fi
[ "$1" != send ] || sensors_known; [ "$1" != send ] || "$B/sparrow-core" sparrow-calls "$D/calls.bin" "$ID" >>"$G" 2>&1 || fail "the calls could not be made"
rm -f "$D/pipe" "$D"/saw.bin* "$M"/sparrow-*; mkfifo "$D/pipe" || fail "no pipe could be made"; echo start >"$M/sparrow-state"; for f in $LOGS; do ln -s "$M/sparrow-$f.log" "$D/$f.log"; done
nice -n -10 "$BR" -1 -H -s 1280x720 -p 5599 -l "$M/sparrow-bridge.log" $KOOKA_BRIDGE_ARGS >/dev/null 2>&1 & BP=$!
KOOKA_SAW=$D/saw.bin KOOKA_SHOW=ro KOOKA_LINK=$M/sparrow-link KOOKA_STATE=$M/sparrow-state KOOKA_NOTES=$B/notes.bin nice -n -8 "$B/sparrow-core" live "$D/pipe" -p 5599 -j 4 >"$D/live.log" 2>&1 & LV=$!
i=0; while kill -0 $LV 2>/dev/null && [ $i -lt 40 ] && ! grep -q "ready for the radio" "$D/live.log"; do sleep 1; i=$((i+1)); done; grep -q "ready for the radio" "$D/live.log" || fail "$(sed -n 's/^failed: //p' "$D/live.log" | head -n 1 | grep . || echo "the display did not start")"
if [ "$1" = listen ]; then                               # the Wi-Fi chip, as in Kookaburra's own script
  if [ ! -e "$N" ]; then [ -e "$W" ] || { cp "$Z/vendor/firmware/wifi_board_ww.ini" "$W" 2>>"$G" && chmod 644 "$W" && MADE=1; }
    [ -d "$Z/sys/module/cfg80211" ] || insmod "$Z/system/lib/modules/cfg80211.ko" 2>>"$G"; [ -d "$Z/sys/module/sprdwl_ng" ] || insmod "$Z/system/lib/modules/sprdwl_ng.ko" 2>>"$G"
    i=0; while [ ! -e "$N" ] && [ $i -lt 12 ]; do sleep 1; i=$((i+1)); done; [ -e "$N" ] || fail "the Wi-Fi driver did not start"; fi
  UP=1; ip link set wlan0 up 2>>"$G" || fail "the Wi-Fi did not switch on"; sleep 1; npi start || fail "the Wi-Fi chip did not enter its test mode"
  npi set_channel 161 159 || fail "the Wi-Fi chip did not take channel 161"; npi get_channel; case "$A" in *primary_channel:161,center_channel:159*) ;; *) fail "the Wi-Fi chip is not on channel 161, so nothing was sent";; esac
  npi set_tx_power 5 || fail "the Wi-Fi chip did not take the power setting, so nothing was sent"; for c in set_cbw set_sbw set_gi; do npi $c 1 || fail "the Wi-Fi chip did not take the width of 40 MHz, so nothing was sent"; done; fi
[ ! -e "$X" ] || fail "stopped"
CALLS=; [ "$1" != send ] || CALLS=$D/calls.bin; rm -f "$D"/samples.bin*; say "$1: starting the radio, VTX known: $([ "$ID" = - ] && echo no || echo yes)"
R0=$(sed -n 's/^live: ring //p' "$D/live.log"); if [ -n "$CALLS" ]; then export SPARROW_CALLS=$CALLS SPARROW_STATE=$M/sparrow-state; fi
SPARROW_FREEZE=$4 KOOKA_RING=$R0 SPARROW_LINK=$M/sparrow-link SPARROW_DUMP=$D/samples.bin SPARROW_IDLE=$([ "$1" = send ] && echo 120 || echo 0) "$B/sparrow-rx" 5805 ${KOOKA_GAIN:-10} "$D/pipe" $((SECS+$([ "$1" = listen ] && echo 90 || echo 0))) "$X" >"$D/rx.log" 2>&1 & RX=$!
i=0; while kill -0 $RX 2>/dev/null && [ $i -lt 90 ] && [ ! -e "$X" ] && ! grep -q "the radio sends" "$D/live.log"; do sleep 1; i=$((i+1)); done
if ! grep -q "the radio sends" "$D/live.log"; then [ ! -e "$X" ] || fail "stopped"; fail "$(sed -n 's/^failed: //p' "$D/rx.log" | head -n 1 | grep . || echo "the radio did not start")"; fi
say "$1: the radio runs"
if [ "$1" = listen ]; then [ "$ID" = - ] || echo "$ID" >"$D/vtx"; [ "$ID" != - ] || rm -f "$D/vtx"; KOOKA_LIVE=$SECS KOOKA_DIR=$D/k KOOKA_STATE=$M/sparrow-state KOOKA_VTX=$D/vtx nice -n -5 "$B/sparrow-core" wifi-live-both "$M/sparrow-link" $ID >"$D/calls.log" 2>&1 & SN=$!; C=calls; else C=rx; fi
WAS=; ON=0; w() { [ "$1" = listen ] && { kill -0 $SN 2>/dev/null; return; }; return 0; }
while w "$1" && kill -0 $RX 2>/dev/null && kill -0 $LV 2>/dev/null && [ ! -e "$X" ]; do sleep 1; L=$(grep -o "state: .*" "$D/$C.log" | tail -n 1); [ "$L" = "$WAS" ] || { [ -z "$L" ] || echo "$L"; WAS=$L; }; L=$(tail -n 1 "$D/live.log"); case "$L" in "live "*s:*) echo "$L";; esac
  [ "$1" != listen ] || [ "$WAS" != "state: connected" ] || { ON=$((ON+1)); [ $ON -lt ${KOOKA_SEEN:-$SEEN} ] || break; }; done      # seen for long enough
ASK=; [ ! -e "$X" ] || ASK=1; if [ "$1" = listen ]; then mkdir -p "$D/k"; : >"$D/k/kooka-stop"; SNW=$SN; gone $SNW 20 || kill -KILL $SNW; SN=; rm -rf "$D/k"; fi
tidy; for f in $LOGS; do [ ! -f "$D/$f.log" ] || { echo "-- $f"; cat "$D/$f.log"; } >>"$G"; done
grep -vE "^live +[0-9]" "$D/live.log"; grep -E "^(failed|radio|transmitter|it was there)|^sparrow-rx: antenna|standing still|the calls go on|ended by themselves|protection" "$D/rx.log"; [ "$1" != listen ] || grep -E "^failed|calls:|restart|NOT" "$D/calls.log"
[ "$1" != listen ] || ! grep -qE "no answer|got stuck|NOT as before" "$D/calls.log" || say "restart needed"
Y=$(sed -n 's/^failed: //p' "$D/rx.log" | head -n 1); [ -z "$Y" ] || { echo "failed: $Y" >>"$E"; echo "failed: $Y"; exit 1; }
if [ "$1" = listen ]; then Y=$(sed -n 's/^failed: [0-9]* ms: //p;s/^failed: //p' "$D/calls.log" | head -n 1); [ -z "$Y" ] || { echo "failed: $Y" >>"$E"; echo "failed: $Y"; exit 1; }; fi
if [ "$1" = listen ]; then if [ $ON = 0 ]; then [ -n "$ASK" ] || { Y="no VTX answered. Switch it off and on, or press its bind button once to pair it, and try again"; echo "failed: $Y" >>"$E"; echo "failed: $Y"; exit 1; }; else read ID <"$D/vtx" && echo "paired: $ID"; fi; fi
[ "$1" != send ] || { echo "$1: the temperatures afterwards"; "$B/sparrow-rx" sensors "$D/sensors.bin" "$D/none" 2 >"$D/rx2.log" 2>&1; grep -E "^(sensors|failed|radio)" "$D/rx2.log"; }
[ -z "$ASK" ] || echo stopped >>"$E"; echo ok >>"$E"; echo "$1: finished"; exit 0
