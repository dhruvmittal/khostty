#pragma once

#include "vt/transport.h"

#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QThread>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <sys/types.h>

namespace khostty::vt {

class PtyChannel;
class PtyWorker;

/**
 * Process-wide PTY I/O manager running a single dedicated QThread with Qt's
 * native epoll event loop.
 *
 * All QSocketNotifier instances for PTY master FDs and pidfds live on this
 * thread. Child process exit is detected via pidfd_open + waitid(P_PIDFD, ...)
 * without installing any global SIGCHLD handler.
 */
class PtyManager {
public:
    static constexpr size_t kMaxWriteQueueBytes = 16u * 1024u * 1024u;

    static PtyManager& instance();

    PtyManager();
    ~PtyManager();

    PtyManager(const PtyManager&) = delete;
    PtyManager& operator=(const PtyManager&) = delete;

    /**
     * Spawn a new local PTY transport managed by this manager's I/O thread.
     *
     * @param program Executable path (empty defaults to $SHELL, passwd entry, or /bin/sh)
     * @param args Additional arguments (argv[0] is automatically set from program)
     * @param workingDirectory Initial working directory (empty inherits current)
     * @param env Base environment (empty inherits current); launcher vars are stripped
     *            and TERM=xterm-256color, COLORTERM=truecolor are forced.
     */
    std::unique_ptr<ITerminalTransport> spawnLocalPty(
        const QString& program = {},
        const QStringList& args = {},
        const QString& workingDirectory = {},
        const QProcessEnvironment& env = {},
        uint16_t cols = 80,
        uint16_t rows = 24,
        uint32_t widthPx = 0,
        uint32_t heightPx = 0);

    /**
     * Explicitly stop and join the I/O thread (also called by destructor).
     */
    void shutdown();

private:
    friend class LocalPtyTransport;

    void ensureStarted();

    std::mutex m_mutex;
    std::unique_ptr<QThread> m_thread;
    PtyWorker* m_worker = nullptr;
    bool m_shutdown = false;
};

/**
 * Local pseudo-terminal implementation of ITerminalTransport.
 */
class LocalPtyTransport final : public ITerminalTransport {
public:
    explicit LocalPtyTransport(std::shared_ptr<PtyChannel> channel);
    ~LocalPtyTransport() override;

    LocalPtyTransport(const LocalPtyTransport&) = delete;
    LocalPtyTransport& operator=(const LocalPtyTransport&) = delete;

    bool write(QByteArrayView data) override;
    void resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx) override;
    [[nodiscard]] pid_t foregroundPid() const override;
    [[nodiscard]] bool hasForegroundProcess() const override;
    [[nodiscard]] bool isPasswordPrompt() const override;
    void close() override;
    void setDataCallback(DataCallback callback) override;
    void setExitCallback(ExitCallback callback) override;

    [[nodiscard]] pid_t shellPid() const;
    [[nodiscard]] bool isOpen() const;

private:
    std::shared_ptr<PtyChannel> m_channel;
};

} // namespace khostty::vt
