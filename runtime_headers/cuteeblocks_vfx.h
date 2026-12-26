// cuteeblocks_vfx.h : Unity-URP-matched HDR Post-Processing (Bloom, GlowLayer, Streaks, Ghosts/Halo, UberPost)
#pragma once

#include "cuteeblocks_window.h"
#include <raylib.h>
#include <rlgl.h>
#include <algorithm>
#include <cmath>

#if defined(PLATFORM_WEB) || defined(__EMSCRIPTEN__)
#define CUTE_GLSL_HEADER "#version 300 es\nprecision highp float;\nprecision highp int;\n"
#else
#define CUTE_GLSL_HEADER "#version 330\n"
#endif

#pragma region Settings & Render Targets

struct CutePostProcessSettings
{
    // Bloom
    float bloomThreshold = 0.69f;
    float bloomIntensity = 0.0f;
    float bloomScatter = 0.80f;
    Color bloomTint = { 255, 255, 255, 255 };
    bool  bloomHighQuality = true;      // 5-tap bicubic upsample vs bilinear 1-tap
    bool  selectiveGlowOnly = false;
    float glowLayerStrength = 1.0f;

    // Color Adjustments & White Balance
    float exposureEv = 0.0f;
    float contrast = 1.0f;              // 1.0 neutral (Unity +35 -> 1.35)
    float saturation = 1.0f;            // 1.0 neutral (Unity 0 -> 1.0)
    float temperature = 0.0f;           // -1..1 (matches Unity -100..100)
    float tint = 0.0f;                  // -1..1 (matches Unity -100..100)
    Color colorFilter = { 255, 255, 255, 255 };
    float hueShiftDegrees = 0.0f;

    // Shadows / Midtones / Highlights
    Color shadows = { 255, 255, 255, 255 };
    Color midtones = { 255, 255, 255, 255 };
    Color highlights = { 255, 255, 255, 255 };
    float smhStrength = 0.0f;
    float smhShadowsStart = 0.0f;
    float smhShadowsEnd = 0.30f;
    float smhHighlightsStart = 0.55f;
    float smhHighlightsEnd = 1.0f;
    float smhShadowsGain = 1.0f;        // Optional HDR lift/gain (> 1.0 brightens)
    float smhMidtonesGain = 1.0f;
    float smhHighlightsGain = 1.0f;

    // Tonemapping (0 = None, 1 = ACES AP1, 2 = Unity Neutral)
    int tonemapMode = 0;

    // Vignette
    float vignetteIntensity = 0.0f;
    float vignetteSmoothness = 0.25f;
    Color vignetteColor = { 0, 0, 0, 255 };
    float vignetteCenterX = 0.5f;
    float vignetteCenterY = 0.5f;
    bool  vignetteRounded = false;

    // Chromatic Aberration, Lens Flare, Streaks & Film Grain
    float chromaticIntensity = 0.0f;
    float flareIntensity = 0.0f;
    int   flareGhosts = 0;              // 0 disables ghosts & halo completely (prevents unexpected aureoles)
    float flareGhostIntensity = 0.25f;
    float flareGhostDispersal = 0.35f;
    float flareThreshold = 0.85f;
    Color flareTint = { 255, 255, 255, 255 };
    float flareHaloIntensity = 0.0f;    // Default 0 = off; enable via CuteVfxLensFlareHalo(...)
    float flareHaloRadius = 0.38f;
    float flareHaloThickness = 0.08f;
    float streaksIntensity = 0.0f;      // Default 0 = off (standalone, decoupled from flareIntensity)
    float streaksLength = 0.25f;
    float streaksThreshold = 0.25f;
    float flareChroma = 0.25f;
    float grainIntensity = 0.0f;
};

static CutePostProcessSettings gPostProcess = {};
static bool gVfxInitialized = false;

static constexpr int kMaxBloomMips = 6; // Unity skipIterations = 1, maxIterations = 6 (1/4 .. 1/128)
static constexpr int kStreakMips   = 4;

static Shader gShaderEmissiveCopy = {};
static Shader gShaderPrefilter = {};
static Shader gShaderBlurHorizontal = {};
static Shader gShaderBlurVertical = {};
static Shader gShaderUpsample = {};
static Shader gShaderStreakPrefilter = {};
static Shader gShaderStreakDown = {};
static Shader gShaderStreakUp = {};
static Shader gShaderFlareGhost = {};
static Shader gShaderUberPost = {};

// Cached uniform locations (resolved once on init — zero per-frame string lookups)
struct CuteVfxUniforms
{
    int emissiveGlowPower = -1;

    int prefilterEmissiveTex = -1, prefilterSrcTexel = -1, prefilterThreshold = -1, prefilterSelectiveOnly = -1, prefilterGlowMul = -1;
    int blurHTexelSize = -1, blurVTexelSize = -1;
    int upsampleLowMip = -1, upsampleLowTexelSize = -1, upsampleScatter = -1, upsampleHighQuality = -1;

    int streakPreTexelSize = -1, streakPreThreshold = -1;
    int streakDownTexelSize = -1, streakDownStepMul = -1;
    int streakUpLowMip = -1, streakUpTexelSize = -1, streakUpStepMul = -1;

    int flareGhostCount = -1, flareGhostChroma = -1, flareGhostAspect = -1;
    int flareGhostIntensity = -1, flareGhostDispersal = -1, flareThreshold = -1, flareTint = -1;
    int flareHaloIntensity = -1, flareHaloRadius = -1, flareHaloThickness = -1;

    int uberBloomTex = -1, uberStreakTex = -1, uberFlareTex = -1, uberSrcTexelSize = -1;
    int uberBloomIntensity = -1, uberBloomTint = -1;
    int uberExposure = -1, uberContrast = -1, uberSaturation = -1;
    int uberWhiteBalance = -1, uberColorFilter = -1, uberHueShift = -1;
    int uberShadows = -1, uberMidtones = -1, uberHighlights = -1;
    int uberSmhStrength = -1, uberSmhRange = -1, uberSmhGain = -1;
    int uberTonemap = -1;
    int uberVignetteIntensity = -1, uberVignetteSmoothness = -1, uberVignetteColor = -1, uberVignetteCenter = -1, uberVignetteRound = -1;
    int uberChroma = -1, uberFlareIntensity = -1, uberHasFlareTex = -1, uberStreaksIntensity = -1, uberFlareChroma = -1;
    int uberGrain = -1, uberTime = -1;
};
static CuteVfxUniforms gUniforms = {};

static RenderTexture2D gBloomDown[kMaxBloomMips] = {};
static RenderTexture2D gBloomTemp[kMaxBloomMips] = {};
static RenderTexture2D gBloomUp[kMaxBloomMips - 1] = {};
static RenderTexture2D gStreakDown[kStreakMips] = {};
static RenderTexture2D gStreakUp[kStreakMips - 1] = {};
static RenderTexture2D gFlareTarget = {};
static RenderTexture2D gGlowLayerTemp = {};

static int   gActiveBloomMips = 0;
static int   gMipBaseWidth = 0;
static int   gMipBaseHeight = 0;
static bool  gInsideGlowLayer = false;
static int   gGlowLayerDepth = 0;
static float gCurrentGlowPower = 1.0f;

#pragma endregion

#pragma region GLSL Shaders (OpenGL 3.3 Core + WebGL2 ES 3.0)

// 0. Unclamped linear HDR emissive copy shader (un-premultiplies alpha-blended sRGB while keeping additive alpha==0 sparks)
static const char* kEmissiveCopyFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform float uGlowPower;

float srgbToLinear1(float c) { return (c <= 0.04045) ? (c / 12.92) : pow((max(c, 0.0) + 0.055) / 1.055, 2.4); }
vec3 srgbToLinear(vec3 c)    { return vec3(srgbToLinear1(c.r), srgbToLinear1(c.g), srgbToLinear1(c.b)); }

void main()
{
    vec4 texel = texture(texture0, fragTexCoord);
    vec3 linearRgb;
    if (texel.a > 0.0001)
    {
        vec3 straightSrgb = max(texel.rgb / texel.a, vec3(0.0));
        linearRgb = srgbToLinear(straightSrgb) * texel.a;
    }
    else
    {
        // Additive particles drawn with RL_ZERO/RL_ONE leave alpha == 0; linearize directly
        linearRgb = srgbToLinear(max(texel.rgb, vec3(0.0)));
    }
    vec3 linearHdr = min(vec3(65472.0), linearRgb * max(uGlowPower, 0.0));
    finalColor = vec4(linearHdr, 0.0);
}
)glsl";

// 1. Unity Bloom.shader: 5-tap Karis-weighted Prefilter (zero shimmer + exact soft-knee threshold)
static const char* kPrefilterFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uEmissiveTex;
uniform vec2  uSrcTexelSize;
uniform float uThreshold;
uniform int   uSelectiveOnly;
uniform float uGlowMul;

float srgbToLinear1(float c) { return (c <= 0.04045) ? (c / 12.92) : pow((max(c, 0.0) + 0.055) / 1.055, 2.4); }
vec3 srgbToLinear(vec3 c)    { return vec3(srgbToLinear1(c.r), srgbToLinear1(c.g), srgbToLinear1(c.b)); }

float karisWeight(vec3 color)
{
    float luma = dot(color, vec3(0.2126729, 0.7151522, 0.0721750));
    return 1.0 / (1.0 + max(luma, 0.0));
}

vec3 fetchHdrSample(vec2 uv)
{
    vec2 safeUv = clamp(uv, uSrcTexelSize * 0.5, vec2(1.0) - uSrcTexelSize * 0.5);
    vec3 emissiveLinear = max(texture(uEmissiveTex, safeUv).rgb, vec3(0.0));
    if (uSelectiveOnly != 0)
        return min(vec3(65472.0), emissiveLinear * max(uGlowMul, 0.0));

    vec3 sceneLinear = srgbToLinear(max(texture(texture0, safeUv).rgb, vec3(0.0)));
    // Use max() instead of sum so GlowLayer(1.0) never double-counts when selectiveGlowOnly == false
    return min(vec3(65472.0), max(sceneLinear, emissiveLinear * max(uGlowMul, 0.0)));
}

