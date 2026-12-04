<!--
SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
SPDX-License-Identifier: CC0-1.0
-->
# Packaging

- `kspacemouse.spec`, `kspacemouse.changes`: openSUSE and Fedora RPMs; `kspacemouse.dsc` and `debian/` (shipped as `debian.tar.xz`): Debian and Ubuntu; `PKGBUILD`: Arch. All are built from one OBS package, `home:emendonca:kspacemouse/kspacemouse`.
- Source for OBS: `git archive --format=tar.gz --prefix=kspacemouse-VERSION/ -o kspacemouse-VERSION.tar.gz vVERSION`, committed next to those files (`osc add`, `osc ci`).
- Local test build: `git ls-files -z | tar --null -T - --transform 's,^,kspacemouse-VERSION/,' -czf SOURCES/kspacemouse-VERSION.tar.gz`, then `rpmbuild -bb --define "_topdir DIR" packaging/kspacemouse.spec`.
- The AppStream metadata is `data/org.kde.kspacemouse.metainfo.xml`; the udev rule is `data/70-kspacemouse-uinput.rules`.
- Release checklist: bump `project(... VERSION)` in `CMakeLists.txt` **and** `"Version"` in `src/kcm/kcm_kspacemouse.json` (CMake refuses to configure when they differ), then the spec, `kspacemouse.dsc`, `debian/changelog`, `PKGBUILD`, the `.changes` file and the metainfo `<releases>`.
