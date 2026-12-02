# kspacemouse
Plasma 6-native SpaceMouse stack (tray, KCM, profiles, radial menu, macros, Onshape bridge) on top of spacenavd.
See PLAN.md. Stack: C++/Qt6/KF6, GPL-3.0-or-later. Tests first (QtTest + FakeSpnavServer); upstream refs in reference/ (not tracked).
libspnav cfg API (reference/libspnav/src/spnav.h:310-374) covers sens, axis-sens, deadzone, invert, axismap, bnmap, bnaction, kbmap, swapyz, led, grab.

## Status / facts
- Hardware: 3Dconnexion SpaceMouse Wireless BT is connected over Bluetooth (/dev/input/event31) — invisible to lsusb; use `build/bin/spnavprobe`.
- Phase 0+1 core: native Qt SpnavClient (async, v1 protocol) with FakeSpnavServer tests (17 pass, mutation-checked) and verified live against spacenavd 1.4.
- SpnavConfig (typed async G/S cfg wrapper + load() snapshot) done, 14 tests mutation-checked, verified live (repeat=-1 is the daemon default). Fixed SpnavClient teardown UB (members destroyed before m_sock signals).
- Build: `cmake -S . -B build && cmake --build build && QT_QPA_PLATFORM=offscreen ctest --test-dir build`
- Deviation from PLAN.md: we speak the spnav protocol natively (QLocalSocket) instead of wrapping libspnav (blocking calls, fixed socket path).
- Daemon: src/daemon — DaemonCore (reconnect/device info/pause, KDE-free, 11 tests), DaemonDBus (org.kde.kspacemouse.Daemon at /KSpaceMouse, 6 tests, run under dbus-run-session), main.cpp (KStatusNotifierItem tray, KNotification, KDBusService unique). Verified live: real device on D-Bus + tray item registered. data/ has notifyrc, .desktop, systemd user unit template.
- Run for dev: `build/bin/kspacemouse-daemon` (kill by saved PID, not by name). Install target not yet exercised.
