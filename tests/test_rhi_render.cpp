#include "render/key_map.h"
#include "render/render_types.h"
#include "render/terminal_item.h"
#include "render/terminal_render_node.h"
#include "render/window_rhi_context.h"

#include <QColor>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QQuickGraphicsDevice>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QTest>
#include <QTimer>
#include <QWheelEvent>

#include <cmath>
#include <cstring>
#include <memory>
#include <rhi/qrhi.h>

using namespace khostty::render;

namespace {

class NullTransport : public khostty::vt::ITerminalTransport {
public:
    bool write(QByteArrayView data) override {
        written.append(data.constData(), data.size());
        return true;
    }
    void resize(uint16_t cols, uint16_t rows, uint32_t wPx, uint32_t hPx) override {
        lastCols = cols;
        lastRows = rows;
        lastWPx = wPx;
        lastHPx = hPx;
        ++resizeCount;
    }
    pid_t foregroundPid() const override { return -1; }
    bool hasForegroundProcess() const override { return false; }
    bool isPasswordPrompt() const override { return false; }
    void close() override {}
    void setDataCallback(DataCallback) override {}
    void setExitCallback(ExitCallback) override {}

    QByteArray written;
    uint16_t lastCols = 0;
    uint16_t lastRows = 0;
    uint32_t lastWPx = 0;
    uint32_t lastHPx = 0;
    int resizeCount = 0;
};

std::unique_ptr<QRhi> createHeadlessRhi() {
#if QT_CONFIG(vulkan)
    if (qEnvironmentVariableIsEmpty("VK_ICD_FILENAMES")) {
        const QString lvp = QStringLiteral("/run/opengl-driver/share/vulkan/icd.d/lvp_icd.x86_64.json");
        if (QFile::exists(lvp)) {
            qputenv("VK_ICD_FILENAMES", lvp.toUtf8());
        }
    }
    {
        static QVulkanInstance vkInst;
        static bool vkCreated = false;
        if (!vkCreated) {
            vkInst.setLayers({});
            vkCreated = vkInst.create();
        }
        if (vkCreated) {
            QRhiVulkanInitParams params{};
            params.inst = &vkInst;
            std::unique_ptr<QRhi> rhi(QRhi::create(QRhi::Vulkan, &params));
            if (rhi) {
                return rhi;
            }
        }
    }
#endif
    {
        QSurfaceFormat fmt;
        fmt.setVersion(3, 3);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
        fmt.setRenderableType(QSurfaceFormat::OpenGL);
        QRhiGles2InitParams params{};
        params.format = fmt;
        params.fallbackSurface = QRhiGles2InitParams::newFallbackSurface(fmt);
        std::unique_ptr<QRhi> rhi(QRhi::create(QRhi::OpenGLES2, &params));
        if (rhi && rhi->isFeatureSupported(QRhi::Instancing)) {
            return rhi;
        }
    }
    {
        QRhiGles2InitParams params{};
        params.fallbackSurface = QRhiGles2InitParams::newFallbackSurface();
        std::unique_ptr<QRhi> rhi(QRhi::create(QRhi::OpenGLES2, &params));
        if (rhi) {
            return rhi;
        }
    }
    return nullptr;
}

} // namespace

class TestRhiRender : public QObject {
    Q_OBJECT

private slots:
    void originSnappingAndKeyMap() {
        // Fractional DPR origin snapping places grid on exact integer physical pixels.
        const QPointF delta = TerminalRenderNode::snapOriginDeltaPx(QPointF(10.3, 20.7), 1.5);
        // 10.3 * 1.5 = 15.45 -> snap 15 -> delta -0.45
        // 20.7 * 1.5 = 31.05 -> snap 31 -> delta -0.05
        QVERIFY(std::fabs(delta.x() - (-0.45)) < 1e-4);
        QVERIFY(std::fabs(delta.y() - (-0.05)) < 1e-4);

        // Evdev key mapping (nativeScanCode = evdev + 8)
        QCOMPARE(evdevToGhosttyKey(30), GHOSTTY_KEY_A);
        QCOMPARE(evdevToGhosttyKey(1), GHOSTTY_KEY_ESCAPE);
        QCOMPARE(evdevToGhosttyKey(15), GHOSTTY_KEY_TAB);
        QCOMPARE(evdevToGhosttyKey(68), GHOSTTY_KEY_F10);
        QCOMPARE(qtKeyToGhosttyKey(Qt::Key_Backtab), GHOSTTY_KEY_TAB);

        // Strip C0 controls from UTF-8 text.
        QCOMPARE(sanitizeKeyUtf8(QStringLiteral("\x03hello\x7f!")), QStringLiteral("hello!"));

        // Shift consumed when producing uppercase text.
        QKeyEvent shiftA(QEvent::KeyPress, Qt::Key_A, Qt::ShiftModifier, QStringLiteral("A"));
        const GhosttyMods mods = qtModsToGhosttyMods(shiftA.modifiers());
        QVERIFY((mods & GHOSTTY_MODS_SHIFT) != 0);
        QVERIFY((computeConsumedMods(&shiftA, mods) & GHOSTTY_MODS_SHIFT) != 0);
    }

