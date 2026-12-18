// BlockTree.cpp : All puzzle-block tree operations, snapping, layout, spawning, deletion, copy/paste, and Undo/Redo
// Every loop over nextId/prevId/parentId includes a step cap so a broken link can never freeze the app
// link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree

#include "BlockTree.h"
#include <algorithm>
#include <cmath>
#include <imgui_internal.h> // Needed for ImGui::ClearActiveID() when deleting or undoing an actively edited block
#include <unordered_map>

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
}

#pragma endregion

#pragma region Internal History Snapshot Helpers

static BlockHistoryEntry captureHistorySnapshot(const EditorState& state)
{
    BlockHistoryEntry entry;
    entry.blocks = state.blocks;
    entry.zOrder = state.zOrder;
    entry.nextId = state.nextId;
    entry.selectedIdLast = state.selectedIdLast;
    return entry;
}

// Compares structural state (blocks, positions, links, arguments, zOrder) while ignoring selection-only changes
static bool areHistorySnapshotsEqual(const BlockHistoryEntry& a, const BlockHistoryEntry& b)
{
    if (a.zOrder != b.zOrder || a.blocks.size() != b.blocks.size())
        return false;

    for (const auto& [id, blockA] : a.blocks)
    {
        auto it = b.blocks.find(id);
        if (it == b.blocks.end())
            return false;

        const Block& blockB = it->second;
        if (std::abs(blockA.rect.x - blockB.rect.x) > 0.01f ||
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
        state.editingBlockId = -1;
        state.editingArgumentIndex = -1;
        state.editingJustStarted = false;
        state.fieldPopup.windowHovered = false;
        state.fieldPopup.pillHovered = false;
        state.fieldPopup.draggingSelection = false;
        state.fieldPopup.popupMin = {};
        state.fieldPopup.popupMax = {};
        stopPillTextInputIfIdle();
    }
}

static void applyHistorySnapshot(EditorState& state, BlockHistoryEntry entry)
{
    state.blocks = std::move(entry.blocks);
    state.zOrder = std::move(entry.zOrder);
    state.nextId = entry.nextId;
    state.selectedIdLast = entry.selectedIdLast;

    state.hoveredId = -1;
    state.draggedId = -1;
    state.pendingDragId = -1;
    state.pendingDragSingle = false;
    state.pendingTemplateIndex = -1;
    state.draggingOverDeleteZone = false;
    state.contextBlockId = -1;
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

    // For Containers, only test Header, Left Spine, and Footer so clicking the open middle grabs inner blocks cleanly
    SDL_FRect header = { b.rect.x, b.rect.y, b.rect.w, CONTAINER_HEADER_H };
    SDL_FRect spine = { b.rect.x, b.rect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
    SDL_FRect footer = { b.rect.x, b.rect.y + CONTAINER_HEADER_H + b.innerHeight, b.rect.w, CONTAINER_FOOTER_H };

    return SDL_PointInRectFloat(&pt, &header)
        || SDL_PointInRectFloat(&pt, &spine)
        || SDL_PointInRectFloat(&pt, &footer);
}

int findTopBlockAt(const EditorState& state, ImVec2 worldPos)
{
    for (int i = int(state.zOrder.size()) - 1; i >= 0; i--)
    {
        int id = state.zOrder[i];
        const Block* block = findBlock(state, id);
        if (block && hitTestBlock(*block, worldPos))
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
        if (isInSubtree(state, draggedId, targetId))
            continue;

        const Block* target = findBlock(state, targetId);
        if (!target)
            continue;

        // 1. Check snapping INSIDE a Container's {...}
        if (target->kind == BlockKind::Container)
        {
            float snapX = target->rect.x + CONTAINER_SPINE_W;
            float snapY = target->rect.y + CONTAINER_HEADER_H;
            float dx = std::abs(dragged->rect.x - snapX);
            float dy = std::abs(dragged->rect.y - snapY);

            if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
                best = { true, targetId, true, snapX, snapY, std::max(50.0f, target->rect.w - CONTAINER_SPINE_W), dx + dy };
        }

        // 2. Check snapping BELOW any block
        float snapX = target->rect.x;
        float snapY = target->rect.y + target->rect.h;
        float dx = std::abs(dragged->rect.x - snapX);
        float dy = std::abs(dragged->rect.y - snapY);

        if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
            best = { true, targetId, false, snapX, snapY, target->rect.w, dx + dy };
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

// Removes `blockId` from its stack and stitches the block above directly to the block below
// If `keepInnerChildren` is true (Backspace on a Container), its inner children get spliced into the stack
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
        if (Block* b = findBlock(state, id))
        {
            b->selected = true;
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

std::vector<std::string> collectDeclaredVariables(const EditorState& state)
{
    std::vector<std::string> vars;
    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b) continue;
        const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, b->templateId);
        if (!tmplt) continue;

        for (int i = 0; i < int(tmplt->fields.size()) && i < int(b->arguments.size()); i++)
        {
            if (tmplt->fields[i].declaresVar && !b->arguments[i].empty())
            {
                if (std::find(vars.begin(), vars.end(), b->arguments[i]) == vars.end())
                    vars.push_back(b->arguments[i]);
            }
        }
    }
    return vars;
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
    b.templateId = tmplt.id;
    b.packId = tmplt.packId;
    b.color = tmplt.color;
    b.codeFormat = tmplt.codeFormat;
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
    b.emitsCode = tmplt.emitsCode;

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

void deleteSelectedBlocks(EditorState& state, bool deleteContainedChildren)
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

        if (deleteContainedChildren)
        {
            removeBlockAndSpliceItsStack(state, id, false);
            allDeleteIds.push_back(id);

            Block* b = findBlock(state, id);
            if (b && b->firstChildId != -1)
            {
                collectStackIds(state, b->firstChildId, allDeleteIds);
                b->firstChildId = -1;
            }
        }
        else
        {
            removeBlockAndSpliceItsStack(state, id, true);
            allDeleteIds.push_back(id);
        }
    }

    for (int id : allDeleteIds)
    {
        if (id == state.editingBlockId)
            clearActivePillEdit(state);

        state.blocks.erase(id);
    }

    std::erase_if(state.zOrder, [&](int id) {
        return std::find(allDeleteIds.begin(), allDeleteIds.end(), id) != allDeleteIds.end();
        });

    state.hoveredId = -1;
    state.draggedId = -1;
    state.selectedIdLast = -1;
    state.pendingDragId = -1;

    markCodeNeedToUpdate(state);
    layoutAllBlocks(state);

    // Keep draw order valid (Container parents behind their children)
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
    state.draggedId = -1;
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

    state.draggedId = clickedId;
    state.hoveredId = clickedId;
    state.selectedIdLast = clickedId;
    markCodeNeedToUpdate(state);
}

void snapDraggedBlock(EditorState& state)
{
    SnapTarget snap = findSnapTarget(state, state.draggedId);
    if (!snap.valid)
        return;

    Block* dragged = findBlock(state, state.draggedId);
    Block* target = findBlock(state, snap.targetId);
    int lowestInChainId = findLowestInChainId(state, state.draggedId);
    Block* lowestInChain = findBlock(state, lowestInChainId);
    if (!dragged || !target || !lowestInChain)
        return;

    if (snap.insideContainer)
    {
        int oldFirstId = target->firstChildId;

        target->firstChildId = state.draggedId;
        dragged->prevId = -1;
        setParentForChain(state, state.draggedId, snap.targetId);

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

        target->nextId = state.draggedId;
        dragged->prevId = snap.targetId;
        setParentForChain(state, state.draggedId, newParentId);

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
    // If an active pill was edited and user clicked Undo in the toolbar/menu, commit it first so Undo reverts it cleanly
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