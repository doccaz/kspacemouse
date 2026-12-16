# Changelog

All notable changes are listed here, newest first. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

## [0.7.1] - 2026-12-16

### Added
- The warnings that say the daemon is not running (Overview, Profiles, Actions, Bridge, Gamepad) have a **Start daemon**
  button. Quit from the tray leaves the daemon stopped (its unit restarts only on failure) and the panel gave no way back.
- 3D View: a **Camera** selector with CAD's standard views (isometric, front, back, left, right, top, bottom), so the
  puck's screen-aligned axes can be felt without the isometric angle.
- Bridge tab: buttons to open Onshape and DRIFT//LOCK in the browser, with a reminder to accept the bridge certificate
  (once in each browser) first.

### Fixed
- The settings panel was slow to follow the puck: every motion event re-evaluated all the live bindings. Updates are now
  limited to 60 per second.
- The panel could say "No 3D mouse is connected" for a mouse that was there, and never recover, when the first
  device-name request failed. It now asks again, up to three times.

## [0.7.0] - 2026-12-15

### Added
- Gamepad mode: the puck as a virtual joystick for games (six axes, joystick buttons), created through `/dev/uinput`
  only while a profile that turns it on is active. A profile has a `joystick` block (on/off, optional axis mapping with
  invert, dead zone and curve per axis, optional button map); the Profiles tab has the switch and lets a button keep its
  action instead. A new **Gamepad** tab has the master switch, how the device introduces itself (name, vendor and product,
  button count, with presets for joysticks SDL knows), the device's error, and a warning when `grab` is off. Settings are
  kept in `~/.config/kspacemouse/joystick.json` and are on D-Bus (`Joystick*`, `SetJoystickIdentity`).

## [0.6.6] - 2026-12-15

### Fixed
- Profiles never switched with the focused window on KWin 6.8: the daemon loaded its focus-tracking script into KWin but
  KWin did not run it on `Script.run` alone, so the daemon never learned which window had focus. The daemon now also calls
  `Scripting.start()`.

## [0.6.5] - 2026-12-12

### Changed
- The RPM spec file is licensed MIT, as the openSUSE:Factory and KDE:Extra rules require (it carried an extra CC0 line).


## [0.6.4] - 2026-12-12

### Added
- The Overview page's "daemon not running" hint and the "spacenavd is not running" message have a "Copy command" button.

### Fixed
- Left-clicking the tray icon opens the settings page (it did nothing).

### Changed
- README: the Overview, 3D View, Profiles, Device, Bridge and Actions pictures are re-rendered from the current build.

## [0.6.3] - 2026-12-07

### Added
- The tray icon's menu has a "Configure..." item that opens the 3D Mouse settings page directly, so System Settings no
  longer has to be opened by hand first.

### Changed
- Compiler warnings from the OBS builds are gone: the device-info replies in the daemon core are laid out one statement per line (the one-line `if ...; finish();` form read as if `finish()` were guarded), the test server no longer uses C++20 designated initialisers, and `ProfilesModel::revert()` is marked `override`.
- Packaging: the RPM build now runs the unit tests (`%check`, under a session bus), and the spec, Debian and Arch files
  recommend Qt Quick 3D (for the 3D views) and `openssl` (the web bridge makes its certificate with it). The KCM's
  licence now reads `GPL-2.0-only OR GPL-3.0-only`, like the packages, and the README explains the tag.
- Packaging: the RPM `%check` now really validates the AppStream metadata. `appstream` was not a build requirement, so
  the check was skipped without anyone noticing; a failure now fails the build.
- README: a section on the radial menu with 4- and 8-slice pictures, drawn from the overlay's own QML by the new `tools/radialshot`.

## [0.6.2] - 2026-12-06

### Fixed
- The tray daemon crashed (segmentation fault) every time it was stopped while the web bridge was on, which left a core
  dump on each `systemctl --user stop` or restart. Its tray menu was deleted before the bridge, and the bridge's last
  signal reached the deleted menu. A test now stops the daemon with the bridge listening and requires a clean exit.
- The daemon logged `QCommandLineParser: option already added: "h"` at every start; the help option is now added once.

## [0.6.1] - 2026-12-06

### Fixed
- The Debian and Ubuntu packages failed to build in 0.6.0 (the source description missed the layer-shell development
  package); a check now keeps it in step with `debian/control`. There is no other change, and 0.6.0 was never published
  as a release.

## [0.6.0] - 2026-12-06

