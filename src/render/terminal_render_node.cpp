#include "render/terminal_render_node.h"
#include "render/window_rhi_context.h"

#include <QMutexLocker>
#include <QVarLengthArray>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ghostty/vt/render.h>
#include <ghostty/vt/sgr.h>
#include <ghostty/vt/style.h>
#include <ghostty/vt/unicode.h>
#include <rhi/qrhi.h>

namespace khostty::render {

namespace {

inline QColor toQColor(const GhosttyColorRgb& c) {
    return QColor(c.r, c.g, c.b);
}

inline uint64_t packRunKey(const QColor& fg,
                           const QColor& bg,
                           uint16_t styleFlags,
                           bool selected,
                           bool searchHit,
                           bool cursorCell) {
    uint64_t h = 14695981039346656037ULL;
    const auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(fg.rgba());
    mix(bg.rgba());
    mix(styleFlags);
    mix((selected ? 1u : 0u) | (searchHit ? 2u : 0u) | (cursorCell ? 4u : 0u));
    return h;
}

inline khostty::font::FontStyle fontStyleFromFlags(uint16_t flags) {
    const bool bold = (flags & GHOSTTY_STYLE_FLAG_BOLD) != 0;
    const bool italic = (flags & GHOSTTY_STYLE_FLAG_ITALIC) != 0;
    if (bold && italic) return khostty::font::FontStyle::BoldItalic;
    if (bold) return khostty::font::FontStyle::Bold;
    if (italic) return khostty::font::FontStyle::Italic;
    return khostty::font::FontStyle::Regular;
}

inline BgInstance makeRect(float x, float y, float w, float h, const QColor& color, float alpha, int mode = BgModeSolid, float paramY = 1.0f, float cellW = 9.0f) {
    BgInstance inst{};
    inst.rect[0] = x;
    inst.rect[1] = y;
    inst.rect[2] = w;
    inst.rect[3] = h;
    colorToArray(color, inst.color, alpha);
    inst.params[0] = static_cast<float>(mode);
    inst.params[1] = paramY;
    inst.params[2] = cellW;
    inst.params[3] = 1.0f;
    return inst;
}

inline bool paletteEquals(const RenderPalette& a, const RenderPalette& b) noexcept {
    return a.defaultFg == b.defaultFg &&
           a.defaultBg == b.defaultBg &&
           a.cursorColor == b.cursorColor &&
           a.selectionBg == b.selectionBg &&
           a.searchMatchBg == b.searchMatchBg &&
           a.searchSelectedBg == b.searchSelectedBg &&
           std::fabs(a.backgroundOpacity - b.backgroundOpacity) < 1e-5f &&
           std::fabs(a.minContrast - b.minContrast) < 1e-5f;
}

inline bool preeditEquals(const PreeditOverlay& a, const PreeditOverlay& b) noexcept {
    return a.visible == b.visible &&
           a.cursorPos == b.cursorPos &&
           a.text == b.text;
}

inline bool searchMatchesEqual(
    const std::vector<khostty::vt::RenderSnapshotMeta::SearchViewportMatch>& a,
    const std::vector<khostty::vt::RenderSnapshotMeta::SearchViewportMatch>& b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].startX != b[i].startX || a[i].startY != b[i].startY ||
            a[i].endX != b[i].endX || a[i].endY != b[i].endY ||
            a[i].selected != b[i].selected) {
            return false;
        }
    }
    return true;
}

inline uint64_t hashRowSearchMatches(
    const std::vector<khostty::vt::RenderSnapshotMeta::SearchViewportMatch>& matches) noexcept {
    if (matches.empty()) {
        return 0;
    }
    uint64_t h = 14695981039346656037ULL;
    const auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    for (const auto& m : matches) {
        mix(m.startX);
        mix(m.startY);
        mix(m.endX);
        mix(m.endY);
        mix(m.selected ? 1u : 0u);
    }
    return (h == 0) ? 1 : h;
}

} // namespace

TerminalRenderNode::TerminalRenderNode(QQuickWindow* window, WindowRhiContext* ctx)
    : m_window(window)
    , m_ctx(ctx) {
    ghostty_render_state_row_iterator_new(nullptr, &m_rowIter);
    ghostty_render_state_row_cells_new(nullptr, &m_rowCells);
}

TerminalRenderNode::~TerminalRenderNode() {
    releaseResources();
    if (m_rowCells) {
        ghostty_render_state_row_cells_free(m_rowCells);
        m_rowCells = nullptr;
    }
    if (m_rowIter) {
        ghostty_render_state_row_iterator_free(m_rowIter);
        m_rowIter = nullptr;
    }
}

void TerminalRenderNode::setSession(std::shared_ptr<khostty::vt::TerminalSession> session) {
    if (m_session == session) {
        return;
    }
    m_session = std::move(session);
    m_fullRebuildRequired = true;
    m_hasValidCache = false;
    m_fullUploadDirty = true;
    m_instancesDirty = true;
}

void TerminalRenderNode::setBounds(const QRectF& logicalRect, double dpr) {
    if (m_logicalRect != logicalRect || std::fabs(m_dpr - dpr) > 1e-4) {
        m_logicalRect = logicalRect;
        m_dpr = std::max(0.5, dpr);
        m_fullRebuildRequired = true;
        m_instancesDirty = true;
    }
}

void TerminalRenderNode::setPalette(const RenderPalette& palette) {
    if (paletteEquals(m_palette, palette)) {
        return;
    }
    m_palette = palette;
    m_fullRebuildRequired = true;
    m_instancesDirty = true;
}

void TerminalRenderNode::setPreedit(const PreeditOverlay& preedit) {
    if (preeditEquals(m_preedit, preedit)) {
        return;
    }
    m_preedit = preedit;
    m_fullRebuildRequired = true;
    m_instancesDirty = true;
}

void TerminalRenderNode::setCursorBlinkVisible(bool visible) {
    m_cursorBlinkVisible = visible;
}

void TerminalRenderNode::setItemFocused(bool focused) {
    if (m_itemFocused != focused) {
        m_itemFocused = focused;
        m_fullRebuildRequired = true;
        m_instancesDirty = true;
    }
}

