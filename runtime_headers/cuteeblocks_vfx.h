// cuteeblocks_vfx.h : Unity URP-matched HDR 6-mip Dual-Kawase Bloom (tinted), Anamorphic Streaks, SMH, Vignette & 512-particle emitter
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

    int tonemapMode = 0;         // 0 = None, 1 = ACES Filmic, 2 = Reinhard

    float vigIntensity = 0.0f;
    float vigSmooth = 0.25f;
    Color vigColor = { 0, 0, 0, 255 };
    float vigCenterX = 0.5f;
    float vigCenterY = 0.5f;

    float chromaIntensity = 0.0f;

    float flareIntensity = 0.0f;
    int flareGhosts = 0;         // 0 = anamorphic streaks only (matches Unity profile!)
    float streaksIntensity = 0.25f;
    float streaksLength = 0.25f;
    float streaksThreshold = 0.25f;
    float flareChroma = 0.25f;

    float grainIntensity = 0.0f;
};

static CuteVfxParams gVfx = {};
static bool gVfxInit = false;
static Shader gShExtract = {}, gShDown = {}, gShUp = {}, gShComposite = {};
static RenderTexture2D gMipDown[6] = {}, gMipUp[5] = {}, gGlowTemp = {};
static int gMipW = 0, gMipH = 0;
static bool gInGlowLayer = false;
static float gCurGlowMul = 1.0f;

static const char* kVfxExtractFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uEmissiveTex;
uniform float uThreshold;
uniform int uSelectiveOnly;
uniform float uGlowMul;

vec3 srgbToLin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }

void main()
{
    vec4 em = texture(uEmissiveTex, fragTexCoord);
    vec3 outCol = srgbToLin(em.rgb) * em.a * uGlowMul;
    if (uSelectiveOnly == 0)
    {
        vec3 sc = srgbToLin(texture(texture0, fragTexCoord).rgb);
        float br = max(sc.r, max(sc.g, sc.b));
        float knee = max(uThreshold * 0.5, 0.001);
        float soft = clamp(br - uThreshold + knee, 0.0, 2.0 * knee);
        soft = (soft * soft) / (4.0 * knee + 0.00001);
        float contrib = max(soft, br - uThreshold) / max(br, 0.00001);
        outCol += sc * max(contrib, 0.0);
    }
    finalColor = vec4(min(outCol, vec3(64.0)), 1.0);
}
)glsl";

static const char* kVfxDownFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform vec2 uHalfPixel;

void main()
{
    vec2 uv = fragTexCoord;
    vec3 s = texture(texture0, uv).rgb * 4.0;
    s += texture(texture0, uv - uHalfPixel).rgb + texture(texture0, uv + uHalfPixel).rgb;
    s += texture(texture0, uv + vec2(uHalfPixel.x, -uHalfPixel.y)).rgb;
    s += texture(texture0, uv - vec2(uHalfPixel.x, -uHalfPixel.y)).rgb;
    finalColor = vec4(s * 0.125, 1.0);
}
)glsl";

static const char* kVfxUpFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uBaseTex;
uniform vec2 uHalfPixel;
uniform float uScatter;

void main()
{
    vec2 uv = fragTexCoord;
    vec2 hp = uHalfPixel;
    vec3 s = texture(texture0, uv + vec2(-hp.x * 2.0, 0.0)).rgb + texture(texture0, uv + vec2(hp.x * 2.0, 0.0)).rgb;
    s += texture(texture0, uv + vec2(0.0, hp.y * 2.0)).rgb + texture(texture0, uv + vec2(0.0, -hp.y * 2.0)).rgb;
    s += (texture(texture0, uv + vec2(-hp.x,  hp.y)).rgb + texture(texture0, uv + vec2( hp.x,  hp.y)).rgb +
          texture(texture0, uv + vec2( hp.x, -hp.y)).rgb + texture(texture0, uv + vec2(-hp.x, -hp.y)).rgb) * 2.0;
    finalColor = vec4(mix(texture(uBaseTex, uv).rgb, s / 12.0, uScatter), 1.0);
}
)glsl";

