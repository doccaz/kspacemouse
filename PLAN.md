# kspacemouse — native KDE Plasma 6 experience for 3Dconnexion SpaceMouse

## Context
On Linux the SpaceMouse stack is three disjoint pieces: `spacenavd` (userspace driver, config in `/etc/spnavrc`), `spnavcfg` (Qt GUI, ~800 LOC, edits spnavrc via the spnav protocol) and `spacenav-ws` (Python WAMP/WebSocket bridge so Onshape in a browser can talk to spacenavd; ~570 LOC, self-signed cert + Tampermonkey userscript). None integrate with Plasma. Goal: a Plasma-native replacement for the Windows "3Dconnexion Driver" experience — tray icon, System Settings page, per-app profiles, radial menus, macros, built-in browser bridge — with no user-visible Python/cert/userscript hassle.

Decisions (confirmed with user): keep `spacenavd` as the device/HID layer (libspnav 1.2 protocol, Blender/FreeCAD/etc. stay compatible); C++ / Qt6 / KF6; scope = full parity incl. radial menus + macros; user plugs hardware in at checkpoints, everything else tested against a fake spnav source.

## Status (updated 2026-12-02)
**Committed:** phases 0–2 and `SettingsModel` (HEAD `cfe5c78`). **Staged, not yet committed** (GPG pinentry needs the user at the machine): KCM plugin, Buttons tab, QML offscreen test harness, profile selection + KWin tracker, 3D-tab backlog note.
**Tests:** 9 QtTest binaries, all green, with mutation checks on every behaviour layer (spnav client/config, daemon core + D-Bus, settings model, profiles, KWin tracker, tracker script, KCM QML). Run: `QT_QPA_PLATFORM=offscreen ctest --test-dir build`.

| Phase | State | Notes |
|---|---|---|
| 0 Bootstrap | done | KF6 6.32 devel + LayerShellQt installed; project at `~/Projetos/kspacemouse` |
| 1 Core lib | done | `SpnavClient`, `SpnavConfig`, `FakeSpnavServer`; verified live against spacenavd 1.4 |
| 2 Daemon + tray | done | `DaemonCore`, `DaemonDBus`, tray (`KStatusNotifierItem`), notifications, unit/desktop/notifyrc data. Install target not yet exercised |
| 3 KCM | mostly done | Test / Motion / Buttons / Device tabs. **Open:** visual check in real System Settings (offscreen renders look right), real Save to `/etc/spnavrc` not yet tried, Overview/Profiles/Bridge/About pages, 3D test tab (see backlog) |
| 4 Profiles + window tracking | half done | Selection works end to end (matcher, JSON store, engine, KWin script, D-Bus, tray label); verified live on KWin 6.8.2 (screen locked, so only the empty-window report). Motion overrides are now applied live and restored (ProfileApplier, verified against the real spacenavd). **Open:** profile editor UI, button actions per profile, spnavrc `[app]` import |
| 5 Action engine + macros | not started | |
| 6 Radial menu | not started | |
| 7 Onshape bridge | not started | |
| 8 Packaging & polish | not started | |

