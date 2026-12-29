#pragma once

#include <QByteArrayView>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <sys/types.h>

namespace khostty::vt {

/**
 * Abstract byte-stream transport for TerminalSession.
 *
 * Implementations encapsulate the underlying session endpoint (local PTY today,
 * SSH channels or in-memory test harnesses tomorrow).
 *
 * Threading contract:
 *  - DataCallback and ExitCallback may be invoked from a dedicated I/O thread.
 *  - write(), resize(), close(), foregroundPid(), hasForegroundProcess(), and
 *    isPasswordPrompt() must be safe to call from the UI or render threads.
 */
class ITerminalTransport {
public:
    using DataCallback = std::function<void(QByteArrayView data)>;
    using ExitCallback = std::function<void(int exitCode)>;

    virtual ~ITerminalTransport() = default;

    /**
     * Queue bytes to be sent to the remote/child endpoint.
     * Returns false if the transport is closed or its bounded write queue is full.
     */
    virtual bool write(QByteArrayView data) = 0;

    /**
     * Notify the endpoint of a terminal size change in cells and physical pixels.
     */
    virtual void resize(uint16_t cols, uint16_t rows, uint32_t widthPx, uint32_t heightPx) = 0;

    /**
     * Return the foreground process group leader PID, or -1 if unavailable.
     */
    [[nodiscard]] virtual pid_t foregroundPid() const = 0;

    /**
     * Return true if a foreground process other than the login shell is active.
     */
    [[nodiscard]] virtual bool hasForegroundProcess() const = 0;

    /**
     * Return true if the endpoint line discipline looks like a password prompt
     * (canonical mode enabled, local echo disabled).
     */
    [[nodiscard]] virtual bool isPasswordPrompt() const = 0;

    /**
     * Close the transport and release underlying resources (sending SIGHUP to
     * the foreground/session process group for local PTYs).
     */
    virtual void close() = 0;

    /**
     * Install or clear the callback invoked when incoming bytes arrive.
     */
    virtual void setDataCallback(DataCallback callback) = 0;

    /**
     * Install or clear the callback invoked when the remote/child exits.
     */
    virtual void setExitCallback(ExitCallback callback) = 0;
};

} // namespace khostty::vt
