#include "vt/url_scanner.h"

#include <QRegularExpression>

#include <array>
#include <vector>

namespace khostty::vt {

namespace {

struct CellPos {
    uint16_t col = 0;
    uint32_t row = 0;
};

bool isRowWrapped(GhosttyTerminal terminal, uint32_t viewportRow) {
    GhosttyGridRef ref{};
    GhosttyPoint pt{};
    pt.tag = GHOSTTY_POINT_TAG_VIEWPORT;
    pt.value.coordinate.x = 0;
    pt.value.coordinate.y = viewportRow;
    if (ghostty_terminal_grid_ref(terminal, pt, &ref) != GHOSTTY_SUCCESS) {
        return false;
    }
    GhosttyRow row = 0;
    if (ghostty_grid_ref_row(&ref, &row) != GHOSTTY_SUCCESS) {
        return false;
    }
    bool wrapped = false;
    if (ghostty_row_get(row, GHOSTTY_ROW_DATA_WRAP, &wrapped) != GHOSTTY_SUCCESS) {
        return false;
    }
    return wrapped;
}

QString readCellText(const GhosttyGridRef& ref) {
    GhosttyCell cell = 0;
    if (ghostty_grid_ref_cell(&ref, &cell) != GHOSTTY_SUCCESS) {
        return QStringLiteral(" ");
    }
    GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
    ghostty_cell_get(cell, GHOSTTY_CELL_DATA_WIDE, &wide);
    if (wide == GHOSTTY_CELL_WIDE_SPACER_TAIL || wide == GHOSTTY_CELL_WIDE_SPACER_HEAD) {
        return {};
    }

    uint32_t codepoint = 0;
    ghostty_cell_get(cell, GHOSTTY_CELL_DATA_CODEPOINT, &codepoint);
    if (codepoint == 0) {
        return QStringLiteral(" ");
    }

    std::array<uint32_t, 16> stackBuf{};
    size_t len = 0;
    GhosttyResult r = ghostty_grid_ref_graphemes(&ref, stackBuf.data(), stackBuf.size(), &len);
    if (r == GHOSTTY_SUCCESS && len > 0) {
        return QString::fromUcs4(reinterpret_cast<const char32_t*>(stackBuf.data()),
                                 static_cast<qsizetype>(len));
    }
    if (r == GHOSTTY_OUT_OF_SPACE && len > 0) {
        std::vector<uint32_t> heapBuf(len);
        if (ghostty_grid_ref_graphemes(&ref, heapBuf.data(), heapBuf.size(), &len) == GHOSTTY_SUCCESS) {
            return QString::fromUcs4(reinterpret_cast<const char32_t*>(heapBuf.data()),
                                     static_cast<qsizetype>(len));
        }
    }
    const char32_t cp = static_cast<char32_t>(codepoint);
    return QString::fromUcs4(&cp, 1);
}

struct LogicalLine {
    QString text;
    std::vector<CellPos> charToCell;
};

LogicalLine extractLogicalLine(GhosttyTerminal terminal,
                               uint16_t cols,
                               uint32_t startRow,
                               uint32_t endRowInclusive) {
    LogicalLine line;
    line.charToCell.reserve(static_cast<size_t>(endRowInclusive - startRow + 1) * cols);

    for (uint32_t r = startRow; r <= endRowInclusive; ++r) {
        for (uint16_t c = 0; c < cols; ++c) {
            GhosttyGridRef ref{};
            GhosttyPoint pt{};
            pt.tag = GHOSTTY_POINT_TAG_VIEWPORT;
            pt.value.coordinate.x = c;
            pt.value.coordinate.y = r;
            if (ghostty_terminal_grid_ref(terminal, pt, &ref) != GHOSTTY_SUCCESS) {
                continue;
            }
            const QString cellText = readCellText(ref);
            if (cellText.isEmpty()) {
                continue;
            }
            line.text.append(cellText);
            for (qsizetype i = 0; i < cellText.size(); ++i) {
                line.charToCell.push_back(CellPos{c, r});
            }
        }
    }
    return line;
}

qsizetype trimUrlEnd(QStringView text, qsizetype start, qsizetype end) {
    int openParens = 0;
    int closeParens = 0;
    for (qsizetype i = start; i < end; ++i) {
        const QChar ch = text[i];
        if (ch == QLatin1Char('(')) {
            ++openParens;
        } else if (ch == QLatin1Char(')')) {
            ++closeParens;
        }
    }

    while (end > start) {
        const QChar ch = text[end - 1];
        if (ch == QLatin1Char('.') || ch == QLatin1Char(',') ||
            ch == QLatin1Char(';') || ch == QLatin1Char(':') ||
            ch == QLatin1Char('!') || ch == QLatin1Char('?') ||
            ch == QLatin1Char('\'') || ch == QLatin1Char('"')) {
            --end;
            continue;
        }
        if (ch == QLatin1Char(')') && closeParens > openParens) {
            --closeParens;
            --end;
            continue;
        }
        break;
    }
    return end;
}

const QRegularExpression& urlRegex() {
    static const QRegularExpression re(
        QStringLiteral(R"((?:https?://|mailto:)[^\s<>"'`{}\\|^\[\]]+)"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

} // namespace

bool UrlScanner::isAllowedExternalUrl(const QUrl& url) {
    if (!url.isValid() || url.isEmpty() || url.isRelative()) {
        return false;
    }
    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https")) {
        return !url.host().isEmpty();
    }
    if (scheme == QLatin1String("mailto")) {
        return !url.path().isEmpty();
    }
    return false;
}

QString UrlScanner::hyperlinkAt(GhosttyTerminal terminal,
                                uint16_t col,
                                uint32_t viewportRow) {
    if (!terminal) {
        return {};
    }

    GhosttyGridRef ref{};
    GhosttyPoint pt{};
    pt.tag = GHOSTTY_POINT_TAG_VIEWPORT;
    pt.value.coordinate.x = col;
    pt.value.coordinate.y = viewportRow;
    if (ghostty_terminal_grid_ref(terminal, pt, &ref) != GHOSTTY_SUCCESS) {
        return {};
    }

    std::array<uint8_t, 512> stackBuf{};
    size_t len = 0;
    GhosttyResult r = ghostty_grid_ref_hyperlink_uri(&ref, stackBuf.data(), stackBuf.size(), &len);
    if (r == GHOSTTY_SUCCESS) {
        if (len == 0) {
            return {};
        }
        return QString::fromUtf8(reinterpret_cast<const char*>(stackBuf.data()),
                                 static_cast<qsizetype>(len));
    }
    if (r == GHOSTTY_OUT_OF_SPACE && len > 0) {
        std::vector<uint8_t> heapBuf(len);
        if (ghostty_grid_ref_hyperlink_uri(&ref, heapBuf.data(), heapBuf.size(), &len) == GHOSTTY_SUCCESS && len > 0) {
            return QString::fromUtf8(reinterpret_cast<const char*>(heapBuf.data()),
                                     static_cast<qsizetype>(len));
        }
    }
    return {};
}

QString UrlScanner::urlAt(GhosttyTerminal terminal,
                          uint16_t col,
                          uint32_t viewportRow) {
    if (!terminal) {
        return {};
    }

    // Check OSC 8 hyperlink first.
    const QString osc8 = hyperlinkAt(terminal, col, viewportRow);
    if (!osc8.isEmpty()) {
        return osc8;
    }

    uint16_t cols = 0;
    uint16_t rows = 0;
    if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_COLS, &cols) != GHOSTTY_SUCCESS ||
        ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_ROWS, &rows) != GHOSTTY_SUCCESS ||
        cols == 0 || rows == 0 || viewportRow >= rows || col >= cols) {
        return {};
    }

