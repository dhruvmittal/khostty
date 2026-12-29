#include "render/terminal_item.h"
#include "render/key_map.h"
#include "render/window_rhi_context.h"
#include "vt/url_scanner.h"

#include <QCursor>
#include <QDesktopServices>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMetaMethod>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QQuickWindow>
#include <QThread>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace khostty::render {

namespace {
constexpr int kBlinkIntervalMs = 530;
constexpr int kBlinkIdleTimeoutMs = 10000;
} // namespace

TerminalItem::TerminalItem(QQuickItem* parent)
    : QQuickItem(parent)
    , m_blinkTimer(this)
    , m_blinkIdleTimer(this) {
    setFlag(ItemHasContents, true);
    setFlag(ItemAcceptsInputMethod, true);
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);

    m_blinkTimer.setInterval(kBlinkIntervalMs);
    connect(&m_blinkTimer, &QTimer::timeout, this, [this]() {
        if (isEffectivelyOccluded() || !hasActiveFocus() || !m_cursorShouldBlink || m_blinkIdlePaused) {
            updateBlinkTimerState();
            return;
        }
        m_cursorBlinkOn = !m_cursorBlinkOn;
        scheduleRender();
    });

    m_blinkIdleTimer.setSingleShot(true);
    m_blinkIdleTimer.setInterval(kBlinkIdleTimeoutMs);
    connect(&m_blinkIdleTimer, &QTimer::timeout, this, [this]() {
        m_blinkIdlePaused = true;
        const bool wasOff = !m_cursorBlinkOn;
        m_cursorBlinkOn = true;
        updateBlinkTimerState();
        if (wasOff) {
            scheduleRender();
        }
    });
}

TerminalItem::~TerminalItem() {
    if (m_dirtyConn) {
        disconnect(m_dirtyConn);
    }
    if (m_connectedWindow) {
        m_connectedWindow->removeEventFilter(this);
    }
    if (m_windowVisConn) {
        disconnect(m_windowVisConn);
    }
    if (m_atlasResetConn) {
        disconnect(m_atlasResetConn);
    }
}

