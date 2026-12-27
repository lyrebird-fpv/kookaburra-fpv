#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Makes the folder that the live tests work in ($KOOKA_WORK): stand-ins for the goggles' commands and files. Give it tinkerglass's pcdisplay_bridge, built for this PC.   setup.sh BRIDGE
set -e; W=${KOOKA_WORK:-/tmp/kooka-work}; mkdir -p "$W/bin" "$W/root/data/misc/wifi" "$W/root/sys/class/net/wlan0" "$W/root/sys/module/cfg80211" "$W/root/sys/module/sprdwl_ng" "$W/root/system/lib/modules" "$W/root/vendor/firmware"
put() { cat >"$W/bin/$1"; chmod 755 "$W/bin/$1"; }
printf '#!/bin/sh\necho "Filesystem 1K-blocks Used Available Use%% Mounted"; echo "/dev/x 499656 31520 468136 7%% /data"\n' | put df
printf '#!/bin/sh\necho running\n' | put getprop
printf '#!/bin/sh\ntrue\n' | put insmod
printf '#!/bin/sh\ntrue\n' | put ip
echo test >"$W/root/vendor/firmware/wifi_board_ww.ini"; printf '#!/bin/sh\n' >"$W/view2"; chmod 755 "$W/view2"; [ -z "$1" ] || cp "$1" "$W/pcdisplay_bridge"
echo "ready: $W"
