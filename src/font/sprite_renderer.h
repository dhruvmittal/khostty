#pragma once

#include <cstdint>
#include <vector>

namespace khostty::font {

/**
 * Minimal procedural box-drawing & block-element sprite rasterizer for U+2500..U+259F.
 *
 * Rasterizes directly at exact integer device-pixel cell dimensions so zero seams
 * appear between adjacent cells on fractional DPR displays (1.25x, 1.5x, etc.).
 */
class SpriteRenderer {
public:
    static constexpr bool isSpriteCodepoint(uint32_t cp) noexcept {
        return cp >= 0x2500u && cp <= 0x259Fu;
    }

    /**
     * Rasterize a U+2500..U+259F glyph into an 8-bit grayscale alpha buffer of
     * size (cellWidthPx * cellHeightPx). Returns true if handled.
     */
    static bool rasterize(uint32_t cp,
                          int cellWidthPx,
                          int cellHeightPx,
                          int thicknessPx,
                          std::vector<uint8_t>& outAlpha);
};

} // namespace khostty::font
