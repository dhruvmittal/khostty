#pragma once

#include <QColor>
#include <QMatrix4x4>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace khostty::render {

struct alignas(16) UniformBlock {
    float mvp[16]{};
    float atlasSize[2]{1024.0f, 1024.0f};
    float gridOriginPx[2]{0.0f, 0.0f};
    float dpr = 1.0f;
    float minContrast = 1.0f;
    float opacity = 1.0f;
    float pad = 0.0f;
};
static_assert(sizeof(UniformBlock) == 96, "UniformBlock must match std140 layout");

struct BgInstance {
    float rect[4]{};   // x, y, w, h in physical pixels
    float color[4]{};  // straight sRGB r, g, b, a
    float params[4]{}; // mode, thickness/border, cellWidthPx, opacity
};
static_assert(sizeof(BgInstance) == 48);

struct TextInstance {
    float destRect[4]{};  // x, y, w, h in physical pixels
    float atlasRect[4]{}; // integer texel x, y, w, h in atlas
    float fgColor[4]{};   // straight sRGB r, g, b, a
    float bgColor[4]{};   // straight sRGB r, g, b, a
    float flags[2]{};     // isColor (0 or 1), opacity
};
static_assert(sizeof(TextInstance) == 72);

enum BgMode : int {
    BgModeSolid = 0,
    BgModeHollowCursor = 1,
    BgModeCurlyUnderline = 2,
    BgModeDottedUnderline = 3,
    BgModeDashedUnderline = 4,
};

// CPU mirrors of the exact UNORM sRGB round-trip & WCAG min_contrast math in cell_text.frag.
inline float srgbChannelToLinear(float c) noexcept {
    c = std::clamp(c, 0.0f, 1.0f);
    return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

inline float linearChannelToSrgb(float c) noexcept {
    c = std::max(0.0f, c);
    return std::clamp((c <= 0.0031308f) ? (c * 12.92f) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f), 0.0f, 1.0f);
}

inline float relativeLuminance(float rLin, float gLin, float bLin) noexcept {
    return 0.2126f * rLin + 0.7152f * gLin + 0.0722f * bLin;
}

inline float wcagContrast(float l1, float l2) noexcept {
    const float hi = std::max(l1, l2);
    const float lo = std::min(l1, l2);
    return (hi + 0.05f) / (lo + 0.05f);
}

inline float linearCorrectedAlpha(float fgR, float fgG, float fgB,
                                  float bgR, float bgG, float bgB,
                                  float a) noexcept {
    const float fgL = relativeLuminance(srgbChannelToLinear(fgR),
                                        srgbChannelToLinear(fgG),
                                        srgbChannelToLinear(fgB));
    const float bgL = relativeLuminance(srgbChannelToLinear(bgR),
                                        srgbChannelToLinear(bgG),
                                        srgbChannelToLinear(bgB));
    if (std::fabs(fgL - bgL) <= 0.0001f) {
        return a;
    }
    const float fgSrgbL = linearChannelToSrgb(fgL);
    const float bgSrgbL = linearChannelToSrgb(bgL);
    const float targetSrgbL = bgSrgbL + (fgSrgbL - bgSrgbL) * a;
    const float targetLinL = srgbChannelToLinear(targetSrgbL);
    return std::clamp((targetLinL - bgL) / (fgL - bgL), 0.0f, 1.0f);
}

inline void colorToArray(const QColor& c, float out[4], float alphaOverride = -1.0f) noexcept {
    out[0] = static_cast<float>(c.redF());
    out[1] = static_cast<float>(c.greenF());
    out[2] = static_cast<float>(c.blueF());
    out[3] = (alphaOverride >= 0.0f) ? alphaOverride : static_cast<float>(c.alphaF());
}

} // namespace khostty::render
