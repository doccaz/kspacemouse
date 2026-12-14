// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "profilesmodel.h"
#include "profiletemplates.h"
#include "profileengine.h"
#include "profilestore.h"
#include "radialspec.h"

#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

ProfilesModel::ProfilesModel(QObject *parent) : QAbstractListModel(parent), m_path(defaultStorePath()) {}

QString ProfilesModel::defaultStorePath() { return ProfileEngine::defaultStorePath(); }

QHash<int, QByteArray> ProfilesModel::roleNames() const
{
    return {{IdRole, "id"}, {NameRole, "name"}, {SummaryRole, "summary"}};
}

static int overrideCount(const Profile &p)
{
    const MotionOverrides &m = p.motion;
    return int(m.sensitivity.has_value()) + int(m.axisSensitivity.has_value()) + int(m.invert.has_value()) + int(m.swapYZ.has_value()) + int(p.bridge.deadZone.has_value()) + int(p.bridge.curve.has_value()) + p.buttons.size() + int(p.joystick.enabled);
}

QVariant ProfilesModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const Profile &p = m_cur.profiles[index.row()];
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return p.name;
    case IdRole: return p.id;
    case SummaryRole: {
        QStringList match = p.appIds + p.classes;
        if (!p.titleRegex.isEmpty()) match << tr("title /%1/").arg(p.titleRegex);
        const QString what = match.isEmpty() ? tr("Matches nothing yet") : match.join(QStringLiteral(", "));
        const int n = overrideCount(p);
        if (n == 0) return what;
        return n == 1 ? tr("%1 — 1 setting changed").arg(what) : tr("%1 — %2 settings changed").arg(what).arg(n);
    }
    }
    return {};
}

Profile *ProfilesModel::cur() { return (m_current >= 0 && m_current < rowCount()) ? &m_cur.profiles[m_current] : nullptr; }
const Profile *ProfilesModel::cur() const { return (m_current >= 0 && m_current < rowCount()) ? &m_cur.profiles[m_current] : nullptr; }

void ProfilesModel::updateDirty()
{
    const bool d = isDirty();
    if (d != m_lastDirty) { m_lastDirty = d; Q_EMIT dirtyChanged(); }
}

void ProfilesModel::touch()
{
    if (m_current >= 0) Q_EMIT dataChanged(index(m_current), index(m_current), {NameRole, SummaryRole});
    Q_EMIT profileChanged();
    updateDirty();
}

void ProfilesModel::setCurrent(int row)
{
    if (row < -1 || row >= rowCount()) row = -1;
    if (row == m_current) return;
    m_current = row;
    Q_EMIT currentChanged();
    Q_EMIT profileChanged();
}

bool ProfilesModel::load()
{
    ProfileSet s;
    QString err;
    if (!ProfileStore::load(m_path, &s, &err)) {
        m_error = err;
        Q_EMIT errorChanged();
        return false;
    }
    if (!m_error.isEmpty()) { m_error.clear(); Q_EMIT errorChanged(); }
    const int old = rowCount();
    const QString keep = currentId();
    const int keepRow = m_current;
    beginResetModel();
    m_orig = s;
    m_cur = s;
    endResetModel();
    // Keep the same profile selected; if it is gone, stay near where the selection was.
    int row = m_cur.profiles.isEmpty() ? -1 : std::clamp(keepRow, 0, rowCount() - 1);
    for (int i = 0; i < rowCount(); ++i)
        if (!keep.isEmpty() && m_cur.profiles[i].id == keep) row = i;
    m_current = row;
    if (old != rowCount()) Q_EMIT countChanged();
    Q_EMIT currentChanged();
    Q_EMIT profileChanged();
    updateDirty();
    return true;
}

void ProfilesModel::revert() { load(); }

bool ProfilesModel::save()
{
    for (const Profile &p : m_cur.profiles) {
        if (p.titleRegex.isEmpty()) continue;
        const QRegularExpression re(p.titleRegex);
        if (!re.isValid()) {
            const QString msg = tr("The title pattern of “%1” is not valid: %2").arg(p.name, re.errorString());
            m_error = msg;
            Q_EMIT errorChanged();
            Q_EMIT finished(false, msg);
            return false;
        }
    }
    QString err;
    if (!ProfileStore::save(m_path, m_cur, &err)) {
        m_error = err;
        Q_EMIT errorChanged();
        Q_EMIT finished(false, err);
        return false;
    }
    if (!m_error.isEmpty()) { m_error.clear(); Q_EMIT errorChanged(); }
    m_orig = m_cur;
    updateDirty();
    Q_EMIT finished(true, QString());
    return true;
}

