// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// Friendly model names, the USB id text and the kernel's HID version.
#include "deviceinfo.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class TstDeviceInfo : public QObject
{
    Q_OBJECT
    static void writeVersion(const QTemporaryDir &sys, const QString &node, const QByteArray &text)
    {
        QVERIFY(QDir().mkpath(sys.filePath(node + QStringLiteral("/device/id"))));
        QFile f(sys.filePath(node + QStringLiteral("/device/id/version")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }

private Q_SLOTS:
    void knownIdsGetTheirNames()
    {
        QCOMPARE(DeviceInfo::modelName(0x256f, 0xc63a), QStringLiteral("3Dconnexion SpaceMouse Wireless Bluetooth Edition"));
        QCOMPARE(DeviceInfo::modelName(0x256f, 0xc62e), QStringLiteral("3Dconnexion SpaceMouse Wireless"));
        QCOMPARE(DeviceInfo::modelName(0x046d, 0xc626), QStringLiteral("3Dconnexion SpaceNavigator"));
        QCOMPARE(DeviceInfo::modelName(0x256f, 0xc635), QStringLiteral("3Dconnexion SpaceMouse Compact"));
    }

    void theVendorMattersAndUnknownIdsHaveNoName()
    {
        QCOMPARE(DeviceInfo::modelName(0x046d, 0xc63a), QString()); // a real product id under the wrong vendor
        QCOMPARE(DeviceInfo::modelName(0x256f, 0x0001), QString());
        QCOMPARE(DeviceInfo::modelName(0, 0), QString());
    }

    void usbIdIsFourHexDigitsEach()
    {
        QCOMPARE(DeviceInfo::usbIdText(0x256f, 0xc63a), QStringLiteral("256f:c63a"));
        QCOMPARE(DeviceInfo::usbIdText(0x046d, 0x0c62), QStringLiteral("046d:0c62")); // padded
        QCOMPARE(DeviceInfo::usbIdText(0, 0xc63a), QString());
        QCOMPARE(DeviceInfo::usbIdText(0x256f, 0), QString());
    }

    void hidVersionIsReadFromTheInputClass()
    {
        QTemporaryDir sys;
        writeVersion(sys, QStringLiteral("event30"), "0111\n");
        writeVersion(sys, QStringLiteral("event4"), "ab83\n");
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/input/event30"), sys.path()), QStringLiteral("0111"));
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/input/event4"), sys.path()), QStringLiteral("ab83"));
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("event30"), sys.path()), QStringLiteral("0111")); // the node name alone
    }

    void hidVersionIsEmptyWhenItCannotBeRead()
    {
        QTemporaryDir sys;
        writeVersion(sys, QStringLiteral("event30"), "0111\n");
        writeVersion(sys, QStringLiteral("ttyUSB0"), "9999\n"); // present in the class, but not an input event node
        writeVersion(sys, QStringLiteral("event1x"), "9999\n");
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/input/event31"), sys.path()), QString()); // no such node
        QCOMPARE(DeviceInfo::hidVersion(QString(), sys.path()), QString());
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/ttyUSB0"), sys.path()), QString()); // not an input event node
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/input/event30"), sys.filePath(QStringLiteral("nowhere"))), QString());
    }

    void hidVersionWillNotWalkOutOfTheInputClass()
    {
        QTemporaryDir sys;
        writeVersion(sys, QStringLiteral("event1"), "0222\n");
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/input/../event1"), sys.path()), QStringLiteral("0222")); // only the last part counts
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/input/event1/../../x"), sys.path()), QString());
        QCOMPARE(DeviceInfo::hidVersion(QStringLiteral("/dev/input/event1x"), sys.path()), QString());
    }
};

QTEST_APPLESS_MAIN(TstDeviceInfo)
#include "tst_deviceinfo.moc"
