#version 440

layout(location = 0) in vec2 vLocalUv;
layout(location = 1) in vec2 vRectSize;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec4 vParams; // x = mode, y = thickness/period, z = cellW, w = opacity

layout(location = 0) out vec4 fragColor;

void main() {
    int mode = int(vParams.x + 0.5);
    float cov = 1.0;

    if (mode == 1) {
        // Hollow block cursor border
        float px = vLocalUv.x * vRectSize.x;
        float py = vLocalUv.y * vRectSize.y;
        float border = max(1.0, vParams.y);
        bool onEdge = (px < border) || (px > vRectSize.x - border) ||
                      (py < border) || (py > vRectSize.y - border);
        cov = onEdge ? 1.0 : 0.0;
    } else if (mode == 2) {
        // Curly underline wave
        float px = vLocalUv.x * vRectSize.x;
        float py = vLocalUv.y * vRectSize.y;
        float period = max(4.0, vParams.z);
        float amp = max(1.0, vRectSize.y * 0.32);
        float mid = vRectSize.y * 0.5;
        float waveY = mid + sin((px / period) * 6.2831853) * amp;
        float halfThick = max(0.6, vParams.y * 0.5);
        cov = clamp(halfThick + 0.5 - abs(py - waveY), 0.0, 1.0);
    } else if (mode == 3) {
        // Dotted underline
        float px = vLocalUv.x * vRectSize.x;
        float stepPx = max(2.0, vParams.y * 2.0);
        float phase = mod(px, stepPx);
        cov = (phase < stepPx * 0.5) ? 1.0 : 0.0;
    } else if (mode == 4) {
        // Dashed underline
        float px = vLocalUv.x * vRectSize.x;
        float stepPx = max(4.0, vParams.z * 0.6);
        float phase = mod(px, stepPx);
        cov = (phase < stepPx * 0.6) ? 1.0 : 0.0;
    }

    float a = vColor.a * cov * vParams.w;
    if (a <= 0.0001) {
        discard;
    }
    // Premultiplied alpha output for TargetBlend(One, OneMinusSrcAlpha).
    fragColor = vec4(vColor.rgb * a, a);
}
