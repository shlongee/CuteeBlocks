// Editor.h : Central data types shared across all CuteeBlocks editor modules
#pragma once

#include "BlockCanvasRenderer.h"
#include "Compiler.h"
#include "CuteeUtils.h"
#include "CuteeTheme.h"
#include "Localization.h"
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
#include <unordered_set>
#include <vector>

#pragma region Data Types

// One argument slot inside a Block header or Container branch: holds either a literal OR a nested Reporter Block
struct ArgSlot
{
    std::string literal;                    // Current text when no reporter is nested inside
    std::string shadowLiteral;              // Fallback literal restored when a nested reporter is pulled out
    int reporterBlockId = -1;               // -1 = using literal; >= 0 = nested BlockKind::Reporter ID
    ValueType expectedType = ValueType::Any;
    NumericKind numericKind = NumericKind::None;
    std::string expectedTypeName;
    bool acceptsReporter = true;
};

enum class BranchKind
{
    Main,
    ElseIf,
    Else,
    Case,
    Default
};

// One mouth inside a Container block (normal Containers have 1 Main branch; mutator if/switch have multiple!)
struct BlockBranch
{
    BranchKind kind = BranchKind::Main;
    std::string codeFormat;
    std::string easyFormat;
    std::string cppFormat;
    std::string blockOpen = " {";
    std::string blockClose = "}";

    std::vector<ArgSlot> slots;
    std::vector<std::string> staticParts;
    std::vector<float> staticLocalX;
    std::vector<SDL_FRect> slotLocalRects;

    float headerHeight = 0.0f;  // 0 for Main branch (uses Block's own header); >0 for ElseIf/Else/Case dividers
    float localOffsetY = 0.0f;  // Mouth Y offset from Block top
    int firstChildId = -1;
    float innerHeight = 40.0f;
    bool isInline = false;      // True when this branch holds 0..1 Statement/Cap on the right!
    float barWidth = 0.0f;      // Computed width of this branch's own header/divider bar
};

enum class ContainerViewMode
{
    Expanded, // Normal C-shaped / E-shaped container
    Folded,   // Folder-collapsed: hides inner blocks, C++ stays identical!
    Inline    // Single-line mode (Part B): 0..1 block connected on the right
};

// Stores one spawned Block's position, text, editable slots, and tree connections
struct Block
{
    SDL_FRect rect{};
    SDL_Color color{};
    std::string label;      // Rendered display text summary
    std::string info;
    std::string docUrl;
    std::string templateId;
    std::string packId;
    int id = 0;
    int tabId = 0;
    bool selected = false;
    bool isEntry = false;
    bool isTopLevel = false;
    bool isFunction = false;
    int topLevelPriority = 20;
    bool emitsCode = true;
    std::string blockOpen = " {";
    std::string blockClose = "}";

    // --- Editable slots & cached text layout ---
    std::string codeFormat;
    std::string easyFormat;
    std::string cppFormat;
    std::vector<std::string> cppHeaderLines;
    std::vector<std::string> cppFooterLines;

    std::vector<ArgSlot> slots;
    std::vector<std::string> staticParts;
    std::vector<float> staticLocalX;
    std::vector<SDL_FRect> slotLocalRects;
    float headerHeight = 44.0f;
    bool partsNeedToUpdate = true;

    // --- Type & mutator metadata ---
    ValueType returnType = ValueType::Any;
    NumericKind returnNumericKind = NumericKind::None;
    std::string returnTypeName;
    bool needsParentheses = false;
    std::string mutatorKind = "none";
    ContainerViewMode viewMode = ContainerViewMode::Expanded;
    std::string warningText;

    // --- Tree / Snapping links (-1 means nothing connected) ---
    BlockKind kind = BlockKind::Statement;
    int nextId = -1;
    int prevId = -1;
    int parentId = -1;
    int parentBranchIndex = 0;  // Which branch inside parentId owns this child
    int parentSlotIndex = -1;   // >= 0 when this Reporter is snapped inside parent's ArgSlot
    std::vector<BlockBranch> branches;
};

struct CopiedBranch
{
    BranchKind kind = BranchKind::Main;
    std::string codeFormat;
    std::string easyFormat;
    std::string cppFormat;
    std::string blockOpen = " {";
    std::string blockClose = "}";
    std::vector<ArgSlot> slots;
    int firstChildIdx = -1;
    bool isInline = false;
};

struct CopiedBlock
{
    std::string templateId;
    std::vector<ArgSlot> slots;
    std::vector<CopiedBranch> branches;
    float offsetX = 0.0f;
    float offsetY = 0.0f;

