#include "vt/terminal_session.h"
#include "vt/url_scanner.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cstring>

namespace khostty::vt {

struct TerminalSession::PendingEvent {
    enum class Kind {
        Bell,
        TitleChanged,
        PwdChanged,
        DesktopNotification,
        ClipboardWrite,
        ClipboardRead,
        ProgressReport,
        RenderHoldStarted,
        RenderHoldEnded,
        SearchChanged,
        WindowResizeRequested,
    };

    Kind kind = Kind::Bell;
    QString str1;
    QString str2;
    QStringList list;
    GhosttyClipboardLocation clipLoc = GHOSTTY_CLIPBOARD_LOCATION_STANDARD;
    bool flag = false;
    uint64_t id = 0;
    int int1 = 0;
    int int2 = 0;
};

namespace {

constexpr const char* kTerminfoName = "xterm-256color";
constexpr const char* kXtVersion = "khostty 0.2.0";

bool isTextMime(const GhosttyString& mime) {
    if (!mime.ptr || mime.len == 0) {
        return false;
    }
    const QByteArrayView view(reinterpret_cast<const char*>(mime.ptr),
                              static_cast<qsizetype>(mime.len));
    return view.startsWith("text/") || view == "UTF8_STRING" || view == "STRING";
}

QString readGhosttyString(const GhosttyString& s) {
    if (!s.ptr || s.len == 0) {
        return {};
    }
    return QString::fromUtf8(reinterpret_cast<const char*>(s.ptr),
                             static_cast<qsizetype>(s.len));
}

QString readProcComm(pid_t pid) {
    if (pid <= 0) {
        return {};
    }
    QFile file(QStringLiteral("/proc/%1/comm").arg(pid));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(file.readAll()).trimmed();
}

QString readProcCwd(pid_t pid) {
    if (pid <= 0) {
        return {};
    }
    const QString path = QStringLiteral("/proc/%1/cwd").arg(pid);
    QFileInfo info(path);
    return info.isSymLink() ? info.symLinkTarget() : QString{};
}

char osc52LocationChar(GhosttyClipboardLocation loc) {
    switch (loc) {
    case GHOSTTY_CLIPBOARD_LOCATION_PRIMARY:
        return 'p';
    case GHOSTTY_CLIPBOARD_LOCATION_SELECTION:
        return 's';
    case GHOSTTY_CLIPBOARD_LOCATION_STANDARD:
    default:
        return 'c';
    }
}

struct PasteReadCtx {
    QByteArray utf8;
};

bool pasteMimeReader(void* userdata,
                     GhosttyString /*mime*/,
                     GhosttyWriter writer) {
    auto* ctx = static_cast<PasteReadCtx*>(userdata);
    if (!ctx || !writer.write) {
        return false;
    }
    if (ctx->utf8.isEmpty()) {
        return true;
    }
    return writer.write(
        writer.userdata,
        reinterpret_cast<const uint8_t*>(ctx->utf8.constData()),
        static_cast<size_t>(ctx->utf8.size()));
}

} // namespace

// --- Static factories / helpers ---

std::shared_ptr<TerminalSession> TerminalSession::create(
    std::unique_ptr<ITerminalTransport> transport,
    uint16_t cols,
    uint16_t rows,
    uint32_t cellWidthPx,
    uint32_t cellHeightPx,
    QObject* parent) {
    return std::make_shared<TerminalSession>(
        std::move(transport), cols, rows, cellWidthPx, cellHeightPx, parent);
}

QString TerminalSession::parseOsc7Path(const QString& rawPwd) {
    if (rawPwd.isEmpty()) {
        return {};
    }
    if (rawPwd.startsWith(QLatin1String("file://"), Qt::CaseInsensitive)) {
        const QUrl url(rawPwd);
        if (url.isValid()) {
            const QString path = url.path();
            if (!path.isEmpty()) {
                return path;
            }
        }
    }
    return rawPwd;
}

bool TerminalSession::isPasteSafe(QByteArrayView data) {
    if (data.isEmpty()) {
        return true;
    }
    return ghostty_paste_is_safe(data.constData(), static_cast<size_t>(data.size()));
}

// --- Construction / Destruction ---

TerminalSession::TerminalSession(
    std::unique_ptr<ITerminalTransport> transport,
    uint16_t cols,
    uint16_t rows,
    uint32_t cellWidthPx,
    uint32_t cellHeightPx,
    QObject* parent)
    : QObject(parent),
      m_transport(std::move(transport)) {
    const uint16_t safeCols = cols > 0 ? cols : 80;
    const uint16_t safeRows = rows > 0 ? rows : 24;
    const uint32_t safeCellW = cellWidthPx > 0 ? cellWidthPx : 9;
    const uint32_t safeCellH = cellHeightPx > 0 ? cellHeightPx : 18;

    m_cols.store(safeCols, std::memory_order_relaxed);
    m_rows.store(safeRows, std::memory_order_relaxed);
    m_cellWidthPx.store(safeCellW, std::memory_order_relaxed);
    m_cellHeightPx.store(safeCellH, std::memory_order_relaxed);

    m_renderHoldWatchdog = new QTimer(this);
    m_renderHoldWatchdog->setSingleShot(true);
    m_renderHoldWatchdog->setInterval(kRenderHoldWatchdogMs);
    connect(m_renderHoldWatchdog, &QTimer::timeout, this, &TerminalSession::onRenderHoldWatchdog);

    m_searchRefreshTimer = new QTimer(this);
    m_searchRefreshTimer->setSingleShot(true);
    m_searchRefreshTimer->setInterval(kSearchRefreshIntervalMs);
    connect(m_searchRefreshTimer, &QTimer::timeout, this, &TerminalSession::onSearchRefreshTimer);

    {
        std::lock_guard<std::mutex> tLock(m_terminalMutex);
        ghostty_terminal_new(nullptr, &m_terminal, safeCols, safeRows);
        ghostty_terminal_resize(m_terminal, safeCols, safeRows, safeCellW, safeCellH);

        GhosttyString terminfo{};
        terminfo.ptr = reinterpret_cast<const uint8_t*>(kTerminfoName);
        terminfo.len = std::strlen(kTerminfoName);
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_TERMINFO_NAME, &terminfo);

        setupTerminalCallbacks();

        ghostty_key_encoder_new(nullptr, &m_keyEncoder);
        ghostty_mouse_encoder_new(nullptr, &m_mouseEncoder);
        ghostty_search_new(nullptr, &m_search, m_terminal);
        ghostty_selection_gesture_new(nullptr, &m_selectionGesture);
        updateMouseEncoderSizeLocked();

        {
            std::lock_guard<std::mutex> rLock(m_renderStateMutex);
            ghostty_render_state_new(nullptr, &m_renderState);
        }
    }

    if (m_transport) {
        m_transport->setDataCallback([this](QByteArrayView data) {
            processVtBytes(data);
        });
        m_transport->setExitCallback([this](int code) {
            m_exitCode.store(code, std::memory_order_release);
            m_exited.store(true, std::memory_order_release);
            QMetaObject::invokeMethod(
                this,
                [this, code]() { emit childExited(code); },
                Qt::QueuedConnection);
        });
    }
}

TerminalSession::~TerminalSession() {
    if (m_renderHoldWatchdog) {
        m_renderHoldWatchdog->stop();
    }
    if (m_searchRefreshTimer) {
        m_searchRefreshTimer->stop();
    }
    m_searchActive.store(false, std::memory_order_release);

    // Clear callbacks BEFORE closing transport so no in-flight I/O thread
    // invocation can enter this object after teardown begins.
    if (m_transport) {
        m_transport->setDataCallback(nullptr);
        m_transport->setExitCallback(nullptr);
        m_transport->close();
    }

    std::lock_guard<std::mutex> tLock(m_terminalMutex);
    std::lock_guard<std::mutex> rLock(m_renderStateMutex);

    if (m_selectionGesture) {
        ghostty_selection_gesture_free(m_selectionGesture, m_terminal);
        m_selectionGesture = nullptr;
    }
    if (m_search) {
        ghostty_search_free(m_search);
        m_search = nullptr;
    }
    if (m_renderState) {
        ghostty_render_state_free(m_renderState);
        m_renderState = nullptr;
    }
    if (m_mouseEncoder) {
        ghostty_mouse_encoder_free(m_mouseEncoder);
        m_mouseEncoder = nullptr;
    }
    if (m_keyEncoder) {
        ghostty_key_encoder_free(m_keyEncoder);
        m_keyEncoder = nullptr;
    }
    if (m_terminal) {
        ghostty_terminal_free(m_terminal);
        m_terminal = nullptr;
    }
}