**Deviations from the original plan (all intentional):**
- Native Qt implementation of the spnav socket protocol instead of wrapping libspnav (libspnav is blocking and has a fixed socket path, which can't be tested against a fake).
- **No KAuth helper.** `REQ_CFG_SAVE` makes the root spacenavd write `/etc/spnavrc` itself.
- The KCM talks to spacenavd directly (as spnavcfg does), not through the daemon's D-Bus.
- The KWin tracker script is loaded by the daemon through KWin's scripting D-Bus API rather than installed with `kpackagetool6`; it reloads after KWin restarts and unloads on SIGTERM.
- Hardware is a SpaceMouse Wireless over **Bluetooth** (not visible in `lsusb`); HW checkpoints are possible now.

**Immediate next steps:**
1. Commit the staged batch (user at the machine, or split into KCM / Buttons / Profiles commits).
2. ~~Profile applier~~ done (live-only; KCM edits change the base). Next: a profile editor in the KCM, including a "use the window I'm in" picker fed by the `ActiveWindow` D-Bus property, and have the KCM's Save restore the base first so a profile's values are never written to /etc/spnavrc.
3. With the user present: view the KCM in System Settings, try one Save on the real daemon (then revert), HW checkpoint 1 (live motion test on the device).
4. Phase 5 design decision: uinput vs. libei/EIS portal for sending input on Plasma 6.

**Known limits to remember:**
- Per-button key sending is spacenavd's own X11 keysym emulation (one key per button); richer actions come with our action engine.
- Profiles currently only *select*; nothing consumes the active profile yet.

## Environment findings
- spacenavd 1.4 + libspnav 1.2 installed, service active, `/var/run/spnav.sock` present; `/etc/spnavrc` is nearly default (dead-zone 2, sensitivity 1.0, led on).
- Plasma 6.8.2, Qt 6.12, cmake 4.4 present. **No KF6 `-devel` packages installed** → step 0 is installing them (needs user approval; `zypper in` KF6 ConfigWidgets/KCMUtils/StatusNotifierItem/GlobalAccel/Notifications/I18n/Kirigami/KIO/WindowSystem/ECM devel + layer-shell/KWin scripting deps).
- No SpaceMouse attached now (lsusb has no 256f/046d device) → hardware checkpoints.
- Reference code already cloned: `~/Projetos/spnavcfg` (src/spnavcfg.c = config protocol, ui.cc), `~/Projetos/spacenav-ws` (spacenav.py, wamp.py, controller.py). Must create `~/Projetos/kspacemouse/` first, with upstream refs under `reference/`.
- Licensing: spnavcfg is GPLv3, spacenavd GPL, libspnav BSD, spacenav-ws MIT → kspacemouse GPL-3.0-or-later; port logic, don't copy blindly.

## Architecture (3 processes + 1 plugin)
```
spacenavd (system) ──spnav.sock──▶ kspacemouse-daemon (user, systemd --user, D-Bus org.kde.kspacemouse)
                                     ├─ spnav client lib wrapper (libspnav C API, QSocketNotifier)
                                     ├─ Profile engine (KConfig: ~/.config/kspacemouserc + profiles/*.json)
                                     ├─ Window tracker (KWin script → D-Bus: active window class/app-id)
                                     ├─ Action engine (button→action; uinput virtual kbd/mouse/scroll; D-Bus calls;
                                     │   KGlobalAccel/KWin shortcuts; run command; macros; Plasma navigation)
                                     ├─ Radial menu (Layer-shell/QML overlay, driven by puck + button)
                                     ├─ Tray (KStatusNotifierItem): status, profile switcher, pause, open KCM
                                     └─ Bridge module (WAMP-over-WSS for Onshape, localhost, auto cert)
kcm_kspacemouse (System Settings → Input Devices → 3D Mouse; Kirigami KCM)  ◀─D-Bus─▶ daemon
kspacemouse-spnavrc-helper: KAuth helper that writes /etc/spnavrc (system-wide spacenavd settings) and restarts spacenavd
```
Per-user settings (profiles, bindings, bridge) live in KConfig; device-level settings that only spacenavd understands (dead zone, sensitivity per axis, invert/swap axes, LED, grab-device, serial/ports) are applied live over the spnav config protocol (`spnav_cfg_*`, same as spnavcfg) and persisted to `/etc/spnavrc` via KAuth only when requested.

## Feature mapping (Windows driver → kspacemouse)
| Windows feature | kspacemouse |
|---|---|
| Tray icon, device connected/battery (wireless) | KStatusNotifierItem; device state from spnav `SPNAV_EVENT_*` + udev/sysfs for model/battery |
| Device calibration & test | KCM "Test" page: live 6-axis bar/3D gizmo + button lamp view (port of spnavcfg's test widgets) |
| Sensitivity, dead zone, invert, swap axes, dominant mode, per-axis | KCM "Motion" page → spnav cfg protocol |
| Button assignment | KCM "Buttons" page with device image per model; actions list |
| Per-application profiles | Window tracker + profile engine; auto-switch on focus; tray shows active profile |
| Radial menu / on-screen menu | QML overlay, hold-button + puck direction selection, per-profile contents |
| Macros | Action engine sequence (keys, delays, commands, D-Bus), recorder in KCM |
| Navigate desktop with puck | Built-in "Plasma navigation" profile: pan/zoom → scroll/Ctrl+scroll, tilt → virtual desktop / Overview via KWin D-Bus |
| Web-app support (Onshape) | Bridge module, one toggle in KCM; auto-generated local CA/cert, userscript installable via link/bundled WebExtension |
| LED control | spnav cfg `led` |

## Phases
0. ✅ **Bootstrap**: create `~/Projetos/kspacemouse/` (git init, CLAUDE.md, PLAN.md, GPL-3.0, `reference/` with spacenavd/spnavcfg/spacenav-ws clones). Install KF6 devel packages (ask user). CMake + ECM skeleton, `kdesrc`-style layout, CI-less local build.
1. ✅ **Core lib `libkspacemouse`** (TDD): `SpnavClient` (native protocol implementation, not a libspnav wrapper; emits Qt signals for motion/button, reconnects when spacenavd restarts), `SpnavConfig` (get/set cfg keys), `FakeSpnavServer` test helper (Unix socket speaking the spnav X11-less protocol) → unit tests with QtTest.
2. ✅ **Daemon + tray**: `kspacemouse-daemon`, D-Bus interface, KStatusNotifierItem, systemd user unit + autostart, device presence/state notifications (KNotification).
3. 🟡 **KCM (Kirigami)**: pages Test, Motion, Buttons, Device done; Profiles, Bridge, About, 3D test tab pending; talks to spacenavd directly, no KAuth helper (spacenavd saves its own config). **HW checkpoint 1**: verify live motion test + sensitivity changes on a real device.
4. 🟡 **Profiles + window tracking** (selection done; applier + editor pending): KWin script (`kwin/scripts/kspacemouse-tracker`) pushes active window → daemon over D-Bus (Wayland-safe, no X11 deps); profile matching by app-id/desktop-file/regex; import from spnavrc `[app]` style where present.
5. **Action engine + macros**: uinput virtual device (via logind/udev rule `uaccess`), KGlobalAccel integration, KWin D-Bus actions, macro recorder/player. **HW checkpoint 2**: button/puck → actions in Plasma and in Blender/FreeCAD.
6. **Radial menu**: QML layer-shell overlay (LayerShellQt), puck-driven selection, per-profile editor in KCM.
7. **Onshape bridge module**: port `spacenav-ws` (`spacenav.py`, `wamp.py`, `controller.py`) to C++/Qt WebSockets (QtWebSockets, QSslServer); first parity with Python behaviour on `127.51.68.120:8181`, then replace manual cert trust with a generated local CA + KCM "Install certificate" step (NSS DB for Firefox/Chromium) and a bundled userscript link; keep it off by default. **HW checkpoint 3**: Onshape navigation in Firefox/Chromium.
8. **Packaging & polish**: RPM spec (OBS, openSUSE Tumbleweed first), Flatpak not viable (needs spnav socket + uinput) → document; i18n via KI18n; docs; AppStream metadata; KDE Gear/Plasma-addons submission readiness (REUSE compliance).

## Critical reference files
- `~/Projetos/spnavcfg/src/spnavcfg.c`, `spnavcfg.h` — config protocol calls to port into `SpnavConfig`.
- `~/Projetos/spnavcfg/src/ui.cc`, `ui/*.ui` — UI behaviour to rebuild in Kirigami.
- `~/Projetos/spacenav-ws/src/spacenav_ws/{spacenav,wamp,controller}.py` — bridge protocol and Onshape message handling.
- `/usr/include/spnav.h`, `/usr/include/spnav_config.h` — libspnav API (verify exact cfg getter/setter names before coding).

## Verification
- Unit: QtTest for SpnavClient/SpnavConfig/profile matching/action engine against `FakeSpnavServer`; mutation-check key tests (per user preference: tests first, prove before pushing).
- Integration: run daemon against fake server under `systemd-run --user`; drive via `qdbus6`; `kcmshell6 kcm_kspacemouse` smoke test; Wayland session check with `kwin_wayland` screenshots (spectacle) of tray/KCM/radial menu.
- Hardware (user plugs in): checkpoints 1-3 above; confirm Blender/FreeCAD unaffected (still read spnav.sock), Onshape navigation works.
- Packaging: `rpmbuild`/OBS local build, install on Tumbleweed, enable user unit, reboot test.

## Open risks / questions to resolve in phase 0
- Exact device model/ID the user owns (drives device art + battery support).
- Whether spacenavd's runtime config protocol exposes everything needed for live changes (else fall back to rewrite spnavrc + SIGHUP).
- uinput permissions on Plasma 6 (udev `uaccess` rule vs. KWin-provided virtual input/`ei` portal); prefer libei/EIS portal if available.
- Layer-shell overlay vs. KWin scripting for the radial menu on Wayland.
- Nothing is created/installed until the user approves this plan.

## UI/UX backlog (to revisit when we polish the KCM)
- **3D test tab**: add a tab with a real 3D object (e.g. a model/cube via Qt Quick 3D) that translates/rotates from live puck motion, so users can *feel* sensitivity, dead zone, invert and swap-Y/Z changes before applying. Feed it from SettingsModel.motion (already normalized to [-1,1]); preview should reflect pending (unapplied) edits if practical. Check Qt Quick 3D availability/packaging first (qt6-quick3d); fall back to a QML-only wireframe cube if the dependency is too heavy.
