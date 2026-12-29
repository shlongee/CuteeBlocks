// cuteeblocks_window.h : Auto-injected by CuteeBlocks! (HDR VirtualScreen, F11 fullscreen, shake, embedded assets & font/sprite helpers)
// Note: wraps InitWindow, CloseWindow, WindowShouldClose, GetMouseX/Y & GetMousePosition via macros for clean generated C++.
#pragma once

#include <raylib.h>
#include <rlgl.h>
#include <cmath>
#include <vector>

static int   gCuteWindowWidth = 800;
static int   gCuteWindowHeight = 450;
static Color gCuteEasyBackground = RAYWHITE;

typedef void (*CutePostProcessFunction)(RenderTexture2D sceneTarget, RenderTexture2D emissiveTarget, Rectangle destination);
typedef void (*CuteCleanupFunction)();

static CutePostProcessFunction gCutePostProcessFn = nullptr;
static CuteCleanupFunction     gCuteVfxCleanupFn = nullptr;
static float                   gCuteShakeMagnitude = 0.0f;
static bool                    gCuteLoggedLdrFallback = false;

static inline void CuteAddScreenShake(float amount)
{
    if (amount > gCuteShakeMagnitude)
        gCuteShakeMagnitude = amount;
}

struct CuteVirtualCanvas
{
    RenderTexture2D sceneTarget = {};
    RenderTexture2D emissiveTarget = {};
    int             width = 0;
    int             height = 0;
    Rectangle       destination = { 0.0f, 0.0f, 0.0f, 0.0f };
    float           scale = 1.0f;
    bool            active = false;
    bool            isHdr = false;
    bool            hasEmissiveThisFrame = false;
};

static CuteVirtualCanvas gCuteCanvas = {};

