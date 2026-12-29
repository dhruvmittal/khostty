#include "vt/pty_manager.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMetaObject>
#include <QSocketNotifier>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <limits>
#include <pty.h>
#include <pwd.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

#ifndef SYS_pidfd_open
#define SYS_pidfd_open 434
#endif

#ifndef SYS_close_range
#define SYS_close_range 436
#endif

// P_PIDFD is an enumerator in glibc >= 2.36 <sys/wait.h>, not a macro.
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 36))
static constexpr idtype_t kPidfdIdType = P_PIDFD;
#elif defined(P_PIDFD)
static constexpr idtype_t kPidfdIdType = static_cast<idtype_t>(P_PIDFD);
#else
static constexpr idtype_t kPidfdIdType = static_cast<idtype_t>(3);
#endif

namespace khostty::vt {

namespace {

constexpr const char* kStrippedEnvVars[] = {
    "XDG_ACTIVATION_TOKEN",
    "INVOCATION_ID",
    "JOURNAL_STREAM",
    "NOTIFY_SOCKET",
    "GIO_LAUNCHED_DESKTOP_FILE",
    "GIO_LAUNCHED_DESKTOP_FILE_PID",
    "DESKTOP_STARTUP_ID",
};

constexpr size_t kReadChunkSize = 65536;
// Per-activation read budget so one flooding tab cannot starve write/exit/sibling services.
constexpr size_t kReadBudgetBytes = 512 * 1024;
constexpr int kFallbackMaxFd = 65536;

int sysPidfdOpen(pid_t pid, unsigned int flags) {
    return static_cast<int>(::syscall(SYS_pidfd_open, pid, flags));
}

int sysCloseRange(unsigned int first, unsigned int last, unsigned int flags) {
    return static_cast<int>(::syscall(SYS_close_range, first, last, flags));
}

bool setFdFlags(int fd, int addFlags, int addStatusFlags) {
    if (addFlags != 0) {
        const int flags = ::fcntl(fd, F_GETFD);
        if (flags < 0 || ::fcntl(fd, F_SETFD, flags | addFlags) < 0) {
            return false;
        }
    }
    if (addStatusFlags != 0) {
        const int status = ::fcntl(fd, F_GETFL);
        if (status < 0 || ::fcntl(fd, F_SETFL, status | addStatusFlags) < 0) {
            return false;
        }
    }
    return true;
}

QString resolveDefaultShell() {
    const QByteArray envShell = qgetenv("SHELL");
    if (!envShell.isEmpty()) {
        return QString::fromLocal8Bit(envShell);
    }
    if (struct passwd* pw = ::getpwuid(::getuid())) {
        if (pw->pw_shell && pw->pw_shell[0] != '\0') {
            return QString::fromLocal8Bit(pw->pw_shell);
        }
    }
    return QStringLiteral("/bin/sh");
}

QString resolveExecutablePath(const QString& program, const QProcessEnvironment& env) {
    if (program.contains(QLatin1Char('/'))) {
        return program;
    }
    const QString pathEnv = env.value(QStringLiteral("PATH"),
                                      QString::fromLocal8Bit(qgetenv("PATH")));
    const QStringList dirs = pathEnv.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    for (const QString& dir : dirs) {
        const QString candidate = dir + QLatin1Char('/') + program;
        const QByteArray candidateBytes = candidate.toLocal8Bit();
        if (::access(candidateBytes.constData(), X_OK) == 0) {
            return candidate;
        }
    }
    return program;
}

std::vector<std::string> buildCleanEnv(const QProcessEnvironment& inputEnv) {
    QProcessEnvironment env = inputEnv.isEmpty() ? QProcessEnvironment::systemEnvironment()
                                                 : inputEnv;

    for (const char* name : kStrippedEnvVars) {
        env.remove(QString::fromLatin1(name));
    }

    env.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
    env.insert(QStringLiteral("COLORTERM"), QStringLiteral("truecolor"));

    std::vector<std::string> entries;
    const QStringList rawList = env.toStringList();
    entries.reserve(static_cast<size_t>(rawList.size()));
    for (const QString& entry : rawList) {
        const QByteArray bytes = entry.toLocal8Bit();
        entries.emplace_back(bytes.constData(), static_cast<size_t>(bytes.size()));
    }
    return entries;
}

// Async-signal-safe FD closer used only in the forked child before execve.
void closeInheritedFds(int fallbackOpenMax) noexcept {
    if (sysCloseRange(3, ~0U, 0) == 0) {
        return;
    }
    const int limit = std::clamp(fallbackOpenMax, 3, kFallbackMaxFd);
    for (int fd = 3; fd < limit; ++fd) {
        ::close(fd);
    }
}

void resetChildSignals() noexcept {
    sigset_t empty{};
    sigemptyset(&empty);
    ::sigprocmask(SIG_SETMASK, &empty, nullptr);

    constexpr int kSignalsToReset[] = {
        SIGPIPE, SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU, SIGHUP, SIGTERM, SIGCHLD
    };
    struct sigaction sa{};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    for (int sig : kSignalsToReset) {
        ::sigaction(sig, &sa, nullptr);
    }
}

} // namespace

/**
 * Shared state for one PTY instance.
 *
 * All QSocketNotifiers live exclusively on the PtyWorker's thread.
 * Data/Exit callbacks are invoked without holding m_writeMutex or m_callbackMutex
 * deadlocks: callbacks are guarded by m_callbackMutex so setDataCallback(nullptr)
 * from ~TerminalSession() waits for any in-flight callback to return.
 */
class PtyChannel : public std::enable_shared_from_this<PtyChannel> {
public:
    PtyChannel(PtyWorker* worker, int masterFd, int pidfd, pid_t childPid)
        : m_worker(worker),
          m_masterFd(masterFd),
          m_pidfd(pidfd),
          m_childPid(childPid) {}

