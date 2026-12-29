#include "config/action_registry.h"
#include "config/khostty_config.h"
#include "font/font_engine.h"
#include "model/sidebar_model.h"
#include "model/worklane_model.h"
#include "model/workspace_model.h"
#include "qml/app_controller.h"
#include "qml/app_menu_watcher.h"
#include "qml/qml_types.h"
#include "qml/terminal_pane_item.h"
#include "render/terminal_item.h"
#include "render/terminal_render_node.h"
#include "render/window_rhi_context.h"
#include "vt/terminal_session.h"

#include <KConfig>
#include <KLocalizedString>
#include <KSharedConfig>
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFocusEvent>
#include <QOffscreenSurface>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickGraphicsDevice>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <malloc.h>
#include <memory>
#include <numeric>
#include <rhi/qrhi.h>
#include <sys/resource.h>
#include <unistd.h>
#include <vector>

namespace {

class NullTransport : public khostty::vt::ITerminalTransport {
public:
    bool write(QByteArrayView) override { return true; }
    void resize(uint16_t, uint16_t, uint32_t, uint32_t) override {}
    pid_t foregroundPid() const override { return -1; }
    bool hasForegroundProcess() const override { return false; }
    bool isPasswordPrompt() const override { return false; }
    void close() override {}
    void setDataCallback(DataCallback) override {}
    void setExitCallback(ExitCallback) override {}
};

struct ProcSnapshot {
    double cpuSec = 0.0;
    long rssKiB = 0;
    long hwmKiB = 0;
    long voluntaryCs = 0;
    long nonvoluntaryCs = 0;
    size_t heapUsedBytes = 0;
};

ProcSnapshot sampleProc() {
    ProcSnapshot s{};
    struct rusage ru{};
    if (::getrusage(RUSAGE_SELF, &ru) == 0) {
        s.cpuSec = static_cast<double>(ru.ru_utime.tv_sec) + ru.ru_utime.tv_usec * 1e-6 +
                   static_cast<double>(ru.ru_stime.tv_sec) + ru.ru_stime.tv_usec * 1e-6;
        s.voluntaryCs = ru.ru_nvcsw;
        s.nonvoluntaryCs = ru.ru_nivcsw;
    }
    QFile f(QStringLiteral("/proc/self/status"));
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray data = f.readAll();
        for (const QByteArray& line : data.split('\n')) {
            if (line.startsWith("VmRSS:")) {
                const auto parts = line.simplified().split(' ');
                if (parts.size() >= 2) {
                    s.rssKiB = parts[1].toLong();
                }
            } else if (line.startsWith("VmHWM:")) {
                const auto parts = line.simplified().split(' ');
                if (parts.size() >= 2) {
                    s.hwmKiB = parts[1].toLong();
                }
            }
        }
    }
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
    const struct mallinfo2 mi = ::mallinfo2();
    s.heapUsedBytes = mi.uordblks;
#endif
    return s;
}

std::unique_ptr<QRhi> createHeadlessRhi() {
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
    return nullptr;
}

double percentileUs(std::vector<double> samples, double p) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end());
    const size_t idx = std::min(samples.size() - 1,
                                static_cast<size_t>(std::lround(p * static_cast<double>(samples.size() - 1))));
    return samples[idx];
}

double meanUs(const std::vector<double>& samples) {
    if (samples.empty()) return 0.0;
    return std::accumulate(samples.begin(), samples.end(), 0.0) / static_cast<double>(samples.size());
}

QByteArray buildDenseSgrPayload(size_t targetBytes) {
    QByteArray out;
    out.reserve(static_cast<qsizetype>(targetBytes + 256));
    size_t lineNo = 0;
    while (static_cast<size_t>(out.size()) < targetBytes) {
        const int fg = 16 + static_cast<int>(lineNo % 216);
        const int bg = 232 + static_cast<int>(lineNo % 24);
        const int r = static_cast<int>((lineNo * 37) % 256);
        const int g = static_cast<int>((lineNo * 73) % 256);
        const int b = static_cast<int>((lineNo * 139) % 256);
        char buf[160];
        const int n = std::snprintf(
            buf, sizeof(buf),
            "\x1b[1;3;4;38;5;%d;48;5;%dmL%06zu \x1b[38;2;%d;%d;%dmdense-SGR-payload \x1b[0m\n",
            fg, bg, lineNo, r, g, b);
        if (n <= 0) break;
        const size_t rem = targetBytes - static_cast<size_t>(out.size());
        out.append(buf, static_cast<qsizetype>(std::min<size_t>(rem, static_cast<size_t>(n))));
        ++lineNo;
    }
    return out;
}

