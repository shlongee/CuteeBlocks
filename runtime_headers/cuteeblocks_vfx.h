// cuteeblocks_vfx.h : Exact 1:1 Unity URP Post-Processing port (Bloom Gaussian + Streaks + UberPost + LogC ColorGrade)
#pragma once
#include <raylib.h>
#include <rlgl.h>
#include "cuteeblocks_window.h"
#include <cmath>

struct CuteVfxParams
{
    float bloomThreshold = 0.69f;
    float bloomIntensity = 0.0f;
    float bloomScatter = 0.80f;
    Color bloomTint = { 255, 255, 255, 255 };
    bool selectiveGlowOnly = false;
    float glowLayerStrength = 1.0f;

    float exposure = 0.0f;
    float contrast = 1.0f;       // 1.0 neutral (Unity +35 -> 1.35)
    float saturation = 1.0f;     // 1.0 neutral (Unity 0 -> 1.0)
    float temperature = 0.0f;

    Color shadows = { 255, 255, 255, 255 };
    Color midtones = { 255, 255, 255, 255 };
    Color highlights = { 255, 255, 255, 255 };
    float smhStrength = 0.0f;
    float smhShadowsEnd = 0.30f;
    float smhHighlightsStart = 0.55f;

    int tonemapMode = 0;         // 0 = None, 1 = ACES Filmic, 2 = Unity Neutral

    float vigIntensity = 0.0f;
    float vigSmooth = 0.25f;
    Color vigColor = { 0, 0, 0, 255 };
    float vigCenterX = 0.5f;
    float vigCenterY = 0.5f;

    float chromaIntensity = 0.0f;

    float flareIntensity = 0.0f;
    int flareGhosts = 0;
    float streaksIntensity = 0.25f;
    float streaksLength = 0.25f;
    float streaksThreshold = 0.25f;
    float flareChroma = 0.25f;

    float grainIntensity = 0.0f;
};

static CuteVfxParams gVfx = {};
static bool gVfxInit = false;
static Shader gShPrefilter = {}, gShBlurH = {}, gShBlurV = {}, gShUpsample = {};
static Shader gShStreakPre = {}, gShStreakDown = {}, gShStreakUp = {}, gShUber = {};

static constexpr int kBloomMips = 5;  // Matches Unity skipIterations=1, maxIterations=6 (1/4 .. 1/64 res!)
static constexpr int kStreakMips = 3;
static RenderTexture2D gBloomDown[kBloomMips] = {};
static RenderTexture2D gBloomTemp[kBloomMips] = {};
static RenderTexture2D gBloomUp[kBloomMips - 1] = {};
static RenderTexture2D gStreakDown[kStreakMips] = {};
static RenderTexture2D gStreakUp[kStreakMips - 1] = {};
static RenderTexture2D gGlowTemp = {};
static int gMipW = 0, gMipH = 0;
static bool gInGlowLayer = false;
static float gCurGlowMul = 1.0f;

// 1. Unity Bloom.shader: FragPrefilter (exact soft knee + ClampMax + anti-NaN max(0))
static const char* kPrefilterFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uEmissiveTex;
uniform float uThreshold;
uniform int uSelectiveOnly;
uniform float uGlowMul;

float srgbToLin1(float c) { return (c <= 0.04045) ? (c / 12.92) : pow((max(c, 0.0) + 0.055) / 1.055, 2.4); }
vec3 srgbToLin(vec3 c)    { return vec3(srgbToLin1(c.r), srgbToLin1(c.g), srgbToLin1(c.b)); }

void main()
{
    vec4 em = texture(uEmissiveTex, fragTexCoord);
    vec3 color = srgbToLin(clamp(em.rgb, 0.0, 1.0)) * clamp(em.a, 0.0, 1.0) * uGlowMul;
    if (uSelectiveOnly == 0)
    {
        vec3 sc = srgbToLin(clamp(texture(texture0, fragTexCoord).rgb, 0.0, 64.0));
        color += sc;
    }
    color = min(vec3(65472.0), max(color, vec3(0.0)));

    float thresholdLin = srgbToLin1(max(uThreshold, 0.0));
    float knee = max(thresholdLin * 0.5, 0.0001);
    float brightness = max(color.r, max(color.g, color.b));
    float softness = clamp(brightness - thresholdLin + knee, 0.0, 2.0 * knee);
    softness = (softness * softness) / (4.0 * knee + 0.0001);
    float multiplier = max(brightness - thresholdLin, softness) / max(brightness, 0.0001);
    color = max(color * multiplier, vec3(0.0));

    finalColor = vec4(color, 1.0);
}
)glsl";

// 2. Unity Bloom.shader: FragBlurH (exact 9-tap Gaussian + ClampUVForBilinear)
static const char* kBlurHFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uTexelSize;

vec3 sampleClamped(vec2 uv, vec2 ts) {
    vec2 c = clamp(uv, ts * 0.5, vec2(1.0) - ts * 0.5);
    return max(texture(texture0, c).rgb, vec3(0.0));
}

