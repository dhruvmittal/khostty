#version 440

layout(location = 0) in vec2 aPos;         // Unit quad vertex (0,0)..(1,1)
layout(location = 1) in vec4 aDestRect;    // x, y, w, h in physical pixels relative to snapped origin
layout(location = 2) in vec4 aAtlasRect;   // integer texel x, y, w, h in atlas
layout(location = 3) in vec4 aFgColor;     // straight sRGB RGBA
layout(location = 4) in vec4 aBgColor;     // straight sRGB RGBA (alpha = effective cell bg alpha)
layout(location = 5) in vec2 aFlags;       // x = isColor (0 or 1), y = opacity multiplier

layout(std140, binding = 0) uniform Uniforms {
    mat4 uMvp;
    vec2 uAtlasSize;
    vec2 uGridOriginPx;
    float uDpr;
    float uMinContrast;
    float uOpacity;
    float uPad;
};

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vFgLin;     // rgb = contrast-adjusted linear fg, a = fgAlpha * opacity
layout(location = 2) out vec4 vBgLin;     // rgb = linear bg, a = bgAlpha * opacity
layout(location = 3) out vec4 vLumParams; // x = fgL, y = bgL, z = fgSrgbL, w = bgSrgbL
layout(location = 4) out vec3 vFgSrgb;    // linearToSrgb(fgLin) for translucent bg path
layout(location = 5) out vec2 vFlags;     // x = isColor, y = opacity

vec3 srgbToLinear(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    vec3 lo = c / 12.92;
    vec3 hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(lo, hi, step(vec3(0.04045), c));
}

float linearToSrgbScalar(float c) {
    c = max(c, 0.0);
    return clamp((c <= 0.0031308) ? (c * 12.92) : (1.055 * pow(c, 1.0 / 2.4) - 0.055), 0.0, 1.0);
}

vec3 linearToSrgb(vec3 c) {
    c = max(c, vec3(0.0));
    vec3 lo = c * 12.92;
    vec3 hi = 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055;
    return clamp(mix(lo, hi, step(vec3(0.0031308), c)), 0.0, 1.0);
}

float relativeLuminance(vec3 linearRgb) {
    return dot(linearRgb, vec3(0.2126, 0.7152, 0.0722));
}

float wcagContrast(float l1, float l2) {
    float hi = max(l1, l2);
    float lo = min(l1, l2);
    return (hi + 0.05) / (lo + 0.05);
}

vec3 applyMinContrast(vec3 fgLin, vec3 bgLin, float minContrast) {
    if (minContrast <= 1.001) {
        return fgLin;
    }
    float fgL = relativeLuminance(fgLin);
    float bgL = relativeLuminance(bgLin);
    if (wcagContrast(fgL, bgL) >= minContrast) {
        return fgLin;
    }
    // Push toward white on dark background, or black on light background.
    float targetContrastWhite = wcagContrast(1.0, bgL);
    float targetContrastBlack = wcagContrast(0.0, bgL);
    vec3 target = (targetContrastWhite >= targetContrastBlack) ? vec3(1.0) : vec3(0.0);

    float lo = 0.0;
    float hi = 1.0;
    for (int i = 0; i < 8; ++i) {
        float mid = 0.5 * (lo + hi);
        vec3 cand = mix(fgLin, target, mid);
        if (wcagContrast(relativeLuminance(cand), bgL) >= minContrast) {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    return mix(fgLin, target, hi);
}

void main() {
    vec2 physPos = uGridOriginPx + aDestRect.xy + aPos * aDestRect.zw;
    vec2 logicalPos = physPos / max(uDpr, 0.001);
    gl_Position = uMvp * vec4(logicalPos, 0.0, 1.0);

    // Divide integer texel coordinates by per-frame uAtlasSize uniform
    // (immune to mid-frame atlas resize).
    vec2 texelPos = aAtlasRect.xy + aPos * aAtlasRect.zw;
    vUv = texelPos / max(uAtlasSize, vec2(1.0));

    float opacity = aFlags.y * uOpacity;
    vFlags = vec2(aFlags.x, opacity);

    if (aFlags.x > 0.5) {
        // Color emoji path only needs vUv and vFlags.
        vFgLin = vec4(0.0, 0.0, 0.0, opacity);
        vBgLin = vec4(0.0);
        vLumParams = vec4(0.0);
        vFgSrgb = vec3(0.0);
        return;
    }

    vec3 fgLin = srgbToLinear(aFgColor.rgb);
    vec3 bgLin = srgbToLinear(aBgColor.rgb);
    fgLin = applyMinContrast(fgLin, bgLin, uMinContrast);

    float fgL = relativeLuminance(fgLin);
    float bgL = relativeLuminance(bgLin);
    float fgSrgbL = linearToSrgbScalar(fgL);
    float bgSrgbL = linearToSrgbScalar(bgL);

    vFgLin = vec4(fgLin, aFgColor.a * opacity);
    vBgLin = vec4(bgLin, aBgColor.a * opacity);
    vLumParams = vec4(fgL, bgL, fgSrgbL, bgSrgbL);
    vFgSrgb = linearToSrgb(fgLin);
}
