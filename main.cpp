// CuteeBlocks!.cpp : Defines the entry point for the application.
//

#include "Editor.h"    // My epic custom functions :3
#include <SDL3/SDL.h>  // For the easy window creation & shape drawing
#include <SDL3_ttf/SDL_ttf.h> // For epic beautiful fonts
#include <format>      // To format strings
#include <string>
#include <SDL3/SDL_main.h> // For int main(int argc, char* argv[]) for single .exe 

extern const unsigned char kJetBrainsMonoTtf[];
extern const std::size_t kJetBrainsMonoTtfSize;

extern const unsigned char kNunitoTtf[];
extern const std::size_t kNunitoTtfSize;

extern const unsigned char kUiFontTtf[];
extern const std::size_t kUiFontTtfSize;

#pragma region Setup

static TTF_Font* openEmbeddedFont(const unsigned char* data, std::size_t size, float ptSize)
{
    SDL_IOStream* stream = SDL_IOFromConstMem(data, size);
    TTF_Font* font = stream ? TTF_OpenFontIO(stream, true, ptSize) : nullptr;
    if (!font)
        SDL_Log("Failed to load embedded font: %s", SDL_GetError());
    return font;
}

// Loads all available Block templates!
static void initBlockTemplates(EditorState& state)
{
    state.blockTemplates = {
        { // [0]
            "InitWindow({}, {}, \"{}\");",
            { "800", "450", "Epic Game :3" },
            "Opens a Raylib window (width, height, title) :3",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 170, 70, 210, 255 },
            BlockKind::Statement
        },
        { // [1]
            "SetTargetFPS({});",
            { "60" },
            "Caps the game speed cleanly to e.g. 60 frames per second :3",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 170, 70, 210, 255 },
            BlockKind::Statement
        },
        { // [2]
            "float {} = {};",
            { "x", "400" },
            "Creates a decimal/smooth number variable (great for positions & speeds!)",
            "https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#floating-point-types",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        { // [3]
            "int {} = {};",
            { "score", "0" },
            "Creates a whole-number integer variable (great for score & counters!)",
            "https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#integer-types",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        { // [4]
            "{} = {};",
            { "x", "400" },
            "Sets a variable to a new value (e.g. x = 0; or x = GetMouseX();)",
            "https://learn.microsoft.com/en-us/cpp/cpp/assignment-operators",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        { // [5]
            "{} += {};",
            { "x", "5" },
            "Adds a number to a variable (use negative like -5 to subtract :D)",
            "https://learn.microsoft.com/en-us/cpp/cpp/assignment-operators",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        { // [6]
            "{} = GetRandomValue({}, {});",
            { "coinX", "60", "740" },
            "Picks a random whole number between min and max!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        { // [7]
            "while (!WindowShouldClose())",
            {},
            "Main game loop: repeats every frame until you close the window!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        { // [8]
            "if ({})",
            { "x > 800" },
            "Runs inner blocks only if condition is true (e.g. x > 800, score >= 10)",
            "https://learn.microsoft.com/en-us/cpp/cpp/if-else-statement-cpp",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        { // [9]
            "if (IsKeyDown({}))",
            { "KEY_SPACE" },
            "Runs blocks inside it while a key is held (KEY_LEFT, KEY_UP, KEY_SPACE...)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        { // [10]
            "if (IsMouseButtonDown({}))",
            { "MOUSE_BUTTON_LEFT" },
            "Runs blocks inside it while a mouse button is held (MOUSE_BUTTON_LEFT/RIGHT)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        { // [11]
            "BeginDrawing();",
            {},
            "Starts drawing a new frame onto the Raylib canvas",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        { // [12]
            "ClearBackground({});",
            { "RAYWHITE" },
            "Clears the screen with a color (RAYWHITE, BLACK, PINK, SKYBLUE...)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        { // [13]
            "DrawCircle({}, {}, {}, {});",
            { "x", "225", "40", "MAGENTA" },
            "Draws a circle at (x, y, radius, color) :D",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pshapes",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        { // [14]
            "DrawRectangle({}, {}, {}, {}, {});",
            { "350", "380", "120", "24", "SKYBLUE" },
            "Draws a rectangle at (x, y, width, height, color)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pshapes",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        { // [15]
            "DrawText(\"{}\", {}, {}, {}, {});",
            { "Move!", "20", "20", "24", "GRAY" },
            "Draws text on screen (text, x, y, fontSize, color)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#ptext",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        { // [16]
            "DrawText(TextFormat(\"{}: %i\", {}), {}, {}, {}, {});",
            { "Score", "score", "20", "50", "24", "ORANGE" },
            "Draws a live changing number on screen (label, variable, x, y, size, color)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#ptext",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        { // [17]
            "EndDrawing();",
            {},
            "Finishes the frame and displays everything on screen!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        { // [18]
            "CloseWindow();",
            {},
            "Closes the Raylib window when the \"while\" loop ends",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 190, 65, 85, 255 },
            BlockKind::Statement
        }
    };
}

// Helper to connect block `belowId` underneath `aboveId`
static void connectBelow(EditorState& state, int aboveId, int belowId, int parentId = -1)
{
    for (Block& b : state.blocks)
    {
        if (b.id == aboveId) b.nextId = belowId;
        if (b.id == belowId) { b.prevId = aboveId; b.parentId = parentId; }
    }
}

// Helper to connect `childId` as the first block inside `containerId`s {...}
static void connectInside(EditorState& state, int containerId, int childId)
{
    for (Block& b : state.blocks)
    {
        if (b.id == containerId) b.firstChildId = childId;
        if (b.id == childId) { b.parentId = containerId; b.prevId = -1; }
    }
}

// Spawns a connected playable "Catch the Coin!" starter mini-game!
static void spawnStarterBlocks(EditorState& state)
{
    float startX = state.windowWidth * 0.28f;
    float startY = 36.0f;

    int bInit = spawnBlock(state.blocks, state.blockTemplates[0], state, startX, startY);
    int bFps = spawnBlock(state.blocks, state.blockTemplates[1], state, startX, startY);
    int bVarX = spawnBlock(state.blocks, state.blockTemplates[2], state, startX, startY);
    int bVarY = spawnBlock(state.blocks, state.blockTemplates[2], state, startX, startY);
    int bCoinX = spawnBlock(state.blocks, state.blockTemplates[2], state, startX, startY);
    int bCoinY = spawnBlock(state.blocks, state.blockTemplates[2], state, startX, startY);
    int bScore = spawnBlock(state.blocks, state.blockTemplates[3], state, startX, startY);

    setBlockArguments(state, bVarY, { "y", "225" });
    setBlockArguments(state, bCoinX, { "coinX", "600" });
    setBlockArguments(state, bCoinY, { "coinY", "225" });

    int bWhile = spawnBlock(state.blocks, state.blockTemplates[7], state, startX, startY);

    int bIfU = spawnBlock(state.blocks, state.blockTemplates[9], state, startX, startY);
    int bAddU = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);
    setBlockArguments(state, bIfU, { "KEY_W" });
    setBlockArguments(state, bAddU, { "y", "-5" });

    int bIfL = spawnBlock(state.blocks, state.blockTemplates[9], state, startX, startY);
    int bAddL = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);
    setBlockArguments(state, bIfL, { "KEY_A" });
    setBlockArguments(state, bAddL, { "x", "-5" });

    int bIfD = spawnBlock(state.blocks, state.blockTemplates[9], state, startX, startY);
    int bAddD = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);
    setBlockArguments(state, bIfD, { "KEY_S" });
    setBlockArguments(state, bAddD, { "y", "5" });

    int bIfR = spawnBlock(state.blocks, state.blockTemplates[9], state, startX, startY);
    int bAddR = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);
    setBlockArguments(state, bIfR, { "KEY_D" });
    setBlockArguments(state, bAddR, { "x", "5" });

    int bIfTouch = spawnBlock(state.blocks, state.blockTemplates[8], state, startX, startY);
    int bAddScore = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);
    int bRandX = spawnBlock(state.blocks, state.blockTemplates[6], state, startX, startY);
    int bRandY = spawnBlock(state.blocks, state.blockTemplates[6], state, startX, startY);
    setBlockArguments(state, bIfTouch, { "CheckCollisionCircles({x, y}, 40, {coinX, coinY}, 20)" });
    setBlockArguments(state, bAddScore, { "score", "1" });
    setBlockArguments(state, bRandY, { "coinY", "60", "390" });

    int bBegin = spawnBlock(state.blocks, state.blockTemplates[11], state, startX, startY);
    int bClear = spawnBlock(state.blocks, state.blockTemplates[12], state, startX, startY);
    int bCoin = spawnBlock(state.blocks, state.blockTemplates[13], state, startX, startY);
    int bPlayer = spawnBlock(state.blocks, state.blockTemplates[13], state, startX, startY);
    int bHint = spawnBlock(state.blocks, state.blockTemplates[15], state, startX, startY);
    int bScoreTxt = spawnBlock(state.blocks, state.blockTemplates[16], state, startX, startY);
    int bEnd = spawnBlock(state.blocks, state.blockTemplates[17], state, startX, startY);
    int bClose = spawnBlock(state.blocks, state.blockTemplates[18], state, startX, startY);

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

    layoutAllBlocks(state);
}

// Spawn all the blockTemplates
static void spawnTemplateBlocks(EditorState& state)
{
    float drawPosX = 16.0f;
    float drawPosY = 44.0f;

    for (int i = 0; i < state.blockTemplates.size(); i++)
    {
        spawnBlock(state.templatePaneBlocks, state.blockTemplates[i], state, drawPosX, drawPosY);
        drawPosY += 52.0f;
    }
}

#pragma endregion

#pragma region Frame Rendering

// Draws the mouse position debug text in the top-left corner :p
static void drawDebugOverlay(SDL_Renderer* renderer, const EditorState& state)
{
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    std::string text = std::format("Mouse postion: {} {}", state.mousePosX, state.mousePosY);
    SDL_RenderDebugText(renderer, state.templatePane.w + 10.0f, 10.0f, text.c_str());
}

// Clears the screen and draws one full frame (Blocks -> Code Pane -> Debug HUD)
static void renderFrame(SDL_Renderer* renderer, EditorState& state, TTF_TextEngine* textEngine)
{
    // Dark navy background
    SDL_SetRenderDrawColor(renderer, 0, 0, 48, 255);
    SDL_RenderClear(renderer);

    // Block and Description drawing :)
    drawBlocks(renderer, state, textEngine, state.blockFont);

    // Code pane in the right side of the window :>
    drawCodePane(renderer, state);

    // Template pane in the left side of the window :o
    drawTemplatePane(renderer, state);
    drawTemplatePaneBlocks(renderer, state);
    drawDraggedStack(renderer, state, textEngine, state.blockFont);

    // Just for Mouse position coordinates :D
    drawDebugOverlay(renderer, state);

    drawSetupPlaque(renderer, state);

    // Flip the backbuffer to show everything that was drawn!
    SDL_RenderPresent(renderer);
}

#pragma endregion

#pragma region Main

// ===================================================================
// MAIN function
// ===================================================================
int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    // Loads needed system driver and SDL functions based on the flag
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    EditorState state;

    SDL_Window* window = SDL_CreateWindow("CuteeBlocks!", int(state.windowWidth), int(state.windowHeight), SDL_WINDOW_RESIZABLE);
    state.window = window;
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (!window || !renderer)
    {
        SDL_Log("Window/Renderer creation failed: %s", SDL_GetError());
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_SetRenderVSync(renderer, 1);

    // Font initialization
    if (!TTF_Init()) {
        SDL_Log("TTF_Init failed: %s", SDL_GetError());
    }

    TTF_TextEngine* textEngine = TTF_CreateRendererTextEngine(renderer);
    if (!textEngine) {
        SDL_Log("TextEngine failed: %s", SDL_GetError());
    }
    else
        state.textEngine = textEngine;

    state.blockFont = openEmbeddedFont(kNunitoTtf, kNunitoTtfSize, 16.0f);
    state.codeFont = openEmbeddedFont(kJetBrainsMonoTtf, kJetBrainsMonoTtfSize, 14.0f);
    state.uiFont = openEmbeddedFont(kUiFontTtf, kUiFontTtfSize, 15.0f);

    // Set up Block templates and spawn starter Blocks
    initBlockTemplates(state);
    spawnStarterBlocks(state);
    spawnTemplateBlocks(state);
    syncUI(state);

    SDL_Event event{};
    bool running = true;

    // ===================================================================
    // Main loop (while Window is alive :3)
    // ===================================================================
    while (running)
    {
        // Handle all queued input & window events
        while (SDL_PollEvent(&event))
            handleEvent(event, state, running);

        updateSetupPlaque(state);

        // Render everything onto the window
        renderFrame(renderer, state, textEngine);
    }

    // Clean up SDL resources in reverse creation order
    cleanupEditor(state);
    TTF_CloseFont(state.blockFont);
    TTF_CloseFont(state.codeFont);
    TTF_CloseFont(state.uiFont);
    TTF_DestroyRendererTextEngine(textEngine);
    TTF_Quit();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

#pragma endregion