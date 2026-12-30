#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles: ends everything the helper started, gives the radio back if a recording was cut off, removes the helper's files and looks whether they are gone.
trap '' HUP PIPE
D=${KOOKA_DIR:-/data/local/tmp}; P=$D/kooka-capture.pid; V=${KOOKA_VIEW:-/vendor/tinkerglass/current/mods/open_ofdm/bin/open_ofdm_view}; B=1
: >"$D/kooka-stop"
for p in $(pidof kooka-core); do grep -qE "keep|wifi-signal|wifi-timing|wifi-call|wifi-bind|live" "/proc/$p/cmdline" 2>/dev/null || kill -KILL $p 2>/dev/null; done      # the recording's buffer ends with its recorder, and the self-test's sender puts the chip in order first: below
sleep 1; if [ -f "$D/kooka-wifi.pid" ]; then    # the Wi-Fi self-test sees kooka-stop, stops sending and waits for its recording
  read S <"$D/kooka-wifi.pid"; i=0; while [ -f "$D/kooka-wifi.pid" ] && [ -n "$S" ] && grep -q kooka-wifi "/proc/$S/cmdline" 2>/dev/null && [ $i -lt 130 ]; do sleep 1; i=$((i+1)); [ $((i%10)) = 0 ] && echo "waiting for the self-test"; done
  for p in $(pidof kooka-rx); do kill -TERM $p 2>/dev/null; i=0; while kill -0 $p 2>/dev/null && [ $i -lt 60 ]; do sleep 1; i=$((i+1)); done; kill -0 $p 2>/dev/null && { kill -KILL $p; "$D/kooka-rx" stock || B=0; }; done      # it gives the radio back itself
  for p in $(pidof kooka-main-rx); do kill -TERM $p 2>/dev/null; i=0; while kill -0 $p 2>/dev/null && [ $i -lt 60 ]; do sleep 1; i=$((i+1)); done; kill -0 $p 2>/dev/null && { kill -KILL $p; SPARROW_FW=$D/kooka-app "$D/kooka-app/kooka-main-rx" stock || B=0; }; done
  if [ -f "$D/kooka-wifi.pid" ]; then "${KOOKA_NPI:-/system/bin/iwnpi}" wlan0 tx_stop; "${KOOKA_NPI:-/system/bin/iwnpi}" wlan0 stop; ip link set wlan0 down; fi >/dev/null 2>&1
fi
sleep 1                                        # a recorder that is only just starting writes its number now
if [ -f "$P" ]; then
  read S N <"$P"
  alive() { [ -f "$P" ] && [ -n "$S" ] && grep -q kooka-capture "/proc/$S/cmdline" 2>/dev/null; }
  i=0; while alive && [ $i -lt 130 ]; do sleep 1; i=$((i+1)); [ $((i%10)) = 0 ] && echo "waiting for the radio"; done   # it sees kooka-stop and restores the radio
  if [ -f "$P" ]; then                         # the recorder is gone (a restart, or killed): look after the radio here
    [ -z "$N" ] || case " $(pidof open_ofdm_view) " in *" $N "*) kill -TERM $N; i=0; while kill -0 $N 2>/dev/null && [ $i -lt 45 ]; do sleep 1; i=$((i+1)); done; kill -KILL $N 2>/dev/null ;; esac
    [ "$(getprop init.svc.dji_sdrs_agent)" = running ] || "$V" stock || B=0
  fi
fi
for p in $(pidof kooka-core kooka-main-core); do kill -KILL $p 2>/dev/null; done
if [ -f "$D/kooka-show.pid" ]; then      # the picture in the goggles: its display ends with us, and gives the screen back
  read N <"$D/kooka-show.pid"; i=0; while [ -n "$N" ] && [ -d "/proc/$N" ] && grep -q pcdisplay_bridge "/proc/$N/cmdline" 2>/dev/null && [ $i -lt 15 ]; do [ $i = 3 ] && kill -TERM $N; [ $i = 10 ] && kill -KILL $N; sleep 1; i=$((i+1)); done
fi
[ -f "$D/kooka-capture.log" ] && { echo "the recorder said:"; tail -n 40 "$D/kooka-capture.log"; }
A="kooka-core kooka.iqp kooka-bench.iqp kooka-speed.iqp kooka-capture.sh kooka-capture.log kooka-capture.pid kooka-stop kooka-pipe kooka-keep.log kooka-result kooka-show.sh kooka-show.hevc kooka-show.pid kooka-usb.sh kooka-usb.log kooka-usb.pid kooka-wifi.sh kooka-wifi.log kooka-wifi.pid kooka-wifi-result kooka-wifi-cap.log kooka-wifi-send.log kooka-wifi-read.log kooka-chip.bin kooka-rx kooka-rx.log kooka-live.log kooka-radio kooka-menu.log kooka-menu.log.1 kooka-menu.log.2 kooka-menu.log.3 kooka-start.sh kooka-notes.bin kooka-row.so kooka-tile.rgba kooka-mod.json kooka-launch.sh kooka-wide.so kooka-font.bin kooka-add.sh kooka-add.pid kooka-add-result kooka-app kooka-now.log kooka-calls.bin kooka-vtxs kooka-main-core kooka-main-rx kooka-ap.bin kooka-l1c-tx.bin kooka-logs notes.bin"
rm -rf "$D/kooka-app" "$D/kooka-logs"; rmdir "${TG_ROOT:-}/data/tinkerglass/run/kookaburra" "${TG_ROOT:-}/data/tinkerglass/data/kookaburra" 2>/dev/null
cd "$D" && rm -f $A; rm -f "${KOOKA_MEM:-/dev}/kooka-state" "${KOOKA_MEM:-/dev}/kooka-state.new" "${KOOKA_MEM:-/dev}/kooka-wide.log" "${KOOKA_MEM:-/dev}/kooka-menu.wait"; for f in kooka-heat kooka-menu.pid kooka-osd kooka-ask kooka-live.log kooka-rx.log kooka-wifi-send.log; do rm -f "${KOOKA_MEM:-/dev}/$f"; done; rm -f "${KOOKA_MEM:-/dev}/kooka-capture.log" "${KOOKA_MEM:-/dev}/kooka-bridge.log" "${KOOKA_MEM:-/dev}/kooka-link" "${KOOKA_MEM:-/dev}/kooka-link.new"
# seen once: the folder of the logs was empty and still there. Once more then, and no reason to call it a failure
[ ! -e kooka-logs ] || { sleep 1; ls -la kooka-logs; rm -rf kooka-logs; rmdir kooka-logs 2>&1; }; A="${A% kooka-logs notes.bin} notes.bin"
L=; for f in $A; do [ -e "$f" ] && L="$L $f"; done
rm -f kooka-remove.sh
[ $B = 1 ] || { echo "radio: NOT back to normal, restart the goggles"; exit 1; }
[ -z "$L" ] || { echo "still there:$L"; exit 1; }
echo "all removed"
