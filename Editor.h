#pragma once

#include "Compiler.h"
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <string>
#include <unordered_map>
#include <vector>

#pragma region Data Types

enum class BlockKind
{
    Statement, // For the 1-line code Block, like "int score = 0;" or "BeginDrawing();"
    Container // For the C-shaped block with the {...} part, like "while (!WindowShouldClose())"
};

// Move-only RAII wrapper around TTF_Text*, to protect from copying a pointer at compile time :o
struct OwnedText
{
    TTF_Text* ptr = nullptr;

    OwnedText() = default;
    explicit OwnedText(TTF_Text* p) : ptr(p) {}
    ~OwnedText() { reset(); }

    OwnedText(const OwnedText&) = delete;
    OwnedText& operator=(const OwnedText&) = delete;

    OwnedText(OwnedText&& other) noexcept : ptr(other.ptr) { other.ptr = nullptr; }
    OwnedText& operator=(OwnedText&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            ptr = other.ptr;
            other.ptr = nullptr;
        }
        return *this;
    }

    void reset(TTF_Text* newPtr = nullptr)
    {
        if (ptr)
            TTF_DestroyText(ptr);
        ptr = newPtr;
    }

    TTF_Text* get() const { return ptr; }
    explicit operator bool() const { return ptr != nullptr; }
};

// Keeps a TTF_Text cached and only updates it when the text string actually changes :3
struct CachedText
{
    std::string text;
    OwnedText obj;
};

// Stores a spawned Block's position, label, editable pills, and tree connections in one place
struct Block
{
    SDL_FRect rect{};
    SDL_Color color{};
    std::string label; // Full combined C++ text (synced for Code Pane & Compiler!)
    std::string info;
    std::string docUrl;
    int id = 0;
    bool selected = false;

    // --- Editable arguments & cached text segments ---
    std::string codeFormat;                    // Template with "{}" slots, e.g. "DrawCircle({}, {}, {}, {});"
    std::vector<std::string> arguments;        // Editable values inside each "{}" slot
    std::vector<OwnedText> staticTexts;        // Cached text objects for fixed code parts
    std::vector<OwnedText> argumentTexts;      // Cached text objects for editable pills
    std::vector<float> staticLocalX;           // X offset for each static text part
    std::vector<SDL_FRect> argumentLocalRects; // Pill boxes relative to block's top-left corner
    bool partsNeedToUpdate = true;             // True when arguments changed and widths need measuring :D

    // --- Tree / Snapping links (-1 means nothing connected) link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree
    BlockKind kind = BlockKind::Statement;
    int nextId = -1;            // Block snapped directly below
    int prevId = -1;            // Block directly above, in the same stack
    int parentId = -1;          // Container block ID when inside its {...} part
    int firstChildId = -1;      // For Container only! Top block inside {...} part 
    float innerHeight = 40.0f;  // Inner gap height for Container blocks
};

// Template used for both spawning a new Block on canvas and showing preview in the left sidebar
struct BlockTemplate
{
    std::string id;                            // Unique string ID, e.g. "raylib.draw_circle"
    std::string codeFormat;                    // e.g. "DrawCircle({}, {}, {}, {});"
    std::vector<std::string> defaultArguments; // e.g. { "x", "225", "40", "MAGENTA" }
    std::string info;
    std::string docUrl;
    SDL_Color color{};
    BlockKind kind = BlockKind::Statement;

    // --- Cached sidebar preview state ---
    std::string previewLabel;
    SDL_FRect sidebarRect{};
};

// Cached C++ source & line-to-block mapping (only rebuilt when blocks actually change!)
struct GeneratedCodeCache
{
    bool needToUpdate = true;
    std::vector<std::string> displayLines; // Every line shown in the Code Pane (1:1 with main.cpp)
    std::vector<int> lineBlockIds;         // Matching Block ID for each line (-1 for boilerplate lines)
    std::string fullSource;                // Ready-to-compile C++ file text
};

#pragma endregion

#pragma region Editor State

// Bundling all editor variables in one state
struct EditorState
{
    // --- Window variables ---
    float windowWidth = 1280.0f;
    float windowHeight = 720.0f;
    SDL_Window* window = nullptr; // Needed by SDL_StartTextInput

    // --- Existing Blocks Map via O(1) lookup, Z-order stack & Templates ---
    std::unordered_map<int, Block> blocks;
    std::vector<int> zOrder; // Draw order back-to-front 
    std::vector<BlockTemplate> blockTemplates;
    GeneratedCodeCache codeCache;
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
    int pendingDragId = -1;         // Clicked Block waiting to see if mouse moves :)
    bool pendingDragSingle = false; // True when double-click-holding to pop just 1 Block
    int pendingTemplateIndex = -1;  // Clicked Template waiting to see if mouse drags
    float pressMouseX = 0.0f;
    float pressMouseY = 0.0f;
    bool draggingCodePaneDivider = false;
    bool draggingTemplatePaneDivider = false;