static const char* kVfxCompositeFs = R"glsl(
#version 330
in vec2 fragTexCoord;
out vec4 finalColor;
uniform sampler2D texture0;
uniform sampler2D uBloomTex;
uniform float uBloomInt, uExposure, uContrast, uSaturation, uTemp;
uniform vec3 uBloomTint;
uniform vec3 uShadows, uMidtones, uHighlights;
uniform float uSmhStr, uSmhShEnd, uSmhHiStart;
uniform int uTonemap;
uniform float uVigInt, uVigSmooth;
uniform vec3 uVigCol;
uniform vec2 uVigCenter;
uniform float uChroma, uFlareInt, uStreaksInt, uStreaksLen, uStreaksThr, uFlareChroma;
uniform int uFlareGhosts;
uniform float uGrain, uTime;

vec3 srgbToLin(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }
vec3 linToSrgb(vec3 c) { return pow(max(c, vec3(0.0)), vec3(1.0 / 2.2)); }
vec3 aces(vec3 x)      { return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }

void main()
{
    vec2 uv = fragTexCoord;

    // 1. Unity-matched quadratic radial Chromatic Aberration (center stays razor-sharp!)
    vec2 coords = 2.0 * uv - 1.0;
    vec2 off = coords * dot(coords, coords) * uChroma * 0.016;
    vec3 col = srgbToLin(vec3(
        texture(texture0, clamp(uv + off, 0.0, 1.0)).r,
        texture(texture0, uv).g,
        texture(texture0, clamp(uv - off, 0.0, 1.0)).b
    ));

    // 2. Tinted 6-mip Dual-Kawase Bloom (linear space)
    if (uBloomInt > 0.001)
        col += texture(uBloomTex, uv).rgb * uBloomTint * uBloomInt;

    // 3. Unity-style Anamorphic Horizontal Lens Flare Streaks + optional ghosts
    if (uFlareInt > 0.001)
    {
        vec3 fl = vec3(0.0);
        if (uStreaksInt > 0.001)
        {
            float span = max(0.04, uStreaksLen * 0.85);
            vec3 st = vec3(0.0);
            for (int k = -8; k <= 8; k++)
            {
                float t = float(k) / 8.0;
                float w = exp(-abs(t) * 2.4);
                float sx = t * span;
                float ch = uFlareChroma * 0.012 * t;
                vec3 sCol = vec3(
                    texture(uBloomTex, clamp(uv + vec2(sx + ch, 0.0), 0.0, 1.0)).r,
                    texture(uBloomTex, clamp(uv + vec2(sx,      0.0), 0.0, 1.0)).g,
                    texture(uBloomTex, clamp(uv + vec2(sx - ch, 0.0), 0.0, 1.0)).b
                );
                float lm = dot(sCol, vec3(0.2126, 0.7152, 0.0722));
                st += sCol * smoothstep(uStreaksThr * 0.5, uStreaksThr + 0.15, lm) * w;
            }
            fl += st * (uStreaksInt * 0.35);
        }
        if (uFlareGhosts > 0)
        {
            vec2 gv = (vec2(0.5) - uv) * 0.44;
            for (int i = 1; i <= 6; i++)
            {
                if (i > uFlareGhosts) break;
                vec2 suv = clamp(uv + gv * float(i), 0.0, 1.0);
                float w = pow(clamp(1.0 - length(suv - 0.5) / 0.72, 0.0, 1.0), 2.0);
                fl += texture(uBloomTex, suv).rgb * w * 0.14;
            }
        }
        col += fl * uFlareInt;
    }

    // 4. Exposure & White Temperature
    col *= pow(2.0, uExposure);
    col.r *= (1.0 + uTemp * 0.18);
    col.b *= (1.0 - uTemp * 0.18);

    // 5. Unity URP Log-space Contrast around 18% mid-grey (matches Unity +35 = 1.35!)
    if (abs(uContrast - 1.0) > 0.001)
    {
        const float midGrey = 0.18;
        vec3 logC = log2(max(col, vec3(0.0001)));
        col = max(vec3(0.0), exp2((logC - log2(midGrey)) * uContrast + log2(midGrey)));
    }

    // 6. Unity-matched Shadows / Midtones / Highlights (exact 0.0..shEnd / hiStart..1.0 thresholds!)
    if (uSmhStr > 0.001)
    {
        float lm = dot(col, vec3(0.2126, 0.7152, 0.0722));
        float wS = 1.0 - smoothstep(0.0, max(0.05, uSmhShEnd), lm);
        float wH = smoothstep(min(0.95, uSmhHiStart), 1.0, lm);
        float wM = max(0.0, 1.0 - wS - wH);
        vec3 grade = col * (srgbToLin(uShadows) * wS + srgbToLin(uMidtones) * wM + srgbToLin(uHighlights) * wH);
        col = mix(col, grade, uSmhStr);
    }

    // 7. Optional Tonemapping (off when uTonemap == 0, matching your Unity profile!)
    if (uTonemap == 1)      col = aces(col);
    else if (uTonemap == 2) col = col / (col + vec3(1.0));

    // 8. Saturation (linear) & convert back to sRGB display space
    float lLin = dot(max(col, vec3(0.0)), vec3(0.2126, 0.7152, 0.0722));
    col = mix(vec3(lLin), max(col, vec3(0.0)), uSaturation);
    col = linToSrgb(clamp(col, 0.0, 1.0));

    // 9. Unity-matched Vignette (supports custom center, e.g. (0.5, 0.25)!)
    if (uVigInt > 0.001)
    {
        vec2 vd = abs(uv - vec2(uVigCenter.x, 1.0 - uVigCenter.y)) * 2.0 * uVigInt;
        vd = pow(clamp(vd, 0.0, 1.0), vec2(max(0.01, uVigSmooth * 4.0)));
        float vfactor = pow(clamp(1.0 - dot(vd, vd), 0.0, 1.0), 1.0);
        col = mix(uVigCol, col, vfactor);
    }

    // 10. Optional anti-banding Film Grain
    if (uGrain > 0.001)
        col += (fract(sin(dot(uv * 913.7 + uTime * 29.3, vec2(12.9898, 78.233))) * 43758.5453) - 0.5) * uGrain * 0.06;

    finalColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)glsl";

