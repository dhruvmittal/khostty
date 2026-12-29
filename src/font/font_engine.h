#pragma once

#include "font/font_metrics.h"
#include "font/glyph_atlas.h"

#include <QHash>
#include <QRawFont>
#include <QString>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

typedef struct FT_LibraryRec_* FT_Library;
typedef struct FT_FaceRec_* FT_Face;
typedef struct hb_font_t hb_font_t;
typedef struct hb_buffer_t hb_buffer_t;
typedef struct _FcConfig FcConfig;

namespace khostty::font {

struct FcHintSettings {
    bool hinting = true;
    int hintStyle = 1; // FC_HINT_SLIGHT default
    bool autohint = false;
    bool antialias = true;
};

/**
 * Per-window FreeType + HarfBuzz + Fontconfig font engine.
 *
 * Isolation invariant: FreeType/HarfBuzz are NOT thread-safe across windows;
 * each QQuickWindow / WindowRhiContext owns its own FontEngine and GlyphAtlas.
 */
class FontEngine {
public:
    FontEngine();
    ~FontEngine();

    FontEngine(const FontEngine&) = delete;
    FontEngine& operator=(const FontEngine&) = delete;

    /**
     * Configure primary font family, point size, and device pixel ratio.
     * Recomputes strictly integer physical pixel CellMetrics.
     * Returns true if metrics changed.
     */
    bool configure(const QString& family, double pointSize, double dpr);

    void setLigaturesEnabled(bool enabled) { m_ligaturesEnabled = enabled; }
    [[nodiscard]] bool ligaturesEnabled() const { return m_ligaturesEnabled; }

    [[nodiscard]] const CellMetrics& metrics() const { return m_metrics; }
    [[nodiscard]] QString family() const { return m_family; }
    [[nodiscard]] double pointSize() const { return m_pointSize; }
    [[nodiscard]] double dpr() const { return m_dpr; }

    [[nodiscard]] GlyphAtlas& atlas() { return m_atlas; }
    [[nodiscard]] const GlyphAtlas& atlas() const { return m_atlas; }

    /**
     * Shape and rasterize a single terminal row into atlas-backed ShapedGlyph instances.
     * Splits runs at font/SGR/inverse/faint/selection/cursor/sprite boundaries.
     * Uses direct ASCII glyph-ID fast path for pure ASCII runs.
     */
    void shapeRow(int rowY,
                  const std::vector<CellInput>& cells,
                  std::vector<ShapedGlyph>& outGlyphs);

    /**
     * Expose ASCII glyph ID lookup for testing and diagnostics.
     */
    [[nodiscard]] uint32_t asciiGlyphId(FontStyle style, char ch) const;

    /**
     * Check if a codepoint is a Private Use Area / Nerd Font icon that should be constrained.
     */
    [[nodiscard]] static bool isPuaCodepoint(uint32_t cp) noexcept;

    /**
     * Compute constrained draw rect preserving aspect ratio inside (maxW, maxH).
     */
    static void constrainRect(float srcW, float srcH, float maxW, float maxH, float& outW, float& outH) noexcept;

    /**
     * Exposed for testing: returns resolved face hint settings for primary regular face.
     */
    [[nodiscard]] FcHintSettings primaryHintSettings() const;

    /**
     * Exposed for testing: count of fallback faces cached.
     */
    [[nodiscard]] size_t loadedFaceCount() const { return m_faces.size(); }

    /**
     * Exposed for testing: returns resolved fallback font family name for a codepoint.
     */
    [[nodiscard]] QString resolvedFallbackFamily(uint32_t cp, FontStyle style = FontStyle::Regular);

private:
    struct LoadedFace {
        uint64_t fontId = 0;
        QString filePath;
        QString familyName;
        int faceIndex = 0;
        FT_Face ftFace = nullptr;
        hb_font_t* hbFont = nullptr;
        QRawFont rawFont;
        int rawFontPixelSize = 0;
        FcHintSettings hint{};
        bool isColor = false;
        bool isBitmapOnly = false;
        int currentPixelSize = 0;
        int selectedStrike = -1;
        std::array<uint32_t, 128> asciiGlyphIds{};
        std::array<AtlasRegion, 128> asciiAtlasRegions{};
        uint64_t asciiAtlasGeneration = 0;
        uint16_t asciiCellWidthPx = 0;
        uint16_t asciiCellHeightPx = 0;
        bool asciiTableReady = false;
    };

    struct FaceKey {
        QString filePath;
        int faceIndex = 0;
        bool operator==(const FaceKey& o) const = default;
    };

    LoadedFace* resolvePrimaryFace(FontStyle style);
    LoadedFace* resolveNerdFallbackFace(uint32_t cp, FontStyle style);
    LoadedFace* resolveFallbackFace(uint32_t cp, FontStyle style, bool preferColor, bool preferText);
    LoadedFace* loadFaceFromFile(const QString& path, int faceIndex, const FcHintSettings& hint, const QString& familyName = {});
    void applyFaceSize(LoadedFace& face);
    void ensureAsciiTable(LoadedFace& face);
    void computeMetrics();
    void clearFaces();
    void clearFallbackCache();

    AtlasRegion ensureGlyphRasterized(LoadedFace& face,
                                      uint32_t glyphId,
                                      uint32_t primaryCodepoint,
                                      uint8_t spanCells,
                                      bool forceColor);
    AtlasRegion rasterizeSprite(uint32_t cp);
    AtlasRegion rasterizeColrV1Fallback(LoadedFace& face, uint32_t glyphId, const GlyphKey& key, int maxW, int maxH);
    bool isColrV1Glyph(const LoadedFace& face, uint32_t glyphId) const;
    int32_t loadFlagsForFace(const LoadedFace& face, bool forceColor) const;

    FT_Library m_ftLibrary = nullptr;
    hb_buffer_t* m_hbBuffer = nullptr;

    QString m_family = QStringLiteral("monospace");
    double m_pointSize = 11.0;
    double m_dpr = 1.0;
    bool m_ligaturesEnabled = true;

    CellMetrics m_metrics{};
    GlyphAtlas m_atlas{};

    uint64_t m_nextFontId = 1;
    std::vector<std::unique_ptr<LoadedFace>> m_faces;
    QHash<QString, LoadedFace*> m_faceByPathIndex;
    std::array<LoadedFace*, 4> m_primaryFaces{nullptr, nullptr, nullptr, nullptr};

    struct FallbackCacheKey {
        uint32_t cp = 0;
        uint8_t style = 0;
        uint8_t mode = 0; // 0 = auto, 1 = preferText (VS15), 2 = preferColor (VS16)
        bool operator==(const FallbackCacheKey& o) const = default;
    };
    friend size_t qHash(const FallbackCacheKey& k, size_t seed) noexcept {
        return ::qHash((uint64_t(k.cp) << 16) | (uint64_t(k.style) << 8) | k.mode, seed);
    }
    QHash<FallbackCacheKey, LoadedFace*> m_fallbackCache;
};

} // namespace khostty::font
