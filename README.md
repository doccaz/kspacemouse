<p align="center">
  <img src="docs/images/banner.svg" alt="kspacemouse: your 3Dconnexion SpaceMouse, at home on KDE Plasma 6" width="100%">
</p>

<p align="center">
  <a href="https://github.com/doccaz/kspacemouse/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/doccaz/kspacemouse/actions/workflows/ci.yml/badge.svg"></a>
  <a href="https://github.com/doccaz/kspacemouse/releases"><img alt="Latest release" src="https://img.shields.io/github/v/release/doccaz/kspacemouse?include_prereleases&sort=semver"></a>
  <a href="https://github.com/doccaz/kspacemouse/commits/main"><img alt="Last commit" src="https://img.shields.io/github/last-commit/doccaz/kspacemouse"></a>
  <img alt="status: work in progress" src="https://img.shields.io/badge/status-work%20in%20progress-orange">
  <img alt="KDE Plasma 6" src="https://img.shields.io/badge/KDE%20Plasma-6-1d99f3?logo=kde&logoColor=white">
  <img alt="Qt 6" src="https://img.shields.io/badge/Qt-6-41cd52?logo=qt&logoColor=white">
  <a href="#licence"><img alt="licence" src="https://img.shields.io/badge/licence-GPL--2.0%20%7C%20GPL--3.0%20%28KDE%29-blue"></a>
  <a href="https://build.opensuse.org/package/show/home:emendonca:kspacemouse/kspacemouse"><img alt="OBS build status" src="https://build.opensuse.org/projects/home:emendonca:kspacemouse/packages/kspacemouse/badge.svg?type=default"></a>
  <a href="https://reuse.software"><img alt="REUSE compliant" src="https://img.shields.io/badge/REUSE-compliant-3da639"></a>
</p>

<p align="center">
  <b>A Plasma-native control panel, tray daemon and per-application profiles for 3Dconnexion SpaceMouse devices.</b><br>
  Built on <a href="https://github.com/FreeSpacenav/spacenavd">spacenavd</a>, so Blender, FreeCAD and every other spnav client keep working.
</p>

<p align="center">
  <img src="docs/images/hero.png" alt="The 3D Mouse module in System Settings: the 3D test view and the Profiles page" width="100%">
</p>

## Why

On Linux the SpaceMouse story is three separate pieces: a driver daemon (`spacenavd`), a plain Qt configuration tool
(`spnavcfg`) and a Python bridge for browser CAD. None of them feels like part of the desktop. kspacemouse aims at the
experience of the Windows 3Dconnexion driver, but done the Plasma way: a page in System Settings, a tray icon,
settings that follow the application you are working in, radial menus, macros and a built-in Onshape bridge.

