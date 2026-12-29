#pragma once

#include "render/terminal_render_node.h"
#include "vt/terminal_session.h"

#include <QColor>
#include <QQuickItem>
#include <QString>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

namespace khostty::render {

/**
 * Qt Quick item presenting a headless khostty::vt::TerminalSession via
 * TerminalRenderNode (single-pass QRhi renderer).
 *
 * Ownership contract:
 *  - Binds std::shared_ptr<TerminalSession>; NEVER creates or destroys PTYs.
 *  - Decoupled from src/config/ via injected shortcutPredicate callback & theme/font properties.
 *
 * Invariants:
 *  - Ignores transient 0x0 sizes during reparenting/zoom; sends integer physical pixel sizing.
 *  - Intercepts QEvent::ShortcutOverride so QQC2/MenuBar never steal Tab/Alt+F/F10/Ctrl+C/Esc.
 *  - Horizontal wheel or Shift|Alt+Wheel ignored so parent Flickable pans Worklanes.
 *  - Shift+RightClick bypasses mouse capture (emits contextMenuRequested).
 *  - Ctrl+Click opens allowed URLs via UrlScanner allowlist.
 *  - Wayland IME preedit + ImCursorRectangle.
 *  - Viewport occlusion gating: 0 renders/sec when idle or occluded.
 */
class TerminalItem : public QQuickItem {
    Q_OBJECT

    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontFamilyChanged)
    Q_PROPERTY(double fontSize READ fontSize WRITE setFontSize NOTIFY fontSizeChanged)
    Q_PROPERTY(double backgroundOpacity READ backgroundOpacity WRITE setBackgroundOpacity NOTIFY backgroundOpacityChanged)
    Q_PROPERTY(double minContrast READ minContrast WRITE setMinContrast NOTIFY minContrastChanged)
    Q_PROPERTY(QColor defaultForeground READ defaultForeground WRITE setDefaultForeground NOTIFY paletteChanged)
    Q_PROPERTY(QColor defaultBackground READ defaultBackground WRITE setDefaultBackground NOTIFY paletteChanged)
    Q_PROPERTY(QColor cursorColor READ cursorColor WRITE setCursorColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY paletteChanged)
    Q_PROPERTY(bool occluded READ isOccluded WRITE setOccluded NOTIFY occludedChanged)
    Q_PROPERTY(bool ligaturesEnabled READ ligaturesEnabled WRITE setLigaturesEnabled NOTIFY ligaturesEnabledChanged)
    Q_PROPERTY(bool openUrlsAutomatically READ openUrlsAutomatically WRITE setOpenUrlsAutomatically NOTIFY openUrlsAutomaticallyChanged)
    Q_PROPERTY(int cellWidthPx READ cellWidthPx NOTIFY cellMetricsChanged)
    Q_PROPERTY(int cellHeightPx READ cellHeightPx NOTIFY cellMetricsChanged)
    Q_PROPERTY(uint64_t renderCount READ renderCount NOTIFY renderCountChanged)

public:
    using ShortcutPredicate = std::function<bool(int key, Qt::KeyboardModifiers mods)>;

    explicit TerminalItem(QQuickItem* parent = nullptr);
    ~TerminalItem() override;

    void setSession(std::shared_ptr<khostty::vt::TerminalSession> session);
    [[nodiscard]] std::shared_ptr<khostty::vt::TerminalSession> session() const { return m_session; }

    void setShortcutPredicate(ShortcutPredicate predicate);

