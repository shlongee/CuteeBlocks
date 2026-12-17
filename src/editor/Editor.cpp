#include "Editor.h"
#include "Compiler.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <imgui_internal.h> // For DockBuilderSplitNode initial IDE layout
#include <imgui_stdlib.h>   // For ImGui::InputText with std::string
#include <sstream>
#include <vector>

#pragma region Constant Expressions

// Block dimensions & corner rounding (Baked cleanly at compile time!)
constexpr float BLOCK_HEIGHT          = 44.0f;
constexpr float HAT_HEIGHT            = 48.0f;
constexpr float BLOCK_CORNER_RADIUS   = 6.0f;
constexpr float CONTAINER_HEADER_H    = 44.0f;
constexpr float CONTAINER_SPINE_W     = 24.0f;
constexpr float CONTAINER_FOOTER_H    = 22.0f;
constexpr float CONTAINER_MIN_INNER_H = 40.0f;

#pragma endregion

#pragma region Helpers

static float getBlockHeaderHeight(BlockKind kind)
{
    if (kind == BlockKind::Hat)       return HAT_HEIGHT;
    if (kind == BlockKind::Container) return CONTAINER_HEADER_H;
    return BLOCK_HEIGHT;
}

// Combines canvas zoom with OS DPI scaling so blocks & InputText pills match 1:1 on any monitor!
static float effectiveZoom(const EditorState& state)
{
    return state.zoom * ImGui::GetStyle().FontScaleDpi;
}

// Convert screen pixel coords into world canvas coords (accounting for canvas origin, zoom & camera!)
static ImVec2 screenToWorld(ImVec2 screenPos, const EditorState& state)
{
    float ez = effectiveZoom(state);
    return {
        (screenPos.x - state.canvasOrigin.x) / ez + state.camX,
        (screenPos.y - state.canvasOrigin.y) / ez + state.camY
    };
}

// Convert world canvas coords into screen pixel coords
static ImVec2 worldToScreen(float worldX, float worldY, const EditorState& state)
{
    float ez = effectiveZoom(state);
    return {
        state.canvasOrigin.x + (worldX - state.camX) * ez,
        state.canvasOrigin.y + (worldY - state.camY) * ez
    };
}

// Look up a Block by ID in O(1) time, or return nullptr if it doesn't exist
static Block* findBlock(EditorState& state, int id)
{
    if (id == -1)
        return nullptr;

    auto iterator = state.blocks.find(id);
    return (iterator != state.blocks.end()) ? &iterator->second : nullptr;
}

static const Block* findBlock(const EditorState& state, int id)
{
    if (id == -1)
        return nullptr;

    auto iterator = state.blocks.find(id);
    return (iterator != state.blocks.end()) ? &iterator->second : nullptr;
}

// Case-insensitive substring check for the Template search bar
static bool containsIgnoreCase(const std::string& text, const std::string& query)
{
    if (query.empty())
        return true;

    auto it = std::search(
        text.begin(), text.end(),
        query.begin(), query.end(),
        [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }
    );
    return it != text.end();
}

// Mark generated C++ cache as needing to update; Clears temporary green status text while keeping errors visible!
static void markCodeNeedToUpdate(EditorState& state)
{
    state.codeCache.needToUpdate = true;
    if (!state.buildStatusError)
        state.buildStatusText.clear();
}

// Check if `searchId` is inside `rootId`s chain or children
// Used to stop a block from snapping onto itself or its own children ;D
static bool isInSubtree(const EditorState& state, int rootId, int searchId)
{
    // Loop that runs checks for every Block inside the rootId (if there's any) and the rootId itself
    int loopedId = rootId;
    while (loopedId != -1)
    {
        if (loopedId == searchId) // Don't snap to itself
            return true; // `True` means that block shouldn't snap

        const Block* block = findBlock(state, loopedId);
        if (!block)
            break; // This block don't have any index position yet, so it is not in a subTree and don't have anything inside itself
        // If this block has an index position, then check if it has any children
        if (block->firstChildId != -1 && isInSubtree(state, block->firstChildId, searchId))
            return true; // If this block have any children, then it must be in a subtree

        loopedId = block->nextId; // Proceed checks for the next block below inside the rootId
    }
    return false;
}

// Walk upward through `prevId` and `parentId` to find the top-most floating Block of the stack
static int findRootId(const EditorState& state, int blockId)
{
    int loopedId = blockId;
    while (loopedId != -1)
    {
        const Block* block = findBlock(state, loopedId);
        if (!block)
            break;

        if (block->prevId != -1)
            loopedId = block->prevId;
        else if (block->parentId != -1)
            loopedId = block->parentId;
        else
            return loopedId; // It is not the previous or parent, so this is the root!
    }
    return blockId;
}

// Walk downward through `nextId` to find the lowest Block in the same chain
static int findLowestInChainId(const EditorState& state, int blockId)
{
    int loopedId = blockId;
    while (loopedId != -1)
    {
        const Block* block = findBlock(state, loopedId);
        if (!block || block->nextId == -1)
            return loopedId;
        loopedId = block->nextId;
    }
    return blockId;
}

// Check whether a world coordinate touches a Block's solid body
static bool hitTestBlock(const Block& b, ImVec2 worldPos)
{
    // If this is a regular block, then just check the basic rect hit
    SDL_FPoint pt = { worldPos.x, worldPos.y };
    if (b.kind == BlockKind::Statement || b.kind == BlockKind::Hat)
        return SDL_PointInRectFloat(&pt, &b.rect);

    // If this is a Container, then check hit on the Header, Left Spine and Footer
    SDL_FRect header = { b.rect.x, b.rect.y, b.rect.w, CONTAINER_HEADER_H };
    SDL_FRect spine  = { b.rect.x, b.rect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
    SDL_FRect footer = { b.rect.x, b.rect.y + CONTAINER_HEADER_H + b.innerHeight, b.rect.w, CONTAINER_FOOTER_H };

    return SDL_PointInRectFloat(&pt, &header)
        || SDL_PointInRectFloat(&pt, &spine)
        || SDL_PointInRectFloat(&pt, &footer);
}

// Check Blocks top-to-bottom (back of zOrder first) and return the hit Block ID, or -1 if none!
static int findTopBlockAt(const EditorState& state, ImVec2 worldPos)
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

struct SnapTarget
{
    bool valid = false;
    int targetId = -1;
    bool insideContainer = false; // True = snap inside Container; False = snap underneath it
    float previewX = 0.0f;
    float previewY = 0.0f;
    float previewW = 160.0f;
    float bestDist = 999999.0f; // de beeg numba! :3
};

// Find the closest valid place to snap 'draggedId' (either inside a Container block or below any block
static SnapTarget findSnapTarget(const EditorState& state, int draggedId)
{
    SnapTarget best; // "Best possible snap position"!
    const Block* dragged = findBlock(state, draggedId);
    if (!dragged)
        return best;

    if (dragged->kind == BlockKind::Hat)
        return best; // Entry Hat blocks always start stacks and never snap below/inside other blocks!

    for (int targetId : state.zOrder)
    {
        // Never snap to itself or any block attached inside/below
        if (isInSubtree(state, draggedId, targetId))
            continue;

        const Block* target = findBlock(state, targetId);
        if (!target)
            continue;

        // 1. Check snapping INSIDE a Container
        if (target->kind == BlockKind::Container)
        {
            float snapX = target->rect.x + CONTAINER_SPINE_W;
            float snapY = target->rect.y + CONTAINER_HEADER_H;
            float dx = std::abs(dragged->rect.x - snapX);
            float dy = std::abs(dragged->rect.y - snapY);

            if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
                best = { true, targetId, true, snapX, snapY, std::max(50.0f, target->rect.w - CONTAINER_SPINE_W), dx + dy };
        }

        // 2. Check snapping BELOW any Block
        float snapX = target->rect.x;
        float snapY = target->rect.y + target->rect.h;
        float dx = std::abs(dragged->rect.x - snapX);
        float dy = std::abs(dragged->rect.y - snapY);

        if (dx < 42.0f && dy < 28.0f && (dx + dy) < best.bestDist)
            best = { true, targetId, false, snapX, snapY, target->rect.w, dx + dy };
    }

    return best;
}

static const FieldSpec* getBlockFieldSpec(const EditorState& state, const Block& b, int argIndex)
{
    const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, b.templateId);
    if (tmplt && argIndex >= 0 && argIndex < int(tmplt->fields.size()))
        return &tmplt->fields[argIndex];
    return nullptr;
}

// Measure local X positions of fixed code parts & editable pills at unscaled 1.0x size
static void measureBlockParts(const EditorState& state, Block& b, ImFont* blockFont)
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

// Collect unique variable names declared by any block currently on the canvas
static std::vector<std::string> collectDeclaredVariables(const EditorState& state)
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

// Draws bold text cleanly without needing an extra .ttf file :3
static void drawBoldText(ImDrawList* drawList, ImFont* font, float fontSize, ImVec2 pos, ImU32 color, const std::string& text)
{
    if (!font || text.empty())
        return;
    const char* begin = text.c_str();
    const char* end   = begin + text.size();
    drawList->AddText(font, fontSize, pos, color, begin, end);
    drawList->AddText(font, fontSize, ImVec2(pos.x + 0.7f, pos.y), color, begin, end);
}

