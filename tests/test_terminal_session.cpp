#include <QByteArray>
#include <QCoreApplication>
#include <QProcessEnvironment>
#include <QSignalSpy>
#include <QUrl>
#include <QtTest>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "vt/pty_manager.h"
#include "vt/terminal_session.h"
#include "vt/transport.h"
#include "vt/url_scanner.h"

using namespace khostty::vt;

namespace {

class MockTransport final : public ITerminalTransport {
public:
    bool write(QByteArrayView data) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_closed) {
            return false;
        }
        m_written.append(data.constData(), data.size());
        return true;
    }

    void resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        ++m_resizeCount;
        m_lastCols = cols;
        m_lastRows = rows;
        m_lastWidthPx = widthPx;
        m_lastHeightPx = heightPx;
    }

    pid_t foregroundPid() const override { return m_fgPid; }
    bool hasForegroundProcess() const override { return m_hasFg; }
    bool isPasswordPrompt() const override { return m_password; }

    void close() override {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_closed = true;
    }

    void setDataCallback(DataCallback callback) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_dataCb = std::move(callback);
    }

    void setExitCallback(ExitCallback callback) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_exitCb = std::move(callback);
    }

    void injectData(QByteArrayView bytes) {
        DataCallback cb;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            cb = m_dataCb;
        }
        if (cb) {
            cb(bytes);
        }
    }

    QByteArray takeWritten() {
        std::lock_guard<std::mutex> lock(m_mutex);
        QByteArray out = std::move(m_written);
        m_written.clear();
        return out;
    }

    int resizeCount() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_resizeCount;
    }

    uint16_t lastCols() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_lastCols;
    }

    uint16_t lastRows() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_lastRows;
    }

    uint32_t lastWidthPx() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_lastWidthPx;
    }

    uint32_t lastHeightPx() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_lastHeightPx;
    }

    mutable std::mutex m_mutex;
    QByteArray m_written;
    int m_resizeCount = 0;
    uint16_t m_lastCols = 0;
    uint16_t m_lastRows = 0;
    uint32_t m_lastWidthPx = 0;
    uint32_t m_lastHeightPx = 0;
    pid_t m_fgPid = -1;
    bool m_hasFg = false;
    bool m_password = false;
    bool m_closed = false;
    DataCallback m_dataCb;
    ExitCallback m_exitCb;
};

struct SessionPair {
    std::shared_ptr<TerminalSession> session;
    MockTransport* raw = nullptr;
};

SessionPair makeMockSession(uint16_t cols = 80, uint16_t rows = 24,
                            uint32_t cellW = 10, uint32_t cellH = 20) {
    auto mock = std::make_unique<MockTransport>();
    auto* raw = mock.get();
    auto session = TerminalSession::create(std::move(mock), cols, rows, cellW, cellH);
    return {std::move(session), raw};
}

QString readRowPlainText(GhosttyRenderState state, uint32_t targetRow) {
    GhosttyRenderStateRowIterator rowIt = nullptr;
    ghostty_render_state_row_iterator_new(nullptr, &rowIt);
    ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &rowIt);

    GhosttyRenderStateRowCells cells = nullptr;
    ghostty_render_state_row_cells_new(nullptr, &cells);

    QString out;
    while (ghostty_render_state_row_iterator_next(rowIt)) {
        int32_t y = -1;
        ghostty_render_state_row_get(rowIt, GHOSTTY_RENDER_STATE_ROW_DATA_VIEWPORT_Y, &y);
        if (y != static_cast<int32_t>(targetRow)) {
            continue;
        }
        ghostty_render_state_row_get(rowIt, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &cells);
        while (ghostty_render_state_row_cells_next(cells)) {
            GhosttyCell rawCell = 0;
            ghostty_render_state_row_cells_get(cells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW, &rawCell);
            uint32_t cp = 0;
            ghostty_cell_get(rawCell, GHOSTTY_CELL_DATA_CODEPOINT, &cp);
            if (cp == 0) {
                out.append(QLatin1Char(' '));
            } else {
                const char32_t c = static_cast<char32_t>(cp);
                out.append(QString::fromUcs4(&c, 1));
            }
        }
        break;
    }

    ghostty_render_state_row_cells_free(cells);
    ghostty_render_state_row_iterator_free(rowIt);
    return out;
}

} // namespace

