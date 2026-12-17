//! #version 330 core
// Desktop (#version 330 core) or WebGL 2 (#version 300 es) header is prepended by BlockCanvasRenderer.cpp
in vec2 vPixelPos;

uniform vec4  uBodyRect;
uniform vec4  uHeaderRect;
uniform vec4  uSpineRect;
uniform vec4  uFooterRect;
uniform vec4  uColor;
uniform int   uBlockKind; // 0 = Statement, 1 = Container, 2 = Hat
uniform float uRadius;
uniform float uFillet;
uniform float uZoom;
uniform float uSelected;
uniform float uHovered;
uniform float uDragged;
uniform float uIsSnapBar;
uniform float uTime;

out vec4 fragColor;

float dot2(vec2 v) { return dot(v, v); }

float sdSegment(vec2 p, vec2 a, vec2 b)
{
    vec2 pa = p - a, ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0);
    return length(pa - ba * h);
}

float sdBoxRect(vec2 point, vec4 rect, float radius)
{
    vec2 center   = 0.5 * (rect.xy + rect.zw);
    vec2 halfSize = 0.5 * (rect.zw - rect.xy);
    float safeR   = min(radius, min(halfSize.x, halfSize.y));
    vec2 q        = abs(point - center) - halfSize + safeR;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - safeR;
}

// Symmetric trapezoid SDF for crisp Blockly puzzle tabs & sockets :3
float sdTrapezoid(vec2 p, float r1, float r2, float he)
{
    vec2 k1 = vec2(r2, he);
    vec2 k2 = vec2(r2 - r1, 2.0 * he);
    p.x = abs(p.x);
    vec2 ca = vec2(p.x - min(p.x, (p.y < 0.0) ? r1 : r2), abs(p.y) - he);
    vec2 cb = p - k1 + k2 * clamp(dot(k1 - p, k2) / dot2(k2), 0.0, 1.0);
    float s = (cb.x < 0.0 && ca.y < 0.0) ? -1.0 : 1.0;
    return s * sqrt(min(dot2(ca), dot2(cb)));
}

float opSmoothUnion(float d1, float d2, float k)
{
    if (k <= 0.01) return min(d1, d2);
    float h = clamp(0.5 + 0.5 * (d2 - d1) / k, 0.0, 1.0);
    return mix(d2, d1, h) - k * h * (1.0 - h);
}

float opSmoothSubtract(float d1, float d2, float k)
{
    if (k <= 0.01) return max(d1, -d2);
    float h = clamp(0.5 - 0.5 * (d2 + d1) / k, 0.0, 1.0);
    return mix(d1, -d2, h) + k * h * (1.0 - h);
}

