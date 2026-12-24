#pragma once

#include <QColor>
#include <QVarLengthArray>

#include <cstdint>
#include <ghostty/vt/screen.h>

namespace khostty::font {

/**
 * Strictly integer physical-pixel cell metrics for a (family, pointSize, dpr) triple.
 */
struct CellMetrics {
    int cellWidthPx = 9;
    int cellHeightPx = 18;
    int ascentPx = 14;
    int descentPx = 4;
    int baselinePx = 14;
    int underlinePosPx = 16;
    int underlineThicknessPx = 1;
    int strikePosPx = 9;
    int strikeThicknessPx = 1;
    int overlinePosPx = 0;
    int overlineThicknessPx = 1;
    double dpr = 1.0;

    bool operator==(const CellMetrics& o) const = default;
};

enum class FontStyle : uint8_t {
    Regular = 0,
    Bold = 1,
    Italic = 2,
    BoldItalic = 3,
};

struct AtlasRegion {
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t w = 0;
    uint16_t h = 0;
    int16_t bearingX = 0;
    int16_t bearingY = 0;
    uint8_t isColor = 0; // 0 = grayscale alpha stored as (255,255,255,a), 1 = premultiplied sRGB RGBA8
    uint8_t valid = 0;
};

/**
 * One input cell passed into FontEngine::shapeRow().
 */
struct CellInput {
    uint16_t col = 0;
    uint8_t spanCells = 1; // 1 for narrow, 2 for wide
    GhosttyCellWide wide = GHOSTTY_CELL_WIDE_NARROW;
    FontStyle fontStyle = FontStyle::Regular;
    /**
     * Run-splitting boundary key. Any difference between adjacent cells splits the shaping run.
     * Encode SGR flags, fg/bg colors, inverse, faint, selection, cursor, etc.
     */
    uint64_t runKey = 0;
    QVarLengthArray<uint32_t, 8> codepoints;
    /**
     * Optional per-cell user index copied straight through to ShapedGlyph::cellCol.
     */
    QColor fgColor = Qt::white;
    QColor bgColor = Qt::black;
    bool faint = false;
};

/**
 * One positioned glyph instance emitted by FontEngine::shapeRow().
 */
struct ShapedGlyph {
    float posX = 0.0f;       // Top-left physical pixel X relative to grid origin
    float posY = 0.0f;       // Top-left physical pixel Y relative to grid origin
    float widthPx = 0.0f;    // Drawn quad width in physical pixels
    float heightPx = 0.0f;   // Drawn quad height in physical pixels
    uint16_t atlasX = 0;     // Integer texel X inside GlyphAtlas
    uint16_t atlasY = 0;     // Integer texel Y inside GlyphAtlas
    uint16_t atlasW = 0;     // Integer texel width inside GlyphAtlas
    uint16_t atlasH = 0;     // Integer texel height inside GlyphAtlas
    uint8_t isColor = 0;     // 0 = grayscale mask, 1 = premultiplied color emoji
    uint8_t usedFastPath = 0;
    uint16_t cellCol = 0;
    QColor fgColor = Qt::white;
    QColor bgColor = Qt::black;
};

} // namespace khostty::font