QPointF TerminalRenderNode::snapOriginDeltaPx(const QPointF& sceneOriginLogical, double dpr) noexcept {
    const double sx = sceneOriginLogical.x() * dpr;
    const double sy = sceneOriginLogical.y() * dpr;
    return QPointF(std::round(sx) - sx, std::round(sy) - sy);
}

QSGRenderNode::StateFlags TerminalRenderNode::changedStates() const {
    return ScissorState | BlendState | ViewportState;
}

QSGRenderNode::RenderingFlags TerminalRenderNode::flags() const {
    // Never claim OpaqueRendering when background or item opacity < 1.
    // Pipelines disable depth testing so composite strictly in QML painter order.
    return BoundedRectRendering | NoExternalRendering;
}

QRectF TerminalRenderNode::rect() const {
    return m_logicalRect;
}

void TerminalRenderNode::syncBlinkOnly() {
    if (!m_ctx) {
        return;
    }
    const bool atlasChanged = (m_ctx->gpuAtlasGeneration() != m_cachedAtlasGeneration);
    if (!m_session || !m_hasValidCache || m_fullRebuildRequired || atlasChanged) {
        syncFromSession();
        return;
    }
    applyCursorBlinkPatch(m_cursorBlinkVisible);
}

void TerminalRenderNode::applyCursorBlinkPatch(bool visible) {
    if (!m_hasValidCache) {
        return;
    }
    if (!m_cursorBlinks || m_cursorBgIndex == kNoCursorIndex || m_cursorBgIndex >= m_bgInstances.size()) {
        m_appliedCursorBlinkVisible = visible;
        return;
    }
    if (m_appliedCursorBlinkVisible == visible) {
        return;
    }

    m_bgInstances[m_cursorBgIndex] = visible ? m_cursorBgOn : m_cursorBgOff;
    for (const CursorTextPatch& patch : m_cursorTextPatches) {
        if (patch.instanceIndex >= m_textInstances.size()) {
            continue;
        }
        TextInstance& inst = m_textInstances[patch.instanceIndex];
        const float* fg = visible ? patch.fgOn : patch.fgOff;
        const float* bg = visible ? patch.bgOn : patch.bgOff;
        std::memcpy(inst.fgColor, fg, sizeof(inst.fgColor));
        std::memcpy(inst.bgColor, bg, sizeof(inst.bgColor));
    }

    m_appliedCursorBlinkVisible = visible;
    m_bgPatchDirty = true;
    if (!m_cursorTextPatches.empty()) {
        m_textPatchDirty = true;
    }
    m_instancesDirty = true;
    ++m_blinkPatchCount;
}

void TerminalRenderNode::syncFromSession() {
    if (!m_ctx) {
        return;
    }

    if (!m_session) {
        m_bgInstances.clear();
        m_textInstances.clear();
        m_cursorTextPatches.clear();
        m_cursorBgIndex = kNoCursorIndex;
        m_cursorShouldBlink = false;
        m_cursorBlinks = false;
        m_hasValidCache = false;
        m_fullRebuildRequired = false;
        const float fullW = static_cast<float>(std::ceil(m_logicalRect.width() * m_dpr));
        const float fullH = static_cast<float>(std::ceil(m_logicalRect.height() * m_dpr));
        m_bgInstances.push_back(makeRect(0.0f, 0.0f, fullW, fullH, m_palette.defaultBg, m_palette.backgroundOpacity));
        m_fullUploadDirty = true;
        m_instancesDirty = true;
        return;
    }

    m_session->syncRenderState([this](GhosttyRenderState rs, const khostty::vt::RenderSnapshotMeta& meta) {
        buildInstancesFromRenderState(rs, meta);
    });
    m_ctx->notifyIfAtlasReset();
}

