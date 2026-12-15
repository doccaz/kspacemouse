// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "uinputjoystick.h"

#include <QObject>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr int AbsCodes[Joystick::AxisCount] = {ABS_X, ABS_Y, ABS_Z, ABS_RX, ABS_RY, ABS_RZ};
constexpr int AbsFlat = 5;
} // namespace

UInputJoystick::UInputJoystick(const JoystickIdentity &identity)
    : m_identity(identity.sanitized())
{
}

UInputJoystick::~UInputJoystick()
{
    destroy();
}

void UInputJoystick::setIdentity(const JoystickIdentity &identity)
{
    const JoystickIdentity clean = identity.sanitized();
    if (clean == m_identity) return;
    reset();
    destroy();
    m_identity = clean;
}

void UInputJoystick::destroy()
{
    if (m_fd >= 0) {
        ioctl(m_fd, UI_DEV_DESTROY);
        ::close(m_fd);
        m_fd = -1;
    }
    m_tried = false;
    m_axes = {};
    m_buttons = 0;
}

bool UInputJoystick::available()
{
    if (m_fd >= 0) return true;
    if (m_tried) return false; // it failed once; the reason stays reported
    return open();
}

bool UInputJoystick::open()
{
    m_tried = true;
    m_fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (m_fd < 0) {
        m_error = QObject::tr("Cannot open /dev/uinput: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    auto fail = [this](const char *what) {
        m_error = QObject::tr("uinput setup failed (%1): %2").arg(QString::fromLatin1(what), QString::fromLocal8Bit(std::strerror(errno)));
        ::close(m_fd);
        m_fd = -1;
        return false;
    };
    if (ioctl(m_fd, UI_SET_EVBIT, EV_KEY) < 0) return fail("EV_KEY");
    for (int i = 0; i < m_identity.buttons; ++i)
        if (ioctl(m_fd, UI_SET_KEYBIT, joystickButtonCode(i)) < 0) return fail("button bit");
    if (ioctl(m_fd, UI_SET_EVBIT, EV_ABS) < 0) return fail("EV_ABS");
    for (int code : AbsCodes) {
        if (ioctl(m_fd, UI_SET_ABSBIT, code) < 0) return fail("abs bit");
        uinput_abs_setup abs{};
        abs.code = quint16(code);
        abs.absinfo.minimum = -Joystick::Range;
        abs.absinfo.maximum = Joystick::Range;
        abs.absinfo.flat = AbsFlat;
        if (ioctl(m_fd, UI_ABS_SETUP, &abs) < 0) return fail("UI_ABS_SETUP");
    }
    uinput_setup setup{};
    setup.id.bustype = BUS_USB; // so SDL's GUID looks like a real USB joystick's
    setup.id.vendor = m_identity.vendor;
    setup.id.product = m_identity.product;
    setup.id.version = m_identity.version;
    std::strncpy(setup.name, m_identity.name.toUtf8().constData(), UINPUT_MAX_NAME_SIZE - 1);
    if (ioctl(m_fd, UI_DEV_SETUP, &setup) < 0) return fail("UI_DEV_SETUP");
    if (ioctl(m_fd, UI_DEV_CREATE) < 0) return fail("UI_DEV_CREATE");
    m_error.clear();
    return true;
}

bool UInputJoystick::write(const void *events, int count)
{
    if (::write(m_fd, events, sizeof(input_event) * size_t(count)) < 0) {
        m_error = QObject::tr("Cannot send input: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    return true;
}

void UInputJoystick::setAxes(const Joystick::Axes &axes)
{
    if (!available()) return;
    input_event ev[Joystick::AxisCount + 1]{};
    int n = 0;
    for (int i = 0; i < Joystick::AxisCount; ++i) {
        const int v = std::clamp(axes[i], -Joystick::Range, Joystick::Range);
        if (v == m_axes[i]) continue;
        ev[n].type = EV_ABS;
        ev[n].code = quint16(AbsCodes[i]);
        ev[n].value = v;
        ++n;
        m_axes[i] = v;
    }
    if (n == 0) return;
    ev[n].type = EV_SYN;
    ev[n].code = SYN_REPORT;
    ++n;
    write(ev, n);
}

void UInputJoystick::setButton(int index, bool pressed)
{
    if (index < 0 || index >= m_identity.buttons) return;
    if (!available()) return;
    const quint32 bit = quint32(1) << index;
    if (bool(m_buttons & bit) == pressed) return;
    m_buttons = pressed ? (m_buttons | bit) : (m_buttons & ~bit);
    input_event ev[2]{};
    ev[0].type = EV_KEY;
    ev[0].code = quint16(joystickButtonCode(index));
    ev[0].value = pressed ? 1 : 0;
    ev[1].type = EV_SYN;
    ev[1].code = SYN_REPORT;
    write(ev, 2);
}

void UInputJoystick::reset()
{
    if (m_fd < 0) return; // nothing was ever sent, so nothing is held
    std::vector<input_event> ev;
    auto add = [&ev](int type, int code, int value) {
        input_event e{};
        e.type = quint16(type);
        e.code = quint16(code);
        e.value = value;
        ev.push_back(e);
    };
    for (int i = 0; i < Joystick::AxisCount; ++i)
        if (m_axes[i] != 0) add(EV_ABS, AbsCodes[i], 0);
    for (int i = 0; i < m_identity.buttons; ++i)
        if (m_buttons & (quint32(1) << i)) add(EV_KEY, joystickButtonCode(i), 0);
    m_axes = {};
    m_buttons = 0;
    if (ev.empty()) return;
    add(EV_SYN, SYN_REPORT, 0);
    write(ev.data(), int(ev.size()));
}
