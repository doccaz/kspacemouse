#
# spec file for package kspacemouse
#
# Copyright (c) 2026 Erico Mendonca
#
# All modifications and additions to the file contributed by third parties
# remain the property of their copyright owners, unless otherwise agreed
# upon. The license for this file, and modifications and additions to the
# file, is the same license as for the pristine package itself (unless the
# license for the pristine package is not an Open Source License, in which
# case the license is the MIT License). An "Open Source License" is a
# license that conforms to the Open Source Definition (Version 1.9)
# published by the Open Source Initiative.

# Please submit bugfixes or comments via https://bugs.opensuse.org/
#

# SPDX-FileCopyrightText: 2026 Erico Mendonca
# SPDX-License-Identifier: CC0-1.0
# One spec for openSUSE (Tumbleweed, Leap, Slowroll) and Fedora; OBS picks the distribution.

Name:           kspacemouse
Version:        0.6.0
Release:        0
Summary:        Plasma settings, tray and button actions for 3Dconnexion SpaceMouse
License:        GPL-2.0-only OR GPL-3.0-only
URL:            https://github.com/doccaz/kspacemouse
Source0:        %{name}-%{version}.tar.gz
BuildRequires:  cmake >= 3.20
BuildRequires:  gcc-c++
BuildRequires:  pkgconfig
%if 0%{?suse_version}
BuildRequires:  extra-cmake-modules
BuildRequires:  pkgconfig(xkbcommon)
BuildRequires:  cmake(Qt6Core) >= 6.6
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6QuickControls2)
BuildRequires:  cmake(Qt6WebSockets)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(Qt6Test)
BuildRequires:  systemd-rpm-macros
BuildRequires:  udev
BuildRequires:  appstream-glib
Requires:       qt6-declarative-imports
Requires:       kf6-kirigami-imports
Requires:       kf6-kcmutils-imports
%else
BuildRequires:  extra-cmake-modules
BuildRequires:  libxkbcommon-devel
BuildRequires:  cmake(Qt6Core) >= 6.6
BuildRequires:  cmake(Qt6DBus)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6QuickControls2)
BuildRequires:  cmake(Qt6WebSockets)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(Qt6Test)
BuildRequires:  systemd-rpm-macros
BuildRequires:  systemd-udev
Requires:       qt6-qtdeclarative
Requires:       kf6-kirigami
%endif
BuildRequires:  cmake(KF6CoreAddons)
BuildRequires:  cmake(KF6DBusAddons)
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6Notifications)
BuildRequires:  cmake(KF6StatusNotifierItem)
BuildRequires:  cmake(LayerShellQt)
BuildRequires:  cmake(KF6KCMUtils)
BuildRequires:  cmake(KF6Kirigami)
# The device is driven by spacenavd; kspacemouse talks to its socket.
Requires:       spacenavd
Recommends:     kwin6

%description
KSpaceMouse adds a "3D Mouse" page to System Settings and a tray daemon on top of
the spacenavd driver: a live test view, motion, button and device settings,
per-application profiles that follow the focused window, button actions (key
combinations, clicks, scrolling, commands and macros) and a bridge that lets
browser CAD such as Onshape use the device.

%prep
%autosetup

%build
%cmake -DBUILD_TESTING=OFF
%cmake_build

%install
%cmake_install

%check
appstreamcli validate --no-net %{buildroot}%{_datadir}/metainfo/org.kde.kspacemouse.metainfo.xml || :

%post
%udev_rules_update
%systemd_user_post kspacemouse-daemon.service

%postun
%udev_rules_update
%systemd_user_postun_with_restart kspacemouse-daemon.service

%files
%license LICENSES/*
%doc README.md CHANGELOG.md
%{_bindir}/kspacemouse-daemon
%{_userunitdir}/kspacemouse-daemon.service
%{_prefix}/lib/udev/rules.d/70-kspacemouse-uinput.rules
%{_datadir}/applications/org.kde.kspacemouse.desktop
%{_datadir}/applications/kcm_kspacemouse.desktop
%{_datadir}/icons/hicolor/scalable/apps/kspacemouse.svg
%{_datadir}/knotifications6/kspacemouse.notifyrc
%{_datadir}/kspacemouse/
%{_datadir}/metainfo/org.kde.kspacemouse.metainfo.xml
%{_libdir}/qt6/plugins/plasma/kcms/systemsettings/kcm_kspacemouse.so


