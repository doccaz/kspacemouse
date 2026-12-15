// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "joysticksender.h"

#include <QList>
#include <QString>
#include <QStringList>

/// A JoystickSender that records what it was asked, for tests of the code that feeds a joystick.
class FakeJoystick : public JoystickSender
{
public:
    struct Call {
        enum Kind { Axes, Button, Reset } kind;
        Joystick::Axes axes{};
        int button = -1;
        bool pressed = false;
        bool operator==(const Call &o) const { return kind == o.kind && axes == o.axes && button == o.button && pressed == o.pressed; }
    };

    bool ok = true;
    QString why = QStringLiteral("no joystick here");
    QList<Call> calls;
    Joystick::Axes axes{};            ///< the state after the calls so far
    QList<int> held;                  ///< buttons currently pressed

    int availableCalls = 0;
    int destroyCalls = 0;
    JoystickIdentity identity;
    QList<JoystickIdentity> identities; ///< every identity it was given, in order
    QStringList log;                    ///< "identity <name>", "available", "destroy" in the order they happened

    bool available() override { ++availableCalls; log << QStringLiteral("available"); return ok; }
    QString error() const override { return ok ? QString() : why; }
    void setAxes(const Joystick::Axes &a) override
    {
        if (!ok) return;
        calls.append({Call::Axes, a, -1, false});
        axes = a;
    }
    void setButton(int index, bool pressed) override
    {
        if (!ok) return;
        calls.append({Call::Button, {}, index, pressed});
        if (pressed && !held.contains(index)) held.append(index);
        if (!pressed) held.removeAll(index);
    }
    void setIdentity(const JoystickIdentity &id) override
    {
        identity = id.sanitized();
        identities.append(identity);
        log << QStringLiteral("identity ") + identity.name;
    }
    void destroy() override { ++destroyCalls; log << QStringLiteral("destroy"); }
    void reset() override
    {
        calls.append({Call::Reset, {}, -1, false});
        axes = {};
        held.clear();
    }
};
