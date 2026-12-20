// BlockTree.cpp : All puzzle-block tree operations, snapping, layout, spawning, deletion, tabs, copy/paste, and Undo/Redo
// Every loop over nextId/prevId/parentId includes a step cap so a broken link can never freeze the app
// link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree

#include "BlockTree.h"
#include "ProjectIO.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <imgui_internal.h> // Needed for ImGui::ClearActiveID() when deleting or undoing an actively edited block
#include <unordered_map>
#include <unordered_set>

#pragma region Lookup & Helpers

float getBlockHeaderHeight(BlockKind kind)
{
    if (kind == BlockKind::Hat)       return HAT_HEIGHT;
    if (kind == BlockKind::Container) return CONTAINER_HEADER_H;
    return BLOCK_HEIGHT;
}

Block* findBlock(EditorState& state, int id)
{
    if (id == -1)
        return nullptr;

    auto it = state.blocks.find(id);
    return (it != state.blocks.end()) ? &it->second : nullptr;
}

const Block* findBlock(const EditorState& state, int id)
{
    if (id == -1)
        return nullptr;

    auto it = state.blocks.find(id);
    return (it != state.blocks.end()) ? &it->second : nullptr;
}

const FieldSpec* getBlockFieldSpec(const EditorState& state, const Block& b, int argIndex)
{
    const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, b.templateId);
    if (tmplt && argIndex >= 0 && argIndex < int(tmplt->fields.size()))
        return &tmplt->fields[argIndex];
    return nullptr;
}

void markCodeNeedToUpdate(EditorState& state)
{
    state.codeCache.needToUpdate = true;
    if (!state.buildStatusError)
        state.buildStatusText.clear();
    markProjectDirty(state);
}

#pragma endregion

#pragma region Internal History Snapshot Helpers

static BlockHistoryEntry captureHistorySnapshot(const EditorState& state)
{
    BlockHistoryEntry entry;
    entry.blocks = state.blocks;
    entry.zOrder = state.zOrder;
    entry.tabs = state.tabs;
    entry.activeTabId = state.activeTabId;
    entry.nextId = state.nextId;
    entry.nextTabId = state.nextTabId;
    entry.selectedIdLast = state.selectedIdLast;
    return entry;
}

static bool areHistorySnapshotsEqual(const BlockHistoryEntry& a, const BlockHistoryEntry& b)
{
    if (a.zOrder != b.zOrder || a.blocks.size() != b.blocks.size() || a.tabs.size() != b.tabs.size())
        return false;

    for (size_t i = 0; i < a.tabs.size(); i++)
    {
        if (a.tabs[i].id != b.tabs[i].id || a.tabs[i].name != b.tabs[i].name)
            return false;
    }

    for (const auto& [id, blockA] : a.blocks)
    {
        auto it = b.blocks.find(id);
        if (it == b.blocks.end())
            return false;

        const Block& blockB = it->second;
        if (blockA.tabId != blockB.tabId ||
            std::abs(blockA.rect.x - blockB.rect.x) > 0.01f ||
            std::abs(blockA.rect.y - blockB.rect.y) > 0.01f ||
            blockA.nextId != blockB.nextId ||
            blockA.prevId != blockB.prevId ||
            blockA.parentId != blockB.parentId ||
            blockA.firstChildId != blockB.firstChildId ||
            blockA.arguments != blockB.arguments)
        {
            return false;
        }
    }
    return true;
}

static void pushUndoSnapshotEntry(EditorState& state, BlockHistoryEntry entry)
{
    int limit = std::max(1, state.maxBlockUndoSteps);
    if (int(state.blockUndoStack.size()) >= limit)
        state.blockUndoStack.erase(state.blockUndoStack.begin(),
            state.blockUndoStack.begin() + (int(state.blockUndoStack.size()) - limit + 1));

    state.blockUndoStack.push_back(std::move(entry));
    state.blockRedoStack.clear();
}

static void pushCurrentUndoSnapshot(EditorState& state)
{
    pushUndoSnapshotEntry(state, captureHistorySnapshot(state));
}

static void clearActivePillEdit(EditorState& state)
{
    if (state.editingBlockId != -1)
    {
        ImGui::ClearActiveID();
        state.editingBlockId               = -1;
        state.editingArgumentIndex         = -1;
        state.editingJustStarted           = false;
        if (state.activeTextTarget == ActiveTextTarget::BlockPill)
            state.activeTextTarget = ActiveTextTarget::None;
        state.fieldPopup.windowHovered     = false;
        state.fieldPopup.pillHovered       = false;
        state.fieldPopup.draggingSelection = false;
        state.fieldPopup.popupMin          = {};
        state.fieldPopup.popupMax          = {};
        stopPillTextInputIfIdle();
    }
}

static void applyHistorySnapshot(EditorState& state, BlockHistoryEntry entry)
{
    syncActiveTabCamera(state);

    state.blocks = std::move(entry.blocks);
    state.zOrder = std::move(entry.zOrder);
    state.tabs = std::move(entry.tabs);
    state.nextId = entry.nextId;
    state.nextTabId = entry.nextTabId;
    state.selectedIdLast = entry.selectedIdLast;

    if (state.tabs.empty())
        state.tabs = { { 0, "Main", 0.0f, 0.0f, 1.0f } };

    // Keep current tab active if it still exists; otherwise jump to the tab from the snapshot
    if (!findTabById(state, state.activeTabId))
    {
        state.activeTabId = findTabById(state, entry.activeTabId) ? entry.activeTabId : state.tabs[0].id;
        if (const ScriptTab* tab = findTabById(state, state.activeTabId))
        {
            state.camX = tab->camX;
            state.camY = tab->camY;
            state.zoom = tab->zoom;
        }
    }

    state.hoveredId = -1;
    state.draggedId = -1;
    state.draggedSnapBlockId = -1;
    state.draggedRoots.clear();
    state.pendingDragId = -1;
    state.pendingDragSingle = false;
    state.pendingDeselectId = -1;
    state.pendingCollapseSelectId = -1;
    state.pendingTemplateIndex = -1;
    state.boxSelectActive = false;
    state.boxSelectBaseIds.clear();
    state.draggingOverDeleteZone = false;
    state.contextBlockId = -1;
    state.renamingTabId = -1;
    state.hasDragUndoSnapshot = false;

    for (auto& [id, b] : state.blocks)
        b.partsNeedToUpdate = true;

    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);

    if (state.selectedIdLast != -1)
        state.syncCodeScrollToBlockId = state.selectedIdLast;
}

#pragma endregion

#pragma region Tree Queries & Hit Testing

static bool isInSubtreeDepth(const EditorState& state, int rootId, int searchId, int depth, int maxDepth)
{
    int loopedId = rootId;
    int steps = 0;

    while (loopedId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        if (loopedId == searchId)
            return true;

        const Block* block = findBlock(state, loopedId);
        if (!block)
            break;

        if (block->firstChildId != -1 &&
            isInSubtreeDepth(state, block->firstChildId, searchId, depth + 1, maxDepth))
            return true;

        loopedId = block->nextId;
    }
    return false;
}

bool isInSubtree(const EditorState& state, int rootId, int searchId)
{
    int maxDepth = int(state.blocks.size()) + 1;
    return isInSubtreeDepth(state, rootId, searchId, 0, maxDepth);
}

bool isBlockBeingDragged(const EditorState& state, int blockId)
{
    for (const DraggedStackRoot& dr : state.draggedRoots)
    {
        if (isInSubtree(state, dr.rootId, blockId))
            return true;
    }
    return false;
}

int findRootId(const EditorState& state, int blockId)
{
    int loopedId = blockId;
    int maxSteps = int(state.blocks.size()) + 1;

    for (int step = 0; loopedId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, loopedId);
        if (!block)
            break;

        if (block->prevId != -1)
            loopedId = block->prevId;
        else if (block->parentId != -1)
            loopedId = block->parentId;
        else
            return loopedId;
    }
    return blockId;
}

int findLowestInChainId(const EditorState& state, int blockId)
{
    int loopedId = blockId;
    int maxSteps = int(state.blocks.size()) + 1;

    for (int step = 0; loopedId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, loopedId);
        if (!block || block->nextId == -1)
            return loopedId;
        loopedId = block->nextId;
    }
    return blockId;
}

