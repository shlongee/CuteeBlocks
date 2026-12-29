// Editor.h : Central data types and grouped EditorState shared across all CuteeBlocks modules
#pragma once

#include "BlockCanvasRenderer.h"
#include "Compiler.h"
#include "CuteeTheme.h"
#include "CuteeUtils.h"
#include "Keybinds.h"
#include "Localization.h"
#include "Packs.h"
#include "ProjectIO.h"
#include "Tutorial.h"
#include "VirtualInputs.h"
#include <SDL3/SDL.h>
#include <TextEditor.h>
#include <deque>
#include <imgui.h>
#include <string>
#include <unordered_map>
#include <vector>

#pragma region Block & Graph Types

// One editable argument slot inside a Block header or Container branch: holds a literal OR a nested Reporter
struct ArgumentSlot
{
    std::string literal;                    // Current text when no reporter is nested inside
    std::string shadowLiteral;              // Fallback literal restored when a nested reporter is pulled out
    int         reporterBlockId = -1;       // -1 = using literal; >= 0 = nested BlockKind::Reporter ID
    ValueType   expectedType = ValueType::Any;
    NumericKind numericKind = NumericKind::None;
    std::string expectedTypeName;
    bool        acceptsReporter = true;
};

enum class BranchKind
{
    Main,
    ElseIf,
    Else,
    Case,
    Default
};

// One mouth/clause inside a Container block (normal Containers have 1 Main branch; if/switch have multiple)
struct BlockBranch
{
    BranchKind  kind = BranchKind::Main;
    std::string codeFormat;
    std::string easyFormat;
    std::string cppFormat;
    std::string blockOpen = " {";
    std::string blockClose = "}";

    std::vector<ArgumentSlot> slots;
    std::vector<std::string>  staticParts;
    std::vector<float>        staticLocalX;
    std::vector<SDL_FRect>    slotLocalRects;

    float headerHeight = 0.0f;  // 0 for Main branch (uses Block header); >0 for ElseIf/Else/Case bars
    float localOffsetY = 0.0f;  // Mouth Y offset from Block top
    int   firstChildId = -1;
    float innerHeight = 40.0f;
    bool  isInline = false;     // True when this branch holds 0..1 Statement/Cap horizontally on the right
    float barWidth = 0.0f;      // Computed width of this branch's header/divider bar
};

enum class ContainerViewMode
{
    Expanded, // Normal C-shaped / E-shaped container (with per-branch inline support)
    Folded    // Collapsed folder: hides inner blocks visually while generated C++ stays identical
};

// Stores one spawned Block's geometry, text, editable slots, type info, and tree connections
struct Block
{
    SDL_FRect   rect{};
    SDL_Color   color{};
    std::string label;
    std::string info;
    std::string docUrl;
    std::string templateId;
    std::string packId;
    int         id = 0;
    int         tabId = 0;
    bool        selected = false;
    bool        isEntry = false;
    bool        isTopLevel = false;
    bool        isFunction = false;
    int         topLevelPriority = 20;
    bool        emitsCode = true;
    std::string blockOpen = " {";
    std::string blockClose = "}";

    // Editable slots & cached text layout
    std::string              codeFormat;
    std::string              easyFormat;
    std::string              cppFormat;
    std::vector<std::string> cppHeaderLines;
    std::vector<std::string> cppFooterLines;

    std::vector<ArgumentSlot> slots;
    std::vector<std::string>  staticParts;
    std::vector<float>        staticLocalX;
    std::vector<SDL_FRect>    slotLocalRects;
    float                     headerHeight = 44.0f;
    bool                      partsNeedToUpdate = true;

    // Type & mutator metadata
    ValueType         returnType = ValueType::Any;
    NumericKind       returnNumericKind = NumericKind::None;
    std::string       returnTypeName;
    bool              needsParentheses = false;
    std::string       mutatorKind = "none";
    ContainerViewMode viewMode = ContainerViewMode::Expanded;
    std::string       warningText;

    // Unified extendable Math / Logic block state
    bool        mathWrappedParens = false;
    std::string mathFuncWrapper;          // "", "std::abs", "std::sqrt", "std::min", "std::clamp", ...
    bool        logicNegated = false;
    bool        logicWrappedParens = false;
    bool        logicIsComparison = true; // True: [a] [cmp] [b], False: [bool]
    bool        embedAsset = false; // True on Load* blocks to bundle the file inside compiled Game.exe

