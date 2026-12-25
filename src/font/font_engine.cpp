#include "font/font_engine.h"
#include "font/sprite_renderer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFontInfo>
#include <QGlyphRun>
#include <QImage>
#include <QPainter>
#include <QSet>
#include <QStandardPaths>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_COLOR_H
#include FT_DRIVER_H
#include FT_GLYPH_H
#include FT_MODULE_H
#include FT_OUTLINE_H

#include <fontconfig/fontconfig.h>
#include <hb-ft.h>
#include <hb.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace khostty::font {

namespace {

constexpr uint32_t kVariationText = 0xFE0Eu;  // VS15
constexpr uint32_t kVariationEmoji = 0xFE0Fu; // VS16
constexpr uint64_t kSpriteFontId = 0xFFFF'FFFF'FFFF'FF00ULL;

bool isLigatureTrigger(char ch) noexcept {
    switch (ch) {
    case '!': case '#': case '$': case '%': case '&': case '*':
    case '+': case '-': case '.': case '/': case ':': case ';':
    case '<': case '=': case '>': case '?': case '@': case '\\':
    case '^': case '_': case '|': case '~':
        return true;
    default:
        return false;
    }
}

FcHintSettings extractHintSettings(FcPattern* pattern) {
    FcHintSettings settings{};
    if (!pattern) {
        return settings;
    }
    FcBool b = FcFalse;
    if (FcPatternGetBool(pattern, FC_HINTING, 0, &b) == FcResultMatch) {
        settings.hinting = (b == FcTrue);
    }
    int style = FC_HINT_SLIGHT;
    if (FcPatternGetInteger(pattern, FC_HINT_STYLE, 0, &style) == FcResultMatch) {
        settings.hintStyle = style;
    }
    if (FcPatternGetBool(pattern, FC_AUTOHINT, 0, &b) == FcResultMatch) {
        settings.autohint = (b == FcTrue);
    }
    if (FcPatternGetBool(pattern, FC_ANTIALIAS, 0, &b) == FcResultMatch) {
        settings.antialias = (b == FcTrue);
    }
    return settings;
}

void scaleRgbaBilinear(const uint8_t* src,
                       int srcW,
                       int srcH,
                       uint8_t* dst,
                       int dstW,
                       int dstH) {
    if (srcW <= 0 || srcH <= 0 || dstW <= 0 || dstH <= 0) {
        return;
    }
    for (int y = 0; y < dstH; ++y) {
        const float gy = ((static_cast<float>(y) + 0.5f) * static_cast<float>(srcH) / static_cast<float>(dstH)) - 0.5f;
        const int y0 = std::clamp(static_cast<int>(std::floor(gy)), 0, srcH - 1);
        const int y1 = std::clamp(y0 + 1, 0, srcH - 1);
        const float wy = std::clamp(gy - static_cast<float>(y0), 0.0f, 1.0f);
        for (int x = 0; x < dstW; ++x) {
            const float gx = ((static_cast<float>(x) + 0.5f) * static_cast<float>(srcW) / static_cast<float>(dstW)) - 0.5f;
            const int x0 = std::clamp(static_cast<int>(std::floor(gx)), 0, srcW - 1);
            const int x1 = std::clamp(x0 + 1, 0, srcW - 1);
            const float wx = std::clamp(gx - static_cast<float>(x0), 0.0f, 1.0f);

            const uint8_t* p00 = src + (static_cast<size_t>(y0) * srcW + x0) * 4;
            const uint8_t* p10 = src + (static_cast<size_t>(y0) * srcW + x1) * 4;
            const uint8_t* p01 = src + (static_cast<size_t>(y1) * srcW + x0) * 4;
            const uint8_t* p11 = src + (static_cast<size_t>(y1) * srcW + x1) * 4;
            uint8_t* out = dst + (static_cast<size_t>(y) * dstW + x) * 4;
            for (int c = 0; c < 4; ++c) {
                const float top = static_cast<float>(p00[c]) * (1.0f - wx) + static_cast<float>(p10[c]) * wx;
                const float bot = static_cast<float>(p01[c]) * (1.0f - wx) + static_cast<float>(p11[c]) * wx;
                out[c] = static_cast<uint8_t>(std::clamp(std::lround(top * (1.0f - wy) + bot * wy), 0l, 255l));
            }
        }
    }
}

void detectVariationMode(const QVarLengthArray<uint32_t, 8>& cps, bool& preferText, bool& preferColor) {
    preferText = false;
    preferColor = false;
    for (int i = 1; i < cps.size(); ++i) {
        if (cps[i] == kVariationText) {
            preferText = true;
            preferColor = false;
        } else if (cps[i] == kVariationEmoji) {
            preferColor = true;
            preferText = false;
        }
    }
}

QString extractPatternFamily(FcPattern* pattern) {
    if (!pattern) {
        return {};
    }
    FcChar8* fam = nullptr;
    if (FcPatternGetString(pattern, FC_FAMILY, 0, &fam) == FcResultMatch && fam) {
        return QString::fromUtf8(reinterpret_cast<const char*>(fam));
    }
    return {};
}

void registerBundledFonts(FcConfig* fcConfig) {
    if (!fcConfig) {
        return;
    }
    QStringList candidates;
    const QString envDirs = qEnvironmentVariable("KHOSTTY_BUNDLED_FONTS_DIR");
    if (!envDirs.isEmpty()) {
        candidates.append(envDirs.split(QLatin1Char(':'), Qt::SkipEmptyParts));
    }
    if (QCoreApplication::instance()) {
        candidates.append(QCoreApplication::applicationDirPath() + QStringLiteral("/../share/khostty/fonts"));
    }
    candidates.append(QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation,
        QStringLiteral("khostty/fonts"),
        QStandardPaths::LocateDirectory));

    QSet<QString> seen;
    for (const QString& rawDir : candidates) {
        const QFileInfo fi(rawDir);
        if (!fi.exists() || !fi.isDir()) {
            continue;
        }
        const QString canon = fi.canonicalFilePath();
        if (canon.isEmpty() || seen.contains(canon)) {
            continue;
        }
        seen.insert(canon);
        const QByteArray bytes = canon.toUtf8();
        FcConfigAppFontAddDir(fcConfig, reinterpret_cast<const FcChar8*>(bytes.constData()));
    }
}

struct SharedFcState {
    std::mutex mutex;
    FcConfig* config = nullptr;
    bool initialized = false;
};

SharedFcState& sharedFc() {
    static SharedFcState state;
    return state;
}

// Caller must hold sharedFc().mutex.
FcConfig* ensureSharedFcConfigLocked() {
    auto& state = sharedFc();
    if (!state.initialized) {
        state.config = FcConfigReference(nullptr);
        if (!state.config) {
            state.config = FcInitLoadConfigAndFonts();
        }
        registerBundledFonts(state.config);
        state.initialized = true;
    }
    return state.config;
}

struct MatchedFontInfo {
    QString filePath;
    int index = 0;
    FcHintSettings hint{};
    QString familyName;
    bool valid = false;
};

} // namespace

FontEngine::FontEngine() {
    FT_Init_FreeType(&m_ftLibrary);
    if (m_ftLibrary) {
        // Enable FreeType stem darkening for CFF/OTF and autofitter (Ghostty fidelity).
        FT_Bool noStemDarkening = 0;
        FT_Property_Set(m_ftLibrary, "cff", "no-stem-darkening", &noStemDarkening);
        FT_Property_Set(m_ftLibrary, "autofitter", "no-stem-darkening", &noStemDarkening);
    }
    {
        std::lock_guard<std::mutex> lock(sharedFc().mutex);
        (void)ensureSharedFcConfigLocked();
    }
    m_hbBuffer = hb_buffer_create();
}