bool hitTestBlock(const Block& b, ImVec2 worldPos)
{
    SDL_FPoint pt = { worldPos.x, worldPos.y };
    if (b.kind == BlockKind::Statement || b.kind == BlockKind::Hat)
        return SDL_PointInRectFloat(&pt, &b.rect);

    SDL_FRect header = { b.rect.x, b.rect.y, b.rect.w, CONTAINER_HEADER_H };
    SDL_FRect spine = { b.rect.x, b.rect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
    SDL_FRect footer = { b.rect.x, b.rect.y + CONTAINER_HEADER_H + b.innerHeight, b.rect.w, CONTAINER_FOOTER_H };

    return SDL_PointInRectFloat(&pt, &header)
        || SDL_PointInRectFloat(&pt, &spine)
        || SDL_PointInRectFloat(&pt, &footer);
}

bool hitTestBlockBox(const Block& b, const SDL_FRect& worldBox)
{
    if (b.kind == BlockKind::Statement || b.kind == BlockKind::Hat)
        return SDL_HasRectIntersectionFloat(&b.rect, &worldBox);

    // For Containers, test Header, Spine, and Footer so boxing inside the empty middle selects inner blocks only
    SDL_FRect header = { b.rect.x, b.rect.y, b.rect.w, CONTAINER_HEADER_H };
    SDL_FRect spine = { b.rect.x, b.rect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
    SDL_FRect footer = { b.rect.x, b.rect.y + CONTAINER_HEADER_H + b.innerHeight, b.rect.w, CONTAINER_FOOTER_H };

    return SDL_HasRectIntersectionFloat(&header, &worldBox)
        || SDL_HasRectIntersectionFloat(&spine, &worldBox)
        || SDL_HasRectIntersectionFloat(&footer, &worldBox);
}

int findTopBlockAt(const EditorState& state, ImVec2 worldPos)
{
    for (int i = int(state.zOrder.size()) - 1; i >= 0; i--)
    {
        int id = state.zOrder[i];
        const Block* block = findBlock(state, id);
        if (block && block->tabId == state.activeTabId && hitTestBlock(*block, worldPos))
            return id;
    }
    return -1;
}

SnapTarget findSnapTarget(const EditorState& state, int draggedId)
{
    SnapTarget best;
    const Block* dragged = findBlock(state, draggedId);
    if (!dragged)
        return best;

    if (dragged->kind == BlockKind::Hat)
        return best; // Entry Hat blocks always start stacks and never snap below/inside other blocks

    for (int targetId : state.zOrder)
    {
        if (isInSubtree(state, draggedId, targetId) || isBlockBeingDragged(state, targetId))
            continue;

        const Block* target = findBlock(state, targetId);
        if (!target || target->tabId != dragged->tabId)
            continue;

        // 1. Check snapping INSIDE a Container's {...} (top-level declarations never nest inside containers)
        if (target->kind == BlockKind::Container && !dragged->isTopLevel)
        {
            float snapX = target->rect.x + CONTAINER_SPINE_W;
            float snapY = target->rect.y + CONTAINER_HEADER_H;
            float dx = std::abs(dragged->rect.x - snapX);
            float dy = std::abs(dragged->rect.y - snapY);

            if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
                best = { true, targetId, true, snapX, snapY, std::max(50.0f, target->rect.w - CONTAINER_SPINE_W), dx + dy };
        }

        // 2. Check snapping BELOW any block (top-level blocks only stack with other root-level top-level blocks)
        bool canSnapBelow = dragged->isTopLevel
            ? (target->isTopLevel && target->parentId == -1)
            : !target->isTopLevel;
        if (canSnapBelow)
        {
            float snapX = target->rect.x;
            float snapY = target->rect.y + target->rect.h;
            float dx = std::abs(dragged->rect.x - snapX);
            float dy = std::abs(dragged->rect.y - snapY);

            if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
                best = { true, targetId, false, snapX, snapY, target->rect.w, dx + dy };
        }
    }

    return best;
}

#pragma endregion

#pragma region Internal Tree Link Helpers

static void setParentForChain(EditorState& state, int startId, int newParentId)
{
    int loopedId = startId;
    int maxSteps = int(state.blocks.size()) + 1;

    for (int step = 0; loopedId != -1 && step < maxSteps; step++)
    {
        Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        b->parentId = newParentId;
        loopedId = b->nextId;
    }
}

static void detachFromAbove(EditorState& state, int blockId)
{
    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    int prevId = b->prevId;
    int parentId = b->parentId;

    if (prevId != -1)
    {
        if (Block* prev = findBlock(state, prevId))
            prev->nextId = -1;
    }
    else if (parentId != -1)
    {
        if (Block* parent = findBlock(state, parentId); parent && parent->firstChildId == blockId)
            parent->firstChildId = -1;
    }

    b->prevId = -1;
    setParentForChain(state, blockId, -1);
}

static void removeBlockAndSpliceItsStack(EditorState& state, int blockId, bool keepInnerChildren)
{
    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    int prevId = b->prevId;
    int parentId = b->parentId;
    int nextId = b->nextId;
    int childId = b->firstChildId;

    if (keepInnerChildren && childId != -1)
    {
        Block* child = findBlock(state, childId);
        int lowestBlockId = findLowestInChainId(state, childId);
        Block* lowestBlock = findBlock(state, lowestBlockId);

        setParentForChain(state, childId, parentId);

        if (child)
            child->prevId = prevId;

        if (prevId != -1)
        {
            if (Block* prev = findBlock(state, prevId))
                prev->nextId = childId;
        }
        else if (parentId != -1)
        {
            if (Block* parent = findBlock(state, parentId); parent && parent->firstChildId == blockId)
                parent->firstChildId = childId;
        }

        if (lowestBlock)
            lowestBlock->nextId = nextId;

        if (nextId != -1)
        {
            if (Block* next = findBlock(state, nextId))
                next->prevId = lowestBlockId;
        }

        b->firstChildId = -1;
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
            if (Block* parent = findBlock(state, parentId); parent && parent->firstChildId == blockId)
                parent->firstChildId = nextId;
        }
    }

    b->prevId = -1;
    b->nextId = -1;
    b->parentId = -1;
}

static void unlinkBlockCompletely(EditorState& state, int blockId)
{
    detachFromAbove(state, blockId);

    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    int nextId = b->nextId;
    int childId = b->firstChildId;

    b->nextId = -1;
    b->firstChildId = -1;

    if (nextId != -1)
    {
        if (Block* next = findBlock(state, nextId))
            next->prevId = -1;
        setParentForChain(state, nextId, -1);
    }

    if (childId != -1)
    {
        if (Block* child = findBlock(state, childId))
            child->prevId = -1;
        setParentForChain(state, childId, -1);
    }
}

static void collectStackIdsDepth(const EditorState& state, int startId, std::vector<int>& outIds, int depth, int maxDepth)
{
    int loopedId = startId;
    int steps = 0;

    while (loopedId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        outIds.push_back(loopedId);
        const Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        if (b->firstChildId != -1)
            collectStackIdsDepth(state, b->firstChildId, outIds, depth + 1, maxDepth);

        loopedId = b->nextId;
    }
}

static void collectStackIds(const EditorState& state, int startId, std::vector<int>& outIds)
{
    int maxDepth = int(state.blocks.size()) + 1;
    collectStackIdsDepth(state, startId, outIds, 0, maxDepth);
}

static float layoutChainDepth(EditorState& state, int startId, float x, float y, int depth, int maxDepth)
{
    float totalH = 0.0f;
    int loopedId = startId;
    int steps = 0;

    while (loopedId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        b->rect.x = x;
        b->rect.y = y + totalH;

        if (b->kind == BlockKind::Container)
        {
            float innerH = 0.0f;
            if (b->firstChildId != -1)
                innerH = layoutChainDepth(
                    state,
                    b->firstChildId,
                    x + CONTAINER_SPINE_W,
                    y + totalH + CONTAINER_HEADER_H,
                    depth + 1,
                    maxDepth
                );

            innerH = std::max(CONTAINER_MIN_INNER_H, innerH);
            b->innerHeight = innerH;
            b->rect.h = CONTAINER_HEADER_H + innerH + CONTAINER_FOOTER_H;
        }
        else if (b->kind == BlockKind::Hat)
            b->rect.h = HAT_HEIGHT;
        else
            b->rect.h = BLOCK_HEIGHT;

        totalH += b->rect.h;
        loopedId = b->nextId;
    }

    return totalH;
}

// Extracts all selected blocks cleanly from their surrounding stacks
// - singleBlocksOnly == true: preserves links between adjacent selected blocks, stitches unselected neighbors back together
// - singleBlocksOnly == false: detaches top-most selected blocks and moves their full attached sub-stacks
static std::vector<int> extractSelectedSubtrees(EditorState& state, bool singleBlocksOnly)
{
    std::vector<int> selectedIds;
    std::unordered_set<int> selectedSet;

    for (int id : state.zOrder)
    {
        if (const Block* b = findBlock(state, id); b && b->selected)
        {
            selectedIds.push_back(id);
            selectedSet.insert(id);
        }
    }

    if (selectedIds.empty())
        return {};

    if (singleBlocksOnly)
    {
        struct SelectedChain { int headId; int tailId; };
        std::vector<SelectedChain> chains;

        int maxSteps = int(state.blocks.size()) + 1;
        for (int id : selectedIds)
        {
            const Block* b = findBlock(state, id);
            if (!b)
                continue;

            bool isHead = (b->prevId == -1 || !selectedSet.contains(b->prevId));
            if (!isHead)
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

        for (const SelectedChain& ch : chains)
        {
            Block* head = findBlock(state, ch.headId);
            Block* tail = findBlock(state, ch.tailId);
            if (!head || !tail)
                continue;

            int abovePrev = head->prevId;
            int aboveParent = head->parentId;
            int belowNext = tail->nextId;

            bool hasUnselectedPrev = (abovePrev != -1 && !selectedSet.contains(abovePrev));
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
                        setParentForChain(state, belowNext, aboveParent);
                    }
                    else
                    {
                        if (Block* parent = findBlock(state, aboveParent); parent && parent->firstChildId == ch.headId)
                            parent->firstChildId = belowNext;
                        setParentForChain(state, belowNext, aboveParent);
                    }
                }
                else
                {
                    if (hasUnselectedPrev)
                    {
                        if (Block* prev = findBlock(state, abovePrev))
                            prev->nextId = -1;
                    }
                    else if (Block* parent = findBlock(state, aboveParent); parent && parent->firstChildId == ch.headId)
                    {
                        parent->firstChildId = -1;
                    }
                }

                head->prevId = -1;
                int cur = ch.headId;
                for (int step = 0; cur != -1 && step < maxSteps; step++)
                {
                    Block* cb = findBlock(state, cur);
                    if (!cb)
                        break;
                    cb->parentId = -1;
                    if (cur == ch.tailId)
                        break;
                    cur = cb->nextId;
                }
                tail->nextId = -1;
            }
            else if (belowNext != -1)
            {
                tail->nextId = -1;
                if (Block* below = findBlock(state, belowNext))
                    below->prevId = -1;
                setParentForChain(state, belowNext, -1);
            }
        }
    }
    else
    {
        int maxSteps = int(state.blocks.size()) + 1;
        for (int id : selectedIds)
        {
            bool hasSelectedAncestor = false;
            int probeId = id;
            for (int step = 0; step < maxSteps; step++)
            {
                const Block* pb = findBlock(state, probeId);
                if (!pb)
                    break;
                int upId = (pb->prevId != -1) ? pb->prevId : pb->parentId;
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
        const Block* b = findBlock(state, id);
        if (b && b->prevId == -1 && (b->parentId == -1 || !selectedSet.contains(b->parentId)))
            rootIds.push_back(id);
    }
    return rootIds;
}

#pragma endregion

#pragma region Selection, Pill Layout & Variables

void selectSingleBlock(EditorState& state, int blockId)
{
    for (auto& [id, b] : state.blocks)
        b.selected = (id == blockId);
    state.selectedIdLast = findBlock(state, blockId) ? blockId : -1;
}

void selectWholeStack(EditorState& state, int blockId)
{
    int rootId = findRootId(state, blockId);
    std::vector<int> stackIds;
    collectStackIds(state, rootId, stackIds);

    for (auto& [id, b] : state.blocks)
        b.selected = (std::find(stackIds.begin(), stackIds.end(), id) != stackIds.end());

    state.selectedIdLast = blockId;
}

void selectAllBlocks(EditorState& state)
{
    state.selectedIdLast = -1;
    for (int id : state.zOrder)
    {
        if (Block* b = findBlock(state, id); b && b->tabId == state.activeTabId)
        {
            b->selected = true;
            state.selectedIdLast = id;
        }
    }
}

void selectBlocksInBox(EditorState& state, const SDL_FRect& worldBox, const std::vector<int>* baseSelectedIds)
{
    std::unordered_set<int> baseSet;
    if (baseSelectedIds)
    {
        for (int id : *baseSelectedIds)
            baseSet.insert(id);
    }

    state.selectedIdLast = -1;
    for (int id : state.zOrder)
    {
        if (Block* b = findBlock(state, id))
        {
            if (b->tabId != state.activeTabId)
            {
                b->selected = false;
                continue;
            }
            bool inBase = baseSet.contains(id);
            bool hitBox = hitTestBlockBox(*b, worldBox);
            b->selected = inBase || hitBox;
            if (b->selected)
                state.selectedIdLast = id;
        }
    }
}

void clearSelection(EditorState& state)
{
    for (auto& [id, b] : state.blocks)
        b.selected = false;
    state.selectedIdLast = -1;
}

int countSelectedBlocks(const EditorState& state)
{
    int count = 0;
    for (const auto& [id, b] : state.blocks)
        if (b.selected) count++;
    return count;
}

void measureBlockParts(const EditorState& state, Block& b, ImFont* blockFont)
{
    splitFormatParts(b.codeFormat, b.staticParts);
    b.staticLocalX.resize(b.staticParts.size());
    b.argumentLocalRects.resize(b.arguments.size());

    auto measureWidth = [&](const std::string& text) -> float {
        if (text.empty() || !blockFont)
            return 0.0f;
        return blockFont->CalcTextSizeA(16.0f, FLT_MAX, 0.0f, text.c_str(), text.c_str() + text.size()).x + 2.0f;
        };

    float headerH = getBlockHeaderHeight(b.kind);
    float pillH = 24.0f;
    float pillY = (headerH - pillH) * 0.5f;
    float currentX = 14.0f;

    for (int i = 0; i < int(b.staticParts.size()); i++)
    {
        b.staticLocalX[i] = currentX;
        currentX += measureWidth(b.staticParts[i]);

        if (i < int(b.arguments.size()))
        {
            currentX += 4.0f;
            const FieldSpec* field = getBlockFieldSpec(state, b, i);
            bool isDropdown = (field && field->kind == FieldKind::Dropdown);
            bool hasSwatch = false;
            if (isDropdown)
            {
                for (const DropdownOption& opt : field->options)
                {
                    if (opt.value == b.arguments[i] && opt.hasSwatch)
                    {
                        hasSwatch = true;
                        break;
                    }
                }
            }

            float extraW = (isDropdown ? 16.0f : 0.0f) + (hasSwatch ? 14.0f : 0.0f);
            float pillW = std::max(28.0f, measureWidth(b.arguments[i]) + 14.0f + extraW);
            b.argumentLocalRects[i] = { currentX, pillY, pillW, pillH };
            currentX += pillW + 4.0f;
        }
    }

    b.rect.w = std::max(76.0f, currentX + 14.0f);
    b.partsNeedToUpdate = false;
}

static void parseSingleParam(std::string param, std::string& outType, std::string& outName)
{
    outType.clear();
    outName.clear();

    size_t eqPos = param.find('=');
    if (eqPos != std::string::npos)
        param = param.substr(0, eqPos);

    while (!param.empty() && std::isspace(static_cast<unsigned char>(param.back())))
        param.pop_back();
    if (param.empty())
        return;

    size_t nameEnd = param.size();
    size_t nameStart = nameEnd;
    while (nameStart > 0 && (std::isalnum(static_cast<unsigned char>(param[nameStart - 1])) || param[nameStart - 1] == '_'))
        nameStart--;

    if (nameStart == nameEnd)
        return;

    outName = param.substr(nameStart, nameEnd - nameStart);
    outType = param.substr(0, nameStart);
}

static std::string cleanTypeName(std::string rawType)
{
    size_t constPos = rawType.find("const");
    if (constPos != std::string::npos &&
        (constPos == 0 || !std::isalnum(static_cast<unsigned char>(rawType[constPos - 1]))) &&
        (constPos + 5 >= rawType.size() || !std::isalnum(static_cast<unsigned char>(rawType[constPos + 5]))))
    {
        rawType.erase(constPos, 5);
    }

    std::string cleaned;
    for (char ch : rawType)
    {
        if (ch != '&' && ch != '*' && !std::isspace(static_cast<unsigned char>(ch)))
            cleaned.push_back(ch);
    }
    return cleaned;
}

static bool isOpaqueResourceType(const std::string& typeName)
{
    return typeName == "Texture2D" || typeName == "Font"  || typeName == "Sound" ||
           typeName == "Music"     || typeName == "Model" || typeName == "Camera2D" ||
           typeName == "Camera3D";
}

struct CollectedSymbols
{
    std::vector<std::string> assignScalars; // Assignable scalar variables & struct scalar fields
    std::vector<std::string> enumConstants; // Read-only EnumName::Value entries
    std::vector<std::string> lists;         // std::vector<...> variables
    std::vector<std::string> structs;       // Struct object instances (player, b)
    std::vector<std::string> colors;        // Color variables & struct Color fields
    std::vector<std::string> funcs;         // Custom functions
    std::vector<std::string> types;         // Custom Struct/Enum types + primitives
};

static CollectedSymbols gatherAllSymbols(const EditorState& state)
{
    CollectedSymbols sym;
    auto pushUnique = [](std::vector<std::string>& vec, const std::string& val) {
        if (!val.empty() && std::find(vec.begin(), vec.end(), val) == vec.end())
            vec.push_back(val);
    };

    // 1. Collect Struct definitions + typed members, Functions, and declared Types
    struct StructMember { std::string name; std::string type; };
    std::unordered_map<std::string, std::vector<StructMember>> structMembers;
    std::unordered_map<std::string, std::string> listElemTypes;
    int maxSteps = int(state.blocks.size()) + 1;

    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b) continue;
        const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, b->templateId);
        if (!tmplt) continue;

        for (int i = 0; i < int(tmplt->fields.size()) && i < int(b->arguments.size()); i++)
        {
            if (tmplt->fields[i].declaresFunc) pushUnique(sym.funcs, b->arguments[i]);
            if (tmplt->fields[i].declaresType) pushUnique(sym.types, b->arguments[i]);
        }

        if (b->templateId == "cpp.struct" && !b->arguments.empty() && !b->arguments[0].empty())
        {
            std::vector<StructMember>& members = structMembers[b->arguments[0]];
            int childId = b->firstChildId;
            for (int step = 0; childId != -1 && step < maxSteps; step++)
            {
                const Block* cb = findBlock(state, childId);
                if (!cb) break;

                if ((cb->templateId == "cpp.struct_field" || cb->templateId == "cpp.struct_field_custom") &&
                    cb->arguments.size() >= 2 && !cb->arguments[1].empty())
                {
                    members.push_back({ cb->arguments[1], cleanTypeName(cb->arguments[0]) });
                }
                else if (cb->templateId == "raylib.color_hsv" || cb->templateId == "raylib.color_fade")
                {
                    if (!cb->arguments.empty() && !cb->arguments[0].empty())
                        members.push_back({ cb->arguments[0], "Color" });
                }
                else if (const BlockTemplate* cTmplt = findTemplateById(state.blockTemplates, cb->templateId))
                {
                    for (int fi = 0; fi < int(cTmplt->fields.size()) && fi < int(cb->arguments.size()); fi++)
                    {
                        if (cTmplt->fields[fi].declaresVar && !cb->arguments[fi].empty())
                            members.push_back({ cb->arguments[fi], "" });
                    }
                }
                childId = cb->nextId;
            }
        }
    }

    pushUnique(sym.types, "int");
    pushUnique(sym.types, "float");
    pushUnique(sym.types, "bool");
    pushUnique(sym.types, "std::string");

    auto classifyAndAddVar = [&](const std::string& rawType, const std::string& varName) {
        if (varName.empty())
            return;

        std::string typeName = cleanTypeName(rawType);
        if (typeName == "Color")
        {
            pushUnique(sym.colors, varName);
            return;
        }
        if (isOpaqueResourceType(typeName))
            return;

        auto itStruct = structMembers.find(typeName);
        if (itStruct != structMembers.end())
        {
            pushUnique(sym.structs, varName);
            for (const StructMember& m : itStruct->second)
            {
                std::string fullMember = varName + "." + m.name;
                if (m.type == "Color")
                    pushUnique(sym.colors, fullMember);
                else if (!isOpaqueResourceType(m.type))
                    pushUnique(sym.assignScalars, fullMember);
            }
            return;
        }

        pushUnique(sym.assignScalars, varName);
    };

    // 2. Collect variables, lists, colors, and enum values across blocks
    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b) continue;

        const Block* parent = (b->parentId != -1) ? findBlock(state, b->parentId) : nullptr;
        if (parent && parent->templateId == "cpp.struct")
            continue;

        if (parent && parent->templateId == "cpp.enum" && b->templateId == "cpp.enum_value")
        {
            if (!parent->arguments.empty() && !parent->arguments[0].empty() &&
                !b->arguments.empty() && !b->arguments[0].empty())
            {
                pushUnique(sym.enumConstants, parent->arguments[0] + "::" + b->arguments[0]);
            }
            continue;
        }

        if ((b->templateId == "cpp.list_create" || b->templateId == "cpp.global_list") && b->arguments.size() >= 2)
        {
            std::string elemType = cleanTypeName(b->arguments[0]);
            std::string listName = b->arguments[1];
            if (!listName.empty())
            {
                pushUnique(sym.lists, listName);
                if (!elemType.empty())
                    listElemTypes[listName] = elemType;
            }
            continue;
        }

        if (b->templateId == "cpp.list_foreach" || b->templateId == "cpp.for_repeat")
            continue;

        if (b->templateId == "raylib.color_hsv" || b->templateId == "raylib.color_fade")
        {
            if (!b->arguments.empty())
                classifyAndAddVar("Color", b->arguments[0]);
            continue;
        }

        if (b->templateId == "raylib.load_texture" || b->templateId == "raylib.load_font" ||
            b->templateId == "raylib.load_sound"   || b->templateId == "raylib.load_music" ||
            b->templateId == "raylib.load_model"   || b->templateId == "raylib.camera_2d" ||
            b->templateId == "raylib.camera_3d")
            continue;

        if ((b->templateId == "cpp.var_of_type" || b->templateId == "cpp.global_struct_var" ||
             b->templateId == "cpp.var_typed"   || b->templateId == "cpp.global_var" ||
             b->templateId == "cpp.struct_field_custom") &&
            b->arguments.size() >= 2)
        {
            classifyAndAddVar(b->arguments[0], b->arguments[1]);
            continue;
        }

        const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, b->templateId);
        if (!tmplt) continue;

        for (int i = 0; i < int(tmplt->fields.size()) && i < int(b->arguments.size()); i++)
        {
            if (tmplt->fields[i].declaresVar && !b->arguments[i].empty())
                classifyAndAddVar("", b->arguments[i]);
        }
    }

    // 3. Scope-aware symbols for the enclosing Function and Reverse Loop(s)
    if (state.editingBlockId != -1)
    {
        const Block* cur = findBlock(state, state.editingBlockId);
        for (int step = 0; cur && step < maxSteps; step++)
        {
            if (cur->templateId == "cpp.list_reverse_for" && !cur->arguments.empty())
            {
                pushUnique(sym.assignScalars, "i");
                auto itElem = listElemTypes.find(cur->arguments[0]);
                if (itElem != listElemTypes.end())
                    classifyAndAddVar(itElem->second, cur->arguments[0] + "[i]");
            }

            if (cur->templateId == "cpp.list_foreach" && cur->arguments.size() >= 2)
            {
                auto itElem = listElemTypes.find(cur->arguments[1]);
                classifyAndAddVar((itElem != listElemTypes.end()) ? itElem->second : "", cur->arguments[0]);
            }

            if (cur->templateId == "cpp.for_repeat" && !cur->arguments.empty())
                pushUnique(sym.assignScalars, cur->arguments[0]);

            if (cur->templateId == "cpp.list_reverse_for" && !cur->arguments.empty())
            {
                pushUnique(sym.assignScalars, "i");
                auto itElem = listElemTypes.find(cur->arguments[0]);
                if (itElem != listElemTypes.end())
                    classifyAndAddVar(itElem->second, cur->arguments[0] + "[i]");
            }

            if (cur->isFunction)
            {
                std::string paramsStr;
                if (cur->templateId == "cpp.func_void" && cur->arguments.size() >= 2)
                    paramsStr = cur->arguments[1];
                else if (cur->templateId == "cpp.func_typed" && cur->arguments.size() >= 3)
                    paramsStr = cur->arguments[2];

                size_t start = 0;
                while (start <= paramsStr.size())
                {
                    size_t comma = paramsStr.find(',', start);
                    std::string oneParam = (comma == std::string::npos)
                        ? paramsStr.substr(start)
                        : paramsStr.substr(start, comma - start);

                    std::string pType, pName;
                    parseSingleParam(oneParam, pType, pName);
                    classifyAndAddVar(pType, pName);

                    if (comma == std::string::npos)
                        break;
                    start = comma + 1;
                }
                break;
            }
            cur = (cur->parentId != -1) ? findBlock(state, cur->parentId) : nullptr;
        }
    }

    return sym;
}

