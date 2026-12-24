#include "render/window_rhi_context.h"
#include "render/render_types.h"

#include <QDebug>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>

#include <rhi/qrhi.h>
#include <rhi/qshader.h>

namespace khostty::render {

namespace {

QShader loadShader(const char* resourcePath) {
    QFile f(QString::fromLatin1(resourcePath));
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning() << "WindowRhiContext: failed to open shader resource:" << resourcePath;
        return {};
    }
    const QShader shader = QShader::fromSerialized(f.readAll());
    if (!shader.isValid()) {
        qWarning() << "WindowRhiContext: invalid serialized shader:" << resourcePath;
    }
    return shader;
}

QRhiGraphicsPipeline::TargetBlend premultipliedBlend() {
    QRhiGraphicsPipeline::TargetBlend blend{};
    blend.enable = true;
    blend.srcColor = QRhiGraphicsPipeline::One;
    blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    blend.opColor = QRhiGraphicsPipeline::Add;
    blend.srcAlpha = QRhiGraphicsPipeline::One;
    blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    blend.opAlpha = QRhiGraphicsPipeline::Add;
    return blend;
}

QMutex g_registryMutex;
QHash<QQuickWindow*, WindowRhiContext*> g_windowContexts;

} // namespace

WindowRhiContext* WindowRhiContext::forWindow(QQuickWindow* window) {
    if (!window) {
        return nullptr;
    }
    QMutexLocker lock(&g_registryMutex);
    if (auto it = g_windowContexts.constFind(window); it != g_windowContexts.constEnd()) {
        return it.value();
    }
    auto* ctx = new WindowRhiContext(nullptr);
    ctx->attachWindow(window);
    g_windowContexts.insert(window, ctx);
    QObject::connect(window, &QObject::destroyed, [window]() {
        WindowRhiContext* owned = nullptr;
        {
            QMutexLocker inner(&g_registryMutex);
            owned = g_windowContexts.take(window);
        }
        delete owned;
    });
    return ctx;
}

WindowRhiContext::WindowRhiContext(QObject* parent)
    : QObject(parent) {
}

WindowRhiContext::~WindowRhiContext() {
    releaseGpuResources();
}

void WindowRhiContext::attachWindow(QQuickWindow* window) {
    if (m_window == window) {
        return;
    }
    if (m_window) {
        disconnect(m_window, nullptr, this, nullptr);
    }
    m_window = window;
    if (!m_window) {
        return;
    }
    connect(m_window, &QQuickWindow::beforeRendering,
            this, &WindowRhiContext::onBeforeRendering,
            Qt::DirectConnection);
    connect(m_window, &QQuickWindow::sceneGraphInvalidated,
            this, &WindowRhiContext::onSceneGraphInvalidated,
            Qt::DirectConnection);
}

void WindowRhiContext::onBeforeRendering() {
    if (!m_initialized) {
        return;
    }
    // Grow/recreate atlas texture BEFORE any QSGRenderNode::prepare() binds it into an SRB.
    prepareAtlasTexture();
}

void WindowRhiContext::notifyIfAtlasReset() {
    uint64_t rc = 0;
    bool changed = false;
    {
        QMutexLocker lock(&m_fontMutex);
        rc = m_fontEngine.atlas().resetCount();
        if (rc != m_lastResetCount) {
            m_lastResetCount = rc;
            changed = true;
        }
    }
    if (changed) {
        emit atlasReset();
    }
}

bool WindowRhiContext::prepareAtlasTexture() {
    if (!m_rhi || !m_initialized) {
        return false;
    }
    uint16_t atlasW = 0;
    uint16_t atlasH = 0;
    {
        QMutexLocker lock(&m_fontMutex);
        const auto& atlas = m_fontEngine.atlas();
        atlasW = atlas.width();
        atlasH = atlas.height();
    }
    const bool sizeMismatch = !m_atlasTexture ||
                              m_atlasTexture->pixelSize() != QSize(atlasW, atlasH);
    if (!sizeMismatch) {
        return false;
    }
    return recreateAtlasTexture(atlasW, atlasH);
}