FontEngine::~FontEngine() {
    clearFaces();
    if (m_hbBuffer) {
        hb_buffer_destroy(m_hbBuffer);
        m_hbBuffer = nullptr;
    }
    // Shared process-wide FcConfig is intentionally NOT destroyed per window.
    if (m_ftLibrary) {
        FT_Done_FreeType(m_ftLibrary);
        m_ftLibrary = nullptr;
    }
}

void FontEngine::clearFaces() {
    m_fallbackCache.clear();
    m_primaryFaces.fill(nullptr);
    m_faceByPathIndex.clear();
    for (auto& face : m_faces) {
        if (face->hbFont) {
            hb_font_destroy(face->hbFont);
            face->hbFont = nullptr;
        }
        if (face->ftFace) {
            FT_Done_Face(face->ftFace);
            face->ftFace = nullptr;
        }
    }
    m_faces.clear();
}

void FontEngine::clearFallbackCache() {
    m_fallbackCache.clear();
}

bool FontEngine::isPuaCodepoint(uint32_t cp) noexcept {
    return (cp >= 0xE000u && cp <= 0xF8FFu) ||
           (cp >= 0xF0000u && cp <= 0xFFFFDu) ||
           (cp >= 0x100000u && cp <= 0x10FFFDu);
}

void FontEngine::constrainRect(float srcW, float srcH, float maxW, float maxH, float& outW, float& outH) noexcept {
    if (srcW <= 0.0f || srcH <= 0.0f || maxW <= 0.0f || maxH <= 0.0f) {
        outW = std::max(0.0f, srcW);
        outH = std::max(0.0f, srcH);
        return;
    }
    const float scale = std::min(1.0f, std::min(maxW / srcW, maxH / srcH));
    outW = srcW * scale;
    outH = srcH * scale;
}

bool FontEngine::configure(const QString& family, double pointSize, double dpr) {
    const QString resolvedFamily = family.trimmed().isEmpty() ? QStringLiteral("monospace") : family.trimmed();
    const double clampedPt = std::clamp(pointSize, 4.0, 128.0);
    const double clampedDpr = std::clamp(dpr, 0.5, 8.0);

    const bool familyChanged = (resolvedFamily != m_family);
    const bool sizeChanged = (std::fabs(clampedPt - m_pointSize) > 1e-4) || (std::fabs(clampedDpr - m_dpr) > 1e-4);

    if (!familyChanged && !sizeChanged && m_primaryFaces[0] != nullptr) {
        return false;
    }

    const CellMetrics oldMetrics = m_metrics;
    m_family = resolvedFamily;
    m_pointSize = clampedPt;
    m_dpr = clampedDpr;

    if (familyChanged) {
        clearFaces();
        m_atlas.reset();
    } else if (sizeChanged) {
        for (auto& face : m_faces) {
            applyFaceSize(*face);
        }
        m_atlas.reset();
    }

    for (int i = 0; i < 4; ++i) {
        m_primaryFaces[i] = resolvePrimaryFace(static_cast<FontStyle>(i));
    }
    computeMetrics();
    return !(oldMetrics == m_metrics);
}

FcHintSettings FontEngine::primaryHintSettings() const {
    if (m_primaryFaces[0]) {
        return m_primaryFaces[0]->hint;
    }
    return {};
}

uint32_t FontEngine::asciiGlyphId(FontStyle style, char ch) const {
    const unsigned char u = static_cast<unsigned char>(ch);
    if (u >= 128) {
        return 0;
    }
    LoadedFace* face = m_primaryFaces[static_cast<size_t>(style)];
    if (!face) {
        face = m_primaryFaces[0];
    }
    if (!face || !face->asciiTableReady) {
        return 0;
    }
    return face->asciiGlyphIds[u];
}

FontEngine::LoadedFace* FontEngine::loadFaceFromFile(const QString& path,
                                                     int faceIndex,
                                                     const FcHintSettings& hint,
                                                     const QString& familyName) {
    if (!m_ftLibrary || path.isEmpty()) {
        return nullptr;
    }
    const QString cacheKey = path + QLatin1Char('#') + QString::number(faceIndex);
    if (auto it = m_faceByPathIndex.constFind(cacheKey); it != m_faceByPathIndex.constEnd()) {
        return it.value();
    }

    FT_Face ftFace = nullptr;
    const QByteArray pathBytes = path.toUtf8();
    if (FT_New_Face(m_ftLibrary, pathBytes.constData(), faceIndex, &ftFace) != 0 || !ftFace) {
        return nullptr;
    }

    auto face = std::make_unique<LoadedFace>();
    face->fontId = m_nextFontId++;
    face->filePath = path;
    face->familyName = familyName.isEmpty()
                           ? QString::fromUtf8(ftFace->family_name ? ftFace->family_name : "")
                           : familyName;
    face->faceIndex = faceIndex;
    face->ftFace = ftFace;
    face->hint = hint;
    face->isColor = FT_HAS_COLOR(ftFace) != 0;
    face->isBitmapOnly = FT_HAS_FIXED_SIZES(ftFace) != 0 && FT_IS_SCALABLE(ftFace) == 0;

    applyFaceSize(*face);

    face->hbFont = hb_ft_font_create_referenced(ftFace);
    if (face->hbFont) {
        hb_ft_font_set_funcs(face->hbFont);
    }

    ensureAsciiTable(*face);

    LoadedFace* raw = face.get();
    m_faces.push_back(std::move(face));
    m_faceByPathIndex.insert(cacheKey, raw);
    return raw;
}

void FontEngine::applyFaceSize(LoadedFace& face) {
    if (!face.ftFace) {
        return;
    }
    const double targetPxDouble = m_pointSize * (96.0 / 72.0) * m_dpr;
    const int targetPx = std::max(4, static_cast<int>(std::lround(targetPxDouble)));

    if (face.isBitmapOnly && face.ftFace->num_fixed_sizes > 0) {
        int bestIdx = 0;
        int bestDiff = std::abs(face.ftFace->available_sizes[0].height - targetPx);
        for (int i = 1; i < face.ftFace->num_fixed_sizes; ++i) {
            const int diff = std::abs(face.ftFace->available_sizes[i].height - targetPx);
            if (diff < bestDiff) {
                bestDiff = diff;
                bestIdx = i;
            }
        }
        if (FT_Select_Size(face.ftFace, bestIdx) == 0) {
            face.selectedStrike = bestIdx;
        }
    } else if (FT_IS_SCALABLE(face.ftFace)) {
        const FT_F26Dot6 charHeight = static_cast<FT_F26Dot6>(std::lround(m_pointSize * 64.0));
        const FT_UInt dpi = static_cast<FT_UInt>(std::max(1l, std::lround(96.0 * m_dpr)));
        FT_Set_Char_Size(face.ftFace, 0, charHeight, 0, dpi);
    } else if (face.ftFace->num_fixed_sizes > 0) {
        FT_Select_Size(face.ftFace, 0);
        face.selectedStrike = 0;
    }

    face.currentPixelSize = targetPx;
    if (face.hbFont) {
        hb_ft_font_changed(face.hbFont);
    }
    // Lazy QRawFont: constructed/refreshed only in rasterizeColrV1Fallback().
}