std::vector<std::string> collectDeclaredVariables(const EditorState& state)
{
    CollectedSymbols sym = gatherAllSymbols(state);
    std::vector<std::string> out = sym.assignScalars;
    for (const std::string& ec : sym.enumConstants)
        out.push_back(ec);
    return out;
}

std::vector<std::string> collectDeclaredFunctions(const EditorState& state)
{
    return gatherAllSymbols(state).funcs;
}

std::vector<std::string> collectDeclaredTypes(const EditorState& state)
{
    return gatherAllSymbols(state).types;
}

std::vector<std::string> collectSuggestionsForField(const EditorState& state, const FieldSpec& field)
{
    if (field.declaresVar || field.declaresFunc || field.declaresType || field.suggest == "none")
        return {};

    CollectedSymbols sym = gatherAllSymbols(state);

    if (field.suggest == "funcs")       return sym.funcs;
    if (field.suggest == "types")       return sym.types;
    if (field.suggest == "lists")       return sym.lists;
    if (field.suggest == "structs")     return sym.structs;
    if (field.suggest == "colors")      return sym.colors;
    if (field.suggest == "assign_vars") return sym.assignScalars;

    std::vector<std::string> out = sym.assignScalars;
    for (const std::string& ec : sym.enumConstants)
        out.push_back(ec);
    return out;
}