void TerminalSession::setupTerminalCallbacks() {
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_USERDATA, this);
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_WRITE_PTY, reinterpret_cast<const void*>(cbWritePty));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_BELL, reinterpret_cast<const void*>(cbBell));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_TITLE_CHANGED, reinterpret_cast<const void*>(cbTitleChanged));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_PWD_CHANGED, reinterpret_cast<const void*>(cbPwdChanged));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_ENQUIRY, reinterpret_cast<const void*>(cbEnquiry));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_XTVERSION, reinterpret_cast<const void*>(cbXtversion));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SIZE, reinterpret_cast<const void*>(cbSize));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_SCHEME, reinterpret_cast<const void*>(cbColorScheme));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_DEVICE_ATTRIBUTES, reinterpret_cast<const void*>(cbDeviceAttributes));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_CLIPBOARD_WRITE, reinterpret_cast<const void*>(cbClipboardWrite));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_CLIPBOARD_READ, reinterpret_cast<const void*>(cbClipboardRead));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_DESKTOP_NOTIFICATION, reinterpret_cast<const void*>(cbDesktopNotification));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_PROGRESS_REPORT, reinterpret_cast<const void*>(cbProgressReport));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_RENDER_HOLD, reinterpret_cast<const void*>(cbRenderHold));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_RESET, reinterpret_cast<const void*>(cbReset));
    ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_RESIZE_WINDOW, reinterpret_cast<const void*>(cbResizeWindow));
}

// --- Static libghostty-vt callbacks (all invoked under m_terminalMutex) ---

void TerminalSession::cbWritePty(GhosttyTerminal /*terminal*/, void* userdata, const uint8_t* data, size_t len) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !data || len == 0) {
        return;
    }
    self->m_pendingPtyWrites.append(reinterpret_cast<const char*>(data), static_cast<qsizetype>(len));
}

void TerminalSession::cbBell(GhosttyTerminal /*terminal*/, void* userdata) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !self->m_activePendingEvents) {
        return;
    }
    PendingEvent ev;
    ev.kind = PendingEvent::Kind::Bell;
    self->m_activePendingEvents->push_back(std::move(ev));
}

void TerminalSession::cbTitleChanged(GhosttyTerminal terminal, void* userdata) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self) {
        return;
    }
    GhosttyString gs{};
    if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_TITLE, &gs) != GHOSTTY_SUCCESS) {
        return;
    }
    const QString newTitle = readGhosttyString(gs);
    {
        std::lock_guard<std::mutex> lock(self->m_metaMutex);
        self->m_title = newTitle;
    }
    if (self->m_activePendingEvents) {
        PendingEvent ev;
        ev.kind = PendingEvent::Kind::TitleChanged;
        ev.str1 = newTitle;
        self->m_activePendingEvents->push_back(std::move(ev));
    }
}

void TerminalSession::cbPwdChanged(GhosttyTerminal terminal, void* userdata) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self) {
        return;
    }
    GhosttyString gs{};
    if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_PWD, &gs) != GHOSTTY_SUCCESS) {
        return;
    }
    const QString newPwd = parseOsc7Path(readGhosttyString(gs));
    {
        std::lock_guard<std::mutex> lock(self->m_metaMutex);
        self->m_pwd = newPwd;
    }
    if (self->m_activePendingEvents) {
        PendingEvent ev;
        ev.kind = PendingEvent::Kind::PwdChanged;
        ev.str1 = newPwd;
        self->m_activePendingEvents->push_back(std::move(ev));
    }
}

GhosttyString TerminalSession::cbEnquiry(GhosttyTerminal /*terminal*/, void* /*userdata*/) {
    return GhosttyString{nullptr, 0};
}

GhosttyString TerminalSession::cbXtversion(GhosttyTerminal /*terminal*/, void* /*userdata*/) {
    return GhosttyString{reinterpret_cast<const uint8_t*>(kXtVersion), std::strlen(kXtVersion)};
}

bool TerminalSession::cbSize(GhosttyTerminal /*terminal*/, void* userdata, GhosttySizeReportSize* outSize) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !outSize) {
        return false;
    }
    outSize->rows = self->m_rows.load(std::memory_order_relaxed);
    outSize->columns = self->m_cols.load(std::memory_order_relaxed);
    outSize->cell_width = self->m_cellWidthPx.load(std::memory_order_relaxed);
    outSize->cell_height = self->m_cellHeightPx.load(std::memory_order_relaxed);
    return true;
}

bool TerminalSession::cbColorScheme(GhosttyTerminal /*terminal*/, void* userdata, GhosttyColorScheme* outScheme) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !outScheme) {
        return false;
    }
    *outScheme = self->m_isDarkColorScheme.load(std::memory_order_relaxed)
                     ? GHOSTTY_COLOR_SCHEME_DARK
                     : GHOSTTY_COLOR_SCHEME_LIGHT;
    return true;
}

bool TerminalSession::cbDeviceAttributes(GhosttyTerminal /*terminal*/, void* /*userdata*/, GhosttyDeviceAttributes* outAttrs) {
    if (!outAttrs) {
        return false;
    }
    *outAttrs = GhosttyDeviceAttributes{};
    outAttrs->primary.conformance_level = GHOSTTY_DA_CONFORMANCE_VT220;
    const uint16_t features[] = {
        GHOSTTY_DA_FEATURE_SELECTIVE_ERASE,
        GHOSTTY_DA_FEATURE_ANSI_COLOR,
        GHOSTTY_DA_FEATURE_CLIPBOARD,
    };
    outAttrs->primary.num_features = sizeof(features) / sizeof(features[0]);
    for (size_t i = 0; i < outAttrs->primary.num_features; ++i) {
        outAttrs->primary.features[i] = features[i];
    }
    outAttrs->secondary.device_type = GHOSTTY_DA_DEVICE_TYPE_VT220;
    outAttrs->secondary.firmware_version = 100;
    outAttrs->secondary.rom_cartridge = 0;
    outAttrs->tertiary.unit_id = 0;
    return true;
}

void TerminalSession::cbClipboardWrite(GhosttyTerminal /*terminal*/, void* userdata, const GhosttyClipboardWrite* write) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !write) {
        return;
    }

    QString text;
    if (write->contents && write->contents_len > 0) {
        for (size_t i = 0; i < write->contents_len; ++i) {
            if (isTextMime(write->contents[i].mime)) {
                text = readGhosttyString(write->contents[i].data);
                break;
            }
        }
    }

    if (write->reply) {
        GhosttyClipboardWriteReply reply = GHOSTTY_INIT_SIZED(GhosttyClipboardWriteReply);
        reply.result = GHOSTTY_CLIPBOARD_WRITE_RESULT_SUCCESS;
        reply.remember = false;
        write->reply(write, &reply);
    }

    if (self->m_activePendingEvents) {
        PendingEvent ev;
        ev.kind = PendingEvent::Kind::ClipboardWrite;
        ev.clipLoc = write->location;
        ev.str1 = std::move(text);
        ev.flag = write->granted;
        self->m_activePendingEvents->push_back(std::move(ev));
    }
}

