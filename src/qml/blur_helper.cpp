#include "qml/blur_helper.h"

#include <QEvent>
#include <QGuiApplication>
#include <QPlatformSurfaceEvent>

#include <algorithm>

#ifdef KHOSTTY_HAS_KWINDOWSYSTEM
#include <KWindowEffects>
#endif

#ifdef KHOSTTY_HAS_WAYLAND_CLIENT
#include <qpa/qplatformnativeinterface.h>
#include <wayland-client.h>
#endif

namespace khostty::qml {

BlurHelper::BlurHelper(QWindow* window, QObject* parent)
    : QObject(parent) {
    setWindow(window);
}

void BlurHelper::resetCaches() {
    m_lastBlurEnabled.reset();
    m_lastBlurWindow.clear();
    m_lastOpaqueActive.reset();
    m_lastOpaqueSize = QSize();
    m_lastOpaqueSurface = nullptr;
}

void BlurHelper::setWindow(QWindow* window) {
    if (m_window == window) {
        return;
    }
    if (m_window) {
        m_window->removeEventFilter(this);
    }
    if (m_visibilityConn) {
        disconnect(m_visibilityConn);
        m_visibilityConn = {};
    }
    resetCaches();
    m_window = window;
    if (m_window) {
        m_window->installEventFilter(this);
        m_visibilityConn = connect(m_window, &QWindow::visibilityChanged, this, [this](QWindow::Visibility vis) {
            if (vis != QWindow::Hidden && vis != QWindow::Minimized) {
                apply();
            }
        });
        apply();
    }
}

void BlurHelper::setBlurParameters(double opacity, bool blurEnabled) {
    m_opacity = opacity;
    m_blurEnabled = blurEnabled;
    apply();
}

bool BlurHelper::shouldBlur() const {
    return m_blurEnabled && m_opacity < 0.999;
}

void BlurHelper::applyWaylandOpaqueRegion() {
#ifdef KHOSTTY_HAS_WAYLAND_CLIENT
    if (!m_window || !m_window->handle()) {
        return;
    }
    if (!QGuiApplication::platformName().startsWith(QLatin1String("wayland"), Qt::CaseInsensitive)) {
        return;
    }
    QPlatformNativeInterface* ni = QGuiApplication::platformNativeInterface();
    if (!ni) {
        return;
    }
    auto* surface = static_cast<wl_surface*>(
        ni->nativeResourceForWindow("surface", m_window));
    if (!surface) {
        m_lastOpaqueActive.reset();
        m_lastOpaqueSurface = nullptr;
        return;
    }

    const bool wantOpaque = isWindowOpaque();
    const QSize logicalSize(std::max(0, m_window->width()), std::max(0, m_window->height()));

    if (m_lastOpaqueSurface == surface &&
        m_lastOpaqueActive.has_value() &&
        *m_lastOpaqueActive == wantOpaque &&
        (!wantOpaque || m_lastOpaqueSize == logicalSize)) {
        return;
    }

    if (wantOpaque) {
        auto* compositor = static_cast<wl_compositor*>(
            ni->nativeResourceForIntegration("compositor"));
        if (!compositor) {
            return;
        }
        wl_region* region = wl_compositor_create_region(compositor);
        if (!region) {
            return;
        }
        wl_region_add(region, 0, 0, logicalSize.width(), logicalSize.height());
        wl_surface_set_opaque_region(surface, region);
        wl_region_destroy(region);
    } else {
        wl_surface_set_opaque_region(surface, nullptr);
    }

    m_lastOpaqueSurface = surface;
    m_lastOpaqueActive = wantOpaque;
    m_lastOpaqueSize = logicalSize;
#endif
}

void BlurHelper::apply() {
    if (!m_window || !m_window->handle()) {
        return;
    }

#ifdef KHOSTTY_HAS_KWINDOWSYSTEM
    const bool wantBlur = shouldBlur();
    if (m_lastBlurWindow != m_window ||
        !m_lastBlurEnabled.has_value() ||
        *m_lastBlurEnabled != wantBlur) {
        KWindowEffects::enableBlurBehind(m_window, wantBlur);
        m_lastBlurWindow = m_window;
        m_lastBlurEnabled = wantBlur;
        ++m_blurApplyCount;
    }
#endif

    applyWaylandOpaqueRegion();
}

bool BlurHelper::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_window && event) {
        switch (event->type()) {
        case QEvent::PlatformSurface: {
            const auto* ps = static_cast<QPlatformSurfaceEvent*>(event);
            if (ps->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
                resetCaches();
            } else {
                resetCaches();
                apply();
            }
            break;
        }
        case QEvent::Show:
        case QEvent::Expose:
            apply();
            break;
        case QEvent::Resize:
            applyWaylandOpaqueRegion();
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

} // namespace khostty::qml