#pragma endregion

#pragma region Script Tabs

ScriptTab* findTabById(EditorState& state, int tabId)
{
    for (ScriptTab& tab : state.tabs)
        if (tab.id == tabId)
            return &tab;
    return nullptr;
}

const ScriptTab* findTabById(const EditorState& state, int tabId)
{
    for (const ScriptTab& tab : state.tabs)
        if (tab.id == tabId)
            return &tab;
    return nullptr;
}

void syncActiveTabCamera(EditorState& state)
{
    if (ScriptTab* tab = findTabById(state, state.activeTabId))
    {
        tab->camX = state.camX;
        tab->camY = state.camY;
        tab->zoom = state.zoom;
    }
}

void switchActiveTab(EditorState& state, int newTabId)
{
    if (newTabId == state.activeTabId)
        return;

    const ScriptTab* target = findTabById(state, newTabId);
    if (!target)
        return;

    clearActivePillEdit(state);
    clearSelection(state);
    state.hoveredId = -1;
    state.pendingDragId = -1;
    state.pendingDeselectId = -1;
    state.pendingCollapseSelectId = -1;
    state.boxSelectActive = false;
    state.boxSelectBaseIds.clear();

    syncActiveTabCamera(state);
    state.activeTabId = newTabId;

    if (const ScriptTab* nextTab = findTabById(state, newTabId))
    {
        state.camX = nextTab->camX;
        state.camY = nextTab->camY;
        state.zoom = nextTab->zoom;
    }
}

