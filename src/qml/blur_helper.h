#pragma once

#include <QObject>
#include <QPointer>
#include <QSize>
#include <QWindow>

#include <cstdint>
#include <optional>

namespace khostty::qml {

/**
 * Applies KWindowEffects::enableBlurBehind() to a QQuickWindow whenever
 * opacity < 1.0 && blurEnabled, and updates the Wayland wl_surface opaque
 * region when opacity == 1.0. Caches applied state so redundant Expose / Show
 * events do not spam compositor or KWindowEffects calls, while resetting
 * cleanly when the PlatformSurface is destroyed/recreated.
 */
class BlurHelper : public QObject {
    Q_OBJECT

public:
    explicit BlurHelper(QWindow* window = nullptr, QObject* parent = nullptr);
    ~BlurHelper() override = default;

    void setWindow(QWindow* window);
    void setBlurParameters(double opacity, bool blurEnabled);
    [[nodiscard]] bool shouldBlur() const;
    [[nodiscard]] bool isWindowOpaque() const { return m_opacity >= 0.999; }
    [[nodiscard]] uint64_t blurApplyCount() const { return m_blurApplyCount; }
    void apply();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void resetCaches();
    void applyWaylandOpaqueRegion();

    QPointer<QWindow> m_window;
    QPointer<QWindow> m_lastBlurWindow;
    QMetaObject::Connection m_visibilityConn;
    double m_opacity = 1.0;
    bool m_blurEnabled = false;
    std::optional<bool> m_lastBlurEnabled;
    std::optional<bool> m_lastOpaqueActive;
    QSize m_lastOpaqueSize;
    void* m_lastOpaqueSurface = nullptr;
    uint64_t m_blurApplyCount = 0;
};

} // namespace khostty::qml
