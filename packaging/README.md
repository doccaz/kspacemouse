<!--
SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
SPDX-License-Identifier: CC0-1.0
-->
# Packaging

- `kspacemouse.spec`, `kspacemouse.changes`, `_service`: openSUSE and Fedora RPMs (built on OBS).
- Local test build: `git ls-files -z | tar --null -T - --transform 's,^,kspacemouse-VERSION/,' -czf SOURCES/kspacemouse-VERSION.tar.gz`, then `rpmbuild -bb --define "_topdir DIR" packaging/kspacemouse.spec`.
- The AppStream metadata is `data/org.kde.kspacemouse.metainfo.xml`; the udev rule is `data/70-kspacemouse-uinput.rules`.
