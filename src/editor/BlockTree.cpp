// BlockTree.cpp : Puzzle-block tree operations, snapping, layout, spawning, deletion, tabs, copy/paste & Undo/Redo
// Every loop over nextId/prevId/parentId includes a step cap so a broken link can never freeze the app

#include "BlockTree.h"
#include "Localization.h"
#include "ProjectIO.h"
#include <algorithm>
#include <cmath>
#include <imgui_internal.h>
#include <unordered_map>
#include <unordered_set>

#pragma region Lookup & Helpers

float getBlockHeaderHeight(BlockKind kind)
{
    if (kind == BlockKind::Hat)       return kHatHeight;
    if (kind == BlockKind::Container) return kContainerHeaderHeight;
    if (kind == BlockKind::Reporter)  return kReporterHeight;
    return kBlockHeight;
}

Block* findBlock(EditorState& state, int blockId)
{
    if (blockId == -1)
        return nullptr;

    auto iterator = state.blocks.find(blockId);
    return (iterator != state.blocks.end()) ? &iterator->second : nullptr;
}

const Block* findBlock(const EditorState& state, int blockId)
{
    if (blockId == -1)
        return nullptr;

    auto iterator = state.blocks.find(blockId);
    return (iterator != state.blocks.end()) ? &iterator->second : nullptr;
}

const FieldSpec* getBlockFieldSpec(const EditorState& state, const Block& block, int argumentIndex)
{
    const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, block.templateId);
    if (!blockTemplate || argumentIndex < 0)
        return nullptr;

    if (block.templateId == "cpp.math_expr" && blockTemplate->fields.size() >= 2)
    {
        if (argumentIndex >= int(block.slots.size()))
            return nullptr;
        const std::string& tag = block.slots[argumentIndex].expectedTypeName;
        if (tag == "__MATH_OP__")
            return &blockTemplate->fields[1];
        if (tag == "__MATH_OPEN__" || tag == "__MATH_CLOSE__" || tag == "__MATH_FN__" || tag == "__MATH_COMMA__")
            return nullptr;
        return &blockTemplate->fields[0];
    }
    if (block.templateId == "cpp.logic_expr" && blockTemplate->fields.size() >= 2)
    {
        if (argumentIndex >= int(block.slots.size()))
            return nullptr;
        const std::string& tag = block.slots[argumentIndex].expectedTypeName;
        if (tag == "__LOGIC_OP__")
            return &blockTemplate->fields[1];
        if (tag == "__MATH_OPEN__" || tag == "__MATH_CLOSE__")
            return nullptr;
        return &blockTemplate->fields[0];
    }

    if (argumentIndex < int(blockTemplate->fields.size()))
        return &blockTemplate->fields[argumentIndex];
    return nullptr;
}

const std::string& getBranchDisplayFormat(const EditorState& state, const BlockBranch& branch)
{
    if (state.settings.editorMode == EditorMode::Easy && !branch.easyFormat.empty())
        return branch.easyFormat;
    return branch.codeFormat;
}

std::vector<ArgumentSlot>* getEditableSlotVector(EditorState& state, int blockId, int branchIndex)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return nullptr;
    if (branchIndex < 0)
        return &block->slots;
    if (branchIndex < int(block->branches.size()))
        return &block->branches[branchIndex].slots;
    return nullptr;
}

const std::vector<ArgumentSlot>* getEditableSlotVector(const EditorState& state, int blockId, int branchIndex)
{
    const Block* block = findBlock(state, blockId);
    if (!block)
        return nullptr;
    if (branchIndex < 0)
        return &block->slots;
    if (branchIndex < int(block->branches.size()))
        return &block->branches[branchIndex].slots;
    return nullptr;
}

void markCodeNeedToUpdate(EditorState& state)
{
    state.codeCache.needToUpdate          = true;
    state.interaction.dynamicSymbolsDirty = true;
    state.status.errorBlockIds.clear();
    if (!state.status.isError)
        state.status.text.clear();
    markProjectDirty(state);
}

const std::string& getBlockDisplayFormat(const EditorState& state, const Block& block)
{
    if (state.settings.editorMode == EditorMode::Easy)
    {
        if (const LocalizedBlockText* localized = findLocalizedBlock(state, block.templateId);
            localized && !localized->easyFormat.empty())
        {
            return localized->easyFormat;
        }
        if (!block.easyFormat.empty())
            return block.easyFormat;
    }
    return block.codeFormat;
}

const std::string& getActiveTemplateFormat(const EditorState& state, const BlockTemplate& blockTemplate)
{
    if (state.settings.editorMode == EditorMode::Easy)
    {
        if (const LocalizedBlockText* localized = findLocalizedBlock(state, blockTemplate.id);
            localized && !localized->easyFormat.empty())
        {
            return localized->easyFormat;
        }
        if (!blockTemplate.easyFormat.empty())
            return blockTemplate.easyFormat;
    }
    return blockTemplate.codeFormat;
}

const std::string& getActiveBlockInfo(const EditorState& state, const Block& block)
{
    if (const LocalizedBlockText* localized = findLocalizedBlock(state, block.templateId);
        localized && !localized->info.empty())
    {
        return localized->info;
    }
    return block.info;
}

const std::string& getActiveTemplateInfo(const EditorState& state, const BlockTemplate& blockTemplate)
{
    if (const LocalizedBlockText* localized = findLocalizedBlock(state, blockTemplate.id);
        localized && !localized->info.empty())
    {
        return localized->info;
    }
    return blockTemplate.info;
}

std::string getSlotPreviewText(const EditorState& state, const Block& block, int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= int(block.slots.size()))
        return "";

    const ArgumentSlot& slot = block.slots[slotIndex];
    if (slot.reporterBlockId != -1)
    {
        if (const Block* reporter = findBlock(state, slot.reporterBlockId))
            return reporter->label;
    }
    return slot.literal;
}

std::vector<std::string> collectSlotTexts(const EditorState& state, const std::vector<ArgumentSlot>& slots)
{
    std::vector<std::string> texts;
    texts.reserve(slots.size());
    for (const ArgumentSlot& slot : slots)
    {
        if (slot.reporterBlockId != -1)
        {
            if (const Block* reporter = findBlock(state, slot.reporterBlockId))
            {
                texts.push_back(reporter->label);
                continue;
            }
        }
        texts.push_back(formatSlotLiteralForDisplay(state, slot));
    }
    return texts;
}

void refreshAllBlocksForMode(EditorState& state)
{
    for (auto& [id, block] : state.blocks)
    {
        block.label             = buildBlockCode(getBlockDisplayFormat(state, block), collectSlotTexts(state, block.slots));
        block.partsNeedToUpdate = true;
    }
    layoutAllBlocks(state);
}

void refreshBlockMetadataFromTemplates(EditorState& state)
{
    for (auto& [id, block] : state.blocks)
    {
        const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, block.templateId);
        if (!blockTemplate)
            continue;

        block.packId           = blockTemplate->packId;
        block.color            = blockTemplate->color;
        block.codeFormat       = blockTemplate->codeFormat;
        block.easyFormat       = blockTemplate->easyFormat;
        block.cppFormat        = blockTemplate->cppFormat;
        block.cppHeaderLines   = blockTemplate->cppHeaderLines;
        block.cppFooterLines   = blockTemplate->cppFooterLines;
        block.needsParentheses = blockTemplate->needsParentheses;
        block.mutatorKind      = blockTemplate->mutatorKind;
        block.info             = blockTemplate->info;
        block.docUrl           = blockTemplate->docUrl;
        block.emitsCode        = blockTemplate->emitsCode;
        block.blockOpen        = blockTemplate->blockOpen;
        block.blockClose       = blockTemplate->blockClose;
        block.label            = buildBlockCode(getBlockDisplayFormat(state, block), collectSlotTexts(state, block.slots));
        block.partsNeedToUpdate = true;
    }
    layoutAllBlocks(state);
}

void markBlockAndAncestorsDirty(EditorState& state, int blockId)
{
    int currentId = blockId;
    int maxSteps  = int(state.blocks.size()) + 1;
    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        Block* block = findBlock(state, currentId);
        if (!block)
            break;
        block->partsNeedToUpdate = true;
        currentId = block->parentId;
    }
}

bool isReporterMutatorExpanded(const EditorState& state, const Block& block)
{
    return hasReporterMutatorFooter(block) && !isBlockBeingDragged(state, block.id);
}

#pragma endregion

#pragma region Internal History Snapshot Helpers

static BlockHistoryEntry captureHistorySnapshot(const EditorState& state)
{
    BlockHistoryEntry entry;
    entry.blocks              = state.blocks;
    entry.zOrder              = state.zOrder;
    entry.tabs                = state.tabs;
    entry.activeTabId         = state.activeTabId;
    entry.nextBlockId         = state.nextBlockId;
    entry.nextTabId           = state.nextTabId;
    entry.lastSelectedBlockId = state.interaction.lastSelectedBlockId;
    return entry;
}

static bool areSlotVectorsEqual(const std::vector<ArgumentSlot>& left, const std::vector<ArgumentSlot>& right)
{
    if (left.size() != right.size())
        return false;
    for (std::size_t index = 0; index < left.size(); index++)
    {
        if (left[index].literal != right[index].literal || left[index].reporterBlockId != right[index].reporterBlockId)
            return false;
    }
    return true;
}

static bool areHistorySnapshotsEqual(const BlockHistoryEntry& left, const BlockHistoryEntry& right)
{
    if (left.zOrder != right.zOrder || left.blocks.size() != right.blocks.size() || left.tabs.size() != right.tabs.size())
        return false;

    for (std::size_t index = 0; index < left.tabs.size(); index++)
    {
        if (left.tabs[index].id != right.tabs[index].id || left.tabs[index].name != right.tabs[index].name)
            return false;
    }

    for (const auto& [id, leftBlock] : left.blocks)
    {
        auto iterator = right.blocks.find(id);
        if (iterator == right.blocks.end())
            return false;

        const Block& rightBlock = iterator->second;
        if (leftBlock.tabId != rightBlock.tabId ||
            std::abs(leftBlock.rect.x - rightBlock.rect.x) > 0.01f ||
            std::abs(leftBlock.rect.y - rightBlock.rect.y) > 0.01f ||
            leftBlock.nextId != rightBlock.nextId ||
            leftBlock.prevId != rightBlock.prevId ||
            leftBlock.parentId != rightBlock.parentId ||
            leftBlock.parentBranchIndex != rightBlock.parentBranchIndex ||
            leftBlock.parentSlotIndex != rightBlock.parentSlotIndex ||
            leftBlock.branches.size() != rightBlock.branches.size() ||
            leftBlock.viewMode != rightBlock.viewMode ||
            !areSlotVectorsEqual(leftBlock.slots, rightBlock.slots))
        {
            return false;
        }

        for (std::size_t branchIndex = 0; branchIndex < leftBlock.branches.size(); branchIndex++)
        {
            const BlockBranch& leftBranch  = leftBlock.branches[branchIndex];
            const BlockBranch& rightBranch = rightBlock.branches[branchIndex];
            if (leftBranch.isInline != rightBranch.isInline ||
                leftBranch.kind != rightBranch.kind ||
                leftBranch.firstChildId != rightBranch.firstChildId ||
                !areSlotVectorsEqual(leftBranch.slots, rightBranch.slots))
            {
                return false;
            }
        }
    }
    return true;
}

static void pushUndoSnapshotEntry(EditorState& state, BlockHistoryEntry entry)
{
    int limit = std::max(1, state.history.maxBlockUndoSteps);
    if (int(state.history.undoStack.size()) >= limit)
    {
        state.history.undoStack.erase(
            state.history.undoStack.begin(),
            state.history.undoStack.begin() + (int(state.history.undoStack.size()) - limit + 1)
        );
    }

    state.history.undoStack.push_back(std::move(entry));
    state.history.redoStack.clear();
}

void pushCurrentUndoSnapshot(EditorState& state)
{
    pushUndoSnapshotEntry(state, captureHistorySnapshot(state));
}

static void clearActivePillEdit(EditorState& state)
{
    if (state.textEdit.editingBlockId != -1)
    {
        ImGui::ClearActiveID();
        state.textEdit.editingBlockId       = -1;
        state.textEdit.editingArgumentIndex = -1;
        state.textEdit.editingBranchIndex   = -1;
        state.textEdit.editingJustStarted   = false;
        if (state.textEdit.activeTarget == ActiveTextTarget::BlockPill)
            state.textEdit.activeTarget = ActiveTextTarget::None;
        state.textEdit.fieldPopup.windowHovered     = false;
        state.textEdit.fieldPopup.pillHovered       = false;
        state.textEdit.fieldPopup.draggingSelection = false;
        state.textEdit.fieldPopup.popupMin          = {};
        state.textEdit.fieldPopup.popupMax          = {};
        stopPillTextInputIfIdle();
    }
}

static void applyHistorySnapshot(EditorState& state, BlockHistoryEntry entry)
{
    syncActiveTabCamera(state);

    state.blocks                          = std::move(entry.blocks);
    state.zOrder                          = std::move(entry.zOrder);
    state.tabs                            = std::move(entry.tabs);
    state.nextBlockId                     = entry.nextBlockId;
    state.nextTabId                       = entry.nextTabId;
    state.interaction.lastSelectedBlockId = entry.lastSelectedBlockId;

    if (state.tabs.empty())
        state.tabs = { { 0, translateText(state, "tab.main", "Main"), 0.0f, 0.0f, 1.0f } };

    if (!findTabById(state, state.activeTabId))
    {
        state.activeTabId = findTabById(state, entry.activeTabId) ? entry.activeTabId : state.tabs[0].id;
        if (const ScriptTab* tab = findTabById(state, state.activeTabId))
        {
            state.camera.x    = tab->cameraX;
            state.camera.y    = tab->cameraY;
            state.camera.zoom = tab->zoom;
        }
    }

    state.interaction.hoveredBlockId               = -1;
    state.interaction.draggedBlockId               = -1;
    state.interaction.draggedSnapBlockId           = -1;
    state.interaction.draggedRoots.clear();
    state.interaction.pendingDragBlockId           = -1;
    state.interaction.pendingDragSingleOnly        = false;
    state.interaction.pendingDeselectBlockId       = -1;
    state.interaction.pendingCollapseSelectBlockId = -1;
    state.interaction.pendingClickSyncBlockId      = -1;
    state.interaction.pendingTemplateIndex         = -1;
    state.interaction.pendingSymbolIndex           = -1;
    state.interaction.dynamicSymbolsDirty          = true;
    state.interaction.selectionDirty               = true;
    state.interaction.boxSelectActive              = false;
    state.interaction.boxSelectBaseIds.clear();
    state.interaction.draggingOverDeleteZone       = false;
    state.interaction.contextBlockId               = -1;
    state.renamingTabId                            = -1;
    state.history.hasDragSnapshot                  = false;

    for (auto& [id, block] : state.blocks)
        block.partsNeedToUpdate = true;

    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

#pragma endregion

#pragma region Tree Queries, Hit Testing & Socket Snapping

static bool isInSubtreeDepth(const EditorState& state, int rootId, int searchId, int depth, int maxDepth)
{
    int currentId = rootId;
    int steps = 0;

    while (currentId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        if (currentId == searchId)
            return true;

        const Block* block = findBlock(state, currentId);
        if (!block)
            break;

        for (const ArgumentSlot& slot : block->slots)
        {
            if (slot.reporterBlockId != -1 &&
                isInSubtreeDepth(state, slot.reporterBlockId, searchId, depth + 1, maxDepth))
            {
                return true;
            }
        }

        for (const BlockBranch& branch : block->branches)
        {
            for (const ArgumentSlot& slot : branch.slots)
            {
                if (slot.reporterBlockId != -1 &&
                    isInSubtreeDepth(state, slot.reporterBlockId, searchId, depth + 1, maxDepth))
                {
                    return true;
                }
            }
            if (branch.firstChildId != -1 &&
                isInSubtreeDepth(state, branch.firstChildId, searchId, depth + 1, maxDepth))
            {
                return true;
            }
        }

        currentId = block->nextId;
    }
    return false;
}

bool isInSubtree(const EditorState& state, int rootId, int searchId)
{
    return isInSubtreeDepth(state, rootId, searchId, 0, int(state.blocks.size()) + 1);
}

bool isBlockBeingDragged(const EditorState& state, int blockId)
{
    for (const DraggedStackRoot& draggedRoot : state.interaction.draggedRoots)
    {
        if (isInSubtree(state, draggedRoot.rootId, blockId))
            return true;
    }
    return false;
}

int findRootId(const EditorState& state, int blockId)
{
    int currentId = blockId;
    int maxSteps  = int(state.blocks.size()) + 1;

    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, currentId);
        if (!block)
            break;

        if (block->prevId != -1)
            currentId = block->prevId;
        else if (block->parentId != -1)
            currentId = block->parentId;
        else
            return currentId;
    }
    return blockId;
}

int findLowestInChainId(const EditorState& state, int blockId)
{
    int currentId = blockId;
    int maxSteps  = int(state.blocks.size()) + 1;

    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, currentId);
        if (!block || block->nextId == -1)
            return currentId;
        currentId = block->nextId;
    }
    return blockId;
}

int findTopBlockAt(const EditorState& state, ImVec2 worldPosition)
{
    for (int index = int(state.zOrder.size()) - 1; index >= 0; index--)
    {
        int id = state.zOrder[index];
        const Block* block = findBlock(state, id);
        if (block && block->tabId == state.activeTabId &&
            !isBlockHiddenByFoldedAncestor(state, id) &&
            hitTestBlock(*block, worldPosition))
        {
            return id;
        }
    }
    return -1;
}

bool hitTestBlock(const Block& block, ImVec2 worldPosition)
{
    SDL_FPoint point = { worldPosition.x, worldPosition.y };
    if (block.kind != BlockKind::Container || block.branches.empty() || block.viewMode != ContainerViewMode::Expanded)
        return SDL_PointInRectFloat(&point, &block.rect);

    float footerHeight = getContainerFooterHeight(block);

    float headerWidth = block.branches[0].isInline ? block.branches[0].barWidth : block.rect.w;
    SDL_FRect headerRect = { block.rect.x, block.rect.y, headerWidth, block.headerHeight };
    if (SDL_PointInRectFloat(&point, &headerRect))
        return true;

    float spineHeight = std::max(0.0f, block.rect.h - block.headerHeight - footerHeight);
    SDL_FRect spineRect = { block.rect.x, block.rect.y + block.headerHeight, kContainerSpineWidth, spineHeight };
    if (SDL_PointInRectFloat(&point, &spineRect))
        return true;

    std::size_t firstBarIndex = (block.mutatorKind == "switch") ? 0 : 1;
    for (std::size_t branchIndex = firstBarIndex; branchIndex < block.branches.size(); branchIndex++)
    {
        const BlockBranch& branch = block.branches[branchIndex];
        float barWidth = branch.isInline ? branch.barWidth : block.rect.w;
        SDL_FRect barRect = { block.rect.x, block.rect.y + branch.localOffsetY - branch.headerHeight, barWidth, branch.headerHeight };
        if (SDL_PointInRectFloat(&point, &barRect))
            return true;
    }

    if (footerHeight > 0.5f)
    {
        SDL_FRect footerRect = { block.rect.x, block.rect.y + block.rect.h - footerHeight, block.rect.w, footerHeight };
        return SDL_PointInRectFloat(&point, &footerRect);
    }
    return false;
}

