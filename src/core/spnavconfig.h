// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "spnavclient.h"

#include <QList>
#include <array>
#include <functional>
#include <optional>

/// Typed, asynchronous access to spacenavd's runtime configuration (the REQ_[GS]CFG_* requests).
/// Changes are live in the daemon but only persist across restarts after save().
class SpnavConfig : public QObject
{
    Q_OBJECT
public:
    enum Led { LedOff = 0, LedOn = 1, LedAuto = 2 };
    enum ButtonAction { ActionNone, ActionSensReset, ActionSensInc, ActionSensDec, ActionDisableRot, ActionDisableTrans };
    static constexpr int MaxAxes = 6;      // device axes addressable through the protocol
    static constexpr int MaxButtons = 64;  // spacenavd MAX_BUTTONS

    struct Snapshot {
        float sensitivity = 1.0f;
        std::array<float, 6> axisSensitivity{1, 1, 1, 1, 1, 1};
        std::array<int, 6> deadzone{};
        int invert = 0;                       // bit i set => axis i inverted
        std::array<int, 6> axisMap{};
        QList<int> buttonMap, buttonAction, keyMap; // one entry per device button
        bool swapYZ = false;
        Led led = LedOn;
        bool grab = true;
        int repeatMs = -1;                    // -1: daemon default (key repeat disabled)
        int numAxes = 0, numButtons = 0;
    };

    using Done = std::function<void(bool ok)>;
    using Loaded = std::function<void(std::optional<Snapshot>)>;

    explicit SpnavConfig(SpnavClient *client, QObject *parent = nullptr);

    /// Reads the whole configuration; the callback gets nullopt if any single read fails.
    void load(QObject *context, Loaded cb);

    void setSensitivity(float s, QObject *ctx, Done cb = {});
    void setAxisSensitivity(const std::array<float, 6> &s, QObject *ctx, Done cb = {});
    void setDeadzone(int axis, int value, QObject *ctx, Done cb = {});
    void setInvert(int bits, QObject *ctx, Done cb = {});
    void setAxisMap(int devAxis, int mapTo, QObject *ctx, Done cb = {});
    void setButtonMap(int devButton, int mapTo, QObject *ctx, Done cb = {});
    void setButtonAction(int devButton, ButtonAction a, QObject *ctx, Done cb = {});
    void setKeyMap(int devButton, int keysym, QObject *ctx, Done cb = {});
    void setSwapYZ(bool swap, QObject *ctx, Done cb = {});
    void setLed(Led led, QObject *ctx, Done cb = {});
    void setGrab(bool grab, QObject *ctx, Done cb = {});
    void setRepeat(int ms, QObject *ctx, Done cb = {});

    void save(QObject *ctx, Done cb = {});    // persist to the daemon's config file
    void restore(QObject *ctx, Done cb = {}); // reload from the file
    void reset(QObject *ctx, Done cb = {});   // factory defaults (not persisted until save())

Q_SIGNALS:
    /// Another client (or the daemon) changed the configuration; callers should reload.
    void externallyChanged();

private:
    void send(quint32 req, const std::array<qint32, 7> &data, QObject *ctx, Done cb);
    void failLater(QObject *ctx, Done cb);
    SpnavClient *m_client;
};
