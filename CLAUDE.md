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
- Model: src/model SettingsModel (17 tests, mutation-checked) — edit buffer over SpnavConfig; apply (live) vs save (apply + REQ_CFG_SAVE, root spacenavd writes /etc/spnavrc itself, so NO KAuth helper is needed; PLAN.md's helper is dropped).
- KCM: src/kcm (KQuickConfigModule + Kirigami ui/main.qml, tabs Test/Motion/Device). It talks to spacenavd directly via its own DaemonCore, not through the daemon's D-Bus. Builds to build/bin/plasma/kcms/systemsettings/kcm_kspacemouse.so; try with `QT_PLUGIN_PATH=$PWD/build/bin kcmshell6 kcm_kspacemouse` (kill by PID). Loads headless with no QML errors; VISUAL CHECK PENDING (screen was locked). Live save to /etc/spnavrc NOT yet exercised on the real daemon.
- Buttons tab done (model: buttonMap/buttonAction/keyMap + xkbcommon keysym names, 23 model tests; spacenavd's own per-button remap/action/single X11 keysym — richer macros/actions come with our action engine). QML is tested offscreen by tests/tst_kcmqml.cpp (loads real main.qml with KLocalizedContext + fake spacenavd; `KSM_SCREENSHOT_DIR=dir ./build/bin/tst_kcmqml` renders PNGs of each tab — use this for visual checks instead of the user's screen).
- Profiles (this batch): src/profiles = Profile/ProfileSet types, matchProfile (appId/class/titleRegex, case-insens, .desktop suffix ignored, first match wins, default fallback), ProfileStore (JSON v1 at ~/.config/kspacemouse/profiles.json, atomic save, strict validation), ProfileEngine (active window -> active profile, signals only on change). 25 tests, mutation-checked (empty-guard mutants are equivalent in pairs).
- KWin tracker: data/kspacemouse-tracker.js is loaded INTO KWin by the daemon via org.kde.kwin.Scripting loadScript/run (src/daemon/kwintracker.*, no install/kwinrc edit; reloads after KWin restart; unloaded on SIGTERM via KSignalHandler). Script logic tested under QJSEngine with mocked workspace/callDBus. VERIFIED LIVE on KWin 6.8.2 (loads, calls ActiveWindowChanged, unloads on exit) — only with screen locked, so the non-empty-window path is covered by the mock test only.
- D-Bus additions: method ActiveWindowChanged(appId,class,title), props ActiveProfile, ActiveWindow(as).
- Profiles currently only SELECT: nothing applies a profile's motion overrides or button actions yet (needs a base-config strategy: capture base snapshot, apply live, restore on no-match; beware KCM edits while a profile is active). No profile editor UI yet.
- Not done yet: profile applier + editor, action engine, radial menu, Onshape bridge, install/packaging test.

## UI/UX backlog (to revisit when we polish the KCM)
- **3D test tab**: add a tab with a real 3D object (e.g. a model/cube via Qt Quick 3D) that translates/rotates from live puck motion, so users can *feel* sensitivity, dead zone, invert and swap-Y/Z changes before applying. Feed it from SettingsModel.motion (already normalized to [-1,1]); preview should reflect pending (unapplied) edits if practical. Check Qt Quick 3D availability/packaging first (qt6-quick3d); fall back to a QML-only wireframe cube if the dependency is too heavy.