QByteArray buildPlainAsciiPayload(size_t targetBytes) {
    QByteArray out;
    out.reserve(static_cast<qsizetype>(targetBytes + 128));
    size_t lineNo = 0;
    while (static_cast<size_t>(out.size()) < targetBytes) {
        char buf[128];
        const int n = std::snprintf(
            buf, sizeof(buf),
            "[2026-12-25T00:35:00Z] INFO worker-%02zu processed batch_id=%08zu status=200 latency_us=142\n",
            lineNo % 16, lineNo);
        if (n <= 0) break;
        const size_t rem = targetBytes - static_cast<size_t>(out.size());
        out.append(buf, static_cast<qsizetype>(std::min<size_t>(rem, static_cast<size_t>(n))));
        ++lineNo;
    }
    return out;
}

void populateRealisticScreen(khostty::vt::TerminalSession& session) {
    // Fill 50 rows with realistic Starship powerline prompts + ls/compiler output + box drawing.
    QByteArray screen;
    for (int row = 0; row < 25; ++row) {
        screen.append("\x1b[38;2;208;135;112m\xee\x82\xb6\x1b[48;2;208;135;112;38;2;46;52;64m\xef\x8c\x93 dhruv "
                      "\x1b[48;2;235;203;139;38;2;208;135;112m\xee\x82\xb0\x1b[38;2;46;52;64m ~/Documents/khostty "
                      "\x1b[48;2;143;188;187;38;2;235;203;139m\xee\x82\xb0\x1b[38;2;46;52;64m \xef\x90\x98 main "
                      "\x1b[48;2;59;66;82;38;2;143;188;187m\xee\x82\xb0\x1b[38;2;236;239;244m \xef\x90\xba 00:35 "
                      "\x1b[0m\x1b[38;2;59;66;82m\xee\x82\xb4\x1b[0m\r\n");
        screen.append("\x1b[1;32m\xef\x90\xb2\x1b[0m [18/45] Building CXX object src/render/terminal_render_node.cpp.o "
                      "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80 -> != === 100% ok\r\n");
    }
    session.processVtBytes(screen);
}

void runFontBench() {
    std::printf("\n=== 1. FontEngine Cold Init & Shaping ===\n");
    QElapsedTimer t;
    t.start();
    khostty::font::FontEngine engine;
    const double ctorMs = t.nsecsElapsed() / 1e6;

    t.restart();
    engine.configure(QStringLiteral("JetBrains Mono"), 14.0, 1.5);
    const double cfgMs = t.nsecsElapsed() / 1e6;
    std::printf("  FontEngine() ctor (FcInitLoadConfigAndFonts) : %8.2f ms\n", ctorMs);
    std::printf("  FontEngine::configure(JetBrains Mono, 14,1.5): %8.2f ms\n", cfgMs);

    // Build 160-col ASCII row and 160-col mixed Starship/ligature/sprite row.
    std::vector<khostty::font::CellInput> asciiRow(160);
    for (int i = 0; i < 160; ++i) {
        asciiRow[i].col = static_cast<uint16_t>(i);
        asciiRow[i].spanCells = 1;
        asciiRow[i].runKey = 1;
        asciiRow[i].codepoints.append(static_cast<uint32_t>('a' + (i % 26)));
    }

    std::vector<khostty::font::CellInput> richRow;
    const uint32_t sampleCps[] = {0xE0B6, 0xF313, ' ', 'd', 'h', 'r', 'u', 'v', ' ', 0xE0B0, ' ', '-', '>', ' ', 0x2500, 0xF43A, ' ', '1', '5', ':'};
    for (int i = 0; i < 160; ++i) {
        khostty::font::CellInput c{};
        c.col = static_cast<uint16_t>(i);
        c.spanCells = 1;
        c.runKey = static_cast<uint64_t>(1 + (i / 10));
        c.codepoints.append(sampleCps[i % 20]);
        richRow.push_back(std::move(c));
    }

    std::vector<khostty::font::ShapedGlyph> out;
    // Prime atlas cache first, then measure steady-state shaping cost.
    engine.shapeRow(0, asciiRow, out);
    engine.shapeRow(1, richRow, out);

    constexpr int kRows = 2000;
    t.restart();
    for (int r = 0; r < kRows; ++r) {
        out.clear();
        engine.shapeRow(r % 50, asciiRow, out);
    }
    const double asciiUsPerRow = (t.nsecsElapsed() / 1e3) / kRows;

    t.restart();
    for (int r = 0; r < kRows; ++r) {
        out.clear();
        engine.shapeRow(r % 50, richRow, out);
    }
    const double richUsPerRow = (t.nsecsElapsed() / 1e3) / kRows;

    std::printf("  shapeRow(160 cols pure ASCII fast-path)      : %8.2f us/row  (%6.2f us / 50-row screen)\n",
                asciiUsPerRow, asciiUsPerRow * 50.0);
    std::printf("  shapeRow(160 cols Starship+PUA+ligatures)    : %8.2f us/row  (%6.2f us / 50-row screen)\n",
                richUsPerRow, richUsPerRow * 50.0);
}

