#include "Editor.h"
#include "Compiler.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <vector>
#include <SDL3_ttf/SDL_ttf.h>

#pragma region Constant Expressions

// Block dimensions & UI offsets with constant expressions (Baked straight into compiled machine code!)
constexpr float BLOCK_HEIGHT          = 48.0f;
constexpr float CONTAINER_HEADER_H    = 44.0f;
constexpr float CONTAINER_SPINE_W     = 24.0f;
constexpr float CONTAINER_FOOTER_H    = 20.0f;
constexpr float CONTAINER_MIN_INNER_H = 40.0f;
constexpr float CODE_LIST_START_Y     = 48.0f;

#pragma endregion

#pragma region Helpers

// Convert screen pixel coords into world canvas coords (accounting for zoom & camera!)
static SDL_FPoint screenToWorld(float screenX, float screenY, const EditorState& state)
{
    return { screenX / state.zoom + state.camX, screenY / state.zoom + state.camY };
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
static bool hitTestBlock(const Block& b, SDL_FPoint worldPos)
{
    // If this is a regular block, then just check the basic rect hit
    if (b.kind == BlockKind::Statement)
        return SDL_PointInRectFloat(&worldPos, &b.rect);

    // If this is a Container, then check hit on the Header, Left Spine and Footer
    SDL_FRect header = { b.rect.x, b.rect.y, b.rect.w, CONTAINER_HEADER_H };
    SDL_FRect spine  = { b.rect.x, b.rect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
    SDL_FRect footer = { b.rect.x, b.rect.y + CONTAINER_HEADER_H + b.innerHeight, b.rect.w, CONTAINER_FOOTER_H };

    return SDL_PointInRectFloat(&worldPos, &header)
        || SDL_PointInRectFloat(&worldPos, &spine)
        || SDL_PointInRectFloat(&worldPos, &footer);
}

// Check Blocks top-to-bottom (back of zOrder first) and return the hit Block ID, or -1 if none!
static int findTopBlockAt(const EditorState& state, SDL_FPoint worldPos)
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

// Step one UTF-8 character left inside an argument string (for Left Arrow / Backspace)
static int moveCursorLeftUtf8(const std::string& string, int pos)
{
    if (pos <= 0)
        return 0;
    pos--;
    while (pos > 0 && (static_cast<unsigned char>(string[pos]) & 0xC0) == 0x80)
        pos--;
    return pos;
}

// Step one UTF-8 character right inside an argument string (for Right Arrow / Delete)
static int moveCursorRightUtf8(const std::string& string, int pos)
{
    int length = int(string.size());
    if (pos >= length)
        return length;
    pos++;
    while (pos < length && (static_cast<unsigned char>(string[pos]) & 0xC0) == 0x80)
        pos++;
    return pos;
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

            if (dx < 40.0f && dy < 28.0f && (dx + dy) < best.bestDist)
                best = { true, targetId, true, snapX, snapY, std::max(120.0f, target->rect.w - CONTAINER_SPINE_W), dx + dy };
        }

        // 2. Check snapping BELOW any Block
        float snapX = target->rect.x;
        float snapY = target->rect.y + target->rect.h;
        float dx = std::abs(dragged->rect.x - snapX);
        float dy = std::abs(dragged->rect.y - snapY);

        if (dx < 40.0f && dy < 28.0f && (dx + dy) < best.bestDist)
            best = { true, targetId, false, snapX, snapY, target->rect.w, dx + dy };
    }

    return best;
}

static void destroyCachedText(CachedText& cache)
{
    cache.obj.reset();
    cache.text.clear();
}

// Create or update a CachedText object only when its string changes, then draw it
static void drawCachedText(TTF_TextEngine* engine, TTF_Font* font, CachedText& cache, const std::string& text, float x, float y, SDL_Color color)
{
    if (!engine || !font)
        return;

    if (text.empty())
    {
        destroyCachedText(cache);
        return;
    }

    if (!cache.obj)
    {
        cache.obj.reset(TTF_CreateText(engine, font, text.c_str(), text.size()));
        cache.text = text;
    }
    else if (cache.text != text)
    {
        TTF_SetTextString(cache.obj.get(), text.c_str(), text.size());
        cache.text = text;
    }

    if (cache.obj)
    {
        TTF_SetTextColor(cache.obj.get(), color.r, color.g, color.b, color.a);
        TTF_DrawRendererText(cache.obj.get(), x, y);
    }
}

// Read current popup mode safely across threads
static SetupPlaqueMode getPlaqueMode(EditorState& state)
{
    if (!state.setupDownload.mutex)
        return SetupPlaqueMode::None;
    SDL_LockMutex(state.setupDownload.mutex);
    SetupPlaqueMode mode = state.setupDownload.mode;
    SDL_UnlockMutex(state.setupDownload.mutex);
    return mode;
}

// Returns IDs of all root stacks sorted top-to-bottom by their Y position
static std::vector<int> getSortedRootIds(const EditorState& state)
{
    std::vector<int> rootIds;
    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (block && block->prevId == -1 && block->parentId == -1)
            rootIds.push_back(id);
    }

    std::sort(rootIds.begin(), rootIds.end(), [&](int idA, int idB) {
        const Block* a = findBlock(state, idA);
        const Block* b = findBlock(state, idB);
        float yA = a ? a->rect.y : 0.0f;
        float yB = b ? b->rect.y : 0.0f;
        return yA < yB;
    });

    return rootIds;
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
static std::vector<std::string> collectUsedPackIds(const EditorState& state)
{
    std::vector<std::string> used;
    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b || b->packId.empty())
            continue;

        if (std::find(used.begin(), used.end(), b->packId) == used.end())
            used.push_back(b->packId);
    }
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

    std::vector<int> rootIds = getSortedRootIds(state);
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

    state.codeCache.needToUpdate = false;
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
}


#pragma endregion

#pragma region Sync

// Keeps the Run button tucked in the top-right corner of the canvas
static void syncRunButton(EditorState& state)
{
    float buttonWidth = 104.0f;
    float buttonX = std::max(state.templatePane.w + 12.0f, state.dividerX - buttonWidth - 12.0f);
    state.runButton = { buttonX, 10.0f, buttonWidth, 32.0f };
}

// Update codePane values
static void syncCodePane(EditorState& state)
{
    // Divider is always 10px+ away from the sides of the window
    float minDividerX = std::min(state.windowWidth - 10.0f, state.templatePaneDividerX + 120.0f);
    float maxDividerX = std::max(minDividerX, state.windowWidth - 10.0f);
    state.dividerX = std::clamp(state.dividerX, minDividerX, maxDividerX);

    state.codePane = { state.dividerX, 0.0f, state.windowWidth - state.dividerX, state.windowHeight };
    syncRunButton(state);
}

// Update templatePane width & Scale template preview rects so nothing sticks out :3
static void syncTemplatePane(EditorState& state)
{
    float minW = 140.0f;
    float maxW = std::max(minW, std::min(state.windowWidth * 0.45f, state.dividerX - 120.0f));
    state.templatePaneDividerX = std::clamp(state.templatePaneDividerX, minW, maxW);
    state.templatePane = { 0.0f, 0.0f, state.templatePaneDividerX, state.windowHeight };

    // Build & Measure each template's preview label using `blockFont`
    float maxNaturalW = 60.0f;
    for (BlockTemplate& tmplt : state.blockTemplates)
    {
        if (tmplt.previewLabel.empty())
            tmplt.previewLabel = buildBlockCode(tmplt.codeFormat, tmplt.defaultArguments);

        int textW = 0, textH = 0;
        if (state.blockFont && TTF_GetStringSize(state.blockFont, tmplt.previewLabel.c_str(), tmplt.previewLabel.size(), &textW, &textH))
            maxNaturalW = std::max(maxNaturalW, std::max(60.0f, float(textW) + 24.0f));
        else
            maxNaturalW = std::max(maxNaturalW, std::max(60.0f, float(tmplt.previewLabel.size()) * 9.5f + 24.0f));
    }

    // Shrink templateScale proportionally if templatePane becomes narrower than the widest block :o
    float availableW = std::max(40.0f, state.templatePane.w - 32.0f);
    state.templateScale = std::min(1.0f, availableW / maxNaturalW);

    // Calculate total height of the sidebar list & clamp scroll
    float totalHeight = float(state.blockTemplates.size()) * 52.0f * state.templateScale;
    float visibleHeight = std::max(0.0f, state.windowHeight - 52.0f);
    float minScroll = std::min(0.0f, visibleHeight - totalHeight);
    state.templateScrollY = std::clamp(state.templateScrollY, minScroll, 0.0f);

    float drawY = 44.0f + state.templateScrollY;
    for (BlockTemplate& tmplt : state.blockTemplates)
    {
        float naturalW = 60.0f;
        int textW = 0, textH = 0;
        if (state.blockFont && TTF_GetStringSize(state.blockFont, tmplt.previewLabel.c_str(), tmplt.previewLabel.size(), &textW, &textH))
            naturalW = std::max(60.0f, float(textW) + 24.0f);
        else
            naturalW = std::max(60.0f, float(tmplt.previewLabel.size()) * 9.5f + 24.0f);

        tmplt.sidebarRect = {
            16.0f,
            drawY,
            naturalW * state.templateScale,
            BLOCK_HEIGHT * state.templateScale
        };
        drawY += 52.0f * state.templateScale;
    }
}

