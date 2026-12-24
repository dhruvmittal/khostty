#include "font/sprite_renderer.h"

#include <algorithm>
#include <cmath>

namespace khostty::font {

namespace {

enum LineWeight : uint8_t {
    None = 0,
    Light = 1,
    Heavy = 2,
    Double = 3,
};

struct BoxSpec {
    LineWeight left = None;
    LineWeight right = None;
    LineWeight up = None;
    LineWeight down = None;
};

void fillRect(std::vector<uint8_t>& buf, int w, int h, int x0, int y0, int x1, int y1, uint8_t val = 255) {
    x0 = std::clamp(x0, 0, w);
    x1 = std::clamp(x1, 0, w);
    y0 = std::clamp(y0, 0, h);
    y1 = std::clamp(y1, 0, h);
    for (int y = y0; y < y1; ++y) {
        uint8_t* row = buf.data() + static_cast<size_t>(y) * w;
        for (int x = x0; x < x1; ++x) {
            row[x] = std::max(row[x], val);
        }
    }
}

void drawDashedH(std::vector<uint8_t>& buf, int w, int h, int y0, int y1, int dashes) {
    const int step = std::max(1, w);
    for (int i = 0; i < dashes; ++i) {
        const int segStart = (i * step) / dashes;
        const int segEnd = ((i + 1) * step) / dashes;
        const int gap = std::max(1, (segEnd - segStart) / 4);
        fillRect(buf, w, h, segStart, y0, std::max(segStart + 1, segEnd - gap), y1);
    }
}

void drawDashedV(std::vector<uint8_t>& buf, int w, int h, int x0, int x1, int dashes) {
    const int step = std::max(1, h);
    for (int i = 0; i < dashes; ++i) {
        const int segStart = (i * step) / dashes;
        const int segEnd = ((i + 1) * step) / dashes;
        const int gap = std::max(1, (segEnd - segStart) / 4);
        fillRect(buf, w, h, x0, segStart, x1, std::max(segStart + 1, segEnd - gap));
    }
}

void drawDiagonal(std::vector<uint8_t>& buf, int w, int h, int thickness, bool slash) {
    const float halfT = std::max(0.6f, static_cast<float>(thickness) * 0.6f);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(w);
            const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(h);
            const float target = slash ? (1.0f - fx) : fx;
            const float distPx = std::fabs(fy - target) * std::hypot(static_cast<float>(w), static_cast<float>(h)) * 0.5f;
            if (distPx <= halfT + 0.5f) {
                const float cov = std::clamp(halfT + 0.5f - distPx, 0.0f, 1.0f);
                const uint8_t a = static_cast<uint8_t>(std::lround(cov * 255.0f));
                auto& dst = buf[static_cast<size_t>(y) * w + x];
                dst = std::max(dst, a);
            }
        }
    }
}

float distToSegment(float px, float py, float x0, float y0, float x1, float y1) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float lenSq = dx * dx + dy * dy;
    if (lenSq <= 1e-6f) {
        return std::hypot(px - x0, py - y0);
    }
    const float t = std::clamp(((px - x0) * dx + (py - y0) * dy) / lenSq, 0.0f, 1.0f);
    return std::hypot(px - (x0 + t * dx), py - (y0 + t * dy));
}