bool hitTestBlockBox(const Block& block, const SDL_FRect& worldBox)
{
    if (block.kind != BlockKind::Container || block.branches.empty() || block.viewMode != ContainerViewMode::Expanded)
        return SDL_HasRectIntersectionFloat(&block.rect, &worldBox);

    float footerHeight = getContainerFooterHeight(block);

    float headerWidth = block.branches[0].isInline ? block.branches[0].barWidth : block.rect.w;
    SDL_FRect headerRect = { block.rect.x, block.rect.y, headerWidth, block.headerHeight };
    if (SDL_HasRectIntersectionFloat(&headerRect, &worldBox))
        return true;

    float spineHeight = std::max(0.0f, block.rect.h - block.headerHeight - footerHeight);
    SDL_FRect spineRect = { block.rect.x, block.rect.y + block.headerHeight, kContainerSpineWidth, spineHeight };
    if (SDL_HasRectIntersectionFloat(&spineRect, &worldBox))
        return true;

    std::size_t firstBarIndex = (block.mutatorKind == "switch") ? 0 : 1;
    for (std::size_t branchIndex = firstBarIndex; branchIndex < block.branches.size(); branchIndex++)
    {
        const BlockBranch& branch = block.branches[branchIndex];
        float barWidth = branch.isInline ? branch.barWidth : block.rect.w;
        SDL_FRect barRect = { block.rect.x, block.rect.y + branch.localOffsetY - branch.headerHeight, barWidth, branch.headerHeight };
        if (SDL_HasRectIntersectionFloat(&barRect, &worldBox))
            return true;
    }

    if (footerHeight > 0.5f)
    {
        SDL_FRect footerRect = { block.rect.x, block.rect.y + block.rect.h - footerHeight, block.rect.w, footerHeight };
        return SDL_HasRectIntersectionFloat(&footerRect, &worldBox);
    }
    return false;
}

SnapTarget findSnapTarget(const EditorState& state, int draggedBlockId)
{
    SnapTarget best;
    const Block* dragged = findBlock(state, draggedBlockId);
    if (!dragged || dragged->kind == BlockKind::Hat || dragged->kind == BlockKind::Reporter)
        return best;

    for (int targetId : state.zOrder)
    {
        if (isInSubtree(state, draggedBlockId, targetId) || isBlockBeingDragged(state, targetId))
            continue;

        const Block* target = findBlock(state, targetId);
        if (!target || target->tabId != dragged->tabId || isBlockHiddenByFoldedAncestor(state, targetId))
            continue;

        if (target->kind == BlockKind::Container &&
            target->viewMode == ContainerViewMode::Expanded &&
            !dragged->isTopLevel)
        {
            for (int branchIndex = 0; branchIndex < int(target->branches.size()); branchIndex++)
            {
                const BlockBranch& branch = target->branches[branchIndex];
                if (branch.isInline)
                {
                    if ((dragged->kind == BlockKind::Statement || dragged->kind == BlockKind::Cap) &&
                        dragged->nextId == -1 && branch.firstChildId == -1)
                    {
                        float barTop    = (branchIndex == 0) ? target->rect.y : (target->rect.y + branch.localOffsetY - branch.headerHeight);
                        float barHeight = (branchIndex == 0) ? target->headerHeight : branch.headerHeight;
                        float snapX     = target->rect.x + branch.barWidth;
                        float snapY     = barTop + barHeight * 0.5f;
                        float dragMidY  = dragged->rect.y + dragged->rect.h * 0.5f;
                        float deltaX    = std::abs(dragged->rect.x - snapX);
                        float deltaY    = std::abs(dragMidY - snapY);

                        if (deltaX < 46.0f && deltaY < 30.0f && (deltaX + deltaY) < best.bestDistance)
                        {
                            best.valid           = true;
                            best.targetId        = targetId;
                            best.insideContainer = true;
                            best.inlineRight     = true;
                            best.branchIndex     = branchIndex;
                            best.previewX        = snapX;
                            best.previewY        = barTop;
                            best.previewExtent   = barHeight;
                            best.bestDistance    = deltaX + deltaY;
                        }
                    }
                }
                else
                {
                    float snapX  = target->rect.x + kContainerSpineWidth;
                    float snapY  = target->rect.y + branch.localOffsetY;
                    float deltaX = std::abs(dragged->rect.x - snapX);
                    float deltaY = std::abs(dragged->rect.y - snapY);

                    if (deltaX < 42.0f && deltaY < 28.0f && (deltaX + deltaY) < best.bestDistance)
                    {
                        best.valid           = true;
                        best.targetId        = targetId;
                        best.insideContainer = true;
                        best.inlineRight     = false;
                        best.branchIndex     = branchIndex;
                        best.previewX        = snapX;
                        best.previewY        = snapY;
                        best.previewExtent   = std::max(50.0f, target->rect.w - kContainerSpineWidth);
                        best.bestDistance    = deltaX + deltaY;
                    }
                }
            }
        }

        bool targetAcceptsBelow = (target->kind != BlockKind::Cap && target->kind != BlockKind::Reporter);
        bool canSnapBelow = targetAcceptsBelow && (dragged->isTopLevel
            ? (target->isTopLevel && target->parentId == -1)
            : !target->isTopLevel);
        if (canSnapBelow)
        {
            float snapX  = target->rect.x;
            float snapY  = target->rect.y + target->rect.h;
            float deltaX = std::abs(dragged->rect.x - snapX);
            float deltaY = std::abs(dragged->rect.y - snapY);

            if (deltaX < 42.0f && deltaY < 28.0f && (deltaX + deltaY) < best.bestDistance)
            {
                best.valid           = true;
                best.targetId        = targetId;
                best.insideContainer = false;
                best.inlineRight     = false;
                best.branchIndex     = -1;
                best.previewX        = snapX;
                best.previewY        = snapY;
                best.previewExtent   = target->rect.w;
                best.bestDistance    = deltaX + deltaY;
            }
        }
    }

    return best;
}

static int getBlockNestingDepth(const EditorState& state, int blockId)
{
    int depth     = 0;
    int currentId = blockId;
    int maxSteps  = int(state.blocks.size()) + 1;
    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, currentId);
        if (!block || block->parentId == -1)
            break;
        depth++;
        currentId = block->parentId;
    }
    return depth;
}

bool canReporterSnapIntoSlot(const EditorState& state, const Block& targetBlock, int branchIndex,
    int slotIndex, const Block& reporterBlock)
{
    if (reporterBlock.kind != BlockKind::Reporter)
        return false;

    const std::vector<ArgumentSlot>* targetSlots = getEditableSlotVector(state, targetBlock.id, branchIndex);
    if (!targetSlots || slotIndex < 0 || slotIndex >= int(targetSlots->size()))
        return false;

    const ArgumentSlot& slot = (*targetSlots)[slotIndex];
    if (!slot.acceptsReporter)
        return false;

    if (!areValueTypesCompatible(slot.expectedType, slot.expectedTypeName, reporterBlock.returnType, reporterBlock.returnTypeName))
        return false;

    // Peer type matching for Comparable slots (prevents e.g. comparing a string with a number)
    if (slot.expectedType == ValueType::Comparable)
    {
        for (int peerIndex = 0; peerIndex < int(targetSlots->size()); peerIndex++)
        {
            if (peerIndex == slotIndex)
                continue;
            const ArgumentSlot& peer = (*targetSlots)[peerIndex];
            if (peer.expectedType != ValueType::Comparable || peer.reporterBlockId == -1)
                continue;

            if (const Block* peerReporter = findBlock(state, peer.reporterBlockId))
            {
                if (peerReporter->returnType != ValueType::Any && peerReporter->returnType != ValueType::Comparable &&
                    !areValueTypesCompatible(peerReporter->returnType, peerReporter->returnTypeName,
                                             reporterBlock.returnType, reporterBlock.returnTypeName))
                {
                    return false;
                }
            }
        }
    }

    return true;
}

SlotSnapTarget findSlotSnapTarget(const EditorState& state, int draggedBlockId, ImVec2 mouseWorld)
{
    SlotSnapTarget best;
    const Block* dragged = findBlock(state, draggedBlockId);
    if (!dragged || dragged->kind != BlockKind::Reporter)
        return best;

    auto checkRowSlots = [&](const Block& targetBlock, int branchIndex,
                             const std::vector<ArgumentSlot>& slots,
                             const std::vector<SDL_FRect>& slotRects,
                             float originX, float originY, int depth)
    {
        for (int slotIndex = 0; slotIndex < int(slots.size()) && slotIndex < int(slotRects.size()); slotIndex++)
        {
            if (!canReporterSnapIntoSlot(state, targetBlock, branchIndex, slotIndex, *dragged))
                continue;

            const SDL_FRect& localRect = slotRects[slotIndex];
            SDL_FRect worldSlot = { originX + localRect.x, originY + localRect.y, localRect.w, localRect.h };
            constexpr float kMarginX = 10.0f;
            constexpr float kMarginY = 9.0f;

            if (mouseWorld.x < worldSlot.x - kMarginX || mouseWorld.x > worldSlot.x + worldSlot.w + kMarginX ||
                mouseWorld.y < worldSlot.y - kMarginY || mouseWorld.y > worldSlot.y + worldSlot.h + kMarginY)
            {
                continue;
            }

            float centerX  = worldSlot.x + worldSlot.w * 0.5f;
            float centerY  = worldSlot.y + worldSlot.h * 0.5f;
            float distance = std::hypot(mouseWorld.x - centerX, mouseWorld.y - centerY);
            float score    = distance - float(depth) * 1000.0f; // Innermost nested slot always wins

            if (!best.valid || score < best.bestScore)
            {
                best.valid         = true;
                best.targetBlockId = targetBlock.id;
                best.branchIndex   = branchIndex;
                best.slotIndex     = slotIndex;
                best.worldRect     = worldSlot;
                best.expectedType  = slots[slotIndex].expectedType;
                best.bestScore     = score;
            }
        }
    };

    for (int targetId : state.zOrder)
    {
        if (isInSubtree(state, draggedBlockId, targetId) || isBlockBeingDragged(state, targetId))
            continue;

        const Block* target = findBlock(state, targetId);
        if (!target || target->tabId != dragged->tabId || isBlockHiddenByFoldedAncestor(state, targetId))
            continue;

        int depth = getBlockNestingDepth(state, targetId);
        checkRowSlots(*target, -1, target->slots, target->slotLocalRects, target->rect.x, target->rect.y, depth);

        if (target->kind == BlockKind::Container && target->viewMode == ContainerViewMode::Expanded)
        {
            int firstBarIndex = (target->mutatorKind == "switch") ? 0 : 1;
            for (int branchIndex = firstBarIndex; branchIndex < int(target->branches.size()); branchIndex++)
            {
                const BlockBranch& branch = target->branches[branchIndex];
                float barY = target->rect.y + branch.localOffsetY - branch.headerHeight;
                checkRowSlots(*target, branchIndex, branch.slots, branch.slotLocalRects, target->rect.x, barY, depth);
            }
        }
    }

    return best;
}

void snapDraggedReporterToSlot(EditorState& state, int reporterId, const SlotSnapTarget& target)
{
    if (!target.valid)
        return;

    Block* reporter    = findBlock(state, reporterId);
    Block* targetBlock = findBlock(state, target.targetBlockId);
    std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, target.targetBlockId, target.branchIndex);
    if (!reporter || !targetBlock || !slots || target.slotIndex < 0 || target.slotIndex >= int(slots->size()))
        return;

    ArgumentSlot& slot = (*slots)[target.slotIndex];
    int poppedOldId = -1;

    if (slot.reporterBlockId != -1 && slot.reporterBlockId != reporterId)
    {
        poppedOldId = slot.reporterBlockId;
        if (Block* oldReporter = findBlock(state, poppedOldId))
        {
            oldReporter->parentId          = -1;
            oldReporter->parentBranchIndex = -1;
            oldReporter->parentSlotIndex   = -1;
            oldReporter->rect.x            = targetBlock->rect.x + 28.0f;
            oldReporter->rect.y            = targetBlock->rect.y + targetBlock->rect.h + 14.0f;
        }
    }

    slot.reporterBlockId        = reporterId;
    reporter->parentId          = target.targetBlockId;
    reporter->parentBranchIndex = target.branchIndex;
    reporter->parentSlotIndex   = target.slotIndex;
    reporter->prevId            = -1;
    reporter->nextId            = -1;

    markBlockAndAncestorsDirty(state, target.targetBlockId);
    layoutAllBlocks(state);
    bringStackToFront(state, findRootId(state, target.targetBlockId));

    if (poppedOldId != -1)
        bringStackToFront(state, poppedOldId);

    markCodeNeedToUpdate(state);
}

#pragma endregion

#pragma region Internal Tree Link Helpers

static void setParentForChain(EditorState& state, int startId, int newParentId, int newBranchIndex = -1)
{
    int currentId = startId;
    int maxSteps  = int(state.blocks.size()) + 1;

    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        Block* block = findBlock(state, currentId);
        if (!block)
            break;

        block->parentId          = newParentId;
        block->parentBranchIndex = (newParentId == -1) ? -1 : newBranchIndex;
        currentId = block->nextId;
    }
}

static void detachFromAbove(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    int prevId      = block->prevId;
    int parentId    = block->parentId;
    int branchIndex = block->parentBranchIndex;

    if (block->parentSlotIndex >= 0 && parentId != -1)
    {
        if (std::vector<ArgumentSlot>* targetSlots = getEditableSlotVector(state, parentId, branchIndex);
            targetSlots && block->parentSlotIndex < int(targetSlots->size()) &&
            (*targetSlots)[block->parentSlotIndex].reporterBlockId == blockId)
        {
            ArgumentSlot& slot   = (*targetSlots)[block->parentSlotIndex];
            slot.reporterBlockId = -1;
            slot.literal         = slot.shadowLiteral;
            markBlockAndAncestorsDirty(state, parentId);
        }
        block->parentId          = -1;
        block->parentSlotIndex   = -1;
        block->parentBranchIndex = -1;
        return;
    }

    if (prevId != -1)
    {
        if (Block* prev = findBlock(state, prevId))
            prev->nextId = -1;
    }
    else if (parentId != -1)
    {
        if (Block* parent = findBlock(state, parentId);
            parent && branchIndex >= 0 && branchIndex < int(parent->branches.size()) &&
            parent->branches[branchIndex].firstChildId == blockId)
        {
            parent->branches[branchIndex].firstChildId = -1;
        }
    }

    block->prevId = -1;
    setParentForChain(state, blockId, -1, -1);
}

static void releaseNestedReportersForSingleDelete(EditorState& state, Block& block,
    float& ioPopOffsetY, std::vector<int>& outReleasedRoots)
{
    auto releaseSlotList = [&](std::vector<ArgumentSlot>& slots) {
        for (ArgumentSlot& slot : slots)
        {
            if (slot.reporterBlockId == -1)
                continue;
            int reporterId = slot.reporterBlockId;
            slot.reporterBlockId = -1;
            slot.literal         = slot.shadowLiteral;
            if (Block* reporter = findBlock(state, reporterId))
            {
                reporter->parentId          = -1;
                reporter->parentBranchIndex = -1;
                reporter->parentSlotIndex   = -1;
                reporter->prevId            = -1;
                reporter->nextId            = -1;
                reporter->rect.x            = block.rect.x + block.rect.w + 28.0f;
                reporter->rect.y            = block.rect.y + ioPopOffsetY;
                ioPopOffsetY += reporter->rect.h + 10.0f;
                outReleasedRoots.push_back(reporterId);
            }
        }
    };

    releaseSlotList(block.slots);
    for (BlockBranch& branch : block.branches)
        releaseSlotList(branch.slots);
}

static void removeBlockAndSpliceItsStack(EditorState& state, int blockId, bool keepInnerChildren,
    std::vector<int>* outReleasedRoots = nullptr)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    int prevId      = block->prevId;
    int parentId    = block->parentId;
    int branchIndex = block->parentBranchIndex;
    int nextId      = block->nextId;

    // If this block is itself a Reporter inside a slot, detach cleanly from its owner slot
    if (block->parentSlotIndex >= 0 && parentId != -1)
    {
        detachFromAbove(state, blockId);
        return;
    }

    bool canSpliceMainBranch = keepInnerChildren && block->mutatorKind != "switch" &&
                               !block->branches.empty() && block->branches[0].firstChildId != -1;

    if (canSpliceMainBranch)
    {
        int childId       = block->branches[0].firstChildId;
        Block* child      = findBlock(state, childId);
        int lowestChildId = findLowestInChainId(state, childId);
        Block* lowest     = findBlock(state, lowestChildId);

        setParentForChain(state, childId, parentId, branchIndex);
        if (child)
            child->prevId = prevId;

        if (prevId != -1)
        {
            if (Block* prev = findBlock(state, prevId))
                prev->nextId = childId;
        }
        else if (parentId != -1)
        {
            if (Block* parent = findBlock(state, parentId);
                parent && branchIndex >= 0 && branchIndex < int(parent->branches.size()) &&
                parent->branches[branchIndex].firstChildId == blockId)
            {
                parent->branches[branchIndex].firstChildId = childId;
            }
        }

        if (lowest)
            lowest->nextId = nextId;
        if (nextId != -1)
        {
            if (Block* next = findBlock(state, nextId))
                next->prevId = lowestChildId;
        }

        block->branches[0].firstChildId = -1;
    }
    else
    {
        if (nextId != -1)
        {
            if (Block* next = findBlock(state, nextId))
                next->prevId = prevId;
        }

        if (prevId != -1)
        {
            if (Block* prev = findBlock(state, prevId))
                prev->nextId = nextId;
        }
        else if (parentId != -1)
        {
            if (Block* parent = findBlock(state, parentId);
                parent && branchIndex >= 0 && branchIndex < int(parent->branches.size()) &&
                parent->branches[branchIndex].firstChildId == blockId)
            {
                parent->branches[branchIndex].firstChildId = nextId;
            }
        }
    }

    // Release secondary branch children (and all switch cases) + nested Reporters so deleting never orphans blocks
    if (keepInnerChildren)
    {
        float popOffsetY = 0.0f;
        std::vector<int> localReleased;
        std::vector<int>& released = outReleasedRoots ? *outReleasedRoots : localReleased;

        std::size_t firstPopBranch = (block->mutatorKind == "switch") ? 0 : 1;
        for (std::size_t branchIdx = firstPopBranch; branchIdx < block->branches.size(); branchIdx++)
        {
            BlockBranch& branch = block->branches[branchIdx];
            if (branch.firstChildId == -1)
                continue;

            int poppedChildId = branch.firstChildId;
            branch.firstChildId = -1;
            setParentForChain(state, poppedChildId, -1, -1);
            if (Block* poppedChild = findBlock(state, poppedChildId))
            {
                poppedChild->prevId = -1;
                poppedChild->rect.x = block->rect.x + block->rect.w + 28.0f;
                poppedChild->rect.y = block->rect.y + popOffsetY;
                popOffsetY += std::max(kBlockHeight, poppedChild->rect.h) + 16.0f;
            }
            released.push_back(poppedChildId);
        }

        releaseNestedReportersForSingleDelete(state, *block, popOffsetY, released);
    }

    block->prevId            = -1;
    block->nextId            = -1;
    block->parentId          = -1;
    block->parentBranchIndex = -1;
    block->parentSlotIndex   = -1;
}

