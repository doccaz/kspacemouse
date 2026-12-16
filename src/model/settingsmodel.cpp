// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "settingsmodel.h"
#include "deviceinfo.h"

#include <QTimer>
#include <xkbcommon/xkbcommon.h>
#include <algorithm>
#include <memory>

static constexpr double MotionFullScale = 350.0; // raw spacenavd units at full deflection

SettingsModel::SettingsModel(DaemonCore *core, QObject *parent) : QObject(parent), m_core(core)
{
    connect(core, &DaemonCore::connectedChanged, this, [this](bool up) {
        Q_EMIT availableChanged();
        if (up) reload(!isDirty());
    });
    connect(core, &DaemonCore::deviceInfoChanged, this, &SettingsModel::deviceChanged);
    connect(core->config(), &SpnavConfig::externallyChanged, this, [this] {
        if (!isDirty() && !m_busy) reload(true);
    });
    m_motionTimer.setSingleShot(true);
    m_motionTimer.setInterval(16);
    connect(&m_motionTimer, &QTimer::timeout, this, [this] {
        if (!m_motionPending) return;
        m_motionPending = false;
        Q_EMIT motionChanged();
        m_motionTimer.start();
    });
    connect(core, &DaemonCore::motion, this, [this](int x, int y, int z, int rx, int ry, int rz, int) {
        const int raw[6] = {x, y, z, rx, ry, rz};
        for (int i = 0; i < 6; ++i) m_motion[i] = std::clamp(raw[i] / MotionFullScale, -1.0, 1.0);
        // Coalesce to ~60 Hz: the puck reports faster than the screen draws, and each signal
        // re-evaluates every motion binding in the QML.
        if (m_motionTimer.isActive()) { m_motionPending = true; return; }
        Q_EMIT motionChanged();
        m_motionTimer.start();
    });
    connect(core, &DaemonCore::rawButton, this, [this](int b, bool pressed) {
        if (pressed && !m_pressed.contains(b)) { m_pressed.append(b); std::sort(m_pressed.begin(), m_pressed.end()); }
        else if (!pressed) m_pressed.removeAll(b);
        Q_EMIT buttonsChanged();
    });
    if (core->isConnected()) reload(true);
}

static bool sameSettings(const SpnavConfig::Snapshot &a, const SpnavConfig::Snapshot &b)
{
    return a.sensitivity == b.sensitivity && a.axisSensitivity == b.axisSensitivity && a.deadzone == b.deadzone
        && a.invert == b.invert && a.axisMap == b.axisMap && a.swapYZ == b.swapYZ && a.led == b.led && a.repeatMs == b.repeatMs && a.grab == b.grab
        && a.buttonMap == b.buttonMap && a.buttonAction == b.buttonAction && a.keyMap == b.keyMap;
}

bool SettingsModel::isDirty() const { return !sameSettings(m_orig, m_cur); }

void SettingsModel::updateFlags()
{
    const bool d = isDirty(), n = needsSave();
    if (d != m_lastDirty) { m_lastDirty = d; Q_EMIT dirtyChanged(); }
    if (n != m_lastNeedsSave) { m_lastNeedsSave = n; Q_EMIT needsSaveChanged(); }
}

void SettingsModel::touch()
{
    Q_EMIT settingsChanged();
    updateFlags();
}

QVariantList SettingsModel::axisSensitivity() const
{
    QVariantList l;
    for (float v : m_cur.axisSensitivity) l << double(v);
    return l;
}
QVariantList SettingsModel::deadzone() const
{
    QVariantList l;
    for (int v : m_cur.deadzone) l << v;
    return l;
}
QVariantList SettingsModel::inverted() const
{
    QVariantList l;
    for (int i = 0; i < 6; ++i) l << bool((m_cur.invert >> i) & 1);
    return l;
}
QVariantList SettingsModel::axisMap() const
{
    QVariantList l;
    for (int v : m_cur.axisMap) l << v;
    return l;
}
static QVariantList toVariantList(const QList<int> &l)
{
    QVariantList out;
    for (int v : l) out << v;
    return out;
}
QVariantList SettingsModel::buttonMap() const { return toVariantList(m_cur.buttonMap); }
QVariantList SettingsModel::buttonAction() const { return toVariantList(m_cur.buttonAction); }
QVariantList SettingsModel::keyMap() const { return toVariantList(m_cur.keyMap); }

QVariantList SettingsModel::motion() const
{
    QVariantList l;
    for (double v : m_motion) l << v;
    return l;
}
QVariantList SettingsModel::pressedButtons() const
{
    QVariantList l;
    for (int b : m_pressed) l << b;
    return l;
}