static SdfDrawCallbackData makeCallbackData(EditorState& state)
{
    SdfDrawCallbackData cbData;
    cbData.renderer    = &state.canvasRenderer;
    cbData.displayPos  = ImGui::GetMainViewport()->Pos;
    cbData.displaySize = ImGui::GetIO().DisplaySize;
    cbData.fbScale     = ImGui::GetIO().DisplayFramebufferScale;
    cbData.fbHeight    = int(cbData.displaySize.y * cbData.fbScale.y);
    cbData.timeSeconds = float(ImGui::GetTime());
    return cbData;
}

#pragma endregion

#pragma region Code Generation & Compiler Integration

// Returns IDs of all root "On launch" Hat blocks sorted top-to-bottom
static std::vector<int> getSortedEntryIds(const EditorState& state)
{
    std::vector<int> entryIds;
    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (block && block->isEntry && block->prevId == -1 && block->parentId == -1)
            entryIds.push_back(id);
    }

    std::sort(entryIds.begin(), entryIds.end(), [&](int idA, int idB) {
        const Block* a = findBlock(state, idA);
        const Block* b = findBlock(state, idB);
        return (a ? a->rect.y : 0.0f) < (b ? b->rect.y : 0.0f);
        });
    return entryIds;
}

// Recursively walk a Block chain and push indented C++ lines + matching Block IDs
static void collectCodeLines(const EditorState& state, int startId, int indent, std::vector<std::string>& outLines, std::vector<int>& outIds)
{
    std::string pad(indent * 2, ' ');
    int loopedId = startId;

    while (loopedId != -1)
    {
        const Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        if (!b->emitsCode)
        {
            loopedId = b->nextId;
            continue;
        }

        if (b->kind == BlockKind::Container)
        {
            outLines.push_back(pad + b->label + " {");
            outIds.push_back(b->id);

            if (b->firstChildId != -1)
                collectCodeLines(state, b->firstChildId, indent + 1, outLines, outIds);

            outLines.push_back(pad + "}");
            outIds.push_back(b->id);
        }
        else
        {
            outLines.push_back(pad + b->label);
            outIds.push_back(b->id);
        }

        loopedId = b->nextId;
    }
}

// Collect unique pack IDs used by all Blocks currently on the canvas
static void collectPacksInSubtree(const EditorState& state, int startId, std::vector<std::string>& outUsed)
{
    int loopedId = startId;
    while (loopedId != -1)
    {
        const Block* b = findBlock(state, loopedId);
        if (!b) break;

        if (b->emitsCode && !b->packId.empty() &&
            std::find(outUsed.begin(), outUsed.end(), b->packId) == outUsed.end())
        {
            outUsed.push_back(b->packId);
        }
        if (b->firstChildId != -1)
            collectPacksInSubtree(state, b->firstChildId, outUsed);

        loopedId = b->nextId;
    }
}

static std::vector<std::string> collectUsedPackIds(const EditorState& state)
{
    std::vector<std::string> used;
    for (int entryId : getSortedEntryIds(state))
        collectPacksInSubtree(state, entryId, used);
    return used;
}

// Rebuild `state.codeCache` only when blocks chaned (`needToUpdate = true`), keeping Code Pane & Compiler 1:1!
static void rebuildCodeCacheIfNeeded(EditorState& state)
{
    if (!state.codeCache.needToUpdate)
        return;

    state.codeCache.displayLines.clear();
    state.codeCache.lineBlockIds.clear();

    auto pushBoilerplate = [&](const std::string& line) {
        state.codeCache.displayLines.push_back(line);
        state.codeCache.lineBlockIds.push_back(-1);
    };

    // Gather #includes dynamically from whichever library packs are used on canvas!
    std::vector<std::string> usedPackIds = collectUsedPackIds(state);
    PackBuildRequirements requirements = gatherPackBuildRequirements(state.packs, usedPackIds);

    for (const std::string& inc : requirements.includes)
        pushBoilerplate("#include " + inc);
    if (!requirements.includes.empty())
        pushBoilerplate("");

    pushBoilerplate("int main() {");

    std::vector<int> rootIds = getSortedEntryIds(state);
    for (int rootId : rootIds)
        collectCodeLines(state, rootId, 1, state.codeCache.displayLines, state.codeCache.lineBlockIds);
        
    pushBoilerplate("  return 0;");
    pushBoilerplate("}");

    state.codeCache.fullSource.clear();
    for (const std::string& line : state.codeCache.displayLines)
    {
        state.codeCache.fullSource += line;
        state.codeCache.fullSource.push_back('\n');
    }

    if (state.codeEditorInitialized)
    {
        state.codeEditor.SetText(state.codeCache.fullSource);
        state.codeEditor.ClearMarkers();
    }

    state.codeCache.needToUpdate = false;
}

// Parse GCC error lines ("main.cpp:<line>:<col>: error: <msg>") & light up red markers in the C++ editor
static void applyCompilerErrorMarkers(EditorState& state, const std::string& fullLog)
{
    if (!state.codeEditorInitialized)
        return;

    state.codeEditor.ClearMarkers();

    std::istringstream stream(fullLog);
    std::string line;
    while (std::getline(stream, line))
    {
        size_t pos = line.find("main.cpp:");
        if (pos == std::string::npos)
            continue;

        size_t lineStart = pos + 9;
        size_t colonAfterLine = line.find(':', lineStart);
        if (colonAfterLine == std::string::npos)
            continue;

        int lineNum = 0;
        try { lineNum = std::stoi(line.substr(lineStart, colonAfterLine - lineStart)); }
        catch (...) { continue; }

        if (lineNum <= 0)
            continue;

        bool isError = (line.find("error:") != std::string::npos || line.find("fatal error:") != std::string::npos);
        bool isWarn  = (line.find("warning:") != std::string::npos);
        if (!isError && !isWarn)
            continue;

        ImU32 badgeCol = isError ? hexU32(0xFF0000)       : hexU32(0xFFFF00);
        ImU32 lineBg   = isError ? hexU32(0xFF0000, 0x80) : hexU32(0xFFFF00, 0x40);

        size_t msgPos = line.find(isError ? "error:" : "warning:");
        std::string msg = (msgPos != std::string::npos) ? line.substr(msgPos) : line;
        state.codeEditor.AddMarker(lineNum, badgeCol, lineBg, msg, msg);
    }
}

// Compile the current Block tree into 'Your Project/Game.exe' using pack requirements and launch it!
static void triggerBuildAndRun(EditorState& state)
{
    std::vector<std::string> usedPackIds = collectUsedPackIds(state);
    PackBuildRequirements requirements = gatherPackBuildRequirements(state.packs, usedPackIds);

    ToolchainStatus status = checkToolchainStatus();
    bool missingCompiler = !status.hasCompiler;
    bool missingRaylib = requirements.needsRaylib && !status.hasRayLib;

    if (missingCompiler || missingRaylib)
    {
        if (!state.setupDownload.mutex)
            state.setupDownload.mutex = SDL_CreateMutex();

        SDL_LockMutex(state.setupDownload.mutex);
        state.setupDownload.needCompiler = missingCompiler;
        state.setupDownload.needRaylib = missingRaylib;
        state.setupDownload.folderExists = status.folderExists;
        state.setupDownload.errorMessage.clear();
        state.setupDownload.finishedSuccess = false;
        state.setupDownload.mode = SetupPlaqueMode::ConfirmDownload;
        SDL_UnlockMutex(state.setupDownload.mutex);
        return;
    }

    rebuildCodeCacheIfNeeded(state);

    BuildConfig config;
    config.cppSource 		 = state.codeCache.fullSource;
    config.linkFlags 		 = requirements.linkFlagsWindows;
    config.needsRaylib 		 = requirements.needsRaylib;
    config.writeWindowHelper = requirements.writeWindowHelper;
    config.windowedApp 		 = requirements.windowedApp;

    BuildResult result = buildAndRunCpp(config, state.runningGameProcess);
    state.buildStatusText = result.statusText;
    state.buildStatusError = !result.success;
    state.buildStatusTimestamp = SDL_GetTicks();

    if (result.success)
        state.codeEditor.ClearMarkers();
    else
        applyCompilerErrorMarkers(state, result.fullLog);
}

#pragma endregion

#pragma region Block Actions

static void startEditingArgument(EditorState& state, int blockId, int argumentIndex, ImVec2 pillMin, ImVec2 pillMax)
{
    ImGui::ClearActiveID();
    state.editingBlockId        = blockId;
    state.editingArgumentIndex  = argumentIndex;
    state.editingJustStarted    = true;

    state.fieldPopup                      = FieldPopupState{};
    state.fieldPopup.justOpened           = true;
    state.fieldPopup.anchorMin            = pillMin;
    state.fieldPopup.anchorMax            = pillMax;
    state.fieldPopup.pillClickedThisFrame = true;
}

static void stopEditingArgument(EditorState& state)
{
    if (state.editingBlockId != -1)
        ImGui::ClearActiveID();
    state.editingBlockId            = -1;
    state.editingArgumentIndex      = -1;
    state.editingJustStarted        = false;
    state.fieldPopup.windowHovered  = false;
}

// Update `parentId` for a block and every block snapped below it in the same chain
static void setParentForChain(EditorState& state, int startId, int newParentId)
{
    int loopedId = startId;
    while (loopedId != -1)
    {
        Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        b->parentId = newParentId;
        loopedId = b->nextId;
    }
}

// Unsnap `blockId` and everything attached to it from the block above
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