void TerminalSession::cbClipboardRead(GhosttyTerminal /*terminal*/, void* userdata, const GhosttyClipboardRead* read) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !read) {
        return;
    }

    // SECURITY: NEVER auto-confirm clipboard read requests (OSC 52 "?" / OSC 5522).
    // Reply DENIED immediately so the I/O thread and m_terminalMutex never block on UI,
    // record the pending request, and emit clipboardReadRequested() for user consent.
    if (read->reply) {
        GhosttyClipboardReadReply reply = GHOSTTY_INIT_SIZED(GhosttyClipboardReadReply);
        reply.result = GHOSTTY_CLIPBOARD_READ_RESULT_DENIED;
        read->reply(read, &reply);
    }

    QStringList mimes;
    if (read->mimes && read->mimes_len > 0) {
        mimes.reserve(static_cast<qsizetype>(read->mimes_len));
        for (size_t i = 0; i < read->mimes_len; ++i) {
            mimes.push_back(readGhosttyString(read->mimes[i]));
        }
    }
    const QString programName = readGhosttyString(read->name);

    constexpr size_t kMaxPendingClipboardReads = 64;
    uint64_t requestId = 0;
    {
        std::lock_guard<std::mutex> lock(self->m_pendingReadsMutex);
        if (self->m_pendingClipboardReads.size() >= kMaxPendingClipboardReads) {
            auto oldest = std::min_element(
                self->m_pendingClipboardReads.begin(),
                self->m_pendingClipboardReads.end(),
                [](const auto& a, const auto& b) { return a.first < b.first; });
            if (oldest != self->m_pendingClipboardReads.end()) {
                self->m_pendingClipboardReads.erase(oldest);
            }
        }
        requestId = self->m_nextReadRequestId++;
        self->m_pendingClipboardReads.emplace(
            requestId,
            PendingClipboardRead{read->location, mimes, programName});
    }

    if (self->m_activePendingEvents) {
        PendingEvent ev;
        ev.kind = PendingEvent::Kind::ClipboardRead;
        ev.id = requestId;
        ev.clipLoc = read->location;
        ev.list = std::move(mimes);
        ev.str1 = programName;
        self->m_activePendingEvents->push_back(std::move(ev));
    }
}

void TerminalSession::cbDesktopNotification(GhosttyTerminal /*terminal*/,
                                            void* userdata,
                                            const GhosttyTerminalDesktopNotification* notification) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !notification || !self->m_activePendingEvents) {
        return;
    }
    PendingEvent ev;
    ev.kind = PendingEvent::Kind::DesktopNotification;
    ev.str1 = readGhosttyString(notification->title);
    ev.str2 = readGhosttyString(notification->body);
    self->m_activePendingEvents->push_back(std::move(ev));
}

void TerminalSession::cbProgressReport(GhosttyTerminal /*terminal*/,
                                       void* userdata,
                                       const GhosttyTerminalProgressReport* report) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !report || !self->m_activePendingEvents) {
        return;
    }
    PendingEvent ev;
    ev.kind = PendingEvent::Kind::ProgressReport;
    ev.int1 = static_cast<int>(report->state);
    ev.int2 = static_cast<int>(report->progress);
    self->m_activePendingEvents->push_back(std::move(ev));
}

void TerminalSession::cbRenderHold(GhosttyTerminal terminal, void* userdata, bool held) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self) {
        return;
    }

    // Caller already holds m_terminalMutex. Lock order: m_terminalMutex -> m_renderStateMutex.
    const uint64_t gen = self->m_renderHoldGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (held) {
        {
            std::lock_guard<std::mutex> rLock(self->m_renderStateMutex);
            if (self->m_renderState) {
                ghostty_render_state_begin_update(self->m_renderState, terminal);
                ghostty_render_state_end_update(self->m_renderState);
            }
        }
        self->m_renderHoldStartMs.store(QDateTime::currentMSecsSinceEpoch(), std::memory_order_release);
        self->m_renderHeld.store(true, std::memory_order_release);
        if (self->m_activePendingEvents) {
            PendingEvent ev;
            ev.kind = PendingEvent::Kind::RenderHoldStarted;
            ev.id = gen;
            self->m_activePendingEvents->push_back(std::move(ev));
        }
    } else {
        self->m_renderHeld.store(false, std::memory_order_release);
        if (self->m_activePendingEvents) {
            PendingEvent ev;
            ev.kind = PendingEvent::Kind::RenderHoldEnded;
            ev.id = gen;
            self->m_activePendingEvents->push_back(std::move(ev));
        }
    }
}

void TerminalSession::cbReset(GhosttyTerminal /*terminal*/, void* userdata) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(self->m_metaMutex);
        self->m_title.clear();
        self->m_pwd.clear();
    }
    if (self->m_activePendingEvents) {
        PendingEvent tEv;
        tEv.kind = PendingEvent::Kind::TitleChanged;
        self->m_activePendingEvents->push_back(std::move(tEv));
        PendingEvent pEv;
        pEv.kind = PendingEvent::Kind::PwdChanged;
        self->m_activePendingEvents->push_back(std::move(pEv));
    }
}

void TerminalSession::cbResizeWindow(GhosttyTerminal /*terminal*/,
                                     void* userdata,
                                     const GhosttyTerminalResizeWindow* request) {
    auto* self = static_cast<TerminalSession*>(userdata);
    if (!self || !request || !self->m_activePendingEvents) {
        return;
    }
    if (request->tag != GHOSTTY_TERMINAL_RESIZE_WINDOW_GRID) {
        return;
    }
    PendingEvent ev;
    ev.kind = PendingEvent::Kind::WindowResizeRequested;
    ev.int1 = request->value.grid.rows;
    ev.int2 = request->value.grid.columns;
    self->m_activePendingEvents->push_back(std::move(ev));
}

// --- Core VT ingestion & effect flushing ---

void TerminalSession::processVtBytes(QByteArrayView data) {
    if (data.isEmpty()) {
        return;
    }

    QByteArray ptyWrites;
    std::vector<PendingEvent> events;

    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        m_activePendingEvents = &events;
        ghostty_terminal_vt_write(
            m_terminal,
            reinterpret_cast<const uint8_t*>(data.constData()),
            static_cast<size_t>(data.size()));
        m_activePendingEvents = nullptr;

        // Refresh cached atomic flags for lock-free queries.
        bool mouseTracking = false;
        if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MOUSE_TRACKING, &mouseTracking) == GHOSTTY_SUCCESS) {
            m_mouseTracking.store(mouseTracking, std::memory_order_release);
        }
        GhosttyTerminalScreen screen = GHOSTTY_TERMINAL_SCREEN_PRIMARY;
        if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen) == GHOSTTY_SUCCESS) {
            m_altScreen.store(screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE, std::memory_order_release);
        }
        GhosttyTerminalModeConfig bpMode{GHOSTTY_MODE_BRACKETED_PASTE, false};
        if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MODE, &bpMode) == GHOSTTY_SUCCESS) {
            m_bracketedPaste.store(bpMode.value, std::memory_order_release);
        }
        GhosttyMouseShape shape = GHOSTTY_MOUSE_SHAPE_TEXT;
        if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MOUSE_SHAPE, &shape) == GHOSTTY_SUCCESS) {
            m_mouseShape.store(shape, std::memory_order_release);
        }
        updateCachedSelectionStateLocked();

        ptyWrites = std::move(m_pendingPtyWrites);
        m_pendingPtyWrites.clear();
    }

    // Never run libghostty-vt search on the shared PTY I/O thread: just request a
    // coalesced refresh (at most once per kSearchRefreshIntervalMs on the session thread).
    if (m_searchActive.load(std::memory_order_acquire)) {
        scheduleSearchRefresh();
    }

    flushPendingEffects(std::move(ptyWrites), std::move(events));
    markDirtyCoalesced();
}