bool rasterizePowerline(uint32_t cp, int w, int h, int thickness, std::vector<uint8_t>& buf) {
    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);
    const float halfT = std::max(0.6f, static_cast<float>(thickness) * 0.55f);
    constexpr int kSub = 4;
    constexpr float kInvSub2 = 1.0f / static_cast<float>(kSub * kSub);

    const auto sampleFilled = [&](auto&& inside) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int hits = 0;
                for (int sy = 0; sy < kSub; ++sy) {
                    const float fy = (static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSub) / fh;
                    for (int sx = 0; sx < kSub; ++sx) {
                        const float fx = (static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSub) / fw;
                        if (inside(fx, fy)) {
                            ++hits;
                        }
                    }
                }
                buf[static_cast<size_t>(y) * w + x] =
                    static_cast<uint8_t>(std::lround(static_cast<float>(hits) * kInvSub2 * 255.0f));
            }
        }
    };

    const auto sampleStroke = [&](auto&& distPxFn) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                float cov = 0.0f;
                for (int sy = 0; sy < kSub; ++sy) {
                    const float py = static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) / kSub;
                    for (int sx = 0; sx < kSub; ++sx) {
                        const float px = static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) / kSub;
                        if (distPxFn(px, py) <= halfT) {
                            cov += kInvSub2;
                        }
                    }
                }
                buf[static_cast<size_t>(y) * w + x] =
                    static_cast<uint8_t>(std::lround(std::clamp(cov, 0.0f, 1.0f) * 255.0f));
            }
        }
    };

    const float halfH = fh * 0.5f;
    switch (cp) {
    case 0xE0B0: // Solid right-pointing triangle
        sampleFilled([](float fx, float fy) {
            return fx <= 1.0f - std::fabs(2.0f * fy - 1.0f);
        });
        // Guarantee flush solid left edge (zero seam with preceding segment).
        for (int y = 0; y < h; ++y) {
            buf[static_cast<size_t>(y) * w + 0] = 255;
        }
        return true;
    case 0xE0B1: // Thin right-pointing chevron
        sampleStroke([&](float px, float py) {
            return std::min(distToSegment(px, py, 0.0f, 0.0f, fw, halfH),
                            distToSegment(px, py, fw, halfH, 0.0f, fh));
        });
        return true;
    case 0xE0B2: // Solid left-pointing triangle
        sampleFilled([](float fx, float fy) {
            return fx >= std::fabs(2.0f * fy - 1.0f);
        });
        // Guarantee flush solid right edge (zero seam with following segment).
        for (int y = 0; y < h; ++y) {
            buf[static_cast<size_t>(y) * w + (w - 1)] = 255;
        }
        return true;
    case 0xE0B3: // Thin left-pointing chevron
        sampleStroke([&](float px, float py) {
            return std::min(distToSegment(px, py, fw, 0.0f, 0.0f, halfH),
                            distToSegment(px, py, 0.0f, halfH, fw, fh));
        });
        return true;
    case 0xE0B4: // Solid right half-ellipse
        sampleFilled([](float fx, float fy) {
            const float ny = 2.0f * fy - 1.0f;
            return (fx * fx + ny * ny) <= 1.0f;
        });
        return true;
    case 0xE0B5: // Thin right half-ellipse outline
        sampleStroke([&](float px, float py) {
            const float nx = px / fw;
            const float ny = (py / fh) * 2.0f - 1.0f;
            const float r = std::hypot(nx, ny);
            if (r <= 1e-5f) {
                return std::min(fw, halfH);
            }
            const float gx = nx / fw;
            const float gy = ny / halfH;
            const float gradLen = std::max(1e-5f, std::hypot(gx, gy));
            return std::fabs(r * r - 1.0f) / (2.0f * gradLen);
        });
        return true;
    case 0xE0B6: // Solid left half-ellipse
        sampleFilled([](float fx, float fy) {
            const float nx = 1.0f - fx;
            const float ny = 2.0f * fy - 1.0f;
            return (nx * nx + ny * ny) <= 1.0f;
        });
        return true;
    case 0xE0B7: // Thin left half-ellipse outline
        sampleStroke([&](float px, float py) {
            const float nx = 1.0f - (px / fw);
            const float ny = (py / fh) * 2.0f - 1.0f;
            const float r = std::hypot(nx, ny);
            if (r <= 1e-5f) {
                return std::min(fw, halfH);
            }
            const float gx = nx / fw;
            const float gy = ny / halfH;
            const float gradLen = std::max(1e-5f, std::hypot(gx, gy));
            return std::fabs(r * r - 1.0f) / (2.0f * gradLen);
        });
        return true;
    case 0xE0B8: // Solid lower-left diagonal triangle
        sampleFilled([](float fx, float fy) { return fx <= fy; });
        return true;
    case 0xE0B9: // Thin backslash diagonal
        drawDiagonal(buf, w, h, thickness, false);
        return true;
    case 0xE0BA: // Solid lower-right diagonal triangle
        sampleFilled([](float fx, float fy) { return (1.0f - fx) <= fy; });
        return true;
    case 0xE0BB: // Thin slash diagonal
        drawDiagonal(buf, w, h, thickness, true);
        return true;
    case 0xE0BC: // Solid upper-left diagonal triangle
        sampleFilled([](float fx, float fy) { return fx <= (1.0f - fy); });
        return true;
    case 0xE0BD: // Thin slash diagonal
        drawDiagonal(buf, w, h, thickness, true);
        return true;
    case 0xE0BE: // Solid upper-right diagonal triangle
        sampleFilled([](float fx, float fy) { return (1.0f - fx) <= (1.0f - fy); });
        return true;
    case 0xE0BF: // Thin backslash diagonal
        drawDiagonal(buf, w, h, thickness, false);
        return true;
    default:
        return false;
    }
}