void runVtThroughputBench() {
    std::printf("\n=== 2. VT Ingestion Throughput (20 MiB in 64 KiB PTY chunks) ===\n");
    constexpr size_t kTotalBytes = 20 * 1024 * 1024;
    constexpr size_t kChunkSize = 65536;

    const QByteArray sgrPayload = buildDenseSgrPayload(kTotalBytes);
    const QByteArray asciiPayload = buildPlainAsciiPayload(kTotalBytes);

    const auto runStream = [&](const char* label, const QByteArray& payload, bool withSearch) {
        auto session = khostty::vt::TerminalSession::create(
            std::make_unique<NullTransport>(), 160, 50, 9, 18);
        if (withSearch) {
            session->startSearch(QStringLiteral("dense-SGR"));
        }
        const ProcSnapshot before = sampleProc();
        QElapsedTimer t;
        t.start();
        size_t off = 0;
        while (off < static_cast<size_t>(payload.size())) {
            const size_t n = std::min<size_t>(kChunkSize, static_cast<size_t>(payload.size()) - off);
            session->processVtBytes(QByteArrayView(payload.constData() + off, static_cast<qsizetype>(n)));
            off += n;
        }
        const double wallMs = t.nsecsElapsed() / 1e6;
        const ProcSnapshot after = sampleProc();
        const double mibPerSec = (static_cast<double>(payload.size()) / (1024.0 * 1024.0)) / (wallMs / 1000.0);
        std::printf("  %-44s : %7.2f ms | %7.1f MiB/s | CPU %6.2f ms | RSS %ld KiB\n",
                    label, wallMs, mibPerSec, (after.cpuSec - before.cpuSec) * 1000.0, after.rssKiB);
    };

    runStream("Plain ASCII log (20 MiB, 64K chunks)", asciiPayload, false);
    runStream("Dense 256+Truecolor SGR (20 MiB, 64K chunks)", sgrPayload, false);
    runStream("Dense SGR + active search ('dense-SGR')", sgrPayload, true);
}

