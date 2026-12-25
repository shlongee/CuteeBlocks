// BlockTree.h : Block dimensions, tree traversal, snapping, mutators, symbols, warnings, tabs, copy/paste, and Undo/Redo
// link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree
#pragma once

#include "Editor.h"
#include <imgui.h>
#include <string>
#include <vector>

#pragma region Block Geometry Constants

inline constexpr float BLOCK_HEIGHT = 44.0f;
inline constexpr float HAT_HEIGHT = 48.0f;
inline constexpr float REPORTER_HEIGHT = 30.0f;
inline constexpr float BLOCK_CORNER_RADIUS = 6.0f;
inline constexpr float CONTAINER_HEADER_H = 44.0f;
inline constexpr float CONTAINER_SPINE_W = 24.0f;
inline constexpr float CONTAINER_FOOTER_H = 22.0f;
inline constexpr float CONTAINER_MUTATOR_FOOTER_H = 34.0f; // Matches branch bar height for [+ else if] / [+ case] buttons
inline constexpr float CONTAINER_MIN_INNER_H = 40.0f;

inline float getContainerFooterHeight(const Block& b)
{
    if (b.viewMode == ContainerViewMode::Folded)
        return 0.0f;
    if (b.selected && (b.mutatorKind == "if" || b.mutatorKind == "switch"))
        return CONTAINER_MUTATOR_FOOTER_H;
    if (b.mutatorKind == "switch" && b.branches.empty())
        return 0.0f;
    for (const BlockBranch& br : b.branches)
    {
        if (!br.isInline)
            return CONTAINER_FOOTER_H;
    }
    return 0.0f; // All branches inline & unselected -> sleek flush bottom!
}

#pragma endregion

#pragma region Data Types

struct SnapTarget
{
    bool valid = false;
    int targetId = -1;
    bool insideContainer = false;
    bool inlineRight = false;
    int branchIndex = 0;
    float previewX = 0.0f;
    float previewY = 0.0f;
    float previewW = 160.0f;
    float bestDist = 999999.0f;
};

#pragma endregion

#pragma region Lookup & Helpers

float getBlockHeaderHeight(BlockKind kind);

Block* findBlock(EditorState& state, int id);
const Block* findBlock(const EditorState& state, int id);

const FieldSpec* getBlockFieldSpec(const EditorState& state, const Block& b, int argIndex);
const std::string& getBlockDisplayFormat(const EditorState& state, const Block& b);
const std::string& getActiveTemplateFormat(const EditorState& state, const BlockTemplate& tmplt);
const std::string& getActiveBlockInfo(const EditorState& state, const Block& b);
const std::string& getActiveTemplateInfo(const EditorState& state, const BlockTemplate& tmplt);
const std::string& getBranchDisplayFormat(const EditorState& state, const BlockBranch& br);
std::string getSlotPreviewText(const EditorState& state, const Block& b, int slotIndex);
std::vector<std::string> collectSlotTexts(const EditorState& state, const std::vector<ArgSlot>& slots);
// Resolves a swatch color from Color{ r, g, b, a }, a preset (MAGENTA), or a declared Color variable (waterTop)
bool tryResolvePillColorSwatch(const EditorState& state, const FieldSpec* field, const std::string& text, SDL_Color& outSwatch);
std::vector<ArgSlot>* getEditableSlotVector(EditorState& state, int blockId, int branchIndex);
const std::vector<ArgSlot>* getEditableSlotVector(const EditorState& state, int blockId, int branchIndex);
void refreshAllBlocksForMode(EditorState& state);
void markBlockAndAncestorsDirty(EditorState& state, int blockId);
void markCodeNeedToUpdate(EditorState& state);

// Formats numeric literals cleanly per mode (hides trailing 'f' in Easy Mode, shows 'f' in Real Mode!)
std::string formatSlotLiteralForDisplay(const EditorState& state, const ArgSlot& slot);
// Normalizes trailing 'f' on commit: adds 'f' for float decimals, removes 'f' for double/int
void normalizeNumericSlotOnCommit(ArgSlot& slot);
// Trims accidental spaces on non-text slots & applies smart float 'f' (including sibling operand inference!)
void normalizeSlotOnCommit(EditorState& state, Block& b, int branchIndex, int slotIndex);

#pragma endregion

#pragma region Tree Queries, Hit Testing & Socket Snapping

bool isInSubtree(const EditorState& state, int rootId, int searchId);
bool isBlockBeingDragged(const EditorState& state, int blockId);
int findRootId(const EditorState& state, int blockId);
int findLowestInChainId(const EditorState& state, int blockId);
bool hitTestBlock(const Block& b, ImVec2 worldPos);
bool hitTestBlockBox(const Block& b, const SDL_FRect& worldBox);
int findTopBlockAt(const EditorState& state, ImVec2 worldPos);
SnapTarget findSnapTarget(const EditorState& state, int draggedId);
bool isBlockHiddenByFoldedAncestor(const EditorState& state, int blockId);
int countBlocksInContainer(const EditorState& state, const Block& b);
bool canBranchUseInlineMode(const EditorState& state, const Block& b, int branchIndex);
bool canContainerUseInlineMode(const EditorState& state, const Block& b);
bool isBlockAttachedInline(const EditorState& state, const Block& b);