// Remove 'blockId' from its stack while connecting 'above' <-> 'below' so the stack stays whole :D
static void removeBlockAndSpliceItsStack(EditorState& state, int blockId, bool keepInnerChildren)
{
    Block* b = findBlock(state, blockId);
    if (!b)
        return;

    int prevId   = b->prevId;
    int parentId = b->parentId;
    int nextId   = b->nextId;
    int childId  = b->firstChildId;

    // When Backspace is pressed on a Container with blocks inside it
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
        // Connect `next` block (below) directly to `prev` block (above)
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

// Cut all links related to `blockId` so deleting it doesn't leave any leftover IDs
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

// Collect all IDs in a stack in draw order (parent before children, then next)
static void collectStackIds(const EditorState& state, int startId, std::vector<int>& outIds)
{
    int loopedId = startId;
    while (loopedId != -1)
    {
        outIds.push_back(loopedId);
        const Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        if (b->firstChildId != -1)
            collectStackIds(state, b->firstChildId, outIds);

        loopedId = b->nextId;
    }
}

// Move an entire connected stack to the back of `state.zOrder` so it draws on top
// (also ensures that children always draw in front of their Container parent :]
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

// Recursively position a vertical chain starting at (x, y) and return its total pixel height
static float layoutChain(EditorState& state, int startId, float x, float y)
{
    float totalH = 0.0f;
    int loopedId = startId;

    while (loopedId != -1)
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
                innerH = layoutChain(
                    state, 
                    b->firstChildId, 
                    x + CONTAINER_SPINE_W, 
                    y + totalH + CONTAINER_HEADER_H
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

// Re-calculate positions & heights for every connected stack on the canvas!
void layoutAllBlocks(EditorState& state)
{
    for (int id : state.zOrder)
    {
        Block* b = findBlock(state, id);
        if (b && b->prevId == -1 && b->parentId == -1)
            layoutChain(state, b->id, b->rect.x, b->rect.y);
    }
}

// ===================================================================
// Spawn Blocks function!
// ===================================================================
int spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y)
{
    int id = state.nextId++;
    Block& b = state.blocks[id]; // Constructed in-place inside the map :>

    b.id 		 = id;
    b.templateId = tmplt.id;
    b.packId     = tmplt.packId;
    b.color 	 = tmplt.color;
    b.codeFormat = tmplt.codeFormat;
    b.arguments  = tmplt.defaultArguments;
    b.label 	 = buildBlockCode(tmplt.codeFormat, tmplt.defaultArguments);
    b.info 		 = tmplt.info;
    b.docUrl 	 = tmplt.docUrl;
    b.kind 		 = tmplt.kind;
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

// Spawn a template block in the middle of the visibe canvas (on double-click only)
static void spawnTemplateInCenter(EditorState& state, const BlockTemplate& tmplt)
{
    ImVec2 centerScreen(
        state.canvasOrigin.x + state.canvasSize.x * 0.5f,
        state.canvasOrigin.y + state.canvasSize.y * 0.5f
    );
    ImVec2 worldCenter = screenToWorld(centerScreen, state);

    int newId = spawnBlock(state, tmplt, worldCenter.x - 100.0f, worldCenter.y - (BLOCK_HEIGHT * 0.5f));
    layoutAllBlocks(state);
    bringStackToFront(state, newId);

    for (auto& [id, b] : state.blocks)
        b.selected = (id == newId);

    state.selectedIdLast = newId;
    state.hoveredId = newId;
    state.syncCodeScrollToBlockId = newId;
}

// Delete the selected Block(s) without breaking the surrounding stack :>
// If deleteContainedChildren == false (Backspace): deletes only the selected block
// If deleteContainedChildren == true (Delete): deletes the block and everythinh inside its {...}
static void deleteSelectedBlocks(EditorState& state, bool deleteContainedChildren)
{
    std::vector<int> selectedIds;
    for (int id : state.zOrder)
    {
        if (const Block* b = findBlock(state, id); b && b->selected)
            selectedIds.push_back(id);
    }

    if (selectedIds.empty())
        return;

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
            stopEditingArgument(state);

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

// Deletes `rootId` and all blocks attached below/inside it
static void deleteStackById(EditorState& state, int rootId)
{
    std::vector<int> toDeleteIds;
    collectStackIds(state, rootId, toDeleteIds);

    for (int id : toDeleteIds)
    {
        if (id == state.editingBlockId)
            stopEditingArgument(state);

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

// Pop clicked Block(s) to front and start dragging (singleBlockOnly == true extracts just 1 Block!)
static void beginDraggingBlock(EditorState& state, int clickedId, ImVec2 worldClickPos, bool singleBlockOnly)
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

// Snap the dragged Block (and its attached stack, if there's any) into the best nearby target!
static void snapDraggedBlock(EditorState& state)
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
    else // Snap underneath target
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

#pragma region Theme & Setup

void applyCuteeTheme(float dpiScale)
{
    ImGuiStyle& style = ImGui::GetStyle();
    ImGui::StyleColorsDark();

    // Sharp clean box geometry for IDE panels, tabs, and inputs!
    style.WindowRounding    = 0.0f;
    style.ChildRounding     = 0.0f;
    style.FrameRounding     = 0.0f;
    style.TabRounding       = 0.0f;
    style.PopupRounding     = 6.0f;
    style.ScrollbarRounding = 4.0f;
    style.GrabRounding      = 4.0f;

    style.WindowPadding     = ImVec2(8.0f, 8.0f);
    style.FramePadding      = ImVec2(10.0f, 5.0f);
    style.ItemSpacing       = ImVec2(8.0f, 6.0f);
    style.WindowBorderSize  = 1.0f;
    style.FrameBorderSize   = 0.0f;

    // Pure saturated HEX colors :D
    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg]              = hexVec4(0x000040);
    c[ImGuiCol_ChildBg]               = hexVec4(0x000040);
    c[ImGuiCol_PopupBg]               = hexVec4(0x000040, 0.98f);
    c[ImGuiCol_Border]                = hexVec4(0x002060);
    c[ImGuiCol_FrameBg]               = hexVec4(0x002060);
    c[ImGuiCol_FrameBgHovered]        = hexVec4(0x004080);
    c[ImGuiCol_FrameBgActive]         = hexVec4(0x0060D0);
    c[ImGuiCol_TitleBg]               = hexVec4(0x000040);
    c[ImGuiCol_TitleBgActive]         = hexVec4(0x002060);
    c[ImGuiCol_Header]                = hexVec4(0x002060);
    c[ImGuiCol_HeaderHovered]         = hexVec4(0x004080);
    c[ImGuiCol_HeaderActive]          = hexVec4(0x0080FF);
    c[ImGuiCol_Tab]                   = hexVec4(0x000040);
    c[ImGuiCol_TabHovered]            = hexVec4(0x004080);
    c[ImGuiCol_TabSelected]           = hexVec4(0x002060);
    c[ImGuiCol_TabSelectedOverline]   = hexVec4(0x000000, 0.0f); // Remove focus line
    c[ImGuiCol_TabDimmed]             = hexVec4(0x000040);
    c[ImGuiCol_TabDimmedSelected]     = hexVec4(0x000040);
    c[ImGuiCol_Button]                = hexVec4(0x002060);
    c[ImGuiCol_ButtonHovered]         = hexVec4(0x004080);
    c[ImGuiCol_ButtonActive]          = hexVec4(0x0080FF);
    c[ImGuiCol_ScrollbarBg]           = hexVec4(0x000040);
    c[ImGuiCol_ScrollbarGrab]         = hexVec4(0x002060);
    c[ImGuiCol_ScrollbarGrabHovered]  = hexVec4(0x004080);
    c[ImGuiCol_ScrollbarGrabActive]   = hexVec4(0x004080);
    c[ImGuiCol_DockingPreview]        = hexVec4(0x00FFFF, 0.50f);
    c[ImGuiCol_DockingEmptyBg]        = hexVec4(0x000040);
    c[ImGuiCol_Separator]             = hexVec4(0x002060);
    c[ImGuiCol_SeparatorHovered]      = hexVec4(0x00FFFF);
    c[ImGuiCol_SeparatorActive]       = hexVec4(0xFF00FF);
    c[ImGuiCol_PlotHistogram]         = hexVec4(0x00FF80);
    c[ImGuiCol_Text]                  = hexVec4(0xFFFFBF);
    c[ImGuiCol_TextDisabled]          = hexVec4(0x80A0FF);

    style.ScaleAllSizes(dpiScale);
    style.FontScaleDpi = dpiScale;
}

void initCodeEditor(EditorState& state)
{
    if (state.codeEditorInitialized)
        return;

    state.codeEditor.SetLanguage(TextEditor::LookupLanguage("C++"));

    TextEditor::Palette pal = TextEditor::GetDarkPalette();
    auto setCol = [&](TextEditor::Color slot, Uint32 rgb, Uint8 alpha = 0xFF) {
        pal[static_cast<size_t>(slot)] = hexU32(rgb, alpha);
    };

    setCol(TextEditor::Color::text,                       0xFFFFBF);
    setCol(TextEditor::Color::keyword,                    0xFFFF00);
    setCol(TextEditor::Color::declaration,                0xFFFF00);
    setCol(TextEditor::Color::number,                     0xFF00FF);
    setCol(TextEditor::Color::string,                     0xFFFF80);
    setCol(TextEditor::Color::punctuation,                0xFF00FF);
    setCol(TextEditor::Color::preprocessor,               0x0080FF);
    setCol(TextEditor::Color::identifier,                 0x00FF80);
    setCol(TextEditor::Color::qualifiedSeparator,         0xFF00FF);
    setCol(TextEditor::Color::comment,                    0xFFFFFA);
    setCol(TextEditor::Color::background,                 0x000040);
    setCol(TextEditor::Color::cursor,                     0xFFFF00);
    setCol(TextEditor::Color::selection,                  0x2050D0, 0x80); // ~50% alpha
    setCol(TextEditor::Color::whitespace,                 0x4060A0, 0x80);
    setCol(TextEditor::Color::matchingBracketBackground,  0x002060);
    setCol(TextEditor::Color::matchingBracketActive,      0x0080C0);
    setCol(TextEditor::Color::matchingBracketLevel1,      0xFF00FF);
    setCol(TextEditor::Color::matchingBracketLevel2,      0xFF00FF);
    setCol(TextEditor::Color::matchingBracketLevel3,      0xFF00FF);
    setCol(TextEditor::Color::matchingBracketError,       0xFF0000);
    setCol(TextEditor::Color::lineNumber,                 0x6040A0);
    setCol(TextEditor::Color::currentLineNumber,          0xBABDD9);
    setCol(TextEditor::Color::currentLineHighlight,       0x002060, 0x80); // ~50% alpha
    setCol(TextEditor::Color::currentLineHighlightBorder, 0x0A1F56, 0xA6); // ~65% alpha

    state.codeEditor.SetPalette(pal);
    state.codeEditor.SetReadOnlyEnabled(true); // Unlocked for Bidirectional Editing
    state.codeEditor.SetShowSpacesEnabled(false);
    state.codeEditor.SetShowTabsEnabled(false);
    state.codeEditorInitialized = true;

    state.codeCache.needToUpdate = true;
    rebuildCodeCacheIfNeeded(state);
}

#pragma endregion

#pragma region Canvas Rendering & Input

// Submit one GPU SDF block draw command + draw its crisp text & pill boxes right on top
static void drawSdfBlockAndOverlay(ImDrawList* drawList, EditorState& state, Block& b, bool isDragged)
{
    float ez = effectiveZoom(state);
    ImVec2 screenPos = worldToScreen(b.rect.x, b.rect.y, state);
    float w = b.rect.w * ez;
    float h = b.rect.h * ez;

    SdfDrawCallbackData cbData = makeCallbackData(state);
    SdfBlockDrawItem& it = cbData.item;
    it.bodyRect 	= ImVec4(screenPos.x, screenPos.y, screenPos.x + w, screenPos.y + h);
    it.color 		= ImVec4(b.color.r / 255.0f, b.color.g / 255.0f, b.color.b / 255.0f, b.color.a / 255.0f);
    it.blockKind    = (b.kind == BlockKind::Hat) ? 2 : ((b.kind == BlockKind::Container) ? 1 : 0);
    it.cornerRadius = BLOCK_CORNER_RADIUS * ez;
    it.filletRadius = 5.0f * ez;
    it.zoom 		= ez;
    it.selected 	= b.selected;
    it.hovered 		= (state.hoveredId == b.id) || isDragged;
    it.dragged 		= isDragged;

    if (b.kind == BlockKind::Container)
    {
        float headerH = CONTAINER_HEADER_H * ez;
        float spineW  = CONTAINER_SPINE_W  * ez;
        float innerH  = b.innerHeight      * ez;
        float footerH = CONTAINER_FOOTER_H * ez;

        it.headerRect = ImVec4(screenPos.x, screenPos.y, screenPos.x + w, screenPos.y + headerH);
        it.spineRect  = ImVec4(screenPos.x, screenPos.y + headerH, screenPos.x + spineW, screenPos.y + headerH + innerH);
        it.footerRect = ImVec4(screenPos.x, screenPos.y + headerH + innerH, screenPos.x + w, screenPos.y + headerH + innerH + footerH);
    }

    state.frameDrawCallbacks.push_back(cbData);
    drawList->AddCallback(BlockCanvasRenderer::renderCallback, &state.frameDrawCallbacks.back());
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

    // Draw crisp zoomed text & dark translucent pill rectangles right on top of the SDF block
    float fontSize = std::max(6.0f, 16.0f * ez);
    float headerH = getBlockHeaderHeight(b.kind) * ez;
    float textH = state.blockFont ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "Ay").y : fontSize;
    float textY = screenPos.y + (headerH - textH) * 0.5f + ((b.kind == BlockKind::Hat) ? 4.0f * ez : 0.0f);

    for (int i = 0; i < int(b.staticParts.size()); i++)
    {
        if (!b.staticParts[i].empty())
            drawBoldText(drawList, state.blockFont, fontSize, ImVec2(screenPos.x + b.staticLocalX[i] * ez, textY),
                         hexU32(0xFFFFFF), b.staticParts[i]);
    }

    for (int i = 0; i < int(b.argumentLocalRects.size()); i++)
    {
        const SDL_FRect& localPill = b.argumentLocalRects[i];
        ImVec2 pillMin(screenPos.x + localPill.x * ez, screenPos.y + localPill.y * ez);
        ImVec2 pillMax(pillMin.x + localPill.w * ez, pillMin.y + localPill.h * ez);
        float pillW = pillMax.x - pillMin.x;
        float pillH = pillMax.y - pillMin.y;

        const FieldSpec* field = getBlockFieldSpec(state, b, i);
        FieldKind kind = field ? field->kind : FieldKind::Text;
        bool isRoundPill = (kind == FieldKind::Number || kind == FieldKind::Variable);
        bool isDropdown = (kind == FieldKind::Dropdown);
        float pillRound = isRoundPill ? (pillH * 0.5f) : (4.0f * ez);

        bool isEditingThis = (state.editingBlockId == b.id && state.editingArgumentIndex == i);
        bool showTextInputBox = isEditingThis && (!isDropdown || state.fieldPopup.forceKeyboard);
        if (!showTextInputBox)
        {
            drawList->AddRectFilled(pillMin, pillMax, hexU32(0x000040), pillRound);
            if (isEditingThis)
                drawList->AddRect(pillMin, pillMax, hexU32(0x00FFFF), pillRound, 0, 1.5f * ez);

            float leftPad = 7.0f * ez;
            float rightPad = isDropdown ? (16.0f * ez) : (7.0f * ez);

            // Color swatch dot on Color Dropdowns :3
            if (isDropdown && field)
            {
                for (const DropdownOption& opt : field->options)
                {
                    if (opt.value == b.arguments[i] && opt.hasSwatch)
                    {
                        float dotR = 5.5f * ez;
                        ImVec2 dotC(pillMin.x + 11.0f * ez, pillMin.y + pillH * 0.5f);
                        drawList->AddCircleFilled(dotC, dotR, IM_COL32(opt.swatch.r, opt.swatch.g, opt.swatch.b, opt.swatch.a));
                        drawList->AddCircle(dotC, dotR, hexU32(0xFFFFBF), 0, 1.0f);
                        leftPad += 14.0f * ez;
                        break;
                    }
                }
            }

            const std::string& arg = b.arguments[i];
            float argW = (state.blockFont && !arg.empty())
                ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, arg.c_str(), arg.c_str() + arg.size()).x + 0.7f
                : 0.0f;
            float innerW = std::max(1.0f, pillW - leftPad - rightPad);
            float pillTextX = pillMin.x + leftPad + std::max(0.0f, (innerW - argW) * 0.5f);
            float pillTextY = pillMin.y + (pillH - textH) * 0.5f;
            drawBoldText(drawList, state.blockFont, fontSize, ImVec2(pillTextX, pillTextY), hexU32(0xFFFFFF), arg);

            // Downward dropdown triangle arrow
            if (isDropdown)
            {
                float ax = pillMax.x - 10.0f * ez;
                float ay = pillMin.y + pillH * 0.5f;
                float sz = 4.2f * ez;
                drawList->AddTriangleFilled(
                    ImVec2(ax - sz, ay - sz * 0.45f),
                    ImVec2(ax + sz, ay - sz * 0.45f),
                    ImVec2(ax, ay + sz * 0.65f),
                    hexU32(0x00FFFF)
                );
            }
        }
    }
}

static void drawGlowingSnapBar(ImDrawList* drawList, EditorState& state, const SnapTarget& snap)
{
    float ez = effectiveZoom(state);
    ImVec2 p = worldToScreen(snap.previewX, snap.previewY, state);
    float w = snap.previewW * ez;

    SdfDrawCallbackData cbData = makeCallbackData(state);
    cbData.item.bodyRect = ImVec4(p.x, p.y, p.x + w, p.y);
    cbData.item.zoom = ez;
    cbData.item.isSnapBar = true;

    state.frameDrawCallbacks.push_back(cbData);
    drawList->AddCallback(BlockCanvasRenderer::renderCallback, &state.frameDrawCallbacks.back());
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

static void drawCanvasDotGrid(ImDrawList* drawList, const EditorState& state)
{
    float ez       = effectiveZoom(state);
    float gridStep = 28.0f * ez;
    if (gridStep < 10.0f)
        return;

    float offsetX = std::fmod(-state.camX * ez, gridStep);
    float offsetY = std::fmod(-state.camY * ez, gridStep);
    if (offsetX < 0.0f) offsetX += gridStep;
    if (offsetY < 0.0f) offsetY += gridStep;

    float dotRadius = std::clamp(1.3f * ez, 0.9f, 2.2f);
    for (float y = offsetY; y < state.canvasSize.y; y += gridStep)
    {
        for (float x = offsetX; x < state.canvasSize.x; x += gridStep)
            drawList->AddCircleFilled(ImVec2(state.canvasOrigin.x + x, state.canvasOrigin.y + y), dotRadius, hexU32(0x002060, 0xAA));
    }
}

static void handleCanvasInteractions(EditorState& state)
{
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 mousePos = io.MousePos;
    ImVec2 worldMouse = screenToWorld(mousePos, state);
    bool canvasHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

    // Update hover highlight when mouse is over Canvas
    state.hoveredId = -1;
    if (canvasHovered && state.draggedId == -1)
        state.hoveredId = findTopBlockAt(state, worldMouse);

    // Mouse wheel zoom centered smoothly on mouse cursor
    if (canvasHovered && std::abs(io.MouseWheel) > 0.001f)
    {
        ImVec2 worldBefore = screenToWorld(mousePos, state);
        state.zoom = std::clamp(state.zoom + io.MouseWheel * 0.1f, 0.35f, 2.5f);
        float ez = effectiveZoom(state);
        state.camX = worldBefore.x - (mousePos.x - state.canvasOrigin.x) / ez;
        state.camY = worldBefore.y - (mousePos.y - state.canvasOrigin.y) / ez;
    }

    // Middle-mouse || Space + Left-Mouse panning
    if (canvasHovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ||
                         (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsKeyDown(ImGuiKey_Space))))
    {
        stopEditingArgument(state);
        state.panning = true;
    }
    if (state.panning)
    {
        float ez = effectiveZoom(state);
        state.camX -= io.MouseDelta.x / ez;
        state.camY -= io.MouseDelta.y / ez;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            state.panning = false;
    }

    // Start dragging a new block out of the Left Template Sidebar when mouse moves >= 5px
    if (state.pendingTemplateIndex != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(mousePos.x - state.pressMousePos.x, mousePos.y - state.pressMousePos.y);
        if (dist >= 5.0f && state.pendingTemplateIndex < int(state.blockTemplates.size()))
        {
            const BlockTemplate& tmplt = state.blockTemplates[state.pendingTemplateIndex];
            state.pendingTemplateIndex = -1;

            int newId = spawnBlock(state, tmplt, worldMouse.x - 60.0f, worldMouse.y - (BLOCK_HEIGHT * 0.5f));
            if (Block* nb = findBlock(state, newId))
                measureBlockParts(state, *nb, state.blockFont);
            layoutAllBlocks(state);
            bringStackToFront(state, newId);

            for (auto& [id, b] : state.blocks)
                b.selected = (id == newId);

            state.grabOffset = { 60.0f, BLOCK_HEIGHT * 0.5f };
            state.draggedId = newId;
            state.hoveredId = newId;
            state.selectedIdLast = newId;
            state.syncCodeScrollToBlockId = newId;
        }
    }

    // Left click inside Canvas (when not panning & not editing a pill unless clicking elsewhere)
    if (canvasHovered && !state.panning && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        ImGui::SetWindowFocus();
        stopEditingArgument(state);

        if (!io.KeyShift)
        {
            state.selectedIdLast = -1;
            for (auto& [id, b] : state.blocks)
                b.selected = false;
        }

        int hitId = findTopBlockAt(state, worldMouse);
        if (Block* hitBlock = findBlock(state, hitId))
        {
            // Alt+Click opens documentation URL in browser!
            if (io.KeyAlt && !hitBlock->docUrl.empty())
            {
                SDL_OpenURL(hitBlock->docUrl.c_str());
            }
            else
            {
                // Check if user clicked inside an editable argument pill
                bool clickedPill = false;
                SDL_FPoint localClick = { worldMouse.x - hitBlock->rect.x, worldMouse.y - hitBlock->rect.y };
                for (int i = 0; i < int(hitBlock->argumentLocalRects.size()); i++)
                {
                    if (SDL_PointInRectFloat(&localClick, &hitBlock->argumentLocalRects[i]))
                    {
                        float ez = effectiveZoom(state);
                        ImVec2 blockScreen = worldToScreen(hitBlock->rect.x, hitBlock->rect.y, state);
                        const SDL_FRect& lp = hitBlock->argumentLocalRects[i];
                        ImVec2 pillMin(blockScreen.x + lp.x * ez, blockScreen.y + lp.y * ez);
                        ImVec2 pillMax(pillMin.x + lp.w * ez, pillMin.y + lp.h * ez);
                        startEditingArgument(state, hitId, i, pillMin, pillMax);
                        hitBlock->selected = true;
                        state.selectedIdLast = hitId;
                        state.syncCodeScrollToBlockId = hitId;
                        clickedPill = true;
                        break;
                    }
                }

                if (!clickedPill)
                {
                    hitBlock->selected = true;
                    state.selectedIdLast = hitId;
                    state.grabOffset = { worldMouse.x - hitBlock->rect.x, worldMouse.y - hitBlock->rect.y };
                    state.pendingDragId = hitId;
                    state.pendingDragSingle = (io.MouseClickedCount[0] >= 2);
                    state.pressMousePos = mousePos;
                    state.syncCodeScrollToBlockId = hitId;
                }
            }
        }
    }

    // Start dragging a canvas block once mouse moves >= 5px (double-click-hold extracts 1 single block)
    if (state.pendingDragId != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(mousePos.x - state.pressMousePos.x, mousePos.y - state.pressMousePos.y);
        if (dist >= 5.0f)
        {
            int pendingId = state.pendingDragId;
            if (Block* pending = findBlock(state, pendingId))
            {
                ImVec2 startWorld(pending->rect.x + state.grabOffset.x, pending->rect.y + state.grabOffset.y);
                beginDraggingBlock(state, pendingId, startWorld, state.pendingDragSingle);
            }
            state.pendingDragId = -1;
            state.pendingDragSingle = false;
        }
    }

    // Move currently dragged block & track whether mouse is over the left Delete Zone
    state.draggingOverDeleteZone = false;
    if (Block* dragged = findBlock(state, state.draggedId))
    {
        dragged->rect.x = worldMouse.x - state.grabOffset.x;
        dragged->rect.y = worldMouse.y - state.grabOffset.y;
        layoutAllBlocks(state);
        markCodeNeedToUpdate(state);

        state.draggingOverDeleteZone =
            (mousePos.x >= state.templatePaneRect.x && mousePos.x <= state.templatePaneRect.z &&
                mousePos.y >= state.templatePaneRect.y && mousePos.y <= state.templatePaneRect.w);
    }

    // Left Mouse UP: finish drag (snap or drop-to-delete)
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        state.pendingDragId = -1;
        state.pendingDragSingle = false;
        state.pendingTemplateIndex = -1;

        if (state.draggedId != -1)
        {
            if (state.draggingOverDeleteZone)
                deleteStackById(state, state.draggedId);
            else
                snapDraggedBlock(state);

            state.draggedId = -1;
            state.draggingOverDeleteZone = false;
        }
    }

    // Keyboard shortcuts on Cavas (only when not typing in search box, pill, or code editor!)
    if (!io.WantTextInput && state.editingBlockId == -1)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
            deleteSelectedBlocks(state, false);
        else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
            deleteSelectedBlocks(state, true);

        const char* spawnTemplateId = nullptr;
        if (ImGui::IsKeyPressed(ImGuiKey_1, false))      spawnTemplateId = "cpp.var_int";
        else if (ImGui::IsKeyPressed(ImGuiKey_2, false)) spawnTemplateId = "cpp.assign";
        else if (ImGui::IsKeyPressed(ImGuiKey_3, false)) spawnTemplateId = "cpp.add_assign";

        if (spawnTemplateId)
        {
            if (const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, spawnTemplateId))
            {
                spawnBlock(state, *tmplt, worldMouse.x, worldMouse.y);
                layoutAllBlocks(state);
            }
        }
    }
}

