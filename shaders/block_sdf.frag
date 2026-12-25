//! #version 330 core
// Desktop (#version 330 core) or WebGL 2 (#version 300 es + highp float/int) header is prepended by BlockCanvasRenderer.cpp
in vec2 vPixelPos;

uniform vec4      uBodyRect;
uniform vec4      uHeaderRect;
uniform vec4      uSpineRect;
uniform vec4      uFooterRect;
uniform vec4      uBranchBars[16];     // Divider bars for branches 1..15 (index 0 unused)
uniform vec2      uBranchMouths[16];   // x = mouthTopY, y = mouthBottomY (or bar top/bottom if inline)
uniform int       uBranchCount;
uniform highp int uBranchInlineMask;   // highp prevents WebGL2 16-bit mediump overflow on bit 15
uniform vec4      uColor;
uniform vec4      uAccentColor;
uniform int       uBlockKind;          // 0 = Statement, 1 = Container, 2 = Hat, 3 = Cap, 4 = Reporter
uniform int       uValueShape;         // 0 = Capsule, 1 = Hexagon, 2 = String, 3 = Color, 4 = Octagon, 5 = Tag
uniform int       uConnectionFlags;    // bit 0 = right tab, bit 1 = left socket, bit 2 = hide top socket, bit 3 = hide bottom tab
uniform float     uSideNotchY;
uniform float     uZoom;
uniform float     uSelected;
uniform float     uHovered;
uniform float     uIsSnapBar;          // 0 = block, 1 = horizontal snap bar, 2 = vertical inline snap bar

out vec4 fragColor;

float dotSquared(vec2 vector) { return dot(vector, vector); }

float sdSegment(vec2 point, vec2 startPos, vec2 endPos)
{
    vec2 pa = point - startPos;
    vec2 ba = endPos - startPos;
    float projection = clamp(dot(pa, ba) / max(dot(ba, ba), 0.0001), 0.0, 1.0);
    return length(pa - ba * projection);
}

float sdBoxRect(vec2 point, vec4 rect, float radius)
{
    vec2 center   = 0.5 * (rect.xy + rect.zw);
    vec2 halfSize = 0.5 * (rect.zw - rect.xy);
    float safeRadius = min(radius, min(halfSize.x, halfSize.y));
    vec2 offset = abs(point - center) - halfSize + safeRadius;
    return min(max(offset.x, offset.y), 0.0) + length(max(offset, 0.0)) - safeRadius;
}

// Pointed horizontal hexagon SDF for Boolean blocks < ... >
float sdPointedHex(vec2 point, vec4 rect)
{
    vec2 center   = 0.5 * (rect.xy + rect.zw);
    vec2 halfSize = max(0.5 * (rect.zw - rect.xy) - 0.6 * uZoom, vec2(1.0));
    float tip     = min(halfSize.y * 0.85, halfSize.x * 0.45);
    vec2 q        = abs(point - center);

    vec2 cornerTop = vec2(halfSize.x - tip, halfSize.y);
    vec2 cornerTip = vec2(halfSize.x, 0.0);
    float distTop  = sdSegment(q, vec2(0.0, halfSize.y), cornerTop);
    float distDiag = sdSegment(q, cornerTop, cornerTip);

    bool inside = (q.y < halfSize.y) && (dot(q - cornerTop, vec2(halfSize.y, tip)) < 0.0);
    return (inside ? -1.0 : 1.0) * min(distTop, distDiag) - 0.6 * uZoom;
}

// Beveled octagon SDF for Vector / Struct / Resource chips
float sdChamferBox(vec2 point, vec4 rect, float cut)
{
    vec2 center   = 0.5 * (rect.xy + rect.zw);
    vec2 halfSize = max(0.5 * (rect.zw - rect.xy) - 0.5 * uZoom, vec2(1.0));
    float safeCut = min(cut, min(halfSize.x, halfSize.y) * 0.72);
    vec2 q        = abs(point - center);

    vec2 cornerA = vec2(halfSize.x - safeCut, halfSize.y);
    vec2 cornerB = vec2(halfSize.x, halfSize.y - safeCut);
    float distTop   = sdSegment(q, vec2(0.0, halfSize.y), cornerA);
    float distDiag  = sdSegment(q, cornerA, cornerB);
    float distRight = sdSegment(q, cornerB, vec2(halfSize.x, 0.0));

    bool inside = (q.x < halfSize.x) && (q.y < halfSize.y) && ((q.x + q.y) < (halfSize.x + halfSize.y - safeCut));
    return (inside ? -1.0 : 1.0) * min(distTop, min(distDiag, distRight)) - 0.5 * uZoom;
}

