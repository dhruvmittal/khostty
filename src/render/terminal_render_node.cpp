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
    m_session = std::move(session);
    m_instancesDirty = true;
}

void TerminalRenderNode::setBounds(const QRectF& logicalRect, double dpr) {
    if (m_logicalRect != logicalRect || std::fabs(m_dpr - dpr) > 1e-4) {
        m_logicalRect = logicalRect;
        m_dpr = std::max(0.5, dpr);
        m_instancesDirty = true;
    }
}

void TerminalRenderNode::setPalette(const RenderPalette& palette) {
    m_palette = palette;
    m_instancesDirty = true;
}

void TerminalRenderNode::setPreedit(const PreeditOverlay& preedit) {
    m_preedit = preedit;
    m_instancesDirty = true;
}

void TerminalRenderNode::setCursorBlinkVisible(bool visible) {
    if (m_cursorBlinkVisible != visible) {
        m_cursorBlinkVisible = visible;
        m_instancesDirty = true;
    }
}

void TerminalRenderNode::setItemFocused(bool focused) {
    if (m_itemFocused != focused) {
        m_itemFocused = focused;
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

void TerminalRenderNode::syncFromSession() {
    if (!m_ctx) {
        return;
    }

    if (!m_session) {
        m_bgInstances.clear();
        m_textInstances.clear();
        const float fullW = static_cast<float>(std::ceil(m_logicalRect.width() * m_dpr));
        const float fullH = static_cast<float>(std::ceil(m_logicalRect.height() * m_dpr));
        m_bgInstances.push_back(makeRect(0.0f, 0.0f, fullW, fullH, m_palette.defaultBg, m_palette.backgroundOpacity));
        m_instancesDirty = true;
        return;
    }

    m_session->syncRenderState([this](GhosttyRenderState rs, const khostty::vt::RenderSnapshotMeta& meta) {
        buildInstancesFromRenderState(rs, meta);
    });
    m_ctx->notifyIfAtlasReset();
    m_instancesDirty = true;
}

void TerminalRenderNode::buildInstancesFromRenderState(GhosttyRenderState rs,
                                                       const khostty::vt::RenderSnapshotMeta& meta) {
    m_bgInstances.clear();
    m_textInstances.clear();

    // Lock order: m_renderStateMutex (held by caller) -> m_fontMutex (never reverse).
    QMutexLocker fontLock(&m_ctx->fontMutex());
    auto& fe = m_ctx->fontEngine();
    const auto& metrics = fe.metrics();
    const float cellW = static_cast<float>(std::max(1, metrics.cellWidthPx));
    const float cellH = static_cast<float>(std::max(1, metrics.cellHeightPx));
    const float fullW = static_cast<float>(std::ceil(m_logicalRect.width() * m_dpr));
    const float fullH = static_cast<float>(std::ceil(m_logicalRect.height() * m_dpr));

    // Read terminal colors.
    GhosttyRenderStateColors colors = GHOSTTY_INIT_SIZED(GhosttyRenderStateColors);
    const bool hasColors = (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_COLORS, &colors) == GHOSTTY_SUCCESS);
    const QColor defaultFg = hasColors ? toQColor(colors.foreground) : m_palette.defaultFg;
    const QColor defaultBg = hasColors ? toQColor(colors.background) : m_palette.defaultBg;
    const QColor cursorColor = (hasColors && colors.cursor_has_value) ? toQColor(colors.cursor) : m_palette.cursorColor;
    const float bgAlpha = std::clamp(m_palette.backgroundOpacity, 0.0f, 1.0f);

    // Full-rect default background (covers fractional-DPR edge padding < cellW/cellH!).
    m_bgInstances.push_back(makeRect(0.0f, 0.0f, fullW, fullH, defaultBg, bgAlpha, BgModeSolid, 1.0f, cellW));

    // Read cursor state.
    GhosttyRenderStateCursor cursor = GHOSTTY_INIT_SIZED(GhosttyRenderStateCursor);
    const bool hasCursor = (ghostty_render_state_get(rs, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor) == GHOSTTY_SUCCESS);
    const bool cursorInViewport = hasCursor && cursor.viewport_has_value && cursor.visible;
    const int cursorX = cursorInViewport ? static_cast<int>(cursor.viewport_x) : -1;
    const int cursorY = cursorInViewport ? static_cast<int>(cursor.viewport_y) : -1;
    const bool drawSolidCursor = cursorInViewport && m_itemFocused && (!cursor.blinking || m_cursorBlinkVisible);
    const bool drawHollowCursor = cursorInViewport && !m_itemFocused;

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

    std::vector<khostty::font::CellInput> rowInputs;
    std::vector<khostty::font::ShapedGlyph> rowGlyphs;

    uint16_t rowIdx = 0;
    while (ghostty_render_state_row_iterator_next(m_rowIter)) {
        int32_t viewportY = rowIdx;
        ghostty_render_state_row_get(m_rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_VIEWPORT_Y, &viewportY);
        const int y = (viewportY >= 0) ? viewportY : static_cast<int>(rowIdx);
        ++rowIdx;

        // Selection range on this row.
        GhosttyRenderStateRowSelection rowSel = GHOSTTY_INIT_SIZED(GhosttyRenderStateRowSelection);
        const bool hasRowSel = (ghostty_render_state_row_get(m_rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_SELECTION, &rowSel) == GHOSTTY_SUCCESS);

        if (ghostty_render_state_row_get(m_rowIter, GHOSTTY_RENDER_STATE_ROW_DATA_CELLS, &m_rowCells) != GHOSTTY_SUCCESS) {
            continue;
        }

        rowInputs.clear();
        rowGlyphs.clear();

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

            const bool selected = hasRowSel && col >= rowSel.start_x && col <= rowSel.end_x;
            bool searchHit = false;
            bool searchSelected = false;
            for (const auto& m : meta.searchViewportMatches) {
                const bool afterStart = (y > static_cast<int>(m.startY)) || (y == static_cast<int>(m.startY) && col >= m.startX);
                const bool beforeEnd = (y < static_cast<int>(m.endY)) || (y == static_cast<int>(m.endY) && col <= m.endX);
                if (afterStart && beforeEnd) {
                    searchHit = true;
                    searchSelected = searchSelected || m.selected;
                    break;
                }
            }

            const bool isCursorCell = (drawSolidCursor && y == cursorY && col == cursorX &&
                                       cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK);

            const float px = static_cast<float>(col) * cellW;
            const float py = static_cast<float>(y) * cellH;

            // Per-cell background / inverse / selection / search / block cursor
            if (hasBg || inverse) {
                m_bgInstances.push_back(makeRect(px, py, cellW, cellH, bg, cellBgAlpha, BgModeSolid, 1.0f, cellW));
            }
            if (searchHit) {
                const QColor sc = searchSelected ? m_palette.searchSelectedBg : m_palette.searchMatchBg;
                m_bgInstances.push_back(makeRect(px, py, cellW, cellH, sc, static_cast<float>(sc.alphaF()), BgModeSolid, 1.0f, cellW));
            }
            if (selected) {
                m_bgInstances.push_back(makeRect(px, py, cellW, cellH, m_palette.selectionBg, static_cast<float>(m_palette.selectionBg.alphaF()), BgModeSolid, 1.0f, cellW));
            }
            if (isCursorCell) {
                m_bgInstances.push_back(makeRect(px, py, cellW, cellH, cursorColor, 1.0f, BgModeSolid, 1.0f, cellW));
                fg = defaultBg;
                bg = cursorColor;
                cellBgAlpha = 1.0f;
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
                    m_bgInstances.push_back(makeRect(px, ulY, cellW, ulT, ulColor, 1.0f, BgModeSolid, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_DOUBLE:
                    m_bgInstances.push_back(makeRect(px, std::max(py, ulY - ulT), cellW, ulT, ulColor, 1.0f, BgModeSolid, ulT, cellW));
                    m_bgInstances.push_back(makeRect(px, std::min(py + cellH - ulT, ulY + ulT), cellW, ulT, ulColor, 1.0f, BgModeSolid, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_CURLY:
                    m_bgInstances.push_back(makeRect(px, std::max(py, ulY - ulT * 1.5f), cellW, std::max(3.0f, ulT * 3.0f), ulColor, 1.0f, BgModeCurlyUnderline, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_DOTTED:
                    m_bgInstances.push_back(makeRect(px, ulY, cellW, ulT, ulColor, 1.0f, BgModeDottedUnderline, ulT, cellW));
                    break;
                case GHOSTTY_SGR_UNDERLINE_DASHED:
                    m_bgInstances.push_back(makeRect(px, ulY, cellW, ulT, ulColor, 1.0f, BgModeDashedUnderline, ulT, cellW));
                    break;
                default:
                    break;
                }
            }
            if (strike) {
                const float stY = py + static_cast<float>(metrics.strikePosPx);
                const float stT = static_cast<float>(std::max(1, metrics.strikeThicknessPx));
                m_bgInstances.push_back(makeRect(px, stY, cellW, stT, fg, 1.0f, BgModeSolid, stT, cellW));
            }
            if (overline) {
                const float ovT = static_cast<float>(std::max(1, metrics.overlineThicknessPx));
                m_bgInstances.push_back(makeRect(px, py + static_cast<float>(metrics.overlinePosPx), cellW, ovT, fg, 1.0f, BgModeSolid, ovT, cellW));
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
                    inp.runKey = packRunKey(inp.fgColor, inp.bgColor, style.flags, selected, searchHit, isCursorCell);
                    const size_t n = std::min<size_t>(gBuf.len, 16);
                    for (size_t k = 0; k < n; ++k) {
                        inp.codepoints.append(cpBuf[k]);
                    }
                    rowInputs.push_back(std::move(inp));
                }
            }

            ++col;
        }

        if (!rowInputs.empty()) {
            fe.shapeRow(y, rowInputs, rowGlyphs);
            for (const auto& sg : rowGlyphs) {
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

    // Non-block cursor (bar, underline, hollow unfocused block)
    if (cursorInViewport) {
        const float cx = static_cast<float>(cursorX) * cellW;
        const float cy = static_cast<float>(cursorY) * cellH;
        const float cw = cursor.wide_tail ? cellW * 2.0f : cellW;
        const float thick = static_cast<float>(std::max(1, static_cast<int>(std::lround(m_dpr * 1.5))));
        if (drawHollowCursor || (drawSolidCursor && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW)) {
            m_bgInstances.push_back(makeRect(cx, cy, cw, cellH, cursorColor, 1.0f, BgModeHollowCursor, std::max(1.0f, static_cast<float>(std::round(m_dpr))), cellW));
        } else if (drawSolidCursor && cursor.visual_style == GHOSTTY_CURSOR_STYLE_BAR) {
            m_bgInstances.push_back(makeRect(cx, cy, thick, cellH, cursorColor, 1.0f, BgModeSolid, thick, cellW));
        } else if (drawSolidCursor && cursor.visual_style == GHOSTTY_CURSOR_STYLE_UNDERLINE) {
            m_bgInstances.push_back(makeRect(cx, cy + cellH - thick, cw, thick, cursorColor, 1.0f, BgModeSolid, thick, cellW));
        }
    }

    // Inline Wayland IME preedit overlay at cursor position
    if (m_preedit.visible && !m_preedit.text.isEmpty() && cursorInViewport) {
        const QList<uint32_t> ucs4 = m_preedit.text.toUcs4();
        std::vector<khostty::font::CellInput> preInputs;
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
            preInputs.push_back(std::move(inp));
            colOff += w;
        }
        const float px = static_cast<float>(cursorX) * cellW;
        const float py = static_cast<float>(cursorY) * cellH;
        const float pw = static_cast<float>(colOff - cursorX) * cellW;
        m_bgInstances.push_back(makeRect(px, py, pw, cellH, defaultBg, 1.0f, BgModeSolid, 1.0f, cellW));
        m_bgInstances.push_back(makeRect(px, py + cellH - std::max(1, metrics.underlineThicknessPx), pw, std::max(1, metrics.underlineThicknessPx), defaultFg, 1.0f, BgModeSolid, 1.0f, cellW));

        std::vector<khostty::font::ShapedGlyph> preGlyphs;
        fe.shapeRow(cursorY, preInputs, preGlyphs);
        for (const auto& sg : preGlyphs) {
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
    }

    const size_t textNeeded = std::max<size_t>(sizeof(TextInstance), m_textInstances.size() * sizeof(TextInstance));
    if (!m_textInstanceBuffer || textNeeded > m_textCapacityBytes) {
        m_textCapacityBytes = std::max(textNeeded * 2, size_t(4096));
        m_textInstanceBuffer.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, static_cast<quint32>(m_textCapacityBytes)));
        m_textInstanceBuffer->create();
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
    m_instancesDirty = true;
}

} // namespace khostty::render
