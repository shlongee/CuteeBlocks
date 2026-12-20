//! #version 330 core
// Desktop (#version 330 core) or WebGL 2 (#version 300 es) header is prepended by BlockCanvasRenderer.cpp
in vec2 vPixelPos;

uniform vec4  uBodyRect;
uniform vec4  uHeaderRect;
uniform vec4  uSpineRect;
uniform vec4  uFooterRect;
uniform vec4  uBranchBars[16];    // Divider bars for branches 1..N-1 (uBranchBars[0] unused)
uniform vec2  uBranchMouths[16];  // x = mouthTopY, y = mouthBotY for each branch 0..N-1
uniform int   uBranchCount;
uniform vec4  uColor;
uniform vec4  uAccentColor;
uniform int   uBlockKind;   // 0 = Statement, 1 = Container, 2 = Hat, 3 = Cap, 4 = Reporter
uniform int   uValueShape;  // 0 = Capsule (Number), 1 = Hexagon (Bool), 2 = String, 3 = Color, 4 = Octagon (Vec/Struct), 5 = Tag (Resource/List)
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

// Pointed horizontal hexagon SDF for Boolean blocks < ... >
float sdPointedHex(vec2 point, vec4 rect)
{
    vec2 center = 0.5 * (rect.xy + rect.zw);
    vec2 hs     = max(0.5 * (rect.zw - rect.xy) - 0.6 * uZoom, vec2(1.0));
    float tip   = min(hs.y * 0.85, hs.x * 0.45);
    vec2 q      = abs(point - center);

    vec2 a = vec2(hs.x - tip, hs.y);
    vec2 b = vec2(hs.x, 0.0);
    float dTop  = sdSegment(q, vec2(0.0, hs.y), a);
    float dDiag = sdSegment(q, a, b);

    bool inside = (q.y < hs.y) && (dot(q - a, vec2(hs.y, tip)) < 0.0);
    return (inside ? -1.0 : 1.0) * min(dTop, dDiag) - 0.6 * uZoom;
}

// Beveled octagon SDF for Vector / Struct / Resource chips
float sdChamferBox(vec2 point, vec4 rect, float cut)
{
    vec2 center = 0.5 * (rect.xy + rect.zw);
    vec2 hs     = max(0.5 * (rect.zw - rect.xy) - 0.5 * uZoom, vec2(1.0));
    float c     = min(cut, min(hs.x, hs.y) * 0.72);
    vec2 q      = abs(point - center);

    vec2 a = vec2(hs.x - c, hs.y);
    vec2 b = vec2(hs.x, hs.y - c);
    float dTop   = sdSegment(q, vec2(0.0, hs.y), a);
    float dDiag  = sdSegment(q, a, b);
    float dRight = sdSegment(q, b, vec2(hs.x, 0.0));

    bool inside = (q.x < hs.x) && (q.y < hs.y) && ((q.x + q.y) < (hs.x + hs.y - c));
    return (inside ? -1.0 : 1.0) * min(dTop, min(dDiag, dRight)) - 0.5 * uZoom;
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
    if (uBlockKind == 4) // Typed Reporter / Value Pill (no top/bottom puzzle tabs)
    {
        float halfH = 0.5 * (uBodyRect.w - uBodyRect.y);
        if (uValueShape == 1) // Boolean < >
            return sdPointedHex(p, uBodyRect);
        if (uValueShape == 2) // String [ ]
            return sdBoxRect(p, uBodyRect, 3.0 * uZoom);
        if (uValueShape == 3) // Color [ ■ ]
            return sdBoxRect(p, uBodyRect, min(7.0 * uZoom, halfH));
        if (uValueShape == 4) // Vector / Struct Octagon
            return sdChamferBox(p, uBodyRect, min(halfH * 0.55, 8.5 * uZoom));
        if (uValueShape == 5) // Resource / List Tag
            return sdChamferBox(p, uBodyRect, min(halfH * 0.72, 10.5 * uZoom));
        return sdBoxRect(p, uBodyRect, halfH); // 0 = Number Capsule ( )
    }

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

    if (uBlockKind == 0 || uBlockKind == 3) // Statement or Cap
    {
        d     = sdBoxRect(p, uBodyRect, 0.0);
        leftX = uBodyRect.x;
        topY  = uBodyRect.y;
        botY  = uBodyRect.w;
    }
    else if (uBlockKind == 1) // Container (supports 1..16 E-shape branches)
    {
        leftX = uHeaderRect.x;
        topY  = uHeaderRect.y;
        botY  = uFooterRect.w;

        float spineW = uSpineRect.z - uSpineRect.x;

        d = sdBoxRect(p, uHeaderRect, 0.0);
        d = min(d, sdBoxRect(p, uSpineRect, 0.0));
        d = min(d, sdBoxRect(p, uFooterRect, 0.0));

        for (int i = 1; i < 16; i++)
        {
            if (i >= uBranchCount)
                break;
            d = min(d, sdBoxRect(p, uBranchBars[i], 0.0));
        }

        for (int i = 0; i < 16; i++)
        {
            if (i >= uBranchCount)
                break;
            float mTop = uBranchMouths[i].x;
            float mBot = uBranchMouths[i].y;

            float dInnerTab = sdTrapezoid(p - vec2(leftX + spineW + notchX, mTop - 0.4 * uZoom), r1Tab, r2, tabHe);
            d = opSmoothUnion(d, dInnerTab, cornerSmooth);

            float dMouthSocket = sdTrapezoid(p - vec2(leftX + spineW + notchX, mBot + 2.4 * uZoom), r1Sock, r2, sockHe);
            d = opSmoothSubtract(d, dMouthSocket, cornerSmooth);
        }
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

    // Bottom puzzle tab (Statement, Container, Hat; Caps have NO bottom tab!)
    if (uBlockKind != 3)
    {
        float dBotTab = sdTrapezoid(p - vec2(leftX + notchX, botY - 0.4 * uZoom), r1Tab, r2, tabHe);
        d = opSmoothUnion(d, dBotTab, cornerSmooth);
    }

    // Top puzzle socket (Statements, Containers & Caps; Hats never snap below!)
    if (uBlockKind != 2)
    {
        float dTopSocket = sdTrapezoid(p - vec2(leftX + notchX, topY + 2.4 * uZoom), r1Sock, r2, sockHe);
        d = opSmoothSubtract(d, dTopSocket, cornerSmooth);
    }

    return d + 1.2 * uZoom;
}

void main()
{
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

        float dSnap  = max(dLine - 1.1 * uZoom, max(x0 - vPixelPos.x, vPixelPos.x - x1));
        float aaSnap = max(fwidth(dSnap), 0.75);
        float fill   = smoothstep(aaSnap, -aaSnap, dSnap);
        if (fill < 0.004) discard;
        fragColor = vec4(uAccentColor.rgb, fill * uAccentColor.a);
        return;
    }

    float d  = sdShape(vPixelPos);
    float aa = max(fwidth(d), 0.75);

    float bodyMask    = smoothstep(aa, -aa, d);
    float borderThick = (uSelected > 0.5) ? (1.6 * uZoom) : ((uHovered > 0.5) ? (1.0 * uZoom) : 0.0);
    float borderMask  = (borderThick > 0.0) ? (smoothstep(aa, -aa, abs(d) - borderThick) * bodyMask) : 0.0;

    vec3  rgb   = mix(uColor.rgb, uAccentColor.rgb, borderMask * uAccentColor.a);
    float alpha = bodyMask * uColor.a;

    if (alpha < 0.004)
        discard;

    fragColor = vec4(rgb, alpha);
}