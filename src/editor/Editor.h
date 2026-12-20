// Editor.h : Central data types shared across all CuteeBlocks editor modules
#pragma once

#include "BlockCanvasRenderer.h"
#include "Compiler.h"
#include "CuteeUtils.h"
#include "CuteeTheme.h"
#include "ProjectIO.h"
#include "Tutorial.h"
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
    int tabId = 0;          // Which script tab this block belongs to
    bool selected = false;
    bool isEntry = false;
    bool isTopLevel = false;
    bool isFunction = false;
    int topLevelPriority = 20;
    bool emitsCode = true;
    std::string blockOpen  = " {";
    std::string blockClose = "}";

    // --- Editable arguments & cached text layout ---
    std::string codeFormat;                    // Format string with "{}" slots, e.g. "DrawCircle({}, {}, {}, {});"
    std::string cppFormat;                     // Optional C++ code template (uses codeFormat when empty)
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

// One block snapshot inside the copy/paste clipboard
// Uses vector indices (0, 1, 2...) instead of real Block IDs so pasting creates fresh IDs safely
struct CopiedBlock
{
    std::string templateId;
    std::vector<std::string> arguments;
    float offsetX = 0.0f; // Position relative to the copied group's anchor
    float offsetY = 0.0f;

    int nextIdx = -1;
    int prevIdx = -1;
    int parentIdx = -1;
    int firstChildIdx = -1;
};

struct BlockClipboard
{
    std::vector<CopiedBlock> items;
    bool empty() const { return items.empty(); }
};


// One script tab inside the Canvas (each tab keeps its own camera view)
struct ScriptTab
{
    int id = 0;
    std::string name = "Main";
    float camX = 0.0f;
    float camY = 0.0f;
    float zoom = 1.0f;
};

// Tracks which text target currently owns the unified text caret & floating keyboard
enum class ActiveTextTarget
{
    None,
    BlockPill,
    TemplateSearch
};

// One full-canvas snapshot for Undo / Redo (keeps blocks, draw order, and ID counter 100% in sync)
struct BlockHistoryEntry
{
    std::unordered_map<int, Block> blocks;
    std::vector<int> zOrder;
    std::vector<ScriptTab> tabs;
    int activeTabId = 0;
    int nextId = 0;
    int nextTabId = 1;
    int selectedIdLast = -1;
};

// Tracks one root stack being moved during single or multi-block dragging
struct DraggedStackRoot
{
    int rootId = -1;
    ImVec2 grabOffset{}; // World-space offset from this root's top-left corner to the cursor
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

    // --- Multi-tab scripts ---
    std::vector<ScriptTab> tabs = { { 0, "Main", 0.0f, 0.0f, 1.0f } };
    int activeTabId = 0;
    int nextTabId = 1;
    int renamingTabId = -1;
    std::string tabRenameBuffer;

    // --- Block History (Undo / Redo) ---
    std::vector<BlockHistoryEntry> blockUndoStack;
    std::vector<BlockHistoryEntry> blockRedoStack;
    int maxBlockUndoSteps = 100; // Default block history limit (ready for future Settings)

    bool hasDragUndoSnapshot = false;
    BlockHistoryEntry dragUndoSnapshot;
    bool hasPillUndoSnapshot = false;
    BlockHistoryEntry pillUndoSnapshot;
    std::string pillEditOriginalValue;

    // --- Canvas mouse, multi-drag & marquee selection box ---
    int draggedId = -1;                          // Primary block directly under cursor while dragging
    int draggedSnapBlockId = -1;                 // Block allowed to auto-snap on drop (-1 if none)
    std::vector<DraggedStackRoot> draggedRoots;  // All root stacks moving together in this drag
    int hoveredId = -1;
    int selectedIdLast = -1;

    int pendingDragId = -1;                      // Clicked block waiting to see if mouse moves >= 5px
    bool pendingDragSingle = false;              // True when double-click-holding to separate only selected blocks
    int pendingDeselectId = -1;                  // Shift+click on selected block toggles off if released without drag
    int pendingCollapseSelectId = -1;            // Click on selected block collapses multi-select after double-click window
    double pendingCollapseStartTime = 0.0;
    int pendingTemplateIndex = -1;               // Template dragged from the left sidebar