void SettingsModel::setSensitivity(double v)
{
    if (m_cur.sensitivity == float(v)) return;
    m_cur.sensitivity = float(v);
    touch();
}
void SettingsModel::setSwapYZ(bool v) { if (m_cur.swapYZ != v) { m_cur.swapYZ = v; touch(); } }
void SettingsModel::setLed(int v)
{
    if (v < 0 || v > 2 || m_cur.led == v) return;
    m_cur.led = SpnavConfig::Led(v);
    touch();
}
void SettingsModel::setRepeatMs(int ms) { if (ms >= -1 && ms <= 10000 && m_cur.repeatMs != ms) { m_cur.repeatMs = ms; touch(); } }
void SettingsModel::setGrab(bool v) { if (m_cur.grab != v) { m_cur.grab = v; touch(); } }
void SettingsModel::setAxisSensitivityAt(int axis, double v)
{
    if (axis < 0 || axis > 5 || m_cur.axisSensitivity[axis] == float(v)) return;
    m_cur.axisSensitivity[axis] = float(v);
    touch();
}
void SettingsModel::setDeadzoneAt(int axis, int v)
{
    if (axis < 0 || axis > 5 || m_cur.deadzone[axis] == v) return;
    m_cur.deadzone[axis] = v;
    touch();
}
void SettingsModel::setAllDeadzones(int v)
{
    if (v < 0 || v > 100) return;
    bool changed = false;
    for (int &d : m_cur.deadzone) if (d != v) { d = v; changed = true; }
    if (changed) touch();
}
void SettingsModel::setAxisMapAt(int devAxis, int mapTo)
{
    if (devAxis < 0 || devAxis > 5 || mapTo < 0 || mapTo > 5 || m_cur.axisMap[devAxis] == mapTo) return;
    for (int b = 0; b < 6; ++b)
        if (b != devAxis && m_cur.axisMap[b] == mapTo) m_cur.axisMap[b] = m_cur.axisMap[devAxis];
    m_cur.axisMap[devAxis] = mapTo;
    touch();
}
void SettingsModel::setInvertedAt(int axis, bool v)
{
    if (axis < 0 || axis > 5 || bool((m_cur.invert >> axis) & 1) == v) return;
    m_cur.invert = v ? (m_cur.invert | (1 << axis)) : (m_cur.invert & ~(1 << axis));
    touch();
}

void SettingsModel::setButtonMapAt(int button, int mapTo)
{
    const int n = m_cur.buttonMap.size();
    if (button < 0 || button >= n || mapTo < 0 || mapTo >= n || m_cur.buttonMap[button] == mapTo) return;
    m_cur.buttonMap[button] = mapTo;
    touch();
}
void SettingsModel::setButtonActionAt(int button, int action)
{
    if (button < 0 || button >= m_cur.buttonAction.size() || action < SpnavConfig::ActionNone
        || action > SpnavConfig::ActionDisableTrans || m_cur.buttonAction[button] == action) return;
    m_cur.buttonAction[button] = action;
    touch();
}
void SettingsModel::setKeyMapAt(int button, int keysym)
{
    if (button < 0 || button >= m_cur.keyMap.size() || keysym < 0 || m_cur.keyMap[button] == keysym) return;
    m_cur.keyMap[button] = keysym;
    touch();
}

QString SettingsModel::keysymName(int keysym) const
{
    if (keysym <= 0) return {};
    char buf[64];
    if (xkb_keysym_get_name(xkb_keysym_t(keysym), buf, sizeof buf) <= 0) return {};
    return QString::fromLatin1(buf);
}

int SettingsModel::keysymFromName(const QString &name) const
{
    if (name.isEmpty()) return 0;
    const xkb_keysym_t sym = xkb_keysym_from_name(name.toLatin1().constData(), XKB_KEYSYM_NO_FLAGS);
    return sym == XKB_KEY_NoSymbol ? 0 : int(sym);
}

void SettingsModel::reload(bool overwriteEdits, std::function<void(bool)> done)
{
    m_core->config()->load(this, [this, overwriteEdits, done = std::move(done)](std::optional<Snapshot> s) {
        if (s) {
            const bool hadEdits = isDirty();
            m_orig = *s;
            if (overwriteEdits || !hadEdits) m_cur = *s;
            if (!m_loaded) { m_loaded = true; Q_EMIT loadedChanged(); }
            Q_EMIT settingsChanged();
            updateFlags();
        }
        if (done) done(s.has_value());
    });
}

void SettingsModel::failLater(const QString &msg)
{
    QTimer::singleShot(0, this, [this, msg] { Q_EMIT finished(false, msg); });
}