#pragma endregion

#pragma region UI Panels

// Centered full-width pane Title Bar
static void drawPaneHeader(const char* title, bool focused)
{
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float w = ImGui::GetWindowWidth();
    float h = ImGui::GetFrameHeight() + 6.0f;

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::InvisibleButton("##PaneHeader", ImVec2(w, h));
    ImGui::PopStyleVar();

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
        ImGui::SetWindowFocus();

    ImVec2 pMin = ImGui::GetItemRectMin();
    ImVec2 pMax = ImGui::GetItemRectMax();
    ImU32 bgCol = focused ? hexU32(0x002060) : hexU32(0x000040);
    ImU32 sepCol = hexU32(0x002060);

    drawList->AddRectFilled(pMin, pMax, bgCol);
    drawList->AddLine(ImVec2(pMin.x, pMin.y + 0.5f), ImVec2(pMax.x, pMin.y + 0.5f), sepCol, 1.0f);
    drawList->AddLine(ImVec2(pMin.x, pMax.y - 0.5f), ImVec2(pMax.x, pMax.y - 0.5f), sepCol, 1.0f);

    ImVec2 textSz = ImGui::CalcTextSize(title);
    ImVec2 textPos(pMin.x + (w - textSz.x) * 0.5f, pMin.y + (h - textSz.y) * 0.5f);
    drawList->AddText(textPos, hexU32(0xFFFFBF), title);
}