    ~PtyChannel() {
        // Ensure raw FDs are closed if unregister was never reached.
        const int mfd = m_masterFd.exchange(-1, std::memory_order_acq_rel);
        if (mfd >= 0) {
            ::close(mfd);
        }
        const int pfd = m_pidfd.exchange(-1, std::memory_order_acq_rel);
        if (pfd >= 0) {
            ::close(pfd);
        }
    }

    // Must be called on the PtyWorker thread.
    void attachNotifiersOnWorkerThread(QObject* parent);

    bool write(QByteArrayView data);
    void resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx);
    pid_t foregroundPid() const;
    bool hasForegroundProcess() const;
    bool isPasswordPrompt() const;
    void close();

    void setDataCallback(ITerminalTransport::DataCallback cb);
    void setExitCallback(ITerminalTransport::ExitCallback cb);

    pid_t shellPid() const { return m_childPid; }
    bool isOpen() const { return !m_closed.load(std::memory_order_acquire) &&
                                   m_masterFd.load(std::memory_order_acquire) >= 0; }

    // Worker-thread teardown when PtyManager is shutting down.
    void destroyNotifiersOnWorkerThread();

private:
    void onReadReady();
    void onWriteReady();
    void onPidfdReady();
    void drainReadable(int fd, size_t maxBytes = std::numeric_limits<size_t>::max());
    void closeMasterOnWorkerThread();
    void closePidfdOnWorkerThread();
    void notifyExit(int exitCode);
    void scheduleWriteArm();

    PtyWorker* m_worker = nullptr;
    std::atomic<int> m_masterFd{-1};
    std::atomic<int> m_pidfd{-1};
    pid_t m_childPid = -1;

    std::atomic<bool> m_closed{false};
    std::atomic<bool> m_exitNotified{false};
    std::atomic<bool> m_masterEof{false};
    std::atomic<bool> m_writeArmPending{false};