void TerminalRenderNode::buildInstancesFromRenderState(GhosttyRenderState rs,
                                                       const khostty::vt::RenderSnapshotMeta& meta) {
    // Read dirty flag before clearing or rebuilding.
    GhosttyRenderStateDirty dirtyState = GHOSTTY_RENDER_STATE_DIRTY_FULL;
    if (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_DIRTY, &dirtyState) != GHOSTTY_SUCCESS) {
        dirtyState = GHOSTTY_RENDER_STATE_DIRTY_FULL;
    }

    uint16_t rsCols = meta.cols;
    uint16_t rsRows = meta.rows;
    ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_COLS, &rsCols);
    ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_ROWS, &rsRows);

    // Read terminal colors.
    GhosttyRenderStateColors colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
    const bool hasColors = (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors) == GHOSTTY_SUCCESS);
    const QColor defaultFg = hasColors ? toQColor(colors.foreground) : m_palette.defaultFg;
    const QColor defaultBg = hasColors ? toQColor(colors.background) : m_palette.defaultBg;
    const QColor cursorColor = (hasColors && colors.cursor_has_value) ? toQColor(colors.cursor) : m_palette.cursorColor;
    const float bgAlpha = std::clamp(m_palette.backgroundOpacity, 0.0f, 1.0f);

    // Read cursor state (report visibility && blinking regardless of fast/full path).
    GhosttyRenderStateCursor cursor = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
    const bool hasCursor = (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor) == GHOSTTY_SUCCESS);
    m_cursorShouldBlink = hasCursor && cursor.visible && cursor.blinking;
    const bool cursorInViewport = hasCursor && cursor.viewport_has_value && cursor.visible;
    const int cursorX = cursorInViewport ? static_cast<int>(cursor.viewport_x) : -1;
    const int cursorY = cursorInViewport ? static_cast<int>(cursor.viewport_y) : -1;
    const bool drawSolidCursor = cursorInViewport && m_itemFocused && (!cursor.blinking || m_cursorBlinkVisible);
    const bool drawHollowCursor = cursorInViewport && !m_itemFocused;

    // Lock order: m_renderStateMutex (held by caller) -> m_fontMutex (never reverse).
    QMutexLocker fontLock(&m_ctx->fontMutex());
    auto& fe = m_ctx->fontEngine();
    const auto& metrics = fe.metrics();
    const float cellW = static_cast<float>(std::max(1, metrics.cellWidthPx));
    const float cellH = static_cast<float>(std::max(1, metrics.cellHeightPx));
    const uint64_t atlasGen = m_ctx->gpuAtlasGeneration();
    const uint64_t atlasResetCount = fe.atlas().resetCount();

    const bool cursorGeomMatch =
        (cursorInViewport == m_cachedCursorInViewport) &&
        (cursorX == m_cachedCursorX) &&
        (cursorY == m_cachedCursorY) &&
        (cursor.visual_style == m_cachedCursorStyle) &&
        (cursor.blinking == m_cachedCursorBlinking) &&
        (cursor.wide_tail == m_cachedCursorWideTail) &&
        (m_itemFocused == m_cachedCursorFocused);
    const bool colorsMatch =
        (hasColors == m_cachedHasColors) &&
        (defaultFg == m_cachedDefaultFg) &&
        (defaultBg == m_cachedDefaultBg) &&
        (cursorColor == m_cachedCursorColor) &&
        (!hasColors || std::memcmp(colors.palette, m_cachedPalette256.data(), sizeof(colors.palette)) == 0);
    const bool metricsMatch =
        (cellW == m_cachedCellW) &&
        (cellH == m_cachedCellH) &&
        (atlasGen == m_cachedAtlasGeneration) &&
        (atlasResetCount == m_cachedAtlasResetCount);
    const bool dimsMatch =
        (rsCols == m_cachedCols) &&
        (rsRows == m_cachedRowsCount) &&
        (m_cachedRows.size() == rsRows);
    const bool searchMatch = searchMatchesEqual(meta.searchViewportMatches, m_cachedSearchMatches);

    const bool fullRebuild = !m_hasValidCache || m_fullRebuildRequired ||
                             dirtyState == GHOSTTY_RENDER_STATE_DIRTY_FULL ||
                             !dimsMatch || !colorsMatch || !metricsMatch;

    // Blink-only fast path: zero row iteration, zero HarfBuzz shaping!
    if (!fullRebuild &&
        (meta.renderHeld || dirtyState == GHOSTTY_RENDER_STATE_DIRTY_FALSE) &&
        cursorGeomMatch && searchMatch) {
        fontLock.unlock();
        applyCursorBlinkPatch(m_cursorBlinkVisible);
        return;
    }

    const float fullW = static_cast<float>(std::ceil(m_logicalRect.width() * m_dpr));
    const float fullH = static_cast<float>(std::ceil(m_logicalRect.height() * m_dpr));

    if (cursorInViewport) {
        m_cursorRectLogical = QRectF(
            static_cast<double>(cursorX) * cellW / m_dpr,
            static_cast<double>(cursorY) * cellH / m_dpr,
            static_cast<double>(cellW) / m_dpr,
            static_cast<double>(cellH) / m_dpr);
    }

    if (!m_rowIter || !m_rowCells) {
        return;
    }

    if (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_ROW_ITERATOR, &m_rowIter) != GHOSTTY_SUCCESS) {
        return;
    }

    const size_t rowCount = rsRows;
    m_cachedRows.resize(rowCount);
    m_scratchRowDirty.assign(rowCount, fullRebuild ? 1u : 0u);

    // Bucket active search highlights by viewport row (O(rows + matches)).
    if (m_scratchSearchByRow.size() < rowCount) {
        m_scratchSearchByRow.resize(rowCount);
    }
    for (size_t r = 0; r < rowCount; ++r) {
        m_scratchSearchByRow[r].clear();
    }
    if (rowCount > 0) {
        for (const auto& m : meta.searchViewportMatches) {
            if (m.startY >= rowCount) {
                continue;
            }
            const size_t yStart = static_cast<size_t>(m.startY);
            const size_t yEnd = std::min<size_t>(static_cast<size_t>(m.endY), rowCount - 1);
            for (size_t ry = yStart; ry <= yEnd; ++ry) {
                m_scratchSearchByRow[ry].push_back(m);
            }
        }
    }

    // Invalidate old and new cursor rows whenever cursor geometry/style/focus changed.
    if (!fullRebuild && !cursorGeomMatch) {
        if (m_cachedCursorInViewport && m_cachedCursorY >= 0 && static_cast<size_t>(m_cachedCursorY) < rowCount) {
            m_scratchRowDirty[static_cast<size_t>(m_cachedCursorY)] = 1;
        }
        if (cursorInViewport && cursorY >= 0 && static_cast<size_t>(cursorY) < rowCount) {
            m_scratchRowDirty[static_cast<size_t>(cursorY)] = 1;
        }
    }

    const bool hasBlockCursorSlot =
        cursorInViewport && m_itemFocused && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK;
    float blockCursorFgOn[4]{};
    float blockCursorBgOn[4]{};
    colorToArray(defaultBg, blockCursorFgOn);
    colorToArray(cursorColor, blockCursorBgOn, 1.0f);

    uint64_t rebuiltRowsThisFrame = 0;
    uint16_t rowIdx = 0;
    while (ghostty_render_state_row_iterator_next(m_rowIter)) {
        int32_t viewportY = rowIdx;
        ghostty_render_state_row_get(m_rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_VIEWPORT_Y, &viewportY);
        const int y = (viewportY >= 0) ? viewportY : static_cast<int>(rowIdx);
        ++rowIdx;
        if (y < 0 || static_cast<size_t>(y) >= rowCount) {
            continue;
        }
        const size_t ry = static_cast<size_t>(y);
        CachedRow& cached = m_cachedRows[ry];

        bool rowVtDirty = false;
        if (!fullRebuild) {
            ghostty_render_state_row_get(m_rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_DIRTY, &rowVtDirty);
        }

        // Selection range on this row (compare against cached row state).
        GhosttyRenderStateRowSelection rowSel = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
        const bool hasRowSel = (ghostty_render_state_row_get(m_rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &rowSel) == GHOSTTY_SUCCESS);
        const uint16_t selStart = hasRowSel ? rowSel.start_x : 0;
        const uint16_t selEnd = hasRowSel ? rowSel.end_x : 0;
        const bool selChanged = (hasRowSel != cached.hasSelection) ||
                                (hasRowSel && (selStart != cached.selStartX || selEnd != cached.selEndX));

        const auto& rowSearchMatches = m_scratchSearchByRow[ry];
        const uint64_t searchHash = hashRowSearchMatches(rowSearchMatches);
        const bool searchRowChanged = (searchHash != cached.searchHash);

        const bool needRebuild = fullRebuild || !cached.valid ||
                                 m_scratchRowDirty[ry] != 0 || rowVtDirty ||
                                 selChanged || searchRowChanged;
        if (!needRebuild) {
            continue;
        }

        cached.bgInstances.clear();
        cached.textInstances.clear();
        cached.cursorBgLocalIndex = kNoCursorIndex;
        cached.cursorBgOn = {};
        cached.cursorBgOff = {};
        cached.cursorTextPatches.clear();
        cached.hasSelection = hasRowSel;
        cached.selStartX = selStart;
        cached.selEndX = selEnd;
        cached.searchHash = searchHash;
        cached.valid = true;

        if (ghostty_render_state_row_get(m_rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &m_rowCells) != GHOSTTY_SUCCESS) {
            continue;
        }

        m_scratchRowInputs.clear();
        m_scratchRowGlyphs.clear();

        uint16_t col = 0;
        while (ghostty_render_state_row_cells_next(m_rowCells)) {
            GhosttyCell rawCell = 0;
            ghostty_render_state_row_cells_get(m_rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_RAW, &rawCell);

            GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
            ghostty_cell_get(rawCell, GHOSTTY_CELL_DATA_WIDE, &wide);

            GhosttyStyle style{};
            bool hasStyling = false;
            ghostty_render_state_row_cells_get(m_rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_HAS_STYLING, &hasStyling);
            if (hasStyling) {
                ghostty_render_state_row_cells_get(m_rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_STYLE, &style);
            }

            GhosttyColorRgb fgRgb{};
            const bool hasFg = (ghostty_render_state_row_cells_get(m_rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_FG_COLOR, &fgRgb) == GHOSTTY_SUCCESS);
            GhosttyColorRgb bgRgb{};
            const bool hasBg = (ghostty_render_state_row_cells_get(m_rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_BG_COLOR, &bgRgb) == GHOSTTY_SUCCESS);

            QColor fg = hasFg ? toQColor(fgRgb) : defaultFg;
            QColor bg = hasBg ? toQColor(bgRgb) : defaultBg;
            float cellBgAlpha = hasBg ? 1.0f : bgAlpha;

            const bool inverse = (style.flags & GHOSTTY_STYLE_FLAG_INVERSE) != 0;
            const bool faint = (style.flags & GHOSTTY_STYLE_FLAG_FAINT) != 0;
            const bool invisible = (style.flags & GHOSTTY_STYLE_FLAG_INVISIBLE) != 0;
            const bool strike = (style.flags & GHOSTTY_STYLE_FLAG_STRIKETHROUGH) != 0;
            const bool overline = (style.flags & GHOSTTY_STYLE_FLAG_OVERLINE) != 0;
            const int underlineStyle = GHOSTTY_STYLE_UNDERLINE(style);

            if (inverse) {
                std::swap(fg, bg);
                cellBgAlpha = 1.0f;
            }
            if (faint) {
                fg.setAlphaF(fg.alphaF() * 0.65);
            }

            const bool selected = hasRowSel && col >= selStart && col <= selEnd;
            bool searchHit = false;
            bool searchSelected = false;
            for (const auto& m : rowSearchMatches) {
                const bool afterStart = (y > static_cast<int>(m.startY)) || (y == static_cast<int>(m.startY) && col >= m.startX);
                const bool beforeEnd = (y < static_cast<int>(m.endY)) || (y == static_cast<int>(m.endY) && col <= m.endX);
                if (afterStart && beforeEnd) {
                    searchHit = true;
                    searchSelected = searchSelected || m.selected;
                    break;
                }
            }

            // Always isolate a focused block cursor cell in its own run so blink toggles
            // only patch that cell's bg quad and glyph color without reshaping the row.
            const bool isBlockCursorSlot = (hasBlockCursorSlot && y == cursorY && col == cursorX);

            const float px = static_cast<float>(col) * cellW;
            const float py = static_cast<float>(y) * cellH;

            // Per-cell background / inverse / selection / search / block cursor
            if (hasBg || inverse) {
                cached.bgInstances.push_back(makeRect(px, py, cellW, cellH, bg, cellBgAlpha, BgModeSolid, 1.0f, cellW));
            }
            if (searchHit) {
                const QColor sc = searchSelected ? m_palette.searchSelectedBg : m_palette.searchMatchBg;
                cached.bgInstances.push_back(makeRect(px, py, cellW, cellH, sc, static_cast<float>(sc.alphaF()), BgModeSolid, 1.0f, cellW));
            }
            if (selected) {
                cached.bgInstances.push_back(makeRect(px, py, cellW, cellH, m_palette.selectionBg, static_cast<float>(m_palette.selectionBg.alphaF()), BgModeSolid, 1.0f, cellW));
            }
            if (isBlockCursorSlot) {
                cached.cursorBgLocalIndex = cached.bgInstances.size();
                cached.cursorBgOn = makeRect(px, py, cellW, cellH, cursorColor, 1.0f, BgModeSolid, 1.0f, cellW);
                cached.cursorBgOff = makeRect(px, py, 0.0f, 0.0f, cursorColor, 0.0f, BgModeSolid, 1.0f, cellW);
                cached.bgInstances.push_back(cached.cursorBgOff);
            }

            // Decorations (underline, strikethrough, overline)
            if (underlineStyle != GHOSTTY_SGR_UNDERLINE_NONE) {
                QColor ulColor = fg;
                if (style.underline_color.tag == GHOSTTY_STYLE_COLOR_RGB) {
                    ulColor = toQColor(style.underline_color.value.rgb);
                } else if (style.underline_color.tag == GHOSTTY_STYLE_COLOR_PALETTE && hasColors) {
                    ulColor = toQColor(colors.palette[style.underline_color.value.palette]);
                }
                const float ulY = py + static_cast<float>(metrics.underlinePosPx);
                const float ulT = static_cast<float>(std::max(1, metrics.underlineThicknessPx));
                switch (underlineStyle) {
                case GHOSTTY_SGR_UNDERLINE_SINGLE:
                    cached.bgInstances.push_back(makeRect(px, ulY, cellW, ulT, ulColor, 1.0f, BgModeSolid, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_DOUBLE:
                    cached.bgInstances.push_back(makeRect(px, std::max(py, ulY - ulT), cellW, ulT, ulColor, 1.0f, BgModeSolid, ulT, cellW));
                    cached.bgInstances.push_back(makeRect(px, std::min(py + cellH - ulT, ulY + ulT), cellW, ulT, ulColor, 1.0f, BgModeSolid, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_CURLY:
                    cached.bgInstances.push_back(makeRect(px, std::max(py, ulY - ulT * 1.5f), cellW, std::max(3.0f, ulT * 3.0f), ulColor, 1.0f, BgModeCurlyUnderline, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_DOTTED:
                    cached.bgInstances.push_back(makeRect(px, ulY, cellW, ulT, ulColor, 1.0f, BgModeDottedUnderline, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_DASHED:
                    cached.bgInstances.push_back(makeRect(px, ulY, cellW, ulT, ulColor, 1.0f, BgModeDashedUnderline, ulT, cellW));
                    break;
                default:
                    break;
                }
            }
            if (strike) {
                const float stY = py + static_cast<float>(metrics.strikePosPx);
                const float stT = static_cast<float>(std::max(1, metrics.strikeThicknessPx));
                cached.bgInstances.push_back(makeRect(px, stY, cellW, stT, fg, 1.0f, BgModeSolid, stT, cellW));
            }
            if (overline) {
                const float ovT = static_cast<float>(std::max(1, metrics.overlineThicknessPx));
                cached.bgInstances.push_back(makeRect(px, py + static_cast<float>(metrics.overlinePosPx), cellW, ovT, fg, 1.0f, BgModeSolid, ovT, cellW));
            }

            // Collect cell text for FontEngine shaping
            if (!invisible && wide != GHOSTTY_CELL_WIDE_SPACER_TAIL && wide != GHOSTTY_CELL_WIDE_SPACER_HEAD) {
                uint32_t cpBuf[16]{};
                GhosttyCodepointBuffer gBuf{cpBuf, 16};
                if (ghostty_render_state_row_cells_get(m_rowCells, GHOSTTY_RENDER_STATE_ROW_CELLS_DATA_GRAPHEMES_BUF, &gBuf) == GHOSTTY_SUCCESS && gBuf.len > 0) {
                    khostty::font::CellInput inp{};
                    inp.col = col;
                    inp.spanCells = (wide == GHOSTTY_CELL_WIDE_WIDE) ? 2 : 1;
                    inp.wide = wide;
                    inp.fontStyle = fontStyleFromFlags(style.flags);
                    inp.faint = faint;
                    inp.fgColor = fg;
                    inp.bgColor = QColor(bg.red(), bg.green(), bg.blue(), static_cast<int>(std::lround(cellBgAlpha * 255.0f)));
                    inp.runKey = packRunKey(inp.fgColor, inp.bgColor, style.flags, selected, searchHit, isBlockCursorSlot);
                    const size_t n = std::min<size_t>(gBuf.len, 16);
                    for (size_t k = 0; k < n; ++k) {
                        inp.codepoints.append(cpBuf[k]);
                    }
                    m_scratchRowInputs.push_back(std::move(inp));
                }
            }

            ++col;
        }

        if (!m_scratchRowInputs.empty()) {
            fe.shapeRow(y, m_scratchRowInputs, m_scratchRowGlyphs);
            for (const auto& sg : m_scratchRowGlyphs) {
                TextInstance inst{};
                inst.destRect[0] = sg.posX;
                inst.destRect[1] = sg.posY;
                inst.destRect[2] = sg.widthPx;
                inst.destRect[3] = sg.heightPx;
                inst.atlasRect[0] = static_cast<float>(sg.atlasX);
                inst.atlasRect[1] = static_cast<float>(sg.atlasY);
                inst.atlasRect[2] = static_cast<float>(sg.atlasW);
                inst.atlasRect[3] = static_cast<float>(sg.atlasH);
                colorToArray(sg.fgColor, inst.fgColor);
                colorToArray(sg.bgColor, inst.bgColor);
                inst.flags[0] = sg.isColor ? 1.0f : 0.0f;
                inst.flags[1] = 1.0f;

                if (hasBlockCursorSlot && y == cursorY && sg.cellCol == cursorX) {
                    CursorTextPatch patch{};
                    patch.instanceIndex = cached.textInstances.size();
                    std::memcpy(patch.fgOff, inst.fgColor, sizeof(patch.fgOff));
                    std::memcpy(patch.bgOff, inst.bgColor, sizeof(patch.bgOff));
                    std::memcpy(patch.fgOn, blockCursorFgOn, sizeof(patch.fgOn));
                    std::memcpy(patch.bgOn, blockCursorBgOn, sizeof(patch.bgOn));
                    cached.cursorTextPatches.push_back(patch);
                }
                cached.textInstances.push_back(inst);
            }
        }
        ++rebuiltRowsThisFrame;
    }

    // Flatten cached per-row instances into staging buffers (applying current blink phase).
    flattenCachedRows(fullW, fullH, cellW, cellH, defaultFg, defaultBg, cursorColor, bgAlpha,
                      cursorInViewport, cursorX, cursorY, cursor, drawSolidCursor, drawHollowCursor,
                      hasBlockCursorSlot, fe);

    // Mark global + per-row dirty state as consumed after a non-held frame.
    if (!meta.renderHeld) {
        ghostty_render_state_clean(rs);
    }

    m_cursorBlinks = cursorInViewport && m_itemFocused && cursor.blinking;
    m_appliedCursorBlinkVisible = m_cursorBlinkVisible;
    m_cachedCols = rsCols;
    m_cachedRowsCount = rsRows;
    m_cachedCursorInViewport = cursorInViewport;
    m_cachedCursorX = cursorX;
    m_cachedCursorY = cursorY;
    m_cachedCursorStyle = cursor.visual_style;
    m_cachedCursorBlinking = cursor.blinking;
    m_cachedCursorWideTail = cursor.wide_tail;
    m_cachedCursorFocused = m_itemFocused;
    m_cachedHasColors = hasColors;
    m_cachedDefaultFg = defaultFg;
    m_cachedDefaultBg = defaultBg;
    m_cachedCursorColor = cursorColor;
    if (hasColors) {
        std::memcpy(m_cachedPalette256.data(), colors.palette, sizeof(colors.palette));
    }
    m_cachedCellW = cellW;
    m_cachedCellH = cellH;
    m_cachedAtlasGeneration = atlasGen;
    m_cachedAtlasResetCount = atlasResetCount;
    m_cachedSearchMatches = meta.searchViewportMatches;

    m_hasValidCache = true;
    m_fullRebuildRequired = false;
    m_fullUploadDirty = true;
    m_bgPatchDirty = false;
    m_textPatchDirty = false;
    m_instancesDirty = true;
    m_rebuiltRowCount += rebuiltRowsThisFrame;
    if (fullRebuild) {
        ++m_fullRebuildCount;
    } else {
        ++m_partialRebuildCount;
    }
}

void TerminalRenderNode::flattenCachedRows(float fullW,
                                           float fullH,
                                           float cellW,
                                           float cellH,
                                           const QColor& defaultFg,
                                           const QColor& defaultBg,
                                           const QColor& cursorColor,
                                           float bgAlpha,
                                           bool cursorInViewport,
                                           int cursorX,
                                           int cursorY,
                                           const GhosttyRenderStateCursor& cursor,
                                           bool drawSolidCursor,
                                           bool drawHollowCursor,
                                           bool hasBlockCursorSlot,
                                           khostty::font::FontEngine& fe) {
    size_t totalBg = 1 + 4;
    size_t totalText = 0;
    for (const CachedRow& r : m_cachedRows) {
        totalBg += r.bgInstances.size();
        totalText += r.textInstances.size();
    }

    m_bgInstances.clear();
    m_textInstances.clear();
    if (m_bgInstances.capacity() < totalBg) {
        m_bgInstances.reserve(totalBg);
    }
    if (m_textInstances.capacity() < totalText) {
        m_textInstances.reserve(totalText);
    }

    m_cursorBgIndex = kNoCursorIndex;
    m_cursorBgOn = {};
    m_cursorBgOff = {};
    m_cursorTextPatches.clear();

    // Full-rect default background (covers fractional-DPR edge padding < cellW/cellH!).
    m_bgInstances.push_back(makeRect(0.0f, 0.0f, fullW, fullH, defaultBg, bgAlpha, BgModeSolid, 1.0f, cellW));

    for (size_t ry = 0; ry < m_cachedRows.size(); ++ry) {
        const CachedRow& r = m_cachedRows[ry];
        const size_t bgOff = m_bgInstances.size();
        const size_t textOff = m_textInstances.size();
        m_bgInstances.insert(m_bgInstances.end(), r.bgInstances.begin(), r.bgInstances.end());
        m_textInstances.insert(m_textInstances.end(), r.textInstances.begin(), r.textInstances.end());

        if (hasBlockCursorSlot && static_cast<int>(ry) == cursorY) {
            if (r.cursorBgLocalIndex != kNoCursorIndex &&
                bgOff + r.cursorBgLocalIndex < m_bgInstances.size()) {
                m_cursorBgIndex = bgOff + r.cursorBgLocalIndex;
                m_cursorBgOn = r.cursorBgOn;
                m_cursorBgOff = r.cursorBgOff;
                m_bgInstances[m_cursorBgIndex] = drawSolidCursor ? m_cursorBgOn : m_cursorBgOff;
            }
            for (const CursorTextPatch& localPatch : r.cursorTextPatches) {
                CursorTextPatch globalPatch = localPatch;
                globalPatch.instanceIndex = textOff + localPatch.instanceIndex;
                m_cursorTextPatches.push_back(globalPatch);
                if (drawSolidCursor && globalPatch.instanceIndex < m_textInstances.size()) {
                    TextInstance& inst = m_textInstances[globalPatch.instanceIndex];
                    std::memcpy(inst.fgColor, globalPatch.fgOn, sizeof(inst.fgColor));
                    std::memcpy(inst.bgColor, globalPatch.bgOn, sizeof(inst.bgColor));
                }
            }
        }
    }

    // Non-block cursor (bar, underline, hollow unfocused/focused block)
    if (cursorInViewport) {
        const float cx = static_cast<float>(cursorX) * cellW;
        const float cy = static_cast<float>(cursorY) * cellH;
        const float cw = cursor.wide_tail ? cellW * 2.0f : cellW;
        const float thick = static_cast<float>(std::max(1, static_cast<int>(std::lround(m_dpr * 1.5))));
        if (drawHollowCursor) {
            m_cursorBgIndex = m_bgInstances.size();
            m_cursorBgOn = makeRect(cx, cy, cw, cellH, cursorColor, 1.0f, BgModeHollowCursor, std::max(1.0f, static_cast<float>(std::round(m_dpr))), cellW);
            m_cursorBgOff = makeRect(cx, cy, 0.0f, 0.0f, cursorColor, 0.0f, BgModeHollowCursor, std::max(1.0f, static_cast<float>(std::round(m_dpr))), cellW);
            m_bgInstances.push_back(m_cursorBgOn);
        } else if (m_itemFocused && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW) {
            m_cursorBgIndex = m_bgInstances.size();
            m_cursorBgOn = makeRect(cx, cy, cw, cellH, cursorColor, 1.0f, BgModeHollowCursor, std::max(1.0f, static_cast<float>(std::round(m_dpr))), cellW);
            m_cursorBgOff = makeRect(cx, cy, 0.0f, 0.0f, cursorColor, 0.0f, BgModeHollowCursor, std::max(1.0f, static_cast<float>(std::round(m_dpr))), cellW);
            m_bgInstances.push_back(drawSolidCursor ? m_cursorBgOn : m_cursorBgOff);
        } else if (m_itemFocused && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BAR) {
            m_cursorBgIndex = m_bgInstances.size();
            m_cursorBgOn = makeRect(cx, cy, thick, cellH, cursorColor, 1.0f, BgModeSolid, thick, cellW);
            m_cursorBgOff = makeRect(cx, cy, 0.0f, 0.0f, cursorColor, 0.0f, BgModeSolid, thick, cellW);
            m_bgInstances.push_back(drawSolidCursor ? m_cursorBgOn : m_cursorBgOff);
        } else if (m_itemFocused && cursor.visual_style == GHOSTTY_CURSOR_STYLE_UNDERLINE) {
            m_cursorBgIndex = m_bgInstances.size();
            m_cursorBgOn = makeRect(cx, cy + cellH - thick, cw, thick, cursorColor, 1.0f, BgModeSolid, thick, cellW);
            m_cursorBgOff = makeRect(cx, cy + cellH - thick, 0.0f, 0.0f, cursorColor, 0.0f, BgModeSolid, thick, cellW);
            m_bgInstances.push_back(drawSolidCursor ? m_cursorBgOn : m_cursorBgOff);
        }
    }

    // Inline Wayland IME preedit overlay at cursor position
    if (m_preedit.visible && !m_preedit.text.isEmpty() && cursorInViewport) {
        const auto& metrics = fe.metrics();
        const QList<uint32_t> ucs4 = m_preedit.text.toUcs4();
        m_scratchRowInputs.clear();
        m_scratchRowGlyphs.clear();
        int colOff = cursorX;
        for (uint32_t cp : ucs4) {
            const uint8_t w = std::max<uint8_t>(1, ghostty_unicode_codepoint_width(cp));
            khostty::font::CellInput inp{};
            inp.col = static_cast<uint16_t>(colOff);
            inp.spanCells = w;
            inp.fgColor = defaultFg;
            inp.bgColor = defaultBg;
            inp.runKey = 0xCAFEBABE0001ULL;
            inp.codepoints.append(cp);
            m_scratchRowInputs.push_back(std::move(inp));
            colOff += w;
        }
        const float px = static_cast<float>(cursorX) * cellW;
        const float py = static_cast<float>(cursorY) * cellH;
        const float pw = static_cast<float>(colOff - cursorX) * cellW;
        m_bgInstances.push_back(makeRect(px, py, pw, cellH, defaultBg, 1.0f, BgModeSolid, 1.0f, cellW));
        m_bgInstances.push_back(makeRect(px, py + cellH - std::max(1, metrics.underlineThicknessPx), pw, std::max(1, metrics.underlineThicknessPx), defaultFg, 1.0f, BgModeSolid, 1.0f, cellW));

        fe.shapeRow(cursorY, m_scratchRowInputs, m_scratchRowGlyphs);
        for (const auto& sg : m_scratchRowGlyphs) {
            TextInstance inst{};
            inst.destRect[0] = sg.posX;
            inst.destRect[1] = sg.posY;
            inst.destRect[2] = sg.widthPx;
            inst.destRect[3] = sg.heightPx;
            inst.atlasRect[0] = static_cast<float>(sg.atlasX);
            inst.atlasRect[1] = static_cast<float>(sg.atlasY);
            inst.atlasRect[2] = static_cast<float>(sg.atlasW);
            inst.atlasRect[3] = static_cast<float>(sg.atlasH);
            colorToArray(sg.fgColor, inst.fgColor);
            colorToArray(sg.bgColor, inst.bgColor);
            inst.flags[0] = sg.isColor ? 1.0f : 0.0f;
            inst.flags[1] = 1.0f;
            m_textInstances.push_back(inst);
        }
    }
}

void TerminalRenderNode::ensureNodeBuffers() {
    QRhi* rhi = m_ctx ? m_ctx->rhi() : nullptr;
    if (!rhi) {
        return;
    }
    if (!m_uniformBuffer) {
        m_uniformBuffer.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(UniformBlock)));
        m_uniformBuffer->create();
    }

    const size_t bgNeeded = std::max<size_t>(sizeof(BgInstance), m_bgInstances.size() * sizeof(BgInstance));
    if (!m_bgInstanceBuffer || bgNeeded > m_bgCapacityBytes) {
        m_bgCapacityBytes = std::max(bgNeeded * 2, size_t(4096));
        m_bgInstanceBuffer.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, static_cast<quint32>(m_bgCapacityBytes)));
        m_bgInstanceBuffer->create();
        m_bgUploadedOnce = false;
        m_fullUploadDirty = true;
    }

    const size_t textNeeded = std::max<size_t>(sizeof(TextInstance), m_textInstances.size() * sizeof(TextInstance));
    if (!m_textInstanceBuffer || textNeeded > m_textCapacityBytes) {
        m_textCapacityBytes = std::max(textNeeded * 2, size_t(4096));
        m_textInstanceBuffer.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, static_cast<quint32>(m_textCapacityBytes)));
        m_textInstanceBuffer->create();
        m_textUploadedOnce = false;
        m_fullUploadDirty = true;
    }
}

void TerminalRenderNode::ensureSrbs() {
    if (!m_ctx || !m_ctx->isReady() || !m_uniformBuffer) {
        return;
    }
    QRhi* rhi = m_ctx->rhi();
    if (!m_bgSrb) {
        m_bgSrb.reset(rhi->newShaderResourceBindings());
        m_bgSrb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage, m_uniformBuffer.get()),
        });
        m_bgSrb->create();
    }
    if (!m_textSrb || m_boundAtlasGeneration != m_ctx->gpuAtlasGeneration()) {
        m_textSrb.reset(rhi->newShaderResourceBindings());
        m_textSrb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(
                0,
                QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                m_uniformBuffer.get()),
            QRhiShaderResourceBinding::sampledTexture(
                1,
                QRhiShaderResourceBinding::FragmentStage,
                m_ctx->atlasTexture(),
                m_ctx->atlasSampler()),
        });
        m_textSrb->create();
        m_boundAtlasGeneration = m_ctx->gpuAtlasGeneration();
    }
}

