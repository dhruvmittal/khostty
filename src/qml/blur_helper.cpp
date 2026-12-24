#include "qml/blur_helper.h"

#include <QEvent>

#ifdef KHOSTTY_HAS_KWINDOWSYSTEM
#include <KWindowEffects>
#endif

namespace khostty::qml {

BlurHelper::BlurHelper(QWindow* window, QObject* parent)
    : QObject(parent) {
    setWindow(window);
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

void BlurHelper::apply() {
#ifdef KHOSTTY_HAS_KWINDOWSYSTEM
    if (!m_window || !m_window->handle()) {
        return;
    }
    KWindowEffects::enableBlurBehind(m_window, shouldBlur());
#endif
}

bool BlurHelper::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_window && event) {
        switch (event->type()) {
        case QEvent::PlatformSurface:
        case QEvent::Show:
        case QEvent::Expose:
            apply();
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

} // namespace khostty::qml
