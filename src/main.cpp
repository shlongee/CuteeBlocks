// main.cpp : Defines the entry point, OpenGL/WebGL2 + ImGui setup, and SDL3 callbacks for CuteeBlocks! :3
//

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>  // Window creation & Shape drawing
#include <SDL3/SDL_main.h> // Cross-platform callback main (Windows, Web, Android!)


#ifdef __EMSCRIPTEN__
    #include <GLES3/gl3.h>
    static const char* kGlslVersion = "#version 300 es";
#else
    #include <SDL3/SDL_opengl.h>
    static const char* kGlslVersion = "#version 330";
#endif

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_opengl3.h>

#include "Editor.h"    // My epic custom functions :3
#include <cstddef>
#include <cstring>
#include <string>

extern const unsigned char kJetBrainsMonoTtf[];
extern const std::size_t kJetBrainsMonoTtfSize;

extern const unsigned char kNunitoTtf[];
extern const std::size_t kNunitoTtfSize;

extern const unsigned char kUiFontTtf[];
extern const std::size_t kUiFontTtfSize;

// Holds all top-level app resources cleanly so SDL_AppQuit can destroy everything in exact reverse order
struct AppContext
{
    SDL_Window* window = nullptr;
    SDL_GLContext glContext = nullptr;
    bool imguiInitialized = false;
    bool sdlImGuiInitialized = false;
    bool glImGuiInitialized = false;
    EditorState state;
};

#pragma region Setup

// Add an embedded font directly to ImGui's font atlas (copies bytes safely so ImGui owns the memory :>)
static ImFont* addEmbeddedImGuiFont(ImGuiIO& io, const unsigned char* data, std::size_t size, float pxSize)
{
    void* copy = IM_ALLOC(size);
    std::memcpy(copy, data, size);

    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = true;
    cfg.RasterizerMultiply = 1.25f;
    return io.Fonts->AddFontFromMemoryTTF(copy, int(size), pxSize, &cfg);
}

// Helper to spawn a block by its template string ID (safer than hardcoded array numbers :D)
static int spawnById(EditorState& state, const std::string& templateId, float x, float y)
{
    const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, templateId);
    return tmplt ? spawnBlock(state, *tmplt, x, y) : -1;
}

// Helper to connect block `belowId` underneath `aboveId`
static void connectBelow(EditorState& state, int aboveId, int belowId, int parentId = -1)
{
    auto itAbove = state.blocks.find(aboveId);
    auto itBelow = state.blocks.find(belowId);
    if (itAbove != state.blocks.end())
        itAbove->second.nextId = belowId;
    if (itBelow != state.blocks.end())
    {
        itBelow->second.prevId = aboveId;
        itBelow->second.parentId = parentId;
    }
}

// Helper to connect `childId` as the first block inside `containerId`s {...}
static void connectInside(EditorState& state, int containerId, int childId)
{
    auto itContainer = state.blocks.find(containerId);
    auto itChild = state.blocks.find(childId);
    if (itContainer != state.blocks.end())
        itContainer->second.firstChildId = childId;
    if (itChild != state.blocks.end())
    {
        itChild->second.parentId = containerId;
        itChild->second.prevId = -1;
    }
}