QString ProfilesModel::newId() const
{
    for (int n = 1;; ++n) {
        const QString id = QStringLiteral("profile-%1").arg(n);
        const bool taken = std::any_of(m_cur.profiles.cbegin(), m_cur.profiles.cend(), [&](const Profile &p) { return p.id == id; });
        if (!taken) return id;
    }
}

int ProfilesModel::addProfile()
{
    Profile p;
    p.id = newId();
    p.name = tr("New profile");
    const int row = rowCount();
    beginInsertRows({}, row, row);
    m_cur.profiles.append(p);
    endInsertRows();
    Q_EMIT countChanged();
    m_current = row;
    Q_EMIT currentChanged();
    Q_EMIT profileChanged();
    updateDirty();
    return row;
}

QStringList ProfilesModel::templateNames() const
{
    QStringList names;
    for (const ProfileTemplate &t : profileTemplates()) names << t.name;
    return names;
}

int ProfilesModel::addFromTemplate(int index)
{
    if (index < 0 || index >= profileTemplates().size()) return -1;
    const ProfileTemplate &t = profileTemplates().at(index);
    const int row = addProfile();
    Profile &p = m_cur.profiles[row];
    p.name = t.name;
    p.appIds = t.appIds;
    p.classes = t.classes;
    p.motion.axisSensitivity = t.axisSensitivity;
    Q_EMIT dataChanged(this->index(row), this->index(row));
    Q_EMIT profileChanged();
    updateDirty();
    return row;
}

void ProfilesModel::duplicateCurrent()
{
    const Profile *src = cur();
    if (!src) return;
    Profile p = *src;
    p.id = newId();
    p.name = tr("%1 (copy)").arg(src->name);
    const int row = m_current + 1;
    beginInsertRows({}, row, row);
    m_cur.profiles.insert(row, p);
    endInsertRows();
    Q_EMIT countChanged();
    m_current = row;
    Q_EMIT currentChanged();
    Q_EMIT profileChanged();
    updateDirty();
}

void ProfilesModel::removeCurrent()
{
    const Profile *p = cur();
    if (!p) return;
    const QString id = p->id;
    beginRemoveRows({}, m_current, m_current);
    m_cur.profiles.removeAt(m_current);
    endRemoveRows();
    if (m_cur.defaultId == id) m_cur.defaultId.clear();
    m_remembered.remove(id);
    m_rememberedBridge.remove(id);
    m_rememberedJoystickButtons.remove(id);
    Q_EMIT countChanged();
    if (m_current >= rowCount()) m_current = rowCount() - 1;
    Q_EMIT currentChanged();
    Q_EMIT profileChanged();
    updateDirty();
}

void ProfilesModel::moveCurrent(int delta)
{
    if (m_current < 0) return;
    const int target = std::clamp(m_current + delta, 0, rowCount() - 1);
    if (target == m_current) return;
    const int dest = target > m_current ? target + 1 : target; // Qt's destination index counts the gap
    beginMoveRows({}, m_current, m_current, {}, dest);
    m_cur.profiles.move(m_current, target);
    endMoveRows();
    m_current = target;
    Q_EMIT currentChanged();
    Q_EMIT profileChanged(); // the order of names and ids changed
    updateDirty();
}

QStringList ProfilesModel::profileNames() const
{
    QStringList l;
    for (const Profile &p : m_cur.profiles) l << p.name;
    return l;
}
QStringList ProfilesModel::profileIds() const
{
    QStringList l;
    for (const Profile &p : m_cur.profiles) l << p.id;
    return l;
}

void ProfilesModel::setDefaultProfile(const QString &id)
{
    const bool exists = id.isEmpty() || std::any_of(m_cur.profiles.cbegin(), m_cur.profiles.cend(), [&](const Profile &p) { return p.id == id; });
    if (!exists || m_cur.defaultId == id) return;
    m_cur.defaultId = id;
    Q_EMIT profileChanged();
    updateDirty();
}