// Update descriptionBar values
static void syncDescriptionBar(EditorState& state)
{
    float barX = state.templatePane.w + 12.0f;
    float barY = state.windowHeight - 42.0f;
    float barW = std::max(0.0f, state.dividerX - barX - 12.0f); // Keeps the width from going negative if divider is dragged off the screen :3
    state.descriptionBar = { barX, barY, barW, 30.0f };
}

// Sync sizes of all the UI panes
void syncUI(EditorState& state)
{
    syncTemplatePane(state);
    syncCodePane(state);
    syncDescriptionBar(state);
}

#pragma endregion

#pragma region Rendering

struct PlaqueLayout
{
    SDL_FRect box{};
    SDL_FRect buttonPrimary{};
    SDL_FRect buttonSecondary{};
};

static PlaqueLayout getPlaqueLayout(const EditorState& state, SetupPlaqueMode mode)
{
    float boxW = std::min(680.0f, state.windowWidth - 40.0f);
    float boxH = (mode == SetupPlaqueMode::Downloading) ? 250.0f : 230.0f;
    float boxX = (state.windowWidth - boxW) * 0.5f;
    float boxY = (state.windowHeight - boxH) * 0.5f;

    PlaqueLayout layout;
    layout.box = { boxX, boxY, boxW, boxH };

    float buttonW = 136.0f;
    float buttonH = 38.0f;
    float buttonY = boxY + boxH - buttonH - 22.0f;

    if (mode == SetupPlaqueMode::Downloading)
    {
        layout.buttonSecondary = { boxX + (boxW - buttonW) * 0.5f, buttonY, buttonW, buttonH };
    }
    else
    {
        layout.buttonPrimary = { boxX + boxW - (buttonW * 2.0f) - 36.0f, buttonY, buttonW, buttonH };
        layout.buttonSecondary = { boxX + boxW - buttonW - 22.0f, buttonY, buttonW, buttonH };
    }
    return layout;
}

// Split a long string into lines that fit inside `maxWidth pixels
static std::vector<std::string> wrapTextLines(TTF_Font* font, const std::string& text, float maxWidth)
{
    std::vector<std::string> lines;
    std::istringstream words(text);
    std::string word, current;

    while (words >> word)
    {
        std::string test = current.empty() ? word : (current + " " + word);
        int w = 0, h = 0;
        if (font && TTF_GetStringSize(font, test.c_str(), test.size(), &w, &h) && float(w) > maxWidth && !current.empty())
        {
            lines.push_back(current);
            current = word;
        }
        else
        {
            current = test;
        }
    }
    if (!current.empty())
        lines.push_back(current);
    return lines;
}

static void drawPlaqueButton(SDL_Renderer* renderer, EditorState& state, CachedText& cache,
                             const SDL_FRect& rect, const std::string& text, SDL_Color fill, bool pressed)
{
    SDL_FPoint mousePos = { state.mousePosX, state.mousePosY };
    bool hovered = SDL_PointInRectFloat(&mousePos, &rect);

    SDL_FRect b = { rect.x, rect.y + ((pressed && hovered) ? 2.0f : 0.0f), rect.w, rect.h };
    Uint8 red = Uint8(std::min(255, int(fill.r) + (hovered ? 25 : 0)));
    Uint8 green = Uint8(std::min(255, int(fill.g) + (hovered ? 25 : 0)));
    Uint8 blue = Uint8(std::min(255, int(fill.b) + (hovered ? 25 : 0)));

    SDL_SetRenderDrawColor(renderer, red, green, blue, 255);
    SDL_RenderFillRect(renderer, &b);
    SDL_SetRenderDrawColor(renderer, hovered ? 255 : 210, hovered ? 255 : 220, 255, 255);
    SDL_RenderRect(renderer, &b);

    int textW = 0, textH = 0;
    if (state.uiFont)
        TTF_GetStringSize(state.uiFont, text.c_str(), text.size(), &textW, &textH);
    drawCachedText(state.textEngine, state.uiFont, cache, text,
                   b.x + (b.w - float(textW)) * 0.5f, b.y + 9.0f, { 255, 255, 255, 255 });
}

void updateSetupPlaque(EditorState& state)
{
    if (pollToolchainDownload(state.setupDownload))
        triggerBuildAndRun(state); // Auto-compile & launch right after download finishes! :D
}

