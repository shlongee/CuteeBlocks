// BlockTree.h : Block geometry, tree traversal, snapping, mutators, tabs, copy/paste, and Undo/Redo
#pragma once

#include "BlockSymbols.h"
#include "Editor.h"
#include <imgui.h>
#include <string>
#include <vector>

#pragma region Block Geometry Constants

inline constexpr float kBlockHeight                  = 44.0f;
inline constexpr float kHatHeight                    = 48.0f;
inline constexpr float kReporterHeight               = 30.0f;
inline constexpr float kBlockCornerRadius            = 6.0f;
inline constexpr float kContainerHeaderHeight        = 44.0f;
inline constexpr float kContainerSpineWidth          = 24.0f;
inline constexpr float kContainerFooterHeight        = 22.0f;
inline constexpr float kContainerMutatorFooterHeight = 34.0f;
inline constexpr float kContainerMinimumInnerHeight  = 40.0f;

inline constexpr float kReporterMutatorFooterHeight = 28.0f;

inline bool hasReporterMutatorFooter(const Block& block)
{
    return block.selected && (block.templateId == "cpp.math_expr" || block.templateId == "cpp.logic_expr");
}

// False while dragging so Math/Logic reporters snap back to their exact Capsule/Hexagon shape mid-drag
bool isReporterMutatorExpanded(const EditorState& state, const Block& block);

inline bool showIfWhileLogicButton(const Block& block)
{
    if (!block.selected || (block.templateId != "cpp.if" && block.templateId != "cpp.while") || block.slots.empty())
        return false;
    return block.slots[0].reporterBlockId == -1 ||
           (block.mutatorKind != "switch"); // Checked precisely with findBlock() inside BlockCanvas/BlockTree
}

inline float getContainerFooterHeight(const Block& block)
{
    if (block.viewMode == ContainerViewMode::Folded)
        return 0.0f;
    if (block.selected && (block.mutatorKind == "if" || block.mutatorKind == "switch" || block.templateId == "cpp.while"))
        return kContainerMutatorFooterHeight;
    if (block.mutatorKind == "switch" && block.branches.empty())
        return 0.0f;
    for (const BlockBranch& branch : block.branches)
    {
        if (!branch.isInline)
            return kContainerFooterHeight;
    }
    return 0.0f; // All branches inline & unselected -> flush bottom edge
}

#pragma endregion

#pragma region Data Types

struct SnapTarget
{
    bool  valid = false;
    int   targetId = -1;
    bool  insideContainer = false;
    bool  inlineRight = false;
    int   branchIndex = -1;
    float previewX = 0.0f;
    float previewY = 0.0f;
    float previewExtent = 160.0f; // Width for horizontal snap bar, height for vertical inline snap bar
    float bestDistance = 999999.0f;
};

#pragma endregion

#pragma region Lookup & Helpers

float getBlockHeaderHeight(BlockKind kind);

Block*       findBlock(EditorState& state, int blockId);
const Block* findBlock(const EditorState& state, int blockId);

const FieldSpec*              getBlockFieldSpec(const EditorState& state, const Block& block, int argumentIndex);
const std::string&            getBlockDisplayFormat(const EditorState& state, const Block& block);
const std::string&            getActiveTemplateFormat(const EditorState& state, const BlockTemplate& blockTemplate);
const std::string&            getActiveBlockInfo(const EditorState& state, const Block& block);
const std::string&            getActiveTemplateInfo(const EditorState& state, const BlockTemplate& blockTemplate);
const std::string&            getBranchDisplayFormat(const EditorState& state, const BlockBranch& branch);
std::string                   getSlotPreviewText(const EditorState& state, const Block& block, int slotIndex);
std::vector<std::string>      collectSlotTexts(const EditorState& state, const std::vector<ArgumentSlot>& slots);
std::vector<ArgumentSlot>*    getEditableSlotVector(EditorState& state, int blockId, int branchIndex);
const std::vector<ArgumentSlot>* getEditableSlotVector(const EditorState& state, int blockId, int branchIndex);

void refreshAllBlocksForMode(EditorState& state);
void refreshBlockMetadataFromTemplates(EditorState& state);
void markBlockAndAncestorsDirty(EditorState& state, int blockId);
void markCodeNeedToUpdate(EditorState& state);

#pragma endregion

#pragma region Tree Queries, Hit Testing & Socket Snapping

bool isInSubtree(const EditorState& state, int rootId, int searchId);
bool isBlockBeingDragged(const EditorState& state, int blockId);
int  findRootId(const EditorState& state, int blockId);
int  findLowestInChainId(const EditorState& state, int blockId);
bool hitTestBlock(const Block& block, ImVec2 worldPosition);
bool hitTestBlockBox(const Block& block, const SDL_FRect& worldBox);
int  findTopBlockAt(const EditorState& state, ImVec2 worldPosition);
SnapTarget findSnapTarget(const EditorState& state, int draggedBlockId);
bool isBlockHiddenByFoldedAncestor(const EditorState& state, int blockId);
int  countBlocksInContainer(const EditorState& state, const Block& block);
bool canBranchUseInlineMode(const EditorState& state, const Block& block, int branchIndex);
bool canContainerUseInlineMode(const EditorState& state, const Block& block);
bool isBlockAttachedInline(const EditorState& state, const Block& block);

bool canReporterSnapIntoSlot(const EditorState& state, const Block& targetBlock, int branchIndex,
    int slotIndex, const Block& reporterBlock);