void TerminalRenderNode::prepare() {
    if (!m_ctx) {
        return;
    }
    QRhi* rhi = m_window ? m_window->rhi() : m_ctx->rhi();
    QRhiRenderTarget* rt = renderTarget();
    QRhiCommandBuffer* cb = commandBuffer();
    if (!rhi || !rt || !cb) {
        return;
    }

    if (!m_ctx->ensureInitialized(rhi, rt->renderPassDescriptor(), rt->sampleCount())) {
        return;
    }

    // Ensure m_atlasTexture matches CPU GlyphAtlas dimensions BEFORE ensureSrbs() binds it.
    m_ctx->prepareAtlasTexture();

    // Flush unit quad & dirty atlas sub-rects once per frame outside any render pass
    // using the real QRhiCommandBuffer* returned by QSGRenderNode::commandBuffer().
    m_ctx->flushAtlas(cb);

    ensureNodeBuffers();
    ensureSrbs();

    UniformBlock u{};
    const QMatrix4x4* proj = projectionMatrix();
    const QMatrix4x4* model = matrix();
    QMatrix4x4 mvp;
    if (proj && model) {
        mvp = (*proj) * (*model);
    } else if (proj) {
        mvp = *proj;
    }
    std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));

    const QSize atlasSize = m_ctx->atlasTexture() ? m_ctx->atlasTexture()->pixelSize() : QSize(1024, 1024);
    u.atlasSize[0] = static_cast<float>(atlasSize.width());
    u.atlasSize[1] = static_cast<float>(atlasSize.height());

    const QPointF sceneOrigin = model ? model->map(QPointF(0.0, 0.0)) : QPointF(0.0, 0.0);
    const QPointF delta = snapOriginDeltaPx(sceneOrigin, m_dpr);
    u.gridOriginPx[0] = static_cast<float>(delta.x());
    u.gridOriginPx[1] = static_cast<float>(delta.y());
    u.dpr = static_cast<float>(m_dpr);
    u.minContrast = m_palette.minContrast;
    u.opacity = static_cast<float>(inheritedOpacity());

    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(m_uniformBuffer.get(), 0, sizeof(u), &u);

    if (m_instancesDirty) {
        if (!m_fullUploadDirty && m_bgUploadedOnce && m_textUploadedOnce) {
            if (m_bgPatchDirty && m_bgInstanceBuffer && m_cursorBgIndex < m_bgInstances.size()) {
                batch->updateDynamicBuffer(m_bgInstanceBuffer.get(),
                                           static_cast<quint32>(m_cursorBgIndex * sizeof(BgInstance)),
                                           sizeof(BgInstance),
                                           &m_bgInstances[m_cursorBgIndex]);
            }
            if (m_textPatchDirty && m_textInstanceBuffer) {
                for (const CursorTextPatch& patch : m_cursorTextPatches) {
                    if (patch.instanceIndex < m_textInstances.size()) {
                        batch->updateDynamicBuffer(m_textInstanceBuffer.get(),
                                                   static_cast<quint32>(patch.instanceIndex * sizeof(TextInstance)),
                                                   sizeof(TextInstance),
                                                   &m_textInstances[patch.instanceIndex]);
                    }
                }
            }
        } else {
            if (!m_bgInstances.empty() && m_bgInstanceBuffer) {
                batch->updateDynamicBuffer(m_bgInstanceBuffer.get(),
                                           0,
                                           static_cast<quint32>(m_bgInstances.size() * sizeof(BgInstance)),
                                           m_bgInstances.data());
            }
            if (!m_textInstances.empty() && m_textInstanceBuffer) {
                batch->updateDynamicBuffer(m_textInstanceBuffer.get(),
                                           0,
                                           static_cast<quint32>(m_textInstances.size() * sizeof(TextInstance)),
                                           m_textInstances.data());
            }
            m_bgInstanceCount = static_cast<uint32_t>(m_bgInstances.size());
            m_textInstanceCount = static_cast<uint32_t>(m_textInstances.size());
            m_bgUploadedOnce = (m_bgInstanceBuffer != nullptr);
            m_textUploadedOnce = (m_textInstanceBuffer != nullptr);
        }
        m_fullUploadDirty = false;
        m_bgPatchDirty = false;
        m_textPatchDirty = false;
        m_instancesDirty = false;
    }

    cb->resourceUpdate(batch);
}