static void unlinkBlockCompletely(EditorState& state, int blockId)
{
    detachFromAbove(state, blockId);

    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    int nextId = block->nextId;
    block->nextId = -1;
    if (nextId != -1)
    {
        if (Block* next = findBlock(state, nextId))
            next->prevId = -1;
        setParentForChain(state, nextId, -1, -1);
    }

    for (BlockBranch& branch : block->branches)
    {
        int childId = branch.firstChildId;
        branch.firstChildId = -1;
        if (childId != -1)
        {
            if (Block* child = findBlock(state, childId))
                child->prevId = -1;
            setParentForChain(state, childId, -1, -1);
        }
    }
}

static void collectStackIdsDepth(const EditorState& state, int startId, std::vector<int>& outIds, int depth, int maxDepth)
{
    int currentId = startId;
    int steps = 0;

    while (currentId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        outIds.push_back(currentId);
        const Block* block = findBlock(state, currentId);
        if (!block)
            break;

        for (const ArgumentSlot& slot : block->slots)
        {
            if (slot.reporterBlockId != -1)
                collectStackIdsDepth(state, slot.reporterBlockId, outIds, depth + 1, maxDepth);
        }

        for (const BlockBranch& branch : block->branches)
        {
            for (const ArgumentSlot& slot : branch.slots)
            {
                if (slot.reporterBlockId != -1)
                    collectStackIdsDepth(state, slot.reporterBlockId, outIds, depth + 1, maxDepth);
            }
            if (branch.firstChildId != -1)
                collectStackIdsDepth(state, branch.firstChildId, outIds, depth + 1, maxDepth);
        }

        currentId = block->nextId;
    }
}

static void collectStackIds(const EditorState& state, int startId, std::vector<int>& outIds)
{
    collectStackIdsDepth(state, startId, outIds, 0, int(state.blocks.size()) + 1);
}

static void layoutNestedReportersInRow(EditorState& state, const std::vector<ArgumentSlot>& slots,
    const std::vector<SDL_FRect>& slotRects, float originX, float originY, int depth, int maxDepth)
{
    if (depth >= maxDepth)
        return;

    for (std::size_t index = 0; index < slots.size() && index < slotRects.size(); index++)
    {
        int reporterId = slots[index].reporterBlockId;
        if (reporterId == -1)
            continue;

        Block* reporter = findBlock(state, reporterId);
        if (!reporter)
            continue;

        reporter->rect.x = originX + slotRects[index].x;
        reporter->rect.y = originY + slotRects[index].y;
        layoutNestedReportersInRow(state, reporter->slots, reporter->slotLocalRects, reporter->rect.x, reporter->rect.y, depth + 1, maxDepth);
    }
}

static float layoutChainDepth(EditorState& state, int startId, float posX, float posY, int depth, int maxDepth)
{
    float totalHeight = 0.0f;
    int currentId = startId;
    int steps = 0;

    while (currentId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        Block* block = findBlock(state, currentId);
        if (!block)
            break;

        block->rect.x = posX;
        block->rect.y = posY + totalHeight;

        layoutNestedReportersInRow(state, block->slots, block->slotLocalRects, block->rect.x, block->rect.y, depth, maxDepth);

        if (block->kind == BlockKind::Container && block->viewMode == ContainerViewMode::Expanded)
        {
            if (block->branches.empty() && block->mutatorKind != "switch")
                block->branches.resize(1);

            if (block->mutatorKind == "switch" && block->branches.empty())
            {
                block->rect.h = block->headerHeight + getContainerFooterHeight(*block);
            }
            else
            {
                float containerHeight = block->headerHeight;
                for (std::size_t branchIndex = 0; branchIndex < block->branches.size(); branchIndex++)
                {
                    BlockBranch& branch = block->branches[branchIndex];
                    float barY      = block->rect.y;
                    float barHeight = block->headerHeight;

                    if (branchIndex > 0 || block->mutatorKind == "switch")
                    {
                        barY      = block->rect.y + containerHeight;
                        barHeight = branch.headerHeight;
                        layoutNestedReportersInRow(state, branch.slots, branch.slotLocalRects, block->rect.x, barY, depth, maxDepth);
                        containerHeight += branch.headerHeight;
                    }
                    branch.localOffsetY = containerHeight;

                    if (branch.isInline)
                    {
                        branch.innerHeight = 0.0f;
                        if (branch.firstChildId != -1)
                        {
                            if (Block* child = findBlock(state, branch.firstChildId))
                            {
                                float childY = barY + (barHeight - child->headerHeight) * 0.5f;
                                layoutChainDepth(state, branch.firstChildId, block->rect.x + branch.barWidth, childY, depth + 1, maxDepth);
                            }
                        }
                    }
                    else
                    {
                        float innerHeight = 0.0f;
                        if (branch.firstChildId != -1)
                        {
                            innerHeight = layoutChainDepth(
                                state, branch.firstChildId,
                                posX + kContainerSpineWidth,
                                posY + totalHeight + containerHeight,
                                depth + 1, maxDepth
                            );

                            int lastId = findLowestInChainId(state, branch.firstChildId);
                            if (const Block* lastBlock = findBlock(state, lastId); lastBlock && lastBlock->kind != BlockKind::Cap)
                                innerHeight += 5.8f;
                        }

                        innerHeight = std::max(kContainerMinimumInnerHeight, innerHeight);
                        branch.innerHeight = innerHeight;
                        containerHeight += innerHeight;
                    }
                }
                block->rect.h = containerHeight + getContainerFooterHeight(*block);
            }
        }
        else
        {
            float extraFooter = (block->kind == BlockKind::Reporter && isReporterMutatorExpanded(state, *block))
                ? kReporterMutatorFooterHeight
                : 0.0f;
            float extraEmbedH = (block->selected && isEmbeddableAssetBlock(*block)) ? 24.0f : 0.0f;
            block->rect.h = block->headerHeight + extraFooter + extraEmbedH;
        }

        totalHeight += block->rect.h;
        currentId = block->nextId;
    }

    return totalHeight;
}

static std::vector<int> extractSelectedSubtrees(EditorState& state, bool singleBlocksOnly)
{
    std::vector<int> selectedIds;
    std::unordered_set<int> selectedSet;

    for (int id : state.zOrder)
    {
        if (const Block* block = findBlock(state, id); block && block->selected)
        {
            selectedIds.push_back(id);
            selectedSet.insert(id);
        }
    }

    if (selectedIds.empty())
        return {};

    int maxSteps = int(state.blocks.size()) + 1;

    if (singleBlocksOnly)
    {
        struct SelectedChain { int headId; int tailId; };
        std::vector<SelectedChain> chains;

        for (int id : selectedIds)
        {
            const Block* block = findBlock(state, id);
            if (!block || (block->prevId != -1 && selectedSet.contains(block->prevId)))
                continue;

            int tailId = id;
            for (int step = 0; step < maxSteps; step++)
            {
                const Block* tail = findBlock(state, tailId);
                if (!tail || tail->nextId == -1 || !selectedSet.contains(tail->nextId))
                    break;
                tailId = tail->nextId;
            }
            chains.push_back({ id, tailId });
        }

        for (const SelectedChain& chain : chains)
        {
            Block* head = findBlock(state, chain.headId);
            Block* tail = findBlock(state, chain.tailId);
            if (!head || !tail)
                continue;

            int abovePrev   = head->prevId;
            int aboveParent = head->parentId;
            int branchIndex = head->parentBranchIndex;
            int belowNext   = tail->nextId;

            bool hasUnselectedPrev   = (abovePrev != -1 && !selectedSet.contains(abovePrev));
            bool hasUnselectedParent = (abovePrev == -1 && aboveParent != -1 && !selectedSet.contains(aboveParent));

            if (hasUnselectedPrev || hasUnselectedParent)
            {
                if (belowNext != -1)
                {
                    if (Block* below = findBlock(state, belowNext))
                        below->prevId = abovePrev;

                    if (hasUnselectedPrev)
                    {
                        if (Block* prev = findBlock(state, abovePrev))
                            prev->nextId = belowNext;
                    }
                    else if (Block* parent = findBlock(state, aboveParent);
                             parent && branchIndex >= 0 && branchIndex < int(parent->branches.size()) &&
                             parent->branches[branchIndex].firstChildId == chain.headId)
                    {
                        parent->branches[branchIndex].firstChildId = belowNext;
                    }
                    setParentForChain(state, belowNext, aboveParent, branchIndex);
                }
                else
                {
                    if (hasUnselectedPrev)
                    {
                        if (Block* prev = findBlock(state, abovePrev))
                            prev->nextId = -1;
                    }
                    else if (Block* parent = findBlock(state, aboveParent);
                             parent && branchIndex >= 0 && branchIndex < int(parent->branches.size()) &&
                             parent->branches[branchIndex].firstChildId == chain.headId)
                    {
                        parent->branches[branchIndex].firstChildId = -1;
                    }
                }

                head->prevId = -1;
                int currentId = chain.headId;
                for (int step = 0; currentId != -1 && step < maxSteps; step++)
                {
                    Block* current = findBlock(state, currentId);
                    if (!current)
                        break;
                    current->parentId          = -1;
                    current->parentBranchIndex = -1;
                    if (currentId == chain.tailId)
                        break;
                    currentId = current->nextId;
                }
                tail->nextId = -1;
            }
            else if (belowNext != -1)
            {
                tail->nextId = -1;
                if (Block* below = findBlock(state, belowNext))
                    below->prevId = -1;
                setParentForChain(state, belowNext, -1, -1);
            }
        }
    }
    else
    {
        for (int id : selectedIds)
        {
            bool hasSelectedAncestor = false;
            int probeId = id;
            for (int step = 0; step < maxSteps; step++)
            {
                const Block* probe = findBlock(state, probeId);
                if (!probe)
                    break;
                int upId = (probe->prevId != -1) ? probe->prevId : probe->parentId;
                if (upId == -1)
                    break;
                if (selectedSet.contains(upId))
                {
                    hasSelectedAncestor = true;
                    break;
                }
                probeId = upId;
            }

            if (!hasSelectedAncestor)
                detachFromAbove(state, id);
        }
    }

    std::vector<int> rootIds;
    for (int id : selectedIds)
    {
        const Block* block = findBlock(state, id);
        if (block && block->prevId == -1 && (block->parentId == -1 || !selectedSet.contains(block->parentId)))
            rootIds.push_back(id);
    }
    return rootIds;
}

#pragma endregion

#pragma region Selection & Pill Measurement

void selectSingleBlock(EditorState& state, int blockId)
{
    std::vector<int> changedIds;
    for (auto& [id, block] : state.blocks)
    {
        bool want = (id == blockId);
        if (block.selected != want)
        {
            block.selected = want;
            changedIds.push_back(id);
        }
    }
    for (int id : changedIds)
        markBlockAndAncestorsDirty(state, id);

    state.interaction.lastSelectedBlockId = findBlock(state, blockId) ? blockId : -1;
    state.interaction.selectionDirty      = true;
}

void selectWholeStack(EditorState& state, int blockId)
{
    std::vector<int> stackIds;
    collectStackIds(state, findRootId(state, blockId), stackIds);

    for (auto& [id, block] : state.blocks)
        block.selected = (std::find(stackIds.begin(), stackIds.end(), id) != stackIds.end());

    state.interaction.lastSelectedBlockId = blockId;
    state.interaction.selectionDirty      = true;
}

void selectAllBlocks(EditorState& state)
{
    state.interaction.lastSelectedBlockId = -1;
    for (int id : state.zOrder)
    {
        if (Block* block = findBlock(state, id); block && block->tabId == state.activeTabId)
        {
            block->selected = true;
            state.interaction.lastSelectedBlockId = id;
        }
    }
    state.interaction.selectionDirty = true;
}

void selectBlocksInBox(EditorState& state, const SDL_FRect& worldBox, const std::vector<int>* baseSelectedIds)
{
    std::unordered_set<int> baseSet;
    if (baseSelectedIds)
    {
        for (int id : *baseSelectedIds)
            baseSet.insert(id);
    }

    state.interaction.lastSelectedBlockId = -1;
    for (int id : state.zOrder)
    {
        if (Block* block = findBlock(state, id))
        {
            if (isBlockHiddenByFoldedAncestor(state, id) || block->tabId != state.activeTabId)
            {
                block->selected = false;
                continue;
            }
            block->selected = baseSet.contains(id) || hitTestBlockBox(*block, worldBox);
            if (block->selected)
                state.interaction.lastSelectedBlockId = id;
        }
    }
    state.interaction.selectionDirty = true;
}

void clearSelection(EditorState& state)
{
    std::vector<int> changedIds;
    for (auto& [id, block] : state.blocks)
    {
        if (block.selected)
        {
            block.selected = false;
            changedIds.push_back(id);
        }
    }
    for (int id : changedIds)
        markBlockAndAncestorsDirty(state, id);

    state.interaction.lastSelectedBlockId = -1;
    state.interaction.selectionDirty      = true;
}

int countSelectedBlocks(const EditorState& state)
{
    int count = 0;
    for (const auto& [id, block] : state.blocks)
    {
        if (block.selected)
            count++;
    }
    return count;
}

static void measureBlockPartsDepth(EditorState& state, Block& block, ImFont* blockFont, int depth, int maxDepth);

static void measureFormattedRow(
    EditorState& state,
    const std::string& displayFormat,
    const std::vector<ArgumentSlot>& slots,
    const Block* ownerBlock,
    bool isHat,
    bool isReporter,
    ImFont* blockFont,
    float paddingX,
    float baseHeight,
    float defaultPillHeight,
    std::vector<std::string>& outStaticParts,
    std::vector<float>& outStaticLocalX,
    std::vector<SDL_FRect>& outSlotRects,
    float& outRowWidth,
    float& outRowHeight,
    int depth,
    int maxDepth)
{
    splitFormatParts(displayFormat, outStaticParts);
    outStaticLocalX.resize(outStaticParts.size());
    outSlotRects.resize(slots.size());

    auto measureWidth = [&](const std::string& text) -> float {
        if (text.empty() || !blockFont)
            return 0.0f;
        return blockFont->CalcTextSizeA(16.0f, FLT_MAX, 0.0f, text.c_str(), text.c_str() + text.size()).x + 2.0f;
    };

    std::vector<float> slotWidths(slots.size(), 28.0f);
    std::vector<float> slotHeights(slots.size(), defaultPillHeight);
    float maxSlotHeight = defaultPillHeight;

    for (std::size_t index = 0; index < slots.size(); index++)
    {
        const ArgumentSlot& slot = slots[index];
        if (slot.reporterBlockId != -1 && depth < maxDepth)
        {
            if (Block* reporter = findBlock(state, slot.reporterBlockId))
            {
                if (reporter->partsNeedToUpdate)
                    measureBlockPartsDepth(state, *reporter, blockFont, depth + 1, maxDepth);
                slotWidths[index]  = reporter->rect.w;
                slotHeights[index] = reporter->rect.h;
                maxSlotHeight      = std::max(maxSlotHeight, slotHeights[index]);
                continue;
            }
        }

        std::string displayText = formatSlotLiteralForDisplay(state, slot);
        const std::string& tag  = slot.expectedTypeName;
        if (tag == "__MATH_OPEN__" || tag == "__MATH_CLOSE__" || tag == "__MATH_COMMA__")
        {
            slotWidths[index]  = std::max(14.0f, measureWidth(displayText) + 6.0f);
            slotHeights[index] = defaultPillHeight;
            continue;
        }

        const FieldSpec* field = (ownerBlock != nullptr) ? getBlockFieldSpec(state, *ownerBlock, int(index)) : nullptr;
        bool isDropdown = (field && field->kind == FieldKind::Dropdown);
        SDL_Color dummySwatch{};
        bool hasSwatch = (slot.expectedType == ValueType::Color) &&
                         tryResolvePillColorSwatch(state, field, displayText, dummySwatch);

        float basePadding  = (slot.expectedType == ValueType::Bool) ? 24.0f : 14.0f;
        float extraWidth   = (isDropdown ? 16.0f : 0.0f) + (hasSwatch ? 14.0f : 0.0f);
        slotWidths[index]  = std::max(28.0f, measureWidth(displayText) + basePadding + extraWidth);
        slotHeights[index] = defaultPillHeight;
    }

    float minVerticalPadding = isReporter ? 8.0f : 12.0f;
    outRowHeight = std::max(baseHeight, maxSlotHeight + minVerticalPadding);
    float hatBias = isHat ? 4.0f : 0.0f;

    float currentX = paddingX;
    for (int index = 0; index < int(outStaticParts.size()); index++)
    {
        outStaticLocalX[index] = currentX;
        currentX += measureWidth(outStaticParts[index]);

        if (index < int(slots.size()))
        {
            currentX += 4.0f;
            float pillY = (outRowHeight - slotHeights[index]) * 0.5f + hatBias;
            outSlotRects[index] = { currentX, pillY, slotWidths[index], slotHeights[index] };
            currentX += slotWidths[index] + 4.0f;
        }
    }

    outRowWidth = currentX + paddingX;
}