    // Tree / snapping links (-1 means disconnected).
    // Branch index convention everywhere: -1 = owner Block::slots, 0..N-1 = Block::branches[i]
    BlockKind                kind = BlockKind::Statement;
    int                      nextId = -1;
    int                      prevId = -1;
    int                      parentId = -1;
    int                      parentBranchIndex = -1;
    int                      parentSlotIndex = -1;
    std::vector<BlockBranch> branches;
};

struct CopiedBranch
{
    BranchKind                kind = BranchKind::Main;
    std::string               codeFormat;
    std::string               easyFormat;
    std::string               cppFormat;
    std::string               blockOpen = " {";
    std::string               blockClose = "}";
    std::vector<ArgumentSlot> slots;
    int                       firstChildIndex = -1;
    bool                      isInline = false;
};

struct CopiedBlock
{
    std::string               templateId;
    std::string               info;
    ValueType                 returnType = ValueType::Any;
    NumericKind               returnNumericKind = NumericKind::None;
    std::string               returnTypeName;
    std::vector<ArgumentSlot> slots;
    std::vector<CopiedBranch> branches;
    float                     offsetX = 0.0f;
    float                     offsetY = 0.0f;

    int               nextIndex = -1;
    int               prevIndex = -1;
    int               parentIndex = -1;
    int               parentBranchIndex = -1;
    int               parentSlotIndex = -1;
    ContainerViewMode viewMode = ContainerViewMode::Expanded;
};

struct BlockClipboard
{
    std::vector<CopiedBlock> items;
    bool empty() const { return items.empty(); }
};

struct ScriptTab
{
    int         id = 0;
    std::string name = "Main";
    float       cameraX = 0.0f;
    float       cameraY = 0.0f;
    float       zoom = 1.0f;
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
    std::vector<int>               zOrder;
    std::vector<ScriptTab>         tabs;
    int                            activeTabId = 0;
    int                            nextBlockId = 0;
    int                            nextTabId = 1;
    int                            lastSelectedBlockId = -1;
};

struct DraggedStackRoot
{
    int    rootId = -1;
    ImVec2 grabOffset{};
};

struct CodeLineBox
{
    std::size_t startCol = 0; // Zero-based UTF-8 codepoint index on the line
    std::size_t endCol   = 0;
    SDL_Color   rawColor{};
    int         depth = 0;          // 0 = outermost block box, higher = nested inside
    int         shape = 0;          // 0=Block, 1=Capsule, 2=Hexagon, 3=StringBox, 4=ColorBox, 5=Octagon
    bool        isPill = false;     // True -> dark pillBg behind argument literal
    bool        flushVertical = false; // True on container header/branch/footer so spine connects cleanly
};

struct CodeSpineBar
{
    std::size_t col = 0;
    SDL_Color   rawColor{};
};

struct GeneratedCodeCache
{
    bool                                    needToUpdate = true;
    std::vector<std::string>                displayLines;
    std::vector<EmbeddedAssetSpec>          embeddedAssets;
    std::vector<int>                        lineBlockIds;
    std::vector<std::vector<CodeLineBox>>   lineBoxes;
    std::vector<std::vector<CodeSpineBar>>  lineSpines;
    std::string                             fullSource;
};

enum class MutatorAction
{
    AddElseIf,
    AddElse,
    AddCase,
    AddDefault,
    MoveBranchUp,
    MoveBranchDown,
    ToggleEmbedAsset,
    ToggleFold,
    ToggleInline,
    RemoveBranch,
    MathAddTerm,
    MathRemoveTerm,
    MathToggleParens,
    MathOpenFuncMenu,
    MathPlaceOpen,
    MathPlaceClose,
    MathPlaceAt,
    MathWrapOperand,
    LogicAddAnd,
    LogicAddOr,
    LogicRemoveTerm,
    LogicToggleNot,
    LogicToggleParens,
    LogicToggleCompare,
    InsertLogicBlock
};