QString ProfilesModel::currentId() const { return cur() ? cur()->id : QString(); }
QString ProfilesModel::currentName() const { return cur() ? cur()->name : QString(); }
void ProfilesModel::setCurrentName(const QString &n)
{
    Profile *p = cur();
    if (!p || p->name == n) return;
    p->name = n;
    touch();
}

QStringList ProfilesModel::currentAppIds() const { return cur() ? cur()->appIds : QStringList(); }
QStringList ProfilesModel::currentClasses() const { return cur() ? cur()->classes : QStringList(); }

bool ProfilesModel::addUnique(QStringList &list, const QString &value)
{
    const QString v = value.trimmed();
    if (v.isEmpty()) return false;
    for (const QString &x : list)
        if (x.compare(v, Qt::CaseInsensitive) == 0) return false;
    list << v;
    return true;
}

void ProfilesModel::addAppId(const QString &id)
{
    if (Profile *p = cur(); p && addUnique(p->appIds, id)) touch();
}
void ProfilesModel::addClass(const QString &c)
{
    if (Profile *p = cur(); p && addUnique(p->classes, c)) touch();
}
void ProfilesModel::removeAppIdAt(int i)
{
    if (Profile *p = cur(); p && i >= 0 && i < p->appIds.size()) { p->appIds.removeAt(i); touch(); }
}
void ProfilesModel::removeClassAt(int i)
{
    if (Profile *p = cur(); p && i >= 0 && i < p->classes.size()) { p->classes.removeAt(i); touch(); }
}
void ProfilesModel::useWindow(const QString &appId, const QString &windowClass)
{
    Profile *p = cur();
    if (!p) return;
    const bool a = addUnique(p->appIds, appId), c = addUnique(p->classes, windowClass);
    if (a || c) touch();
}

QString ProfilesModel::currentTitleRegex() const { return cur() ? cur()->titleRegex : QString(); }
void ProfilesModel::setCurrentTitleRegex(const QString &re)
{
    Profile *p = cur();
    if (!p || p->titleRegex == re) return;
    p->titleRegex = re;
    touch();
}
QString ProfilesModel::titleRegexError() const
{
    if (!cur() || cur()->titleRegex.isEmpty()) return {};
    const QRegularExpression re(cur()->titleRegex);
    return re.isValid() ? QString() : re.errorString();
}

// ---- overrides ------------------------------------------------------------------------------

bool ProfilesModel::overrideSensitivity() const { return cur() && cur()->motion.sensitivity.has_value(); }
void ProfilesModel::setOverrideSensitivity(bool on)
{
    Profile *p = cur();
    if (!p || p->motion.sensitivity.has_value() == on) return;
    MotionOverrides &mem = m_remembered[p->id];
    if (on) p->motion.sensitivity = mem.sensitivity.value_or(1.0);
    else { mem.sensitivity = p->motion.sensitivity; p->motion.sensitivity.reset(); }
    touch();
}
double ProfilesModel::sensitivity() const { return cur() ? cur()->motion.sensitivity.value_or(1.0) : 1.0; }
static double tidy(double v) { return std::round(v * 100.0) / 100.0; } // two decimals, no floating-point noise

void ProfilesModel::setSensitivity(double v)
{
    v = tidy(v);
    Profile *p = cur();
    if (!p || !p->motion.sensitivity || *p->motion.sensitivity == v) return;
    p->motion.sensitivity = v;
    touch();
}

