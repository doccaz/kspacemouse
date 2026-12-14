// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "daemoncore.h"
#include "actionengine.h"
#include "bridgeservice.h"
#include "daemondbus.h"
#include "fakejoystick.h"
#include "fakespnavserver.h"
#include "joystickmanager.h"
#include "profileapplier.h"
#include "profileengine.h"

#include <QJsonDocument>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QTest>

using namespace Spnav;

struct NullSender : InputSender {
    bool available() override { return true; }
    QString error() const override { return QString(); }
    void press(int) override {}
    void release(int) override {}
};

struct PropertiesListener : QObject {
    Q_OBJECT
public:
    QStringList names;
public Q_SLOTS:
    void onChanged(const QString &, const QVariantMap &changed, const QStringList &) { names += changed.keys(); }
};

struct ProfileRig {
    QTemporaryDir dir;
    ProfileEngine engine;
    std::unique_ptr<ProfileApplier> applier;
};

class TstDaemonDBus : public QObject
{
    Q_OBJECT
    FakeSpnavServer server;
    DaemonCore *core = nullptr;
    DaemonDBus *dbus = nullptr;
    QString service;

private Q_SLOTS:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected()) QSKIP("no session bus (run via dbus-run-session)");
        service = QStringLiteral("org.kde.kspacemouse.test%1").arg(QCoreApplication::applicationPid());
    }
    void init()
    {
        QVERIFY(server.listen());
        server.config = {};
        server.replyDelayMs = 0;
        server.config.nButtons = 15;
        server.useConfigModel();
        server.setStringReply(DevName, "SpaceMouse Test");
        core = new DaemonCore(this);
        core->setSocketPath(server.path());
        core->setReconnectInterval(50);
        dbus = new DaemonDBus(core, this);
        QVERIFY(dbus->registerOn(QDBusConnection::sessionBus(), service));
    }
    void cleanup()
    {
        delete dbus; delete core; dbus = nullptr; core = nullptr;
        QDBusConnection::sessionBus().unregisterService(service);
        server.stopListening();
    }

    void exposesStateAsProperties()
    {
        core->start();
        QTRY_VERIFY(core->hasDevice());
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QVERIFY(i.isValid());
        QCOMPARE(i.property("Connected").toBool(), true);
        QCOMPARE(i.property("HasDevice").toBool(), true);
        QCOMPARE(i.property("DeviceName").toString(), QStringLiteral("SpaceMouse Test"));
        QCOMPARE(i.property("NumButtons").toInt(), 15);
        QCOMPARE(i.property("Paused").toBool(), false);
    }

    void pausedIsWritableOverDBus()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QVERIFY(i.setProperty("Paused", true));
        QTRY_VERIFY(core->isPaused());
        QCOMPARE(i.property("Paused").toBool(), true);
    }

    void emitsPropertiesChangedWhenStateChanges()
    {
        PropertiesListener l;
        QVERIFY(QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"),
                QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                &l, SLOT(onChanged(QString, QVariantMap, QStringList))));
        core->setPaused(true);
        QTRY_VERIFY(l.names.contains(QStringLiteral("Paused")));
        core->start();
        QTRY_VERIFY(l.names.contains(QStringLiteral("Connected")));
        QTRY_VERIFY(l.names.contains(QStringLiteral("DeviceName")));
    }

    void activeWindowReportsDriveTheProfileEngine()
    {
        ProfileEngine engine;
        engine.setStorePath(QDir(QDir::tempPath()).filePath(QStringLiteral("ksm-test-%1.json").arg(QCoreApplication::applicationPid())));
        Profile p; p.id = QStringLiteral("blender"); p.name = QStringLiteral("Blender");
        p.appIds = {QStringLiteral("org.blender.Blender")};
        QVERIFY(engine.setProfiles(ProfileSet{{p}, {}}));
        dbus->setProfileEngine(&engine);

        PropertiesListener l;
        QVERIFY(QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"),
                QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                &l, SLOT(onChanged(QString, QVariantMap, QStringList))));

        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("ActiveProfile").toString(), QString());
        QDBusReply<void> r = i.call(QStringLiteral("ActiveWindowChanged"), QStringLiteral("org.blender.Blender"),
                                    QStringLiteral("blender"), QStringLiteral("Blender"));
        QVERIFY(r.isValid());
        QCOMPARE(engine.activeProfileId(), QStringLiteral("blender"));
        QCOMPARE(i.property("ActiveWindow").toStringList(),
                 (QStringList{QStringLiteral("org.blender.Blender"), QStringLiteral("blender"), QStringLiteral("Blender")}));
        QTRY_VERIFY(l.names.contains(QStringLiteral("ActiveWindow")));
        QCOMPARE(i.property("ActiveProfile").toString(), QStringLiteral("blender"));
        QTRY_VERIFY(l.names.contains(QStringLiteral("ActiveProfile")));

        i.call(QStringLiteral("ActiveWindowChanged"), QStringLiteral("other"), QString(), QString());
        QCOMPARE(i.property("ActiveProfile").toString(), QString());
        QFile::remove(QDir(QDir::tempPath()).filePath(QStringLiteral("ksm-test-%1.json").arg(QCoreApplication::applicationPid())));
    }

    void activeWindowCallWithoutEngineIsHarmless()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QDBusReply<void> r = i.call(QStringLiteral("ActiveWindowChanged"), QStringLiteral("x"), QString(), QString());
        QVERIFY(r.isValid());
        QCOMPARE(i.property("ActiveProfile").toString(), QString());
    }

    void reconnectMethodIsCallable()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        core->start();
        QTRY_VERIFY(core->isConnected());
        QDBusReply<void> r = i.call(QStringLiteral("Reconnect"));
        QVERIFY(r.isValid());
        QTRY_VERIFY(core->isConnected());
    }

    void secondRegistrationOfTheSameServiceFails()
    {
        DaemonDBus other(core);
        QVERIFY(!other.registerOn(QDBusConnection::sessionBus(), service));
    }


    // ---- SuspendProfiles: lets the KCM save the user's own settings without a profile's values leaking in ----
    void suspendProfilesReplyComesAfterTheBaseIsBack()
    {
        ProfileRig rig;
        rig.engine.setStorePath(rig.dir.filePath(QStringLiteral("p.json")));
        Profile p; p.id = QStringLiteral("p"); p.name = p.id; p.appIds = {QStringLiteral("app")};
        p.motion.sensitivity = 2.5;
        QVERIFY(rig.engine.setProfiles(ProfileSet{{p}, {}}));
        rig.applier = std::make_unique<ProfileApplier>(core, &rig.engine);
        dbus->setProfileEngine(&rig.engine);
        dbus->setProfileApplier(rig.applier.get());
        core->start();
        QTRY_VERIFY(core->hasDevice());
        rig.engine.setActiveWindow({QStringLiteral("app"), QStringLiteral("app"), QStringLiteral("t")});
        QTRY_COMPARE(server.config.sens, 2.5f);
        QTRY_VERIFY(rig.applier->isIdle());

        server.replyDelayMs = 150; // spacenavd is slow: a reply sent too early would be seen
        // Called from another process, as the KCM does (Qt short-cuts in-process calls, ignoring delayed replies).
        const QString qdbus = QStandardPaths::findExecutable(QStringLiteral("qdbus6"));
        if (qdbus.isEmpty()) QSKIP("qdbus6 not installed");
        auto call = [&](const QString &arg) {
            auto *proc = new QProcess(this);
            proc->start(qdbus, {service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon.SuspendProfiles"), arg});
            return proc;
        };
        QProcess *suspend = call(QStringLiteral("true"));
        QSignalSpy done(suspend, &QProcess::finished);
        QVERIFY(done.wait(5000));
        QCOMPARE(suspend->readAllStandardOutput().trimmed(), QByteArray("true"));
        QCOMPARE(server.config.sens, 1.0f); // by the time the caller hears back, the base is live...
        QVERIFY(rig.applier->isIdle());     // ...and spacenavd has confirmed every write
        delete suspend;

        QProcess *resume = call(QStringLiteral("false"));
        QSignalSpy done2(resume, &QProcess::finished);
        QVERIFY(done2.wait(5000));
        QTRY_COMPARE(server.config.sens, 2.5f);
        delete resume;
    }

    void suspensionEndsByItselfIfTheCallerNeverResumes()
    {
        ProfileRig rig;
        rig.engine.setStorePath(rig.dir.filePath(QStringLiteral("p.json")));
        Profile p; p.id = QStringLiteral("p"); p.name = p.id; p.appIds = {QStringLiteral("app")};
        p.motion.sensitivity = 2.5;
        QVERIFY(rig.engine.setProfiles(ProfileSet{{p}, {}}));
        rig.applier = std::make_unique<ProfileApplier>(core, &rig.engine);
        dbus->setProfileApplier(rig.applier.get());
        dbus->setSuspendTimeout(300); // the KCM may crash mid-save; profiles must come back
        core->start();
        QTRY_VERIFY(core->hasDevice());
        rig.engine.setActiveWindow({QStringLiteral("app"), QStringLiteral("app"), QStringLiteral("t")});
        QTRY_COMPARE(server.config.sens, 2.5f);
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        i.asyncCall(QStringLiteral("SuspendProfiles"), true);
        QTRY_COMPARE(server.config.sens, 1.0f);
        QTRY_COMPARE(server.config.sens, 2.5f); // timed out: the profile is back
    }

    // ---- the web bridge ----
    void withoutABridgeServiceTheBridgeIsUnavailableNotBroken()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("BridgeState").toString(), QStringLiteral("unavailable"));
        QCOMPARE(i.property("BridgeEnabled").toBool(), false);
        QVERIFY(i.setProperty("BridgeEnabled", true)); // accepted and ignored
        QCOMPARE(i.property("BridgeEnabled").toBool(), false);
        QVERIFY(i.property("BridgeAllowedOrigins").toStringList().isEmpty());
    }

    void withoutAJoystickManagerTheJoystickIsUnavailableNotBroken()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("JoystickAvailable").toBool(), false);
        QCOMPARE(i.property("JoystickAllowed").toBool(), false);
        QCOMPARE(i.property("JoystickActive").toBool(), false);
        QVERIFY(i.property("JoystickError").toString().isEmpty());
        QVERIFY(i.setProperty("JoystickAllowed", true)); // accepted and ignored
        QCOMPARE(i.property("JoystickAllowed").toBool(), false);
        QDBusReply<bool> r = i.call(QStringLiteral("SetJoystickIdentity"), QStringLiteral("X"), 1, 2, 3);
        QVERIFY(r.isValid());
        QVERIFY(!r.value());
    }

    void theJoystickIsControlledOverDBus()
    {
        QTemporaryDir dir;
        ProfileEngine engine;
        engine.setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        FakeJoystick joy;
        JoystickManager manager(core, &engine, &joy);
        manager.setSettingsPath(dir.filePath(QStringLiteral("joystick.json")));
        manager.load();
        dbus->setJoystickManager(&manager);

        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("JoystickAvailable").toBool(), true);
        QCOMPARE(i.property("JoystickAllowed").toBool(), true);
        QCOMPARE(i.property("JoystickActive").toBool(), false);
        QCOMPARE(i.property("JoystickName").toString(), JoystickIdentity().name);
        QCOMPARE(i.property("JoystickVendor").toInt(), 0x046d);
        QCOMPARE(i.property("JoystickProduct").toInt(), 0xc214);
        QCOMPARE(i.property("JoystickButtons").toInt(), 12);

        PropertiesListener listener;
        QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.freedesktop.DBus.Properties"),
                                              QStringLiteral("PropertiesChanged"), &listener, SLOT(onChanged(QString, QVariantMap, QStringList)));

        QDBusReply<bool> ok = i.call(QStringLiteral("SetJoystickIdentity"), QStringLiteral("My Stick"), 0x044f, 0xb10a, 20);
        QVERIFY(ok.isValid());
        QVERIFY(ok.value());
        QCOMPARE(i.property("JoystickName").toString(), QStringLiteral("My Stick"));
        QCOMPARE(i.property("JoystickVendor").toInt(), 0x044f);
        QCOMPARE(i.property("JoystickProduct").toInt(), 0xb10a);
        QCOMPARE(i.property("JoystickButtons").toInt(), 20);
        QCOMPARE(joy.identity.vendor, quint16(0x044f)); // and the device got it
        QTRY_VERIFY(listener.names.contains(QStringLiteral("JoystickName")));

        // out of range: refused, nothing changes
        for (const QList<int> &bad : {QList<int>{-1, 2, 3}, QList<int>{0x10000, 2, 3}, QList<int>{1, -2, 3}, QList<int>{1, 0x10000, 3}, QList<int>{1, 2, 0}, QList<int>{1, 2, 33}}) {
            QDBusReply<bool> r = i.call(QStringLiteral("SetJoystickIdentity"), QStringLiteral("Bad"), bad[0], bad[1], bad[2]);
            QVERIFY(r.isValid());
            QVERIFY2(!r.value(), qPrintable(QStringLiteral("%1 %2 %3").arg(bad[0]).arg(bad[1]).arg(bad[2])));
        }
        QCOMPARE(i.property("JoystickName").toString(), QStringLiteral("My Stick"));
        QCOMPARE(i.property("JoystickButtons").toInt(), 20);
        // the edges of the ranges are fine
        QDBusReply<bool> edge = i.call(QStringLiteral("SetJoystickIdentity"), QStringLiteral("Edge"), 0, 0xffff, 32);
        QVERIFY(edge.value());
        QDBusReply<bool> edge2 = i.call(QStringLiteral("SetJoystickIdentity"), QStringLiteral("Edge"), 0xffff, 0, 1);
        QVERIFY(edge2.value());

        QVERIFY(i.setProperty("JoystickAllowed", false));
        QCOMPARE(i.property("JoystickAllowed").toBool(), false);
        QTRY_VERIFY(listener.names.contains(QStringLiteral("JoystickAllowed")));
        QVERIFY(!i.setProperty("JoystickName", QStringLiteral("nope")) || i.property("JoystickName").toString() == QStringLiteral("Edge")); // read-only
        dbus->setJoystickManager(nullptr);
    }

    void theJoysticksActiveStateAndErrorAreReported()
    {
        QTemporaryDir dir;
        ProfileEngine engine;
        engine.setStorePath(dir.filePath(QStringLiteral("profiles.json")));
        Profile p;
        p.id = QStringLiteral("x4");
        p.name = QStringLiteral("x4");
        p.appIds = {QStringLiteral("x4")};
        p.joystick.enabled = true;
        ProfileSet set;
        set.profiles = {p};
        QVERIFY(engine.setProfiles(set));
        FakeJoystick joy;
        JoystickManager manager(core, &engine, &joy);
        manager.setSettingsPath(dir.filePath(QStringLiteral("joystick.json")));
        manager.load();
        dbus->setJoystickManager(&manager);
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        PropertiesListener listener;
        QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.freedesktop.DBus.Properties"),
                                              QStringLiteral("PropertiesChanged"), &listener, SLOT(onChanged(QString, QVariantMap, QStringList)));
        engine.setActiveWindow({QStringLiteral("x4"), QString(), QString()});
        QCOMPARE(i.property("JoystickActive").toBool(), true);
        engine.setActiveWindow({QStringLiteral("other"), QString(), QString()});
        QCOMPARE(i.property("JoystickActive").toBool(), false);
        joy.ok = false;
        engine.setActiveWindow({QStringLiteral("x4"), QString(), QString()});
        QCOMPARE(i.property("JoystickError").toString(), joy.why);
        QTRY_VERIFY(listener.names.contains(QStringLiteral("JoystickError")));
        dbus->setJoystickManager(nullptr);
    }

    void theBridgeIsControlledOverDBus()
    {
        QTemporaryDir dir;
        BridgeService bridge(core);
        bridge.setSettingsPath(dir.filePath(QStringLiteral("bridge.json")));
        bridge.setCertificateDir(dir.filePath(QStringLiteral("certs")));
        bridge.setListenAddress(QHostAddress::LocalHost, 0);
        bridge.load();
        dbus->setBridgeService(&bridge);

        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("BridgeState").toString(), QStringLiteral("off"));
        QCOMPARE(i.property("BridgeEnabled").toBool(), false);
        QCOMPARE(i.property("BridgeAllowedOrigins").toStringList(), BridgeService::defaultOrigins());
        QCOMPARE(i.property("BridgeAllowedClients").toStringList(), BridgeService::defaultClients());

        PropertiesListener listener;
        QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.freedesktop.DBus.Properties"),
                                              QStringLiteral("PropertiesChanged"), &listener, SLOT(onChanged(QString, QVariantMap, QStringList)));
        QVERIFY(i.setProperty("BridgeEnabled", true));
        QTRY_COMPARE(i.property("BridgeState").toString(), QStringLiteral("listening"));
        QVERIFY(i.property("BridgeUrl").toString().startsWith(QStringLiteral("https://")));
        QVERIFY(i.property("BridgeError").toString().isEmpty());
        QTRY_VERIFY(listener.names.contains(QStringLiteral("BridgeState")));
        QVERIFY(listener.names.contains(QStringLiteral("BridgeEnabled")));

        QVERIFY(i.setProperty("BridgeAllowedOrigins", QStringList{QStringLiteral("https://my.cad.example"), QStringLiteral("*")}));
        QCOMPARE(i.property("BridgeAllowedOrigins").toStringList(), QStringList{QStringLiteral("https://my.cad.example")}); // cleaned
        QVERIFY(i.setProperty("BridgeAllowedClients", QStringList{QStringLiteral("My CAD")}));
        QCOMPARE(i.property("BridgeAllowedClients").toStringList(), QStringList{QStringLiteral("My CAD")});

        QDBusReply<void> reset = i.call(QStringLiteral("ResetBridgeAllowed"));
        QVERIFY(reset.isValid());
        QCOMPARE(i.property("BridgeAllowedOrigins").toStringList(), BridgeService::defaultOrigins());

        QVERIFY(i.setProperty("BridgeEnabled", false));
        QTRY_COMPARE(i.property("BridgeState").toString(), QStringLiteral("off"));
        dbus->setBridgeService(nullptr);
    }

    void theBridgesSpeedsAreAdjustableOverDBus()
    {
        QTemporaryDir dir;
        BridgeService bridge(core);
        bridge.setSettingsPath(dir.filePath(QStringLiteral("bridge.json")));
        bridge.setCertificateDir(dir.filePath(QStringLiteral("certs")));
        bridge.setListenAddress(QHostAddress::LocalHost, 0);
        bridge.load();
        dbus->setBridgeService(&bridge);
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("BridgePanSpeed").toDouble(), 1.0);
        QCOMPARE(i.property("BridgeTurnSpeed").toDouble(), 1.0);
        QCOMPARE(i.property("BridgeZoomSpeed").toDouble(), 1.0);
        PropertiesListener listener;
        QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.freedesktop.DBus.Properties"),
                                              QStringLiteral("PropertiesChanged"), &listener, SLOT(onChanged(QString, QVariantMap, QStringList)));
        QVERIFY(i.setProperty("BridgePanSpeed", 0.5));
        QVERIFY(i.setProperty("BridgeTurnSpeed", 2.0));
        QVERIFY(i.setProperty("BridgeZoomSpeed", 1000.0));
        QCOMPARE(i.property("BridgePanSpeed").toDouble(), 0.5);
        QCOMPARE(i.property("BridgeTurnSpeed").toDouble(), 2.0);
        QCOMPARE(i.property("BridgeZoomSpeed").toDouble(), BridgeService::maxFeel()); // limited
        QCOMPARE(bridge.feel().pan, 0.5);
        QTRY_VERIFY(listener.names.contains(QStringLiteral("BridgePanSpeed")));
        dbus->setBridgeService(nullptr);
    }

    void theBridgeResponseIsSetOverDBusAndLimited()
    {
        QTemporaryDir dir;
        BridgeService bridge(core);
        bridge.setSettingsPath(dir.filePath(QStringLiteral("bridge.json")));
        bridge.setCertificateDir(dir.filePath(QStringLiteral("certs")));
        bridge.setListenAddress(QHostAddress::LocalHost, 0);
        bridge.load();
        dbus->setBridgeService(&bridge);
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("BridgeDeadZone").toDouble(), 0.0);
        QCOMPARE(i.property("BridgeCurve").toDouble(), 1.0);
        QVERIFY(i.setProperty("BridgeDeadZone", 15.0));
        QVERIFY(i.setProperty("BridgeCurve", 1.7));
        QCOMPARE(i.property("BridgeDeadZone").toDouble(), 15.0);
        QCOMPARE(i.property("BridgeCurve").toDouble(), 1.7);
        QCOMPARE(bridge.baseResponse().deadZone, 15.0);
        QVERIFY(i.setProperty("BridgeCurve", 1000.0));
        QCOMPARE(i.property("BridgeCurve").toDouble(), ViewMath::maxCurve()); // limited
        dbus->setBridgeService(nullptr);
    }

    void buttonBindingsAreSetAndClearedOverDBus()
    {
        QTemporaryDir dir;
        BridgeService bridge(core);
        bridge.setSettingsPath(dir.filePath(QStringLiteral("bridge.json")));
        bridge.setCertificateDir(dir.filePath(QStringLiteral("certs")));
        bridge.setListenAddress(QHostAddress::LocalHost, 0);
        bridge.load();
        dbus->setBridgeService(&bridge);
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("BridgeButtonBindings").toString(), QStringLiteral("{}"));
        QCOMPARE(i.property("BridgeCommands").toString(), QStringLiteral("{}"));
        PropertiesListener listener;
        QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.freedesktop.DBus.Properties"),
                                              QStringLiteral("PropertiesChanged"), &listener, SLOT(onChanged(QString, QVariantMap, QStringList)));

        QDBusReply<bool> ok = i.call(QStringLiteral("SetButtonBinding"), QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0, QStringLiteral("Part Studio"), QStringLiteral("extrude"));
        QVERIFY(ok.isValid() && ok.value());
        QCOMPARE(bridge.buttonBindings().get(QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0)->baseId, QStringLiteral("extrude"));
        const QJsonObject shown = QJsonDocument::fromJson(i.property("BridgeButtonBindings").toString().toUtf8()).object();
        QCOMPARE(shown.value(QStringLiteral("Onshape")).toObject().value(QStringLiteral("Part Studio")).toObject().value(QStringLiteral("0")).toObject().value(QStringLiteral("id")).toString(), QStringLiteral("extrude"));
        QTRY_VERIFY(listener.names.contains(QStringLiteral("BridgeButtonBindings")));

        QDBusReply<bool> bad = i.call(QStringLiteral("SetButtonBinding"), QString(), QStringLiteral("x"), 0, QStringLiteral("x"), QStringLiteral("y"));
        QVERIFY(bad.isValid() && !bad.value()); // refused, and said so
        QDBusReply<bool> cleared = i.call(QStringLiteral("ClearButtonBinding"), QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0);
        QVERIFY(cleared.isValid() && cleared.value());
        QVERIFY(bridge.buttonBindings().isEmpty());
        QDBusReply<bool> again = i.call(QStringLiteral("ClearButtonBinding"), QStringLiteral("Onshape"), QStringLiteral("Part Studio"), 0);
        QVERIFY(again.isValid() && !again.value());
        dbus->setBridgeService(nullptr);
    }

    void suggestedButtonsCanBeListedAndAppliedOverDBus()
    {
        QTemporaryDir dir;
        BridgeService bridge(core);
        bridge.setSettingsPath(dir.filePath(QStringLiteral("bridge.json")));
        bridge.setCertificateDir(dir.filePath(QStringLiteral("certs")));
        bridge.setListenAddress(QHostAddress::LocalHost, 0);
        bridge.load();
        dbus->setBridgeService(&bridge);
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("BridgeSuggestedApps").toStringList(), QStringList{QStringLiteral("Onshape")});
        QDBusReply<bool> none = i.call(QStringLiteral("UseSuggestedButtons"), QStringLiteral("Onshape")); // its commands were never seen
        QVERIFY(none.isValid() && !none.value());
        dbus->setBridgeService(nullptr);
    }

    void buttonActionsAreSetAndClearedOverDBus()
    {
        QTemporaryDir dir;
        NullSender sender;
        ActionEngine actions(core, &sender);
        actions.setSettingsPath(dir.filePath(QStringLiteral("actions.json")));
        dbus->setActionEngine(&actions);
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("ButtonActions").toString(), QStringLiteral("{}"));
        QVERIFY(i.property("ActionsAvailable").toBool());
        PropertiesListener listener;
        QDBusConnection::sessionBus().connect(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.freedesktop.DBus.Properties"),
                                              QStringLiteral("PropertiesChanged"), &listener, SLOT(onChanged(QString, QVariantMap, QStringList)));

        QDBusReply<bool> ok = i.call(QStringLiteral("SetButtonAction"), 1, QStringLiteral("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"z\"]}"));
        QVERIFY(ok.isValid() && ok.value());
        QVERIFY(actions.bindings().get(1).has_value());
        const QJsonObject shown = QJsonDocument::fromJson(i.property("ButtonActions").toString().toUtf8()).object();
        QCOMPARE(shown.value(QStringLiteral("1")).toObject().value(QStringLiteral("type")).toString(), QStringLiteral("keys"));
        QTRY_VERIFY(listener.names.contains(QStringLiteral("ButtonActions")));

        QDBusReply<bool> same = i.call(QStringLiteral("SetButtonAction"), 1, QStringLiteral("{\"type\":\"keys\",\"keys\":[\"ctrl\",\"z\"]}"));
        QVERIFY(same.isValid() && !same.value()); // nothing changed
        QDBusReply<bool> bad = i.call(QStringLiteral("SetButtonAction"), 2, QStringLiteral("{\"type\":\"keys\",\"keys\":[\"banana\"]}"));
        QVERIFY(bad.isValid() && !bad.value());
        QDBusReply<bool> notJson = i.call(QStringLiteral("SetButtonAction"), 2, QStringLiteral("this is not json"));
        QVERIFY(notJson.isValid() && !notJson.value());
        QDBusReply<bool> badButton = i.call(QStringLiteral("SetButtonAction"), -3, QStringLiteral("{\"type\":\"click\",\"button\":\"left\"}"));
        QVERIFY(badButton.isValid() && !badButton.value());
        QCOMPARE(QJsonDocument::fromJson(i.property("ButtonActions").toString().toUtf8()).object().keys(), QStringList{QStringLiteral("1")});

        QDBusReply<bool> cleared = i.call(QStringLiteral("ClearButtonAction"), 1);
        QVERIFY(cleared.isValid() && cleared.value());
        QVERIFY(actions.bindings().isEmpty());
        QDBusReply<bool> again = i.call(QStringLiteral("ClearButtonAction"), 1);
        QVERIFY(again.isValid() && !again.value());
        dbus->setActionEngine(nullptr);
    }

    void withoutAnActionEngineTheActionCallsSayNo()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QCOMPARE(i.property("ButtonActions").toString(), QStringLiteral("{}"));
        QCOMPARE(i.property("ActionsError").toString(), QString());
        QVERIFY(!i.property("ActionsAvailable").toBool());
        QDBusReply<bool> r = i.call(QStringLiteral("SetButtonAction"), 0, QStringLiteral("{\"type\":\"click\",\"button\":\"left\"}"));
        QVERIFY(r.isValid() && !r.value());
    }

    void withoutABridgeTheButtonCallsSayNo()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QDBusReply<bool> r = i.call(QStringLiteral("SetButtonBinding"), QStringLiteral("A"), QStringLiteral("B"), 0, QStringLiteral("C"), QStringLiteral("D"));
        QVERIFY(r.isValid() && !r.value());
        QCOMPARE(i.property("BridgeCommands").toString(), QStringLiteral("{}"));
        QVERIFY(i.property("BridgeSuggestedApps").toStringList().isEmpty());
        QDBusReply<bool> s = i.call(QStringLiteral("UseSuggestedButtons"), QStringLiteral("Onshape"));
        QVERIFY(s.isValid() && !s.value());
    }

    void aBridgeThatCannotStartSaysWhy()
    {
        QTemporaryDir dir;
        BridgeService bridge(core);
        bridge.setSettingsPath(dir.filePath(QStringLiteral("bridge.json")));
        bridge.setCertificateDir(dir.filePath(QStringLiteral("certs")));
        bridge.setListenAddress(QHostAddress::LocalHost, 0);
        bridge.load();
        dbus->setBridgeService(&bridge);
        qputenv("KSPACEMOUSE_OPENSSL", "/nonexistent/openssl");
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QVERIFY(i.setProperty("BridgeEnabled", true));
        qunsetenv("KSPACEMOUSE_OPENSSL");
        QCOMPARE(i.property("BridgeState").toString(), QStringLiteral("failed"));
        QVERIFY(i.property("BridgeError").toString().contains(QStringLiteral("openssl")));
        dbus->setBridgeService(nullptr);
    }

    void suspendProfilesWithoutAnApplierSaysSo()
    {
        QDBusInterface i(service, QStringLiteral("/KSpaceMouse"), QStringLiteral("org.kde.kspacemouse.Daemon"));
        QDBusPendingReply<bool> reply = i.asyncCall(QStringLiteral("SuspendProfiles"), true);
        QDBusPendingCallWatcher w(reply);
        QSignalSpy done(&w, &QDBusPendingCallWatcher::finished);
        QVERIFY(done.wait(2000));
        QVERIFY(!reply.isError());
        QVERIFY(!reply.value()); // nothing to suspend
    }
};

QTEST_GUILESS_MAIN(TstDaemonDBus)
#include "tst_daemondbus.moc"