void main()
{
    vec2 off = uSrcTexelSize;
    vec3 c0 = fetchHdrSample(fragTexCoord);
    vec3 c1 = fetchHdrSample(fragTexCoord + vec2(-off.x, -off.y));
    vec3 c2 = fetchHdrSample(fragTexCoord + vec2( off.x, -off.y));
    vec3 c3 = fetchHdrSample(fragTexCoord + vec2(-off.x,  off.y));
    vec3 c4 = fetchHdrSample(fragTexCoord + vec2( off.x,  off.y));

    float w0 = karisWeight(c0) * 0.500;
    float w1 = karisWeight(c1) * 0.125;
    float w2 = karisWeight(c2) * 0.125;
    float w3 = karisWeight(c3) * 0.125;
    float w4 = karisWeight(c4) * 0.125;
    vec3 color = (c0 * w0 + c1 * w1 + c2 * w2 + c3 * w3 + c4 * w4) / max(w0 + w1 + w2 + w3 + w4, 0.0001);

    float thresholdLinear = srgbToLinear1(max(uThreshold, 0.0));
    float knee = max(thresholdLinear * 0.5, 0.0001);
    float brightness = max(color.r, max(color.g, color.b));
    float softness = clamp(brightness - thresholdLinear + knee, 0.0, 2.0 * knee);
    softness = (softness * softness) / (4.0 * knee + 0.0001);
    float contribution = max(brightness - thresholdLinear, softness) / max(brightness, 0.0001);
    finalColor = vec4(max(color * contribution, vec3(0.0)), 1.0);
}
)glsl";

// 2. Unity Bloom.shader: FragBlurH (9-tap Gaussian downsample step from previous 2x mip)
static const char* kBlurHorizontalFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uTexelSize;

vec3 sampleClamped(vec2 uv)
{
    vec2 safeUv = clamp(uv, uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5);
    return max(texture(texture0, safeUv).rgb, vec3(0.0));
}

void main()
{
    vec2 stepX = vec2(uTexelSize.x * 2.0, 0.0);
    vec2 uv = fragTexCoord;
    vec3 color = sampleClamped(uv - stepX * 4.0) * 0.01621622
               + sampleClamped(uv - stepX * 3.0) * 0.05405405
               + sampleClamped(uv - stepX * 2.0) * 0.12162162
               + sampleClamped(uv - stepX * 1.0) * 0.19459459
               + sampleClamped(uv)               * 0.22702703
               + sampleClamped(uv + stepX * 1.0) * 0.19459459
               + sampleClamped(uv + stepX * 2.0) * 0.12162162
               + sampleClamped(uv + stepX * 3.0) * 0.05405405
               + sampleClamped(uv + stepX * 4.0) * 0.01621622;
    finalColor = vec4(color, 1.0);
}
)glsl";

// 3. Unity Bloom.shader: FragBlurV (exact 5-tap bilinear Gaussian)
static const char* kBlurVerticalFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uTexelSize;

vec3 sampleOffset(vec2 uv, float offsetY)
{
    vec2 safeUv = clamp(uv + vec2(0.0, offsetY * uTexelSize.y), uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5);
    return max(texture(texture0, safeUv).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;
    vec3 color = sampleOffset(uv, -3.23076923) * 0.07027027
               + sampleOffset(uv, -1.38461538) * 0.31621622
               + sampleOffset(uv,  0.0)        * 0.22702703
               + sampleOffset(uv,  1.38461538) * 0.31621622
               + sampleOffset(uv,  3.23076923) * 0.07027027;
    finalColor = vec4(color, 1.0);
}
)glsl";

// 4. Unity Bloom.shader: FragUpsample with normalized 5-tap Bicubic High Quality Filtering
static const char* kUpsampleFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uLowMip;
uniform vec2  uLowTexelSize;
uniform float uScatter;
uniform int   uHighQuality;

vec3 sampleBicubic(sampler2D tex, vec2 uv, vec2 texelSize)
{
    vec2 texSize = 1.0 / max(texelSize, vec2(0.00001));
    vec2 samplePos = uv * texSize;
    vec2 tc1 = floor(samplePos - 0.5) + 0.5;
    vec2 f = samplePos - tc1;
    vec2 f2 = f * f;
    vec2 f3 = f2 * f;

    vec2 w0 = f2 - 0.5 * (f3 + f);
    vec2 w1 = 1.5 * f3 - 2.5 * f2 + 1.0;
    vec2 w3 = 0.5 * (f3 - f2);
    vec2 w2 = 1.0 - w0 - w1 - w3;

    vec2 w12 = w1 + w2;
    vec2 tc0  = (tc1 - 1.0) * texelSize;
    vec2 tc3  = (tc1 + 2.0) * texelSize;
    vec2 tc12 = (tc1 + w2 / max(w12, vec2(0.00001))) * texelSize;

    vec2 cMin = texelSize * 0.5;
    vec2 cMax = vec2(1.0) - cMin;

    float s0 = w12.x * w0.y;
    float s1 = w0.x  * w12.y;
    float s2 = w12.x * w12.y;
    float s3 = w3.x  * w12.y;
    float s4 = w12.x * w3.y;
    float weightSum = max(s0 + s1 + s2 + s3 + s4, 0.0001);

    vec3 result = max(texture(tex, clamp(vec2(tc12.x, tc0.y),  cMin, cMax)).rgb, vec3(0.0)) * s0
                + max(texture(tex, clamp(vec2(tc0.x,  tc12.y), cMin, cMax)).rgb, vec3(0.0)) * s1
                + max(texture(tex, clamp(vec2(tc12.x, tc12.y), cMin, cMax)).rgb, vec3(0.0)) * s2
                + max(texture(tex, clamp(vec2(tc3.x,  tc12.y), cMin, cMax)).rgb, vec3(0.0)) * s3
                + max(texture(tex, clamp(vec2(tc12.x, tc3.y),  cMin, cMax)).rgb, vec3(0.0)) * s4;
    return max(result / weightSum, vec3(0.0));
}

void main()
{
    vec3 highMip = max(texture(texture0, fragTexCoord).rgb, vec3(0.0));
    vec3 lowMip  = (uHighQuality != 0)
        ? sampleBicubic(uLowMip, fragTexCoord, uLowTexelSize)
        : max(texture(uLowMip, fragTexCoord).rgb, vec3(0.0));
    finalColor = vec4(mix(highMip, lowMip, uScatter), 1.0);
}
)glsl";

// 5. Unity ScreenSpaceLensFlare: horizontal streak prefilter (threshold in linear light!)
static const char* kStreakPrefilterFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2  uTexelSize;
uniform float uThreshold;

float srgbToLinear1(float c) { return (c <= 0.04045) ? (c / 12.92) : pow((max(c, 0.0) + 0.055) / 1.055, 2.4); }

void main()
{
    vec2 uv = fragTexCoord;
    vec2 u0 = clamp(uv - vec2(uTexelSize.x, 0.0), uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5);
    vec2 u1 = clamp(uv + vec2(uTexelSize.x, 0.0), uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5);
    vec3 color = max((texture(texture0, u0).rgb + texture(texture0, u1).rgb) * 0.5, vec3(0.0));

    float thresholdLinear = srgbToLinear1(max(uThreshold, 0.0));
    float brightness = max(color.r, max(color.g, color.b));
    float knee = max(thresholdLinear * 0.5, 0.0001);
    float soft = clamp(brightness - thresholdLinear + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 0.0001);
    color *= max(brightness - thresholdLinear, soft) / max(brightness, 0.0001);
    finalColor = vec4(max(color, vec3(0.0)), 1.0);
}
)glsl";

// 6. Horizontal (1,2,3,3,2,1)/12 downsample sweep
static const char* kStreakDownFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2  uTexelSize;
uniform float uStepMul;

vec3 sampleClamped(vec2 uv)
{
    return max(texture(texture0, clamp(uv, uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5)).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;
    float dx = uTexelSize.x * uStepMul;
    vec3 color = sampleClamped(uv - vec2(dx * 5.0, 0.0)) * (1.0 / 12.0)
               + sampleClamped(uv - vec2(dx * 3.0, 0.0)) * (2.0 / 12.0)
               + sampleClamped(uv - vec2(dx * 1.0, 0.0)) * (3.0 / 12.0)
               + sampleClamped(uv + vec2(dx * 1.0, 0.0)) * (3.0 / 12.0)
               + sampleClamped(uv + vec2(dx * 3.0, 0.0)) * (2.0 / 12.0)
               + sampleClamped(uv + vec2(dx * 5.0, 0.0)) * (1.0 / 12.0);
    finalColor = vec4(color, 1.0);
}
)glsl";

// 7. Horizontal (1,2,1)/4 upsample blended with the corresponding downsample mip
static const char* kStreakUpFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uLowMip;
uniform vec2  uTexelSize;
uniform float uStepMul;

vec3 sampleClamped(sampler2D tex, vec2 uv)
{
    return max(texture(tex, clamp(uv, uTexelSize * 0.5, vec2(1.0) - uTexelSize * 0.5)).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;
    float dx = uTexelSize.x * uStepMul * 1.5;
    vec3 blurred = sampleClamped(uLowMip, uv - vec2(dx, 0.0)) * 0.25
                 + sampleClamped(uLowMip, uv) * 0.50
                 + sampleClamped(uLowMip, uv + vec2(dx, 0.0)) * 0.25;
    vec3 base = max(texture(texture0, uv).rgb, vec3(0.0));
    finalColor = vec4(mix(base, blurred, 0.65), 1.0);
}
)glsl";

// 8. Screen-Space Lens Flare Ghost & Chromatic Halo pass (mirrors bright bloom features across screen center)
static const char* kFlareGhostFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform int   uGhostCount;
uniform float uGhostIntensity;
uniform float uGhostDispersal;
uniform float uThreshold;
uniform vec3  uFlareTint;
uniform float uHaloIntensity;
uniform float uHaloRadius;
uniform float uHaloThickness;
uniform float uChroma;
uniform float uAspect;

float srgbToLinear1(float c) { return (c <= 0.04045) ? (c / 12.92) : pow((max(c, 0.0) + 0.055) / 1.055, 2.4); }
vec3 srgbToLinear(vec3 c)    { return vec3(srgbToLinear1(c.r), srgbToLinear1(c.g), srgbToLinear1(c.b)); }

