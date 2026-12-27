#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Runs on the goggles, started by mod/launch.c in the folder that it has unpacked: a session, and then its log goes where tinkerglass's Logs page and its diagnostics file find it.
B=${0%/*}; O=$KOOKA_LOGS; export KOOKA_DIR=$B KOOKA_BIN=$B KOOKA_HOOK=$B/radio_hook.bin      # the radio program of OpenOFDM 0.2.3 comes with the mod: kooka-rx belongs to that version
trap '' HUP
# Is Kookaburra still there after a restart? Not while tinkerglass runs from memory (a try), and only if tinkerglass starts at power-on.
KOOKA_KEPT=0; grep -q "^[^ ]* /vendor/tinkerglass tmpfs " "${KOOKA_MOUNTS:-/proc/mounts}" || [ ! -e "$KOOKA_KEEP/../../state/armed" ] || KOOKA_KEPT=1
# "Saved data: delete on exit" in the menu makes this file. It outlives a power cut: then the next start deletes first.
KOOKA_FORGET=$KOOKA_KEEP/forget; export KOOKA_KEPT KOOKA_FORGET
[ ! -e "$KOOKA_FORGET" ] || { rm -rf "${KOOKA_KEEP:?}" "${O:?}"/session.log*; mkdir -p "$KOOKA_KEEP"; }
${KOOKA_SH:-sh} "$B/kookaburra"; R=$?
for i in 2 1; do [ ! -f "$O/session.log.$i" ] || mv -f "$O/session.log.$i" "$O/session.log.$((i+1))"; done; [ ! -f "$O/session.log" ] || mv -f "$O/session.log" "$O/session.log.1"
cat "$B/kooka-menu.log" >"$O/session.log" 2>/dev/null
[ ! -e "$KOOKA_FORGET" ] || rm -rf "${KOOKA_KEEP:?}" "${O:?}"      # nothing of ours is left then but the mod itself
exit $R