static inline void CuteVfxCleanup()
{
    if (!gVfxInit) return;
    if (gShExtract.id)   UnloadShader(gShExtract);
    if (gShDown.id)      UnloadShader(gShDown);
    if (gShUp.id)        UnloadShader(gShUp);
    if (gShComposite.id) UnloadShader(gShComposite);
    for (int i = 0; i < 6; i++) if (gMipDown[i].id) { UnloadRenderTexture(gMipDown[i]); gMipDown[i] = {}; }
    for (int i = 0; i < 5; i++) if (gMipUp[i].id) { UnloadRenderTexture(gMipUp[i]);   gMipUp[i] = {}; }
    if (gGlowTemp.id) { UnloadRenderTexture(gGlowTemp); gGlowTemp = {}; }
    gShExtract = {}; gShDown = {}; gShUp = {}; gShComposite = {};
    gMipW = gMipH = 0;
    gVfxInit = false;
}

static inline void CuteEnsureMipChain(int w, int h)
{
    if (gMipW == w && gMipH == h && gMipDown[0].id != 0) return;
    for (int i = 0; i < 6; i++) if (gMipDown[i].id) UnloadRenderTexture(gMipDown[i]);
    for (int i = 0; i < 5; i++) if (gMipUp[i].id)   UnloadRenderTexture(gMipUp[i]);

    int cw = w, ch = h;
    for (int i = 0; i < 6; i++)
    {
        cw = (cw > 2) ? (cw / 2) : 1;
        ch = (ch > 2) ? (ch / 2) : 1;
        bool hdr = false;
        gMipDown[i] = CuteLoadHdrOrLdrRT(cw, ch, hdr);
        SetTextureFilter(gMipDown[i].texture, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(gMipDown[i].texture, TEXTURE_WRAP_CLAMP);
        if (i < 5)
        {
            gMipUp[i] = CuteLoadHdrOrLdrRT(cw, ch, hdr);
            SetTextureFilter(gMipUp[i].texture, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(gMipUp[i].texture, TEXTURE_WRAP_CLAMP);
        }
    }
    gMipW = w;
    gMipH = h;
}

static inline void CuteRenderVfxComposite(RenderTexture2D src, RenderTexture2D emissive, Rectangle dst)
{
    int sw = src.texture.width, sh = src.texture.height;
    CuteEnsureMipChain(sw, sh);

    if (gVfx.bloomIntensity > 0.001f || gVfx.flareIntensity > 0.001f)
    {
        int selOnly = gVfx.selectiveGlowOnly ? 1 : 0;
        SetShaderValue(gShExtract, GetShaderLocation(gShExtract, "uThreshold"), &gVfx.bloomThreshold, SHADER_UNIFORM_FLOAT);
        SetShaderValue(gShExtract, GetShaderLocation(gShExtract, "uSelectiveOnly"), &selOnly, SHADER_UNIFORM_INT);
        SetShaderValue(gShExtract, GetShaderLocation(gShExtract, "uGlowMul"), &gVfx.glowLayerStrength, SHADER_UNIFORM_FLOAT);

        BeginTextureMode(gMipDown[0]); ClearBackground(BLACK); BeginShaderMode(gShExtract);
        SetShaderValueTexture(gShExtract, GetShaderLocation(gShExtract, "uEmissiveTex"), emissive.texture);
        DrawTexturePro(src.texture, Rectangle{ 0, 0, (float)sw, -(float)sh }, Rectangle{ 0, 0, (float)gMipDown[0].texture.width, (float)gMipDown[0].texture.height }, Vector2{ 0, 0 }, 0.0f, WHITE);
        EndShaderMode(); EndTextureMode();

        int hpDownLoc = GetShaderLocation(gShDown, "uHalfPixel");
        for (int i = 1; i < 6; i++)
        {
            float hp[2] = { 0.5f / (float)gMipDown[i - 1].texture.width, 0.5f / (float)gMipDown[i - 1].texture.height };
            SetShaderValue(gShDown, hpDownLoc, hp, SHADER_UNIFORM_VEC2);
            BeginTextureMode(gMipDown[i]); ClearBackground(BLACK); BeginShaderMode(gShDown);
            DrawTexturePro(gMipDown[i - 1].texture, Rectangle{ 0, 0, (float)gMipDown[i - 1].texture.width, -(float)gMipDown[i - 1].texture.height }, Rectangle{ 0, 0, (float)gMipDown[i].texture.width, (float)gMipDown[i].texture.height }, Vector2{ 0, 0 }, 0.0f, WHITE);
            EndShaderMode(); EndTextureMode();
        }

        int hpUpLoc = GetShaderLocation(gShUp, "uHalfPixel"), baseLoc = GetShaderLocation(gShUp, "uBaseTex"), scatLoc = GetShaderLocation(gShUp, "uScatter");
        RenderTexture2D prevUp = gMipDown[5];
        for (int i = 4; i >= 0; i--)
        {
            float hp[2] = { 0.5f / (float)prevUp.texture.width, 0.5f / (float)prevUp.texture.height };
            SetShaderValue(gShUp, hpUpLoc, hp, SHADER_UNIFORM_VEC2);
            SetShaderValue(gShUp, scatLoc, &gVfx.bloomScatter, SHADER_UNIFORM_FLOAT);
            BeginTextureMode(gMipUp[i]); ClearBackground(BLACK); BeginShaderMode(gShUp);
            SetShaderValueTexture(gShUp, baseLoc, gMipDown[i].texture);
            DrawTexturePro(prevUp.texture, Rectangle{ 0, 0, (float)prevUp.texture.width, -(float)prevUp.texture.height }, Rectangle{ 0, 0, (float)gMipUp[i].texture.width, (float)gMipUp[i].texture.height }, Vector2{ 0, 0 }, 0.0f, WHITE);
            EndShaderMode(); EndTextureMode();
            prevUp = gMipUp[i];
        }
    }

    float bTint[3] = { gVfx.bloomTint.r / 255.0f,  gVfx.bloomTint.g / 255.0f,  gVfx.bloomTint.b / 255.0f };
    float sCol[3] = { gVfx.shadows.r / 255.0f,    gVfx.shadows.g / 255.0f,    gVfx.shadows.b / 255.0f };
    float mCol[3] = { gVfx.midtones.r / 255.0f,   gVfx.midtones.g / 255.0f,   gVfx.midtones.b / 255.0f };
    float hCol[3] = { gVfx.highlights.r / 255.0f, gVfx.highlights.g / 255.0f, gVfx.highlights.b / 255.0f };
    float vCol[3] = { gVfx.vigColor.r / 255.0f,   gVfx.vigColor.g / 255.0f,   gVfx.vigColor.b / 255.0f };
    float vCtr[2] = { gVfx.vigCenterX, gVfx.vigCenterY };
    float nowT = (float)GetTime();

    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uBloomInt"), &gVfx.bloomIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uBloomTint"), bTint, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uExposure"), &gVfx.exposure, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uContrast"), &gVfx.contrast, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uSaturation"), &gVfx.saturation, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uTemp"), &gVfx.temperature, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uShadows"), sCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uMidtones"), mCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uHighlights"), hCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uSmhStr"), &gVfx.smhStrength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uSmhShEnd"), &gVfx.smhShadowsEnd, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uSmhHiStart"), &gVfx.smhHighlightsStart, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uTonemap"), &gVfx.tonemapMode, SHADER_UNIFORM_INT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uVigInt"), &gVfx.vigIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uVigSmooth"), &gVfx.vigSmooth, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uVigCol"), vCol, SHADER_UNIFORM_VEC3);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uVigCenter"), vCtr, SHADER_UNIFORM_VEC2);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uChroma"), &gVfx.chromaIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uFlareInt"), &gVfx.flareIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uFlareGhosts"), &gVfx.flareGhosts, SHADER_UNIFORM_INT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uStreaksInt"), &gVfx.streaksIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uStreaksLen"), &gVfx.streaksLength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uStreaksThr"), &gVfx.streaksThreshold, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uFlareChroma"), &gVfx.flareChroma, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uGrain"), &gVfx.grainIntensity, SHADER_UNIFORM_FLOAT);
    SetShaderValue(gShComposite, GetShaderLocation(gShComposite, "uTime"), &nowT, SHADER_UNIFORM_FLOAT);

    BeginDrawing(); ClearBackground(BLACK); BeginShaderMode(gShComposite);
    SetShaderValueTexture(gShComposite, GetShaderLocation(gShComposite, "uBloomTex"), gMipUp[0].texture);
    DrawTexturePro(src.texture, Rectangle{ 0, 0, (float)sw, -(float)sh }, dst, Vector2{ 0, 0 }, 0.0f, WHITE);
    EndShaderMode(); EndDrawing();
}