static void measureBlockPartsDepth(EditorState& state, Block& block, ImFont* blockFont, int depth, int maxDepth)
{
    if (depth >= maxDepth)
        return;

    const std::string& activeFormat = getBlockDisplayFormat(state, block);
    bool isHat       = (block.kind == BlockKind::Hat);
    bool isReporter  = (block.kind == BlockKind::Reporter);
    bool isContainer = (block.kind == BlockKind::Container);
    float paddingX   = isContainer ? 28.0f : (isReporter ? 12.0f : 14.0f);
    float baseHeight = getBlockHeaderHeight(block.kind);
    float pillHeight = isReporter ? 22.0f : 24.0f;

    float rowWidth  = 0.0f;
    float rowHeight = baseHeight;
    measureFormattedRow(
        state, activeFormat, block.slots, &block, isHat, isReporter, blockFont,
        paddingX, baseHeight, pillHeight,
        block.staticParts, block.staticLocalX, block.slotLocalRects,
        rowWidth, rowHeight, depth, maxDepth
    );

    block.headerHeight = rowHeight;
    block.label        = buildBlockCode(activeFormat, collectSlotTexts(state, block.slots));

    float maxWidth = rowWidth;
    if (isContainer)
    {
        if (block.viewMode == ContainerViewMode::Folded)
        {
            maxWidth += 68.0f;
        }
        else if (block.mutatorKind == "switch" && block.branches.empty())
        {
            if (block.selected)
                maxWidth = std::max(maxWidth, 212.0f);
        }
        else
        {
            if (block.branches.empty() && block.mutatorKind != "switch")
                block.branches.resize(1);

            if (!block.branches.empty() && block.mutatorKind != "switch")
            {
                bool supportsInline = block.branches[0].isInline || canBranchUseInlineMode(state, block, 0);
                block.branches[0].barWidth = std::max(76.0f, rowWidth + (supportsInline ? 22.0f : 0.0f));
                maxWidth = std::max(maxWidth, block.branches[0].barWidth);
            }

            if (block.mutatorKind == "if" || block.mutatorKind == "switch")
                maxWidth = std::max(maxWidth, block.selected ? 212.0f : 120.0f);

            std::size_t firstBarIndex = (block.mutatorKind == "switch") ? 0 : 1;
            for (std::size_t branchIndex = firstBarIndex; branchIndex < block.branches.size(); branchIndex++)
            {
                BlockBranch& branch = block.branches[branchIndex];
                float minBarHeight = branch.isInline ? kBlockHeight : 34.0f;
                float branchWidth = 0.0f, branchHeight = minBarHeight;
                measureFormattedRow(
                    state, getBranchDisplayFormat(state, branch), branch.slots, nullptr, false, false, blockFont,
                    kContainerSpineWidth + 10.0f, minBarHeight, 22.0f,
                    branch.staticParts, branch.staticLocalX, branch.slotLocalRects,
                    branchWidth, branchHeight, depth, maxDepth
                );
                branch.headerHeight = branchHeight;

                bool canInline = (block.mutatorKind == "if") && (branch.isInline || canBranchUseInlineMode(state, block, int(branchIndex)));
                float buttonPadding = (block.mutatorKind == "if" || block.mutatorKind == "switch") ? (canInline ? 88.0f : 64.0f) : 10.0f;
                branch.barWidth = std::max(100.0f, branchWidth + buttonPadding);
                maxWidth = std::max(maxWidth, branch.barWidth);
            }
        }
    }

    bool showRepFooter = isReporter && isReporterMutatorExpanded(state, block);
    float reporterFooterH = showRepFooter ? kReporterMutatorFooterHeight : 0.0f;
    if (showRepFooter)
    {
        float minFooterW = (block.templateId == "cpp.logic_expr") ? 216.0f : 156.0f;
        maxWidth = std::max(maxWidth, minFooterW);
    }

    bool showAssetFooter = (block.selected && isEmbeddableAssetBlock(block));
    if (showAssetFooter)
        maxWidth = std::max(maxWidth, 128.0f);

    block.rect.w = std::max(isReporter ? 48.0f : 76.0f, maxWidth);
    if (!isContainer || block.viewMode != ContainerViewMode::Expanded)
        block.rect.h = block.headerHeight + reporterFooterH + (showAssetFooter ? 24.0f : 0.0f);
    block.partsNeedToUpdate = false;
}

void measureBlockParts(EditorState& state, Block& block, ImFont* blockFont)
{
    measureBlockPartsDepth(state, block, blockFont, 0, int(state.blocks.size()) + 1);
}

#pragma endregion

#pragma region Script Tabs

ScriptTab* findTabById(EditorState& state, int tabId)
{
    for (ScriptTab& tab : state.tabs)
    {
        if (tab.id == tabId)
            return &tab;
    }
    return nullptr;
}

const ScriptTab* findTabById(const EditorState& state, int tabId)
{
    for (const ScriptTab& tab : state.tabs)
    {
        if (tab.id == tabId)
            return &tab;
    }
    return nullptr;
}

void syncActiveTabCamera(EditorState& state)
{
    if (ScriptTab* tab = findTabById(state, state.activeTabId))
    {
        tab->cameraX = state.camera.x;
        tab->cameraY = state.camera.y;
        tab->zoom    = state.camera.zoom;
    }
}

void switchActiveTab(EditorState& state, int newTabId)
{
    if (newTabId == state.activeTabId || !findTabById(state, newTabId))
        return;

    clearActivePillEdit(state);
    clearSelection(state);
    state.interaction.hoveredBlockId               = -1;
    state.interaction.pendingDragBlockId           = -1;
    state.interaction.pendingDeselectBlockId       = -1;
    state.interaction.pendingCollapseSelectBlockId = -1;
    state.interaction.boxSelectActive              = false;
    state.interaction.boxSelectBaseIds.clear();

    syncActiveTabCamera(state);
    state.activeTabId = newTabId;

    if (const ScriptTab* nextTab = findTabById(state, newTabId))
    {
        state.camera.x    = nextTab->cameraX;
        state.camera.y    = nextTab->cameraY;
        state.camera.zoom = nextTab->zoom;
    }
}

int createScriptTab(EditorState& state, const std::string& name)
{
    pushCurrentUndoSnapshot(state);
    syncActiveTabCamera(state);

    int newId = state.nextTabId++;
    std::string finalName = name;
    if (finalName.empty())
    {
        std::string prefix = translateText(state, "tab.default_prefix", "Script");
        std::unordered_set<std::string> usedNames;
        for (const ScriptTab& tab : state.tabs)
            usedNames.insert(tab.name);

        int number = 1;
        while (usedNames.contains(prefix + " " + std::to_string(number)))
            number++;
        finalName = prefix + " " + std::to_string(number);
    }

    state.tabs.push_back({ newId, finalName, 0.0f, 0.0f, 1.0f });
    switchActiveTab(state, newId);
    markCodeNeedToUpdate(state);
    return newId;
}

void renameScriptTab(EditorState& state, int tabId, const std::string& newName)
{
    if (newName.empty())
        return;

    ScriptTab* tab = findTabById(state, tabId);
    if (!tab || tab->name == newName)
        return;

    pushCurrentUndoSnapshot(state);
    tab->name = newName;
    markCodeNeedToUpdate(state);
}

int duplicateScriptTab(EditorState& state, int sourceTabId)
{
    const ScriptTab* sourceTab = findTabById(state, sourceTabId);
    if (!sourceTab)
        return -1;

    pushCurrentUndoSnapshot(state);
    syncActiveTabCamera(state);

    std::string newName = sourceTab->name + " " + translateText(state, "tab.copy_suffix", "Copy");
    float copyCameraX = sourceTab->cameraX;
    float copyCameraY = sourceTab->cameraY;
    float copyZoom    = sourceTab->zoom;

    int newTabId = state.nextTabId++;
    auto insertPos = std::find_if(state.tabs.begin(), state.tabs.end(),
        [&](const ScriptTab& tab) { return tab.id == sourceTabId; });
    if (insertPos != state.tabs.end())
        ++insertPos;
    state.tabs.insert(insertPos, { newTabId, newName, copyCameraX, copyCameraY, copyZoom });

    std::unordered_map<int, int> oldToNewId;
    std::vector<int> clonedIds;
    for (int id : state.zOrder)
    {
        const Block* source = findBlock(state, id);
        if (!source || source->tabId != sourceTabId)
            continue;

        int newId = state.nextBlockId++;
        oldToNewId[id] = newId;
        clonedIds.push_back(newId);

        Block copy = *source;
        copy.id       = newId;
        copy.tabId    = newTabId;
        copy.selected = false;
        state.blocks[newId] = std::move(copy);
    }

    for (int newId : clonedIds)
        state.zOrder.push_back(newId);

    auto remapId = [&](int oldId) -> int {
        auto iterator = oldToNewId.find(oldId);
        return (iterator != oldToNewId.end()) ? iterator->second : -1;
    };

    for (int newId : clonedIds)
    {
        Block& block = state.blocks[newId];
        block.nextId   = remapId(block.nextId);
        block.prevId   = remapId(block.prevId);
        block.parentId = remapId(block.parentId);
        for (ArgumentSlot& slot : block.slots)
            slot.reporterBlockId = remapId(slot.reporterBlockId);
        for (BlockBranch& branch : block.branches)
        {
            branch.firstChildId = remapId(branch.firstChildId);
            for (ArgumentSlot& slot : branch.slots)
                slot.reporterBlockId = remapId(slot.reporterBlockId);
        }
    }

    switchActiveTab(state, newTabId);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
    return newTabId;
}

void moveScriptTab(EditorState& state, int tabId, int delta)
{
    int index = -1;
    for (int i = 0; i < int(state.tabs.size()); i++)
    {
        if (state.tabs[i].id == tabId) { index = i; break; }
    }

    int targetIndex = index + delta;
    if (index < 0 || targetIndex < 0 || targetIndex >= int(state.tabs.size()))
        return;

    pushCurrentUndoSnapshot(state);
    std::swap(state.tabs[index], state.tabs[targetIndex]);
    markCodeNeedToUpdate(state);
}

void deleteScriptTab(EditorState& state, int tabId)
{
    if (state.tabs.size() <= 1)
        return;

    int index = -1;
    for (int i = 0; i < int(state.tabs.size()); i++)
    {
        if (state.tabs[i].id == tabId) { index = i; break; }
    }
    if (index < 0)
        return;

    pushCurrentUndoSnapshot(state);

    if (const Block* editBlock = findBlock(state, state.textEdit.editingBlockId); editBlock && editBlock->tabId == tabId)
        clearActivePillEdit(state);
    if (state.renamingTabId == tabId)
        state.renamingTabId = -1;

    std::erase_if(state.zOrder, [&](int id) {
        const Block* block = findBlock(state, id);
        return !block || block->tabId == tabId;
    });
    std::erase_if(state.blocks, [&](const auto& pair) {
        return pair.second.tabId == tabId;
    });

    state.tabs.erase(state.tabs.begin() + index);

    if (state.activeTabId == tabId)
    {
        int fallbackIndex = std::min(index, int(state.tabs.size()) - 1);
        state.activeTabId = state.tabs[fallbackIndex].id;
        state.camera.x    = state.tabs[fallbackIndex].cameraX;
        state.camera.y    = state.tabs[fallbackIndex].cameraY;
        state.camera.zoom = state.tabs[fallbackIndex].zoom;
    }

    clearSelection(state);
    state.interaction.hoveredBlockId = -1;
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

static void centerMovedRootsInTabView(EditorState& state, const std::vector<int>& rootIds, int targetTabId)
{
    const ScriptTab* targetTab = findTabById(state, targetTabId);
    if (!targetTab || rootIds.empty())
        return;

    layoutAllBlocks(state);

    bool first = true;
    float minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
    for (int rootId : rootIds)
    {
        std::vector<int> ids;
        collectStackIds(state, rootId, ids);
        for (int id : ids)
        {
            const Block* block = findBlock(state, id);
            if (!block)
                continue;
            if (first)
            {
                minX = block->rect.x; minY = block->rect.y;
                maxX = block->rect.x + block->rect.w; maxY = block->rect.y + block->rect.h;
                first = false;
            }
            else
            {
                minX = std::min(minX, block->rect.x);
                minY = std::min(minY, block->rect.y);
                maxX = std::max(maxX, block->rect.x + block->rect.w);
                maxY = std::max(maxY, block->rect.y + block->rect.h);
            }
        }
    }
    if (first)
        return;

    float deltaX = 48.0f - minX;
    float deltaY = 36.0f - minY;
    if (state.interaction.canvasSize.x > 20.0f && state.interaction.canvasSize.y > 20.0f)
    {
        float dpiScale      = std::max(0.1f, ImGui::GetStyle().FontScaleDpi);
        float effectiveZoom = targetTab->zoom * dpiScale;
        float visibleWidth  = state.interaction.canvasSize.x / effectiveZoom;
        float visibleHeight = state.interaction.canvasSize.y / effectiveZoom;
        float boxWidth      = maxX - minX;
        float boxHeight     = maxY - minY;

        deltaX = (targetTab->cameraX + visibleWidth * 0.5f - boxWidth * 0.5f) - minX;
        deltaY = (boxHeight > visibleHeight * 0.85f)
            ? ((targetTab->cameraY + 28.0f / effectiveZoom) - minY)
            : ((targetTab->cameraY + visibleHeight * 0.5f - boxHeight * 0.5f) - minY);
    }

    for (int rootId : rootIds)
    {
        if (Block* root = findBlock(state, rootId))
        {
            root->rect.x += deltaX;
            root->rect.y += deltaY;
        }
    }
    layoutAllBlocks(state);
}

void moveStackToTab(EditorState& state, int blockId, int targetTabId)
{
    if (!findTabById(state, targetTabId) || !findBlock(state, blockId))
        return;

    int rootId = findRootId(state, blockId);
    const Block* root = findBlock(state, rootId);
    if (!root || root->tabId == targetTabId)
        return;

    pushCurrentUndoSnapshot(state);

    std::vector<int> stackIds;
    collectStackIds(state, rootId, stackIds);
    for (int id : stackIds)
    {
        if (id == state.textEdit.editingBlockId)
            clearActivePillEdit(state);
        if (Block* block = findBlock(state, id))
        {
            block->tabId    = targetTabId;
            block->selected = false;
        }
    }

    centerMovedRootsInTabView(state, { rootId }, targetTabId);
    bringStackToFront(state, rootId);
    state.interaction.lastSelectedBlockId = -1;
    state.interaction.hoveredBlockId      = -1;
    state.interaction.selectionDirty      = true;
    markCodeNeedToUpdate(state);
}

void moveSelectedToTab(EditorState& state, int targetTabId)
{
    if (!findTabById(state, targetTabId) || countSelectedBlocks(state) <= 0)
        return;

    pushCurrentUndoSnapshot(state);

    std::vector<int> rootIds = extractSelectedSubtrees(state, false);
    for (int rootId : rootIds)
    {
        std::vector<int> stackIds;
        collectStackIds(state, rootId, stackIds);
        for (int id : stackIds)
        {
            if (id == state.textEdit.editingBlockId)
                clearActivePillEdit(state);
            if (Block* block = findBlock(state, id))
            {
                block->tabId    = targetTabId;
                block->selected = false;
            }
        }
    }

    centerMovedRootsInTabView(state, rootIds, targetTabId);
    for (int rootId : rootIds)
        bringStackToFront(state, rootId);

    state.interaction.lastSelectedBlockId = -1;
    state.interaction.hoveredBlockId      = -1;
    state.interaction.selectionDirty      = true;
    markCodeNeedToUpdate(state);
}

void transferDraggedStacksToTab(EditorState& state, int targetTabId, ImVec2 mouseWorldInNewTab)
{
    if (state.interaction.draggedBlockId == -1 || targetTabId == state.activeTabId || !findTabById(state, targetTabId))
        return;

    for (const DraggedStackRoot& draggedRoot : state.interaction.draggedRoots)
    {
        std::vector<int> stackIds;
        collectStackIds(state, draggedRoot.rootId, stackIds);
        for (int id : stackIds)
        {
            if (Block* block = findBlock(state, id))
                block->tabId = targetTabId;
        }
    }

    syncActiveTabCamera(state);
    state.activeTabId = targetTabId;
    if (const ScriptTab* nextTab = findTabById(state, targetTabId))
    {
        state.camera.x    = nextTab->cameraX;
        state.camera.y    = nextTab->cameraY;
        state.camera.zoom = nextTab->zoom;
    }

    for (const DraggedStackRoot& draggedRoot : state.interaction.draggedRoots)
    {
        if (Block* root = findBlock(state, draggedRoot.rootId))
        {
            root->rect.x = mouseWorldInNewTab.x - draggedRoot.grabOffset.x;
            root->rect.y = mouseWorldInNewTab.y - draggedRoot.grabOffset.y;
        }
    }

    layoutAllBlocks(state);
    for (const DraggedStackRoot& draggedRoot : state.interaction.draggedRoots)
        bringStackToFront(state, draggedRoot.rootId);
    markCodeNeedToUpdate(state);
}

#pragma endregion

#pragma region Block Actions & Mutators

void bringStackToFront(EditorState& state, int rootId)
{
    std::vector<int> stackIds;
    collectStackIds(state, rootId, stackIds);

    std::erase_if(state.zOrder, [&](int id) {
        return std::find(stackIds.begin(), stackIds.end(), id) != stackIds.end();
    });
    for (int id : stackIds)
        state.zOrder.push_back(id);
}

void layoutAllBlocks(EditorState& state)
{
    int maxDepth = int(state.blocks.size()) + 1;
    for (int id : state.zOrder)
    {
        Block* block = findBlock(state, id);
        if (block && block->prevId == -1 && block->parentId == -1)
            layoutChainDepth(state, block->id, block->rect.x, block->rect.y, 0, maxDepth);
    }
}

int spawnBlock(EditorState& state, const BlockTemplate& blockTemplate, float posX, float posY)
{
    int id = state.nextBlockId++;
    Block& block = state.blocks[id];

    block.id                = id;
    block.tabId             = state.activeTabId;
    block.templateId        = blockTemplate.id;
    block.packId            = blockTemplate.packId;
    block.color             = blockTemplate.color;
    block.codeFormat        = blockTemplate.codeFormat;
    block.easyFormat        = blockTemplate.easyFormat;
    block.cppFormat         = blockTemplate.cppFormat;
    block.cppHeaderLines    = blockTemplate.cppHeaderLines;
    block.cppFooterLines    = blockTemplate.cppFooterLines;
    block.returnType        = blockTemplate.returnType;
    block.returnNumericKind = blockTemplate.returnNumericKind;
    block.returnTypeName    = blockTemplate.returnTypeName;
    block.needsParentheses  = blockTemplate.needsParentheses;
    block.mutatorKind       = blockTemplate.mutatorKind;
    block.info              = blockTemplate.info;
    block.docUrl            = blockTemplate.docUrl;
    block.kind              = blockTemplate.kind;

    block.slots.resize(blockTemplate.defaultArguments.size());
    for (std::size_t index = 0; index < blockTemplate.defaultArguments.size(); index++)
    {
        ArgumentSlot& slot = block.slots[index];
        slot.literal       = blockTemplate.defaultArguments[index];
        slot.shadowLiteral = slot.literal;
        if (index < blockTemplate.fields.size())
        {
            slot.expectedType     = blockTemplate.fields[index].valueType;
            slot.numericKind      = blockTemplate.fields[index].numericKind;
            slot.expectedTypeName = blockTemplate.fields[index].typeName;
            slot.acceptsReporter  = blockTemplate.fields[index].acceptsReporter;
        }
    }

    if (blockTemplate.kind == BlockKind::Container)
    {
        BlockBranch mainBranch;
        if (blockTemplate.mutatorKind == "switch")
        {
            mainBranch.kind         = BranchKind::Case;
            mainBranch.codeFormat   = "case {}";
            mainBranch.easyFormat   = "when {}";
            mainBranch.cppFormat    = "case {}";
            mainBranch.blockOpen    = ": {";
            mainBranch.blockClose   = "} break;";
            mainBranch.slots        = { { "0", "0", -1, ValueType::Comparable, NumericKind::Int, "", true } };
            mainBranch.headerHeight = 34.0f;
        }
        else
        {
            mainBranch.kind = BranchKind::Main;
        }
        mainBranch.innerHeight = kContainerMinimumInnerHeight;
        block.branches.push_back(std::move(mainBranch));
    }

    block.headerHeight      = getBlockHeaderHeight(blockTemplate.kind);
    block.label             = buildBlockCode(getBlockDisplayFormat(state, block), collectSlotTexts(state, block.slots));
    block.partsNeedToUpdate = true;
    block.rect = {
        posX, posY,
        std::max(72.0f, float(block.label.size()) * 8.0f + 28.0f),
        (blockTemplate.kind == BlockKind::Container)
            ? (block.headerHeight + kContainerMinimumInnerHeight + kContainerFooterHeight)
            : block.headerHeight
    };
    block.isEntry           = blockTemplate.isEntry;
    block.isTopLevel        = blockTemplate.isTopLevel;
    block.isFunction        = blockTemplate.isFunction;
    block.topLevelPriority  = blockTemplate.topLevelPriority;
    block.emitsCode         = blockTemplate.emitsCode;
    block.blockOpen         = blockTemplate.blockOpen;
    block.blockClose        = blockTemplate.blockClose;
    block.parentBranchIndex = -1;
    block.parentSlotIndex   = -1;

    state.zOrder.push_back(id);
    markCodeNeedToUpdate(state);
    return id;
}

int spawnDynamicSymbolBlock(EditorState& state, const DynamicSymbolItem& symbol, float posX, float posY)
{
    const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, symbol.templateId);
    if (!blockTemplate)
        return -1;

    int id = spawnBlock(state, *blockTemplate, posX, posY);
    if (Block* block = findBlock(state, id))
    {
        block->returnType        = symbol.returnType;
        block->returnNumericKind = symbol.numericKind;
        block->returnTypeName    = symbol.typeName;
        block->info              = symbol.info;
        setBlockArguments(state, id, symbol.arguments);
    }
    return id;
}