    // Expand backward & forward across soft-wrapped rows.
    uint32_t startRow = viewportRow;
    while (startRow > 0 && isRowWrapped(terminal, startRow - 1)) {
        --startRow;
    }
    uint32_t endRow = viewportRow;
    while (endRow + 1 < rows && isRowWrapped(terminal, endRow)) {
        ++endRow;
    }

    const LogicalLine line = extractLogicalLine(terminal, cols, startRow, endRow);
    if (line.text.isEmpty()) {
        return {};
    }

    // Find the character range covered by (col, viewportRow).
    auto it = urlRegex().globalMatch(line.text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        const qsizetype mStart = m.capturedStart();
        const qsizetype mEnd = trimUrlEnd(line.text, mStart, m.capturedEnd());
        if (mEnd <= mStart) {
            continue;
        }
        for (qsizetype i = mStart; i < mEnd && static_cast<size_t>(i) < line.charToCell.size(); ++i) {
            const CellPos& pos = line.charToCell[static_cast<size_t>(i)];
            if (pos.row == viewportRow && pos.col == col) {
                return line.text.mid(mStart, mEnd - mStart);
            }
        }
    }

    return {};
}

QVector<UrlMatch> UrlScanner::scanViewport(GhosttyTerminal terminal) {
    QVector<UrlMatch> results;
    if (!terminal) {
        return results;
    }

    uint16_t cols = 0;
    uint16_t rows = 0;
    if (ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_COLS, &cols) != GHOSTTY_SUCCESS ||
        ghostty_terminal_get(terminal, GHOSTTY_TERMINAL_DATA_ROWS, &rows) != GHOSTTY_SUCCESS ||
        cols == 0 || rows == 0) {
        return results;
    }

    uint32_t r = 0;
    while (r < rows) {
        const uint32_t startRow = r;
        uint32_t endRow = r;
        while (endRow + 1 < rows && isRowWrapped(terminal, endRow)) {
            ++endRow;
        }

        const LogicalLine line = extractLogicalLine(terminal, cols, startRow, endRow);
        auto it = urlRegex().globalMatch(line.text);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const qsizetype mStart = m.capturedStart();
            const qsizetype mEnd = trimUrlEnd(line.text, mStart, m.capturedEnd());
            if (mEnd <= mStart ||
                static_cast<size_t>(mEnd - 1) >= line.charToCell.size()) {
                continue;
            }
            const CellPos& first = line.charToCell[static_cast<size_t>(mStart)];
            const CellPos& last = line.charToCell[static_cast<size_t>(mEnd - 1)];
            results.push_back(UrlMatch{
                line.text.mid(mStart, mEnd - mStart),
                first.col,
                first.row,
                last.col,
                last.row,
            });
        }

        r = endRow + 1;
    }

    return results;
}

} // namespace khostty::vt