int createScriptTab(EditorState& state, const std::string& name)
{
    pushCurrentUndoSnapshot(state);
    syncActiveTabCamera(state);

    int newId = state.nextTabId++;
    std::string finalName = name;
    if (finalName.empty())
        finalName = "Script " + std::to_string(state.tabs.size() + 1);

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

    std::string newName = sourceTab->name + " Copy";
    float copyCamX = sourceTab->camX;
    float copyCamY = sourceTab->camY;
    float copyZoom = sourceTab->zoom;

    int newTabId = state.nextTabId++;
    auto insertPos = std::find_if(state.tabs.begin(), state.tabs.end(),
        [&](const ScriptTab& t) { return t.id == sourceTabId; });
    if (insertPos != state.tabs.end())
        ++insertPos;
    state.tabs.insert(insertPos, { newTabId, newName, copyCamX, copyCamY, copyZoom });

    std::unordered_map<int, int> oldToNewId;
    std::vector<int> clonedIds;
    for (int id : state.zOrder)
    {
        const Block* src = findBlock(state, id);
        if (!src || src->tabId != sourceTabId)
            continue;

        int newId = state.nextId++;
        oldToNewId[id] = newId;
        clonedIds.push_back(newId);

        Block copy = *src;
        copy.id = newId;
        copy.tabId = newTabId;
        copy.selected = false;
        state.blocks[newId] = std::move(copy);
    }

    // Append cloned IDs AFTER the loop finishes so iterating zOrder stays safe
    for (int newId : clonedIds)
        state.zOrder.push_back(newId);

    auto remap = [&](int oldId) -> int {
        auto it = oldToNewId.find(oldId);
        return (it != oldToNewId.end()) ? it->second : -1;
        };

    for (int newId : clonedIds)
    {
        Block& b = state.blocks[newId];
        b.nextId = remap(b.nextId);
        b.prevId = remap(b.prevId);
        b.parentId = remap(b.parentId);
        b.firstChildId = remap(b.firstChildId);
    }

    switchActiveTab(state, newTabId);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
    return newTabId;
}

void moveScriptTab(EditorState& state, int tabId, int delta)
{
    int idx = -1;
    for (int i = 0; i < int(state.tabs.size()); i++)
    {
        if (state.tabs[i].id == tabId)
        {
            idx = i;
            break;
        }
    }

    int targetIdx = idx + delta;
    if (idx < 0 || targetIdx < 0 || targetIdx >= int(state.tabs.size()))
        return;

    pushCurrentUndoSnapshot(state);
    std::swap(state.tabs[idx], state.tabs[targetIdx]);
    markCodeNeedToUpdate(state);
}

