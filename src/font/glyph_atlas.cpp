#include "font/glyph_atlas.h"

#include <algorithm>
#include <cstring>

namespace khostty::font {

GlyphAtlas::GlyphAtlas(uint16_t initialSize, uint16_t maxSize)
    : m_width(std::max<uint16_t>(64, initialSize))
    , m_height(std::max<uint16_t>(64, initialSize))
    , m_maxSize(std::max<uint16_t>(m_width, maxSize)) {
    m_backingPixels.fill('\0', static_cast<qsizetype>(m_width) * m_height * 4);
}

const AtlasRegion* GlyphAtlas::find(const GlyphKey& key) const {
    const auto it = m_entries.constFind(key);
    if (it == m_entries.constEnd()) {
        return nullptr;
    }
    return &it.value();
}

bool GlyphAtlas::tryAllocate(uint16_t w, uint16_t h, uint16_t& outX, uint16_t& outY) {
    if (w == 0 || h == 0) {
        outX = 0;
        outY = 0;
        return true;
    }
    const uint32_t allocW = static_cast<uint32_t>(w) + kPadding;
    const uint32_t allocH = static_cast<uint32_t>(h) + kPadding;
    if (allocW + kPadding > m_width || allocH + kPadding > m_height) {
        return false;
    }
    if (static_cast<uint32_t>(m_cursorX) + allocW > m_width) {
        m_cursorX = kPadding;
        m_cursorY = static_cast<uint16_t>(m_cursorY + m_shelfHeight + kPadding);
        m_shelfHeight = 0;
    }
    if (static_cast<uint32_t>(m_cursorY) + allocH > m_height) {
        return false;
    }
    outX = m_cursorX;
    outY = m_cursorY;
    m_cursorX = static_cast<uint16_t>(m_cursorX + allocW);
    m_shelfHeight = std::max(m_shelfHeight, h);
    return true;
}

bool GlyphAtlas::grow() {
    if (m_width >= m_maxSize && m_height >= m_maxSize) {
        return false;
    }
    const uint16_t newWidth = static_cast<uint16_t>(std::min<uint32_t>(m_maxSize, m_width * 2));
    const uint16_t newHeight = static_cast<uint16_t>(std::min<uint32_t>(m_maxSize, m_height * 2));
    if (newWidth == m_width && newHeight == m_height) {
        return false;
    }

    QByteArray newPixels(static_cast<qsizetype>(newWidth) * newHeight * 4, '\0');
    const auto* src = reinterpret_cast<const uint8_t*>(m_backingPixels.constData());
    auto* dst = reinterpret_cast<uint8_t*>(newPixels.data());
    const size_t oldRowBytes = static_cast<size_t>(m_width) * 4;
    const size_t newRowBytes = static_cast<size_t>(newWidth) * 4;
    for (uint16_t row = 0; row < m_height; ++row) {
        std::memcpy(dst + row * newRowBytes, src + row * oldRowBytes, oldRowBytes);
    }

    m_backingPixels.swap(newPixels);
    m_width = newWidth;
    m_height = newHeight;
    m_needsTextureRecreate = true;
    m_needsFullUpload = true;
    ++m_generation;
    return true;
}

void GlyphAtlas::reset() {
    m_entries.clear();
    m_pendingUploads.clear();
    m_backingPixels.fill('\0');
    m_cursorX = kPadding;
    m_cursorY = kPadding;
    m_shelfHeight = 0;
    m_needsFullUpload = true;
    ++m_generation;
    ++m_resetCount;
}

void GlyphAtlas::blitToBacking(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint8_t* rgbaData) {
    auto* dstBase = reinterpret_cast<uint8_t*>(m_backingPixels.data());
    const size_t dstStride = static_cast<size_t>(m_width) * 4;
    const size_t srcStride = static_cast<size_t>(w) * 4;
    for (uint16_t row = 0; row < h; ++row) {
        std::memcpy(dstBase + (static_cast<size_t>(y) + row) * dstStride + static_cast<size_t>(x) * 4,
                    rgbaData + static_cast<size_t>(row) * srcStride,
                    srcStride);
    }
}

AtlasRegion GlyphAtlas::insertRgba(const GlyphKey& key,
                                   uint16_t width,
                                   uint16_t height,
                                   int16_t bearingX,
                                   int16_t bearingY,
                                   bool isColor,
                                   const uint8_t* rgbaData) {
    if (const auto* existing = find(key)) {
        return *existing;
    }

    AtlasRegion region{};
    region.w = width;
    region.h = height;
    region.bearingX = bearingX;
    region.bearingY = bearingY;
    region.isColor = isColor ? 1 : 0;
    region.valid = 1;

    if (width == 0 || height == 0 || !rgbaData) {
        m_entries.insert(key, region);
        return region;
    }

    uint16_t ax = 0;
    uint16_t ay = 0;
    if (!tryAllocate(width, height, ax, ay)) {
        while (!tryAllocate(width, height, ax, ay)) {
            if (!grow()) {
                reset();
                if (!tryAllocate(width, height, ax, ay)) {
                    region.valid = 0;
                    return region;
                }
                break;
            }
        }
    }

    region.x = ax;
    region.y = ay;

    blitToBacking(ax, ay, width, height, rgbaData);

    PendingUpload upload{};
    upload.x = ax;
    upload.y = ay;
    upload.width = width;
    upload.height = height;
    upload.rgbaPixels = QByteArray(reinterpret_cast<const char*>(rgbaData),
                                   static_cast<qsizetype>(width) * height * 4);
    m_pendingUploads.push_back(std::move(upload));

    m_entries.insert(key, region);
    return region;
}

AtlasRegion GlyphAtlas::insertGrayscale(const GlyphKey& key,
                                        uint16_t width,
                                        uint16_t height,
                                        int16_t bearingX,
                                        int16_t bearingY,
                                        const uint8_t* alphaData) {
    if (const auto* existing = find(key)) {
        return *existing;
    }
    if (width == 0 || height == 0 || !alphaData) {
        return insertRgba(key, 0, 0, bearingX, bearingY, false, nullptr);
    }

    const size_t pixelCount = static_cast<size_t>(width) * height;
    QByteArray rgba(static_cast<qsizetype>(pixelCount * 4), Qt::Uninitialized);
    auto* dst = reinterpret_cast<uint8_t*>(rgba.data());
    for (size_t i = 0; i < pixelCount; ++i) {
        dst[i * 4 + 0] = 255;
        dst[i * 4 + 1] = 255;
        dst[i * 4 + 2] = 255;
        dst[i * 4 + 3] = alphaData[i];
    }
    return insertRgba(key, width, height, bearingX, bearingY, false, dst);
}

std::vector<PendingUpload> GlyphAtlas::takePendingUploads() {
    std::vector<PendingUpload> out;
    out.swap(m_pendingUploads);
    return out;
}

void GlyphAtlas::clearTextureDirtyFlags() {
    m_needsTextureRecreate = false;
    m_needsFullUpload = false;
}

void GlyphAtlas::bgraToPremultipliedRgba(const uint8_t* srcBgra,
                                         uint8_t* dstRgba,
                                         size_t pixelCount,
                                         bool premultiply) {
    for (size_t i = 0; i < pixelCount; ++i) {
        const uint8_t b = srcBgra[i * 4 + 0];
        const uint8_t g = srcBgra[i * 4 + 1];
        const uint8_t r = srcBgra[i * 4 + 2];
        const uint8_t a = srcBgra[i * 4 + 3];
        if (premultiply && a < 255) {
            dstRgba[i * 4 + 0] = static_cast<uint8_t>((uint32_t(r) * a + 127) / 255);
            dstRgba[i * 4 + 1] = static_cast<uint8_t>((uint32_t(g) * a + 127) / 255);
            dstRgba[i * 4 + 2] = static_cast<uint8_t>((uint32_t(b) * a + 127) / 255);
            dstRgba[i * 4 + 3] = a;
        } else {
            dstRgba[i * 4 + 0] = r;
            dstRgba[i * 4 + 1] = g;
            dstRgba[i * 4 + 2] = b;
            dstRgba[i * 4 + 3] = a;
        }
    }
}

} // namespace khostty::font