void FontEngine::ensureAsciiTable(LoadedFace& face) {
    if (!face.ftFace) {
        return;
    }
    for (uint32_t cp = 0; cp < 128; ++cp) {
        face.asciiGlyphIds[cp] = FT_Get_Char_Index(face.ftFace, cp);
    }
    face.asciiAtlasRegions.fill({});
    face.asciiAtlasGeneration = m_atlas.generation();
    face.asciiCellWidthPx = static_cast<uint16_t>(m_metrics.cellWidthPx);
    face.asciiCellHeightPx = static_cast<uint16_t>(m_metrics.cellHeightPx);
    face.asciiTableReady = true;
}

FontEngine::LoadedFace* FontEngine::resolvePrimaryFace(FontStyle style) {
    FcPattern* pat = FcPatternCreate();
    if (!pat) {
        return nullptr;
    }
    const QByteArray famBytes = m_family.toUtf8();
    FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>(famBytes.constData()));
    FcPatternAddDouble(pat, FC_SIZE, m_pointSize);
    FcPatternAddInteger(pat, FC_SPACING, FC_MONO);

    const bool bold = (style == FontStyle::Bold || style == FontStyle::BoldItalic);
    const bool italic = (style == FontStyle::Italic || style == FontStyle::BoldItalic);
    FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(pat, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);

    MatchedFontInfo info{};
    {
        std::lock_guard<std::mutex> lock(sharedFc().mutex);
        FcConfig* fc = ensureSharedFcConfigLocked();
        if (fc) {
            FcConfigSubstitute(fc, pat, FcMatchPattern);
            FcDefaultSubstitute(pat);
            FcResult result = FcResultMatch;
            FcPattern* match = FcFontMatch(fc, pat, &result);
            if (match) {
                FcChar8* file = nullptr;
                if (FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch && file) {
                    info.filePath = QString::fromUtf8(reinterpret_cast<const char*>(file));
                    FcPatternGetInteger(match, FC_INDEX, 0, &info.index);
                    info.hint = extractHintSettings(match);
                    info.familyName = extractPatternFamily(match);
                    info.valid = true;
                }
                FcPatternDestroy(match);
            }
        }
    }
    FcPatternDestroy(pat);
    if (!info.valid) {
        return nullptr;
    }
    return loadFaceFromFile(info.filePath, info.index, info.hint, info.familyName);
}

QString FontEngine::resolvedFallbackFamily(uint32_t cp, FontStyle style) {
    LoadedFace* face = resolveFallbackFace(cp, style, false, false);
    return face ? face->familyName : QString();
}

FontEngine::LoadedFace* FontEngine::resolveNerdFallbackFace(uint32_t cp, FontStyle style) {
    const bool bold = (style == FontStyle::Bold || style == FontStyle::BoldItalic);
    const bool italic = (style == FontStyle::Italic || style == FontStyle::BoldItalic);

    // 1. Prefer bundled / installed Symbols Nerd Font Mono, then Symbols Nerd Font.
    for (const char* preferred : {"Symbols Nerd Font Mono", "Symbols Nerd Font"}) {
        FcPattern* pat = FcPatternCreate();
        FcCharSet* cs = FcCharSetCreate();
        FcCharSetAddChar(cs, cp);
        FcPatternAddCharSet(pat, FC_CHARSET, cs);
        FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>(preferred));
        FcPatternAddDouble(pat, FC_SIZE, m_pointSize);
        FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
        FcPatternAddInteger(pat, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);

        MatchedFontInfo info{};
        {
            std::lock_guard<std::mutex> lock(sharedFc().mutex);
            FcConfig* fc = ensureSharedFcConfigLocked();
            if (fc) {
                FcConfigSubstitute(fc, pat, FcMatchPattern);
                FcDefaultSubstitute(pat);
                FcResult result = FcResultMatch;
                FcPattern* match = FcFontMatch(fc, pat, &result);
                if (match) {
                    const QString matchedFamily = extractPatternFamily(match);
                    FcChar8* file = nullptr;
                    if (matchedFamily.contains(QStringLiteral("Symbols Nerd Font"), Qt::CaseInsensitive) &&
                        FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch && file) {
                        info.filePath = QString::fromUtf8(reinterpret_cast<const char*>(file));
                        FcPatternGetInteger(match, FC_INDEX, 0, &info.index);
                        info.hint = extractHintSettings(match);
                        info.familyName = matchedFamily;
                        info.valid = true;
                    }
                    FcPatternDestroy(match);
                }
            }
        }
        FcCharSetDestroy(cs);
        FcPatternDestroy(pat);
        if (info.valid) {
            LoadedFace* candidate = loadFaceFromFile(info.filePath, info.index, info.hint, info.familyName);
            if (candidate && FT_Get_Char_Index(candidate->ftFace, cp) != 0) {
                return candidate;
            }
        }
    }

    // 2. Scan Fontconfig sort results for any installed Nerd Font covering cp
    //    (prefer Mono/Symbols variants first).
    FcPattern* pat = FcPatternCreate();
    FcCharSet* cs = FcCharSetCreate();
    FcCharSetAddChar(cs, cp);
    FcPatternAddCharSet(pat, FC_CHARSET, cs);
    FcPatternAddDouble(pat, FC_SIZE, m_pointSize);
    FcPatternAddInteger(pat, FC_SPACING, FC_MONO);
    FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(pat, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);

    std::vector<std::pair<bool, MatchedFontInfo>> candidates;
    {
        std::lock_guard<std::mutex> lock(sharedFc().mutex);
        FcConfig* fc = ensureSharedFcConfigLocked();
        if (fc) {
            FcConfigSubstitute(fc, pat, FcMatchPattern);
            FcDefaultSubstitute(pat);
            FcResult result = FcResultMatch;
            FcFontSet* fs = FcFontSort(fc, pat, FcTrue, nullptr, &result);
            if (fs) {
                for (int j = 0; j < fs->nfont; ++j) {
                    FcPattern* fontPat = fs->fonts[j];
                    const QString fam = extractPatternFamily(fontPat);
                    if (!fam.contains(QStringLiteral("Nerd Font"), Qt::CaseInsensitive)) {
                        continue;
                    }
                    FcCharSet* fontCs = nullptr;
                    if (FcPatternGetCharSet(fontPat, FC_CHARSET, 0, &fontCs) != FcResultMatch ||
                        !fontCs || !FcCharSetHasChar(fontCs, cp)) {
                        continue;
                    }
                    FcPattern* prepared = FcFontRenderPrepare(fc, pat, fontPat);
                    if (!prepared) {
                        continue;
                    }
                    FcChar8* file = nullptr;
                    if (FcPatternGetString(prepared, FC_FILE, 0, &file) == FcResultMatch && file) {
                        MatchedFontInfo info{};
                        info.filePath = QString::fromUtf8(reinterpret_cast<const char*>(file));
                        FcPatternGetInteger(prepared, FC_INDEX, 0, &info.index);
                        info.hint = extractHintSettings(prepared);
                        info.familyName = extractPatternFamily(prepared);
                        info.valid = true;
                        const bool isPreferred = fam.contains(QStringLiteral("Mono"), Qt::CaseInsensitive) ||
                                                 fam.contains(QStringLiteral("Symbols"), Qt::CaseInsensitive);
                        candidates.emplace_back(isPreferred, std::move(info));
                    }
                    FcPatternDestroy(prepared);
                }
                FcFontSetDestroy(fs);
            }
        }
    }
    FcCharSetDestroy(cs);
    FcPatternDestroy(pat);

    LoadedFace* secondaryNerd = nullptr;
    for (const auto& [isPreferred, info] : candidates) {
        LoadedFace* candidate = loadFaceFromFile(info.filePath, info.index, info.hint, info.familyName);
        if (!candidate || FT_Get_Char_Index(candidate->ftFace, cp) == 0) {
            continue;
        }
        if (isPreferred) {
            return candidate;
        }
        if (!secondaryNerd) {
            secondaryNerd = candidate;
        }
    }
    return secondaryNerd;
}

