// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
// The identity and button numbering (pure), then the real uinput joystick: it is created under a unique name and its
// events are read back from its own event node. Those tests skip without write access to /dev/uinput (as in CI) or
// when the new node cannot be opened for reading (udev has not given the user access).
#include "fakejoystick.h"
#include "uinputjoystick.h"

#include <QDir>
#include <QFile>
#include <QTest>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <vector>

namespace {

/// The evdev node of the device called \a name, found through sysfs, or an empty string.
QString nodeNamed(const QString &name)
{
    const QDir dir(QStringLiteral("/sys/class/input"));
    for (const QString &entry : dir.entryList({QStringLiteral("event*")})) {
        QFile f(dir.filePath(entry + QStringLiteral("/device/name")));
        if (f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).trimmed() == name)
            return QStringLiteral("/dev/input/") + entry;
    }
    return {};
}

/// An open evdev node. Opens it, retrying while udev is still setting the node's permissions.
struct Node {
    int fd = -1;
    bool open(const QString &name)
    {
        for (int i = 0; i < 100 && fd < 0; ++i) {
            const QString path = nodeNamed(name);
            if (!path.isEmpty())
                fd = ::open(qPrintable(path), O_RDONLY | O_NONBLOCK);
            if (fd < 0)
                QTest::qWait(30);
        }
        return fd >= 0;
    }
    ~Node()
    {
        if (fd >= 0) ::close(fd);
    }
    /// Everything that arrives within \a ms, as (type, code, value), without the SYN_REPORTs.
    std::vector<input_event> read(int ms = 200)
    {
        std::vector<input_event> out;
        pollfd p{fd, POLLIN, 0};
        while (::poll(&p, 1, ms) > 0) {
            input_event ev;
            if (::read(fd, &ev, sizeof(ev)) != sizeof(ev)) break;
            out.push_back(ev);
            ms = 50;
        }
        return out;
    }
    void drain() { read(50); }
};

QList<std::array<int, 3>> triples(const std::vector<input_event> &evs)
{
    QList<std::array<int, 3>> out;
    for (const input_event &e : evs)
        out.append({e.type, e.code, e.value});
    return out;
}
using T = std::array<int, 3>;

QString uniqueName()
{
    return QStringLiteral("kspacemouse-test-%1").arg(::getpid());
}

bool testBit(const unsigned char *bits, int bit)
{
    return bits[bit / 8] & (1 << (bit % 8));
}

} // namespace

class TstJoystickSender : public QObject
{
    Q_OBJECT
    JoystickIdentity testIdentity() const
    {
        JoystickIdentity id;
        id.name = uniqueName();
        return id;
    }
private Q_SLOTS:
    void theDefaultIdentityIsAJoystickSdlKnows()
    {
        const JoystickIdentity id;
        QCOMPARE(id.vendor, quint16(0x046d));
        QCOMPARE(id.product, quint16(0xc214));
        QVERIFY(id.name.contains(QStringLiteral("Attack 3")));
    }

    void aSanitizedIdentityHasANameAndRangedButtons()
    {
        JoystickIdentity id;
        id.name = QStringLiteral("   ");
        id.buttons = 0;
        QCOMPARE(id.sanitized().name, JoystickIdentity().name);
        QCOMPARE(id.sanitized().buttons, 1);
        id.buttons = 500;
        QCOMPARE(id.sanitized().buttons, JoystickIdentity::MaxButtons);
        id.name = QStringLiteral("  Stick  ");
        QCOMPARE(id.sanitized().name, QStringLiteral("Stick"));
    }

    void aLongNameIsCutToWhatUinputHolds()
    {
        JoystickIdentity id;
        id.name = QString(200, QLatin1Char('x'));
        QCOMPARE(id.sanitized().name.toUtf8().size(), JoystickIdentity::MaxNameBytes);
        id.name = QString(60, QChar(0x00e9)); // 2 bytes each: 120 bytes, cut on a character boundary
        const QString cut = id.sanitized().name;
        QVERIFY(cut.toUtf8().size() <= JoystickIdentity::MaxNameBytes);
        QCOMPARE(cut, QString(cut.size(), QChar(0x00e9)));
        QCOMPARE(cut.size(), 39);
    }

    void aNameInRangeIsKept()
    {
        JoystickIdentity id;
        id.name = QString(JoystickIdentity::MaxNameBytes, QLatin1Char('x'));
        QCOMPARE(id.sanitized().name, id.name);
        QCOMPARE(JoystickIdentity().sanitized(), JoystickIdentity());
    }