void drawArcCorner(std::vector<uint8_t>& buf, int w, int h, int thickness, int cornerType) {
    // cornerType: 0 = down-right (U+256D), 1 = down-left (U+256E), 2 = up-left (U+256F), 3 = up-right (U+2570)
    const int cx = w / 2;
    const int cy = h / 2;
    const float t = static_cast<float>(std::max(1, thickness));
    const float r = std::max(t, static_cast<float>(std::min(w, h)) * 0.42f);

    float acx = static_cast<float>(cx);
    float acy = static_cast<float>(cy);
    if (cornerType == 0) { acx = cx + r; acy = cy + r; }
    else if (cornerType == 1) { acx = cx - r; acy = cy + r; }
    else if (cornerType == 2) { acx = cx - r; acy = cy - r; }
    else { acx = cx + r; acy = cy - r; }

    // Draw quarter arc
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const bool inQuad =
                (cornerType == 0 && px <= acx && py <= acy) ||
                (cornerType == 1 && px >= acx && py <= acy) ||
                (cornerType == 2 && px >= acx && py >= acy) ||
                (cornerType == 3 && px <= acx && py >= acy);
            if (!inQuad) continue;
            const float dist = std::fabs(std::hypot(px - acx, py - acy) - r);
            const float cov = std::clamp(t * 0.5f + 0.5f - dist, 0.0f, 1.0f);
            if (cov > 0.0f) {
                auto& dst = buf[static_cast<size_t>(y) * w + x];
                dst = std::max(dst, static_cast<uint8_t>(std::lround(cov * 255.0f)));
            }
        }
    }

    // Connect straight arms to exact cell edges
    const int x0 = cx - thickness / 2;
    const int x1 = x0 + thickness;
    const int y0 = cy - thickness / 2;
    const int y1 = y0 + thickness;
    if (cornerType == 0) {
        fillRect(buf, w, h, static_cast<int>(std::floor(acx)), y0, w, y1);
        fillRect(buf, w, h, x0, static_cast<int>(std::floor(acy)), x1, h);
    } else if (cornerType == 1) {
        fillRect(buf, w, h, 0, y0, static_cast<int>(std::ceil(acx)), y1);
        fillRect(buf, w, h, x0, static_cast<int>(std::floor(acy)), x1, h);
    } else if (cornerType == 2) {
        fillRect(buf, w, h, 0, y0, static_cast<int>(std::ceil(acx)), y1);
        fillRect(buf, w, h, x0, 0, x1, static_cast<int>(std::ceil(acy)));
    } else {
        fillRect(buf, w, h, static_cast<int>(std::floor(acx)), y0, w, y1);
        fillRect(buf, w, h, x0, 0, x1, static_cast<int>(std::ceil(acy)));
    }
}

