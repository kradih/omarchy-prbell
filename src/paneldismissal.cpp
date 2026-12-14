#include "paneldismissal.h"
#include "qwayland-hyprland-focus-grab-v1.h"
#include <QQuickWindow>
#include <QWaylandClientExtension>
#include <qpa/qplatformwindow_p.h>

namespace {

// Hyprland can move keyboard focus to the window in the gap between the
// bar and the panel. Only dismiss when the compositor ends a popup grab.
class PanelGrab final : public QtWayland::hyprland_focus_grab_v1 {
public:
    explicit PanelGrab(QQuickWindow &panel) : panel(panel) {}
    ~PanelGrab() override { release(); }

    void release() {
        if (isInitialized()) destroy();
    }

private:
    void hyprland_focus_grab_v1_cleared() override { panel.hide(); }
    QQuickWindow &panel;
};

class PopupManager final : public QWaylandClientExtensionTemplate<PopupManager>,
                           public QtWayland::hyprland_focus_grab_manager_v1 {
public:
    explicit PopupManager(QQuickWindow &window)
        : QWaylandClientExtensionTemplate(1, &window), panel(window), grab(window) {
        // Wait for the surface to be mapped. A hidden layer window can be
        // assigned a different Wayland surface each time it reopens.
        connect(&panel, &QQuickWindow::frameSwapped, this, &PopupManager::attach, Qt::QueuedConnection);
        connect(&panel, &QWindow::visibleChanged, this, [this](bool visible) {
            if (!visible) grab.release();
        });
        connect(this, &QWaylandClientExtension::activeChanged, this, [this] {
            if (isActive()) attach();
            else grab.release();
        });
    }
    ~PopupManager() override {
        grab.release();
        if (isInitialized()) destroy();
    }

private:
    void attach() {
        if (!isActive() || grab.isInitialized() || !panel.isVisible() || !panel.isExposed()) return;
        auto *native = panel.nativeInterface<QNativeInterface::Private::QWaylandWindow>();
        if (!native || !native->surface()) return;
        grab.init(create_grab());
        grab.add_surface(native->surface());
        grab.commit();
    }

    QQuickWindow &panel;
    PanelGrab grab;
};
}

void installPanelDismissal(QQuickWindow &panel) {
    new PopupManager(panel);
}