// Symmetric trapezoid SDF for crisp Blockly-style puzzle tabs and sockets
float sdTrapezoid(vec2 point, float bottomHalfWidth, float topHalfWidth, float halfHeight)
{
    vec2 k1 = vec2(topHalfWidth, halfHeight);
    vec2 k2 = vec2(topHalfWidth - bottomHalfWidth, 2.0 * halfHeight);
    point.x = abs(point.x);
    vec2 ca = vec2(point.x - min(point.x, (point.y < 0.0) ? bottomHalfWidth : topHalfWidth), abs(point.y) - halfHeight);
    vec2 cb = point - k1 + k2 * clamp(dot(k1 - point, k2) / dotSquared(k2), 0.0, 1.0);
    float signValue = (cb.x < 0.0 && ca.y < 0.0) ? -1.0 : 1.0;
    return signValue * sqrt(min(dotSquared(ca), dotSquared(cb)));
}

float opSmoothUnion(float distA, float distB, float smoothness)
{
    if (smoothness <= 0.01) return min(distA, distB);
    float blend = clamp(0.5 + 0.5 * (distB - distA) / smoothness, 0.0, 1.0);
    return mix(distB, distA, blend) - smoothness * blend * (1.0 - blend);
}

float opSmoothSubtract(float baseDist, float cutDist, float smoothness)
{
    if (smoothness <= 0.01) return max(baseDist, -cutDist);
    float blend = clamp(0.5 - 0.5 * (cutDist + baseDist) / smoothness, 0.0, 1.0);
    return mix(baseDist, -cutDist, blend) + smoothness * blend * (1.0 - blend);
}

