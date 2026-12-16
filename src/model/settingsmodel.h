// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "daemoncore.h"

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <functional>

/// QML-facing model of the spacenavd device settings. Holds a local copy that the user edits
/// freely; apply() pushes the differences live, save() additionally persists them in spacenavd's
/// config file (the root daemon writes it, so no privileged helper is needed).
class SettingsModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)
    Q_PROPERTY(bool loaded READ isLoaded NOTIFY loadedChanged)
    Q_PROPERTY(bool dirty READ isDirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool needsSave READ needsSave NOTIFY needsSaveChanged)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY deviceChanged)
    Q_PROPERTY(bool hasDevice READ hasDevice NOTIFY deviceChanged)
    Q_PROPERTY(int numButtons READ numButtons NOTIFY deviceChanged)
    Q_PROPERTY(int numAxes READ numAxes NOTIFY deviceChanged)
    Q_PROPERTY(QString devicePath READ devicePath NOTIFY deviceChanged)
    Q_PROPERTY(QString usbId READ usbId NOTIFY deviceChanged)         ///< "256f:c63a"; empty when unknown
    Q_PROPERTY(QString modelName READ modelName NOTIFY deviceChanged) ///< from the USB id; empty for an unlisted device
    Q_PROPERTY(QString hidVersion READ hidVersion NOTIFY deviceChanged) ///< the kernel's HID version, e.g. "0111"
    Q_PROPERTY(double sensitivity READ sensitivity WRITE setSensitivity NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList axisSensitivity READ axisSensitivity NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList deadzone READ deadzone NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList inverted READ inverted NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList axisMap READ axisMap NOTIFY settingsChanged) // output axis driven by each device axis
    Q_PROPERTY(bool swapYZ READ swapYZ WRITE setSwapYZ NOTIFY settingsChanged)
    Q_PROPERTY(int led READ led WRITE setLed NOTIFY settingsChanged) // 0 off, 1 on, 2 auto
    Q_PROPERTY(bool grab READ grab WRITE setGrab NOTIFY settingsChanged)
    Q_PROPERTY(int repeatMs READ repeatMs WRITE setRepeatMs NOTIFY settingsChanged) // -1: key repeat off
    Q_PROPERTY(int buttonCount READ buttonCount NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList buttonMap READ buttonMap NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList buttonAction READ buttonAction NOTIFY settingsChanged) // see SpnavConfig::ButtonAction
    Q_PROPERTY(QVariantList keyMap READ keyMap NOTIFY settingsChanged)             // X11 keysym per button, 0 = none
    Q_PROPERTY(QVariantList motion READ motion NOTIFY motionChanged)               // 6 values in [-1, 1]
    Q_PROPERTY(QVariantList pressedButtons READ pressedButtons NOTIFY buttonsChanged)
public:
    explicit SettingsModel(DaemonCore *core, QObject *parent = nullptr);

    bool isAvailable() const { return m_core->isConnected(); }
    bool isLoaded() const { return m_loaded; }
    bool isDirty() const;
    bool needsSave() const { return isDirty() || m_unsaved; }
    QString deviceName() const { return m_core->deviceName(); }
    bool hasDevice() const { return m_core->hasDevice(); }
    int numButtons() const { return m_core->numButtons(); }
    int numAxes() const { return m_core->numAxes(); }
    QString devicePath() const { return m_core->devicePath(); }
    QString usbId() const;
    QString modelName() const;
    QString hidVersion() const { return m_core->hidVersion(); }
    int repeatMs() const { return m_cur.repeatMs; }

    double sensitivity() const { return m_cur.sensitivity; }
    QVariantList axisSensitivity() const;
    QVariantList deadzone() const;
    QVariantList inverted() const;
    QVariantList axisMap() const;
    bool swapYZ() const { return m_cur.swapYZ; }
    int led() const { return m_cur.led; }
    bool grab() const { return m_cur.grab; }
    int buttonCount() const { return m_cur.buttonMap.size(); }
    QVariantList buttonMap() const;
    QVariantList buttonAction() const;
    QVariantList keyMap() const;
    QVariantList motion() const;
    QVariantList pressedButtons() const;

    void setSensitivity(double v);
    void setSwapYZ(bool v);
    void setLed(int v);
    void setGrab(bool v);
    void setRepeatMs(int ms);
    Q_INVOKABLE void setAxisSensitivityAt(int axis, double v);
    Q_INVOKABLE void setDeadzoneAt(int axis, int v);
    Q_INVOKABLE void setInvertedAt(int axis, bool v);
    Q_INVOKABLE void setAllDeadzones(int v);
    /// Keeps the mapping a permutation: whichever device axis drove \a mapTo takes over the old target.
    Q_INVOKABLE void setAxisMapAt(int devAxis, int mapTo);
    Q_INVOKABLE void setButtonMapAt(int button, int mapTo);
    Q_INVOKABLE void setButtonActionAt(int button, int action);
    Q_INVOKABLE void setKeyMapAt(int button, int keysym);
    Q_INVOKABLE QString keysymName(int keysym) const;     ///< "" for 0 / unknown
    Q_INVOKABLE int keysymFromName(const QString &name) const; ///< 0 if not a valid key name

    Q_INVOKABLE void apply();           ///< push edits live; emits finished()
    Q_INVOKABLE void save();            ///< apply, then persist in spacenavd's config file; emits finished()
    Q_INVOKABLE void revert();          ///< drop local edits, re-read the daemon; emits finished()
    Q_INVOKABLE void restoreSaved();    ///< make spacenavd re-read its config file (drops live changes); emits finished()
    Q_INVOKABLE void resetToDefaults(); ///< reset the daemon to defaults (live); emits finished()

Q_SIGNALS:
    void availableChanged();
    void loadedChanged();
    void dirtyChanged();
    void needsSaveChanged();
    void deviceChanged();
    void settingsChanged();
    void motionChanged();
    void buttonsChanged();
    void finished(bool ok, const QString &message);

private:
    using Snapshot = SpnavConfig::Snapshot;
    void reload(bool overwriteEdits, std::function<void(bool)> done = {});
    void runApply(std::function<void(bool ok, const QString &msg)> done);
    void failLater(const QString &msg);
    void touch(); ///< emit settingsChanged and refresh dirty/needsSave
    void updateFlags();

    DaemonCore *m_core;
    Snapshot m_orig, m_cur;
    bool m_loaded = false;
    bool m_unsaved = false;
    bool m_lastDirty = false, m_lastNeedsSave = false;
    bool m_busy = false;
    std::array<double, 6> m_motion{};
    QTimer m_motionTimer;
    bool m_motionPending = false;
    QList<int> m_pressed;
};
