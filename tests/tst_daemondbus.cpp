// SPDX-License-Identifier: GPL-3.0-or-later
#include "daemoncore.h"
#include "daemondbus.h"
#include "fakespnavserver.h"
#include "profileengine.h"

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QDBusInterface>
#include <QDBusReply>
#include <QSignalSpy>
#include <QTest>

using namespace Spnav;

struct PropertiesListener : QObject {
    Q_OBJECT
public:
    QStringList names;
public Q_SLOTS:
    void onChanged(const QString &, const QVariantMap &changed, const QStringList &) { names += changed.keys(); }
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

};

QTEST_GUILESS_MAIN(TstDaemonDBus)
#include "tst_daemondbus.moc"