float sdShape(vec2 point)
{
    if (uBlockKind == 4) // Typed Reporter / Value Pill
    {
        float halfHeight = 0.5 * (uBodyRect.w - uBodyRect.y);
        if (uValueShape == 1) return sdPointedHex(point, uBodyRect);
        if (uValueShape == 2) return sdBoxRect(point, uBodyRect, 3.0 * uZoom);
        if (uValueShape == 3) return sdBoxRect(point, uBodyRect, min(7.0 * uZoom, halfHeight));
        if (uValueShape == 4) return sdChamferBox(point, uBodyRect, min(halfHeight * 0.55, 8.5 * uZoom));
        if (uValueShape == 5) return sdChamferBox(point, uBodyRect, min(halfHeight * 0.72, 10.5 * uZoom));
        return sdBoxRect(point, uBodyRect, halfHeight);
    }

    float tabBaseWidth    = 14.01 * uZoom;
    float socketBaseWidth = 10.62 * uZoom;
    float tipHalfWidth    = 6.5   * uZoom;
    float tabHalfHeight   = 6.2   * uZoom;
    float socketHalfH     = 3.4   * uZoom;
    float notchOffsetX    = 28.0  * uZoom;
    float cornerSmooth    = 1.0   * uZoom;

    float dist    = 0.0;
    float leftX   = 0.0;
    float topY    = 0.0;
    float bottomY = 0.0;

    if (uBlockKind == 0 || uBlockKind == 3) // Statement or Cap
    {
        dist    = sdBoxRect(point, uBodyRect, 0.0);
        leftX   = uBodyRect.x;
        topY    = uBodyRect.y;
        bottomY = uBodyRect.w;
    }
    else if (uBlockKind == 1) // Container (1..16 branches, each independently C-mouth or inline)
    {
        leftX   = uHeaderRect.x;
        topY    = uHeaderRect.y;
        bottomY = uFooterRect.w;

        float spineWidth = uSpineRect.z - uSpineRect.x;

        dist = sdBoxRect(point, uHeaderRect, 0.0);
        dist = min(dist, sdBoxRect(point, uSpineRect, 0.0));
        if (uFooterRect.w > uFooterRect.y + 0.5)
            dist = min(dist, sdBoxRect(point, uFooterRect, 0.0));

        for (int i = 1; i < 16; i++)
        {
            if (i >= uBranchCount)
                break;
            dist = min(dist, sdBoxRect(point, uBranchBars[i], 0.0));
        }

        for (int i = 0; i < 16; i++)
        {
            if (i >= uBranchCount)
                break;
            float mouthTop    = uBranchMouths[i].x;
            float mouthBottom = uBranchMouths[i].y;

            if ((uBranchInlineMask & (1 << i)) != 0)
            {
                float barRightX = (i == 0) ? uHeaderRect.z : uBranchBars[i].z;
                float barMidY   = 0.5 * (mouthTop + mouthBottom);
                vec2 sideLocal  = vec2(point.y - barMidY, point.x - (barRightX - 0.4 * uZoom));
                dist = opSmoothUnion(dist, sdTrapezoid(sideLocal, tabBaseWidth, tipHalfWidth, tabHalfHeight), cornerSmooth);
            }
            else
            {
                vec2 innerTabLocal = point - vec2(leftX + spineWidth + notchOffsetX, mouthTop - 0.4 * uZoom);
                dist = opSmoothUnion(dist, sdTrapezoid(innerTabLocal, tabBaseWidth, tipHalfWidth, tabHalfHeight), cornerSmooth);
            }
        }
    }
    else // Hat ("On launch" -- rounded arch top, no top socket)
    {
        leftX   = uBodyRect.x;
        topY    = uBodyRect.y;
        bottomY = uBodyRect.w;

        vec4 baseRect = vec4(leftX, topY + 10.0 * uZoom, uBodyRect.z, bottomY);
        dist = sdBoxRect(point, baseRect, 0.0);

        float archRight = min(uBodyRect.z, leftX + max(96.0 * uZoom, (uBodyRect.z - leftX) * 0.72));
        vec4 archRect   = vec4(leftX, topY, archRight, topY + 26.0 * uZoom);
        dist = opSmoothUnion(dist, sdBoxRect(point, archRect, 12.0 * uZoom), 2.0 * uZoom);
    }

    // Bottom puzzle tab (skipped on Caps or when attached inline)
    if (uBlockKind != 3 && (uConnectionFlags & 8) == 0)
    {
        vec2 bottomTabLocal = point - vec2(leftX + notchOffsetX, bottomY - 0.4 * uZoom);
        dist = opSmoothUnion(dist, sdTrapezoid(bottomTabLocal, tabBaseWidth, tipHalfWidth, tabHalfHeight), cornerSmooth);
    }

    // Top puzzle socket (skipped on Hats or when attached inline)
    if (uBlockKind != 2 && (uConnectionFlags & 4) == 0)
    {
        vec2 topSocketLocal = point - vec2(leftX + notchOffsetX, topY + 2.4 * uZoom);
        dist = opSmoothSubtract(dist, sdTrapezoid(topSocketLocal, socketBaseWidth, tipHalfWidth, socketHalfH), cornerSmooth);
    }

    // Right sideways puzzle tab (inline single-branch container header)
    if ((uConnectionFlags & 1) != 0)
    {
        float rightX = (uBlockKind == 1) ? uHeaderRect.z : uBodyRect.z;
        vec2 rightTabLocal = vec2(point.y - uSideNotchY, point.x - (rightX - 0.4 * uZoom));
        dist = opSmoothUnion(dist, sdTrapezoid(rightTabLocal, tabBaseWidth, tipHalfWidth, tabHalfHeight), cornerSmooth);
    }

    // Left sideways puzzle socket (block attached inline or previewing inline drop)
    if ((uConnectionFlags & 2) != 0)
    {
        vec2 leftSocketLocal = vec2(point.y - uSideNotchY, point.x - (leftX + 2.4 * uZoom));
        dist = opSmoothSubtract(dist, sdTrapezoid(leftSocketLocal, socketBaseWidth, tipHalfWidth, socketHalfH), cornerSmooth);
    }

    return dist + 1.2 * uZoom;
}