static float getToolbarHeight()
{
    return ImGui::GetFrameHeight() + 14.0f;
}

static void drawTopToolbar(EditorState& state)
{
    ImGuiStyle& style = ImGui::GetStyle();
    float toolbarH = getToolbarHeight();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, hexVec4(0x000040));
    ImGui::BeginChild("##TopToolbar", ImVec2(0.0f, toolbarH), false, ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPos(ImVec2(12.0f, 7.0f));

    // Cute Badge :3
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(hexVec4(0xFF00FF), "CuteeBlocks!");
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled(" | %zu packs | %zu blocks", state.packs.size(), state.blocks.size());

    // Auto-size buttons directly from text width
    float padX = style.FramePadding.x * 2.0f;
    float btnH = ImGui::GetFrameHeight();
    float zoomW = ImGui::CalcTextSize("250%").x;
    float resetViewW = ImGui::CalcTextSize("Reset View").x + padX;
    float resetLayoutW = ImGui::CalcTextSize("Reset Layout").x + padX;
    const char* mouseKeysLbl = state.mouseInputsEnabled ? "Mouse Keys: ON" : "Mouse Keys: OFF";
    float mouseKeysW = ImGui::CalcTextSize("Mouse Keys: OFF").x + padX;
    float runBtnW = btnH;
    float btnGap = style.ItemSpacing.x;
    float groupGap = 18.0f;
    float rightTotalW = mouseKeysW + groupGap + zoomW + groupGap + resetViewW + btnGap + resetLayoutW + groupGap + runBtnW + 14.0f;

    float rightStart = ImGui::GetWindowWidth() - rightTotalW;
    if (rightStart > ImGui::GetCursorPosX() + 12.0f)
        ImGui::SameLine(rightStart);
    else
        ImGui::SameLine(0.0f, groupGap);

    ImGui::PushStyleColor(ImGuiCol_Button,        state.mouseInputsEnabled ? hexVec4(0x008080) : hexVec4(0x002060));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, state.mouseInputsEnabled ? hexVec4(0x00B0B0) : hexVec4(0x004080));
    if (ImGui::Button(mouseKeysLbl, ImVec2(mouseKeysW, btnH)))
        state.mouseInputsEnabled = !state.mouseInputsEnabled;
    ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Toggle floating calculator & keyboard for mouse-only editing :3");

    ImGui::SameLine(0.0f, groupGap);

    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(hexVec4(0x80A0FF), "%d%%", int(state.zoom * 100.0f + 0.5f));

    ImGui::SameLine(0.0f, groupGap);
    if (ImGui::Button("Reset View", ImVec2(resetViewW, btnH)))
    {
        state.camX = 0.0f;
        state.camY = 0.0f;
        state.zoom = 1.0f;
    }

    ImGui::SameLine();
    if (ImGui::Button("Reset Layout", ImVec2(resetLayoutW, btnH)))
        state.resetLayoutRequested = true;

    // Smooth rounded Play-triangle button ( tooltip on hover)
    ImGui::SameLine(0.0f, groupGap);
    if (ImGui::InvisibleButton("##RunBtn", ImVec2(runBtnW, btnH)))
        triggerBuildAndRun(state);

    bool runHovered = ImGui::IsItemHovered();
    bool runActive = ImGui::IsItemActive();
    if (runHovered)
        ImGui::SetTooltip("Run (Ctrl+R)");

    ImVec2 rMin = ImGui::GetItemRectMin();
    ImVec2 rMax = ImGui::GetItemRectMax();
    float cx = (rMin.x + rMax.x) * 0.5f;
    float cy = (rMin.y + rMax.y) * 0.5f;
    float tr = btnH * 0.34f;
    float r = btnH * 0.11f;
    ImVec2 p0(cx - tr * 0.55f, cy - tr * 0.80f);
    ImVec2 p1(cx - tr * 0.55f, cy + tr * 0.80f);
    ImVec2 p2(cx + tr * 0.85f, cy);

    ImU32 triCol = runActive ? hexU32(0xFFFFBF) : (runHovered ? hexU32(0x80FFC0) : hexU32(0x00FF80));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto drawSmoothEdge = [&](ImVec2 a, ImVec2 b) {
        ImVec2 dir(b.x - a.x, b.y - a.y);
        float len = std::hypot(dir.x, dir.y);
        if (len < 0.001f) return;
        ImVec2 n(dir.y / len * r, -dir.x / len * r); // Outward normal
        dl->AddQuadFilled(ImVec2(a.x + n.x, a.y + n.y), ImVec2(b.x + n.x, b.y + n.y), b, a, triCol);
        };
    dl->AddTriangleFilled(p0, p1, p2, triCol);
    dl->AddCircleFilled(p0, r, triCol, 12);
    dl->AddCircleFilled(p1, r, triCol, 12);
    dl->AddCircleFilled(p2, r, triCol, 12);
    drawSmoothEdge(p0, p2);
    drawSmoothEdge(p2, p1);
    drawSmoothEdge(p1, p0);

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

