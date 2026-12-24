#pragma once

#include "font/font_metrics.h"

#include <QByteArray>
#include <QHash>

#include <cstdint>
#include <vector>

namespace khostty::font {

struct GlyphKey {
    uint64_t fontId = 0;
    uint32_t glyphId = 0;
    uint16_t cellWidthPx = 0;
    uint16_t cellHeightPx = 0;
    uint8_t flags = 0; // bit 0: color, bit 1: sprite, bit 2: constrained PUA, bit 3: force-text, bit 4: force-color

    bool operator==(const GlyphKey& o) const = default;
};

inline size_t qHash(const GlyphKey& k, size_t seed = 0) noexcept {
    seed ^= ::qHash(k.fontId, seed) + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
    seed ^= ::qHash(k.glyphId, seed) + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
    const uint64_t packed = (uint64_t(k.cellWidthPx) << 24) | (uint64_t(k.cellHeightPx) << 8) | uint64_t(k.flags);
    seed ^= ::qHash(packed, seed) + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
    return seed;
}

struct PendingUpload {
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    QByteArray rgbaPixels; // width * height * 4 bytes, tightly packed RGBA8
};

/**
 * Single RGBA8 UNORM shelf-packed glyph atlas.
 *
 * - Starts at 1024x1024, doubles up to 4096x4096.
 * - When full at 4096x4096, resets/evicts all entries and increments resetCount & generation.
 * - Grayscale glyphs are stored as (255, 255, 255, alpha) with isColor = 0.
 * - Color emoji glyphs are stored as premultiplied sRGB RGBA8 with isColor = 1.
 * - Pending uploads are collected for a single pre-render-pass flush per frame.
 */
class GlyphAtlas {
public:
    static constexpr uint16_t kInitialSize = 1024;
    static constexpr uint16_t kMaxSize = 4096;
    static constexpr uint16_t kPadding = 1;

    explicit GlyphAtlas(uint16_t initialSize = kInitialSize, uint16_t maxSize = kMaxSize);

    [[nodiscard]] uint16_t width() const { return m_width; }
    [[nodiscard]] uint16_t height() const { return m_height; }
    [[nodiscard]] uint64_t generation() const { return m_generation; }
    [[nodiscard]] uint64_t resetCount() const { return m_resetCount; }
    [[nodiscard]] size_t entryCount() const { return static_cast<size_t>(m_entries.size()); }

    [[nodiscard]] bool hasPendingUploads() const { return !m_pendingUploads.empty(); }
    [[nodiscard]] bool needsTextureRecreate() const { return m_needsTextureRecreate; }
    [[nodiscard]] bool needsFullUpload() const { return m_needsFullUpload; }

    [[nodiscard]] const AtlasRegion* find(const GlyphKey& key) const;

    /**
     * Reserve space and queue RGBA8 pixels (width * height * 4 bytes).
     * Automatically grows up to maxSize or resets/evicts when full.
     */
    AtlasRegion insertRgba(const GlyphKey& key,
                           uint16_t width,
                           uint16_t height,
                           int16_t bearingX,
                           int16_t bearingY,
                           bool isColor,
                           const uint8_t* rgbaData);

    /**
     * Reserve space and queue 8-bit grayscale coverage (converted to (255,255,255,a)).
     */
    AtlasRegion insertGrayscale(const GlyphKey& key,
                                uint16_t width,
                                uint16_t height,
                                int16_t bearingX,
                                int16_t bearingY,
                                const uint8_t* alphaData);

    /**
     * Clear all packed entries and reset shelf cursor back to (0, 0).
     * Bumps generation & resetCount and flags a full reupload.
     */
    void reset();

    /**
     * Drain pending dirty sub-rect uploads after the GPU texture has been updated.
     */
    std::vector<PendingUpload> takePendingUploads();

    /**
     * Return CPU backing buffer (size = width * height * 4) for full texture uploads after resize.
     */
    [[nodiscard]] const QByteArray& backingPixels() const { return m_backingPixels; }

    void clearTextureDirtyFlags();

    /**
     * Swizzle BGRA (FreeType FT_PIXEL_MODE_BGRA) to premultiplied RGBA8.
     * Input bytes are in B,G,R,A order (either straight or premultiplied; if straight, set premultiply = true).
     */
    static void bgraToPremultipliedRgba(const uint8_t* srcBgra,
                                        uint8_t* dstRgba,
                                        size_t pixelCount,
                                        bool premultiply = false);

private:
    bool tryAllocate(uint16_t w, uint16_t h, uint16_t& outX, uint16_t& outY);
    bool grow();
    void blitToBacking(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint8_t* rgbaData);

    uint16_t m_width = kInitialSize;
    uint16_t m_height = kInitialSize;
    uint16_t m_maxSize = kMaxSize;

    uint16_t m_cursorX = kPadding;
    uint16_t m_cursorY = kPadding;
    uint16_t m_shelfHeight = 0;

    uint64_t m_generation = 1;
    uint64_t m_resetCount = 0;
    bool m_needsTextureRecreate = true;
    bool m_needsFullUpload = false;

    QByteArray m_backingPixels;
    QHash<GlyphKey, AtlasRegion> m_entries;
    std::vector<PendingUpload> m_pendingUploads;
};

} // namespace khostty::font