void main()
{
    if (uIsSnapBar > 1.5) // Vertical inline snap bar
    {
        float yStart = uBodyRect.y + 1.2 * uZoom;
        float yEnd   = uBodyRect.w - 1.2 * uZoom;
        float barX   = uBodyRect.x;
        float notch  = uSideNotchY;

        vec2 p0 = vec2(barX, yStart);
        vec2 p1 = vec2(barX, max(yStart, notch - 10.01 * uZoom));
        vec2 p2 = vec2(barX + 5.8 * uZoom, clamp(notch - 6.5 * uZoom, yStart, yEnd));
        vec2 p3 = vec2(barX + 5.8 * uZoom, clamp(notch + 6.5 * uZoom, yStart, yEnd));
        vec2 p4 = vec2(barX, min(yEnd, notch + 10.01 * uZoom));
        vec2 p5 = vec2(barX, yEnd);

        float distLine = min(sdSegment(vPixelPos, p0, p1),
                         min(sdSegment(vPixelPos, p1, p2),
                         min(sdSegment(vPixelPos, p2, p3),
                         min(sdSegment(vPixelPos, p3, p4),
                             sdSegment(vPixelPos, p4, p5)))));

        float distSnap = max(distLine - 1.1 * uZoom, max(yStart - vPixelPos.y, vPixelPos.y - yEnd));
        float aaWidth  = max(fwidth(distSnap), 0.75);
        float fillMask = smoothstep(aaWidth, -aaWidth, distSnap);
        if (fillMask < 0.004)
            discard;
        fragColor = vec4(uAccentColor.rgb, fillMask * uAccentColor.a);
        return;
    }

    if (uIsSnapBar > 0.5) // Horizontal stack snap bar
    {
        float xStart = uBodyRect.x + 1.2 * uZoom;
        float xEnd   = uBodyRect.z - 1.2 * uZoom;
        float barY   = uBodyRect.y;
        float notch  = uBodyRect.x + 28.0 * uZoom;

        vec2 p0 = vec2(xStart, barY);
        vec2 p1 = vec2(min(notch - 10.01 * uZoom, xEnd), barY);
        vec2 p2 = vec2(min(notch - 6.5   * uZoom, xEnd), barY + 5.8 * uZoom);
        vec2 p3 = vec2(min(notch + 6.5   * uZoom, xEnd), barY + 5.8 * uZoom);
        vec2 p4 = vec2(min(notch + 10.01 * uZoom, xEnd), barY);
        vec2 p5 = vec2(xEnd, barY);

        float distLine = min(sdSegment(vPixelPos, p0, p1),
                         min(sdSegment(vPixelPos, p1, p2),
                         min(sdSegment(vPixelPos, p2, p3),
                         min(sdSegment(vPixelPos, p3, p4),
                             sdSegment(vPixelPos, p4, p5)))));

        float distSnap = max(distLine - 1.1 * uZoom, max(xStart - vPixelPos.x, vPixelPos.x - xEnd));
        float aaWidth  = max(fwidth(distSnap), 0.75);
        float fillMask = smoothstep(aaWidth, -aaWidth, distSnap);
        if (fillMask < 0.004)
            discard;
        fragColor = vec4(uAccentColor.rgb, fillMask * uAccentColor.a);
        return;
    }

    float dist    = sdShape(vPixelPos);
    float aaWidth = max(fwidth(dist), 0.75);

    float bodyMask        = smoothstep(aaWidth, -aaWidth, dist);
    float borderThickness = (uSelected > 0.5) ? (1.6 * uZoom) : ((uHovered > 0.5) ? (1.0 * uZoom) : 0.0);
    float borderMask      = (borderThickness > 0.0)
        ? (smoothstep(aaWidth, -aaWidth, abs(dist) - borderThickness) * bodyMask)
        : 0.0;

    vec3  finalRgb   = mix(uColor.rgb, uAccentColor.rgb, borderMask * uAccentColor.a);
    float finalAlpha = bodyMask * uColor.a;

    if (finalAlpha < 0.004)
        discard;

    fragColor = vec4(finalRgb, finalAlpha);
}