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

#pragma region Setup

// Loads all available Block templates!
static void initBlockTemplates(EditorState& state)
{
    state.blockTemplates = {
        {
            "InitWindow(800, 450, \"Meow!\");",
            "Opens a 800x450 Raylib window titled Meow! :3",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 170, 70, 210, 255 },
            BlockKind::Statement
        },
        {
            "while (!WindowShouldClose())",
            "Main game loop: repeats every frame until you close the window!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 215, 135, 35, 255 },
            BlockKind::Container
        },
        {
            "BeginDrawing();",
            "Starts drawing a new frame onto the Raylib canvas",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        {
            "ClearBackground(RAYWHITE);",
            "Fills the entire window with a fresh background color",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        {
            "DrawCircle(400, 225, 50, MAGENTA);",
            "Draws a cute magenta circle in the center of the window :D",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pshapes",
            { 40, 175, 115, 255 },
            BlockKind::Statement
        },
        {
            "EndDrawing();",
            "Finishes the frame and shows everything on screen!",
            "https://www.raylib.com/cheatsheet/cheatsheet.html#pcore",
            { 50, 150, 220, 255 },
            BlockKind::Statement
        },
        {
            "CloseWindow();",
            "Closes the Raylib window and cleans up when the loop ends",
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
    float startY = 80.0f;

    int bInit   = spawnBlock(state.blocks, state.blockTemplates[0], state, startX, startY);
    int bWhile  = spawnBlock(state.blocks, state.blockTemplates[1], state, startX, startY);
    int bBegin  = spawnBlock(state.blocks, state.blockTemplates[2], state, startX, startY);
    int bClear  = spawnBlock(state.blocks, state.blockTemplates[3], state, startX, startY);
    int bCircle = spawnBlock(state.blocks, state.blockTemplates[4], state, startX, startY);
    int bEnd    = spawnBlock(state.blocks, state.blockTemplates[5], state, startX, startY);
    int bClose  = spawnBlock(state.blocks, state.blockTemplates[6], state, startX, startY);

    connectBelow(state, bInit, bWhile);
    connectInside(state, bWhile, bBegin);
    connectBelow(state, bBegin, bClear, bWhile);
    connectBelow(state, bClear, bCircle, bWhile);
    connectBelow(state, bCircle, bEnd, bWhile);
    connectBelow(state, bWhile, bClose);

    layoutAllBlocks(state);
}

// Spawn all the blockTemplates
static void spawnTemplateBlocks(EditorState& state)
{
    float drawPosX = 16.0f;
    float drawPosY = 48.0f;

    for (int i = 0; i < state.blockTemplates.size(); i++)
    {
        spawnBlock(state.templatePaneBlocks, state.blockTemplates[i], state, drawPosX, drawPosY);
        drawPosY += 60.0f;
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
static void renderFrame(SDL_Renderer* renderer, EditorState& state, TTF_TextEngine* textEngine, TTF_Font* font)
{
    // Dark navy background
    SDL_SetRenderDrawColor(renderer, 0, 0, 48, 255);
    SDL_RenderClear(renderer);

    // Block and Description drawing :)
    drawBlocks(renderer, state, textEngine, font);

    // Code pane in the right side of the window :>
    drawCodePane(renderer, state);

    // Template pane in the left side of the window :o
    drawTemplatePane(renderer, state);
    drawTemplatePaneBlocks(renderer, state);

    // Just for Mouse position coordinates :D
    drawDebugOverlay(renderer, state);

    // Flip the backbuffer to show everything we just drew!
    SDL_RenderPresent(renderer);
}

#pragma endregion

#pragma region Main Entry Point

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

    SDL_IOStream* fontStream = SDL_IOFromConstMem(kJetBrainsMonoTtf, kJetBrainsMonoTtfSize);
    TTF_Font* font = fontStream ? TTF_OpenFontIO(fontStream, true, 16.0f) : nullptr;
    if (!font) {
        SDL_Log("Failed to load embedded font: %s", SDL_GetError());
    }

    // Set up Block templates and spawn starter Blocks
    initBlockTemplates(state);
    spawnStarterBlocks(state);
    spawnTemplateBlocks(state);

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
        renderFrame(renderer, state, textEngine, font);
    }

    // Clean up SDL resources in reverse creation order
    cleanupEditor(state);
    TTF_CloseFont(font);
    TTF_DestroyRendererTextEngine(textEngine);
    TTF_Quit();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

#pragma endregion