static void drawTemplateSidebar(EditorState& state)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Block Templates", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    ImVec2 winPos = ImGui::GetWindowPos();
    ImVec2 winSize = ImGui::GetWindowSize();
    state.templatePaneRect = ImVec4(winPos.x, winPos.y, winPos.x + winSize.x, winPos.y + winSize.y);

    bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    drawPaneHeader("Block Templates", focused);

    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && io.KeyCtrl && std::abs(io.MouseWheel) > 0.001f)
    {
        state.templateScale = std::clamp(state.templateScale + io.MouseWheel * 0.1f, 0.6f, 2.0f);
        io.MouseWheel = 0.0f;
    }
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        ImGui::SetWindowFocus();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
    ImGui::BeginChild("##TemplateBody", ImVec2(-1.0f, -1.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    // Search box + Pack filter pills
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##TemplateSearch", "Search blocks...", &state.templateSearch);

    if (ImGui::BeginTabBar("##PackFilterTabs", ImGuiTabBarFlags_FittingPolicyScroll))
    {
        if (ImGui::TabItemButton("All", ImGuiTabItemFlags_Leading))
            state.activePackFilter.clear();

        for (const BlockPack& pack : state.packs)
        {
            bool selected = (state.activePackFilter == pack.id);
            if (selected)
                ImGui::PushStyleColor(ImGuiCol_Tab, hexVec4(0x004080));
            if (ImGui::TabItemButton(pack.name.c_str()))
                state.activePackFilter = (state.activePackFilter == pack.id) ? "" : pack.id;
            if (selected)
                ImGui::PopStyleColor();
        }
        ImGui::EndTabBar();
    }

    ImGuiWindowFlags listFlags = ImGuiWindowFlags_HorizontalScrollbar;
    if (io.KeyCtrl)
        listFlags |= ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::BeginChild("##TemplateScrollList", ImVec2(0.0f, 0.0f), false, listFlags);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float dpi 	   = ImGui::GetStyle().FontScaleDpi;
    float scale    = state.templateScale * dpi;
    float fontSize = 17.0f * scale;
    float padX 	   = 14.0f * scale;

    std::string currentGroupKey;
    bool currentGroupOpen = true;

    for (int i = 0; i < int(state.blockTemplates.size()); i++)
    {
        const BlockTemplate& tmplt = state.blockTemplates[i];
        if (!state.activePackFilter.empty() && tmplt.packId != state.activePackFilter)
            continue;
        if (!containsIgnoreCase(tmplt.previewLabel, state.templateSearch) &&
            !containsIgnoreCase(tmplt.category, state.templateSearch))
            continue;

        std::string groupKey = tmplt.packId + ":" + tmplt.category;
        if (groupKey != currentGroupKey)
        {
            currentGroupKey = groupKey;
            std::string headerTitle = tmplt.category;
            if (state.activePackFilter.empty())
            {
                if (const BlockPack* pk = findPackById(state.packs, tmplt.packId))
                    headerTitle = pk->name + " - " + tmplt.category;
            }
            if (!state.templateSearch.empty())
                ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            ImGui::PushID(groupKey.c_str());
            currentGroupOpen = ImGui::CollapsingHeader(headerTitle.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
            ImGui::PopID();
        }
        if (!currentGroupOpen)
            continue;

        ImGui::PushID(i);
        ImVec2 cardPos = ImGui::GetCursorScreenPos();

        ImVec2 textSz = state.blockFont
            ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, tmplt.previewLabel.c_str(), tmplt.previewLabel.c_str() + tmplt.previewLabel.size())
            : ImVec2(100.0f * scale, fontSize);
        
        // Width strictly fits the text; Height & text stay perfectly centered vertically!
        float cardW = std::max(72.0f * scale, textSz.x + padX * 2.0f);
        float cardH = std::max(38.0f * scale, textSz.y + 14.0f * scale);

        ImGui::InvisibleButton("##TemplateCard", ImVec2(cardW, cardH));
        bool hovered = ImGui::IsItemHovered();

        ImU32 fillU32 = IM_COL32(tmplt.color.r, tmplt.color.g, tmplt.color.b, tmplt.color.a);
        ImVec2 cardMax(cardPos.x + cardW, cardPos.y + cardH);

        // Blockly preview card
        drawList->AddRectFilled(cardPos, cardMax, fillU32, 4.0f * scale);
        if (hovered)
            drawList->AddRect(cardPos, cardMax, hexU32(0x00FFFF), 4.0f * scale, 0, 1.5f);

        ImVec2 textPos(cardPos.x + padX, cardPos.y + (cardH - textSz.y) * 0.5f);
        drawBoldText(drawList, state.blockFont, fontSize, textPos, hexU32(0xFFFFFF), tmplt.previewLabel);

        if (hovered && ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(tmplt.info.c_str());
            ImGui::TextDisabled("Drag onto Canvas, or Double-click to spawn :3");
            ImGui::EndTooltip();
        }

        // Double-click spawns in the center of the visible canvas; single-click drag pulls a block onto canvas
        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            state.pendingTemplateIndex = -1;
            spawnTemplateInCenter(state, tmplt);
        }
        else if (ImGui::IsItemActivated())
        {
            state.pendingTemplateIndex = i;
            state.pressMousePos = ImGui::GetIO().MousePos;
        }

        ImGui::PopID();
    }

    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::End();
}