void drawSetupPlaque(SDL_Renderer* renderer, EditorState& state)
{
    if (!state.setupDownload.mutex)
        return;

    SDL_LockMutex(state.setupDownload.mutex);
    SetupPlaqueMode mode     = state.setupDownload.mode;
    bool needCompiler        = state.setupDownload.needCompiler;
    bool needRaylib          = state.setupDownload.needRaylib;
    bool folderExists        = state.setupDownload.folderExists;
    std::string errorMessage = state.setupDownload.errorMessage;
    std::vector<DownloadItemProgress> items = state.setupDownload.items;
    SDL_UnlockMutex(state.setupDownload.mutex);

    if (mode == SetupPlaqueMode::None)
        return;

    // Dim background :o
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 5, 8, 25, 180);
    SDL_RenderFillRect(renderer, nullptr);

    PlaqueLayout layout = getPlaqueLayout(state, mode);

    // Shadow + Cozy plaque box
    SDL_FRect shadow = { layout.box.x + 6.0f, layout.box.y + 8.0f, layout.box.w, layout.box.h };
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150); 
    SDL_RenderFillRect(renderer, &shadow);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    SDL_SetRenderDrawColor(renderer, 18, 24, 72, 255);
    SDL_RenderFillRect(renderer, &layout.box);
    SDL_SetRenderDrawColor(renderer, 175, 155, 255, 255);
    SDL_RenderRect(renderer, &layout.box);

    float textX = layout.box.x + 24.0f;
    float maxTextW = layout.box.w - 48.0f;
    std::vector<std::string> bodyLines;

    if (mode == SetupPlaqueMode::ConfirmDownload)
    {
        drawCachedText(state.textEngine, state.uiFont, state.plaqueTitleCache, "Missing tools :c", textX, layout.box.y + 20.0f, { 255, 230, 115, 255 });

        std::string line1;
        if (needCompiler && needRaylib)
            line1 = "Required Compiler and Raylib library not found, click Download to auto-download it :3";
        else if (needCompiler)
            line1 = "Required Compiler not found, click Download to auto-download it :3";
        else
            line1 = "Required Raylib library not found, click Download to auto-download it :3";

        std::string line2;
        if (!folderExists)
            line2 = "A new folder named \"Compilers+Libraries\" will be created with all the required components!";
        else if (needCompiler && needRaylib)
            line2 = "Compiler and Raylib will be downloaded to the \"Compilers+Libraries\" folder!";
        else if (needCompiler)
            line2 = "Compiler will be downloaded to the \"Compilers+Libraries\" folder!";
        else
            line2 = "Raylib will be downloaded to the \"Compilers+Libraries\" folder!";

        bodyLines = wrapTextLines(state.uiFont, line1, maxTextW);
        auto extraLines = wrapTextLines(state.uiFont, line2, maxTextW);
        bodyLines.push_back(""); // Gap between paragraphs
        bodyLines.insert(bodyLines.end(), extraLines.begin(), extraLines.end());

        drawPlaqueButton(renderer, state, state.plaqueButton1Cache, layout.buttonPrimary, "Download", { 50, 195, 130, 255 }, state.plaquePressedButton == 1);
        drawPlaqueButton(renderer, state, state.plaqueButton2Cache, layout.buttonSecondary, "Cancel", { 95, 100, 145, 255 }, state.plaquePressedButton == 2);
    }
    else if (mode == SetupPlaqueMode::Downloading)
    {
        drawCachedText(state.textEngine, state.uiFont, state.plaqueTitleCache, "Download started!", textX, layout.box.y + 20.0f, { 110, 240, 185, 255 });

        float rowY = layout.box.y + 62.0f;
        for (int i = 0; i < int(items.size()); i++)
        {
            const auto& item = items[i];
            int percent = int(item.progress * 100.0f + 0.5f);
            std::string label = item.name + " - " + item.phase;
            if (item.bytesTotal > 0)
                label += " " + std::to_string(percent) + "% (" +
                std::to_string(item.bytesDone / (1024 * 1024)) + "/" +
                std::to_string(std::max<Uint64>(1, item.bytesTotal / (1024 * 1024))) + " MB)";
            else if (item.bytesDone > 0)
                label += " (" + std::to_string(item.bytesDone / (1024 * 1024)) + " MB)";

            bodyLines.push_back(label);

            // Epic progress bar :D
            SDL_FRect track = { textX, rowY + 24.0f, maxTextW, 16.0f };
            SDL_SetRenderDrawColor(renderer, 8, 12, 38, 255);
            SDL_RenderFillRect(renderer, &track);
            SDL_FRect fill = { track.x, track.y, track.w * std::clamp(item.progress, 0.0f, 1.0f), track.h };
            SDL_SetRenderDrawColor(renderer, 75, 225, 175, 255);
            SDL_RenderFillRect(renderer, &fill);
            SDL_SetRenderDrawColor(renderer, 150, 180, 255, 255);
            SDL_RenderRect(renderer, &track);

            rowY += 60.0f;
        }

        drawPlaqueButton(renderer, state, state.plaqueButton2Cache, layout.buttonSecondary,
                         "Cancel", { 165, 65, 90, 255 }, state.plaquePressedButton == 2);
    }
    else if (mode == SetupPlaqueMode::Error)
    {
        drawCachedText(state.textEngine, state.uiFont, state.plaqueTitleCache,
                       "Download Failed :c", textX, layout.box.y + 20.0f, { 255, 115, 125, 255 });

        bodyLines = wrapTextLines(state.uiFont, errorMessage, maxTextW);

        drawPlaqueButton(renderer, state, state.plaqueButton1Cache, layout.buttonPrimary,
                         "Retry", { 50, 195, 130, 255 }, state.plaquePressedButton == 1);
        drawPlaqueButton(renderer, state, state.plaqueButton2Cache, layout.buttonSecondary,
                         "Cancel", { 95, 100, 145, 255 }, state.plaquePressedButton == 2);
    }

    // Resize body text caches & draw lines
    if (state.plaqueBodyCaches.size() != bodyLines.size())
        state.plaqueBodyCaches.resize(bodyLines.size());

    float lineY = layout.box.y + 60.0f;
    for (int i = 0; i < int(bodyLines.size()); i++)
    {
        if (!bodyLines[i].empty())
            drawCachedText(state.textEngine, state.uiFont, state.plaqueBodyCaches[i], bodyLines[i], textX, lineY, { 235, 240, 255, 255 });
        lineY += (mode == SetupPlaqueMode::Downloading) ? 60.0f : 24.0f;
    }
}

// Draw Description Bar & Build Status Bar at the bottom
static void drawStatusBar(SDL_Renderer* renderer, EditorState& state, const std::string& text, SDL_Color textColor)
{
    SDL_SetRenderDrawColor(renderer, 0, 0, 67, 255);
    SDL_RenderFillRect(renderer, &state.descriptionBar);

    SDL_Rect clip = {
        int(state.descriptionBar.x),
        int(state.descriptionBar.y),
        std::max(0, int(state.descriptionBar.w)),
        std::max(0, int(state.descriptionBar.h))
    };
    SDL_SetRenderClipRect(renderer, &clip);
    drawCachedText(state.textEngine, state.uiFont, state.statusBarTextCache, text, state.descriptionBar.x + 8.0f, state.descriptionBar.y + 5.0f, textColor);
    SDL_SetRenderClipRect(renderer, nullptr);
}

// Cute tactile Run button with drop shadow, hover highlight and a cool triangle icon! :D
static void drawRunButton(SDL_Renderer* renderer, EditorState& state)
{
    SDL_FPoint mousePos = { state.mousePosX, state.mousePosY };
    bool hovered = SDL_PointInRectFloat(&mousePos, &state.runButton);

    float pressOffset = (state.runButtonPressed && hovered) ? 2.0f : 0.0f;
    SDL_FRect button = {
        state.runButton.x,
        state.runButton.y + pressOffset,
        state.runButton.w,
        state.runButton.h
    };

    // Soft dark drop shadow underneath the button :>
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_FRect shadow = { button.x + 2.0f, state.runButton.y + 4.0f, button.w, button.h };
    SDL_SetRenderDrawColor(renderer, 10, 12, 35, 180);
    SDL_RenderFillRect(renderer, &shadow);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

    // Minty-green fill that brightens when hovered!
    if (hovered)
        SDL_SetRenderDrawColor(renderer, 75, 225, 155, 255);
    else
        SDL_SetRenderDrawColor(renderer, 50, 195, 130, 255);
    SDL_RenderFillRect(renderer, &button);

    // Crisp outline that glows bright white on hover!
    if (hovered)
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    else
        SDL_SetRenderDrawColor(renderer, 120, 240, 185, 255);
    SDL_RenderRect(renderer, &button);

    // Cute "Play" triangle using 3 GPU vertices
    float triangleX = button.x + 18.0f;
    float triangleY = button.y + 9.0f;
    SDL_Vertex triangle[3] = {
        { { triangleX, triangleY },                 { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f } },
        { { triangleX, triangleY + 14.0f },         { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f } },
        { { triangleX + 12.0f, triangleY + 7.0f },  { 1.0f, 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f } }
    };
    SDL_RenderGeometry(renderer, nullptr, triangle, 3, nullptr, 0);

    // "Run" label next to the triangle
    drawCachedText(state.textEngine, state.uiFont, state.runButtonTextCache, "Run", button.x + 40.0f, button.y + 6.0f, { 255, 255, 255, 255 });
}