    [[nodiscard]] QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString& family);

    [[nodiscard]] double fontSize() const { return m_fontSize; }
    void setFontSize(double pt);

    [[nodiscard]] double backgroundOpacity() const { return m_palette.backgroundOpacity; }
    void setBackgroundOpacity(double opacity);

    [[nodiscard]] double minContrast() const { return m_palette.minContrast; }
    void setMinContrast(double ratio);

    [[nodiscard]] QColor defaultForeground() const { return m_palette.defaultFg; }
    void setDefaultForeground(const QColor& c);

    [[nodiscard]] QColor defaultBackground() const { return m_palette.defaultBg; }
    void setDefaultBackground(const QColor& c);

    [[nodiscard]] QColor cursorColor() const { return m_palette.cursorColor; }
    void setCursorColor(const QColor& c);

    [[nodiscard]] QColor selectionColor() const { return m_palette.selectionBg; }
    void setSelectionColor(const QColor& c);

    [[nodiscard]] bool isOccluded() const { return m_occluded; }
    void setOccluded(bool occluded);

    [[nodiscard]] bool ligaturesEnabled() const { return m_ligaturesEnabled; }
    void setLigaturesEnabled(bool enabled);

    [[nodiscard]] bool openUrlsAutomatically() const { return m_openUrlsAutomatically; }
    void setOpenUrlsAutomatically(bool enabled);

    [[nodiscard]] int cellWidthPx() const { return m_cellWidthPx; }
    [[nodiscard]] int cellHeightPx() const { return m_cellHeightPx; }
    [[nodiscard]] uint64_t renderCount() const { return m_renderCount.load(std::memory_order_relaxed); }
    [[nodiscard]] bool isBlinkTimerActive() const { return m_blinkTimer.isActive(); }
    [[nodiscard]] bool isBlinkIdleTimerActive() const { return m_blinkIdleTimer.isActive(); }
    [[nodiscard]] bool cursorShouldBlink() const { return m_cursorShouldBlink; }
    [[nodiscard]] bool cursorBlinkOn() const { return m_cursorBlinkOn; }

    [[nodiscard]] QString preeditText() const { return m_preedit.text; }

    // QQuickItem overrides
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

signals:
    void fontFamilyChanged();
    void fontSizeChanged();
    void backgroundOpacityChanged();
    void minContrastChanged();
    void paletteChanged();
    void occludedChanged(bool occluded);
    void ligaturesEnabledChanged();
    void openUrlsAutomaticallyChanged();
    void cellMetricsChanged();
    void renderCountChanged();
    void contextMenuRequested(const QPointF& pos);
    void urlActivated(const QUrl& url);

protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void inputMethodEvent(QInputMethodEvent* event) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;

private:
    void connectWindow(QQuickWindow* w);
    void updateTerminalSize();
    void scheduleRender();
    void applyCursorShouldBlink(bool shouldBlink);
    void updateBlinkTimerState(bool restartTimers = false);
    [[nodiscard]] bool isEffectivelyOccluded() const;
    [[nodiscard]] double currentDpr() const;
    void sendTranslatedKey(QKeyEvent* event, GhosttyKeyAction action);
    [[nodiscard]] static GhosttyMouseButton qtButtonToGhostty(Qt::MouseButton btn) noexcept;

    std::shared_ptr<khostty::vt::TerminalSession> m_session;
    QMetaObject::Connection m_dirtyConn;
    QPointer<QQuickWindow> m_connectedWindow;
    QMetaObject::Connection m_windowVisConn;
    QMetaObject::Connection m_atlasResetConn;

    ShortcutPredicate m_shortcutPredicate;

    QString m_fontFamily = QStringLiteral("monospace");
    double m_fontSize = 11.0;
    bool m_ligaturesEnabled = true;
    bool m_openUrlsAutomatically = true;
    RenderPalette m_palette{};
    PreeditOverlay m_preedit{};
    QRectF m_cursorRectLogical;

    int m_cellWidthPx = 9;
    int m_cellHeightPx = 18;
    double m_lastDpr = 1.0;

    bool m_occluded = false;
    bool m_needsContentSync = true;
    bool m_selecting = false;
    bool m_cursorBlinkOn = true;
    bool m_cursorShouldBlink = false;
    bool m_blinkIdlePaused = false;
    std::atomic<bool> m_reportedCursorShouldBlink{false};
    std::atomic<uint64_t> m_renderCount{0};

    QTimer m_blinkTimer;
    QTimer m_blinkIdleTimer;
};

} // namespace khostty::render
