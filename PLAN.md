# kspacemouse — native KDE Plasma 6 experience for 3Dconnexion SpaceMouse

## Context
On Linux the SpaceMouse stack is three disjoint pieces: `spacenavd` (userspace driver, config in `/etc/spnavrc`), `spnavcfg` (Qt GUI, ~800 LOC, edits spnavrc via the spnav protocol) and `spacenav-ws` (Python WAMP/WebSocket bridge so Onshape in a browser can talk to spacenavd; ~570 LOC, self-signed cert + Tampermonkey userscript). None integrate with Plasma. Goal: a Plasma-native replacement for the Windows "3Dconnexion Driver" experience — tray icon, System Settings page, per-app profiles, radial menus, macros, built-in browser bridge — with no user-visible Python/cert/userscript hassle.

Decisions (confirmed with user): keep `spacenavd` as the device/HID layer (libspnav 1.2 protocol, Blender/FreeCAD/etc. stay compatible); C++ / Qt6 / KF6; scope = full parity incl. radial menus + macros; user plugs hardware in at checkpoints, everything else tested against a fake spnav source.

## Status (updated 2026-12-04, after v0.5.0)
**Release:** v0.5.0 (2026-12-04: profile templates, the bridge honours `view.rotatable`, packages and install instructions), after v0.4.0 (button actions: scroll, run a command, macros, per-profile actions, udev rule), v0.3.0 (buttons run Onshape commands), v0.2.0 (the web bridge), v0.1.1 and v0.1.0; signed tags and GitHub releases. **Repo:** public, https://github.com/doccaz/kspacemouse (`origin/main`, everything committed and pushed). **Packages:** OBS project `home:emendonca:kspacemouse` builds openSUSE Tumbleweed and Leap 16.0, Fedora 43 and 44, Debian 13, Ubuntu 25.10 and 26.04, and Arch (Slowroll is unresolvable: its Qt lags); the Debian, Ubuntu and Arch packages are not install-tested.
**Tests:** 24 QtTest binaries, about 800 cases, green in Debug and Release and on CI (Tumbleweed): the core (spnavclient, spnavconfig, daemoncore, daemondbus), models (settingsmodel, profilesmodel, daemonlink, savecoordinator), the profiles (profiles, profileapplier, kwintracker, trackerscript), the actions (action, actionengine), the bridge (wamp, viewmath, bridgecontroller, bridgecertificate and the service) and kcmqml, plus the install-layout test. New code is written test-first and mutation-checked.
**Verified on the real device (SpaceMouse Wireless over Bluetooth) by the user:** every KCM tab, live motion, the 3D view, saving to `/etc/spnavrc`, per-application profiles end to end, the Onshape bridge (and its buttons), and mouse-click button actions from the Actions tab and a profile.

