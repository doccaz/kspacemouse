// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "profile.h"

#include <QAbstractListModel>
#include <QHash>
#include <QVariantList>
#include <QVariantMap>

/// The editable list of per-application profiles behind the KCM's Profiles tab. Holds an edit buffer
/// over profiles.json; the daemon follows the file, so saving is all it takes to put changes live.
/// One profile is "current"; the current* and override properties read and edit that one.
class ProfilesModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool dirty READ isDirty NOTIFY dirtyChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QStringList profileNames READ profileNames NOTIFY profileChanged) // for drop-downs
    Q_PROPERTY(QStringList profileIds READ profileIds NOTIFY profileChanged)
    Q_PROPERTY(QString defaultProfile READ defaultProfile WRITE setDefaultProfile NOTIFY profileChanged)
    Q_PROPERTY(QString currentId READ currentId NOTIFY currentChanged)
    Q_PROPERTY(QString currentName READ currentName WRITE setCurrentName NOTIFY profileChanged)
    Q_PROPERTY(QStringList currentAppIds READ currentAppIds NOTIFY profileChanged)
    Q_PROPERTY(QStringList currentClasses READ currentClasses NOTIFY profileChanged)
    Q_PROPERTY(QString currentTitleRegex READ currentTitleRegex WRITE setCurrentTitleRegex NOTIFY profileChanged)
    Q_PROPERTY(QString titleRegexError READ titleRegexError NOTIFY profileChanged)
    Q_PROPERTY(bool overrideSensitivity READ overrideSensitivity WRITE setOverrideSensitivity NOTIFY profileChanged)
    Q_PROPERTY(double sensitivity READ sensitivity WRITE setSensitivity NOTIFY profileChanged)
    Q_PROPERTY(bool overrideAxisSensitivity READ overrideAxisSensitivity WRITE setOverrideAxisSensitivity NOTIFY profileChanged)
    Q_PROPERTY(QVariantList axisSensitivity READ axisSensitivity NOTIFY profileChanged)
    Q_PROPERTY(bool overrideInvert READ overrideInvert WRITE setOverrideInvert NOTIFY profileChanged)
    Q_PROPERTY(QVariantList inverted READ inverted NOTIFY profileChanged)
    Q_PROPERTY(bool overrideSwapYZ READ overrideSwapYZ WRITE setOverrideSwapYZ NOTIFY profileChanged)
    Q_PROPERTY(bool swapYZ READ swapYZ WRITE setSwapYZ NOTIFY profileChanged)
    Q_PROPERTY(bool joystickEnabled READ joystickEnabled WRITE setJoystickEnabled NOTIFY profileChanged)
    Q_PROPERTY(int joystickProfileCount READ joystickProfileCount NOTIFY profileChanged)
    Q_PROPERTY(bool overrideBridgeDeadZone READ overrideBridgeDeadZone WRITE setOverrideBridgeDeadZone NOTIFY profileChanged)
    Q_PROPERTY(double bridgeDeadZone READ bridgeDeadZone WRITE setBridgeDeadZone NOTIFY profileChanged)
    Q_PROPERTY(bool overrideBridgeCurve READ overrideBridgeCurve WRITE setOverrideBridgeCurve NOTIFY profileChanged)
    Q_PROPERTY(double bridgeCurve READ bridgeCurve WRITE setBridgeCurve NOTIFY profileChanged)
    /// What the current profile says about buttons: {"1": {mode: keys|click|nothing, keys: "ctrl+z", mouse: "left", hold: bool}}.
    /// Buttons it does not mention are not listed (they keep their global action).
    Q_PROPERTY(QVariantMap buttons READ buttons NOTIFY profileChanged)