void main()
{
    vec2 ts = uTexelSize * 2.0;
    vec2 uv = fragTexCoord;
    vec3 color = sampleClamped(uv - vec2(ts.x * 4.0, 0.0), uTexelSize) * 0.01621622
               + sampleClamped(uv - vec2(ts.x * 3.0, 0.0), uTexelSize) * 0.05405405
               + sampleClamped(uv - vec2(ts.x * 2.0, 0.0), uTexelSize) * 0.12162162
               + sampleClamped(uv - vec2(ts.x * 1.0, 0.0), uTexelSize) * 0.19459459
               + sampleClamped(uv,                          uTexelSize) * 0.22702703
               + sampleClamped(uv + vec2(ts.x * 1.0, 0.0), uTexelSize) * 0.19459459
               + sampleClamped(uv + vec2(ts.x * 2.0, 0.0), uTexelSize) * 0.12162162
               + sampleClamped(uv + vec2(ts.x * 3.0, 0.0), uTexelSize) * 0.05405405
               + sampleClamped(uv + vec2(ts.x * 4.0, 0.0), uTexelSize) * 0.01621622;
    finalColor = vec4(color, 1.0);
}
)glsl";

// 3. Unity Bloom.shader: FragBlurV (exact bilinear 5-tap Gaussian + ClampUVForBilinear)
static const char* kBlurVFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uTexelSize;

vec3 sampleClamped(vec2 uv, vec2 off) {
    vec2 c = clamp(uv + off * uTexelSize, uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5);
    return max(texture(texture0, c).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;
    vec3 color = sampleClamped(uv, vec2(0.0, -3.23076923)) * 0.07027027
               + sampleClamped(uv, vec2(0.0, -1.38461538)) * 0.31621622
               + sampleClamped(uv, vec2(0.0,  0.0       )) * 0.22702703
               + sampleClamped(uv, vec2(0.0,  1.38461538)) * 0.31621622
               + sampleClamped(uv, vec2(0.0,  3.23076923)) * 0.07027027;
    finalColor = vec4(color, 1.0);
}
)glsl";

// 4. Unity Bloom.shader: FragUpsample
static const char* kUpsampleFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uLowMip;
uniform float uScatter;

void main()
{
    vec3 highMip = max(texture(texture0, fragTexCoord).rgb, vec3(0.0));
    vec3 lowMip  = max(texture(uLowMip,  fragTexCoord).rgb, vec3(0.0));
    finalColor = vec4(mix(highMip, lowMip, uScatter), 1.0);
}
)glsl";

// 5. Unity LensFlareScreenSpaceCommon.hlsl: Prefilter (horizontal orientation=0)
static const char* kStreakPreFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uTexelSize;
uniform float uThreshold;

void main()
{
    vec2 uv = fragTexCoord;
    vec2 u0 = clamp(uv - vec2(uTexelSize.x, 0.0), uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5);
    vec2 u1 = clamp(uv + vec2(uTexelSize.x, 0.0), uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5);
    vec3 c = max((texture(texture0, u0).rgb + texture(texture0, u1).rgb) * 0.5, vec3(0.0));
    float br = max(c.r, max(c.g, c.b));
    float knee = max(uThreshold * 0.5, 0.001);
    float soft = clamp(br - uThreshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 0.0001);
    c *= max(br - uThreshold, soft) / max(br, 0.0001);
    finalColor = vec4(max(c, vec3(0.0)), 1.0);
}
)glsl";

// 6. Unity LensFlareScreenSpaceCommon.hlsl: FragmentDownsample (exact (1,2,3,3,2,1)/12 horizontal sweep)
static const char* kStreakDownFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uTexelSize;
uniform float uStepMul;

vec3 sc(vec2 uv) {
    return max(texture(texture0, clamp(uv, uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5)).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;
    float dx = uTexelSize.x * uStepMul;
    vec3 c = sc(uv - vec2(dx * 5.0, 0.0)) * (1.0 / 12.0)
           + sc(uv - vec2(dx * 3.0, 0.0)) * (2.0 / 12.0)
           + sc(uv - vec2(dx * 1.0, 0.0)) * (3.0 / 12.0)
           + sc(uv + vec2(dx * 1.0, 0.0)) * (3.0 / 12.0)
           + sc(uv + vec2(dx * 3.0, 0.0)) * (2.0 / 12.0)
           + sc(uv + vec2(dx * 5.0, 0.0)) * (1.0 / 12.0);
    finalColor = vec4(c, 1.0);
}
)glsl";

// 7. Unity LensFlareScreenSpaceCommon.hlsl: FragmentUpsample (exact (1,2,1)/4 horizontal)
static const char* kStreakUpFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uTexelSize;
uniform float uStepMul;

vec3 sc(vec2 uv) {
    return max(texture(texture0, clamp(uv, uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5)).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;
    float dx = uTexelSize.x * uStepMul * 1.5;
    vec3 c = sc(uv - vec2(dx, 0.0)) * 0.25 + sc(uv) * 0.50 + sc(uv + vec2(dx, 0.0)) * 0.25;
    finalColor = vec4(c, 1.0);
}
)glsl";

// 8. Exact Unity UberPost.shader + PostProcessing/Common.hlsl + LutBuilderHdr.shader!
static const char* kUberFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uBloomTex;
uniform sampler2D uStreakTex;
uniform vec2 uSrcTexelSize;
uniform float uBloomInt, uExposure, uContrast, uSaturation, uTemp;
uniform vec3 uBloomTint;
uniform vec3 uShadows, uMidtones, uHighlights;
uniform float uSmhStr, uSmhShEnd, uSmhHiStart;
uniform int uTonemap;
uniform float uVigInt, uVigSmooth;
uniform vec3 uVigCol;
uniform vec2 uVigCenter;
uniform float uChroma, uFlareInt, uStreaksInt, uFlareChroma;
uniform float uGrain, uTime;