    mutable std::mutex m_writeMutex;
    std::deque<QByteArray> m_writeQueue;
    size_t m_writeOffset = 0;
    size_t m_writeQueuedBytes = 0;

    std::mutex m_dataCallbackMutex;
    ITerminalTransport::DataCallback m_dataCallback;

    std::mutex m_exitCallbackMutex;
    ITerminalTransport::ExitCallback m_exitCallback;

    // Serializes pidfd reaping against kill(-m_childPid, SIGHUP) in close()
    // so a reaped and potentially recycled PID is never signaled.
    std::mutex m_reapMutex;
    bool m_reaped = false;

    // Only touched on worker thread:
    QSocketNotifier* m_readNotifier = nullptr;
    QSocketNotifier* m_writeNotifier = nullptr;
    QSocketNotifier* m_pidfdNotifier = nullptr;
};

class PtyWorker : public QObject {
    Q_OBJECT
public:
    explicit PtyWorker(QObject* parent = nullptr) : QObject(parent) {}

    void registerChannel(const std::shared_ptr<PtyChannel>& channel) {
        m_channels.push_back(channel);
        channel->attachNotifiersOnWorkerThread(this);
    }

    void unregisterChannel(const std::shared_ptr<PtyChannel>& channel) {
        channel->destroyNotifiersOnWorkerThread();
        auto it = std::find(m_channels.begin(), m_channels.end(), channel);
        if (it != m_channels.end()) {
            m_channels.erase(it);
        }
    }

    void shutdownAll() {
        auto copy = std::move(m_channels);
        m_channels.clear();
        for (auto& ch : copy) {
            ch->close();
            ch->destroyNotifiersOnWorkerThread();
        }
    }

private:
    std::vector<std::shared_ptr<PtyChannel>> m_channels;
};

void PtyChannel::attachNotifiersOnWorkerThread(QObject* parent) {
    const int mfd = m_masterFd.load(std::memory_order_acquire);
    if (mfd >= 0) {
        m_readNotifier = new QSocketNotifier(mfd, QSocketNotifier::Read, parent);
        QObject::connect(m_readNotifier, &QSocketNotifier::activated, parent,
                         [weak = weak_from_this()](QSocketDescriptor) {
                             if (auto self = weak.lock()) {
                                 self->onReadReady();
                             }
                         });

        m_writeNotifier = new QSocketNotifier(mfd, QSocketNotifier::Write, parent);
        m_writeNotifier->setEnabled(false);
        QObject::connect(m_writeNotifier, &QSocketNotifier::activated, parent,
                         [weak = weak_from_this()](QSocketDescriptor) {
                             if (auto self = weak.lock()) {
                                 self->onWriteReady();
                             }
                         });

        // Arm write notifier immediately if bytes were queued before attach.
        std::lock_guard<std::mutex> lock(m_writeMutex);
        if (m_writeQueuedBytes > 0) {
            m_writeNotifier->setEnabled(true);
        }
    }

    const int pfd = m_pidfd.load(std::memory_order_acquire);
    if (pfd >= 0) {
        m_pidfdNotifier = new QSocketNotifier(pfd, QSocketNotifier::Read, parent);
        QObject::connect(m_pidfdNotifier, &QSocketNotifier::activated, parent,
                         [weak = weak_from_this()](QSocketDescriptor) {
                             if (auto self = weak.lock()) {
                                 self->onPidfdReady();
                             }
                         });
    }
}

void PtyChannel::destroyNotifiersOnWorkerThread() {
    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
        delete m_readNotifier;
        m_readNotifier = nullptr;
    }
    if (m_writeNotifier) {
        m_writeNotifier->setEnabled(false);
        delete m_writeNotifier;
        m_writeNotifier = nullptr;
    }
    if (m_pidfdNotifier) {
        m_pidfdNotifier->setEnabled(false);
        delete m_pidfdNotifier;
        m_pidfdNotifier = nullptr;
    }
}