struct MutatorHitRect
{
    SDL_FRect     screenRect{};
    int           blockId = -1;
    int           branchIndex = -1;
    MutatorAction action = MutatorAction::AddElseIf;
};

struct DynamicSymbolItem
{
    std::string              name;
    std::string              displayLabel;
    std::string              templateId;
    std::vector<std::string> arguments;
    BlockKind                kind = BlockKind::Reporter;
    ValueType                returnType = ValueType::Any;
    NumericKind              numericKind = NumericKind::None;
    std::string              typeName;
    SDL_Color                color{};
    std::string              info;
};

struct SlotSnapTarget
{
    bool      valid = false;
    int       targetBlockId = -1;
    int       branchIndex = -1; // -1 = targetBlock.slots, 0..N-1 = targetBlock.branches[branchIndex].slots
    int       slotIndex = -1;
    SDL_FRect worldRect{};
    ValueType expectedType = ValueType::Any;
    float     bestScore = 999999.0f;
};

struct SavedThemeEntry
{
    std::string name;
    std::string filePath;
    ThemePreset basePreset = ThemePreset::TwilightDark;
    bool        baseIsLight = false;
    CuteeColors colors{};
};

#pragma endregion

#pragma region Grouped Editor Sub-States

struct HistoryState
{
    std::vector<BlockHistoryEntry> undoStack;
    std::vector<BlockHistoryEntry> redoStack;
    int                            maxBlockUndoSteps = 100;

    bool              hasDragSnapshot = false;
    BlockHistoryEntry dragSnapshot;
    bool              hasPillSnapshot = false;
    BlockHistoryEntry pillSnapshot;
    std::string       pillEditOriginalValue;
};

struct InteractionState
{
    int                           draggedBlockId = -1;
    int                           draggedSnapBlockId = -1;
    std::vector<DraggedStackRoot> draggedRoots;
    int                           hoveredBlockId = -1;
    int                           lastSelectedBlockId = -1;

    int    pendingDragBlockId = -1;
    bool   pendingDragSingleOnly = false;
    int    pendingDeselectBlockId = -1;
    int    pendingCollapseSelectBlockId = -1;
    double pendingCollapseStartTime = 0.0;
    int    pendingClickSyncBlockId = -1;
    int    pendingTemplateIndex = -1;
    int    pendingSymbolIndex = -1;

    std::vector<MutatorHitRect>                 mutatorHitRects;
    std::vector<DynamicSymbolItem>              dynamicSymbols;
    std::unordered_map<std::string, SDL_Color>  colorVariableSwatches;
    bool                                        dynamicSymbolsDirty = true;
    bool                                        selectionDirty = false;

    bool             boxSelectActive = false;
    bool             boxSelectAdditive = false;
    ImVec2           boxSelectStartWorld{};
    ImVec2           boxSelectEndWorld{};
    std::vector<int> boxSelectBaseIds;

    ImVec2 pressMousePosition{};
    ImVec2 grabOffset{};
    ImVec2 canvasOrigin{};
    ImVec2 canvasSize{};
    ImVec4 templatePaneRect{};
    bool   draggingOverDeleteZone = false;

    BlockClipboard clipboard;
    int            contextBlockId = -1;
    int            mathFuncMenuBlockId = -1;
    int            mathPlaceBlockId = -1;
    int            mathPlaceMode = 0; // 0=none, 1=placing `(`, 2=placing `)`, 3=wrapping operand with `mathPlaceFunc`
    std::string    mathPlaceFunc;
    ImVec2         contextWorldPosition{};
};

struct TextEditState
{
    ActiveTextTarget activeTarget = ActiveTextTarget::None;
    int              editingBlockId = -1;
    int              editingArgumentIndex = -1;
    int              editingBranchIndex = -1;
    bool             editingJustStarted = false;
    FieldPopupState  fieldPopup;
    FieldPopupState  idleSearchReadout;
    bool             mouseInputsEnabled = true;
    int              maxTextUndoSteps = 50;
};

struct CameraNavEntry
{
    int   tabId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float zoom = 1.0f;
};

struct CameraState
{
    float x = 0.0f;
    float y = 0.0f;
    float zoom = 1.0f;
    bool  panning = false;