float srgbToLin1(float c) { return (c <= 0.04045) ? (c / 12.92) : pow((max(c, 0.0) + 0.055) / 1.055, 2.4); }
vec3 srgbToLin(vec3 c)    { return vec3(srgbToLin1(c.r), srgbToLin1(c.g), srgbToLin1(c.b)); }
float linToSrgb1(float c) { return (c <= 0.0031308) ? (c * 12.9232102) : (1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055); }
vec3 linToSrgb(vec3 c)    { return vec3(linToSrgb1(c.r), linToSrgb1(c.g), linToSrgb1(c.b)); }

vec3 aces(vec3 x) { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
vec3 neutralCurve(vec3 x) {
    const float a = 0.2, b = 0.29, c = 0.24, d = 0.272, e = 0.02, f = 0.3;
    return ((x * (a * x + c * b) + d * e) / (x * (a * x + b) + d * f)) - e / f;
}
vec3 neutralTonemap(vec3 x) {
    x = max(x, vec3(0.0));
    vec3 ws = vec3(1.0) / neutralCurve(vec3(5.3));
    return neutralCurve(x * ws) * ws;
}

vec3 sampleSrc(vec2 uv) {
    vec2 c = clamp(uv, uSrcTexelSize * 0.5, vec2(1.0) - uSrcTexelSize * 0.5);
    return max(texture(texture0, c).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;

    // 1. Exact Unity UberPost Chromatic Aberration (3-sample chord, ChromaAmount = intensity * 0.05)
    vec3 color = sampleSrc(uv);
    if (uChroma > 0.0001)
    {
        float chromaAmt = uChroma * 0.05;
        vec2 coords = 2.0 * uv - 1.0;
        vec2 end = uv - coords * dot(coords, coords) * chromaAmt;
        vec2 delta = (end - uv) / 3.0;
        color.g = sampleSrc(uv + delta).g;
        color.b = sampleSrc(uv + delta * 2.0).b;
    }

    // Exact sRGB -> Linear (matches Unity Linear workflow)
    color = srgbToLin(color);

    // 2. Exact Bloom * BloomIntensity * BloomTint (linear space)
    if (uBloomInt > 0.0001)
    {
        vec3 bloom = max(texture(uBloomTex, uv).rgb, vec3(0.0));
        color += bloom * uBloomInt * srgbToLin(uBloomTint);
    }

    // 3. Exact ScreenSpaceLensFlare anamorphic streak composition (with URP 3-sample chromatic fringe)
    if (uFlareInt > 0.0001 && uStreaksInt > 0.0001)
    {
        vec3 st;
        if (uFlareChroma > 0.0001)
        {
            vec2 coords = 2.0 * uv - 1.0;
            vec2 end = uv - coords * dot(coords, coords) * (uFlareChroma * 0.05);
            vec2 diff = (end - uv) / 3.0;
            st.r = max(texture(uStreakTex, clamp(uv, 0.0, 1.0)).r, 0.0);
            st.g = max(texture(uStreakTex, clamp(uv + diff, 0.0, 1.0)).g, 0.0);
            st.b = max(texture(uStreakTex, clamp(uv + diff * 2.0, 0.0, 1.0)).b, 0.0);
        }
        else
        {
            st = max(texture(uStreakTex, uv).rgb, vec3(0.0));
        }
        color += st * (uStreaksInt * uFlareInt);
    }

    // 4. Exact Unity ApplyVignette (runs BEFORE ColorGrading — darkens Bloom too!)
    if (uVigInt > 0.0001)
    {
        vec2 center = vec2(uVigCenter.x, 1.0 - uVigCenter.y);
        vec2 dist = abs(uv - center) * (uVigInt * 3.0);
        float smoothness = max(0.01, uVigSmooth * 5.0);
        float vfactor = pow(clamp(1.0 - dot(dist, dist), 0.0, 1.0), smoothness);
        color *= mix(srgbToLin(uVigCol), vec3(1.0), vfactor);
    }

    // 5. Post Exposure
    color *= pow(2.0, uExposure);

    // Temperature multiplier
    color.r *= (1.0 + uTemp * 0.18);
    color.b *= (1.0 - uTemp * 0.18);

    // 6. Exact Unity LutBuilderHdr Alexa LogC Contrast around ACEScc_MIDGRAY (0.4135884)
    if (abs(uContrast - 1.0) > 0.001)
    {
        const float a = 5.555556, b = 0.047996, c = 0.244161, d = 0.386036;
        const float midGray = 0.4135884;
        vec3 logC = c * (log(max(a * max(color, vec3(0.0)) + b, vec3(0.0001))) / log(10.0)) + d;
        logC = (logC - midGray) * uContrast + midGray;
        color = max((pow(vec3(10.0), (logC - d) / c) - b) / a, vec3(0.0));
    }
    color = max(color, vec3(0.0));

    // 7. Exact Unity Shadows / Midtones / Highlights (0.0..shEnd, hiStart..1.0)
    if (uSmhStr > 0.001)
    {
        float luma = dot(color, vec3(0.2126729, 0.7151522, 0.0721750));
        float shF = 1.0 - smoothstep(0.0, max(0.01, uSmhShEnd), luma);
        float hiF = smoothstep(min(0.99, uSmhHiStart), 1.0, luma);
        float miF = max(0.0, 1.0 - shF - hiF);
        vec3 graded = color * uShadows * shF + color * uMidtones * miF + color * uHighlights * hiF;
        color = mix(color, max(graded, vec3(0.0)), uSmhStr);
    }

    // 8. Global Saturation
    float lum = dot(color, vec3(0.2126729, 0.7151522, 0.0721750));
    color = max(vec3(lum) + uSaturation * (color - vec3(lum)), vec3(0.0));

    // 9. Optional Tonemap (0 = Off matching your Unity profile, 1 = ACES, 2 = Neutral)
    if (uTonemap == 1)      color = aces(color);
    else if (uTonemap == 2) color = neutralTonemap(color);

    // 10. Exact Linear -> sRGB display encoding + optional anti-banding grain
    color = linToSrgb(clamp(color, 0.0, 1.0));
    if (uGrain > 0.001)
        color += (fract(sin(dot(uv * 913.7 + uTime * 29.3, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) * uGrain * 0.04;

    finalColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}
)glsl";

static inline void CuteVfxCleanup()
{
    if (!gVfxInit) return;
    if (gShPrefilter.id)  UnloadShader(gShPrefilter);
    if (gShBlurH.id)      UnloadShader(gShBlurH);
    if (gShBlurV.id)      UnloadShader(gShBlurV);
    if (gShUpsample.id)   UnloadShader(gShUpsample);
    if (gShStreakPre.id)  UnloadShader(gShStreakPre);
    if (gShStreakDown.id) UnloadShader(gShStreakDown);
    if (gShStreakUp.id)   UnloadShader(gShStreakUp);
    if (gShUber.id)       UnloadShader(gShUber);
    for (int i = 0; i < kBloomMips; i++)
    {
        if (gBloomDown[i].id) { UnloadRenderTexture(gBloomDown[i]); gBloomDown[i] = {}; }
        if (gBloomTemp[i].id) { UnloadRenderTexture(gBloomTemp[i]); gBloomTemp[i] = {}; }
        if (i < kBloomMips - 1 && gBloomUp[i].id) { UnloadRenderTexture(gBloomUp[i]); gBloomUp[i] = {}; }
    }
    for (int i = 0; i < kStreakMips; i++)
    {
        if (gStreakDown[i].id) { UnloadRenderTexture(gStreakDown[i]); gStreakDown[i] = {}; }
        if (i < kStreakMips - 1 && gStreakUp[i].id) { UnloadRenderTexture(gStreakUp[i]); gStreakUp[i] = {}; }
    }
    if (gGlowTemp.id) { UnloadRenderTexture(gGlowTemp); gGlowTemp = {}; }
    gShPrefilter = {}; gShBlurH = {}; gShBlurV = {}; gShUpsample = {};
    gShStreakPre = {}; gShStreakDown = {}; gShStreakUp = {}; gShUber = {};
    gMipW = gMipH = 0;
    gVfxInit = false;
}

static inline void CuteEnsureMipChain(int w, int h)
{
    if (gMipW == w && gMipH == h && gBloomDown[0].id != 0) return;
    for (int i = 0; i < kBloomMips; i++)
    {
        if (gBloomDown[i].id) UnloadRenderTexture(gBloomDown[i]);
        if (gBloomTemp[i].id) UnloadRenderTexture(gBloomTemp[i]);
        if (i < kBloomMips - 1 && gBloomUp[i].id) UnloadRenderTexture(gBloomUp[i]);
    }
    for (int i = 0; i < kStreakMips; i++)
    {
        if (gStreakDown[i].id) UnloadRenderTexture(gStreakDown[i]);
        if (i < kStreakMips - 1 && gStreakUp[i].id) UnloadRenderTexture(gStreakUp[i]);
    }

    // Unity skipIterations = 1 -> start at 1/4 res!
    int cw = (w > 4) ? (w / 4) : 1;
    int ch = (h > 4) ? (h / 4) : 1;
    for (int i = 0; i < kBloomMips; i++)
    {
        bool hdr = false;
        gBloomDown[i] = CuteLoadHdrOrLdrRT(cw, ch, hdr);
        gBloomTemp[i] = CuteLoadHdrOrLdrRT(cw, ch, hdr);
        SetTextureFilter(gBloomDown[i].texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gBloomDown[i].texture, TEXTURE_WRAP_CLAMP);
        SetTextureFilter(gBloomTemp[i].texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gBloomTemp[i].texture, TEXTURE_WRAP_CLAMP);
        if (i < kBloomMips - 1)
        {
            gBloomUp[i] = CuteLoadHdrOrLdrRT(cw, ch, hdr);
            SetTextureFilter(gBloomUp[i].texture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(gBloomUp[i].texture, TEXTURE_WRAP_CLAMP);
        }
        cw = (cw > 2) ? (cw / 2) : 1;
        ch = (ch > 2) ? (ch / 2) : 1;
    }

    // Horizontal-only anamorphic streak pyramid (keeps vertical resolution steady -> zero camera-scroll snapping!)
    int sw = (w > 2) ? (w / 2) : 1;
    int sh = (h > 2) ? (h / 2) : 1;
    for (int i = 0; i < kStreakMips; i++)
    {
        bool hdr = false;
        gStreakDown[i] = CuteLoadHdrOrLdrRT(sw, sh, hdr);
        SetTextureFilter(gStreakDown[i].texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gStreakDown[i].texture, TEXTURE_WRAP_CLAMP);
        if (i < kStreakMips - 1)
        {
            gStreakUp[i] = CuteLoadHdrOrLdrRT(sw, sh, hdr);
            SetTextureFilter(gStreakUp[i].texture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(gStreakUp[i].texture, TEXTURE_WRAP_CLAMP);
        }
        sw = (sw > 2) ? (sw / 2) : 1;
        // Keep sh constant — streaks are horizontal!
    }

    gMipW = w;
    gMipH = h;
}

static inline void CuteBlitFull(RenderTexture2D src, RenderTexture2D dst)
{
    DrawTexturePro(src.texture,
        Rectangle{ 0, 0, (float)src.texture.width, -(float)src.texture.height },
        Rectangle{ 0, 0, (float)dst.texture.width,  (float)dst.texture.height },
        Vector2{ 0, 0 }, 0.0f, WHITE);
}

static inline void CuteRenderVfxComposite(RenderTexture2D src, RenderTexture2D emissive, Rectangle dst)
{
    int sw = src.texture.width, sh = src.texture.height;
    CuteEnsureMipChain(sw, sh);

    bool needBloom = (gVfx.bloomIntensity > 0.0001f || gVfx.flareIntensity > 0.0001f);
    bool needStreak = (gVfx.flareIntensity > 0.0001f && gVfx.streaksIntensity > 0.0001f);

    if (needBloom)
    {
        // 1. Prefilter
        int selOnly = gVfx.selectiveGlowOnly ? 1 : 0;
        SetShaderValue(gShPrefilter, GetShaderLocation(gShPrefilter, "uThreshold"), &gVfx.bloomThreshold, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShPrefilter, GetShaderLocation(gShPrefilter, "uSelectiveOnly"), &selOnly, SHADER_UNIFORM_INT);
        SetShaderValue(gShPrefilter, GetShaderLocation(gShPrefilter, "uGlowMul"), &gVfx.glowLayerStrength, SHADER_UNIFORM_FLOAT);
        BeginTextureMode(gBloomDown[0]); ClearBackground(BLACK); BeginShaderMode(gShPrefilter);
        SetShaderValueTexture(gShPrefilter, GetShaderLocation(gShPrefilter, "uEmissiveTex"), emissive.texture);
        CuteBlitFull(src, gBloomDown[0]);
        EndShaderMode(); EndTextureMode();

        // 2. Exact Unity Gaussian BlurH + BlurV down pyramid
        int tsHLoc = GetShaderLocation(gShBlurH, "uTexelSize");
        int tsVLoc = GetShaderLocation(gShBlurV, "uTexelSize");
        for (int i = 0; i < kBloomMips; i++)
        {
            RenderTexture2D inTex = (i == 0) ? gBloomDown[0] : gBloomDown[i - 1];
            float ts[2] = { 1.0f / (float)inTex.texture.width, 1.0f / (float)inTex.texture.height };
            SetShaderValue(gShBlurH, tsHLoc, ts, SHADER_UNIFORM_VEC2);
            BeginTextureMode(gBloomTemp[i]); ClearBackground(BLACK); BeginShaderMode(gShBlurH);
            CuteBlitFull(inTex, gBloomTemp[i]);
            EndShaderMode(); EndTextureMode();

            float tsV[2] = { 1.0f / (float)gBloomTemp[i].texture.width, 1.0f / (float)gBloomTemp[i].texture.height };
            SetShaderValue(gShBlurV, tsVLoc, tsV, SHADER_UNIFORM_VEC2);
            BeginTextureMode(gBloomDown[i]); ClearBackground(BLACK); BeginShaderMode(gShBlurV);
            CuteBlitFull(gBloomTemp[i], gBloomDown[i]);
            EndShaderMode(); EndTextureMode();
        }

        // 3. Exact Unity Upsample pyramid
        int lowLoc = GetShaderLocation(gShUpsample, "uLowMip");
        int scaLoc = GetShaderLocation(gShUpsample, "uScatter");
        RenderTexture2D prevUp = gBloomDown[kBloomMips - 1];
        for (int i = kBloomMips - 2; i >= 0; i--)
        {
            SetShaderValue(gShUpsample, scaLoc, &gVfx.bloomScatter, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(gBloomUp[i]); ClearBackground(BLACK); BeginShaderMode(gShUpsample);
            SetShaderValueTexture(gShUpsample, lowLoc, prevUp.texture);
            CuteBlitFull(gBloomDown[i], gBloomUp[i]);
            EndShaderMode(); EndTextureMode();
            prevUp = gBloomUp[i];
        }
    }

    if (needStreak)
    {
        float ratio = (float)sw / (float)(sh > 0 ? sh : 1);
        float ts0[2] = { 1.0f / (float)gBloomUp[0].texture.width, 1.0f / (float)gBloomUp[0].texture.height };
        SetShaderValue(gShStreakPre, GetShaderLocation(gShStreakPre, "uTexelSize"), ts0, SHADER_UNIFORM_VEC2);
        SetShaderValue(gShStreakPre, GetShaderLocation(gShStreakPre, "uThreshold"), &gVfx.streaksThreshold, SHADER_UNIFORM_FLOAT);
        BeginTextureMode(gStreakDown[0]); ClearBackground(BLACK); BeginShaderMode(gShStreakPre);
        CuteBlitFull(gBloomUp[0], gStreakDown[0]);
        EndShaderMode(); EndTextureMode();

        int sDownTs = GetShaderLocation(gShStreakDown, "uTexelSize");
        int sDownSm = GetShaderLocation(gShStreakDown, "uStepMul");
        for (int i = 1; i < kStreakMips; i++)
        {
            float ts[2] = { 1.0f / (float)gStreakDown[i - 1].texture.width, 1.0f / (float)gStreakDown[i - 1].texture.height };
            float sm = gVfx.streaksLength * float(i + 1) / (ratio > 0.1f ? ratio : 1.0f) * 2.5f;
            SetShaderValue(gShStreakDown, sDownTs, ts, SHADER_UNIFORM_VEC2);
            SetShaderValue(gShStreakDown, sDownSm, &sm, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(gStreakDown[i]); ClearBackground(BLACK); BeginShaderMode(gShStreakDown);
            CuteBlitFull(gStreakDown[i - 1], gStreakDown[i]);
            EndShaderMode(); EndTextureMode();
        }

        int sUpTs = GetShaderLocation(gShStreakUp, "uTexelSize");
        int sUpSm = GetShaderLocation(gShStreakUp, "uStepMul");
        RenderTexture2D prevSt = gStreakDown[kStreakMips - 1];
        for (int i = kStreakMips - 2; i >= 0; i--)
        {
            float ts[2] = { 1.0f / (float)prevSt.texture.width, 1.0f / (float)prevSt.texture.height };
            float sm = gVfx.streaksLength * float(i + 1) / (ratio > 0.1f ? ratio : 1.0f) * 2.5f;
            SetShaderValue(gShStreakUp, sUpTs, ts, SHADER_UNIFORM_VEC2);
            SetShaderValue(gShStreakUp, sUpSm, &sm, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(gStreakUp[i]); ClearBackground(BLACK); BeginShaderMode(gShStreakUp);
            CuteBlitFull(prevSt, gStreakUp[i]);
            EndShaderMode(); EndTextureMode();
            prevSt = gStreakUp[i];
        }
    }

    float srcTs[2] = { 1.0f / (float)sw, 1.0f / (float)sh };
    float bTint[3] = { gVfx.bloomTint.r / 255.0f,  gVfx.bloomTint.g / 255.0f,  gVfx.bloomTint.b / 255.0f };
    float sCol[3] = { gVfx.shadows.r / 255.0f,    gVfx.shadows.g / 255.0f,    gVfx.shadows.b / 255.0f };
    float mCol[3] = { gVfx.midtones.r / 255.0f,   gVfx.midtones.g / 255.0f,   gVfx.midtones.b / 255.0f };
    float hCol[3] = { gVfx.highlights.r / 255.0f, gVfx.highlights.g / 255.0f, gVfx.highlights.b / 255.0f };
    float vCol[3] = { gVfx.vigColor.r / 255.0f,   gVfx.vigColor.g / 255.0f,   gVfx.vigColor.b / 255.0f };
    float vCtr[2] = { gVfx.vigCenterX, gVfx.vigCenterY };
    float nowT = (float)GetTime();

    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uSrcTexelSize"), srcTs, SHADER_UNIFORM_VEC2);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uBloomInt"), &gVfx.bloomIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uBloomTint"), bTint, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uExposure"), &gVfx.exposure, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uContrast"), &gVfx.contrast, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uSaturation"), &gVfx.saturation, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uTemp"), &gVfx.temperature, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uShadows"), sCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uMidtones"), mCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uHighlights"), hCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uSmhStr"), &gVfx.smhStrength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uSmhShEnd"), &gVfx.smhShadowsEnd, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uSmhHiStart"), &gVfx.smhHighlightsStart, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uTonemap"), &gVfx.tonemapMode, SHADER_UNIFORM_INT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uVigInt"), &gVfx.vigIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uVigSmooth"), &gVfx.vigSmooth, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uVigCol"), vCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uVigCenter"), vCtr, SHADER_UNIFORM_VEC2);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uChroma"), &gVfx.chromaIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uFlareInt"), &gVfx.flareIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uStreaksInt"), &gVfx.streaksIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uFlareChroma"), &gVfx.flareChroma, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uGrain"), &gVfx.grainIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShUber, GetShaderLocation(gShUber, "uTime"), &nowT, SHADER_UNIFORM_FLOAT);

    BeginDrawing();
    ClearBackground(BLACK);
    BeginShaderMode(gShUber);
    SetShaderValueTexture(gShUber, GetShaderLocation(gShUber, "uBloomTex"), gBloomUp[0].texture);
    SetShaderValueTexture(gShUber, GetShaderLocation(gShUber, "uStreakTex"), gStreakUp[0].texture);
    DrawTexturePro(src.texture, Rectangle{ 0, 0, (float)sw, -(float)sh }, dst, Vector2{ 0, 0 }, 0.0f, WHITE);
    EndShaderMode();
    EndDrawing();
}