public:
    enum Roles { IdRole = Qt::UserRole + 1, NameRole, SummaryRole };
    explicit ProfilesModel(QObject *parent = nullptr);

    void setStorePath(const QString &path) { m_path = path; }
    static QString defaultStorePath();

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_cur.profiles.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool isDirty() const { return !(m_cur == m_orig); }
    QString lastError() const { return m_error; }
    int current() const { return m_current; }
    void setCurrent(int row);
    QStringList profileNames() const;
    QStringList profileIds() const;
    QString defaultProfile() const { return m_cur.defaultId; }
    void setDefaultProfile(const QString &id);

    QString currentId() const;
    QString currentName() const;
    void setCurrentName(const QString &n);
    QStringList currentAppIds() const;
    QStringList currentClasses() const;
    QString currentTitleRegex() const;
    void setCurrentTitleRegex(const QString &re);
    QString titleRegexError() const;

    bool overrideSensitivity() const;
    void setOverrideSensitivity(bool on);
    double sensitivity() const;
    void setSensitivity(double v);
    bool overrideAxisSensitivity() const;
    void setOverrideAxisSensitivity(bool on);
    QVariantList axisSensitivity() const;
    bool overrideInvert() const;
    void setOverrideInvert(bool on);
    QVariantList inverted() const;
    bool overrideSwapYZ() const;
    void setOverrideSwapYZ(bool on);
    bool swapYZ() const;
    // The virtual joystick for games: on while this profile is active. Its buttons: by default every device button is a
    // joystick button; one can be taken out so it keeps its action. (Remapping a button to another number, and the axis
    // table, are edited in profiles.json for now.)
    bool joystickEnabled() const;
    void setJoystickEnabled(bool on);
    int joystickProfileCount() const; ///< how many profiles turn it on
    Q_INVOKABLE bool joystickButtonOwned(int button) const;
    Q_INVOKABLE void setJoystickButtonOwned(int button, bool owned);
    // The web bridge's own dead zone and curve (not spacenavd's): raw units 0..100 and 0.5..3
    bool overrideBridgeDeadZone() const;
    void setOverrideBridgeDeadZone(bool on);
    double bridgeDeadZone() const;
    void setBridgeDeadZone(double v);
    bool overrideBridgeCurve() const;
    void setOverrideBridgeCurve(bool on);
    double bridgeCurve() const;
    void setBridgeCurve(double v);
    void setSwapYZ(bool v);

    Q_INVOKABLE bool load();   ///< (re)read the file; a bad file keeps the current list and sets lastError
    Q_INVOKABLE bool save();   ///< validate and write; emits finished()
    Q_INVOKABLE void revert() override; ///< drop edits, keeping the selection
    Q_INVOKABLE int addProfile();
    Q_INVOKABLE QStringList templateNames() const; ///< starting points for known applications
    Q_INVOKABLE int addFromTemplate(int index);    ///< a new, selected profile made from one; -1 if there is no such template
    Q_INVOKABLE void duplicateCurrent();
    Q_INVOKABLE void removeCurrent();
    Q_INVOKABLE void moveCurrent(int delta); ///< profiles are tried in order, first match wins
    Q_INVOKABLE void addAppId(const QString &id);
    Q_INVOKABLE void removeAppIdAt(int i);
    Q_INVOKABLE void addClass(const QString &c);
    Q_INVOKABLE void removeClassAt(int i);
    Q_INVOKABLE void useWindow(const QString &appId, const QString &windowClass); ///< add what the window is known by
    Q_INVOKABLE void setAxisSensitivityAt(int axis, double v);
    QVariantMap buttons() const;
    /// Each returns why the edit was refused (and changes nothing), or an empty string.
    Q_INVOKABLE QString setButtonKeys(int button, const QString &keyText, bool hold);
    Q_INVOKABLE QString setButtonClick(int button, const QString &mouseButton, bool hold);
    Q_INVOKABLE QString setButtonScroll(int button, const QString &direction, int notches, bool hold);
    Q_INVOKABLE QString setButtonRun(int button, const QString &commandText);
    Q_INVOKABLE QString setButtonMacro(int button, const QString &macroText);
    Q_INVOKABLE QString setButtonRadial(int button, const QVariantList &slots, int slotCount, bool flick);
    Q_INVOKABLE void setButtonNothing(int button);
    Q_INVOKABLE void clearButton(int button); ///< the button keeps its global action again
    Q_INVOKABLE void setInvertedAt(int axis, bool v);

Q_SIGNALS:
    void dirtyChanged();
    void countChanged();
    void currentChanged();
    void profileChanged(); ///< something about the current profile (or the default) changed
    void errorChanged();
    void finished(bool ok, const QString &message);

private:
    Profile *cur();
    const Profile *cur() const;
    void touch(); ///< the current profile was edited
    void updateDirty();
    QString newId() const;
    static bool addUnique(QStringList &list, const QString &value);

    QString m_path;
    QString m_error;
    ProfileSet m_orig, m_cur;
    int m_current = -1;
    bool m_lastDirty = false;
    QHash<QString, BridgeOverrides> m_rememberedBridge;
    QHash<QString, QHash<int, int>> m_rememberedJoystickButtons; ///< per profile: where a button that was taken out pointed
    QHash<QString, MotionOverrides> m_remembered; // last values of switched-off overrides, per profile id
};