    std::vector<CameraNavEntry> navBackStack;
    std::vector<CameraNavEntry> navForwardStack;
    CameraNavEntry              lastStableView{};
    bool                        hasLastStableView = false;
    bool                        suppressNavPush = false;
    bool                        pendingNavCommit = false;
    double                      lastMoveTime = 0.0;
};

struct TabBarUiState
{
    int    previousActiveTabId = -1;
    bool   renameJustStarted = false;
    int    contextTabId = -1;
    int    dragHoverTabId = -1;
    double dragHoverStartTime = 0.0;
};

struct SidebarState
{
    int                                    activeLeftTab = 0; // 0 = Blocks, 1 = Data
    int                                    dataFilter = 0;    // 0=All, 1=Vars, 2=Colors, 3=Lists, 4=Structs, 5=Enums, 6=Funcs
    std::string                            dataSearch;
    std::unordered_map<int, bool>          dataOpenState;
    int                                    dataDragBlockId = -1;
    int                                    dataDragPriority = 0;
    bool                                   dataDragMoved = false;
    bool                                   dataDragHasSnapshot = false;
    BlockHistoryEntry                      dataDragSnapshot;
    std::string                            templateSearch;
    std::string                            activePackFilter;
    float                                  templateScale = 1.0f;
    float                                  packScrollX = 0.0f;
    float                                  lastMaxPackScrollX = 0.0f;
    std::string                            previousViewKey;
    int                                    restoreScrollFrames = 0;
    std::unordered_map<std::string, float> templateScrollPositions;
    std::unordered_map<std::string, bool>  templateFolderOpenState;
};

struct CodePaneState
{
    TextEditor  editor;
    bool        initialized = false;
    bool        focused = false;
    bool        editMode = false;          // false = Block-shaped view, true = Live editable C++
    bool        autoSync = true;           // Sync edits automatically after short pause
    bool        syncPending = false;       // True while user has unsynced typing in Edit C++
    double      lastEditTime = 0.0;
    std::string lastEditedText;
    std::string syncStatus;                // Short status badge ("Synced", "Waiting for '}'...", etc.)
    bool        syncHasError = false;
    float       fontSize = 18.0f;
    TextEditor::CodeBgStyle bgStyle;
    int         syncScrollToBlockId = -1;
    std::size_t lastSyncedLine = std::size_t(-1);
    float       savedScrollX = 0.0f;
    float       savedScrollY = 0.0f;
    int         restoreScrollFrames = 0;
    int         suppressFocusFrames = 0;
};

struct StatusState
{
    std::string      text;
    std::string      fullLog;
    bool             isError = false;
    Uint64           timestamp = 0;
    SDL_Process*     runningGameProcess = nullptr;
    std::vector<int> errorBlockIds;
};

struct SettingsState
{
    bool                      loaded = false;
    EditorMode                editorMode = EditorMode::Real;
    bool                      hideFloatSuffix = false;
    bool                      showCanvasGrid = true;
    std::vector<LanguagePack> languages;
    std::string               languageId = "en";
    bool                      firstLaunchDone = false;
    bool                      tutorialCompleted = false;
    std::string               lastProjectPath;
    std::vector<std::string>  ignoredUpdateFiles;

    bool        hasSavedWindow = false;
    ImVec2      windowPosition{};
    ImVec2      windowSize{};
    int         activeTab = 0;
    float       generalScrollY = 0.0f;
    float       colorsScrollY = 0.0f;
    float       codeStyleScrollY = 0.0f;
    int         restoreGeneralScrollFrames = 0;
    int         restoreColorsScrollFrames = 0;
    int         previousPopupStackSize = 0;
    bool        justOpened = false;
    std::string themeColorSearch;
};

struct WindowState
{
    SDL_Window* mainWindow = nullptr;
    bool        hasSavedPlacement = false;
    int         savedX = 0;
    int         savedY = 0;
    int         savedWidth = 1280;
    int         savedHeight = 720;
    bool        savedMaximized = true;
    bool        borderlessWindow = false;
    bool        previousBorderless = false;
    float       dragZoneLeftX = 0.0f;
    float       dragZoneRightX = 0.0f;
    float       dragZoneHeight = 0.0f;
};

