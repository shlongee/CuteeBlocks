#pragma once

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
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
    TTF_Text* textObj = nullptr;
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
    float windowWidth = 1280.0f;
    float windowHeight = 720.0f;

    // --- Existing Blocks list & Predefined Block templates ---
    std::vector<Block> blocks;
    std::vector<BlockTemplate> blockTemplates;
    std::vector<Block> templatePaneBlocks;
    std::vector<int> codeOrder;
    int nextId = 0;

    // --- Mouse & Dragging ---
    int draggedId = -1;
    int hoveredId = -1;
    int selectedIdLast = -1;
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
    float dividerX = windowWidth * 0.8f;
    SDL_FRect templatePane = { 0.0f, 0.0f, windowWidth * 0.25f, windowHeight };
    SDL_FRect codePane = { dividerX, 0.0f, windowWidth - dividerX, windowHeight };
    SDL_FRect descriptionBar = { templatePane.w + 12.0f, windowHeight - 42.0f, dividerX - templatePane.w - 24.0f, 30.0f };
};

#pragma endregion

#pragma region Public Functions

// Draws the generated C++ Code Pane on the right side of the window :>
void drawCodePane(SDL_Renderer* renderer, EditorState& state);

// Draws the list of existing templates in pane on the left side of the window!
void drawTemplatePane(SDL_Renderer* renderer, EditorState& state);
void drawTemplatePaneBlocks(SDL_Renderer* renderer, const EditorState& state);

// Draws all Blocks on the canvas + the hover description bar :)
void drawBlocks(SDL_Renderer* renderer, EditorState& state, TTF_TextEngine* textEngine, TTF_Font* font);

// Creates a new Block from a predefined template at world position (x, y)
void spawnBlock(std::vector<Block>& blocks, const BlockTemplate& tmplt, EditorState& state, float x, float y);

// Processes one SDL event (mouse clicks, dragging, zooming, hotkeys, quit) :p
void handleEvent(const SDL_Event& event, EditorState& state, bool& running);

// Free cached TTF_Text onjects before shutting down SDL_ttf
void cleanupEditor(EditorState& state);

#pragma endregion