void WindowRhiContext::onSceneGraphInvalidated() {
    releaseGpuResources();
}

bool WindowRhiContext::ensureInitialized(QRhi* rhi, QRhiRenderPassDescriptor* rpDesc, int sampleCount) {
    if (!rhi || !rpDesc) {
        return false;
    }
    if (m_initialized && m_rhi == rhi && m_sampleCount == sampleCount) {
        return true;
    }
    releaseGpuResources();
    m_rhi = rhi;
    m_sampleCount = std::max(1, sampleCount);

    // Static unit quad vertices: (0,0), (1,0), (0,1), (1,1) as triangle strip.
    static constexpr float kQuadVerts[8] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        1.0f, 1.0f,
    };
    m_unitQuadBuffer.reset(m_rhi->newBuffer(QRhiBuffer::Immutable,
                                            QRhiBuffer::VertexBuffer,
                                            sizeof(kQuadVerts)));
    if (!m_unitQuadBuffer->create()) {
        qWarning() << "WindowRhiContext: failed to create unit quad buffer";
        releaseGpuResources();
        return false;
    }
    m_quadUploaded = false;

    m_atlasSampler.reset(m_rhi->newSampler(QRhiSampler::Nearest,
                                           QRhiSampler::Nearest,
                                           QRhiSampler::None,
                                           QRhiSampler::ClampToEdge,
                                           QRhiSampler::ClampToEdge));
    if (!m_atlasSampler->create()) {
        qWarning() << "WindowRhiContext: failed to create atlas sampler";
        releaseGpuResources();
        return false;
    }

    uint16_t atlasW = 0;
    uint16_t atlasH = 0;
    {
        QMutexLocker lock(&m_fontMutex);
        const auto& atlas = m_fontEngine.atlas();
        atlasW = atlas.width();
        atlasH = atlas.height();
    }
    if (!recreateAtlasTexture(atlasW, atlasH)) {
        qWarning() << "WindowRhiContext: failed to create atlas texture" << atlasW << "x" << atlasH;
        releaseGpuResources();
        return false;
    }

    if (!createPipelines(rpDesc, m_sampleCount)) {
        qWarning() << "WindowRhiContext: failed to create graphics pipelines";
        releaseGpuResources();
        return false;
    }

    m_initialized = true;
    return true;
}

bool WindowRhiContext::recreateAtlasTexture(uint16_t w, uint16_t h) {
    if (!m_rhi || w == 0 || h == 0) {
        return false;
    }
    m_atlasTexture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(w, h), 1, {}));
    if (!m_atlasTexture->create()) {
        qWarning() << "WindowRhiContext: QRhiTexture::create() failed for atlas" << w << "x" << h;
        m_atlasTexture.reset();
        return false;
    }
    m_atlasNeedsFullUpload = true;
    ++m_gpuAtlasGeneration;
    return true;
}

