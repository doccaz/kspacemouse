// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Read-only diagnostic: connects to spacenavd and prints config/device info, then optionally events.
#include "spnavclient.h"
#include "spnavconfig.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTimer>
#include <QTextStream>
#include <cstring>

using namespace Spnav;

static float asFloat(qint32 v) { float f; std::memcpy(&f, &v, 4); return f; }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    const bool events = app.arguments().contains(QStringLiteral("--events"));
    SpnavClient c;
    SpnavConfig cfg(&c);
    if (app.arguments().contains(QStringLiteral("--config"))) {
        QObject::connect(&c, &SpnavClient::connected, &c, [&] {
            cfg.load(&c, [&](std::optional<SpnavConfig::Snapshot> s) {
                if (!s) { out << "load failed\n"; app.exit(1); return; }
                out << "sens " << s->sensitivity << " swapYZ " << s->swapYZ << " led " << s->led << " grab " << s->grab
                    << " repeat " << s->repeatMs << " axes " << s->numAxes << " buttons " << s->numButtons
                    << " invert " << s->invert << "\ndeadzone";
                for (int v : s->deadzone) out << ' ' << v;
                out << "\naxisMap";
                for (int v : s->axisMap) out << ' ' << v;
                out << "\nbuttonMap " << s->buttonMap.value(0) << ' ' << s->buttonMap.value(1)
                    << " action " << s->buttonAction.value(0) << ' ' << s->buttonAction.value(1) << "\n";
                app.quit(); });
        });
        c.connectToDaemon();
        return app.exec();
    }
    if (const int i = int(app.arguments().indexOf(QStringLiteral("--raw"))); i >= 0) {
        // Records spacenavd's raw axis events (before dead zone and sensitivity) for N seconds: "ms axis value" per line.
        const int seconds = i + 1 < app.arguments().size() ? app.arguments().at(i + 1).toInt() : 20;
        QElapsedTimer clock;
        QObject::connect(&c, &SpnavClient::connected, &c, [&] { clock.start(); c.setRawAxisEnabled(true); });
        QObject::connect(&c, &SpnavClient::rawAxis, &c, [&](int idx, int value) { out << clock.elapsed() << ' ' << idx << ' ' << value << '\n'; });
        QTimer::singleShot(seconds * 1000, &app, [&] { out.flush(); app.quit(); });
        c.connectToDaemon();
        return app.exec();
    }
    int outstanding = 0;
    auto done = [&] { if (--outstanding == 0 && !events) app.quit(); };
    QObject::connect(&c, &SpnavClient::connected, &c, [&] {
        out << "connected, protocol v" << c.protocolVersion() << "\n";
        auto get = [&](const char *name, quint32 req, auto fmt) {
            ++outstanding;
            c.request(req, {}, &c, [&, name, fmt](const SpnavResponse &r) {
                out << name << ": " << (r.ok ? fmt(r) : QStringLiteral("(failed)")) << "\n"; done(); });
        };
        auto gets = [&](const char *name, quint32 req) {
            ++outstanding;
            c.requestString(req, &c, [&, name](const SpnavStringResponse &r) {
                out << name << ": " << (r.ok ? r.text : QStringLiteral("(failed)")) << "\n"; done(); });
        };
        get("sensitivity", GcfgSens, [](auto &r) { return QString::number(asFloat(r.data[0])); });
        get("led", GcfgLed, [](auto &r) { return QString::number(r.data[0]); });
        get("grab", GcfgGrab, [](auto &r) { return QString::number(r.data[0]); });
        get("swapyz", GcfgSwapYZ, [](auto &r) { return QString::number(r.data[0]); });
        get("deadzone(axis0)", GcfgDeadzone, [](auto &r) { return QString::number(r.data[1]); });
        get("naxes", DevNAxes, [](auto &r) { return QString::number(r.data[0]); });
        get("nbuttons", DevNButtons, [](auto &r) { return QString::number(r.data[0]); });
        gets("dev name", DevName);
        gets("dev path", DevPath);
    });
    QObject::connect(&c, &SpnavClient::motion, &c, [&](int x, int y, int z, int rx, int ry, int rz, int) {
        out << "motion " << x << ' ' << y << ' ' << z << ' ' << rx << ' ' << ry << ' ' << rz << "\n"; out.flush(); });
    QObject::connect(&c, &SpnavClient::button, &c, [&](int b, bool p) { out << "button " << b << (p ? " down" : " up") << "\n"; out.flush(); });
    c.connectToDaemon();
    QTimer::singleShot(4000, &app, [&] { if (!events) { out << "timeout\n"; app.exit(1); } });
    const int rc = app.exec();
    out.flush();
    return rc;
}