void runRenderFrameBench() {
    std::printf("\n=== 3. Per-Frame Render Sync & QRhi Cost (160x50 screen = 8,000 cells) ===\n");
    auto rhi = createHeadlessRhi();
    if (!rhi) {
        std::printf("  [SKIP] No headless OpenGL RHI available.\n");
        return;
    }

    const QSize rtSize(1440, 900);
    std::unique_ptr<QRhiTexture> colorTex(
        rhi->newTexture(QRhiTexture::RGBA8, rtSize, 1,
                        QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    colorTex->create();
    std::unique_ptr<QRhiRenderBuffer> dsBuf(
        rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, rtSize, 1));
    dsBuf->create();
    QRhiTextureRenderTargetDescription rtDesc(QRhiColorAttachment(colorTex.get()));
    rtDesc.setDepthStencilBuffer(dsBuf.get());
    std::unique_ptr<QRhiTextureRenderTarget> rt(rhi->newTextureRenderTarget(rtDesc));
    std::unique_ptr<QRhiRenderPassDescriptor> rpDesc(rt->newCompatibleRenderPassDescriptor());
    rt->setRenderPassDescriptor(rpDesc.get());
    rt->create();

    QQuickWindow::setSceneGraphBackend(QStringLiteral("rhi"));
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QQuickRenderControl rc;
    QQuickWindow window(&rc);
    window.setColor(Qt::transparent);
    window.setGraphicsDevice(QQuickGraphicsDevice::fromRhi(rhi.get()));
    window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(rt.get()));
    window.resize(rtSize);
    window.show();
    QCoreApplication::processEvents();
    if (!rc.initialize()) {
        std::printf("  [SKIP] QQuickRenderControl::initialize() failed.\n");
        return;
    }

    khostty::render::TerminalItem item(window.contentItem());
    item.setSize(QSizeF(rtSize.width(), rtSize.height()));
    item.setFontFamily(QStringLiteral("JetBrains Mono"));
    item.setFontSize(12.0);
    window.requestActivate();
    QCoreApplication::processEvents();
    item.forceActiveFocus();
    {
        QFocusEvent focusIn(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
        QCoreApplication::sendEvent(&item, &focusIn);
    }

    auto session = khostty::vt::TerminalSession::create(
        std::make_unique<NullTransport>(), 160, 50, 9, 18);
    populateRealisticScreen(*session);
    item.setSession(session);

    // Warmup frame (populates glyph atlas).
    rc.polishItems();
    rc.beginFrame();
    rc.sync();
    rc.render();
    rc.endFrame();

    auto* ctx = khostty::render::WindowRhiContext::forWindow(&window);
    khostty::render::TerminalRenderNode directNode(&window, ctx);
    directNode.setSession(session);
    directNode.setBounds(QRectF(0, 0, rtSize.width(), rtSize.height()), 1.0);
    directNode.setItemFocused(true);
    directNode.syncFromSession(); // warmup

    constexpr int kIters = 200;
    QElapsedTimer t;

    // (a) Cursor blink only (zero VT changes!)
    std::vector<double> blinkSamples;
    blinkSamples.reserve(kIters);
    for (int i = 0; i < kIters; ++i) {
        directNode.setCursorBlinkVisible((i & 1) == 0);
        t.start();
        directNode.syncFromSession();
        blinkSamples.push_back(t.nsecsElapsed() / 1e3);
    }

    // (b) 1-char typing on bottom line
    std::vector<double> oneCharSamples;
    oneCharSamples.reserve(kIters);
    for (int i = 0; i < kIters; ++i) {
        session->processVtBytes((i % 40 == 39) ? "\r\x1b[2K> " : "x");
        t.start();
        directNode.syncFromSession();
        oneCharSamples.push_back(t.nsecsElapsed() / 1e3);
    }

    // (c) Full-screen redraw
    populateRealisticScreen(*session);
    std::vector<double> fullSamples;
    fullSamples.reserve(60);
    for (int i = 0; i < 60; ++i) {
        populateRealisticScreen(*session);
        t.start();
        directNode.syncFromSession();
        fullSamples.push_back(t.nsecsElapsed() / 1e3);
    }

    // (d) Full QQuickRenderControl frame (sync + QRhi upload + draw) on 1-char edit
    std::vector<double> gpuFrameSamples;
    gpuFrameSamples.reserve(100);
    for (int i = 0; i < 100; ++i) {
        session->processVtBytes((i % 40 == 39) ? "\r\x1b[2K$ " : "a");
        QCoreApplication::processEvents();
        t.start();
        rc.polishItems();
        rc.beginFrame();
        rc.sync();
        rc.render();
        rc.endFrame();
        gpuFrameSamples.push_back(t.nsecsElapsed() / 1e3);
    }

    std::printf("  syncFromSession (cursor blink, 0 dirty rows) : mean %7.1f us | p50 %7.1f us | p95 %7.1f us\n",
                meanUs(blinkSamples), percentileUs(blinkSamples, 0.50), percentileUs(blinkSamples, 0.95));
    std::printf("  syncFromSession (1-char edit, 1/50 dirty row): mean %7.1f us | p50 %7.1f us | p95 %7.1f us\n",
                meanUs(oneCharSamples), percentileUs(oneCharSamples, 0.50), percentileUs(oneCharSamples, 0.95));
    std::printf("  syncFromSession (full 50-row Starship redraw): mean %7.1f us | p50 %7.1f us | p95 %7.1f us\n",
                meanUs(fullSamples), percentileUs(fullSamples, 0.50), percentileUs(fullSamples, 0.95));
    std::printf("  Full QtQuick+QRhi frame (1-char edit 1440x900): mean %7.1f us | p50 %7.1f us | p95 %7.1f us\n",
                meanUs(gpuFrameSamples), percentileUs(gpuFrameSamples, 0.50), percentileUs(gpuFrameSamples, 0.95));

    // (e) Real-time 2.2s idle timer wakeup checks across cursor & occlusion states.
    const auto describeChildTimers = [&]() -> QString {
        const auto timers = item.findChildren<QTimer*>();
        if (timers.isEmpty()) {
            return QStringLiteral("0 child QTimers (m_blinkTimer unparented/not-visible)");
        }
        int activeTotal = 0;
        int activeBlink530 = 0;
        for (const QTimer* timer : timers) {
            if (timer && timer->isActive()) {
                ++activeTotal;
                if (timer->interval() == 530) {
                    ++activeBlink530;
                }
            }
        }
        return QStringLiteral("%1 child QTimers (%2 active, %3 active @530ms)")
            .arg(timers.size())
            .arg(activeTotal)
            .arg(activeBlink530);
    };

    const auto runIdleCheck = [&](const char* label, const QByteArray& vtSeq, bool occluded) {
        item.setOccluded(occluded);
        if (!vtSeq.isEmpty()) {
            session->processVtBytes(vtSeq);
        }
        QCoreApplication::processEvents();

        int renderReq = 0;
        int sceneChg = 0;
        const auto c1 = QObject::connect(&rc, &QQuickRenderControl::renderRequested, [&]() { ++renderReq; });
        const auto c2 = QObject::connect(&rc, &QQuickRenderControl::sceneChanged, [&]() { ++sceneChg; });

        const uint64_t rendersBefore = item.renderCount();
        const ProcSnapshot idleBefore = sampleProc();
        QEventLoop loop;
        QTimer::singleShot(2200, &loop, &QEventLoop::quit);
        loop.exec();
        const ProcSnapshot idleAfter = sampleProc();
        const uint64_t rendersAfter = item.renderCount();

        QObject::disconnect(c1);
        QObject::disconnect(c2);

        const QString timerInfo = describeChildTimers();
        std::printf("  %-44s : %d wakeups (rr=%d, sc=%d) | renders +%llu | vol_cs +%ld | CPU %.2f ms | %s\n",
                    label,
                    renderReq + sceneChg,
                    renderReq,
                    sceneChg,
                    static_cast<unsigned long long>(rendersAfter - rendersBefore),
                    idleAfter.voluntaryCs - idleBefore.voluntaryCs,
                    (idleAfter.cpuSec - idleBefore.cpuSec) * 1000.0,
                    qPrintable(timerInfo));
    };

    runIdleCheck("Idle 2.2s hidden+steady (\\e[?25l\\e[2 q)", "\x1b[?25l\x1b[2 q", false);
    runIdleCheck("Idle 2.2s visible+steady (\\e[?25h\\e[2 q)", "\x1b[?25h\x1b[2 q", false);
    runIdleCheck("Idle 2.2s occluded+blink (\\e[?25h\\e[1 q)", "\x1b[?25h\x1b[1 q", true);
    item.setOccluded(false);

    window.close();
}

void runQmlChurnBench() {
    std::printf("\n=== 4. QML Shell & Model Churn (100 prompt updates + 100 focus switches) ===\n");
    QTemporaryDir tmp;
    auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                               KConfig::SimpleConfig);
    khostty::KhosttyConfig cfg(sharedCfg);
    khostty::ActionRegistry actions(sharedCfg);
    khostty::qml::AppMenuWatcher watcher;
    watcher.setAvailableOverride(true);

    khostty::qml::AppController ctrl(&cfg, &actions, &watcher, /*spawnPtys=*/false);

    // Inject mock sessions and replace the initial sessionless tab created in AppController ctor
    // so pane 0 has a valid non-null session.
    ctrl.workspace()->setSessionFactory([](const QString&) {
        return khostty::vt::TerminalSession::create(std::make_unique<NullTransport>(), 80, 24, 9, 18);
    });
    ctrl.workspace()->createTab(QString(), tmp.path());
    ctrl.workspace()->closeTab(0);

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("appController"), &ctrl);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Khostty/MainWindow.qml")));
    if (engine.rootObjects().isEmpty()) {
        std::printf("  [FAIL] MainWindow.qml failed to load!\n");
        return;
    }
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    QCoreApplication::processEvents();

    // Create a 2-column x 2-row (3-pane) split layout while sidebar is HIDDEN.
    ctrl.triggerAction(QStringLiteral("new_split_right"));
    ctrl.triggerAction(QStringLiteral("new_split_down"));
    QCoreApplication::processEvents();

    auto* wl = ctrl.workspace()->currentWorklane();
    const auto paneIds = wl->allPaneIds();
    int validSessionCount = 0;
    for (quint64 pid : paneIds) {
        if (wl->sessionForPane(pid) != nullptr) {
            ++validSessionCount;
        }
    }

    QList<QMetaObject::Connection> benchConns;
    bool trackingActive = true;

    int sidebarRebuiltWhileHidden = 0;
    int sidebarModelResetWhileHidden = 0;
    benchConns.append(QObject::connect(ctrl.sidebar(), &khostty::model::SidebarModel::rebuilt, [&]() {
        if (trackingActive && !ctrl.sidebarVisible()) {
            ++sidebarRebuiltWhileHidden;
        }
    }));
    benchConns.append(QObject::connect(ctrl.sidebar(), &QAbstractItemModel::modelReset, [&]() {
        if (trackingActive && !ctrl.sidebarVisible()) {
            ++sidebarModelResetWhileHidden;
        }
    }));

    int activePaneChangedSignals = 0;
    QSet<quint64> uniqueFocusedPanes;
    benchConns.append(QObject::connect(wl, &khostty::model::WorklaneModel::activePaneChanged, [&](quint64 pid) {
        if (trackingActive) {
            ++activePaneChangedSignals;
            uniqueFocusedPanes.insert(pid);
        }
    }));

    int paneItemsCreated = 0;
    int paneItemsDestroyed = 0;
    QSet<QObject*> hookedItems;
    QSet<QObject*> livePanes;

    std::function<void(QQuickItem*)> attachHooks;
    attachHooks = [&](QQuickItem* root) {
        if (!trackingActive || !root || hookedItems.contains(root)) {
            return;
        }
        hookedItems.insert(root);
        const bool isPane = (qobject_cast<khostty::qml::TerminalPaneItem*>(root) != nullptr);
        if (isPane) {
            livePanes.insert(root);
            ++paneItemsCreated;
        }
        benchConns.append(QObject::connect(root, &QObject::destroyed, [&, root, isPane]() {
            if (!trackingActive) {
                return;
            }
            hookedItems.remove(root);
            if (isPane) {
                livePanes.remove(root);
                ++paneItemsDestroyed;
            }
        }));
        benchConns.append(QObject::connect(root, &QQuickItem::childrenChanged, [&, root]() {
            if (!trackingActive) {
                return;
            }
            const auto kids = root->childItems();
            for (QQuickItem* child : kids) {
                attachHooks(child);
            }
        }));
        const auto kids = root->childItems();
        for (QQuickItem* child : kids) {
            attachHooks(child);
        }
    };
    attachHooks(window->contentItem());
    const int initialPaneItemCount = static_cast<int>(livePanes.size());
    const int createdBaseline = paneItemsCreated;
    const int destroyedBaseline = paneItemsDestroyed;

    if (paneIds.isEmpty()) {
        std::printf("  [FAIL] No panes found in current worklane!\n");
        trackingActive = false;
        for (const auto& c : benchConns) {
            QObject::disconnect(c);
        }
        window->close();
        return;
    }

    int promptUpdatesAttempted = 0;
    int promptUpdatesRan = 0;
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < 100; ++i) {
        ++promptUpdatesAttempted;
        const quint64 pid = paneIds[i % paneIds.size()];
        if (auto sess = wl->sessionForPane(pid)) {
            const QByteArray osc = QStringLiteral("\x1b]2;prompt-%1\x07\x1b]7;file://localhost/tmp/dir-%1\x07")
                                       .arg(i)
                                       .toUtf8();
            sess->processVtBytes(osc);
            ++promptUpdatesRan;
        }
        QCoreApplication::processEvents();
        attachHooks(window->contentItem());
    }
    const double promptMs = t.nsecsElapsed() / 1e6;
    const int createdDuringPrompts = paneItemsCreated - createdBaseline;
    const int destroyedDuringPrompts = paneItemsDestroyed - destroyedBaseline;
    const int sidebarRebuiltAfterPrompts = sidebarRebuiltWhileHidden;
    const int sidebarResetAfterPrompts = sidebarModelResetWhileHidden;

    activePaneChangedSignals = 0;
    uniqueFocusedPanes.clear();
    int focusImmediateStick = 0;
    int focusPostEventsStick = 0;
    int focusFinalMismatch = 0;
    t.restart();
    for (int i = 0; i < 100; ++i) {
        const quint64 target = paneIds[(i + 1) % paneIds.size()];
        wl->setActivePane(target);
        if (wl->activePaneId() == target) {
            ++focusImmediateStick;
        }
        QCoreApplication::processEvents();
        if (wl->activePaneId() == target) {
            ++focusPostEventsStick;
        } else {
            ++focusFinalMismatch;
        }
        attachHooks(window->contentItem());
    }
    const double focusMs = t.nsecsElapsed() / 1e6;
    const int createdDuringFocus = paneItemsCreated - createdBaseline - createdDuringPrompts;
    const int destroyedDuringFocus = paneItemsDestroyed - destroyedBaseline - destroyedDuringPrompts;
    const int sidebarRebuiltDuringFocus = sidebarRebuiltWhileHidden - sidebarRebuiltAfterPrompts;
    const int sidebarResetDuringFocus = sidebarModelResetWhileHidden - sidebarResetAfterPrompts;
    const int finalPaneItemCount = static_cast<int>(livePanes.size());

    const ProcSnapshot mem = sampleProc();
    std::printf("  Panes with valid non-null sessions           : %d / %d\n",
                validSessionCount, static_cast<int>(paneIds.size()));
    std::printf("  Initial / final live TerminalPaneItems       : %d / %d\n",
                initialPaneItemCount, finalPaneItemCount);
    std::printf("  100 OSC 2+7 prompt updates (ran %3d/%3d)     : %7.2f ms | created: %d | destroyed: %d | sidebar reset/rebuilt: %d/%d\n",
                promptUpdatesRan, promptUpdatesAttempted, promptMs,
                createdDuringPrompts, destroyedDuringPrompts,
                sidebarResetAfterPrompts, sidebarRebuiltAfterPrompts);
    std::printf("  100 split focus switches (setActivePane)     : %7.2f ms | created: %d | destroyed: %d | sidebar reset/rebuilt: %d/%d\n",
                focusMs, createdDuringFocus, destroyedDuringFocus,
                sidebarResetDuringFocus, sidebarRebuiltDuringFocus);
    std::printf("    setActivePane stickiness                   : immediate %d/100 | post-events %d/100 | mismatch %d | signals %d | unique panes %d\n",
                focusImmediateStick, focusPostEventsStick, focusFinalMismatch,
                activePaneChangedSignals, static_cast<int>(uniqueFocusedPanes.size()));
    std::printf("  SidebarModel resets while hidden (total)     : modelReset=%d | rebuilt=%d\n",
                sidebarModelResetWhileHidden, sidebarRebuiltWhileHidden);
    std::printf("  Process VmRSS / VmHWM / glibc heap live      : %ld KiB / %ld KiB / %.2f MiB\n",
                mem.rssKiB, mem.hwmKiB, mem.heapUsedBytes / (1024.0 * 1024.0));

    trackingActive = false;
    for (const auto& c : benchConns) {
        QObject::disconnect(c);
    }
    benchConns.clear();
    window->close();
}

} // namespace

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
    QStandardPaths::setTestModeEnabled(true);

    QApplication app(argc, argv);
    KLocalizedString::setApplicationDomain("khostty");
    khostty::qml::registerQmlTypes();

    const QString mode = (argc > 1) ? QString::fromLatin1(argv[1]) : QStringLiteral("all");

    std::printf("=================================================================\n");
    std::printf(" Khostty Power & Performance Baseline Audit (mode=%s)\n", qPrintable(mode));
    std::printf("=================================================================\n");

    if (mode == QLatin1String("all") || mode == QLatin1String("font")) {
        runFontBench();
    }
    if (mode == QLatin1String("all") || mode == QLatin1String("vt")) {
        runVtThroughputBench();
    }
    if (mode == QLatin1String("all") || mode == QLatin1String("render")) {
        runRenderFrameBench();
    }
    if (mode == QLatin1String("all") || mode == QLatin1String("qml")) {
        runQmlChurnBench();
    }

    std::printf("\n");
    return 0;
}
