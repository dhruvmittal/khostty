#pragma once

#include "render/render_types.h"
#include "vt/terminal_session.h"

#include <QColor>
#include <QPointF>
#include <QQuickWindow>
#include <QRectF>
#include <QSGRenderNode>
#include <QString>

#include <cstdint>
#include <memory>
#include <vector>

QT_BEGIN_NAMESPACE
class QRhiBuffer;
class QRhiShaderResourceBindings;
QT_END_NAMESPACE

namespace khostty::render {

class WindowRhiContext;

struct RenderPalette {
    QColor defaultFg = QColor(0xee, 0xee, 0xee);
    QColor defaultBg = QColor(0x18, 0x18, 0x1b);
    QColor cursorColor = QColor(0xee, 0xee, 0xee);
    QColor selectionBg = QColor(0x3b, 0x82, 0xf6, 0x99);
    QColor searchMatchBg = QColor(0xf5, 0x9e, 0x0b, 0x80);
    QColor searchSelectedBg = QColor(0xf9, 0x73, 0x16, 0xcc);
    float backgroundOpacity = 1.0f;
    float minContrast = 1.0f;
};

struct PreeditOverlay {
    QString text;
    int cursorPos = 0;
    bool visible = false;
};

/**
 * Single-pass QSGRenderNode rendering a TerminalSession using WindowRhiContext.
 *
 * Invariants:
 *  - flags(): BoundedRectRendering | DepthAwareRendering (never OpaqueRendering when opacity < 1).
 *  - changedStates(): ScissorState | BlendState | ViewportState.
 *  - Uses UsesScissor pipelines and binds cb->setScissor() when state->scissorEnabled().
 *  - Multiplies (*state->projectionMatrix()) * (*matrix()).
 *  - Snaps grid top-left origin to integer physical pixels.
 *  - Uses TerminalSession::syncRenderState() (never reverses lock order).
 *  - NEVER calls cb->resourceUpdate() inside render().
 */
class TerminalRenderNode : public QSGRenderNode {
public:
    TerminalRenderNode(QQuickWindow* window, WindowRhiContext* ctx);
    ~TerminalRenderNode() override;

    void setSession(std::shared_ptr<khostty::vt::TerminalSession> session);
    void setBounds(const QRectF& logicalRect, double dpr);
    void setPalette(const RenderPalette& palette);
    void setPreedit(const PreeditOverlay& preedit);
    void setCursorBlinkVisible(bool visible);
    void setItemFocused(bool focused);

    /**
     * Snapshot terminal render state and build CPU instance buffers + queue atlas uploads.
     * Safe to call during QQuickItem::updatePaintNode() (before beforeRenderPassRecording).
     */
    void syncFromSession();

    /**
     * Latest cursor rectangle in item-local logical coordinates (for Wayland IME ImCursorRectangle).
     */
    [[nodiscard]] QRectF cursorRectLogical() const { return m_cursorRectLogical; }

    /**
     * Count of completed render() calls (for idle occlusion testing).
     */
    [[nodiscard]] uint64_t renderCallCount() const { return m_renderCallCount; }

    // QSGRenderNode overrides
    StateFlags changedStates() const override;
    RenderingFlags flags() const override;
    QRectF rect() const override;
    void prepare() override;
    void render(const RenderState* state) override;
    void releaseResources() override;

    /**
     * Utility: snap a logical point to integer physical pixels and return delta in physical pixels.
     */
    static QPointF snapOriginDeltaPx(const QPointF& sceneOriginLogical, double dpr) noexcept;

private:
    void buildInstancesFromRenderState(GhosttyRenderState rs, const khostty::vt::RenderSnapshotMeta& meta);
    void ensureNodeBuffers();
    void ensureSrbs();

    QQuickWindow* m_window = nullptr;
    WindowRhiContext* m_ctx = nullptr;
    std::shared_ptr<khostty::vt::TerminalSession> m_session;

    QRectF m_logicalRect;
    double m_dpr = 1.0;
    RenderPalette m_palette{};
    PreeditOverlay m_preedit{};
    bool m_cursorBlinkVisible = true;
    bool m_itemFocused = false;
    QRectF m_cursorRectLogical;

    // Reusable libghostty-vt render state iterators (zero per-frame heap churn).
    GhosttyRenderStateRowIterator m_rowIter = nullptr;
    GhosttyRenderStateRowCells m_rowCells = nullptr;

    // CPU staging buffers uploaded in prepare().
    std::vector<BgInstance> m_bgInstances;
    std::vector<TextInstance> m_textInstances;
    bool m_instancesDirty = true;

    // GPU per-node buffers and SRBs.
    std::unique_ptr<QRhiBuffer> m_uniformBuffer;
    std::unique_ptr<QRhiBuffer> m_bgInstanceBuffer;
    std::unique_ptr<QRhiBuffer> m_textInstanceBuffer;
    size_t m_bgCapacityBytes = 0;
    size_t m_textCapacityBytes = 0;
    std::unique_ptr<QRhiShaderResourceBindings> m_bgSrb;
    std::unique_ptr<QRhiShaderResourceBindings> m_textSrb;
    uint64_t m_boundAtlasGeneration = 0;

    uint32_t m_bgInstanceCount = 0;
    uint32_t m_textInstanceCount = 0;
    uint64_t m_renderCallCount = 0;
};

} // namespace khostty::render
