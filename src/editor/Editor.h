// Editor.h : Central data types shared across all CuteeBlocks editor modules.
#pragma once

#include "BlockCanvasRenderer.h"
#include "Compiler.h"
#include "CuteeUtils.h"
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

// Stores one spawned Block's position, text, editable pills, and tree connections
struct Block
{
    SDL_FRect rect{};
    SDL_Color color{};
    std::string label;      // Combined C++ line (synced for Code Pane & Compiler)
    std::string info;
    std::string docUrl;
    std::string templateId; // e.g. "raylib.draw_circle"
    std::string packId;     // e.g. "raylib" (tracks required #includes & linker libs)
    int id = 0;
    bool selected = false;
    bool isEntry = false;
    bool emitsCode = true;

    // --- Editable arguments & cached text layout ---
    std::string codeFormat;                    // Format string with "{}" slots, e.g. "DrawCircle({}, {}, {}, {});"
    std::vector<std::string> arguments;        // Current text inside each "{}" slot
    std::vector<std::string> staticParts;      // Fixed text pieces around "{}" (always arguments.size() + 1)
    std::vector<float> staticLocalX;           // X offset for each static text piece (at zoom = 1.0)
    std::vector<SDL_FRect> argumentLocalRects; // Pill hitboxes relative to block top-left (at zoom = 1.0)
    bool partsNeedToUpdate = true;             // Set true whenever arguments change so widths get re-measured

    // --- Tree / Snapping links (-1 means nothing connected) ---
    // link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree
    BlockKind kind = BlockKind::Statement;
    int nextId = -1;            // Block snapped directly below
    int prevId = -1;            // Block directly above in the same stack
    int parentId = -1;          // Parent Container block ID when inside its {...}
    int firstChildId = -1;      // Container only: top block inside {...}
    float innerHeight = 40.0f;  // Inner gap height for Container blocks
};

// Cached C++ source & line-to-block mapping (only rebuilt when blocks actually change)
struct GeneratedCodeCache
{
    bool needToUpdate = true;
    std::vector<std::string> displayLines; // Every line shown in the Code Pane (1:1 with main.cpp)
    std::vector<int> lineBlockIds;         // Matching Block ID for each line (-1 for boilerplate lines)
    std::string fullSource;                // Ready-to-compile C++ file text
};

#pragma endregion

#pragma region Editor State

// Holds all live IDE state in one struct so it can be passed cleanly to every UI module
struct EditorState
{
    // --- Blocks storage, draw order & loaded JSON packs ---
    std::unordered_map<int, Block> blocks; // O(1) lookup by block ID
    std::vector<int> zOrder;               // Draw order back-to-front (last element draws on top)
    std::vector<BlockPack> packs;
    std::vector<BlockTemplate> blockTemplates;
    GeneratedCodeCache codeCache;
    int nextId = 0;

    // --- Canvas mouse & dragging state ---
    int draggedId = -1;
    int hoveredId = -1;
    int selectedIdLast = -1;
    int pendingDragId = -1;         // Clicked block waiting to see if mouse moves >= 5px
    bool pendingDragSingle = false; // True when double-click-holding to extract just 1 block
    int pendingTemplateIndex = -1;  // Template dragged from the left sidebar
    ImVec2 pressMousePos{};
    ImVec2 grabOffset{};            // World-space offset from block top-left corner to cursor
    ImVec2 canvasOrigin{};          // Top-left screen pixel of the Canvas area (below header)
    ImVec2 canvasSize{};
    ImVec4 templatePaneRect{};      // Screen rect (x0, y0, x1, y1) for drop-to-delete
    bool draggingOverDeleteZone = false;

    // --- Inline pill editing & floating mouse inputs ---
    int editingBlockId = -1;
    int editingArgumentIndex = -1;
    bool editingJustStarted = false;
    FieldPopupState fieldPopup;
    bool mouseInputsEnabled = true; // Floating calculator/keyboard toggle for mouse-only editing :3

    // --- Camera & zoom ---
    float camX = 0.0f;
    float camY = 0.0f;
    float zoom = 1.0f;
    bool panning = false;
    float templateScale = 1.0f;  // Ctrl+Scroll scaling on Block Templates sidebar
    float codeFontSize = 18.0f; // Ctrl+Scroll scaling on C++ Code Editor

    // --- Sidebar search & pack filter ---
    std::string templateSearch;
    std::string activePackFilter; // Empty string = show all packs

    // --- Docking layout & embedded fonts ---
    bool resetLayoutRequested = true;
    ImFont* uiFont = nullptr; // Fredoka (UI headers, buttons, status bar)
    ImFont* blockFont = nullptr; // Nunito (Blocks & editable pills)
    ImFont* codeFont = nullptr; // JetBrainsMono (C++ Code Editor)

    // --- Syntax-highlighted C++ Code Editor (ImGuiColorTextEdit) ---
    TextEditor codeEditor;
    bool codeEditorInitialized = false;
    int syncCodeScrollToBlockId = -1;
    size_t lastSyncedCodeLine = size_t(-1);

    // --- GPU SDF block shader renderer ---
    BlockCanvasRenderer canvasRenderer;

    // Why std::deque instead of std::vector:
    // ImGui::GetDrawList()->AddCallback stores raw pointers to these items until ImGui::Render() finishes.
    // std::vector moves existing elements to new memory when growing (breaking pointers and crashing);
    // std::deque guarantees existing pointers remain valid on push_back.
    std::deque<SdfDrawCallbackData> frameDrawCallbacks;

    // --- Compiler / build status ---
    std::string buildStatusText;
    bool buildStatusError = false;
    Uint64 buildStatusTimestamp = 0; // Used to auto-hide success text after 5 seconds
    SDL_Process* runningGameProcess = nullptr;

    // --- Missing toolchain auto-download popup ---
    SetupDownloadState setupDownload;
};

#pragma endregion