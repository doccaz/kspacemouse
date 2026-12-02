// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "spnavconfig.h"

#include <QTimer>
#include <cstring>
#include <memory>

using namespace Spnav;

static qint32 f2i(float f) { qint32 v; std::memcpy(&v, &f, 4); return v; }
static float i2f(qint32 v) { float f; std::memcpy(&f, &v, 4); return f; }

SpnavConfig::SpnavConfig(SpnavClient *client, QObject *parent) : QObject(parent), m_client(client)
{
    connect(client, &SpnavClient::configChanged, this, [this] { Q_EMIT externallyChanged(); });
}

void SpnavConfig::failLater(QObject *ctx, Done cb)
{
    if (!cb) return;
    QTimer::singleShot(0, ctx ? ctx : this, [cb = std::move(cb)] { cb(false); });
}

void SpnavConfig::send(quint32 req, const std::array<qint32, 7> &data, QObject *ctx, Done cb)
{
    m_client->request(req, data, ctx, [cb = std::move(cb)](const SpnavResponse &r) { if (cb) cb(r.ok); });
}

static bool validAxis(int a) { return a >= 0 && a < SpnavConfig::MaxAxes; }
static bool validButton(int b) { return b >= 0 && b < SpnavConfig::MaxButtons; }

void SpnavConfig::setSensitivity(float s, QObject *ctx, Done cb) { send(ScfgSens, {f2i(s)}, ctx, std::move(cb)); }

void SpnavConfig::setAxisSensitivity(const std::array<float, 6> &s, QObject *ctx, Done cb)
{
    std::array<qint32, 7> d{};
    for (int i = 0; i < 6; ++i) d[i] = f2i(s[i]);
    send(ScfgSensAxis, d, ctx, std::move(cb));
}

void SpnavConfig::setDeadzone(int axis, int value, QObject *ctx, Done cb)
{
    if (!validAxis(axis)) return failLater(ctx, std::move(cb));
    send(ScfgDeadzone, {axis, value}, ctx, std::move(cb));
}

void SpnavConfig::setInvert(int bits, QObject *ctx, Done cb)
{
    std::array<qint32, 7> d{};
    for (int i = 0; i < 6; ++i) d[i] = (bits >> i) & 1;
    send(ScfgInvert, d, ctx, std::move(cb));
}

void SpnavConfig::setAxisMap(int devAxis, int mapTo, QObject *ctx, Done cb)
{
    if (!validAxis(devAxis) || !validAxis(mapTo)) return failLater(ctx, std::move(cb));
    send(ScfgAxisMap, {devAxis, mapTo}, ctx, std::move(cb));
}

void SpnavConfig::setButtonMap(int b, int mapTo, QObject *ctx, Done cb)
{
    if (!validButton(b) || !validButton(mapTo)) return failLater(ctx, std::move(cb));
    send(ScfgBnMap, {b, mapTo}, ctx, std::move(cb));
}

void SpnavConfig::setButtonAction(int b, ButtonAction a, QObject *ctx, Done cb)
{
    if (!validButton(b) || a < ActionNone || a > ActionDisableTrans) return failLater(ctx, std::move(cb));
    send(ScfgBnAction, {b, int(a)}, ctx, std::move(cb));
}

void SpnavConfig::setKeyMap(int b, int keysym, QObject *ctx, Done cb)
{
    if (!validButton(b)) return failLater(ctx, std::move(cb));
    send(ScfgKbMap, {b, keysym}, ctx, std::move(cb));
}

void SpnavConfig::setSwapYZ(bool swap, QObject *ctx, Done cb) { send(ScfgSwapYZ, {swap ? 1 : 0}, ctx, std::move(cb)); }
void SpnavConfig::setLed(Led led, QObject *ctx, Done cb) { send(ScfgLed, {int(led)}, ctx, std::move(cb)); }
void SpnavConfig::setGrab(bool grab, QObject *ctx, Done cb) { send(ScfgGrab, {grab ? 1 : 0}, ctx, std::move(cb)); }
void SpnavConfig::setRepeat(int ms, QObject *ctx, Done cb) { send(ScfgRepeat, {ms}, ctx, std::move(cb)); }
void SpnavConfig::save(QObject *ctx, Done cb) { send(CfgSave, {}, ctx, std::move(cb)); }
void SpnavConfig::restore(QObject *ctx, Done cb) { send(CfgRestore, {}, ctx, std::move(cb)); }
void SpnavConfig::reset(QObject *ctx, Done cb) { send(CfgReset, {}, ctx, std::move(cb)); }

