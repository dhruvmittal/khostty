#pragma once

#include "vt/transport.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <ghostty/vt.h>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

namespace khostty::vt {

/**
 * Plain-data metadata snapshotted alongside GhosttyRenderState while
 * m_terminalMutex is held so the renderer never needs to re-lock the terminal.
 */
struct RenderSnapshotMeta {
    struct SearchViewportMatch {
        uint16_t startX = 0;
        uint32_t startY = 0;
        uint16_t endX = 0;
        uint32_t endY = 0;
        bool selected = false;
    };

    GhosttyTerminalScrollbar scrollbar{};
    uint16_t cols = 0;
    uint16_t rows = 0;
    uint32_t cellWidthPx = 0;
    uint32_t cellHeightPx = 0;
    bool renderHeld = false;
    bool isDarkColorScheme = true;
    bool isAltScreen = false;
    bool viewportActive = true;
    GhosttyMouseShape mouseShape = GHOSTTY_MOUSE_SHAPE_TEXT;
    QString title;
    QString pwd;

    size_t searchTotalMatches = 0;
    size_t searchSelectedIndex = 0;
    bool searchHasSelection = false;
    std::vector<SearchViewportMatch> searchViewportMatches;
};

/**
 * Headless terminal session wrapping official libghostty-vt and an
 * ITerminalTransport (local PTY or future SSH channel / test harness).
 *
 * Ownership contract:
 *  - Owned via std::shared_ptr<TerminalSession> by WorklaneModel (never by QML items).
 *
 * Strict locking invariants:
 *  - Lock order: m_terminalMutex -> m_renderStateMutex (NEVER reverse).
 *  - Leaf-lock rule: never emit Qt signals, touch QClipboard, or acquire
 *    PtyManager write-queue locks while holding m_terminalMutex.
 */
class TerminalSession : public QObject {
    Q_OBJECT

public:
    static constexpr int kRenderHoldWatchdogMs = 1000;
    static constexpr int kSearchRefreshIntervalMs = 50;

    using RenderCallback = std::function<void(GhosttyRenderState renderState,
                                              const RenderSnapshotMeta& meta)>;

    static std::shared_ptr<TerminalSession> create(
        std::unique_ptr<ITerminalTransport> transport,
        uint16_t cols = 80,
        uint16_t rows = 24,
        uint32_t cellWidthPx = 9,
        uint32_t cellHeightPx = 18,
        QObject* parent = nullptr);

    explicit TerminalSession(
        std::unique_ptr<ITerminalTransport> transport,
        uint16_t cols = 80,
        uint16_t rows = 24,
        uint32_t cellWidthPx = 9,
        uint32_t cellHeightPx = 18,
        QObject* parent = nullptr);

    ~TerminalSession() override;

    TerminalSession(const TerminalSession&) = delete;
    TerminalSession& operator=(const TerminalSession&) = delete;

    // --- Two-phase render snapshot ---
    /**
     * Synchronize GhosttyRenderState from the terminal (unless held by mode 2026)
     * and invoke `callback` under m_renderStateMutex with m_terminalMutex already
     * released. Safe to call from Qt Quick's render thread (synchronize()).
     */
    bool syncRenderState(const RenderCallback& callback);
    [[nodiscard]] bool isRenderHeld() const;

    // --- Sizing (integer physical pixels) ---
    void resize(uint16_t cols, uint16_t rows, uint32_t cellWidthPx, uint32_t cellHeightPx);
    [[nodiscard]] uint16_t cols() const;
    [[nodiscard]] uint16_t rows() const;
    [[nodiscard]] uint32_t cellWidthPx() const;
    [[nodiscard]] uint32_t cellHeightPx() const;

    // --- Appearance / configuration ---
    void setColorScheme(bool isDark);
    [[nodiscard]] bool isDarkColorScheme() const;
    void setDefaultColors(GhosttyColorRgb fg,
                          GhosttyColorRgb bg,
                          GhosttyColorRgb cursor,
                          const GhosttyColorRgb* palette256 = nullptr);
    void setDefaultCursorStyle(GhosttyCursorStyle style, bool blink);
    void setScrollbackMaxLines(size_t lines);
    void setScrollbackMaxBytes(size_t bytes);
    void resetTerminal();

    // --- Metadata & status ---
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString currentWorkingDirectory() const;
    [[nodiscard]] QString processName() const;
    [[nodiscard]] bool needsConfirmClose() const;
    [[nodiscard]] bool isPasswordPrompt() const;
    [[nodiscard]] bool hasSelection() const;
    [[nodiscard]] bool isMouseTrackingActive() const;
    [[nodiscard]] bool isAltScreenActive() const;
    [[nodiscard]] bool isBracketedPasteActive() const;
    [[nodiscard]] GhosttyMouseShape mouseShape() const;
    [[nodiscard]] bool hasExited() const;
    [[nodiscard]] int exitCode() const;