FontEngine::LoadedFace* FontEngine::resolveFallbackFace(uint32_t cp,
                                                        FontStyle style,
                                                        bool preferColor,
                                                        bool preferText) {
    const uint8_t mode = preferColor ? 2 : (preferText ? 1 : 0);
    const FallbackCacheKey cacheKey{cp, static_cast<uint8_t>(style), mode};
    if (auto it = m_fallbackCache.constFind(cacheKey); it != m_fallbackCache.constEnd()) {
        return it.value();
    }

    // Check primary face first unless caller explicitly requested color emoji fallback,
    // or this is a PUA icon on a non-Nerd primary font (prevents DejaVu Sans or other
    // non-Nerd fonts from hijacking Starship / Nerd Font icons like U+F43A, U+F432).
    LoadedFace* primary = m_primaryFaces[static_cast<size_t>(style)];
    if (!primary) {
        primary = m_primaryFaces[0];
    }
    const bool primaryIsNerd = primary && primary->familyName.contains(QStringLiteral("Nerd Font"), Qt::CaseInsensitive);
    if (primary && !preferColor && (!isPuaCodepoint(cp) || primaryIsNerd)) {
        const uint32_t gid = FT_Get_Char_Index(primary->ftFace, cp);
        if (gid != 0 && (!preferText || !primary->isColor)) {
            m_fallbackCache.insert(cacheKey, primary);
            return primary;
        }
    }

    // Prioritize Nerd Font faces for PUA icons.
    if (isPuaCodepoint(cp) && !preferColor) {
        if (LoadedFace* nerd = resolveNerdFallbackFace(cp, style)) {
            m_fallbackCache.insert(cacheKey, nerd);
            return nerd;
        }
    }

    FcPattern* pat = FcPatternCreate();
    FcCharSet* cs = FcCharSetCreate();
    FcCharSetAddChar(cs, cp);
    FcPatternAddCharSet(pat, FC_CHARSET, cs);
    FcPatternAddDouble(pat, FC_SIZE, m_pointSize);

    const bool bold = (style == FontStyle::Bold || style == FontStyle::BoldItalic);
    const bool italic = (style == FontStyle::Italic || style == FontStyle::BoldItalic);
    FcPatternAddInteger(pat, FC_WEIGHT, bold ? FC_WEIGHT_BOLD : FC_WEIGHT_REGULAR);
    FcPatternAddInteger(pat, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);

    if (preferColor) {
        FcPatternAddBool(pat, FC_COLOR, FcTrue);
    } else if (isPuaCodepoint(cp)) {
        FcPatternAddInteger(pat, FC_SPACING, FC_MONO);
        FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>("monospace"));
    } else if (preferText) {
        FcPatternAddBool(pat, FC_COLOR, FcFalse);
        const QByteArray famBytes = m_family.toUtf8();
        FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>(famBytes.constData()));
    } else {
        const QByteArray famBytes = m_family.toUtf8();
        FcPatternAddString(pat, FC_FAMILY, reinterpret_cast<const FcChar8*>(famBytes.constData()));
    }

    MatchedFontInfo info{};
    {
        std::lock_guard<std::mutex> lock(sharedFc().mutex);
        FcConfig* fc = ensureSharedFcConfigLocked();
        if (fc) {
            FcConfigSubstitute(fc, pat, FcMatchPattern);
            FcDefaultSubstitute(pat);
            FcResult result = FcResultMatch;
            FcPattern* match = FcFontMatch(fc, pat, &result);
            if (match) {
                FcChar8* file = nullptr;
                if (FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch && file) {
                    info.filePath = QString::fromUtf8(reinterpret_cast<const char*>(file));
                    FcPatternGetInteger(match, FC_INDEX, 0, &info.index);
                    info.hint = extractHintSettings(match);
                    info.familyName = extractPatternFamily(match);
                    info.valid = true;
                }
                FcPatternDestroy(match);
            }
        }
    }
    FcCharSetDestroy(cs);
    FcPatternDestroy(pat);

    LoadedFace* loaded = primary;
    if (info.valid) {
        LoadedFace* candidate = loadFaceFromFile(info.filePath, info.index, info.hint, info.familyName);
        if (candidate && FT_Get_Char_Index(candidate->ftFace, cp) != 0) {
            loaded = candidate;
        }
    }

    m_fallbackCache.insert(cacheKey, loaded);
    return loaded;
}

void FontEngine::computeMetrics() {
    CellMetrics m{};
    m.dpr = m_dpr;

    LoadedFace* face = m_primaryFaces[0];
    if (!face || !face->ftFace) {
        m.cellWidthPx = std::max(1, static_cast<int>(std::lround(m_pointSize * 0.8 * m_dpr)));
        m.cellHeightPx = std::max(1, static_cast<int>(std::lround(m_pointSize * 1.6 * m_dpr)));
        m.ascentPx = std::max(1, m.cellHeightPx - 4);
        m.descentPx = std::max(1, m.cellHeightPx - m.ascentPx);
        m.baselinePx = m.ascentPx;
        m.underlinePosPx = std::min(m.cellHeightPx - 1, m.baselinePx + 2);
        m.underlineThicknessPx = std::max(1, static_cast<int>(std::lround(m_dpr)));
        m.strikePosPx = std::max(1, m.baselinePx / 2);
        m.strikeThicknessPx = m.underlineThicknessPx;
        m.overlinePosPx = 0;
        m.overlineThicknessPx = m.underlineThicknessPx;
        m_metrics = m;
        return;
    }

    FT_Face ft = face->ftFace;
    const auto& sm = ft->size->metrics;

    // Integer physical pixels strictly rounded from FreeType 26.6 fixed-point metrics.
    const int ascentPx = std::max(1, static_cast<int>(std::ceil(static_cast<double>(sm.ascender) / 64.0)));
    const int descentPx = std::max(1, static_cast<int>(std::ceil(static_cast<double>(-sm.descender) / 64.0)));
    const int rawHeightPx = static_cast<int>(std::lround(static_cast<double>(sm.height) / 64.0));
    const int cellHeightPx = std::max(ascentPx + descentPx, std::max(1, rawHeightPx));
    const int leading = std::max(0, cellHeightPx - (ascentPx + descentPx));
    const int baselinePx = ascentPx + (leading / 2);

    // Measure monospace advance from 'M' -> '0' -> ' ' fallback.
    int cellWidthPx = 0;
    const char probes[] = {'M', '0', ' '};
    for (char ch : probes) {
        const uint32_t gid = FT_Get_Char_Index(ft, static_cast<FT_ULong>(ch));
        if (gid != 0 && FT_Load_Glyph(ft, gid, loadFlagsForFace(*face, false)) == 0) {
            const int adv = static_cast<int>(std::lround(static_cast<double>(ft->glyph->advance.x) / 64.0));
            if (adv > 0) {
                cellWidthPx = adv;
                break;
            }
        }
    }
    if (cellWidthPx <= 0) {
        cellWidthPx = std::max(1, static_cast<int>(std::lround(static_cast<double>(sm.max_advance) / 64.0)));
    }

    const int thickness = std::max(1, static_cast<int>(std::lround(m_dpr)));
    int underlinePos = baselinePx + std::max(1, descentPx / 2);
    if (FT_IS_SCALABLE(ft) && ft->underline_position != 0) {
        const double scale = static_cast<double>(sm.y_ppem) / static_cast<double>(ft->units_per_EM);
        const int uOffset = static_cast<int>(std::lround(-static_cast<double>(ft->underline_position) * scale));
        underlinePos = baselinePx + uOffset;
    }
    underlinePos = std::clamp(underlinePos, baselinePx + 1, std::max(baselinePx + 1, cellHeightPx - thickness));

    int underlineThick = thickness;
    if (FT_IS_SCALABLE(ft) && ft->underline_thickness > 0) {
        const double scale = static_cast<double>(sm.y_ppem) / static_cast<double>(ft->units_per_EM);
        underlineThick = std::max(1, static_cast<int>(std::lround(static_cast<double>(ft->underline_thickness) * scale)));
    }

    m.cellWidthPx = cellWidthPx;
    m.cellHeightPx = cellHeightPx;
    m.ascentPx = ascentPx;
    m.descentPx = descentPx;
    m.baselinePx = baselinePx;
    m.underlinePosPx = underlinePos;
    m.underlineThicknessPx = underlineThick;
    m.strikePosPx = std::clamp(baselinePx - std::max(1, ascentPx / 3), 0, cellHeightPx - thickness);
    m.strikeThicknessPx = underlineThick;
    m.overlinePosPx = 0;
    m.overlineThicknessPx = underlineThick;

    m_metrics = m;
}