void drawBox(std::vector<uint8_t>& buf, int w, int h, int lightT, BoxSpec s) {
    const int heavyT = std::max(lightT + 1, lightT * 2);
    const int cx = w / 2;
    const int cy = h / 2;

    const int lOff = lightT / 2;
    const int hOff = heavyT / 2;
    const int dGap = std::max(1, lightT);

    const int topY = (s.left == Double || s.right == Double) ? cy - dGap - lightT : (s.left == Heavy || s.right == Heavy) ? cy - hOff : cy - lOff;
    const int botY = (s.left == Double || s.right == Double) ? cy + dGap + lightT : (s.left == Heavy || s.right == Heavy) ? cy - hOff + heavyT : cy - lOff + lightT;
    const int leftX = (s.up == Double || s.down == Double) ? cx - dGap - lightT : (s.up == Heavy || s.down == Heavy) ? cx - hOff : cx - lOff;
    const int rightX = (s.up == Double || s.down == Double) ? cx + dGap + lightT : (s.up == Heavy || s.down == Heavy) ? cx - hOff + heavyT : cx - lOff + lightT;

    const auto drawH = [&](LineWeight wt, int x0, int x1) {
        if (wt == Light) {
            fillRect(buf, w, h, x0, cy - lOff, x1, cy - lOff + lightT);
        } else if (wt == Heavy) {
            fillRect(buf, w, h, x0, cy - hOff, x1, cy - hOff + heavyT);
        } else if (wt == Double) {
            fillRect(buf, w, h, x0, cy - dGap - lightT, x1, cy - dGap);
            fillRect(buf, w, h, x0, cy + dGap, x1, cy + dGap + lightT);
        }
    };

    const auto drawV = [&](LineWeight wt, int y0, int y1) {
        if (wt == Light) {
            fillRect(buf, w, h, cx - lOff, y0, cx - lOff + lightT, y1);
        } else if (wt == Heavy) {
            fillRect(buf, w, h, cx - hOff, y0, cx - hOff + heavyT, y1);
        } else if (wt == Double) {
            fillRect(buf, w, h, cx - dGap - lightT, y0, cx - dGap, y1);
            fillRect(buf, w, h, cx + dGap, y0, cx + dGap + lightT, y1);
        }
    };

    // Draw arms extending slightly through center so corners/junctions seal cleanly
    const int armRightEnd = (s.right != None) ? w : rightX;
    const int armLeftStart = (s.left != None) ? 0 : leftX;
    const int armDownEnd = (s.down != None) ? h : botY;
    const int armUpStart = (s.up != None) ? 0 : topY;

    if (s.left != None) {
        drawH(s.left, 0, s.right != None ? armRightEnd : rightX);
    }
    if (s.right != None) {
        drawH(s.right, s.left != None ? armLeftStart : leftX, w);
    }
    if (s.up != None) {
        drawV(s.up, 0, s.down != None ? armDownEnd : botY);
    }
    if (s.down != None) {
        drawV(s.down, s.up != None ? armUpStart : topY, h);
    }

    // Clear hollow center between double lines when connecting perpendicular double lines
    if (s.left == Double && s.up == Double && s.right == None && s.down == None) {
        fillRect(buf, w, h, leftX, topY, cx + dGap, cy + dGap, 0);
    }
}