    int nextIdx = -1;
    int prevIdx = -1;
    int parentIdx = -1;
    int parentBranchIndex = 0;
    int parentSlotIndex = -1;
    ContainerViewMode viewMode = ContainerViewMode::Expanded;
};

struct BlockClipboard
{
    std::vector<CopiedBlock> items;
    bool empty() const { return items.empty(); }
};

struct ScriptTab
{
    int id = 0;
    std::string name = "Main";
    float camX = 0.0f;
    float camY = 0.0f;
    float zoom = 1.0f;
};

enum class ActiveTextTarget
{
    None,
    BlockPill,
    TemplateSearch,
    TabRename
};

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

struct DraggedStackRoot
{
    int rootId = -1;
    ImVec2 grabOffset{};
};

struct GeneratedCodeCache
{
    bool needToUpdate = true;
    std::vector<std::string> displayLines;
    std::vector<int> lineBlockIds;
    std::string fullSource;
};

#pragma endregion

#pragma region Editor State

enum class MutatorAction
{
    AddElseIf,
    AddElse,
    AddCase,
    AddDefault,
    MoveBranchUp,
    MoveBranchDown,
    ToggleFold,
    ToggleInline,
    RemoveBranch
};

struct MutatorHitRect
{
    SDL_FRect screenRect{};
    int blockId = -1;
    int branchIndex = -1;
    MutatorAction action = MutatorAction::AddElseIf;
};

struct DynamicSymbolItem
{
    std::string name;
    std::string displayLabel;
    std::string templateId; // "builtin.var_get", "cpp.call_func", etc.
    std::vector<std::string> arguments;
    BlockKind kind = BlockKind::Reporter;
    ValueType returnType = ValueType::Any;
    NumericKind numericKind = NumericKind::None;
    std::string typeName;
    SDL_Color color{};
    std::string info;
};

struct SlotSnapTarget
{
    bool valid = false;
    int targetBlockId = -1;
    int branchIndex = 0; // 0 = Block::slots, >0 = Block::branches[branchIndex].slots
    int slotIndex = -1;
    SDL_FRect worldRect{};
    ValueType expectedType = ValueType::Any;
    float bestScore = 999999.0f;
};

struct SavedThemeEntry
{
    std::string name;        // Filename without .json, e.g. "Ocean Sunset"
    std::string filePath;    // Full path inside Themes/
    ThemePreset basePreset = ThemePreset::TwilightDark;
    CuteeColors colors{};
};

// Holds all live IDE state in one struct so it can be passed cleanly to every UI module
struct EditorState
{
    // --- Blocks storage, draw order & loaded JSON packs ---
    std::unordered_map<int, Block> blocks; // O(1) lookup by block ID
    std::vector<int> zOrder;               // Draw order back-to-front (last element draws on top)
    std::vector<BlockPack> packs;
    std::vector<BlockTemplate> blockTemplates;
    GeneratedCodeCache codeCache;
    bool codeTextJustUpdated = false;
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
    int pendingSymbolIndex = -1; // Dynamic symbol dragged from "My Variables & Functions"
    std::vector<MutatorHitRect> mutatorHitRects;
    std::vector<DynamicSymbolItem> dynamicSymbols;
    std::unordered_map<std::string, SDL_Color> colorVarSwatches; // Live preview swatches for Color variables
    bool dynamicSymbolsDirty = true;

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
    int editingBranchIndex = -1;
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
    std::unordered_map<std::string, float> templateScrollPositions;
    std::unordered_map<std::string, bool>  templateFolderOpenState;

    std::vector<OutdatedPackInfo> outdatedPacks;
    bool packUpdateModalOpen = false;
    std::vector<std::string> missingTemplateIds;
    bool missingPackModalOpen = false;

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
    std::string buildStatusFullLog;
    std::vector<int> errorBlockIds; // Canvas blocks highlighted red on GCC compile error
    bool detailsModalOpen = false;
    bool detailsModalIsError = false;
    std::string detailsModalTitle;
    std::string detailsModalBody;
    std::string detailsModalCode;
    std::string detailsModalDocUrl;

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
    EditorMode editorMode = EditorMode::Real;
    bool hideFloatSuffix = false; // Auto-enabled in Easy Mode; freely toggleable in Real Mode!
    std::vector<LanguagePack> languages;
    std::string languageId = "en";
    bool firstLaunchDone = false;
    bool firstLaunchModalOpen = false;

    CuteeThemeState theme;
    std::vector<SavedThemeEntry> savedThemes;
    std::string activeSavedThemePath; // Non-empty when editing a theme loaded from Themes/
    bool activeSavedThemeModified = false;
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

    bool borderlessWindow = false;
    float dragZoneLeftX = 0.0f;
    float dragZoneRightX = 0.0f;
    float dragZoneHeight = 0.0f;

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