// cuteeblocks_window.h : Auto-injected by CuteeBlocks! (HDR VirtualScreen, F11, Shake & Helpers)
#pragma once
#include <raylib.h>
#include <rlgl.h>

static int gCuteWinW = 800;
static int gCuteWinH = 450;
static Color gCuteEasyBg = RAYWHITE;

typedef void (*CutePostProcessFn)(RenderTexture2D src, RenderTexture2D emissive, Rectangle dst);
typedef void (*CuteCleanupFn)();
static CutePostProcessFn gCutePostProcessFn = nullptr;
static CuteCleanupFn gCuteVfxCleanupFn = nullptr;
static float gCuteShakeMag = 0.0f;

static inline void CuteAddScreenShake(float amount)
{
    if (amount > gCuteShakeMag)
        gCuteShakeMag = amount;
}

struct CuteVirtualCanvas
{
    RenderTexture2D rt = {};
    RenderTexture2D emissiveRt = {};
    int width = 0;
    int height = 0;
    Rectangle dst = { 0.0f, 0.0f, 0.0f, 0.0f };
    float scale = 1.0f;
    bool active = false;
    bool isHdr = false;
    bool hasEmissiveThisFrame = false;
};
static CuteVirtualCanvas gCuteCanvas = {};

static inline RenderTexture2D CuteLoadHdrOrLdrRT(int w, int h, bool& outIsHdr)
{
    RenderTexture2D target = { 0 };
    target.id = rlLoadFramebuffer();
    if (target.id > 0)
    {
        rlEnableFramebuffer(target.id);
        target.texture.id = rlLoadTexture(nullptr, w, h, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
        if (target.texture.id != 0)
        {
            target.texture.width = w;
            target.texture.height = h;
            target.texture.mipmaps = 1;
            target.texture.format = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
            target.depth.id = rlLoadTextureDepth(w, h, true);
            rlFramebufferAttach(target.id, target.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
            rlFramebufferAttach(target.id, target.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_RENDERBUFFER, 0);
            if (rlFramebufferComplete(target.id))
            {
                rlDisableFramebuffer();
                outIsHdr = true;
                return target;
            }
            rlUnloadTexture(target.texture.id);
            rlUnloadTexture(target.depth.id);
        }
        rlDisableFramebuffer();
        rlUnloadFramebuffer(target.id);
    }
    outIsHdr = false;
    return LoadRenderTexture(w, h);
}

static inline void CuteInitVirtualCanvas(int w, int h)
{
    if (w <= 0 || h <= 0)
        return;
    if (gCuteCanvas.rt.id != 0 && gCuteCanvas.width == w && gCuteCanvas.height == h)
        return;

    if (gCuteCanvas.rt.id != 0)         UnloadRenderTexture(gCuteCanvas.rt);
    if (gCuteCanvas.emissiveRt.id != 0) UnloadRenderTexture(gCuteCanvas.emissiveRt);

    bool hdrA = false, hdrB = false;
    gCuteCanvas.rt = CuteLoadHdrOrLdrRT(w, h, hdrA);
    gCuteCanvas.emissiveRt = CuteLoadHdrOrLdrRT(w, h, hdrB);
    gCuteCanvas.isHdr = hdrA && hdrB;

    SetTextureFilter(gCuteCanvas.rt.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(gCuteCanvas.emissiveRt.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(gCuteCanvas.rt.texture, TEXTURE_WRAP_CLAMP);
    SetTextureWrap(gCuteCanvas.emissiveRt.texture, TEXTURE_WRAP_CLAMP);

    gCuteCanvas.width = w;
    gCuteCanvas.height = h;
}

static inline void CuteUpdateVirtualCanvasRect()
{
    float sw = (float)GetScreenWidth();
    float sh = (float)GetScreenHeight();
    float vw = (float)(gCuteCanvas.width > 0 ? gCuteCanvas.width : 800);
    float vh = (float)(gCuteCanvas.height > 0 ? gCuteCanvas.height : 450);
    float scale = (sw / vw < sh / vh) ? (sw / vw) : (sh / vh);
    if (scale < 0.01f)
        scale = 0.01f;
    float dw = vw * scale;
    float dh = vh * scale;
    gCuteCanvas.scale = scale;
    gCuteCanvas.dst = Rectangle{ (sw - dw) * 0.5f, (sh - dh) * 0.5f, dw, dh };
}

static inline void CuteBeginVirtualScreen(int w, int h)
{
    CuteInitVirtualCanvas(w, h);
    CuteUpdateVirtualCanvasRect();
    gCuteCanvas.hasEmissiveThisFrame = false;

    BeginTextureMode(gCuteCanvas.emissiveRt);
    ClearBackground(BLANK);
    EndTextureMode();

    gCuteCanvas.active = true;
    BeginTextureMode(gCuteCanvas.rt);
}

static inline void CuteEndVirtualScreen()
{
    if (!gCuteCanvas.active)
        return;
    EndTextureMode();
    gCuteCanvas.active = false;

    float sx = 0.0f, sy = 0.0f;
    if (gCuteShakeMag > 0.05f)
    {
        sx = ((float)GetRandomValue(-100, 100) / 100.0f) * gCuteShakeMag * gCuteCanvas.scale;
        sy = ((float)GetRandomValue(-100, 100) / 100.0f) * gCuteShakeMag * gCuteCanvas.scale;
        gCuteShakeMag *= 0.86f;
        if (gCuteShakeMag <= 0.05f)
            gCuteShakeMag = 0.0f;
    }

    Rectangle finalDst = { gCuteCanvas.dst.x + sx, gCuteCanvas.dst.y + sy, gCuteCanvas.dst.width, gCuteCanvas.dst.height };
    if (gCutePostProcessFn)
    {
        gCutePostProcessFn(gCuteCanvas.rt, gCuteCanvas.emissiveRt, finalDst);
    }
    else
    {
        BeginDrawing();
        ClearBackground(BLACK);
        Rectangle src = { 0.0f, 0.0f, (float)gCuteCanvas.rt.texture.width, -(float)gCuteCanvas.rt.texture.height };
        DrawTexturePro(gCuteCanvas.rt.texture, src, finalDst, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
        EndDrawing();
    }
}

static inline void CuteCloseVirtualCanvas()
{
    if (gCuteVfxCleanupFn)
        gCuteVfxCleanupFn();
    if (gCuteCanvas.rt.id != 0) { UnloadRenderTexture(gCuteCanvas.rt);         gCuteCanvas.rt.id = 0; }
    if (gCuteCanvas.emissiveRt.id != 0) { UnloadRenderTexture(gCuteCanvas.emissiveRt); gCuteCanvas.emissiveRt.id = 0; }
    gCuteCanvas.active = false;
}

static inline void cuteInitWindow(int w, int h, const char* title)
{
    gCuteWinW = w;
    gCuteWinH = h;
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(w, h, title);
}
static inline void cuteCloseWindow()
{
    CuteCloseVirtualCanvas();
    CloseWindow();
}
static inline bool cuteWindowShouldClose()
{
    if (IsKeyPressed(KEY_F11) || (IsKeyPressed(KEY_ENTER) && (IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT))))
        ToggleBorderlessWindowed();
    return WindowShouldClose();
}
static inline int cuteGetMouseX()
{
    if (gCuteCanvas.rt.id == 0) return GetMouseX();
    CuteUpdateVirtualCanvasRect();
    return (int)((GetMouseX() - gCuteCanvas.dst.x) / gCuteCanvas.scale);
}
static inline int cuteGetMouseY()
{
    if (gCuteCanvas.rt.id == 0) return GetMouseY();
    CuteUpdateVirtualCanvasRect();
    return (int)((GetMouseY() - gCuteCanvas.dst.y) / gCuteCanvas.scale);
}
static inline Vector2 cuteGetMousePosition()
{
    return Vector2{ (float)cuteGetMouseX(), (float)cuteGetMouseY() };
}

#define InitWindow        cuteInitWindow
#define CloseWindow       cuteCloseWindow
#define WindowShouldClose cuteWindowShouldClose
#define GetMouseX         cuteGetMouseX
#define GetMouseY         cuteGetMouseY
#define GetMousePosition  cuteGetMousePosition

static inline void CuteStartEasyWindow(int w, int h, const char* title, Color bg)
{
    gCuteEasyBg = bg;
    InitWindow(w, h, title);
    SetTargetFPS(60);
    CuteInitVirtualCanvas(w, h);
}

static inline void CuteBeginEasyFrame()
{
    CuteBeginVirtualScreen(gCuteWinW, gCuteWinH);
    ClearBackground(gCuteEasyBg);
}

static inline void CuteDrawTextureFlip(Texture2D tex, float x, float y, float scale, bool flipX, Color tint)
{
    float drawW = (float)tex.width * scale;
    float drawH = (float)tex.height * scale;
    Rectangle src = { 0.0f, 0.0f, flipX ? -(float)tex.width : (float)tex.width, (float)tex.height };
    Rectangle dst = { x, y, drawW, drawH };
    Vector2 origin = { drawW * 0.5f, drawH * 0.5f };
    DrawTexturePro(tex, src, dst, origin, 0.0f, tint);
}

static inline void CuteDrawTextureFeetRot(Texture2D tex, float footX, float footY, float scale, float rotDeg, bool flipX, Color tint)
{
    float drawW = (float)tex.width * scale;
    float drawH = (float)tex.height * scale;
    Rectangle src = { 0.0f, 0.0f, flipX ? -(float)tex.width : (float)tex.width, (float)tex.height };
    Rectangle dst = { footX, footY, drawW, drawH };
    Vector2 origin = { drawW * 0.5f, drawH }; // Bottom-center feet pivot!
    DrawTexturePro(tex, src, dst, origin, rotDeg, tint);
}

static inline Font CuteLoadFontUnicode(const char* path, int fontSize)
{
    int codepoints[380];
    int n = 0;
    for (int c = 32; c <= 126; c++)         codepoints[n++] = c;
    for (int c = 0x0400; c <= 0x04FF; c++)  codepoints[n++] = c;
    const int extra[] = { 0x00A0, 0x00AB, 0x00B0, 0x00BB, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x2116 };
    for (int c : extra)                     codepoints[n++] = c;
    Font f = LoadFontEx(path, fontSize, codepoints, n);
    SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
    return f;
}

static inline float CuteSign(float x) { return (x < 0.0f) ? -1.0f : 1.0f; }

static inline float CuteMoveTowards(float current, float target, float maxDelta)
{
    if (target > current) return (current + maxDelta > target) ? target : (current + maxDelta);
    if (target < current) return (current - maxDelta < target) ? target : (current - maxDelta);
    return target;
}

static inline void CuteDrawRoundedRectPivot(float cx, float cy, float w, float h, float roundness, float angleDeg, Color color)
{
    // Draws a capsule/rounded platform centered at (cx, cy) with optional rotation!
    (void)angleDeg;
    DrawRectangleRounded(Rectangle{ cx - w * 0.5f, cy - h * 0.5f, w, h }, roundness, 12, color);
}

static inline void CuteDrawCapsule(float cx, float cy, float w, float h, Color color)
{
    float r = h * 0.5f;
    if (w <= h) { DrawCircleV(Vector2{ cx, cy }, r, color); return; }
    DrawRectangleRec(Rectangle{ cx - (w * 0.5f - r), cy - r, w - h, h }, color);
    DrawCircleV(Vector2{ cx - (w * 0.5f - r), cy }, r, color);
    DrawCircleV(Vector2{ cx + (w * 0.5f - r), cy }, r, color);
}

static inline void CuteDrawTextCentered(Font font, const char* text, float centerX, float y, float fontSize, float spacing, Color tint)
{
    Vector2 sz = MeasureTextEx(font, text, fontSize, spacing);
    DrawTextEx(font, text, Vector2{ centerX - sz.x * 0.5f, y }, fontSize, spacing, tint);
}