void TerminalSession::flushPendingEffects(QByteArray&& ptyWrites, std::vector<PendingEvent>&& events) {
    if (!ptyWrites.isEmpty()) {
        writeTransportBytes(ptyWrites);
    }
    if (events.empty()) {
        return;
    }

    QMetaObject::invokeMethod(
        this,
        [this, evList = std::move(events)]() {
            for (const PendingEvent& ev : evList) {
                switch (ev.kind) {
                case PendingEvent::Kind::Bell:
                    emit bell();
                    break;
                case PendingEvent::Kind::TitleChanged:
                    emit titleChanged(ev.str1);
                    break;
                case PendingEvent::Kind::PwdChanged:
                    emit pwdChanged(ev.str1);
                    break;
                case PendingEvent::Kind::DesktopNotification:
                    emit desktopNotification(ev.str1, ev.str2);
                    break;
                case PendingEvent::Kind::ClipboardWrite:
                    emit clipboardWriteRequested(ev.clipLoc, ev.str1, ev.flag);
                    break;
                case PendingEvent::Kind::ClipboardRead:
                    emit clipboardReadRequested(ev.id, ev.clipLoc, ev.list, ev.str1);
                    break;
                case PendingEvent::Kind::ProgressReport:
                    emit progressReportChanged(ev.int1, ev.int2);
                    break;
                case PendingEvent::Kind::RenderHoldStarted:
                    armRenderHoldWatchdog(ev.id);
                    emit renderHoldChanged(true);
                    break;
                case PendingEvent::Kind::RenderHoldEnded:
                    disarmRenderHoldWatchdog(ev.id);
                    emit renderHoldChanged(false);
                    break;
                case PendingEvent::Kind::SearchChanged:
                    emit searchChanged();
                    break;
                case PendingEvent::Kind::WindowResizeRequested:
                    emit windowResizeRequested(static_cast<uint16_t>(ev.int1),
                                               static_cast<uint16_t>(ev.int2));
                    break;
                }
            }
        },
        Qt::QueuedConnection);
}

void TerminalSession::markDirtyCoalesced() {
    bool expected = false;
    if (m_dirtyNotified.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        QMetaObject::invokeMethod(
            this,
            [this]() { emit dirty(); },
            Qt::QueuedConnection);
    }
}

void TerminalSession::scheduleSearchRefresh() {
    bool expected = false;
    if (!m_searchRefreshPending.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }
    QMetaObject::invokeMethod(
        this,
        [this]() {
            if (m_searchRefreshTimer && !m_searchRefreshTimer->isActive()) {
                m_searchRefreshTimer->start();
            }
        },
        Qt::QueuedConnection);
}

void TerminalSession::onSearchRefreshTimer() {
    // Clear first so output arriving during/after this refresh re-arms the timer.
    m_searchRefreshPending.store(false, std::memory_order_release);

    constexpr int kMaxFeedRounds = 64;
    constexpr int kMaxTicksPerRound = 256;
    bool complete = true;
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_search || !m_terminal || !m_searchActive.load(std::memory_order_acquire)) {
            return;
        }
        complete = false;
        for (int round = 0; round < kMaxFeedRounds && !complete; ++round) {
            ghostty_search_feed(m_search);
            for (int i = 0; i < kMaxTicksPerRound; ++i) {
                GhosttySearchStatus status = GHOSTTY_SEARCH_STATUS_COMPLETE;
                if (ghostty_search_tick(m_search, &status) != GHOSTTY_SUCCESS ||
                    status == GHOSTTY_SEARCH_STATUS_COMPLETE) {
                    complete = true;
                    break;
                }
                if (status == GHOSTTY_SEARCH_STATUS_FEED_REQUIRED) {
                    break;
                }
            }
        }
        updateCachedSearchLocked();
    }

    // Signals are emitted only after m_terminalMutex is released.
    emit searchChanged();
    markDirtyCoalesced();
    if (!complete && m_searchRefreshTimer) {
        // Very large scrollback: continue in the next slice without starving other work.
        m_searchRefreshPending.store(true, std::memory_order_release);
        m_searchRefreshTimer->start();
    }
}

void TerminalSession::armRenderHoldWatchdog(uint64_t generation) {
    if (!m_renderHoldWatchdog) {
        return;
    }
    if (m_renderHoldGeneration.load(std::memory_order_acquire) != generation) {
        return;
    }
    m_renderHoldWatchdog->start(kRenderHoldWatchdogMs);
}

void TerminalSession::disarmRenderHoldWatchdog(uint64_t generation) {
    if (!m_renderHoldWatchdog) {
        return;
    }
    if (m_renderHoldGeneration.load(std::memory_order_acquire) != generation) {
        return;
    }
    m_renderHoldWatchdog->stop();
}

void TerminalSession::onRenderHoldWatchdog() {
    bool cleared = false;
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal || !m_renderHeld.load(std::memory_order_acquire)) {
            return;
        }
        const int64_t elapsed = QDateTime::currentMSecsSinceEpoch() -
                                m_renderHoldStartMs.load(std::memory_order_acquire);
        if (elapsed < kRenderHoldWatchdogMs) {
            const int remaining = static_cast<int>(kRenderHoldWatchdogMs - elapsed);
            QMetaObject::invokeMethod(
                this,
                [this, remaining]() {
                    if (m_renderHeld.load(std::memory_order_acquire) && m_renderHoldWatchdog) {
                        m_renderHoldWatchdog->start(std::max(1, remaining));
                    }
                },
                Qt::QueuedConnection);
            return;
        }

        GhosttyTerminalModeConfig cfg{GHOSTTY_MODE_SYNCHRONIZED_OUTPUT, false};
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_MODE, &cfg);
        m_renderHoldGeneration.fetch_add(1, std::memory_order_acq_rel);
        m_renderHeld.store(false, std::memory_order_release);
        cleared = true;
    }

    if (cleared) {
        emit renderHoldChanged(false);
        markDirtyCoalesced();
    }
}

// --- Two-phase render snapshot ---

bool TerminalSession::syncRenderState(const RenderCallback& callback) {
    m_dirtyNotified.store(false, std::memory_order_release);

    RenderSnapshotMeta meta;
    bool didBegin = false;

    // Acquire m_terminalMutex -> m_renderStateMutex.
    std::unique_lock<std::mutex> tLock(m_terminalMutex);
    std::lock_guard<std::mutex> rLock(m_renderStateMutex);
    if (!m_terminal || !m_renderState) {
        return false;
    }

    meta.renderHeld = m_renderHeld.load(std::memory_order_acquire);
    meta.isDarkColorScheme = m_isDarkColorScheme.load(std::memory_order_acquire);
    meta.cellWidthPx = m_cellWidthPx.load(std::memory_order_acquire);
    meta.cellHeightPx = m_cellHeightPx.load(std::memory_order_acquire);

    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_COLS, &meta.cols);
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_ROWS, &meta.rows);
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_SCROLLBAR, &meta.scrollbar);
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_VIEWPORT_ACTIVE, &meta.viewportActive);
    ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MOUSE_SHAPE, &meta.mouseShape);

    GhosttyTerminalScreen screen = GHOSTTY_TERMINAL_SCREEN_PRIMARY;
    if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_ACTIVE_SCREEN, &screen) == GHOSTTY_SUCCESS) {
        meta.isAltScreen = (screen == GHOSTTY_TERMINAL_SCREEN_ALTERNATE);
    }

    // Snapshot active search viewport highlights while m_terminalMutex is held.
    if (m_search) {
        GhosttyString needle{};
        if (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_NEEDLE, &needle) == GHOSTTY_SUCCESS && needle.len > 0) {
            ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_TOTAL_MATCHES, &meta.searchTotalMatches);
            size_t selIdx = 0;
            if (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_SELECTED_INDEX, &selIdx) == GHOSTTY_SUCCESS) {
                meta.searchSelectedIndex = selIdx;
                meta.searchHasSelection = true;
            }
            GhosttySelection selectedMatch{};
            const bool haveSelectedMatch =
                (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_SELECTED_MATCH, &selectedMatch) == GHOSTTY_SUCCESS);

            GhosttySelectionBuffer buf{};
            if (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &buf) == GHOSTTY_OUT_OF_SPACE &&
                buf.len > 0) {
                std::vector<GhosttySelection> raw(buf.len);
                buf.ptr = raw.data();
                buf.cap = raw.size();
                if (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_VIEWPORT_MATCHES, &buf) == GHOSTTY_SUCCESS) {
                    meta.searchViewportMatches.reserve(buf.len);
                    for (size_t i = 0; i < buf.len; ++i) {
                        GhosttyPointCoordinate sc{};
                        GhosttyPointCoordinate ec{};
                        if (ghostty_terminal_point_from_grid_ref(m_terminal, &raw[i].start, GHOSTTY_POINT_TAG_VIEWPORT, &sc) != GHOSTTY_SUCCESS ||
                            ghostty_terminal_point_from_grid_ref(m_terminal, &raw[i].end, GHOSTTY_POINT_TAG_VIEWPORT, &ec) != GHOSTTY_SUCCESS) {
                            continue;
                        }
                        if (sc.y >= meta.rows || ec.y >= meta.rows) {
                            continue;
                        }
                        bool isSelected = false;
                        if (haveSelectedMatch) {
                            ghostty_terminal_selection_equal(m_terminal, &raw[i], &selectedMatch, &isSelected);
                        }
                        meta.searchViewportMatches.push_back(RenderSnapshotMeta::SearchViewportMatch{
                            sc.x, sc.y, ec.x, ec.y, isSelected});
                    }
                }
            }
        }
    }

    if (!meta.renderHeld) {
        ghostty_render_state_begin_update(m_renderState, m_terminal);
        didBegin = true;
    }

    // Release m_terminalMutex BEFORE end_update() and user callback!
    tLock.unlock();

    if (didBegin) {
        ghostty_render_state_end_update(m_renderState);
    }

    if (callback) {
        callback(m_renderState, meta);
    }
    return true;
}

