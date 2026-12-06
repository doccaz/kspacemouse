// SPDX-FileCopyrightText: 2026 KSpaceMouse contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QObject>
#include <memory>

class QQuickView;
class RadialMenu;

/// Draws a RadialMenu: a round, click-through window centred on the screen that appears when the menu opens and follows
/// the lit slice and the puck. It never takes the keyboard or the pointer. On Wayland it is a layer-shell overlay (when
/// built with LayerShellQt); elsewhere it is a frameless always-on-top tool window.
class RadialOverlay : public QObject
{
    Q_OBJECT
public:
    explicit RadialOverlay(RadialMenu *menu, QObject *parent = nullptr);
    ~RadialOverlay() override;

    bool isVisible() const;
    QObject *root() const; ///< the QML item, for tests
    QQuickView *window() const { return m_view.get(); }

private:
    void show();
    void hide();

    RadialMenu *m_menu;
    bool m_layerShell = false;
    std::unique_ptr<QQuickView> m_view;
};