static inline RenderTexture2D CuteLoadHdrOrLdrRenderTarget(int width, int height, bool& outIsHdr)
{
    RenderTexture2D target = { 0 };
    target.id = rlLoadFramebuffer();
    if (target.id > 0)
    {
        rlEnableFramebuffer(target.id);
        target.texture.id = rlLoadTexture(nullptr, width, height, PIXELFORMAT_UNCOMPRESSED_R16G16B16A16, 1);
        if (target.texture.id != 0)
        {
            target.texture.width   = width;
            target.texture.height  = height;
            target.texture.mipmaps = 1;
            target.texture.format  = PIXELFORMAT_UNCOMPRESSED_R16G16B16A16;
            target.depth.id        = rlLoadTextureDepth(width, height, true);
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

    if (!gCuteLoggedLdrFallback)
    {
        gCuteLoggedLdrFallback = true;
        TraceLog(LOG_WARNING, "CuteeBlocks VFX: RGBA16F HDR framebuffer unavailable on this device; falling back to 8-bit LDR.");
    }
    outIsHdr = false;
    return LoadRenderTexture(width, height);
}

static inline void CuteInitVirtualCanvas(int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
    if (gCuteCanvas.sceneTarget.id != 0 && gCuteCanvas.width == width && gCuteCanvas.height == height)
        return;

    if (gCuteCanvas.sceneTarget.id != 0)    UnloadRenderTexture(gCuteCanvas.sceneTarget);
    if (gCuteCanvas.emissiveTarget.id != 0) UnloadRenderTexture(gCuteCanvas.emissiveTarget);

    bool sceneIsHdr = false;
    bool emissiveIsHdr = false;
    gCuteCanvas.sceneTarget    = CuteLoadHdrOrLdrRenderTarget(width, height, sceneIsHdr);
    gCuteCanvas.emissiveTarget = CuteLoadHdrOrLdrRenderTarget(width, height, emissiveIsHdr);
    gCuteCanvas.isHdr          = sceneIsHdr && emissiveIsHdr;

    SetTextureFilter(gCuteCanvas.sceneTarget.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(gCuteCanvas.emissiveTarget.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(gCuteCanvas.sceneTarget.texture, TEXTURE_WRAP_CLAMP);
    SetTextureWrap(gCuteCanvas.emissiveTarget.texture, TEXTURE_WRAP_CLAMP);

    gCuteCanvas.width  = width;
    gCuteCanvas.height = height;
}

static inline void CuteUpdateVirtualCanvasRect()
{
    float screenWidth   = float(GetScreenWidth());
    float screenHeight  = float(GetScreenHeight());
    float virtualWidth  = float(gCuteCanvas.width > 0 ? gCuteCanvas.width : 800);
    float virtualHeight = float(gCuteCanvas.height > 0 ? gCuteCanvas.height : 450);

    float scale = (screenWidth / virtualWidth < screenHeight / virtualHeight)
        ? (screenWidth / virtualWidth)
        : (screenHeight / virtualHeight);
    if (scale < 0.01f)
        scale = 0.01f;

    float drawWidth  = virtualWidth * scale;
    float drawHeight = virtualHeight * scale;
    gCuteCanvas.scale       = scale;
    gCuteCanvas.destination = Rectangle{ (screenWidth - drawWidth) * 0.5f, (screenHeight - drawHeight) * 0.5f, drawWidth, drawHeight };
}

static inline void CuteBeginVirtualScreen(int width, int height)
{
    CuteInitVirtualCanvas(width, height);
    CuteUpdateVirtualCanvasRect();
    gCuteCanvas.hasEmissiveThisFrame = false;

    BeginTextureMode(gCuteCanvas.emissiveTarget);
    ClearBackground(BLANK);
    EndTextureMode();

    gCuteCanvas.active = true;
    BeginTextureMode(gCuteCanvas.sceneTarget);
}

static inline void CuteEndVirtualScreen()
{
    if (!gCuteCanvas.active)
        return;
    EndTextureMode();
    gCuteCanvas.active = false;

    float shakeX = 0.0f;
    float shakeY = 0.0f;
    if (gCuteShakeMagnitude > 0.05f)
    {
        float deltaTime = GetFrameTime();
        if (deltaTime < 0.0f) deltaTime = 0.0f;
        if (deltaTime > 0.1f) deltaTime = 0.1f;

        shakeX = (float(GetRandomValue(-100, 100)) / 100.0f) * gCuteShakeMagnitude * gCuteCanvas.scale;
        shakeY = (float(GetRandomValue(-100, 100)) / 100.0f) * gCuteShakeMagnitude * gCuteCanvas.scale;
        gCuteShakeMagnitude *= std::pow(0.86f, deltaTime * 60.0f);
        if (gCuteShakeMagnitude <= 0.05f)
            gCuteShakeMagnitude = 0.0f;
    }

    Rectangle finalDestination = {
        gCuteCanvas.destination.x + shakeX,
        gCuteCanvas.destination.y + shakeY,
        gCuteCanvas.destination.width,
        gCuteCanvas.destination.height
    };

    if (gCutePostProcessFn)
    {
        gCutePostProcessFn(gCuteCanvas.sceneTarget, gCuteCanvas.emissiveTarget, finalDestination);
    }
    else
    {
        BeginDrawing();
        ClearBackground(BLACK);
        Rectangle sourceRect = { 0.0f, 0.0f, float(gCuteCanvas.sceneTarget.texture.width), -float(gCuteCanvas.sceneTarget.texture.height) };
        DrawTexturePro(gCuteCanvas.sceneTarget.texture, sourceRect, finalDestination, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
        EndDrawing();
    }
}

static inline void CuteCloseVirtualCanvas()
{
    if (gCuteVfxCleanupFn)
        gCuteVfxCleanupFn();
    if (gCuteCanvas.sceneTarget.id != 0)    { UnloadRenderTexture(gCuteCanvas.sceneTarget);    gCuteCanvas.sceneTarget.id = 0; }
    if (gCuteCanvas.emissiveTarget.id != 0) { UnloadRenderTexture(gCuteCanvas.emissiveTarget); gCuteCanvas.emissiveTarget.id = 0; }
    gCuteCanvas.active = false;
}

static inline void cuteInitWindow(int width, int height, const char* title)
{
    gCuteWindowWidth  = width;
    gCuteWindowHeight = height;
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(width, height, title);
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
    if (gCuteCanvas.sceneTarget.id == 0)
        return GetMouseX();
    CuteUpdateVirtualCanvasRect();
    return int((GetMouseX() - gCuteCanvas.destination.x) / gCuteCanvas.scale);
}

static inline int cuteGetMouseY()
{
    if (gCuteCanvas.sceneTarget.id == 0)
        return GetMouseY();
    CuteUpdateVirtualCanvasRect();
    return int((GetMouseY() - gCuteCanvas.destination.y) / gCuteCanvas.scale);
}

static inline Vector2 cuteGetMousePosition()
{
    return Vector2{ float(cuteGetMouseX()), float(cuteGetMouseY()) };
}

#define InitWindow        cuteInitWindow
#define CloseWindow       cuteCloseWindow
#define WindowShouldClose cuteWindowShouldClose
#define GetMouseX         cuteGetMouseX
#define GetMouseY         cuteGetMouseY
#define GetMousePosition  cuteGetMousePosition

static inline void CuteStartEasyWindow(int width, int height, const char* title, Color backgroundColor)
{
    gCuteEasyBackground = backgroundColor;
    InitWindow(width, height, title);
    SetTargetFPS(60);
    CuteInitVirtualCanvas(width, height);
}

static inline void CuteBeginEasyFrame()
{
    CuteBeginVirtualScreen(gCuteWindowWidth, gCuteWindowHeight);
    ClearBackground(gCuteEasyBackground);
}

static inline void CuteDrawTextureFlip(Texture2D texture, float centerX, float centerY, float scale, bool flipX, Color tint)
{
    float drawWidth  = float(texture.width) * scale;
    float drawHeight = float(texture.height) * scale;
    Rectangle source = { 0.0f, 0.0f, flipX ? -float(texture.width) : float(texture.width), float(texture.height) };
    Rectangle target = { centerX, centerY, drawWidth, drawHeight };
    DrawTexturePro(texture, source, target, Vector2{ drawWidth * 0.5f, drawHeight * 0.5f }, 0.0f, tint);
}

static inline void CuteDrawTextureFeetRot(Texture2D texture, float footX, float footY,
    float scale, float rotationDegrees, bool flipX, Color tint)
{
    float drawWidth  = float(texture.width) * scale;
    float drawHeight = float(texture.height) * scale;
    Rectangle source = { 0.0f, 0.0f, flipX ? -float(texture.width) : float(texture.width), float(texture.height) };
    Rectangle target = { footX, footY, drawWidth, drawHeight };
    DrawTexturePro(texture, source, target, Vector2{ drawWidth * 0.5f, drawHeight }, rotationDegrees, tint);
}

static inline Font CuteLoadFontUnicode(const char* path, int fontSize)
{
    std::vector<int> codepoints;
    codepoints.reserve(380);
    for (int ch = 32; ch <= 126; ch++)         codepoints.push_back(ch);
    for (int ch = 0x0400; ch <= 0x04FF; ch++)  codepoints.push_back(ch);
    const int extra[] = { 0x00A0, 0x00AB, 0x00B0, 0x00BB, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x2116 };
    for (int ch : extra)                       codepoints.push_back(ch);

    Font font = LoadFontEx(path, fontSize, codepoints.data(), int(codepoints.size()));
    SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    return font;
}

static inline void CuteDrawCapsule(float centerX, float centerY, float width, float height, Color color)
{
    float radius = height * 0.5f;
    if (width <= height)
    {
        DrawCircleV(Vector2{ centerX, centerY }, radius, color);
        return;
    }
    DrawRectangleRec(Rectangle{ centerX - (width * 0.5f - radius), centerY - radius, width - height, height }, color);
    DrawCircleV(Vector2{ centerX - (width * 0.5f - radius), centerY }, radius, color);
    DrawCircleV(Vector2{ centerX + (width * 0.5f - radius), centerY }, radius, color);
}

static inline void CuteDrawTextCentered(Font font, const char* text, float centerX, float posY,
    float fontSize, float spacing, Color tint)
{
    Vector2 size = MeasureTextEx(font, text, fontSize, spacing);
    DrawTextEx(font, text, Vector2{ centerX - size.x * 0.5f, posY }, fontSize, spacing, tint);
}

// Embedded RCDATA asset bridge (Windows defines CUTEE_HAS_EMBEDDED_ASSETS when assets are embedded)
#ifdef CUTEE_HAS_EMBEDDED_ASSETS
bool CuteGetEmbeddedAsset(int resourceId, const unsigned char*& outData, int& outSize);
#else
static inline bool CuteGetEmbeddedAsset(int, const unsigned char*& outData, int& outSize)
{
    outData = nullptr;
    outSize = 0;
    return false;
}
#endif

static inline Texture2D CuteLoadEmbeddedTexture(int resourceId, const char* fileExt, const char* fallbackPath)
{
    const unsigned char* bytes = nullptr;
    int size = 0;
    if (CuteGetEmbeddedAsset(resourceId, bytes, size) && bytes && size > 0)
    {
        Image img = LoadImageFromMemory(fileExt, bytes, size);
        Texture2D tex = LoadTextureFromImage(img);
        UnloadImage(img);
        return tex;
    }
    return LoadTexture(fallbackPath);
}

static inline Font CuteLoadEmbeddedFontUnicode(int resourceId, const char* fileExt, int fontSize, const char* fallbackPath)
{
    const unsigned char* bytes = nullptr;
    int size = 0;
    if (CuteGetEmbeddedAsset(resourceId, bytes, size) && bytes && size > 0)
    {
        std::vector<int> codepoints;
        codepoints.reserve(380);
        for (int ch = 32; ch <= 126; ch++)        codepoints.push_back(ch);
        for (int ch = 0x0400; ch <= 0x04FF; ch++) codepoints.push_back(ch);
        const int extra[] = { 0x00A0, 0x00AB, 0x00B0, 0x00BB, 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x2116 };
        for (int ch : extra)                      codepoints.push_back(ch);

        Font font = LoadFontFromMemory(fileExt, bytes, size, fontSize, codepoints.data(), int(codepoints.size()));
        SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
        return font;
    }
    return CuteLoadFontUnicode(fallbackPath, fontSize);
}

static inline Sound CuteLoadEmbeddedSound(int resourceId, const char* fileExt, const char* fallbackPath)
{
    const unsigned char* bytes = nullptr;
    int size = 0;
    if (CuteGetEmbeddedAsset(resourceId, bytes, size) && bytes && size > 0)
    {
        Wave wave = LoadWaveFromMemory(fileExt, bytes, size);
        Sound snd = LoadSoundFromWave(wave);
        UnloadWave(wave);
        return snd;
    }
    return LoadSound(fallbackPath);
}

static inline Music CuteLoadEmbeddedMusic(int resourceId, const char* fileExt, const char* fallbackPath)
{
    const unsigned char* bytes = nullptr;
    int size = 0;
    if (CuteGetEmbeddedAsset(resourceId, bytes, size) && bytes && size > 0)
        return LoadMusicStreamFromMemory(fileExt, bytes, size);
    return LoadMusicStream(fallbackPath);
}