class TestTerminalSession : public QObject {
    Q_OBJECT

private slots:
    void testPtyEchoAndPidfdReaping() {
        auto transport = PtyManager::instance().spawnLocalPty(
            QStringLiteral("/bin/sh"),
            {QStringLiteral("-c"), QStringLiteral("echo hello_pty_world; exit 42")},
            {}, {}, 80, 24, 800, 480);
        QVERIFY(transport != nullptr);

        auto session = TerminalSession::create(std::move(transport), 80, 24, 10, 20);
        QSignalSpy exitSpy(session.get(), &TerminalSession::childExited);

        QVERIFY(exitSpy.wait(5000));
        QCOMPARE(exitSpy.count(), 1);
        QCOMPARE(exitSpy.takeFirst().at(0).toInt(), 42);
        QVERIFY(session->hasExited());
        QCOMPARE(session->exitCode(), 42);

        QCoreApplication::processEvents();
        QString row0;
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta&) {
            row0 = readRowPlainText(state, 0);
        });
        QVERIFY2(row0.contains(QStringLiteral("hello_pty_world")), qPrintable(row0));
    }

    void testPtyEnvSanitization() {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), QStringLiteral("bad_token"));
        env.insert(QStringLiteral("INVOCATION_ID"), QStringLiteral("bad_inv"));
        env.insert(QStringLiteral("JOURNAL_STREAM"), QStringLiteral("bad_journal"));
        env.insert(QStringLiteral("NOTIFY_SOCKET"), QStringLiteral("/tmp/bad.sock"));
        env.insert(QStringLiteral("GIO_LAUNCHED_DESKTOP_FILE"), QStringLiteral("bad.desktop"));
        env.insert(QStringLiteral("GIO_LAUNCHED_DESKTOP_FILE_PID"), QStringLiteral("99999"));
        env.insert(QStringLiteral("DESKTOP_STARTUP_ID"), QStringLiteral("bad_startup"));
        env.insert(QStringLiteral("TERM"), QStringLiteral("dumb"));

        const QString cmd = QStringLiteral(
            "printf 'T=%s C=%s X=%s I=%s J=%s N=%s G=%s P=%s D=%s\\n' "
            "\"$TERM\" \"$COLORTERM\" \"$XDG_ACTIVATION_TOKEN\" \"$INVOCATION_ID\" "
            "\"$JOURNAL_STREAM\" \"$NOTIFY_SOCKET\" \"$GIO_LAUNCHED_DESKTOP_FILE\" "
            "\"$GIO_LAUNCHED_DESKTOP_FILE_PID\" \"$DESKTOP_STARTUP_ID\"");

        auto transport = PtyManager::instance().spawnLocalPty(
            QStringLiteral("/bin/sh"), {QStringLiteral("-c"), cmd}, {}, env, 120, 24, 1200, 480);
        QVERIFY(transport != nullptr);

        auto session = TerminalSession::create(std::move(transport), 120, 24, 10, 20);
        QSignalSpy exitSpy(session.get(), &TerminalSession::childExited);
        QVERIFY(exitSpy.wait(5000));

        QCoreApplication::processEvents();
        QString row0;
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta&) {
            row0 = readRowPlainText(state, 0).trimmed();
        });
        QCOMPARE(row0, QStringLiteral("T=xterm-256color C=truecolor X= I= J= N= G= P= D="));
    }

    void testZeroResizeSuppressed() {
        auto [session, mock] = makeMockSession(80, 24, 10, 20);

        session->resize(0, 24, 10, 20);
        session->resize(80, 0, 10, 20);
        session->resize(0, 0, 10, 20);
        session->resize(80, 24, 0, 20);
        session->resize(80, 24, 10, 0);
        QCOMPARE(mock->resizeCount(), 0);
        QCOMPARE(session->cols(), uint16_t(80));
        QCOMPARE(session->rows(), uint16_t(24));

        // Same dimensions: suppressed as no-op.
        session->resize(80, 24, 10, 20);
        QCOMPARE(mock->resizeCount(), 0);

        // Real change propagates in integer physical pixels.
        session->resize(100, 30, 9, 19);
        QCOMPARE(mock->resizeCount(), 1);
        QCOMPARE(mock->lastCols(), uint16_t(100));
        QCOMPARE(mock->lastRows(), uint16_t(30));
        QCOMPARE(mock->lastWidthPx(), uint32_t(900));
        QCOMPARE(mock->lastHeightPx(), uint32_t(570));
    }

    void testVtReflowAndScrollback() {
        auto [session, mock] = makeMockSession(40, 10, 10, 20);
        (void)mock;

        // Write a 30-char line, shrink to 15 cols (wraps into 2 rows), then grow back.
        session->processVtBytes("ABCDEFGHIJKLMNOPQRSTUVWXYZ1234\r\n");
        session->resize(15, 10, 10, 20);

        QString r0, r1;
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta&) {
            r0 = readRowPlainText(state, 0).trimmed();
            r1 = readRowPlainText(state, 1).trimmed();
        });
        QCOMPARE(r0, QStringLiteral("ABCDEFGHIJKLMNO"));
        QCOMPARE(r1, QStringLiteral("PQRSTUVWXYZ1234"));

        session->resize(40, 10, 10, 20);
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta&) {
            r0 = readRowPlainText(state, 0).trimmed();
        });
        QCOMPARE(r0, QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ1234"));

        // Scrollback: emit 60 lines into 10-row screen.
        for (int i = 0; i < 60; ++i) {
            const QByteArray line = QStringLiteral("LINE_%1\r\n").arg(i, 2, 10, QLatin1Char('0')).toUtf8();
            session->processVtBytes(line);
        }

        RenderSnapshotMeta meta;
        session->syncRenderState([&](GhosttyRenderState, const RenderSnapshotMeta& m) {
            meta = m;
        });
        QVERIFY(meta.scrollbar.total >= 60);
        QVERIFY(meta.viewportActive);

        session->scrollViewportTop();
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta& m) {
            meta = m;
            r0 = readRowPlainText(state, 0).trimmed();
        });
        QVERIFY(!meta.viewportActive);
        QCOMPARE(meta.scrollbar.offset, uint64_t(0));
        QCOMPARE(r0, QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ1234"));

        session->scrollViewportBottom();
        session->syncRenderState([&](GhosttyRenderState, const RenderSnapshotMeta& m) {
            meta = m;
        });
        QVERIFY(meta.viewportActive);
    }

    void testSearchAcrossScrollbackAndNavigation() {
        auto [session, mock] = makeMockSession(40, 5, 10, 20);
        (void)mock;

        session->processVtBytes("alpha target_one\r\n");
        for (int i = 0; i < 20; ++i) {
            session->processVtBytes("filler line\r\n");
        }
        session->processVtBytes("beta TARGET_two\r\n");
        session->processVtBytes("gamma target_three\r\n");

        session->startSearch(QStringLiteral("target"));
        QCOMPARE(session->searchMatchCount(), size_t(3));
        QVERIFY(session->searchSelectedIndex().has_value());
        const size_t firstIdx = *session->searchSelectedIndex();

        session->searchNext();
        QVERIFY(session->searchSelectedIndex().has_value());
        QVERIFY(*session->searchSelectedIndex() != firstIdx);

        session->searchPrevious();
        QCOMPARE(*session->searchSelectedIndex(), firstIdx);

        RenderSnapshotMeta meta;
        session->syncRenderState([&](GhosttyRenderState, const RenderSnapshotMeta& m) {
            meta = m;
        });
        QCOMPARE(meta.searchTotalMatches, size_t(3));
        QVERIFY(!meta.searchViewportMatches.empty());

        session->endSearch();
        QCOMPARE(session->searchMatchCount(), size_t(0));
    }

    void testSearchRefreshIsCoalescedAndOffIoPath() {
        auto [session, mock] = makeMockSession(40, 5, 10, 20);
        (void)mock;

        session->processVtBytes("first target\r\n");
        session->startSearch(QStringLiteral("target"));
        QCOMPARE(session->searchMatchCount(), size_t(1));

        // Output injected while a search is active must NOT run search synchronously;
        // the coalesced timer picks it up shortly afterwards.
        QSignalSpy changedSpy(session.get(), &TerminalSession::searchChanged);
        changedSpy.clear();
        for (int i = 0; i < 50; ++i) {
            session->processVtBytes("another target\r\n");
        }
        QCoreApplication::processEvents();
        QTRY_COMPARE_WITH_TIMEOUT(session->searchMatchCount(), size_t(51), 2000);

        // 50 chunks injected back-to-back must coalesce into far fewer refreshes.
        QVERIFY2(changedSpy.count() >= 1 && changedSpy.count() < 10,
                 qPrintable(QString::number(changedSpy.count())));

        // Late output after the timer fired re-arms a trailing refresh.
        session->processVtBytes("late TARGET\r\n");
        QTRY_COMPARE_WITH_TIMEOUT(session->searchMatchCount(), size_t(52), 2000);

        // Direct navigation stays crisp and valid.
        session->searchNext();
        QVERIFY(session->searchSelectedIndex().has_value());
        session->searchPrevious();
        QVERIFY(session->searchSelectedIndex().has_value());

        // After endSearch no refresh is scheduled and counts stay zero.
        session->endSearch();
        session->processVtBytes("post target\r\n");
        QTest::qWait(150);
        QCOMPARE(session->searchMatchCount(), size_t(0));
    }

    void testPtyFloodWithReadBudgetStillCompletes() {
        // ~3 MiB of output exceeds the 512 KiB per-activation read budget several times.
        auto transport = PtyManager::instance().spawnLocalPty(
            QStringLiteral("/bin/sh"),
            {QStringLiteral("-c"),
             QStringLiteral("head -c 3145728 /dev/zero | tr '\\0' 'x' | fold -w 79; "
                            "echo FLOOD_DONE; exit 3")},
            {}, {}, 80, 24, 800, 480);
        QVERIFY(transport != nullptr);

        auto session = TerminalSession::create(std::move(transport), 80, 24, 10, 20);
        QSignalSpy exitSpy(session.get(), &TerminalSession::childExited);
        QVERIFY(exitSpy.wait(20000) || exitSpy.count() == 1);
        QCOMPARE(session->exitCode(), 3);

        QCoreApplication::processEvents();
        bool sawDone = false;
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta&) {
            for (uint32_t r = 0; r < 24; ++r) {
                if (readRowPlainText(state, r).contains(QStringLiteral("FLOOD_DONE"))) {
                    sawDone = true;
                    break;
                }
            }
        });
        QVERIFY2(sawDone, "final bytes after budgeted drains must not be lost");
    }

    void testSelectionGesturesAndSelectAll() {
        auto [session, mock] = makeMockSession(40, 5, 10, 20);
        (void)mock;

        session->processVtBytes("hello world\r\nsecond line");
        QVERIFY(!session->hasSelection());

        // Drag across "hello" (cols 0..4 on row 0; pass right half of cell 4).
        session->selectionPress(2.0, 5.0, 100000000ULL);
        session->selectionDrag(48.0, 5.0, false);
        session->selectionRelease(48.0, 5.0);
        QVERIFY(session->hasSelection());
        QCOMPARE(session->selectedText(), QStringLiteral("hello"));

        session->clearSelection();
        QVERIFY(!session->hasSelection());

        session->selectAll();
        QVERIFY(session->hasSelection());
        QVERIFY(session->selectedText().contains(QStringLiteral("second line")));
    }

    void testKittyKeyAndMouseEncoding() {
        auto [session, mock] = makeMockSession(80, 24, 10, 20);

        // Enable Kitty keyboard protocol disambiguate mode (CSI > 1 u).
        session->processVtBytes("\x1b[>1u");
        mock->takeWritten();

        session->sendKey(GHOSTTY_KEY_ACTION_PRESS,
                         GHOSTTY_KEY_A,
                         GHOSTTY_MODS_CTRL,
                         0,
                         QStringLiteral("a"),
                         'a',
                         false);
        const QByteArray keyBytes = mock->takeWritten();
        QVERIFY2(keyBytes.contains("\x1b[97;5u"), keyBytes.constData());

        // Enable normal mouse tracking (1000) + SGR mouse format (1006).
        session->processVtBytes("\x1b[?1000h\x1b[?1006h");
        QVERIFY(session->isMouseTrackingActive());
        mock->takeWritten();

        session->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS,
                           GHOSTTY_MOUSE_BUTTON_LEFT,
                           0,
                           25.0f, // col 2 -> 1-based col 3
                           45.0f  // row 2 -> 1-based row 3
        );
        const QByteArray mouseBytes = mock->takeWritten();
        QCOMPARE(mouseBytes, QByteArray("\x1b[<0;3;3M"));

        session->sendMouse(GHOSTTY_MOUSE_ACTION_RELEASE,
                           GHOSTTY_MOUSE_BUTTON_LEFT,
                           0,
                           25.0f,
                           45.0f);
        QCOMPARE(mock->takeWritten(), QByteArray("\x1b[<0;3;3m"));

        // Verify button-event tracking (mode 1002) uses a bitmask:
        // press Left, press Right, release Right -> motion must STILL report because Left is held.
        session->processVtBytes("\x1b[?1002h");
        mock->takeWritten();
        session->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS, GHOSTTY_MOUSE_BUTTON_LEFT, 0, 15.0f, 25.0f);
        session->sendMouse(GHOSTTY_MOUSE_ACTION_PRESS, GHOSTTY_MOUSE_BUTTON_RIGHT, 0, 15.0f, 25.0f);
        session->sendMouse(GHOSTTY_MOUSE_ACTION_RELEASE, GHOSTTY_MOUSE_BUTTON_RIGHT, 0, 15.0f, 25.0f);
        mock->takeWritten();
        session->sendMouse(GHOSTTY_MOUSE_ACTION_MOTION, GHOSTTY_MOUSE_BUTTON_LEFT, 0, 35.0f, 25.0f);
        const QByteArray dragBytes = mock->takeWritten();
        QVERIFY2(!dragBytes.isEmpty(), "Expected motion report while Left button remains pressed");

        session->sendMouse(GHOSTTY_MOUSE_ACTION_RELEASE, GHOSTTY_MOUSE_BUTTON_LEFT, 0, 35.0f, 25.0f);
        mock->takeWritten();
        session->sendMouse(GHOSTTY_MOUSE_ACTION_MOTION, GHOSTTY_MOUSE_BUTTON_UNKNOWN, 0, 55.0f, 25.0f);
        QVERIFY2(mock->takeWritten().isEmpty(), "Expected no motion report after all buttons released");
    }

    void testMode2026RenderHoldAndWatchdog() {
        auto [session, mock] = makeMockSession(40, 5, 10, 20);
        (void)mock;

        session->processVtBytes("BEFORE");
        QString row0;
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta&) {
            row0 = readRowPlainText(state, 0).trimmed();
        });
        QCOMPARE(row0, QStringLiteral("BEFORE"));

        // Begin synchronized output (mode 2026) and write new text while held.
        session->processVtBytes("\x1b[?2026h\rAFTER ");
        QVERIFY(session->isRenderHeld());

        // Render state MUST remain frozen at BEFORE.
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta& meta) {
            QVERIFY(meta.renderHeld);
            row0 = readRowPlainText(state, 0).trimmed();
        });
        QCOMPARE(row0, QStringLiteral("BEFORE"));

        // End mode 2026: AFTER becomes visible.
        session->processVtBytes("\x1b[?2026l");
        QVERIFY(!session->isRenderHeld());
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta& meta) {
            QVERIFY(!meta.renderHeld);
            row0 = readRowPlainText(state, 0).trimmed();
        });
        QCOMPARE(row0, QStringLiteral("AFTER"));

        // Now test stuck mode 2026 watchdog (1000 ms).
        QSignalSpy holdSpy(session.get(), &TerminalSession::renderHoldChanged);
        session->processVtBytes("\x1b[?2026h\rSTUCK ");
        QCoreApplication::processEvents();
        QVERIFY(session->isRenderHeld());

        QTRY_VERIFY_WITH_TIMEOUT(!session->isRenderHeld(), 2000);
        session->syncRenderState([&](GhosttyRenderState state, const RenderSnapshotMeta& meta) {
            QVERIFY(!meta.renderHeld);
            row0 = readRowPlainText(state, 0).trimmed();
        });
        QCOMPARE(row0, QStringLiteral("STUCK"));
        QVERIFY(!holdSpy.isEmpty());
    }

    void testUnsafePasteDetection() {
        auto [session, mock] = makeMockSession(80, 24, 10, 20);
        QSignalSpy unsafeSpy(session.get(), &TerminalSession::unsafePasteRequested);

        QVERIFY(TerminalSession::isPasteSafe("hello world"));
        QVERIFY(!TerminalSession::isPasteSafe("ls\nrm -rf /"));
        QVERIFY(!TerminalSession::isPasteSafe("cmd\r"));
        QVERIFY(!TerminalSession::isPasteSafe("x\x1b[201~evil"));

        // Unbracketed paste with newline must be refused and emit unsafePasteRequested.
        session->pasteText(QStringLiteral("echo hi\nwhoami"));
        QVERIFY(unsafeSpy.wait(1000));
        QCOMPARE(mock->takeWritten(), QByteArray());

        // Confirmed retry writes encoded bytes (newlines -> CR when unbracketed).
        session->pasteTextConfirmed(QStringLiteral("echo hi\nwhoami"));
        QCOMPARE(mock->takeWritten(), QByteArray("echo hi\rwhoami"));

        // In bracketed paste mode, plain newlines are wrapped safely,
        // while the terminator \x1b[201~ is still rejected.
        session->processVtBytes("\x1b[?2004h");
        QVERIFY(session->isBracketedPasteActive());
        unsafeSpy.clear();

        session->pasteText(QStringLiteral("line1\nline2"));
        QCoreApplication::processEvents();
        QCOMPARE(unsafeSpy.count(), 0);
        QCOMPARE(mock->takeWritten(), QByteArray("\x1b[200~line1\nline2\x1b[201~"));

        session->pasteText(QStringLiteral("bad\x1b[201~inject"));
        QVERIFY(unsafeSpy.wait(1000));
        QCOMPARE(mock->takeWritten(), QByteArray());
    }

    void testOsc52ReadNeverAutoConfirms() {
        auto [session, mock] = makeMockSession(80, 24, 10, 20);
        QSignalSpy readSpy(session.get(), &TerminalSession::clipboardReadRequested);

        session->processVtBytes("\x1b]52;c;?\x07");
        QVERIFY(readSpy.wait(1000));
        QCOMPARE(readSpy.count(), 1);
        // MUST NOT write any clipboard data automatically (only empty denial is permitted).
        const QByteArray autoReply = mock->takeWritten();
        QVERIFY2(autoReply.isEmpty() || autoReply == QByteArray("\x1b]52;c;\x07"),
                 autoReply.constData());

        const quint64 firstId = readSpy.takeFirst().at(0).toULongLong();
        QVERIFY(session->denyClipboardRead(firstId));
        QCOMPARE(mock->takeWritten(), QByteArray());
        // Second deny/complete for same ID fails cleanly.
        QVERIFY(!session->completeClipboardRead(firstId, QStringLiteral("nope")));

        // Explicit approval sends encoded OSC 52 response after clearing the empty denial.
        session->processVtBytes("\x1b]52;c;?\x07");
        QVERIFY(readSpy.wait(1000));
        const QByteArray secondAutoReply = mock->takeWritten();
        QVERIFY2(secondAutoReply.isEmpty() || secondAutoReply == QByteArray("\x1b]52;c;\x07"),
                 secondAutoReply.constData());
        const quint64 secondId = readSpy.takeFirst().at(0).toULongLong();
        QVERIFY(session->completeClipboardRead(secondId, QStringLiteral("secret")));
        QCOMPARE(mock->takeWritten(),
                 QByteArray("\x1b]52;c;") + QByteArray("secret").toBase64() + "\x07");
    }

    void testUrlAllowlistOsc8AndSoftWrapScan() {
        QVERIFY(UrlScanner::isAllowedExternalUrl(QUrl(QStringLiteral("https://ghostty.org/docs"))));
        QVERIFY(UrlScanner::isAllowedExternalUrl(QUrl(QStringLiteral("http://example.com"))));
        QVERIFY(UrlScanner::isAllowedExternalUrl(QUrl(QStringLiteral("mailto:user@example.com"))));
        QVERIFY(UrlScanner::isAllowedExternalUrl(QUrl(QStringLiteral("HTTPS://example.com"))));

        QVERIFY(!UrlScanner::isAllowedExternalUrl(QUrl(QStringLiteral("file:///etc/passwd"))));
        QVERIFY(!UrlScanner::isAllowedExternalUrl(QUrl(QStringLiteral("javascript:alert(1)"))));
        QVERIFY(!UrlScanner::isAllowedExternalUrl(QUrl(QStringLiteral("relative/path"))));
        QVERIFY(!UrlScanner::isAllowedExternalUrl(QUrl()));

        // Narrow 20-col terminal forces plain-text URL to soft-wrap across rows.
        auto [session, mock] = makeMockSession(20, 6, 10, 20);
        (void)mock;

        session->processVtBytes("https://example.com/very/long/path/page\r\n");
        // Col 5 on row 0 and col 5 on row 1 must both resolve to the full wrapped URL.
        const QString expected = QStringLiteral("https://example.com/very/long/path/page");
        QCOMPARE(session->urlAt(5, 0), expected);
        QCOMPARE(session->urlAt(5, 1), expected);

        // OSC 8 hyperlink lookup on row 2.
        session->processVtBytes("\x1b]8;;https://kde.org\x1b\\ClickHere\x1b]8;;\x1b\\\r\n");
        QCOMPARE(session->urlAt(2, 2), QStringLiteral("https://kde.org"));
        QCOMPARE(session->urlAt(12, 2), QString());
    }

    void testColorSchemeAndDirtyCoalescing() {
        auto [session, mock] = makeMockSession(80, 24, 10, 20);

        // Mode 2031 report on theme change.
        session->processVtBytes("\x1b[?2031h");
        mock->takeWritten();
        session->setColorScheme(false);
        QCOMPARE(mock->takeWritten(), QByteArray("\x1b[?997;2n"));
        session->setColorScheme(true);
        QCOMPARE(mock->takeWritten(), QByteArray("\x1b[?997;1n"));

        // Dirty coalescing: multiple VT writes before syncRenderState emit dirty() once.
        session->syncRenderState([](GhosttyRenderState, const RenderSnapshotMeta&) {});
        QCoreApplication::processEvents();
        QSignalSpy dirtySpy(session.get(), &TerminalSession::dirty);
        session->processVtBytes("one");
        session->processVtBytes("two");
        session->processVtBytes("three");
        QCoreApplication::processEvents();
        QCOMPARE(dirtySpy.count(), 1);

        // After syncRenderState consumes dirty, another write emits dirty() again.
        session->syncRenderState([](GhosttyRenderState, const RenderSnapshotMeta&) {});
        session->processVtBytes("four");
        QCoreApplication::processEvents();
        QCOMPARE(dirtySpy.count(), 2);

        // OSC 7 URI parsing.
        QCOMPARE(TerminalSession::parseOsc7Path(QStringLiteral("file://host/home/user/dir%20name")),
                 QStringLiteral("/home/user/dir name"));
        QCOMPARE(TerminalSession::parseOsc7Path(QStringLiteral("/plain/path")),
                 QStringLiteral("/plain/path"));
    }
};

QTEST_MAIN(TestTerminalSession)
#include "test_terminal_session.moc"
