// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: BSD-3-Clause
#include "deviceinfo.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace DeviceInfo {

namespace {
struct Entry { quint16 vendor, product; const char *name; };
// From the device list of the vendor's own driver; the names are theirs.
constexpr Entry kModels[] = {
    {0x046d, 0xc626, "3Dconnexion SpaceNavigator"},
    {0x046d, 0xc628, "3Dconnexion SpaceNavigator for Notebooks"},
    {0x046d, 0xc629, "3Dconnexion SpacePilot Pro"},
    {0x046d, 0xc62b, "3Dconnexion SpaceMouse Pro"},
    {0x256f, 0xc62c, "3Dconnexion Lipari"},
    {0x256f, 0xc62e, "3Dconnexion SpaceMouse Wireless"},
    {0x256f, 0xc62f, "3Dconnexion SpaceMouse Wireless Receiver"},
    {0x256f, 0xc631, "3Dconnexion SpaceMouse Pro Wireless"},
    {0x256f, 0xc632, "3Dconnexion SpaceMouse Pro Wireless Receiver"},
    {0x256f, 0xc633, "3Dconnexion SpaceMouse Enterprise"},
    {0x256f, 0xc635, "3Dconnexion SpaceMouse Compact"},
    {0x256f, 0xc636, "3Dconnexion SpaceMouse Module"},
    {0x256f, 0xc638, "3Dconnexion SpaceMouse Pro Wireless Bluetooth Edition"},
    {0x256f, 0xc63a, "3Dconnexion SpaceMouse Wireless Bluetooth Edition"},
    {0x256f, 0xc63c, "3Dconnexion Giotto"},
    {0x256f, 0xc650, "3Dconnexion CadMouse"},
    {0x256f, 0xc651, "3Dconnexion CadMouse Wireless"},
    {0x256f, 0xc654, "3Dconnexion CadMouse Pro Wireless USB"},
    {0x256f, 0xc655, "3Dconnexion CadMouse Compact"},
    {0x256f, 0xc656, "3Dconnexion CadMouse Pro"},
    {0x256f, 0xc657, "3Dconnexion CadMouse Pro Wireless Left USB"},
    {0x256f, 0xc658, "3Dconnexion CadMouse Compact Wireless USB"},
    {0x256f, 0xc664, "3Dconnexion Keyboard Pro"},
    {0x256f, 0xc665, "3Dconnexion Numpad Pro USB"},
    {0x256f, 0xc668, "3Dconnexion Keyboard Pro"},
};
} // namespace

QString modelName(quint16 vendor, quint16 product)
{
    for (const Entry &e : kModels) {
        if (e.vendor == vendor && e.product == product) return QString::fromLatin1(e.name);
    }
    return QString();
}

QString usbIdText(quint16 vendor, quint16 product)
{
    if (vendor == 0 || product == 0) return QString();
    return QStringLiteral("%1:%2").arg(vendor, 4, 16, QLatin1Char('0')).arg(product, 4, 16, QLatin1Char('0'));
}

QString hidVersion(const QString &devPath, const QString &sysRoot)
{
    static const QRegularExpression eventNode(QStringLiteral("^event[0-9]+$"));
    const QString node = QFileInfo(devPath).fileName();
    if (!eventNode.match(node).hasMatch()) return QString();
    QFile f(sysRoot + QLatin1Char('/') + node + QStringLiteral("/device/id/version"));
    if (!f.open(QIODevice::ReadOnly)) return QString();
    return QString::fromLatin1(f.readLine(16)).trimmed();
}

} // namespace DeviceInfo