void PtyChannel::closeMasterOnWorkerThread() {
    if (m_readNotifier) {
        m_readNotifier->setEnabled(false);
        delete m_readNotifier;
        m_readNotifier = nullptr;
    }
    if (m_writeNotifier) {
        m_writeNotifier->setEnabled(false);
        delete m_writeNotifier;
        m_writeNotifier = nullptr;
    }
    const int fd = m_masterFd.exchange(-1, std::memory_order_acq_rel);
    if (fd >= 0) {
        ::close(fd);
    }
}

void PtyChannel::closePidfdOnWorkerThread() {
    if (m_pidfdNotifier) {
        m_pidfdNotifier->setEnabled(false);
        delete m_pidfdNotifier;
        m_pidfdNotifier = nullptr;
    }
    const int pfd = m_pidfd.exchange(-1, std::memory_order_acq_rel);
    if (pfd >= 0) {
        ::close(pfd);
    }
}

void PtyChannel::drainReadable(int fd, size_t maxBytes) {
    std::array<char, kReadChunkSize> buf{};
    size_t total = 0;
    for (;;) {
        const ssize_t n = ::read(fd, buf.data(), buf.size());
        if (n > 0) {
            std::lock_guard<std::mutex> lock(m_dataCallbackMutex);
            if (m_dataCallback && !m_closed.load(std::memory_order_acquire)) {
                m_dataCallback(QByteArrayView(buf.data(), static_cast<qsizetype>(n)));
            }
            total += static_cast<size_t>(n);
            if (total >= maxBytes) {
                // Budget exhausted: yield to the event loop. The level-triggered read
                // notifier re-fires immediately if more bytes remain.
                return;
            }
            continue;
        }
        if (n == 0) {
            m_masterEof.store(true, std::memory_order_release);
            return;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        }
        // EIO (common Linux PTY hangup once slave closes) or other fatal read error.
        m_masterEof.store(true, std::memory_order_release);
        return;
    }
}

void PtyChannel::onReadReady() {
    const int fd = m_masterFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return;
    }

    // Drain up to kReadBudgetBytes (or until EAGAIN/EIO/EOF); leftover bytes re-trigger
    // the level-triggered notifier so write/pidfd/sibling channels are serviced in between.
    drainReadable(fd, kReadBudgetBytes);

    if (m_masterEof.load(std::memory_order_acquire)) {
        if (m_readNotifier) {
            m_readNotifier->setEnabled(false);
        }
        if (m_writeNotifier) {
            m_writeNotifier->setEnabled(false);
        }
        // If pidfd isn't available, fall back to non-blocking waitpid and close.
        if (m_pidfd.load(std::memory_order_acquire) < 0) {
            int exitCode = 0;
            if (m_childPid > 0) {
                std::lock_guard<std::mutex> reapLock(m_reapMutex);
                if (!m_reaped) {
                    int status = 0;
                    const pid_t r = ::waitpid(m_childPid, &status, WNOHANG);
                    if (r == m_childPid) {
                        m_reaped = true;
                        exitCode = WIFEXITED(status) ? WEXITSTATUS(status)
                                 : WIFSIGNALED(status) ? (128 + WTERMSIG(status))
                                 : 0;
                    }
                }
            }
            closeMasterOnWorkerThread();
            notifyExit(exitCode);
            if (m_worker) {
                m_worker->unregisterChannel(shared_from_this());
            }
        }
    }
}