BoxSpec boxTable(uint32_t cp) {
    using enum LineWeight;
    switch (cp) {
    case 0x2500: return {Light, Light, None, None};
    case 0x2501: return {Heavy, Heavy, None, None};
    case 0x2502: return {None, None, Light, Light};
    case 0x2503: return {None, None, Heavy, Heavy};
    case 0x250C: return {None, Light, None, Light};
    case 0x250D: return {None, Heavy, None, Light};
    case 0x250E: return {None, Light, None, Heavy};
    case 0x250F: return {None, Heavy, None, Heavy};
    case 0x2510: return {Light, None, None, Light};
    case 0x2511: return {Heavy, None, None, Light};
    case 0x2512: return {Light, None, None, Heavy};
    case 0x2513: return {Heavy, None, None, Heavy};
    case 0x2514: return {None, Light, Light, None};
    case 0x2515: return {None, Heavy, Light, None};
    case 0x2516: return {None, Light, Heavy, None};
    case 0x2517: return {None, Heavy, Heavy, None};
    case 0x2518: return {Light, None, Light, None};
    case 0x2519: return {Heavy, None, Light, None};
    case 0x251A: return {Light, None, Heavy, None};
    case 0x251B: return {Heavy, None, Heavy, None};
    case 0x251C: return {None, Light, Light, Light};
    case 0x251D: return {None, Heavy, Light, Light};
    case 0x251E: return {None, Light, Heavy, Light};
    case 0x251F: return {None, Light, Light, Heavy};
    case 0x2520: return {None, Light, Heavy, Heavy};
    case 0x2521: return {None, Heavy, Heavy, Light};
    case 0x2522: return {None, Heavy, Light, Heavy};
    case 0x2523: return {None, Heavy, Heavy, Heavy};
    case 0x2524: return {Light, None, Light, Light};
    case 0x2525: return {Heavy, None, Light, Light};
    case 0x2526: return {Light, None, Heavy, Light};
    case 0x2527: return {Light, None, Light, Heavy};
    case 0x2528: return {Light, None, Heavy, Heavy};
    case 0x2529: return {Heavy, None, Heavy, Light};
    case 0x252A: return {Heavy, None, Light, Heavy};
    case 0x252B: return {Heavy, None, Heavy, Heavy};
    case 0x252C: return {Light, Light, None, Light};
    case 0x252D: return {Heavy, Light, None, Light};
    case 0x252E: return {Light, Heavy, None, Light};
    case 0x252F: return {Heavy, Heavy, None, Light};
    case 0x2530: return {Light, Light, None, Heavy};
    case 0x2531: return {Heavy, Light, None, Heavy};
    case 0x2532: return {Light, Heavy, None, Heavy};
    case 0x2533: return {Heavy, Heavy, None, Heavy};
    case 0x2534: return {Light, Light, Light, None};
    case 0x2535: return {Heavy, Light, Light, None};
    case 0x2536: return {Light, Heavy, Light, None};
    case 0x2537: return {Heavy, Heavy, Light, None};
    case 0x2538: return {Light, Light, Heavy, None};
    case 0x2539: return {Heavy, Light, Heavy, None};
    case 0x253A: return {Light, Heavy, Heavy, None};
    case 0x253B: return {Heavy, Heavy, Heavy, None};
    case 0x253C: return {Light, Light, Light, Light};
    case 0x253D: return {Heavy, Light, Light, Light};
    case 0x253E: return {Light, Heavy, Light, Light};
    case 0x253F: return {Heavy, Heavy, Light, Light};
    case 0x2540: return {Light, Light, Heavy, Light};
    case 0x2541: return {Light, Light, Light, Heavy};
    case 0x2542: return {Light, Light, Heavy, Heavy};
    case 0x2543: return {Heavy, Light, Heavy, Light};
    case 0x2544: return {Light, Heavy, Heavy, Light};
    case 0x2545: return {Heavy, Light, Light, Heavy};
    case 0x2546: return {Light, Heavy, Light, Heavy};
    case 0x2547: return {Heavy, Heavy, Heavy, Light};
    case 0x2548: return {Heavy, Heavy, Light, Heavy};
    case 0x2549: return {Heavy, Light, Heavy, Heavy};
    case 0x254A: return {Light, Heavy, Heavy, Heavy};
    case 0x254B: return {Heavy, Heavy, Heavy, Heavy};
    // Double & mixed box drawing
    case 0x2550: return {Double, Double, None, None};
    case 0x2551: return {None, None, Double, Double};
    case 0x2552: return {None, Double, None, Light};
    case 0x2553: return {None, Light, None, Double};
    case 0x2554: return {None, Double, None, Double};
    case 0x2555: return {Double, None, None, Light};
    case 0x2556: return {Light, None, None, Double};
    case 0x2557: return {Double, None, None, Double};
    case 0x2558: return {None, Double, Light, None};
    case 0x2559: return {None, Light, Double, None};
    case 0x255A: return {None, Double, Double, None};
    case 0x255B: return {Double, None, Light, None};
    case 0x255C: return {Light, None, Double, None};
    case 0x255D: return {Double, None, Double, None};
    case 0x255E: return {None, Double, Light, Light};
    case 0x255F: return {None, Light, Double, Double};
    case 0x2560: return {None, Double, Double, Double};
    case 0x2561: return {Double, None, Light, Light};
    case 0x2562: return {Light, None, Double, Double};
    case 0x2563: return {Double, None, Double, Double};
    case 0x2564: return {Double, Double, None, Light};
    case 0x2565: return {Light, Light, None, Double};
    case 0x2566: return {Double, Double, None, Double};
    case 0x2567: return {Double, Double, Light, None};
    case 0x2568: return {Light, Light, Double, None};
    case 0x2569: return {Double, Double, Double, None};
    case 0x256A: return {Double, Double, Light, Light};
    case 0x256B: return {Light, Light, Double, Double};
    case 0x256C: return {Double, Double, Double, Double};
    // Half lines
    case 0x2574: return {Light, None, None, None};
    case 0x2575: return {None, None, Light, None};
    case 0x2576: return {None, Light, None, None};
    case 0x2577: return {None, None, None, Light};
    case 0x2578: return {Heavy, None, None, None};
    case 0x2579: return {None, None, Heavy, None};
    case 0x257A: return {None, Heavy, None, None};
    case 0x257B: return {None, None, None, Heavy};
    case 0x257C: return {Light, Heavy, None, None};
    case 0x257D: return {None, None, Light, Heavy};
    case 0x257E: return {Heavy, Light, None, None};
    case 0x257F: return {None, None, Heavy, Light};
    default: return {};
    }
}

} // namespace