bool TerminalSession::isRenderHeld() const {
    return m_renderHeld.load(std::memory_order_acquire);
}

// --- Sizing ---

void TerminalSession::resize(uint16_t cols, uint16_t rows, uint32_t cellWidthPx, uint32_t cellHeightPx) {
    // Suppress 0x0 or zero-dimension resizes.
    if (cols == 0 || rows == 0 || cellWidthPx == 0 || cellHeightPx == 0) {
        return;
    }

    QByteArray ptyWrites;
    std::vector<PendingEvent> events;
    bool changed = false;

    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        if (m_cols.load(std::memory_order_relaxed) == cols &&
            m_rows.load(std::memory_order_relaxed) == rows &&
            m_cellWidthPx.load(std::memory_order_relaxed) == cellWidthPx &&
            m_cellHeightPx.load(std::memory_order_relaxed) == cellHeightPx) {
            return;
        }

        m_cols.store(cols, std::memory_order_release);
        m_rows.store(rows, std::memory_order_release);
        m_cellWidthPx.store(cellWidthPx, std::memory_order_release);
        m_cellHeightPx.store(cellHeightPx, std::memory_order_release);

        m_activePendingEvents = &events;
        ghostty_terminal_resize(m_terminal, cols, rows, cellWidthPx, cellHeightPx);
        m_activePendingEvents = nullptr;
        updateMouseEncoderSizeLocked();
        updateCachedSelectionStateLocked();

        ptyWrites = std::move(m_pendingPtyWrites);
        m_pendingPtyWrites.clear();
        changed = true;
    }

    if (changed && m_transport) {
        m_transport->resize(cols, rows,
                            static_cast<uint32_t>(cols) * cellWidthPx,
                            static_cast<uint32_t>(rows) * cellHeightPx);
    }

    flushPendingEffects(std::move(ptyWrites), std::move(events));
    if (changed) {
        markDirtyCoalesced();
    }
}

uint16_t TerminalSession::cols() const { return m_cols.load(std::memory_order_acquire); }
uint16_t TerminalSession::rows() const { return m_rows.load(std::memory_order_acquire); }
uint32_t TerminalSession::cellWidthPx() const { return m_cellWidthPx.load(std::memory_order_acquire); }
uint32_t TerminalSession::cellHeightPx() const { return m_cellHeightPx.load(std::memory_order_acquire); }

// --- Appearance / configuration ---

void TerminalSession::setColorScheme(bool isDark) {
    m_isDarkColorScheme.store(isDark, std::memory_order_release);

    QByteArray report;
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttyTerminalModeConfig mode{GHOSTTY_MODE_REPORT_COLOR_SCHEME, false};
        if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MODE, &mode) == GHOSTTY_SUCCESS &&
            mode.value) {
            uint8_t buf[32]{};
            size_t written = 0;
            const GhosttyColorScheme scheme = isDark ? GHOSTTY_COLOR_SCHEME_DARK : GHOSTTY_COLOR_SCHEME_LIGHT;
            if (ghostty_color_scheme_report_encode(scheme, buf, sizeof(buf), &written) == GHOSTTY_SUCCESS &&
                written > 0) {
                report = QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written));
            }
        }
    }

    if (!report.isEmpty()) {
        writeTransportBytes(report);
    }
}

bool TerminalSession::isDarkColorScheme() const {
    return m_isDarkColorScheme.load(std::memory_order_acquire);
}

void TerminalSession::setDefaultColors(GhosttyColorRgb fg,
                                       GhosttyColorRgb bg,
                                       GhosttyColorRgb cursor,
                                       const GhosttyColorRgb* palette256) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_FOREGROUND, &fg);
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_BACKGROUND, &bg);
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_CURSOR, &cursor);
        if (palette256) {
            ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_COLOR_PALETTE, palette256);
        }
    }
    markDirtyCoalesced();
}

void TerminalSession::setDefaultCursorStyle(GhosttyCursorStyle style, bool blink) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_STYLE, &style);
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_DEFAULT_CURSOR_BLINK, &blink);
    }
    markDirtyCoalesced();
}

void TerminalSession::setScrollbackMaxLines(size_t lines) {
    std::lock_guard<std::mutex> lock(m_terminalMutex);
    if (m_terminal) {
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_LINES, &lines);
    }
}

void TerminalSession::setScrollbackMaxBytes(size_t bytes) {
    std::lock_guard<std::mutex> lock(m_terminalMutex);
    if (m_terminal) {
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SCROLLBACK_MAX_BYTES, &bytes);
    }
}

void TerminalSession::resetTerminal() {
    QByteArray ptyWrites;
    std::vector<PendingEvent> events;
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        m_activePendingEvents = &events;
        ghostty_terminal_reset(m_terminal);
        m_activePendingEvents = nullptr;
        updateCachedSelectionStateLocked();
        ptyWrites = std::move(m_pendingPtyWrites);
        m_pendingPtyWrites.clear();
    }
    flushPendingEffects(std::move(ptyWrites), std::move(events));
    markDirtyCoalesced();
}

// --- Metadata & status ---

QString TerminalSession::title() const {
    std::lock_guard<std::mutex> lock(m_metaMutex);
    return m_title;
}

QString TerminalSession::currentWorkingDirectory() const {
    {
        std::lock_guard<std::mutex> lock(m_metaMutex);
        if (!m_pwd.isEmpty()) {
            return m_pwd;
        }
    }
    if (!m_transport) {
        return {};
    }
    return readProcCwd(m_transport->foregroundPid());
}

QString TerminalSession::processName() const {
    if (!m_transport) {
        return {};
    }
    return readProcComm(m_transport->foregroundPid());
}

bool TerminalSession::needsConfirmClose() const {
    return m_transport ? m_transport->hasForegroundProcess() : false;
}

bool TerminalSession::isPasswordPrompt() const {
    return m_transport ? m_transport->isPasswordPrompt() : false;
}

bool TerminalSession::hasSelection() const {
    return m_hasSelection.load(std::memory_order_acquire);
}

bool TerminalSession::isMouseTrackingActive() const {
    return m_mouseTracking.load(std::memory_order_acquire);
}

bool TerminalSession::isAltScreenActive() const {
    return m_altScreen.load(std::memory_order_acquire);
}

bool TerminalSession::isBracketedPasteActive() const {
    return m_bracketedPaste.load(std::memory_order_acquire);
}

GhosttyMouseShape TerminalSession::mouseShape() const {
    return m_mouseShape.load(std::memory_order_acquire);
}

