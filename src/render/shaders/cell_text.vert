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
layout(location = 1) out vec4 vFgColor;
layout(location = 2) out vec4 vBgColor;
layout(location = 3) out vec2 vFlags;

void main() {
    vec2 physPos = uGridOriginPx + aDestRect.xy + aPos * aDestRect.zw;
    vec2 logicalPos = physPos / max(uDpr, 0.001);
    gl_Position = uMvp * vec4(logicalPos, 0.0, 1.0);

    // Divide integer texel coordinates by per-frame uAtlasSize uniform
    // (immune to mid-frame atlas resize).
    vec2 texelPos = aAtlasRect.xy + aPos * aAtlasRect.zw;
    vUv = texelPos / max(uAtlasSize, vec2(1.0));

    vFgColor = aFgColor;
    vBgColor = aBgColor;
    vFlags = vec2(aFlags.x, aFlags.y * uOpacity);
}