bool ProfilesModel::overrideAxisSensitivity() const { return cur() && cur()->motion.axisSensitivity.has_value(); }
void ProfilesModel::setOverrideAxisSensitivity(bool on)
{
    Profile *p = cur();
    if (!p || p->motion.axisSensitivity.has_value() == on) return;
    MotionOverrides &mem = m_remembered[p->id];
    if (on) p->motion.axisSensitivity = mem.axisSensitivity.value_or(std::array<double, 6>{1, 1, 1, 1, 1, 1});
    else { mem.axisSensitivity = p->motion.axisSensitivity; p->motion.axisSensitivity.reset(); }
    touch();
}
QVariantList ProfilesModel::axisSensitivity() const
{
    QVariantList l;
    for (int i = 0; i < 6; ++i) l << (cur() && cur()->motion.axisSensitivity ? (*cur()->motion.axisSensitivity)[i] : 1.0);
    return l;
}
void ProfilesModel::setAxisSensitivityAt(int axis, double v)
{
    v = tidy(v);
    Profile *p = cur();
    if (!p || !p->motion.axisSensitivity || axis < 0 || axis > 5 || (*p->motion.axisSensitivity)[axis] == v) return;
    (*p->motion.axisSensitivity)[axis] = v;
    touch();
}

bool ProfilesModel::overrideInvert() const { return cur() && cur()->motion.invert.has_value(); }
void ProfilesModel::setOverrideInvert(bool on)
{
    Profile *p = cur();
    if (!p || p->motion.invert.has_value() == on) return;
    MotionOverrides &mem = m_remembered[p->id];
    if (on) p->motion.invert = mem.invert.value_or(std::array<bool, 6>{});
    else { mem.invert = p->motion.invert; p->motion.invert.reset(); }
    touch();
}
QVariantList ProfilesModel::inverted() const
{
    QVariantList l;
    for (int i = 0; i < 6; ++i) l << (cur() && cur()->motion.invert ? (*cur()->motion.invert)[i] : false);
    return l;
}
void ProfilesModel::setInvertedAt(int axis, bool v)
{
    Profile *p = cur();
    if (!p || !p->motion.invert || axis < 0 || axis > 5 || (*p->motion.invert)[axis] == v) return;
    (*p->motion.invert)[axis] = v;
    touch();
}

bool ProfilesModel::overrideSwapYZ() const { return cur() && cur()->motion.swapYZ.has_value(); }
void ProfilesModel::setOverrideSwapYZ(bool on)
{
    Profile *p = cur();
    if (!p || p->motion.swapYZ.has_value() == on) return;
    MotionOverrides &mem = m_remembered[p->id];
    if (on) p->motion.swapYZ = mem.swapYZ.value_or(false);
    else { mem.swapYZ = p->motion.swapYZ; p->motion.swapYZ.reset(); }
    touch();
}
bool ProfilesModel::swapYZ() const { return cur() && cur()->motion.swapYZ.value_or(false); }
void ProfilesModel::setSwapYZ(bool v)
{
    Profile *p = cur();
    if (!p || !p->motion.swapYZ || *p->motion.swapYZ == v) return;
    p->motion.swapYZ = v;
    touch();
}

static double tidy(double v, double lo, double hi, double places)
{
    if (!std::isfinite(v)) v = lo;
    const double k = std::pow(10.0, places);
    return std::round(std::clamp(v, lo, hi) * k) / k;
}

bool ProfilesModel::joystickEnabled() const { return cur() && cur()->joystick.enabled; }
void ProfilesModel::setJoystickEnabled(bool on)
{
    Profile *p = cur();
    if (!p || p->joystick.enabled == on) return;
    p->joystick.enabled = on;
    touch();
}
int ProfilesModel::joystickProfileCount() const
{
    return int(std::count_if(m_cur.profiles.cbegin(), m_cur.profiles.cend(), [](const Profile &p) { return p.joystick.enabled; }));
}

static constexpr int kJoystickButtons = 32; // JoystickIdentity::MaxButtons

bool ProfilesModel::joystickButtonOwned(int button) const
{
    const Profile *p = cur();
    if (!p || button < 0 || button >= kJoystickButtons) return false;
    return !p->joystick.buttons || p->joystick.buttons->contains(button);
}
void ProfilesModel::setJoystickButtonOwned(int button, bool owned)
{
    Profile *p = cur();
    if (!p || button < 0 || button >= kJoystickButtons || joystickButtonOwned(button) == owned) return;
    QHash<int, int> map;
    if (p->joystick.buttons) map = *p->joystick.buttons;
    else for (int i = 0; i < kJoystickButtons; ++i) map.insert(i, i);
    QHash<int, int> &mem = m_rememberedJoystickButtons[p->id];
    if (owned) map.insert(button, mem.value(button, button)); // back where it pointed (a hand-made remap is not lost)
    else { mem.insert(button, map.value(button, button)); map.remove(button); }
    bool identity = map.size() == kJoystickButtons;
    for (int i = 0; identity && i < kJoystickButtons; ++i) identity = map.value(i, -1) == i;
    if (identity) p->joystick.buttons.reset(); // back to "every button", so the file stays clean
    else p->joystick.buttons = map;
    touch();
}