// ===================================================================
// Code Pane function
// ===================================================================
void drawCodePane(SDL_Renderer* renderer, EditorState& state)
{
    // Draw Code Pane background
    SDL_SetRenderDrawColor(renderer, 0, 0, 67, 255);
    SDL_RenderFillRect(renderer, &state.codePane);

    // Draggable divider border that lights up when hovered/dragged!
    bool dividerHovered = state.draggingCodePaneDivider || std::abs(state.mousePosX - state.dividerX) <= 6.0f;
    SDL_FRect border = { state.dividerX, 0.0f, 2.0f, state.windowHeight };
    SDL_SetRenderDrawColor(renderer, dividerHovered ? 160 : 50, dividerHovered ? 200 : 60, dividerHovered ? 255 : 120, 255);
    SDL_RenderFillRect(renderer, &border);

    // Draw fixed C++ pane header
    drawCachedText(state.textEngine, state.uiFont, state.codeTitleTextCache, "Generated C++ :3", state.dividerX + 16.0f, 14.0f, { 255, 255, 0, 255 });

    // Rebuild C++ code lines only if blocks actually changed!
    rebuildCodeCacheIfNeeded(state);

    const auto& lines = state.codeCache.displayLines;
    const auto& lineIds = state.codeCache.lineBlockIds;

    float totalCodeHeight = float(lines.size()) * state.lineStep;
    float minCodeScroll = std::min(0.0f, (state.windowHeight - 64.0f) - totalCodeHeight);
    state.codeScrollY = std::clamp(state.codeScrollY, minCodeScroll, 0.0f);

    // Clip code lines below the "Generated C++" header and inside the codePane width
    SDL_Rect codeClip = {
        int(state.dividerX + 2.0f),
        44,
        std::max(0, int(state.codePane.w - 2.0f)),
        std::max(0, int(state.windowHeight - 44.0f)),
    };
    SDL_SetRenderClipRect(renderer, &codeClip);

    // Safely resize cached code line objects (OwnedText cleans up extras)
    if (state.codeLineTextCaches.size() != lines.size())
        state.codeLineTextCaches.resize(lines.size());
    
    float lineY = CODE_LIST_START_Y + state.codeScrollY;
    // Draw every generated line and highlight selected Blocks
    for (int i = 0; i < int(lines.size()); i++)
    {
        const Block* b = findBlock(state, lineIds[i]);
        if (b && b->selected)
        {
            SDL_FRect lineBg = { state.dividerX + 8.0f, lineY - 1.0f, state.windowWidth - state.dividerX - 16.0f, state.lineStep };
            SDL_SetRenderDrawColor(renderer, 70, 78, 115, 255);
            SDL_RenderFillRect(renderer, &lineBg);
        }

        SDL_Color lineColor = (lines[i].rfind("#include", 0) == 0)
            ? SDL_Color{ 160, 225, 255, 255 }
            : SDL_Color{ 255, 255, 255, 255 };

        drawCachedText(state.textEngine, state.codeFont, state.codeLineTextCaches[i], lines[i], state.dividerX + 16.0f, lineY, lineColor);
        lineY += state.lineStep;
    }

    SDL_SetRenderClipRect(renderer, nullptr);

    drawRunButton(renderer, state);
}

// ===================================================================
// Template Pane functions
// ===================================================================
void drawTemplatePane(SDL_Renderer* renderer, EditorState& state)
{
    bool isDeleteZone = (state.draggedId != -1 && state.mousePosX <= state.templatePane.w);

    if (isDeleteZone)
        SDL_SetRenderDrawColor(renderer, 95, 20, 40, 255);
    else
        SDL_SetRenderDrawColor(renderer, 0, 0, 67, 255);
    SDL_RenderFillRect(renderer, &state.templatePane);

    // Draggable right border that lights up on hover/drag :3
    bool dividerHovered = state.draggingTemplatePaneDivider || std::abs(state.mousePosX - state.templatePaneDividerX) <= 6.0f;
    SDL_FRect border = { state.templatePaneDividerX - 2.0f, 0.0f, 2.0f, state.windowHeight };
    SDL_SetRenderDrawColor(renderer, dividerHovered ? 160 : 50, dividerHovered ? 200 : 60, dividerHovered ? 255 : 120, 255);
    SDL_RenderFillRect(renderer, &border);

    SDL_Rect clip = { 0, 0, std::max(0, int(state.templatePane.w - 4.0f)), 44 };
    SDL_SetRenderClipRect(renderer, &clip);
    if (isDeleteZone)
        drawCachedText(state.textEngine, state.uiFont, state.templateHeaderTextCache, "Drop here to delete! :3", 16.0f, 12.0f, { 255, 130, 145, 255 });
    else
        drawCachedText(state.textEngine, state.uiFont, state.templateHeaderTextCache, "Block templates:", 16.0f, 12.0f, { 255, 255, 0, 255 });
    SDL_SetRenderClipRect(renderer, nullptr);
}

void drawTemplatePaneBlocks(SDL_Renderer* renderer, EditorState& state)
{
    if (state.templateBlockTextCaches.size() != state.blockTemplates.size())
        state.templateBlockTextCaches.resize(state.blockTemplates.size());

    SDL_Rect listClip = {
        0,
        44,
        std::max(0, int(state.templatePane.w - 2.0f)),
        std::max(0, int(state.windowHeight - 44.0f))
    };
    // Applying Clip
    SDL_SetRenderClipRect(renderer, &listClip);

    // Draw scaled block rectangles directly from BlockTemplate data!
    for (const BlockTemplate& tmplt : state.blockTemplates)
    {
        // Block body
        SDL_SetRenderDrawColor(renderer, tmplt.color.r, tmplt.color.g, tmplt.color.b, tmplt.color.a);
        SDL_RenderFillRect(renderer, &tmplt.sidebarRect);
    }

    // Draw template labels scaled by `templateScale` so nothing overflows :D
    float scale = state.templateScale;
    SDL_SetRenderScale(renderer, scale, scale);

    // SDL3 multiplies clip_rect by render scale => divide by `scale` to keep the same screen box :D
    SDL_Rect scaledClip = {
        0,
        int(std::ceil(44.0f / scale)),
        std::max(0, int(std::floor((state.templatePane.w - 2.0f) / scale))),
        std::max(0, int(std::floor((state.windowHeight - 44.0f) / scale)))
    };
    SDL_SetRenderClipRect(renderer, &scaledClip);

    for (int i = 0; i < int(state.blockTemplates.size()); i++)
    {
        const BlockTemplate& tmplt = state.blockTemplates[i];
        float textX = (tmplt.sidebarRect.x / state.templateScale) + 12.0f;
        float textY = (tmplt.sidebarRect.y / state.templateScale) + 14.0f;
        drawCachedText(state.textEngine, state.blockFont, state.templateBlockTextCaches[i], tmplt.previewLabel, textX, textY, { 255, 255, 255, 255 });
    }
    
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderClipRect(renderer, nullptr);
}

// Create/update cached TTF_Text objects for each static part & editable pills
// (also measures exact pixel positions and auto-fits the Block's width! :D)
static void syncBlockVisualParts(Block& b, TTF_TextEngine* textEngine, TTF_Font* font)
{
    if (!textEngine || !font)
        return;

    std::vector<std::string> staticStrings;
    splitFormatParts(b.codeFormat, staticStrings);

    // Create static text objects once
    if (b.staticTexts.size() != staticStrings.size())
    {
        b.staticTexts.clear();
        b.staticTexts.resize(staticStrings.size());

        for (int i = 0; i < int(staticStrings.size()); i++)
        {
            if (!staticStrings[i].empty())
            {
                b.staticTexts[i].reset(TTF_CreateText(textEngine, font, staticStrings[i].c_str(), staticStrings[i].size()));
                if (b.staticTexts[i])
                    TTF_SetTextColor(b.staticTexts[i].get(), 255, 255, 255, 255);
            }
        }
    }

    // Create or update text objects of editable argument pills
    if (b.argumentTexts.size() != b.arguments.size())
    {
        b.argumentTexts.clear();
        b.argumentTexts.resize(b.arguments.size());
    }

    for (int i = 0; i < int(b.arguments.size()); i++)
    {
        if (!b.argumentTexts[i])
            b.argumentTexts[i].reset(TTF_CreateText(textEngine, font, b.arguments[i].c_str(), b.arguments[i].size()));
        else
            TTF_SetTextString(b.argumentTexts[i].get(), b.arguments[i].c_str(), b.arguments[i].size());
    }

    // Measure left-to-right and record local offsets relative to (b.rect.x, b.rect.y)
    b.staticLocalX.resize(staticStrings.size());
    b.argumentLocalRects.resize(b.arguments.size());

    float currentX = 12.0f;
    float pillY = (b.kind == BlockKind::Container) ? 8.0f : 10.0f;
    float pillH = 28.0f;

    for (int i = 0; i < int(staticStrings.size()); i++)
    {
        b.staticLocalX[i] = currentX;
        if (b.staticTexts[i])
        {
            int w = 0, h = 0;
            if (TTF_GetTextSize(b.staticTexts[i].get(), &w, &h))
                currentX += float(w);
        }

        if (i < int(b.arguments.size()))
        {
            currentX += 4.0f;
            int argumentW = 0, argumentH = 0;
            if (b.argumentTexts[i] && !b.arguments[i].empty())
                TTF_GetTextSize(b.argumentTexts[i].get(), &argumentW, &argumentH);

            float pillW = std::max(26.0f, float(argumentW) + 12.0f);
            b.argumentLocalRects[i] = { currentX, pillY, pillW, pillH };
            currentX += pillW + 4.0f;
        }
    }

    b.rect.w = std::max(60.0f, currentX + 12.0f);
    b.partsNeedToUpdate = false;
}