    void buttonCodesFollowTheJoystickRange_data()
    {
        QTest::addColumn<int>("index");
        QTest::addColumn<int>("code");
        QTest::newRow("0 is BTN_TRIGGER") << 0 << int(BTN_TRIGGER);
        QTest::newRow("1 is BTN_THUMB") << 1 << int(BTN_THUMB);
        QTest::newRow("6 is BTN_BASE (the inputmangler mapping's BTN_0)") << 6 << int(BTN_BASE);
        QTest::newRow("7 is BTN_BASE2") << 7 << int(BTN_BASE2);
        QTest::newRow("15 is BTN_DEAD") << 15 << int(BTN_DEAD);
        QTest::newRow("16 is the first trigger-happy") << 16 << int(BTN_TRIGGER_HAPPY1);
        QTest::newRow("31 is the last") << 31 << int(BTN_TRIGGER_HAPPY1 + 15);
        QTest::newRow("-1") << -1 << -1;
        QTest::newRow("32") << 32 << -1;
    }
    void buttonCodesFollowTheJoystickRange()
    {
        QFETCH(int, index);
        QFETCH(int, code);
        QCOMPARE(joystickButtonCode(index), code);
    }

    void theFakeRecordsWhatItIsAsked()
    {
        FakeJoystick f;
        f.setAxes(Joystick::Axes{1, 2, 3, 4, 5, 6});
        f.setButton(2, true);
        f.setButton(3, true);
        f.setButton(2, false);
        QCOMPARE(f.axes, (Joystick::Axes{1, 2, 3, 4, 5, 6}));
        QCOMPARE(f.held, QList<int>{3});
        f.reset();
        QCOMPARE(f.axes, Joystick::Axes{});
        QVERIFY(f.held.isEmpty());
        QCOMPARE(f.calls.size(), 5);
        f.ok = false;
        QVERIFY(!f.available());
        QVERIFY(!f.error().isEmpty());
    }

    // --- the real device -------------------------------------------------------------------------------------------

    void withoutAccessItReportsWhy()
    {
        if (::access("/dev/uinput", W_OK) == 0) QSKIP("/dev/uinput is writable here");
        UInputJoystick j(testIdentity());
        QVERIFY(!j.available());
        QVERIFY(j.error().contains(QStringLiteral("/dev/uinput")));
        j.setAxes(Joystick::Axes{1, 1, 1, 1, 1, 1}); // must not crash
        j.setButton(0, true);
        j.reset();
    }