int32_t FontEngine::loadFlagsForFace(const LoadedFace& face, bool forceColor) const {
    FT_Int32 flags = FT_LOAD_DEFAULT;
    if (forceColor || face.isColor) {
        flags |= FT_LOAD_COLOR;
    }
    if (!face.hint.hinting || face.hint.hintStyle == FC_HINT_NONE) {
        flags |= FT_LOAD_NO_HINTING;
    } else if (face.hint.autohint) {
        flags |= FT_LOAD_FORCE_AUTOHINT;
    } else if (face.hint.hintStyle == FC_HINT_SLIGHT) {
        flags |= FT_LOAD_TARGET_LIGHT;
    } else {
        flags |= FT_LOAD_TARGET_NORMAL;
    }
    if (!face.hint.antialias) {
        flags |= FT_LOAD_MONOCHROME;
    }
    return flags;
}

bool FontEngine::isColrV1Glyph(const LoadedFace& face, uint32_t glyphId) const {
#ifdef FT_COLOR_H
    if (!face.ftFace || !FT_HAS_COLOR(face.ftFace)) {
        return false;
    }
    FT_OpaquePaint paint{};
    paint.p = nullptr;
    paint.insert_root_transform = 0;
    return FT_Get_Color_Glyph_Paint(face.ftFace, glyphId, FT_COLOR_INCLUDE_ROOT_TRANSFORM, &paint) != 0;
#else
    Q_UNUSED(face);
    Q_UNUSED(glyphId);
    return false;
#endif
}

AtlasRegion FontEngine::rasterizeColrV1Fallback(LoadedFace& face,
                                                 uint32_t glyphId,
                                                 const GlyphKey& key,
                                                 int maxW,
                                                 int maxH) {
    const int targetPx = std::max(4, face.currentPixelSize);
    if (!face.rawFont.isValid() || face.rawFontPixelSize != targetPx) {
        face.rawFont = QRawFont(face.filePath, static_cast<qreal>(targetPx));
        face.rawFontPixelSize = targetPx;
    }
    if (!face.rawFont.isValid() || maxW <= 0 || maxH <= 0) {
        return {};
    }
    // Render color glyph via QPainter using QRawFont into Premultiplied RGBA8888.
    const int canvasW = std::max(1, maxW);
    const int canvasH = std::max(1, maxH);
    QImage canvas(canvasW, canvasH, QImage::Format_RGBA8888_Premultiplied);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QGlyphRun run;
    run.setRawFont(face.rawFont);
    run.setGlyphIndexes({glyphId});
    const QRectF bounds = face.rawFont.boundingRect(glyphId);
    const double baselineY = (bounds.isValid() && bounds.height() > 0.0)
                                 ? (canvasH - bounds.height()) * 0.5 - bounds.top()
                                 : m_metrics.baselinePx;
    const double originX = (bounds.isValid() && bounds.width() > 0.0)
                               ? (canvasW - bounds.width()) * 0.5 - bounds.left()
                               : 0.0;
    run.setPositions({QPointF(originX, baselineY)});
    painter.drawGlyphRun(QPointF(0, 0), run);
    painter.end();

    if (canvas.bytesPerLine() != canvasW * 4) {
        QByteArray tight(canvasW * canvasH * 4, Qt::Uninitialized);
        for (int y = 0; y < canvasH; ++y) {
            std::memcpy(tight.data() + y * canvasW * 4, canvas.constScanLine(y), static_cast<size_t>(canvasW) * 4);
        }
        return m_atlas.insertRgba(key,
                                  static_cast<uint16_t>(canvasW),
                                  static_cast<uint16_t>(canvasH),
                                  0,
                                  static_cast<int16_t>(m_metrics.baselinePx),
                                  true,
                                  reinterpret_cast<const uint8_t*>(tight.constData()));
    }
    return m_atlas.insertRgba(key,
                              static_cast<uint16_t>(canvasW),
                              static_cast<uint16_t>(canvasH),
                              0,
                              static_cast<int16_t>(m_metrics.baselinePx),
                              true,
                              canvas.constBits());
}

AtlasRegion FontEngine::rasterizeSprite(uint32_t cp) {
    const GlyphKey key{
        kSpriteFontId,
        cp,
        static_cast<uint16_t>(m_metrics.cellWidthPx),
        static_cast<uint16_t>(m_metrics.cellHeightPx),
        0x02, // sprite flag
    };
    if (const auto* existing = m_atlas.find(key)) {
        return *existing;
    }

    std::vector<uint8_t> alpha;
    if (!SpriteRenderer::rasterize(cp,
                                   m_metrics.cellWidthPx,
                                   m_metrics.cellHeightPx,
                                   m_metrics.underlineThicknessPx,
                                   alpha)) {
        return {};
    }
    return m_atlas.insertGrayscale(key,
                                   static_cast<uint16_t>(m_metrics.cellWidthPx),
                                   static_cast<uint16_t>(m_metrics.cellHeightPx),
                                   0,
                                   static_cast<int16_t>(m_metrics.baselinePx),
                                   alpha.data());
}

