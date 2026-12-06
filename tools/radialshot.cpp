// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: BSD-3-Clause
// Renders the radial menu's own QML (src/overlay/RadialOverlay.qml) to a PNG, for the README.
//   QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software radialshot RadialOverlay.qml out.png SLICES ACTIVE PX PY label...
// PX and PY are the puck, x right and y up, full deflection 1. The menu is drawn over a plain gradient, as it would be
// over a wallpaper.
#include <QGuiApplication>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QQuickItem>
#include <QQuickView>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const QStringList a = app.arguments();
    if (a.size() < 7) {
        qWarning("usage: radialshot RadialOverlay.qml out.png SLICES ACTIVE PX PY [label...]");
        return 2;
    }
    QQuickView view;
    view.setColor(Qt::transparent);
    view.setSource(QUrl::fromLocalFile(a[1]));
    QQuickItem *root = view.rootObject();
    if (!root) return 1;
    QStringList labels = a.mid(7);
    root->setProperty("slotCount", a[3].toInt());
    root->setProperty("labels", labels);
    root->setProperty("active", a[4].toInt());
    root->setProperty("px", a[5].toDouble());
    root->setProperty("py", a[6].toDouble());
    view.resize(int(root->width()), int(root->height()));
    view.show();
    const QImage menu = view.grabWindow();
    const int pad = 40;
    QImage out(menu.width() + 2 * pad, menu.height() + 2 * pad, QImage::Format_ARGB32);
    QPainter p(&out);
    QLinearGradient g(0, 0, out.width(), out.height());
    g.setColorAt(0, QColor("#2b3a55"));
    g.setColorAt(1, QColor("#5b4a7a"));
    p.fillRect(out.rect(), g);
    p.drawImage(pad, pad, menu);
    p.end();
    return out.save(a[2]) ? 0 : 1;
}