struct ProjectState
{
    std::string          currentPath;
    std::string          displayName = "Untitled";
    bool                 dirty = false;
    bool                 suppressDirtyTracking = false;
    bool                 quitConfirmed = false;
    PendingUnsavedAction pendingConfirmAction = PendingUnsavedAction::None;
    PendingUnsavedAction afterSaveAction = PendingUnsavedAction::None;

    enum class PendingDialogAction { None, Open, Save, Cancelled };
    SDL_Mutex*          dialogMutex = nullptr;
    PendingDialogAction pendingDialogAction = PendingDialogAction::None;
    std::string         pendingDialogPath;
};

struct ModalState
{
    bool firstLaunchOpen = false;
    bool welcomeOpen = false;
    bool unsavedOpen = false;
    bool settingsOpen = false;
    bool packUpdateOpen = false;
    bool missingPackOpen = false;
    bool detailsOpen = false;

    bool        detailsIsError = false;
    std::string detailsTitle;
    std::string detailsBody;
    std::string detailsCode;
    std::string detailsDocUrl;

    std::vector<OutdatedPackInfo>     outdatedPacks;
    std::vector<OutdatedLanguageInfo> outdatedLanguages;
    std::vector<std::string>          missingTemplateIds;
    bool                              packUpdateDontAskAgain = false;

    bool        askStorageChoice = false;
    int         storageChoiceMode = 0; // 0 = OS App Folder, 1 = Portable (next to .exe), 2 = Custom Folder
    std::string customStoragePath;
    SDL_Mutex*  storageDialogMutex = nullptr;
    bool        hasPendingStoragePath = false;
    std::string pendingStoragePath;

    bool packsBrowserOpen = false;
    bool renameSymbolOpen = false;
    int  renameTargetBlockId = -1;
    std::string renameOldName;
    std::string renameNewName;
};

#pragma endregion

#pragma region Top-Level Editor State

struct EditorState
{
    // Core block graph, packs, and live C++ cache
    std::unordered_map<int, Block> blocks;
    std::vector<int>               zOrder;
    std::vector<BlockPack>         packs;
    std::vector<BlockTemplate>     blockTemplates;
    GeneratedCodeCache             codeCache;
    bool                           codeTextJustUpdated = false;
    int                            nextBlockId = 0;

    // Multi-tab script workspace
    std::vector<ScriptTab> tabs = { { 0, "Main", 0.0f, 0.0f, 1.0f } };
    int                    activeTabId = 0;
    int                    nextTabId = 1;
    int                    renamingTabId = -1;
    std::string            tabRenameBuffer;

    // Grouped editor subsystems
    HistoryState     history;
    InteractionState interaction;
    TextEditState    textEdit;
    CameraState      camera;
    TabBarUiState    tabBar;
    SidebarState     sidebar;
    CodePaneState    codePane;
    StatusState      status;
    SettingsState    settings;
    WindowState      window;
    ProjectState     project;
    ModalState       modals;
    KeybindState     keybinds;

    // Theme library & native theme dialogs
    CuteeThemeState              theme;
    std::vector<SavedThemeEntry> savedThemes;
    std::string                  activeSavedThemePath;
    bool                         activeSavedThemeModified = false;
    enum class PendingThemeDialogAction { None, Import, Export };
    SDL_Mutex*               themeDialogMutex = nullptr;
    PendingThemeDialogAction pendingThemeDialogAction = PendingThemeDialogAction::None;
    std::string              pendingThemeDialogPath;

    // Docking layout & embedded fonts
    bool    resetLayoutRequested = true;
    ImFont* uiFont = nullptr;    // Rubik-Medium (UI headers, buttons, status bar)
    ImFont* blockFont = nullptr; // Nunito-SemiBold (blocks & editable pills)
    ImFont* codeFont = nullptr;  // JetBrainsMono (C++ code editor)

    // GPU SDF block shader renderer.
    // std::deque guarantees pointers passed to ImGui::GetDrawList()->AddCallback stay valid when growing
    BlockCanvasRenderer             canvasRenderer;
    std::deque<SdfDrawCallbackData> frameDrawCallbacks;

    // Missing toolchain download worker & onboarding tutorial
    SetupDownloadState setupDownload;
    TutorialState      tutorial;
};

#pragma endregion