> **Status: early (0.6).** The settings module, the daemon, per-application profiles, button actions and macros, the
> radial (pie) menu and the Onshape bridge work, and are tested on real hardware (a SpaceMouse Wireless over
> Bluetooth). Packages for several distributions build on the openSUSE Build Service (see
> [Installing](#installing-from-the-build-service)); see the [roadmap](#roadmap) for what is next.

## What works today

- 🎛️ **A real System Settings module, "3D Mouse"**: sensitivity, dead zones, inversion, axis remapping, Swap Y/Z, button
  mapping, LED, key repeat. Try changes live, then save them to spacenavd's own config file. No root helper needed.
- 🧊 **A live 3D test view**: fly a cube with the puck as a CAD program would (slide to move it across the screen,
  push and pull to send it away or bring it closer, tilt and twist to turn it) in the isometric view a CAD program resets to (Z up, same axes and colours as Onshape) over a ground plane like a slicer's bed,
  next to a 3D model of your device that tilts with the real puck and lights its buttons. Feel what a setting does
  *before* you apply it.
- 🪟 **Per-application profiles**: Blender gets one sensitivity, Orca Slicer another. A profile changes only the motion
  settings you tick while its application has focus, then puts everything back. "Use the Window I'm In…" picks the
  application for you, and "From template" starts a profile for Blender, Bambu Studio, OrcaSlicer or PrusaSlicer with
  the tuning 3Dconnexion's own driver uses for them (Blender damps rotation; slicers zoom far less than they pan).
- 🔘 **Buttons that do things on the desktop**: press a key combination, click, scroll, run a program or play a short
  macro, everywhere or only while a given application has focus. See [Making buttons do things](#making-buttons-do-things).
- 🌐 **A web bridge for browser CAD**: move the view in **Onshape** with the puck, with no Python service, userscript or
  browser extension. Off until you switch it on; only the websites and applications you list can connect. See
  [Using it with Onshape](#using-it-with-onshape).
- 🎮 **The puck as a joystick in games**: a virtual joystick (six axes and the buttons) that exists only while the profile
  of your game is in front, so games that read joysticks and ignore 3D mice can use it. See
  [Using it in games](#using-it-in-games).
- 🔔 **A tray daemon** that follows spacenavd across restarts and hot-plugging, shows the active profile, notifies you
  when the device connects or goes away, and exposes its state on D-Bus (`org.kde.kspacemouse`).
- 🧪 **Tested, not hoped for**: nearly 500 automated test cases against a fake spacenavd, many of them checked by
  deliberately breaking the code and seeing a test fail.

## A look around

<table>
  <tr>
    <td width="33%"><a href="docs/images/tab-overview.png"><img src="docs/images/tab-overview.png" alt="Overview tab"></a><br><sub><b>Overview</b>: device, daemon, profile, bridge and actions at a glance</sub></td>
    <td width="33%"><a href="docs/images/tab-test.png"><img src="docs/images/tab-test.png" alt="Test tab"></a><br><sub><b>Test</b>: six axes and the buttons, live</sub></td>
    <td width="33%"><a href="docs/images/tab-3d-view.png"><img src="docs/images/tab-3d-view.png" alt="3D View tab"></a><br><sub><b>3D View</b>: fly the test object</sub></td>
  </tr>
  <tr>
    <td width="33%"><a href="docs/images/tab-motion.png"><img src="docs/images/tab-motion.png" alt="Motion tab"></a><br><sub><b>Motion</b>: per-axis sensitivity, dead zone, invert, remap</sub></td>
    <td width="33%"><a href="docs/images/tab-buttons.png"><img src="docs/images/tab-buttons.png" alt="Buttons tab"></a><br><sub><b>Buttons</b>: remap, built-in actions, keys</sub></td>
    <td width="33%"><a href="docs/images/tab-profiles.png"><img src="docs/images/tab-profiles.png" alt="Profiles tab"></a><br><sub><b>Profiles</b>: per-application motion and buttons, templates</sub></td>
  </tr>
  <tr>
    <td width="33%"><a href="docs/images/tab-device.png"><img src="docs/images/tab-device.png" alt="Device tab"></a><br><sub><b>Device</b>: model and USB id, LED, grab, key repeat, save and restore</sub></td>
    <td width="33%"><a href="docs/images/tab-bridge.png"><img src="docs/images/tab-bridge.png" alt="Bridge tab"></a><br><sub><b>Bridge</b>: browser CAD such as Onshape, allowed sites, speeds</sub></td>
    <td width="33%"><a href="docs/images/tab-actions.png"><img src="docs/images/tab-actions.png" alt="Actions tab"></a><br><sub><b>Actions</b>: keys, clicks, scrolling, commands and macros</sub></td>
  </tr>
</table>

## Installing from the build service

Packages are built on the [openSUSE Build Service](https://build.opensuse.org/project/show/home:emendonca:kspacemouse)
(project `home:emendonca:kspacemouse`) for **openSUSE Tumbleweed and Leap 16.0, Fedora 43 and 44, Debian 13, Ubuntu 25.10
and 26.04, and Arch**. Pick your system, paste the block, then follow [After installing](#after-installing). The
repositories are signed with the project key, fingerprint `7F0B E066 4FD8 9DC8 70EC 7D43 8E95 5315 2D76 C052`.

The Debian, Ubuntu and Arch packages build cleanly but have not been tried on those systems yet; reports are welcome.

### openSUSE Tumbleweed

```bash
sudo zypper addrepo --refresh https://download.opensuse.org/repositories/home:/emendonca:/kspacemouse/openSUSE_Tumbleweed/home:emendonca:kspacemouse.repo
sudo zypper --gpg-auto-import-keys refresh
sudo zypper install kspacemouse
```

### openSUSE Leap 16.0

```bash
sudo zypper addrepo --refresh https://download.opensuse.org/repositories/home:/emendonca:/kspacemouse/openSUSE_Leap_16.0/home:emendonca:kspacemouse.repo
sudo zypper --gpg-auto-import-keys refresh
sudo zypper install kspacemouse
```

### Fedora 43 or 44

```bash
# use Fedora_43 instead of Fedora_44 on Fedora 43
sudo dnf config-manager addrepo --from-repofile=https://download.opensuse.org/repositories/home:/emendonca:/kspacemouse/Fedora_44/home:emendonca:kspacemouse.repo
sudo dnf install kspacemouse
```

### Debian 13

```bash
REPO=https://download.opensuse.org/repositories/home:/emendonca:/kspacemouse/Debian_13
curl -fsSL $REPO/Release.key | gpg --dearmor | sudo tee /etc/apt/trusted.gpg.d/home_emendonca_kspacemouse.gpg >/dev/null
echo "deb $REPO/ /" | sudo tee /etc/apt/sources.list.d/home_emendonca_kspacemouse.list
sudo apt update
sudo apt install kspacemouse
```

### Ubuntu 25.10 or 26.04

```bash
# use xUbuntu_26.04 instead of xUbuntu_25.10 on Ubuntu 26.04
REPO=https://download.opensuse.org/repositories/home:/emendonca:/kspacemouse/xUbuntu_25.10
curl -fsSL $REPO/Release.key | gpg --dearmor | sudo tee /etc/apt/trusted.gpg.d/home_emendonca_kspacemouse.gpg >/dev/null
echo "deb $REPO/ /" | sudo tee /etc/apt/sources.list.d/home_emendonca_kspacemouse.list
sudo apt update
sudo apt install kspacemouse
```

### Arch Linux

spacenavd is not in the official repositories; install it from the AUR first (for example `yay -S spacenavd`).

```bash
curl -fsSL https://download.opensuse.org/repositories/home:/emendonca:/kspacemouse/Arch_Extra/x86_64/home_emendonca_kspacemouse_Arch_Extra.key | sudo pacman-key --add -
sudo pacman-key --lsign-key 7F0BE0664FD89DC870EC7D438E9553152D76C052
printf '\n[home_emendonca_kspacemouse_Arch_Extra]\nServer = https://download.opensuse.org/repositories/home:/emendonca:/kspacemouse/Arch_Extra/$arch\n' | sudo tee -a /etc/pacman.conf >/dev/null
sudo pacman -Sy kspacemouse
```

### After installing

```bash
# 1. The driver that talks to the device (the package depends on it; on Arch it comes from the AUR)
sudo systemctl enable --now spacenavd

# 2. Let the logged-in user create the virtual keyboard and mouse that button actions use
sudo udevadm control --reload && sudo udevadm trigger --subsystem-match=misc --sysname-match=uinput

# 3. The tray daemon, for your user (it then starts with every graphical session)
systemctl --user enable --now kspacemouse-daemon.service

# 4. Open the settings: System Settings > Input Devices > 3D Mouse, or
kcmshell6 kcm_kspacemouse
```

If System Settings does not list the **3D Mouse** page yet, restart it (`kquitapp6 systemsettings`, then start it again).
If button actions say they cannot send input, log out and in once so the udev rule's access applies to your session.
The Onshape bridge stays off until you switch it on in the **Bridge** tab.

### Updating and removing

Updates arrive with your normal system updates. To remove kspacemouse and its repository:

```bash
# openSUSE
sudo zypper remove kspacemouse && sudo zypper removerepo home_emendonca_kspacemouse
# Fedora
sudo dnf remove kspacemouse && sudo rm /etc/yum.repos.d/*emendonca*kspacemouse*.repo
# Debian and Ubuntu
sudo apt remove kspacemouse && sudo rm /etc/apt/sources.list.d/home_emendonca_kspacemouse.list /etc/apt/trusted.gpg.d/home_emendonca_kspacemouse.gpg
# Arch: delete the [home_emendonca_kspacemouse_Arch_Extra] block from /etc/pacman.conf, then
sudo pacman -R kspacemouse
```

Prefer to build it yourself? See [Install](#install) for building from source, and `packaging/` for the spec, Debian files and PKGBUILD.

## Making buttons do things

Open **System Settings → 3D Mouse → Actions**: one row per device button. Choose what it does:

| Action | Example |
|---|---|
| **Press keys** | `ctrl+shift+z`, or `f5`. Tap presses and releases; *Hold* keeps the keys down while the button is down |
| **Click** | left, middle or right; *Hold* for drag-like use |
| **Scroll** | up, down, left or right by some notches; *Keep scrolling* repeats while the button is held |
| **Run a command** | `firefox --new-window`, `notify-send "two words"`. Words split on spaces, double quotes group, it is run directly and **never through a shell** |
| **Macro** | `ctrl+a; wait 100; ctrl+c; click left; scroll down 2`: up to 32 steps, pauses up to 5 s |
| **Radial menu** | a pie menu of 4 or 8 slices, each doing any of the actions above once. Tap the button to open it, push the puck toward a slice and tap again to pick it (any other button cancels). Edit it with *Edit radial menu…*; *Also pick by pushing the puck all the way out* is off by default. While it is open other 3D applications stand still |

Changes apply at once. To make a button behave differently in one application, use the **Profiles** tab: *Buttons while it
applies* lets each button be *Same as everywhere*, *Nothing* (switch the global action off in that application) or
any of the actions above; it is saved with Apply like the rest of the profile.

### The radial menu

Bind a button to **Radial menu** and it opens a pie menu in the middle of the screen you are working on. Tap the button,
push the puck toward a slice (the lit slice and the dot show where you are aiming), then tap the button again to pick it.
Any other button cancels, and so does waiting too long. While the menu is open every other 3D application stands still,
so the puck steers only the menu. Slices run clockwise from the top, and the top is *away from you*. Choose **4 or 8
slices** in *Edit radial menu…*; each slice has a name and any of the actions above. Four slices are easiest to hit; eight
suit longer menus, and diagonals land correctly.

<table>
  <tr>
    <td align="center"><img src="docs/images/radial-4.png" alt="A four-slice radial menu with Undo lit" width="300"><br><sub><b>4 slices</b>: Undo, Redo, Paste, Copy</sub></td>
    <td align="center"><img src="docs/images/radial-8.png" alt="An eight-slice radial menu with Redo lit" width="300"><br><sub><b>8 slices</b>: the puck pushed up and right lights Redo</sub></td>
  </tr>
</table>

The pictures are drawn from the overlay's own QML (`tools/radialshot`), so the colours follow your Plasma theme. A menu can
also pick by pushing the puck all the way out (*Also pick by pushing the puck all the way out*, off by default).

Good to know:

- Input is sent through a virtual keyboard-and-mouse device made with `/dev/uinput`, created the first time an action runs.
  The installed udev rule (`70-kspacemouse-uinput.rules`) gives the person at the machine access; if it is missing the Actions
  tab says why input cannot be sent. Keys are *physical* keys (what your layout makes of them is up to the desktop).
- Who handles a button: a web page the bridge is driving keeps the buttons (so Onshape's own button commands are not
  disturbed), and a button spacenavd binds itself (Buttons tab) stays spacenavd's, the Actions tab says so. Everything else is
  yours.
- **Passing a button through to an application** (Blender, FreeCAD and other spacenav-aware programs read the buttons
  themselves) needs nothing special: leave it as *Nothing*, or choose *Nothing* in that application's profile.
- Nothing is left stuck: held keys are released when the button comes up, the daemon is paused, the device goes away,
  the profile changes or the daemon quits.

## Using it in games

Games read joysticks, not 3D mice. In **gamepad mode** the daemon creates a virtual joystick through `/dev/uinput`
(the same permission the button actions use) that follows the puck: six axes (X, Y, Z, Rx, Ry, Rz, each +-350 like
spacenavd's own scale) and joystick buttons. It exists only while a profile that turns it on is active, so the rest of
the time your desktop behaves as usual.

1. Open **System Settings → 3D Mouse → Profiles**, pick (or add) the profile of your game, and tick
   **Use the puck as a joystick**. Leave a button off the list to keep its own action, for example the radial menu.
2. Press **Apply**. The joystick appears when the game's window gets focus.
3. On the **Gamepad** tab you can switch the mode off altogether, and change how the joystick introduces itself.

Games that use SDL look a device up by its vendor and product number. An unknown one is taken for a gamepad whose two
trigger axes only go one way, so the default identity is a real joystick's (a Logitech Attack 3, `046d:c214`); there are
presets for two more. Turn **Grab the device** on (Device tab, the default) so the game does not also see the real 3D
mouse next to the virtual joystick. The axis assignment, invert, dead zone and curve of each axis, and button numbers,
can be set in `~/.config/kspacemouse/profiles.json` under a profile's `joystick` block (there is no editor for them
yet). Tested with `jstest`; reports from real games are welcome.

## Using it with Onshape

Browser-based CAD programs talk to a local "3Dconnexion service". kspacemouse includes one, built into its daemon.

1. Open **System Settings → 3D Mouse → Bridge** and switch **Enable the web bridge** on (or tick it in the tray menu).
2. Click **Open the bridge address in the browser** and accept the security warning once. The page it opens says
   "KSpaceMouse bridge". The certificate was made on your computer (in `~/.local/share/kspacemouse/bridge`) and is only
   valid for the bridge's own address, `127.51.68.120`. Do this in each browser you use; some browsers ask again after a while.
3. Reload your Onshape document, click in the model view and move the puck. Push and pull zoom, lift slides the view,
   tilt and twist turn it. Button 1 runs a useful Onshape command for where you are (Sketch in the Part Studio, Dimension
   while sketching, Insert in an Assembly) and button 2 resets the view to the front. Change them on the Bridge tab,
   *What the buttons do*; *Use the suggested buttons* puts the defaults back.

Good to know:

- **It only talks to this computer**, on `127.51.68.120:8181`, and only to the websites listed on the Bridge tab (Onshape
  by default; wildcards are refused). Removing a site disconnects its pages at once.
- **Speeds follow the size of your model.** Three sliders (moving, turning, zooming) let you tune them; they apply live.
- **A dead zone and a response curve for web CAD**, as in 3Dconnexion's own driver: the dead zone is subtractive (small pushes are ignored and the motion fades in smoothly past it) and the curve makes small pushes gentler and big ones stronger (1 = a straight line). Set them on the Bridge tab, or per profile on the Profiles tab (put them on your browser's profile, since they only affect the bridge). They stack on top of the Motion tab's own settings.
- **To practise**, a free browser game such as [DRIFT//LOCK](https://driftlock.online) (made by someone else) uses the same
  connection and is on the default list.
- Other web apps that use 3Dconnexion's web protocol may work too; add the website under *Websites allowed to connect* and
  the name the page announces under *Applications allowed to be driven*.
- If something misbehaves, `QT_LOGGING_RULES="kspacemouse.bridge.debug=true;kspacemouse.bridge.wamp.debug=true"` (set for the
  daemon, for example with `systemctl --user set-environment`) logs timings and the whole conversation with the page.

## How it fits together

```
 SpaceMouse ──(HID)──▶ spacenavd (system service, unchanged)
                          │  spnav socket
          ┌───────────────┴───────────────┐
          ▼                               ▼
 kspacemouse-daemon (user session)   System Settings ▸ "3D Mouse" (Kirigami module)
  · tray icon + notifications         · talks to spacenavd directly for settings
  · profile engine + live applier     · edits profiles.json, picks windows via D-Bus
  · D-Bus: org.kde.kspacemouse        · saves with profiles suspended, so a profile's
          ▲                              values never reach /etc/spnavrc
          │ D-Bus (focused window)
   KWin script (loaded by the daemon)
```

Some choices worth knowing about:

- **spacenavd stays the device layer.** kspacemouse speaks its socket protocol natively in Qt (no libspnav wrapper) and
  never replaces it.
- **No privileged helper.** spacenavd runs as root and writes its own config file when asked.
- **Profiles are live only.** They never write to spacenavd's config; stopping the daemon puts your settings back.
- **Wayland first.** The focused window comes from a small KWin script, not X11.

## Install

You need Qt 6, KDE Frameworks 6 (KCMUtils, Kirigami, StatusNotifierItem, Notifications, I18n, CoreAddons, DBusAddons),
extra-cmake-modules and xkbcommon to build, and spacenavd installed and running. The 3D views use Qt Quick 3D at runtime
(`qt6-quick3d`) and fall back to a flat drawing without it. On openSUSE Tumbleweed see the package list in
[`.github/workflows/ci.yml`](.github/workflows/ci.yml); it is exactly what the automated build installs.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j
ctest --test-dir build            # optional: about 250 tests, none need a SpaceMouse

sudo cmake --install build        # the daemon, the System Settings module, the KWin script, a systemd user unit
systemctl --user enable --now kspacemouse-daemon.service
```

Then open **System Settings** and search for **3D Mouse** (restart System Settings if it was open). The daemon starts
with your session from now on; its tray icon shows the active profile.

The prefix should be `/usr` so Plasma finds the module and the notification definitions without extra environment
settings. To update, rebuild, `sudo cmake --install build` again and `systemctl --user restart kspacemouse-daemon`.
To remove everything:

```sh
systemctl --user disable --now kspacemouse-daemon.service
sudo cmake --build build --target uninstall
```

(`uninstall` removes exactly the files listed in `build/install_manifest.txt`; an automated test checks the install
layout and the uninstall, including that the systemd unit points at the installed binary.)

### Without installing

```sh
build/bin/kspacemouse-daemon &                                  # tray icon and profiles
QT_PLUGIN_PATH=$PWD/build/bin kcmshell6 kcm_kspacemouse         # the module, straight from the build tree
```

`build/bin/spnavprobe` prints what spacenavd reports about your device, which is handy when something looks off.

## Roadmap

- [x] Native spnav protocol client and typed configuration access
- [x] Daemon with tray icon, notifications and D-Bus interface
- [x] System Settings module: Overview, Test, 3D View, Motion, Buttons, Profiles, Device, Bridge, Actions
- [x] Per-application profiles with live motion overrides
- [x] Action engine and macros: key combinations, clicks, scrolling, commands, macros, per-profile button actions
- [x] Profile templates for Blender and the common slicers
- [x] Radial menu driven by the puck (pie overlay, editor in the Actions and Profiles tabs, tuned on a real device)
- [x] Built-in web bridge for Onshape and other browser CAD (replacing the Python bridge and its userscript): works in Onshape and the DRIFT//LOCK game, off by default
- [x] Install target, systemd user service, uninstall, CI
- [x] udev rule for the action engine; packages on the openSUSE Build Service (openSUSE, Fedora, Debian, Ubuntu, Arch)
- [x] Overview tab (status at a glance, shortcuts, version and links)

Details and the reasoning behind each step are in [`PLAN.md`](PLAN.md).

## Hardware and compatibility

Developed and tested against a **SpaceMouse Wireless (Bluetooth)** on KDE Plasma 6 / Wayland with spacenavd 1.4. Other
models should work through spacenavd, but they are untested. Reports are welcome: please include the output of
`build/bin/spnavprobe`.

## Contributing

Issues and pull requests are welcome. Read [`CONTRIBUTING.md`](CONTRIBUTING.md) first; the short version is *tests
first, and every new file carries the licence header*. Developer notes live in [`CLAUDE.md`](CLAUDE.md).

## Licence

Source files are licensed `GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL`, following the
[KDE licensing policy](https://community.kde.org/Policies/Licensing_Policy). Build files are BSD-3-Clause; data files,
notes and pictures are CC0-1.0. The project is [REUSE](https://reuse.software)-compliant and the texts are in
[`LICENSES/`](LICENSES/). In short: GPL version 2 or 3, plus any later version the KDE e.V. accepts. The distribution
packages declare `GPL-2.0-only OR GPL-3.0-only`, because the last clause has no tag in distribution licence lists.

## Acknowledgements

Thanks to the [FreeSpacenav](https://github.com/FreeSpacenav) project for `spacenavd`, `libspnav` and `spnavcfg`, whose
behaviour this project builds on, and to the authors of [spacenav-ws](https://github.com/RmStorm/spacenav-ws) for showing
how a browser CAD bridge can work.

*3Dconnexion and SpaceMouse are trademarks of 3Dconnexion. kspacemouse is an independent open-source project and is not
affiliated with or endorsed by 3Dconnexion.*