static void drawBlockCanvasWindow(EditorState& state)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Canvas", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    bool canvasFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    drawPaneHeader("Canvas", canvasFocused);
    ImGui::PopStyleVar();

    state.canvasOrigin = ImGui::GetCursorScreenPos();
    state.canvasSize   = ImGui::GetContentRegionAvail();

    // Update any Block text width than needs to update BEFORE laying out stacks so hitboxes are correct!
    bool anyResized = false;
    for (auto& [id, b] : state.blocks)
    {
        if (b.partsNeedToUpdate)
        {
            measureBlockParts(state, b, state.blockFont);
            anyResized = true;
        }
    }
    if (anyResized)
        layoutAllBlocks(state);

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    // Canvas background & subtle dot grid
    ImVec2 canvasMax(state.canvasOrigin.x + state.canvasSize.x, state.canvasOrigin.y + state.canvasSize.y);
    drawList->AddRectFilled(state.canvasOrigin, canvasMax, hexU32(0x000030));
    drawCanvasDotGrid(drawList, state);

    // Handle drag, zoom, pan, pill clicks, and keyboard shortcuts
    handleCanvasInteractions(state);

    if (state.canvasSize.x > 1.0f && state.canvasSize.y > 1.0f)
    {
        // Draw all resting Blocks clipped inside the Canvas window
        for (int id : state.zOrder)
        {
            if (state.draggedId != -1 && isInSubtree(state, state.draggedId, id))
                continue; // Dragged stack draws on ForegroundDrawList on top of sidebars

            if (Block* b = findBlock(state, id))
                drawSdfBlockAndOverlay(drawList, state, *b, false);
        }

        // Draw glowing golden snap bar if dragging near a valid spot :D
        if (state.draggedId != -1)
        {
            SnapTarget preview = findSnapTarget(state, state.draggedId);
            if (preview.valid)
                drawGlowingSnapBar(drawList, state, preview);
        }

        // Draw inline ImGui::InputText only for text-editable pills (floating popup renders separately in renderEditorUI!)
        if (Block* editBlock = findBlock(state, state.editingBlockId))
        {
            const FieldSpec* fieldSpec = getBlockFieldSpec(state, *editBlock, state.editingArgumentIndex);
            FieldSpec fallbackField{ FieldKind::Text, "Value", "", false,{} };
            const FieldSpec& activeField = fieldSpec ? *fieldSpec : fallbackField;

            bool showTextInputBox = (activeField.kind != FieldKind::Dropdown || state.fieldPopup.forceKeyboard);
            if (showTextInputBox &&
                state.editingArgumentIndex >= 0 &&
                state.editingArgumentIndex < int(editBlock->argumentLocalRects.size()))
            {
                float ez = effectiveZoom(state);
                const SDL_FRect& localPill = editBlock->argumentLocalRects[state.editingArgumentIndex];
                ImVec2 blockScreen = worldToScreen(editBlock->rect.x, editBlock->rect.y, state);
                ImVec2 pillPos(blockScreen.x + localPill.x * ez, blockScreen.y + localPill.y * ez);
                float pillW = localPill.w * ez;
                float pillH = localPill.h * ez;

                ImGui::SetCursorScreenPos(pillPos);
                ImGui::SetNextItemWidth(pillW);

                if (state.blockFont)
                    ImGui::PushFont(state.blockFont, std::max(6.0f, 16.0f * state.zoom));

                float padY = std::max(1.0f, (pillH - ImGui::GetFontSize()) * 0.5f);
                ImGui::PushStyleColor(ImGuiCol_FrameBg, hexVec4(0x000030));
                ImGui::PushStyleColor(ImGuiCol_Text, hexVec4(0xFFFFFF));
                ImGui::PushStyleColor(ImGuiCol_Border, hexVec4(0x00FFFF));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f * ez);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.0f * ez, padY));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.5f);

                ImGui::PushID(editBlock->id);
                ImGui::PushID(state.editingArgumentIndex);

                if (state.editingJustStarted)
                {
                    ImGui::SetKeyboardFocusHere();
                    state.editingJustStarted = false;
                }

                std::string& arg = editBlock->arguments[state.editingArgumentIndex];
                ImGuiInputTextFlags inputFlags = ImGuiInputTextFlags_EnterReturnsTrue;
                if (!state.mouseInputsEnabled)
                    inputFlags |= ImGuiInputTextFlags_AutoSelectAll;
                bool enterPressed = ImGui::InputText("##ActivePillEdit", &arg, inputFlags);
                if (ImGui::IsItemEdited())
                {
                    state.fieldPopup.cursorPos = int(arg.size());
                    state.fieldPopup.selAnchor = state.fieldPopup.cursorPos;
                    editBlock->label = buildBlockCode(editBlock->codeFormat, editBlock->arguments);
                    editBlock->partsNeedToUpdate = true;
                    markCodeNeedToUpdate(state);
                }

                bool tabPressed = ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Tab);
                bool escPressed = ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape);
                bool lostFocus = !state.mouseInputsEnabled && !ImGui::IsItemActive() && !ImGui::IsItemHovered();

                ImGui::PopID();
                ImGui::PopID();

                ImGui::PopStyleVar(3);
                ImGui::PopStyleColor(3);
                if (state.blockFont)
                    ImGui::PopFont();

                if (tabPressed && !editBlock->arguments.empty())
                {
                    ImGui::ClearActiveID();
                    int dir = ImGui::GetIO().KeyShift ? -1 : 1;
                    int count = int(editBlock->arguments.size());
                    state.editingArgumentIndex = (state.editingArgumentIndex + dir + count) % count;
                    state.editingJustStarted = true;
                    state.fieldPopup.cursorPos = -1;
                }
                else if (enterPressed || escPressed || lostFocus)
                {
                    stopEditingArgument(state);
                }
            }
        }
    }

    // Draw the currently dragged stack on the ForegroundDrawList so it glides smoothly over sidebars
    if (state.draggedId != -1)
    {
        ImDrawList* fgDrawList = ImGui::GetForegroundDrawList();
        for (int id : state.zOrder)
        {
            if (isInSubtree(state, state.draggedId, id))
            {
                if (Block* b = findBlock(state, id))
                    drawSdfBlockAndOverlay(fgDrawList, state, *b, true);
            }
        }
    }

    ImGui::End();
}

static void drawCodePaneWindow(EditorState& state)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Generated C++", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    bool codeFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    drawPaneHeader("Generated C++", codeFocused);

    rebuildCodeCacheIfNeeded(state);

    // Canvas -> Code Editor sync: highlight & scroll to the clicked Block's C++ line!
    if (state.syncCodeScrollToBlockId != -1)
    {
        int targetId = state.syncCodeScrollToBlockId;
        state.syncCodeScrollToBlockId = -1;
        for (int i = 0; i < int(state.codeCache.lineBlockIds.size()); i++)
        {
            if (state.codeCache.lineBlockIds[i] == targetId)
            {
                state.codeEditor.SelectLine(size_t(i));
                state.codeEditor.ScrollToLine(size_t(i), TextEditor::Scroll::alignMiddle);
                state.lastSyncedCodeLine = size_t(i);
                break;
            }
        }
    }

    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows))
    {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            ImGui::SetWindowFocus();
        if (io.KeyCtrl && std::abs(io.MouseWheel) > 0.001f)
        {
            state.codeFontSize = std::clamp(state.codeFontSize + io.MouseWheel * 1.5f, 10.0f, 36.0f);
            io.MouseWheel = 0.0f;
        }
    }

    if (state.codeFont)
        ImGui::PushFont(state.codeFont, state.codeFontSize);

    ImGui::PushStyleColor(ImGuiCol_ChildBg,     hexVec4(0x000040));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, hexVec4(0x000040));
    state.codeEditor.Render("##GeneratedCppEditor", ImVec2(-1.0f, -1.0f));

    // Code Editor -> Canvas sync: clicking a C++ line highlights its matching Block! :3
    if (codeFocused)
    {
        size_t cursorLine = state.codeEditor.GetMainCursorPosition().line;
        if (cursorLine != state.lastSyncedCodeLine)
        {
            state.lastSyncedCodeLine = cursorLine;
            if (cursorLine < state.codeCache.lineBlockIds.size())
            {
                int clickedBlockId = state.codeCache.lineBlockIds[cursorLine];
                if (clickedBlockId != -1)
                {
                    for (auto& [id, b] : state.blocks)
                        b.selected = (id == clickedBlockId);
                    state.selectedIdLast = clickedBlockId;
                }
            }
        }
    }

    ImGui::PopStyleColor(2);

    if (state.codeFont)
        ImGui::PopFont();

    ImGui::End();
}