AtlasRegion FontEngine::ensureGlyphRasterized(LoadedFace& face,
                                                uint32_t glyphId,
                                                uint32_t primaryCodepoint,
                                                uint8_t spanCells,
                                                bool forceColor) {
    const bool isPua = isPuaCodepoint(primaryCodepoint);
    const uint8_t flags = (forceColor ? 0x01 : 0x00) | (isPua ? 0x04 : 0x00);
    const GlyphKey key{
        face.fontId,
        glyphId,
        static_cast<uint16_t>(m_metrics.cellWidthPx * spanCells),
        static_cast<uint16_t>(m_metrics.cellHeightPx),
        flags,
    };
    if (const auto* existing = m_atlas.find(key)) {
        return *existing;
    }
    if (!face.ftFace || glyphId == 0) {
        return {};
    }

    const int maxW = std::max(1, m_metrics.cellWidthPx * static_cast<int>(spanCells));
    const int maxH = std::max(1, m_metrics.cellHeightPx);

    // Detect COLRv1 vector emoji and route through QRawFont/QPainter fallback.
    if (isColrV1Glyph(face, glyphId)) {
        AtlasRegion colr = rasterizeColrV1Fallback(face, glyphId, key, maxW, maxH);
        if (colr.valid && colr.w > 0 && colr.h > 0) {
            return colr;
        }
    }

    FT_Int32 loadFlags = loadFlagsForFace(face, forceColor);
    const bool vectorScalePua = isPua && !forceColor && FT_IS_SCALABLE(face.ftFace);
    if (vectorScalePua) {
        loadFlags |= FT_LOAD_NO_BITMAP;
    }
    if (FT_Load_Glyph(face.ftFace, glyphId, loadFlags) != 0) {
        return {};
    }

    // Crisp vector outline scaling for Nerd Font / PUA icons (avoids blurry bitmap downscale).
    bool puaVectorScaled = false;
    if (vectorScalePua && face.ftFace->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
        FT_BBox cbox{};
        FT_Outline_Get_CBox(&face.ftFace->glyph->outline, &cbox);
        const float bw = static_cast<float>(cbox.xMax - cbox.xMin) / 64.0f;
        const float bh = static_cast<float>(cbox.yMax - cbox.yMin) / 64.0f;
        const float targetW = (spanCells >= 2) ? std::max(1.0f, static_cast<float>(maxW) - 2.0f)
                                               : static_cast<float>(maxW);
        const float targetH = std::max(1.0f, static_cast<float>(maxH) * 0.90f);
        if (bw > 0.0f && bh > 0.0f) {
            float scale = std::min(targetW / bw, targetH / bh);
            if (bw <= static_cast<float>(maxW) && bh <= static_cast<float>(maxH)) {
                scale = std::min(scale, 1.5f);
            }
            if (std::fabs(scale - 1.0f) > 0.02f) {
                const FT_Fixed fixedScale = static_cast<FT_Fixed>(std::lround(scale * 65536.0f));
                FT_Matrix mat{fixedScale, 0, 0, fixedScale};
                FT_Outline_Transform(&face.ftFace->glyph->outline, &mat);
            }
            puaVectorScaled = true;
        }
    }

    const FT_Render_Mode renderMode = face.hint.antialias ? FT_RENDER_MODE_NORMAL : FT_RENDER_MODE_MONO;
    if (face.ftFace->glyph->format != FT_GLYPH_FORMAT_BITMAP) {
        if (FT_Render_Glyph(face.ftFace->glyph, renderMode) != 0) {
            return {};
        }
    }

    FT_GlyphSlot slot = face.ftFace->glyph;
    const FT_Bitmap& bm = slot->bitmap;
    const int w = static_cast<int>(bm.width);
    const int h = static_cast<int>(bm.rows);
    if (w <= 0 || h <= 0 || !bm.buffer) {
        return m_atlas.insertGrayscale(key, 0, 0, 0, 0, nullptr);
    }

    int16_t bearingX = static_cast<int16_t>(slot->bitmap_left);
    int16_t bearingY = static_cast<int16_t>(slot->bitmap_top);

    if (bm.pixel_mode == FT_PIXEL_MODE_BGRA) {
        // Color bitmap strike / CBDT / SBIX: swizzle BGRA -> premultiplied RGBA8.
        std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
        for (int row = 0; row < h; ++row) {
            const uint8_t* srcRow = bm.buffer + row * std::abs(bm.pitch);
            GlyphAtlas::bgraToPremultipliedRgba(srcRow, rgba.data() + static_cast<size_t>(row) * w * 4, static_cast<size_t>(w), false);
        }

        // Resize fixed-size bitmap strikes (or oversized emoji) cleanly to cell box.
        if (face.isBitmapOnly || w > maxW || h > maxH) {
            float scaledW = static_cast<float>(w);
            float scaledH = static_cast<float>(h);
            constrainRect(scaledW, scaledH, static_cast<float>(maxW), static_cast<float>(maxH), scaledW, scaledH);
            const int dstW = std::max(1, static_cast<int>(std::lround(scaledW)));
            const int dstH = std::max(1, static_cast<int>(std::lround(scaledH)));
            if (dstW != w || dstH != h) {
                std::vector<uint8_t> scaled(static_cast<size_t>(dstW) * dstH * 4);
                scaleRgbaBilinear(rgba.data(), w, h, scaled.data(), dstW, dstH);
                const int16_t cx = static_cast<int16_t>((maxW - dstW) / 2);
                const int16_t cy = static_cast<int16_t>(m_metrics.baselinePx - (maxH - dstH) / 2);
                return m_atlas.insertRgba(key,
                                          static_cast<uint16_t>(dstW),
                                          static_cast<uint16_t>(dstH),
                                          cx,
                                          cy,
                                          true,
                                          scaled.data());
            }
        }

        return m_atlas.insertRgba(key,
                                  static_cast<uint16_t>(w),
                                  static_cast<uint16_t>(h),
                                  bearingX,
                                  bearingY,
                                  true,
                                  rgba.data());
    }

    // Extract 8-bit grayscale alpha coverage.
    std::vector<uint8_t> alpha(static_cast<size_t>(w) * h, 0);
    if (bm.pixel_mode == FT_PIXEL_MODE_GRAY) {
        for (int row = 0; row < h; ++row) {
            std::memcpy(alpha.data() + static_cast<size_t>(row) * w,
                        bm.buffer + row * std::abs(bm.pitch),
                        static_cast<size_t>(w));
        }
    } else if (bm.pixel_mode == FT_PIXEL_MODE_MONO) {
        for (int row = 0; row < h; ++row) {
            const uint8_t* srcRow = bm.buffer + row * std::abs(bm.pitch);
            uint8_t* dstRow = alpha.data() + static_cast<size_t>(row) * w;
            for (int col = 0; col < w; ++col) {
                const bool on = (srcRow[col >> 3] & (0x80u >> (col & 7))) != 0;
                dstRow[col] = on ? 255 : 0;
            }
        }
    } else if (bm.pixel_mode == FT_PIXEL_MODE_LCD) {
        const int logicalW = w / 3;
        alpha.assign(static_cast<size_t>(logicalW) * h, 0);
        for (int row = 0; row < h; ++row) {
            const uint8_t* srcRow = bm.buffer + row * std::abs(bm.pitch);
            uint8_t* dstRow = alpha.data() + static_cast<size_t>(row) * logicalW;
            for (int col = 0; col < logicalW; ++col) {
                const int sum = srcRow[col * 3 + 0] + srcRow[col * 3 + 1] + srcRow[col * 3 + 2];
                dstRow[col] = static_cast<uint8_t>((sum + 1) / 3);
            }
        }
        return m_atlas.insertGrayscale(key,
                                       static_cast<uint16_t>(logicalW),
                                       static_cast<uint16_t>(h),
                                       bearingX,
                                       bearingY,
                                       alpha.data());
    }

    // Constrain oversized PUA / Nerd-Font glyphs to spanCells * cellW_px x cellH_px
    // (fallback if non-scalable or rounding overflowed by 1px).
    if (isPua && (w > maxW || h > maxH)) {
        float scaledW = static_cast<float>(w);
        float scaledH = static_cast<float>(h);
        constrainRect(scaledW, scaledH, static_cast<float>(maxW), static_cast<float>(maxH), scaledW, scaledH);
        const int dstW = std::max(1, static_cast<int>(std::lround(scaledW)));
        const int dstH = std::max(1, static_cast<int>(std::lround(scaledH)));
        std::vector<uint8_t> srcRgba(static_cast<size_t>(w) * h * 4, 255);
        for (size_t i = 0; i < alpha.size(); ++i) {
            srcRgba[i * 4 + 3] = alpha[i];
        }
        std::vector<uint8_t> dstRgba(static_cast<size_t>(dstW) * dstH * 4);
        scaleRgbaBilinear(srcRgba.data(), w, h, dstRgba.data(), dstW, dstH);
        std::vector<uint8_t> dstAlpha(static_cast<size_t>(dstW) * dstH);
        for (size_t i = 0; i < dstAlpha.size(); ++i) {
            dstAlpha[i] = dstRgba[i * 4 + 3];
        }
        const int16_t cx = static_cast<int16_t>((maxW - dstW) / 2);
        const int16_t cy = static_cast<int16_t>(m_metrics.baselinePx - (maxH - dstH) / 2);
        return m_atlas.insertGrayscale(key,
                                       static_cast<uint16_t>(dstW),
                                       static_cast<uint16_t>(dstH),
                                       cx,
                                       cy,
                                       dstAlpha.data());
    }

    if (puaVectorScaled) {
        const int16_t cx = static_cast<int16_t>((maxW - w) / 2);
        const int16_t cy = static_cast<int16_t>(m_metrics.baselinePx - (maxH - h) / 2);
        return m_atlas.insertGrayscale(key,
                                       static_cast<uint16_t>(w),
                                       static_cast<uint16_t>(h),
                                       cx,
                                       cy,
                                       alpha.data());
    }

    return m_atlas.insertGrayscale(key,
                                   static_cast<uint16_t>(w),
                                   static_cast<uint16_t>(h),
                                   bearingX,
                                   bearingY,
                                   alpha.data());
}

