#!/system/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
# Runs on the goggles: puts the Kookaburra entry next to the mods that run now, with tinkerglass's own `tgd commit --ram`: a copy of the running version plus the menu's row goes into memory only.
# Nothing is installed. A restart takes it off, together with everything else that is only being tried. The programs behind it (3 MB) are in the helper's folder, as for the other steps.   kooka-add.sh [VTX-ID or - [WHAT TO SHOW: r the readout, o the flight controller's OSD, - nothing]]
trap '' HUP PIPE
D=${KOOKA_DIR:-/data/local/tmp}; T=${TG_ROOT:-}; V=$T/vendor/tinkerglass; C=$V/current; W=$T/data/tinkerglass; ST=/data/tinkerglass/stage-kooka; S=$T$ST; TGD=${KOOKA_TGD:-$C/bin/tgd}; ID=$1; SHOW=${2:-ro}; O=mods/kookaburra
RES=$D/kooka-add-result; rm -f "$RES"; echo $$ >"$D/kooka-add.pid"; trap 'rm -f "$D/kooka-add.pid"' EXIT      # the USB connection may break while the menu starts again
fail() { rm -rf "$S"; echo "failed: $1"; echo "failed: $1" >"$RES"; exit 1; }
case "$ID" in ""|-) ID=;; ????????) case "$ID" in *[!0-9a-f]*) fail "the VTX's ID has 8 digits";; esac;; *) fail "the VTX's ID has 8 digits";; esac
[ -f "$C/index" ] && [ -x "$TGD" ] || fail "tinkerglass is not running on the goggles"
for m in open_ofdm pcdisplay; do grep -q "^mod $m " "$C/index" || fail "$([ $m = pcdisplay ] && echo "PC Display" || echo OpenOFDM) is not among the running mods: add it on the tinkerglass page first"; done
[ "$(getprop ro.build.version.incremental)" = 38460 ] || fail "this is only made for firmware 01.00.1600"
now() { "$TGD" status 2>/dev/null | sed -n 's/^session: //p' | head -n 1; }
case "$(getenforce 2>/dev/null)" in Enforcing) fail "the goggles are still in locked mode. Restart them, let the mods start, then try again";; esac
OLD=$(readlink "$C"); OLD=${OLD##*/}; case "$(now)" in *", healthy, dir $OLD") ;; *) fail "tinkerglass is still starting. Wait a minute, then try again";; esac
if [ -f "$D/kooka-wifi.pid" ] && read N <"$D/kooka-wifi.pid" && [ -d "/proc/$N" ]; then fail "Kookaburra is open on the goggles: leave it with BACK first"; fi
for p in pcdisplay_bridge open_ofdm_view; do [ -z "$(pidof $p)" ] || fail "PC Display or OpenOFDM is open on the goggles: leave it with BACK first"; done
rm -rf "$S"; mkdir -p "$S/files/$O/bin" "$S/files/$O/assets" || fail "no room for the files"
echo "copying the running version"; K=; NEW=$S/index.files; : >"$NEW"; REST=$S/index.rest; : >"$REST"; HEAD=$S/index.head; : >"$HEAD"
while read -r a p r; do case "$a" in
  file) case "$p" in $O/*|*/kookaburra.json|menu|settings) continue;; esac; mkdir -p "$S/files/${p%/*}" 2>/dev/null; [ "$p" != "${p%/*}" ] || rmdir "$S/files/$p" 2>/dev/null; cp "$C/$p" "$S/files/$p" || fail "a file of the running version could not be copied"; echo "$a $p $r" >>"$NEW";;
  preload) [ "$p" = $O/kookaburra.so ] || echo "$a $p" >>"$REST";; mod|dir) [ "$p" = kookaburra ] || echo "$a $p${r:+ $r}" >>"$REST";;
  id) ;; tinkerglass-index|version|sdk) echo "$a $p${r:+ $r}" >>"$HEAD";; *) echo "$a $p${r:+ $r}" >>"$REST";; esac; done <"$C/index"