void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    if (block->slots.size() < newArguments.size())
        block->slots.resize(newArguments.size());

    for (std::size_t index = 0; index < newArguments.size(); index++)
    {
        block->slots[index].literal = std::move(newArguments[index]);
        if (block->slots[index].reporterBlockId == -1)
            block->slots[index].shadowLiteral = block->slots[index].literal;
    }

    block->label             = buildBlockCode(getBlockDisplayFormat(state, *block), collectSlotTexts(state, block->slots));
    block->partsNeedToUpdate = true;
    markCodeNeedToUpdate(state);
}

void setBlockSlotLiteral(EditorState& state, int blockId, int slotIndex, const std::string& value, int branchIndex)
{
    Block* block = findBlock(state, blockId);
    std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
    if (!block || !slots || slotIndex < 0 || slotIndex >= int(slots->size()))
        return;

    (*slots)[slotIndex].literal = value;
    if ((*slots)[slotIndex].reporterBlockId == -1)
        (*slots)[slotIndex].shadowLiteral = value;

    if (branchIndex < 0)
        block->label = buildBlockCode(getBlockDisplayFormat(state, *block), collectSlotTexts(state, block->slots));
    markBlockAndAncestorsDirty(state, blockId);
    markCodeNeedToUpdate(state);
}

void spawnTemplateInCenter(EditorState& state, const BlockTemplate& blockTemplate, ImVec2 worldCenter)
{
    pushCurrentUndoSnapshot(state);
    int newId = spawnBlock(state, blockTemplate, worldCenter.x - 100.0f, worldCenter.y - (kBlockHeight * 0.5f));
    layoutAllBlocks(state);
    bringStackToFront(state, newId);
    selectSingleBlock(state, newId);
    state.interaction.hoveredBlockId = newId;
}

void deleteSelectedBlocks(EditorState& state, bool deleteFollowingStack)
{
    std::vector<int> selectedIds;
    for (int id : state.zOrder)
    {
        if (const Block* block = findBlock(state, id); block && block->selected)
            selectedIds.push_back(id);
    }
    if (selectedIds.empty())
        return;

    pushCurrentUndoSnapshot(state);

    std::vector<int> allDeleteIds;
    std::vector<int> releasedRoots;
    for (int id : selectedIds)
    {
        if (std::find(allDeleteIds.begin(), allDeleteIds.end(), id) != allDeleteIds.end())
            continue;

        if (deleteFollowingStack)
        {
            detachFromAbove(state, id);
            collectStackIds(state, id, allDeleteIds);
        }
        else
        {
            removeBlockAndSpliceItsStack(state, id, true, &releasedRoots);
            allDeleteIds.push_back(id);
        }
    }

    std::sort(allDeleteIds.begin(), allDeleteIds.end());
    allDeleteIds.erase(std::unique(allDeleteIds.begin(), allDeleteIds.end()), allDeleteIds.end());

    for (int id : allDeleteIds)
    {
        if (id == state.textEdit.editingBlockId)
            clearActivePillEdit(state);
        if (deleteFollowingStack)
            unlinkBlockCompletely(state, id);
        state.blocks.erase(id);
    }

    std::erase_if(state.zOrder, [&](int id) {
        return std::find(allDeleteIds.begin(), allDeleteIds.end(), id) != allDeleteIds.end();
    });

    state.interaction.hoveredBlockId      = -1;
    state.interaction.draggedBlockId      = -1;
    state.interaction.draggedSnapBlockId  = -1;
    state.interaction.draggedRoots.clear();
    state.interaction.lastSelectedBlockId = -1;
    state.interaction.pendingDragBlockId  = -1;
    state.interaction.selectionDirty      = true;

    markCodeNeedToUpdate(state);
    layoutAllBlocks(state);

    for (int id : state.zOrder)
    {
        if (const Block* block = findBlock(state, id); block && block->prevId == -1 && block->parentId == -1)
            bringStackToFront(state, id);
    }
    for (int releasedId : releasedRoots)
    {
        if (state.blocks.contains(releasedId))
            bringStackToFront(state, releasedId);
    }
}

void deleteStackById(EditorState& state, int rootId, bool recordUndo)
{
    std::vector<int> toDeleteIds;
    collectStackIds(state, rootId, toDeleteIds);
    if (toDeleteIds.empty())
        return;

    if (recordUndo)
        pushCurrentUndoSnapshot(state);

    for (int id : toDeleteIds)
    {
        if (id == state.textEdit.editingBlockId)
            clearActivePillEdit(state);
        unlinkBlockCompletely(state, id);
        state.blocks.erase(id);
    }

    std::erase_if(state.zOrder, [&](int id) {
        return std::find(toDeleteIds.begin(), toDeleteIds.end(), id) != toDeleteIds.end();
    });

    state.interaction.hoveredBlockId      = -1;
    state.interaction.lastSelectedBlockId = -1;
    state.interaction.pendingDragBlockId  = -1;
    state.interaction.selectionDirty      = true;

    markCodeNeedToUpdate(state);
    layoutAllBlocks(state);
}

void pullOutSingleBlock(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    pushCurrentUndoSnapshot(state);
    removeBlockAndSpliceItsStack(state, blockId, false);
    block->rect.x += 36.0f;
    block->rect.y += 10.0f;

    layoutAllBlocks(state);
    bringStackToFront(state, blockId);
    selectSingleBlock(state, blockId);
    markCodeNeedToUpdate(state);
}

void pullOutSelectedBlocks(EditorState& state)
{
    if (countSelectedBlocks(state) <= 0)
        return;

    pushCurrentUndoSnapshot(state);
    std::vector<int> rootIds = extractSelectedSubtrees(state, true);
    for (int rootId : rootIds)
    {
        if (Block* root = findBlock(state, rootId))
        {
            root->rect.x += 36.0f;
            root->rect.y += 10.0f;
        }
    }

    layoutAllBlocks(state);
    for (int rootId : rootIds)
        bringStackToFront(state, rootId);
    markCodeNeedToUpdate(state);
}

void splitStackAbove(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    pushCurrentUndoSnapshot(state);
    detachFromAbove(state, blockId);
    block->rect.x += 36.0f;
    block->rect.y += 10.0f;

    layoutAllBlocks(state);
    bringStackToFront(state, blockId);
    selectWholeStack(state, blockId);
    markCodeNeedToUpdate(state);
}

void beginDraggingBlock(EditorState& state, int clickedBlockId, ImVec2 worldClickPosition, bool singleBlockOnly)
{
    Block* block = findBlock(state, clickedBlockId);
    if (!block)
        return;

    block->selected = true;
    state.interaction.grabOffset = { worldClickPosition.x - block->rect.x, worldClickPosition.y - block->rect.y };

    if (singleBlockOnly)
        removeBlockAndSpliceItsStack(state, clickedBlockId, false);
    else
        detachFromAbove(state, clickedBlockId);

    bringStackToFront(state, clickedBlockId);

    state.interaction.draggedRoots        = { { clickedBlockId, state.interaction.grabOffset } };
    state.interaction.draggedBlockId      = clickedBlockId;
    state.interaction.draggedSnapBlockId  = clickedBlockId;
    state.interaction.hoveredBlockId      = clickedBlockId;
    state.interaction.lastSelectedBlockId = clickedBlockId;
    state.interaction.selectionDirty      = true;

    // Re-measure immediately so Math/Logic reporters snap back to their sleek Capsule/Hexagon shape mid-drag
    markBlockAndAncestorsDirty(state, clickedBlockId);
    measureBlockParts(state, *block, state.blockFont);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void beginDraggingSelection(EditorState& state, int primaryBlockId, ImVec2 worldClickPosition, bool singleBlocksOnly)
{
    Block* primary = findBlock(state, primaryBlockId);
    if (!primary)
        return;

    primary->selected = true;
    if (countSelectedBlocks(state) <= 1)
    {
        beginDraggingBlock(state, primaryBlockId, worldClickPosition, singleBlocksOnly);
        return;
    }

    std::vector<int> rootIds = extractSelectedSubtrees(state, singleBlocksOnly);
    if (rootIds.empty())
    {
        beginDraggingBlock(state, primaryBlockId, worldClickPosition, singleBlocksOnly);
        return;
    }

    layoutAllBlocks(state);
    state.interaction.draggedRoots.clear();
    for (int rootId : rootIds)
    {
        bringStackToFront(state, rootId);
        if (const Block* root = findBlock(state, rootId))
            state.interaction.draggedRoots.push_back({ rootId, { worldClickPosition.x - root->rect.x, worldClickPosition.y - root->rect.y } });
    }

    state.interaction.grabOffset          = { worldClickPosition.x - primary->rect.x, worldClickPosition.y - primary->rect.y };
    state.interaction.draggedBlockId      = primaryBlockId;
    state.interaction.hoveredBlockId      = primaryBlockId;
    state.interaction.lastSelectedBlockId = primaryBlockId;
    state.interaction.draggedSnapBlockId  = (primary->prevId == -1 && primary->parentId == -1) ? primaryBlockId : -1;
    state.interaction.selectionDirty      = true;

    // Collapse any selected Math/Logic reporters in the drag set immediately to their Capsule/Hexagon shape
    for (const DraggedStackRoot& draggedRoot : state.interaction.draggedRoots)
    {
        if (Block* root = findBlock(state, draggedRoot.rootId))
        {
            markBlockAndAncestorsDirty(state, root->id);
            measureBlockParts(state, *root, state.blockFont);
        }
    }
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void snapDraggedBlock(EditorState& state)
{
    int snapSourceId = (state.interaction.draggedSnapBlockId != -1)
        ? state.interaction.draggedSnapBlockId
        : state.interaction.draggedBlockId;
    SnapTarget snap = findSnapTarget(state, snapSourceId);
    if (!snap.valid)
        return;

    Block* dragged = findBlock(state, snapSourceId);
    Block* target  = findBlock(state, snap.targetId);
    int lowestId   = findLowestInChainId(state, snapSourceId);
    Block* lowest  = findBlock(state, lowestId);
    if (!dragged || !target || !lowest)
        return;

    if (snap.insideContainer)
    {
        if (target->branches.empty())
            target->branches.resize(1);
        int branchIndex = std::clamp(snap.branchIndex, 0, int(target->branches.size()) - 1);
        int oldFirstId  = target->branches[branchIndex].firstChildId;

        target->branches[branchIndex].firstChildId = snapSourceId;
        dragged->prevId = -1;
        setParentForChain(state, snapSourceId, snap.targetId, branchIndex);

        if (oldFirstId != -1)
        {
            lowest->nextId = oldFirstId;
            if (Block* oldFirst = findBlock(state, oldFirstId))
                oldFirst->prevId = lowestId;
        }
    }
    else
    {
        if (isBlockAttachedInline(state, *target))
        {
            if (Block* inlineParent = findBlock(state, target->parentId);
                inlineParent && target->parentBranchIndex >= 0 &&
                target->parentBranchIndex < int(inlineParent->branches.size()))
            {
                inlineParent->branches[target->parentBranchIndex].isInline = false;
                measureBlockParts(state, *inlineParent, state.blockFont);
            }
        }

        int oldNextId = target->nextId;
        target->nextId  = snapSourceId;
        dragged->prevId = snap.targetId;
        setParentForChain(state, snapSourceId, target->parentId, target->parentBranchIndex);

        if (oldNextId != -1)
        {
            lowest->nextId = oldNextId;
            if (Block* oldNext = findBlock(state, oldNextId))
                oldNext->prevId = lowestId;
        }
    }

    layoutAllBlocks(state);
    bringStackToFront(state, findRootId(state, snap.targetId));
    markCodeNeedToUpdate(state);
}

void addContainerBranch(EditorState& state, int blockId, BranchKind kind)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->kind != BlockKind::Container || int(block->branches.size()) >= kMaxSdfBranches)
        return;

    if (kind == BranchKind::Else || kind == BranchKind::Default)
    {
        for (const BlockBranch& existing : block->branches)
        {
            if (existing.kind == kind)
                return;
        }
    }

    pushCurrentUndoSnapshot(state);

    BlockBranch newBranch;
    newBranch.kind         = kind;
    newBranch.innerHeight  = kContainerMinimumInnerHeight;
    newBranch.headerHeight = 34.0f;

    if (kind == BranchKind::ElseIf)
    {
        newBranch.codeFormat = "else if ({})";
        newBranch.easyFormat = "else if {}";
        newBranch.cppFormat  = "else if ({})";
        newBranch.slots      = { { "true", "true", -1, ValueType::Bool, NumericKind::None, "", true } };
    }
    else if (kind == BranchKind::Else)
    {
        newBranch.codeFormat = "else";
        newBranch.easyFormat = "otherwise";
        newBranch.cppFormat  = "else";
    }
    else if (kind == BranchKind::Case)
    {
        std::unordered_set<std::string> usedValues;
        for (const BlockBranch& existing : block->branches)
        {
            if (existing.kind == BranchKind::Case && !existing.slots.empty())
                usedValues.insert(existing.slots[0].literal);
        }
        int candidate = 0;
        while (usedValues.contains(std::to_string(candidate)))
            candidate++;
        std::string nextValue = std::to_string(candidate);
        newBranch.codeFormat = "case {}";
        newBranch.easyFormat = "when {}";
        newBranch.cppFormat  = "case {}";
        newBranch.blockOpen  = ": {";
        newBranch.blockClose = "} break;";
        newBranch.slots      = { { nextValue, nextValue, -1, ValueType::Comparable, NumericKind::Int, "", true } };
    }
    else if (kind == BranchKind::Default)
    {
        newBranch.codeFormat = "default";
        newBranch.easyFormat = "otherwise";
        newBranch.cppFormat  = "default";
        newBranch.blockOpen  = ": {";
        newBranch.blockClose = "} break;";
    }

    if (block->mutatorKind == "if" && !block->branches.empty())
    {
        const BlockBranch& referenceBranch = (block->branches.back().kind == BranchKind::Else && block->branches.size() >= 2)
            ? block->branches[block->branches.size() - 2]
            : block->branches.back();
        newBranch.isInline = referenceBranch.isInline;
        if (newBranch.isInline)
            newBranch.headerHeight = kBlockHeight;
    }

    bool insertBeforeTail = (kind == BranchKind::ElseIf || kind == BranchKind::Case) &&
                            !block->branches.empty() &&
                            (block->branches.back().kind == BranchKind::Else || block->branches.back().kind == BranchKind::Default);
    if (insertBeforeTail)
        block->branches.insert(block->branches.end() - 1, std::move(newBranch));
    else
        block->branches.push_back(std::move(newBranch));

    block->partsNeedToUpdate = true;
    measureBlockParts(state, *block, state.blockFont);
    layoutAllBlocks(state);
    bringStackToFront(state, findRootId(state, blockId));
    markCodeNeedToUpdate(state);
}