static inline void CuteEnsureVfxReady()
{
    if (gVfxInit) return;
    gShExtract = LoadShaderFromMemory(nullptr, kVfxExtractFs);
    gShDown = LoadShaderFromMemory(nullptr, kVfxDownFs);
    gShUp = LoadShaderFromMemory(nullptr, kVfxUpFs);
    gShComposite = LoadShaderFromMemory(nullptr, kVfxCompositeFs);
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
    for (int i = 0; i < 512; i++) {
        if (!gCuteParticles[i].active) continue; CuteParticle& p = gCuteParticles[i];
        float t = 1.0f - (p.life / p.maxLife), sz = p.sz0 + (p.sz1 - p.sz0) * t;
        Color col = { (unsigned char)(p.c0.r + (p.c1.r - p.c0.r) * t), (unsigned char)(p.c0.g + (p.c1.g - p.c0.g) * t), (unsigned char)(p.c0.b + (p.c1.b - p.c0.b) * t), (unsigned char)(p.c0.a + (p.c1.a - p.c0.a) * t) };
        BeginBlendMode(p.blend);
        if (p.shape == 1)      DrawRectanglePro(Rectangle{ p.pos.x,p.pos.y,sz * 2,sz * 2 }, Vector2{ sz,sz }, p.rot, col);
        else if (p.shape == 2) DrawCircleLines((int)p.pos.x, (int)p.pos.y, sz, col);
        else if (p.shape == 3) DrawPoly(p.pos, 5, sz * 1.25f, p.rot, col);
        else                 DrawCircleV(p.pos, sz, col);
        EndBlendMode();
    }
}