void deleteScriptTab(EditorState& state, int tabId)
{
    if (state.tabs.size() <= 1)
        return;

    int idx = -1;
    for (int i = 0; i < int(state.tabs.size()); i++)
    {
        if (state.tabs[i].id == tabId)
        {
            idx = i;
            break;
        }
    }
    if (idx < 0)
        return;

    pushCurrentUndoSnapshot(state);

    if (const Block* editB = findBlock(state, state.editingBlockId); editB && editB->tabId == tabId)
        clearActivePillEdit(state);

    std::erase_if(state.zOrder, [&](int id) {
        const Block* b = findBlock(state, id);
        return !b || b->tabId == tabId;
        });
    std::erase_if(state.blocks, [&](const auto& pair) {
        return pair.second.tabId == tabId;
        });

    state.tabs.erase(state.tabs.begin() + idx);

    if (state.activeTabId == tabId)
    {
        int fallbackIdx = std::min(idx, int(state.tabs.size()) - 1);
        state.activeTabId = state.tabs[fallbackIdx].id;
        state.camX = state.tabs[fallbackIdx].camX;
        state.camY = state.tabs[fallbackIdx].camY;
        state.zoom = state.tabs[fallbackIdx].zoom;
    }

    clearSelection(state);
    state.hoveredId = -1;
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

// Positions moved stacks cleanly in the center of `targetTab`'s current camera view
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
            const Block* b = findBlock(state, id);
            if (!b)
                continue;
            if (first)
            {
                minX = b->rect.x;
                minY = b->rect.y;
                maxX = b->rect.x + b->rect.w;
                maxY = b->rect.y + b->rect.h;
                first = false;
            }
            else
            {
                minX = std::min(minX, b->rect.x);
                minY = std::min(minY, b->rect.y);
                maxX = std::max(maxX, b->rect.x + b->rect.w);
                maxY = std::max(maxY, b->rect.y + b->rect.h);
            }
        }
    }
    if (first)
        return;

    float deltaX = 48.0f - minX;
    float deltaY = 36.0f - minY;
    if (state.canvasSize.x > 20.0f && state.canvasSize.y > 20.0f)
    {
        float dpi = std::max(0.1f, ImGui::GetStyle().FontScaleDpi);
        float targetEz = targetTab->zoom * dpi;
        float visibleW = state.canvasSize.x / targetEz;
        float visibleH = state.canvasSize.y / targetEz;

        float boxW = maxX - minX;
        float boxH = maxY - minY;
        float centerX = targetTab->camX + visibleW * 0.5f;
        float centerY = targetTab->camY + visibleH * 0.5f;

        deltaX = (centerX - boxW * 0.5f) - minX;
        deltaY = (centerY - boxH * 0.5f) - minY;

        // If a tall stack exceeds most of the screen height, keep its top header visible instead of scrolling above view
        if (boxH > visibleH * 0.85f)
            deltaY = (targetTab->camY + 28.0f / targetEz) - minY;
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
        if (id == state.editingBlockId)
            clearActivePillEdit(state);

        if (Block* sb = findBlock(state, id))
        {
            sb->tabId = targetTabId;
            sb->selected = false;
        }
    }

    centerMovedRootsInTabView(state, { rootId }, targetTabId);
    bringStackToFront(state, rootId);

    state.selectedIdLast = -1;
    state.hoveredId = -1;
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
            if (id == state.editingBlockId)
                clearActivePillEdit(state);

            if (Block* sb = findBlock(state, id))
            {
                sb->tabId = targetTabId;
                sb->selected = false;
            }
        }
    }

    centerMovedRootsInTabView(state, rootIds, targetTabId);
    for (int rootId : rootIds)
        bringStackToFront(state, rootId);

    state.selectedIdLast = -1;
    state.hoveredId = -1;
    markCodeNeedToUpdate(state);
}

void transferDraggedStacksToTab(EditorState& state, int targetTabId, ImVec2 mouseWorldInNewTab)
{
    if (state.draggedId == -1 || targetTabId == state.activeTabId || !findTabById(state, targetTabId))
        return;

    for (const DraggedStackRoot& dr : state.draggedRoots)
    {
        std::vector<int> stackIds;
        collectStackIds(state, dr.rootId, stackIds);
        for (int id : stackIds)
        {
            if (Block* b = findBlock(state, id))
                b->tabId = targetTabId;
        }
    }

    syncActiveTabCamera(state);
    state.activeTabId = targetTabId;
    if (const ScriptTab* nextTab = findTabById(state, targetTabId))
    {
        state.camX = nextTab->camX;
        state.camY = nextTab->camY;
        state.zoom = nextTab->zoom;
    }

    // Reposition dragged roots under the cursor using the new tab's world coordinates
    for (const DraggedStackRoot& dr : state.draggedRoots)
    {
        if (Block* root = findBlock(state, dr.rootId))
        {
            root->rect.x = mouseWorldInNewTab.x - dr.grabOffset.x;
            root->rect.y = mouseWorldInNewTab.y - dr.grabOffset.y;
        }
    }

    layoutAllBlocks(state);
    for (const DraggedStackRoot& dr : state.draggedRoots)
        bringStackToFront(state, dr.rootId);
    markCodeNeedToUpdate(state);
}

#pragma endregion

#pragma region Public Block Actions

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
        Block* b = findBlock(state, id);
        if (b && b->prevId == -1 && b->parentId == -1)
            layoutChainDepth(state, b->id, b->rect.x, b->rect.y, 0, maxDepth);
    }
}

int spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y)
{
    int id = state.nextId++;
    Block& b = state.blocks[id];

    b.id = id;
    b.tabId = state.activeTabId;
    b.templateId = tmplt.id;
    b.packId = tmplt.packId;
    b.color = tmplt.color;
    b.codeFormat = tmplt.codeFormat;
    b.cppFormat = tmplt.cppFormat;
    b.arguments = tmplt.defaultArguments;
    b.label = buildBlockCode(tmplt.codeFormat, tmplt.defaultArguments);
    b.info = tmplt.info;
    b.docUrl = tmplt.docUrl;
    b.kind = tmplt.kind;
    b.partsNeedToUpdate = true;
    b.rect = {
        x,
        y,
        std::max(72.0f, float(b.label.size()) * 8.0f + 28.0f),
        (tmplt.kind == BlockKind::Container) ? (CONTAINER_HEADER_H + CONTAINER_MIN_INNER_H + CONTAINER_FOOTER_H) : getBlockHeaderHeight(tmplt.kind)
    };
    b.isEntry = tmplt.isEntry;
    b.isTopLevel = tmplt.isTopLevel;
    b.isFunction = tmplt.isFunction;
    b.topLevelPriority = tmplt.topLevelPriority;
    b.emitsCode = tmplt.emitsCode;
    b.blockOpen = tmplt.blockOpen;
    b.blockClose = tmplt.blockClose;

    state.zOrder.push_back(id);
    markCodeNeedToUpdate(state);
    return id;
}

void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments)
{
    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    b->arguments = std::move(newArguments);
    b->label = buildBlockCode(b->codeFormat, b->arguments);
    b->partsNeedToUpdate = true;
    markCodeNeedToUpdate(state);
}

void spawnTemplateInCenter(EditorState& state, const BlockTemplate& tmplt, ImVec2 worldCenter)
{
    pushCurrentUndoSnapshot(state);

    int newId = spawnBlock(state, tmplt, worldCenter.x - 100.0f, worldCenter.y - (BLOCK_HEIGHT * 0.5f));
    layoutAllBlocks(state);
    bringStackToFront(state, newId);

    selectSingleBlock(state, newId);
    state.hoveredId = newId;
    state.syncCodeScrollToBlockId = newId;
}

void deleteSelectedBlocks(EditorState& state, bool deleteFollowingStack)
{
    std::vector<int> selectedIds;
    for (int id : state.zOrder)
    {
        if (const Block* b = findBlock(state, id); b && b->selected)
            selectedIds.push_back(id);
    }

    if (selectedIds.empty())
        return;

    pushCurrentUndoSnapshot(state);

    std::vector<int> allDeleteIds;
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
            removeBlockAndSpliceItsStack(state, id, true);
            allDeleteIds.push_back(id);
        }
    }

    // Remove duplicates in case multiple blocks from the same stack were selected together
    std::sort(allDeleteIds.begin(), allDeleteIds.end());
    allDeleteIds.erase(std::unique(allDeleteIds.begin(), allDeleteIds.end()), allDeleteIds.end());

    for (int id : allDeleteIds)
    {
        if (id == state.editingBlockId)
            clearActivePillEdit(state);

        if (deleteFollowingStack)
            unlinkBlockCompletely(state, id);

        state.blocks.erase(id);
    }

    std::erase_if(state.zOrder, [&](int id) {
        return std::find(allDeleteIds.begin(), allDeleteIds.end(), id) != allDeleteIds.end();
        });

    state.hoveredId = -1;
    state.draggedId = -1;
    state.draggedSnapBlockId = -1;
    state.draggedRoots.clear();
    state.selectedIdLast = -1;
    state.pendingDragId = -1;

    markCodeNeedToUpdate(state);
    layoutAllBlocks(state);

    std::vector<int> rootIds;
    for (int id : state.zOrder)
    {
        if (const Block* b = findBlock(state, id); b && b->prevId == -1 && b->parentId == -1)
            rootIds.push_back(id);
    }
    for (int rootId : rootIds)
        bringStackToFront(state, rootId);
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
        if (id == state.editingBlockId)
            clearActivePillEdit(state);

        unlinkBlockCompletely(state, id);
        state.blocks.erase(id);
    }

    std::erase_if(state.zOrder, [&](int id) {
        return std::find(toDeleteIds.begin(), toDeleteIds.end(), id) != toDeleteIds.end();
        });

    state.hoveredId = -1;
    state.selectedIdLast = -1;
    state.pendingDragId = -1;

    markCodeNeedToUpdate(state);
    layoutAllBlocks(state);
}

