#version 440

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vFgColor;
layout(location = 2) in vec4 vBgColor;
layout(location = 3) in vec2 vFlags; // x = isColor, y = opacity

layout(std140, binding = 0) uniform Uniforms {
    mat4 uMvp;
    vec2 uAtlasSize;
    vec2 uGridOriginPx;
    float uDpr;
    float uMinContrast;
    float uOpacity;
    float uPad;
};

layout(binding = 1) uniform sampler2D uAtlas;

layout(location = 0) out vec4 fragColor;

vec3 srgbToLinear(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    vec3 lo = c / 12.92;
    vec3 hi = pow((c + 0.055) / 1.055, vec3(2.4));
    return mix(lo, hi, step(vec3(0.04045), c));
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
    vec4 texel = texture(uAtlas, vUv);
    float opacity = vFlags.y;

    if (vFlags.x > 0.5) {
        // Color emoji: atlas stores premultiplied sRGB RGBA8.
        vec4 c = texel * opacity;
        if (c.a <= 0.0001) {
            discard;
        }
        fragColor = c;
        return;
    }

    float a = texel.a * vFgColor.a * opacity;
    if (a <= 0.0001) {
        discard;
    }

    // UNORM sRGB round-trip: sRGB -> linear -> WCAG min_contrast ->
    // Ghostty linear-corrected perceptual alpha -> linear -> sRGB -> premultiplied alpha.
    vec3 fgLin = srgbToLinear(vFgColor.rgb);
    vec3 bgLin = srgbToLinear(vBgColor.rgb);
    fgLin = applyMinContrast(fgLin, bgLin, uMinContrast);

    float fgL = relativeLuminance(fgLin);
    float bgL = relativeLuminance(bgLin);
    float blendA = a;
    if (abs(fgL - bgL) > 0.0001) {
        float fgSrgbL = linearToSrgb(vec3(fgL)).x;
        float bgSrgbL = linearToSrgb(vec3(bgL)).x;
        float targetSrgbL = mix(bgSrgbL, fgSrgbL, a);
        float targetLinL = srgbToLinear(vec3(targetSrgbL)).x;
        blendA = clamp((targetLinL - bgL) / (fgL - bgL), 0.0, 1.0);
    }

    if (vBgColor.a * opacity >= 0.999) {
        // Opaque cell background: blend in linear light with perceptual correction,
        // convert back to sRGB for Qt Quick's UNORM swapchain, and output solid
        // alpha = 1.0 so KWin blur NEVER bleeds through text.
        vec3 outSrgb = linearToSrgb(mix(bgLin, fgLin, blendA));
        fragColor = vec4(outSrgb, 1.0);
    } else {
        // Translucent terminal background: output premultiplied sRGB glyph color
        // with blend factor One / OneMinusSrcAlpha so solid glyph strokes achieve dst.a = 1.0.
        vec3 outSrgb = linearToSrgb(fgLin);
        fragColor = vec4(outSrgb * blendA, blendA);
    }
}
