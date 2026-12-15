#!/bin/bash
# SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#
# Opens the module on one tab with kcmshell6, closes its window through KWin (a clean close, so the destructors run
# as they do when you leave the page in System Settings), and reports any crash. Teardown crashes show up only this
# way: the QML tests tear things down in a friendlier order.
#
# usage: tools/stress-teardown.sh TAB [ROUNDS]     TAB 0..9 = Overview, Test, 3D View, Motion, Buttons, Profiles, Device, Bridge, Actions, Gamepad
# needs: a Plasma Wayland session, the module installed (or QT_PLUGIN_PATH pointing at the build's bin/)
set -u
tab=${1:?usage: $0 TAB [ROUNDS]}
rounds=${2:-5}
script=$(mktemp --suffix=.js)
trap 'rm -f "$script"' EXIT
cat > "$script" <<'JS'
for (const w of workspace.windowList()) if (w.resourceClass === "kcm_kspacemouse") w.closeWindow();
JS
crashes=0
for i in $(seq 1 "$rounds"); do
    KDE_DEBUG=1 KSPACEMOUSE_START_TAB=$tab kcmshell6 kcm_kspacemouse >/dev/null 2>&1 &   # KDE_DEBUG=1: no crash dialog, exit 139
    pid=$!
    sleep 3.5
    id=$(qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$script" ksm-stress-close)
    qdbus6 org.kde.KWin "/Scripting/Script$id" org.kde.kwin.Script.run >/dev/null
    for _ in $(seq 1 20); do [ -d "/proc/$pid" ] || break; sleep 0.5; done
    qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript ksm-stress-close >/dev/null 2>&1
    if [ -d "/proc/$pid" ]; then echo "round $i: the window did not close"; kill "$pid"; wait "$pid" 2>/dev/null; continue; fi
    wait "$pid"; rc=$?
    if [ $rc -ne 0 ]; then crashes=$((crashes + 1)); echo "round $i: exit status $rc"; fi
done
echo "tab $tab: $crashes crash(es) in $rounds rounds"
[ $crashes -eq 0 ]