    // --- Editing a Block's argument pill ---
    int editingBlockId = -1;
    int editingArgumentIndex = -1;
    int editingCursorPos = 0;   // Byte offset of "|" inside the pill text
    Uint64 cursorResetTick = 0; // Keeps "|" solid while moving arrows/typing

    // --- Camera & Zoom ---
    float camX = 0.0f;
    float camY = 0.0f;
    float zoom = 1.0f;
    bool panning = false;

    // --- UI Layout ---
    float lineStep = 20.0f;
    float templatePaneDividerX = windowWidth * 0.25f;
    float templateScale = 1.0f;
    float dividerX = windowWidth * 0.8f;
    float templateScrollY = 0.0f;
    float codeScrollY = 0.0f;
    SDL_FRect templatePane = { 0.0f, 0.0f, templatePaneDividerX, windowHeight };
    SDL_FRect codePane = { dividerX, 0.0f, windowWidth - dividerX, windowHeight };
    SDL_FRect descriptionBar = { templatePane.w + 12.0f, windowHeight - 42.0f, dividerX - templatePane.w - 24.0f, 30.0f };
    SDL_FRect runButton = { dividerX - 116.0f, 10.0f, 104.0f, 32.0f };
    bool runButtonPressed = false;

    // --- Compiler / Build Status ---
    std::string buildStatusText;
    bool buildStatusError = false;
    Uint64 buildStatusTimestamp = 0; // Used to auto-hide success text after 5 seconds :D
    SDL_Process* runningGameProcess = nullptr;

    // --- Missing Toolchain / Download Plaque ---
    SetupDownloadState setupDownload;
    int plaquePressedButton = 0; // 0 = none, 1 = primary (Download/Retry), 2 = secondary (Cancel)
    CachedText plaqueTitleCache;
    CachedText plaqueButton1Cache;
    CachedText plaqueButton2Cache;
    std::vector<CachedText> plaqueBodyCaches;

    // --- Fonts & Cached UI Text ---
    TTF_TextEngine* textEngine = nullptr;
    TTF_Font* blockFont = nullptr; // Blocks & pills
    TTF_Font* codeFont = nullptr;  // Code Pane
    TTF_Font* uiFont = nullptr;    // Headers, Run button, Status bar

    CachedText statusBarTextCache;
    CachedText templateHeaderTextCache;
    CachedText runButtonTextCache;
    CachedText codeTitleTextCache;
    std::vector<CachedText> codeLineTextCaches;
    std::vector<CachedText> templateBlockTextCaches;
};

#pragma endregion

#pragma region Public Functions

// Draw the generated C++ Code Pane on the right side of the window :>
void drawCodePane(SDL_Renderer* renderer, EditorState& state);

// Draw the list of existing templates in the pane on the left side of the window!
void drawTemplatePane(SDL_Renderer* renderer, EditorState& state);
void drawTemplatePaneBlocks(SDL_Renderer* renderer, EditorState& state);

// Draw all Blocks on the canvas + the hover description bar :)
void drawBlocks(SDL_Renderer* renderer, EditorState& state);

// Draw the currently dragged stack on top of sidebars!
void drawDraggedStack(SDL_Renderer* renderer, EditorState& state);

// Find a BlockTemplate by its string ID (returns nullptr if missing)
const BlockTemplate* findTemplateById(const EditorState& state, const std::string& templateId);

// Create a new Block from a predefined template at world position (x, y) and return its ID
int spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y);

// Update a spawned Block's argument pills + Rebuild its combined C++ label
void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments);

// Move an entire connected stack to the top of the draw order
void bringStackToFront(EditorState& state, int rootId);

// Snap all connected Blocks to their parents/neighbors and resize Container innerHeight
void layoutAllBlocks(EditorState& state);

// Process one SDL event; returns false when the user requests to quit :p
bool handleEvent(const SDL_Event& event, EditorState& state);

// Free cached objects & stop background threads cleanly before shutting down SDL_ttf
void cleanupEditor(EditorState& state);

// Recalculate sidebar/divider/button rectangles after window resize or divider drag
void syncUI(EditorState& state);

// Update & Draw the auto-download popup plaque
void updateSetupPlaque(EditorState& state);
void drawSetupPlaque(SDL_Renderer* renderer, EditorState& state);

#pragma endregion