### Added
- **More about the device on the Device tab:** a friendly model name and the USB id (`256f:c63a`) from spacenavd, and the kernel's HID version (the closest thing to a firmware number; hover for the caveat). Rows the system cannot fill in are hidden. Firmware and battery are still unavailable: spacenavd does not report them.
- **Radial menu.** Edit it in the Actions tab (and per profile in the Profiles tab): pick *Radial menu* for a button, then *Edit radial menu…* for 4 or 8 slices, each with a name and any ordinary action. Pushing the puck all the way out picks only if you ask for it. A new button action type, `radial`, holds one to eight slices, each an ordinary action that runs as a tap; the button opens the menu, the puck picks (a second tap, or a flick past the rim), another button cancels. While it is open every other client is silenced and the puck is read from spacenavd's raw axis events; the sensitivity always comes back, even after a crash, and a menu nobody finishes closes itself after 15 seconds. The menu is drawn as a round overlay centred on the screen (a layer-shell surface on Wayland, which takes no keyboard or pointer input; a plain always-on-top window elsewhere), lighting the slice under the puck.
- **Dead zone and response curve for the web bridge**, in the style of 3Dconnexion's driver (decompiled): a subtractive dead zone per axis, then a power curve on the length of the translation and of the rotation vector. Sliders on the Bridge tab, and an optional override per profile on the Profiles tab (saved in `profiles.json`, applied while that profile is focused). Off by default and an exact no-op until changed; spacenavd is not involved.
- **An application icon** (a SpaceMouse puck on its base with the blue LED ring), installed as `kspacemouse` in the hicolor theme and used by the tray, the notifications, the desktop file, the System Settings module and the AppStream metadata, which used to borrow `input-mouse`.

## [0.5.1] - 2026-12-04

### Added
- **Overview tab**, now the first tab and the one the module opens on: whether the device is found, whether the tray daemon
  runs (with the command to start it when it does not), the active profile, what the browser bridge is doing, whether
  button actions are ready, and buttons that jump to the other tabs.
- The Overview ends with the version, licence and project link. The module's metadata also carries them (a build check
  keeps its version equal to the project version).

## [0.5.0] - 2026-12-04

### Added
- **Profile templates.** *From template* on the Profiles tab starts a profile for Blender, Bambu Studio, OrcaSlicer or
  PrusaSlicer with the application's window names and the motion tuning 3Dconnexion's own driver uses for it: Blender
  damps rotation (x0.69), the slicers zoom far less than they pan (push/pull x0.13, x0.26 for PrusaSlicer). Adjust by feel.
- **Packages on the openSUSE Build Service** (`home:emendonca:kspacemouse`): openSUSE Tumbleweed and Leap 16.0, Fedora 43
  and 44, Debian 13, Ubuntu 25.10 and 26.04, and Arch, from one spec, one `debian/` and one `PKGBUILD` in `packaging/`;
  AppStream metadata is installed.

### Changed
- The bridge reads `view.rotatable` with the other properties on every frame; a page that says its view cannot rotate is
  only panned and zoomed. A page that does not know the property, or answers oddly, is treated as able to rotate.
- The profile list counts a profile's button overrides among its changed settings (a profile that only changes buttons
  used to show nothing).
- The Actions tab's introduction describes all five kinds of action.

### Fixed
- Tests that used `QJsonDocument` without including it failed to build with Debian's Qt.

## [0.4.0] - 2026-12-04

### Added
- **Button actions on the desktop, with an Actions tab.** A device button can press a key combination or
  click a mouse button, as a tap (press and release when the button goes down) or a hold (keys stay down until the button
  comes up). Keys are named physical keys (`ctrl`, `z`, `f5`, `pageup`, ...). Set one with
  `qdbus6 org.kde.kspacemouse /KSpaceMouse org.kde.kspacemouse.Daemon.SetButtonAction 1 '{"type":"keys","keys":["ctrl","z"]}'`
  (button 1 is the second button), clear it with `ClearButtonAction`; the tab does the same; they are remembered in `~/.config/kspacemouse/actions.json`.
  The new **Actions** tab sets them without the command line: one row per device button, choose *Nothing*, *Press keys*
  (typed as `ctrl+shift+z`, checked as you type) or *Click*, and optionally *Hold*. It applies immediately and warns
  about buttons spacenavd handles itself and about why input cannot be sent.
- **More action types: scroll, run a command, and macros.** *Scroll* turns the mouse wheel up, down, left or right by a
  number of notches; as a hold it keeps scrolling while the button is down. *Run a command* starts a program with its
  arguments (`firefox --new-window`, `notify-send "two words"`): words are split on spaces, double quotes group, and it is
  never passed through a shell. A *macro* plays up to 32 steps written as text, `ctrl+a; wait 100; click left;
  scroll down 2; f5`, with pauses of up to 5 s (15 s in all). A macro runs once per press, one at a time, and stops at
  once if the daemon pauses, the device goes away, the profile or an action changes, or the daemon quits. The Actions and
  Profiles tabs edit all of them. A udev rule (`70-kspacemouse-uinput.rules`) is installed so the person at the machine can
  use `/dev/uinput` without a hand-made ACL. Passing a button to a spacenav-aware application needs nothing new: leave it as
  *Nothing*, which is what the Actions tab and profiles already offer.