    // --- Input ---
    void sendKey(GhosttyKeyAction action,
                 GhosttyKey key,
                 GhosttyMods mods,
                 GhosttyMods consumedMods,
                 const QString& utf8,
                 uint32_t unshiftedCodepoint,
                 bool composing = false);
    void sendPreeditText(const QString& text);
    void sendRawBytes(QByteArrayView bytes);
    void sendMouse(GhosttyMouseAction action,
                   GhosttyMouseButton button,
                   GhosttyMods mods,
                   float xPx,
                   float yPx);
    void sendFocus(bool focused);

    // --- Scroll ---
    void scrollViewportDelta(intptr_t lines);
    void scrollViewportRow(size_t row);
    void scrollViewportTop();
    void scrollViewportBottom();
    void scrollViewportPrompt(intptr_t delta);

    // --- Paste & OSC 52 security ---
    [[nodiscard]] static bool isPasteSafe(QByteArrayView data);
    void pasteText(const QString& text,
                   GhosttyClipboardLocation location = GHOSTTY_CLIPBOARD_LOCATION_STANDARD);
    void pasteTextConfirmed(const QString& text,
                            GhosttyClipboardLocation location = GHOSTTY_CLIPBOARD_LOCATION_STANDARD);
    bool completeClipboardRead(quint64 requestId, const QString& text);
    bool denyClipboardRead(quint64 requestId);

    // --- Selection ---
    void clearSelection();
    void selectAll();
    [[nodiscard]] QString selectedText() const;
    void selectionPress(double xPx, double yPx, uint64_t timeNs = 0);
    void selectionDrag(double xPx, double yPx, bool rectangle = false);
    void selectionRelease(double xPx, double yPx);
    void selectionReset();

    // --- Search ---
    void startSearch(const QString& needle);
    void navigateSearch(bool older);
    void searchNext();
    void searchPrevious();
    void endSearch();
    void runSearchStep();
    [[nodiscard]] QString searchNeedle() const;
    [[nodiscard]] size_t searchMatchCount() const;
    [[nodiscard]] std::optional<size_t> searchSelectedIndex() const;

    // --- URL lookup ---
    [[nodiscard]] QString urlAt(uint16_t col, uint32_t viewportRow) const;
    [[nodiscard]] QString urlAtPixel(double xPx, double yPx) const;

    // --- Lifecycle ---
    void close();

    // --- Test / direct VT ingestion helper ---
    void processVtBytes(QByteArrayView data);

    // Helper for parsing OSC 7 file:// URI to local path (public for testing/reuse).
    [[nodiscard]] static QString parseOsc7Path(const QString& rawPwd);

signals:
    void dirty();
    void bell();
    void titleChanged(const QString& title);
    void pwdChanged(const QString& pwd);
    void desktopNotification(const QString& title, const QString& body);
    void clipboardWriteRequested(GhosttyClipboardLocation location,
                                 const QString& text,
                                 bool granted);
    void clipboardReadRequested(quint64 requestId,
                                GhosttyClipboardLocation location,
                                const QStringList& mimes,
                                const QString& programName);
    void unsafePasteRequested(const QString& text, GhosttyClipboardLocation location);
    void searchChanged();
    void progressReportChanged(int state, int progress);
    void childExited(int exitCode);
    void renderHoldChanged(bool held);
    void windowResizeRequested(uint16_t rows, uint16_t cols);

private:
    struct PendingEvent;
    struct PendingClipboardRead {
        GhosttyClipboardLocation location = GHOSTTY_CLIPBOARD_LOCATION_STANDARD;
        QStringList mimes;
        QString programName;
    };

    void setupTerminalCallbacks();
    void flushPendingEffects(QByteArray&& ptyWrites, std::vector<PendingEvent>&& events);
    void markDirtyCoalesced();
    void scheduleSearchRefresh();
    void onSearchRefreshTimer();
    void armRenderHoldWatchdog(uint64_t generation);
    void disarmRenderHoldWatchdog(uint64_t generation);
    void onRenderHoldWatchdog();
    void updateCachedSelectionStateLocked();
    void updateCachedSearchLocked();
    void updateMouseEncoderSizeLocked();
    std::optional<GhosttyGridRef> gridRefAtPixelLocked(double xPx, double yPx) const;
    void pasteTextInternal(const QString& text,
                           GhosttyClipboardLocation location,
                           bool allowUnsafe);
    void writeTransportBytes(QByteArrayView bytes);