void SettingsModel::runApply(std::function<void(bool, const QString &)> done)
{
    if (!isAvailable()) {
        QTimer::singleShot(0, this, [done = std::move(done)] { done(false, tr("spacenavd is not running")); });
        return;
    }
    struct State { int pending = 1; int failed = 0; bool wrote = false; std::function<void(bool, const QString &)> done; };
    auto st = std::make_shared<State>();
    st->done = std::move(done);
    auto finish = [this, st] {
        if (--st->pending > 0) return;
        const bool ok = st->failed == 0;
        if (ok && st->wrote) m_unsaved = true;
        // Re-read what the daemon really has, but keep the user's edits for anything that failed.
        reload(false, [this, st, ok](bool) {
            updateFlags();
            st->done(ok, ok ? QString() : tr("Some settings could not be applied"));
        });
    };
    auto track = [st, finish](bool ok) {
        if (!ok) ++st->failed;
        finish();
    };
    auto op = [&](auto call) { ++st->pending; st->wrote = true; call(); };
    SpnavConfig *cfg = m_core->config();
    const Snapshot &o = m_orig, &c = m_cur;
    if (c.sensitivity != o.sensitivity) op([&] { cfg->setSensitivity(c.sensitivity, this, track); });
    if (c.axisSensitivity != o.axisSensitivity) op([&] { cfg->setAxisSensitivity(c.axisSensitivity, this, track); });
    for (int a = 0; a < 6; ++a)
        if (c.deadzone[a] != o.deadzone[a]) op([&] { cfg->setDeadzone(a, c.deadzone[a], this, track); });
    for (int a = 0; a < 6; ++a)
        if (c.axisMap[a] != o.axisMap[a]) op([&] { cfg->setAxisMap(a, c.axisMap[a], this, track); });
    if (c.invert != o.invert) op([&] { cfg->setInvert(c.invert, this, track); });
    if (c.swapYZ != o.swapYZ) op([&] { cfg->setSwapYZ(c.swapYZ, this, track); });
    if (c.led != o.led) op([&] { cfg->setLed(c.led, this, track); });
    if (c.repeatMs != o.repeatMs) op([&] { cfg->setRepeat(c.repeatMs, this, track); });
    if (c.grab != o.grab) op([&] { cfg->setGrab(c.grab, this, track); });
    for (int b = 0; b < c.buttonMap.size() && b < o.buttonMap.size(); ++b) {
        if (c.buttonMap[b] != o.buttonMap[b]) op([&] { cfg->setButtonMap(b, c.buttonMap[b], this, track); });
        if (c.buttonAction[b] != o.buttonAction[b])
            op([&] { cfg->setButtonAction(b, SpnavConfig::ButtonAction(c.buttonAction[b]), this, track); });
        if (c.keyMap[b] != o.keyMap[b]) op([&] { cfg->setKeyMap(b, c.keyMap[b], this, track); });
    }
    // Drop the initial "arming" count; if nothing was queued this completes immediately.
    QTimer::singleShot(0, this, [finish] { finish(); });
}

void SettingsModel::apply()
{
    m_busy = true;
    runApply([this](bool ok, const QString &msg) { m_busy = false; Q_EMIT finished(ok, msg); });
}

void SettingsModel::save()
{
    m_busy = true;
    runApply([this](bool ok, const QString &msg) {
        if (!ok) { m_busy = false; Q_EMIT finished(false, msg); return; }
        if (!m_unsaved) { m_busy = false; Q_EMIT finished(true, QString()); return; }
        m_core->config()->save(this, [this](bool saved) {
            m_busy = false;
            if (saved) m_unsaved = false;
            updateFlags();
            Q_EMIT finished(saved, saved ? QString() : tr("Could not write spacenavd's configuration file"));
        });
    });
}

void SettingsModel::revert()
{
    if (!isAvailable()) return failLater(tr("spacenavd is not running"));
    reload(true, [this](bool ok) { Q_EMIT finished(ok, ok ? QString() : tr("Could not read the settings")); });
}

void SettingsModel::restoreSaved()
{
    if (!isAvailable()) return failLater(tr("spacenavd is not running"));
    m_busy = true;
    m_core->config()->restore(this, [this](bool ok) {
        if (!ok) { m_busy = false; Q_EMIT finished(false, tr("Could not restore the saved configuration")); return; }
        m_unsaved = false;
        reload(true, [this](bool loaded) {
            m_busy = false;
            updateFlags();
            Q_EMIT finished(loaded, loaded ? QString() : tr("Could not read the settings"));
        });
    });
}

void SettingsModel::resetToDefaults()
{
    if (!isAvailable()) return failLater(tr("spacenavd is not running"));
    m_busy = true;
    m_core->config()->reset(this, [this](bool ok) {
        if (!ok) { m_busy = false; Q_EMIT finished(false, tr("Could not reset the configuration")); return; }
        m_unsaved = true;
        reload(true, [this](bool loaded) {
            m_busy = false;
            updateFlags();
            Q_EMIT finished(loaded, loaded ? QString() : tr("Could not read the settings"));
        });
    });
}

QString SettingsModel::usbId() const { return DeviceInfo::usbIdText(quint16(m_core->usbVendor()), quint16(m_core->usbProduct())); }
QString SettingsModel::modelName() const { return DeviceInfo::modelName(quint16(m_core->usbVendor()), quint16(m_core->usbProduct())); }