bool TerminalSession::hasExited() const {
    return m_exited.load(std::memory_order_acquire);
}

int TerminalSession::exitCode() const {
    return m_exitCode.load(std::memory_order_acquire);
}

// --- Input ---

void TerminalSession::sendKey(GhosttyKeyAction action,
                              GhosttyKey key,
                              GhosttyMods mods,
                              GhosttyMods consumedMods,
                              const QString& utf8,
                              uint32_t unshiftedCodepoint,
                              bool composing) {
    QByteArray encoded;
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal || !m_keyEncoder) {
            return;
        }
        ghostty_key_encoder_set_from_terminal(m_keyEncoder, m_terminal);

        GhosttyKeyEvent ev = nullptr;
        if (ghostty_key_event_new(nullptr, &ev) != GHOSTTY_SUCCESS || !ev) {
            return;
        }
        ghostty_key_event_set_action(ev, action);
        ghostty_key_event_set_key(ev, key);
        ghostty_key_event_set_mods(ev, mods);
        ghostty_key_event_set_consumed_mods(ev, consumedMods);
        ghostty_key_event_set_composing(ev, composing);
        ghostty_key_event_set_unshifted_codepoint(ev, unshiftedCodepoint);

        const QByteArray utf8Bytes = utf8.toUtf8();
        if (!utf8Bytes.isEmpty()) {
            const GhosttyString gs{reinterpret_cast<const uint8_t*>(utf8Bytes.constData()),
                                   static_cast<size_t>(utf8Bytes.size())};
            ghostty_key_event_set_utf8(ev, gs);
        }

        std::array<uint8_t, 128> buf{};
        size_t written = 0;
        GhosttyResult r = ghostty_key_encoder_encode(m_keyEncoder, ev, buf.data(), buf.size(), &written);
        if (r == GHOSTTY_SUCCESS && written > 0) {
            encoded = QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<qsizetype>(written));
        } else if (r == GHOSTTY_OUT_OF_SPACE && written > 0) {
            encoded.resize(static_cast<qsizetype>(written));
            if (ghostty_key_encoder_encode(m_keyEncoder, ev,
                                           reinterpret_cast<uint8_t*>(encoded.data()),
                                           written, &written) == GHOSTTY_SUCCESS) {
                encoded.resize(static_cast<qsizetype>(written));
            } else {
                encoded.clear();
            }
        }
        ghostty_key_event_free(ev);
    }

    if (!encoded.isEmpty()) {
        writeTransportBytes(encoded);
    }
}

void TerminalSession::sendPreeditText(const QString& text) {
    if (text.isEmpty()) {
        return;
    }
    const QByteArray utf8 = text.toUtf8();
    writeTransportBytes(utf8);
}

void TerminalSession::sendRawBytes(QByteArrayView bytes) {
    if (!bytes.isEmpty()) {
        writeTransportBytes(bytes);
    }
}

void TerminalSession::updateMouseEncoderSizeLocked() {
    if (!m_mouseEncoder) {
        return;
    }
    const uint32_t cw = m_cellWidthPx.load(std::memory_order_relaxed);
    const uint32_t ch = m_cellHeightPx.load(std::memory_order_relaxed);
    const uint16_t cols = m_cols.load(std::memory_order_relaxed);
    const uint16_t rows = m_rows.load(std::memory_order_relaxed);

    GhosttyMouseEncoderSize size = GHOSTTY_INIT_SIZED(GhosttyMouseEncoderSize);
    size.screen_width = static_cast<uint32_t>(cols) * cw;
    size.screen_height = static_cast<uint32_t>(rows) * ch;
    size.cell_width = cw > 0 ? cw : 1;
    size.cell_height = ch > 0 ? ch : 1;
    ghostty_mouse_encoder_set(m_mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_SIZE, &size);
    const bool trackLastCell = true;
    ghostty_mouse_encoder_set(m_mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_TRACK_LAST_CELL, &trackLastCell);
}

void TerminalSession::sendMouse(GhosttyMouseAction action,
                                GhosttyMouseButton button,
                                GhosttyMods mods,
                                float xPx,
                                float yPx) {
    QByteArray encoded;
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal || !m_mouseEncoder) {
            return;
        }
        const uint32_t btnIndex = static_cast<uint32_t>(button);
        if (button > GHOSTTY_MOUSE_BUTTON_UNKNOWN && btnIndex < 32u) {
            const uint32_t bit = 1u << btnIndex;
            if (action == GHOSTTY_MOUSE_ACTION_PRESS) {
                m_pressedButtonsMask |= bit;
            } else if (action == GHOSTTY_MOUSE_ACTION_RELEASE) {
                m_pressedButtonsMask &= ~bit;
            }
        }
        ghostty_mouse_encoder_set_from_terminal(m_mouseEncoder, m_terminal);
        const bool anyBtn = (m_pressedButtonsMask != 0);
        ghostty_mouse_encoder_set(m_mouseEncoder, GHOSTTY_MOUSE_ENCODER_OPT_ANY_BUTTON_PRESSED, &anyBtn);

        GhosttyMouseEvent ev = nullptr;
        if (ghostty_mouse_event_new(nullptr, &ev) != GHOSTTY_SUCCESS || !ev) {
            return;
        }
        ghostty_mouse_event_set_action(ev, action);
        if (button != GHOSTTY_MOUSE_BUTTON_UNKNOWN) {
            ghostty_mouse_event_set_button(ev, button);
        } else {
            ghostty_mouse_event_clear_button(ev);
        }
        ghostty_mouse_event_set_mods(ev, mods);
        ghostty_mouse_event_set_position(ev, GhosttyMousePosition{xPx, yPx});

        std::array<uint8_t, 64> buf{};
        size_t written = 0;
        if (ghostty_mouse_encoder_encode(m_mouseEncoder, ev, buf.data(), buf.size(), &written) == GHOSTTY_SUCCESS &&
            written > 0) {
            encoded = QByteArray(reinterpret_cast<const char*>(buf.data()), static_cast<qsizetype>(written));
        }
        ghostty_mouse_event_free(ev);
    }

    if (!encoded.isEmpty()) {
        writeTransportBytes(encoded);
    }
}

void TerminalSession::sendFocus(bool focused) {
    QByteArray encoded;
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttyTerminalModeConfig mode{GHOSTTY_MODE_FOCUS_EVENT, false};
        if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_MODE, &mode) != GHOSTTY_SUCCESS || !mode.value) {
            return;
        }
        uint8_t buf[16]{};
        size_t written = 0;
        const GhosttyFocusEvent fe = focused ? GHOSTTY_FOCUS_GAINED : GHOSTTY_FOCUS_LOST;
        if (ghostty_focus_encode(fe, buf, sizeof(buf), &written) == GHOSTTY_SUCCESS && written > 0) {
            encoded = QByteArray(reinterpret_cast<const char*>(buf), static_cast<qsizetype>(written));
        }
    }
    if (!encoded.isEmpty()) {
        writeTransportBytes(encoded);
    }
}

// --- Scroll ---

void TerminalSession::scrollViewportDelta(intptr_t lines) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttyTerminalScrollViewport sv{};
        sv.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA;
        sv.value.delta = lines;
        ghostty_terminal_scroll_viewport(m_terminal, sv);
    }
    markDirtyCoalesced();
}

void TerminalSession::scrollViewportRow(size_t row) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttyTerminalScrollViewport sv{};
        sv.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_ROW;
        sv.value.row = row;
        ghostty_terminal_scroll_viewport(m_terminal, sv);
    }
    markDirtyCoalesced();
}

void TerminalSession::scrollViewportTop() {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttyTerminalScrollViewport sv{};
        sv.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_TOP;
        ghostty_terminal_scroll_viewport(m_terminal, sv);
    }
    markDirtyCoalesced();
}

void TerminalSession::scrollViewportBottom() {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttyTerminalScrollViewport sv{};
        sv.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_BOTTOM;
        ghostty_terminal_scroll_viewport(m_terminal, sv);
    }
    markDirtyCoalesced();
}

