// BlockTree.cpp : All puzzle-block tree operations, snapping, layout, spawning, deletion, tabs, copy/paste, and Undo/Redo
// Every loop over nextId/prevId/parentId includes a step cap so a broken link can never freeze the app
// link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree

#include "BlockTree.h"
#include "ProjectIO.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <imgui_internal.h> // Needed for ImGui::ClearActiveID() when deleting or undoing an actively edited block
#include <unordered_map>
#include <unordered_set>

#pragma region Lookup & Helpers

float getBlockHeaderHeight(BlockKind kind)
{
    if (kind == BlockKind::Hat)       return HAT_HEIGHT;
    if (kind == BlockKind::Container) return CONTAINER_HEADER_H;
    if (kind == BlockKind::Reporter)  return REPORTER_HEIGHT;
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

const std::string& getBranchDisplayFormat(const EditorState& state, const BlockBranch& br)
{
    if (state.editorMode == EditorMode::Easy && !br.easyFormat.empty())
        return br.easyFormat;
    return br.codeFormat;
}

std::vector<ArgSlot>* getEditableSlotVector(EditorState& state, int blockId, int branchIndex)
{
    Block* b = findBlock(state, blockId);
    if (!b)
        return nullptr;
    if (branchIndex < 0)
        return &b->slots;
    if (branchIndex >= 0 && branchIndex < int(b->branches.size()))
        return &b->branches[branchIndex].slots;
    return nullptr;
}

const std::vector<ArgSlot>* getEditableSlotVector(const EditorState& state, int blockId, int branchIndex)
{
    const Block* b = findBlock(state, blockId);
    if (!b)
        return nullptr;
    if (branchIndex < 0)
        return &b->slots;
    if (branchIndex >= 0 && branchIndex < int(b->branches.size()))
        return &b->branches[branchIndex].slots;
    return nullptr;
}

void markCodeNeedToUpdate(EditorState& state)
{
    state.codeCache.needToUpdate = true;
    state.dynamicSymbolsDirty = true;
    state.errorBlockIds.clear();
    if (!state.buildStatusError)
        state.buildStatusText.clear();
    markProjectDirty(state);
}

const std::string& getBlockDisplayFormat(const EditorState& state, const Block& b)
{
    if (state.editorMode == EditorMode::Easy)
    {
        if (const LocalizedBlockText* loc = findLocalizedBlock(state, b.templateId);
            loc && !loc->easyFormat.empty())
        {
            return loc->easyFormat;
        }
        if (!b.easyFormat.empty())
            return b.easyFormat;
    }
    return b.codeFormat;
}

const std::string& getActiveTemplateFormat(const EditorState& state, const BlockTemplate& tmplt)
{
    if (state.editorMode == EditorMode::Easy)
    {
        if (const LocalizedBlockText* loc = findLocalizedBlock(state, tmplt.id);
            loc && !loc->easyFormat.empty())
        {
            return loc->easyFormat;
        }
        if (!tmplt.easyFormat.empty())
            return tmplt.easyFormat;
    }
    return tmplt.codeFormat;
}

const std::string& getActiveBlockInfo(const EditorState& state, const Block& b)
{
    if (const LocalizedBlockText* loc = findLocalizedBlock(state, b.templateId);
        loc && !loc->info.empty())
    {
        return loc->info;
    }
    return b.info;
}

const std::string& getActiveTemplateInfo(const EditorState& state, const BlockTemplate& tmplt)
{
    if (const LocalizedBlockText* loc = findLocalizedBlock(state, tmplt.id);
        loc && !loc->info.empty())
    {
        return loc->info;
    }
    return tmplt.info;
}

std::string getSlotPreviewText(const EditorState& state, const Block& b, int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= int(b.slots.size()))
        return "";
    const ArgSlot& slot = b.slots[slotIndex];
    if (slot.reporterBlockId != -1)
    {
        if (const Block* rep = findBlock(state, slot.reporterBlockId))
            return rep->label;
    }
    return slot.literal;
}

std::vector<std::string> collectSlotTexts(const EditorState& state, const std::vector<ArgSlot>& slots)
{
    std::vector<std::string> out;
    out.reserve(slots.size());
    for (const ArgSlot& slot : slots)
    {
        if (slot.reporterBlockId != -1)
        {
            if (const Block* rep = findBlock(state, slot.reporterBlockId))
            {
                out.push_back(rep->label);
                continue;
            }
        }
        out.push_back(formatSlotLiteralForDisplay(state, slot));
    }
    return out;
}