// Spawn a connected playable "Catch the Coin!" starter mini-game!
static void spawnStarterBlocks(EditorState& state)
{
    float startX = 48.0f;
    float startY = 36.0f;

    int bOnLaunch = spawnById(state, "cpp.on_launch", startX, startY);
    int bInit  = spawnById(state, "raylib.init_window",    startX, startY);
    int bFps   = spawnById(state, "raylib.set_target_fps", startX, startY);
    int bVarX  = spawnById(state, "cpp.var_float",         startX, startY);
    int bVarY  = spawnById(state, "cpp.var_float",         startX, startY);
    int bCoinX = spawnById(state, "cpp.var_float",         startX, startY);
    int bCoinY = spawnById(state, "cpp.var_float",         startX, startY);
    int bScore = spawnById(state, "cpp.var_int",           startX, startY);

    setBlockArguments(state, bVarY,  { "y", "225" });
    setBlockArguments(state, bCoinX, { "coinX", "600" });
    setBlockArguments(state, bCoinY, { "coinY", "225" });

    int bWhile = spawnById(state, "raylib.while_open", startX, startY);

    int bIfU  = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddU = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfU,  { "KEY_W" });
    setBlockArguments(state, bAddU, { "y", "-5" });

    int bIfL  = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddL = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfL,  { "KEY_A" });
    setBlockArguments(state, bAddL, { "x", "-5" });

    int bIfD  = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddD = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfD,  { "KEY_S" });
    setBlockArguments(state, bAddD, { "y", "5" });

    int bIfR  = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddR = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfR,  { "KEY_D" });
    setBlockArguments(state, bAddR, { "x", "5" });

    int bIfTouch  = spawnById(state, "cpp.if",                  startX, startY);
    int bAddScore = spawnById(state, "cpp.add_assign",          startX, startY);
    int bRandX 	  = spawnById(state, "raylib.get_random_value", startX, startY);
    int bRandY 	  = spawnById(state, "raylib.get_random_value", startX, startY);
    setBlockArguments(state, bIfTouch,  { "CheckCollisionCircles({x, y}, 40, {coinX, coinY}, 20)" });
    setBlockArguments(state, bAddScore, { "score", "1" });
    setBlockArguments(state, bRandY,    { "coinY", "60", "390" });

    int bBegin 	  = spawnById(state, "raylib.begin_drawing",    startX, startY);
    int bClear 	  = spawnById(state, "raylib.clear_background", startX, startY);
    int bCoin 	  = spawnById(state, "raylib.draw_circle",      startX, startY);
    int bPlayer   = spawnById(state, "raylib.draw_circle",      startX, startY);
    int bHint 	  = spawnById(state, "raylib.draw_text",        startX, startY);
    int bScoreTxt = spawnById(state, "raylib.draw_text_number", startX, startY);
    int bEnd 	  = spawnById(state, "raylib.end_drawing",      startX, startY);
    int bClose 	  = spawnById(state, "raylib.close_window",     startX, startY);

    setBlockArguments(state, bCoin,   { "coinX", "coinY", "20", "GOLD" });
    setBlockArguments(state, bPlayer, { "x", "y", "40", "MAGENTA" });
    setBlockArguments(state, bHint,   { "Use WASD to catch the coin!", "20", "20", "22", "DARKGRAY" });

    connectBelow(state, bOnLaunch, bInit);
    connectBelow(state, bInit, bFps);
    connectBelow(state, bFps, bVarX);
    connectBelow(state, bVarX, bVarY);
    connectBelow(state, bVarY, bCoinX);
    connectBelow(state, bCoinX, bCoinY);
    connectBelow(state, bCoinY, bScore);
    connectBelow(state, bScore, bWhile);

    connectInside(state, bWhile, bIfR);
    connectInside(state, bIfR, bAddR);

    connectBelow(state, bIfR, bIfL, bWhile);
    connectInside(state, bIfL, bAddL);

    connectBelow(state, bIfL, bIfU, bWhile);
    connectInside(state, bIfU, bAddU);

    connectBelow(state, bIfU, bIfD, bWhile);
    connectInside(state, bIfD, bAddD);

    connectBelow(state, bIfD, bIfTouch, bWhile);
    connectInside(state, bIfTouch, bAddScore);
    connectBelow(state, bAddScore, bRandX, bIfTouch);
    connectBelow(state, bRandX, bRandY, bIfTouch);

    connectBelow(state, bIfTouch, bBegin, bWhile);
    connectBelow(state, bBegin, bClear, bWhile);
    connectBelow(state, bClear, bCoin, bWhile);
    connectBelow(state, bCoin, bPlayer, bWhile);
    connectBelow(state, bPlayer, bHint, bWhile);
    connectBelow(state, bHint, bScoreTxt, bWhile);
    connectBelow(state, bScoreTxt, bEnd, bWhile);

    connectBelow(state, bWhile, bClose);

    bringStackToFront(state, bOnLaunch);
    layoutAllBlocks(state);
}

#pragma endregion

#pragma region SDL3 App Callbacks