bool ProfilesModel::overrideBridgeDeadZone() const { return cur() && cur()->bridge.deadZone.has_value(); }
void ProfilesModel::setOverrideBridgeDeadZone(bool on)
{
    Profile *p = cur();
    if (!p || p->bridge.deadZone.has_value() == on) return;
    BridgeOverrides &mem = m_rememberedBridge[p->id];
    if (on) p->bridge.deadZone = mem.deadZone.value_or(0.0);
    else { mem.deadZone = p->bridge.deadZone; p->bridge.deadZone.reset(); }
    touch();
}
double ProfilesModel::bridgeDeadZone() const { return cur() ? cur()->bridge.deadZone.value_or(0.0) : 0.0; }
void ProfilesModel::setBridgeDeadZone(double v)
{
    Profile *p = cur();
    if (!p || !p->bridge.deadZone) return;
    const double t = tidy(v, 0, 100, 1);
    if (*p->bridge.deadZone == t) return;
    p->bridge.deadZone = t;
    touch();
}

bool ProfilesModel::overrideBridgeCurve() const { return cur() && cur()->bridge.curve.has_value(); }
void ProfilesModel::setOverrideBridgeCurve(bool on)
{
    Profile *p = cur();
    if (!p || p->bridge.curve.has_value() == on) return;
    BridgeOverrides &mem = m_rememberedBridge[p->id];
    if (on) p->bridge.curve = mem.curve.value_or(1.0);
    else { mem.curve = p->bridge.curve; p->bridge.curve.reset(); }
    touch();
}
double ProfilesModel::bridgeCurve() const { return cur() ? cur()->bridge.curve.value_or(1.0) : 1.0; }
void ProfilesModel::setBridgeCurve(double v)
{
    Profile *p = cur();
    if (!p || !p->bridge.curve) return;
    const double t = tidy(v, 0.5, 3.0, 2);
    if (*p->bridge.curve == t) return;
    p->bridge.curve = t;
    touch();
}

QVariantMap ProfilesModel::buttons() const
{
    QVariantMap out;
    const Profile *p = cur();
    if (!p) return out;
    const QJsonObject json = p->buttons.toJson();
    for (auto it = json.begin(); it != json.end(); ++it) {
        bool ok = false;
        const int button = it.key().toInt(&ok);
        const auto o = ok ? p->buttons.get(button) : std::nullopt;
        if (!o) continue;
        QVariantMap m;
        if (o->nothing) {
            m.insert(QStringLiteral("mode"), QStringLiteral("nothing"));
        } else if (o->action.type == Action::Keys) {
            m.insert(QStringLiteral("mode"), QStringLiteral("keys"));
            m.insert(QStringLiteral("keys"), o->action.keyText());
            m.insert(QStringLiteral("hold"), o->action.hold);
        } else if (o->action.type == Action::Click) {
            m.insert(QStringLiteral("mode"), QStringLiteral("click"));
            m.insert(QStringLiteral("mouse"), it.value().toObject().value(QStringLiteral("button")).toString());
            m.insert(QStringLiteral("hold"), o->action.hold);
        } else if (o->action.type == Action::Scroll) {
            m.insert(QStringLiteral("mode"), QStringLiteral("scroll"));
            m.insert(QStringLiteral("direction"), it.value().toObject().value(QStringLiteral("direction")).toString());
            m.insert(QStringLiteral("notches"), o->action.notches);
            m.insert(QStringLiteral("hold"), o->action.hold);
        } else if (o->action.type == Action::Run) {
            m.insert(QStringLiteral("mode"), QStringLiteral("run"));
            m.insert(QStringLiteral("command"), o->action.commandText());
        } else if (o->action.type == Action::Radial) {
            m.insert(QStringLiteral("mode"), QStringLiteral("radial"));
            m.insert(QStringLiteral("radial"), RadialSpec::describe(o->action));
            m.insert(QStringLiteral("summary"), o->action.summary());
        } else {
            m.insert(QStringLiteral("mode"), QStringLiteral("macro"));
            m.insert(QStringLiteral("macro"), o->action.macroText());
        }
        out.insert(it.key(), m);
    }
    return out;
}

