// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "profileapplier.h"

#include <QTimer>
#include <memory>

ProfileApplier::ProfileApplier(DaemonCore *core, ProfileEngine *engine, QObject *parent)
    : QObject(parent), m_core(core), m_engine(engine)
{
    connect(engine, &ProfileEngine::activeProfileChanged, this, [this] { reconcile(); });
    connect(engine, &ProfileEngine::profilesChanged, this, [this] { reconcile(); }); // overrides may have been edited
    connect(core, &DaemonCore::connectedChanged, this, [this](bool up) {
        if (!up) { forgetDaemon(); return; }
        reconcile();
    });
    connect(core->config(), &SpnavConfig::externallyChanged, this, [this] {
        m_checkExternal = true;
        reconcile();
    });
    if (core->isConnected()) reconcile();
}

ProfileApplier::Motion ProfileApplier::motionOf(const SpnavConfig::Snapshot &s)
{
    Motion m;
    m.sensitivity = s.sensitivity;
    m.axisSensitivity = s.axisSensitivity;
    m.invert = s.invert;
    m.swapYZ = s.swapYZ;
    return m;
}

bool ProfileApplier::overrides(const Profile *p)
{
    return p && (p->motion.sensitivity || p->motion.axisSensitivity || p->motion.invert || p->motion.swapYZ);
}

ProfileApplier::Motion ProfileApplier::overlay(Motion m, const Profile *p)
{
    if (!p) return m;
    const MotionOverrides &o = p->motion;
    if (o.sensitivity) m.sensitivity = float(*o.sensitivity);
    if (o.axisSensitivity)
        for (int i = 0; i < 6; ++i) m.axisSensitivity[i] = float((*o.axisSensitivity)[i]);
    if (o.invert) {
        m.invert = 0;
        for (int i = 0; i < 6; ++i)
            if ((*o.invert)[i]) m.invert |= 1 << i;
    }
    if (o.swapYZ) m.swapYZ = *o.swapYZ;
    return m;
}

void ProfileApplier::forgetDaemon()
{
    // spacenavd went away; when it returns its settings are whatever its file says.
    ++m_gen;
    m_base.reset();
    m_expected.reset();
    m_applied.clear();
    m_busy = m_dirty = m_checkExternal = false;
}

void ProfileApplier::setSuspended(bool on)
{
    if (m_suspended == on) { if (isIdle()) QTimer::singleShot(0, this, [this] { Q_EMIT idle(); }); return; }
    m_suspended = on;
    reconcile();
}

void ProfileApplier::release()
{
    m_released = true;
    reconcile();
}

void ProfileApplier::finish()
{
    m_busy = false;
    if (m_dirty) { m_dirty = false; reconcile(); return; }
    Q_EMIT idle();
}

void ProfileApplier::checkForExternalEdit()
{
    m_checkExternal = false;
    m_busy = true;
    const int gen = m_gen;
    const Profile *p = (m_released || m_suspended) ? nullptr : m_engine->activeProfile();
    m_core->config()->load(this, [this, gen, p](std::optional<SpnavConfig::Snapshot> snap) {
        if (gen != m_gen) return;
        if (snap && m_base && m_expected) {
            const Motion now = motionOf(*snap);
            const Motion &exp = *m_expected;
            if (!(now == exp)) {
                // Whatever differs from what we set was changed by someone else. Fields the active
                // profile overrides keep following the profile; the rest become the new base.
                const MotionOverrides empty;
                const MotionOverrides &o = p ? p->motion : empty;
                if (now.sensitivity != exp.sensitivity && !o.sensitivity) m_base->sensitivity = now.sensitivity;
                if (now.axisSensitivity != exp.axisSensitivity && !o.axisSensitivity) m_base->axisSensitivity = now.axisSensitivity;
                if (now.invert != exp.invert && !o.invert) m_base->invert = now.invert;
                if (now.swapYZ != exp.swapYZ && !o.swapYZ) m_base->swapYZ = now.swapYZ;
                m_expected = now; // reality; reconcile() reverts anything the profile still overrides
            }
        }
        m_busy = false;
        reconcile();
    });
}

void ProfileApplier::reconcile()
{
    if (m_busy) { m_dirty = true; return; }
    m_dirty = false; // this pass looks at the latest state, so anything queued while busy is covered
    if (!m_core->isConnected()) { if (m_released) Q_EMIT idle(); return; } // nothing to restore without a daemon

    if (m_checkExternal && m_base && m_expected) { checkForExternalEdit(); return; }
    m_checkExternal = false;

    const Profile *p = (m_released || m_suspended) ? nullptr : m_engine->activeProfile();

    if (!m_base) {
        if (!overrides(p)) { m_applied = p ? p->id : QString(); Q_EMIT idle(); return; } // nothing to change, so no base needed
        m_busy = true;
        const int gen = m_gen;
        m_core->config()->load(this, [this, gen](std::optional<SpnavConfig::Snapshot> snap) {
            if (gen != m_gen) return;
            if (snap) { m_base = motionOf(*snap); m_expected = m_base; }
            if (!snap) { finish(); return; } // could not read: stay idle until the next trigger
            m_busy = false;
            reconcile();
        });
        return;
    }

    const Motion desired = overlay(*m_base, p);
    if (m_expected && *m_expected == desired) { m_applied = overrides(p) ? p->id : QString(); Q_EMIT idle(); return; }

    // Write only what differs from what spacenavd is believed to hold; after a failed write nothing is known.
    struct State { int pending = 1; int failed = 0; };
    auto st = std::make_shared<State>();
    const int gen = m_gen;
    const QString applied = overrides(p) ? p->id : QString();
    auto done = [this, st, gen, desired, applied] {
        if (--st->pending > 0 || gen != m_gen) return;
        if (st->failed == 0) { m_expected = desired; m_applied = applied; }
        else m_expected.reset();
        finish();
    };
    auto track = [st, done](bool ok) { if (!ok) ++st->failed; done(); };
    m_busy = true;
    SpnavConfig *cfg = m_core->config();
    const std::optional<Motion> exp = m_expected;
    auto write = [&](auto call) { ++st->pending; call(); };
    if (!exp || exp->sensitivity != desired.sensitivity) write([&] { cfg->setSensitivity(desired.sensitivity, this, track); });
    if (!exp || exp->axisSensitivity != desired.axisSensitivity) write([&] { cfg->setAxisSensitivity(desired.axisSensitivity, this, track); });
    if (!exp || exp->invert != desired.invert) write([&] { cfg->setInvert(desired.invert, this, track); });
    if (!exp || exp->swapYZ != desired.swapYZ) write([&] { cfg->setSwapYZ(desired.swapYZ, this, track); });
    QTimer::singleShot(0, this, [done] { done(); }); // drop the arming count
}