static inline void CuteEnsureVfxReady()
{
    if (gVfxInit) return;
    gShPrefilter = LoadShaderFromMemory(nullptr, kPrefilterFs);
    gShBlurH = LoadShaderFromMemory(nullptr, kBlurHFs);
    gShBlurV = LoadShaderFromMemory(nullptr, kBlurVFs);
    gShUpsample = LoadShaderFromMemory(nullptr, kUpsampleFs);
    gShStreakPre = LoadShaderFromMemory(nullptr, kStreakPreFs);
    gShStreakDown = LoadShaderFromMemory(nullptr, kStreakDownFs);
    gShStreakUp = LoadShaderFromMemory(nullptr, kStreakUpFs);
    gShUber = LoadShaderFromMemory(nullptr, kUberFs);
    gCutePostProcessFn = CuteRenderVfxComposite;
    gCuteVfxCleanupFn = CuteVfxCleanup;
    gVfxInit = true;
}

static inline void CuteBeginGlowLayer(float intensity)
{
    CuteEnsureVfxReady();
    if (!gCuteCanvas.active || gInGlowLayer) return;
    int w = gCuteCanvas.width, h = gCuteCanvas.height;
    if (gGlowTemp.id == 0 || gGlowTemp.texture.width != w || gGlowTemp.texture.height != h)
    {
        if (gGlowTemp.id) UnloadRenderTexture(gGlowTemp);
        bool hdr = false;
        gGlowTemp = CuteLoadHdrOrLdrRT(w, h, hdr);
        SetTextureFilter(gGlowTemp.texture, TEXTURE_FILTER_BILINEAR);
    }
    EndTextureMode(); BeginTextureMode(gGlowTemp); ClearBackground(BLANK);
    gCurGlowMul = intensity; gInGlowLayer = true;
}

