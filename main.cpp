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
            { "800", "450", "Meow!" },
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
            "int {} = {};",
            { "x", "400" },
            "Creates an integer variable (name, value)",
            "https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#integer-types",
            { 200, 80, 145, 255 },
            BlockKind::Statement
        },
        { // [3]
            "while (!WindowShouldClose())",
            {},
            "Main game loop: repeats every frame until you close the window!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        { // [4]  <-- Fixed! No duplicate [3], no ";", and BlockKind::Container!
            "if (IsKeyDown({}))",
            { "KEY_RIGHT" },
            "Runs blocks inside it while a key is held (KEY_LEFT, KEY_UP, KEY_SPACE...)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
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
            "BeginDrawing();",
            {},
            "Starts drawing a new frame onto the Raylib canvas",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        { // [7]
            "ClearBackground({});",
            { "RAYWHITE" },
            "Clears the window screen with a color (RAYWHITE, BLACK, PINK, SKYBLUE...)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        { // [8]
            "DrawCircle({}, {}, {}, {});",
            { "x", "225", "45", "MAGENTA" },
            "Draws a circle at (x, y, radius, color) :D",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pshapes",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        { // [9]
            "DrawText(\"{}\", {}, {}, {}, {});",
            { "Move!", "20", "20", "24", "GRAY" },
            "Draws text on screen (text, x, y, fontSize, color)",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#ptext",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        { // [10]
            "EndDrawing();",
            {},
            "Finishes the frame and displays everything on screen!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        { // [11]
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

// Spawns a connected starter Raylib program onto the canvas!
static void spawnStarterBlocks(EditorState& state)
{
    float startX = state.windowWidth * 0.3f;
    float startY = 50.0f;

    int bInit   = spawnBlock(state.blocks, state.blockTemplates[0], state, startX, startY);
    int bFps    = spawnBlock(state.blocks, state.blockTemplates[1], state, startX, startY);
    int bVarX   = spawnBlock(state.blocks, state.blockTemplates[2], state, startX, startY);
    int bWhile  = spawnBlock(state.blocks, state.blockTemplates[3], state, startX, startY);

    int bIfRight  = spawnBlock(state.blocks, state.blockTemplates[4], state, startX, startY);
    int bAddRight = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);

    int bIfLeft   = spawnBlock(state.blocks, state.blockTemplates[4], state, startX, startY);
    int bAddLeft  = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);
    // Change the second "if" and "+=" to move Left
    for (Block& b : state.blocks)
    {
        if (b.id == bIfLeft) { b.arguments = { "KEY_LEFT" }; b.label = "if (IsKeyDown(KEY_LEFT))"; }
        if (b.id == bAddLeft) { b.arguments = { "x", "-5" }; b.label = "x += -5;"; }
    }

    int bBegin  = spawnBlock(state.blocks, state.blockTemplates[6], state, startX, startY);
    int bClear  = spawnBlock(state.blocks, state.blockTemplates[7], state, startX, startY);
    int bCircle = spawnBlock(state.blocks, state.blockTemplates[8], state, startX, startY);
    int bText   = spawnBlock(state.blocks, state.blockTemplates[9], state, startX, startY);
    int bEnd    = spawnBlock(state.blocks, state.blockTemplates[10], state, startX, startY);
    int bClose  = spawnBlock(state.blocks, state.blockTemplates[11], state, startX, startY);

    connectBelow(state, bInit, bFps);
    connectBelow(state, bFps, bVarX);
    connectBelow(state, bVarX, bWhile);

    connectInside(state, bWhile, bIfRight);
    connectInside(state, bIfRight, bAddRight);

    connectBelow(state, bIfRight, bIfLeft, bWhile);
    connectInside(state, bIfLeft, bAddLeft);

    connectBelow(state, bIfLeft, bBegin, bWhile);
    connectBelow(state, bBegin, bClear, bWhile);
    connectBelow(state, bClear, bCircle, bWhile);
    connectBelow(state, bCircle, bText, bWhile);
    connectBelow(state, bText, bEnd, bWhile);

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
        // 1. Handle all queued input & window events
        while (SDL_PollEvent(&event))
            handleEvent(event, state, running);

        // 2. Render everything onto the window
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