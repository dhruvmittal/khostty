#version 440

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vFgLin;     // rgb = contrast-adjusted linear fg, a = fgAlpha * opacity
layout(location = 2) in vec4 vBgLin;     // rgb = linear bg, a = bgAlpha * opacity
layout(location = 3) in vec4 vLumParams; // x = fgL, y = bgL, z = fgSrgbL, w = bgSrgbL
layout(location = 4) in vec3 vFgSrgb;    // linearToSrgb(fgLin) for translucent bg path
layout(location = 5) in vec2 vFlags;     // x = isColor, y = opacity

layout(binding = 1) uniform sampler2D uAtlas;

layout(location = 0) out vec4 fragColor;

float srgbToLinearScalar(float c) {
    c = clamp(c, 0.0, 1.0);
    return (c <= 0.04045) ? (c / 12.92) : pow((c + 0.055) / 1.055, 2.4);
}

vec3 linearToSrgb(vec3 c) {
    c = max(c, vec3(0.0));
    vec3 lo = c * 12.92;
    vec3 hi = 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055;
    return clamp(mix(lo, hi, step(vec3(0.0031308), c)), 0.0, 1.0);
}

void main() {
    vec4 texel = texture(uAtlas, vUv);

    if (vFlags.x > 0.5) {
        // Color emoji: atlas stores premultiplied sRGB RGBA8.
        vec4 c = texel * vFlags.y;
        if (c.a <= 0.0001) {
            discard;
        }
        fragColor = c;
        return;
    }

    float a = texel.a * vFgLin.a;
    if (a <= 0.0001) {
        discard;
    }

    // Ghostty linear-corrected perceptual alpha using vertex-hoisted luminance values.
    float fgL = vLumParams.x;
    float bgL = vLumParams.y;
    float blendA = a;
    if (abs(fgL - bgL) > 0.0001) {
        float targetSrgbL = mix(vLumParams.w, vLumParams.z, a);
        float targetLinL = srgbToLinearScalar(targetSrgbL);
        blendA = clamp((targetLinL - bgL) / (fgL - bgL), 0.0, 1.0);
    }

    if (vBgLin.a >= 0.999) {
        // Opaque cell background: blend in linear light with perceptual correction,
        // convert back to sRGB for Qt Quick's UNORM swapchain, and output solid
        // alpha = 1.0 so KWin blur NEVER bleeds through text.
        vec3 outSrgb = linearToSrgb(mix(vBgLin.rgb, vFgLin.rgb, blendA));
        fragColor = vec4(outSrgb, 1.0);
    } else {
        // Translucent terminal background: output premultiplied sRGB glyph color
        // with blend factor One / OneMinusSrcAlpha so solid glyph strokes achieve dst.a = 1.0.
        fragColor = vec4(vFgSrgb * blendA, blendA);
    }
}