    void theDeviceAppearsWithItsIdentityAndCapabilities()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        JoystickIdentity id = testIdentity();
        id.vendor = 0x1234;
        id.product = 0x5678;
        id.version = 0x0042;
        id.buttons = 10;
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        Node n;
        if (!n.open(id.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");

        input_id got{};
        QVERIFY(ioctl(n.fd, EVIOCGID, &got) >= 0);
        QCOMPARE(int(got.bustype), int(BUS_USB));
        QCOMPARE(int(got.vendor), 0x1234);
        QCOMPARE(int(got.product), 0x5678);
        QCOMPARE(int(got.version), 0x0042);

        const int axes[] = {ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ};
        for (int a : axes) {
            input_absinfo info{};
            QVERIFY(ioctl(n.fd, EVIOCGABS(a), &info) >= 0);
            QCOMPARE(info.minimum, -350);
            QCOMPARE(info.maximum, 350);
            QCOMPARE(info.flat, 5);
            QCOMPARE(info.fuzz, 0);
            QCOMPARE(info.value, 0);
        }

        unsigned char types[(EV_MAX + 8) / 8] = {};
        QVERIFY(ioctl(n.fd, EVIOCGBIT(0, sizeof(types)), types) >= 0);
        QVERIFY(testBit(types, EV_ABS));
        QVERIFY(testBit(types, EV_KEY));
        QVERIFY(!testBit(types, EV_REL)); // a relative device is what the game wrongly takes the real puck for

        unsigned char abs[(ABS_MAX + 8) / 8] = {};
        QVERIFY(ioctl(n.fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs) >= 0);
        for (int a = 0; a <= ABS_MAX; ++a) {
            const bool wanted = std::find(std::begin(axes), std::end(axes), a) != std::end(axes);
            QCOMPARE(testBit(abs, a), wanted);
        }

        unsigned char keys[(KEY_MAX + 8) / 8] = {};
        QVERIFY(ioctl(n.fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0);
        for (int i = 0; i < 32; ++i)
            QCOMPARE(testBit(keys, joystickButtonCode(i)), i < 10);
        QVERIFY(!testBit(keys, KEY_A)); // not a keyboard
        QVERIFY(!testBit(keys, BTN_LEFT)); // not a mouse
    }

    void onlyChangedAxesBecomeEventsInOneReport()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        Node n;
        if (!n.open(id.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");
        n.drain();

        j.setAxes(Joystick::Axes{100, 0, -200, 0, 0, 350});
        QCOMPARE(triples(n.read()), (QList<T>{{EV_ABS, ABS_X, 100}, {EV_ABS, ABS_Z, -200}, {EV_ABS, ABS_RZ, 350}, {EV_SYN, SYN_REPORT, 0}}));

        j.setAxes(Joystick::Axes{100, 0, -200, 0, 0, 350}); // the same again: nothing
        QVERIFY(n.read(100).empty());

        j.setAxes(Joystick::Axes{100, 7, -200, 0, 0, 350});
        QCOMPARE(triples(n.read()), (QList<T>{{EV_ABS, ABS_Y, 7}, {EV_SYN, SYN_REPORT, 0}}));
    }

    void valuesPastTheRangeAreClamped()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        Node n;
        if (!n.open(id.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");
        n.drain();
        j.setAxes(Joystick::Axes{9999, -9999, 0, 0, 0, 0});
        QCOMPARE(triples(n.read()), (QList<T>{{EV_ABS, ABS_X, 350}, {EV_ABS, ABS_Y, -350}, {EV_SYN, SYN_REPORT, 0}}));
    }

    void buttonsPressAndReleaseOnTheirCodes()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        JoystickIdentity id = testIdentity();
        id.buttons = 8;
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        Node n;
        if (!n.open(id.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");
        n.drain();

        j.setButton(6, true);
        QCOMPARE(triples(n.read()), (QList<T>{{EV_KEY, BTN_BASE, 1}, {EV_SYN, SYN_REPORT, 0}}));
        j.setButton(6, true); // already held
        QVERIFY(n.read(100).empty());
        j.setButton(6, false);
        QCOMPARE(triples(n.read()), (QList<T>{{EV_KEY, BTN_BASE, 0}, {EV_SYN, SYN_REPORT, 0}}));
        j.setButton(6, false); // already up
        QVERIFY(n.read(100).empty());
        j.setButton(8, true);  // the device has 8 buttons: 0..7
        j.setButton(-1, true);
        QVERIFY(n.read(100).empty());
    }

    void resetReleasesEverythingThatIsHeld()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        Node n;
        if (!n.open(id.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");
        j.setAxes(Joystick::Axes{0, 50, 0, 0, -60, 0});
        j.setButton(0, true);
        j.setButton(7, true);
        n.drain();

        j.reset();
        QCOMPARE(triples(n.read()),
                 (QList<T>{{EV_ABS, ABS_Y, 0}, {EV_ABS, ABS_RY, 0}, {EV_KEY, BTN_TRIGGER, 0}, {EV_KEY, BTN_BASE2, 0}, {EV_SYN, SYN_REPORT, 0}}));
        j.reset(); // nothing held now
        QVERIFY(n.read(100).empty());
        j.setAxes(Joystick::Axes{0, 50, 0, 0, 0, 0}); // the state really is zero: this is a change again
        QCOMPARE(triples(n.read()), (QList<T>{{EV_ABS, ABS_Y, 50}, {EV_SYN, SYN_REPORT, 0}}));
    }

    void aButtonCanBePressedAgainAfterReset()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        Node n;
        if (!n.open(id.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");
        j.setButton(0, true);
        j.reset();
        n.drain();
        j.setButton(0, true);
        QCOMPARE(triples(n.read()), (QList<T>{{EV_KEY, BTN_TRIGGER, 1}, {EV_SYN, SYN_REPORT, 0}}));
    }

    void aRecreatedDeviceStartsFromZeroAgain()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        j.setAxes(Joystick::Axes{80, 0, 0, 0, 0, 0});
        j.setButton(1, true);
        j.destroy();
        for (int i = 0; i < 100 && !nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        QVERIFY2(j.available(), qPrintable(j.error()));
        Node n;
        if (!n.open(id.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");
        n.drain();
        j.setAxes(Joystick::Axes{80, 0, 0, 0, 0, 0}); // the new device is at 0, so this is a change
        j.setButton(1, true);
        QCOMPARE(triples(n.read()), (QList<T>{{EV_ABS, ABS_X, 80}, {EV_SYN, SYN_REPORT, 0}, {EV_KEY, BTN_THUMB, 1}, {EV_SYN, SYN_REPORT, 0}}));
    }

    void resetBeforeTheDeviceExistsDoesNotCreateIt()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        j.reset();
        QVERIFY(nodeNamed(id.name).isEmpty());
    }

    void destroyRemovesTheDeviceAndItComesBackOnUse()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        for (int i = 0; i < 100 && nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        QVERIFY(!nodeNamed(id.name).isEmpty());
        j.destroy();
        for (int i = 0; i < 100 && !nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        QVERIFY(nodeNamed(id.name).isEmpty());
        QVERIFY2(j.available(), qPrintable(j.error()));
        for (int i = 0; i < 100 && nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        QVERIFY(!nodeNamed(id.name).isEmpty());
    }

    void aNewIdentityReplacesTheDeviceAndLetsGoOfWhatIsHeld()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        for (int i = 0; i < 100 && nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        QVERIFY(!nodeNamed(id.name).isEmpty());
        j.setAxes(Joystick::Axes{50, 0, 0, 0, 0, 0});
        j.setButton(2, true);

        JoystickIdentity other = id;
        other.name = id.name + QStringLiteral("-new");
        other.vendor = 0x1111;
        other.product = 0x2222;
        j.setIdentity(other);
        for (int i = 0; i < 100 && !nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        QVERIFY(nodeNamed(id.name).isEmpty()); // the old device is gone
        QCOMPARE(j.identity(), other.sanitized());
        QVERIFY2(j.available(), qPrintable(j.error())); // and the next use makes the new one
        Node n;
        if (!n.open(other.name)) QSKIP("the new node cannot be opened by this user (udev permissions)");
        input_id got{};
        QVERIFY(ioctl(n.fd, EVIOCGID, &got) >= 0);
        QCOMPARE(int(got.vendor), 0x1111);
        QCOMPARE(int(got.product), 0x2222);
        n.drain();
        j.setAxes(Joystick::Axes{50, 0, 0, 0, 0, 0}); // the new device starts from zero: this is a change
        QCOMPARE(triples(n.read()), (QList<T>{{EV_ABS, ABS_X, 50}, {EV_SYN, SYN_REPORT, 0}}));
    }

    void anIdentityIsSanitisedWhenItIsTaken()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        UInputJoystick j(testIdentity());
        JoystickIdentity bad = testIdentity();
        bad.name = QStringLiteral("   ");
        bad.buttons = 500;
        j.setIdentity(bad);
        QCOMPARE(j.identity().name, JoystickIdentity().name);
        QCOMPARE(j.identity().buttons, JoystickIdentity::MaxButtons);
    }

    void theSameIdentityChangesNothing()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        QVERIFY2(j.available(), qPrintable(j.error()));
        for (int i = 0; i < 100 && nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        const QString node = nodeNamed(id.name);
        j.setIdentity(id);
        QTest::qWait(150);
        QCOMPARE(nodeNamed(id.name), node); // the very same node: it was not remade
    }

    void aNewIdentityBeforeTheDeviceExistsDoesNotMakeOne()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        JoystickIdentity id = testIdentity();
        UInputJoystick j(id);
        id.name += QStringLiteral("-later");
        j.setIdentity(id);
        QTest::qWait(100);
        QVERIFY(nodeNamed(id.name).isEmpty());
        QVERIFY(nodeNamed(testIdentity().name).isEmpty());
    }

    void theDeviceGoesAwayWithTheObject()
    {
        if (::access("/dev/uinput", W_OK) != 0) QSKIP("no write access to /dev/uinput");
        const JoystickIdentity id = testIdentity();
        {
            UInputJoystick j(id);
            QVERIFY2(j.available(), qPrintable(j.error()));
            for (int i = 0; i < 100 && nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
            QVERIFY(!nodeNamed(id.name).isEmpty());
        }
        for (int i = 0; i < 100 && !nodeNamed(id.name).isEmpty(); ++i) QTest::qWait(30);
        QVERIFY(nodeNamed(id.name).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstJoystickSender)
#include "tst_joysticksender.moc"