void pullOutSingleBlock(EditorState& state, int blockId)
{
    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    pushCurrentUndoSnapshot(state);

    removeBlockAndSpliceItsStack(state, blockId, false);
    b->rect.x += 36.0f;
    b->rect.y += 10.0f;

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
    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    pushCurrentUndoSnapshot(state);

    detachFromAbove(state, blockId);
    b->rect.x += 36.0f;
    b->rect.y += 10.0f;

    layoutAllBlocks(state);
    bringStackToFront(state, blockId);
    selectWholeStack(state, blockId);
    markCodeNeedToUpdate(state);
}

void beginDraggingBlock(EditorState& state, int clickedId, ImVec2 worldClickPos, bool singleBlockOnly)
{
    Block* b = findBlock(state, clickedId);
    if (!b)
        return;

    b->selected = true;
    state.grabOffset = { worldClickPos.x - b->rect.x, worldClickPos.y - b->rect.y };

    if (singleBlockOnly)
        removeBlockAndSpliceItsStack(state, clickedId, false);
    else
        detachFromAbove(state, clickedId);

    layoutAllBlocks(state);
    bringStackToFront(state, clickedId);

    state.draggedRoots = { { clickedId, state.grabOffset } };
    state.draggedId = clickedId;
    state.draggedSnapBlockId = clickedId;
    state.hoveredId = clickedId;
    state.selectedIdLast = clickedId;
    markCodeNeedToUpdate(state);
}

void beginDraggingSelection(EditorState& state, int primaryId, ImVec2 worldClickPos, bool singleBlocksOnly)
{
    Block* primary = findBlock(state, primaryId);
    if (!primary)
        return;

    primary->selected = true;

    if (countSelectedBlocks(state) <= 1)
    {
        beginDraggingBlock(state, primaryId, worldClickPos, singleBlocksOnly);
        return;
    }

    std::vector<int> rootIds = extractSelectedSubtrees(state, singleBlocksOnly);
    if (rootIds.empty())
    {
        beginDraggingBlock(state, primaryId, worldClickPos, singleBlocksOnly);
        return;
    }

    layoutAllBlocks(state);

    state.draggedRoots.clear();
    for (int rootId : rootIds)
    {
        bringStackToFront(state, rootId);
        if (const Block* root = findBlock(state, rootId))
        {
            ImVec2 offset(worldClickPos.x - root->rect.x, worldClickPos.y - root->rect.y);
            state.draggedRoots.push_back({ rootId, offset });
        }
    }

    state.grabOffset = { worldClickPos.x - primary->rect.x, worldClickPos.y - primary->rect.y };
    state.draggedId = primaryId;
    state.hoveredId = primaryId;
    state.selectedIdLast = primaryId;

    bool primaryIsRoot = (primary->prevId == -1 && primary->parentId == -1);
    state.draggedSnapBlockId = primaryIsRoot ? primaryId : -1;

    markCodeNeedToUpdate(state);
}

void snapDraggedBlock(EditorState& state)
{
    int snapSourceId = (state.draggedSnapBlockId != -1) ? state.draggedSnapBlockId : state.draggedId;
    SnapTarget snap = findSnapTarget(state, snapSourceId);
    if (!snap.valid)
        return;

    Block* dragged = findBlock(state, snapSourceId);
    Block* target = findBlock(state, snap.targetId);
    int lowestInChainId = findLowestInChainId(state, snapSourceId);
    Block* lowestInChain = findBlock(state, lowestInChainId);
    if (!dragged || !target || !lowestInChain)
        return;

    if (snap.insideContainer)
    {
        int oldFirstId = target->firstChildId;

        target->firstChildId = snapSourceId;
        dragged->prevId = -1;
        setParentForChain(state, snapSourceId, snap.targetId);

        if (oldFirstId != -1)
        {
            lowestInChain->nextId = oldFirstId;
            if (Block* oldFirst = findBlock(state, oldFirstId))
                oldFirst->prevId = lowestInChainId;
        }
    }
    else
    {
        int oldNextId = target->nextId;
        int newParentId = target->parentId;

        target->nextId = snapSourceId;
        dragged->prevId = snap.targetId;
        setParentForChain(state, snapSourceId, newParentId);

        if (oldNextId != -1)
        {
            lowestInChain->nextId = oldNextId;
            if (Block* oldNext = findBlock(state, oldNextId))
                oldNext->prevId = lowestInChainId;
        }
    }

    layoutAllBlocks(state);
    bringStackToFront(state, findRootId(state, snap.targetId));
    markCodeNeedToUpdate(state);
}

#pragma endregion

#pragma region Copy, Paste & Duplicate

static std::vector<CopiedBlock> snapshotBlocksToClipboardItems(
    const EditorState& state,
    const std::vector<int>& ids,
    ImVec2 anchorPos)
{
    std::vector<CopiedBlock> items;
    std::unordered_map<int, int> oldIdToIdx;

    for (int id : ids)
    {
        if (findBlock(state, id) && !oldIdToIdx.contains(id))
            oldIdToIdx[id] = int(oldIdToIdx.size());
    }

    items.resize(oldIdToIdx.size());

    auto mapOldId = [&](int oldId) -> int {
        auto it = oldIdToIdx.find(oldId);
        return (it != oldIdToIdx.end()) ? it->second : -1;
        };

    for (const auto& [oldId, idx] : oldIdToIdx)
    {
        const Block* b = findBlock(state, oldId);
        if (!b)
            continue;

        CopiedBlock& c = items[idx];
        c.templateId = b->templateId;
        c.arguments = b->arguments;
        c.offsetX = b->rect.x - anchorPos.x;
        c.offsetY = b->rect.y - anchorPos.y;
        c.nextIdx = mapOldId(b->nextId);
        c.prevIdx = mapOldId(b->prevId);
        c.parentIdx = mapOldId(b->parentId);
        c.firstChildIdx = mapOldId(b->firstChildId);
    }

    return items;
}

static void spawnClipboardItems(EditorState& state, const std::vector<CopiedBlock>& items, ImVec2 worldPos)
{
    if (items.empty())
        return;

    std::vector<int> newIds(items.size(), -1);

    for (int i = 0; i < int(items.size()); i++)
    {
        const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, items[i].templateId);
        if (!tmplt)
            continue;

        int newId = spawnBlock(state, *tmplt, worldPos.x + items[i].offsetX, worldPos.y + items[i].offsetY);
        setBlockArguments(state, newId, items[i].arguments);
        newIds[i] = newId;
    }

    auto mapIdx = [&](int idx) -> int {
        return (idx >= 0 && idx < int(newIds.size())) ? newIds[idx] : -1;
        };

    for (int i = 0; i < int(items.size()); i++)
    {
        Block* b = findBlock(state, newIds[i]);
        if (!b)
            continue;

        b->nextId = mapIdx(items[i].nextIdx);
        b->prevId = mapIdx(items[i].prevIdx);
        b->parentId = mapIdx(items[i].parentIdx);
        b->firstChildId = mapIdx(items[i].firstChildIdx);
    }

    clearSelection(state);
    for (int id : newIds)
    {
        if (Block* b = findBlock(state, id))
        {
            b->selected = true;
            if (state.selectedIdLast == -1)
                state.selectedIdLast = id;
        }
    }

    layoutAllBlocks(state);

    for (int id : newIds)
    {
        if (const Block* b = findBlock(state, id); b && b->prevId == -1 && b->parentId == -1)
            bringStackToFront(state, id);
    }

    if (state.selectedIdLast != -1)
        state.syncCodeScrollToBlockId = state.selectedIdLast;

    markCodeNeedToUpdate(state);
}