    void shortcutOverrideAndWheelGating() {
        TerminalItem item;
        item.setShortcutPredicate([](int key, Qt::KeyboardModifiers mods) {
            return key == Qt::Key_P && mods == (Qt::ControlModifier | Qt::ShiftModifier);
        });

        // Terminal-owned keys MUST be accepted by ShortcutOverride.
        for (auto pair : {
                 QPair{Qt::Key_Tab, Qt::KeyboardModifiers{Qt::NoModifier}},
                 QPair{Qt::Key_Backtab, Qt::KeyboardModifiers{Qt::ShiftModifier}},
                 QPair{Qt::Key_F, Qt::KeyboardModifiers{Qt::AltModifier}},
                 QPair{Qt::Key_F10, Qt::KeyboardModifiers{Qt::NoModifier}},
                 QPair{Qt::Key_C, Qt::KeyboardModifiers{Qt::ControlModifier}},
                 QPair{Qt::Key_Escape, Qt::KeyboardModifiers{Qt::NoModifier}},
             }) {
            QKeyEvent ov(QEvent::ShortcutOverride, pair.first, pair.second);
            ov.ignore();
            QCoreApplication::sendEvent(&item, &ov);
            QVERIFY2(ov.isAccepted(), qPrintable(QStringLiteral("Key %1 was not intercepted!").arg(pair.first)));
        }

        // Exact shortcutPredicate match MUST NOT be accepted (yields to host ActionRegistry).
        QKeyEvent pal(QEvent::ShortcutOverride, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
        pal.ignore();
        QCoreApplication::sendEvent(&item, &pal);
        QVERIFY(!pal.isAccepted());

        // Horizontal wheel and Shift|Alt+Wheel MUST be ignored so parent Flickable pans Worklanes.
        auto* rawT = new NullTransport();
        auto session = khostty::vt::TerminalSession::create(std::unique_ptr<khostty::vt::ITerminalTransport>(rawT));
        item.setSession(session);

        QWheelEvent hWheel(QPointF(20, 20), QPointF(20, 20), QPoint(120, 0), QPoint(120, 0),
                           Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        hWheel.accept();
        QCoreApplication::sendEvent(&item, &hWheel);
        QVERIFY(!hWheel.isAccepted());

        QWheelEvent shiftWheel(QPointF(20, 20), QPointF(20, 20), QPoint(0, 120), QPoint(0, 120),
                               Qt::NoButton, Qt::ShiftModifier, Qt::NoScrollPhase, false);
        shiftWheel.accept();
        QCoreApplication::sendEvent(&item, &shiftWheel);
        QVERIFY(!shiftWheel.isAccepted());

        // Pure horizontal touchpad pixelDelta (with zero angleDelta) MUST also be ignored.
        QWheelEvent hPixelWheel(QPointF(20, 20), QPointF(20, 20), QPoint(18, 0), QPoint(0, 0),
                                Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
        hPixelWheel.accept();
        QCoreApplication::sendEvent(&item, &hPixelWheel);
        QVERIFY(!hPixelWheel.isAccepted());

        // 0x0 resize suppression
        const int beforeResize = rawT->resizeCount;
        item.setSize(QSizeF(0, 0));
        QCOMPARE(rawT->resizeCount, beforeResize);

        // Occluded idle render count == 0
        item.setOccluded(true);
        QCOMPARE(item.renderCount(), uint64_t(0));
    }

    void headlessRhiBlendBlurAndBoxDrawing() {
        auto rhi = createHeadlessRhi();
        if (!rhi) {
            QSKIP("No headless Vulkan/lavapipe or OpenGLES2/llvmpipe driver available in sandbox");
        }
        if (!rhi->isFeatureSupported(QRhi::Instancing)) {
            QSKIP("Headless QRhi backend does not support instanced drawing");
        }

        const QSize rtSize(64, 64);
        std::unique_ptr<QRhiTexture> colorTex(
            rhi->newTexture(QRhiTexture::RGBA8, rtSize, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        QVERIFY(colorTex->create());
        std::unique_ptr<QRhiTextureRenderTarget> rt(rhi->newTextureRenderTarget({colorTex.get()}));
        std::unique_ptr<QRhiRenderPassDescriptor> rpDesc(rt->newCompatibleRenderPassDescriptor());
        rt->setRenderPassDescriptor(rpDesc.get());
        QVERIFY(rt->create());

        WindowRhiContext ctx;
        QVERIFY(ctx.ensureInitialized(rhi.get(), rpDesc.get(), 1));

        // Insert a test 50% coverage grayscale glyph (16x16), a 100% solid glyph (16x16),
        // and a horizontal box-drawing sprite across 2 adjacent cells.
        auto& atlas = ctx.fontEngine().atlas();
        const std::vector<uint8_t> halfAlpha(16 * 16, 128);
        const std::vector<uint8_t> fullAlpha(16 * 16, 255);
        const auto regHalf = atlas.insertGrayscale({9, 1, 16, 16, 0}, 16, 16, 0, 16, halfAlpha.data());
        const auto regFull = atlas.insertGrayscale({9, 2, 16, 16, 0}, 16, 16, 0, 16, fullAlpha.data());

        // Set up orthographic projection matching logical pixels (dpr = 1.0).
        QMatrix4x4 mvp = rhi->clipSpaceCorrMatrix();
        QMatrix4x4 ortho;
        ortho.ortho(0.0f, 64.0f, 64.0f, 0.0f, -1.0f, 1.0f);
        mvp *= ortho;

        UniformBlock u{};
        std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));
        u.atlasSize[0] = static_cast<float>(atlas.width());
        u.atlasSize[1] = static_cast<float>(atlas.height());
        u.dpr = 1.0f;
        u.minContrast = 1.0f;
        u.opacity = 1.0f;

        // Background quads:
        //  - (0, 0, 32, 32): opaque dark blue bg (20, 40, 80, 255) for linear-corrected blend test
        //  - (32, 0, 32, 32): translucent 50% bg (0, 0, 0, 128) for KWin blur premultiplied alpha test
        //  - (0, 32, 32, 32): opaque black bg for box-drawing alignment test
        std::vector<BgInstance> bgs(3);
        bgs[0] = {{0, 0, 32, 32}, {20.0f / 255.0f, 40.0f / 255.0f, 80.0f / 255.0f, 1.0f}, {0, 1, 16, 1}};
        bgs[1] = {{32, 0, 32, 32}, {0.0f, 0.0f, 0.0f, 0.5f}, {0, 1, 16, 1}};
        bgs[2] = {{0, 32, 32, 32}, {0.0f, 0.0f, 0.0f, 1.0f}, {0, 1, 16, 1}};

        // Text quads:
        //  - (4, 4, 16, 16): 50% coverage white glyph on opaque dark blue bg
        //  - (36, 4, 16, 16): 100% solid white glyph on 50% translucent bg -> MUST output alpha = 255!
        //  - (0, 38, 16, 4) + (16, 38, 16, 4): two adjacent horizontal sprites touching at x=16 (zero seam!)
        std::vector<TextInstance> texts(4);
        texts[0] = {{4, 4, 16, 16},
                    {float(regHalf.x), float(regHalf.y), float(regHalf.w), float(regHalf.h)},
                    {1, 1, 1, 1},
                    {20.0f / 255.0f, 40.0f / 255.0f, 80.0f / 255.0f, 1.0f},
                    {0, 1}};
        texts[1] = {{36, 4, 16, 16},
                    {float(regFull.x), float(regFull.y), float(regFull.w), float(regFull.h)},
                    {1, 1, 1, 1},
                    {0, 0, 0, 0.5f},
                    {0, 1}};
        texts[2] = {{0, 38, 16, 4},
                    {float(regFull.x), float(regFull.y), float(regFull.w), float(regFull.h)},
                    {1, 1, 1, 1},
                    {0, 0, 0, 1.0f},
                    {0, 1}};
        texts[3] = {{16, 38, 16, 4},
                    {float(regFull.x), float(regFull.y), float(regFull.w), float(regFull.h)},
                    {1, 1, 1, 1},
                    {0, 0, 0, 1.0f},
                    {0, 1}};

        std::unique_ptr<QRhiBuffer> uBuf(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(u)));
        std::unique_ptr<QRhiBuffer> bgBuf(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, bgs.size() * sizeof(BgInstance)));
        std::unique_ptr<QRhiBuffer> txBuf(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, texts.size() * sizeof(TextInstance)));
        QVERIFY(uBuf->create() && bgBuf->create() && txBuf->create());

        std::unique_ptr<QRhiShaderResourceBindings> bgSrb(rhi->newShaderResourceBindings());
        bgSrb->setBindings({QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, uBuf.get())});
        QVERIFY(bgSrb->create());