QString ProfilesModel::setButtonKeys(int button, const QString &keyText, bool hold)
{
    Profile *p = cur();
    if (!p) return tr("No profile is selected");
    const auto action = Action::fromKeyText(keyText, hold);
    if (!action) return Action::keyTextProblem(keyText);
    if (!p->buttons.setAction(button, *action)) return button < 0 || button >= ActionBindings::maxButtons() ? tr("There is no button %1").arg(button + 1) : QString(); // unchanged is fine
    touch();
    return QString();
}

QString ProfilesModel::setButtonClick(int button, const QString &mouseButton, bool hold)
{
    Profile *p = cur();
    if (!p) return tr("No profile is selected");
    QJsonObject o{{QStringLiteral("type"), QStringLiteral("click")}, {QStringLiteral("button"), mouseButton}};
    if (hold) o.insert(QStringLiteral("hold"), true);
    const auto action = Action::fromJson(o);
    if (!action) return tr("Unknown mouse button: %1").arg(mouseButton);
    if (!p->buttons.setAction(button, *action)) return button < 0 || button >= ActionBindings::maxButtons() ? tr("There is no button %1").arg(button + 1) : QString();
    touch();
    return QString();
}

void ProfilesModel::setButtonNothing(int button)
{
    Profile *p = cur();
    if (p && p->buttons.setNothing(button)) touch();
}

void ProfilesModel::clearButton(int button)
{
    Profile *p = cur();
    if (p && p->buttons.clear(button)) touch();
}

QString ProfilesModel::setButtonScroll(int button, const QString &direction, int notches, bool hold)
{
    Profile *p = cur();
    if (!p) return tr("No profile is selected");
    QJsonObject o{{QStringLiteral("type"), QStringLiteral("scroll")}, {QStringLiteral("direction"), direction}, {QStringLiteral("notches"), notches}};
    if (hold) o.insert(QStringLiteral("hold"), true);
    const auto action = Action::fromJson(o);
    if (!action) return notches < 1 || notches > Action::maxNotches() ? tr("Scroll by 1 to %1 notches").arg(Action::maxNotches()) : tr("Unknown scroll direction: %1").arg(direction);
    if (!p->buttons.setAction(button, *action)) return button < 0 || button >= ActionBindings::maxButtons() ? tr("There is no button %1").arg(button + 1) : QString();
    touch();
    return QString();
}

QString ProfilesModel::setButtonRun(int button, const QString &commandText)
{
    Profile *p = cur();
    if (!p) return tr("No profile is selected");
    const auto action = Action::fromCommandText(commandText);
    if (!action) return Action::commandTextProblem(commandText);
    if (!p->buttons.setAction(button, *action)) return button < 0 || button >= ActionBindings::maxButtons() ? tr("There is no button %1").arg(button + 1) : QString();
    touch();
    return QString();
}

QString ProfilesModel::setButtonRadial(int button, const QVariantList &slots, int slotCount, bool flick)
{
    Profile *p = cur();
    if (!p) return tr("No profile is selected");
    QString problem;
    const auto action = RadialSpec::build(slots, slotCount, flick, &problem);
    if (!action) return problem;
    if (!p->buttons.setAction(button, *action)) return button < 0 || button >= ActionBindings::maxButtons() ? tr("There is no button %1").arg(button + 1) : QString();
    touch();
    return QString();
}

QString ProfilesModel::setButtonMacro(int button, const QString &macroText)
{
    Profile *p = cur();
    if (!p) return tr("No profile is selected");
    const auto action = Action::fromMacroText(macroText);
    if (!action) return Action::macroTextProblem(macroText);
    if (!p->buttons.setAction(button, *action)) return button < 0 || button >= ActionBindings::maxButtons() ? tr("There is no button %1").arg(button + 1) : QString();
    touch();
    return QString();
}