float sdShape(vec2 p)
{
    float r1Tab        = 14.01 * uZoom;
    float r1Sock       = 10.62 * uZoom;
    float r2           = 6.5   * uZoom;
    float tabHe        = 6.2   * uZoom;
    float sockHe       = 3.4   * uZoom;
    float notchX       = 28.0  * uZoom;
    float cornerSmooth = 1.0   * uZoom;

    float d     = 0.0;
    float leftX = 0.0;
    float topY  = 0.0;
    float botY  = 0.0;

    if (uBlockKind == 0) // Statement
    {
        d     = sdBoxRect(p, uBodyRect, 0.0);
        leftX = uBodyRect.x;
        topY  = uBodyRect.y;
        botY  = uBodyRect.w;
    }
    else if (uBlockKind == 1) // Container
    {
        leftX = uHeaderRect.x;
        topY  = uHeaderRect.y;
        botY  = uFooterRect.w;

        vec4 fullBox = vec4(leftX, topY, uHeaderRect.z, botY);
        float dOuter = sdBoxRect(p, fullBox, 0.0);

        float spineW   = uSpineRect.z - uSpineRect.x;
        vec4 mouthRect = vec4(leftX + spineW, uHeaderRect.w, uHeaderRect.z + 24.0 * uZoom, uFooterRect.y);
        float dMouth   = sdBoxRect(p, mouthRect, 0.0);
        d = max(dOuter, -dMouth);

        float dInnerTab = sdTrapezoid(p - vec2(leftX + spineW + notchX, uHeaderRect.w - 0.4 * uZoom), r1Tab, r2, tabHe);
        d = opSmoothUnion(d, dInnerTab, cornerSmooth);

        float dFooterSocket = sdTrapezoid(p - vec2(leftX + spineW + notchX, uFooterRect.y + 2.4 * uZoom), r1Sock, r2, sockHe);
        d = opSmoothSubtract(d, dFooterSocket, cornerSmooth);
    }
    else // Hat ("On launch" -- rounded arch top, NO top socket! :3)
    {
        leftX = uBodyRect.x;
        topY  = uBodyRect.y;
        botY  = uBodyRect.w;

        vec4 baseRect = vec4(leftX, topY + 10.0 * uZoom, uBodyRect.z, botY);
        d = sdBoxRect(p, baseRect, 0.0);

        float archRight = min(uBodyRect.z, leftX + max(96.0 * uZoom, (uBodyRect.z - leftX) * 0.72));
        vec4 archRect   = vec4(leftX, topY, archRight, topY + 26.0 * uZoom);
        float dArch     = sdBoxRect(p, archRect, 12.0 * uZoom);
        d = opSmoothUnion(d, dArch, 2.0 * uZoom);
    }

    // Bottom puzzle tab protruding down from bottom edge
    float dBotTab = sdTrapezoid(p - vec2(leftX + notchX, botY - 0.4 * uZoom), r1Tab, r2, tabHe);
    d = opSmoothUnion(d, dBotTab, cornerSmooth);

    // Top puzzle socket (Statements & Containers only; Hats never snap below!)
    if (uBlockKind != 2)
    {
        float dTopSocket = sdTrapezoid(p - vec2(leftX + notchX, topY + 2.4 * uZoom), r1Sock, r2, sockHe);
        d = opSmoothSubtract(d, dTopSocket, cornerSmooth);
    }

    return d + 1.2 * uZoom;
}

void main()
{
    // Traces the exact 2.2px-thick empty moat between blocks
    if (uIsSnapBar > 0.5)
    {
        float x0    = uBodyRect.x + 1.2 * uZoom;
        float x1    = uBodyRect.z - 1.2 * uZoom;
        float barY  = uBodyRect.y;
        float notch = uBodyRect.x + 28.0 * uZoom;

        vec2 p0 = vec2(x0, barY);
        vec2 p1 = vec2(min(notch - 10.01 * uZoom, x1), barY);
        vec2 p2 = vec2(min(notch - 6.5   * uZoom, x1), barY + 5.8 * uZoom);
        vec2 p3 = vec2(min(notch + 6.5   * uZoom, x1), barY + 5.8 * uZoom);
        vec2 p4 = vec2(min(notch + 10.01 * uZoom, x1), barY);
        vec2 p5 = vec2(x1, barY);

        float dLine = min(sdSegment(vPixelPos, p0, p1),
                      min(sdSegment(vPixelPos, p1, p2),
                      min(sdSegment(vPixelPos, p2, p3),
                      min(sdSegment(vPixelPos, p3, p4),
                          sdSegment(vPixelPos, p4, p5)))));

        // Trim rounded segment caps cleanly at [x0, x1] so ends stay flush with the top block!
        float dSnap  = max(dLine - 1.1 * uZoom, max(x0 - vPixelPos.x, vPixelPos.x - x1));
        float aaSnap = max(fwidth(dSnap), 0.75);
        float fill   = smoothstep(aaSnap, -aaSnap, dSnap);
        if (fill < 0.004) discard;
        fragColor = vec4(0.0, 1.0, 1.0, fill);
        return;
    }

    float d  = sdShape(vPixelPos);
    float aa = max(fwidth(d), 0.75);

    // Hover/selection outline
    float bodyMask    = smoothstep(aa, -aa, d);
    float borderThick = (uSelected > 0.5) ? (1.6 * uZoom) : ((uHovered > 0.5) ? (1.0 * uZoom) : 0.0);
    float borderMask  = (borderThick > 0.0) ? (smoothstep(aa, -aa, abs(d) - borderThick) * bodyMask) : 0.0;
    vec3  borderCol   = mix(vec3(0.0, 1.0, 1.0), vec3(0, 1.0, 1.0), uSelected);

    vec3  rgb   = mix(uColor.rgb, borderCol, borderMask);
    float alpha = bodyMask * uColor.a;

    if (alpha < 0.004)
        discard;

    fragColor = vec4(rgb, alpha);
}