static std::vector<CopiedBlock> buildSelectedSnapshot(const EditorState& state, ImVec2& outAnchor)
{
    std::vector<int> selectedIds;
    float minX = 0.0f;
    float minY = 0.0f;
    bool first = true;

    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b || !b->selected)
            continue;

        selectedIds.push_back(id);
        if (first)
        {
            minX = b->rect.x;
            minY = b->rect.y;
            first = false;
        }
        else
        {
            minX = std::min(minX, b->rect.x);
            minY = std::min(minY, b->rect.y);
        }
    }

    outAnchor = { minX, minY };
    return snapshotBlocksToClipboardItems(state, selectedIds, outAnchor);
}

static std::vector<CopiedBlock> buildSelectedStacksSnapshot(const EditorState& state, ImVec2& outAnchor)
{
    std::vector<int> allIds;
    std::unordered_set<int> seen;

    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b || !b->selected)
            continue;

        std::vector<int> stackIds;
        collectStackIds(state, id, stackIds);
        for (int sid : stackIds)
        {
            if (!seen.contains(sid))
            {
                seen.insert(sid);
                allIds.push_back(sid);
            }
        }
    }

    float minX = 0.0f, minY = 0.0f;
    bool first = true;
    for (int id : allIds)
    {
        const Block* b = findBlock(state, id);
        if (!b) continue;
        if (first)
        {
            minX = b->rect.x;
            minY = b->rect.y;
            first = false;
        }
        else
        {
            minX = std::min(minX, b->rect.x);
            minY = std::min(minY, b->rect.y);
        }
    }

    outAnchor = { minX, minY };
    return snapshotBlocksToClipboardItems(state, allIds, outAnchor);
}

void copySingleBlock(EditorState& state, int blockId)
{
    const Block* b = findBlock(state, blockId);
    if (!b)
        return;

    state.clipboard.items = snapshotBlocksToClipboardItems(state, { blockId }, { b->rect.x, b->rect.y });
}

void copyBlockStack(EditorState& state, int rootId)
{
    const Block* root = findBlock(state, rootId);
    if (!root)
        return;

    std::vector<int> ids;
    collectStackIds(state, rootId, ids);
    state.clipboard.items = snapshotBlocksToClipboardItems(state, ids, { root->rect.x, root->rect.y });
}

void copySelectedBlocks(EditorState& state)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> snapshot = buildSelectedSnapshot(state, anchor);
    if (!snapshot.empty())
        state.clipboard.items = std::move(snapshot);
}

void copySelectedStacks(EditorState& state)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> snapshot = buildSelectedStacksSnapshot(state, anchor);
    if (!snapshot.empty())
        state.clipboard.items = std::move(snapshot);
}

void pasteClipboard(EditorState& state, ImVec2 worldPos)
{
    if (state.clipboard.empty())
        return;

    pushCurrentUndoSnapshot(state);
    spawnClipboardItems(state, state.clipboard.items, worldPos);
}

void duplicateSingleBlock(EditorState& state, int blockId)
{
    const Block* b = findBlock(state, blockId);
    if (!b)
        return;

    pushCurrentUndoSnapshot(state);

    std::vector<CopiedBlock> temp = snapshotBlocksToClipboardItems(state, { blockId }, { b->rect.x, b->rect.y });
    spawnClipboardItems(state, temp, { b->rect.x + 36.0f, b->rect.y + 36.0f });
}

void duplicateBlockStack(EditorState& state, int rootId)
{
    const Block* root = findBlock(state, rootId);
    if (!root)
        return;

    pushCurrentUndoSnapshot(state);

    std::vector<int> ids;
    collectStackIds(state, rootId, ids);
    std::vector<CopiedBlock> temp = snapshotBlocksToClipboardItems(state, ids, { root->rect.x, root->rect.y });
    spawnClipboardItems(state, temp, { root->rect.x + 36.0f, root->rect.y + 36.0f });
}

void duplicateSelectedBlocks(EditorState& state)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> temp = buildSelectedSnapshot(state, anchor);
    if (temp.empty())
        return;

    pushCurrentUndoSnapshot(state);
    spawnClipboardItems(state, temp, { anchor.x + 36.0f, anchor.y + 36.0f });
}

void duplicateSelectedStacks(EditorState& state)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> temp = buildSelectedStacksSnapshot(state, anchor);
    if (temp.empty())
        return;

    pushCurrentUndoSnapshot(state);
    spawnClipboardItems(state, temp, { anchor.x + 36.0f, anchor.y + 36.0f });
}

#pragma endregion

#pragma region Block History (Undo / Redo)

bool canUndoBlockHistory(const EditorState& state)
{
    return !state.blockUndoStack.empty();
}

bool canRedoBlockHistory(const EditorState& state)
{
    return !state.blockRedoStack.empty();
}

void undoBlockHistory(EditorState& state)
{
    if (state.editingBlockId != -1)
    {
        commitPillUndoTracking(state);
        clearActivePillEdit(state);
    }

    if (state.blockUndoStack.empty())
        return;

    BlockHistoryEntry redoEntry = captureHistorySnapshot(state);
    int limit = std::max(1, state.maxBlockUndoSteps);
    if (int(state.blockRedoStack.size()) >= limit)
        state.blockRedoStack.erase(state.blockRedoStack.begin(),
            state.blockRedoStack.begin() + (int(state.blockRedoStack.size()) - limit + 1));
    state.blockRedoStack.push_back(std::move(redoEntry));

    BlockHistoryEntry prev = std::move(state.blockUndoStack.back());
    state.blockUndoStack.pop_back();
    applyHistorySnapshot(state, std::move(prev));
}

void redoBlockHistory(EditorState& state)
{
    if (state.editingBlockId != -1)
    {
        commitPillUndoTracking(state);
        clearActivePillEdit(state);
    }

    if (state.blockRedoStack.empty())
        return;

    BlockHistoryEntry undoEntry = captureHistorySnapshot(state);
    int limit = std::max(1, state.maxBlockUndoSteps);
    if (int(state.blockUndoStack.size()) >= limit)
        state.blockUndoStack.erase(state.blockUndoStack.begin(),
            state.blockUndoStack.begin() + (int(state.blockUndoStack.size()) - limit + 1));
    state.blockUndoStack.push_back(std::move(undoEntry));

    BlockHistoryEntry next = std::move(state.blockRedoStack.back());
    state.blockRedoStack.pop_back();
    applyHistorySnapshot(state, std::move(next));
}

void beginDragUndoTracking(EditorState& state)
{
    state.dragUndoSnapshot = captureHistorySnapshot(state);
    state.hasDragUndoSnapshot = true;
}

void commitDragUndoTracking(EditorState& state)
{
    if (!state.hasDragUndoSnapshot)
        return;

    BlockHistoryEntry current = captureHistorySnapshot(state);
    if (!areHistorySnapshotsEqual(state.dragUndoSnapshot, current))
        pushUndoSnapshotEntry(state, std::move(state.dragUndoSnapshot));

    state.hasDragUndoSnapshot = false;
    state.dragUndoSnapshot = {};
}

void beginPillUndoTracking(EditorState& state, int blockId, int argIndex)
{
    const Block* b = findBlock(state, blockId);
    if (!b || argIndex < 0 || argIndex >= int(b->arguments.size()))
    {
        state.hasPillUndoSnapshot = false;
        state.pillEditOriginalValue.clear();
        return;
    }

    state.pillUndoSnapshot = captureHistorySnapshot(state);
    state.pillEditOriginalValue = b->arguments[argIndex];
    state.hasPillUndoSnapshot = true;
}

void commitPillUndoTracking(EditorState& state)
{
    if (!state.hasPillUndoSnapshot)
        return;

    const Block* b = findBlock(state, state.editingBlockId);
    if (b && state.editingArgumentIndex >= 0 && state.editingArgumentIndex < int(b->arguments.size()))
    {
        if (b->arguments[state.editingArgumentIndex] != state.pillEditOriginalValue)
            pushUndoSnapshotEntry(state, std::move(state.pillUndoSnapshot));
    }

    state.hasPillUndoSnapshot = false;
    state.pillUndoSnapshot = {};
    state.pillEditOriginalValue.clear();
}

#pragma endregion