void removeContainerBranch(EditorState& state, int blockId, int branchIndex)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    int minBranchIndex = (block->mutatorKind == "switch") ? 0 : 1;
    if (branchIndex < minBranchIndex || branchIndex >= int(block->branches.size()))
        return;

    pushCurrentUndoSnapshot(state);
    if (state.textEdit.editingBlockId == blockId && state.textEdit.editingBranchIndex >= branchIndex)
        clearActivePillEdit(state);

    BlockBranch& victim = block->branches[branchIndex];
    float popX = block->rect.x + block->rect.w + 32.0f;
    float popY = block->rect.y + victim.localOffsetY;

    if (victim.firstChildId != -1)
    {
        int childId = victim.firstChildId;
        victim.firstChildId = -1;
        setParentForChain(state, childId, -1, -1);
        if (Block* child = findBlock(state, childId))
        {
            child->rect.x = popX;
            child->rect.y = popY;
        }
        bringStackToFront(state, childId);
    }

    for (ArgumentSlot& slot : victim.slots)
    {
        if (slot.reporterBlockId != -1)
        {
            int reporterId = slot.reporterBlockId;
            slot.reporterBlockId = -1;
            if (Block* reporter = findBlock(state, reporterId))
            {
                reporter->parentId          = -1;
                reporter->parentBranchIndex = -1;
                reporter->parentSlotIndex   = -1;
                reporter->rect.x            = popX;
                reporter->rect.y            = std::max(block->rect.y, popY - 34.0f);
            }
            bringStackToFront(state, reporterId);
        }
    }

    block->branches.erase(block->branches.begin() + branchIndex);

    for (int idx = branchIndex; idx < int(block->branches.size()); idx++)
    {
        if (block->branches[idx].firstChildId != -1)
            setParentForChain(state, block->branches[idx].firstChildId, blockId, idx);
        for (ArgumentSlot& slot : block->branches[idx].slots)
        {
            if (Block* reporter = findBlock(state, slot.reporterBlockId))
                reporter->parentBranchIndex = idx;
        }
    }

    block->partsNeedToUpdate = true;
    measureBlockParts(state, *block, state.blockFont);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void moveContainerBranch(EditorState& state, int blockId, int branchIndex, int delta)
{
    Block* block = findBlock(state, blockId);
    if (!block)
        return;

    int minBranchIndex = (block->mutatorKind == "switch") ? 0 : 1;
    int targetIndex    = branchIndex + delta;
    if (branchIndex < minBranchIndex || branchIndex >= int(block->branches.size()) ||
        targetIndex < minBranchIndex || targetIndex >= int(block->branches.size()))
    {
        return;
    }

    auto isFixedTail = [](BranchKind kind) { return kind == BranchKind::Else || kind == BranchKind::Default; };
    if (isFixedTail(block->branches[branchIndex].kind) || isFixedTail(block->branches[targetIndex].kind))
        return;

    pushCurrentUndoSnapshot(state);
    if (state.textEdit.editingBlockId == blockId)
        clearActivePillEdit(state);

    std::swap(block->branches[branchIndex], block->branches[targetIndex]);

    auto syncBranchIndex = [&](int idx) {
        if (block->branches[idx].firstChildId != -1)
            setParentForChain(state, block->branches[idx].firstChildId, blockId, idx);
        for (ArgumentSlot& slot : block->branches[idx].slots)
        {
            if (Block* reporter = findBlock(state, slot.reporterBlockId))
                reporter->parentBranchIndex = idx;
        }
    };
    syncBranchIndex(branchIndex);
    syncBranchIndex(targetIndex);

    block->partsNeedToUpdate = true;
    measureBlockParts(state, *block, state.blockFont);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

bool isBlockHiddenByFoldedAncestor(const EditorState& state, int blockId)
{
    int currentId = blockId;
    int maxSteps  = int(state.blocks.size()) + 1;
    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, currentId);
        if (!block || block->parentId == -1)
            return false;

        // Reporters sitting inside a Container's own header stay visible when folded
        if (block->parentSlotIndex >= 0 && block->parentBranchIndex < 0)
        {
            currentId = block->parentId;
            continue;
        }

        const Block* parent = findBlock(state, block->parentId);
        if (parent && parent->viewMode == ContainerViewMode::Folded)
            return true;

        currentId = block->parentId;
    }
    return false;
}

int countBlocksInContainer(const EditorState& state, const Block& block)
{
    std::vector<int> ids;
    int maxDepth = int(state.blocks.size()) + 1;
    for (const BlockBranch& branch : block.branches)
    {
        if (branch.firstChildId != -1)
            collectStackIdsDepth(state, branch.firstChildId, ids, 0, maxDepth);
    }

    int count = 0;
    for (int id : ids)
    {
        if (const Block* child = findBlock(state, id); child && child->kind != BlockKind::Reporter)
            count++;
    }
    return count;
}

void toggleContainerFold(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->kind != BlockKind::Container)
        return;

    pushCurrentUndoSnapshot(state);
    if (block->viewMode == ContainerViewMode::Folded)
    {
        block->viewMode = ContainerViewMode::Expanded;
    }
    else
    {
        if (state.textEdit.editingBlockId != -1 &&
            isInSubtree(state, blockId, state.textEdit.editingBlockId) &&
            state.textEdit.editingBlockId != blockId)
        {
            clearActivePillEdit(state);
        }
        block->viewMode = ContainerViewMode::Folded;
    }

    block->partsNeedToUpdate = true;
    measureBlockParts(state, *block, state.blockFont);
    layoutAllBlocks(state);
    markProjectDirty(state);
}

bool canBranchUseInlineMode(const EditorState& state, const Block& block, int branchIndex)
{
    if (block.kind != BlockKind::Container || block.mutatorKind == "switch" ||
        block.isTopLevel || !block.cppHeaderLines.empty())
        return false;
    if (branchIndex < 0 || branchIndex >= int(block.branches.size()))
        return false;

    int firstId = block.branches[branchIndex].firstChildId;
    if (firstId == -1)
        return true;

    const Block* child = findBlock(state, firstId);
    return child && child->nextId == -1 && child->kind != BlockKind::Container;
}

bool canContainerUseInlineMode(const EditorState& state, const Block& block)
{
    return block.branches.size() == 1 && canBranchUseInlineMode(state, block, 0);
}

bool isBlockAttachedInline(const EditorState& state, const Block& block)
{
    if (block.parentId == -1 || block.parentSlotIndex >= 0)
        return false;
    const Block* parent = findBlock(state, block.parentId);
    if (!parent || parent->viewMode != ContainerViewMode::Expanded)
        return false;
    if (block.parentBranchIndex < 0 || block.parentBranchIndex >= int(parent->branches.size()))
        return false;
    return parent->branches[block.parentBranchIndex].isInline;
}

void toggleBranchInline(EditorState& state, int blockId, int branchIndex)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->kind != BlockKind::Container || branchIndex < 0 || branchIndex >= int(block->branches.size()))
        return;

    BlockBranch& branch = block->branches[branchIndex];
    if (branch.isInline)
    {
        pushCurrentUndoSnapshot(state);
        branch.isInline = false;
    }
    else if (canBranchUseInlineMode(state, *block, branchIndex))
    {
        pushCurrentUndoSnapshot(state);
        branch.isInline = true;
    }
    else
    {
        return;
    }

    block->partsNeedToUpdate = true;
    measureBlockParts(state, *block, state.blockFont);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void toggleContainerInline(EditorState& state, int blockId)
{
    toggleBranchInline(state, blockId, 0);
}

static void popReporterFromSlotIfAny(EditorState& state, Block& owner, ArgumentSlot& slot, float& ioOffsetY)
{
    if (slot.reporterBlockId == -1)
        return;
    int rid = slot.reporterBlockId;
    slot.reporterBlockId = -1;
    slot.literal         = slot.shadowLiteral;
    if (Block* rep = findBlock(state, rid))
    {
        rep->parentId          = -1;
        rep->parentBranchIndex = -1;
        rep->parentSlotIndex   = -1;
        rep->prevId            = -1;
        rep->nextId            = -1;
        rep->rect.x            = owner.rect.x + owner.rect.w + 24.0f;
        rep->rect.y            = owner.rect.y + ioOffsetY;
        ioOffsetY += rep->rect.h + 10.0f;
        bringStackToFront(state, rid);
    }
}

static void ensureMathTags(Block& block)
{
    // Automatically tag untagged default slots (e.g. freshly spawned [x, +, 1])
    for (std::size_t i = 0; i < block.slots.size(); i++)
    {
        ArgumentSlot& s = block.slots[i];
        if (!s.expectedTypeName.empty())
            continue;
        if (!s.acceptsReporter)
            s.expectedTypeName = "__MATH_OP__";
    }
}

static bool isMathStructuralTag(const std::string& tag)
{
    return tag == "__MATH_OPEN__" || tag == "__MATH_CLOSE__" ||
           tag == "__MATH_FN__"   || tag == "__MATH_COMMA__";
}

static void syncUnifiedMathBlock(EditorState& state, Block& block)
{
    ensureMathTags(block);

    std::string codeFmt;
    std::string cppFmt;
    std::string easyFmt;
    bool prevNoSpaceAfter  = true;
    int  parenDepth        = 0;
    bool hasTopLevelOp     = false;

    for (std::size_t i = 0; i < block.slots.size(); i++)
    {
        const ArgumentSlot& s = block.slots[i];
        const std::string& tag = s.expectedTypeName;
        bool isClose = (tag == "__MATH_CLOSE__");
        bool isComma = (tag == "__MATH_COMMA__");
        bool isOpen  = (tag == "__MATH_OPEN__" || tag == "__MATH_FN__");

        if (i > 0 && !prevNoSpaceAfter && !isClose && !isComma)
        {
            codeFmt += " ";
            cppFmt  += " ";
            easyFmt += " ";
        }

        if (tag == "__MATH_FN__")
        {
            std::string shortFn = s.literal;
            if (shortFn.starts_with("std::"))
                shortFn = shortFn.substr(5);
            codeFmt += shortFn;
            easyFmt += shortFn;
            cppFmt  += s.literal;
            parenDepth++;
        }
        else if (tag == "__MATH_OPEN__")
        {
            codeFmt += "(";
            easyFmt += "(";
            cppFmt  += "(";
            parenDepth++;
        }
        else if (tag == "__MATH_CLOSE__")
        {
            codeFmt += ")";
            easyFmt += ")";
            cppFmt  += ")";
            parenDepth = std::max(0, parenDepth - 1);
        }
        else if (tag == "__MATH_COMMA__")
        {
            codeFmt += ",";
            easyFmt += ",";
            cppFmt  += ",";
        }
        else
        {
            codeFmt += "{}";
            easyFmt += "{}";
            cppFmt  += "{}";
            if (tag == "__MATH_OP__" && parenDepth == 0)
                hasTopLevelOp = true;
        }

        prevNoSpaceAfter = isOpen;
    }

    // Also update literal slots count compatibility: replace structural tags directly in format strings
    // Wait: structural tokens emit directly (NOT `{}`), so buildFormat only needs `{}` for REAL editable/op slots!
    // Rebuild cleanly with `{}` ONLY for non-structural slots? NO — keeping them as hidden-format or compact pills:
    // Every slot maps 1:1 to a pill in `block.slots`, so ALWAYS emit `{}` in codeFormat/easyFormat (clickable!),
    // while cppFormat emits exact literal text for structural tokens!
    std::string visualFmt;
    std::string realCppFmt;
    prevNoSpaceAfter = true;
    for (std::size_t i = 0; i < block.slots.size(); i++)
    {
        const ArgumentSlot& s = block.slots[i];
        const std::string& tag = s.expectedTypeName;
        bool isClose = (tag == "__MATH_CLOSE__");
        bool isComma = (tag == "__MATH_COMMA__");
        bool isOpen  = (tag == "__MATH_OPEN__" || tag == "__MATH_FN__");

        if (i > 0 && !prevNoSpaceAfter && !isClose && !isComma)
        {
            visualFmt  += " ";
            realCppFmt += " ";
        }

        visualFmt += "{}";
        if (isOpen || isClose || isComma)
            realCppFmt += s.literal;
        else
            realCppFmt += "{}";

        prevNoSpaceAfter = isOpen;
    }

    (void)codeFmt;
    (void)cppFmt;
    (void)easyFmt;
    block.codeFormat       = visualFmt;
    block.easyFormat       = visualFmt;
    block.cppFormat        = realCppFmt;
    block.needsParentheses = hasTopLevelOp;
    block.label            = buildBlockCode(getBlockDisplayFormat(state, block), collectSlotTexts(state, block.slots));
    markBlockAndAncestorsDirty(state, block.id);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void mathAddTerm(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.math_expr")
        return;

    pushCurrentUndoSnapshot(state);
    ensureMathTags(*block);
    block->slots.push_back({ "+", "+", -1, ValueType::Any, NumericKind::None, "__MATH_OP__", false });
    block->slots.push_back({ "1", "1", -1, ValueType::Number, NumericKind::None, "", true });
    syncUnifiedMathBlock(state, *block);
}

void mathRemoveTerm(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.math_expr" || block->slots.size() <= 1)
        return;

    pushCurrentUndoSnapshot(state);
    ensureMathTags(*block);
    float popY = 0.0f;
    // If last token is a structural paren/comma, pop just 1; otherwise pop operand (+ preceding op if present)
    if (isMathStructuralTag(block->slots.back().expectedTypeName))
    {
        block->slots.pop_back();
    }
    else
    {
        popReporterFromSlotIfAny(state, *block, block->slots.back(), popY);
        block->slots.pop_back();
        if (!block->slots.empty() && block->slots.back().expectedTypeName == "__MATH_OP__")
            block->slots.pop_back();
    }
    syncUnifiedMathBlock(state, *block);
}

void mathWrapOperandWithFunc(EditorState& state, int blockId, int slotIndex, const std::string& cppFuncName)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.math_expr" || cppFuncName.empty() ||
        slotIndex < 0 || slotIndex >= int(block->slots.size()))
    {
        return;
    }

    pushCurrentUndoSnapshot(state);
    ensureMathTags(*block);

    int argCount = 1;
    if (cppFuncName == "std::clamp" || cppFuncName == "std::lerp")
        argCount = 3;
    else if (cppFuncName == "std::min" || cppFuncName == "std::max" || cppFuncName == "std::pow" ||
             cppFuncName == "std::atan2" || cppFuncName == "std::fmod")
        argCount = 2;

    std::string fnTok = cppFuncName + "(";
    block->slots.insert(block->slots.begin() + slotIndex, { fnTok, fnTok, -1, ValueType::Any, NumericKind::None, "__MATH_FN__", false });
    int afterOperand = slotIndex + 2;

    if (argCount >= 2)
    {
        std::string def2 = (cppFuncName == "std::clamp") ? "0" : ((cppFuncName == "std::lerp") ? "100" : "1");
        block->slots.insert(block->slots.begin() + afterOperand, { ",", ",", -1, ValueType::Any, NumericKind::None, "__MATH_COMMA__", false });
        block->slots.insert(block->slots.begin() + afterOperand + 1, { def2, def2, -1, ValueType::Number, NumericKind::None, "", true });
        afterOperand += 2;
    }
    if (argCount >= 3)
    {
        std::string def3 = (cppFuncName == "std::lerp") ? "0.5f" : "100";
        block->slots.insert(block->slots.begin() + afterOperand, { ",", ",", -1, ValueType::Any, NumericKind::None, "__MATH_COMMA__", false });
        block->slots.insert(block->slots.begin() + afterOperand + 1, { def3, def3, -1, ValueType::Number, NumericKind::None, "", true });
        afterOperand += 2;
    }

    block->slots.insert(block->slots.begin() + afterOperand, { ")", ")", -1, ValueType::Any, NumericKind::None, "__MATH_CLOSE__", false });
    syncUnifiedMathBlock(state, *block);
}

void mathToggleParens(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.math_expr" || !block->mathFuncWrapper.empty())
        return;

    pushCurrentUndoSnapshot(state);
    block->mathWrappedParens = !block->mathWrappedParens;
    syncUnifiedMathBlock(state, *block);
}

void mathSetFuncWrapper(EditorState& state, int blockId, const std::string& cppFuncName)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.math_expr")
        return;

    pushCurrentUndoSnapshot(state);
    float popY = 0.0f;
    block->mathFuncWrapper = cppFuncName;

    std::size_t wantedSlots = 3;
    if (cppFuncName.empty())
    {
        // Restore clean 2-operand chain if returning from wrapper
        if (block->slots.size() != 3 || block->slots[1].acceptsReporter)
        {
            while (block->slots.size() > 1)
            {
                popReporterFromSlotIfAny(state, *block, block->slots.back(), popY);
                block->slots.pop_back();
            }
            block->slots.push_back({ "+", "+", -1, ValueType::Any, NumericKind::None, "", false });
            block->slots.push_back({ "1", "1", -1, ValueType::Number, NumericKind::None, "", true });
        }
        syncUnifiedMathBlock(state, *block);
        return;
    }

    if (cppFuncName == "std::clamp" || cppFuncName == "std::lerp")
        wantedSlots = 3;
    else if (cppFuncName == "std::min" || cppFuncName == "std::max" || cppFuncName == "std::pow" ||
             cppFuncName == "std::atan2" || cppFuncName == "std::fmod")
        wantedSlots = 2;
    else
        wantedSlots = 1;

    while (block->slots.size() > wantedSlots)
    {
        popReporterFromSlotIfAny(state, *block, block->slots.back(), popY);
        block->slots.pop_back();
    }
    const char* defaults3[3] = { "x", "0", (cppFuncName == "std::lerp") ? "0.5f" : "100" };
    while (block->slots.size() < wantedSlots)
    {
        std::string def = (block->slots.size() < 3) ? defaults3[block->slots.size()] : "0";
        block->slots.push_back({ def, def, -1, ValueType::Number, NumericKind::None, "", true });
    }
    for (std::size_t i = 0; i < block->slots.size(); i++)
    {
        block->slots[i].expectedType    = ValueType::Number;
        block->slots[i].acceptsReporter = true;
    }

    block->mathWrappedParens = false;
    syncUnifiedMathBlock(state, *block);
}

static void ensureLogicTags(Block& block)
{
    for (ArgumentSlot& s : block.slots)
    {
        if (s.expectedTypeName.empty() && !s.acceptsReporter)
            s.expectedTypeName = "__LOGIC_OP__";
    }
}

