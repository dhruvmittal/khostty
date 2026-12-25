#pragma once

#include "font/font_metrics.h"
#include "render/render_types.h"
#include "vt/terminal_session.h"

#include <QColor>
#include <QPointF>
#include <QQuickWindow>
#include <QRectF>
#include <QSGRenderNode>
#include <QString>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

QT_BEGIN_NAMESPACE
class QRhiBuffer;
class QRhiShaderResourceBindings;
QT_END_NAMESPACE

namespace khostty::font {
class FontEngine;
} // namespace khostty::font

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
     * Fast path when only cursor blink visibility may have toggled (no VT/layout/palette change).
     * Falls back to syncFromSession() if cache is invalid or a full rebuild is required.
     */
    void syncBlinkOnly();

    /**
     * Latest cursor rectangle in item-local logical coordinates (for Wayland IME ImCursorRectangle).
     */
    [[nodiscard]] QRectF cursorRectLogical() const { return m_cursorRectLogical; }

    /**
     * Whether the last synced terminal cursor state is both visible and blinking.
     */
    [[nodiscard]] bool cursorShouldBlink() const { return m_cursorShouldBlink; }

    /**
     * Count of completed render() calls (for idle occlusion testing) and sync diagnostics.
     */
    [[nodiscard]] uint64_t renderCallCount() const { return m_renderCallCount; }
    [[nodiscard]] uint64_t fullRebuildCount() const { return m_fullRebuildCount; }
    [[nodiscard]] uint64_t partialRebuildCount() const { return m_partialRebuildCount; }
    [[nodiscard]] uint64_t rebuiltRowCount() const { return m_rebuiltRowCount; }
    [[nodiscard]] uint64_t blinkPatchCount() const { return m_blinkPatchCount; }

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
    struct CursorTextPatch {
        size_t instanceIndex = 0;
        float fgOff[4]{};
        float bgOff[4]{};
        float fgOn[4]{};
        float bgOn[4]{};
    };

    struct CachedRow {
        std::vector<BgInstance> bgInstances;
        std::vector<TextInstance> textInstances;
        size_t cursorBgLocalIndex = kNoCursorIndex;
        BgInstance cursorBgOn{};
        BgInstance cursorBgOff{};
        std::vector<CursorTextPatch> cursorTextPatches; // local indices into textInstances
        bool hasSelection = false;
        uint16_t selStartX = 0;
        uint16_t selEndX = 0;
        uint64_t searchHash = 0;
        bool valid = false;
    };

    static constexpr size_t kNoCursorIndex = std::numeric_limits<size_t>::max();

    void buildInstancesFromRenderState(GhosttyRenderState rs, const khostty::vt::RenderSnapshotMeta& meta);
    void applyCursorBlinkPatch(bool visible);
    void flattenCachedRows(float fullW,
                           float fullH,
                           float cellW,
                           float cellH,
                           const QColor& defaultFg,
                           const QColor& defaultBg,
                           const QColor& cursorColor,
                           float bgAlpha,
                           bool cursorInViewport,
                           int cursorX,
                           int cursorY,
                           const GhosttyRenderStateCursor& cursor,
                           bool drawSolidCursor,
                           bool drawHollowCursor,
                           bool hasBlockCursorSlot,
                           khostty::font::FontEngine& fe);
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
    bool m_appliedCursorBlinkVisible = true;
    bool m_cursorShouldBlink = false;
    bool m_cursorBlinks = false;
    bool m_itemFocused = false;
    QRectF m_cursorRectLogical;

    // Reusable libghostty-vt render state iterators (zero per-frame heap churn).
    GhosttyRenderStateRowIterator m_rowIter = nullptr;
    GhosttyRenderStateRowCells m_rowCells = nullptr;

    // CPU staging buffers uploaded in prepare().
    std::vector<BgInstance> m_bgInstances;
    std::vector<TextInstance> m_textInstances;
    bool m_instancesDirty = true;
    bool m_fullRebuildRequired = true;
    bool m_hasValidCache = false;
    bool m_fullUploadDirty = true;
    bool m_bgPatchDirty = false;
    bool m_textPatchDirty = false;
    bool m_bgUploadedOnce = false;
    bool m_textUploadedOnce = false;

    // O(1) cursor-blink patch metadata populated on full build.
    size_t m_cursorBgIndex = kNoCursorIndex;
    BgInstance m_cursorBgOn{};
    BgInstance m_cursorBgOff{};
    std::vector<CursorTextPatch> m_cursorTextPatches;

    // Per-row incremental render cache and reusable scratch buffers (zero per-frame heap churn).
    std::vector<CachedRow> m_cachedRows;
    std::vector<khostty::font::CellInput> m_scratchRowInputs;
    std::vector<khostty::font::ShapedGlyph> m_scratchRowGlyphs;
    std::vector<uint8_t> m_scratchRowDirty;
    std::vector<std::vector<khostty::vt::RenderSnapshotMeta::SearchViewportMatch>> m_scratchSearchByRow;

    // Cached snapshot metadata to detect non-blink changes cleanly.
    uint16_t m_cachedCols = 0;
    uint16_t m_cachedRowsCount = 0;
    bool m_cachedCursorInViewport = false;
    int m_cachedCursorX = -1;
    int m_cachedCursorY = -1;
    GhosttyCursorStyle m_cachedCursorStyle = GHOSTTY_CURSOR_STYLE_BLOCK;
    bool m_cachedCursorBlinking = false;
    bool m_cachedCursorWideTail = false;
    bool m_cachedCursorFocused = false;
    QColor m_cachedDefaultFg;
    QColor m_cachedDefaultBg;
    QColor m_cachedCursorColor;
    std::array<GhosttyColorRgb, 256> m_cachedPalette256{};
    bool m_cachedHasColors = false;
    float m_cachedCellW = 0.0f;
    float m_cachedCellH = 0.0f;
    uint64_t m_cachedAtlasGeneration = 0;
    uint64_t m_cachedAtlasResetCount = 0;
    std::vector<khostty::vt::RenderSnapshotMeta::SearchViewportMatch> m_cachedSearchMatches;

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
    uint64_t m_fullRebuildCount = 0;
    uint64_t m_partialRebuildCount = 0;
    uint64_t m_rebuiltRowCount = 0;
    uint64_t m_blinkPatchCount = 0;
};

} // namespace khostty::render
