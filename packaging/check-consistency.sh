#!/bin/sh
# SPDX-FileCopyrightText: 2026 Erico Mendonca
# SPDX-License-Identifier: CC0-1.0
# Checks that every packaging file agrees with the project version and that debian.tar.xz matches packaging/debian/.
# Usage: check-consistency.sh SOURCE_DIR
set -u
src=${1:?usage: check-consistency.sh SOURCE_DIR}
cd "$src" || exit 2
fail=0
bad() { echo "MISMATCH: $*" >&2; fail=1; }

want=$(sed -n 's/^project(kspacemouse VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$want" ] || { echo "cannot read the project version" >&2; exit 2; }

check() { # description, value found
    [ "$2" = "$want" ] || bad "$1 says '$2', the project version is $want"
}
check "src/kcm/kcm_kspacemouse.json" "$(sed -n 's/.*"Version": "\([0-9.]*\)".*/\1/p' src/kcm/kcm_kspacemouse.json)"
check "packaging/kspacemouse.spec"   "$(sed -n 's/^Version: *\([0-9.]*\)$/\1/p' packaging/kspacemouse.spec)"
check "packaging/kspacemouse.dsc"    "$(sed -n 's/^Version: \([0-9.]*\)-1$/\1/p' packaging/kspacemouse.dsc)"
check "packaging/PKGBUILD"           "$(sed -n 's/^pkgver=\([0-9.]*\)$/\1/p' packaging/PKGBUILD)"
check "packaging/debian/changelog"   "$(sed -n '1s/^kspacemouse (\([0-9.]*\)-1).*/\1/p' packaging/debian/changelog)"
check "the first <release> in the AppStream metadata" "$(sed -n 's/.*<release version="\([0-9.]*\)".*/\1/p' data/org.kde.kspacemouse.metainfo.xml | head -1)"
check "the first release in CHANGELOG.md" "$(sed -n 's/^## \[\([0-9][0-9.]*\)\].*/\1/p' CHANGELOG.md | head -1)"
check "the first entry in packaging/kspacemouse.changes" "$(sed -n 's/^- Update to \([0-9.]*\):.*/\1/p' packaging/kspacemouse.changes | head -1)"

# debian.tar.xz must hold exactly what packaging/debian/ holds
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if tar -C "$tmp" -xJf packaging/debian.tar.xz 2>/dev/null; then
    diff -r "$tmp/debian" packaging/debian >/dev/null 2>&1 || bad "packaging/debian.tar.xz differs from packaging/debian/ (run packaging/make-debian-tarball.sh)"
else
    bad "packaging/debian.tar.xz is missing or unreadable (run packaging/make-debian-tarball.sh)"
fi
[ $fail -eq 0 ] && echo "packaging is consistent at version $want"
exit $fail
