#pragma once

#include "BlockCanvasRenderer.h"
#include "Compiler.h"
#include "Packs.h"
#include "VirtualInputs.h"
#include <SDL3/SDL.h>
#include <TextEditor.h>
#include <deque>
#include <imgui.h>
#include <string>
#include <unordered_map>
#include <vector>

#pragma region Data Types

// Stores a spawned Block's position, label, editable pills, and tree connections in one place
struct Block
{
    SDL_FRect rect{};
    SDL_Color color{};
    std::string label; // Full combined C++ text (synced for Code Pane & Compiler!)
    std::string info;
    std::string docUrl;
    std::string templateId; // e.g. "raylib.draw_circle" (for saving & bidirectional matching!)
    std::string packId;     // e.g. "raylib" (tracks which #includes & linker libs this Block needs)
    int id = 0;
    bool selected = false;
    bool isEntry = false;
    bool emitsCode = true;

    // --- Editable arguments & cached text layout ---
    std::string codeFormat;                    // Template with "{}" slots, e.g. "DrawCircle({}, {}, {}, {});"
    std::vector<std::string> arguments;        // Editable values inside each "{}" slot
    std::vector<std::string> staticParts;      // Cached split static pieces (always arguments.size() + 1)
    std::vector<float> staticLocalX;           // X offset for each static text piece (at zoom = 1.0)
    std::vector<SDL_FRect> argumentLocalRects; // Pill boxes relative to block's top-left corner (at zoom = 1.0)
    bool partsNeedToUpdate = true;             // True when arguments changed and widths need measuring :D

    // --- Tree / Snapping links (-1 means nothing connected) link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree
    BlockKind kind = BlockKind::Statement;
    int nextId = -1;            // Block snapped directly below
    int prevId = -1;            // Block directly above, in the same stack
    int parentId = -1;          // Container block ID when inside its {...} part
    int firstChildId = -1;      // For Container only! Top block inside {...} part 
    float innerHeight = 40.0f;  // Inner gap height for Container blocks
};

// Convert CSS-style 0xRRGGBB hex into ImVec4 / ImU32 (automatically handles ImGui's ABGR byte order!) :D
constexpr ImVec4 hexVec4(Uint32 rgb, float alpha = 1.0f)
{
    return ImVec4(
        ((rgb >> 16) & 0xFF) / 255.0f,
        ((rgb >> 8) & 0xFF) / 255.0f,
        (rgb & 0xFF) / 255.0f,
        alpha
    );
}

constexpr ImU32 hexU32(Uint32 rgb, Uint8 alpha = 0xFF)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}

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
    // --- Existing Blocks Map via O(1) lookup, Z-order stack & JSON Packs ---
    std::unordered_map<int, Block> blocks;
    std::vector<int> zOrder; // Draw order back-to-front 
    std::vector<BlockPack> packs;
    std::vector<BlockTemplate> blockTemplates;
    GeneratedCodeCache codeCache;
    int nextId = 0;

    // --- Canvas Mouse & Dragging ---
    int draggedId = -1;
    int hoveredId = -1;
    int selectedIdLast = -1;
    int pendingDragId  = -1;        // Clicked Block waiting to see if mouse moves >= 5px :)
    bool pendingDragSingle = false; // True when double-click-holding to extract just 1 Block
    int pendingTemplateIndex = -1;  // Template dragged from the left sidebar
    ImVec2 pressMousePos{};
    ImVec2 grabOffset{};            // World-space grab offset from Block's top-left corner
    ImVec2 canvasOrigin{};          // Top-left screen pixel of the Block Canvas window
    ImVec2 canvasSize{};
    ImVec4 templatePaneRect{};      // Screen rect (x0, y0, x1, y1) for drop-to-delete
    bool draggingOverDeleteZone = false;

    // --- Inline Pill Editing (handled cleanly by ImGui::InputText) ---
    int editingBlockId = -1;
    int editingArgumentIndex = -1;
    bool editingJustStarted = false;
    FieldPopupState fieldPopup;
    bool mouseInputsEnabled = true; // Optional floating calculator/keyboard (ON by default for mouse-only coding :3)

    // --- Camera & Zoom ---
    float camX = 0.0f;
    float camY = 0.0f;
    float zoom = 1.0f;
    bool panning = false;
    float templateScale = 1.0f;  // Ctrl+Scroll scaling on Block Templates sidebar!
    float codeFontSize  = 18.0f; // Ctrl+Scroll scaling on C++ Code Editor!

    // --- Sidebar Search & Pack Filter ---
    std::string templateSearch;
    std::string activePackFilter; // Empty string = show all packs

    // --- Docking Layout & Fonts ---
    bool resetLayoutRequested = true;
    ImFont* uiFont 	  = nullptr;    // Fredoka (UI headers, buttons, status bar)
    ImFont* blockFont = nullptr; // Nunito (Blocks & editable pills)
    ImFont* codeFont  = nullptr;  // JetBrainsMono (C++ Code Editor)

    // --- Syntax-Highlighted C++ Code Editor (ImGuiColorTextEdit) ---
    TextEditor codeEditor;
    bool codeEditorInitialized = false;
    int syncCodeScrollToBlockId = -1;
    size_t lastSyncedCodeLine = size_t(-1);

    // --- GPU SDF Block Shader Renderer ---
    BlockCanvasRenderer canvasRenderer;
    // deque guarantees pointers handed to ImDrawList::AddCallback never invalidate on push_back!
    std::deque<SdfDrawCallbackData> frameDrawCallbacks;

 // --- Compiler / Build Status ---
    std::string buildStatusText;
    bool buildStatusError = false;
    Uint64 buildStatusTimestamp = 0; // Used to auto-hide success text after 5 seconds :D
    SDL_Process* runningGameProcess = nullptr;

    // --- Missing Toolchain / Auto-Download Plaque ---
    SetupDownloadState setupDownload;
};

#pragma endregion

#pragma region Public Functions

// Configure the cozy rounded twilight ImGui theme :3
void applyCuteeTheme(float dpiScale);

// Initialize ImGuiColorTextEdit syntax language & palette
void initCodeEditor(EditorState& state);

// Create a new Block from a template at world position (x, y) and return its ID
int spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y);

// Update a spawned Block's argument pills + Rebuild its combined C++ label
void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments);

// Move an entire connected stack to the top of the draw order
void bringStackToFront(EditorState& state, int rootId);

// Snap all connected Blocks to their parents/neighbors and resize Container innerHeight
void layoutAllBlocks(EditorState& state);

// Render the entire CuteeBlocks IDE UI for the current frame!
void renderEditorUI(EditorState& state);

// Poll background toolchain download thread & auto-launch when ready
void updateSetupPlaque(EditorState& state);

// Clean up GL shaders, running processes & worker threads before shutting down OpenGL/SDL
void cleanupEditor(EditorState& state);

#pragma endregion