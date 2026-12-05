<!--
SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
SPDX-License-Identifier: CC0-1.0
-->
# Packaging

- `kspacemouse.spec`, `kspacemouse.changes`: openSUSE and Fedora RPMs; `kspacemouse.dsc` and `debian/` (shipped as `debian.tar.xz`): Debian and Ubuntu; `PKGBUILD`: Arch. All are built from one OBS package, `home:emendonca:kspacemouse/kspacemouse`.
- **Automatic builds.** The OBS package has a source service (`_service`, copied here) that runs on OBS when a tag is pushed: it clones this repository, builds `kspacemouse-VERSION.tar.gz` (the version is the newest tag) and takes `kspacemouse.spec`, `.changes`, `.dsc`, `debian.tar.xz` and `PKGBUILD` from `packaging/` in the same commit. The GitHub Actions workflow `.github/workflows/obs.yml` calls the OBS `runservice` token endpoint (secret `OBS_TOKEN`) on every `v*` tag push. To rebuild without a new tag: `osc service remoterun home:emendonca:kspacemouse kspacemouse`.
- `check-consistency.sh` (the `packaging_consistency` test) fails when a packaging file does not carry the project version or `debian.tar.xz` differs from `debian/`; `make-debian-tarball.sh` regenerates the tarball.
- Release checklist: bump `project(... VERSION)` in `CMakeLists.txt` **and** `"Version"` in `src/kcm/kcm_kspacemouse.json` (CMake refuses to configure when they differ), then the spec, `kspacemouse.dsc`, `debian/changelog`, `PKGBUILD`, the `.changes` file, the metainfo `<releases>` and `CHANGELOG.md`; run `packaging/make-debian-tarball.sh`; run the tests (`packaging_consistency` tells you what you missed); commit; tag `vX.Y.Z`; push the tag. OBS does the rest.