| Phase | State | Notes |
|---|---|---|
| 0 Bootstrap | done | KF6 6.32 devel + LayerShellQt installed; project at `~/Projetos/kspacemouse` |
| 1 Core lib | done | `SpnavClient`, `SpnavConfig`, `FakeSpnavServer`; verified live against spacenavd 1.4 |
| 2 Daemon + tray | done | `DaemonCore`, `DaemonDBus`, tray (`KStatusNotifierItem`), notifications. Install target, autostart and the systemd user unit are in use (v0.1.0+) |
| 3 KCM | **done (Overview tab with version/licence footer added, unreleased)** | Tabs: Overview, Test, 3D View (Qt Quick 3D test object + live device model), Motion, Buttons, Profiles, Device, Bridge, Actions. System Settings has no per-module About entry, so the version, licence and link are the Overview's footer; the plugin metadata (`src/kcm/kcm_kspacemouse.json`, whose Version a CMake check ties to the project version: bump it at every release) |
| 4 Profiles + window tracking | done | Matcher, JSON store, engine (watches the file), KWin script, `ProfileApplier` (live motion overrides + base restore), Profiles tab with "Use the Window I'm In", `SaveCoordinator` (Save never leaks a profile's values). **Also done:** per-profile button actions (Phase 5) and *From template* (Blender, Bambu Studio, OrcaSlicer, PrusaSlicer). **Open:** spnavrc `[app]` import |
| 5 Action engine + macros | **done (v0.4.0, 2026-12-04)** | Key combos, clicks, scroll, run a command, macros; global and per-profile; Actions + Profiles tab editors; uinput sender and udev rule; see the backlog row 1 and "Phase 5 plan" below |
| 7b Bridge buttons | **done, live-verified in Onshape (2026-12-03)** | Puck buttons run the web app's own commands (`commands.activeCommand`); per (app, context, button) bindings in bridge.json; command lists cached in commands.json; Buttons section on the Bridge tab. Onshape ids are `<Category>-<id>` or plain depending on when it sends the tree, so bindings store (category, base id). Seeded defaults: button 1 only (Part Studio: Sketch, Sketch: Dimension, Assembly: Insert), button 2 keeps the view reset. **Open:** pass-through of unbound buttons, `events.keyPress`, logical button names (see Phase 5) |
| 6 Radial menu | not started | |
| 7 Onshape bridge | **done (v0.2.0)** | Plan: (1) protocol core on an abstract transport — **done: WAMP v1 codec + session (23 tests), view maths (27, checked against golden numbers from the reference's maths via tests/gen_viewmath_golden.py), BridgeController (44: handshake replayed from the 3Dconnexion recording, focus/subscription gating, name allow-list incl. DRIFT//LOCK, motion coalescing, motion=true/false bursts like the real proxy, front-view button, failure/timeout/close handling; all mutation-checked)**; (2) **done: HTTPS+WSS server on 127.51.68.120:8181 (BridgeServer: QSslServer + QWebSocketServer.handleConnection after peeking the request head; info endpoint with exact-match CORS and Chrome's private-network preflight, root page for accepting the certificate, `wamp` subprotocol, origin allow-list, connection cap, request timeouts/size limits; tst_bridgeserver 33) and a self-signed EC certificate for the address made with openssl (BridgeCertificate: ~/.local/share/kspacemouse/bridge, 0700/0600, 10 years, renewed 90 days before expiry, rebuilt when key mismatches; tst_bridgecertificate 12). Browsers accept it once via https://127.51.68.120:8181 like spacenav-ws does. Optional later: a local CA + `certutil` trust install button (user decided: exception route first)**; (3) **done: BridgeService in the daemon (settings in ~/.config/kspacemouse/bridge.json, off by default, retry when the port is busy, origin/app lists sanitised: https only, no wildcards/paths, max 32), D-Bus properties + ResetBridgeAllowed, DaemonLink mirror, tray toggle, Bridge tab (StringListEditor, certificate hint, live status); tests tst_bridgeservice 33, daemondbus/daemonlink/kcmqml extended, all mutation-checked**; (4) live checks with **DRIFT//LOCK** (https://driftlock.online, a SpaceMouse training game that speaks the same protocol, owns its camera like Onshape and needs no userscript) and Onshape. Origins are allow-listed (Onshape, 3dconnexion.com, optional test site). Future: web apps register *command trees* with the driver (Onshape and DRIFT//LOCK both do): assignable to buttons like the Windows driver |
| 8 Packaging & polish | **packages done (v0.5.0)**, polish open | **Done:** install target, systemd user unit, `uninstall`, install-layout test, CI, README/docs, udev rule, AppStream metadata, OBS packages for 8 targets with copy-paste install instructions in the README, releases v0.1.0 to v0.5.0. **Open:** install-testing the deb and Arch packages, building OBS from tags automatically (today a manual `git archive` upload), i18n catalogues, Flathub is not viable (needs the spacenav socket and uinput) |

**Deviations from the original plan (all intentional):**
- Native Qt implementation of the spnav socket protocol instead of wrapping libspnav (blocking, fixed socket path, untestable against a fake).
- **No KAuth helper.** `REQ_CFG_SAVE` makes the root spacenavd write `/etc/spnavrc` itself.
- The KCM talks to spacenavd directly for settings; it uses the daemon's D-Bus only for the live window feed and `SuspendProfiles` around Save.
- The daemon loads the KWin tracker script through KWin's scripting D-Bus API instead of installing it with `kpackagetool6`.
- Profiles live in `~/.config/kspacemouse/profiles.json` (JSON, watched by the daemon), not KConfig. They are live-only and never written to spacenavd's config.
- The 3D views need Qt Quick 3D at runtime (`qt6-quick3d`); they load lazily and fall back to a flat drawing without it.

**Hard-won facts (don't rediscover):**
- **Web bridge (found in real browsers):** pages differ. DRIFT//LOCK never acknowledges `self:update` (waiting for acks stalls each frame for the timeout; updates are posted, not awaited) and keeps `view.affine` with the translation at elements 3/7/11 (Onshape and the reference: 12-14; detected from the matrix, `rowMajorOrder` in the metadata is only a hint). Onshape needs each update inside `transaction N … transaction 0` (as in the 3Dconnexion recording) or it stutters; `motion=false` must be debounced (~250 ms); step sizes must follow model size and elapsed time (the reference's constants assume ~2-unit models at 60 Hz). Onshape needs no userscript. Trace: `QT_LOGGING_RULES="kspacemouse.bridge.debug=true;kspacemouse.bridge.wamp.debug=true"`.
- spacenavd streams device events to a new client *before* it answers the protocol handshake; the client must tell event packets from the 4-byte reply by its tag.
- A button bound to an action/key is consumed by spacenavd: no processed press event reaches clients. Ask for raw button events (`SetEvMask` with `EvRawButton`) — also needed by the action engine. The default mask also omits config-change events.
- System Settings opens a KCM at ~673 px and ignores the page's requested width: every tab must fit ~640 px.
- Qt short-cuts in-process D-Bus calls and ignores delayed replies: test those from another process (`qdbus6`).
- Offscreen QML tests: the window is clamped to the small virtual screen, so far-down controls are "clicked" by emitting their signals; software rendering has no 3D, real-GPU screenshots need `QT_QPA_PLATFORM=wayland`.

## Backlog, in priority order (as of 2026-12-04, after v0.5.0)
Priorities are the maintainer's call; this is the proposed order and why.

| # | Item | Why / dependencies | Size |
|---|---|---|---|
| 1 | **Phase 5 action engine, DONE (2026-12-04, released in v0.4.0)** (built and tested so far: action model with physical-key names, `InputSender` + fake + real uinput sender, `ActionEngine` router with the bridge/spacenavd-bound checks, reference-counted holds and release discipline, persistence in actions.json, D-Bus `SetButtonAction`/`ClearButtonAction`/`ButtonActions`; **wired into the daemon with the real uinput sender and live-checked by hand on 2026-12-04: a button typed an "x" in an editor while Onshape kept its own buttons; **Actions tab in the KCM done (2026-12-04)**; **per-profile actions done; scroll, run-a-command and macro actions done, with editors in the Actions and Profiles tabs; udev rule installed; pass-through = leave a button as Nothing**; left out on purpose:** a separate D-Bus-call/global-shortcut action (Run covers `qdbus6 ...`), the puck-driven "Plasma navigation" profile (its own feature), axis filters as hold actions (backlog 6)) (InputSender interface + fake, key combos and clicks, per-profile button actions from raw button events, macros, pass-through of unbound buttons) | The foundation for everything below that touches buttons; `EvRawButton` is already requested; uinput first, libei later | large, in small steps |
| 2 | **Phase 8 packaging, DONE for the first pass (2026-12-04)**: OBS home:emendonca:kspacemouse builds Tumbleweed, Leap 16.0, Fedora 43/44, Debian 13, Ubuntu 25.10/26.04, Arch (Slowroll unresolvable: its Qt lags); AppStream and udev rule shipped. Left: install-test the deb/Arch packages, build from tags (OBS tarball is `git archive` of main labelled 0.4.0), Flathub/other is not viable | Lets others install it; the udev rule is needed by item 1 | medium |
| 3 | **Phase 6 radial menu: geometry DONE (2026-12-05, `src/actions/radialgeometry.*`: `sliceAt` and `Selector` with hysteresis and a once-per-trip flick, 40+ cases, mutation-checked); **the runtime is DONE too (same day): `SpnavClient::rawAxis` + `setRawAxisEnabled`, `ProfileApplier::setMuted` (zeroes spacenavd's sensitivity so every other client stands still; watchdog; the value to restore is kept in `$XDG_RUNTIME_DIR/kspacemouse-muted.json` so a daemon that dies muted repairs it on its next start), `RadialMenu` (open, tap-to-pick or cancel, flick, timeout, closes if the daemon connection drops; axes configurable, default x = raw 0, y = raw 2 (measured on the real device: pushing away is positive; the first guess was inverted)). The user chose this over grabbing the device, because spacenavd's `grab` only keeps the kernel from also seeing the device and does nothing about other spnav clients. **The button action is DONE too (2026-12-05): `Action::Radial` (1-8 slots, each an ordinary tap action or empty, labels, JSON `{"type":"radial","slots":[{"label","action"}]}`, works per button and per profile through the existing bindings), `ActionEngine::setRadialMenu` (press opens, its button picks/cancels, any other button cancels, pause/profile change/device loss close it), wired into `main.cpp`. **The overlay is DONE too (2026-12-05): `src/overlay/` (`RadialOverlay` + `RadialOverlay.qml` with Shapes wedges, labels, lit slice, puck dot; click-through, no focus; LayerShellQt overlay layer on Wayland when found at build time, plain tool window otherwise; wired in `main.cpp`; packaging gained layer-shell-qt build deps and the Shapes QML module for Debian, unverified on OBS until the next tag).** **The KCM editor is DONE too (2026-12-05): `RadialSpec` (slice specs <-> Action, with per-slice error messages), `RadialEditor.qml` (a Kirigami dialog: 4/8 slices, name + any action per slice, flick option), used by both the Actions tab (`DaemonLink::setRadialAction`) and the Profiles tab (`ProfilesModel::setButtonRadial`).** Verified live: opens on the active screen, push away is North, flick is off by default. Still open: tuning the thresholds, and a look at it on the real Wayland session (the unit tests run offscreen; layer-shell placement/centering is unseen). **Sampled on the real device (2026-12-05, `spnavprobe --raw N`): x = raw 0 (right positive), y = raw 2 (away positive); hard pushes reach 400-475 raw; full scale is per axis, sideways 400 and away/toward 440 (was 350 for both). Aim bias: with an 8-slice menu 9 of 12 deliberate aims land on the intended slice, 12/12 if the direction is rotated by about 20 degrees (the user's aims run about 18 degrees counter-clockwise; 4 slices are 8/8 either way). An aim-rotation setting is the remaining idea.** Defaults (centre 0.2, flick 0.9, hysteresis 0.15) are the driver's ratios, untuned on a real device. Before the overlay: check LayerShellQt exists on all 8 OBS targets, and make the input hold-off crash-safe.** Original plan: starting with the selection geometry as a pure, unit-tested function (angle to slice, centre dead zone, hysteresis), then the overlay | Needs item 1 for its actions. Driver facts (decompiled, `3dxware-windows/notes/pie-menu-decompile-findings.md`): tap-to-toggle (opens on a button release), 4 or 8 slots clockwise from North, centre dead zone, 0.25 s fades, a flick past the edge picks a slice. Overlay must not take keyboard focus (our focus-following profiles would switch) and must hold off input while open (spacenavd grab or a temporary sensitivity=0 override); output-centred placement avoids needing KWin for the cursor. Open, needs the real device: which axes, thresholds | large |
| 4 | **DONE (v0.5.0):** *From template* on the Profiles tab (Blender, Bambu Studio, OrcaSlicer, PrusaSlicer; data from the Windows driver's profiles; verify by feel on real slicers) - **Motion defaults for slicers and Blender** as profile templates (slicers pan far harder than they zoom, Blender damps rotation; `notes/profile-comparison.md`, `starter-profiles.json`) | Data exists; profiles already support it; real appIds come from "Use the Window I'm In" | small |
| 5 | **DONE for `view.rotatable` (v0.5.0); `coordinateSystem` deliberately left (the layout autodetect works and no page needs it)** - **Bridge: read `view.rotatable` and `coordinateSystem`**, skip rotation when a page says it cannot rotate | Every page seen answers both; cheap and testable | small |
| 6 | **Axis filters as hold actions, plus presets** (Phase 5 hold machinery) | In the Windows driver a filter is a hold action: active only while its button is held, then restored (decompiled; `notes/native-maps/axis-filter-findings.md`). The 20 modes are not 20 algorithms: each is a per-axis scale array (some zero) plus one boolean "dominant". Most are therefore just `axisSensitivity` presets (our profile overrides already do that); only **dominant** (keep the largest \|axis\| among the allowed ones, zero the rest; earlier axis wins ties) is new logic, and it only makes sense where we own the motion (the bridge). Cures the rotation crosstalk seen with the real mouse. Mind the axis order: the driver's is [x, push/pull, lift, rx, ry, rz], ours [left/right, up/down, push/pull, tilt f/b, twist, tilt l/r] | small to medium; needs item 1 |
| 7 | **Bridge: driver-faithful step scaling** from the visible view and the pivot distance, replacing the model-diagonal heuristic | Decompiled facts: the driver does not use model extents; pan = input x camera-to-pivot distance x view half-size per unit distance (orthographic: input x view size / 2), zoom proportional to the distance to the pivot, pivot defaults to the model's centre of volume. Needs reading `view.fov` (perspective) and using `view.extents`; must be re-tuned live in Onshape and keep the speed sliders. The current heuristic works and was tuned by hand, so this is a refinement, not a fix | medium |
| 8 | **DONE (unreleased, 2026-12-05):** *Bridge: optional response curve and subtractive dead zone*, per profile; global sliders on the Bridge tab, per-profile override on the Profiles tab (the focused profile's values win, the other half follows the saved ones); `ViewMath::applyResponse`, applied to the raw sample before the zoom reads it. Only web CAD is affected, so a profile only matters if it is the browser's (or the default). Not tried against real Onshape by feel yet; the slicer/Blender templates do not set it (nothing there reaches the bridge) | Decompiled: dead zone is subtractive (t = dead band + null radius: \|v\| <= t gives 0, else v - sign(v) x t); the curve acts on each 3-axis group's vector length m: new length = M x (m/M)^c with M = 200 raw units (device range about +-350), c = 1.7 on Blender and the slicers' profiles, skipped at 1.0. spacenavd has no curve, so only the bridge can offer it (native apps cannot be reached from the daemon) | small to medium |
| 9 | **Bridge: Object / Camera / lock-horizon motion modes** in `viewmath` | The Windows driver does these itself, no page support needed; needs a design and a way to choose. NavLib's own mode classes: examine, free object, orbit/fly/free camera, helicopter, walk | medium |
| 10 | **Native NavLib / driver research: DONE (2026-12-04)**, nothing more planned | Findings are in the `3dxware-windows/notes/native-maps/` notes (axis filters, response curve and dead zone, object-mode step, transactions). Not found and not worth chasing now: units of the raw input, the frame-timer period, the exact perspective-pan term, and two filter modes that may be unimplemented | none |
| 11 | **More default button banks** (Windows driver defaults for 12-button models) | Blocked: the physical-to-logical button table is unknown and only a 2-button device is available | blocked |
| 12 | **More hardware info on the Device tab** (low priority): a friendly model name from the USB id (the `3dxware-windows/notes/driver-device-ids.md` table has 28 ids), the USB vendor:product id (spacenavd answers `REQ_DEV_USBID` and `REQ_DEV_TYPE`, which the daemon does not ask for yet), and the kernel's HID version (`0111` on the dev machine, from `/sys/class/input/*/device/id/version`; the closest thing to a firmware number, not guaranteed to be one). spacenavd reports no firmware version and no battery level; reading those would need the vendor's own protocol over the device, which nobody has investigated | small (the ids and HID version); research (firmware, battery) |

## Phase 7b plan (bridge buttons: run the web app's own commands) — built; kept for the reasoning
*Settled live: Onshape acknowledges `commands.activeCommand` and runs the command (e.g. Part Studio: Sketch opens a new sketch). The tree holds ALL contexts at once (Sketch 54, Part Studio 77, Assembly 27 commands, plus an empty Default); `activeSet` only says which is current and arrives alone when it changes. A command only does something in its own context (Sketch: Line does nothing in the Part Studio).*

**What the pages give us.** Both Onshape and DRIFT//LOCK register their commands after the handshake with
`3dx_rpc:update <controller> {"commands":{"activeSet":"Part Studio","tree":{"nodes":[...]}}}`: a tree of categories (`type` 0), action
groups (1) and commands (2) with `id`, `label`, `description`, plus icons as `{"images":[{"id":…,"type":3,"data":<base64 SVG>}]}`. Onshape
changes `activeSet` as the user moves between Part Studio, Sketch, Assembly, … (and re-sends a tree). DRIFT's own code shows how a driver
runs one: write `commands.activeCommand = <id>` (and it also reacts to `events.keyPress` with key codes).

**Design.**
1. Parse and keep each page's command tree (activeSet, flattened list with category path and label; ignore images at first).
2. Bindings per (application name, button): `bridge.json` gets `"buttons": {"Onshape": {"0": "<command id>"}}`; ids that are not in the
   current tree are ignored, never sent. An unbound button keeps today's behaviour (reset to the front view), which becomes a named built-in
   action so it can be chosen explicitly too.
3. A button press on a focused, allowed page with a bound command posts `commands.activeCommand = id` (not awaited, not in a transaction).
4. KCM Bridge tab: a Buttons section, one combo per device button, listing "Reset view" and the commands of the connected page's active set
   (grouped by category); bindings of an application that is not connected are shown by their remembered label.
5. D-Bus: `BridgeCommands` (current tree, for the UI), `BridgeButtonBindings` (rw).

**Unknowns to settle first (live, with the trace on):** does Onshape act on `commands.activeCommand`? what exactly does its tree contain
(full ids/labels, how big, how often re-sent)? does it want `events.keyPress` instead? should bindings depend on `activeSet`?
Order: capture Onshape's real tree (raise the trace's 400-char limit or dump it) -> tests for the parser -> controller/binding logic -> persistence/D-Bus -> UI -> live check.

## Phase 5 plan (action engine + macros)
**Decision (recommended, awaiting nothing else):** send input through uinput behind a small `InputSender` interface; add a libei/portal backend later. Facts on this machine: `/dev/uinput` is accessible to the user via an ACL, `libei` and the portal's RemoteDesktop interface are present. uinput needs no prompt and works in any session; a udev rule will grant access when packaged.
Scope: per-button actions (key combo, mouse click, scroll, run command, D-Bus call, KWin/global shortcut, macro = sequence with delays, built-in sensitivity actions), profile overrides of button actions, then a "Plasma navigation" profile for the puck. Logic tested against a fake `InputSender`; the real uinput path checked on the device with `libinput debug-events`. Button presses come from raw button events. **HW checkpoint 2** after the engine works.

**Known limits to remember:**
- Button actions come from the action engine (uinput); spacenavd's own X11 keysym binding on the Buttons tab still exists and wins for buttons it binds.
- Profiles override motion settings and button actions (global actions can be switched off per application with "Nothing").
- Not tried with real uinput on other desktops than this Plasma/Wayland machine.
- Install with the OBS packages (see the README) or by hand with `sudo cmake --install`; the daemon runs as a systemd user service.
- `/etc/spnavrc` on the dev machine has `led = off` from a Save test.

## Environment findings
- spacenavd 1.4 + libspnav 1.2 installed, service active, `/var/run/spnav.sock` present.
- Plasma 6.8.2 (KWin 6.8.2, Wayland), Qt 6.12 incl. Qt Quick 3D, cmake 4.4, KF6 devel installed.
- SpaceMouse Wireless over Bluetooth is attached (`/dev/input/event31`; not in `lsusb`); `build/bin/spnavprobe` talks to it.
- `/dev/uinput` accessible to the user (ACL); `libei` installed; `org.freedesktop.portal.RemoteDesktop` available.
- Reference clones live in `reference/` (gitignored): spacenavd, spnavcfg, libspnav, spacenav-ws.
- Licensing: spacenavd/spnavcfg are GPL-3.0-or-later, libspnav BSD, **spacenav-ws GPL-3.0** (its LICENSE is the GPLv3 text and GitHub reports GPL-3.0; only its 13-line userscript says MIT — an earlier version of this plan wrongly said MIT). No code was copied from them; the protocol is implemented independently, so kspacemouse uses KDE's licence form (see above). The Onshape bridge (Phase 7) is therefore written clean-room: protocol facts come from the recorded traffic in `reference/spacenav-ws/additional/har_captures`, the WAMP v1 spec and the public DRIFT//LOCK client; spacenav-ws is used only as a numeric oracle for tests and credited in the docs. (Alternative if ever wanted: port it and mark those files GPL-3.0-only.)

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

## NavLib findings from the Windows-driver peer, third pass (2026-12-04; detail in its notes/native-maps/navlib-motion-findings.md)
Read from code unless marked inference. Use when doing backlog items 7 and 9 (driver-faithful step scaling, motion modes):
- Navigation modes: 0 Examine, 1 FreeCamera, 2 Walk, 3 Helicopter, 4 TargetCamera, 5 Orbit, 6 Fly, 7 Microscope. Only 1, 2, 3, 6 get sensor characteristics and velocity easing; 0, 4, 5 none; 7 uses the stronger of two axes x 0.008. Walk has 5 km/h and 1.5 m eye height.
- dt is seconds (double), clamped to 0.064 s; the frame handler multiplies the whole 6-vector by dt (the pipeline outputs per-second rates). Inference: first-person rotation is in*(pi/400) per frame (frame-rate dependent), translation per second.
- Perspective pan uses tan(fov/2) (fov is horizontal): pan = -in * tan(fov/2) * k, move_z = -in_z * k, where k = camera-to-pivot distance; ortho pan = -in * viewHeight/2.
- Settings keys: MotionModel, AutoPivot, PivotVisibility, LockHorizon, DominantMotion, LockStandardViews, SelectionFollower, LockSketchPlane, SuspendInput, LockTo3dviews, MoveObjects, AutokeyAnimation, FirstPersonEaseOut (600), FloorQueryRate (1), InputLatency (0). Default mode is Examine.
- Inference: first-person modes ease out over ~600 ms after input stops; examine/target/orbit stop with the input. Our 250 ms `motion=false` debounce is therefore not the driver's 600 ms (which is first-person only).
- Still open: raw vs normalised input scale at the lambda; axis modes 3/4 look unimplemented.
