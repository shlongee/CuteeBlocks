// CuteeBlocks!.cpp : Defines the entry point for the application.
//

#include "CuteeBlocks!.h"
#include "Editor.h"    // My epic custom functions :3
#include <SDL3/SDL.h>  // For the easy window creation & shape drawing
#include <format>      // To format strings
#include <string>

#pragma region Setup

// Loads all available Block templates!
static void initBlockTemplates(EditorState& state)
{
    state.blockTemplates = {
        {
            "int meow = 35;",
            "Declares an integer variable named meow :3",
            "https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#integer-types",
            { 255, 0, 255, 255 }
        },
        {
            "std::cout << meow;",
            "Prints the value of meow variable o3o",
            "https://learn.microsoft.com/en-us/cpp/standard-library/basic-ostream-class#example-2",
            { 255, 255, 0, 255 }
        },
        {
            "meow += 34;",
            "Increases the meow variable by 34     :)",
            "https://learn.microsoft.com/en-us/cpp/cpp/assignment-operators#assignment-operators-table",
            { 0, 255, 255, 255 }
        },
        {
            "bool",
            "Variable that can be either True or False",
            "https://learn.microsoft.com/en-us/cpp/cpp/bool-cpp",
            { 0, 255, 0, 255 }
        },
        {
            "float",
            "Variable that can hold a floating point value",
            "https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#floating-point-types",
            { 0, 0, 255, 255 }
        },
        {
            "return",
            "This statement allows you to specify a return value from function",
            "https://learn.microsoft.com/en-us/cpp/cpp/program-terminationreturn-statement-in-main",
            { 255, 0, 0, 255 }
        }
    };
}

// Spawns the starter Blocks onto the canvas so the editor isn't empty on launch!
static void spawnStarterBlocks(EditorState& state)
{
    spawnBlock(state, state.blockTemplates[0], 100.0f, 100.0f);
    spawnBlock(state, state.blockTemplates[1], 300.0f, 100.0f);
    spawnBlock(state, state.blockTemplates[2], 150.0f, 300.0f);
}

#pragma endregion

#pragma region Frame Rendering

// Draws the mouse position debug text in the top-left corner :p
static void drawDebugOverlay(SDL_Renderer* renderer, const EditorState& state)
{
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    std::string text = std::format("Mouse postion: {} {}", state.mousePosX, state.mousePosY);
    SDL_RenderDebugText(renderer, 0.0f, 0.0f, text.c_str());
}

// Clears the screen and draws one full frame (Blocks -> Code Pane -> Debug HUD)
static void renderFrame(SDL_Renderer* renderer, EditorState& state)
{
    // Dark navy background
    SDL_SetRenderDrawColor(renderer, 0, 0, 48, 255);
    SDL_RenderClear(renderer);

    // Block and Description drawing :)
    drawBlocks(renderer, state);

    // Code pane in the right side of the window :>
    drawCodePane(renderer, state);

    drawDebugOverlay(renderer, state);

    // Flip the backbuffer to show everything we just drew!
    SDL_RenderPresent(renderer);
}

#pragma endregion

#pragma region Main Entry Point

// ===================================================================
// MAIN function
// ===================================================================
int main()
{
    // Loads needed system driver and SDL functions based on the flag
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    EditorState state;

    SDL_Window* window = SDL_CreateWindow("CuteeBlocks!", int(state.WINDOW_WIDTH), int(state.WINDOW_HEIGHT), 0);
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

    // Set up Block templates and spawn starter Blocks
    initBlockTemplates(state);
    spawnStarterBlocks(state);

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
        renderFrame(renderer, state);
    }

    // Clean up SDL resources in reverse creation order
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

#pragma endregion