void PtyChannel::onWriteReady() {
    const int fd = m_masterFd.load(std::memory_order_acquire);
    if (fd < 0 || m_closed.load(std::memory_order_acquire)) {
        if (m_writeNotifier) {
            m_writeNotifier->setEnabled(false);
        }
        return;
    }

    for (;;) {
        QByteArray chunk;
        size_t offset = 0;
        {
            std::lock_guard<std::mutex> lock(m_writeMutex);
            if (m_writeQueue.empty()) {
                if (m_writeNotifier) {
                    m_writeNotifier->setEnabled(false);
                }
                return;
            }
            chunk = m_writeQueue.front();
            offset = m_writeOffset;
        }

        const char* ptr = chunk.constData() + offset;
        const size_t remaining = static_cast<size_t>(chunk.size()) - offset;
        const ssize_t written = ::write(fd, ptr, remaining);
        if (written > 0) {
            std::lock_guard<std::mutex> lock(m_writeMutex);
            const size_t w = static_cast<size_t>(written);
            m_writeQueuedBytes -= std::min(m_writeQueuedBytes, w);
            m_writeOffset += w;
            if (!m_writeQueue.empty() && m_writeOffset >= static_cast<size_t>(m_writeQueue.front().size())) {
                m_writeQueue.pop_front();
                m_writeOffset = 0;
            }
            if (m_writeQueue.empty()) {
                if (m_writeNotifier) {
                    m_writeNotifier->setEnabled(false);
                }
                return;
            }
            continue;
        }
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return;
        }
        // Fatal write error (e.g. EIO after slave closed): disable write notifier.
        {
            std::lock_guard<std::mutex> lock(m_writeMutex);
            m_writeQueue.clear();
            m_writeOffset = 0;
            m_writeQueuedBytes = 0;
        }
        if (m_writeNotifier) {
            m_writeNotifier->setEnabled(false);
        }
        return;
    }
}

void PtyChannel::onPidfdReady() {
    const int pfd = m_pidfd.load(std::memory_order_acquire);
    if (pfd < 0) {
        return;
    }

    siginfo_t si{};
    int r = -1;
    {
        std::lock_guard<std::mutex> reapLock(m_reapMutex);
        if (m_reaped) {
            return;
        }
        r = ::waitid(kPidfdIdType, static_cast<id_t>(pfd), &si, WEXITED | WNOHANG);
        if (r != 0 && errno == EINTR) {
            return;
        }
        if (r == 0 && si.si_pid == 0) {
            return;
        }
        if (r == 0) {
            m_reaped = true;
        }
    }

    // Drain any final bytes still buffered in the PTY before closing.
    const int mfd = m_masterFd.load(std::memory_order_acquire);
    if (mfd >= 0 && !m_closed.load(std::memory_order_acquire)) {
        drainReadable(mfd);
    }

    int exitCode = 0;
    if (r == 0) {
        if (si.si_code == CLD_EXITED) {
            exitCode = si.si_status;
        } else if (si.si_code == CLD_KILLED || si.si_code == CLD_DUMPED) {
            exitCode = 128 + si.si_status;
        }
    }

    closeMasterOnWorkerThread();
    closePidfdOnWorkerThread();
    notifyExit(exitCode);

    if (m_worker) {
        m_worker->unregisterChannel(shared_from_this());
    }
}

void PtyChannel::notifyExit(int exitCode) {
    if (m_exitNotified.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_exitCallbackMutex);
    if (m_exitCallback && !m_closed.load(std::memory_order_acquire)) {
        m_exitCallback(exitCode);
    }
}

void PtyChannel::scheduleWriteArm() {
    if (!m_worker) {
        return;
    }
    bool expected = false;
    if (!m_writeArmPending.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }
    QMetaObject::invokeMethod(
        m_worker,
        [weak = weak_from_this()]() {
            if (auto self = weak.lock()) {
                self->m_writeArmPending.store(false, std::memory_order_release);
                if (self->m_writeNotifier && !self->m_closed.load(std::memory_order_acquire) &&
                    self->m_masterFd.load(std::memory_order_acquire) >= 0) {
                    std::lock_guard<std::mutex> lock(self->m_writeMutex);
                    if (self->m_writeQueuedBytes > 0) {
                        self->m_writeNotifier->setEnabled(true);
                    }
                }
            }
        },
        Qt::QueuedConnection);
}