void TerminalRenderNode::render(const RenderState* state) {
    // STRICT INVARIANT: NEVER call cb->resourceUpdate() inside render()!
    if (!m_ctx || !m_ctx->isReady()) {
        return;
    }
    QRhiCommandBuffer* cb = commandBuffer();
    QRhiRenderTarget* rt = renderTarget();
    if (!cb || !rt || !m_bgSrb || !m_textSrb) {
        return;
    }

    const QSize rtSize = rt->pixelSize();
    cb->setViewport(QRhiViewport(0, 0, rtSize.width(), rtSize.height()));

    if (state && state->scissorEnabled()) {
        const QRect sr = state->scissorRect();
        cb->setScissor(QRhiScissor(sr.x(), sr.y(), sr.width(), sr.height()));
    } else {
        cb->setScissor(QRhiScissor(0, 0, rtSize.width(), rtSize.height()));
    }

    if (m_bgInstanceCount > 0 && m_bgInstanceBuffer) {
        cb->setGraphicsPipeline(m_ctx->bgPipeline());
        cb->setShaderResources(m_bgSrb.get());
        const QRhiCommandBuffer::VertexInput bgInputs[2] = {
            {m_ctx->unitQuadBuffer(), 0},
            {m_bgInstanceBuffer.get(), 0},
        };
        cb->setVertexInput(0, 2, bgInputs);
        cb->draw(4, m_bgInstanceCount);
    }

    if (m_textInstanceCount > 0 && m_textInstanceBuffer) {
        cb->setGraphicsPipeline(m_ctx->textPipeline());
        cb->setShaderResources(m_textSrb.get());
        const QRhiCommandBuffer::VertexInput textInputs[2] = {
            {m_ctx->unitQuadBuffer(), 0},
            {m_textInstanceBuffer.get(), 0},
        };
        cb->setVertexInput(0, 2, textInputs);
        cb->draw(4, m_textInstanceCount);
    }

    ++m_renderCallCount;
}

void TerminalRenderNode::releaseResources() {
    m_bgSrb.reset();
    m_textSrb.reset();
    m_bgInstanceBuffer.reset();
    m_textInstanceBuffer.reset();
    m_uniformBuffer.reset();
    m_bgCapacityBytes = 0;
    m_textCapacityBytes = 0;
    m_boundAtlasGeneration = 0;
    m_fullUploadDirty = true;
    m_bgPatchDirty = false;
    m_textPatchDirty = false;
    m_bgUploadedOnce = false;
    m_textUploadedOnce = false;
    m_instancesDirty = true;
}

} // namespace khostty::render
