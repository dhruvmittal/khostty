#pragma once

#include "font/font_engine.h"

#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>

#include <cstdint>
#include <memory>

QT_BEGIN_NAMESPACE
class QRhi;
class QRhiBuffer;
class QRhiCommandBuffer;
class QRhiGraphicsPipeline;
class QRhiRenderPassDescriptor;
class QRhiResourceUpdateBatch;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;
QT_END_NAMESPACE

namespace khostty::render {

/**
 * Per-QQuickWindow shared GPU state:
 *  - One FontEngine (FreeType/HarfBuzz/Fontconfig isolated per window)
 *  - One RGBA8 UNORM GlyphAtlas texture + Nearest sampler
 *  - Shared unit quad vertex buffer
 *  - Shared cell_bg and cell_text QRhiGraphicsPipelines (UsesScissor, premultiplied blend)
 *
 * Flushes ALL dirty-rect atlas uploads & resizes ONCE per frame from
 * TerminalRenderNode::prepare() using QSGRenderNode::commandBuffer()
 * (never inside QSGRenderNode::render()).
 * Releases all GPU resources cleanly on QQuickWindow::sceneGraphInvalidated.
 */
class WindowRhiContext : public QObject {
    Q_OBJECT

public:
    /**
     * Retrieve or create the WindowRhiContext bound to a QQuickWindow.
     * Returned pointer is owned by the registry and destroyed when the window is destroyed.
     */
    static WindowRhiContext* forWindow(QQuickWindow* window);

    /**
     * Construct a standalone context (e.g. for headless offscreen QRhi tests).
     */
    explicit WindowRhiContext(QObject* parent = nullptr);
    ~WindowRhiContext() override;

    WindowRhiContext(const WindowRhiContext&) = delete;
    WindowRhiContext& operator=(const WindowRhiContext&) = delete;

    /**
     * Initialize GPU pipelines and shared resources against the given QRhi and render pass descriptor.
     * Safe to call repeatedly; rebuilds only when rhi or sampleCount changes.
     */
    bool ensureInitialized(QRhi* rhi, QRhiRenderPassDescriptor* rpDesc, int sampleCount = 1);

    /**
     * Ensure m_atlasTexture exists and matches the CPU GlyphAtlas dimensions.
     * MUST be called BEFORE any TerminalRenderNode binds m_atlasTexture into its SRB
     * (i.e. inside beforeRendering / prepare(), NEVER inside beforeRenderPassRecording).
     */
    bool prepareAtlasTexture();

    /**
     * Flush ALL pending glyph atlas dirty sub-rect uploads onto `cb` using the
     * already-sized m_atlasTexture. NEVER destroys/replaces m_atlasTexture when
     * attached to a QQuickWindow (preventing dangling SRB texture pointers after prepare()).
     * MUST be called outside a render pass (TerminalRenderNode::prepare() or before beginPass).
     */
    void flushAtlas(QRhiCommandBuffer* cb);

    /**
     * Detect if GlyphAtlas::reset() fired (e.g. full at 4096x4096) and emit atlasReset()
     * so sibling TerminalItems re-shape instead of referencing evicted atlas pixels.
     */
    void notifyIfAtlasReset();

    /**
     * Destroy all QRhi GPU resources (called on sceneGraphInvalidated).
     * Keeps CPU FontEngine & GlyphAtlas backing pixels intact so next init re-uploads cleanly.
     */
    void releaseGpuResources();

    [[nodiscard]] bool isReady() const { return m_initialized && m_rhi != nullptr; }
    [[nodiscard]] QRhi* rhi() const { return m_rhi; }
    [[nodiscard]] QMutex& fontMutex() const { return m_fontMutex; }
    [[nodiscard]] khostty::font::FontEngine& fontEngine() { return m_fontEngine; }
    [[nodiscard]] const khostty::font::FontEngine& fontEngine() const { return m_fontEngine; }

    [[nodiscard]] QRhiTexture* atlasTexture() const { return m_atlasTexture.get(); }
    [[nodiscard]] QRhiSampler* atlasSampler() const { return m_atlasSampler.get(); }
    [[nodiscard]] QRhiBuffer* unitQuadBuffer() const { return m_unitQuadBuffer.get(); }
    [[nodiscard]] QRhiGraphicsPipeline* bgPipeline() const { return m_bgPipeline.get(); }
    [[nodiscard]] QRhiGraphicsPipeline* textPipeline() const { return m_textPipeline.get(); }
    [[nodiscard]] QRhiShaderResourceBindings* bgSrbLayout() const { return m_bgSrbLayout.get(); }
    [[nodiscard]] QRhiShaderResourceBindings* textSrbLayout() const { return m_textSrbLayout.get(); }

    /**
     * Increments every time m_atlasTexture is created or replaced.
     * TerminalRenderNode caches this and rebinds its SRBs when it changes.
     */
    [[nodiscard]] uint64_t gpuAtlasGeneration() const { return m_gpuAtlasGeneration; }

    /**
     * Stats counter for testing: number of atlas flushes performed.
     */
    [[nodiscard]] uint64_t flushCount() const { return m_flushCount; }

    /**
     * Attach beforeRendering / sceneGraphInvalidated hooks to a QQuickWindow.
     */
    void attachWindow(QQuickWindow* window);

signals:
    void atlasReset();

private:
    void onBeforeRendering();
    void onSceneGraphInvalidated();
    bool createPipelines(QRhiRenderPassDescriptor* rpDesc, int sampleCount);
    bool recreateAtlasTexture(uint16_t w, uint16_t h);

    QPointer<QQuickWindow> m_window;
    QRhi* m_rhi = nullptr;
    int m_sampleCount = 1;
    bool m_initialized = false;
    bool m_quadUploaded = false;
    bool m_atlasNeedsFullUpload = false;

    mutable QMutex m_fontMutex;
    khostty::font::FontEngine m_fontEngine;

    std::unique_ptr<QRhiBuffer> m_unitQuadBuffer;
    std::unique_ptr<QRhiTexture> m_atlasTexture;
    std::unique_ptr<QRhiSampler> m_atlasSampler;
    std::unique_ptr<QRhiShaderResourceBindings> m_bgSrbLayout;
    std::unique_ptr<QRhiShaderResourceBindings> m_textSrbLayout;
    std::unique_ptr<QRhiGraphicsPipeline> m_bgPipeline;
    std::unique_ptr<QRhiGraphicsPipeline> m_textPipeline;

    uint64_t m_gpuAtlasGeneration = 0;
    uint64_t m_lastResetCount = 0;
    uint64_t m_flushCount = 0;
};

} // namespace khostty::render
