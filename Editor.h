#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

#pragma region Data Types

// To store a spawned Block's position, label, and state in one place
struct Block
{
    SDL_FRect rect{};
    SDL_Color color{};
    std::string label;
    std::string info;
    std::string docUrl;
    int id = 0;
    bool selected = false;
};

// Template used to spawn new predefined Blocks
struct BlockTemplate
{
    std::string label;
    std::string info;
    std::string docUrl;
    SDL_Color color{};
};

#pragma endregion

#pragma region Editor State

// Bundling all editor variables in one state
struct EditorState
{
    // --- Window size variables ---
    float windowWidth = 800.0f;
    float windowHeight = 600.0f;

    // --- Existing Blocks list & Predefined Block templates ---
    std::vector<Block> blocks;
    std::vector<Block> codeOrder;
    std::vector<BlockTemplate> blockTemplates;
    int nextId = 0;

    // --- Mouse & Dragging ---
    int draggedIndex = -1;
    int hoveredIndex = -1;
    int selectedIndexLast = -1;
    float mousePosX = 0.0f;
    float mousePosY = 0.0f;
    float worldMouseX = 0.0f;
    float worldMouseY = 0.0f;
    float grabOffsetX = 0.0f;
    float grabOffsetY = 0.0f;
    bool draggingCodePaneDivider = false;

    // --- Camera & Zoom ---
    float camX = 0.0f;
    float camY = 0.0f;
    float zoom = 1.0f;
    bool panning = false;

    // --- UI Layout ---
    float lineStep = 18.0f;
    float codeStartY = 84.0f;
    float dividerX = 480.0f;
    SDL_FRect codePane = { dividerX, 0.0f, windowWidth - dividerX, windowHeight };
    SDL_FRect descriptionBar = { 12.0f, 558.0f, dividerX - 24.0f, 30.0f };
};

#pragma endregion

#pragma region Public Functions

// Draws the generated C++ Code Pane on the right side of the window :>
void drawCodePane(SDL_Renderer* renderer, EditorState& state);

// Draws all Blocks on the canvas + the hover description bar :)
void drawBlocks(SDL_Renderer* renderer, const EditorState& state);

// Creates a new Block from a predefined template at world position (x, y)
void spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y);

// Processes one SDL event (mouse clicks, dragging, zooming, hotkeys, quit) :p
void handleEvent(const SDL_Event& event, EditorState& state, bool& running);

#pragma endregion