static void syncUnifiedLogicBlock(EditorState& state, Block& block)
{
    ensureLogicTags(block);

    std::string visualFmt;
    std::string realCppFmt;
    bool prevNoSpaceAfter = true;
    int  parenDepth       = 0;
    bool hasTopLevelOp    = false;

    for (std::size_t i = 0; i < block.slots.size(); i++)
    {
        const ArgumentSlot& s  = block.slots[i];
        const std::string& tag = s.expectedTypeName;
        bool isClose = (tag == "__MATH_CLOSE__");
        bool isOpen  = (tag == "__MATH_OPEN__");

        if (i > 0 && !prevNoSpaceAfter && !isClose)
        {
            visualFmt  += " ";
            realCppFmt += " ";
        }

        visualFmt += "{}";
        if (isOpen)
        {
            realCppFmt += "(";
            parenDepth++;
        }
        else if (isClose)
        {
            realCppFmt += ")";
            parenDepth = std::max(0, parenDepth - 1);
        }
        else
        {
            realCppFmt += "{}";
            if (tag == "__LOGIC_OP__" && parenDepth == 0)
                hasTopLevelOp = true;
        }
        prevNoSpaceAfter = isOpen;
    }

    std::string easyFmt = visualFmt;
    if (block.logicNegated)
    {
        realCppFmt = "!(" + realCppFmt + ")";
        visualFmt  = "!(" + visualFmt + ")";
        easyFmt    = "not (" + easyFmt + ")";
    }

    block.codeFormat       = visualFmt;
    block.easyFormat       = easyFmt;
    block.cppFormat        = realCppFmt;
    block.needsParentheses = (!block.logicNegated && hasTopLevelOp);
    block.label            = buildBlockCode(getBlockDisplayFormat(state, block), collectSlotTexts(state, block.slots));
    markBlockAndAncestorsDirty(state, block.id);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void mathInsertParenAt(EditorState& state, int blockId, int insertSlotIndex, bool isOpenParen)
{
    Block* block = findBlock(state, blockId);
    if (!block || (block->templateId != "cpp.math_expr" && block->templateId != "cpp.logic_expr"))
        return;

    pushCurrentUndoSnapshot(state);
    bool isMath = (block->templateId == "cpp.math_expr");
    if (isMath) ensureMathTags(*block);
    else        ensureLogicTags(*block);

    int idx = std::clamp(insertSlotIndex, 0, int(block->slots.size()));
    std::string tok = isOpenParen ? "(" : ")";
    std::string tag = isOpenParen ? "__MATH_OPEN__" : "__MATH_CLOSE__";
    block->slots.insert(block->slots.begin() + idx, { tok, tok, -1, ValueType::Any, NumericKind::None, tag, false });

    if (isMath) syncUnifiedMathBlock(state, *block);
    else        syncUnifiedLogicBlock(state, *block);
}

void mathRemoveTokenAt(EditorState& state, int blockId, int slotIndex)
{
    Block* block = findBlock(state, blockId);
    if (!block || (block->templateId != "cpp.math_expr" && block->templateId != "cpp.logic_expr") ||
        slotIndex < 0 || slotIndex >= int(block->slots.size()))
    {
        return;
    }

    pushCurrentUndoSnapshot(state);
    block->slots.erase(block->slots.begin() + slotIndex);
    if (block->templateId == "cpp.math_expr") syncUnifiedMathBlock(state, *block);
    else                                       syncUnifiedLogicBlock(state, *block);
}

void logicAddTerm(EditorState& state, int blockId, const char* op)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.logic_expr")
        return;

    pushCurrentUndoSnapshot(state);
    ensureLogicTags(*block);
    block->slots.push_back({ op, op, -1, ValueType::Any, NumericKind::None, "__LOGIC_OP__", false });
    block->slots.push_back({ "true", "true", -1, ValueType::Comparable, NumericKind::None, "", true });
    block->logicIsComparison = false;
    syncUnifiedLogicBlock(state, *block);
}

void logicRemoveTerm(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.logic_expr" || block->slots.size() <= 1)
        return;

    pushCurrentUndoSnapshot(state);
    ensureLogicTags(*block);
    float popY = 0.0f;
    if (isMathStructuralTag(block->slots.back().expectedTypeName))
    {
        block->slots.pop_back();
    }
    else
    {
        popReporterFromSlotIfAny(state, *block, block->slots.back(), popY);
        block->slots.pop_back();
        if (!block->slots.empty() && block->slots.back().expectedTypeName == "__LOGIC_OP__")
            block->slots.pop_back();
    }
    block->logicIsComparison = (block->slots.size() == 3);
    syncUnifiedLogicBlock(state, *block);
}

void logicToggleNot(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.logic_expr")
        return;

    pushCurrentUndoSnapshot(state);
    block->logicNegated = !block->logicNegated;
    syncUnifiedLogicBlock(state, *block);
}

void logicToggleParens(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.logic_expr")
        return;

    pushCurrentUndoSnapshot(state);
    block->logicWrappedParens = !block->logicWrappedParens;
    syncUnifiedLogicBlock(state, *block);
}

void logicToggleCompare(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || block->templateId != "cpp.logic_expr")
        return;

    pushCurrentUndoSnapshot(state);
    if (block->slots.size() == 1)
    {
        block->slots.push_back({ "==", "==", -1, ValueType::Any, NumericKind::None, "", false });
        block->slots.push_back({ "0", "0", -1, ValueType::Comparable, NumericKind::None, "", true });
        block->logicIsComparison = true;
    }
    else if (block->slots.size() == 3)
    {
        float popY = 0.0f;
        popReporterFromSlotIfAny(state, *block, block->slots[2], popY);
        block->slots.pop_back();
        block->slots.pop_back();
        block->logicIsComparison = false;
    }
    syncUnifiedLogicBlock(state, *block);
}

void toggleBlockEmbedAsset(EditorState& state, int blockId)
{
    Block* block = findBlock(state, blockId);
    if (!block || !isEmbeddableAssetBlock(*block))
        return;

    pushCurrentUndoSnapshot(state);
    block->embedAsset = !block->embedAsset;
    markBlockAndAncestorsDirty(state, blockId);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void insertLogicIntoCondition(EditorState& state, int containerBlockId)
{
    Block* container = findBlock(state, containerBlockId);
    const BlockTemplate* logicTpl = findTemplateById(state.blockTemplates, "cpp.logic_expr");
    if (!container || !logicTpl || container->slots.empty())
        return;

    pushCurrentUndoSnapshot(state);

    ArgumentSlot& condSlot = container->slots[0];
    int existingReporterId = condSlot.reporterBlockId;
    std::string oldLit     = condSlot.literal;

    int prevTab = state.activeTabId;
    state.activeTabId = container->tabId;
    int logicId = spawnBlock(state, *logicTpl, container->rect.x + 20.0f, container->rect.y + 8.0f);
    state.activeTabId = prevTab;

    Block* logicBlock = findBlock(state, logicId);
    if (!logicBlock)
        return;

    if (existingReporterId != -1)
    {
        // Wrap the existing reporter cleanly in single-bool mode so user can immediately click + && / + ||
        logicBlock->slots.resize(1);
        logicBlock->slots[0].reporterBlockId = existingReporterId;
        logicBlock->logicIsComparison        = false;
        if (Block* inner = findBlock(state, existingReporterId))
        {
            inner->parentId          = logicId;
            inner->parentBranchIndex = -1;
            inner->parentSlotIndex   = 0;
        }
    }
    else if (!oldLit.empty() && oldLit != "true" && oldLit != "false")
    {
        logicBlock->slots[0].literal       = oldLit;
        logicBlock->slots[0].shadowLiteral = oldLit;
    }

    condSlot.reporterBlockId     = logicId;
    logicBlock->parentId          = containerBlockId;
    logicBlock->parentBranchIndex = -1;
    logicBlock->parentSlotIndex   = 0;

    syncUnifiedLogicBlock(state, *logicBlock);
    selectSingleBlock(state, logicId);
}

static bool textUsesWholeIdentifier(const std::string& text, const std::string& ident)
{
    if (ident.empty())
        return false;

    auto isIdentChar = [](char ch) {
        unsigned char u = static_cast<unsigned char>(ch);
        return std::isalnum(u) || u == '_' || u >= 0x80;
    };

    bool inString = false;
    bool escaped  = false;
    std::size_t pos = 0;
    while (pos < text.size())
    {
        char ch = text[pos];
        if (inString)
        {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') inString = false;
            pos++;
            continue;
        }
        if (ch == '"') { inString = true; pos++; continue; }

        if (text.compare(pos, ident.size(), ident) == 0)
        {
            bool leftOk  = (pos == 0) || !isIdentChar(text[pos - 1]);
            std::size_t endPos = pos + ident.size();
            bool rightOk = (endPos == text.size()) || !isIdentChar(text[endPos]);
            if (leftOk && rightOk)
                return true;
        }
        pos++;
    }
    return false;
}

bool canExtractSelectedToFunction(const EditorState& state, std::vector<int>& outTopChainIds, int& outHeadId, int& outTailId)
{
    outTopChainIds.clear();
    outHeadId = -1;
    outTailId = -1;

    std::unordered_set<int> selectedSet;
    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (b && b->selected && b->kind != BlockKind::Reporter)
            selectedSet.insert(id);
    }
    if (selectedSet.empty())
        return false;

    int maxSteps = int(state.blocks.size()) + 1;
    // Keep only outermost selected blocks (ignore blocks whose enclosing container is also selected)
    std::vector<int> topSelected;
    for (int id : selectedSet)
    {
        const Block* b = findBlock(state, id);
        if (!b || b->kind == BlockKind::Hat || b->isTopLevel || b->isFunction)
            return false;

        bool insideSelectedParent = false;
        int cur = b->parentId;
        for (int step = 0; cur != -1 && step < maxSteps; step++)
        {
            if (selectedSet.contains(cur))
            {
                insideSelectedParent = true;
                break;
            }
            const Block* p = findBlock(state, cur);
            cur = p ? p->parentId : -1;
        }
        if (!insideSelectedParent)
            topSelected.push_back(id);
    }

    if (topSelected.empty())
        return false;

    const Block* ref = findBlock(state, topSelected[0]);
    if (!ref)
        return false;
    int refTab    = ref->tabId;
    int refParent = ref->parentId;
    int refBranch = ref->parentBranchIndex;

    std::unordered_set<int> topSet(topSelected.begin(), topSelected.end());
    int headCount = 0;
    int headId    = -1;
    for (int id : topSelected)
    {
        const Block* b = findBlock(state, id);
        if (!b || b->tabId != refTab || b->parentId != refParent || b->parentBranchIndex != refBranch)
            return false;
        if (b->prevId == -1 || !topSet.contains(b->prevId))
        {
            headId = id;
            headCount++;
        }
    }
    if (headCount != 1 || headId == -1)
        return false;

    // Walk forward from headId to verify it visits every block in topSelected with zero gaps
    int cur = headId;
    for (int step = 0; cur != -1 && step < maxSteps; step++)
    {
        if (!topSet.contains(cur))
            break;
        outTopChainIds.push_back(cur);
        const Block* b = findBlock(state, cur);
        if (!b || b->nextId == -1 || !topSet.contains(b->nextId))
            break;
        cur = b->nextId;
    }
    if (outTopChainIds.size() != topSelected.size())
        return false;

    outHeadId = outTopChainIds.front();
    outTailId = outTopChainIds.back();
    return true;
}

static std::string makeUniqueFunctionName(const EditorState& state)
{
    auto exists = [&](const std::string& name) {
        for (const auto& [id, b] : state.blocks)
        {
            if (!b.isFunction)
                continue;
            std::string existing = (b.templateId == "cpp.func_typed" && b.slots.size() >= 2) ? b.slots[1].literal
                                 : (!b.slots.empty() ? b.slots[0].literal : "");
            if (existing == name)
                return true;
        }
        return false;
    };

    int n = 1;
    while (exists("NewFunc" + std::to_string(n)))
        n++;
    return "NewFunc" + std::to_string(n);
}

int extractSelectedToFunction(EditorState& state, std::string& outFuncName)
{
    outFuncName.clear();
    std::vector<int> chainIds;
    int headId = -1;
    int tailId = -1;
    if (!canExtractSelectedToFunction(state, chainIds, headId, tailId))
        return -1;

    const BlockTemplate* funcTpl = findTemplateById(state.blockTemplates, "cpp.func_void");
    const BlockTemplate* callTpl = findTemplateById(state.blockTemplates, "cpp.call_func");
    Block* head = findBlock(state, headId);
    Block* tail = findBlock(state, tailId);
    if (!funcTpl || !callTpl || !head || !tail)
        return -1;

    // 1. Collect local variables declared above `headId` inside the same enclosing scope
    struct LocalInfo { std::string type; std::string name; bool modified = false; bool used = false; };
    std::vector<LocalInfo> locals;
    auto addLocal = [&](const std::string& type, const std::string& name) {
        if (type.empty() || name.empty())
            return;
        for (const LocalInfo& l : locals)
            if (l.name == name) return;
        locals.push_back({ type, name, false, false });
    };

    auto recordDeclFromBlock = [&](const Block& b) {
        const std::string& tid = b.templateId;
        if ((tid == "cpp.var_typed" || tid == "cpp.var_of_type") && b.slots.size() >= 2)
            addLocal(b.slots[0].literal, b.slots[1].literal);
        else if (tid == "cpp.list_create" && b.slots.size() >= 2)
            addLocal("std::vector<" + b.slots[0].literal + ">", b.slots[1].literal);
        else if (tid == "raylib.var_color" && !b.slots.empty())
            addLocal("Color", b.slots[0].literal);
        else if (tid == "raylib.load_texture" && !b.slots.empty())
            addLocal("Texture2D", b.slots[0].literal);
        else if ((tid == "raylib.load_font" || tid == "raylib.load_font_unicode") && !b.slots.empty())
            addLocal("Font", b.slots[0].literal);
        else if (tid == "raylib.load_sound" && !b.slots.empty())
            addLocal("Sound", b.slots[0].literal);
        else if (tid == "raylib.load_music" && !b.slots.empty())
            addLocal("Music", b.slots[0].literal);
        else if (tid == "raylib.load_model" && !b.slots.empty())
            addLocal("Model", b.slots[0].literal);
        else if (tid == "cpp.ref_var" && b.slots.size() >= 2)
            addLocal(b.slots[0].literal, b.slots[1].literal);
        else if (tid == "cpp.ptr_var" && b.slots.size() >= 2)
            addLocal(b.slots[0].literal + "*", b.slots[1].literal);
        else if (tid == "cpp.for_repeat" && !b.slots.empty())
            addLocal("int", b.slots[0].literal);
        else if (tid == "cpp.list_reverse_for")
            addLocal("int", "i");
    };

    int maxSteps = int(state.blocks.size()) + 1;
    // Walk up `prevId` and enclosing parents up to the function/main root
    int probeId = head->prevId;
    int scopeParent = head->parentId;
    for (int outer = 0; outer < maxSteps; outer++)
    {
        for (int step = 0; probeId != -1 && step < maxSteps; step++)
        {
            const Block* b = findBlock(state, probeId);
            if (!b)
                break;
            recordDeclFromBlock(*b);
            probeId = b->prevId;
        }
        if (scopeParent == -1)
            break;
        const Block* parent = findBlock(state, scopeParent);
        if (!parent)
            break;
        recordDeclFromBlock(*parent);
        if (parent->isFunction)
        {
            std::string paramText;
            if (parent->templateId == "cpp.func_void" && parent->slots.size() >= 2)
                paramText = parent->slots[1].literal;
            else if (parent->templateId == "cpp.func_typed" && parent->slots.size() >= 3)
                paramText = parent->slots[2].literal;

            std::size_t start = 0;
            while (start <= paramText.size())
            {
                std::size_t comma = paramText.find(',', start);
                std::string p = (comma == std::string::npos) ? paramText.substr(start) : paramText.substr(start, comma - start);
                while (!p.empty() && std::isspace(static_cast<unsigned char>(p.back()))) p.pop_back();
                if (!p.empty())
                {
                    std::size_t endN = p.size(), stN = endN;
                    while (stN > 0 && (std::isalnum(static_cast<unsigned char>(p[stN - 1])) || p[stN - 1] == '_' || static_cast<unsigned char>(p[stN - 1]) >= 0x80))
                        stN--;
                    if (stN < endN)
                    {
                        std::string pName = p.substr(stN, endN - stN);
                        std::string pType = p.substr(0, stN);
                        while (!pType.empty() && (std::isspace(static_cast<unsigned char>(pType.back())) || pType.back() == '&'))
                            pType.pop_back();
                        addLocal(pType, pName);
                    }
                }
                if (comma == std::string::npos)
                    break;
                start = comma + 1;
            }
            break;
        }
        probeId     = parent->prevId;
        scopeParent = parent->parentId;
    }

    // 2. Scan extracted subtree to see which locals are read vs modified
    std::vector<int> allExtractedIds;
    for (int id : chainIds)
        collectStackIdsDepth(state, id, allExtractedIds, 0, maxSteps);
    // Avoid collecting past tail->nextId
    std::unordered_set<int> extractedSet;
    auto collectNode = [&](auto&& self, int id, int depth) -> void {
        if (id == -1 || depth > maxSteps)
            return;
        const Block* b = findBlock(state, id);
        if (!b)
            return;
        extractedSet.insert(id);
        for (const ArgumentSlot& s : b->slots)
            if (s.reporterBlockId != -1) self(self, s.reporterBlockId, depth + 1);
        for (const BlockBranch& br : b->branches)
        {
            for (const ArgumentSlot& s : br.slots)
                if (s.reporterBlockId != -1) self(self, s.reporterBlockId, depth + 1);
            int c = br.firstChildId;
            for (int st = 0; c != -1 && st < maxSteps; st++)
            {
                self(self, c, depth + 1);
                const Block* cb = findBlock(state, c);
                c = cb ? cb->nextId : -1;
            }
        }
    };
    for (int id : chainIds)
        collectNode(collectNode, id, 0);

    for (int id : extractedSet)
    {
        const Block* b = findBlock(state, id);
        if (!b)
            continue;
        bool writesSlot0 = (b->templateId == "cpp.compound_assign" ||
                            b->templateId == "cpp.field_assign" ||
                            b->templateId == "cpp.list_add" ||
                            b->templateId == "cpp.list_remove_at" ||
                            b->templateId == "cpp.list_clear" ||
                            b->templateId == "cpp.list_set" ||
                            b->templateId == "cpp.list_item_field" ||
                            b->templateId == "cpp.call_assign" ||
                            b->templateId == "cpp.read_input" ||
                            b->templateId == "cpp.ptr_assign_value");
        if (writesSlot0 && !b->slots.empty())
        {
            for (LocalInfo& l : locals)
                if (b->slots[0].literal == l.name || textUsesWholeIdentifier(b->slots[0].literal, l.name))
                    l.used = l.modified = true;
        }
        auto scanSlots = [&](const std::vector<ArgumentSlot>& slots) {
            for (const ArgumentSlot& s : slots)
            {
                if (s.reporterBlockId != -1)
                    continue;
                for (LocalInfo& l : locals)
                    if (textUsesWholeIdentifier(s.literal, l.name))
                        l.used = true;
            }
        };
        scanSlots(b->slots);
        for (const BlockBranch& br : b->branches)
            scanSlots(br.slots);
    }

    std::string paramList;
    std::string argList;
    for (const LocalInfo& l : locals)
    {
        if (!l.used)
            continue;
        if (!paramList.empty()) { paramList += ", "; argList += ", "; }
        bool passByRef = l.modified;
        paramList += l.type + (passByRef ? "& " : " ") + l.name;
        argList   += l.name;
    }

    // 3. Find non-overlapping spot to the right of the source stack on the active tab
    int srcRootId = findRootId(state, headId);
    std::vector<int> srcRootIds;
    collectStackIds(state, srcRootId, srcRootIds);
    float srcMaxX = head->rect.x + head->rect.w;
    for (int id : srcRootIds)
        if (const Block* b = findBlock(state, id))
            srcMaxX = std::max(srcMaxX, b->rect.x + b->rect.w);

    float estW = 280.0f;
    float estH = 120.0f;
    for (int id : chainIds)
        if (const Block* b = findBlock(state, id))
            estH += b->rect.h;

    float candX = srcMaxX + 90.0f;
    float candY = head->rect.y;
    for (int attempt = 0; attempt < 40; attempt++)
    {
        bool overlaps = false;
        SDL_FRect cand = { candX - 20.0f, candY - 20.0f, estW + 40.0f, estH + 40.0f };
        for (int id : state.zOrder)
        {
            const Block* b = findBlock(state, id);
            if (!b || b->tabId != head->tabId || extractedSet.contains(id))
                continue;
            if (SDL_HasRectIntersectionFloat(&cand, &b->rect))
            {
                candY    = std::max(candY + 60.0f, b->rect.y + b->rect.h + 44.0f);
                overlaps = true;
                break;
            }
        }
        if (!overlaps)
            break;
    }

    // 4. Perform extraction & call replacement as 1 single Undo step
    pushCurrentUndoSnapshot(state);

    std::string funcName = makeUniqueFunctionName(state);
    outFuncName = funcName;

    int abovePrev   = head->prevId;
    int aboveParent = head->parentId;
    int aboveBranch = head->parentBranchIndex;
    int belowNext   = tail->nextId;

    int prevTab = state.activeTabId;
    state.activeTabId = head->tabId;
    int funcId = spawnBlock(state, *funcTpl, candX, candY);
    int callId = spawnBlock(state, *callTpl, head->rect.x, head->rect.y);
    state.activeTabId = prevTab;

    setBlockArguments(state, funcId, { funcName, paramList });
    setBlockArguments(state, callId, { funcName, argList });

    Block* funcBlock = findBlock(state, funcId);
    Block* callBlock = findBlock(state, callId);
    if (!funcBlock || !callBlock)
        return -1;

    // Splice callBlock into the original gap
    callBlock->prevId            = abovePrev;
    callBlock->nextId            = belowNext;
    callBlock->parentId          = aboveParent;
    callBlock->parentBranchIndex = aboveBranch;
    if (abovePrev != -1)
    {
        if (Block* p = findBlock(state, abovePrev))
            p->nextId = callId;
    }
    else if (aboveParent != -1)
    {
        if (Block* p = findBlock(state, aboveParent);
            p && aboveBranch >= 0 && aboveBranch < int(p->branches.size()) &&
            p->branches[aboveBranch].firstChildId == headId)
        {
            p->branches[aboveBranch].firstChildId = callId;
        }
    }
    if (belowNext != -1)
    {
        if (Block* n = findBlock(state, belowNext))
            n->prevId = callId;
    }

    // Detach extracted chain ends and move into new function body
    head->prevId = -1;
    tail->nextId = -1;
    if (funcBlock->branches.empty())
        funcBlock->branches.resize(1);
    funcBlock->branches[0].firstChildId = headId;
    setParentForChain(state, headId, funcId, 0);

    markBlockAndAncestorsDirty(state, funcId);
    markBlockAndAncestorsDirty(state, callId);
    layoutAllBlocks(state);
    bringStackToFront(state, funcId);
    selectSingleBlock(state, callId);
    state.interaction.dynamicSymbolsDirty = true;
    markCodeNeedToUpdate(state);
    return funcId;
}