void TerminalItem::setSession(std::shared_ptr<khostty::vt::TerminalSession> session) {
    if (m_session == session) {
        return;
    }
    if (m_dirtyConn) {
        disconnect(m_dirtyConn);
        m_dirtyConn = {};
    }
    m_session = std::move(session);
    if (m_session) {
        m_dirtyConn = connect(m_session.get(), &khostty::vt::TerminalSession::dirty, this, [this]() {
            m_needsContentSync = true;
            scheduleRender();
        });
        updateTerminalSize();
    } else {
        m_reportedCursorShouldBlink.store(false, std::memory_order_relaxed);
        applyCursorShouldBlink(false);
    }
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setShortcutPredicate(ShortcutPredicate predicate) {
    m_shortcutPredicate = std::move(predicate);
}

void TerminalItem::setFontFamily(const QString& family) {
    if (m_fontFamily == family) {
        return;
    }
    m_fontFamily = family;
    emit fontFamilyChanged();
    m_needsContentSync = true;
    updateTerminalSize();
    scheduleRender();
}

void TerminalItem::setFontSize(double pt) {
    const double clamped = std::clamp(pt, 4.0, 128.0);
    if (std::fabs(m_fontSize - clamped) < 1e-4) {
        return;
    }
    m_fontSize = clamped;
    emit fontSizeChanged();
    m_needsContentSync = true;
    updateTerminalSize();
    scheduleRender();
}

void TerminalItem::setBackgroundOpacity(double opacity) {
    const float clamped = static_cast<float>(std::clamp(opacity, 0.0, 1.0));
    if (std::fabs(m_palette.backgroundOpacity - clamped) < 1e-4f) {
        return;
    }
    m_palette.backgroundOpacity = clamped;
    emit backgroundOpacityChanged();
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setMinContrast(double ratio) {
    const float clamped = static_cast<float>(std::clamp(ratio, 1.0, 21.0));
    if (std::fabs(m_palette.minContrast - clamped) < 1e-4f) {
        return;
    }
    m_palette.minContrast = clamped;
    emit minContrastChanged();
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setDefaultForeground(const QColor& c) {
    if (m_palette.defaultFg == c) return;
    m_palette.defaultFg = c;
    emit paletteChanged();
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setDefaultBackground(const QColor& c) {
    if (m_palette.defaultBg == c) return;
    m_palette.defaultBg = c;
    emit paletteChanged();
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setCursorColor(const QColor& c) {
    if (m_palette.cursorColor == c) return;
    m_palette.cursorColor = c;
    emit paletteChanged();
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setSelectionColor(const QColor& c) {
    if (m_palette.selectionBg == c) return;
    m_palette.selectionBg = c;
    emit paletteChanged();
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setOccluded(bool occluded) {
    if (m_occluded == occluded) {
        return;
    }
    m_occluded = occluded;
    emit occludedChanged(occluded);
    updateBlinkTimerState();
    if (!m_occluded && (m_needsContentSync || m_renderCount.load(std::memory_order_relaxed) == 0)) {
        scheduleRender();
    }
}

void TerminalItem::setLigaturesEnabled(bool enabled) {
    if (m_ligaturesEnabled == enabled) return;
    m_ligaturesEnabled = enabled;
    emit ligaturesEnabledChanged();
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::setOpenUrlsAutomatically(bool enabled) {
    if (m_openUrlsAutomatically == enabled) return;
    m_openUrlsAutomatically = enabled;
    emit openUrlsAutomaticallyChanged();
}

double TerminalItem::currentDpr() const {
    if (window()) {
        return std::max(0.5, window()->effectiveDevicePixelRatio());
    }
    return std::max(0.5, m_lastDpr);
}

bool TerminalItem::isEffectivelyOccluded() const {
    if (m_occluded || !isVisible()) {
        return true;
    }
    if (window()) {
        const auto vis = window()->visibility();
        if (vis == QWindow::Minimized || vis == QWindow::Hidden) {
            return true;
        }
        if (!window()->isExposed()) {
            return true;
        }
    }
    return false;
}

void TerminalItem::scheduleRender() {
    if (isEffectivelyOccluded()) {
        return;
    }
    update();
}

void TerminalItem::applyCursorShouldBlink(bool shouldBlink) {
    if (m_cursorShouldBlink == shouldBlink) {
        return;
    }
    m_cursorShouldBlink = shouldBlink;
    if (!m_cursorShouldBlink) {
        const bool wasOff = !m_cursorBlinkOn;
        m_cursorBlinkOn = true;
        m_blinkIdlePaused = false;
        updateBlinkTimerState();
        if (wasOff) {
            scheduleRender();
        }
        return;
    }
    m_blinkIdlePaused = false;
    m_cursorBlinkOn = true;
    updateBlinkTimerState(/*restartTimers=*/true);
}

void TerminalItem::updateBlinkTimerState(bool restartTimers) {
    const bool shouldRun = hasActiveFocus() && !isEffectivelyOccluded() &&
                           m_cursorShouldBlink && !m_blinkIdlePaused;
    if (!shouldRun) {
        if (m_blinkTimer.isActive()) {
            m_blinkTimer.stop();
        }
        if (m_blinkIdleTimer.isActive()) {
            m_blinkIdleTimer.stop();
        }
        return;
    }
    if (restartTimers || !m_blinkTimer.isActive()) {
        m_blinkTimer.start(kBlinkIntervalMs);
    }
    if (restartTimers || !m_blinkIdleTimer.isActive()) {
        m_blinkIdleTimer.start(kBlinkIdleTimeoutMs);
    }
}

void TerminalItem::connectWindow(QQuickWindow* w) {
    if (m_connectedWindow == w) {
        return;
    }
    if (m_connectedWindow) {
        m_connectedWindow->removeEventFilter(this);
    }
    if (m_windowVisConn) {
        disconnect(m_windowVisConn);
        m_windowVisConn = {};
    }
    if (m_atlasResetConn) {
        disconnect(m_atlasResetConn);
        m_atlasResetConn = {};
    }
    m_connectedWindow = w;
    if (!w) {
        updateBlinkTimerState();
        return;
    }
    w->installEventFilter(this);
    m_windowVisConn = connect(w, &QWindow::visibilityChanged, this, [this](QWindow::Visibility vis) {
        updateBlinkTimerState();
        if (vis != QWindow::Minimized && vis != QWindow::Hidden &&
            (m_needsContentSync || m_renderCount.load(std::memory_order_relaxed) == 0)) {
            scheduleRender();
        }
    });
    if (auto* ctx = WindowRhiContext::forWindow(w)) {
        m_atlasResetConn = connect(ctx, &WindowRhiContext::atlasReset, this, [this]() {
            m_needsContentSync = true;
            scheduleRender();
        }, Qt::QueuedConnection);
    }
    updateTerminalSize();
    updateBlinkTimerState();
}

void TerminalItem::updateTerminalSize() {
    // Ignore transient 0x0 sizes during reparenting / zoom animations.
    if (width() <= 0.0 || height() <= 0.0) {
        return;
    }

    const double dpr = currentDpr();
    m_lastDpr = dpr;

    if (window()) {
        auto* ctx = WindowRhiContext::forWindow(window());
        if (ctx) {
            bool metricsChanged = false;
            {
                QMutexLocker fontLock(&ctx->fontMutex());
                auto& fe = ctx->fontEngine();
                fe.setLigaturesEnabled(m_ligaturesEnabled);
                fe.configure(m_fontFamily, m_fontSize, dpr);
                const auto& m = fe.metrics();
                if (m.cellWidthPx != m_cellWidthPx || m.cellHeightPx != m_cellHeightPx) {
                    m_cellWidthPx = m.cellWidthPx;
                    m_cellHeightPx = m.cellHeightPx;
                    metricsChanged = true;
                }
            }
            if (metricsChanged) {
                emit cellMetricsChanged();
            }
        }
    }

    if (!m_session) {
        return;
    }

    const int physW = static_cast<int>(std::floor(width() * dpr));
    const int physH = static_cast<int>(std::floor(height() * dpr));
    if (physW < m_cellWidthPx || physH < m_cellHeightPx) {
        return;
    }
    const uint16_t cols = static_cast<uint16_t>(std::max(1, physW / std::max(1, m_cellWidthPx)));
    const uint16_t rows = static_cast<uint16_t>(std::max(1, physH / std::max(1, m_cellHeightPx)));
    m_session->resize(cols,
                      rows,
                      static_cast<uint32_t>(std::max(1, m_cellWidthPx)),
                      static_cast<uint32_t>(std::max(1, m_cellHeightPx)));
}

QSGNode* TerminalItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
    if (isEffectivelyOccluded() || width() <= 0.0 || height() <= 0.0) {
        return oldNode;
    }

    const bool contentSync = m_needsContentSync || !oldNode || (m_renderCount.load(std::memory_order_relaxed) == 0);
    auto* node = static_cast<TerminalRenderNode*>(oldNode);
    if (!node) {
        auto* ctx = WindowRhiContext::forWindow(window());
        node = new TerminalRenderNode(window(), ctx);
    }

    const double dpr = currentDpr();
    bool fontChanged = false;
    if (window()) {
        auto* ctx = WindowRhiContext::forWindow(window());
        if (ctx) {
            QMutexLocker fontLock(&ctx->fontMutex());
            ctx->fontEngine().setLigaturesEnabled(m_ligaturesEnabled);
            if (ctx->fontEngine().configure(m_fontFamily, m_fontSize, dpr)) {
                const auto& m = ctx->fontEngine().metrics();
                m_cellWidthPx = m.cellWidthPx;
                m_cellHeightPx = m.cellHeightPx;
                fontChanged = true;
            }
        }
    }

    node->setSession(m_session);
    node->setBounds(QRectF(0.0, 0.0, width(), height()), dpr);
    node->setPalette(m_palette);
    node->setPreedit(m_preedit);
    node->setCursorBlinkVisible(m_cursorBlinkOn);
    node->setItemFocused(hasActiveFocus());

    if (contentSync || fontChanged) {
        // Snapshot render state & rasterize glyphs BEFORE TerminalRenderNode::prepare() flushes atlas!
        node->syncFromSession();
        m_needsContentSync = false;
    } else {
        // Blink-only repaint: patch cursor quad (+ single block cursor cell) without 8K-cell reshape.
        node->syncBlinkOnly();
    }

    const bool cursorShouldBlink = node->cursorShouldBlink();
    const bool blinkPolicyChanged =
        (m_reportedCursorShouldBlink.exchange(cursorShouldBlink, std::memory_order_relaxed) != cursorShouldBlink);

    const QRectF newCursor = node->cursorRectLogical();
    const bool cursorChanged = (newCursor != m_cursorRectLogical);
    const bool cursorMovedValid = cursorChanged && newCursor.isValid();
    if (cursorChanged) {
        m_cursorRectLogical = newCursor;
    }

    m_renderCount.fetch_add(1, std::memory_order_relaxed);
    static const QMetaMethod kRenderCountChangedSignal =
        QMetaMethod::fromSignal(&TerminalItem::renderCountChanged);
    const bool notifyRenderCount = isSignalConnected(kRenderCountChangedSignal);
    if (cursorChanged || blinkPolicyChanged || notifyRenderCount) {
        if (QThread::currentThread() == thread()) {
            if (blinkPolicyChanged) {
                applyCursorShouldBlink(cursorShouldBlink);
            }
            if (cursorChanged) {
                if (cursorMovedValid) {
                    m_blinkIdlePaused = false;
                    const bool wasOff = !m_cursorBlinkOn;
                    m_cursorBlinkOn = true;
                    updateBlinkTimerState(/*restartTimers=*/true);
                    if (wasOff) {
                        scheduleRender();
                    }
                }
                if (auto* im = QGuiApplication::inputMethod()) {
                    im->update(Qt::ImCursorRectangle);
                }
            }
            if (notifyRenderCount) {
                emit renderCountChanged();
            }
        } else {
            QMetaObject::invokeMethod(this, [this, cursorChanged, cursorMovedValid, blinkPolicyChanged, cursorShouldBlink, notifyRenderCount]() {
                if (blinkPolicyChanged) {
                    applyCursorShouldBlink(cursorShouldBlink);
                }
                if (cursorChanged) {
                    if (cursorMovedValid) {
                        m_blinkIdlePaused = false;
                        const bool wasOff = !m_cursorBlinkOn;
                        m_cursorBlinkOn = true;
                        updateBlinkTimerState(/*restartTimers=*/true);
                        if (wasOff) {
                            scheduleRender();
                        }
                    }
                    if (auto* im = QGuiApplication::inputMethod()) {
                        im->update(Qt::ImCursorRectangle);
                    }
                }
                if (notifyRenderCount) {
                    emit renderCountChanged();
                }
            }, Qt::QueuedConnection);
        }
    }
    return node;
}

bool TerminalItem::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_connectedWindow && event) {
        const auto type = event->type();
        if (type == QEvent::Expose || type == QEvent::Show || type == QEvent::Hide) {
            updateBlinkTimerState();
            if ((type == QEvent::Expose || type == QEvent::Show) &&
                m_connectedWindow->isExposed() &&
                (m_needsContentSync || m_renderCount.load(std::memory_order_relaxed) == 0)) {
                scheduleRender();
            }
        }
    }
    return QQuickItem::eventFilter(watched, event);
}

bool TerminalItem::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        const bool isAppShortcut = m_shortcutPredicate &&
                                   m_shortcutPredicate(keyEvent->key(), keyEvent->modifiers());
        if (!isAppShortcut) {
            // Accept every key event NOT explicitly claimed by our shortcutPredicate
            // so QQC2 / MenuBar never steal Tab, Backtab, Alt+F/B/D, F10, Ctrl+C, Escape.
            keyEvent->accept();
            return true;
        }
        return false;
    }
    return QQuickItem::event(event);
}

void TerminalItem::sendTranslatedKey(QKeyEvent* event, GhosttyKeyAction action) {
    if (!m_session || !event) {
        return;
    }
    const GhosttyKey gKey = translateGhosttyKey(event);
    const uint32_t evdev = (event->nativeScanCode() >= 8) ? (event->nativeScanCode() - 8) : 0;
    const GhosttyMods mods = qtModsToGhosttyMods(event->modifiers(), evdev);
    const GhosttyMods consumed = computeConsumedMods(event, mods);
    const QString cleanUtf8 = sanitizeKeyUtf8(event->text());
    const uint32_t unshifted = unshiftedCodepoint(event, gKey);
    m_session->sendKey(action, gKey, mods, consumed, cleanUtf8, unshifted, false);
}

void TerminalItem::keyPressEvent(QKeyEvent* event) {
    if (!m_session) {
        QQuickItem::keyPressEvent(event);
        return;
    }
    m_blinkIdlePaused = false;
    const bool wasOff = !m_cursorBlinkOn;
    m_cursorBlinkOn = true;
    updateBlinkTimerState(/*restartTimers=*/true);
    if (wasOff) {
        scheduleRender();
    }
    const GhosttyKeyAction action = event->isAutoRepeat()
                                        ? GHOSTTY_KEY_ACTION_REPEAT
                                        : GHOSTTY_KEY_ACTION_PRESS;
    sendTranslatedKey(event, action);
    event->accept();
}

void TerminalItem::keyReleaseEvent(QKeyEvent* event) {
    if (!m_session) {
        QQuickItem::keyReleaseEvent(event);
        return;
    }
    sendTranslatedKey(event, GHOSTTY_KEY_ACTION_RELEASE);
    event->accept();
}

GhosttyMouseButton TerminalItem::qtButtonToGhostty(Qt::MouseButton btn) noexcept {
    switch (btn) {
    case Qt::LeftButton:    return GHOSTTY_MOUSE_BUTTON_LEFT;
    case Qt::RightButton:   return GHOSTTY_MOUSE_BUTTON_RIGHT;
    case Qt::MiddleButton:  return GHOSTTY_MOUSE_BUTTON_MIDDLE;
    case Qt::BackButton:    return GHOSTTY_MOUSE_BUTTON_FOUR;
    case Qt::ForwardButton: return GHOSTTY_MOUSE_BUTTON_FIVE;
    default:                return GHOSTTY_MOUSE_BUTTON_UNKNOWN;
    }
}

void TerminalItem::mousePressEvent(QMouseEvent* event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (!m_session) {
        event->ignore();
        return;
    }

    const double dpr = currentDpr();
    const QPointF pos = event->position();
    const float xPx = static_cast<float>(pos.x() * dpr);
    const float yPx = static_cast<float>(pos.y() * dpr);
    const Qt::KeyboardModifiers mods = event->modifiers();

    // Shift+RightClick always bypasses terminal mouse capture and opens host context menu.
    if (event->button() == Qt::RightButton && (mods & Qt::ShiftModifier)) {
        emit contextMenuRequested(pos);
        event->accept();
        return;
    }

    // Ctrl+LeftClick activates allowed external URLs (OSC 8 or soft-wrapped plain-text URL).
    if (event->button() == Qt::LeftButton && (mods & Qt::ControlModifier)) {
        const QString rawUrl = m_session->urlAtPixel(xPx, yPx);
        if (!rawUrl.isEmpty()) {
            const QUrl url(rawUrl);
            if (khostty::vt::UrlScanner::isAllowedExternalUrl(url)) {
                emit urlActivated(url);
                if (m_openUrlsAutomatically) {
                    QDesktopServices::openUrl(url);
                }
                event->accept();
                return;
            }
        }
    }

    const bool bypassMouse = (mods & Qt::ShiftModifier) != 0;
    if (m_session->isMouseTrackingActive() && !bypassMouse) {
        m_session->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS,
                             qtButtonToGhostty(event->button()),
                             qtModsToGhosttyMods(mods),
                             xPx,
                             yPx);
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        m_selecting = true;
        m_session->selectionPress(xPx, yPx, static_cast<uint64_t>(event->timestamp()) * 1'000'000ULL);
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(pos);
        event->accept();
        return;
    }

    event->ignore();
}

void TerminalItem::mouseReleaseEvent(QMouseEvent* event) {
    if (!m_session) {
        event->ignore();
        return;
    }
    const double dpr = currentDpr();
    const float xPx = static_cast<float>(event->position().x() * dpr);
    const float yPx = static_cast<float>(event->position().y() * dpr);

    if (m_selecting && event->button() == Qt::LeftButton) {
        m_selecting = false;
        m_session->selectionRelease(xPx, yPx);
        event->accept();
        return;
    }

    if (m_session->isMouseTrackingActive()) {
        m_session->sendMouse(GHOSTTY_MOUSE_ACTION_RELEASE,
                             qtButtonToGhostty(event->button()),
                             qtModsToGhosttyMods(event->modifiers()),
                             xPx,
                             yPx);
        event->accept();
        return;
    }
    event->ignore();
}

void TerminalItem::mouseMoveEvent(QMouseEvent* event) {
    if (!m_session) {
        event->ignore();
        return;
    }
    const double dpr = currentDpr();
    const float xPx = static_cast<float>(event->position().x() * dpr);
    const float yPx = static_cast<float>(event->position().y() * dpr);

    if (m_selecting) {
        const bool rect = (event->modifiers() & Qt::AltModifier) != 0;
        m_session->selectionDrag(xPx, yPx, rect);
        event->accept();
        return;
    }

    if (m_session->isMouseTrackingActive() && !(event->modifiers() & Qt::ShiftModifier)) {
        const auto btns = event->buttons();
        Qt::MouseButton activeBtn = Qt::NoButton;
        if (btns & Qt::LeftButton) {
            activeBtn = Qt::LeftButton;
        } else if (btns & Qt::MiddleButton) {
            activeBtn = Qt::MiddleButton;
        } else if (btns & Qt::RightButton) {
            activeBtn = Qt::RightButton;
        }
        m_session->sendMouse(GHOSTTY_MOUSE_ACTION_MOTION,
                             qtButtonToGhostty(activeBtn),
                             qtModsToGhosttyMods(event->modifiers()),
                             xPx,
                             yPx);
        event->accept();
        return;
    }
    event->ignore();
}

void TerminalItem::wheelEvent(QWheelEvent* event) {
    // Horizontal wheel/touchpad gestures OR Shift|Alt+Wheel MUST be ignored so parent pans Worklanes!
    const QPoint angle = event->angleDelta();
    const QPoint pixel = event->pixelDelta();
    const Qt::KeyboardModifiers mods = event->modifiers();
    const bool hasPanMod = (mods & (Qt::ShiftModifier | Qt::AltModifier)) != 0;
    const bool horizPixel = !pixel.isNull() && pixel.x() != 0 && std::abs(pixel.x()) >= std::abs(pixel.y());
    const bool horizAngle = angle.x() != 0 && std::abs(angle.x()) >= std::abs(angle.y());
    if (hasPanMod || horizPixel || horizAngle) {
        event->ignore();
        return;
    }

    if (!m_session || (angle.y() == 0 && pixel.y() == 0)) {
        event->ignore();
        return;
    }

    const int dy = (angle.y() != 0) ? angle.y() : pixel.y();
    if (m_session->isMouseTrackingActive()) {
        const double dpr = currentDpr();
        const float xPx = static_cast<float>(event->position().x() * dpr);
        const float yPx = static_cast<float>(event->position().y() * dpr);
        const GhosttyMouseButton btn = (dy > 0) ? GHOSTTY_MOUSE_BUTTON_FOUR : GHOSTTY_MOUSE_BUTTON_FIVE;
        m_session->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS, btn, qtModsToGhosttyMods(mods), xPx, yPx);
        event->accept();
        return;
    }

    const int lines = (dy > 0) ? -3 : 3;
    m_session->scrollViewportDelta(lines);
    event->accept();
}

void TerminalItem::focusInEvent(QFocusEvent* event) {
    QQuickItem::focusInEvent(event);
    m_blinkIdlePaused = false;
    m_cursorBlinkOn = true;
    updateBlinkTimerState(/*restartTimers=*/true);
    if (m_session) {
        m_session->sendFocus(true);
    }
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::focusOutEvent(QFocusEvent* event) {
    QQuickItem::focusOutEvent(event);
    m_blinkTimer.stop();
    m_blinkIdleTimer.stop();
    if (m_session) {
        m_session->sendFocus(false);
    }
    m_needsContentSync = true;
    scheduleRender();
}

void TerminalItem::inputMethodEvent(QInputMethodEvent* event) {
    if (!event) {
        return;
    }
    const QString commit = event->commitString();
    const QString preedit = event->preeditString();

    if (!commit.isEmpty() && m_session) {
        m_preedit = {};
        m_session->sendPreeditText(commit);
    }

    m_preedit.text = preedit;
    m_preedit.visible = !preedit.isEmpty();
    m_needsContentSync = true;
    scheduleRender();

    if (auto* im = QGuiApplication::inputMethod()) {
        im->update(Qt::ImCursorRectangle);
    }
    event->accept();
}

QVariant TerminalItem::inputMethodQuery(Qt::InputMethodQuery query) const {
    switch (query) {
    case Qt::ImEnabled:
        return m_session != nullptr;
    case Qt::ImCursorRectangle:
        return m_cursorRectLogical.isValid() ? m_cursorRectLogical : QRectF(0, 0, m_cellWidthPx / currentDpr(), m_cellHeightPx / currentDpr());
    case Qt::ImHints:
        return QVariant::fromValue(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText);
    default:
        return QQuickItem::inputMethodQuery(query);
    }
}

void TerminalItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        updateTerminalSize();
        m_needsContentSync = true;
        scheduleRender();
    }
}

void TerminalItem::itemChange(ItemChange change, const ItemChangeData& value) {
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange) {
        connectWindow(value.window);
    } else if (change == ItemDevicePixelRatioHasChanged) {
        updateTerminalSize();
        m_needsContentSync = true;
        scheduleRender();
    } else if (change == ItemVisibleHasChanged) {
        updateBlinkTimerState();
        if (value.boolValue && m_needsContentSync) {
            scheduleRender();
        }
    }
}

} // namespace khostty::render
