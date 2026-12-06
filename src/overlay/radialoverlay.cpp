// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "radialoverlay.h"
#include "radialmenu.h"

#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <QUrl>

#ifdef KSPACEMOUSE_HAVE_LAYERSHELL
#include <LayerShellQt/Window>
#endif

RadialOverlay::RadialOverlay(RadialMenu *menu, QObject *parent)
    : QObject(parent)
    , m_menu(menu)
    , m_view(std::make_unique<QQuickView>())
{
    m_view->setColor(Qt::transparent);
    m_view->setFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput
                     | Qt::Tool | Qt::NoDropShadowWindowHint);
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);
    m_view->setSource(QUrl(QStringLiteral("qrc:/kspacemouse/RadialOverlay.qml")));
    if (!m_view->rootObject()) {
        qWarning("radial overlay: the QML did not load; the menu will have no picture");
        return;
    }
    m_view->resize(m_view->rootObject()->width(), m_view->rootObject()->height());

#ifdef KSPACEMOUSE_HAVE_LAYERSHELL
    if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        if (auto *shell = LayerShellQt::Window::get(m_view.get())) {
            shell->setLayer(LayerShellQt::Window::LayerOverlay);
            shell->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            shell->setAnchors({}); // no anchors: centred on the screen
            shell->setExclusiveZone(-1);
            shell->setScope(QStringLiteral("kspacemouse-radial"));
            // Wherever you are working, not wherever Qt thinks the primary screen is: let the compositor choose.
#ifdef KSPACEMOUSE_LAYERSHELL_ACTIVE_SCREEN
            shell->setWantsToBeOnActiveScreen(true);
#else
            shell->setScreenConfiguration(LayerShellQt::Window::ScreenFromCompositor);
#endif
            m_layerShell = true;
        }
    }
#endif

    connect(m_menu, &RadialMenu::opened, this, &RadialOverlay::show);
    connect(m_menu, &RadialMenu::closed, this, &RadialOverlay::hide);
    connect(m_menu, &RadialMenu::activeChanged, this, [this](int slice) {
        if (auto *r = m_view->rootObject()) r->setProperty("active", slice);
    });
    connect(m_menu, &RadialMenu::pointerMoved, this, [this](double x, double y) {
        if (auto *r = m_view->rootObject()) {
            r->setProperty("px", x);
            r->setProperty("py", y);
        }
    });
}

RadialOverlay::~RadialOverlay() = default;

bool RadialOverlay::isVisible() const
{
    return m_view->isVisible();
}

QObject *RadialOverlay::root() const
{
    return m_view->rootObject();
}

void RadialOverlay::show()
{
    auto *r = m_view->rootObject();
    if (!r) return;
    r->setProperty("slotCount", m_menu->config().slots);
    r->setProperty("labels", m_menu->labels());
    r->setProperty("active", m_menu->active());
    r->setProperty("px", 0.0);
    r->setProperty("py", 0.0);
    if (!m_layerShell) if (QScreen *s = QGuiApplication::primaryScreen()) { // layer-shell surfaces are placed by the compositor
        m_view->setScreen(s);
        m_view->setPosition(s->geometry().center() - QPoint(m_view->width() / 2, m_view->height() / 2));
    }
    m_view->show();
}

void RadialOverlay::hide()
{
    m_view->hide();
}