static void drawBottomStatusBar(EditorState& state, float statusH)
{
    ImGui::PushStyleColor(ImGuiCol_ChildBg, hexVec4(0x000040));
    ImGui::BeginChild("##BottomStatusBar", ImVec2(0.0f, statusH), false, ImGuiWindowFlags_NoScrollbar);
    ImVec2 sMin = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(sMin.x, sMin.y + 0.5f),
        ImVec2(sMin.x + ImGui::GetWindowWidth(), sMin.y + 0.5f),
        hexU32(0x002060), 1.0f
    );
    ImGui::SetCursorPos(ImVec2(12.0f, (statusH - ImGui::GetFontSize()) * 0.5f));

    if (!state.buildStatusText.empty() && !state.buildStatusError)
        if (SDL_GetTicks() - state.buildStatusTimestamp > 5000)
            state.buildStatusText.clear();

    const Block* descBlock = findBlock(state, state.selectedIdLast);
    if (!descBlock)
        descBlock = findBlock(state, state.hoveredId);

    if (descBlock)
    {
        ImGui::TextColored(hexVec4(0xFFFFFF), "%s", descBlock->info.c_str());
        if (!descBlock->docUrl.empty())
        {
            ImGui::SameLine();
            ImGui::TextDisabled(" (Alt+Click for documentation)");
        }
    }
    else if (!state.buildStatusText.empty())
    {
        ImVec4 col = state.buildStatusError ? hexVec4(0xFF0000) : hexVec4(0x00FF80);
        ImGui::TextColored(col, "%s", state.buildStatusText.c_str());
        if (ImGui::IsItemClicked())
        {
            state.buildStatusText.clear();
            state.buildStatusError = false;
        }
    }
    else
    {
        ImGui::TextDisabled("Tip: Drag blocks to snap | Double-click-drag to pull 1 block | Space+Drag to pan | Wheel to zoom");
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

static void drawSetupPlaqueModal(EditorState& state)
{
    if (!state.setupDownload.mutex)
        return;

    SDL_LockMutex(state.setupDownload.mutex);
    SetupPlaqueMode mode = state.setupDownload.mode;
    bool needCompiler 	 = state.setupDownload.needCompiler;
    bool needRaylib 	 = state.setupDownload.needRaylib;
    bool folderExists 	 = state.setupDownload.folderExists;
    std::string errorMsg = state.setupDownload.errorMessage;
    std::vector<DownloadItemProgress> items = state.setupDownload.items;
    SDL_UnlockMutex(state.setupDownload.mutex);

    if (mode == SetupPlaqueMode::None)
        return;

    ImGui::OpenPopup("SetupToolchainModal");
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(540.0f, 0.0f));

    if (ImGui::BeginPopupModal("SetupToolchainModal", nullptr,
                                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        if (mode == SetupPlaqueMode::ConfirmDownload)
        {
            ImGui::TextColored(hexVec4(0xFFFF00), "Missing tools :c");
            ImGui::Spacing();

            if (needCompiler && needRaylib)
                ImGui::TextWrapped("Required Compiler and Raylib library not found, click Download to auto-download them :3");
            else if (needCompiler)
                ImGui::TextWrapped("Required Compiler not found, click Download to auto-download it :3");
            else
                ImGui::TextWrapped("Required Raylib library not found, click Download to auto-download it :3");

            ImGui::Spacing();
            if (!folderExists)
                ImGui::TextWrapped("A new folder named \"Compilers+Libraries\" will be created with all the required components!");
            else
                ImGui::TextWrapped("Missing components will be downloaded into \"Compilers+Libraries\"!");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button,        hexVec4(0x008040));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hexVec4(0x00FF80));
            if (ImGui::Button("Download", ImVec2(120.0f, 34.0f)) || ImGui::IsKeyPressed(ImGuiKey_Enter))
                startToolchainDownload(state.setupDownload);
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(110.0f, 34.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }
        else if (mode == SetupPlaqueMode::Downloading)
        {
            ImGui::TextColored(hexVec4(0xFF0000), "Download started! :D");
            ImGui::Spacing();

            for (const auto& item : items)
            {
                std::string label = item.name + " - " + item.phase;
                if (item.bytesTotal > 0)
                {
                    label += " (" + std::to_string(item.bytesDone / (1024 * 1024)) + "/" +
                             std::to_string(std::max<Uint64>(1, item.bytesTotal / (1024 * 1024))) + " MB)";
                }
                else if (item.bytesDone > 0)
                {
                    label += " (" + std::to_string(item.bytesDone / (1024 * 1024)) + " MB)";
                }

                ImGui::TextUnformatted(label.c_str());
                ImGui::ProgressBar(std::clamp(item.progress, 0.0f, 1.0f), ImVec2(-1.0f, 20.0f));
                ImGui::Spacing();
            }

            if (ImGui::Button("Cancel", ImVec2(110.0f, 34.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }
        else if (mode == SetupPlaqueMode::Error)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.50f, 1.0f), "Download Failed :c");
            ImGui::Spacing();
            ImGui::TextWrapped("%s", errorMsg.c_str());
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.76f, 0.51f, 1.0f));
            if (ImGui::Button("Retry", ImVec2(110.0f, 34.0f)) || ImGui::IsKeyPressed(ImGuiKey_Enter))
                startToolchainDownload(state.setupDownload);
            ImGui::PopStyleColor();

            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(110.0f, 34.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }

        ImGui::EndPopup();
    }
}

#pragma endregion

#pragma region Main Render & Lifecycle

void updateSetupPlaque(EditorState& state)
{
    if (pollToolchainDownload(state.setupDownload))
        triggerBuildAndRun(state);
}

void renderEditorUI(EditorState& state)
{
    // Clear previous frame's SDF draw callback payloads (last frame's GPU render already finished)
    state.frameDrawCallbacks.clear();

    state.fieldPopup.pillClickedThisFrame = false;

    // Global shortcut: Ctrl+R to Build & Run from anywhere
    if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_R, false))
        triggerBuildAndRun(state);

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags hostFlags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
                                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                 ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(0.0f, 0.0f));
    ImGui::Begin("##MainDockHost", nullptr, hostFlags);

    drawTopToolbar(state);

    float toolbarH = getToolbarHeight();
    float statusH = ImGui::GetFrameHeight() + 8.0f;
    ImVec2 dockSize(viewport->WorkSize.x, std::max(100.0f, viewport->WorkSize.y - toolbarH - statusH));
    ImGuiID dockspaceId = ImGui::GetID("CuteeDockspace");

    ImGuiDockNodeFlags dockFlags = ImGuiDockNodeFlags_NoTabBar | ImGuiDockNodeFlags_NoDockingSplit;

    if (state.resetLayoutRequested)
    {
        state.resetLayoutRequested = false;
        ImGui::DockBuilderRemoveNode(dockspaceId);
        ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace | dockFlags);
        ImGui::DockBuilderSetNodeSize(dockspaceId, dockSize);

        ImGuiID dockLeft = 0, dockRight = 0, dockCenter = dockspaceId;
        ImGui::DockBuilderSplitNode(dockCenter, ImGuiDir_Left, 0.23f, &dockLeft, &dockCenter);
        ImGui::DockBuilderSplitNode(dockCenter, ImGuiDir_Right, 0.34f, &dockRight, &dockCenter);

        auto lockTabBar = [&](ImGuiID nodeId) {
            if (ImGuiDockNode* node = ImGui::DockBuilderGetNode(nodeId))
                node->LocalFlags |= dockFlags;
        };
        lockTabBar(dockLeft);
        lockTabBar(dockCenter);
        lockTabBar(dockRight);

        ImGui::DockBuilderDockWindow("Block Templates",  dockLeft);
        ImGui::DockBuilderDockWindow("Canvas",     dockCenter);
        ImGui::DockBuilderDockWindow("Generated C++", dockRight);
        ImGui::DockBuilderFinish(dockspaceId);
    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, -statusH), dockFlags);
    drawBottomStatusBar(state, statusH);

    ImGui::End();
    ImGui::PopStyleVar(4);

    // Render the 3 main docked IDE windows + optional setup download modal
    drawTemplateSidebar(state);
    drawBlockCanvasWindow(state);
    drawCodePaneWindow(state);

    if (Block* editBlock = findBlock(state, state.editingBlockId))
    {
        if (state.editingArgumentIndex >= 0 && state.editingArgumentIndex < int(editBlock->arguments.size()))
        {
            const FieldSpec* fieldSpec = getBlockFieldSpec(state, *editBlock, state.editingArgumentIndex);
            FieldSpec fallbackField{ FieldKind::Text, "Value", "", false,{} };
            const FieldSpec& activeField = fieldSpec ? *fieldSpec : fallbackField;

            static std::vector<std::string> emptyVars;
            std::vector<std::string> declaredVars = (activeField.kind != FieldKind::Text) ? collectDeclaredVariables(state) : emptyVars;

            bool virtualEdited = false;
            bool keepOpen = drawFloatingFieldPopup(
                state.fieldPopup, activeField,
                editBlock->arguments[state.editingArgumentIndex],
                state.mouseInputsEnabled, declaredVars, virtualEdited
            );

            if (virtualEdited)
            {
                editBlock->label = buildBlockCode(editBlock->codeFormat, editBlock->arguments);
                editBlock->partsNeedToUpdate = true;
                markCodeNeedToUpdate(state);
            }

            bool clickedOutside = ImGui::IsMouseClicked(ImGuiMouseButton_Left)
                && !state.fieldPopup.windowHovered
                && !state.fieldPopup.pillClickedThisFrame;
            if (!keepOpen || clickedOutside)
                stopEditingArgument(state);
        }
        else
        {
            stopEditingArgument(state);
        }
    }

    drawSetupPlaqueModal(state);
}

void cleanupEditor(EditorState& state)
{
    state.canvasRenderer.shutdown();

    if (state.runningGameProcess)
    {
        SDL_DestroyProcess(state.runningGameProcess);
        state.runningGameProcess = nullptr;
    }

    cancelToolchainDownload(state.setupDownload);
    if (state.setupDownload.mutex)
    {
        SDL_DestroyMutex(state.setupDownload.mutex);
        state.setupDownload.mutex = nullptr;
    }
}

#pragma endregion