bool PtyChannel::write(QByteArrayView data) {
    if (data.isEmpty()) {
        return true;
    }
    if (m_closed.load(std::memory_order_acquire) ||
        m_masterFd.load(std::memory_order_acquire) < 0 ||
        m_masterEof.load(std::memory_order_acquire)) {
        return false;
    }

    const size_t incoming = static_cast<size_t>(data.size());
    {
        std::lock_guard<std::mutex> lock(m_writeMutex);
        if (m_writeQueuedBytes > PtyManager::kMaxWriteQueueBytes ||
            incoming > PtyManager::kMaxWriteQueueBytes - m_writeQueuedBytes) {
            return false;
        }
        m_writeQueue.emplace_back(data.constData(), data.size());
        m_writeQueuedBytes += incoming;
    }

    if (m_worker && QThread::currentThread() == m_worker->thread()) {
        if (m_writeNotifier) {
            m_writeNotifier->setEnabled(true);
        }
    } else {
        scheduleWriteArm();
    }
    return true;
}

void PtyChannel::resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx) {
    if (cols == 0 || rows == 0) {
        return;
    }
    const int fd = m_masterFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return;
    }
    struct winsize ws{};
    ws.ws_col = cols;
    ws.ws_row = rows;
    ws.ws_xpixel = static_cast<unsigned short>(std::min<uint32_t>(widthPx, std::numeric_limits<unsigned short>::max()));
    ws.ws_ypixel = static_cast<unsigned short>(std::min<uint32_t>(heightPx, std::numeric_limits<unsigned short>::max()));
    ::ioctl(fd, TIOCSWINSZ, &ws);
}

pid_t PtyChannel::foregroundPid() const {
    const int fd = m_masterFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return -1;
    }
    return ::tcgetpgrp(fd);
}

bool PtyChannel::hasForegroundProcess() const {
    const pid_t fg = foregroundPid();
    return fg > 0 && m_childPid > 0 && fg != m_childPid;
}

bool PtyChannel::isPasswordPrompt() const {
    const int fd = m_masterFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return false;
    }
    struct termios tio{};
    if (::tcgetattr(fd, &tio) != 0) {
        return false;
    }
    return !(tio.c_lflag & ECHO) && (tio.c_lflag & ICANON);
}

void PtyChannel::close() {
    if (m_closed.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    // Clear write queue immediately.
    {
        std::lock_guard<std::mutex> lock(m_writeMutex);
        m_writeQueue.clear();
        m_writeOffset = 0;
        m_writeQueuedBytes = 0;
    }

    // Signal the child's process group (setsid made pgid == m_childPid) before closing master FD,
    // guarded by m_reapMutex so a reaped and potentially recycled PID is never signaled.
    {
        std::lock_guard<std::mutex> reapLock(m_reapMutex);
        if (!m_reaped && m_childPid > 0 && m_masterFd.load(std::memory_order_acquire) >= 0) {
            ::kill(-m_childPid, SIGHUP);
        }
    }

    if (!m_worker || QThread::currentThread() == m_worker->thread()) {
        closeMasterOnWorkerThread();
        if (m_pidfd.load(std::memory_order_acquire) < 0 && m_worker) {
            m_worker->unregisterChannel(shared_from_this());
        }
        return;
    }

    QMetaObject::invokeMethod(
        m_worker,
        [weak = weak_from_this()]() {
            if (auto self = weak.lock()) {
                self->closeMasterOnWorkerThread();
                if (self->m_pidfd.load(std::memory_order_acquire) < 0 && self->m_worker) {
                    self->m_worker->unregisterChannel(self);
                }
            }
        },
        Qt::BlockingQueuedConnection);
}

void PtyChannel::setDataCallback(ITerminalTransport::DataCallback cb) {
    std::lock_guard<std::mutex> lock(m_dataCallbackMutex);
    m_dataCallback = std::move(cb);
}

void PtyChannel::setExitCallback(ITerminalTransport::ExitCallback cb) {
    std::lock_guard<std::mutex> lock(m_exitCallbackMutex);
    m_exitCallback = std::move(cb);
}

// --- PtyManager ---

PtyManager& PtyManager::instance() {
    static PtyManager mgr;
    return mgr;
}

PtyManager::PtyManager() = default;

PtyManager::~PtyManager() {
    shutdown();
}

void PtyManager::ensureStarted() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_shutdown) {
        m_shutdown = false;
    }
    if (m_thread && m_thread->isRunning()) {
        return;
    }

    m_thread = std::make_unique<QThread>();
    m_thread->setObjectName(QStringLiteral("khostty-pty-io"));
    m_worker = new PtyWorker();
    m_worker->moveToThread(m_thread.get());
    QObject::connect(m_thread.get(), &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread->start();
}

