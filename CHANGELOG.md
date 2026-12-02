# Changelog

All notable changes are listed here, newest first. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); there are no tagged releases yet.

## [Unreleased]

### Added
- Native Qt client for the spacenavd socket protocol, and typed configuration access.
- `kspacemouse-daemon`: reconnecting core, tray icon, notifications, D-Bus interface, KWin focus tracker.
- System Settings module "3D Mouse" with Test, 3D View, Motion, Buttons, Profiles and Device tabs.
- Per-application profiles with live motion overrides, a window picker, and a Save that never leaks a profile's
  values into `/etc/spnavrc`.
- 3D device model and 3D test view (Qt Quick 3D, with a flat fallback).
- KDE-style licensing (REUSE-compliant) and documentation.