static inline void CuteEndGlowLayer()
{
    if (!gInGlowLayer) return;
    gInGlowLayer = false; EndTextureMode();
    int w = gGlowTemp.texture.width, h = gGlowTemp.texture.height;
    Rectangle sr = { 0, 0, (float)w, -(float)h }, dr = { 0, 0, (float)w, (float)h };
    float clamped = (gCurGlowMul > 1.0f) ? 1.0f : ((gCurGlowMul < 0.0f) ? 0.0f : gCurGlowMul);
    unsigned char aB = (unsigned char)(clamped * 255.0f);
    BeginTextureMode(gCuteCanvas.emissiveRt); BeginBlendMode(BLEND_ADDITIVE);
    DrawTexturePro(gGlowTemp.texture, sr, dr, Vector2{ 0, 0 }, 0.0f, Color{ 255, 255, 255, aB });
    EndBlendMode(); EndTextureMode();
    BeginTextureMode(gCuteCanvas.rt);
    DrawTexturePro(gGlowTemp.texture, sr, dr, Vector2{ 0, 0 }, 0.0f, WHITE);
    gCuteCanvas.hasEmissiveThisFrame = true;
}

static inline void CuteVfxBloom(float th, float inten, float scatter) { CuteEnsureVfxReady(); gVfx.bloomThreshold = th; gVfx.bloomIntensity = inten; gVfx.bloomScatter = (scatter < 0.05f ? 0.05f : (scatter > 0.98f ? 0.98f : scatter)); }
static inline void CuteVfxBloomTint(Color tint) { CuteEnsureVfxReady(); gVfx.bloomTint = tint; }
static inline void CuteVfxSelectiveGlow(bool only, float str) { CuteEnsureVfxReady(); gVfx.selectiveGlowOnly = only; gVfx.glowLayerStrength = str; }
static inline void CuteVfxColorAdjust(float e, float c, float s, float t) { CuteEnsureVfxReady(); gVfx.exposure = e; gVfx.contrast = c; gVfx.saturation = s; gVfx.temperature = t; }
static inline void CuteVfxSMH(Color s, Color m, Color h, float str) { CuteEnsureVfxReady(); gVfx.shadows = s; gVfx.midtones = m; gVfx.highlights = h; gVfx.smhStrength = str; }
static inline void CuteVfxTonemap(int mode) { CuteEnsureVfxReady(); gVfx.tonemapMode = mode; }
static inline void CuteVfxVignette(float i, float sm, Color c) { CuteEnsureVfxReady(); gVfx.vigIntensity = i; gVfx.vigSmooth = sm; gVfx.vigColor = c; }
static inline void CuteVfxVignetteCenter(float cx, float cy) { CuteEnsureVfxReady(); gVfx.vigCenterX = cx; gVfx.vigCenterY = cy; }
static inline void CuteVfxChromatic(float i) { CuteEnsureVfxReady(); gVfx.chromaIntensity = i; }
static inline void CuteVfxLensFlare(float i, int g) { CuteEnsureVfxReady(); gVfx.flareIntensity = i; gVfx.flareGhosts = g; }
static inline void CuteVfxAnamorphicStreaks(float inten, float len, float thr, float chroma) { CuteEnsureVfxReady(); gVfx.streaksIntensity = inten; gVfx.streaksLength = len; gVfx.streaksThreshold = thr; gVfx.flareChroma = chroma; }
static inline void CuteVfxFilmGrain(float i) { CuteEnsureVfxReady(); gVfx.grainIntensity = i; }
static inline void CuteVfxReset() { gVfx = CuteVfxParams{}; }

