#pragma once

#include <QString>
#include <QUrl>
#include <QVector>

#include <cstdint>
#include <ghostty/vt.h>

namespace khostty::vt {

struct UrlMatch {
    QString url;
    uint16_t startCol = 0;
    uint32_t startRow = 0;
    uint16_t endCol = 0;
    uint32_t endRow = 0;
};

/**
 * URL detection & safety validation for libghostty-vt terminals.
 *
 * All methods taking a GhosttyTerminal require the caller to hold exclusive
 * access to the terminal (i.e. TerminalSession::m_terminalMutex).
 */
class UrlScanner {
public:
    /**
     * Strict external URL scheme allowlist: only {http, https, mailto}.
     * Rejects file://, javascript:, data:, relative paths, empty URLs, etc.
     */
    [[nodiscard]] static bool isAllowedExternalUrl(const QUrl& url);

    /**
     * Return the OSC 8 hyperlink URI at the given viewport cell, or empty string.
     */
    [[nodiscard]] static QString hyperlinkAt(GhosttyTerminal terminal,
                                             uint16_t col,
                                             uint32_t viewportRow);

    /**
     * Return the URL at the given viewport cell, checking OSC 8 hyperlinks first
     * and falling back to plain-text URL scanning across soft-wrapped rows.
     */
    [[nodiscard]] static QString urlAt(GhosttyTerminal terminal,
                                       uint16_t col,
                                       uint32_t viewportRow);

    /**
     * Scan the entire visible viewport for plain-text URLs across soft-wrapped rows.
     */
    [[nodiscard]] static QVector<UrlMatch> scanViewport(GhosttyTerminal terminal);
};

} // namespace khostty::vt