void PtyManager::shutdown() {
    std::unique_ptr<QThread> thread;
    PtyWorker* worker = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_shutdown && !m_thread) {
            return;
        }
        m_shutdown = true;
        thread = std::move(m_thread);
        worker = m_worker;
        m_worker = nullptr;
    }

    if (thread && thread->isRunning()) {
        if (worker) {
            QMetaObject::invokeMethod(
                worker, [worker]() { worker->shutdownAll(); }, Qt::BlockingQueuedConnection);
        }
        thread->quit();
        thread->wait();
    }
}

std::unique_ptr<ITerminalTransport> PtyManager::spawnLocalPty(
    const QString& program,
    const QStringList& args,
    const QString& workingDirectory,
    const QProcessEnvironment& env,
    uint16_t cols,
    uint16_t rows,
    uint32_t widthPx,
    uint32_t heightPx) {
    ensureStarted();

    const uint16_t safeCols = cols > 0 ? cols : 80;
    const uint16_t safeRows = rows > 0 ? rows : 24;

    struct winsize ws{};
    ws.ws_col = safeCols;
    ws.ws_row = safeRows;
    ws.ws_xpixel = static_cast<unsigned short>(std::min<uint32_t>(widthPx, std::numeric_limits<unsigned short>::max()));
    ws.ws_ypixel = static_cast<unsigned short>(std::min<uint32_t>(heightPx, std::numeric_limits<unsigned short>::max()));

    int masterFd = -1;
    int slaveFd = -1;
    if (::openpty(&masterFd, &slaveFd, nullptr, nullptr, &ws) != 0) {
        return nullptr;
    }

    if (!setFdFlags(masterFd, FD_CLOEXEC, O_NONBLOCK) ||
        !setFdFlags(slaveFd, FD_CLOEXEC, 0)) {
        ::close(masterFd);
        ::close(slaveFd);
        return nullptr;
    }

    // Prepare ALL strings/arrays before fork() so the child is async-signal-safe.
    const QString resolvedProg = program.isEmpty() ? resolveDefaultShell() : program;
    const QString execPath = resolveExecutablePath(resolvedProg, env);
    const std::string execPathStr = execPath.toLocal8Bit().toStdString();
    const std::string argv0Str = resolvedProg.toLocal8Bit().toStdString();

    std::vector<std::string> argStrings;
    argStrings.reserve(static_cast<size_t>(args.size()) + 1);
    argStrings.push_back(argv0Str);
    for (const QString& a : args) {
        argStrings.push_back(a.toLocal8Bit().toStdString());
    }
    std::vector<char*> argv;
    argv.reserve(argStrings.size() + 1);
    for (std::string& s : argStrings) {
        argv.push_back(s.data());
    }
    argv.push_back(nullptr);

    std::vector<std::string> envStrings = buildCleanEnv(env);
    std::vector<char*> envp;
    envp.reserve(envStrings.size() + 1);
    for (std::string& s : envStrings) {
        envp.push_back(s.data());
    }
    envp.push_back(nullptr);

    const std::string cwdStr = workingDirectory.isEmpty()
        ? std::string{}
        : workingDirectory.toLocal8Bit().toStdString();

    const long openMaxRaw = ::sysconf(_SC_OPEN_MAX);
    const int fallbackOpenMax = openMaxRaw > 0
        ? static_cast<int>(std::min<long>(openMaxRaw, kFallbackMaxFd))
        : kFallbackMaxFd;

    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(masterFd);
        ::close(slaveFd);
        return nullptr;
    }

    if (childPid == 0) {
        // --- Child process (strictly async-signal-safe) ---
        ::close(masterFd);
        resetChildSignals();

        if (::setsid() < 0) {
            ::_exit(126);
        }
        if (::ioctl(slaveFd, TIOCSCTTY, 0) < 0) {
            ::_exit(126);
        }
        ::ioctl(slaveFd, TIOCSWINSZ, &ws);

        if (::dup2(slaveFd, STDIN_FILENO) < 0 ||
            ::dup2(slaveFd, STDOUT_FILENO) < 0 ||
            ::dup2(slaveFd, STDERR_FILENO) < 0) {
            ::_exit(126);
        }
        if (slaveFd > STDERR_FILENO) {
            ::close(slaveFd);
        }

        if (!cwdStr.empty()) {
            if (::chdir(cwdStr.c_str()) != 0) {
                // Keep inherited working directory if target is inaccessible.
            }
        }

        closeInheritedFds(fallbackOpenMax);

        ::execve(execPathStr.c_str(), argv.data(), envp.data());
        ::_exit(127);
    }

    // --- Parent process ---
    ::close(slaveFd);

    int pidfd = sysPidfdOpen(childPid, 0);
    if (pidfd >= 0) {
        setFdFlags(pidfd, FD_CLOEXEC, O_NONBLOCK);
    }

    PtyWorker* worker = nullptr;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        worker = m_worker;
    }

    auto channel = std::make_shared<PtyChannel>(worker, masterFd, pidfd, childPid);
    if (worker) {
        QMetaObject::invokeMethod(
            worker,
            [worker, channel]() { worker->registerChannel(channel); },
            Qt::BlockingQueuedConnection);
    }

    return std::make_unique<LocalPtyTransport>(std::move(channel));
}