#pragma endregion

#pragma region Copy, Paste & Duplicate

static std::vector<CopiedBlock> snapshotBlocksToClipboardItems(
    const EditorState& state, const std::vector<int>& ids, ImVec2 anchorPosition)
{
    std::vector<CopiedBlock> items;
    std::unordered_map<int, int> oldIdToIndex;

    for (int id : ids)
    {
        if (findBlock(state, id) && !oldIdToIndex.contains(id))
            oldIdToIndex[id] = int(oldIdToIndex.size());
    }

    items.resize(oldIdToIndex.size());
    auto mapOldId = [&](int oldId) -> int {
        auto iterator = oldIdToIndex.find(oldId);
        return (iterator != oldIdToIndex.end()) ? iterator->second : -1;
    };

    for (const auto& [oldId, index] : oldIdToIndex)
    {
        const Block* block = findBlock(state, oldId);
        if (!block)
            continue;

        CopiedBlock& copied      = items[index];
        copied.templateId        = block->templateId;
        copied.info              = block->info;
        copied.returnType        = block->returnType;
        copied.returnNumericKind = block->returnNumericKind;
        copied.returnTypeName    = block->returnTypeName;
        copied.slots             = block->slots;
        for (ArgumentSlot& slot : copied.slots)
            slot.reporterBlockId = mapOldId(slot.reporterBlockId);

        copied.branches.reserve(block->branches.size());
        for (const BlockBranch& branch : block->branches)
        {
            CopiedBranch copiedBranch;
            copiedBranch.kind       = branch.kind;
            copiedBranch.codeFormat = branch.codeFormat;
            copiedBranch.easyFormat = branch.easyFormat;
            copiedBranch.cppFormat  = branch.cppFormat;
            copiedBranch.blockOpen  = branch.blockOpen;
            copiedBranch.blockClose = branch.blockClose;
            copiedBranch.isInline   = branch.isInline;
            copiedBranch.slots      = branch.slots;
            for (ArgumentSlot& slot : copiedBranch.slots)
                slot.reporterBlockId = mapOldId(slot.reporterBlockId);
            copiedBranch.firstChildIndex = mapOldId(branch.firstChildId);
            copied.branches.push_back(std::move(copiedBranch));
        }

        copied.offsetX           = block->rect.x - anchorPosition.x;
        copied.offsetY           = block->rect.y - anchorPosition.y;
        copied.nextIndex         = mapOldId(block->nextId);
        copied.prevIndex         = mapOldId(block->prevId);
        copied.parentIndex       = mapOldId(block->parentId);
        copied.parentBranchIndex = block->parentBranchIndex;
        copied.parentSlotIndex   = block->parentSlotIndex;
        copied.viewMode          = block->viewMode;
    }

    return items;
}

static void spawnClipboardItems(EditorState& state, const std::vector<CopiedBlock>& items, ImVec2 worldPosition)
{
    if (items.empty())
        return;

    std::vector<int> newIds(items.size(), -1);
    for (int index = 0; index < int(items.size()); index++)
    {
        const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, items[index].templateId);
        if (!blockTemplate)
            continue;
        newIds[index] = spawnBlock(state, *blockTemplate, worldPosition.x + items[index].offsetX, worldPosition.y + items[index].offsetY);
    }

    auto mapIndex = [&](int index) -> int {
        return (index >= 0 && index < int(newIds.size())) ? newIds[index] : -1;
    };

    for (int index = 0; index < int(items.size()); index++)
    {
        Block* block = findBlock(state, newIds[index]);
        if (!block)
            continue;

        const CopiedBlock& copied = items[index];
        block->info              = copied.info;
        block->returnType        = copied.returnType;
        block->returnNumericKind = copied.returnNumericKind;
        block->returnTypeName    = copied.returnTypeName;
        block->slots             = copied.slots;
        for (ArgumentSlot& slot : block->slots)
        {
            slot.reporterBlockId = mapIndex(slot.reporterBlockId);
            if (slot.reporterBlockId == -1)
                slot.shadowLiteral = slot.literal;
        }

        if (!copied.branches.empty())
        {
            block->branches.clear();
            for (const CopiedBranch& copiedBranch : copied.branches)
            {
                BlockBranch branch;
                branch.kind         = copiedBranch.kind;
                branch.codeFormat   = copiedBranch.codeFormat;
                branch.easyFormat   = copiedBranch.easyFormat;
                branch.cppFormat    = copiedBranch.cppFormat;
                branch.blockOpen    = copiedBranch.blockOpen;
                branch.blockClose   = copiedBranch.blockClose;
                branch.isInline     = copiedBranch.isInline;
                branch.slots        = copiedBranch.slots;
                for (ArgumentSlot& slot : branch.slots)
                    slot.reporterBlockId = mapIndex(slot.reporterBlockId);
                branch.firstChildId = mapIndex(copiedBranch.firstChildIndex);
                block->branches.push_back(std::move(branch));
            }
        }

        block->nextId            = mapIndex(copied.nextIndex);
        block->prevId            = mapIndex(copied.prevIndex);
        block->parentId          = mapIndex(copied.parentIndex);
        block->parentBranchIndex = (block->parentId == -1) ? -1 : copied.parentBranchIndex;
        block->parentSlotIndex   = (block->parentId == -1) ? -1 : copied.parentSlotIndex;
        block->viewMode          = copied.viewMode;
        block->label             = buildBlockCode(getBlockDisplayFormat(state, *block), collectSlotTexts(state, block->slots));
        block->partsNeedToUpdate = true;
    }

    clearSelection(state);
    for (int id : newIds)
    {
        if (Block* block = findBlock(state, id))
        {
            block->selected = true;
            if (state.interaction.lastSelectedBlockId == -1)
                state.interaction.lastSelectedBlockId = id;
        }
    }

    layoutAllBlocks(state);
    for (int id : newIds)
    {
        if (const Block* block = findBlock(state, id); block && block->prevId == -1 && block->parentId == -1)
            bringStackToFront(state, id);
    }
    markCodeNeedToUpdate(state);
}

static std::vector<CopiedBlock> buildSelectedSnapshot(const EditorState& state, ImVec2& outAnchor)
{
    std::vector<int> selectedIds;
    float minX = 0.0f, minY = 0.0f;
    bool first = true;

    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (!block || !block->selected)
            continue;
        selectedIds.push_back(id);
        minX  = first ? block->rect.x : std::min(minX, block->rect.x);
        minY  = first ? block->rect.y : std::min(minY, block->rect.y);
        first = false;
    }

    outAnchor = { minX, minY };
    return snapshotBlocksToClipboardItems(state, selectedIds, outAnchor);
}

static std::vector<CopiedBlock> buildSelectedStacksSnapshot(const EditorState& state, ImVec2& outAnchor)
{
    std::vector<int> allIds;
    std::unordered_set<int> seenIds;

    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (!block || !block->selected)
            continue;

        std::vector<int> stackIds;
        collectStackIds(state, id, stackIds);
        for (int stackId : stackIds)
        {
            if (seenIds.insert(stackId).second)
                allIds.push_back(stackId);
        }
    }

    float minX = 0.0f, minY = 0.0f;
    bool first = true;
    for (int id : allIds)
    {
        const Block* block = findBlock(state, id);
        if (!block)
            continue;
        minX  = first ? block->rect.x : std::min(minX, block->rect.x);
        minY  = first ? block->rect.y : std::min(minY, block->rect.y);
        first = false;
    }

    outAnchor = { minX, minY };
    return snapshotBlocksToClipboardItems(state, allIds, outAnchor);
}

void copySingleBlock(EditorState& state, int blockId)
{
    const Block* block = findBlock(state, blockId);
    if (!block)
        return;
    state.interaction.clipboard.items = snapshotBlocksToClipboardItems(state, { blockId }, { block->rect.x, block->rect.y });
}

void copyBlockStack(EditorState& state, int rootId)
{
    const Block* root = findBlock(state, rootId);
    if (!root)
        return;
    std::vector<int> ids;
    collectStackIds(state, rootId, ids);
    state.interaction.clipboard.items = snapshotBlocksToClipboardItems(state, ids, { root->rect.x, root->rect.y });
}

void copySelectedBlocks(EditorState& state)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> snapshot = buildSelectedSnapshot(state, anchor);
    if (!snapshot.empty())
        state.interaction.clipboard.items = std::move(snapshot);
}

void copySelectedStacks(EditorState& state)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> snapshot = buildSelectedStacksSnapshot(state, anchor);
    if (!snapshot.empty())
        state.interaction.clipboard.items = std::move(snapshot);
}

void pasteClipboard(EditorState& state, ImVec2 worldPosition)
{
    if (state.interaction.clipboard.empty())
        return;
    pushCurrentUndoSnapshot(state);
    spawnClipboardItems(state, state.interaction.clipboard.items, worldPosition);
}

void duplicateSingleBlock(EditorState& state, int blockId, const ImVec2* targetWorldPosition)
{
    const Block* block = findBlock(state, blockId);
    if (!block)
        return;
    pushCurrentUndoSnapshot(state);
    std::vector<CopiedBlock> temp = snapshotBlocksToClipboardItems(state, { blockId }, { block->rect.x, block->rect.y });
    ImVec2 position = targetWorldPosition ? *targetWorldPosition : ImVec2(block->rect.x + 36.0f, block->rect.y + 36.0f);
    spawnClipboardItems(state, temp, position);
}

void duplicateBlockStack(EditorState& state, int rootId, const ImVec2* targetWorldPosition)
{
    const Block* root = findBlock(state, rootId);
    if (!root)
        return;
    pushCurrentUndoSnapshot(state);
    std::vector<int> ids;
    collectStackIds(state, rootId, ids);
    std::vector<CopiedBlock> temp = snapshotBlocksToClipboardItems(state, ids, { root->rect.x, root->rect.y });
    ImVec2 position = targetWorldPosition ? *targetWorldPosition : ImVec2(root->rect.x + 36.0f, root->rect.y + 36.0f);
    spawnClipboardItems(state, temp, position);
}

void duplicateSelectedBlocks(EditorState& state, const ImVec2* targetWorldPosition)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> temp = buildSelectedSnapshot(state, anchor);
    if (temp.empty())
        return;
    pushCurrentUndoSnapshot(state);
    ImVec2 position = targetWorldPosition ? *targetWorldPosition : ImVec2(anchor.x + 36.0f, anchor.y + 36.0f);
    spawnClipboardItems(state, temp, position);
}

void duplicateSelectedStacks(EditorState& state, const ImVec2* targetWorldPosition)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> temp = buildSelectedStacksSnapshot(state, anchor);
    if (temp.empty())
        return;
    pushCurrentUndoSnapshot(state);
    ImVec2 position = targetWorldPosition ? *targetWorldPosition : ImVec2(anchor.x + 36.0f, anchor.y + 36.0f);
    spawnClipboardItems(state, temp, position);
}

#pragma endregion

#pragma region Block History (Undo / Redo)

bool canUndoBlockHistory(const EditorState& state) { return !state.history.undoStack.empty(); }
bool canRedoBlockHistory(const EditorState& state) { return !state.history.redoStack.empty(); }

void undoBlockHistory(EditorState& state)
{
    if (state.textEdit.editingBlockId != -1)
    {
        commitPillUndoTracking(state);
        clearActivePillEdit(state);
    }
    if (state.history.undoStack.empty())
        return;

    int limit = std::max(1, state.history.maxBlockUndoSteps);
    if (int(state.history.redoStack.size()) >= limit)
        state.history.redoStack.erase(state.history.redoStack.begin(),
            state.history.redoStack.begin() + (int(state.history.redoStack.size()) - limit + 1));
    state.history.redoStack.push_back(captureHistorySnapshot(state));

    BlockHistoryEntry previous = std::move(state.history.undoStack.back());
    state.history.undoStack.pop_back();
    applyHistorySnapshot(state, std::move(previous));
}

void redoBlockHistory(EditorState& state)
{
    if (state.textEdit.editingBlockId != -1)
    {
        commitPillUndoTracking(state);
        clearActivePillEdit(state);
    }
    if (state.history.redoStack.empty())
        return;

    int limit = std::max(1, state.history.maxBlockUndoSteps);
    if (int(state.history.undoStack.size()) >= limit)
        state.history.undoStack.erase(state.history.undoStack.begin(),
            state.history.undoStack.begin() + (int(state.history.undoStack.size()) - limit + 1));
    state.history.undoStack.push_back(captureHistorySnapshot(state));

    BlockHistoryEntry next = std::move(state.history.redoStack.back());
    state.history.redoStack.pop_back();
    applyHistorySnapshot(state, std::move(next));
}

void beginDragUndoTracking(EditorState& state)
{
    state.history.dragSnapshot    = captureHistorySnapshot(state);
    state.history.hasDragSnapshot = true;
}

void commitDragUndoTracking(EditorState& state)
{
    if (!state.history.hasDragSnapshot)
        return;

    if (!areHistorySnapshotsEqual(state.history.dragSnapshot, captureHistorySnapshot(state)))
        pushUndoSnapshotEntry(state, std::move(state.history.dragSnapshot));

    state.history.hasDragSnapshot = false;
    state.history.dragSnapshot    = {};
}

void beginPillUndoTracking(EditorState& state, int blockId, int argumentIndex, int branchIndex)
{
    const std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
    if (!slots || argumentIndex < 0 || argumentIndex >= int(slots->size()))
    {
        state.history.hasPillSnapshot = false;
        state.history.pillEditOriginalValue.clear();
        return;
    }

    state.history.pillSnapshot          = captureHistorySnapshot(state);
    state.history.pillEditOriginalValue = (*slots)[argumentIndex].literal;
    state.history.hasPillSnapshot       = true;
}

void commitPillUndoTracking(EditorState& state)
{
    if (!state.history.hasPillSnapshot)
        return;

    const std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, state.textEdit.editingBlockId, state.textEdit.editingBranchIndex);
    if (slots && state.textEdit.editingArgumentIndex >= 0 && state.textEdit.editingArgumentIndex < int(slots->size()))
    {
        if ((*slots)[state.textEdit.editingArgumentIndex].literal != state.history.pillEditOriginalValue)
            pushUndoSnapshotEntry(state, std::move(state.history.pillSnapshot));
    }

    state.history.hasPillSnapshot = false;
    state.history.pillSnapshot    = {};
    state.history.pillEditOriginalValue.clear();
}

#pragma endregion