bool WindowRhiContext::createPipelines(QRhiRenderPassDescriptor* rpDesc, int sampleCount) {
    const QShader bgVert = loadShader(":/khostty/shaders/cell_bg.vert.qsb");
    const QShader bgFrag = loadShader(":/khostty/shaders/cell_bg.frag.qsb");
    const QShader textVert = loadShader(":/khostty/shaders/cell_text.vert.qsb");
    const QShader textFrag = loadShader(":/khostty/shaders/cell_text.frag.qsb");
    if (!bgVert.isValid() || !bgFrag.isValid() || !textVert.isValid() || !textFrag.isValid()) {
        return false;
    }

    // Background / decoration / cursor pipeline
    m_bgSrbLayout.reset(m_rhi->newShaderResourceBindings());
    m_bgSrbLayout->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, nullptr),
    });
    if (!m_bgSrbLayout->create()) {
        qWarning() << "WindowRhiContext: failed to create bg SRB layout";
        return false;
    }

    m_bgPipeline.reset(m_rhi->newGraphicsPipeline());
    m_bgPipeline->setShaderStages({
        {QRhiShaderStage::Vertex, bgVert},
        {QRhiShaderStage::Fragment, bgFrag},
    });
    m_bgPipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    m_bgPipeline->setFlags(QRhiGraphicsPipeline::UsesScissor);
    m_bgPipeline->setTargetBlends({premultipliedBlend()});
    m_bgPipeline->setSampleCount(sampleCount);
    m_bgPipeline->setDepthTest(false);
    m_bgPipeline->setDepthWrite(false);

    QRhiVertexInputLayout bgLayout;
    bgLayout.setBindings({
        {2 * sizeof(float), QRhiVertexInputBinding::PerVertex},
        {sizeof(BgInstance), QRhiVertexInputBinding::PerInstance},
    });
    bgLayout.setAttributes({
        {0, 0, QRhiVertexInputAttribute::Float2, 0},
        {1, 1, QRhiVertexInputAttribute::Float4, offsetof(BgInstance, rect)},
        {1, 2, QRhiVertexInputAttribute::Float4, offsetof(BgInstance, color)},
        {1, 3, QRhiVertexInputAttribute::Float4, offsetof(BgInstance, params)},
    });
    m_bgPipeline->setVertexInputLayout(bgLayout);
    m_bgPipeline->setShaderResourceBindings(m_bgSrbLayout.get());
    m_bgPipeline->setRenderPassDescriptor(rpDesc);
    if (!m_bgPipeline->create()) {
        qWarning() << "WindowRhiContext: failed to create bg graphics pipeline";
        return false;
    }

    // Instanced text / sprite / emoji pipeline
    m_textSrbLayout.reset(m_rhi->newShaderResourceBindings());
    m_textSrbLayout->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(
            0,
            QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
            nullptr),
        QRhiShaderResourceBinding::sampledTexture(
            1,
            QRhiShaderResourceBinding::FragmentStage,
            m_atlasTexture.get(),
            m_atlasSampler.get()),
    });
    if (!m_textSrbLayout->create()) {
        qWarning() << "WindowRhiContext: failed to create text SRB layout";
        return false;
    }

    m_textPipeline.reset(m_rhi->newGraphicsPipeline());
    m_textPipeline->setShaderStages({
        {QRhiShaderStage::Vertex, textVert},
        {QRhiShaderStage::Fragment, textFrag},
    });
    m_textPipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    m_textPipeline->setFlags(QRhiGraphicsPipeline::UsesScissor);
    m_textPipeline->setTargetBlends({premultipliedBlend()});
    m_textPipeline->setSampleCount(sampleCount);
    m_textPipeline->setDepthTest(false);
    m_textPipeline->setDepthWrite(false);

    QRhiVertexInputLayout textLayout;
    textLayout.setBindings({
        {2 * sizeof(float), QRhiVertexInputBinding::PerVertex},
        {sizeof(TextInstance), QRhiVertexInputBinding::PerInstance},
    });
    textLayout.setAttributes({
        {0, 0, QRhiVertexInputAttribute::Float2, 0},
        {1, 1, QRhiVertexInputAttribute::Float4, offsetof(TextInstance, destRect)},
        {1, 2, QRhiVertexInputAttribute::Float4, offsetof(TextInstance, atlasRect)},
        {1, 3, QRhiVertexInputAttribute::Float4, offsetof(TextInstance, fgColor)},
        {1, 4, QRhiVertexInputAttribute::Float4, offsetof(TextInstance, bgColor)},
        {1, 5, QRhiVertexInputAttribute::Float2, offsetof(TextInstance, flags)},
    });
    m_textPipeline->setVertexInputLayout(textLayout);
    m_textPipeline->setShaderResourceBindings(m_textSrbLayout.get());
    m_textPipeline->setRenderPassDescriptor(rpDesc);
    if (!m_textPipeline->create()) {
        qWarning() << "WindowRhiContext: failed to create text graphics pipeline";
        return false;
    }

    return true;
}