bool SpriteRenderer::rasterize(uint32_t cp,
                               int cellWidthPx,
                               int cellHeightPx,
                               int thicknessPx,
                               std::vector<uint8_t>& outAlpha) {
    if (!isSpriteCodepoint(cp) || cellWidthPx <= 0 || cellHeightPx <= 0) {
        return false;
    }

    const int w = cellWidthPx;
    const int h = cellHeightPx;
    const int t = std::max(1, thicknessPx);
    const int heavyT = std::max(t + 1, t * 2);
    const int cx = w / 2;
    const int cy = h / 2;

    outAlpha.assign(static_cast<size_t>(w) * h, 0);

    // Powerline separators U+E0B0..U+E0BF
    if (cp >= 0xE0B0u && cp <= 0xE0BFu) {
        return rasterizePowerline(cp, w, h, t, outAlpha);
    }

    // Block elements U+2580..U+259F
    if (cp >= 0x2580u && cp <= 0x259Fu) {
        const int halfY = (h + 1) / 2;
        const int halfX = (w + 1) / 2;
        switch (cp) {
        case 0x2580: fillRect(outAlpha, w, h, 0, 0, w, halfY); return true; // Upper half
        case 0x2581: case 0x2582: case 0x2583: case 0x2584:
        case 0x2585: case 0x2586: case 0x2587: case 0x2588: {
            const int eighths = static_cast<int>(cp - 0x2580u);
            const int y0 = (eighths == 8) ? 0 : h - std::max(1, (h * eighths + 4) / 8);
            fillRect(outAlpha, w, h, 0, y0, w, h);
            return true;
        }
        case 0x2589: case 0x258A: case 0x258B: case 0x258C:
        case 0x258D: case 0x258E: case 0x258F: {
            const int eighths = 8 - static_cast<int>(cp - 0x2588u);
            const int x1 = std::max(1, (w * eighths + 4) / 8);
            fillRect(outAlpha, w, h, 0, 0, x1, h);
            return true;
        }
        case 0x2590: fillRect(outAlpha, w, h, halfX, 0, w, h); return true; // Right half
        case 0x2591: fillRect(outAlpha, w, h, 0, 0, w, h, 64); return true;  // Light shade (25%)
        case 0x2592: fillRect(outAlpha, w, h, 0, 0, w, h, 128); return true; // Medium shade (50%)
        case 0x2593: fillRect(outAlpha, w, h, 0, 0, w, h, 191); return true; // Dark shade (75%)
        case 0x2594: fillRect(outAlpha, w, h, 0, 0, w, std::max(1, (h + 4) / 8)); return true; // Upper 1/8
        case 0x2595: fillRect(outAlpha, w, h, w - std::max(1, (w + 4) / 8), 0, w, h); return true; // Right 1/8
        case 0x2596: fillRect(outAlpha, w, h, 0, halfY, halfX, h); return true;
        case 0x2597: fillRect(outAlpha, w, h, halfX, halfY, w, h); return true;
        case 0x2598: fillRect(outAlpha, w, h, 0, 0, halfX, halfY); return true;
        case 0x2599:
            fillRect(outAlpha, w, h, 0, 0, halfX, h);
            fillRect(outAlpha, w, h, halfX, halfY, w, h);
            return true;
        case 0x259A:
            fillRect(outAlpha, w, h, 0, 0, halfX, halfY);
            fillRect(outAlpha, w, h, halfX, halfY, w, h);
            return true;
        case 0x259B:
            fillRect(outAlpha, w, h, 0, 0, w, halfY);
            fillRect(outAlpha, w, h, 0, halfY, halfX, h);
            return true;
        case 0x259C:
            fillRect(outAlpha, w, h, 0, 0, w, halfY);
            fillRect(outAlpha, w, h, halfX, halfY, w, h);
            return true;
        case 0x259D: fillRect(outAlpha, w, h, halfX, 0, w, halfY); return true;
        case 0x259E:
            fillRect(outAlpha, w, h, halfX, 0, w, halfY);
            fillRect(outAlpha, w, h, 0, halfY, halfX, h);
            return true;
        case 0x259F:
            fillRect(outAlpha, w, h, halfX, 0, w, h);
            fillRect(outAlpha, w, h, 0, halfY, halfX, h);
            return true;
        default:
            return false;
        }
    }

    // Dashed box lines
    switch (cp) {
    case 0x2504: drawDashedH(outAlpha, w, h, cy - t / 2, cy - t / 2 + t, 3); return true;
    case 0x2505: drawDashedH(outAlpha, w, h, cy - heavyT / 2, cy - heavyT / 2 + heavyT, 3); return true;
    case 0x2506: drawDashedV(outAlpha, w, h, cx - t / 2, cx - t / 2 + t, 3); return true;
    case 0x2507: drawDashedV(outAlpha, w, h, cx - heavyT / 2, cx - heavyT / 2 + heavyT, 3); return true;
    case 0x2508: drawDashedH(outAlpha, w, h, cy - t / 2, cy - t / 2 + t, 4); return true;
    case 0x2509: drawDashedH(outAlpha, w, h, cy - heavyT / 2, cy - heavyT / 2 + heavyT, 4); return true;
    case 0x250A: drawDashedV(outAlpha, w, h, cx - t / 2, cx - t / 2 + t, 4); return true;
    case 0x250B: drawDashedV(outAlpha, w, h, cx - heavyT / 2, cx - heavyT / 2 + heavyT, 4); return true;
    case 0x254C: drawDashedH(outAlpha, w, h, cy - t / 2, cy - t / 2 + t, 2); return true;
    case 0x254D: drawDashedH(outAlpha, w, h, cy - heavyT / 2, cy - heavyT / 2 + heavyT, 2); return true;
    case 0x254E: drawDashedV(outAlpha, w, h, cx - t / 2, cx - t / 2 + t, 2); return true;
    case 0x254F: drawDashedV(outAlpha, w, h, cx - heavyT / 2, cx - heavyT / 2 + heavyT, 2); return true;
    // Rounded corners
    case 0x256D: drawArcCorner(outAlpha, w, h, t, 0); return true;
    case 0x256E: drawArcCorner(outAlpha, w, h, t, 1); return true;
    case 0x256F: drawArcCorner(outAlpha, w, h, t, 2); return true;
    case 0x2570: drawArcCorner(outAlpha, w, h, t, 3); return true;
    // Diagonals
    case 0x2571: drawDiagonal(outAlpha, w, h, t, true); return true;
    case 0x2572: drawDiagonal(outAlpha, w, h, t, false); return true;
    case 0x2573:
        drawDiagonal(outAlpha, w, h, t, true);
        drawDiagonal(outAlpha, w, h, t, false);
        return true;
    default:
        break;
    }

    const BoxSpec spec = boxTable(cp);
    if (spec.left != None || spec.right != None || spec.up != None || spec.down != None) {
        drawBox(outAlpha, w, h, t, spec);
        return true;
    }
    return false;
}

} // namespace khostty::font