vec3 thresholdSample(vec2 uv)
{
    vec3 color = max(texture(texture0, clamp(uv, 0.0, 1.0)).rgb, vec3(0.0));
    float thresholdLin = srgbToLinear1(max(uThreshold, 0.0));
    float brightness = max(color.r, max(color.g, color.b));
    float contribution = max(brightness - thresholdLin, 0.0) / max(brightness, 0.0001);
    return color * contribution;
}

vec3 sampleChromatic(vec2 uv, vec2 dir, float dist)
{
    return vec3(
        thresholdSample(uv - dir * dist).r,
        thresholdSample(uv).g,
        thresholdSample(uv + dir * dist).b
    );
}

void main()
{
    vec2 flipped = vec2(1.0) - fragTexCoord;
    vec2 ghostVector = (vec2(0.5) - flipped) * max(uGhostDispersal, 0.05);
    vec2 direction = (length(ghostVector) > 0.0001) ? normalize(ghostVector) : vec2(1.0, 0.0);
    float chromaOffset = uChroma * 0.010;
    vec2 aspectScale = vec2(uAspect, 1.0);
    float maxRadius = max(length(vec2(0.5 * uAspect, 0.5)), 0.001);

    vec3 result = vec3(0.0);

    // Subtle mirrored ghost reflections (tight radial falloff so edges stay dark & crisp)
    int count = clamp(uGhostCount, 0, 6);
    if (count > 0 && uGhostIntensity > 0.0001)
    {
        for (int i = 0; i < 6; i++)
        {
            if (i >= count)
                break;
            float t = float(i + 1);
            vec2 offset = flipped + ghostVector * t;
            if (offset.x < 0.0 || offset.x > 1.0 || offset.y < 0.0 || offset.y > 1.0)
                continue;
            float centerDist = length((vec2(0.5) - offset) * aspectScale) / maxRadius;
            float weight = pow(max(1.0 - centerDist, 0.0), 6.0) * (1.0 / (0.8 + 0.5 * t));
            result += sampleChromatic(offset, direction, chromaOffset) * weight;
        }
        result *= uGhostIntensity;
    }

    // Thin circular halo ring (instead of a screen-filling dome!)
    if (uHaloIntensity > 0.0001)
    {
        float distFromCenter = length((flipped - vec2(0.5)) * aspectScale) / maxRadius;
        float thickness = max(uHaloThickness, 0.01);
        float ring = exp(-pow((distFromCenter - uHaloRadius) / thickness, 2.0));
        vec2 haloUv = flipped + direction * uHaloRadius * 0.5;
        result += sampleChromatic(haloUv, direction, chromaOffset * 1.2) * (ring * uHaloIntensity);
    }

    finalColor = vec4(max(result * srgbToLinear(uFlareTint), vec3(0.0)), 1.0);
}
)glsl";

// 9. Exact Unity UberPost + AP1 ACES + Unity Neutral + LMS White Balance + LogC Contrast + Linear SMH
static const char* kUberPostFragment = CUTE_GLSL_HEADER R"glsl(
in vec2 fragTexCoord;
out vec4 finalColor;

uniform sampler2D texture0;
uniform sampler2D uBloomTex;
uniform sampler2D uStreakTex;
uniform sampler2D uFlareTex;
uniform vec2  uSrcTexelSize;
uniform float uBloomInt;
uniform vec3  uBloomTint;
uniform float uExposure;
uniform float uContrast;
uniform float uSaturation;
uniform vec3  uWhiteBalance;
uniform vec3  uColorFilter;
uniform float uHueShift;
uniform vec3  uShadows;
uniform vec3  uMidtones;
uniform vec3  uHighlights;
uniform float uSmhStr;
uniform vec4  uSmhRange; // x=shStart, y=shEnd, z=hiStart, w=hiEnd
uniform vec3  uSmhGain;  // x=shGain, y=midGain, z=hiGain
uniform int   uTonemap;
uniform float uVigInt;
uniform float uVigSmooth;
uniform vec3  uVigCol;
uniform vec2  uVigCenter;
uniform int   uVigRounded;
uniform float uChroma;
uniform float uFlareInt;
uniform int   uHasFlareTex;
uniform float uStreaksInt;
uniform float uFlareChroma;
uniform float uGrain;
uniform float uTime;

float srgbToLinear1(float c) { return (c <= 0.04045) ? (c / 12.92) : pow((max(c, 0.0) + 0.055) / 1.055, 2.4); }
vec3 srgbToLinear(vec3 c)    { return vec3(srgbToLinear1(c.r), srgbToLinear1(c.g), srgbToLinear1(c.b)); }
float linearToSrgb1(float c) { return (c <= 0.0031308) ? (c * 12.92) : (1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055); }
vec3 linearToSrgb(vec3 c)    { return vec3(linearToSrgb1(c.r), linearToSrgb1(c.g), linearToSrgb1(c.b)); }

// Exact Unity Color.hlsl LMS white balance (column-major matrices)
vec3 applyWhiteBalance(vec3 color, vec3 coeffs)
{
    const mat3 linToLms = mat3(
        vec3(0.390405, 0.0708416, 0.0231082),
        vec3(0.549941, 0.963172,  0.128021),
        vec3(0.00892632, 0.00135775, 0.936245)
    );
    const mat3 lmsToLin = mat3(
        vec3( 2.85847,  -0.210182, -0.041812),
        vec3(-1.62879,   1.15820,  -0.118169),
        vec3(-0.024891,  0.000324281, 1.06867)
    );
    vec3 lms = linToLms * color;
    lms *= coeffs;
    return max(lmsToLin * lms, vec3(0.0));
}

vec3 rgbToHsv(vec3 c)
{
    vec4 K = vec4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    vec4 p = (c.g < c.b) ? vec4(c.bg, K.wz) : vec4(c.gb, K.xy);
    vec4 q = (c.r < p.x) ? vec4(p.xyw, c.r) : vec4(c.r, p.yzx);
    float d = q.x - min(q.w, q.y);
    float e = 1.0e-10;
    return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + e)), d / (q.x + e), q.x);
}