- **Per-application button actions, with an editor on the Profiles tab.** A profile in `profiles.json` may
  carry an optional `"buttons"` section: for each button either an action of its own or `{"type":"none"}` to switch a
  global action off while that application has focus. A button the profile does not mention keeps its global action;
  files written before this load unchanged, and the module's Apply keeps the section. Anything held is released when
  the active profile changes. On the **Profiles** tab, *Buttons while it applies* shows one row per button: *Same as
  everywhere*, *Nothing*, *Press keys* or *Click*, with *Hold*; it is saved with Apply like the rest of the profile.
  - One router decides who acts on a press: a web page the bridge is driving keeps the buttons (so Onshape's reset and
    command buttons are unaffected), and a button spacenavd binds itself (Buttons tab) is left to spacenavd.
  - Nothing is left stuck: whatever is held is released when the button comes up, the daemon is paused, the device goes
    away, an action changes, or the daemon quits; a key shared by two held buttons stays down until the last one lets go.
  - Input goes through a virtual keyboard-and-mouse device made with `/dev/uinput` on first use. It needs write access to
    `/dev/uinput` (a udev rule will grant it when packaged); without it the daemon reports why in `ActionsError`.

## [0.3.0] - 2026-12-03

Puck buttons can run Onshape's own commands, with a useful default out of the box.

### Added
- **Puck buttons can run the web application's own commands.** Onshape (and other pages) register their commands; on the
  Bridge tab, **What the buttons do**, pick the application, the context (Sketch, Part Studio, Assembly) and a command for
  each button. Pressing it runs that command in the page, for example *Part Studio: Sketch* opens a new sketch. A button
  with no command still resets the view. The lists are remembered, so you can set buttons up without the application open.
  Checked by hand in Onshape. D-Bus: `BridgeCommands`, `BridgeButtonBindings`, `SetButtonBinding`, `ClearButtonBinding`.

- **Suggested buttons for Onshape.** The first time the bridge sees Onshape, button 1 gets a useful command in each
  context: *Sketch* in the Part Studio, *Dimension* while sketching, *Insert* in an Assembly. Button 2 keeps resetting the
  view. They are an ordinary one-time starting point, written into your settings: change or clear them freely, they never
  come back by themselves, and **Use the suggested buttons** on the Bridge tab puts them back whenever you like. Nothing
  is suggested for a command the page does not offer, and an application you already set up is left alone.
  (D-Bus: `BridgeSuggestedApps`, `UseSuggestedButtons`.)

### Changed
- The Bridge tab now says at the top that its changes take effect immediately and do not wait for Apply.
- The Bridge tab puts what you use most first (status, buttons, speeds) and folds the rarely edited lists of allowed
  websites and applications away under **Allowed websites and applications**.
- In the button picker, the commands of the context you are editing come first, with plain labels (Onshape's Part Studio
  alone has 77); the other contexts' follow as "Category: Label".

## [0.2.0] - 2026-12-03

The web bridge: move the view in Onshape (and other browser CAD) with the puck, with no extra services or userscripts.

