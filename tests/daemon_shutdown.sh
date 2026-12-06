#!/bin/sh
# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
# The daemon must exit cleanly on SIGTERM (what `systemctl --user stop` sends), with the web bridge listening.
# It once crashed here: the tray and its menu were destroyed before the bridge, and the bridge's last signal reached them.
# usage: daemon_shutdown.sh /path/to/kspacemouse-daemon
daemon=$1
if ss -ltn 2>/dev/null | grep -q ':8181 '; then echo "port 8181 is busy (another daemon running?): skipping"; exit 77; fi
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/config/kspacemouse" "$tmp/data" "$tmp/runtime"
chmod 700 "$tmp/runtime"
echo '{"version":1,"enabled":true}' > "$tmp/config/kspacemouse/bridge.json"
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" XDG_RUNTIME_DIR="$tmp/runtime" QT_QPA_PLATFORM=offscreen
exec dbus-run-session -- sh -c '
    "$1" --socket /nonexistent/spnav.sock --profiles "$2/profiles.json" &
    pid=$!
    sleep 3
    kill -0 "$pid" 2>/dev/null || { echo "daemon exited before it was stopped"; exit 1; }
    kill -TERM "$pid"
    wait "$pid"
    rc=$?
    echo "daemon exit status: $rc"
    exit "$rc"
' sh "$daemon" "$tmp"