SlotSnapTarget findSlotSnapTarget(const EditorState& state, int draggedBlockId, ImVec2 mouseWorld);
void snapDraggedReporterToSlot(EditorState& state, int reporterId, const SlotSnapTarget& target);

#pragma endregion

#pragma region Selection & Pill Measurement

void selectSingleBlock(EditorState& state, int blockId);
void selectWholeStack(EditorState& state, int blockId);
void selectAllBlocks(EditorState& state);
void selectBlocksInBox(EditorState& state, const SDL_FRect& worldBox, const std::vector<int>* baseSelectedIds);
void clearSelection(EditorState& state);
int  countSelectedBlocks(const EditorState& state);

void measureBlockParts(EditorState& state, Block& block, ImFont* blockFont);

#pragma endregion

#pragma region Script Tabs

ScriptTab*       findTabById(EditorState& state, int tabId);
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

int  spawnBlock(EditorState& state, const BlockTemplate& blockTemplate, float posX, float posY);
int  spawnDynamicSymbolBlock(EditorState& state, const DynamicSymbolItem& symbol, float posX, float posY);
void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments);
void setBlockSlotLiteral(EditorState& state, int blockId, int slotIndex, const std::string& value, int branchIndex = -1);
void spawnTemplateInCenter(EditorState& state, const BlockTemplate& blockTemplate, ImVec2 worldCenter);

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

void beginDraggingBlock(EditorState& state, int clickedBlockId, ImVec2 worldClickPosition, bool singleBlockOnly);
void beginDraggingSelection(EditorState& state, int primaryBlockId, ImVec2 worldClickPosition, bool singleBlocksOnly);
void snapDraggedBlock(EditorState& state);

void toggleContainerFold(EditorState& state, int blockId);
void toggleBranchInline(EditorState& state, int blockId, int branchIndex);
void toggleContainerInline(EditorState& state, int blockId);

// Unified extendable Math & Logic block mutators
void mathAddTerm(EditorState& state, int blockId);
void mathRemoveTerm(EditorState& state, int blockId);
void mathToggleParens(EditorState& state, int blockId);
void mathSetFuncWrapper(EditorState& state, int blockId, const std::string& cppFuncName);
void mathInsertParenAt(EditorState& state, int blockId, int insertSlotIndex, bool isOpenParen);
void mathRemoveTokenAt(EditorState& state, int blockId, int slotIndex);
void mathWrapOperandWithFunc(EditorState& state, int blockId, int slotIndex, const std::string& cppFuncName);

void logicAddTerm(EditorState& state, int blockId, const char* op);
void logicRemoveTerm(EditorState& state, int blockId);
void logicToggleNot(EditorState& state, int blockId);
void logicToggleParens(EditorState& state, int blockId);
void logicToggleCompare(EditorState& state, int blockId);

inline bool isEmbeddableAssetBlock(const Block& block)
{
    const std::string& id = block.templateId;
    return id == "raylib.load_texture" || id == "raylib.assign_load_texture" ||
           id == "raylib.load_font" || id == "raylib.load_font_unicode" || id == "raylib.assign_load_font_unicode" ||
           id == "raylib.load_sound" || id == "raylib.assign_load_sound" ||
           id == "raylib.load_music" || id == "raylib.assign_load_music";
}

void toggleBlockEmbedAsset(EditorState& state, int blockId);

// Wraps/inserts a unified Logic block inside an `if` / `while` block's condition slot
void insertLogicIntoCondition(EditorState& state, int containerBlockId);

// Validates whether currently selected blocks form a clean contiguous chain suitable for Extract to Function
bool canExtractSelectedToFunction(const EditorState& state, std::vector<int>& outTopChainIds, int& outHeadId, int& outTailId);

// Extracts selected contiguous chain into a new void function (auto-detects T / T& params, zero-overlap placement, 1 undo step)
// Returns the new function block ID (or -1 on failure) and fills `outFuncName` so UI can immediately open Rename Everywhere
int extractSelectedToFunction(EditorState& state, std::string& outFuncName);

#pragma endregion

#pragma region Copy, Paste & Duplicate

void copySingleBlock(EditorState& state, int blockId);
void copyBlockStack(EditorState& state, int rootId);
void copySelectedBlocks(EditorState& state);
void copySelectedStacks(EditorState& state);

void pasteClipboard(EditorState& state, ImVec2 worldPosition);

void duplicateSingleBlock(EditorState& state, int blockId, const ImVec2* targetWorldPosition = nullptr);
void duplicateBlockStack(EditorState& state, int rootId, const ImVec2* targetWorldPosition = nullptr);
void duplicateSelectedBlocks(EditorState& state, const ImVec2* targetWorldPosition = nullptr);
void duplicateSelectedStacks(EditorState& state, const ImVec2* targetWorldPosition = nullptr);

#pragma endregion

#pragma region Block History (Undo / Redo)

bool canUndoBlockHistory(const EditorState& state);
bool canRedoBlockHistory(const EditorState& state);

void undoBlockHistory(EditorState& state);
void redoBlockHistory(EditorState& state);

void beginDragUndoTracking(EditorState& state);
void commitDragUndoTracking(EditorState& state);

void beginPillUndoTracking(EditorState& state, int blockId, int argumentIndex, int branchIndex = -1);
void commitPillUndoTracking(EditorState& state);

void pushCurrentUndoSnapshot(EditorState& state);

#pragma endregion