void TerminalSession::scrollViewportPrompt(intptr_t delta) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttyTerminalScrollViewport sv{};
        sv.tag = GHOSTTY_TERMINAL_SCROLL_VIEWPORT_DELTA_PROMPT;
        sv.value.delta_prompt = delta;
        ghostty_terminal_scroll_viewport(m_terminal, sv);
    }
    markDirtyCoalesced();
}

// --- Paste & OSC 52 security ---

void TerminalSession::pasteTextInternal(const QString& text,
                                        GhosttyClipboardLocation location,
                                        bool allowUnsafe) {
    if (text.isEmpty()) {
        return;
    }

    QByteArray ptyWrites;
    std::vector<PendingEvent> events;
    bool rejected = false;

    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }

        PasteReadCtx ctx;
        ctx.utf8 = text.toUtf8();

        const char mimeStr[] = "text/plain";
        const GhosttyString mime{reinterpret_cast<const uint8_t*>(mimeStr), sizeof(mimeStr) - 1};

        GhosttyPaste paste = GHOSTTY_INIT_SIZED(GhosttyPaste);
        paste.location = location;
        paste.source = GHOSTTY_PASTE_SOURCE_TEXT;
        paste.mimes = &mime;
        paste.mimes_len = 1;
        paste.reader.userdata = &ctx;
        paste.reader.read = pasteMimeReader;
        paste.allow_unsafe = allowUnsafe;

        bool written = false;
        m_activePendingEvents = &events;
        const GhosttyResult r = ghostty_terminal_paste(m_terminal, &paste, &written);
        m_activePendingEvents = nullptr;

        if (r == GHOSTTY_REJECTED) {
            rejected = true;
            m_pendingPtyWrites.clear();
        } else {
            ptyWrites = std::move(m_pendingPtyWrites);
            m_pendingPtyWrites.clear();
        }
    }

    if (rejected) {
        QMetaObject::invokeMethod(
            this,
            [this, text, location]() { emit unsafePasteRequested(text, location); },
            Qt::QueuedConnection);
        return;
    }

    flushPendingEffects(std::move(ptyWrites), std::move(events));
}

void TerminalSession::pasteText(const QString& text, GhosttyClipboardLocation location) {
    pasteTextInternal(text, location, false);
}

void TerminalSession::pasteTextConfirmed(const QString& text, GhosttyClipboardLocation location) {
    pasteTextInternal(text, location, true);
}

bool TerminalSession::completeClipboardRead(quint64 requestId, const QString& text) {
    PendingClipboardRead req;
    {
        std::lock_guard<std::mutex> lock(m_pendingReadsMutex);
        auto it = m_pendingClipboardReads.find(requestId);
        if (it == m_pendingClipboardReads.end()) {
            return false;
        }
        req = std::move(it->second);
        m_pendingClipboardReads.erase(it);
    }

    const QByteArray b64 = text.toUtf8().toBase64();
    QByteArray seq;
    seq.reserve(b64.size() + 10);
    seq.append("\x1b]52;");
    seq.append(osc52LocationChar(req.location));
    seq.append(';');
    seq.append(b64);
    seq.append('\x07');
    writeTransportBytes(seq);
    return true;
}

bool TerminalSession::denyClipboardRead(quint64 requestId) {
    std::lock_guard<std::mutex> lock(m_pendingReadsMutex);
    return m_pendingClipboardReads.erase(requestId) > 0;
}

// --- Selection ---

void TerminalSession::updateCachedSelectionStateLocked() {
    if (!m_terminal) {
        m_hasSelection.store(false, std::memory_order_release);
        return;
    }
    GhosttySelection sel{};
    const bool active = (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &sel) == GHOSTTY_SUCCESS);
    m_hasSelection.store(active, std::memory_order_release);
}

std::optional<GhosttyGridRef> TerminalSession::gridRefAtPixelLocked(double xPx, double yPx) const {
    if (!m_terminal) {
        return std::nullopt;
    }
    const uint32_t cw = m_cellWidthPx.load(std::memory_order_relaxed);
    const uint32_t ch = m_cellHeightPx.load(std::memory_order_relaxed);
    const uint16_t cols = m_cols.load(std::memory_order_relaxed);
    const uint16_t rows = m_rows.load(std::memory_order_relaxed);
    if (cw == 0 || ch == 0 || cols == 0 || rows == 0) {
        return std::nullopt;
    }

    const int64_t col = std::clamp<int64_t>(static_cast<int64_t>(xPx) / static_cast<int64_t>(cw), 0, cols - 1);
    const int64_t row = std::clamp<int64_t>(static_cast<int64_t>(yPx) / static_cast<int64_t>(ch), 0, rows - 1);

    GhosttyPoint pt{};
    pt.tag = GHOSTTY_POINT_TAG_VIEWPORT;
    pt.value.coordinate.x = static_cast<uint16_t>(col);
    pt.value.coordinate.y = static_cast<uint32_t>(row);

    GhosttyGridRef ref{};
    if (ghostty_terminal_grid_ref(m_terminal, pt, &ref) != GHOSTTY_SUCCESS) {
        return std::nullopt;
    }
    return ref;
}

void TerminalSession::clearSelection() {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
        m_hasSelection.store(false, std::memory_order_release);
    }
    markDirtyCoalesced();
}

void TerminalSession::selectAll() {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal) {
            return;
        }
        GhosttySelection sel{};
        if (ghostty_terminal_select_all(m_terminal, &sel) == GHOSTTY_SUCCESS) {
            ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, &sel);
            m_hasSelection.store(true, std::memory_order_release);
        }
    }
    markDirtyCoalesced();
}

QString TerminalSession::selectedText() const {
    std::lock_guard<std::mutex> lock(m_terminalMutex);
    if (!m_terminal) {
        return {};
    }
    GhosttySelection sel{};
    if (ghostty_terminal_get(m_terminal, GHOSTTY_TERMINAL_DATA_SELECTION, &sel) != GHOSTTY_SUCCESS) {
        return {};
    }

    GhosttyFormatter formatter = nullptr;
    if (ghostty_formatter_terminal_new(nullptr, &formatter, m_terminal) != GHOSTTY_SUCCESS || !formatter) {
        return {};
    }
    const GhosttyFormatterFormat emitFormat = GHOSTTY_FORMATTER_FORMAT_PLAIN;
    const bool unwrap = true;
    const bool trim = true;
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_EMIT, &emitFormat);
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_UNWRAP, &unwrap);
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_TRIM, &trim);
    ghostty_formatter_set(formatter, GHOSTTY_FORMATTER_OPT_SELECTION, &sel);

    uint8_t* ptr = nullptr;
    size_t len = 0;
    QString result;
    if (ghostty_formatter_format_alloc(formatter, nullptr, &ptr, &len) == GHOSTTY_SUCCESS) {
        if (ptr && len > 0) {
            result = QString::fromUtf8(reinterpret_cast<const char*>(ptr), static_cast<qsizetype>(len));
        }
        ghostty_free(nullptr, ptr, len);
    }
    ghostty_formatter_free(formatter);
    return result;
}

void TerminalSession::selectionPress(double xPx, double yPx, uint64_t timeNs) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal || !m_selectionGesture) {
            return;
        }
        auto refOpt = gridRefAtPixelLocked(xPx, yPx);
        if (!refOpt) {
            return;
        }
        GhosttySelectionGestureEvent ev = nullptr;
        if (ghostty_selection_gesture_event_new(nullptr, &ev, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_PRESS) != GHOSTTY_SUCCESS) {
            return;
        }
        GhosttySurfacePosition pos{xPx, yPx};
        ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &(*refOpt));
        ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &pos);
        if (timeNs > 0) {
            ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_TIME_NS, &timeNs);
        }

        GhosttySelection sel{};
        const GhosttyResult r = ghostty_selection_gesture_event(m_selectionGesture, m_terminal, ev, &sel);
        ghostty_selection_gesture_event_free(ev);

        if (r == GHOSTTY_SUCCESS) {
            ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, &sel);
        } else {
            ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, nullptr);
        }
        updateCachedSelectionStateLocked();
    }
    markDirtyCoalesced();
}