void FontEngine::shapeRow(int rowY,
                          const std::vector<CellInput>& cells,
                          std::vector<ShapedGlyph>& outGlyphs) {
    if (cells.empty() || !m_primaryFaces[0]) {
        return;
    }

    const float cellW = static_cast<float>(m_metrics.cellWidthPx);
    const float cellH = static_cast<float>(m_metrics.cellHeightPx);
    const float baseline = static_cast<float>(m_metrics.baselinePx);
    const float yOrigin = static_cast<float>(rowY) * cellH;

    size_t i = 0;
    while (i < cells.size()) {
        const CellInput& c = cells[i];

        // Skip wide-character spacers and empty cells cleanly (no duplicate glyph).
        if (c.wide == GHOSTTY_CELL_WIDE_SPACER_TAIL ||
            c.wide == GHOSTTY_CELL_WIDE_SPACER_HEAD ||
            c.codepoints.isEmpty() ||
            c.codepoints[0] == 0) {
            ++i;
            continue;
        }

        const uint32_t firstCp = c.codepoints[0];

        // Minimal procedural box-drawing & block-element sprite fast-path (U+2500..U+259F).
        if (c.codepoints.size() == 1 && SpriteRenderer::isSpriteCodepoint(firstCp)) {
            const AtlasRegion region = rasterizeSprite(firstCp);
            if (region.valid && region.w > 0 && region.h > 0) {
                ShapedGlyph sg{};
                sg.posX = static_cast<float>(c.col) * cellW;
                sg.posY = yOrigin;
                sg.widthPx = cellW;
                sg.heightPx = cellH;
                sg.atlasX = region.x;
                sg.atlasY = region.y;
                sg.atlasW = region.w;
                sg.atlasH = region.h;
                sg.isColor = 0;
                sg.cellCol = c.col;
                sg.fgColor = c.fgColor;
                sg.bgColor = c.bgColor;
                outGlyphs.push_back(sg);
            }
            ++i;
            continue;
        }

        LoadedFace* const primaryForStyle = m_primaryFaces[static_cast<size_t>(c.fontStyle)];
        LoadedFace* runFace = nullptr;
        bool preferText = false;
        bool preferColor = false;
        if (c.codepoints.size() == 1 && firstCp < 128 &&
            primaryForStyle && primaryForStyle->asciiTableReady &&
            (firstCp == ' ' || primaryForStyle->asciiGlyphIds[firstCp] != 0)) {
            runFace = primaryForStyle;
        } else {
            detectVariationMode(c.codepoints, preferText, preferColor);
            runFace = resolveFallbackFace(firstCp, c.fontStyle, preferColor, preferText);
        }
        if (!runFace) {
            ++i;
            continue;
        }

        // Accumulate contiguous run sharing same (runKey, fontStyle, face, contiguous col)
        // and stopping at sprites, spacers, empty cells, or font changes.
        const size_t runStart = i;
        bool allPureAscii = true;
        bool anyLigatureTrigger = false;
        bool prevWasLigatureTrigger = false;
        const bool runIsPua = isPuaCodepoint(firstCp);
        const bool runHasPrimaryFace = (runFace == primaryForStyle);

        while (i < cells.size()) {
            const CellInput& cur = cells[i];
            if (cur.wide == GHOSTTY_CELL_WIDE_SPACER_TAIL ||
                cur.wide == GHOSTTY_CELL_WIDE_SPACER_HEAD ||
                cur.codepoints.isEmpty() ||
                cur.codepoints[0] == 0) {
                break;
            }
            if (cur.runKey != c.runKey || cur.fontStyle != c.fontStyle) {
                break;
            }
            if (cur.codepoints.size() == 1 && SpriteRenderer::isSpriteCodepoint(cur.codepoints[0])) {
                break;
            }
            // Isolate PUA icons into single-cell runs so Ghostty's 2-cell-when-followed-by-space
            // rule and crisp vector centering never collide with adjacent glyphs.
            if (i > runStart && (runIsPua || isPuaCodepoint(cur.codepoints[0]))) {
                break;
            }
            if (i > runStart) {
                const CellInput& prev = cells[i - 1];
                if (cur.col != prev.col + prev.spanCells) {
                    break;
                }
            }

            const bool isSingleAscii = (cur.codepoints.size() == 1 && cur.codepoints[0] < 128);
            LoadedFace* curFace = nullptr;
            if (isSingleAscii && runHasPrimaryFace && runFace->asciiTableReady &&
                (cur.codepoints[0] == ' ' || runFace->asciiGlyphIds[cur.codepoints[0]] != 0)) {
                curFace = runFace;
            } else {
                bool pt = false;
                bool pc = false;
                detectVariationMode(cur.codepoints, pt, pc);
                curFace = resolveFallbackFace(cur.codepoints[0], cur.fontStyle, pc, pt);
            }
            if (curFace != runFace) {
                break;
            }
            if (!isSingleAscii) {
                allPureAscii = false;
                prevWasLigatureTrigger = false;
            } else if (m_ligaturesEnabled) {
                const bool trig = isLigatureTrigger(static_cast<char>(cur.codepoints[0]));
                // Require two adjacent trigger chars so single '.', '/', '-', '_', ':' stay fast.
                if (trig && prevWasLigatureTrigger) {
                    anyLigatureTrigger = true;
                }
                prevWasLigatureTrigger = trig;
            }
            ++i;
        }

        const size_t runEnd = i;

        // ASCII fast-path (flat 128-entry glyph-ID + atlas cache, zero QHash/HarfBuzz overhead).
        if (allPureAscii && runHasPrimaryFace && runFace->asciiTableReady && !anyLigatureTrigger) {
            const uint16_t curCellW = static_cast<uint16_t>(m_metrics.cellWidthPx);
            const uint16_t curCellH = static_cast<uint16_t>(m_metrics.cellHeightPx);
            if (runFace->asciiAtlasGeneration != m_atlas.generation() ||
                runFace->asciiCellWidthPx != curCellW ||
                runFace->asciiCellHeightPx != curCellH) {
                runFace->asciiAtlasRegions.fill({});
                runFace->asciiAtlasGeneration = m_atlas.generation();
                runFace->asciiCellWidthPx = curCellW;
                runFace->asciiCellHeightPx = curCellH;
            }
            for (size_t k = runStart; k < runEnd; ++k) {
                const CellInput& cur = cells[k];
                const uint32_t cp = cur.codepoints[0];
                if (cp == ' ') continue;
                const uint32_t gid = runFace->asciiGlyphIds[cp];
                if (gid == 0) continue;
                AtlasRegion region{};
                if (cur.spanCells == 1) {
                    region = runFace->asciiAtlasRegions[cp];
                    if (!region.valid) {
                        region = ensureGlyphRasterized(*runFace, gid, cp, 1, false);
                        if (region.valid) {
                            if (runFace->asciiAtlasGeneration != m_atlas.generation()) {
                                runFace->asciiAtlasRegions.fill({});
                                runFace->asciiAtlasGeneration = m_atlas.generation();
                                runFace->asciiCellWidthPx = curCellW;
                                runFace->asciiCellHeightPx = curCellH;
                            }
                            runFace->asciiAtlasRegions[cp] = region;
                        }
                    }
                } else {
                    region = ensureGlyphRasterized(*runFace, gid, cp, cur.spanCells, false);
                }
                if (!region.valid || region.w == 0 || region.h == 0) continue;
                ShapedGlyph sg{};
                sg.posX = static_cast<float>(cur.col) * cellW + static_cast<float>(region.bearingX);
                sg.posY = yOrigin + baseline - static_cast<float>(region.bearingY);
                sg.widthPx = static_cast<float>(region.w);
                sg.heightPx = static_cast<float>(region.h);
                sg.atlasX = region.x;
                sg.atlasY = region.y;
                sg.atlasW = region.w;
                sg.atlasH = region.h;
                sg.isColor = region.isColor;
                sg.usedFastPath = 1;
                sg.cellCol = cur.col;
                sg.fgColor = cur.fgColor;
                sg.bgColor = cur.bgColor;
                outGlyphs.push_back(sg);
            }
            continue;
        }

        // HarfBuzz run shaping for non-ASCII, grapheme clusters, and ligature runs.
        if (!runFace->hbFont || !m_hbBuffer) {
            continue;
        }
        hb_buffer_reset(m_hbBuffer);
        for (size_t k = runStart; k < runEnd; ++k) {
            const CellInput& cur = cells[k];
            for (uint32_t cp : cur.codepoints) {
                hb_buffer_add(m_hbBuffer, cp, static_cast<unsigned int>(k - runStart));
            }
        }
        hb_buffer_guess_segment_properties(m_hbBuffer);
        hb_shape(runFace->hbFont, m_hbBuffer, nullptr, 0);

        unsigned int glyphCount = 0;
        const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(m_hbBuffer, &glyphCount);
        const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(m_hbBuffer, &glyphCount);

        const float runStartX = static_cast<float>(cells[runStart].col) * cellW;
        for (unsigned int g = 0; g < glyphCount; ++g) {
            const size_t relIdx = std::min<size_t>(infos[g].cluster, (runEnd - runStart) - 1);
            const CellInput& clusterCell = cells[runStart + relIdx];
            const uint32_t primaryCp = clusterCell.codepoints.isEmpty() ? 0 : clusterCell.codepoints[0];
            if (primaryCp == ' ' && glyphCount == (runEnd - runStart)) {
                continue;
            }
            const bool isColorGlyph = runFace->isColor && !preferText;
            const bool isPuaGlyph = isPuaCodepoint(primaryCp);

            // Ghostty 2-cell rule: let a 1-cell Nerd Font / PUA icon expand across 2 cells
            // when the cell immediately to its right is empty or a same-background space.
            uint8_t effectiveSpan = clusterCell.spanCells;
            if (isPuaGlyph && effectiveSpan == 1) {
                const size_t nextIdx = runStart + relIdx + 1;
                if (nextIdx >= cells.size()) {
                    effectiveSpan = 2;
                } else {
                    const CellInput& next = cells[nextIdx];
                    const bool gapRight = (next.col > clusterCell.col + 1);
                    const bool spaceSameBg = (next.col == clusterCell.col + 1) &&
                                             next.codepoints.size() == 1 &&
                                             next.codepoints[0] == ' ' &&
                                             next.bgColor == clusterCell.bgColor;
                    if (gapRight || spaceSameBg) {
                        effectiveSpan = 2;
                    }
                }
            }

            const AtlasRegion region = ensureGlyphRasterized(*runFace,
                                                             infos[g].codepoint,
                                                             primaryCp,
                                                             effectiveSpan,
                                                             isColorGlyph || preferColor);
            if (!region.valid || region.w == 0 || region.h == 0) {
                continue;
            }

            const float cellBaseX = static_cast<float>(clusterCell.col) * cellW;
            const float xOff = static_cast<float>(positions[g].x_offset) / 64.0f;
            const float yOff = static_cast<float>(positions[g].y_offset) / 64.0f;

            // Keep glyphs cleanly snapped on their cell column (or run anchor for ligatures).
            float drawX = (isPuaGlyph || runFace->isColor)
                              ? (cellBaseX + static_cast<float>(region.bearingX))
                              : (cellBaseX + xOff + static_cast<float>(region.bearingX));
            float drawY = yOrigin + baseline - yOff - static_cast<float>(region.bearingY);
            float drawW = static_cast<float>(region.w);
            float drawH = static_cast<float>(region.h);

            // Center PUA glyphs on exact integer pixels within their effective cell span.
            if (isPuaGlyph) {
                const float maxSpanW = cellW * static_cast<float>(effectiveSpan);
                if (drawW > maxSpanW || drawH > cellH) {
                    constrainRect(drawW, drawH, maxSpanW, cellH, drawW, drawH);
                }
                drawX = cellBaseX + std::floor((maxSpanW - drawW) * 0.5f);
                drawY = yOrigin + std::floor((cellH - drawH) * 0.5f);
            } else {
                Q_UNUSED(runStartX);
            }

            ShapedGlyph sg{};
            sg.posX = drawX;
            sg.posY = drawY;
            sg.widthPx = drawW;
            sg.heightPx = drawH;
            sg.atlasX = region.x;
            sg.atlasY = region.y;
            sg.atlasW = region.w;
            sg.atlasH = region.h;
            sg.isColor = region.isColor;
            sg.usedFastPath = 0;
            sg.cellCol = clusterCell.col;
            sg.fgColor = clusterCell.fgColor;
            sg.bgColor = clusterCell.bgColor;
            outGlyphs.push_back(sg);
        }
    }
}

} // namespace khostty::font
