#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles, on its own while the cable is out: writes down which USB devices the goggles see. It only reads; it changes nothing about the port.
trap '' HUP PIPE
D=${KOOKA_DIR:-/data/local/tmp}; L=$D/kooka-usb.log; X=$D/kooka-stop; S=${KOOKA_SYS:-/sys}; T=${1:-240}
echo $$ >/acct/cgroup.procs 2>/dev/null           # stay when adbd is stopped with the cable
echo $$ >"$D/kooka-usb.pid"; trap 'rm -f "$D/kooka-usb.pid"' EXIT
see() { for d in "$S"/bus/usb/devices/*; do [ -f "$d/idVendor" ] || continue; case ${d##*/} in usb*) continue;; esac
  echo "$(cat "$d/idVendor"):$(cat "$d/idProduct") speed $(cat "$d/speed" 2>/dev/null) wants $(cat "$d/bMaxPower" 2>/dev/null) at ${d##*/} $(cat "$d/manufacturer" 2>/dev/null) $(cat "$d/product" 2>/dev/null)"; done; }
state() { echo "port $(cat "$S/class/typec_usb_0/typec_usb/otg_state" 2>/dev/null) to-pc $(cat "$S"/class/udc/*/state 2>/dev/null | tr '\n' ' ')"; }
B=$(see); echo "$B" | sed 's/^/inside /' >"$L"; W=$(state); echo "0 $W" >>"$L"; O=$B; i=0
while [ $i -lt $T ] && [ ! -e "$X" ]; do sleep 1; i=$((i+1))
  N=$(state); [ "$N" = "$W" ] || { echo "$i $N" >>"$L"; W=$N; }
  N=$(see); if [ "$N" != "$O" ]; then O=$N; echo "$N" | while read -r l; do [ -z "$l" ] && continue; echo "$B" | grep -qxF "$l" || echo "FOUND $l" >>"$L"; done; fi
done
echo done >>"$L"