// Reporter socket snapping & type compatibility checks
bool canReporterSnapIntoSlot(const EditorState& state, const Block& targetBlock, int branchIndex,
    int slotIndex, const Block& reporter);
SlotSnapTarget findSlotSnapTarget(const EditorState& state, int draggedId, ImVec2 mouseWorld);
void snapDraggedReporterToSlot(EditorState& state, int reporterId, const SlotSnapTarget& target);

#pragma endregion

#pragma region Selection, Pill Layout, Dynamic Symbols & Warnings

void selectSingleBlock(EditorState& state, int blockId);
void selectWholeStack(EditorState& state, int blockId);
void selectAllBlocks(EditorState& state);
void selectBlocksInBox(EditorState& state, const SDL_FRect& worldBox, const std::vector<int>* baseSelectedIds);
void clearSelection(EditorState& state);
int countSelectedBlocks(const EditorState& state);

void measureBlockParts(EditorState& state, Block& b, ImFont* blockFont);
std::vector<std::string> collectDeclaredVariables(const EditorState& state);
std::vector<std::string> collectDeclaredFunctions(const EditorState& state);
std::vector<std::string> collectDeclaredTypes(const EditorState& state);
std::vector<std::string> collectSuggestionsForField(const EditorState& state, const FieldSpec& field);
std::vector<TypedSuggestionChip> collectTypedSuggestionsForField(const EditorState& state, const FieldSpec& field, const ArgSlot* activeSlot);

void rebuildDynamicSymbolsAndWarnings(EditorState& state);

#pragma endregion

#pragma region Script Tabs

ScriptTab* findTabById(EditorState& state, int tabId);
const ScriptTab* findTabById(const EditorState& state, int tabId);

void syncActiveTabCamera(EditorState& state);

void switchActiveTab(EditorState& state, int newTabId);
int  createScriptTab(EditorState& state, const std::string& name = "");
void renameScriptTab(EditorState& state, int tabId, const std::string& newName);
int  duplicateScriptTab(EditorState& state, int sourceTabId);
void moveScriptTab(EditorState& state, int tabId, int delta);
void deleteScriptTab(EditorState& state, int tabId);
void moveStackToTab(EditorState& state, int blockId, int targetTabId);
void moveSelectedToTab(EditorState& state, int targetTabId);
void transferDraggedStacksToTab(EditorState& state, int targetTabId, ImVec2 mouseWorldInNewTab);

#pragma endregion

#pragma region Block Actions & Mutators

int spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y);
int spawnDynamicSymbolBlock(EditorState& state, const DynamicSymbolItem& sym, float x, float y);
void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments);
void setBlockSlotLiteral(EditorState& state, int blockId, int slotIndex, const std::string& value, int branchIndex = -1);
void spawnTemplateInCenter(EditorState& state, const BlockTemplate& tmplt, ImVec2 worldCenter);

void addContainerBranch(EditorState& state, int blockId, BranchKind kind);
void removeContainerBranch(EditorState& state, int blockId, int branchIndex);
void moveContainerBranch(EditorState& state, int blockId, int branchIndex, int delta);

void bringStackToFront(EditorState& state, int rootId);
void layoutAllBlocks(EditorState& state);

void deleteSelectedBlocks(EditorState& state, bool deleteFollowingStack);
void deleteStackById(EditorState& state, int rootId, bool recordUndo = true);

void pullOutSingleBlock(EditorState& state, int blockId);
void pullOutSelectedBlocks(EditorState& state);
void splitStackAbove(EditorState& state, int blockId);

void beginDraggingBlock(EditorState& state, int clickedId, ImVec2 worldClickPos, bool singleBlockOnly);
void beginDraggingSelection(EditorState& state, int primaryId, ImVec2 worldClickPos, bool singleBlocksOnly);
void snapDraggedBlock(EditorState& state);

void toggleContainerFold(EditorState& state, int blockId);
void toggleBranchInline(EditorState& state, int blockId, int branchIndex);
void toggleContainerInline(EditorState& state, int blockId);

#pragma endregion

#pragma region Copy, Paste & Duplicate

void copySingleBlock(EditorState& state, int blockId);
void copyBlockStack(EditorState& state, int rootId);
void copySelectedBlocks(EditorState& state);
void copySelectedStacks(EditorState& state);

void pasteClipboard(EditorState& state, ImVec2 worldPos);

void duplicateSingleBlock(EditorState& state, int blockId, const ImVec2* targetWorldPos = nullptr);
void duplicateBlockStack(EditorState& state, int rootId, const ImVec2* targetWorldPos = nullptr);
void duplicateSelectedBlocks(EditorState& state, const ImVec2* targetWorldPos = nullptr);
void duplicateSelectedStacks(EditorState& state, const ImVec2* targetWorldPos = nullptr);

#pragma endregion

#pragma region Block History (Undo / Redo)

bool canUndoBlockHistory(const EditorState& state);
bool canRedoBlockHistory(const EditorState& state);

void undoBlockHistory(EditorState& state);
void redoBlockHistory(EditorState& state);

void beginDragUndoTracking(EditorState& state);
void commitDragUndoTracking(EditorState& state);

void beginPillUndoTracking(EditorState& state, int blockId, int argIndex, int branchIndex = -1);
void commitPillUndoTracking(EditorState& state);

#pragma endregion