void WindowRhiContext::flushAtlas(QRhiCommandBuffer* cb) {
    if (!m_rhi || !cb || !m_initialized) {
        return;
    }

    const bool needQuad = !m_quadUploaded && m_unitQuadBuffer;
    uint16_t atlasW = 0;
    uint16_t atlasH = 0;
    bool sizeMismatch = false;
    bool needFull = false;
    bool hasDirty = false;

    {
        QMutexLocker lock(&m_fontMutex);
        auto& atlas = m_fontEngine.atlas();
        atlasW = atlas.width();
        atlasH = atlas.height();
        sizeMismatch = !m_atlasTexture ||
                       m_atlasTexture->pixelSize() != QSize(atlasW, atlasH);
        if (!sizeMismatch) {
            needFull = m_atlasNeedsFullUpload || atlas.needsTextureRecreate() || atlas.needsFullUpload();
            hasDirty = atlas.hasPendingUploads();
        }
    }

    if (sizeMismatch) {
        // When window-attached, texture recreation runs in beforeRendering/prepare()
        // BEFORE any node binds m_atlasTexture into its SRB — never destroy it here.
        if (m_window) {
            return;
        }
        if (!recreateAtlasTexture(atlasW, atlasH)) {
            return;
        }
        needFull = true;
    }

    if (!needQuad && !needFull && !hasDirty) {
        return;
    }

    QByteArray fullPixels;
    std::vector<khostty::font::PendingUpload> uploads;
    {
        QMutexLocker lock(&m_fontMutex);
        auto& atlas = m_fontEngine.atlas();
        atlasW = atlas.width();
        atlasH = atlas.height();
        if (m_atlasTexture && m_atlasTexture->pixelSize() == QSize(atlasW, atlasH)) {
            if (needFull) {
                fullPixels = atlas.backingPixels();
                (void)atlas.takePendingUploads();
                atlas.clearTextureDirtyFlags();
                m_atlasNeedsFullUpload = false;
            } else if (hasDirty) {
                uploads = atlas.takePendingUploads();
                atlas.clearTextureDirtyFlags();
            }
        } else {
            needFull = false;
            hasDirty = false;
        }
    }

    if (!needQuad && fullPixels.isEmpty() && uploads.empty()) {
        return;
    }

    QRhiResourceUpdateBatch* batch = m_rhi->nextResourceUpdateBatch();

    if (needQuad) {
        static constexpr float kQuadVerts[8] = {
            0.0f, 0.0f,
            1.0f, 0.0f,
            0.0f, 1.0f,
            1.0f, 1.0f,
        };
        batch->uploadStaticBuffer(m_unitQuadBuffer.get(), 0, sizeof(kQuadVerts), kQuadVerts);
        m_quadUploaded = true;
    }

    if (!fullPixels.isEmpty() && m_atlasTexture) {
        QRhiTextureSubresourceUploadDescription desc(fullPixels.constData(), static_cast<quint32>(fullPixels.size()));
        desc.setSourceSize(QSize(atlasW, atlasH));
        desc.setDestinationTopLeft(QPoint(0, 0));
        batch->uploadTexture(m_atlasTexture.get(), QRhiTextureUploadDescription({{0, 0, desc}}));
    } else if (!uploads.empty() && m_atlasTexture) {
        for (const auto& u : uploads) {
            if (u.width == 0 || u.height == 0 || u.rgbaPixels.isEmpty()) {
                continue;
            }
            QRhiTextureSubresourceUploadDescription desc(u.rgbaPixels.constData(),
                                                         static_cast<quint32>(u.rgbaPixels.size()));
            desc.setSourceSize(QSize(u.width, u.height));
            desc.setDestinationTopLeft(QPoint(u.x, u.y));
            batch->uploadTexture(m_atlasTexture.get(), QRhiTextureUploadDescription({{0, 0, desc}}));
        }
    }

    cb->resourceUpdate(batch);
    ++m_flushCount;
}

void WindowRhiContext::releaseGpuResources() {
    m_bgPipeline.reset();
    m_textPipeline.reset();
    m_bgSrbLayout.reset();
    m_textSrbLayout.reset();
    m_atlasSampler.reset();
    m_atlasTexture.reset();
    m_unitQuadBuffer.reset();
    m_rhi = nullptr;
    m_initialized = false;
    m_quadUploaded = false;
    m_atlasNeedsFullUpload = false;
}

} // namespace khostty::render