F=$S/files/$O; Q=$D/kooka-app; [ -n "$ID" ] || { read ID <"$Q/vtx"; } 2>/dev/null; HAD=$(cat "$Q/vtxs" "$D/kooka-vtxs" 2>/dev/null | grep -xE "[0-9a-f]{8}" | awk '!s[$0]++' | head -n 8); rm -f "$D/kooka-vtxs"; mkdir -p "$Q" && rm -f "$Q"/* && { [ -z "$HAD" ] || echo "$HAD" >"$Q/vtxs"; } &&      # without an ID: the one that the goggles have learned stays
  mv "$D/kooka-start.sh" "$Q/kookaburra" && mv "$D/kooka-wifi.sh" "$D/kooka-core" "$D/kooka-rx" "$D/kooka-main-core" "$D/kooka-main-rx" "$Q/" && mv "$D/kooka-ap.bin" "$Q/ap.bin" && mv "$D/kooka-l1c-tx.bin" "$Q/l1c-tx.bin" && mv "$D/kooka-notes.bin" "$Q/notes.bin" && mv "$D/kooka-wide.so" "$Q/wide.so" && mv "$D/kooka-font.bin" "$Q/font.bin" && echo "$SHOW" >"$Q/show" && { [ -z "$ID" ] || echo "$ID" >"$Q/vtx"; } && chmod 755 "$Q/kookaburra" "$Q/kooka-core" "$Q/kooka-rx" "$Q/kooka-main-core" "$Q/kooka-main-rx" &&
  cp "$D/kooka-launch.sh" "$F/bin/kookaburra" && cp "$D/kooka-row.so" "$F/kookaburra.so" && cp "$D/kooka-tile.rgba" "$F/assets/tile.rgba" || fail "the helper's files are not complete"
# The whole panel: the goggles' 2D unit has to stretch the picture. The add-on tests it itself, on memory of its own, without the radio or the panel.
wide() { BR=$C/mods/pcdisplay/bin/pcdisplay_bridge; timeout 20 sh -c 'KOOKA_WIDE_TEST=1 LD_PRELOAD=$1 exec "$0" -h' "$BR" "$Q/wide.so" >"$S/c2d" 2>&1; head -n 6 "$S/c2d" | cut -c1-200 >&2; US=$(sed -n 's/^wide-test: \([0-9]*\) us a picture.* 0 of [0-9]* places wrong.*/\1/p' "$S/c2d")
  if [ -z "$US" ]; then W=$(sed -n 's/^wide-test: //p' "$S/c2d" | head -n 1); echo "off: ${W:-the add-on does not load, or the graphics chip gives no answer}"; return; fi
  [ "$US" -lt 9000 ] || { echo "off: the graphics chip is too slow ($US us)"; return; }
  : >"$Q/wide-ok"; echo "on ($US us a picture)"; }
echo "testing the graphics chip"; echo "full screen: $(wide)"; rm -f "$S/c2d"
MF=$(sed -n 's/^file \(.*\)\/open_ofdm\.json .*/\1/p' "$C/index" | head -n 1); [ -n "$MF" ] && cp "$D/kooka-mod.json" "$S/files/$MF/kookaburra.json" || fail "this version of tinkerglass is not known"
TAB=$(printf '\t'); { grep -v "^kookaburra\." "$C/menu"; echo "kookaburra.0${TAB}212${TAB}Kookaburra${TAB}Live picture from your VTX${TAB}${TAB}$O/bin/kookaburra${TAB}"; } >"$S/files/menu"
{ grep -vE "^[a-z]+${TAB}kookaburra(${TAB}|\$)" "$C/settings"; printf 'mod\tkookaburra\tKookaburra\nopen\tkookaburra\tkookaburra.0\tKookaburra\n'; } >"$S/files/settings"
[ "$(grep -c . "$S/files/menu")" -le 32 ] || fail "too many mods for the goggles' menu"
one() { H=$(sha256sum "$S/files/$1"); Z=$(wc -c <"$S/files/$1"); echo "file $1 $2 $3 ${H%% *} $((Z))" >>"$NEW"; }
one $O/kookaburra.so 0644 lib; one $O/bin/kookaburra 0755 exec; one $O/assets/tile.rgba 0644 file; one "$MF/kookaburra.json" 0644 file; one menu 0644 file; one settings 0644 file
SUM=0; while read -r a p m l h z; do SUM=$((SUM+z)); done <"$NEW"; [ $SUM -le 11184810 ] || fail "too many mods for a try in memory ($((SUM/1024)) of 10922 KB). On the tinkerglass page choose only OpenOFDM and PC Display, then Try until restart"
FREE=$(sed -n 's/^MemAvailable: *\([0-9]*\).*/\1/p' /proc/meminfo); [ "${FREE:-999999}" -gt 60000 ] || fail "the goggles have only $((FREE/1000)) MB of memory free. Restart them first"
X=$(sort "$NEW" | sha256sum); X=$(echo "$X" | cut -c1-8); { cat "$HEAD"; echo "id $X"; cat "$NEW" "$REST"; echo "preload $O/kookaburra.so"; echo "mod kookaburra 0.43.0 mod"; echo "dir kookaburra"; } >"$S/index"; rm -f "$NEW" "$REST" "$HEAD"
DIR=v$(sed -n 's/^version //p' "$S/index")-$X; if [ "$DIR" = "$OLD" ]; then rm -rf "$S"; echo "kookaburra: added, $SUM bytes, $DIR"; echo ok >"$RES"; exit 0; fi
echo "loading it into memory"; R=$("$TGD" commit $ST --ram 2>&1) || fail "tinkerglass did not take it: $R"; echo "$R"; [ "$(readlink "$C")" = "$DIR" ] || fail "tinkerglass took something else: $(readlink "$C")"
echo "the goggles' menu starts again"; : >"$W/run/switch.req"; i=0; while [ $i -lt ${KOOKA_WAIT:-120} ]; do sleep 1; i=$((i+1)); case "$(now)" in *", healthy, dir $DIR") break;; esac; [ $((i%10)) != 0 ] || echo "waiting for the goggles' menu"; done
case "$(now)" in *", healthy, dir $DIR") ;; *) echo "status: $("$TGD" status 2>&1 | tr '\n' ';' | cut -c1-1500)"; "$TGD" log 40 2>&1 | tail -n 40; "$TGD" leave-ram; fail "the goggles' menu did not come back in time, so all mods that were only being tried are off again. Restart the goggles";; esac
"$TGD" finalize; echo "kookaburra: added, $SUM bytes, $DIR"; echo ok >"$RES"