void TerminalSession::selectionDrag(double xPx, double yPx, bool rectangle) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_terminal || !m_selectionGesture) {
            return;
        }
        auto refOpt = gridRefAtPixelLocked(xPx, yPx);
        if (!refOpt) {
            return;
        }
        GhosttySelectionGestureEvent ev = nullptr;
        if (ghostty_selection_gesture_event_new(nullptr, &ev, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_DRAG) != GHOSTTY_SUCCESS) {
            return;
        }
        const uint32_t cw = std::max<uint32_t>(1, m_cellWidthPx.load(std::memory_order_relaxed));
        const uint32_t ch = std::max<uint32_t>(1, m_cellHeightPx.load(std::memory_order_relaxed));
        const uint32_t cols = std::max<uint32_t>(1, m_cols.load(std::memory_order_relaxed));
        const uint32_t rows = std::max<uint32_t>(1, m_rows.load(std::memory_order_relaxed));

        GhosttySelectionGestureGeometry geom{};
        geom.columns = cols;
        geom.cell_width = cw;
        geom.padding_left = 0;
        geom.screen_height = rows * ch;

        GhosttySurfacePosition pos{xPx, yPx};
        ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &(*refOpt));
        ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_POSITION, &pos);
        ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_GEOMETRY, &geom);
        ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_RECTANGLE, &rectangle);

        GhosttySelection sel{};
        const GhosttyResult r = ghostty_selection_gesture_event(m_selectionGesture, m_terminal, ev, &sel);
        ghostty_selection_gesture_event_free(ev);

        if (r == GHOSTTY_SUCCESS) {
            ghostty_terminal_set(m_terminal, GHOSTTY_TERMINAL_OPT_SELECTION, &sel);
            updateCachedSelectionStateLocked();
        }
    }
    markDirtyCoalesced();
}

void TerminalSession::selectionRelease(double xPx, double yPx) {
    std::lock_guard<std::mutex> lock(m_terminalMutex);
    if (!m_terminal || !m_selectionGesture) {
        return;
    }
    GhosttySelectionGestureEvent ev = nullptr;
    if (ghostty_selection_gesture_event_new(nullptr, &ev, GHOSTTY_SELECTION_GESTURE_EVENT_TYPE_RELEASE) != GHOSTTY_SUCCESS) {
        return;
    }
    auto refOpt = gridRefAtPixelLocked(xPx, yPx);
    if (refOpt) {
        ghostty_selection_gesture_event_set(ev, GHOSTTY_SELECTION_GESTURE_EVENT_OPT_REF, &(*refOpt));
    }
    ghostty_selection_gesture_event(m_selectionGesture, m_terminal, ev, nullptr);
    ghostty_selection_gesture_event_free(ev);
}

void TerminalSession::selectionReset() {
    std::lock_guard<std::mutex> lock(m_terminalMutex);
    if (m_selectionGesture && m_terminal) {
        ghostty_selection_gesture_reset(m_selectionGesture, m_terminal);
    }
}

// --- Search ---

void TerminalSession::updateCachedSearchLocked() {
    size_t total = 0;
    std::optional<size_t> selIdx;
    if (m_search) {
        ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_TOTAL_MATCHES, &total);
        size_t idx = 0;
        if (ghostty_search_get(m_search, GHOSTTY_SEARCH_DATA_SELECTED_INDEX, &idx) == GHOSTTY_SUCCESS) {
            selIdx = idx;
        }
    }
    std::lock_guard<std::mutex> lock(m_metaMutex);
    m_searchTotalMatches = total;
    m_searchSelectedIndex = selIdx;
}

void TerminalSession::startSearch(const QString& needle) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_search) {
            return;
        }
        const QByteArray utf8 = needle.toUtf8();
        if (utf8.isEmpty()) {
            ghostty_search_set(m_search, GHOSTTY_SEARCH_OPT_NEEDLE, nullptr);
            m_searchActive.store(false, std::memory_order_release);
        } else {
            const GhosttyString gs{reinterpret_cast<const uint8_t*>(utf8.constData()),
                                   static_cast<size_t>(utf8.size())};
            ghostty_search_set(m_search, GHOSTTY_SEARCH_OPT_NEEDLE, &gs);
            m_searchActive.store(true, std::memory_order_release);
            // Immediate, crisp result for explicit user-initiated searches (GUI thread,
            // debounced by SearchOverlay.qml).
            ghostty_search_run(m_search);
            ghostty_search_select_next(m_search);
        }
        {
            std::lock_guard<std::mutex> mLock(m_metaMutex);
            m_searchNeedle = needle;
        }
        updateCachedSearchLocked();
    }
    QMetaObject::invokeMethod(this, [this]() { emit searchChanged(); }, Qt::QueuedConnection);
    markDirtyCoalesced();
}

void TerminalSession::navigateSearch(bool older) {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_search) {
            return;
        }
        if (older) {
            ghostty_search_select_next(m_search);
        } else {
            ghostty_search_select_prev(m_search);
        }
        updateCachedSearchLocked();
    }
    QMetaObject::invokeMethod(this, [this]() { emit searchChanged(); }, Qt::QueuedConnection);
    markDirtyCoalesced();
}

void TerminalSession::searchNext() {
    navigateSearch(true);
}

void TerminalSession::searchPrevious() {
    navigateSearch(false);
}

void TerminalSession::endSearch() {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_search) {
            return;
        }
        ghostty_search_set(m_search, GHOSTTY_SEARCH_OPT_NEEDLE, nullptr);
        m_searchActive.store(false, std::memory_order_release);
        {
            std::lock_guard<std::mutex> mLock(m_metaMutex);
            m_searchNeedle.clear();
            m_searchTotalMatches = 0;
            m_searchSelectedIndex.reset();
        }
    }
    QMetaObject::invokeMethod(this, [this]() { emit searchChanged(); }, Qt::QueuedConnection);
    markDirtyCoalesced();
}

void TerminalSession::runSearchStep() {
    {
        std::lock_guard<std::mutex> lock(m_terminalMutex);
        if (!m_search) {
            return;
        }
        ghostty_search_run(m_search);
        updateCachedSearchLocked();
    }
    QMetaObject::invokeMethod(this, [this]() { emit searchChanged(); }, Qt::QueuedConnection);
    markDirtyCoalesced();
}

QString TerminalSession::searchNeedle() const {
    std::lock_guard<std::mutex> lock(m_metaMutex);
    return m_searchNeedle;
}

size_t TerminalSession::searchMatchCount() const {
    std::lock_guard<std::mutex> lock(m_metaMutex);
    return m_searchTotalMatches;
}

std::optional<size_t> TerminalSession::searchSelectedIndex() const {
    std::lock_guard<std::mutex> lock(m_metaMutex);
    return m_searchSelectedIndex;
}

// --- URL lookup ---

QString TerminalSession::urlAt(uint16_t col, uint32_t viewportRow) const {
    std::lock_guard<std::mutex> lock(m_terminalMutex);
    return UrlScanner::urlAt(m_terminal, col, viewportRow);
}

QString TerminalSession::urlAtPixel(double xPx, double yPx) const {
    const uint32_t cw = m_cellWidthPx.load(std::memory_order_acquire);
    const uint32_t ch = m_cellHeightPx.load(std::memory_order_acquire);
    if (cw == 0 || ch == 0 || xPx < 0.0 || yPx < 0.0) {
        return {};
    }
    const auto col = static_cast<uint16_t>(xPx / static_cast<double>(cw));
    const auto row = static_cast<uint32_t>(yPx / static_cast<double>(ch));
    return urlAt(col, row);
}

// --- Lifecycle ---

void TerminalSession::close() {
    if (m_transport) {
        m_transport->close();
    }
}

void TerminalSession::writeTransportBytes(QByteArrayView bytes) {
    if (m_transport) {
        m_transport->write(bytes);
    }
}

} // namespace khostty::vt
