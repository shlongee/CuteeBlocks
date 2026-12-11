// main.cpp : Defines the entry point & SDL3 cross-platform callbacks for CuteeBlocks! :3
//

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>  // Window creation & Shape drawing
#include <SDL3/SDL_main.h> // Cross-platform callback main (Windows, Web, Android!)
#include <SDL3_ttf/SDL_ttf.h> // For the fonts!

#include "Editor.h"    // My epic custom functions :3
#include <cstddef>
#include <format>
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
    SDL_Renderer* renderer = nullptr;
    TTF_TextEngine* textEngine = nullptr;
    bool ttfInitialized = false;
    EditorState state;
};

#pragma region Setup

// Open a font straight from the embedded byte array inside the app's executable :>
static TTF_Font* openEmbeddedFont(const unsigned char* data, std::size_t size, float ptSize)
{
    SDL_IOStream* stream = SDL_IOFromConstMem(data, size);
    TTF_Font* font = stream ? TTF_OpenFontIO(stream, true, ptSize) : nullptr;
    if (!font)
        SDL_Log("Failed to load embedded font: %s", SDL_GetError());
    return font;
}

// Loads all available Block templates (with unique IDs so JSON packs plug right in later :3)
static void initBlockTemplates(EditorState& state)
{
    state.blockTemplates = {
        {
            "raylib.init_window",
            "InitWindow({}, {}, \"{}\");",
            { "800", "450", "Epic Game :3" },
            "Opens a Raylib window (width, height, title) :3",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 170, 70, 210, 255 },
            BlockKind::Statement
        },
        {
            "raylib.set_target_fps",
            "SetTargetFPS({});",
            { "60" },
            "Caps the game speed cleanly to e.g. 60 frames per second :3",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 170, 70, 210, 255 },
            BlockKind::Statement
        },
        {
            "cpp.var_float",
            "float {} = {};",
            { "x", "400" },
            "Creates a decimal/smooth number variable (great for positions & speeds!)",
            "https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#floating-point-types",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        {
            "cpp.var_int",
            "int {} = {};",
            { "score", "0" },
            "Creates a whole-number integer variable (great for score & counters!)",
            "https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#integer-types",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        {
            "cpp.assign",
            "{} = {};",
            { "x", "400" },
            "Sets a variable to a new value (e.g. x = 0; or x = GetMouseX();)",
            "https://learn.microsoft.com/en-us/cpp/cpp/assignment-operators",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        {
            "cpp.add_assign",
            "{} += {};",
            { "x", "5" },
            "Adds a number to a variable (use negative like -5 to subtract :D)",
            "https://learn.microsoft.com/en-us/cpp/cpp/assignment-operators",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        {
            "raylib.get_random_value",
            "{} = GetRandomValue({}, {});",
            { "coinX", "60", "740" },
            "Picks a random whole number between min and max!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        {
            "raylib.while_open",
            "while (!WindowShouldClose())",
            {},
            "Main game loop: repeats every frame until you close the window!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        {
            "cpp.if",
            "if ({})",
            { "x > 800" },
            "Runs inner blocks only if condition is true (e.g. x > 800, score >= 10)",
            "https://learn.microsoft.com/en-us/cpp/cpp/if-else-statement-cpp",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        {
            "raylib.if_key_down",
            "if (IsKeyDown({}))",
            { "KEY_SPACE" },
            "Runs blocks inside it while a key is held (KEY_LEFT, KEY_UP, KEY_SPACE...)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        {
            "raylib.if_mouse_down",
            "if (IsMouseButtonDown({}))",
            { "MOUSE_BUTTON_LEFT" },
            "Runs blocks inside it while a mouse button is held (MOUSE_BUTTON_LEFT/RIGHT)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        {
            "raylib.begin_drawing",
            "BeginDrawing();",
            {},
            "Starts drawing a new frame onto the Raylib canvas",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        {
            "raylib.clear_background",
            "ClearBackground({});",
            { "RAYWHITE" },
            "Clears the screen with a color (RAYWHITE, BLACK, PINK, SKYBLUE...)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        {
            "raylib.draw_circle",
            "DrawCircle({}, {}, {}, {});",
            { "x", "225", "40", "MAGENTA" },
            "Draws a circle at (x, y, radius, color) :D",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pshapes",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        {
            "raylib.draw_rectangle",
            "DrawRectangle({}, {}, {}, {}, {});",
            { "350", "380", "120", "24", "SKYBLUE" },
            "Draws a rectangle at (x, y, width, height, color)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pshapes",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        {
            "raylib.draw_text",
            "DrawText(\"{}\", {}, {}, {}, {});",
            { "Move!", "20", "20", "24", "GRAY" },
            "Draws text on screen (text, x, y, fontSize, color)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#ptext",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        {
            "raylib.draw_text_number",
            "DrawText(TextFormat(\"{}: %i\", {}), {}, {}, {}, {});",
            { "Score", "score", "20", "50", "24", "ORANGE" },
            "Draws a live changing number on screen (label, variable, x, y, size, color)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#ptext",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        {
            "raylib.end_drawing",
            "EndDrawing();",
            {},
            "Finishes the frame and displays everything on screen!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        {
            "raylib.close_window",
            "CloseWindow();",
            {},
            "Closes the Raylib window when the \"while\" loop ends",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 190, 65, 85, 255 },
            BlockKind::Statement
        }
    };
}

// Helper to spawn a block by its template string ID (safer than hardcoded array numbers :D)
static int spawnById(EditorState& state, const std::string& templateId, float x, float y)
{
    const BlockTemplate* tmplt = findTemplateById(state, templateId);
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
    float startX = state.windowWidth * 0.28f;
    float startY = 36.0f;

    int bInit = spawnById(state, "raylib.init_window", startX, startY);
    int bFps = spawnById(state, "raylib.set_target_fps", startX, startY);
    int bVarX = spawnById(state, "cpp.var_float", startX, startY);
    int bVarY = spawnById(state, "cpp.var_float", startX, startY);
    int bCoinX = spawnById(state, "cpp.var_float", startX, startY);
    int bCoinY = spawnById(state, "cpp.var_float", startX, startY);
    int bScore = spawnById(state, "cpp.var_int", startX, startY);

    setBlockArguments(state, bVarY, { "y", "225" });
    setBlockArguments(state, bCoinX, { "coinX", "600" });
    setBlockArguments(state, bCoinY, { "coinY", "225" });

    int bWhile = spawnById(state, "raylib.while_open", startX, startY);

    int bIfU = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddU = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfU, { "KEY_W" });
    setBlockArguments(state, bAddU, { "y", "-5" });

    int bIfL = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddL = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfL, { "KEY_A" });
    setBlockArguments(state, bAddL, { "x", "-5" });

    int bIfD = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddD = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfD, { "KEY_S" });
    setBlockArguments(state, bAddD, { "y", "5" });

    int bIfR = spawnById(state, "raylib.if_key_down", startX, startY);
    int bAddR = spawnById(state, "cpp.add_assign", startX, startY);
    setBlockArguments(state, bIfR, { "KEY_D" });
    setBlockArguments(state, bAddR, { "x", "5" });

    int bIfTouch = spawnById(state, "cpp.if", startX, startY);
    int bAddScore = spawnById(state, "cpp.add_assign", startX, startY);
    int bRandX = spawnById(state, "raylib.get_random_value", startX, startY);
    int bRandY = spawnById(state, "raylib.get_random_value", startX, startY);
    setBlockArguments(state, bIfTouch, { "CheckCollisionCircles({x, y}, 40, {coinX, coinY}, 20)" });
    setBlockArguments(state, bAddScore, { "score", "1" });
    setBlockArguments(state, bRandY, { "coinY", "60", "390" });

    int bBegin = spawnById(state, "raylib.begin_drawing", startX, startY);
    int bClear = spawnById(state, "raylib.clear_background", startX, startY);
    int bCoin = spawnById(state, "raylib.draw_circle", startX, startY);
    int bPlayer = spawnById(state, "raylib.draw_circle", startX, startY);
    int bHint = spawnById(state, "raylib.draw_text", startX, startY);
    int bScoreTxt = spawnById(state, "raylib.draw_text_number", startX, startY);
    int bEnd = spawnById(state, "raylib.end_drawing", startX, startY);
    int bClose = spawnById(state, "raylib.close_window", startX, startY);

    setBlockArguments(state, bCoin, { "coinX", "coinY", "20", "GOLD" });
    setBlockArguments(state, bPlayer, { "x", "y", "40", "MAGENTA" });
    setBlockArguments(state, bHint, { "Use WASD to catch the coin!", "20", "20", "22", "DARKGRAY" });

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

    bringStackToFront(state, bInit);
    layoutAllBlocks(state);
}

#pragma endregion

#pragma region Frame Rendering

// Draw the mouse position debug text in the top-left corner :p
static void drawDebugOverlay(SDL_Renderer* renderer, const EditorState& state)
{
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    std::string text = std::format("Mouse position: {:.0f} {:.0f}", state.mousePosX, state.mousePosY);
    SDL_RenderDebugText(renderer, state.templatePane.w + 10.0f, 10.0f, text.c_str());
}

// Clear the screen and draw one full frame (Blocks -> Code Pane -> Template Pane -> Dragged Stack -> HUD/Popup)
static void renderFrame(SDL_Renderer* renderer, EditorState& state)
{
    // Dark navy background
    SDL_SetRenderDrawColor(renderer, 0, 0, 48, 255);
    SDL_RenderClear(renderer);

    // Blocks & Description bar drawing :)
    drawBlocks(renderer, state);

    // Code pane on the right side of the window :>
    drawCodePane(renderer, state);

    // Template pane on the left side of the window :o
    drawTemplatePane(renderer, state);
    drawTemplatePaneBlocks(renderer, state);
    drawDraggedStack(renderer, state);

    // Just for Mouse position coordinates :D
    drawDebugOverlay(renderer, state);

    drawSetupPlaque(renderer, state);

    // Flip the backbuffer to show everything that was drawn!
    SDL_RenderPresent(renderer);
}

#pragma endregion

#pragma region SDL3 App Callbacks

// Called once by SDL at startup (replaces the top half of old main)
SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    SDL_SetAppMetadata("CuteeBlocks!", "0.1.0", "com.cuteeblocks.ide");
    SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, "60");

    AppContext* app = new AppContext();
    *appstate = app; // Store early so SDL_AppQuit cleans up even if startup fails

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    app->window = SDL_CreateWindow("CuteeBlocks!", int(app->state.windowWidth), int(app->state.windowHeight), SDL_WINDOW_RESIZABLE);
    app->state.window = app->window;
    app->renderer = app->window ? SDL_CreateRenderer(app->window, nullptr) : nullptr;
    if (!app->window || !app->renderer)
    {
        SDL_Log("Window/Renderer creation failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_SetRenderVSync(app->renderer, 1);

    // Font initialization
    if (!TTF_Init())
        SDL_Log("TTF_Init failed: %s", SDL_GetError());
    else
        app->ttfInitialized = true;

    app->textEngine = TTF_CreateRendererTextEngine(app->renderer);
    if (!app->textEngine)
        SDL_Log("TextEngine failed: %s", SDL_GetError());
    else
        app->state.textEngine = app->textEngine;

    app->state.blockFont = openEmbeddedFont(kNunitoTtf, kNunitoTtfSize, 16.0f);
    app->state.codeFont  = openEmbeddedFont(kJetBrainsMonoTtf, kJetBrainsMonoTtfSize, 14.0f);
    app->state.uiFont    = openEmbeddedFont(kUiFontTtf, kUiFontTtfSize, 15.0f);

    // Set up Block templates and spawn starter Blocks
    initBlockTemplates(app->state);
    spawnStarterBlocks(app->state);
    syncUI(app->state);

    return SDL_APP_CONTINUE;
}

// Called by SDL whenever an input or window event arrives
SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event)
{
    AppContext* app = static_cast<AppContext*>(appstate);
    if (!app || !event)
        return SDL_APP_CONTINUE;

    return handleEvent(*event, app->state) ? SDL_APP_CONTINUE : SDL_APP_SUCCESS;
}

// Called once per frame by SDL (smoothly works on Windows & Web browsers without freezing tabs!)
SDL_AppResult SDL_AppIterate(void* appstate)
{
    AppContext* app = static_cast<AppContext*>(appstate);
    if (!app)
        return SDL_APP_CONTINUE;

    updateSetupPlaque(app->state);
    renderFrame(app->renderer, app->state);
    return SDL_APP_CONTINUE;
}

// Called automatically by SDL on exit (SDL calls SDL_Quit() right after this returns!)
void SDL_AppQuit(void* appstate, SDL_AppResult result)
{
    (void)result;
    AppContext* app = static_cast<AppContext*>(appstate);
    if (!app)
        return;

    // Clean up EditorState (and all OwnedText objects) before closing fonts/textEngine!
    cleanupEditor(app->state);

    if (app->state.blockFont) TTF_CloseFont(app->state.blockFont);
    if (app->state.codeFont)  TTF_CloseFont(app->state.codeFont);
    if (app->state.uiFont)    TTF_CloseFont(app->state.uiFont);
    if (app->textEngine)      TTF_DestroyRendererTextEngine(app->textEngine);
    if (app->ttfInitialized)  TTF_Quit();
    if (app->renderer)        SDL_DestroyRenderer(app->renderer);
    if (app->window)          SDL_DestroyWindow(app->window);

    delete app;
}

#pragma endregion