struct CuteParticleConfig { float dirDeg = 0, spreadDeg = 360, speedMin = 60, speedMax = 160, gravityY = 0, drag = 0.95f, sizeStart = 6, sizeEnd = 0.5f; Color colorStart = { 255,224,118,255 }, colorEnd = { 255,110,195,0 }; int shape = 0, blend = BLEND_ADDITIVE; };
static CuteParticleConfig gPartCfg = {};
struct CuteParticle { Vector2 pos, vel; float life, maxLife, rot, rotSpd, sz0, sz1; Color c0, c1; int shape, blend; bool active; };
static CuteParticle gCuteParticles[512] = {};
static bool  gPartUseWorldSpace = false;
static float gPartCamX = 0.0f;
static float gPartCamY = 0.0f;

static inline void CuteSetParticleSpace(bool useWorldSpace, float camX, float camY)
{
    gPartUseWorldSpace = useWorldSpace;
    gPartCamX = camX;
    gPartCamY = camY;
}

static inline void CuteShiftParticles(float dx, float dy)
{
    for (int i = 0; i < 512; i++)
    {
        if (!gCuteParticles[i].active) continue;
        gCuteParticles[i].pos.x += dx;
        gCuteParticles[i].pos.y += dy;
    }
}

static inline void CutePartMotion(float dir, float spr, float s0, float s1, float gy, float dr) { gPartCfg.dirDeg = dir; gPartCfg.spreadDeg = spr; gPartCfg.speedMin = s0; gPartCfg.speedMax = s1; gPartCfg.gravityY = gy; gPartCfg.drag = dr; }
static inline void CutePartStyle(float sz0, float sz1, Color c0, Color c1, int sh, int bl) { gPartCfg.sizeStart = sz0; gPartCfg.sizeEnd = sz1; gPartCfg.colorStart = c0; gPartCfg.colorEnd = c1; gPartCfg.shape = sh; gPartCfg.blend = bl; }
static inline void CuteSpawnParticles(float x, float y, int count, Color color, float speed, float life)
{
    int sp = 0; for (int i = 0; i < 512 && sp < count; i++) {
        if (gCuteParticles[i].active) continue;
        float a = (float)GetRandomValue(0, 628) / 100.0f, spd = speed * ((float)GetRandomValue(45, 115) / 100.0f), lf = life * ((float)GetRandomValue(70, 115) / 100.0f);
        gCuteParticles[i] = CuteParticle{ { x,y },{ std::cos(a) * spd,std::sin(a) * spd }, lf,lf, a * 57.3f,(float)GetRandomValue(-180,180), gPartCfg.sizeStart,gPartCfg.sizeEnd, color,Color{ color.r,color.g,color.b,0 }, gPartCfg.shape,gPartCfg.blend, true }; sp++;
    }
}
static inline void CuteEmitParticles(float x, float y, int count, float life)
{
    int sp = 0; for (int i = 0; i < 512 && sp < count; i++) {
        if (gCuteParticles[i].active) continue;
        float deg = gPartCfg.dirDeg + ((float)GetRandomValue(-1000, 1000) / 1000.0f) * gPartCfg.spreadDeg * 0.5f, rad = deg * 0.0174533f;
        float spd = gPartCfg.speedMin + ((float)GetRandomValue(0, 1000) / 1000.0f) * (gPartCfg.speedMax - gPartCfg.speedMin), lf = life * ((float)GetRandomValue(75, 120) / 100.0f);
        gCuteParticles[i] = CuteParticle{ { x,y },{ std::cos(rad) * spd,std::sin(rad) * spd }, lf,lf, deg,(float)GetRandomValue(-200,200), gPartCfg.sizeStart,gPartCfg.sizeEnd, gPartCfg.colorStart,gPartCfg.colorEnd, gPartCfg.shape,gPartCfg.blend, true }; sp++;
    }
}
static inline void CuteUpdateParticles(float dt)
{
    for (int i = 0; i < 512; i++) {
        if (!gCuteParticles[i].active) continue; CuteParticle& p = gCuteParticles[i];
        p.vel.y += gPartCfg.gravityY * dt; float d = std::pow(gPartCfg.drag, dt * 60.0f); p.vel.x *= d; p.vel.y *= d;
        p.pos.x += p.vel.x * dt; p.pos.y += p.vel.y * dt; p.rot += p.rotSpd * dt; p.life -= dt; if (p.life <= 0.0f) p.active = false;
    }
}
static inline void CuteDrawParticles()
{
    for (int i = 0; i < 512; i++)
    {
        if (!gCuteParticles[i].active) continue;
        CuteParticle& p = gCuteParticles[i];
        float t = 1.0f - (p.life / p.maxLife);
        float sz = p.sz0 + (p.sz1 - p.sz0) * t;
        Vector2 dp = gPartUseWorldSpace ? Vector2{ p.pos.x - gPartCamX, p.pos.y - gPartCamY } : p.pos;
        Color col = {
            (unsigned char)(p.c0.r + (p.c1.r - p.c0.r) * t),
            (unsigned char)(p.c0.g + (p.c1.g - p.c0.g) * t),
            (unsigned char)(p.c0.b + (p.c1.b - p.c0.b) * t),
            (unsigned char)(p.c0.a + (p.c1.a - p.c0.a) * t)
        };
        BeginBlendMode(p.blend);
        if (p.shape == 1)      DrawRectanglePro(Rectangle{ dp.x, dp.y, sz * 2, sz * 2 }, Vector2{ sz, sz }, p.rot, col);
        else if (p.shape == 2) DrawCircleLines((int)dp.x, (int)dp.y, sz, col);
        else if (p.shape == 3) DrawPoly(dp, 5, sz * 1.25f, p.rot, col);
        else                   DrawCircleV(dp, sz, col);
        EndBlendMode();
    }
}