// --- LocalPtyTransport ---

LocalPtyTransport::LocalPtyTransport(std::shared_ptr<PtyChannel> channel)
    : m_channel(std::move(channel)) {}

LocalPtyTransport::~LocalPtyTransport() {
    if (m_channel) {
        m_channel->setDataCallback(nullptr);
        m_channel->setExitCallback(nullptr);
        m_channel->close();
    }
}

bool LocalPtyTransport::write(QByteArrayView data) {
    return m_channel ? m_channel->write(data) : false;
}

void LocalPtyTransport::resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx) {
    if (m_channel) {
        m_channel->resize(cols, rows, widthPx, heightPx);
    }
}

pid_t LocalPtyTransport::foregroundPid() const {
    return m_channel ? m_channel->foregroundPid() : -1;
}

bool LocalPtyTransport::hasForegroundProcess() const {
    return m_channel ? m_channel->hasForegroundProcess() : false;
}

bool LocalPtyTransport::isPasswordPrompt() const {
    return m_channel ? m_channel->isPasswordPrompt() : false;
}

void LocalPtyTransport::close() {
    if (m_channel) {
        m_channel->close();
    }
}

void LocalPtyTransport::setDataCallback(DataCallback callback) {
    if (m_channel) {
        m_channel->setDataCallback(std::move(callback));
    }
}

void LocalPtyTransport::setExitCallback(ExitCallback callback) {
    if (m_channel) {
        m_channel->setExitCallback(std::move(callback));
    }
}

pid_t LocalPtyTransport::shellPid() const {
    return m_channel ? m_channel->shellPid() : -1;
}

bool LocalPtyTransport::isOpen() const {
    return m_channel ? m_channel->isOpen() : false;
}

} // namespace khostty::vt

#include "pty_manager.moc"