static void drawSingleBlock(SDL_Renderer* renderer, EditorState& state, Block& b)
{
    if (b.partsNeedToUpdate)
        syncBlockVisualParts(b, state.textEngine, state.blockFont);

    // Camera-shifted view :)
    SDL_FRect camRect = { b.rect.x - state.camX, b.rect.y - state.camY, b.rect.w, b.rect.h };
    SDL_SetRenderDrawColor(renderer, b.color.r, b.color.g, b.color.b, b.color.a);

    if (b.kind == BlockKind::Container)
    {
        // Draw C-shape out of 3 filled rectangles: Header + Left Spine + Footer
        SDL_FRect header = { camRect.x, camRect.y, camRect.w, CONTAINER_HEADER_H };
        SDL_FRect spine =  { camRect.x, camRect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
        SDL_FRect footer = { camRect.x, camRect.y + CONTAINER_HEADER_H + b.innerHeight, camRect.w, CONTAINER_FOOTER_H };

        SDL_RenderFillRect(renderer, &header);
        SDL_RenderFillRect(renderer, &spine);
        SDL_RenderFillRect(renderer, &footer);

        if (b.selected)
        {
            // Seamless C-shaped outline from 9 connected points! THis iS EPIC!!!
            float x = camRect.x, y = camRect.y, w = camRect.w, h = camRect.h; // just for convenience
            SDL_FPoint outline[9] = {
                { x, y },
                { x + w, y },
                { x + w, y + CONTAINER_HEADER_H },
                { x + CONTAINER_SPINE_W, y + CONTAINER_HEADER_H },
                { x + CONTAINER_SPINE_W, y + h - CONTAINER_FOOTER_H },
                { x + w, y + h - CONTAINER_FOOTER_H },
                { x + w, y + h },
                { x, y + h },
                { x, y }
            };
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderLines(renderer, outline, 9);
        }
    }
    else
    {
        SDL_RenderFillRect(renderer, &camRect);

        // White outline if selected
        if (b.selected)
        {
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderRect(renderer, &camRect);
        }
    }

    // Draw static text segments + editable argument pills
    float textOffsetY = (b.kind == BlockKind::Container) ? 12.0f : 14.0f;

    for (int i = 0; i < int(b.staticTexts.size()); i++)
    {
        if (b.staticTexts[i])
            TTF_DrawRendererText(b.staticTexts[i].get(), camRect.x + b.staticLocalX[i], camRect.y + textOffsetY);
    }

    for (int i = 0; i < int(b.argumentLocalRects.size()); i++)
    {
        const SDL_FRect& localPill = b.argumentLocalRects[i];
        SDL_FRect pill = { camRect.x + localPill.x, camRect.y + localPill.y, localPill.w, localPill.h };
        bool isEditingThis = (state.editingBlockId == b.id && state.editingArgumentIndex == i);

        if (isEditingThis)
        {
            // Bright white active input box + cyan focus border
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderFillRect(renderer, &pill);
            SDL_SetRenderDrawColor(renderer, 90, 220, 255, 255);
            SDL_RenderRect(renderer, &pill);

            if (b.argumentTexts[i])
            {
                TTF_SetTextColor(b.argumentTexts[i].get(), 20, 24, 55, 255);
                TTF_DrawRendererText(b.argumentTexts[i].get(), pill.x + 6.0f, camRect.y + textOffsetY);
            }

            // Blinking caret at the `editingCursorPos`
            if (((SDL_GetTicks() - state.cursorResetTick) / 500) % 2 == 0)
            {
                int prefixW = 0, prefixH = 0;
                if (state.blockFont && state.editingCursorPos > 0)
                {
                    int clampedPos = std::clamp(state.editingCursorPos, 0, int(b.arguments[i].size()));
                    TTF_GetStringSize(state.blockFont, b.arguments[i].c_str(), size_t(clampedPos), &prefixW, &prefixH);
                }

                float cursorX = pill.x + 6.0f + float(prefixW);
                SDL_FRect cursor = { cursorX, pill.y + 4.0f, 2.0f, pill.h - 8.0f };
                SDL_SetRenderDrawColor(renderer, 20, 24, 55, 255);
                SDL_RenderFillRect(renderer, &cursor);
            }
        }
        else
        {
            // Translucent dark pill with soft white outline
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 15, 18, 45, 140);
            SDL_RenderFillRect(renderer, &pill);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 140);
            SDL_RenderRect(renderer, &pill);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);

            if (b.argumentTexts[i])
            {
                TTF_SetTextColor(b.argumentTexts[i].get(), 255, 255, 255, 255);
                TTF_DrawRendererText(b.argumentTexts[i].get(), pill.x + 6.0f, camRect.y + textOffsetY);
            }
        }
    }
}

// ===================================================================
// Block rendering function!
// ===================================================================
void drawBlocks(SDL_Renderer* renderer, EditorState& state)
{
    // Zoom in/out before drawing world-space Blocks
    SDL_SetRenderScale(renderer, state.zoom, state.zoom);

    for (int id : state.zOrder)
    {
        if (state.draggedId != -1 && isInSubtree(state, state.draggedId, id))
            continue; // Drawn on top of sidebars later by drawDraggedStack :)

        if (Block* b = findBlock(state, id))
            drawSingleBlock(renderer, state, *b);
    }

    // Draw a glowing (later with epic bloom) snap preview bar while dragging near a valid slot :D
    if (state.draggedId != -1)
    {
        SnapTarget preview = findSnapTarget(state, state.draggedId);
        if (preview.valid)
        {
            SDL_FRect bar = { preview.previewX - state.camX, preview.previewY - state.camY - 2.0f, preview.previewW, 5.0f };
            SDL_SetRenderDrawColor(renderer, 255, 255, 160, 255);
            SDL_RenderFillRect(renderer, &bar);
        }
    }

    // Reset scale back to 1.0x so UI elements draw at normal screen size!
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);

    // Draw Description bar for last selected/hovered block, or show latest build status :)
    const Block* descBlock = findBlock(state, state.selectedIdLast);
    if (!descBlock)
        descBlock = findBlock(state, state.hoveredId);

    if (!state.buildStatusText.empty() && !state.buildStatusError)
        if (SDL_GetTicks() - state.buildStatusTimestamp > 5000) // Hide status text after 5 seconds :)
            state.buildStatusText.clear();

    if (descBlock)
        drawStatusBar(renderer, state, descBlock->info, {255, 0, 255, 255 });
    else if (!state.buildStatusText.empty())
    {
        SDL_Color statusColor = state.buildStatusError 
            ? SDL_Color{ 255, 110, 120, 255 } 
            : SDL_Color{ 110, 225, 175, 255 };
        drawStatusBar(renderer, state, state.buildStatusText, statusColor);
    }
}