vec3 hsvToRgb(vec3 c)
{
    vec3 p = abs(fract(c.xxx + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return c.z * mix(vec3(1.0), clamp(p - 1.0, 0.0, 1.0), c.y);
}

// Stephen Hill / Unity ACES AP1 RRT + ODT fitted transform (column-major matrices)
vec3 acesAp1Tonemap(vec3 color)
{
    const mat3 acesInput = mat3(
        vec3(0.59719, 0.07600, 0.02840),
        vec3(0.35458, 0.90834, 0.13383),
        vec3(0.04823, 0.01566, 0.83777)
    );
    const mat3 acesOutput = mat3(
        vec3( 1.60475, -0.10208, -0.00327),
        vec3(-0.53108,  1.10813, -0.07276),
        vec3(-0.07367, -0.00605,  1.07602)
    );
    vec3 v = acesInput * max(color, vec3(0.0));
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return clamp(acesOutput * (a / b), 0.0, 1.0);
}

// Exact normalized Unity Neutral tonemap curve (whiteLevel = 5.3 maps exactly to 1.0)
vec3 neutralCurve(vec3 x)
{
    const float a = 0.2, b = 0.29, c = 0.24, d = 0.272, e = 0.02, f = 0.3;
    return ((x * (a * x + c * b) + d * e) / (x * (a * x + b) + d * f)) - e / f;
}
vec3 neutralTonemap(vec3 color)
{
    color = max(color, vec3(0.0));
    const float whiteLevel = 5.3;
    vec3 whiteScale = vec3(1.0) / neutralCurve(vec3(whiteLevel));
    return clamp(neutralCurve(color) * whiteScale, 0.0, 1.0);
}

vec3 sampleSrc(vec2 uv)
{
    vec2 safeUv = clamp(uv, uSrcTexelSize * 0.5, vec2(1.0) - uSrcTexelSize * 0.5);
    return max(texture(texture0, safeUv).rgb, vec3(0.0));
}

void main()
{
    vec2 uv = fragTexCoord;

    // 1. Chromatic Aberration in linear light (exact Unity 3-sample spectral chord)
    vec3 color = srgbToLinear(sampleSrc(uv));
    if (uChroma > 0.0001)
    {
        float chromaAmt = uChroma * 0.05;
        vec2 coords = 2.0 * uv - 1.0;
        vec2 endUv  = uv - coords * dot(coords, coords) * chromaAmt;
        vec2 delta  = (endUv - uv) / 3.0;
        color.g = srgbToLinear(sampleSrc(uv + delta)).g;
        color.b = srgbToLinear(sampleSrc(uv + delta * 2.0)).b;
    }

    // 2. Bloom composite (linear space)
    if (uBloomInt > 0.0001)
    {
        vec3 bloom = max(texture(uBloomTex, uv).rgb, vec3(0.0));
        color += bloom * uBloomInt * srgbToLinear(uBloomTint);
    }

    // 3. Screen-Space Lens Flare: mirrored ghosts + halo (when enabled)
    if (uFlareInt > 0.0001 && uHasFlareTex != 0)
        color += max(texture(uFlareTex, uv).rgb, vec3(0.0)) * uFlareInt;

    // 4. Standalone horizontal anamorphic streaks
    if (uStreaksInt > 0.0001)
    {
        vec3 streak;
        if (uFlareChroma > 0.0001)
        {
            vec2 coords = 2.0 * uv - 1.0;
            vec2 endUv  = uv - coords * dot(coords, coords) * (uFlareChroma * 0.05);
            vec2 diff   = (endUv - uv) / 3.0;
            streak.r = max(texture(uStreakTex, clamp(uv, 0.0, 1.0)).r, 0.0);
            streak.g = max(texture(uStreakTex, clamp(uv + diff, 0.0, 1.0)).g, 0.0);
            streak.b = max(texture(uStreakTex, clamp(uv + diff * 2.0, 0.0, 1.0)).b, 0.0);
        }
        else
        {
            streak = max(texture(uStreakTex, uv).rgb, vec3(0.0));
        }
        color += streak * uStreaksInt;
    }

    // 5. Vignette (before color grading, matching Unity URP UberPost)
    if (uVigInt > 0.0001)
    {
        vec2 center = vec2(uVigCenter.x, 1.0 - uVigCenter.y);
        vec2 dist = abs(uv - center) * (uVigInt * 3.0);
        if (uVigRounded != 0)
        {
            float aspect = uSrcTexelSize.y / max(uSrcTexelSize.x, 0.00001);
            dist.x *= aspect;
        }
        float smoothness = max(0.01, uVigSmooth * 5.0);
        float factor = pow(clamp(1.0 - dot(dist, dist), 0.0, 1.0), smoothness);
        color *= mix(srgbToLinear(uVigCol), vec3(1.0), factor);
    }

    // 6. Exposure, Color Filter, LMS White Balance & Hue Shift
    color *= pow(2.0, uExposure);
    color *= srgbToLinear(uColorFilter);
    color = applyWhiteBalance(color, uWhiteBalance);
    if (abs(uHueShift) > 0.01)
    {
        vec3 hsv = rgbToHsv(max(color, vec3(0.0)));
        hsv.x = fract(hsv.x + uHueShift / 360.0);
        color = max(hsvToRgb(hsv), vec3(0.0));
    }

    // 7. Alexa LogC Contrast around ACEScc mid-gray (0.4135884)
    if (abs(uContrast - 1.0) > 0.001)
    {
        const float a = 5.555556, b = 0.047996, c = 0.244161, d = 0.386036, midGray = 0.4135884;
        vec3 logC = c * (log(max(a * max(color, vec3(0.0)) + b, vec3(0.0001))) / log(10.0)) + d;
        logC = (logC - midGray) * uContrast + midGray;
        color = max((pow(vec3(10.0), (logC - d) / c) - b) / a, vec3(0.0));
    }

    // 8. Linear-space Shadows / Midtones / Highlights with configurable ranges and optional > 1.0 HDR gain
    if (uSmhStr > 0.001)
    {
        float luma = dot(color, vec3(0.2126729, 0.7151522, 0.0721750));
        float shWeight = 1.0 - smoothstep(uSmhRange.x, max(uSmhRange.x + 0.001, uSmhRange.y), luma);
        float hiWeight = smoothstep(uSmhRange.z, max(uSmhRange.z + 0.001, uSmhRange.w), luma);
        float midWeight = max(0.0, 1.0 - shWeight - hiWeight);
        vec3 sLin = srgbToLinear(uShadows) * max(uSmhGain.x, 0.0);
        vec3 mLin = srgbToLinear(uMidtones) * max(uSmhGain.y, 0.0);
        vec3 hLin = srgbToLinear(uHighlights) * max(uSmhGain.z, 0.0);
        vec3 graded = color * (sLin * shWeight + mLin * midWeight + hLin * hiWeight);
        color = mix(color, max(graded, vec3(0.0)), uSmhStr);
    }

    // 9. Saturation
    float lum = dot(color, vec3(0.2126729, 0.7151522, 0.0721750));
    color = max(vec3(lum) + uSaturation * (color - vec3(lum)), vec3(0.0));

    // 10. Optional Tonemap (0 = None, 1 = ACES AP1, 2 = Unity Neutral)
    if (uTonemap == 1)      color = acesAp1Tonemap(color);
    else if (uTonemap == 2) color = neutralTonemap(color);

    // 11. Linear -> sRGB display encoding + luminance-weighted anti-banding Film Grain
    color = linearToSrgb(clamp(color, 0.0, 1.0));
    if (uGrain > 0.001)
    {
        float grainNoise = fract(sin(dot(uv * 913.7 + uTime * 29.3, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
        float outLuma = dot(color, vec3(0.2126, 0.7152, 0.0722));
        float response = 1.0 - smoothstep(0.0, 1.0, abs(outLuma * 2.0 - 1.0));
        color += grainNoise * uGrain * 0.045 * (0.25 + 0.75 * response);
    }

    finalColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}
)glsl";

#pragma endregion

#pragma region White Balance Math & Lifecycle

static inline float standardIlluminantY(float x)
{
    return 2.87f * x - 3.0f * x * x - 0.27509507f;
}

static inline void computeWhiteBalanceLmsCoeffs(float temperature, float tint, float outCoeffs[3])
{
    // Exact Unity ColorUtils.ColorBalanceToLMSCoeffs (temperature/tint scaled from [-1..1] to [-100..100])
    float t1 = (temperature * 100.0f) / 65.0f;
    float t2 = (tint * 100.0f) / 65.0f;

    float x = 0.31271f - t1 * (t1 < 0.0f ? 0.1f : 0.05f);
    float y = standardIlluminantY(x) + t2 * 0.05f;

    float Y = 1.0f;
    float X = Y * x / (y > 0.0001f ? y : 0.0001f);
    float Z = Y * (1.0f - x - y) / (y > 0.0001f ? y : 0.0001f);

    float L =  0.7328f * X + 0.4296f * Y - 0.1624f * Z;
    float M = -0.7036f * X + 1.6975f * Y + 0.0061f * Z;
    float S =  0.0030f * X + 0.0136f * Y + 0.9834f * Z;

    outCoeffs[0] = 0.949237f / (L > 0.0001f ? L : 0.0001f);
    outCoeffs[1] = 1.03542f  / (M > 0.0001f ? M : 0.0001f);
    outCoeffs[2] = 1.08728f  / (S > 0.0001f ? S : 0.0001f);
}

static inline void CuteVfxUnloadShaders()
{
    auto unload = [](Shader& shader) {
        if (shader.id) { UnloadShader(shader); shader = {}; }
    };
    unload(gShaderEmissiveCopy);
    unload(gShaderPrefilter);
    unload(gShaderBlurHorizontal);
    unload(gShaderBlurVertical);
    unload(gShaderUpsample);
    unload(gShaderStreakPrefilter);
    unload(gShaderStreakDown);
    unload(gShaderStreakUp);
    unload(gShaderFlareGhost);
    unload(gShaderUberPost);
}

static inline void CuteVfxCleanup()
{
    CuteVfxUnloadShaders();

    for (int i = 0; i < kMaxBloomMips; i++)
    {
        if (gBloomDown[i].id) { UnloadRenderTexture(gBloomDown[i]); gBloomDown[i] = {}; }
        if (gBloomTemp[i].id) { UnloadRenderTexture(gBloomTemp[i]); gBloomTemp[i] = {}; }
        if (i < kMaxBloomMips - 1 && gBloomUp[i].id) { UnloadRenderTexture(gBloomUp[i]); gBloomUp[i] = {}; }
    }
    for (int i = 0; i < kStreakMips; i++)
    {
        if (gStreakDown[i].id) { UnloadRenderTexture(gStreakDown[i]); gStreakDown[i] = {}; }
        if (i < kStreakMips - 1 && gStreakUp[i].id) { UnloadRenderTexture(gStreakUp[i]); gStreakUp[i] = {}; }
    }
    if (gFlareTarget.id)   { UnloadRenderTexture(gFlareTarget);   gFlareTarget = {}; }
    if (gGlowLayerTemp.id) { UnloadRenderTexture(gGlowLayerTemp); gGlowLayerTemp = {}; }

    gActiveBloomMips   = 0;
    gMipBaseWidth      = 0;
    gMipBaseHeight     = 0;
    gInsideGlowLayer   = false;
    gGlowLayerDepth    = 0;
    gVfxInitialized    = false;
    gCutePostProcessFn = nullptr;
    gCuteVfxCleanupFn  = nullptr;
}

static inline void CuteEnsureMipChain(int width, int height)
{
    if (gMipBaseWidth == width && gMipBaseHeight == height && gBloomDown[0].id != 0)
        return;

    for (int i = 0; i < kMaxBloomMips; i++)
    {
        if (gBloomDown[i].id) { UnloadRenderTexture(gBloomDown[i]); gBloomDown[i] = {}; }
        if (gBloomTemp[i].id) { UnloadRenderTexture(gBloomTemp[i]); gBloomTemp[i] = {}; }
        if (i < kMaxBloomMips - 1 && gBloomUp[i].id) { UnloadRenderTexture(gBloomUp[i]); gBloomUp[i] = {}; }
    }
    for (int i = 0; i < kStreakMips; i++)
    {
        if (gStreakDown[i].id) { UnloadRenderTexture(gStreakDown[i]); gStreakDown[i] = {}; }
        if (i < kStreakMips - 1 && gStreakUp[i].id) { UnloadRenderTexture(gStreakUp[i]); gStreakUp[i] = {}; }
    }
    if (gFlareTarget.id) { UnloadRenderTexture(gFlareTarget); gFlareTarget = {}; }

    int maxDimension = (width > height) ? width : height;
    gActiveBloomMips = std::clamp(int(std::floor(std::log2(float(maxDimension > 1 ? maxDimension : 1)))) - 2, 1, kMaxBloomMips);

    // Unity skipIterations = 1 -> start at 1/4 resolution
    int currentWidth  = (width > 4) ? (width / 4) : 1;
    int currentHeight = (height > 4) ? (height / 4) : 1;
    for (int i = 0; i < gActiveBloomMips; i++)
    {
        bool hdrFlag = false;
        gBloomDown[i] = CuteLoadHdrOrLdrRenderTarget(currentWidth, currentHeight, hdrFlag);
        gBloomTemp[i] = CuteLoadHdrOrLdrRenderTarget(currentWidth, currentHeight, hdrFlag);
        SetTextureFilter(gBloomDown[i].texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gBloomDown[i].texture, TEXTURE_WRAP_CLAMP);
        SetTextureFilter(gBloomTemp[i].texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gBloomTemp[i].texture, TEXTURE_WRAP_CLAMP);
        if (i < gActiveBloomMips - 1)
        {
            gBloomUp[i] = CuteLoadHdrOrLdrRenderTarget(currentWidth, currentHeight, hdrFlag);
            SetTextureFilter(gBloomUp[i].texture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(gBloomUp[i].texture, TEXTURE_WRAP_CLAMP);
        }
        currentWidth  = (currentWidth > 2) ? (currentWidth / 2) : 1;
        currentHeight = (currentHeight > 2) ? (currentHeight / 2) : 1;
    }

    // Streak pyramid starts at gBloomDown[0] resolution (1/4 res) and shrinks horizontally only
    int streakWidth  = (width > 4) ? (width / 4) : 1;
    int streakHeight = (height > 4) ? (height / 4) : 1;
    for (int i = 0; i < kStreakMips; i++)
    {
        bool hdrFlag = false;
        gStreakDown[i] = CuteLoadHdrOrLdrRenderTarget(streakWidth, streakHeight, hdrFlag);
        SetTextureFilter(gStreakDown[i].texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gStreakDown[i].texture, TEXTURE_WRAP_CLAMP);
        if (i < kStreakMips - 1)
        {
            gStreakUp[i] = CuteLoadHdrOrLdrRenderTarget(streakWidth, streakHeight, hdrFlag);
            SetTextureFilter(gStreakUp[i].texture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(gStreakUp[i].texture, TEXTURE_WRAP_CLAMP);
        }
        streakWidth = (streakWidth > 2) ? (streakWidth / 2) : 1;
    }

    bool flareHdr = false;
    gFlareTarget = CuteLoadHdrOrLdrRenderTarget((width > 4) ? (width / 4) : 1, (height > 4) ? (height / 4) : 1, flareHdr);
    SetTextureFilter(gFlareTarget.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(gFlareTarget.texture, TEXTURE_WRAP_CLAMP);

    gMipBaseWidth  = width;
    gMipBaseHeight = height;
}

static inline void CuteBlitFullTarget(RenderTexture2D source, RenderTexture2D destination)
{
    DrawTexturePro(source.texture,
                   Rectangle{ 0.0f, 0.0f, float(source.texture.width), -float(source.texture.height) },
                   Rectangle{ 0.0f, 0.0f, float(destination.texture.width), float(destination.texture.height) },
                   Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
}

static inline void CuteRenderVfxComposite(RenderTexture2D sceneSource, RenderTexture2D emissiveSource, Rectangle destination)
{
    int sourceWidth  = sceneSource.texture.width;
    int sourceHeight = sceneSource.texture.height;
    CuteEnsureMipChain(sourceWidth, sourceHeight);

    bool needStreaks = (gPostProcess.streaksIntensity > 0.0001f);
    bool needGhosts  = (gPostProcess.flareIntensity > 0.0001f) &&
                       ((gPostProcess.flareGhosts > 0 && gPostProcess.flareGhostIntensity > 0.0001f) ||
                        gPostProcess.flareHaloIntensity > 0.0001f);
    bool needBloom   = (gPostProcess.bloomIntensity > 0.0001f || needStreaks || needGhosts);

    RenderTexture2D finalBloom = gBloomDown[0];
    if (needBloom)
    {
        float srcTexel[2] = { 1.0f / float(sourceWidth), 1.0f / float(sourceHeight) };
        int selectiveFlag = gPostProcess.selectiveGlowOnly ? 1 : 0;
        SetShaderValue(gShaderPrefilter, gUniforms.prefilterSrcTexel, srcTexel, SHADER_UNIFORM_VEC2);
        SetShaderValue(gShaderPrefilter, gUniforms.prefilterThreshold, &gPostProcess.bloomThreshold, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderPrefilter, gUniforms.prefilterSelectiveOnly, &selectiveFlag, SHADER_UNIFORM_INT);
        SetShaderValue(gShaderPrefilter, gUniforms.prefilterGlowMul, &gPostProcess.glowLayerStrength, SHADER_UNIFORM_FLOAT);

        BeginTextureMode(gBloomDown[0]);
        ClearBackground(BLACK);
        BeginShaderMode(gShaderPrefilter);
        SetShaderValueTexture(gShaderPrefilter, gUniforms.prefilterEmissiveTex, emissiveSource.texture);
        CuteBlitFullTarget(sceneSource, gBloomDown[0]);
        EndShaderMode();
        EndTextureMode();

        for (int i = 1; i < gActiveBloomMips; i++)
        {
            RenderTexture2D previous = gBloomDown[i - 1];
            float texelH[2] = { 1.0f / float(previous.texture.width), 1.0f / float(previous.texture.height) };
            SetShaderValue(gShaderBlurHorizontal, gUniforms.blurHTexelSize, texelH, SHADER_UNIFORM_VEC2);
            BeginTextureMode(gBloomTemp[i]);
            ClearBackground(BLACK);
            BeginShaderMode(gShaderBlurHorizontal);
            CuteBlitFullTarget(previous, gBloomTemp[i]);
            EndShaderMode();
            EndTextureMode();

            float texelV[2] = { 1.0f / float(gBloomTemp[i].texture.width), 1.0f / float(gBloomTemp[i].texture.height) };
            SetShaderValue(gShaderBlurVertical, gUniforms.blurVTexelSize, texelV, SHADER_UNIFORM_VEC2);
            BeginTextureMode(gBloomDown[i]);
            ClearBackground(BLACK);
            BeginShaderMode(gShaderBlurVertical);
            CuteBlitFullTarget(gBloomTemp[i], gBloomDown[i]);
            EndShaderMode();
            EndTextureMode();
        }

        float mappedScatter = 0.05f + std::clamp(gPostProcess.bloomScatter, 0.0f, 1.0f) * 0.90f;
        int highQualityFlag = gPostProcess.bloomHighQuality ? 1 : 0;
        RenderTexture2D previousUp = gBloomDown[gActiveBloomMips - 1];
        for (int i = gActiveBloomMips - 2; i >= 0; i--)
        {
            float lowTexel[2] = { 1.0f / float(previousUp.texture.width), 1.0f / float(previousUp.texture.height) };
            SetShaderValue(gShaderUpsample, gUniforms.upsampleLowTexelSize, lowTexel, SHADER_UNIFORM_VEC2);
            SetShaderValue(gShaderUpsample, gUniforms.upsampleScatter, &mappedScatter, SHADER_UNIFORM_FLOAT);
            SetShaderValue(gShaderUpsample, gUniforms.upsampleHighQuality, &highQualityFlag, SHADER_UNIFORM_INT);
            BeginTextureMode(gBloomUp[i]);
            ClearBackground(BLACK);
            BeginShaderMode(gShaderUpsample);
            SetShaderValueTexture(gShaderUpsample, gUniforms.upsampleLowMip, previousUp.texture);
            CuteBlitFullTarget(gBloomDown[i], gBloomUp[i]);
            EndShaderMode();
            EndTextureMode();
            previousUp = gBloomUp[i];
        }
        finalBloom = previousUp;
    }

    RenderTexture2D finalStreak = gStreakDown[0];
    if (needStreaks)
    {
        float aspect = float(sourceWidth) / float(sourceHeight > 0 ? sourceHeight : 1);
        float texel0[2] = { 1.0f / float(finalBloom.texture.width), 1.0f / float(finalBloom.texture.height) };
        SetShaderValue(gShaderStreakPrefilter, gUniforms.streakPreTexelSize, texel0, SHADER_UNIFORM_VEC2);
        SetShaderValue(gShaderStreakPrefilter, gUniforms.streakPreThreshold, &gPostProcess.streaksThreshold, SHADER_UNIFORM_FLOAT);
        BeginTextureMode(gStreakDown[0]);
        ClearBackground(BLACK);
        BeginShaderMode(gShaderStreakPrefilter);
        CuteBlitFullTarget(finalBloom, gStreakDown[0]);
        EndShaderMode();
        EndTextureMode();

        for (int i = 1; i < kStreakMips; i++)
        {
            float texel[2] = { 1.0f / float(gStreakDown[i - 1].texture.width), 1.0f / float(gStreakDown[i - 1].texture.height) };
            float stepMul  = gPostProcess.streaksLength * float(i + 1) / (aspect > 0.1f ? aspect : 1.0f) * 2.0f;
            SetShaderValue(gShaderStreakDown, gUniforms.streakDownTexelSize, texel, SHADER_UNIFORM_VEC2);
            SetShaderValue(gShaderStreakDown, gUniforms.streakDownStepMul, &stepMul, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(gStreakDown[i]);
            ClearBackground(BLACK);
            BeginShaderMode(gShaderStreakDown);
            CuteBlitFullTarget(gStreakDown[i - 1], gStreakDown[i]);
            EndShaderMode();
            EndTextureMode();
        }

        RenderTexture2D previousStreak = gStreakDown[kStreakMips - 1];
        for (int i = kStreakMips - 2; i >= 0; i--)
        {
            float texel[2] = { 1.0f / float(previousStreak.texture.width), 1.0f / float(previousStreak.texture.height) };
            float stepMul  = gPostProcess.streaksLength * float(i + 1) / (aspect > 0.1f ? aspect : 1.0f) * 2.0f;
            SetShaderValue(gShaderStreakUp, gUniforms.streakUpTexelSize, texel, SHADER_UNIFORM_VEC2);
            SetShaderValue(gShaderStreakUp, gUniforms.streakUpStepMul, &stepMul, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(gStreakUp[i]);
            ClearBackground(BLACK);
            BeginShaderMode(gShaderStreakUp);
            SetShaderValueTexture(gShaderStreakUp, gUniforms.streakUpLowMip, previousStreak.texture);
            CuteBlitFullTarget(gStreakDown[i], gStreakUp[i]);
            EndShaderMode();
            EndTextureMode();
            previousStreak = gStreakUp[i];
        }
        finalStreak = previousStreak;
    }

    if (needGhosts)
    {
        float aspect       = float(sourceWidth) / float(sourceHeight > 0 ? sourceHeight : 1);
        float flareTint[3] = { gPostProcess.flareTint.r / 255.0f, gPostProcess.flareTint.g / 255.0f, gPostProcess.flareTint.b / 255.0f };
        SetShaderValue(gShaderFlareGhost, gUniforms.flareGhostCount, &gPostProcess.flareGhosts, SHADER_UNIFORM_INT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareGhostIntensity, &gPostProcess.flareGhostIntensity, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareGhostDispersal, &gPostProcess.flareGhostDispersal, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareThreshold, &gPostProcess.flareThreshold, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareTint, flareTint, SHADER_UNIFORM_VEC3);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareHaloIntensity, &gPostProcess.flareHaloIntensity, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareHaloRadius, &gPostProcess.flareHaloRadius, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareHaloThickness, &gPostProcess.flareHaloThickness, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareGhostChroma, &gPostProcess.flareChroma, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShaderFlareGhost, gUniforms.flareGhostAspect, &aspect, SHADER_UNIFORM_FLOAT);
        BeginTextureMode(gFlareTarget);
        ClearBackground(BLACK);
        BeginShaderMode(gShaderFlareGhost);
        CuteBlitFullTarget(finalBloom, gFlareTarget);
        EndShaderMode();
        EndTextureMode();
    }

    float srcTexelSize[2]   = { 1.0f / float(sourceWidth), 1.0f / float(sourceHeight) };
    float bloomTint[3]      = { gPostProcess.bloomTint.r / 255.0f, gPostProcess.bloomTint.g / 255.0f, gPostProcess.bloomTint.b / 255.0f };
    float filterColor[3]    = { gPostProcess.colorFilter.r / 255.0f, gPostProcess.colorFilter.g / 255.0f, gPostProcess.colorFilter.b / 255.0f };
    float shadowsColor[3]   = { gPostProcess.shadows.r / 255.0f, gPostProcess.shadows.g / 255.0f, gPostProcess.shadows.b / 255.0f };
    float midtonesColor[3]  = { gPostProcess.midtones.r / 255.0f, gPostProcess.midtones.g / 255.0f, gPostProcess.midtones.b / 255.0f };
    float highColor[3]      = { gPostProcess.highlights.r / 255.0f, gPostProcess.highlights.g / 255.0f, gPostProcess.highlights.b / 255.0f };
    float vignetteColor[3]  = { gPostProcess.vignetteColor.r / 255.0f, gPostProcess.vignetteColor.g / 255.0f, gPostProcess.vignetteColor.b / 255.0f };
    float vignetteCenter[2] = { gPostProcess.vignetteCenterX, gPostProcess.vignetteCenterY };
    float smhRange[4]       = { gPostProcess.smhShadowsStart, gPostProcess.smhShadowsEnd, gPostProcess.smhHighlightsStart, gPostProcess.smhHighlightsEnd };
    float smhGain[3]        = { gPostProcess.smhShadowsGain, gPostProcess.smhMidtonesGain, gPostProcess.smhHighlightsGain };
    int   roundedFlag       = gPostProcess.vignetteRounded ? 1 : 0;
    int   hasFlareFlag      = needGhosts ? 1 : 0;
    float whiteBalance[3]   = { 1.0f, 1.0f, 1.0f };
    computeWhiteBalanceLmsCoeffs(gPostProcess.temperature, gPostProcess.tint, whiteBalance);
    // Wrap time to prevent FP32 sin() precision stripes in Film Grain during long play sessions
    float timeSeconds = float(std::fmod(GetTime(), 100.0));

    SetShaderValue(gShaderUberPost, gUniforms.uberSrcTexelSize, srcTexelSize, SHADER_UNIFORM_VEC2);
    SetShaderValue(gShaderUberPost, gUniforms.uberBloomIntensity, &gPostProcess.bloomIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberBloomTint, bloomTint, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberExposure, &gPostProcess.exposureEv, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberContrast, &gPostProcess.contrast, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberSaturation, &gPostProcess.saturation, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberWhiteBalance, whiteBalance, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberColorFilter, filterColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberHueShift, &gPostProcess.hueShiftDegrees, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberShadows, shadowsColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberMidtones, midtonesColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberHighlights, highColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberSmhStrength, &gPostProcess.smhStrength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberSmhRange, smhRange, SHADER_UNIFORM_VEC4);
    SetShaderValue(gShaderUberPost, gUniforms.uberSmhGain, smhGain, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberTonemap, &gPostProcess.tonemapMode, SHADER_UNIFORM_INT);
    SetShaderValue(gShaderUberPost, gUniforms.uberVignetteIntensity, &gPostProcess.vignetteIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberVignetteSmoothness, &gPostProcess.vignetteSmoothness, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberVignetteColor, vignetteColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShaderUberPost, gUniforms.uberVignetteCenter, vignetteCenter, SHADER_UNIFORM_VEC2);
    SetShaderValue(gShaderUberPost, gUniforms.uberVignetteRound, &roundedFlag, SHADER_UNIFORM_INT);
    SetShaderValue(gShaderUberPost, gUniforms.uberChroma, &gPostProcess.chromaticIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberFlareIntensity, &gPostProcess.flareIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberHasFlareTex, &hasFlareFlag, SHADER_UNIFORM_INT);
    SetShaderValue(gShaderUberPost, gUniforms.uberStreaksIntensity, &gPostProcess.streaksIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberFlareChroma, &gPostProcess.flareChroma, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberGrain, &gPostProcess.grainIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShaderUberPost, gUniforms.uberTime, &timeSeconds, SHADER_UNIFORM_FLOAT);

    BeginDrawing();
    ClearBackground(BLACK);
    BeginShaderMode(gShaderUberPost);
    SetShaderValueTexture(gShaderUberPost, gUniforms.uberBloomTex, finalBloom.texture);
    SetShaderValueTexture(gShaderUberPost, gUniforms.uberStreakTex, finalStreak.texture);
    if (needGhosts)
        SetShaderValueTexture(gShaderUberPost, gUniforms.uberFlareTex, gFlareTarget.texture);
    DrawTexturePro(sceneSource.texture, Rectangle{ 0.0f, 0.0f, float(sourceWidth), -float(sourceHeight) }, destination, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    EndShaderMode();
    EndDrawing();
}

static inline void CuteEnsureVfxReady()
{
    if (gVfxInitialized)
        return;

    gShaderEmissiveCopy    = LoadShaderFromMemory(nullptr, kEmissiveCopyFragment);
    gShaderPrefilter       = LoadShaderFromMemory(nullptr, kPrefilterFragment);
    gShaderBlurHorizontal  = LoadShaderFromMemory(nullptr, kBlurHorizontalFragment);
    gShaderBlurVertical    = LoadShaderFromMemory(nullptr, kBlurVerticalFragment);
    gShaderUpsample        = LoadShaderFromMemory(nullptr, kUpsampleFragment);
    gShaderStreakPrefilter = LoadShaderFromMemory(nullptr, kStreakPrefilterFragment);
    gShaderStreakDown      = LoadShaderFromMemory(nullptr, kStreakDownFragment);
    gShaderStreakUp        = LoadShaderFromMemory(nullptr, kStreakUpFragment);
    gShaderFlareGhost      = LoadShaderFromMemory(nullptr, kFlareGhostFragment);
    gShaderUberPost        = LoadShaderFromMemory(nullptr, kUberPostFragment);

    if (!gShaderEmissiveCopy.id || !gShaderPrefilter.id || !gShaderBlurHorizontal.id ||
        !gShaderBlurVertical.id || !gShaderUpsample.id || !gShaderStreakPrefilter.id ||
        !gShaderStreakDown.id || !gShaderStreakUp.id || !gShaderFlareGhost.id || !gShaderUberPost.id)
    {
        TraceLog(LOG_ERROR, "CuteeBlocks VFX: One or more post-processing shaders failed to compile; disabling VFX pass.");
        CuteVfxUnloadShaders();
        return;
    }

    gUniforms.emissiveGlowPower      = GetShaderLocation(gShaderEmissiveCopy, "uGlowPower");

    gUniforms.prefilterEmissiveTex   = GetShaderLocation(gShaderPrefilter, "uEmissiveTex");
    gUniforms.prefilterSrcTexel      = GetShaderLocation(gShaderPrefilter, "uSrcTexelSize");
    gUniforms.prefilterThreshold     = GetShaderLocation(gShaderPrefilter, "uThreshold");
    gUniforms.prefilterSelectiveOnly = GetShaderLocation(gShaderPrefilter, "uSelectiveOnly");
    gUniforms.prefilterGlowMul       = GetShaderLocation(gShaderPrefilter, "uGlowMul");

    gUniforms.blurHTexelSize         = GetShaderLocation(gShaderBlurHorizontal, "uTexelSize");
    gUniforms.blurVTexelSize         = GetShaderLocation(gShaderBlurVertical, "uTexelSize");

    gUniforms.upsampleLowMip         = GetShaderLocation(gShaderUpsample, "uLowMip");
    gUniforms.upsampleLowTexelSize   = GetShaderLocation(gShaderUpsample, "uLowTexelSize");
    gUniforms.upsampleScatter        = GetShaderLocation(gShaderUpsample, "uScatter");
    gUniforms.upsampleHighQuality    = GetShaderLocation(gShaderUpsample, "uHighQuality");

    gUniforms.streakPreTexelSize     = GetShaderLocation(gShaderStreakPrefilter, "uTexelSize");
    gUniforms.streakPreThreshold     = GetShaderLocation(gShaderStreakPrefilter, "uThreshold");
    gUniforms.streakDownTexelSize    = GetShaderLocation(gShaderStreakDown, "uTexelSize");
    gUniforms.streakDownStepMul      = GetShaderLocation(gShaderStreakDown, "uStepMul");
    gUniforms.streakUpLowMip         = GetShaderLocation(gShaderStreakUp, "uLowMip");
    gUniforms.streakUpTexelSize      = GetShaderLocation(gShaderStreakUp, "uTexelSize");
    gUniforms.streakUpStepMul        = GetShaderLocation(gShaderStreakUp, "uStepMul");

    gUniforms.flareGhostCount        = GetShaderLocation(gShaderFlareGhost, "uGhostCount");
    gUniforms.flareGhostIntensity    = GetShaderLocation(gShaderFlareGhost, "uGhostIntensity");
    gUniforms.flareGhostDispersal    = GetShaderLocation(gShaderFlareGhost, "uGhostDispersal");
    gUniforms.flareThreshold         = GetShaderLocation(gShaderFlareGhost, "uThreshold");
    gUniforms.flareTint              = GetShaderLocation(gShaderFlareGhost, "uFlareTint");
    gUniforms.flareHaloIntensity     = GetShaderLocation(gShaderFlareGhost, "uHaloIntensity");
    gUniforms.flareHaloRadius        = GetShaderLocation(gShaderFlareGhost, "uHaloRadius");
    gUniforms.flareHaloThickness     = GetShaderLocation(gShaderFlareGhost, "uHaloThickness");
    gUniforms.flareGhostChroma       = GetShaderLocation(gShaderFlareGhost, "uChroma");
    gUniforms.flareGhostAspect       = GetShaderLocation(gShaderFlareGhost, "uAspect");

    gUniforms.uberBloomTex           = GetShaderLocation(gShaderUberPost, "uBloomTex");
    gUniforms.uberStreakTex          = GetShaderLocation(gShaderUberPost, "uStreakTex");
    gUniforms.uberFlareTex           = GetShaderLocation(gShaderUberPost, "uFlareTex");
    gUniforms.uberSrcTexelSize       = GetShaderLocation(gShaderUberPost, "uSrcTexelSize");
    gUniforms.uberBloomIntensity     = GetShaderLocation(gShaderUberPost, "uBloomInt");
    gUniforms.uberBloomTint          = GetShaderLocation(gShaderUberPost, "uBloomTint");
    gUniforms.uberExposure           = GetShaderLocation(gShaderUberPost, "uExposure");
    gUniforms.uberContrast           = GetShaderLocation(gShaderUberPost, "uContrast");
    gUniforms.uberSaturation         = GetShaderLocation(gShaderUberPost, "uSaturation");
    gUniforms.uberWhiteBalance       = GetShaderLocation(gShaderUberPost, "uWhiteBalance");
    gUniforms.uberColorFilter        = GetShaderLocation(gShaderUberPost, "uColorFilter");
    gUniforms.uberHueShift           = GetShaderLocation(gShaderUberPost, "uHueShift");
    gUniforms.uberShadows            = GetShaderLocation(gShaderUberPost, "uShadows");
    gUniforms.uberMidtones           = GetShaderLocation(gShaderUberPost, "uMidtones");
    gUniforms.uberHighlights         = GetShaderLocation(gShaderUberPost, "uHighlights");
    gUniforms.uberSmhStrength        = GetShaderLocation(gShaderUberPost, "uSmhStr");
    gUniforms.uberSmhRange           = GetShaderLocation(gShaderUberPost, "uSmhRange");
    gUniforms.uberSmhGain            = GetShaderLocation(gShaderUberPost, "uSmhGain");
    gUniforms.uberTonemap            = GetShaderLocation(gShaderUberPost, "uTonemap");
    gUniforms.uberVignetteIntensity  = GetShaderLocation(gShaderUberPost, "uVigInt");
    gUniforms.uberVignetteSmoothness = GetShaderLocation(gShaderUberPost, "uVigSmooth");
    gUniforms.uberVignetteColor      = GetShaderLocation(gShaderUberPost, "uVigCol");
    gUniforms.uberVignetteCenter     = GetShaderLocation(gShaderUberPost, "uVigCenter");
    gUniforms.uberVignetteRound      = GetShaderLocation(gShaderUberPost, "uVigRounded");
    gUniforms.uberChroma             = GetShaderLocation(gShaderUberPost, "uChroma");
    gUniforms.uberFlareIntensity     = GetShaderLocation(gShaderUberPost, "uFlareInt");
    gUniforms.uberHasFlareTex        = GetShaderLocation(gShaderUberPost, "uHasFlareTex");
    gUniforms.uberStreaksIntensity   = GetShaderLocation(gShaderUberPost, "uStreaksInt");
    gUniforms.uberFlareChroma        = GetShaderLocation(gShaderUberPost, "uFlareChroma");
    gUniforms.uberGrain              = GetShaderLocation(gShaderUberPost, "uGrain");
    gUniforms.uberTime               = GetShaderLocation(gShaderUberPost, "uTime");

    gCutePostProcessFn = CuteRenderVfxComposite;
    gCuteVfxCleanupFn  = CuteVfxCleanup;
    gVfxInitialized    = true;
}

static inline void CuteBeginGlowLayer(float intensity)
{
    CuteEnsureVfxReady();
    if (!gVfxInitialized || !gCuteCanvas.active)
        return;

    if (gGlowLayerDepth > 0)
    {
        // Keep nested GlowLayer blocks inside the outer layer instead of ending it prematurely
        gGlowLayerDepth++;
        return;
    }

    int width  = gCuteCanvas.width;
    int height = gCuteCanvas.height;
    if (gGlowLayerTemp.id == 0 || gGlowLayerTemp.texture.width != width || gGlowLayerTemp.texture.height != height)
    {
        if (gGlowLayerTemp.id)
            UnloadRenderTexture(gGlowLayerTemp);
        bool hdrFlag = false;
        gGlowLayerTemp = CuteLoadHdrOrLdrRenderTarget(width, height, hdrFlag);
        SetTextureFilter(gGlowLayerTemp.texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gGlowLayerTemp.texture, TEXTURE_WRAP_CLAMP);
    }

    EndTextureMode();
    BeginTextureMode(gGlowLayerTemp);
    ClearBackground(BLANK);
    gCurrentGlowPower = (intensity > 0.0f) ? intensity : 0.0f;
    gGlowLayerDepth   = 1;
    gInsideGlowLayer  = true;
}

static inline void CuteEndGlowLayer()
{
    if (gGlowLayerDepth <= 0)
        return;

    gGlowLayerDepth--;
    if (gGlowLayerDepth > 0)
        return;

    gInsideGlowLayer = false;
    EndTextureMode();

    int width  = gGlowLayerTemp.texture.width;
    int height = gGlowLayerTemp.texture.height;
    Rectangle source = { 0.0f, 0.0f, float(width), -float(height) };
    Rectangle target = { 0.0f, 0.0f, float(width), float(height) };

    // 1. Add unclamped linear HDR emissive RGB directly into emissiveTarget (zero alpha darkening!)
    SetShaderValue(gShaderEmissiveCopy, gUniforms.emissiveGlowPower, &gCurrentGlowPower, SHADER_UNIFORM_FLOAT);
    BeginTextureMode(gCuteCanvas.emissiveTarget);
    rlSetBlendFactorsSeparate(RL_ONE, RL_ONE, RL_ONE, RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
    BeginBlendMode(BLEND_CUSTOM_SEPARATE);
    BeginShaderMode(gShaderEmissiveCopy);
    DrawTexturePro(gGlowLayerTemp.texture, source, target, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    EndShaderMode();
    EndBlendMode();
    EndTextureMode();

    // 2. Composite gGlowLayerTemp onto sceneTarget with premultiplied alpha (opaque, alpha & additive sparks stay exact)
    BeginTextureMode(gCuteCanvas.sceneTarget);
    BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
    DrawTexturePro(gGlowLayerTemp.texture, source, target, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
    EndBlendMode();
    gCuteCanvas.hasEmissiveThisFrame = true;
}

#pragma endregion

#pragma region Public VFX Setters

static inline void CuteVfxBloom(float threshold, float intensity, float scatter)
{
    CuteEnsureVfxReady();
    gPostProcess.bloomThreshold = threshold;
    gPostProcess.bloomIntensity = intensity;
    gPostProcess.bloomScatter   = std::clamp(scatter, 0.0f, 1.0f);
}

static inline void CuteVfxBloomTint(Color tint)                   { CuteEnsureVfxReady(); gPostProcess.bloomTint = tint; }
static inline void CuteVfxBloomQuality(bool highQuality)          { CuteEnsureVfxReady(); gPostProcess.bloomHighQuality = highQuality; }
static inline void CuteVfxSelectiveGlow(bool only, float power)   { CuteEnsureVfxReady(); gPostProcess.selectiveGlowOnly = only; gPostProcess.glowLayerStrength = (power > 0.0f ? power : 0.0f); }
static inline void CuteVfxColorAdjust(float exposure, float contrast, float saturation, float temperature)
{
    CuteEnsureVfxReady();
    gPostProcess.exposureEv  = exposure;
    gPostProcess.contrast    = contrast;
    gPostProcess.saturation  = saturation;
    gPostProcess.temperature = temperature;
}
static inline void CuteVfxWhiteBalance(float temperature, float tint) { CuteEnsureVfxReady(); gPostProcess.temperature = temperature; gPostProcess.tint = tint; }
static inline void CuteVfxColorFilterHue(Color filter, float hueDeg)  { CuteEnsureVfxReady(); gPostProcess.colorFilter = filter; gPostProcess.hueShiftDegrees = hueDeg; }
static inline void CuteVfxSMH(Color shadows, Color midtones, Color highlights, float strength)
{
    CuteEnsureVfxReady();
    gPostProcess.shadows     = shadows;
    gPostProcess.midtones    = midtones;
    gPostProcess.highlights  = highlights;
    gPostProcess.smhStrength = strength;
}
static inline void CuteVfxSmhRange(float shadowsStart, float shadowsEnd, float highlightsStart, float highlightsEnd)
{
    CuteEnsureVfxReady();
    gPostProcess.smhShadowsStart    = shadowsStart;
    gPostProcess.smhShadowsEnd      = shadowsEnd;
    gPostProcess.smhHighlightsStart = highlightsStart;
    gPostProcess.smhHighlightsEnd   = highlightsEnd;
}
static inline void CuteVfxSmhGain(float shadowsGain, float midtonesGain, float highlightsGain)
{
    CuteEnsureVfxReady();
    gPostProcess.smhShadowsGain    = std::max(0.0f, shadowsGain);
    gPostProcess.smhMidtonesGain   = std::max(0.0f, midtonesGain);
    gPostProcess.smhHighlightsGain = std::max(0.0f, highlightsGain);
}
static inline void CuteVfxTonemap(int mode)                                        { CuteEnsureVfxReady(); gPostProcess.tonemapMode = mode; }
static inline void CuteVfxVignette(float intensity, float smoothness, Color color) { CuteEnsureVfxReady(); gPostProcess.vignetteIntensity = intensity; gPostProcess.vignetteSmoothness = smoothness; gPostProcess.vignetteColor = color; }
static inline void CuteVfxVignetteCenter(float centerX, float centerY)             { CuteEnsureVfxReady(); gPostProcess.vignetteCenterX = centerX; gPostProcess.vignetteCenterY = centerY; }
static inline void CuteVfxVignetteRounded(bool rounded)                            { CuteEnsureVfxReady(); gPostProcess.vignetteRounded = rounded; }
static inline void CuteVfxChromatic(float intensity)                               { CuteEnsureVfxReady(); gPostProcess.chromaticIntensity = intensity; }
static inline void CuteVfxLensFlare(float intensity, int ghosts)                   { CuteEnsureVfxReady(); gPostProcess.flareIntensity = intensity; gPostProcess.flareGhosts = std::clamp(ghosts, 0, 6); }

static inline void CuteVfxLensFlareGhosts(float ghostIntensity, float dispersal, float threshold, Color tint)
{
    CuteEnsureVfxReady();
    gPostProcess.flareGhostIntensity = std::max(0.0f, ghostIntensity);
    gPostProcess.flareGhostDispersal = std::clamp(dispersal, 0.05f, 1.5f);
    gPostProcess.flareThreshold = std::max(0.0f, threshold);
    gPostProcess.flareTint = tint;
}

static inline void CuteVfxLensFlareHalo(float haloIntensity, float radius, float thickness)
{
    CuteEnsureVfxReady();
    gPostProcess.flareHaloIntensity = std::max(0.0f, haloIntensity);
    gPostProcess.flareHaloRadius = std::clamp(radius, 0.05f, 0.95f);
    gPostProcess.flareHaloThickness = std::clamp(thickness, 0.01f, 0.40f);
}

static inline void CuteVfxAnamorphicStreaks(float intensity, float length, float threshold, float chroma)
{
    CuteEnsureVfxReady();
    gPostProcess.streaksIntensity = intensity;
    gPostProcess.streaksLength    = length;
    gPostProcess.streaksThreshold = threshold;
    gPostProcess.flareChroma      = chroma;
}
static inline void CuteVfxFilmGrain(float intensity) { CuteEnsureVfxReady(); gPostProcess.grainIntensity = intensity; }
static inline void CuteVfxReset()                    { gPostProcess = CutePostProcessSettings{}; }

#pragma endregion

#pragma region Particle System (512-Slot Zero-Allocation Pool)

struct CuteParticleConfig
{
    float directionDegrees = 0.0f;
    float spreadDegrees = 360.0f;
    float speedMin = 60.0f;
    float speedMax = 160.0f;
    float gravityY = 0.0f;
    float drag = 0.95f;
    float sizeStart = 6.0f;
    float sizeEnd = 0.5f;
    Color colorStart = { 255, 224, 118, 255 };
    Color colorEnd = { 255, 110, 195, 0 };
    int   shape = 0;
    int   blendMode = BLEND_ADDITIVE;
};

struct CuteParticle
{
    Vector2 position;
    Vector2 velocity;
    float   life;
    float   maxLife;
    float   rotation;
    float   rotationSpeed;
    float   sizeStart;
    float   sizeEnd;
    Color   colorStart;
    Color   colorEnd;
    int     shape;
    int     blendMode;
    bool    active;
};

static constexpr int       kMaxParticles = 512;
static CuteParticleConfig  gParticleConfig = {};
static CuteParticle        gParticles[kMaxParticles] = {};
static bool                gParticlesWorldSpace = false;
static float               gParticleCameraX = 0.0f;
static float               gParticleCameraY = 0.0f;

static inline void CuteSetParticleSpace(bool useWorldSpace, float cameraX, float cameraY)
{
    gParticlesWorldSpace = useWorldSpace;
    gParticleCameraX     = cameraX;
    gParticleCameraY     = cameraY;
}

static inline void CuteShiftParticles(float deltaX, float deltaY)
{
    for (int i = 0; i < kMaxParticles; i++)
    {
        if (!gParticles[i].active)
            continue;
        gParticles[i].position.x += deltaX;
        gParticles[i].position.y += deltaY;
    }
}

static inline void CuteClearParticles()
{
    for (int i = 0; i < kMaxParticles; i++)
        gParticles[i].active = false;
}

static inline void CutePartMotion(float direction, float spread, float speedMin, float speedMax, float gravityY, float drag)
{
    gParticleConfig.directionDegrees = direction;
    gParticleConfig.spreadDegrees    = spread;
    gParticleConfig.speedMin         = speedMin;
    gParticleConfig.speedMax         = speedMax;
    gParticleConfig.gravityY         = gravityY;
    gParticleConfig.drag             = drag;
}

static inline void CutePartStyle(float sizeStart, float sizeEnd, Color colorStart, Color colorEnd, int shape, int blendMode)
{
    gParticleConfig.sizeStart  = sizeStart;
    gParticleConfig.sizeEnd    = sizeEnd;
    gParticleConfig.colorStart = colorStart;
    gParticleConfig.colorEnd   = colorEnd;
    gParticleConfig.shape      = shape;
    gParticleConfig.blendMode  = blendMode;
}

static inline void CuteSpawnParticles(float posX, float posY, int count, Color color, float speed, float life)
{
    float safeLife = (life > 0.01f) ? life : 0.01f;
    int spawned = 0;
    for (int i = 0; i < kMaxParticles && spawned < count; i++)
    {
        if (gParticles[i].active)
            continue;
        float angle  = float(GetRandomValue(0, 628)) / 100.0f;
        float spd    = speed * (float(GetRandomValue(45, 115)) / 100.0f);
        float pLife  = safeLife * (float(GetRandomValue(70, 115)) / 100.0f);
        gParticles[i] = CuteParticle{
            { posX, posY },
            { std::cos(angle) * spd, std::sin(angle) * spd },
            pLife, pLife,
            angle * 57.2958f, float(GetRandomValue(-180, 180)),
            gParticleConfig.sizeStart, gParticleConfig.sizeEnd,
            color, Color{ color.r, color.g, color.b, 0 },
            gParticleConfig.shape, gParticleConfig.blendMode, true
        };
        spawned++;
    }
}

static inline void CuteEmitParticles(float posX, float posY, int count, float life)
{
    float safeLife = (life > 0.01f) ? life : 0.01f;
    int spawned = 0;
    for (int i = 0; i < kMaxParticles && spawned < count; i++)
    {
        if (gParticles[i].active)
            continue;
        float degrees = gParticleConfig.directionDegrees + (float(GetRandomValue(-1000, 1000)) / 1000.0f) * gParticleConfig.spreadDegrees * 0.5f;
        float radians = degrees * 0.0174533f;
        float speed   = gParticleConfig.speedMin + (float(GetRandomValue(0, 1000)) / 1000.0f) * (gParticleConfig.speedMax - gParticleConfig.speedMin);
        float pLife   = safeLife * (float(GetRandomValue(75, 120)) / 1000.0f * 10.0f);
        gParticles[i] = CuteParticle{
            { posX, posY },
            { std::cos(radians) * speed, std::sin(radians) * speed },
            pLife, pLife,
            degrees, float(GetRandomValue(-200, 200)),
            gParticleConfig.sizeStart, gParticleConfig.sizeEnd,
            gParticleConfig.colorStart, gParticleConfig.colorEnd,
            gParticleConfig.shape, gParticleConfig.blendMode, true
        };
        spawned++;
    }
}

static inline void CuteUpdateParticles(float deltaTime)
{
    float dragFactor = std::pow(gParticleConfig.drag, deltaTime * 60.0f);
    for (int i = 0; i < kMaxParticles; i++)
    {
        if (!gParticles[i].active)
            continue;
        CuteParticle& particle = gParticles[i];
        particle.velocity.y += gParticleConfig.gravityY * deltaTime;
        particle.velocity.x *= dragFactor;
        particle.velocity.y *= dragFactor;
        particle.position.x += particle.velocity.x * deltaTime;
        particle.position.y += particle.velocity.y * deltaTime;
        particle.rotation   += particle.rotationSpeed * deltaTime;
        particle.life       -= deltaTime;
        if (particle.life <= 0.0f)
            particle.active = false;
    }
}

static inline void CuteDrawParticles()
{
    int activeBlendMode = -1;
    for (int i = 0; i < kMaxParticles; i++)
    {
        if (!gParticles[i].active)
            continue;
        const CuteParticle& particle = gParticles[i];
        if (particle.maxLife <= 0.0001f)
            continue;

        if (particle.blendMode != activeBlendMode)
        {
            if (activeBlendMode != -1)
                EndBlendMode();
            activeBlendMode = particle.blendMode;
            // Inside GlowLayer, additive particles keep destination alpha untouched (zero alpha darkening!)
            if (gInsideGlowLayer && activeBlendMode == BLEND_ADDITIVE)
            {
                rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE, RL_ZERO, RL_ONE, RL_FUNC_ADD, RL_FUNC_ADD);
                BeginBlendMode(BLEND_CUSTOM_SEPARATE);
            }
            else
            {
                BeginBlendMode(activeBlendMode);
            }
        }

        float t    = std::clamp(1.0f - (particle.life / particle.maxLife), 0.0f, 1.0f);
        float size = particle.sizeStart + (particle.sizeEnd - particle.sizeStart) * t;
        Vector2 drawPos = gParticlesWorldSpace
            ? Vector2{ particle.position.x - gParticleCameraX, particle.position.y - gParticleCameraY }
            : particle.position;
        Color color = {
            static_cast<unsigned char>(particle.colorStart.r + (particle.colorEnd.r - particle.colorStart.r) * t),
            static_cast<unsigned char>(particle.colorStart.g + (particle.colorEnd.g - particle.colorStart.g) * t),
            static_cast<unsigned char>(particle.colorStart.b + (particle.colorEnd.b - particle.colorStart.b) * t),
            static_cast<unsigned char>(particle.colorStart.a + (particle.colorEnd.a - particle.colorStart.a) * t)
        };

        if (particle.shape == 1)      DrawRectanglePro(Rectangle{ drawPos.x, drawPos.y, size * 2.0f, size * 2.0f }, Vector2{ size, size }, particle.rotation, color);
        else if (particle.shape == 2) DrawCircleLines(int(drawPos.x), int(drawPos.y), size, color);
        else if (particle.shape == 3) DrawPoly(drawPos, 5, size * 1.25f, particle.rotation, color);
        else                          DrawCircleV(drawPos, size, color);
    }

    if (activeBlendMode != -1)
        EndBlendMode();
}

#pragma endregion