namespace {
struct LoadState {
    SpnavConfig::Snapshot snap;
    int remaining = 0;
    bool failed = false;
    bool delivered = false;
    SpnavConfig::Loaded cb;
    void step(bool ok)
    {
        if (!ok) failed = true;
        if (--remaining == 0 && !delivered) finish();
    }
    void finish()
    {
        delivered = true;
        cb(failed ? std::nullopt : std::optional<SpnavConfig::Snapshot>(std::move(snap)));
    }
};
} // namespace

void SpnavConfig::load(QObject *ctx, Loaded cb)
{
    auto st = std::make_shared<LoadState>();
    st->cb = std::move(cb);
    st->remaining = 2;
    SpnavClient *c = m_client;

    // Stage 2: everything that depends on the button count, plus the fixed-size settings.
    auto stage2 = [st, c, ctx] {
        if (st->failed) { st->remaining = 1; st->step(false); return; }
        const int nb = st->snap.numButtons;
        st->snap.buttonMap = QList<int>(nb);
        st->snap.buttonAction = QList<int>(nb);
        st->snap.keyMap = QList<int>(nb);
        // sens, axis sens, invert, swapyz, led, grab, repeat = 7; deadzone 6; axismap 6; 3 per button
        st->remaining = 7 + 6 + 6 + 3 * nb;

        c->request(GcfgSens, {}, ctx, [st](const SpnavResponse &r) {
            if (r.ok) st->snap.sensitivity = i2f(r.data[0]);
            st->step(r.ok); });
        c->request(GcfgSensAxis, {}, ctx, [st](const SpnavResponse &r) {
            if (r.ok) for (int i = 0; i < 6; ++i) st->snap.axisSensitivity[i] = i2f(r.data[i]);
            st->step(r.ok); });
        c->request(GcfgInvert, {}, ctx, [st](const SpnavResponse &r) {
            if (r.ok) { int bits = 0; for (int i = 0; i < 6; ++i) if (r.data[i]) bits |= 1 << i; st->snap.invert = bits; }
            st->step(r.ok); });
        c->request(GcfgSwapYZ, {}, ctx, [st](const SpnavResponse &r) {
            if (r.ok) st->snap.swapYZ = r.data[0] != 0;
            st->step(r.ok); });
        c->request(GcfgLed, {}, ctx, [st](const SpnavResponse &r) {
            if (r.ok) st->snap.led = SpnavConfig::Led(r.data[0]);
            st->step(r.ok); });
        c->request(GcfgGrab, {}, ctx, [st](const SpnavResponse &r) {
            if (r.ok) st->snap.grab = r.data[0] != 0;
            st->step(r.ok); });
        c->request(GcfgRepeat, {}, ctx, [st](const SpnavResponse &r) {
            if (r.ok) st->snap.repeatMs = r.data[0];
            st->step(r.ok); });
        for (int a = 0; a < 6; ++a) {
            c->request(GcfgDeadzone, {a}, ctx, [st, a](const SpnavResponse &r) {
                if (r.ok) st->snap.deadzone[a] = r.data[1];
                st->step(r.ok); });
            c->request(GcfgAxisMap, {a}, ctx, [st, a](const SpnavResponse &r) {
                if (r.ok) st->snap.axisMap[a] = r.data[1];
                st->step(r.ok); });
        }
        for (int b = 0; b < nb; ++b) {
            c->request(GcfgBnMap, {b}, ctx, [st, b](const SpnavResponse &r) {
                if (r.ok) st->snap.buttonMap[b] = r.data[1];
                st->step(r.ok); });
            c->request(GcfgBnAction, {b}, ctx, [st, b](const SpnavResponse &r) {
                if (r.ok) st->snap.buttonAction[b] = r.data[1];
                st->step(r.ok); });
            c->request(GcfgKbMap, {b}, ctx, [st, b](const SpnavResponse &r) {
                if (r.ok) st->snap.keyMap[b] = r.data[1];
                st->step(r.ok); });
        }
    };

    auto stage1Done = [st, stage2](bool ok) {
        if (!ok) st->failed = true;
        if (--st->remaining == 0) stage2();
    };
    c->request(DevNAxes, {}, ctx, [st, stage1Done](const SpnavResponse &r) {
        if (r.ok) st->snap.numAxes = r.data[0];
        stage1Done(r.ok); });
    c->request(DevNButtons, {}, ctx, [st, stage1Done](const SpnavResponse &r) {
        if (r.ok) st->snap.numButtons = r.data[0];
        stage1Done(r.ok); });
}