    // Static libghostty-vt effect callbacks (invoked under m_terminalMutex).
    static void cbWritePty(GhosttyTerminal terminal, void* userdata, const uint8_t* data, size_t len);
    static void cbBell(GhosttyTerminal terminal, void* userdata);
    static void cbTitleChanged(GhosttyTerminal terminal, void* userdata);
    static void cbPwdChanged(GhosttyTerminal terminal, void* userdata);
    static GhosttyString cbEnquiry(GhosttyTerminal terminal, void* userdata);
    static GhosttyString cbXtversion(GhosttyTerminal terminal, void* userdata);
    static bool cbSize(GhosttyTerminal terminal, void* userdata, GhosttySizeReportSize* outSize);
    static bool cbColorScheme(GhosttyTerminal terminal, void* userdata, GhosttyColorScheme* outScheme);
    static bool cbDeviceAttributes(GhosttyTerminal terminal, void* userdata, GhosttyDeviceAttributes* outAttrs);
    static void cbClipboardWrite(GhosttyTerminal terminal, void* userdata, const GhosttyClipboardWrite* write);
    static void cbClipboardRead(GhosttyTerminal terminal, void* userdata, const GhosttyClipboardRead* read);
    static void cbDesktopNotification(GhosttyTerminal terminal, void* userdata, const GhosttyTerminalDesktopNotification* notification);
    static void cbProgressReport(GhosttyTerminal terminal, void* userdata, const GhosttyTerminalProgressReport* report);
    static void cbRenderHold(GhosttyTerminal terminal, void* userdata, bool held);
    static void cbReset(GhosttyTerminal terminal, void* userdata);
    static void cbResizeWindow(GhosttyTerminal terminal, void* userdata, const GhosttyTerminalResizeWindow* request);

    std::unique_ptr<ITerminalTransport> m_transport;

    // Strict lock order: m_terminalMutex -> m_renderStateMutex.
    mutable std::mutex m_terminalMutex;
    mutable std::mutex m_renderStateMutex;

    GhosttyTerminal m_terminal = nullptr;
    GhosttyRenderState m_renderState = nullptr;
    GhosttyKeyEncoder m_keyEncoder = nullptr;
    GhosttyMouseEncoder m_mouseEncoder = nullptr;
    GhosttySearch m_search = nullptr;
    GhosttySelectionGesture m_selectionGesture = nullptr;

    // Buffers populated only while m_terminalMutex is held, drained outside the lock.
    QByteArray m_pendingPtyWrites;
    std::vector<PendingEvent>* m_activePendingEvents = nullptr;

    // Atomic geometry & theme state read by synchronous VT query callbacks.
    std::atomic<uint16_t> m_cols{80};
    std::atomic<uint16_t> m_rows{24};
    std::atomic<uint32_t> m_cellWidthPx{9};
    std::atomic<uint32_t> m_cellHeightPx{18};
    std::atomic<bool> m_isDarkColorScheme{true};

    // Cached terminal state flags (safe lock-free getters).
    std::atomic<bool> m_renderHeld{false};
    std::atomic<uint64_t> m_renderHoldGeneration{0};
    std::atomic<int64_t> m_renderHoldStartMs{0};
    std::atomic<bool> m_dirtyNotified{false};
    std::atomic<bool> m_hasSelection{false};
    std::atomic<bool> m_mouseTracking{false};
    std::atomic<bool> m_altScreen{false};
    std::atomic<bool> m_bracketedPaste{false};
    std::atomic<GhosttyMouseShape> m_mouseShape{GHOSTTY_MOUSE_SHAPE_TEXT};
    uint32_t m_pressedButtonsMask = 0; // Guarded by m_terminalMutex.
    std::atomic<bool> m_exited{false};
    std::atomic<int> m_exitCode{0};

    // Metadata guarded by leaf mutex m_metaMutex.
    mutable std::mutex m_metaMutex;
    QString m_title;
    QString m_pwd;
    QString m_searchNeedle;
    size_t m_searchTotalMatches = 0;
    std::optional<size_t> m_searchSelectedIndex;

    // Pending OSC 52 / clipboard read requests (leaf mutex).
    std::mutex m_pendingReadsMutex;
    uint64_t m_nextReadRequestId = 1;
    std::unordered_map<uint64_t, PendingClipboardRead> m_pendingClipboardReads;

    // Watchdog timer living on this QObject's thread.
    QTimer* m_renderHoldWatchdog = nullptr;

    // Coalesced background search refresh (single-shot, lives on this QObject's thread).
    // m_searchActive mirrors "needle non-empty" so the PTY I/O thread never calls into
    // libghostty-vt search; m_searchRefreshPending coalesces cross-thread scheduling.
    QTimer* m_searchRefreshTimer = nullptr;
    std::atomic<bool> m_searchActive{false};
    std::atomic<bool> m_searchRefreshPending{false};
};

} // namespace khostty::vt