void drawDraggedStack(SDL_Renderer* renderer, EditorState& state)
{
    if (state.draggedId == -1)
        return;

    SDL_SetRenderScale(renderer, state.zoom, state.zoom);

    for (int id : state.zOrder)
    {
        if (isInSubtree(state, state.draggedId, id))
        {
            if (Block* b = findBlock(state, id))
                drawSingleBlock(renderer, state, *b);
        }
    }

    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

#pragma endregion

#pragma region Block Actions

static void startEditingArgument(EditorState& state, int blockId, int argumentIndex)
{
    state.editingBlockId = blockId;
    state.editingArgumentIndex = argumentIndex;

    const Block* b = findBlock(state, blockId);
    if (b && argumentIndex >= 0 && argumentIndex < int(b->arguments.size()))
        state.editingCursorPos = int(b->arguments[argumentIndex].size());

    state.cursorResetTick = SDL_GetTicks();

    if (state.window)
        SDL_StartTextInput(state.window);
}

static void stopEditingArgument(EditorState& state)
{
    if (state.editingBlockId == -1)
        return; // Nothing was being edited -- leave build error/status text alone

    if (state.window)
        SDL_StopTextInput(state.window);

    state.editingBlockId = -1;
    state.editingArgumentIndex = -1;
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
        else
        {
            b->rect.h = BLOCK_HEIGHT;
        }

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
    b.rect = { x, y, 60.0f, (tmplt.kind == BlockKind::Container) ? (CONTAINER_HEADER_H + CONTAINER_MIN_INNER_H + CONTAINER_FOOTER_H) : BLOCK_HEIGHT };

    // Measure exact pixel width immediately so hit-testing & snapping are accurate on frame 1
    if (state.textEngine && state.blockFont)
        syncBlockVisualParts(b, state.textEngine, state.blockFont);
    else
        b.rect.w = std::max(60.0f, float(b.label.size()) * 8.0f + 24.0f);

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

    if (state.textEngine && state.blockFont)
        syncBlockVisualParts(*b, state.textEngine, state.blockFont);

    markCodeNeedToUpdate(state);
}

// Spawn a template block in the middle of the visibe canvas (on double-click only)
static void spawnTemplateInCenter(EditorState& state, int templateIndex)
{
    if (templateIndex < 0 || templateIndex >= int(state.blockTemplates.size()))
        return;

    float centerScreenX = state.templatePane.w + (state.dividerX - state.templatePane.w) * 0.5f;
    float centerScreenY = state.windowHeight * 0.5;
    SDL_FPoint worldCenter = screenToWorld(centerScreenX, centerScreenY, state);

    int newId = spawnBlock(
        state,
        state.blockTemplates[templateIndex],
        worldCenter.x - 100.0f,
        worldCenter.y - (BLOCK_HEIGHT * 0.5f)
    );
    layoutAllBlocks(state);
    bringStackToFront(state, newId);

    for (auto& [id, b] : state.blocks)
        b.selected = (id == newId);

    state.selectedIdLast = newId;
    state.hoveredId = newId;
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

        // OwnedText inside Block automatically frees all TTF_Text* objects on erase! :D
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

// Select Blocks by clicking on the code lines in the Code Pane
static void selectBlockFromCodePane(float clickY, EditorState& state)
{
    rebuildCodeCacheIfNeeded(state);

    float firstLineY = CODE_LIST_START_Y + state.codeScrollY;
    if (clickY < 44.0f || clickY < firstLineY)
        return;

    int row = int((clickY - firstLineY) / state.lineStep);
    if (row < 0 || row >= int(state.codeCache.lineBlockIds.size()))
        return;
    
    int clickedId = state.codeCache.lineBlockIds[row];
    if (clickedId == -1)
        return; // Clicked boilerplate (#include / int main / return 0)

    state.selectedIdLast = -1;
    for (auto& [id, b] : state.blocks)
    {
        bool isMatch = (id == clickedId);
        b.selected = isMatch;
        if (isMatch)
            state.selectedIdLast = id;
    }
}

// Pop clicked Block(s) to front and start dragging it/them
static void startDraggingBlock(EditorState& state, int clickedId, SDL_FPoint worldClickPos)
{
    Block* b = findBlock(state, clickedId);
    if (!b)
        return;

    b->selected = true;
    state.grabOffsetX = worldClickPos.x - b->rect.x;
    state.grabOffsetY = worldClickPos.y - b->rect.y;

    detachFromAbove(state, clickedId);
    layoutAllBlocks(state);
    bringStackToFront(state, clickedId);

    state.draggedId = clickedId;
    state.hoveredId = clickedId;
    state.selectedIdLast = clickedId;
    markCodeNeedToUpdate(state);
}

// Pop only a single Block (and all it contains in {...}) out of a stack
static void startDraggingSingleBlock(EditorState& state, int clickedId, SDL_FPoint worldClickPos)
{
    Block* b = findBlock(state, clickedId);
    if (!b)
        return;

    b->selected = true;
    state.grabOffsetX = worldClickPos.x - b->rect.x;
    state.grabOffsetY = worldClickPos.y - b->rect.y;

    removeBlockAndSpliceItsStack(state, clickedId, false);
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

// Clean up Editor resources & stop worker threads safely before shutting down SDL_ttf
void cleanupEditor(EditorState& state)
{
    stopEditingArgument(state);

    // OwnedText automatically destroys every TTF_Text* when clearing maps/vectors! :D
    state.blocks.clear();
    state.zOrder.clear();

    if (state.runningGameProcess)
    {
        SDL_DestroyProcess(state.runningGameProcess);
        state.runningGameProcess = nullptr;
    }

    destroyCachedText(state.codeTitleTextCache);
    destroyCachedText(state.runButtonTextCache);
    destroyCachedText(state.statusBarTextCache);
    destroyCachedText(state.templateHeaderTextCache);
    state.templateBlockTextCaches.clear();
    state.codeLineTextCaches.clear();

    cancelToolchainDownload(state.setupDownload);
    if (state.setupDownload.mutex)
    {
        SDL_DestroyMutex(state.setupDownload.mutex);
        state.setupDownload.mutex = nullptr;
    }

    destroyCachedText(state.plaqueTitleCache);
    destroyCachedText(state.plaqueButton1Cache);
    destroyCachedText(state.plaqueButton2Cache);
    state.plaqueBodyCaches.clear();
}

#pragma endregion

#pragma region Event Handling

// Left Mouse Button Click DOWN
static void handleLeftMouseDown(const SDL_MouseButtonEvent& button, EditorState& state)
{
    stopEditingArgument(state);

    SetupPlaqueMode plaqueMode = getPlaqueMode(state);
    if (plaqueMode != SetupPlaqueMode::None)
    {
        PlaqueLayout layout = getPlaqueLayout(state, plaqueMode);
        SDL_FPoint clickPos = { button.x, button.y };
        state.plaquePressedButton = 0;
        if (plaqueMode != SetupPlaqueMode::Downloading && SDL_PointInRectFloat(&clickPos, &layout.buttonPrimary))
            state.plaquePressedButton = 1;
        else if (SDL_PointInRectFloat(&clickPos, &layout.buttonSecondary))
            state.plaquePressedButton = 2;
        return;
    }

    SDL_FPoint clickPos = { button.x, button.y };

    // Clicking the bottom status bar clears any leftover error message cleanly :>
    if (SDL_PointInRectFloat(&clickPos, &state.descriptionBar) && !state.buildStatusText.empty())
    {
        state.buildStatusText.clear();
        state.buildStatusError = false;
        return;
    }

    // Reset Block selection if Shift is not being held
    if (!(SDL_GetModState() & SDL_KMOD_SHIFT))
    {
        state.selectedIdLast = -1;
        for (auto& [id, b] : state.blocks)
            b.selected = false;
    }

    // Check click on the Run button
    if (SDL_PointInRectFloat(&clickPos, &state.runButton))
    {
        state.runButtonPressed = true;
        return;
    }

    // If clicked on the codePane divider
    if (button.x <= state.dividerX + 10.0f && button.x >= state.dividerX - 10.0f)
    {
        state.draggingCodePaneDivider = true;
        return;
    }

    // If clicked in the Code Pane zone
    if (button.x >= state.dividerX)
    {
        selectBlockFromCodePane(button.y, state);
        return;
    }

    // If clicked on the Template Pane Divider
    if (std::abs(button.x - state.templatePaneDividerX) <= 10.0f)
    {
        state.draggingTemplatePaneDivider = true;
        return;
    }

    // If clicked in the Template Pane zone
    if (button.x <= state.templatePane.w && button.y >= 44.0f)
    {
        for (int i = int(state.blockTemplates.size()) - 1; i >= 0; i--)
        {
            const SDL_FRect& templateRect = state.blockTemplates[i].sidebarRect;
            if (SDL_PointInRectFloat(&clickPos, &templateRect))
            {
                // Double-click on a template spawns it right in the center!
                if (button.clicks >= 2)
                {
                    state.pendingTemplateIndex = -1;
                    spawnTemplateInCenter(state, i);
                }
                else
                {
                    state.pendingTemplateIndex = i;
                    state.pressMouseX = button.x;
                    state.pressMouseY = button.y;
                }
                break;
            }
        }
        return;
    }
    if (button.x <= state.templatePane.w && button.y < 44.0f) 
        return;

    // If clicked in the canvas zone while holding SPACE: start panning
    if (SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_SPACE])
    {
        state.panning = true;
        return;
    }

    // Check if click hit a Block on the canvas
    SDL_FPoint worldClickPos = screenToWorld(button.x, button.y, state);
    int hitId = findTopBlockAt(state, worldClickPos);
    Block* hitBlock = findBlock(state, hitId);
    if (!hitBlock)
        return;

    // If clicked while holding ALT, open its docs URL instead of dragging
    if (SDL_GetModState() & SDL_KMOD_ALT)
    {
        SDL_OpenURL(hitBlock->docUrl.c_str());
        return;
    }

    // Check if clicked directly inside an editable argument pill
    SDL_FPoint localClick = { worldClickPos.x - hitBlock->rect.x, worldClickPos.y - hitBlock->rect.y };
    for (int i = 0; i < int(hitBlock->argumentLocalRects.size()); i++)
    {
        if (SDL_PointInRectFloat(&localClick, &hitBlock->argumentLocalRects[i]))
        {
            hitBlock->selected = true;
            state.selectedIdLast = hitId;
            startEditingArgument(state, hitId, i);
            return;
        }
    }

    // Select the Block first; only detach & drag once the mouse moves >= 5 px! :D
    hitBlock->selected = true;
    state.selectedIdLast = hitId;
    state.grabOffsetX = worldClickPos.x - hitBlock->rect.x;
    state.grabOffsetY = worldClickPos.y - hitBlock->rect.y;
    state.pendingDragId = hitId;
    state.pendingDragSingle = (button.clicks >= 2); // Double-click-hold extracts 1 single Block!
    state.pressMouseX = button.x;
    state.pressMouseY = button.y;
}

// Left Mouse Button Click UP
static void handleLeftMouseUp(const SDL_MouseButtonEvent& button, EditorState& state)
{
    SetupPlaqueMode plaqueMode = getPlaqueMode(state);
    if (plaqueMode != SetupPlaqueMode::None)
    {
        PlaqueLayout layout = getPlaqueLayout(state, plaqueMode);
        SDL_FPoint releasePos = { button.x, button.y };
        int pressed = state.plaquePressedButton;
        state.plaquePressedButton = 0;

        if (pressed == 1 && plaqueMode != SetupPlaqueMode::Downloading && SDL_PointInRectFloat(&releasePos, &layout.buttonPrimary))
            startToolchainDownload(state.setupDownload);
        else if (pressed == 2 && SDL_PointInRectFloat(&releasePos, &layout.buttonSecondary))
            cancelToolchainDownload(state.setupDownload);
        return;
    }

    state.pendingDragId = -1;
    state.pendingDragSingle = false;
    state.pendingTemplateIndex = -1;

    if (state.runButtonPressed)
    {
        state.runButtonPressed = false;
        SDL_FPoint releasePos = { button.x, button.y };
        if (SDL_PointInRectFloat(&releasePos, &state.runButton))
            triggerBuildAndRun(state);
        return;
    }

    state.draggingTemplatePaneDivider = false;
    state.draggingCodePaneDivider = false;
    state.panning = false;

    if (state.draggedId != -1)
    {
        // Delete the dragged stack if released over the Template Pane :3
        if (button.x <= state.templatePane.w)
            deleteStackById(state, state.draggedId);
        else
            snapDraggedBlock(state);

        state.draggedId = -1;
    }
}

// Mouse move handle
static void handleMouseMotion(const SDL_MouseMotionEvent& motion, EditorState& state)
{
    state.mousePosX = motion.x;
    state.mousePosY = motion.y;

    SDL_FPoint worldMouse = screenToWorld(state.mousePosX, state.mousePosY, state);
    state.worldMouseX = worldMouse.x;
    state.worldMouseY = worldMouse.y;

    // Drag codePane divider
    if (state.draggingCodePaneDivider) 
    {
        state.dividerX = motion.x;
        syncUI(state);
    }

    // Drag templatePane divider
    if (state.draggingTemplatePaneDivider)
    {
        state.templatePaneDividerX = motion.x;
        syncUI(state);
    }

    // Pan camera while panning is active
    if (state.panning)
    {
        state.camX -= motion.xrel / state.zoom;
        state.camY -= motion.yrel / state.zoom;
    }

    // Start dragging a new block out of Template Pane when mouse moves 5+ pixels
    if (state.pendingTemplateIndex != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(motion.x - state.pressMouseX, motion.y - state.pressMouseY);
        if (dist >= 5.0f)
        {
            int templateIndex = state.pendingTemplateIndex;
            state.pendingTemplateIndex = -1;

            if (templateIndex >= 0 && templateIndex < int(state.blockTemplates.size()))
            {
                const SDL_FRect& templateRect = state.blockTemplates[templateIndex].sidebarRect;
                SDL_FPoint worldPressPos = screenToWorld(state.pressMouseX, state.pressMouseY, state);
                float offsetX = (state.pressMouseX - templateRect.x) / state.zoom;
                float offsetY = (state.pressMouseY - templateRect.y) / state.zoom;

                int newId = spawnBlock(
                    state,
                    state.blockTemplates[templateIndex],
                    worldPressPos.x - offsetX,
                    worldPressPos.y - offsetY
                );
                layoutAllBlocks(state);
                bringStackToFront(state, newId);

                for (auto& [id, b] : state.blocks)
                    b.selected = (id == newId);

                state.grabOffsetX = offsetX;
                state.grabOffsetY = offsetY;
                state.draggedId = newId;
                state.hoveredId = newId;
                state.selectedIdLast = newId;
            }
        }
    }
    
    // Start dragging a canvas block once mouse moves 5+ pixel (single block if double-click-held!)
    if (state.pendingDragId != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(motion.x - state.pressMouseX, motion.y - state.pressMouseY);
        if (dist >= 5.0f)
        {
            int pendingId = state.pendingDragId;
            if (Block* pending = findBlock(state, pendingId))
            {
                SDL_FPoint startWorldPos = {
                    pending->rect.x + state.grabOffsetX,
                    pending->rect.y + state.grabOffsetY
                };

                if (state.pendingDragSingle)
                    startDraggingSingleBlock(state, pendingId, startWorldPos);
                else
                    startDraggingBlock(state, pendingId, startWorldPos);
            }
            state.pendingDragId = -1;
            state.pendingDragSingle = false;
        }
    }

    // Move dragged Block & re-layout its attached stack
    if (Block* dragged = findBlock(state, state.draggedId))
    {
        dragged->rect.x = state.worldMouseX - state.grabOffsetX;
        dragged->rect.y = state.worldMouseY - state.grabOffsetY;
        layoutAllBlocks(state);
        markCodeNeedToUpdate(state); // Keeps Y-order in Code Pane synced live while dragging!
    }

    // Show description on Hover (only in the canvas zone between Template Pane and Code Pane)
    state.hoveredId = -1;
    if (state.mousePosX > state.templatePane.w && state.mousePosX < state.dividerX)
        state.hoveredId = findTopBlockAt(state, screenToWorld(state.mousePosX, state.mousePosY, state));
}

// Mouse Wheel handle
static void handleMouseWheel(const SDL_MouseWheelEvent& wheel, EditorState& state)
{
    if (getPlaqueMode(state) != SetupPlaqueMode::None) 
        return;

    // Template Pane Scroll when mouse is over the left sidebar
    if (wheel.mouse_x <= state.templatePane.w)
    {
        state.templateScrollY += wheel.y * 32.0f;
        syncTemplatePane(state);
        return;
    }

    // Code Pane Scroll when the mouse is over the right sidebar
    if (wheel.mouse_x >= state.dividerX)
    {
        state.codeScrollY += wheel.y * 32.0f;
        return;
    }

    // Zoom only works in the Blocks canvas zone
    SDL_FPoint canvasBeforeZoom = screenToWorld(wheel.mouse_x, wheel.mouse_y, state);
    state.zoom = std::clamp(state.zoom + wheel.y * 0.1f, 0.25f, 2.5f);

    // Keep the mouse anchored to the same canvas point after zoom :>
    state.camX = canvasBeforeZoom.x - wheel.mouse_x / state.zoom;
    state.camY = canvasBeforeZoom.y - wheel.mouse_y / state.zoom;
}

// Keyboard Key DOWN handle (text editing, block deletion, hotkeys!)
static void handleKeyDown(const SDL_KeyboardEvent& key, EditorState& state)
{
    SetupPlaqueMode plaqueMode = getPlaqueMode(state);
    if (plaqueMode != SetupPlaqueMode::None)
    {
        if (key.key == SDLK_ESCAPE)
            cancelToolchainDownload(state.setupDownload);
        else if ((key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) && plaqueMode != SetupPlaqueMode::Downloading)
            startToolchainDownload(state.setupDownload);
        return;
    }

    // If currently typing inside a pill box, handle text-editing keys first
    if (state.editingBlockId != -1)
    {
        Block* b = findBlock(state, state.editingBlockId);
        if (!b || state.editingArgumentIndex < 0 || state.editingArgumentIndex >= int(b->arguments.size()))
        {
            stopEditingArgument(state);
            return;
        }

        std::string& argument = b->arguments[state.editingArgumentIndex];
        state.editingCursorPos = std::clamp(state.editingCursorPos, 0, int(argument.size()));

        switch (key.key)
        {
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_ESCAPE:
            stopEditingArgument(state);
            break;

        case SDLK_LEFT:
            state.editingCursorPos = moveCursorLeftUtf8(argument, state.editingCursorPos);
            state.cursorResetTick = SDL_GetTicks();
            break;

        case SDLK_RIGHT:
            state.editingCursorPos = moveCursorRightUtf8(argument, state.editingCursorPos);
            state.cursorResetTick = SDL_GetTicks();
            break;

        case SDLK_HOME:
            state.editingCursorPos = 0;
            state.cursorResetTick = SDL_GetTicks();
            break;

        case SDLK_END:
            state.editingCursorPos = int(argument.size());
            state.cursorResetTick = SDL_GetTicks();
            break;

        case SDLK_BACKSPACE:
            if (SDL_GetModState() & SDL_KMOD_CTRL)
            {
                argument.clear();
                state.editingCursorPos = 0;
            }
            else
            {
                int prevPos = moveCursorLeftUtf8(argument, state.editingCursorPos);
                if (prevPos < state.editingCursorPos)
                {
                    argument.erase(prevPos, state.editingCursorPos - prevPos);
                    state.editingCursorPos = prevPos;
                }
            }
            b->label = buildBlockCode(b->codeFormat, b->arguments);
            b->partsNeedToUpdate = true;
            markCodeNeedToUpdate(state);
            state.cursorResetTick = SDL_GetTicks();
            break;

        case SDLK_DELETE:
            if (SDL_GetModState() & SDL_KMOD_CTRL)
            {
                argument.clear();
                state.editingCursorPos = 0;
            }
            else
            {
                int nextPos = moveCursorRightUtf8(argument, state.editingCursorPos);
                if (nextPos > state.editingCursorPos)
                    argument.erase(state.editingCursorPos, nextPos - state.editingCursorPos);
            }
            b->label = buildBlockCode(b->codeFormat, b->arguments);
            b->partsNeedToUpdate = true;
            markCodeNeedToUpdate(state);
            state.cursorResetTick = SDL_GetTicks();
            break;

        case SDLK_TAB:
            if (!b->arguments.empty())
            {
                int dir = (SDL_GetModState() & SDL_KMOD_SHIFT) ? -1 : 1;
                int count = int(b->arguments.size());
                state.editingArgumentIndex = (state.editingArgumentIndex + dir + count) % count;
                state.editingCursorPos = int(b->arguments[state.editingArgumentIndex].size());
                state.cursorResetTick = SDL_GetTicks();
            }
            break;

        case SDLK_V:
            if (SDL_GetModState() & SDL_KMOD_CTRL)
            {
                char* clip = SDL_GetClipboardText();
                if (clip)
                {
                    std::string pasted;
                    for (const char* p = clip; *p; p++)
                        if (static_cast<unsigned char>(*p) >= 32)
                            pasted.push_back(*p);
                    SDL_free(clip);

                    argument.insert(state.editingCursorPos, pasted);
                    state.editingCursorPos += int(pasted.size());
                    b->label = buildBlockCode(b->codeFormat, b->arguments);
                    b->partsNeedToUpdate = true;
                    markCodeNeedToUpdate(state);
                    state.cursorResetTick = SDL_GetTicks();
                }
            }
            break;
        }
        return; // Don't delete blocks or spawn templates while typing :3
    }

    if (key.repeat)
        return;

    const char* spawnTemplateId = nullptr;

    switch (key.key)
    {
        case SDLK_1: spawnTemplateId = "cpp.var_int"; break;
        case SDLK_2: spawnTemplateId = "cpp.assign"; break;
        case SDLK_3: spawnTemplateId = "cpp.add_assign"; break;
        case SDLK_BACKSPACE: deleteSelectedBlocks(state, false); break; // Delete single Block and splice its stack
        case SDLK_DELETE:    deleteSelectedBlocks(state, true);  break; // Delete Block with its contents and splice its stack
        case SDLK_R:
            if (SDL_GetModState() & SDL_KMOD_CTRL)
                triggerBuildAndRun(state);
            break;
    }

    if (spawnTemplateId)
    {
        if (const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, spawnTemplateId))
        {
            spawnBlock(state, *tmplt, state.worldMouseX, state.worldMouseY);
            layoutAllBlocks(state);
        }
    }
}

// Handle typed characters while editing a Block's argument pill
static void handleTextInput(const SDL_TextInputEvent& textEvent, EditorState& state)
{
    Block* b = findBlock(state, state.editingBlockId);
    if (!b)
        return;

    if (state.editingArgumentIndex < 0 || state.editingArgumentIndex >= int(b->arguments.size()))
        return;

    // Filter out control characters (Enter/Tab)
    std::string clean;
    for (const char* p = textEvent.text; p && *p; p++)
        if (static_cast<unsigned char>(*p) >= 32)
            clean.push_back(*p);

    if (clean.empty())
        return;

    std::string& argument = b->arguments[state.editingArgumentIndex];
    state.editingCursorPos = std::clamp(state.editingCursorPos, 0, int(argument.size()));
    argument.insert(state.editingCursorPos, clean);
    state.editingCursorPos += int(clean.size());
    state.cursorResetTick = SDL_GetTicks();

    b->label = buildBlockCode(b->codeFormat, b->arguments);
    b->partsNeedToUpdate = true;
    markCodeNeedToUpdate(state);
}

// ===================================================================
// Event handle function :p
// ===================================================================
bool handleEvent(const SDL_Event& event, EditorState& state)
{
    switch (event.type)
    {
    case SDL_EVENT_QUIT:
        return false;

    case SDL_EVENT_WINDOW_RESIZED:
        state.windowWidth = float(event.window.data1);
        state.windowHeight = float(event.window.data2);
        syncUI(state);
        break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT)
            handleLeftMouseDown(event.button, state);
        else if (event.button.button == SDL_BUTTON_MIDDLE) // Pan on Middle Mouse Button click
            state.panning = true;
        break;

    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT)
            handleLeftMouseUp(event.button, state);
        else if (event.button.button == SDL_BUTTON_MIDDLE)
            state.panning = false;
        break;

    case SDL_EVENT_MOUSE_MOTION:
        handleMouseMotion(event.motion, state);
        break;

    case SDL_EVENT_MOUSE_WHEEL:
        handleMouseWheel(event.wheel, state);
        break;

    case SDL_EVENT_KEY_DOWN:
        handleKeyDown(event.key, state);
        break;

    case SDL_EVENT_TEXT_INPUT:
        handleTextInput(event.text, state);
        break;
    }

    return true;
}

#pragma endregion