// Called once by SDL at startup (replaces the top half of old main)
SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    SDL_SetAppMetadata("CuteeBlocks!", "0.3.0", "com.cuteeblocks.ide");
    SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, "60");

    AppContext* app = new AppContext();
    *appstate = app; // Store early so SDL_AppQuit cleans up even if startup fails

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    // Configure OpenGL 3.3 Core (Desktop) or WebGL 2 / GLES 3.0 (Emscripten)
#ifdef __EMSCRIPTEN__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    float dpiScale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (dpiScale <= 0.0f)
        dpiScale = 1.0f;

    SDL_WindowFlags winFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    app->window = SDL_CreateWindow("CuteeBlocks!", int(1280 * dpiScale), int(720 * dpiScale), winFlags);
    if (!app->window)
    {
        SDL_Log("Window creation failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    app->glContext = SDL_GL_CreateContext(app->window);
    if (!app->glContext)
    {
        SDL_Log("OpenGL context creation failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_GL_MakeCurrent(app->window, app->glContext);
    SDL_GL_SetSwapInterval(1); // VSync On ! :D

    // Initialize Dear ImGui + Docking
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    app->imguiInitialized = true;

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;   
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;   
    io.IniFilename = nullptr; // Add saving settings later

    applyCuteeTheme(dpiScale);

    // Load 3 embedded fonts cleanly into ImGui (first font added becomes default UI font!)
    app->state.uiFont    = addEmbeddedImGuiFont(io, kUiFontTtf,        kUiFontTtfSize,        16.0f);
    app->state.blockFont = addEmbeddedImGuiFont(io, kNunitoTtf,        kNunitoTtfSize,        16.0f);
    app->state.codeFont  = addEmbeddedImGuiFont(io, kJetBrainsMonoTtf, kJetBrainsMonoTtfSize, 15.0f);

    if (!ImGui_ImplSDL3_InitForOpenGL(app->window, app->glContext))
    {
        SDL_Log("ImGui_ImplSDL3_InitForOpenGL failed :c");
        return SDL_APP_FAILURE;
    }
    app->sdlImGuiInitialized = true;

    if (!ImGui_ImplOpenGL3_Init(kGlslVersion))
    {
        SDL_Log("ImGui_ImplOpenGL3_Init failed :c");
        return SDL_APP_FAILURE;
    }
    app->glImGuiInitialized = true;

    // Compile SDF Rounded Block Shader :)
    app->state.canvasRenderer.init();

    // Load JSON Block Packs & spawn starter mini-game
    std::string packWarning = loadBlockPacks(app->state.packs, app->state.blockTemplates);
    if (!packWarning.empty())
    {
        app->state.buildStatusText = packWarning;
        app->state.buildStatusError = true;
    }

    initCodeEditor(app->state);
    spawnStarterBlocks(app->state);
    return SDL_APP_CONTINUE;
}

// Called by SDL whenever an input or window event arrives
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event)
{
    AppContext* app = static_cast<AppContext*>(appstate);
    if (!app || !event)
        return SDL_APP_CONTINUE;

    if (app->sdlImGuiInitialized)
        ImGui_ImplSDL3_ProcessEvent(event);

    if (event->type == SDL_EVENT_QUIT)
        return SDL_APP_SUCCESS;

    if (event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
        app->window && event->window.windowID == SDL_GetWindowID(app->window))
        return SDL_APP_SUCCESS;

    return SDL_APP_CONTINUE;
}

// Called once per frame by SDL (smoothly works on Windows & Web browsers without freezing tabs!)
SDL_AppResult SDL_AppIterate(void* appstate)
{
    AppContext* app = static_cast<AppContext*>(appstate);
    if (!app || !app->window || !app->glContext)
        return SDL_APP_CONTINUE;

    updateSetupPlaque(app->state);

    if (SDL_GetWindowFlags(app->window) & SDL_WINDOW_MINIMIZED)
        return SDL_APP_CONTINUE;

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();

    renderEditorUI(app->state);

    ImGui::Render();

    int fbW = 0, fbH = 0;
    SDL_GetWindowSizeInPixels(app->window, &fbW, &fbH);
    glViewport(0, 0, fbW, fbH);
    glDisable(GL_SCISSOR_TEST);
    ImVec4 bg = hexVec4(0x000030);
    glClearColor(bg.x, bg.y, bg.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(app->window);

    return SDL_APP_CONTINUE;
}

// Called automatically by SDL on exit (SDL calls SDL_Quit() right after this returns!)
void SDL_AppQuit(void* appstate, SDL_AppResult result)
{
    (void)result;
    AppContext* app = static_cast<AppContext*>(appstate);
    if (!app)
        return;

    cleanupEditor(app->state);

    if (app->glImGuiInitialized)  ImGui_ImplOpenGL3_Shutdown();
    if (app->sdlImGuiInitialized) ImGui_ImplSDL3_Shutdown();
    if (app->imguiInitialized)    ImGui::DestroyContext();
    if (app->glContext)           SDL_GL_DestroyContext(app->glContext);
    if (app->window)              SDL_DestroyWindow(app->window);

    delete app;
}

#pragma endregion