        std::unique_ptr<QRhiShaderResourceBindings> txSrb(rhi->newShaderResourceBindings());
        txSrb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, uBuf.get()),
            QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, ctx.atlasTexture(), ctx.atlasSampler()),
        });
        QVERIFY(txSrb->create());

        QRhiCommandBuffer* cb = nullptr;
        rhi->beginOffscreenFrame(&cb);
        ctx.flushAtlas(cb);

        auto* batch = rhi->nextResourceUpdateBatch();
        batch->updateDynamicBuffer(uBuf.get(), 0, sizeof(u), &u);
        batch->updateDynamicBuffer(bgBuf.get(), 0, bgs.size() * sizeof(BgInstance), bgs.data());
        batch->updateDynamicBuffer(txBuf.get(), 0, texts.size() * sizeof(TextInstance), texts.data());
        cb->resourceUpdate(batch);

        cb->beginPass(rt.get(), QColor(0, 0, 0, 0), {1.0f, 0});
        cb->setViewport(QRhiViewport(0, 0, rtSize.width(), rtSize.height()));
        cb->setScissor(QRhiScissor(0, 0, rtSize.width(), rtSize.height()));

        cb->setGraphicsPipeline(ctx.bgPipeline());
        cb->setShaderResources(bgSrb.get());
        const QRhiCommandBuffer::VertexInput bgIn[2] = {{ctx.unitQuadBuffer(), 0}, {bgBuf.get(), 0}};
        cb->setVertexInput(0, 2, bgIn);
        cb->draw(4, static_cast<quint32>(bgs.size()));

        cb->setGraphicsPipeline(ctx.textPipeline());
        cb->setShaderResources(txSrb.get());
        const QRhiCommandBuffer::VertexInput txIn[2] = {{ctx.unitQuadBuffer(), 0}, {txBuf.get(), 0}};
        cb->setVertexInput(0, 2, txIn);
        cb->draw(4, static_cast<quint32>(texts.size()));
        cb->endPass();

        QRhiReadbackResult rb;
        auto* readBatch = rhi->nextResourceUpdateBatch();
        readBatch->readBackTexture({colorTex.get()}, &rb);
        cb->resourceUpdate(readBatch);
        rhi->endOffscreenFrame();

        QCOMPARE(rb.pixelSize, rtSize);
        QVERIFY(!rb.data.isEmpty());
        QImage img(reinterpret_cast<const uchar*>(rb.data.constData()), rtSize.width(), rtSize.height(), QImage::Format_RGBA8888);
        if (rhi->isYUpInFramebuffer()) {
            img = img.flipped();
        }

        // 1. Linear-corrected blend check at (12, 12) (50% white glyph on rgb(20,40,80))
        const QRgb blendedPx = img.pixel(12, 12);
        const QRgb transBgPx = img.pixel(33, 1);
        const QRgb solidGlyphPx = img.pixel(44, 12);
        const QRgb boxLeft = img.pixel(15, 40);
        const QRgb boxRight = img.pixel(16, 40);
        const float a = 128.0f / 255.0f;
        const float blendA = linearCorrectedAlpha(1.0f, 1.0f, 1.0f,
                                                  20.0f / 255.0f, 40.0f / 255.0f, 80.0f / 255.0f,
                                                  a);
        const float expR = linearChannelToSrgb(srgbChannelToLinear(20.0f / 255.0f) * (1.0f - blendA) + 1.0f * blendA) * 255.0f;
        const float expG = linearChannelToSrgb(srgbChannelToLinear(40.0f / 255.0f) * (1.0f - blendA) + 1.0f * blendA) * 255.0f;
        const float expB = linearChannelToSrgb(srgbChannelToLinear(80.0f / 255.0f) * (1.0f - blendA) + 1.0f * blendA) * 255.0f;
        QVERIFY2(std::abs(qRed(blendedPx) - int(std::lround(expR))) <= 3,
                 qPrintable(QStringLiteral("R=%1 exp=%2").arg(qRed(blendedPx)).arg(expR)));
        QVERIFY2(std::abs(qGreen(blendedPx) - int(std::lround(expG))) <= 3,
                 qPrintable(QStringLiteral("G=%1 exp=%2").arg(qGreen(blendedPx)).arg(expG)));
        QVERIFY2(std::abs(qBlue(blendedPx) - int(std::lround(expB))) <= 3,
                 qPrintable(QStringLiteral("B=%1 exp=%2").arg(qBlue(blendedPx)).arg(expB)));
        QCOMPARE(qAlpha(blendedPx), 255);

        // 2. Premultiplied alpha for KWin blur: translucent bg pixel (33, 1) has alpha ~128,
        //    while solid glyph stroke at (44, 12) has alpha == 255 (NO blur bleed!).
        QVERIFY2(std::abs(qAlpha(transBgPx) - 128) <= 2,
                 qPrintable(QStringLiteral("translucent bg alpha=%1").arg(qAlpha(transBgPx))));
        QCOMPARE(qAlpha(solidGlyphPx), 255);
        QCOMPARE(qRed(solidGlyphPx), 255);

        // 3. Box-drawing seam check across x=15 -> x=16 on y=40 (zero dark seam!).
        QCOMPARE(qRed(boxLeft), 255);
        QCOMPARE(qRed(boxRight), 255);
    }

    void quickWindowTerminalItemRendersPixels() {
        auto rhi = createHeadlessRhi();
        if (!rhi) {
            QSKIP("No headless Vulkan/lavapipe or OpenGLES2/llvmpipe driver available in sandbox");
        }
        if (!rhi->isFeatureSupported(QRhi::Instancing)) {
            QSKIP("Headless QRhi backend does not support instanced drawing");
        }

        const QSize rtSize(160, 80);
        std::unique_ptr<QRhiTexture> colorTex(
            rhi->newTexture(QRhiTexture::RGBA8, rtSize, 1,
                            QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        QVERIFY(colorTex->create());

        std::unique_ptr<QRhiRenderBuffer> dsBuf(
            rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, rtSize, 1));
        QVERIFY(dsBuf->create());

        QRhiTextureRenderTargetDescription rtDesc(QRhiColorAttachment(colorTex.get()));
        rtDesc.setDepthStencilBuffer(dsBuf.get());
        std::unique_ptr<QRhiTextureRenderTarget> rt(rhi->newTextureRenderTarget(rtDesc));
        std::unique_ptr<QRhiRenderPassDescriptor> rpDesc(rt->newCompatibleRenderPassDescriptor());
        rt->setRenderPassDescriptor(rpDesc.get());
        QVERIFY(rt->create());

        QImage img;
        uint64_t flushCount = 0;
        uint64_t renderCount = 0;

        {
            const auto api = (rhi->backend() == QRhi::Vulkan)
                                 ? QSGRendererInterface::Vulkan
                                 : QSGRendererInterface::OpenGL;
            QQuickWindow::setSceneGraphBackend(QStringLiteral("rhi"));
            QQuickWindow::setGraphicsApi(api);
            QQuickRenderControl rc;
            QQuickWindow window(&rc);
            window.setColor(Qt::transparent);
            window.setGraphicsDevice(QQuickGraphicsDevice::fromRhi(rhi.get()));
            window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(rt.get()));
            window.resize(rtSize);
            window.show();
            QCoreApplication::processEvents();

            QVERIFY(rc.initialize());

            TerminalItem item(window.contentItem());
            item.setPosition(QPointF(0, 0));
            item.setSize(QSizeF(rtSize.width(), rtSize.height()));
            item.setDefaultBackground(QColor(30, 50, 70));
            item.setDefaultForeground(QColor(250, 250, 250));
            item.setCursorColor(QColor(250, 250, 250));
            item.setBackgroundOpacity(1.0);
            item.setFontSize(11.0);

            auto* rawT = new NullTransport();
            auto session = khostty::vt::TerminalSession::create(
                std::unique_ptr<khostty::vt::ITerminalTransport>(rawT), 40, 10, 9, 18);
            session->setDefaultColors({250, 250, 250}, {30, 50, 70}, {250, 250, 250});
            session->processVtBytes("HELLO WORLD\r\n");
            item.setSession(session);
            item.setFocus(true);

            // Drive a full Qt Quick RenderControl frame through the window-attached path.
            rc.polishItems();
            rc.beginFrame();
            rc.sync();
            rc.render();
            rc.endFrame();

            auto* ctx = WindowRhiContext::forWindow(&window);
            QVERIFY(ctx != nullptr);
            flushCount = ctx->flushCount();
            renderCount = item.renderCount();

            QRhiCommandBuffer* cb = nullptr;
            rhi->beginOffscreenFrame(&cb);
            QRhiReadbackResult rb;
            auto* readBatch = rhi->nextResourceUpdateBatch();
            readBatch->readBackTexture({colorTex.get()}, &rb);
            cb->resourceUpdate(readBatch);
            rhi->endOffscreenFrame();

            QCOMPARE(rb.pixelSize, rtSize);
            QVERIFY(!rb.data.isEmpty());
            img = QImage(reinterpret_cast<const uchar*>(rb.data.constData()),
                         rtSize.width(), rtSize.height(), QImage::Format_RGBA8888).copy();
            if (rhi->isYUpInFramebuffer()) {
                img = img.flipped();
            }

            window.close();
        }

        QVERIFY2(flushCount >= 1, qPrintable(QStringLiteral("Expected flushCount >= 1, got %1").arg(flushCount)));
        QVERIFY2(renderCount >= 1, qPrintable(QStringLiteral("Expected renderCount >= 1, got %1").arg(renderCount)));

        // Background pixel in empty bottom-right area must match rgb(30, 50, 70) alpha 255.
        const QRgb bgPx = img.pixel(rtSize.width() - 8, rtSize.height() - 8);
        QVERIFY2(qAlpha(bgPx) == 255 &&
                     std::abs(qRed(bgPx) - 30) <= 3 &&
                     std::abs(qGreen(bgPx) - 50) <= 3 &&
                     std::abs(qBlue(bgPx) - 70) <= 3,
                 qPrintable(QStringLiteral("bgPx=(%1,%2,%3,%4) expected ~(30,50,70,255)")
                                .arg(qRed(bgPx)).arg(qGreen(bgPx)).arg(qBlue(bgPx)).arg(qAlpha(bgPx))));

        // At least some pixels in the top row band must be bright foreground glyph pixels.
        int brightPixels = 0;
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < rtSize.width(); ++x) {
                const QRgb px = img.pixel(x, y);
                if (qRed(px) > 180 && qGreen(px) > 180 && qBlue(px) > 180 && qAlpha(px) == 255) {
                    ++brightPixels;
                }
            }
        }
        QVERIFY2(brightPixels >= 10,
                 qPrintable(QStringLiteral("Expected >= 10 bright glyph pixels in top band, got %1").arg(brightPixels)));
    }

    void cursorBlinkTimerGating() {
        auto rhi = createHeadlessRhi();
        if (!rhi) {
            QSKIP("No headless Vulkan/lavapipe or OpenGLES2/llvmpipe driver available in sandbox");
        }
        if (!rhi->isFeatureSupported(QRhi::Instancing)) {
            QSKIP("Headless QRhi backend does not support instanced drawing");
        }

        const QSize rtSize(160, 80);
        std::unique_ptr<QRhiTexture> colorTex(
            rhi->newTexture(QRhiTexture::RGBA8, rtSize, 1,
                            QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        QVERIFY(colorTex->create());
        std::unique_ptr<QRhiRenderBuffer> dsBuf(
            rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, rtSize, 1));
        QVERIFY(dsBuf->create());
        QRhiTextureRenderTargetDescription rtDesc(QRhiColorAttachment(colorTex.get()));
        rtDesc.setDepthStencilBuffer(dsBuf.get());
        std::unique_ptr<QRhiTextureRenderTarget> rt(rhi->newTextureRenderTarget(rtDesc));
        std::unique_ptr<QRhiRenderPassDescriptor> rpDesc(rt->newCompatibleRenderPassDescriptor());
        rt->setRenderPassDescriptor(rpDesc.get());
        QVERIFY(rt->create());

        const auto api = (rhi->backend() == QRhi::Vulkan)
                             ? QSGRendererInterface::Vulkan
                             : QSGRendererInterface::OpenGL;
        QQuickWindow::setSceneGraphBackend(QStringLiteral("rhi"));
        QQuickWindow::setGraphicsApi(api);
        QQuickRenderControl rc;
        QQuickWindow window(&rc);
        window.setGraphicsDevice(QQuickGraphicsDevice::fromRhi(rhi.get()));
        window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(rt.get()));
        window.resize(rtSize);
        window.show();
        window.requestActivate();
        QCoreApplication::processEvents();
        QVERIFY(rc.initialize());

        TerminalItem item(window.contentItem());
        item.setSize(QSizeF(rtSize.width(), rtSize.height()));
        item.forceActiveFocus();
        QCoreApplication::processEvents();
        QVERIFY(item.hasActiveFocus());

        // Both m_blinkTimer and m_blinkIdleTimer are parented to TerminalItem.
        const auto childTimers = item.findChildren<QTimer*>();
        QVERIFY2(childTimers.size() >= 2,
                 qPrintable(QStringLiteral("Expected >= 2 child QTimers, got %1").arg(childTimers.size())));

        auto* rawT = new NullTransport();
        auto session = khostty::vt::TerminalSession::create(
            std::unique_ptr<khostty::vt::ITerminalTransport>(rawT), 40, 10, 9, 18);
        item.setSession(session);

        const auto renderFrame = [&]() {
            QCoreApplication::processEvents();
            rc.polishItems();
            rc.beginFrame();
            rc.sync();
            rc.render();
            rc.endFrame();
            QCoreApplication::processEvents();
        };

        // 1. Visible + blinking block cursor starts both timers when focused & unoccluded.
        session->processVtBytes("\x1b[?25h\x1b[1 q");
        renderFrame();
        QVERIFY(item.cursorShouldBlink());
        QVERIFY(item.isBlinkTimerActive());
        QVERIFY(item.isBlinkIdleTimerActive());

        // 2. Hidden cursor (\e[?25l) stops both timers.
        session->processVtBytes("\x1b[?25l");
        renderFrame();
        QVERIFY(!item.cursorShouldBlink());
        QVERIFY(!item.isBlinkTimerActive());
        QVERIFY(!item.isBlinkIdleTimerActive());

        // 3. Re-enable visible blinking cursor restarts both timers.
        session->processVtBytes("\x1b[?25h\x1b[1 q");
        renderFrame();
        QVERIFY(item.cursorShouldBlink());
        QVERIFY(item.isBlinkTimerActive());
        QVERIFY(item.isBlinkIdleTimerActive());

        // 4. Steady cursor (\e[2 q) stops both timers.
        session->processVtBytes("\x1b[2 q");
        renderFrame();
        QVERIFY(!item.cursorShouldBlink());
        QVERIFY(!item.isBlinkTimerActive());
        QVERIFY(!item.isBlinkIdleTimerActive());

        // 5. Re-enable blink, then occlude -> stops both; unocclude -> restarts both.
        session->processVtBytes("\x1b[?25h\x1b[1 q");
        renderFrame();
        QVERIFY(item.isBlinkTimerActive());
        item.setOccluded(true);
        QVERIFY(!item.isBlinkTimerActive());
        QVERIFY(!item.isBlinkIdleTimerActive());
        item.setOccluded(false);
        QVERIFY(item.isBlinkTimerActive());
        QVERIFY(item.isBlinkIdleTimerActive());

        // 6. Focus out stops both timers; focus in restarts both.
        QFocusEvent focusOut(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
        QCoreApplication::sendEvent(&item, &focusOut);
        QVERIFY(!item.isBlinkTimerActive());
        QVERIFY(!item.isBlinkIdleTimerActive());
        QFocusEvent focusIn(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
        QCoreApplication::sendEvent(&item, &focusIn);
        QVERIFY(item.isBlinkTimerActive());
        QVERIFY(item.isBlinkIdleTimerActive());

        // 7. Keypress resets blink ON and keeps timers active.
        QKeyEvent kp(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
        QCoreApplication::sendEvent(&item, &kp);
        QVERIFY(item.cursorBlinkOn());
        QVERIFY(item.isBlinkTimerActive());
        QVERIFY(item.isBlinkIdleTimerActive());

        window.close();
    }

    void cursorBlinkDecoupledFromFullRebuild() {
        auto rhi = createHeadlessRhi();
        if (!rhi) {
            QSKIP("No headless Vulkan/lavapipe or OpenGLES2/llvmpipe driver available in sandbox");
        }
        if (!rhi->isFeatureSupported(QRhi::Instancing)) {
            QSKIP("Headless QRhi backend does not support instanced drawing");
        }

        const QSize rtSize(160, 80);
        std::unique_ptr<QRhiTexture> colorTex(
            rhi->newTexture(QRhiTexture::RGBA8, rtSize, 1,
                            QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        QVERIFY(colorTex->create());
        std::unique_ptr<QRhiRenderBuffer> dsBuf(
            rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, rtSize, 1));
        QVERIFY(dsBuf->create());
        QRhiTextureRenderTargetDescription rtDesc(QRhiColorAttachment(colorTex.get()));
        rtDesc.setDepthStencilBuffer(dsBuf.get());
        std::unique_ptr<QRhiTextureRenderTarget> rt(rhi->newTextureRenderTarget(rtDesc));
        std::unique_ptr<QRhiRenderPassDescriptor> rpDesc(rt->newCompatibleRenderPassDescriptor());
        rt->setRenderPassDescriptor(rpDesc.get());
        QVERIFY(rt->create());

        const auto api = (rhi->backend() == QRhi::Vulkan)
                             ? QSGRendererInterface::Vulkan
                             : QSGRendererInterface::OpenGL;
        QQuickWindow::setSceneGraphBackend(QStringLiteral("rhi"));
        QQuickWindow::setGraphicsApi(api);
        QQuickRenderControl rc;
        QQuickWindow window(&rc);
        window.setGraphicsDevice(QQuickGraphicsDevice::fromRhi(rhi.get()));
        window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(rt.get()));
        window.resize(rtSize);
        window.show();
        QCoreApplication::processEvents();
        QVERIFY(rc.initialize());

        auto* ctx = WindowRhiContext::forWindow(&window);
        QVERIFY(ctx != nullptr);
        {
            QMutexLocker lock(&ctx->fontMutex());
            ctx->fontEngine().configure(QStringLiteral("monospace"), 11.0, 1.0);
        }

        auto session = khostty::vt::TerminalSession::create(
            std::make_unique<NullTransport>(), 40, 10, 9, 18);
        session->setDefaultColors({250, 250, 250}, {30, 50, 70}, {220, 40, 40});
        // Put visible blinking block cursor directly over cell (0, 0) containing 'X'.
        session->processVtBytes("X\x1b[1;1H\x1b[?25h\x1b[1 q");

        TerminalRenderNode node(&window, ctx);
        node.setSession(session);
        node.setBounds(QRectF(0, 0, rtSize.width(), rtSize.height()), 1.0);
        node.setItemFocused(true);
        node.setCursorBlinkVisible(true);
        node.syncFromSession();
        QVERIFY(node.cursorShouldBlink());

        const uint64_t rebuildsAfterInit = node.fullRebuildCount();
        const uint64_t patchesAfterInit = node.blinkPatchCount();

        // 10 blink toggles via syncFromSession() with 0 dirty rows -> 0 full rebuilds, 10 patches!
        for (int i = 0; i < 10; ++i) {
            node.setCursorBlinkVisible((i & 1) == 1);
            node.syncFromSession();
        }
        QCOMPARE(node.fullRebuildCount(), rebuildsAfterInit);
        QCOMPARE(node.blinkPatchCount(), patchesAfterInit + 10);

        // 4 blink toggles via syncBlinkOnly() -> still 0 full rebuilds, +4 patches!
        // Previous loop ended on true (i=9), so start with false to toggle every iteration.
        for (int i = 0; i < 4; ++i) {
            node.setCursorBlinkVisible((i & 1) == 1);
            node.syncBlinkOnly();
        }
        QCOMPARE(node.fullRebuildCount(), rebuildsAfterInit);
        QCOMPARE(node.blinkPatchCount(), patchesAfterInit + 14);

        // Verify actual block-cursor pixel flip on cell (0, 0) between blink ON and blink OFF.
        const auto readCursorCornerPx = [&](bool blinkOn) -> QRgb {
            QQuickRenderControl itemRc;
            QQuickWindow itemWin(&itemRc);
            itemWin.setColor(Qt::transparent);
            itemWin.setGraphicsDevice(QQuickGraphicsDevice::fromRhi(rhi.get()));
            itemWin.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(rt.get()));
            itemWin.resize(rtSize);
            itemWin.show();
            itemWin.requestActivate();
            QCoreApplication::processEvents();
            itemRc.initialize();

            TerminalItem item(itemWin.contentItem());
            item.setSize(QSizeF(rtSize.width(), rtSize.height()));
            item.setDefaultBackground(QColor(30, 50, 70));
            item.setDefaultForeground(QColor(250, 250, 250));
            item.setCursorColor(QColor(220, 40, 40));
            item.setBackgroundOpacity(1.0);
            item.setFontSize(11.0);
            item.setSession(session);
            item.forceActiveFocus();
            QCoreApplication::processEvents();

            auto renderAndRead = [&]() -> QRgb {
                itemRc.polishItems();
                itemRc.beginFrame();
                itemRc.sync();
                itemRc.render();
                itemRc.endFrame();
                QRhiCommandBuffer* cb = nullptr;
                rhi->beginOffscreenFrame(&cb);
                QRhiReadbackResult rb;
                auto* readBatch = rhi->nextResourceUpdateBatch();
                readBatch->readBackTexture({colorTex.get()}, &rb);
                cb->resourceUpdate(readBatch);
                rhi->endOffscreenFrame();
                QImage img(reinterpret_cast<const uchar*>(rb.data.constData()),
                           rtSize.width(), rtSize.height(), QImage::Format_RGBA8888);
                if (rhi->isYUpInFramebuffer()) {
                    img = img.flipped();
                }
                // Top-left corner pixel of cell (0,0) is pure cursorColor when ON, defaultBg when OFF.
                return img.pixel(0, 0);
            };

            if (!blinkOn) {
                // Render initial frame to start timer, then wait once for the 530ms blink-off tick.
                (void)renderAndRead();
                QTest::qWait(650);
            }
            const QRgb px = renderAndRead();
            itemWin.close();
            return px;
        };

        const QRgb onPx = readCursorCornerPx(true);
        const QRgb offPx = readCursorCornerPx(false);
        QVERIFY2(qRed(onPx) > 180 && qBlue(onPx) < 80,
                 qPrintable(QStringLiteral("Expected red block cursor ON at (0,0), got (%1,%2,%3)")
                                .arg(qRed(onPx)).arg(qGreen(onPx)).arg(qBlue(onPx))));
        QVERIFY2(qRed(offPx) < 60 && qBlue(offPx) > 50,
                 qPrintable(QStringLiteral("Expected dark blue bg cursor OFF at (0,0), got (%1,%2,%3)")
                                .arg(qRed(offPx)).arg(qGreen(offPx)).arg(qBlue(offPx))));

        window.close();
    }

    void incrementalRowDirtyInvalidation() {
        auto rhi = createHeadlessRhi();
        if (!rhi) {
            QSKIP("No headless Vulkan/lavapipe or OpenGLES2/llvmpipe driver available in sandbox");
        }
        if (!rhi->isFeatureSupported(QRhi::Instancing)) {
            QSKIP("Headless QRhi backend does not support instanced drawing");
        }

        const QSize rtSize(360, 180);
        std::unique_ptr<QRhiTexture> colorTex(
            rhi->newTexture(QRhiTexture::RGBA8, rtSize, 1,
                            QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        QVERIFY(colorTex->create());
        std::unique_ptr<QRhiRenderBuffer> dsBuf(
            rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, rtSize, 1));
        QVERIFY(dsBuf->create());
        QRhiTextureRenderTargetDescription rtDesc(QRhiColorAttachment(colorTex.get()));
        rtDesc.setDepthStencilBuffer(dsBuf.get());
        std::unique_ptr<QRhiTextureRenderTarget> rt(rhi->newTextureRenderTarget(rtDesc));
        std::unique_ptr<QRhiRenderPassDescriptor> rpDesc(rt->newCompatibleRenderPassDescriptor());
        rt->setRenderPassDescriptor(rpDesc.get());
        QVERIFY(rt->create());

        const auto api = (rhi->backend() == QRhi::Vulkan)
                             ? QSGRendererInterface::Vulkan
                             : QSGRendererInterface::OpenGL;
        QQuickWindow::setSceneGraphBackend(QStringLiteral("rhi"));
        QQuickWindow::setGraphicsApi(api);
        QQuickRenderControl rc;
        QQuickWindow window(&rc);
        window.setGraphicsDevice(QQuickGraphicsDevice::fromRhi(rhi.get()));
        window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(rt.get()));
        window.resize(rtSize);
        window.show();
        QCoreApplication::processEvents();
        QVERIFY(rc.initialize());

        auto* ctx = WindowRhiContext::forWindow(&window);
        QVERIFY(ctx != nullptr);
        {
            QMutexLocker lock(&ctx->fontMutex());
            ctx->fontEngine().configure(QStringLiteral("monospace"), 11.0, 1.0);
        }

        auto session = khostty::vt::TerminalSession::create(
            std::make_unique<NullTransport>(), 40, 10, 9, 18);
        QByteArray init;
        for (int r = 0; r < 10; ++r) {
            init.append(QStringLiteral("row%1-content").arg(r).toUtf8());
            if (r < 9) init.append("\r\n");
        }
        session->processVtBytes(init);

        TerminalRenderNode node(&window, ctx);
        node.setSession(session);
        node.setBounds(QRectF(0, 0, rtSize.width(), rtSize.height()), 1.0);
        node.setItemFocused(true);

        // 1. Initial sync performs a full rebuild of all 10 rows.
        node.syncFromSession();
        QCOMPARE(node.fullRebuildCount(), uint64_t(1));
        QCOMPARE(node.partialRebuildCount(), uint64_t(0));
        QCOMPARE(node.rebuiltRowCount(), uint64_t(10));

        // 2. Single-character edit on row 9 rebuilds ONLY 1 row (not 10).
        session->processVtBytes("Z");
        node.syncFromSession();
        QCOMPARE(node.fullRebuildCount(), uint64_t(1));
        QCOMPARE(node.partialRebuildCount(), uint64_t(1));
        QCOMPARE(node.rebuiltRowCount(), uint64_t(11));

        // 3. Cursor move from row 9 to row 2 invalidates at most 2 rows (old + new).
        const uint64_t rowsBeforeMove = node.rebuiltRowCount();
        session->processVtBytes("\x1b[3;1H");
        node.syncFromSession();
        QCOMPARE(node.fullRebuildCount(), uint64_t(1));
        const uint64_t moveDelta = node.rebuiltRowCount() - rowsBeforeMove;
        QVERIFY2(moveDelta >= 1 && moveDelta <= 2,
                 qPrintable(QStringLiteral("Expected 1..2 rows rebuilt on cursor move, got %1").arg(moveDelta)));

        // 4. Single-row selection change & clear trigger partial invalidation (only row 1).
        //    (Note: libghostty-vt marks selectAll() as DIRTY_FULL, so we also test drag-selection.)
        const uint64_t rowsBeforeSel = node.rebuiltRowCount();
        session->selectionPress(0.0, 18.0 + 1.0);
        session->selectionDrag(90.0, 18.0 + 1.0, false);
        session->selectionRelease(90.0, 18.0 + 1.0);
        node.syncFromSession();
        QVERIFY(node.rebuiltRowCount() > rowsBeforeSel);
        const uint64_t rowsBeforeClearSel = node.rebuiltRowCount();
        session->clearSelection();
        node.syncFromSession();
        QVERIFY(node.rebuiltRowCount() > rowsBeforeClearSel);

        // 5. Search highlight on a single row ("row5") rebuilds only the matching row.
        const uint64_t fullBeforeSearch = node.fullRebuildCount();
        const uint64_t rowsBeforeSearch = node.rebuiltRowCount();
        session->startSearch(QStringLiteral("row5"));
        session->runSearchStep();
        node.syncFromSession();
        QCOMPARE(node.fullRebuildCount(), fullBeforeSearch);
        QCOMPARE(node.rebuiltRowCount() - rowsBeforeSearch, uint64_t(1));
        const uint64_t rowsBeforeEndSearch = node.rebuiltRowCount();
        session->endSearch();
        node.syncFromSession();
        QCOMPARE(node.fullRebuildCount(), fullBeforeSearch);
        QCOMPARE(node.rebuiltRowCount() - rowsBeforeEndSearch, uint64_t(1));

        // 6. Palette change forces a full rebuild.
        const uint64_t fullBeforePalette = node.fullRebuildCount();
        RenderPalette pal{};
        pal.defaultBg = QColor(10, 20, 30);
        pal.defaultFg = QColor(240, 240, 240);
        node.setPalette(pal);
        node.syncFromSession();
        QCOMPARE(node.fullRebuildCount(), fullBeforePalette + 1);

        // 7. Atlas reset forces a full rebuild.
        {
            QMutexLocker lock(&ctx->fontMutex());
            ctx->fontEngine().atlas().reset();
        }
        node.syncFromSession();
        QCOMPARE(node.fullRebuildCount(), fullBeforePalette + 2);

        window.close();
    }

    void minContrastHoistedToVertexShader() {
        auto rhi = createHeadlessRhi();
        if (!rhi) {
            QSKIP("No headless Vulkan/lavapipe or OpenGLES2/llvmpipe driver available in sandbox");
        }
        if (!rhi->isFeatureSupported(QRhi::Instancing)) {
            QSKIP("Headless QRhi backend does not support instanced drawing");
        }

        const QSize rtSize(32, 32);
        std::unique_ptr<QRhiTexture> colorTex(
            rhi->newTexture(QRhiTexture::RGBA8, rtSize, 1,
                            QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
        QVERIFY(colorTex->create());
        std::unique_ptr<QRhiTextureRenderTarget> rt(rhi->newTextureRenderTarget({colorTex.get()}));
        std::unique_ptr<QRhiRenderPassDescriptor> rpDesc(rt->newCompatibleRenderPassDescriptor());
        rt->setRenderPassDescriptor(rpDesc.get());
        QVERIFY(rt->create());

        WindowRhiContext ctx;
        QVERIFY(ctx.ensureInitialized(rhi.get(), rpDesc.get(), 1));

        auto& atlas = ctx.fontEngine().atlas();
        const std::vector<uint8_t> fullAlpha(16 * 16, 255);
        const auto regFull = atlas.insertGrayscale({9, 10, 16, 16, 0}, 16, 16, 0, 16, fullAlpha.data());

        QMatrix4x4 mvp = rhi->clipSpaceCorrMatrix();
        QMatrix4x4 ortho;
        ortho.ortho(0.0f, 32.0f, 32.0f, 0.0f, -1.0f, 1.0f);
        mvp *= ortho;

        UniformBlock u{};
        std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));
        u.atlasSize[0] = static_cast<float>(atlas.width());
        u.atlasSize[1] = static_cast<float>(atlas.height());
        u.dpr = 1.0f;
        u.minContrast = 4.5f;
        u.opacity = 1.0f;

        // Very dark gray text (30,30,30) on near-black bg (10,10,10) with minContrast = 4.5
        // MUST be pushed dramatically brighter by the vertex-hoisted WCAG contrast loop.
        BgInstance bg{{0, 0, 32, 32}, {10.0f / 255.0f, 10.0f / 255.0f, 10.0f / 255.0f, 1.0f}, {0, 1, 16, 1}};
        TextInstance tx{{8, 8, 16, 16},
                        {float(regFull.x), float(regFull.y), float(regFull.w), float(regFull.h)},
                        {30.0f / 255.0f, 30.0f / 255.0f, 30.0f / 255.0f, 1.0f},
                        {10.0f / 255.0f, 10.0f / 255.0f, 10.0f / 255.0f, 1.0f},
                        {0, 1}};

        std::unique_ptr<QRhiBuffer> uBuf(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(u)));
        std::unique_ptr<QRhiBuffer> bgBuf(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, sizeof(bg)));
        std::unique_ptr<QRhiBuffer> txBuf(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, sizeof(tx)));
        QVERIFY(uBuf->create() && bgBuf->create() && txBuf->create());

        std::unique_ptr<QRhiShaderResourceBindings> bgSrb(rhi->newShaderResourceBindings());
        bgSrb->setBindings({QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, uBuf.get())});
        QVERIFY(bgSrb->create());

        std::unique_ptr<QRhiShaderResourceBindings> txSrb(rhi->newShaderResourceBindings());
        txSrb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, uBuf.get()),
            QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, ctx.atlasTexture(), ctx.atlasSampler()),
        });
        QVERIFY(txSrb->create());

        QRhiCommandBuffer* cb = nullptr;
        rhi->beginOffscreenFrame(&cb);
        ctx.flushAtlas(cb);
        auto* batch = rhi->nextResourceUpdateBatch();
        batch->updateDynamicBuffer(uBuf.get(), 0, sizeof(u), &u);
        batch->updateDynamicBuffer(bgBuf.get(), 0, sizeof(bg), &bg);
        batch->updateDynamicBuffer(txBuf.get(), 0, sizeof(tx), &tx);
        cb->resourceUpdate(batch);

        cb->beginPass(rt.get(), QColor(0, 0, 0, 0), {1.0f, 0});
        cb->setViewport(QRhiViewport(0, 0, rtSize.width(), rtSize.height()));
        cb->setScissor(QRhiScissor(0, 0, rtSize.width(), rtSize.height()));
        cb->setGraphicsPipeline(ctx.bgPipeline());
        cb->setShaderResources(bgSrb.get());
        const QRhiCommandBuffer::VertexInput bgIn[2] = {{ctx.unitQuadBuffer(), 0}, {bgBuf.get(), 0}};
        cb->setVertexInput(0, 2, bgIn);
        cb->draw(4, 1);
        cb->setGraphicsPipeline(ctx.textPipeline());
        cb->setShaderResources(txSrb.get());
        const QRhiCommandBuffer::VertexInput txIn[2] = {{ctx.unitQuadBuffer(), 0}, {txBuf.get(), 0}};
        cb->setVertexInput(0, 2, txIn);
        cb->draw(4, 1);
        cb->endPass();

        QRhiReadbackResult rb;
        auto* readBatch = rhi->nextResourceUpdateBatch();
        readBatch->readBackTexture({colorTex.get()}, &rb);
        cb->resourceUpdate(readBatch);
        rhi->endOffscreenFrame();

        QImage img(reinterpret_cast<const uchar*>(rb.data.constData()), rtSize.width(), rtSize.height(), QImage::Format_RGBA8888);
        if (rhi->isYUpInFramebuffer()) {
            img = img.flipped();
        }
        const QRgb px = img.pixel(16, 16);
        const float bgL = relativeLuminance(srgbChannelToLinear(10.0f / 255.0f),
                                            srgbChannelToLinear(10.0f / 255.0f),
                                            srgbChannelToLinear(10.0f / 255.0f));
        const float outL = relativeLuminance(srgbChannelToLinear(qRed(px) / 255.0f),
                                             srgbChannelToLinear(qGreen(px) / 255.0f),
                                             srgbChannelToLinear(qBlue(px) / 255.0f));
        const float contrast = wcagContrast(outL, bgL);
        QVERIFY2(contrast >= 4.4f,
                 qPrintable(QStringLiteral("Expected WCAG contrast >= 4.4, got %1 (px=%2,%3,%4)")
                                .arg(contrast).arg(qRed(px)).arg(qGreen(px)).arg(qBlue(px))));
        QCOMPARE(qAlpha(px), 255);
    }
};

QTEST_MAIN(TestRhiRender)
#include "test_rhi_render.moc"
