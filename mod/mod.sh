#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles, started by mod/launch.c in the folder that it has unpacked: a session, and then its log goes where tinkerglass's Logs page and its diagnostics file find it.
B=${0%/*}; O=$KOOKA_LOGS; export KOOKA_DIR=$B KOOKA_BIN=$B KOOKA_HOOK=$B/radio_hook.bin      # the radio program of OpenOFDM 0.2.3 comes with the mod: kooka-rx belongs to that version
trap '' HUP
${KOOKA_SH:-sh} "$B/kookaburra"; R=$?
for i in 2 1; do [ ! -f "$O/session.log.$i" ] || mv -f "$O/session.log.$i" "$O/session.log.$((i+1))"; done; [ ! -f "$O/session.log" ] || mv -f "$O/session.log" "$O/session.log.1"
cat "$B/kooka-menu.log" >"$O/session.log" 2>/dev/null
exit $R