### Added
- **Web bridge for browser CAD, off by default.** A local HTTPS/WebSocket service built into the daemon speaks the
  protocol 3Dconnexion's web clients expect. It listens only on `127.51.68.120:8181`, with a certificate made on your
  computer (`~/.local/share/kspacemouse/bridge`, key readable only by you), and only answers the websites and application
  names you list (Onshape and the DRIFT//LOCK training game by default; wildcards are refused). Accept the certificate
  once by opening the bridge address in your browser. Works in Onshape without a userscript or extension, unlike the
  Python bridge. See the README's "Using it with Onshape".
- **Bridge tab** in the module: on/off switch, live status (which pages are connected), the allowed websites and
  applications, and three live speed sliders (moving, turning, zooming). Changes apply at once and are remembered in
  `~/.config/kspacemouse/bridge.json`. A tray menu entry turns the bridge on and off too.
- D-Bus properties for all of it (`BridgeEnabled`, `BridgeState`, `BridgeAllowedOrigins`, `BridgePanSpeed`, ...).
- A protocol trace for diagnosing a misbehaving page: `QT_LOGGING_RULES="kspacemouse.bridge.debug=true;kspacemouse.bridge.wamp.debug=true"`.

### How it behaves (found by testing in a real browser)
- Speeds follow the size of your model and the time between updates, so small parts are not flung across the screen.
- Each update is one transaction, as 3Dconnexion's own driver sends it; without that Onshape stuttered badly.
- The end of a gesture is only reported after the puck has rested for a quarter of a second, so a hand passing
  through the dead zone does not restart Onshape's interactive mode.
- Pages that never acknowledge updates (the game) are not waited for, and pages that lay their view matrix out
  differently are detected and handled.

### Changed
- `tst_kcmqml` runs under `dbus-run-session` with the desktop portal disabled. CI installs `qt6-websockets-devel` and `openssl`.

## [0.1.1] - 2026-12-03

A fix for a crash in 0.1.0, plus a clearer 3D test view. Everyone on 0.1.0 should update.

### Fixed
- **Crash when leaving the module while a 3D view was showing** (for example clicking another page in System Settings
  while on the 3D View or Device tab). The "3Dconnexion" lettering on the 3D device model used a live QML item as a
  texture; Qt Quick 3D attaches such an item to the window, and tearing the page down destroyed it after its window.
  The lettering is now a plain image. The Device tab crashed on every close and the 3D View tab on most; both now
  survive repeated opening and closing. `tools/stress-teardown.sh` reproduces this kind of crash, and
  `KSPACEMOUSE_START_TAB` opens the module on a given tab for it.

### Changed
- The 3D test view uses CAD's conventions, as in Onshape's default view: Z up (blue), X towards you and to the lower right
  (red), Y away to the upper right (green), seen from the isometric camera. The axis arrows are longer so none hides
  behind the cube.

## [0.1.0] - 2026-12-02

First release. It works on real hardware (a SpaceMouse Wireless over Bluetooth) and is meant for early adopters.

### Added
- Native Qt client for the spacenavd socket protocol, and typed configuration access.
- `kspacemouse-daemon`: reconnecting core, tray icon, notifications, D-Bus interface, KWin focus tracker.
- System Settings module "3D Mouse" with Test, 3D View, Motion, Buttons, Profiles and Device tabs.
- Per-application profiles with live motion overrides, a window picker, and a Save that never leaks a profile's
  values into `/etc/spnavrc`.
- 3D device model and 3D test view (Qt Quick 3D, with a flat fallback).
- KDE-style licensing (REUSE-compliant), documentation with screenshots, and a banner.
- Install target, systemd user service (`kspacemouse-daemon.service`), the standard `uninstall` target, and a test that
  installs into a scratch directory, checks the layout and uninstalls again.
- GitHub Actions: build and run all tests on openSUSE Tumbleweed, plus a REUSE licence check.

### Fixed during development (worth knowing about)
- spacenavd streams device events before it answers the protocol handshake; the client now tells them apart by tag
  (this made the module come up empty when opened while moving the puck).
- Buttons bound to an action are swallowed by spacenavd; the module reads raw button events so they still light up.
- The 3D test view moves the object in the camera's axes (push/pull is depth, with the sign that matches a real
  device), over a ground plane that never cuts through it.

[Unreleased]: https://github.com/doccaz/kspacemouse/compare/v0.7.1...HEAD
[0.7.1]: https://github.com/doccaz/kspacemouse/compare/v0.7.0...v0.7.1
[0.7.0]: https://github.com/doccaz/kspacemouse/compare/v0.6.6...v0.7.0
[0.6.6]: https://github.com/doccaz/kspacemouse/compare/v0.6.5...v0.6.6
[0.6.5]: https://github.com/doccaz/kspacemouse/compare/v0.6.4...v0.6.5
[0.6.4]: https://github.com/doccaz/kspacemouse/compare/v0.6.3...v0.6.4
[0.6.3]: https://github.com/doccaz/kspacemouse/compare/v0.6.2...v0.6.3
[0.6.2]: https://github.com/doccaz/kspacemouse/compare/v0.6.1...v0.6.2
[0.6.1]: https://github.com/doccaz/kspacemouse/compare/v0.6.0...v0.6.1
[0.6.0]: https://github.com/doccaz/kspacemouse/compare/v0.5.1...v0.6.0
[0.5.1]: https://github.com/doccaz/kspacemouse/compare/v0.5.0...v0.5.1
[0.5.0]: https://github.com/doccaz/kspacemouse/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/doccaz/kspacemouse/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/doccaz/kspacemouse/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/doccaz/kspacemouse/compare/v0.1.1...v0.2.0
[0.1.1]: https://github.com/doccaz/kspacemouse/compare/v0.1.0...v0.1.1
[0.1.0]: https://github.com/doccaz/kspacemouse/releases/tag/v0.1.0
