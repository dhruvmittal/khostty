#version 440

layout(location = 0) in vec2 aPos;           // Unit quad vertex (0,0)..(1,1)
layout(location = 1) in vec4 aRect;          // x, y, w, h in physical pixels relative to snapped origin
layout(location = 2) in vec4 aColor;         // Straight sRGB RGBA (alpha premultiplied in frag or vert)
layout(location = 3) in vec4 aParams;        // x = mode (0=solid, 1=hollow border, 2=curly, 3=dotted, 4=dashed), y = border/period px, z = cellWidthPx, w = opacity

layout(std140, binding = 0) uniform Uniforms {
    mat4 uMvp;
    vec2 uAtlasSize;
    vec2 uGridOriginPx;
    float uDpr;
    float uMinContrast;
    float uOpacity;
    float uPad;
};

layout(location = 0) out vec2 vLocalUv;
layout(location = 1) out vec2 vRectSize;
layout(location = 2) out vec4 vColor;
layout(location = 3) out vec4 vParams;

void main() {
    vec2 physPos = uGridOriginPx + aRect.xy + aPos * aRect.zw;
    vec2 logicalPos = physPos / max(uDpr, 0.001);
    gl_Position = uMvp * vec4(logicalPos, 0.0, 1.0);

    vLocalUv = aPos;
    vRectSize = aRect.zw;
    vColor = aColor;
    vParams = vec4(aParams.xyz, aParams.w * uOpacity);
}
