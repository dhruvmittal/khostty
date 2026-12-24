#pragma once

#include <QObject>
#include <QPointer>
#include <QWindow>

namespace khostty::qml {

/**
 * Applies KWindowEffects::enableBlurBehind() to a QQuickWindow whenever
 * opacity < 1.0 && blurEnabled, and re-applies whenever the Wayland
 * wl_surface is recreated (QEvent::PlatformSurface, Show, visibility change).
 */
class BlurHelper : public QObject {
    Q_OBJECT

public:
    explicit BlurHelper(QWindow* window = nullptr, QObject* parent = nullptr);
    ~BlurHelper() override = default;

    void setWindow(QWindow* window);
    void setBlurParameters(double opacity, bool blurEnabled);
    [[nodiscard]] bool shouldBlur() const;
    void apply();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QPointer<QWindow> m_window;
    QMetaObject::Connection m_visibilityConn;
    double m_opacity = 1.0;
    bool m_blurEnabled = false;
};

} // namespace khostty::qml
