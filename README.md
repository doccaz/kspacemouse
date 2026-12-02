# kspacemouse

A KDE Plasma 6 native stack for 3Dconnexion SpaceMouse devices on Linux, built on top of
[spacenavd](https://github.com/FreeSpacenav/spacenavd). The goal is the experience of the Windows
3Dconnexion driver: a System Settings page, a tray icon, per-application profiles, and later radial
menus, macros and a built-in Onshape bridge.

**Status: work in progress.** Developed and tested against a SpaceMouse Wireless (Bluetooth).

## What works today

- **System Settings module "3D Mouse"** (Kirigami): live test of the six axes and the buttons, a 3D view
  you fly with the puck, motion settings (sensitivity, dead zones, inversion, axis remapping, swap Y/Z),
  button mapping, device options (LED, grab, key repeat) and saving to spacenavd's own config file.
- **Per-application profiles:** a KWin script reports the focused window; a matching profile changes
  motion settings live and puts them back afterwards. Edited in the module's Profiles tab.
- **Daemon with tray icon** (`kspacemouse-daemon`): follows spacenavd across restarts and hot-plugging,
  notifies when the device connects or goes away, exposes its state on D-Bus (`org.kde.kspacemouse`).
- `spnavprobe`, a small read-only diagnostic tool.

Not done yet: button actions and macros, radial menu, Onshape bridge, packaging. See `PLAN.md`.

## Design notes

- spacenavd stays the device layer, so Blender, FreeCAD and other spnav clients keep working.
- The spnav protocol is implemented natively in Qt (no libspnav wrapper).
- Settings are written by spacenavd itself (it is root), so no privileged helper is needed.
- Profiles are live only: they never write to spacenavd's config file.

## Building

Needs Qt 6, KDE Frameworks 6 (KCMUtils, Kirigami, StatusNotifierItem, Notifications, I18n, CoreAddons,
DBusAddons), extra-cmake-modules, xkbcommon, and at runtime Qt Quick 3D for the 3D views.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build
```

Run the module without installing: `QT_PLUGIN_PATH=$PWD/build/bin kcmshell6 kcm_kspacemouse`.
See `CLAUDE.md` for developer notes.

## Licence

Source files: `GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL`, following the
[KDE licensing policy](https://community.kde.org/Policies/Licensing_Policy). Build files: BSD-3-Clause.
Data files and notes: CC0-1.0. The project is REUSE-compliant; the texts are in `LICENSES/`.
