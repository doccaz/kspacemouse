# Contributing to kspacemouse

Thanks for helping! A few ground rules keep the project easy to change.

## Tests first
Write the failing test, then the code. The suites run against a fake spacenavd (`tests/fakespnavserver.*`), so you
do not need a SpaceMouse to contribute.

```sh
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure
```

For anything with logic in it, also try the *mutation check*: break the code on purpose (flip a condition, drop a
line) and confirm a test fails. A change that no test notices is a test you still owe.

Tips that save time: QML is tested offscreen (`tests/tst_kcmqml.cpp`); tests that touch D-Bus run under
`dbus-run-session`; delayed D-Bus replies must be tested from another process because Qt short-cuts in-process calls.

## Licence headers
Every file carries SPDX lines. For source files:

```
// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
```

CMake files use `BSD-3-Clause`; data, documentation and pictures are listed in `REUSE.toml` as `CC0-1.0`.
Check with `reuse lint` (for example `uvx reuse lint`).

## Scope and style
- Qt 6 and KDE Frameworks 6 idioms; KDE's strict compile flags are on, so use `QStringLiteral`.
- Keep the daemon core free of KDE and GUI dependencies; it is what the tests exercise.
- User-visible strings go through `i18n()` in QML and `tr()` in the model layer.
- Small, focused commits with a message that says *why*.

## Reporting problems
Open an issue and include your spacenavd version, the output of `build/bin/spnavprobe`, and what you expected. For
anything security-related, see [`SECURITY.md`](SECURITY.md).