static bool parseRaylibColorStruct(const std::string& val, SDL_Color& out)
{
    size_t open = val.find('{');
    size_t close = val.rfind('}');
    if (open == std::string::npos || close == std::string::npos || close <= open)
        return false;

    std::string inner = val.substr(open + 1, close - open - 1);
    int vals[4] = { 255, 255, 255, 255 };
    int count = 0;
    size_t pos = 0;
    while (pos < inner.size() && count < 4)
    {
        size_t comma = inner.find(',', pos);
        std::string part = (comma == std::string::npos) ? inner.substr(pos) : inner.substr(pos, comma - pos);
        try { vals[count++] = std::clamp(std::stoi(part), 0, 255); }
        catch (...) { return false; }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    if (count < 3) return false;
    out = { Uint8(vals[0]), Uint8(vals[1]), Uint8(vals[2]), Uint8(vals[3]) };
    return true;
}

bool tryResolvePillColorSwatch(const EditorState& state, const FieldSpec* field,
    const std::string& text, SDL_Color& outSwatch)
{
    if (text.empty())
        return false;

    if (auto it = state.colorVarSwatches.find(text); it != state.colorVarSwatches.end())
    {
        outSwatch = it->second;
        return true;
    }

    if (parseRaylibColorStruct(text, outSwatch))
        return true;

    if (field)
    {
        for (const DropdownOption& opt : field->options)
        {
            if (opt.value == text && opt.hasSwatch)
            {
                outSwatch = opt.swatch;
                return true;
            }
        }
    }
    return false;
}

static bool isPlainDecimalNumber(const std::string& raw)
{
    if (raw.empty()) return false;
    size_t i = (raw[0] == '-' || raw[0] == '+') ? 1 : 0;
    bool hasDigit = false, hasDot = false;
    for (; i < raw.size(); i++)
    {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (std::isdigit(c)) hasDigit = true;
        else if (c == '.' && !hasDot) hasDot = true;
        else if ((c == 'f' || c == 'F') && i + 1 == raw.size() && hasDigit) return true;
        else return false;
    }
    return hasDigit && hasDot;
}

void normalizeNumericSlotOnCommit(ArgSlot& slot)
{
    if (slot.expectedType != ValueType::Number || !isPlainDecimalNumber(slot.literal))
        return;

    // Auto-expand leading decimal: ".3" -> "0.3", "-.5" -> "-0.5"
    if (slot.literal[0] == '.')
        slot.literal.insert(slot.literal.begin(), '0');
    else if (slot.literal.size() >= 2 && (slot.literal[0] == '-' || slot.literal[0] == '+') && slot.literal[1] == '.')
        slot.literal.insert(slot.literal.begin() + 1, '0');

    bool endsWithF = (slot.literal.back() == 'f' || slot.literal.back() == 'F');
    if (slot.numericKind == NumericKind::Float && !endsWithF)
        slot.literal.push_back('f');
    else if ((slot.numericKind == NumericKind::Double || slot.numericKind == NumericKind::Int) && endsWithF)
        slot.literal.pop_back();

    slot.shadowLiteral = slot.literal;
}

static bool isNumericLiteralLike(const std::string& raw)
{
    if (raw.empty()) return false;
    size_t i = (raw[0] == '-' || raw[0] == '+') ? 1 : 0;
    bool hasDigit = false, hasDot = false;
    for (; i < raw.size(); i++)
    {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (std::isdigit(c)) hasDigit = true;
        else if (c == '.' && !hasDot) hasDot = true;
        else if ((c == 'f' || c == 'F') && i + 1 == raw.size() && hasDigit) return true;
        else return false;
    }
    return hasDigit && hasDot;
}

static NumericKind inferSiblingNumericKind(const EditorState& state, const Block& b, int branchIndex, int slotIndex)
{
    const std::vector<ArgSlot>* slots = getEditableSlotVector(state, b.id, branchIndex);
    if (!slots) return NumericKind::None;

    for (int i = 0; i < int(slots->size()); i++)
    {
        if (i == slotIndex) continue;
        const ArgSlot& peer = (*slots)[i];
        if (peer.reporterBlockId != -1)
        {
            if (const Block* rep = findBlock(state, peer.reporterBlockId))
                if (rep->returnNumericKind != NumericKind::None)
                    return rep->returnNumericKind;
        }
        else
        {
            for (const DynamicSymbolItem& ds : state.dynamicSymbols)
            {
                if (ds.name == peer.literal && ds.numericKind != NumericKind::None)
                    return ds.numericKind;
            }
        }
    }
    return NumericKind::None;
}

void normalizeSlotOnCommit(EditorState& state, Block& b, int branchIndex, int slotIndex)
{
    std::vector<ArgSlot>* slots = getEditableSlotVector(state, b.id, branchIndex);
    if (!slots || slotIndex < 0 || slotIndex >= int(slots->size()))
        return;

    ArgSlot& slot = (*slots)[slotIndex];
    if (slot.reporterBlockId != -1)
        return;

    const FieldSpec* field = (branchIndex < 0) ? getBlockFieldSpec(state, b, slotIndex) : nullptr;
    bool keepSpaces = (field && (field->kind == FieldKind::Text || field->kind == FieldKind::Code));
    if (slot.expectedType == ValueType::String)
        keepSpaces = true;

    if (!keepSpaces)
    {
        while (!slot.literal.empty() && (slot.literal.front() == ' ' || slot.literal.front() == '\t'))
            slot.literal.erase(slot.literal.begin());
        while (!slot.literal.empty() && (slot.literal.back() == ' ' || slot.literal.back() == '\t'))
            slot.literal.pop_back();
    }

    NumericKind savedKind = slot.numericKind;
    if (slot.expectedType == ValueType::Number && slot.numericKind == NumericKind::None && isNumericLiteralLike(slot.literal))
    {
        NumericKind peerKind = inferSiblingNumericKind(state, b, branchIndex, slotIndex);
        if (peerKind == NumericKind::Float || peerKind == NumericKind::Double)
            slot.numericKind = peerKind;
    }

    normalizeNumericSlotOnCommit(slot);
    slot.numericKind = savedKind; // Preserve template's static kind
    slot.shadowLiteral = slot.literal;
}

std::string formatSlotLiteralForDisplay(const EditorState& state, const ArgSlot& slot)
{
    if (state.hideFloatSuffix &&
        slot.expectedType == ValueType::Number &&
        slot.literal.size() >= 2 &&
        (slot.literal.back() == 'f' || slot.literal.back() == 'F') &&
        isPlainDecimalNumber(slot.literal))
    {
        return slot.literal.substr(0, slot.literal.size() - 1);
    }
    return slot.literal;
}

void refreshAllBlocksForMode(EditorState& state)
{
    for (auto& [id, b] : state.blocks)
    {
        b.label = buildBlockCode(getBlockDisplayFormat(state, b), collectSlotTexts(state, b.slots));
        b.partsNeedToUpdate = true;
    }
    layoutAllBlocks(state);
}

void markBlockAndAncestorsDirty(EditorState& state, int blockId)
{
    int curId = blockId;
    int maxSteps = int(state.blocks.size()) + 1;
    for (int step = 0; curId != -1 && step < maxSteps; step++)
    {
        Block* b = findBlock(state, curId);
        if (!b)
            break;
        b->partsNeedToUpdate = true;
        curId = b->parentId;
    }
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

static bool areSlotVectorsEqual(const std::vector<ArgSlot>& a, const std::vector<ArgSlot>& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
    {
        if (a[i].literal != b[i].literal || a[i].reporterBlockId != b[i].reporterBlockId)
            return false;
    }
    return true;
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
            blockA.parentBranchIndex != blockB.parentBranchIndex ||
            blockA.parentSlotIndex != blockB.parentSlotIndex ||
            blockA.branches.size() != blockB.branches.size() ||
            blockA.viewMode != blockB.viewMode ||
            !areSlotVectorsEqual(blockA.slots, blockB.slots))
        {
            return false;
        }

        for (size_t bi = 0; bi < blockA.branches.size(); bi++)
        {
            const BlockBranch& brA = blockA.branches[bi];
            const BlockBranch& brB = blockB.branches[bi];
            if (brA.isInline != brB.isInline || brA.kind != brB.kind || brA.firstChildId != brB.firstChildId ||
                !areSlotVectorsEqual(brA.slots, brB.slots))
            {
                return false;
            }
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
        state.editingBranchIndex           = -1;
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
    state.pendingSymbolIndex = -1;
    state.dynamicSymbolsDirty = true;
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

        for (const ArgSlot& slot : block->slots)
        {
            if (slot.reporterBlockId != -1 &&
                isInSubtreeDepth(state, slot.reporterBlockId, searchId, depth + 1, maxDepth))
                return true;
        }

        for (const BlockBranch& br : block->branches)
        {
            for (const ArgSlot& slot : br.slots)
            {
                if (slot.reporterBlockId != -1 &&
                    isInSubtreeDepth(state, slot.reporterBlockId, searchId, depth + 1, maxDepth))
                    return true;
            }
            if (br.firstChildId != -1 &&
                isInSubtreeDepth(state, br.firstChildId, searchId, depth + 1, maxDepth))
                return true;
        }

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

int findTopBlockAt(const EditorState& state, ImVec2 worldPos)
{
    for (int i = int(state.zOrder.size()) - 1; i >= 0; i--)
    {
        int id = state.zOrder[i];
        const Block* block = findBlock(state, id);
        if (block && block->tabId == state.activeTabId &&
            !isBlockHiddenByFoldedAncestor(state, id) &&
            hitTestBlock(*block, worldPos))
        {
            return id;
        }
    }
    return -1;
}

bool hitTestBlock(const Block& b, ImVec2 worldPos)
{
    SDL_FPoint pt = { worldPos.x, worldPos.y };
    if (b.kind != BlockKind::Container || b.branches.empty() || b.viewMode != ContainerViewMode::Expanded)
        return SDL_PointInRectFloat(&pt, &b.rect);

    float footerH = getContainerFooterHeight(b);

    float hdrW = b.branches[0].isInline ? b.branches[0].barWidth : b.rect.w;
    SDL_FRect header = { b.rect.x, b.rect.y, hdrW, b.headerHeight };
    if (SDL_PointInRectFloat(&pt, &header))
        return true;

    float spineH = std::max(0.0f, b.rect.h - b.headerHeight - footerH);
    SDL_FRect spine = { b.rect.x, b.rect.y + b.headerHeight, CONTAINER_SPINE_W, spineH };
    if (SDL_PointInRectFloat(&pt, &spine))
        return true;

    for (size_t bi = (b.mutatorKind == "switch" ? 0 : 1); bi < b.branches.size(); bi++)
    {
        const BlockBranch& br = b.branches[bi];
        float barW = br.isInline ? br.barWidth : b.rect.w;
        SDL_FRect bar = { b.rect.x, b.rect.y + br.localOffsetY - br.headerHeight, barW, br.headerHeight };
        if (SDL_PointInRectFloat(&pt, &bar))
            return true;
    }

    if (footerH > 0.5f)
    {
        SDL_FRect footer = { b.rect.x, b.rect.y + b.rect.h - footerH, b.rect.w, footerH };
        return SDL_PointInRectFloat(&pt, &footer);
    }
    return false;
}

bool hitTestBlockBox(const Block& b, const SDL_FRect& worldBox)
{
    if (b.kind != BlockKind::Container || b.branches.empty() || b.viewMode != ContainerViewMode::Expanded)
        return SDL_HasRectIntersectionFloat(&b.rect, &worldBox);

    float footerH = getContainerFooterHeight(b);

    float hdrW = b.branches[0].isInline ? b.branches[0].barWidth : b.rect.w;
    SDL_FRect header = { b.rect.x, b.rect.y, hdrW, b.headerHeight };
    if (SDL_HasRectIntersectionFloat(&header, &worldBox))
        return true;

    float spineH = std::max(0.0f, b.rect.h - b.headerHeight - footerH);
    SDL_FRect spine = { b.rect.x, b.rect.y + b.headerHeight, CONTAINER_SPINE_W, spineH };
    if (SDL_HasRectIntersectionFloat(&spine, &worldBox))
        return true;

    for (size_t bi = (b.mutatorKind == "switch" ? 0 : 1); bi < b.branches.size(); bi++)
    {
        const BlockBranch& br = b.branches[bi];
        float barW = br.isInline ? br.barWidth : b.rect.w;
        SDL_FRect bar = { b.rect.x, b.rect.y + br.localOffsetY - br.headerHeight, barW, br.headerHeight };
        if (SDL_HasRectIntersectionFloat(&bar, &worldBox))
            return true;
    }

    if (footerH > 0.5f)
    {
        SDL_FRect footer = { b.rect.x, b.rect.y + b.rect.h - footerH, b.rect.w, footerH };
        return SDL_HasRectIntersectionFloat(&footer, &worldBox);
    }
    return false;
}

SnapTarget findSnapTarget(const EditorState& state, int draggedId)
{
    SnapTarget best;
    const Block* dragged = findBlock(state, draggedId);
    if (!dragged || dragged->kind == BlockKind::Hat || dragged->kind == BlockKind::Reporter)
        return best;

    for (int targetId : state.zOrder)
    {
        if (isInSubtree(state, draggedId, targetId) || isBlockBeingDragged(state, targetId))
            continue;

        const Block* target = findBlock(state, targetId);
        if (!target || target->tabId != dragged->tabId || isBlockHiddenByFoldedAncestor(state, targetId))
            continue;

        if (target->kind == BlockKind::Container &&
            target->viewMode == ContainerViewMode::Expanded &&
            !dragged->isTopLevel)
        {
            for (int bi = 0; bi < int(target->branches.size()); bi++)
            {
                const BlockBranch& br = target->branches[bi];
                if (br.isInline)
                {
                    if ((dragged->kind == BlockKind::Statement || dragged->kind == BlockKind::Cap) &&
                        dragged->nextId == -1 && br.firstChildId == -1)
                    {
                        float barTop = (bi == 0) ? target->rect.y : (target->rect.y + br.localOffsetY - br.headerHeight);
                        float barH   = (bi == 0) ? target->headerHeight : br.headerHeight;
                        float snapX  = target->rect.x + br.barWidth;
                        float snapY  = barTop + barH * 0.5f;
                        float dragMidY = dragged->rect.y + dragged->rect.h * 0.5f;
                        float dx = std::abs(dragged->rect.x - snapX);
                        float dy = std::abs(dragMidY - snapY);

                        if (dx < 46.0f && dy < 30.0f && (dx + dy) < best.bestDist)
                        {
                            best.valid = true;
                            best.targetId = targetId;
                            best.insideContainer = true;
                            best.inlineRight = true;
                            best.branchIndex = bi;
                            best.previewX = snapX;
                            best.previewY = barTop;
                            best.previewW = barH;
                            best.bestDist = dx + dy;
                        }
                    }
                }
                else
                {
                    float snapX = target->rect.x + CONTAINER_SPINE_W;
                    float snapY = target->rect.y + br.localOffsetY;
                    float dx = std::abs(dragged->rect.x - snapX);
                    float dy = std::abs(dragged->rect.y - snapY);

                    if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
                    {
                        best.valid = true;
                        best.targetId = targetId;
                        best.insideContainer = true;
                        best.inlineRight = false;
                        best.branchIndex = bi;
                        best.previewX = snapX;
                        best.previewY = snapY;
                        best.previewW = std::max(50.0f, target->rect.w - CONTAINER_SPINE_W);
                        best.bestDist = dx + dy;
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
            float snapX = target->rect.x;
            float snapY = target->rect.y + target->rect.h;
            float dx = std::abs(dragged->rect.x - snapX);
            float dy = std::abs(dragged->rect.y - snapY);

            if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
            {
                best.valid = true;
                best.targetId = targetId;
                best.insideContainer = false;
                best.inlineRight = false;
                best.branchIndex = 0;
                best.previewX = snapX;
                best.previewY = snapY;
                best.previewW = target->rect.w;
                best.bestDist = dx + dy;
            }
        }
    }

    return best;
}

static int getBlockNestingDepth(const EditorState& state, int blockId)
{
    int depth = 0;
    int curId = blockId;
    int maxSteps = int(state.blocks.size()) + 1;
    for (int step = 0; curId != -1 && step < maxSteps; step++)
    {
        const Block* b = findBlock(state, curId);
        if (!b || b->parentId == -1)
            break;
        depth++;
        curId = b->parentId;
    }
    return depth;
}

bool canReporterSnapIntoSlot(const EditorState& state, const Block& targetBlock, int branchIndex,
    int slotIndex, const Block& reporter)
{
    if (reporter.kind != BlockKind::Reporter)
        return false;

    const std::vector<ArgSlot>* targetSlots = getEditableSlotVector(state, targetBlock.id, branchIndex);
    if (!targetSlots || slotIndex < 0 || slotIndex >= int(targetSlots->size()))
        return false;

    const ArgSlot& slot = (*targetSlots)[slotIndex];
    if (!slot.acceptsReporter)
        return false;

    if (!areValueTypesCompatible(slot.expectedType, slot.expectedTypeName, reporter.returnType, reporter.returnTypeName))
        return false;

    // Peer type matching for Comparable slots (e.g. == / != so "text" cannot compare with 5)
    if (slot.expectedType == ValueType::Comparable)
    {
        for (int peerIdx = 0; peerIdx < int(targetSlots->size()); peerIdx++)
        {
            if (peerIdx == slotIndex)
                continue;
            const ArgSlot& peer = (*targetSlots)[peerIdx];
            if (peer.expectedType != ValueType::Comparable || peer.reporterBlockId == -1)
                continue;

            if (const Block* peerRep = findBlock(state, peer.reporterBlockId))
            {
                if (peerRep->returnType != ValueType::Any && peerRep->returnType != ValueType::Comparable &&
                    !areValueTypesCompatible(peerRep->returnType, peerRep->returnTypeName,
                        reporter.returnType, reporter.returnTypeName))
                {
                    return false;
                }
            }
        }
    }

    return true;
}

SlotSnapTarget findSlotSnapTarget(const EditorState& state, int draggedId, ImVec2 mouseWorld)
{
    SlotSnapTarget best;
    const Block* dragged = findBlock(state, draggedId);
    if (!dragged || dragged->kind != BlockKind::Reporter)
        return best;

    auto checkRowSlots = [&](const Block& targetBlock, int branchIndex,
                             const std::vector<ArgSlot>& slots,
                             const std::vector<SDL_FRect>& slotRects,
                             float originX, float originY, int depth)
    {
        for (int si = 0; si < int(slots.size()) && si < int(slotRects.size()); si++)
        {
            if (!canReporterSnapIntoSlot(state, targetBlock, branchIndex, si, *dragged))
                continue;

            const SDL_FRect& lr = slotRects[si];
            SDL_FRect worldSlot = { originX + lr.x, originY + lr.y, lr.w, lr.h };
            float marginX = 10.0f;
            float marginY = 9.0f;

            if (mouseWorld.x < worldSlot.x - marginX || mouseWorld.x > worldSlot.x + worldSlot.w + marginX ||
                mouseWorld.y < worldSlot.y - marginY || mouseWorld.y > worldSlot.y + worldSlot.h + marginY)
            {
                continue;
            }

            float slotCx = worldSlot.x + worldSlot.w * 0.5f;
            float slotCy = worldSlot.y + worldSlot.h * 0.5f;
            float dist = std::hypot(mouseWorld.x - slotCx, mouseWorld.y - slotCy);
            float score = dist - float(depth) * 1000.0f; // Innermost nested slot always wins!

            if (!best.valid || score < best.bestScore)
            {
                best.valid = true;
                best.targetBlockId = targetBlock.id;
                best.branchIndex = branchIndex;
                best.slotIndex = si;
                best.worldRect = worldSlot;
                best.expectedType = slots[si].expectedType;
                best.bestScore = score;
            }
        }
    };

    for (int targetId : state.zOrder)
    {
        if (isInSubtree(state, draggedId, targetId) || isBlockBeingDragged(state, targetId))
            continue;

        const Block* target = findBlock(state, targetId);
        if (!target || target->tabId != dragged->tabId || isBlockHiddenByFoldedAncestor(state, targetId))
            continue;

        int depth = getBlockNestingDepth(state, targetId);
        checkRowSlots(*target, -1, target->slots, target->slotLocalRects, target->rect.x, target->rect.y, depth);

        if (target->kind == BlockKind::Container && target->viewMode == ContainerViewMode::Expanded)
        {
            for (int bi = (target->mutatorKind == "switch" ? 0 : 1); bi < int(target->branches.size()); bi++)
            {
                const BlockBranch& br = target->branches[bi];
                float barY = target->rect.y + br.localOffsetY - br.headerHeight;
                checkRowSlots(*target, bi, br.slots, br.slotLocalRects, target->rect.x, barY, depth);
            }
        }
    }

    return best;
}

void snapDraggedReporterToSlot(EditorState& state, int reporterId, const SlotSnapTarget& target)
{
    if (!target.valid)
        return;

    Block* rep = findBlock(state, reporterId);
    Block* targetBlock = findBlock(state, target.targetBlockId);
    std::vector<ArgSlot>* slots = getEditableSlotVector(state, target.targetBlockId, target.branchIndex);
    if (!rep || !targetBlock || !slots || target.slotIndex < 0 || target.slotIndex >= int(slots->size()))
        return;

    ArgSlot& slot = (*slots)[target.slotIndex];
    int poppedOldId = -1;

    if (slot.reporterBlockId != -1 && slot.reporterBlockId != reporterId)
    {
        poppedOldId = slot.reporterBlockId;
        if (Block* oldRep = findBlock(state, poppedOldId))
        {
            oldRep->parentId = -1;
            oldRep->parentBranchIndex = target.branchIndex;
            oldRep->parentSlotIndex = -1;
            oldRep->rect.x = targetBlock->rect.x + 28.0f;
            oldRep->rect.y = targetBlock->rect.y + targetBlock->rect.h + 14.0f;
        }
    }

    slot.reporterBlockId = reporterId;
    rep->parentId = target.targetBlockId;
    rep->parentBranchIndex = target.branchIndex;
    rep->parentSlotIndex = target.slotIndex;
    rep->prevId = -1;
    rep->nextId = -1;

    markBlockAndAncestorsDirty(state, target.targetBlockId);
    layoutAllBlocks(state);
    bringStackToFront(state, findRootId(state, target.targetBlockId));

    // Bring popped Reporter to absolute front LAST so it never hides behind its old parent stack!
    if (poppedOldId != -1)
        bringStackToFront(state, poppedOldId);

    markCodeNeedToUpdate(state);
}

#pragma endregion

#pragma region Internal Tree Link Helpers

static void setParentForChain(EditorState& state, int startId, int newParentId, int newBranchIndex = 0)
{
    int loopedId = startId;
    int maxSteps = int(state.blocks.size()) + 1;

    for (int step = 0; loopedId != -1 && step < maxSteps; step++)
    {
        Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        b->parentId = newParentId;
        b->parentBranchIndex = newBranchIndex;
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
    int branchIdx = b->parentBranchIndex;

    if (b->parentSlotIndex >= 0 && parentId != -1)
    {
        if (Block* parent = findBlock(state, parentId))
        {
            if (std::vector<ArgSlot>* targetSlots = getEditableSlotVector(state, parentId, branchIdx);
                targetSlots && b->parentSlotIndex < int(targetSlots->size()) &&
                (*targetSlots)[b->parentSlotIndex].reporterBlockId == blockId)
            {
                ArgSlot& slot = (*targetSlots)[b->parentSlotIndex];
                slot.reporterBlockId = -1;
                slot.literal = slot.shadowLiteral;
                markBlockAndAncestorsDirty(state, parentId);
            }
        }
        b->parentId = -1;
        b->parentSlotIndex = -1;
        b->parentBranchIndex = 0;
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
            parent && branchIdx >= 0 && branchIdx < int(parent->branches.size()) &&
            parent->branches[branchIdx].firstChildId == blockId)
        {
            parent->branches[branchIdx].firstChildId = -1;
        }
    }

    b->prevId = -1;
    setParentForChain(state, blockId, -1, 0);
}

static void removeBlockAndSpliceItsStack(EditorState& state, int blockId, bool keepInnerChildren)
{
    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    int prevId = b->prevId;
    int parentId = b->parentId;
    int branchIdx = b->parentBranchIndex;
    int nextId = b->nextId;
    int childId = b->branches.empty() ? -1 : b->branches[0].firstChildId;

    if (keepInnerChildren && childId != -1)
    {
        Block* child = findBlock(state, childId);
        int lowestBlockId = findLowestInChainId(state, childId);
        Block* lowestBlock = findBlock(state, lowestBlockId);

        setParentForChain(state, childId, parentId, branchIdx);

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
                parent && branchIdx >= 0 && branchIdx < int(parent->branches.size()) &&
                parent->branches[branchIdx].firstChildId == blockId)
            {
                parent->branches[branchIdx].firstChildId = childId;
            }
        }

        if (lowestBlock)
            lowestBlock->nextId = nextId;

        if (nextId != -1)
        {
            if (Block* next = findBlock(state, nextId))
                next->prevId = lowestBlockId;
        }

        b->branches[0].firstChildId = -1;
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
                parent && branchIdx >= 0 && branchIdx < int(parent->branches.size()) &&
                parent->branches[branchIdx].firstChildId == blockId)
            {
                parent->branches[branchIdx].firstChildId = nextId;
            }
        }
    }

    b->prevId = -1;
    b->nextId = -1;
    b->parentId = -1;
    b->parentBranchIndex = 0;
}

static void unlinkBlockCompletely(EditorState& state, int blockId)
{
    detachFromAbove(state, blockId);

    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    int nextId = b->nextId;
    b->nextId = -1;

    if (nextId != -1)
    {
        if (Block* next = findBlock(state, nextId))
            next->prevId = -1;
        setParentForChain(state, nextId, -1, 0);
    }

    for (BlockBranch& br : b->branches)
    {
        int childId = br.firstChildId;
        br.firstChildId = -1;
        if (childId != -1)
        {
            if (Block* child = findBlock(state, childId))
                child->prevId = -1;
            setParentForChain(state, childId, -1, 0);
        }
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

        for (const ArgSlot& slot : b->slots)
        {
            if (slot.reporterBlockId != -1)
                collectStackIdsDepth(state, slot.reporterBlockId, outIds, depth + 1, maxDepth);
        }

        for (const BlockBranch& br : b->branches)
        {
            for (const ArgSlot& slot : br.slots)
            {
                if (slot.reporterBlockId != -1)
                    collectStackIdsDepth(state, slot.reporterBlockId, outIds, depth + 1, maxDepth);
            }
            if (br.firstChildId != -1)
                collectStackIdsDepth(state, br.firstChildId, outIds, depth + 1, maxDepth);
        }

        loopedId = b->nextId;
    }
}

static void collectStackIds(const EditorState& state, int startId, std::vector<int>& outIds)
{
    int maxDepth = int(state.blocks.size()) + 1;
    collectStackIdsDepth(state, startId, outIds, 0, maxDepth);
}

static void layoutNestedReportersInRow(EditorState& state, const std::vector<ArgSlot>& slots,
    const std::vector<SDL_FRect>& slotRects, float originX, float originY, int depth, int maxDepth)
{
    if (depth >= maxDepth)
        return;

    for (size_t i = 0; i < slots.size() && i < slotRects.size(); i++)
    {
        int repId = slots[i].reporterBlockId;
        if (repId == -1)
            continue;

        Block* rep = findBlock(state, repId);
        if (!rep)
            continue;

        rep->rect.x = originX + slotRects[i].x;
        rep->rect.y = originY + slotRects[i].y;
        layoutNestedReportersInRow(state, rep->slots, rep->slotLocalRects, rep->rect.x, rep->rect.y, depth + 1, maxDepth);
    }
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

        layoutNestedReportersInRow(state, b->slots, b->slotLocalRects, b->rect.x, b->rect.y, depth, maxDepth);

        if (b->kind == BlockKind::Container && b->viewMode == ContainerViewMode::Expanded)
        {
            if (b->branches.empty() && b->mutatorKind != "switch")
                b->branches.resize(1);

            if (b->mutatorKind == "switch" && b->branches.empty())
            {
                b->rect.h = b->headerHeight + getContainerFooterHeight(*b);
            }
            else
            {
                float totalContainerH = b->headerHeight;
                for (size_t bi = 0; bi < b->branches.size(); bi++)
                {
                    BlockBranch& br = b->branches[bi];
                    float barY = b->rect.y;
                    float barH = b->headerHeight;

                    if (bi > 0 || b->mutatorKind == "switch")
                    {
                        barY = b->rect.y + totalContainerH;
                        barH = br.headerHeight;
                        layoutNestedReportersInRow(state, br.slots, br.slotLocalRects, b->rect.x, barY, depth, maxDepth);
                        totalContainerH += br.headerHeight;
                    }
                    br.localOffsetY = totalContainerH;

                    if (br.isInline)
                    {
                        br.innerHeight = 0.0f;
                        if (br.firstChildId != -1)
                        {
                            if (Block* child = findBlock(state, br.firstChildId))
                            {
                                float childY = barY + (barH - child->headerHeight) * 0.5f;
                                layoutChainDepth(state, br.firstChildId, b->rect.x + br.barWidth, childY, depth + 1, maxDepth);
                            }
                        }
                    }
                    else
                    {
                        float innerH = 0.0f;
                        if (br.firstChildId != -1)
                        {
                            innerH = layoutChainDepth(
                                state,
                                br.firstChildId,
                                x + CONTAINER_SPINE_W,
                                y + totalH + totalContainerH,
                                depth + 1,
                                maxDepth
                            );

                            int lastId = findLowestInChainId(state, br.firstChildId);
                            if (const Block* lastBlock = findBlock(state, lastId); lastBlock && lastBlock->kind != BlockKind::Cap)
                                innerH += 5.8f;
                        }

                        innerH = std::max(CONTAINER_MIN_INNER_H, innerH);
                        br.innerHeight = innerH;
                        totalContainerH += innerH;
                    }
                }
                b->rect.h = totalContainerH + getContainerFooterHeight(*b);
            }
        }
        else
        {
            b->rect.h = b->headerHeight;
        }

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
                        if (Block* parent = findBlock(state, aboveParent);
                            parent && head->parentBranchIndex >= 0 && head->parentBranchIndex < int(parent->branches.size()) &&
                            parent->branches[head->parentBranchIndex].firstChildId == ch.headId)
                        {
                            parent->branches[head->parentBranchIndex].firstChildId = belowNext;
                        }
                        setParentForChain(state, belowNext, aboveParent, head->parentBranchIndex);
                    }
                }
                else
                {
                    if (hasUnselectedPrev)
                    {
                        if (Block* prev = findBlock(state, abovePrev))
                            prev->nextId = -1;
                    }
                    else if (Block* parent = findBlock(state, aboveParent); 
                        parent && head->parentBranchIndex >= 0 && head->parentBranchIndex < int(parent->branches.size()) &&
                        parent->branches[head->parentBranchIndex].firstChildId == ch.headId)
                    {
                        parent->branches[head->parentBranchIndex].firstChildId = -1;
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
            if (isBlockHiddenByFoldedAncestor(state, id)) 
            { 
                b->selected = false; 
                continue; 
            }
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

static void measureBlockPartsDepth(EditorState& state, Block& b, ImFont* blockFont, int depth, int maxDepth);

static void measureFormattedRow(
    EditorState& state,
    const std::string& displayFmt,
    const std::vector<ArgSlot>& slots,
    const Block* ownerBlock,
    bool isHat,
    bool isReporter,
    ImFont* blockFont,
    float padX,
    float baseHeight,
    float defaultPillH,
    std::vector<std::string>& outStaticParts,
    std::vector<float>& outStaticLocalX,
    std::vector<SDL_FRect>& outSlotRects,
    float& outRowWidth,
    float& outRowHeight,
    int depth,
    int maxDepth)
{
    splitFormatParts(displayFmt, outStaticParts);
    outStaticLocalX.resize(outStaticParts.size());
    outSlotRects.resize(slots.size());

    auto measureWidth = [&](const std::string& text) -> float {
        if (text.empty() || !blockFont)
            return 0.0f;
        return blockFont->CalcTextSizeA(16.0f, FLT_MAX, 0.0f, text.c_str(), text.c_str() + text.size()).x + 2.0f;
    };

    std::vector<float> slotWidths(slots.size(), 28.0f);
    std::vector<float> slotHeights(slots.size(), defaultPillH);
    float maxSlotH = defaultPillH;

    for (size_t i = 0; i < slots.size(); i++)
    {
        const ArgSlot& slot = slots[i];
        if (slot.reporterBlockId != -1 && depth < maxDepth)
        {
            if (Block* rep = findBlock(state, slot.reporterBlockId))
            {
                if (rep->partsNeedToUpdate)
                    measureBlockPartsDepth(state, *rep, blockFont, depth + 1, maxDepth);
                slotWidths[i] = rep->rect.w;
                slotHeights[i] = rep->rect.h;
                maxSlotH = std::max(maxSlotH, slotHeights[i]);
                continue;
            }
        }

        const FieldSpec* field = (ownerBlock != nullptr) ? getBlockFieldSpec(state, *ownerBlock, int(i)) : nullptr;
        bool isDropdown = (field && field->kind == FieldKind::Dropdown);
        SDL_Color dummySw{};
        bool hasSwatch = (slot.expectedType == ValueType::Color) && tryResolvePillColorSwatch(state, field, formatSlotLiteralForDisplay(state, slot), dummySw);

        float basePad = (slot.expectedType == ValueType::Bool) ? 24.0f : 14.0f;
        float extraW  = (isDropdown ? 16.0f : 0.0f) + (hasSwatch ? 14.0f : 0.0f);
        slotWidths[i] = std::max(28.0f, measureWidth(formatSlotLiteralForDisplay(state, slot)) + basePad + extraW);
        slotHeights[i] = defaultPillH;
    }

    float minVertPad = isReporter ? 8.0f : 12.0f;
    outRowHeight = std::max(baseHeight, maxSlotH + minVertPad);
    float hatBias = isHat ? 4.0f : 0.0f;

    float currentX = padX;
    for (int i = 0; i < int(outStaticParts.size()); i++)
    {
        outStaticLocalX[i] = currentX;
        currentX += measureWidth(outStaticParts[i]);

        if (i < int(slots.size()))
        {
            currentX += 4.0f;
            float pillY = (outRowHeight - slotHeights[i]) * 0.5f + hatBias;
            outSlotRects[i] = { currentX, pillY, slotWidths[i], slotHeights[i] };
            currentX += slotWidths[i] + 4.0f;
        }
    }

    outRowWidth = currentX + padX;
}

static void measureBlockPartsDepth(EditorState& state, Block& b, ImFont* blockFont, int depth, int maxDepth)
{
    if (depth >= maxDepth)
        return;

    const std::string& activeFmt = getBlockDisplayFormat(state, b);
    bool isHat = (b.kind == BlockKind::Hat);
    bool isReporter = (b.kind == BlockKind::Reporter);
    bool isContainer = (b.kind == BlockKind::Container);
    float padX = isContainer ? 28.0f : (isReporter ? 12.0f : 14.0f);
    float baseH = getBlockHeaderHeight(b.kind);
    float defPillH = isReporter ? 22.0f : 24.0f;

    float rowW = 0.0f;
    float rowH = baseH;
    measureFormattedRow(
        state, activeFmt, b.slots, &b, isHat, isReporter, blockFont,
        padX, baseH, defPillH,
        b.staticParts, b.staticLocalX, b.slotLocalRects,
        rowW, rowH, depth, maxDepth
    );

    b.headerHeight = rowH;
    b.label = buildBlockCode(activeFmt, collectSlotTexts(state, b.slots));

    float maxW = rowW;
    if (isContainer)
    {
        if (b.viewMode == ContainerViewMode::Folded)
        {
            maxW += 68.0f;
        }
        else if (b.mutatorKind == "switch" && b.branches.empty())
        {
            if (b.selected)
                maxW = std::max(maxW, 184.0f);
        }
        else
        {
            if (b.branches.empty() && b.mutatorKind != "switch")
                b.branches.resize(1);

            if (!b.branches.empty() && b.mutatorKind != "switch")
            {
                bool supportsInline0 = b.branches[0].isInline || canBranchUseInlineMode(state, b, 0);
                float br0W = rowW + (supportsInline0 ? 22.0f : 0.0f);
                b.branches[0].barWidth = std::max(76.0f, br0W);
                maxW = std::max(maxW, b.branches[0].barWidth);
            }

            if (b.mutatorKind == "if" || b.mutatorKind == "switch")
                maxW = std::max(maxW, b.selected ? 184.0f : 120.0f);

            for (size_t bi = (b.mutatorKind == "switch" ? 0 : 1); bi < b.branches.size(); bi++)
            {
                BlockBranch& br = b.branches[bi];
                const std::string& brFmt = getBranchDisplayFormat(state, br);
                float minBarH = br.isInline ? BLOCK_HEIGHT : 34.0f; // Inline branch matches Statement height 1:1!
                float brW = 0.0f;
                float brH = minBarH;
                measureFormattedRow(
                    state, brFmt, br.slots, nullptr, false, false, blockFont,
                    CONTAINER_SPINE_W + 10.0f, minBarH, 22.0f,
                    br.staticParts, br.staticLocalX, br.slotLocalRects,
                    brW, brH, depth, maxDepth
                );
                br.headerHeight = brH;

                bool canInl = (b.mutatorKind == "if") && (br.isInline || canBranchUseInlineMode(state, b, int(bi)));
                float btnPad = (b.mutatorKind == "if" || b.mutatorKind == "switch") ? (canInl ? 88.0f : 64.0f) : 10.0f;
                br.barWidth = std::max(100.0f, brW + btnPad);
                maxW = std::max(maxW, br.barWidth);
            }
        }
    }

    b.rect.w = std::max(isReporter ? 48.0f : 76.0f, maxW);
    if (!isContainer || b.viewMode != ContainerViewMode::Expanded)
        b.rect.h = b.headerHeight;
    b.partsNeedToUpdate = false;
}

void measureBlockParts(EditorState& state, Block& b, ImFont* blockFont)
{
    int maxDepth = int(state.blocks.size()) + 1;
    measureBlockPartsDepth(state, b, blockFont, 0, maxDepth);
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
    while (nameStart > 0 && (std::isalnum(static_cast<unsigned char>(param[nameStart - 1])) ||
                             param[nameStart - 1] == '_' ||
                             static_cast<unsigned char>(param[nameStart - 1]) >= 0x80))
    {
        nameStart--;
    }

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
    std::vector<std::string> assignScalars;
    std::vector<std::string> enumConstants;
    std::vector<std::string> lists;
    std::vector<std::string> structs;
    std::vector<std::string> colors;
    std::vector<std::string> funcs;
    std::vector<std::string> types;
};

static CollectedSymbols gatherAllSymbols(const EditorState& state)
{
    CollectedSymbols sym;
    auto pushUnique = [](std::vector<std::string>& vec, const std::string& val) {
        if (!val.empty() && std::find(vec.begin(), vec.end(), val) == vec.end())
            vec.push_back(val);
    };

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

        for (int i = 0; i < int(tmplt->fields.size()) && i < int(b->slots.size()); i++)
        {
            if (tmplt->fields[i].declaresFunc) pushUnique(sym.funcs, b->slots[i].literal);
            if (tmplt->fields[i].declaresType) pushUnique(sym.types, b->slots[i].literal);
        }

        if (b->templateId == "cpp.struct" && !b->slots.empty() && !b->slots[0].literal.empty())
        {
            std::vector<StructMember>& members = structMembers[b->slots[0].literal];
            int childId = b->branches.empty() ? -1 : b->branches[0].firstChildId;
            for (int step = 0; childId != -1 && step < maxSteps; step++)
            {
                const Block* cb = findBlock(state, childId);
                if (!cb) break;

                if ((cb->templateId == "cpp.struct_field" || cb->templateId == "cpp.struct_field_custom") &&
                    cb->slots.size() >= 2 && !cb->slots[1].literal.empty())
                {
                    members.push_back({ cb->slots[1].literal, cleanTypeName(cb->slots[0].literal) });
                }
                else if (cb->templateId == "raylib.color_hsv" || cb->templateId == "raylib.color_fade")
                {
                    if (!cb->slots.empty() && !cb->slots[0].literal.empty())
                        members.push_back({ cb->slots[0].literal, "Color" });
                }
                else if (const BlockTemplate* cTmplt = findTemplateById(state.blockTemplates, cb->templateId))
                {
                    for (int fi = 0; fi < int(cTmplt->fields.size()) && fi < int(cb->slots.size()); fi++)
                    {
                        if (cTmplt->fields[fi].declaresVar && !cb->slots[fi].literal.empty())
                            members.push_back({ cb->slots[fi].literal, "" });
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

    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b) continue;

        const Block* parent = (b->parentId != -1) ? findBlock(state, b->parentId) : nullptr;
        if (parent && parent->templateId == "cpp.struct")
            continue;

        if (parent && parent->templateId == "cpp.enum" && b->templateId == "cpp.enum_value")
        {
            if (!parent->slots.empty() && !parent->slots[0].literal.empty() &&
                !b->slots.empty() && !b->slots[0].literal.empty())
            {
                pushUnique(sym.enumConstants, parent->slots[0].literal + "::" + b->slots[0].literal);
            }
            continue;
        }

        if ((b->templateId == "cpp.list_create" || b->templateId == "cpp.global_list") && b->slots.size() >= 2)
        {
            std::string elemType = cleanTypeName(b->slots[0].literal);
            std::string listName = b->slots[1].literal;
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
            if (!b->slots.empty())
                classifyAndAddVar("Color", b->slots[0].literal);
            continue;
        }

        if (b->templateId == "raylib.var_color" || b->templateId == "raylib.global_color")
        {
            if (!b->slots.empty())
                classifyAndAddVar("Color", b->slots[0].literal);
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
            b->slots.size() >= 2)
        {
            classifyAndAddVar(b->slots[0].literal, b->slots[1].literal);
            continue;
        }

        const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, b->templateId);
        if (!tmplt) continue;

        for (int i = 0; i < int(tmplt->fields.size()) && i < int(b->slots.size()); i++)
        {
            if (tmplt->fields[i].declaresVar && !b->slots[i].literal.empty())
                classifyAndAddVar("", b->slots[i].literal);
        }
    }

    if (state.editingBlockId != -1)
    {
        const Block* cur = findBlock(state, state.editingBlockId);
        for (int step = 0; cur && step < maxSteps; step++)
        {
            if (cur->templateId == "cpp.list_reverse_for" && !cur->slots.empty())
            {
                pushUnique(sym.assignScalars, "i");
                auto itElem = listElemTypes.find(cur->slots[0].literal);
                if (itElem != listElemTypes.end())
                    classifyAndAddVar(itElem->second, cur->slots[0].literal + "[i]");
            }

            if (cur->templateId == "cpp.list_foreach" && cur->slots.size() >= 2)
            {
                auto itElem = listElemTypes.find(cur->slots[1].literal);
                classifyAndAddVar((itElem != listElemTypes.end()) ? itElem->second : "", cur->slots[0].literal);
            }

            if (cur->templateId == "cpp.for_repeat" && !cur->slots.empty())
                pushUnique(sym.assignScalars, cur->slots[0].literal);

            if (cur->isFunction)
            {
                std::string paramsStr;
                if (cur->templateId == "cpp.func_void" && cur->slots.size() >= 2)
                    paramsStr = cur->slots[1].literal;
                else if (cur->templateId == "cpp.func_typed" && cur->slots.size() >= 3)
                    paramsStr = cur->slots[2].literal;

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

static void makeBadgeForSymbol(const DynamicSymbolItem& sym, std::string& outBadge, ImU32& outCol)
{
    if (sym.kind == BlockKind::Statement)           { outBadge = "fn"; outCol = hexU32(0x7B4AE2); return; }
    if (sym.returnType == ValueType::Number)
    {
        if (sym.numericKind == NumericKind::Float)  { outBadge = "f";  outCol = hexU32(0x3C9BDA); return; }
        if (sym.numericKind == NumericKind::Double) { outBadge = "d";  outCol = hexU32(0x4AA3F0); return; }
        outBadge = "i"; outCol = hexU32(0x34C175);
        return;
    }
    if (sym.returnType == ValueType::Bool)     { outBadge = "b";  outCol = hexU32(0x1B9AAA); return; }
    if (sym.returnType == ValueType::String)   { outBadge = "s";  outCol = hexU32(0x2E9E75); return; }
    if (sym.returnType == ValueType::Color)    { outBadge = "c";  outCol = hexU32(0xE05A97); return; }
    if (sym.returnType == ValueType::List)     { outBadge = "[]"; outCol = hexU32(0xD95F28); return; }
    if (sym.returnType == ValueType::Resource) { outBadge = "R";  outCol = hexU32(0x9A32CC); return; }
    outBadge = "{}"; outCol = hexU32(0x2A82A3);
}

std::vector<TypedSuggestionChip> collectTypedSuggestionsForField(
    const EditorState& state, const FieldSpec& field, const ArgSlot* activeSlot)
{
    std::vector<std::string> names = collectSuggestionsForField(state, field);
    if (names.empty())
        return {};

    // Build quick lookup from dynamicSymbols for type metadata
    std::unordered_map<std::string, const DynamicSymbolItem*> symMap;
    for (const DynamicSymbolItem& ds : state.dynamicSymbols)
        symMap[ds.name] = &ds;

    ValueType wantType = activeSlot ? activeSlot->expectedType : field.valueType;
    NumericKind wantNum = activeSlot ? activeSlot->numericKind : field.numericKind;

    struct RankedChip { int rank; TypedSuggestionChip chip; };
    std::vector<RankedChip> ranked;
    ranked.reserve(names.size());

    for (const std::string& nm : names)
    {
        TypedSuggestionChip chip;
        chip.name = nm;
        chip.badge = "?";
        chip.badgeColor = hexU32(0x6B789C);

        int rank = 3;
        if (auto it = symMap.find(nm); it != symMap.end())
        {
            const DynamicSymbolItem& sym = *it->second;
            makeBadgeForSymbol(sym, chip.badge, chip.badgeColor);
            if (sym.returnType == wantType)
                rank = (wantType == ValueType::Number && wantNum != NumericKind::None && sym.numericKind == wantNum) ? 0 : 1;
            else if (wantType == ValueType::Any || wantType == ValueType::Comparable)
                rank = 1;
        }
        else if (nm.find('.') != std::string::npos || nm.find('[') != std::string::npos)
        {
            chip.badge = ".";
            chip.badgeColor = hexU32(0x2A82A3);
            rank = 2;
        }
        else if (nm.find("::") != std::string::npos)
        {
            chip.badge = "E";
            chip.badgeColor = hexU32(0x2C8AA6);
            rank = 2;
        }

        ranked.push_back({ rank, std::move(chip) });
    }

    std::stable_sort(ranked.begin(), ranked.end(), [](const RankedChip& a, const RankedChip& b) {
        return a.rank < b.rank;
    });

    std::vector<TypedSuggestionChip> out;
    out.reserve(ranked.size());
    for (RankedChip& rc : ranked)
        out.push_back(std::move(rc.chip));
    return out;
}

static void parseTypeFromCppString(const std::string& rawType, ValueType& outType, NumericKind& outNum, std::string& outName)
{
    std::string t = cleanTypeName(rawType);
    outName = t;
    outNum = NumericKind::None;

    if (t == "int" || t == "long" || t == "size_t" || t == "unsigned")
    {
        outType = ValueType::Number;
        outNum = NumericKind::Int;
    }
    else if (t == "float")
    {
        outType = ValueType::Number;
        outNum = NumericKind::Float;
    }
    else if (t == "double")
    {
        outType = ValueType::Number;
        outNum = NumericKind::Double;
    }
    else if (t == "bool")
    {
        outType = ValueType::Bool;
    }
    else if (t == "std::string" || t == "string")
    {
        outType = ValueType::String;
    }
    else if (t == "Color")
    {
        outType = ValueType::Color;
    }
    else if (t == "Vector2")
    {
        outType = ValueType::Vector2;
    }
    else if (t == "Vector3")
    {
        outType = ValueType::Vector3;
    }
    else if (t == "Rectangle")
    {
        outType = ValueType::Rect;
    }
    else if (isOpaqueResourceType(t))
    {
        outType = ValueType::Resource;
    }
    else
    {
        outType = ValueType::Struct;
    }
}

static bool slotProducesDecimal(const EditorState& state, const ArgSlot& slot,
    const std::unordered_map<std::string, NumericKind>& varNumericMap)
{
    if (slot.reporterBlockId != -1)
    {
        if (const Block* rep = findBlock(state, slot.reporterBlockId))
        {
            if (rep->returnNumericKind == NumericKind::Float || rep->returnNumericKind == NumericKind::Double)
                return true;
            if (rep->templateId == "builtin.var_get" && !rep->slots.empty())
            {
                auto it = varNumericMap.find(rep->slots[0].literal);
                return it != varNumericMap.end() &&
                    (it->second == NumericKind::Float || it->second == NumericKind::Double);
            }
        }
        return false;
    }

    if (slot.literal.find('.') != std::string::npos)
        return true;

    auto it = varNumericMap.find(slot.literal);
    return it != varNumericMap.end() &&
        (it->second == NumericKind::Float || it->second == NumericKind::Double);
}

static bool slotProducesWholeNumber(const EditorState& state, const ArgSlot& slot,
    const std::unordered_map<std::string, NumericKind>& varNumericMap)
{
    if (slot.reporterBlockId != -1)
    {
        if (const Block* rep = findBlock(state, slot.reporterBlockId))
        {
            if (rep->returnType == ValueType::Number && rep->returnNumericKind == NumericKind::Int)
                return true;
            if (rep->templateId == "builtin.var_get" && !rep->slots.empty())
            {
                auto it = varNumericMap.find(rep->slots[0].literal);
                return it != varNumericMap.end() && it->second == NumericKind::Int;
            }
        }
        return false;
    }

    if (slot.literal.empty())
        return false;

    auto it = varNumericMap.find(slot.literal);
    if (it != varNumericMap.end())
        return it->second == NumericKind::Int;

    // Plain integer literal (optional '-' followed by digits, no decimal point)
    size_t start = (slot.literal[0] == '-') ? 1 : 0;
    return start < slot.literal.size() && std::all_of(slot.literal.begin() + start, slot.literal.end(),
        [](unsigned char ch) { return std::isdigit(ch) != 0; });
}

static bool isValidCppIdentifier(const std::string& name)
{
    if (name.empty())
        return false;

    size_t i = 0;
    while (i < name.size())
    {
        unsigned char c = static_cast<unsigned char>(name[i]);
        if (c < 0x80)
        {
            if (i == 0)
            {
                if (!std::isalpha(c) && c != '_')
                    return false;
            }
            else
            {
                if (!std::isalnum(c) && c != '_')
                    return false;
            }
            i++;
        }
        else
        {
            // Validate multi-byte UTF-8 sequence (Cyrillic, Greek, Latin-Ext, CJK, etc.)
            size_t seqLen = 0;
            if ((c & 0xE0) == 0xC0)      seqLen = 2;
            else if ((c & 0xF0) == 0xE0) seqLen = 3;
            else if ((c & 0xF8) == 0xF0) seqLen = 4;
            else return false;

            if (i + seqLen > name.size())
                return false;
            for (size_t k = 1; k < seqLen; k++)
            {
                if ((static_cast<unsigned char>(name[i + k]) & 0xC0) != 0x80)
                    return false;
            }
            i += seqLen;
        }
    }

    static const char* kKeywords[] = {
        "if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue",
        "return", "int", "float", "double", "bool", "char", "void", "struct", "enum", "class",
        "true", "false", "nullptr", "auto", "const", "static", "using", "namespace", "sizeof"
    };
    for (const char* kw : kKeywords)
    {
        if (name == kw)
            return false;
    }
    return true;
}

static bool isValidNumericLiteral(const std::string& raw)
{
    if (raw.empty())
        return false;
    size_t i = (raw[0] == '-' || raw[0] == '+') ? 1 : 0;
    if (i >= raw.size())
        return false;

    bool hasDigit = false;
    bool hasDot = false;
    for (; i < raw.size(); i++)
    {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (std::isdigit(c))
        {
            hasDigit = true;
        }
        else if (c == '.' && !hasDot)
        {
            hasDot = true;
        }
        else if ((c == 'f' || c == 'F') && i + 1 == raw.size() && hasDigit)
        {
            return true;
        }
        else
        {
            return false;
        }
    }
    return hasDigit;
}

static void gatherEnclosingScopeVars(
    const EditorState& state,
    const Block& startBlock,
    std::unordered_map<std::string, ValueType>& outTypes,
    std::unordered_map<std::string, NumericKind>& outNums,
    std::unordered_set<std::string>& outNames)
{
    int maxSteps = int(state.blocks.size()) + 1;
    const Block* cur = &startBlock;
    for (int step = 0; cur && step < maxSteps; step++)
    {
        if (cur->templateId == "cpp.list_reverse_for")
        {
            outNames.insert("i");
            outTypes["i"] = ValueType::Number;
            outNums["i"] = NumericKind::Int;
        }
        else if (cur->templateId == "cpp.for_repeat" && !cur->slots.empty() && !cur->slots[0].literal.empty())
        {
            const std::string& lv = cur->slots[0].literal;
            outNames.insert(lv);
            outTypes[lv] = ValueType::Number;
            outNums[lv] = NumericKind::Int;
        }
        else if (cur->templateId == "cpp.list_foreach" && !cur->slots.empty() && !cur->slots[0].literal.empty())
        {
            outNames.insert(cur->slots[0].literal);
            outTypes[cur->slots[0].literal] = ValueType::Any;
        }
        else if (cur->isFunction)
        {
            std::string paramsStr;
            if (cur->templateId == "cpp.func_void" && cur->slots.size() >= 2)
                paramsStr = cur->slots[1].literal;
            else if (cur->templateId == "cpp.func_typed" && cur->slots.size() >= 3)
                paramsStr = cur->slots[2].literal;

            size_t start = 0;
            while (start <= paramsStr.size())
            {
                size_t comma = paramsStr.find(',', start);
                std::string oneParam = (comma == std::string::npos)
                    ? paramsStr.substr(start)
                    : paramsStr.substr(start, comma - start);

                std::string pType, pName;
                parseSingleParam(oneParam, pType, pName);
                if (!pName.empty())
                {
                    ValueType vt = ValueType::Any;
                    NumericKind nk = NumericKind::None;
                    std::string tn;
                    parseTypeFromCppString(pType, vt, nk, tn);
                    outNames.insert(pName);
                    outTypes[pName] = vt;
                    if (nk != NumericKind::None)
                        outNums[pName] = nk;
                }

                if (comma == std::string::npos)
                    break;
                start = comma + 1;
            }
            break;
        }

        cur = (cur->parentId != -1) ? findBlock(state, cur->parentId) : nullptr;
    }
}

static std::string trWarn(const EditorState& state, const char* key, const char* fallback,
    const std::vector<std::string>& args = {})
{
    const char* fmt = tr(state, key, fallback);
    return args.empty() ? std::string(fmt) : buildBlockCode(fmt, args);
}

void rebuildDynamicSymbolsAndWarnings(EditorState& state)
{
    state.dynamicSymbols.clear();
    state.colorVarSwatches.clear();
    std::unordered_map<std::string, ValueType> varTypeMap;
    std::unordered_map<std::string, NumericKind> varNumericMap;
    std::unordered_set<std::string> knownVarNames;
    std::unordered_map<std::string, int> scopeDeclCounts;

    for (auto& [id, b] : state.blocks)
        b.warningText.clear();

    auto addSymbolUnique = [&](DynamicSymbolItem item) {
        for (const DynamicSymbolItem& existing : state.dynamicSymbols)
        {
            if (existing.name == item.name && existing.templateId == item.templateId)
                return;
        }
        state.dynamicSymbols.push_back(std::move(item));
        };

    // 1. Gather variables, enums, and functions + detect duplicate/invalid declarations
    for (int id : state.zOrder)
    {
        Block* b = findBlock(state, id);
        if (!b) continue;

        const Block* parent = (b->parentId != -1) ? findBlock(state, b->parentId) : nullptr;
        if (parent && parent->templateId == "cpp.struct")
            continue;

        if (b->isFunction && !b->slots.empty())
        {
            std::string funcName = (b->templateId == "cpp.func_typed" && b->slots.size() >= 2)
                ? b->slots[1].literal : b->slots[0].literal;
            if (!funcName.empty())
            {
                if (!isValidCppIdentifier(funcName))
                    b->warningText = trWarn(state, "warn.invalid_func_name", "Invalid C++ function name '{}'!", { funcName });

                DynamicSymbolItem item;
                item.name = funcName;
                item.displayLabel = funcName + "()";
                item.templateId = (b->templateId == "cpp.func_typed") ? "cpp.call_assign" : "cpp.call_func";
                item.kind = BlockKind::Statement;
                item.color = b->color;
                item.info = "Calls your custom function '" + funcName + "'";
                if (b->templateId == "cpp.func_typed")
                    item.arguments = { "result", funcName, "" };
                else
                    item.arguments = { funcName, "" };
                addSymbolUnique(std::move(item));
            }
            continue;
        }

        if (parent && parent->templateId == "cpp.enum" && b->templateId == "cpp.enum_value")
        {
            if (!parent->slots.empty() && !b->slots.empty() && !b->slots[0].literal.empty())
            {
                std::string full = parent->slots[0].literal + "::" + b->slots[0].literal;
                knownVarNames.insert(full);
                varTypeMap[full] = ValueType::Number;
                varNumericMap[full] = NumericKind::Int;
                DynamicSymbolItem item;
                item.name = full;
                item.displayLabel = full;
                item.templateId = "builtin.var_get";
                item.arguments = { full };
                item.kind = BlockKind::Reporter;
                item.returnType = ValueType::Number;
                item.numericKind = NumericKind::Int;
                item.color = { 0x2C, 0x8A, 0xA6, 0xFF };
                item.info = "Enum constant value '" + full + "'";
                addSymbolUnique(std::move(item));
            }
            continue;
        }

        std::string varName;
        ValueType vt = ValueType::Number;
        NumericKind nk = NumericKind::None;
        std::string typeName;

        if (b->templateId == "cpp.var_float" && !b->slots.empty())
        {
            varName = b->slots[0].literal;
            vt = ValueType::Number; nk = NumericKind::Float; typeName = "float";
        }
        else if (b->templateId == "cpp.var_int" && !b->slots.empty())
        {
            varName = b->slots[0].literal;
            vt = ValueType::Number; nk = NumericKind::Int; typeName = "int";
        }
        else if ((b->templateId == "cpp.var_typed" || b->templateId == "cpp.global_var" ||
            b->templateId == "cpp.var_of_type" || b->templateId == "cpp.global_struct_var") &&
            b->slots.size() >= 2)
        {
            varName = b->slots[1].literal;
            parseTypeFromCppString(b->slots[0].literal, vt, nk, typeName);
        }
        else if ((b->templateId == "cpp.list_create" || b->templateId == "cpp.global_list") && b->slots.size() >= 2)
        {
            varName = b->slots[1].literal;
            vt = ValueType::List; typeName = cleanTypeName(b->slots[0].literal);
        }
        else if ((b->templateId == "raylib.load_texture" || b->templateId == "raylib.global_texture") && !b->slots.empty())
        {
            varName = b->slots[0].literal; vt = ValueType::Resource; typeName = "Texture2D";
        }
        else if ((b->templateId == "raylib.load_font" || b->templateId == "raylib.load_font_unicode" || b->templateId == "raylib.global_font") && !b->slots.empty())
        {
            varName = b->slots[0].literal; vt = ValueType::Resource; typeName = "Font";
        }
        else if ((b->templateId == "raylib.load_sound" || b->templateId == "raylib.global_sound") && !b->slots.empty())
        {
            varName = b->slots[0].literal; vt = ValueType::Resource; typeName = "Sound";
        }
        else if ((b->templateId == "raylib.load_music" || b->templateId == "raylib.global_music") && !b->slots.empty())
        {
            varName = b->slots[0].literal; vt = ValueType::Resource; typeName = "Music";
        }
        else if ((b->templateId == "raylib.load_model" || b->templateId == "raylib.global_model") && !b->slots.empty())
        {
            varName = b->slots[0].literal; vt = ValueType::Resource; typeName = "Model";
        }
        else if ((b->templateId == "raylib.var_color" || b->templateId == "raylib.global_color") && !b->slots.empty())
        {
            varName = b->slots[0].literal;
            vt = ValueType::Color; typeName = "Color";
            if (b->slots.size() >= 2)
            {
                const FieldSpec* cField = getBlockFieldSpec(state, *b, 1);
                SDL_Color sw{};
                if (tryResolvePillColorSwatch(state, cField, b->slots[1].literal, sw))
                    state.colorVarSwatches[varName] = sw;
            }
        }
        else
        {
            const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, b->templateId);
            if (tmplt)
            {
                for (int fi = 0; fi < int(tmplt->fields.size()) && fi < int(b->slots.size()); fi++)
                {
                    if (tmplt->fields[fi].declaresVar && !b->slots[fi].literal.empty())
                    {
                        varName = b->slots[fi].literal;
                        if (b->templateId == "scratch.string_var") vt = ValueType::String;
                        else if (b->templateId.find("color") != std::string::npos) vt = ValueType::Color;
                        else if (b->templateId == "raylib.get_frame_time" || b->templateId == "raylib.get_mouse_wheel")
                        {
                            vt = ValueType::Number; nk = NumericKind::Float;
                        }
                        else if (b->templateId == "raylib.get_time")
                        {
                            vt = ValueType::Number; nk = NumericKind::Double;
                        }
                        else
                        {
                            vt = ValueType::Number; nk = NumericKind::Int;
                        }
                        break;
                    }
                }
            }
        }

        if (!varName.empty())
        {
            if (!isValidCppIdentifier(varName))
                b->warningText = trWarn(state, "warn.invalid_var_name", "Invalid C++ variable name '{}'!", { varName });

            knownVarNames.insert(varName);
            varTypeMap[varName] = vt;
            if (nk != NumericKind::None)
                varNumericMap[varName] = nk;

            if (b->templateId != "cpp.list_foreach" && b->templateId != "cpp.for_repeat")
            {
                std::string scopeKey = std::to_string(b->tabId) + ":" +
                    std::to_string(b->parentId) + ":" +
                    std::to_string(b->parentBranchIndex) + ":" + varName;
                if (++scopeDeclCounts[scopeKey] > 1 && b->warningText.empty())
                    b->warningText = trWarn(state, "warn.duplicate_var", "Duplicate variable '{}' in the same stack!", { varName });
            }

            DynamicSymbolItem item;
            item.name = varName;
            item.displayLabel = varName;
            item.templateId = "builtin.var_get";
            item.arguments = { varName };
            item.kind = BlockKind::Reporter;
            item.returnType = vt;
            item.numericKind = nk;
            item.typeName = typeName;
            item.color = { 0xBF, 0x3F, 0x90, 0xFF };
            item.info = "Reads variable '" + varName + "'" + (typeName.empty() ? "" : " (" + typeName + ")");
            addSymbolUnique(std::move(item));
        }
    }

    // 1.5. Dynamically lock value-slot types for var declarations & assignments (prevents e.g. float x = GetMousePosition()!)
    for (int id : state.zOrder)
    {
        Block* b = findBlock(state, id);
        if (!b) continue;

        auto applySlotType = [&](int slotIdx, ValueType newType, NumericKind newNum, const std::string& newName) {
            if (slotIdx < 0 || slotIdx >= int(b->slots.size()))
                return;
            ArgSlot& slot = b->slots[slotIdx];
            if (slot.expectedType != newType || slot.numericKind != newNum || slot.expectedTypeName != newName)
            {
                slot.expectedType = newType;
                slot.numericKind = newNum;
                slot.expectedTypeName = newName;
                markBlockAndAncestorsDirty(state, b->id);
            }
        };

        if ((b->templateId == "cpp.var_typed" || b->templateId == "cpp.global_var" ||
             b->templateId == "cpp.var_of_type" || b->templateId == "cpp.global_struct_var") &&
            b->slots.size() >= 3)
        {
            ValueType vt = ValueType::Any;
            NumericKind nk = NumericKind::None;
            std::string tn;
            parseTypeFromCppString(b->slots[0].literal, vt, nk, tn);
            applySlotType(2, vt, nk, tn);
        }
        else if (b->templateId == "cpp.compound_assign" && b->slots.size() >= 3)
        {
            std::unordered_map<std::string, ValueType> scopedTypes = varTypeMap;
            std::unordered_map<std::string, NumericKind> scopedNums = varNumericMap;
            std::unordered_set<std::string> scopedNames = knownVarNames;
            gatherEnclosingScopeVars(state, *b, scopedTypes, scopedNums, scopedNames);

            auto it = scopedTypes.find(b->slots[0].literal);
            if (it != scopedTypes.end())
            {
                auto itN = scopedNums.find(b->slots[0].literal);
                NumericKind nk = (itN != scopedNums.end()) ? itN->second : NumericKind::None;
                applySlotType(2, it->second, nk, "");
            }
        }
    }

    // 1.7. Static bug hunter: detect Load* inside loops/per-frame funcs, missing assets, dup switch cases & dup struct fields!
    auto isLoopBlock = [](const Block& blk) {
        return blk.templateId == "raylib.while_open" ||
               blk.templateId == "easy_raylib.create_window" ||
               blk.templateId == "cpp.while" ||
               blk.templateId == "cpp.repeat" ||
               blk.templateId == "cpp.for_repeat" ||
               blk.templateId == "cpp.list_foreach" ||
               blk.templateId == "cpp.list_reverse_for";
    };
    auto isInsideLoop = [&](const Block& blk) {
        int curId = blk.parentId;
        int maxSteps = int(state.blocks.size()) + 1;
        for (int step = 0; curId != -1 && step < maxSteps; step++)
        {
            const Block* p = findBlock(state, curId);
            if (!p) break;
            if (isLoopBlock(*p)) return true;
            curId = p->parentId;
        }
        return false;
    };
    auto isLoadAssetBlock = [](const Block& blk) {
        const std::string& id = blk.templateId;
        return id == "raylib.load_texture" || id == "raylib.assign_load_texture" ||
               id == "raylib.load_font"    || id == "raylib.load_font_unicode" || id == "raylib.assign_load_font_unicode" ||
               id == "raylib.load_sound"   || id == "raylib.assign_load_sound" ||
               id == "raylib.load_music"   || id == "raylib.assign_load_music" ||
               id == "raylib.load_model"   || id == "raylib.assign_load_model";
    };

    std::unordered_set<std::string> funcsCalledInLoop;
    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b || !isInsideLoop(*b)) continue;
        if (b->templateId == "cpp.call_func" && !b->slots.empty())
            funcsCalledInLoop.insert(b->slots[0].literal);
        else if (b->templateId == "cpp.call_assign" && b->slots.size() >= 2)
            funcsCalledInLoop.insert(b->slots[1].literal);
    }

    std::filesystem::path projectDir = findAppRootDir() / "Your Project";
    std::error_code fsEc;

    for (int id : state.zOrder)
    {
        Block* b = findBlock(state, id);
        if (!b) continue;

        if (isLoadAssetBlock(*b))
        {
            bool badLifetime = isInsideLoop(*b);
            if (!badLifetime)
            {
                int curId = b->parentId;
                int maxSteps = int(state.blocks.size()) + 1;
                for (int step = 0; curId != -1 && step < maxSteps; step++)
                {
                    const Block* p = findBlock(state, curId);
                    if (!p) break;
                    if (p->isFunction && !p->slots.empty())
                    {
                        std::string fn = (p->templateId == "cpp.func_typed" && p->slots.size() >= 2)
                            ? p->slots[1].literal : p->slots[0].literal;
                        if (funcsCalledInLoop.contains(fn))
                            badLifetime = true;
                        break;
                    }
                    curId = p->parentId;
                }
            }
            if (badLifetime)
                b->warningText = trWarn(state, "warn.load_in_loop",
                    "Memory leak! Loading assets inside a loop reloads them every frame! Declare globally and load once after InitWindow/InitAudioDevice.");
            else if (b->slots.size() >= 2 && b->slots[1].reporterBlockId == -1 && !b->slots[1].literal.empty())
            {
                std::filesystem::path assetPath = projectDir / fromUtf8(b->slots[1].literal.c_str());
                if (!std::filesystem::exists(assetPath, fsEc))
                    b->warningText = trWarn(state, "warn.missing_asset",
                        "Asset file '{}' not found inside 'Your Project/'!", { b->slots[1].literal });
            }
        }
        else if (b->mutatorKind == "switch" && b->warningText.empty())
        {
            std::unordered_set<std::string> seenCases;
            for (const BlockBranch& br : b->branches)
            {
                if (br.kind != BranchKind::Case || br.slots.empty()) continue;
                const std::string& cv = br.slots[0].literal;
                if (!cv.empty() && !seenCases.insert(cv).second)
                {
                    b->warningText = trWarn(state, "warn.dup_case", "Duplicate switch case '{}'!", { cv });
                    break;
                }
            }
        }
        else if (b->templateId == "cpp.struct" && !b->branches.empty() && b->warningText.empty())
        {
            std::unordered_set<std::string> seenFields;
            int childId = b->branches[0].firstChildId;
            int maxSteps = int(state.blocks.size()) + 1;
            for (int step = 0; childId != -1 && step < maxSteps; step++)
            {
                Block* cb = findBlock(state, childId);
                if (!cb) break;
                if ((cb->templateId == "cpp.struct_field" || cb->templateId == "cpp.struct_field_custom") && cb->slots.size() >= 2)
                {
                    const std::string& fn = cb->slots[1].literal;
                    if (!fn.empty() && !seenFields.insert(fn).second)
                        cb->warningText = trWarn(state, "warn.dup_field", "Duplicate struct field '{}'!", { fn });
                }
                childId = cb->nextId;
            }
        }
    }

    // 2. Scope-aware safety checks (number validity, precision truncation, integer division & modulo)
    for (int id : state.zOrder)
    {
        Block* b = findBlock(state, id);
        if (!b || !b->warningText.empty())
            continue;

        std::unordered_map<std::string, ValueType> scopedTypes = varTypeMap;
        std::unordered_map<std::string, NumericKind> scopedNums = varNumericMap;
        std::unordered_set<std::string> scopedNames = knownVarNames;
        gatherEnclosingScopeVars(state, *b, scopedTypes, scopedNums, scopedNames);

        for (size_t si = 0; si < b->slots.size(); si++)
        {
            const ArgSlot& slot = b->slots[si];

            if (slot.reporterBlockId != -1)
            {
                if (const Block* rep = findBlock(state, slot.reporterBlockId))
                {
                    if (!areValueTypesCompatible(slot.expectedType, slot.expectedTypeName,
                        rep->returnType, rep->returnTypeName))
                    {
                        b->warningText = trWarn(state, "warn.type_mismatch", "Type mismatch: '{}' doesn't match the expected slot type!", { rep->label });
                        break;
                    }
                }
                continue;
            }

            if (slot.expectedType == ValueType::Bool && slot.acceptsReporter)
            {
                const std::string& val = slot.literal;
                if (val != "true" && val != "false" && isValidNumericLiteral(val))
                {
                    b->warningText = trWarn(state, "warn.bool_number",
                        "Heads up: assigning a number to bool converts 0 to false and anything else to true. Prefer true or false!");
                    break;
                }
            }

            if (slot.expectedType != ValueType::Number || !slot.acceptsReporter)
                continue;

            const std::string& val = slot.literal;
            if (val.empty())
            {
                b->warningText = trWarn(state, "warn.empty_number", "Empty number value!");
                break;
            }
            if (isValidNumericLiteral(val))
                continue;

            if (val.find('(') != std::string::npos || val.find('.') != std::string::npos ||
                val.find(':') != std::string::npos || val.find('+') != std::string::npos ||
                val.find('-') != std::string::npos || val.find('*') != std::string::npos ||
                val.find('/') != std::string::npos || val.find('[') != std::string::npos)
                continue;

            auto itType = scopedTypes.find(val);
            if (itType != scopedTypes.end())
            {
                if (itType->second != ValueType::Number && itType->second != ValueType::Bool && itType->second != ValueType::Any)
                {
                    b->warningText = trWarn(state, "warn.not_a_number", "'{}' is not a number!", { val });
                    break;
                }
            }
            else
            {
                b->warningText = trWarn(state, "warn.invalid_number", "Invalid number '{}'!", { val });
                break;
            }
        }
        if (!b->warningText.empty())
            continue;

        if (b->templateId == "cpp.var_int" && b->slots.size() >= 2 && slotProducesDecimal(state, b->slots[1], scopedNums))
            b->warningText = trWarn(state, "warn.precision_int_var", "Precision warning: decimal value assigned to int '{}'!", { b->slots[0].literal });
        else if ((b->templateId == "cpp.var_typed" || b->templateId == "cpp.global_var") &&
            b->slots.size() >= 3 && cleanTypeName(b->slots[0].literal) == "int" &&
            slotProducesDecimal(state, b->slots[2], scopedNums))
            b->warningText = trWarn(state, "warn.precision_int_var", "Precision warning: decimal value assigned to int '{}'!", { b->slots[1].literal });
        else if (b->templateId == "cpp.assign" && b->slots.size() >= 2)
        {
            auto it = scopedNums.find(b->slots[0].literal);
            if (it != scopedNums.end() && it->second == NumericKind::Int && slotProducesDecimal(state, b->slots[1], scopedNums))
                b->warningText = trWarn(state, "warn.precision_int_assign", "Precision warning: decimal into int '{}'!", { b->slots[0].literal });
        }
        else if (b->templateId == "cpp.compound_assign" && b->slots.size() >= 3)
        {
            auto it = scopedNums.find(b->slots[0].literal);
            if (it != scopedNums.end() && it->second == NumericKind::Int &&
                (b->slots[1].literal == "=" || b->slots[1].literal == "+=" || b->slots[1].literal == "-=") &&
                slotProducesDecimal(state, b->slots[2], scopedNums))
                b->warningText = trWarn(state, "warn.precision_int_assign", "Precision warning: decimal into int '{}'!", { b->slots[0].literal });
        }
        else if (b->kind == BlockKind::Reporter && b->slots.size() >= 3)
        {
            std::string op = b->slots[1].literal;
            if (op == "/" &&
                slotProducesWholeNumber(state, b->slots[0], scopedNums) &&
                slotProducesWholeNumber(state, b->slots[2], scopedNums))
                b->warningText = trWarn(state, "warn.int_division", "Whole-number division drops decimals!");
            else if (op == "%" &&
                (slotProducesDecimal(state, b->slots[0], scopedNums) ||
                    slotProducesDecimal(state, b->slots[2], scopedNums)))
                b->warningText = trWarn(state, "warn.float_modulo", "Modulo (%) only works on whole numbers (int)!");
        }
        else if (b->templateId == "builtin.var_get" && !b->slots.empty())
        {
            const std::string& vName = b->slots[0].literal;
            if (!vName.empty() && !scopedNames.contains(vName))
                b->warningText = trWarn(state, "warn.undeclared_var", "Variable '{}' isn't declared yet.", { vName });
        }
    }
    state.dynamicSymbolsDirty = false;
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
    {
        std::string prefix = tr(state, "tab.default_prefix", "Script");
        std::unordered_set<std::string> usedNames;
        for (const ScriptTab& tab : state.tabs)
            usedNames.insert(tab.name);

        int num = 1;
        while (usedNames.contains(prefix + " " + std::to_string(num)))
            num++;
        finalName = prefix + " " + std::to_string(num);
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

    std::string newName = sourceTab->name + " " + tr(state, "tab.copy_suffix", "Copy");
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
        for (ArgSlot& slot : b.slots)
            slot.reporterBlockId = remap(slot.reporterBlockId);
        for (BlockBranch& br : b.branches)
        {
            br.firstChildId = remap(br.firstChildId);
            for (ArgSlot& slot : br.slots)
                slot.reporterBlockId = remap(slot.reporterBlockId);
        }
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
    b.easyFormat = tmplt.easyFormat;
    b.cppFormat = tmplt.cppFormat;
    b.cppHeaderLines = tmplt.cppHeaderLines;
    b.cppFooterLines = tmplt.cppFooterLines;
    b.returnType = tmplt.returnType;
    b.returnNumericKind = tmplt.returnNumericKind;
    b.returnTypeName = tmplt.returnTypeName;
    b.needsParentheses = tmplt.needsParentheses;
    b.mutatorKind = tmplt.mutatorKind;
    b.info = tmplt.info;
    b.docUrl = tmplt.docUrl;
    b.kind = tmplt.kind;

    b.slots.resize(tmplt.defaultArguments.size());
    for (size_t i = 0; i < tmplt.defaultArguments.size(); i++)
    {
        ArgSlot& slot = b.slots[i];
        slot.literal = tmplt.defaultArguments[i];
        slot.shadowLiteral = slot.literal;
        if (i < tmplt.fields.size())
        {
            slot.expectedType = tmplt.fields[i].valueType;
            slot.numericKind = tmplt.fields[i].numericKind;
            slot.expectedTypeName = tmplt.fields[i].typeName;
            slot.acceptsReporter = tmplt.fields[i].acceptsReporter;
        }
    }

    if (tmplt.kind == BlockKind::Container)
    {
        BlockBranch mainBranch;
        if (tmplt.mutatorKind == "switch")
        {
            mainBranch.kind = BranchKind::Case;
            mainBranch.codeFormat = "case {}";
            mainBranch.easyFormat = "when {}";
            mainBranch.cppFormat  = "case {}";
            mainBranch.blockOpen  = ": {";
            mainBranch.blockClose = "} break;";
            mainBranch.slots = { { "0", "0", -1, ValueType::Comparable, NumericKind::Int, "", true } };
            mainBranch.headerHeight = 34.0f;
        }
        else
        {
            mainBranch.kind = BranchKind::Main;
        }
        mainBranch.innerHeight = CONTAINER_MIN_INNER_H;
        b.branches.push_back(std::move(mainBranch));
    }

    b.headerHeight = getBlockHeaderHeight(tmplt.kind);
    b.label = buildBlockCode(getBlockDisplayFormat(state, b), tmplt.defaultArguments);
    b.partsNeedToUpdate = true;
    b.rect = {
        x,
        y,
        std::max(72.0f, float(b.label.size()) * 8.0f + 28.0f),
        (tmplt.kind == BlockKind::Container) ? (b.headerHeight + CONTAINER_MIN_INNER_H + CONTAINER_FOOTER_H) : b.headerHeight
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

    if (b->slots.size() < newArguments.size())
        b->slots.resize(newArguments.size());

    for (size_t i = 0; i < newArguments.size(); i++)
    {
        b->slots[i].literal = std::move(newArguments[i]);
        if (b->slots[i].reporterBlockId == -1)
            b->slots[i].shadowLiteral = b->slots[i].literal;
    }

    b->label = buildBlockCode(getBlockDisplayFormat(state, *b), collectSlotTexts(state, b->slots));
    b->partsNeedToUpdate = true;
    markCodeNeedToUpdate(state);
}

void setBlockSlotLiteral(EditorState& state, int blockId, int slotIndex, const std::string& value, int branchIndex)
{
    Block* b = findBlock(state, blockId);
    std::vector<ArgSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
    if (!b || !slots || slotIndex < 0 || slotIndex >= int(slots->size()))
        return;

    (*slots)[slotIndex].literal = value;
    if ((*slots)[slotIndex].reporterBlockId == -1)
        (*slots)[slotIndex].shadowLiteral = value;

    if (branchIndex < 0)
        b->label = buildBlockCode(getBlockDisplayFormat(state, *b), collectSlotTexts(state, b->slots));
    markBlockAndAncestorsDirty(state, blockId);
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
        int brIdx = std::clamp(snap.branchIndex, 0, std::max(0, int(target->branches.size()) - 1));
        if (target->branches.empty())
            target->branches.resize(1);
        int oldFirstId = target->branches[brIdx].firstChildId;

        target->branches[brIdx].firstChildId = snapSourceId;
        dragged->prevId = -1;
        setParentForChain(state, snapSourceId, snap.targetId, brIdx);

        if (oldFirstId != -1)
        {
            lowestInChain->nextId = oldFirstId;
            if (Block* oldFirst = findBlock(state, oldFirstId))
                oldFirst->prevId = lowestInChainId;
        }
    }
    else
    {
        // Snapping a 2nd block underneath an inline-attached child expands ONLY that branch!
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
        int newParentId = target->parentId;

        target->nextId = snapSourceId;
        dragged->prevId = snap.targetId;
        setParentForChain(state, snapSourceId, newParentId, target->parentBranchIndex);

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

int spawnDynamicSymbolBlock(EditorState& state, const DynamicSymbolItem& sym, float x, float y)
{
    const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, sym.templateId);
    if (!tmplt)
        return -1;

    int id = spawnBlock(state, *tmplt, x, y);
    if (Block* b = findBlock(state, id))
    {
        b->returnType = sym.returnType;
        b->returnNumericKind = sym.numericKind;
        b->returnTypeName = sym.typeName;
        b->info = sym.info;
        setBlockArguments(state, id, sym.arguments);
    }
    return id;
}

void addContainerBranch(EditorState& state, int blockId, BranchKind kind)
{
    Block* b = findBlock(state, blockId);
    if (!b || b->kind != BlockKind::Container || int(b->branches.size()) >= kMaxSdfBranches)
        return;

    if (kind == BranchKind::Else || kind == BranchKind::Default)
    {
        for (const BlockBranch& br : b->branches)
        {
            if (br.kind == kind)
                return;
        }
    }

    pushCurrentUndoSnapshot(state);

    BlockBranch newBr;
    newBr.kind = kind;
    newBr.innerHeight = CONTAINER_MIN_INNER_H;
    newBr.headerHeight = 34.0f;

    if (kind == BranchKind::ElseIf)
    {
        newBr.codeFormat = "else if ({})";
        newBr.easyFormat = "else if {}";
        newBr.cppFormat = "else if ({})";
        newBr.slots = { { "true", "true", -1, ValueType::Bool, NumericKind::None, "", true } };
    }
    else if (kind == BranchKind::Else)
    {
        newBr.codeFormat = "else";
        newBr.easyFormat = "otherwise";
        newBr.cppFormat = "else";
    }
    else if (kind == BranchKind::Case)
    {
        std::unordered_set<std::string> usedVals;
        for (const BlockBranch& br : b->branches)
        {
            if (br.kind == BranchKind::Case && !br.slots.empty())
                usedVals.insert(br.slots[0].literal);
        }
        int candidate = 0;
        while (usedVals.contains(std::to_string(candidate)))
            candidate++;
        std::string nextVal = std::to_string(candidate);
        newBr.codeFormat = "case {}";
        newBr.easyFormat = "when {}";
        newBr.cppFormat = "case {}";
        newBr.blockOpen = ": {";
        newBr.blockClose = "} break;";
        newBr.slots = { { nextVal, nextVal, -1, ValueType::Comparable, NumericKind::Int, "", true } };
    }
    else if (kind == BranchKind::Default)
    {
        newBr.codeFormat = "default";
        newBr.easyFormat = "otherwise";
        newBr.cppFormat = "default";
        newBr.blockOpen = ": {";
        newBr.blockClose = "} break;";
    }

    if (b->mutatorKind == "if" && !b->branches.empty())
    {
        const BlockBranch& refBr = (b->branches.back().kind == BranchKind::Else && b->branches.size() >= 2)
            ? b->branches[b->branches.size() - 2]
            : b->branches.back();
        newBr.isInline = refBr.isInline;
        if (newBr.isInline)
            newBr.headerHeight = BLOCK_HEIGHT;
    }

    if ((kind == BranchKind::ElseIf || kind == BranchKind::Case) &&
        !b->branches.empty() &&
        (b->branches.back().kind == BranchKind::Else || b->branches.back().kind == BranchKind::Default))
    {
        b->branches.insert(b->branches.end() - 1, std::move(newBr));
    }
    else
    {
        b->branches.push_back(std::move(newBr));
    }

    b->partsNeedToUpdate = true;
    measureBlockParts(state, *b, state.blockFont);
    layoutAllBlocks(state);
    bringStackToFront(state, findRootId(state, blockId));
    markCodeNeedToUpdate(state);
}

void removeContainerBranch(EditorState& state, int blockId, int branchIndex)
{
    Block* b = findBlock(state, blockId);
    int minBr = (b->mutatorKind == "switch") ? 0 : 1;
    if (!b || branchIndex < minBr || branchIndex >= int(b->branches.size()))
        return;

    pushCurrentUndoSnapshot(state);
    if (state.editingBlockId == blockId && state.editingBranchIndex >= branchIndex)
        clearActivePillEdit(state);

    BlockBranch& victim = b->branches[branchIndex];
    float popX = b->rect.x + b->rect.w + 32.0f;
    float popY = b->rect.y + victim.localOffsetY;

    if (victim.firstChildId != -1)
    {
        int childId = victim.firstChildId;
        victim.firstChildId = -1;
        setParentForChain(state, childId, -1, 0);
        if (Block* child = findBlock(state, childId))
        {
            child->rect.x = popX;
            child->rect.y = popY;
        }
        bringStackToFront(state, childId);
    }

    for (ArgSlot& s : victim.slots)
    {
        if (s.reporterBlockId != -1)
        {
            int repId = s.reporterBlockId;
            s.reporterBlockId = -1;
            if (Block* rep = findBlock(state, repId))
            {
                rep->parentId = -1;
                rep->parentBranchIndex = 0;
                rep->parentSlotIndex = -1;
                rep->rect.x = popX;
                rep->rect.y = std::max(b->rect.y, popY - 34.0f);
            }
            bringStackToFront(state, repId);
        }
    }

    b->branches.erase(b->branches.begin() + branchIndex);

    for (int bi = branchIndex; bi < int(b->branches.size()); bi++)
    {
        if (b->branches[bi].firstChildId != -1)
            setParentForChain(state, b->branches[bi].firstChildId, blockId, bi);
        for (ArgSlot& s : b->branches[bi].slots)
        {
            if (Block* rep = findBlock(state, s.reporterBlockId))
                rep->parentBranchIndex = bi;
        }
    }

    b->partsNeedToUpdate = true;
    measureBlockParts(state, *b, state.blockFont);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void moveContainerBranch(EditorState& state, int blockId, int branchIndex, int delta)
{
    Block* b = findBlock(state, blockId);
    int minBr = (b->mutatorKind == "switch") ? 0 : 1;
    if (!b || branchIndex < minBr || branchIndex >= int(b->branches.size()))
        return;

    int targetIdx = branchIndex + delta;
    if (targetIdx < minBr || targetIdx >= int(b->branches.size()))
        return;

    auto isFixedTail = [](BranchKind k) { return k == BranchKind::Else || k == BranchKind::Default; };
    if (isFixedTail(b->branches[branchIndex].kind) || isFixedTail(b->branches[targetIdx].kind))
        return;

    pushCurrentUndoSnapshot(state);
    if (state.editingBlockId == blockId)
        clearActivePillEdit(state);

    std::swap(b->branches[branchIndex], b->branches[targetIdx]);

    auto syncBranchIndex = [&](int bi) {
        if (b->branches[bi].firstChildId != -1)
            setParentForChain(state, b->branches[bi].firstChildId, blockId, bi);
        for (ArgSlot& s : b->branches[bi].slots)
        {
            if (Block* rep = findBlock(state, s.reporterBlockId))
                rep->parentBranchIndex = bi;
        }
        };
    syncBranchIndex(branchIndex);
    syncBranchIndex(targetIdx);

    b->partsNeedToUpdate = true;
    measureBlockParts(state, *b, state.blockFont);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

bool isBlockHiddenByFoldedAncestor(const EditorState& state, int blockId)
{
    int curId = blockId;
    int maxSteps = int(state.blocks.size()) + 1;
    for (int step = 0; curId != -1 && step < maxSteps; step++)
    {
        const Block* b = findBlock(state, curId);
        if (!b || b->parentId == -1)
            return false;

        // Reporters sitting inside a Container's OWN header stay visible when folded!
        if (b->parentSlotIndex >= 0 && b->parentBranchIndex < 0)
        {
            curId = b->parentId;
            continue;
        }

        const Block* parent = findBlock(state, b->parentId);
        if (parent && parent->viewMode == ContainerViewMode::Folded)
            return true;

        curId = b->parentId;
    }
    return false;
}

int countBlocksInContainer(const EditorState& state, const Block& b)
{
    std::vector<int> ids;
    int maxDepth = int(state.blocks.size()) + 1;
    for (const BlockBranch& br : b.branches)
    {
        if (br.firstChildId != -1)
            collectStackIdsDepth(state, br.firstChildId, ids, 0, maxDepth);
    }
    int count = 0;
    for (int id : ids)
    {
        if (const Block* cb = findBlock(state, id); cb && cb->kind != BlockKind::Reporter)
            count++;
    }
    return count;
}

void toggleContainerFold(EditorState& state, int blockId)
{
    Block* b = findBlock(state, blockId);
    if (!b || b->kind != BlockKind::Container)
        return;

    pushCurrentUndoSnapshot(state);
    if (b->viewMode == ContainerViewMode::Folded)
        b->viewMode = ContainerViewMode::Expanded;
    else
    {
        if (state.editingBlockId != -1 && isInSubtree(state, blockId, state.editingBlockId) &&
            state.editingBlockId != blockId)
        {
            clearActivePillEdit(state);
        }
        b->viewMode = ContainerViewMode::Folded;
    }

    b->partsNeedToUpdate = true;
    measureBlockParts(state, *b, state.blockFont);
    layoutAllBlocks(state);
    markProjectDirty(state);
}

bool canBranchUseInlineMode(const EditorState& state, const Block& b, int branchIndex)
{
    if (b.kind != BlockKind::Container || b.mutatorKind == "switch" || b.isTopLevel || !b.cppHeaderLines.empty())
        return false;
    if (branchIndex < 0 || branchIndex >= int(b.branches.size()))
        return false;

    int firstId = b.branches[branchIndex].firstChildId;
    if (firstId == -1)
        return true;

    const Block* child = findBlock(state, firstId);
    return child && child->nextId == -1 && child->kind != BlockKind::Container;
}

bool canContainerUseInlineMode(const EditorState& state, const Block& b)
{
    return b.branches.size() == 1 && canBranchUseInlineMode(state, b, 0);
}

bool isBlockAttachedInline(const EditorState& state, const Block& b)
{
    if (b.parentId == -1 || b.parentSlotIndex >= 0)
        return false;
    const Block* parent = findBlock(state, b.parentId);
    if (!parent || parent->viewMode != ContainerViewMode::Expanded)
        return false;
    if (b.parentBranchIndex < 0 || b.parentBranchIndex >= int(parent->branches.size()))
        return false;
    return parent->branches[b.parentBranchIndex].isInline;
}

void toggleBranchInline(EditorState& state, int blockId, int branchIndex)
{
    Block* b = findBlock(state, blockId);
    if (!b || b->kind != BlockKind::Container || branchIndex < 0 || branchIndex >= int(b->branches.size()))
        return;

    BlockBranch& br = b->branches[branchIndex];
    if (br.isInline)
    {
        pushCurrentUndoSnapshot(state);
        br.isInline = false;
    }
    else if (canBranchUseInlineMode(state, *b, branchIndex))
    {
        pushCurrentUndoSnapshot(state);
        br.isInline = true;
    }
    else
    {
        return;
    }

    b->partsNeedToUpdate = true;
    measureBlockParts(state, *b, state.blockFont);
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

void toggleContainerInline(EditorState& state, int blockId)
{
    toggleBranchInline(state, blockId, 0);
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
        c.slots = b->slots;
        for (ArgSlot& slot : c.slots)
            slot.reporterBlockId = mapOldId(slot.reporterBlockId);

        c.branches.reserve(b->branches.size());
        for (const BlockBranch& br : b->branches)
        {
            CopiedBranch cb;
            cb.kind = br.kind;
            cb.codeFormat = br.codeFormat;
            cb.easyFormat = br.easyFormat;
            cb.cppFormat = br.cppFormat;
            cb.blockOpen = br.blockOpen;
            cb.blockClose = br.blockClose;
            cb.isInline = br.isInline;
            cb.slots = br.slots;
            for (ArgSlot& slot : cb.slots)
                slot.reporterBlockId = mapOldId(slot.reporterBlockId);
            cb.firstChildIdx = mapOldId(br.firstChildId);
            c.branches.push_back(std::move(cb));
        }

        c.offsetX 			= b->rect.x - anchorPos.x;
        c.offsetY 			= b->rect.y - anchorPos.y;
        c.nextIdx 			= mapOldId(b->nextId);
        c.prevIdx 			= mapOldId(b->prevId);
        c.parentIdx 		= mapOldId(b->parentId);
        c.parentBranchIndex = b->parentBranchIndex;
        c.parentSlotIndex 	= b->parentSlotIndex;
        c.viewMode 			= b->viewMode;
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

        b->slots = items[i].slots;
        for (ArgSlot& slot : b->slots)
        {
            slot.reporterBlockId = mapIdx(slot.reporterBlockId);
            if (slot.reporterBlockId == -1)
                slot.shadowLiteral = slot.literal;
        }

        if (!items[i].branches.empty())
        {
            b->branches.clear();
            for (const CopiedBranch& cb : items[i].branches)
            {
                BlockBranch br;
                br.kind = cb.kind;
                br.codeFormat = cb.codeFormat;
                br.easyFormat = cb.easyFormat;
                br.cppFormat = cb.cppFormat;
                br.blockOpen = cb.blockOpen;
                br.blockClose = cb.blockClose;
                br.isInline = cb.isInline;
                br.slots = cb.slots;
                for (ArgSlot& slot : br.slots)
                    slot.reporterBlockId = mapIdx(slot.reporterBlockId);
                br.firstChildId = mapIdx(cb.firstChildIdx);
                b->branches.push_back(std::move(br));
            }
        }

        b->nextId = mapIdx(items[i].nextIdx);
        b->prevId = mapIdx(items[i].prevIdx);
        b->parentId = mapIdx(items[i].parentIdx);
        b->parentBranchIndex = items[i].parentBranchIndex;
        b->parentSlotIndex = items[i].parentSlotIndex;
        b->viewMode = items[i].viewMode;
        b->label = buildBlockCode(getBlockDisplayFormat(state, *b), collectSlotTexts(state, b->slots));
        b->partsNeedToUpdate = true;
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

void duplicateSingleBlock(EditorState& state, int blockId, const ImVec2* targetWorldPos)
{
    const Block* b = findBlock(state, blockId);
    if (!b) return;
    pushCurrentUndoSnapshot(state);
    std::vector<CopiedBlock> temp = snapshotBlocksToClipboardItems(state, { blockId }, { b->rect.x, b->rect.y });
    ImVec2 pos = targetWorldPos ? *targetWorldPos : ImVec2(b->rect.x + 36.0f, b->rect.y + 36.0f);
    spawnClipboardItems(state, temp, pos);
}

void duplicateBlockStack(EditorState& state, int rootId, const ImVec2* targetWorldPos)
{
    const Block* root = findBlock(state, rootId);
    if (!root) return;
    pushCurrentUndoSnapshot(state);
    std::vector<int> ids;
    collectStackIds(state, rootId, ids);
    std::vector<CopiedBlock> temp = snapshotBlocksToClipboardItems(state, ids, { root->rect.x, root->rect.y });
    ImVec2 pos = targetWorldPos ? *targetWorldPos : ImVec2(root->rect.x + 36.0f, root->rect.y + 36.0f);
    spawnClipboardItems(state, temp, pos);
}

void duplicateSelectedBlocks(EditorState& state, const ImVec2* targetWorldPos)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> temp = buildSelectedSnapshot(state, anchor);
    if (temp.empty()) return;
    pushCurrentUndoSnapshot(state);
    ImVec2 pos = targetWorldPos ? *targetWorldPos : ImVec2(anchor.x + 36.0f, anchor.y + 36.0f);
    spawnClipboardItems(state, temp, pos);
}

void duplicateSelectedStacks(EditorState& state, const ImVec2* targetWorldPos)
{
    ImVec2 anchor{};
    std::vector<CopiedBlock> temp = buildSelectedStacksSnapshot(state, anchor);
    if (temp.empty()) return;
    pushCurrentUndoSnapshot(state);
    ImVec2 pos = targetWorldPos ? *targetWorldPos : ImVec2(anchor.x + 36.0f, anchor.y + 36.0f);
    spawnClipboardItems(state, temp, pos);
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

void beginPillUndoTracking(EditorState& state, int blockId, int argIndex, int branchIndex)
{
    const std::vector<ArgSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
    if (!slots || argIndex < 0 || argIndex >= int(slots->size()))
    {
        state.hasPillUndoSnapshot = false;
        state.pillEditOriginalValue.clear();
        return;
    }

    state.pillUndoSnapshot = captureHistorySnapshot(state);
    state.pillEditOriginalValue = (*slots)[argIndex].literal;
    state.hasPillUndoSnapshot = true;
}

void commitPillUndoTracking(EditorState& state)
{
    if (!state.hasPillUndoSnapshot)
        return;

    const std::vector<ArgSlot>* slots = getEditableSlotVector(state, state.editingBlockId, state.editingBranchIndex);
    if (slots && state.editingArgumentIndex >= 0 && state.editingArgumentIndex < int(slots->size()))
    {
        if ((*slots)[state.editingArgumentIndex].literal != state.pillEditOriginalValue)
            pushUndoSnapshotEntry(state, std::move(state.pillUndoSnapshot));
    }

    state.hasPillUndoSnapshot = false;
    state.pillUndoSnapshot = {};
    state.pillEditOriginalValue.clear();
}

#pragma endregion