    bool boxSelectActive = false;
    bool boxSelectAdditive = false;
    ImVec2 boxSelectStartWorld{};
    ImVec2 boxSelectEndWorld{};
    std::vector<int> boxSelectBaseIds;           // Blocks already selected before Shift+Box drag started

    ImVec2 pressMousePos{};
    ImVec2 grabOffset{};            // World-space offset from primary dragged block's top-left corner
    ImVec2 canvasOrigin{};          // Top-left screen pixel of the Canvas area (below header)
    ImVec2 canvasSize{};
    ImVec4 templatePaneRect{};      // Screen rect (x0, y0, x1, y1) for drop-to-delete
    bool draggingOverDeleteZone = false;

    // --- Clipboard & Right-Click Context Menu ---
    BlockClipboard clipboard;
    int contextBlockId = -1;      // Right-clicked block ID (-1 when blank canvas was right-clicked)
    ImVec2 contextWorldPos{};     // World coordinates where user right-clicked (used for Paste Here)

    // --- Inline pill editing & floating mouse inputs ---
    ActiveTextTarget activeTextTarget = ActiveTextTarget::None;
    int editingBlockId = -1;
    int editingArgumentIndex = -1;
    bool editingJustStarted = false;
    FieldPopupState fieldPopup;
    bool mouseInputsEnabled = true; // Floating calculator/keyboard toggle for mouse-only editing :3
    int maxTextUndoSteps = 50;      // Default text undo history limit per pill edit (ready for future Settings)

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
    bool codeEditorFocused = false;
    int syncCodeScrollToBlockId = -1;
    size_t lastSyncedCodeLine = size_t(-1);

    // --- GPU SDF block shader renderer ---
    BlockCanvasRenderer canvasRenderer;

    // Why std::deque instead of std::vector:
    // ImGui::GetDrawList()->AddCallback stores raw pointers to these items until ImGui::Render() finishes
    // std::vector reallocates and moves items when growing (breaking pointers); std::deque keeps pointers valid
    std::deque<SdfDrawCallbackData> frameDrawCallbacks;

    // --- Compiler / build status ---
    std::string buildStatusText;
    bool buildStatusError = false;
    Uint64 buildStatusTimestamp = 0; // Used to auto-hide success text after 5 seconds
    SDL_Process* runningGameProcess = nullptr;

    // --- Missing toolchain auto-download popup ---
    SetupDownloadState setupDownload;

    // --- Main Window, Settings & Custom Theme ---
    SDL_Window* mainWindow = nullptr;
    bool hasSavedWindowPlacement = false;
    int  savedWindowX = 0;
    int  savedWindowY = 0;
    int  savedWindowW = 1280;
    int  savedWindowH = 720;
    bool savedWindowMaximized = true; // First-ever launch starts maximized

    CuteeThemeState theme;
    bool showCanvasGrid = true;
    std::string lastProjectPath;
    bool settingsModalOpen = false;
    bool settingsJustOpened = false;
    bool hasSavedSettingsWindow = false;
    ImVec2 settingsWinPos{};
    ImVec2 settingsWinSize{};
    int    settingsActiveTab = 0;
    float  settingsGeneralScrollY = 0.0f;
    float  settingsColorsScrollY  = 0.0f;
    std::string themeColorSearch;
    enum class PendingThemeDialog { None, Import, Export };
    SDL_Mutex* themeDialogMutex = nullptr;
    PendingThemeDialog pendingThemeAction = PendingThemeDialog::None;
    std::string pendingThemePath;

    // --- Project Save / Load, Welcome Menu & Window Close Guard ---
    std::string currentProjectPath;
    std::string projectDisplayName = "Untitled";
    bool projectDirty = false;
    bool suppressDirtyTracking = false;

    bool welcomeModalOpen = false;
    bool unsavedModalOpen = false;
    bool quitConfirmed = false;
    PendingUnsavedAction pendingConfirmAction = PendingUnsavedAction::None;
    PendingUnsavedAction afterSaveAction = PendingUnsavedAction::None;

    enum class PendingProjectDialog { None, Open, Save, Cancelled };
    SDL_Mutex* projectDialogMutex = nullptr;
    PendingProjectDialog pendingProjectAction = PendingProjectDialog::None;
    std::string pendingProjectPath;

    // --- Onboarding Tutorial ---
    bool tutorialCompleted = false;
    TutorialState tutorial;
};

#pragma endregion