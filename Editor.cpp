#include "Editor.h"
#include "Compiler.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <SDL3_ttf/SDL_ttf.h>

#pragma region Constant Expressions

// Block dimensions with constant expressions (No runtime memory needed for allocation, because the values are baked into compiled machine code)
constexpr float BLOCK_HEIGHT = 48.0f;
constexpr float CONTAINER_HEADER_H = 44.0f;
constexpr float CONTAINER_SPINE_W = 24.0f;
constexpr float CONTAINER_FOOTER_H = 20.0f;
constexpr float CONTAINER_MIN_INNER_H = 40.0f;

#pragma endregion

#pragma region Helpers

// Convert screen pixel coords into world canvas coords (accounting for zoom & camera!)
static SDL_FPoint screenToWorld(float screenX, float screenY, const EditorState& state)
{
    return { screenX / state.zoom + state.camX, screenY / state.zoom + state.camY };
}

// Find Block's current vector array index using its unique ID, or return -1 if it doesn't exist :D
static int findBlockIndexById(const EditorState& state, int id)
{
    if (id == -1)
        return -1;

    for (int i = 0; i < int(state.blocks.size()); i++)
        if (state.blocks[i].id == id)
            return i;

    return -1;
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
            return true; // `True` means that block shouldn't be snapped

        int index = findBlockIndexById(state, loopedId);
        if (index == -1)
            break; // This block don't have any index position yet, so it is not in a subTree and don't have anything inside itself
        // If this block has an index position, then check if it has any children
        if (state.blocks[index].firstChildId != -1 && isInSubtree(state, state.blocks[index].firstChildId, searchId))
            return true; // If this block have any children, then it must be in a subtree

        loopedId = state.blocks[index].nextId; // Proceed checks for the next block inside the rootId
    }
    return false;
}

// Walk upward through `prevId` and `parentId` to find the top-most floating Block of the stack
static int findRootId(const EditorState& state, int blockId)
{
    int loopedId = blockId;
    while (loopedId != -1)
    {
        int index = findBlockIndexById(state, loopedId);
        if (index == -1)
            break;

        if (state.blocks[index].prevId != -1)
            loopedId = state.blocks[index].prevId;
        else if (state.blocks[index].parentId != -1)
            loopedId = state.blocks[index].parentId;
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
        int index = findBlockIndexById(state, loopedId);
        if (index == -1 || state.blocks[index].nextId == -1)
            return loopedId;
        loopedId = state.blocks[index].nextId;
    }
    return blockId;
}

// Check whether a world coordinate touches Block's solid body
static bool hitTestBlock(const Block& b, SDL_FPoint worldPos)
{
    // If this is a regular block, then just check the basic rect hit
    if (b.kind == BlockKind::Statement)
        return SDL_PointInRectFloat(&worldPos, &b.rect);

    // If this is a Container, then check hit on the Header, Left Spine and Footer
    SDL_FRect header = { b.rect.x, b.rect.y, b.rect.w, CONTAINER_HEADER_H };
    SDL_FRect spine = { b.rect.x, b.rect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
    SDL_FRect footer = { b.rect.x, b.rect.y + CONTAINER_HEADER_H + b.innerHeight, b.rect.w, CONTAINER_FOOTER_H };

    return SDL_PointInRectFloat(&worldPos, &header)
        || SDL_PointInRectFloat(&worldPos, &spine)
        || SDL_PointInRectFloat(&worldPos, &footer);
}

// Check Blocks top-to-bottom (back of vector first) and return the hit index, or -1 if none!
static int findTopBlockAt(const EditorState& state, SDL_FPoint worldPos)
{
    for (int i = int(state.blocks.size()) - 1; i >= 0; i--)
    {
        if ( hitTestBlock(state.blocks[i], worldPos) )
            return i;
    }

    return -1;
}

// Split `format` at every "{}" into static pieces 
// (always returns args.size() + 1 strings!)
static void splitFormatParts(const std::string& format, std::vector<std::string>& outStaticParts)
{
    outStaticParts.clear();
    size_t pos = 0;
    while (true)
    {
        size_t found = format.find("{}", pos);
        if (found == std::string::npos)
        {
            outStaticParts.push_back(format.substr(pos));
            break;
        }
        outStaticParts.push_back(format.substr(pos, found - pos));
        pos = found + 2;
    }
}

// Plugs `argmunets` into `format`s "{}" placeholders to build the C++ line
static std::string buildBlockCode(const std::string& format, const std::vector<std::string>& arguments)
{
    std::vector<std::string> parts;
    splitFormatParts(format, parts);

    std::string result = parts[0];
    for (int i = 0; i < int(arguments.size()) && (i + 1) < int(parts.size()); i++)
    {
        result += arguments[i];
        result += parts[i + 1];
    }
    return result;
}

// Free all cached SDL_ttf text objects owned by a Block
static void destroyBlockTexts(Block& b)
{
    for (TTF_Text* text : b.staticTexts)
        if (text) TTF_DestroyText(text);
    b.staticTexts.clear();

    for (TTF_Text* text : b.argumentTexts)
        if (text) TTF_DestroyText(text);
    b.argumentTexts.clear();
}

static int moveCursorLeftUtf8(const std::string& string, int pos)
{
    if (pos <= 0)
        return 0;
    pos--;
    while (pos > 0 && (static_cast<unsigned char>(string[pos]) & 0xC0) == 0x80)
        pos--;
    return pos;
}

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

// Remove the last UTF-8 character from a string (for Backspace :3)
static void eraseLastUtf8Char(std::string& string)
{
    while (!string.empty() && (static_cast<unsigned char>(string.back()) & 0xC0) == 0x80)
        string.pop_back();
    if (!string.empty())
        string.pop_back();
}

struct SnapTarget
{
    bool valid = false;
    int targetId = -1;
    bool insideContainer = false; // True means snap inside Container; False means snap underneath it
    float previewX = 0.0f;
    float previewY = 0.0f;
    float previewW = 160.0f;
    float bestDist = 999999.0f; // de beeg numba! :3
};

// Find the closest valid place to snap 'draggedId' (either inside a Container block or below any block
static SnapTarget findSnapTarget(const EditorState& state, int draggedId)
{
    SnapTarget best; // "Best possible snap position"!
    int draggedIndex = findBlockIndexById(state, draggedId);
    if (draggedIndex == -1)
        return best;

    const Block& dragged = state.blocks[draggedIndex];

    for (const Block& target : state.blocks)
    {
        // Never snap to itself or any block attached inside/below
        if (isInSubtree(state, draggedId, target.id))
            continue;

        // 1. Check snapping INSIDE a Container
        if (target.kind == BlockKind::Container)
        {
            float snapX = target.rect.x + CONTAINER_SPINE_W;
            float snapY = target.rect.y + CONTAINER_HEADER_H;
            float dx = std::abs(dragged.rect.x - snapX);
            float dy = std::abs(dragged.rect.y - snapY);

            if (dx < 40.0f && dy < 28.0f && (dx + dy) < best.bestDist)
                best = { true, target.id, true, snapX, snapY, std::max(120.0f, target.rect.w - CONTAINER_SPINE_W), dx + dy };
        }

        // 2. Check snapping BELOW any Block
        float snapX = target.rect.x;
        float snapY = target.rect.y + target.rect.h;
        float dx = std::abs(dragged.rect.x - snapX);
        float dy = std::abs(dragged.rect.y - snapY);

        if (dx < 40.0f && dy < 28.0f && (dx + dy) < best.bestDist)
            best = { true, target.id, false, snapX, snapY, target.rect.w, dx + dy };
    }

    return best;
}

static void destroyCachedText(CachedText& cache)
{
    if (cache.obj)
    {
        TTF_DestroyText(cache.obj);
        cache.obj = nullptr;
    }
    cache.text.clear();
}

static void drawCachedText(TTF_TextEngine* engine, TTF_Font* font, CachedText& cache, const std::string& text, float x, float y, SDL_Color color)
{
    if (!engine || !font || text.empty())
        return;

    if (!cache.obj)
    {
        cache.obj = TTF_CreateText(engine, font, text.c_str(), text.size());
        cache.text = text;
    }
    else if (cache.text != text)
    {
        TTF_SetTextString(cache.obj, text.c_str(), text.size());
        cache.text = text;
    }

    if (cache.obj)
    {
        TTF_SetTextColor(cache.obj, color.r, color.g, color.b, color.a);
        TTF_DrawRendererText(cache.obj, x, y);
    }
}

static SetupPlaqueMode getPlaqueMode(EditorState& state)
{
    if (!state.setupDownload.mutex)
        return SetupPlaqueMode::None;
    SDL_LockMutex(state.setupDownload.mutex);
    SetupPlaqueMode mode = state.setupDownload.mode;
    SDL_UnlockMutex(state.setupDownload.mutex);
    return mode;
}

// Returns indices of all root stacks sortedd top-to-bottom by their Y position
static std::vector<int> getSortedRootIndices(const EditorState& state)
{
    // Sorting is in range of rootIndices.begin (first) position and rootIndices.end (last position)
    // [&]... is called the lambda expression. 
    // It's used as a short unnamed (undefined) function to not define a separate named function outside this place
    // it actually consists of all the parts of a basic function -> [](`parameter list`) {`body`;}  <- semicolons are used in the body
    // the symbol in square brackets is called the capture clause, it defines what this unnamed function may access from outside
    // & -- specifies that this function may read and modify any local variable from the outside function: drawCodePane(SDL_Renderer*, EditorState&)
    // indexA and indexB are the values from the sortedIndices, that the std::sort decides to compare
    // std::sort picks values based on the Introsort algorithm, for example: indexA = rootIndices[1]; indexB = rootIndices[0]
    // `return` sends True or False from the lambda back to the std::sort
    // True tells std::sort: "indexA belongs Before indexB in the final sorted list" (and False means it does not)
    std::vector<int> rootIndices;
    for (int i = 0; i < int(state.blocks.size()); i++)
        if (state.blocks[i].prevId == -1 && state.blocks[i].parentId == -1)
            rootIndices.push_back(i);

    std::sort(rootIndices.begin(), rootIndices.end(), [&](int indexA, int indexB) {
        return state.blocks[indexA].rect.y < state.blocks[indexB].rect.y;
        });

    return rootIndices;
}

// Recursively walk a Block chain and push indented C++ lines + matching Block IDs
static void collectCodeLines(const EditorState& state, int startId, int indent, std::vector<std::string>& outLines, std::vector<int>& outIds)
{
    std::string pad(indent * 2, ' ');
    int loopedId = startId;

    while (loopedId != -1)
    {
        int index = findBlockIndexById(state, loopedId);
        if (index == -1)
            break;

        const Block& b = state.blocks[index];

        if (b.kind == BlockKind::Container)
        {
            outLines.push_back(pad + b.label + " {");
            outIds.push_back(b.id);

            if (b.firstChildId != -1)
                collectCodeLines(state, b.firstChildId, indent + 1, outLines, outIds);

            outLines.push_back(pad + "}");
            outIds.push_back(b.id);
        }
        else
        {
            outLines.push_back(pad + b.label);
            outIds.push_back(b.id);
        }

        loopedId = b.nextId;
    }
}

// Build the full compilable C++ file string from all connected Block trees
static std::string generateCppSource(const EditorState& state)
{
    std::vector<int> rootIndices = getSortedRootIndices(state);
    std::vector<std::string> lines;
    std::vector<int> dummyIds;

    for (int rootIndex : rootIndices)
        collectCodeLines(state, state.blocks[rootIndex].id, 1, lines, dummyIds);

    std::string source =
        "#include <raylib.h>\n\n"
        "// Auto-added by CuteeBlocks!: makes every game window resizable & fullscreenable (F11 / Alt+Enter)!\n"
        "static bool cuteWindowShouldClose() {\n"
        "  if (IsKeyPressed(KEY_F11) || (IsKeyPressed(KEY_ENTER) && (IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT))))\n"
        "    ToggleBorderlessWindowed();\n"
        "  return WindowShouldClose();\n"
        "}\n"
        "#define WindowShouldClose cuteWindowShouldClose\n\n"
        "int main() {\n"
        "  SetConfigFlags(FLAG_WINDOW_RESIZABLE);\n";

    for (const std::string& line : lines)
        source += line + "\n";

    source += "  return 0;\n}\n";
    return source;
}

// Compile the current Block tree into 'Your Project/Game.exe' and launches it!
static void triggerBuildAndRun(EditorState& state)
{
    ToolchainStatus status = checkToolchainStatus();
    if (!status.hasCompiler || !status.hasRayLib)
    {
        if (!state.setupDownload.mutex)
            state.setupDownload.mutex = SDL_CreateMutex();

        SDL_LockMutex(state.setupDownload.mutex);
        state.setupDownload.needCompiler = !status.hasCompiler;
        state.setupDownload.needRaylib = !status.hasRayLib;
        state.setupDownload.folderExists = status.folderExists;
        state.setupDownload.errorMessage.clear();
        state.setupDownload.finishedSuccess = false;
        state.setupDownload.mode = SetupPlaqueMode::ConfirmDownload;
        SDL_UnlockMutex(state.setupDownload.mutex);
        return;
    }

    std::string cppSource = generateCppSource(state);
    BuildResult result = buildAndRunCpp(cppSource, state.runningGameProcess);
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

// Update templatePane width; Scale template blocks so that they don't stick out :3
static void syncTemplatePane(EditorState& state)
{
    float minW = 140.0f;
    float maxW = std::max(minW, std::min(state.windowWidth * 0.45f, state.dividerX - 120.0f));
    state.templatePaneDividerX = std::clamp(state.templatePaneDividerX, minW, maxW);
    state.templatePane = { 0.0f, 0.0f, state.templatePaneDividerX, state.windowHeight };

    // Measure the widest template block using `blockFont`
    float maxNaturalW = 60.0f;
    for (const Block& b : state.templatePaneBlocks)
    {
        int textW = 0, textH = 0;
        if (state.blockFont && TTF_GetStringSize(state.blockFont, b.label.c_str(), b.label.size(), &textW, &textH))
            maxNaturalW = std::max(maxNaturalW, std::max(60.0f, float(textW) + 24.0f));
        else
            maxNaturalW = std::max(maxNaturalW, std::max(60.0f, float(b.label.size()) * 9.5f + 24.0f));
    }

    // Shrink templateScale proportionally if templatePane becomes narrower than the widest block :o
    float availableW = std::max(40.0f, state.templatePane.w - 32.0f);
    state.templateScale = std::min(1.0f, availableW / maxNaturalW);

    // Calculate total height of the list
    float totalHeight = float(state.templatePaneBlocks.size()) * 52.0f * state.templateScale;
    float visibleHeight = std::max(0.0f, state.windowHeight - 52.0f);
    float minScroll = std::min(0.0f, visibleHeight - totalHeight);
    state.templateScrollY = std::clamp(state.templateScrollY, minScroll, 0.0f);

    float drawY = 44.0f + state.templateScrollY;
    for (Block& b : state.templatePaneBlocks)
    {
        float naturalW = 60.0f;
        int textW = 0, textH = 0;
        if (state.blockFont && TTF_GetStringSize(state.blockFont, b.label.c_str(), b.label.size(), &textW, &textH))
            naturalW = std::max(60.0f, float(textW) + 24.0f);
        else
            naturalW = std::max(60.0f, float(b.label.size()) * 9.5f + 24.0f);

        b.rect = {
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
    SetupPlaqueMode mode = state.setupDownload.mode;
    bool needCompiler = state.setupDownload.needCompiler;
    bool needRaylib = state.setupDownload.needRaylib;
    bool folderExists = state.setupDownload.folderExists;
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

    // Resize body texts & draw lines
    while (state.plaqueBodyCaches.size() > bodyLines.size())
    {
        destroyCachedText(state.plaqueBodyCaches.back());
        state.plaqueBodyCaches.pop_back();
    }
    if (state.plaqueBodyCaches.size() < bodyLines.size())
        state.plaqueBodyCaches.resize(bodyLines.size());

    float lineY = layout.box.y + 60.0f;
    for (int i = 0; i < int(bodyLines.size()); i++)
    {
        if (!bodyLines[i].empty())
        {
            drawCachedText(state.textEngine, state.uiFont, state.plaqueBodyCaches[i], bodyLines[i], textX, lineY, { 235, 240, 255, 255 });
        }
        lineY += (mode == SetupPlaqueMode::Downloading) ? 60.0f : 24.0f;
    }
}

// Drawing Description Bar & Build Status Bar at the bottom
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

    // Cute "Play" triangle using 3 gpu vertices
    float triangleX = button.x + 18.0f;
    float triangleY = button.y + 9.0f;
    SDL_Vertex triangle[3] = {
        { { triangleX, triangleY },{ 1.0f, 1.0f, 1.0f, 1.0f },{ 0.0f, 0.0f } },
        { { triangleX, triangleY + 14.0f },{ 1.0f, 1.0f, 1.0f, 1.0f },{ 0.0f, 0.0f } },
        { { triangleX + 12.0f, triangleY + 7.0f },{ 1.0f, 1.0f, 1.0f, 1.0f },{ 0.0f, 0.0f } }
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

    // Draw fixed C++ header lines
    drawCachedText(state.textEngine, state.uiFont, state.codeTitleTextCache, "Generated C++ :3", state.dividerX + 16.0f, 14.0f, { 255, 255, 0, 255 });

    // Collect root stacks (blocks not attached under or inside anything) and sort roots by Y
    std::vector<int> rootIndices = getSortedRootIndices(state);

    // Generate indented C++ lines from each root stack's tree! :D
    std::vector<std::string> lines;
    state.codeOrder.clear();
    for (int rootIndex : rootIndices)
        collectCodeLines(state, state.blocks[rootIndex].id, 1, lines, state.codeOrder);

    float totalCodeHeight = float(lines.size() + 3) * state.lineStep;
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

    float lineY = 48.0f + state.codeScrollY;

    drawCachedText(state.textEngine, state.codeFont, state.codeIncludeTextCache, "#include <raylib.h>", state.dividerX + 16.0f, lineY, { 160, 225, 255, 255 });
    lineY += state.lineStep;
    drawCachedText(state.textEngine, state.codeFont, state.codeMainTextCache, "int main() {", state.dividerX + 16.0f, lineY, { 255, 255, 255, 255 });
    lineY += state.lineStep;

    // Safely shrink or grow cached code line objects without leaking TTF_Text*
    while (state.codeLineTextCaches.size() > lines.size())
    {
        destroyCachedText(state.codeLineTextCaches.back());
        state.codeLineTextCaches.pop_back();
    }
    if (state.codeLineTextCaches.size() < lines.size())
        state.codeLineTextCaches.resize(lines.size());

    // Draw every generated line and highlight selected Blocks
    for (int i = 0; i < int(lines.size()); i++)
    {
        int blockIndex = findBlockIndexById(state, state.codeOrder[i]);
        if (blockIndex != -1 && state.blocks[blockIndex].selected)
        {
            SDL_FRect lineBg = { state.dividerX + 8.0f, lineY - 1.0f, state.windowWidth - state.dividerX - 16.0f, state.lineStep };
            SDL_SetRenderDrawColor(renderer, 70, 78, 115, 255);
            SDL_RenderFillRect(renderer, &lineBg);
        }

        drawCachedText(state.textEngine, state.codeFont, state.codeLineTextCaches[i], lines[i], state.dividerX + 16.0f, lineY, { 255, 255, 255, 255 });
        lineY += state.lineStep;
    }

    drawCachedText(state.textEngine, state.codeFont, state.codeCloseTextCache, "}", state.dividerX + 16.0f, lineY, {255, 255, 255, 255});
    SDL_SetRenderClipRect(renderer, nullptr);

    drawRunButton(renderer, state);
}

// ===================================================================
// Template Pane function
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
    SDL_FRect border = { state.templatePaneDividerX - 2.0f, 0.0f, 2.0, state.windowHeight };
    SDL_SetRenderDrawColor(renderer, dividerHovered ? 160 : 50, dividerHovered ? 200 : 60, dividerHovered ? 255 : 120, 255);
    SDL_RenderFillRect(renderer, &border);

    SDL_Rect clip = { 0, 0, std::max(0, int(state.templatePane.w - 4.0f)), 44 };
    SDL_SetRenderClipRect(renderer, &clip);
    if (isDeleteZone)
    {
        drawCachedText(state.textEngine, state.uiFont, state.templateHeaderTextCache, "Drop here to delete! :3", 16.0f, 12.0f, { 255, 130, 145, 255 });
    }
    else
    {
        drawCachedText(state.textEngine, state.uiFont, state.templateHeaderTextCache, "Block templates:", 16.0f, 12.0f, { 255, 255, 0, 255 });
    }
    SDL_SetRenderClipRect(renderer, nullptr);
}

void drawTemplatePaneBlocks(SDL_Renderer* renderer, EditorState& state)
{
    if (state.templateBlockTextCaches.size() != state.templatePaneBlocks.size())
    {
        for (CachedText& cachedText : state.templateBlockTextCaches)
            destroyCachedText(cachedText);
        state.templateBlockTextCaches.resize(state.templatePaneBlocks.size());
    }

    SDL_Rect listClip = {
        0,
        44,
        std::max(0, int(state.templatePane.w - 2.0f)),
        std::max(0, int(state.windowHeight - 44.0f))
    };
    // Applying Clip
    SDL_SetRenderClipRect(renderer, &listClip);

    // Draw scaled block rectangles!
    for (const Block& b : state.templatePaneBlocks)
    {
        // Block body
        SDL_SetRenderDrawColor(renderer, b.color.r, b.color.g, b.color.b, b.color.a);
        SDL_RenderFillRect(renderer, &b.rect);
    }

    // Draw template labels scaled by `templateScale` so nothing overflows :D
    float scale = state.templateScale;
    SDL_SetRenderScale(renderer, scale, scale);

    // SDL3 multiplies clip_rect by render scale => dividing by `scale` to keep the same screen box :D
    SDL_Rect scaledClip = {
        0,
        int(std::ceil(44.0f / scale)),
        std::max(0, int(std::floor((state.templatePane.w - 2.0f) / scale))),
        std::max(0, int(std::floor((state.windowHeight - 44.0f) / scale)))
    };
    SDL_SetRenderClipRect(renderer, &scaledClip);

    for (int i = 0; i < int(state.templatePaneBlocks.size()); i++)
    {
        const Block& b = state.templatePaneBlocks[i];
        float textX = (b.rect.x / state.templateScale) + 12.0f;
        float textY = (b.rect.y / state.templateScale) + 14.0f;
        drawCachedText(state.textEngine, state.blockFont, state.templateBlockTextCaches[i], b.label, textX, textY, { 255, 255, 255, 255 });
    }
    
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderClipRect(renderer, nullptr);
}

// Create/update cached TTF_Text objects for each static part & editable pill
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
        for (TTF_Text* text : b.staticTexts)
            if (text) TTF_DestroyText(text);
        b.staticTexts.assign(staticStrings.size(), nullptr);

        for (int i = 0; i < int(staticStrings.size()); i++)
            if (!staticStrings[i].empty())
            {
                b.staticTexts[i] = TTF_CreateText(textEngine, font, staticStrings[i].c_str(), staticStrings[i].size());
                if (b.staticTexts[i])
                    TTF_SetTextColor(b.staticTexts[i], 255, 255, 255, 255);
            }
    }

    // Create or update text objects of editable argument pill 
    if (b.argumentTexts.size() != b.arguments.size())
    {
        for (TTF_Text* text : b.argumentTexts)
            if (text) TTF_DestroyText(text);
        b.argumentTexts.assign(b.arguments.size(), nullptr);
    }

    for (int i = 0; i < int(b.arguments.size()); i++)
    {
        if (!b.argumentTexts[i])
            b.argumentTexts[i] = TTF_CreateText(textEngine, font, b.arguments[i].c_str(), b.arguments[i].size());
        else
            TTF_SetTextString(b.argumentTexts[i], b.arguments[i].c_str(), b.arguments[i].size());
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
            if (TTF_GetTextSize(b.staticTexts[i], &w, &h))
                currentX += float(w);
        }

        if (i < int(b.arguments.size()))
        {
            currentX += 4.0f;
            int argumentW = 0, argumentH = 0;
            if (b.argumentTexts[i] && !b.arguments[i].empty())
                TTF_GetTextSize(b.argumentTexts[i], &argumentW, &argumentH);

            float pillW = std::max(26.0f, float(argumentW) + 12.0f);
            b.argumentLocalRects[i] = { currentX, pillY, pillW, pillH };
            currentX += pillW + 4.0f;
        }
    }

    b.rect.w = std::max(60.0f, currentX + 12.0f);
    b.partsNeedToUpdate = false;
}

static void drawSingleBlock(SDL_Renderer* renderer, const EditorState& state, Block& b, TTF_TextEngine* textEngine, TTF_Font* font)
{
    if (b.partsNeedToUpdate)
        syncBlockVisualParts(b, textEngine, font);

    // Camera-shifted view :)
    SDL_FRect camRect = { b.rect.x - state.camX, b.rect.y - state.camY, b.rect.w, b.rect.h };
    SDL_SetRenderDrawColor(renderer, b.color.r, b.color.g, b.color.b, b.color.a);

    if (b.kind == BlockKind::Container)
    {
        // Draw C-shape out of 3 filled rectangles: Header + Left Spine + Footer
        SDL_FRect header = { camRect.x, camRect.y, camRect.w, CONTAINER_HEADER_H };
        SDL_FRect spine = { camRect.x, camRect.y + CONTAINER_HEADER_H, CONTAINER_SPINE_W, b.innerHeight };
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
            TTF_DrawRendererText(b.staticTexts[i], camRect.x + b.staticLocalX[i], camRect.y + textOffsetY);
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
                TTF_SetTextColor(b.argumentTexts[i], 20, 24, 55, 255);
                TTF_DrawRendererText(b.argumentTexts[i], pill.x + 6.0f, camRect.y + textOffsetY);
            }

            // Blinking caret at the `editingCursorPos`
            if (((SDL_GetTicks() - state.cursorResetTick) / 500) % 2 == 0)
            {
                int prefixW = 0, prefixH = 0;
                if (font && state.editingCursorPos > 0)
                {
                    int clampedPos = std::clamp(state.editingCursorPos, 0, int(b.arguments[i].size()));
                    TTF_GetStringSize(font, b.arguments[i].c_str(), size_t(clampedPos), &prefixW, &prefixH);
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
                TTF_SetTextColor(b.argumentTexts[i], 255, 255, 255, 255);
                TTF_DrawRendererText(b.argumentTexts[i], pill.x + 6.0f, camRect.y + textOffsetY);
            }
        }
    }
}

// ===================================================================
// Block rendering function!
// ===================================================================
void drawBlocks(SDL_Renderer* renderer, EditorState& state, TTF_TextEngine* textEngine, TTF_Font* font)
{
    // Zoom in/out before drawing world-space Blocks
    SDL_SetRenderScale(renderer, state.zoom, state.zoom);

    for (Block& b : state.blocks) // for each b in blocks
    {
        if (state.draggedId != -1 && isInSubtree(state, state.draggedId, b.id))
            continue; // Drawn on top of sidebars later by drawDraggedStack :)

        drawSingleBlock(renderer, state, b, textEngine, font);
    }

    // Draw a glowing (in the future with epic bloom) snap preview bar while dragging near a valid slot :D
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

    // Drawing Description bar for last selected/hovered block, or Drawing latest build status :3
    int descIndex = findBlockIndexById(state, state.selectedIdLast);
    if (descIndex == -1)
        descIndex = findBlockIndexById(state, state.hoveredId);

    if (!state.buildStatusText.empty() && !state.buildStatusError)
        if (SDL_GetTicks() - state.buildStatusTimestamp > 5000) // Hide status text after 5 seconds :)
            state.buildStatusText.clear();

    if (descIndex != -1)
        drawStatusBar(renderer, state, state.blocks[descIndex].info, {255, 0, 255, 255 });
    else if (!state.buildStatusText.empty())
    {
        SDL_Color statusColor = state.buildStatusError 
            ? SDL_Color{ 255, 110, 120, 255 } 
            : SDL_Color{ 110, 225, 175, 255 };
        drawStatusBar(renderer, state, state.buildStatusText, statusColor);
    }
}

void drawDraggedStack(SDL_Renderer* renderer, EditorState& state, TTF_TextEngine* textEngine, TTF_Font* font)
{
    if (state.draggedId == -1)
        return;

    SDL_SetRenderScale(renderer, state.zoom, state.zoom);

    for (Block& b : state.blocks)
        if (isInSubtree(state, state.draggedId, b.id))
            drawSingleBlock(renderer, state, b, textEngine, font);

    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

#pragma endregion

#pragma region Block Actions

static void startEditingArgument(EditorState& state, int blockId, int argumentIndex)
{
    state.editingBlockId = blockId;
    state.editingArgumentIndex = argumentIndex;

    int index = findBlockIndexById(state, blockId);
    if (index != -1 && argumentIndex >= 0 && argumentIndex < int(state.blocks[index].arguments.size()))
        state.editingCursorPos = int(state.blocks[index].arguments[argumentIndex].size());

    state.cursorResetTick = SDL_GetTicks();

    if (state.window)
        SDL_StartTextInput(state.window);
}

static void stopEditingArgument(EditorState& state)
{
    if (state.editingBlockId != -1 && state.window)
        SDL_StopTextInput(state.window);

    state.editingBlockId = -1;
    state.editingArgumentIndex = -1;
    state.buildStatusText.clear();
}

// Update `parentId` for a block and every block snapped below it in the same chain
static void setParentForChain(EditorState& state, int startId, int newParentId)
{
    int loopedId = startId;
    while (loopedId != -1)
    {
        int index = findBlockIndexById(state, loopedId);
        if (index == -1)
            break;

        state.blocks[index].parentId = newParentId;
        loopedId = state.blocks[index].nextId;
    }
}

// Unsnap `blockId` and everything attached to it from the block above
static void detachFromAbove(EditorState& state, int blockId)
{
    int index = findBlockIndexById(state, blockId);
    if (index == -1)
        return;

    int prevId = state.blocks[index].prevId;
    int parentId = state.blocks[index].parentId;

    if (prevId != -1)
    {
        int prevIndex = findBlockIndexById(state, prevId);
        if (prevIndex != -1)
            state.blocks[prevIndex].nextId = -1;
    }
    else if (parentId != -1)
    {
        int parentIndex = findBlockIndexById(state, parentId);
        if (parentIndex != -1 && state.blocks[parentIndex].firstChildId == blockId)
            state.blocks[parentIndex].firstChildId = -1;
    }

    state.blocks[index].prevId = -1;
    setParentForChain(state, blockId, -1);
}

// Remove 'blockId' from its stack while connecting 'above' <-> 'below' so the stack stays whole :D
static void removeBlockAndSpliceItsStack(EditorState& state, int blockId, bool keepInnerChildren)
{
    int index = findBlockIndexById(state, blockId);
    if (index == -1)
        return;

    int prevId = state.blocks[index].prevId;
    int parentId = state.blocks[index].parentId;
    int nextId = state.blocks[index].nextId;
    int childId = state.blocks[index].firstChildId;

    // When Backspace on a Container with blocks inside it
    if (keepInnerChildren && childId != -1)
    {
        int childIndex = findBlockIndexById(state, childId);
        int lowestBlockId = findLowestInChainId(state, childId);
        int lowestBlockIndex = findBlockIndexById(state, lowestBlockId);

        setParentForChain(state, childId, parentId);

        if (childIndex != -1)
            state.blocks[childIndex].prevId = prevId;

        if (prevId != -1)
        {
            int prevIndex = findBlockIndexById(state, prevId);
            if (prevIndex != -1)
                state.blocks[prevIndex].nextId = childId;
        }
        else if (parentId != -1)
        {
            int parentIndex = findBlockIndexById(state, parentId);
            if (parentIndex != -1 && state.blocks[parentIndex].firstChildId == blockId)
                state.blocks[parentIndex].firstChildId = childId;
        }

        if (lowestBlockIndex != -1)
            state.blocks[lowestBlockIndex].nextId = nextId;

        if (nextId != -1)
        {
            int nextIndex = findBlockIndexById(state, nextId);
            if (nextIndex != -1)
                state.blocks[nextIndex].prevId = lowestBlockId;
        }

        state.blocks[index].firstChildId = -1;
    }
    else
    {
        // Connect `nextIndex` block (below) directly to `prevIndex` block (above)
        if (nextId != -1)
        {
            int nextIndex = findBlockIndexById(state, nextId);
            if (nextIndex != -1)
                state.blocks[nextIndex].prevId = prevId;
        }

        if (prevId != -1)
        {
            int prevIndex = findBlockIndexById(state, prevId);
            if (prevIndex != -1)
                state.blocks[prevIndex].nextId = nextId;
        }
        else if (parentId != -1)
        {
            int parentIndex = findBlockIndexById(state, parentId);
            if (parentIndex != -1 && state.blocks[parentIndex].firstChildId == blockId)
                state.blocks[parentIndex].firstChildId = nextId;
        }
    }

    state.blocks[index].prevId = -1;
    state.blocks[index].nextId = -1;
    state.blocks[index].parentId = -1;
}

// Cut all links related to `blockId` so deleting it doesn't leave any leftover IDs
static void unlinkBlockCompletely(EditorState& state, int blockId)
{
    detachFromAbove(state, blockId);

    int index = findBlockIndexById(state, blockId);
    if (index == -1)
        return;

    int nextId = state.blocks[index].nextId;
    int childId = state.blocks[index].firstChildId;

    state.blocks[index].nextId = -1;
    state.blocks[index].firstChildId = -1;

    if (nextId != -1)
    {
        int nextIndex = findBlockIndexById(state, nextId);
        if (nextIndex != -1)
            state.blocks[nextIndex].prevId = -1;
        setParentForChain(state, nextId, -1);
    }

    if (childId != -1)
    {
        int childIndex = findBlockIndexById(state, childId);
        if (childIndex != -1)
            state.blocks[childIndex].prevId = -1;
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
        int index = findBlockIndexById(state, loopedId);
        if (index == -1)
            break;

        if (state.blocks[index].firstChildId != -1)
            collectStackIds(state, state.blocks[index].firstChildId, outIds);

        loopedId = state.blocks[index].nextId;
    }
}

// Move entire connected stack to the back of `state.blocks` so it draws on top
// and ensure that children always draw on top of their Container parent :]
static void bringStackToFront(EditorState& state, int rootId)
{
    std::vector<int> stackIds;
    collectStackIds(state, rootId, stackIds);

    std::vector<Block> moved;
    for (int id : stackIds)
    {
        int index = findBlockIndexById(state, id);
        if (index != -1)
            moved.push_back(state.blocks[index]);
    }

    std::erase_if(state.blocks, [&](const Block& b) {
        return std::find(stackIds.begin(), stackIds.end(), b.id) != stackIds.end();
    });

    for (const Block& b : moved)
        state.blocks.push_back(b);
}

// Recursively position a vertical chain starting at (x, y) and return its total pixel height
static float layoutChain(EditorState& state, int startId, float x, float y)
{
    float totalH = 0.0f;
    int loopedId = startId;

    while (loopedId != -1)
    {
        int index = findBlockIndexById(state, loopedId);
        if (index == -1)
            break;

        state.blocks[index].rect.x = x;
        state.blocks[index].rect.y = y + totalH;

        if (state.blocks[index].kind == BlockKind::Container)
        {
            float innerH = 0.0f;
            if (state.blocks[index].firstChildId != -1)
                innerH = layoutChain(
                    state, 
                    state.blocks[index].firstChildId, 
                    x + CONTAINER_SPINE_W, 
                    y + totalH + CONTAINER_HEADER_H
                );

            innerH = std::max(CONTAINER_MIN_INNER_H, innerH);
            state.blocks[index].innerHeight = innerH;
            state.blocks[index].rect.h = CONTAINER_HEADER_H + innerH + CONTAINER_FOOTER_H;
        }
        else
        {
            state.blocks[index].rect.h = BLOCK_HEIGHT;
        }

        totalH += state.blocks[index].rect.h;
        loopedId = state.blocks[index].nextId;
    }

    return totalH;
}

// Re-calculate positions & heights for every connected stack on the canvas!
void layoutAllBlocks(EditorState& state)
{
    for (int i = 0; i < int(state.blocks.size()); i++)
    {
        if (state.blocks[i].prevId == -1 && state.blocks[i].parentId == -1)
            layoutChain(state, state.blocks[i].id, state.blocks[i].rect.x, state.blocks[i].rect.y);
    }
}

// ===================================================================
// Spawn Blocks function!
// ===================================================================
int spawnBlock(std::vector<Block>& blocks, const BlockTemplate& tmplt, EditorState& state, float x, float y)
{
    std::string combinedLabel = buildBlockCode(tmplt.codeFormat, tmplt.defaultArguments);
    // Fit Block width to its label text: 8px per char + 12px padding on each side, min 60px!
    float widthAutoFitting = std::max(60.0f, float(combinedLabel.size()) * 8.0f + 24.0f);

    Block b{};
    b.rect = { x, y, widthAutoFitting, BLOCK_HEIGHT };
    b.color = tmplt.color;
    b.label = combinedLabel;
    b.codeFormat = tmplt.codeFormat;
    b.arguments = tmplt.defaultArguments;
    b.info = tmplt.info;
    b.docUrl = tmplt.docUrl;
    b.id = state.nextId++;
    b.kind = tmplt.kind;

    blocks.push_back(b);
    return b.id;
}

void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments)
{
    int index = findBlockIndexById(state, blockId);
    if (index == -1)
        return;

    Block& b = state.blocks[index];
    b.arguments = std::move(newArguments);
    b.label = buildBlockCode(b.codeFormat, b.arguments);
    b.partsNeedToUpdate = true;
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
        state.blocks,
        state.blockTemplates[templateIndex],
        state,
        worldCenter.x - 100.0f,
        worldCenter.y - (BLOCK_HEIGHT * 0.5f)
    );
    layoutAllBlocks(state);
    bringStackToFront(state, newId);

    for (Block& b : state.blocks)
        b.selected = (b.id == newId);

    state.selectedIdLast = newId;
    state.hoveredId = newId;
    state.buildStatusText.clear();
}

// Delete the selected Block(s) without breaking the surrounding stack :>
// If deleteContainedChildren == false (Backspace): deletes only the selected block
// If deleteContainedChildren == true (Delete): deletes the block and everythinh inside its {...}
static void deleteSelectedBlocks(EditorState& state, bool deleteContainedChildren)
{
    // Add every selected block to the vector array
    std::vector<int> selectedIds;
    for (const Block& b : state.blocks)
        if (b.selected)
            selectedIds.push_back(b.id);

    if (selectedIds.empty())
        return;

    std::vector<int> allDeleteIds;

    // For every Block that was selected
    for (int id : selectedIds)
    {
        if (std::find(allDeleteIds.begin(), allDeleteIds.end(), id) != allDeleteIds.end())
            continue;

        if (deleteContainedChildren)
        {
            removeBlockAndSpliceItsStack(state, id, false);
            allDeleteIds.push_back(id);

            int index = findBlockIndexById(state, id);
            if (index != -1 && state.blocks[index].firstChildId != -1)
            {
                collectStackIds(state, state.blocks[index].firstChildId, allDeleteIds);
                state.blocks[index].firstChildId = -1;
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

        int index = findBlockIndexById(state, id);
        if (index != -1)
        {
            state.blocks[index].prevId = -1;
            state.blocks[index].nextId = -1;
            state.blocks[index].parentId = -1;
            state.blocks[index].firstChildId = -1;
            destroyBlockTexts(state.blocks[index]);
        }
    }

    std::erase_if(state.blocks, [&](const Block& block) { 
        return std::find(allDeleteIds.begin(), allDeleteIds.end(), block.id) != allDeleteIds.end(); 
    });

    // Reset index-based fields, because array indexes shrink after erasing a thing from it
    state.hoveredId = -1;
    state.draggedId = -1;
    state.selectedIdLast = -1;
    state.pendingDragId = -1;

    state.buildStatusText.clear();

    // Reposition all the existing blocks
    layoutAllBlocks(state);

    // Keep draw order valid (Container parents behind their children)
    std::vector<int> rootIds;
    for (const Block& b : state.blocks)
        if (b.prevId == -1 && b.parentId == -1)
            rootIds.push_back(b.id);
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
        int index = findBlockIndexById(state, id);
        if (index != -1)
            destroyBlockTexts(state.blocks[index]);
    }

    std::erase_if(state.blocks, [&](const Block& b) {
        return std::find(toDeleteIds.begin(), toDeleteIds.end(), b.id) != toDeleteIds.end();
    });

    state.hoveredId = -1;
    state.draggedId = -1;
    state.selectedIdLast = -1;
    state.buildStatusText.clear();
    layoutAllBlocks(state);
}

// Select Blocks by clicking on the code lines in the Code Pane
static void selectBlockFromCodePane(float clickY, EditorState& state)
{
    float firstLineY = state.codeStartY + state.codeScrollY;
    if (clickY < 44.0f || clickY < firstLineY)
        return;

    int row = int((clickY - firstLineY) / (state.lineStep));
    if (row < 0 || row >= int(state.codeOrder.size()))
        return;
    
    // Match by ID because `codeOrder` stores IDs sorted by Y, while `blocks` is in draw order
    int clickedId = state.codeOrder[row];
    state.selectedIdLast = -1;
    for (Block& b : state.blocks)
    {
        bool isMatch = (b.id == clickedId);
        b.selected = isMatch;
        if (isMatch)
            state.selectedIdLast = b.id;
    }
}

// Pop clicked Block(s) to front (end of vector array) and start dragging it/them
static void startDraggingBlock(EditorState& state, int index, SDL_FPoint worldClickPos)
{
    int clickedId = state.blocks[index].id;
    state.blocks[index].selected = true;
    state.grabOffsetX = worldClickPos.x - state.blocks[index].rect.x;
    state.grabOffsetY = worldClickPos.y - state.blocks[index].rect.y;

    // Detach from parent; shrink parent container (if it was in one); bring this block and all the attached to draw in front of other blocks
    detachFromAbove(state, clickedId);
    layoutAllBlocks(state);
    bringStackToFront(state, clickedId);

    // Save the moved Block's unique ID (which is now at the top of 'blocks')
    state.draggedId = clickedId;
    state.hoveredId = clickedId;
    state.selectedIdLast = clickedId;

    state.buildStatusText.clear();
}

// Pop only single Block (and all it contains in {...}) out of stack
static void startDraggingSingleBlock(EditorState& state, int index, SDL_FPoint worldClickPos)
{
    int clickedId = state.blocks[index].id;
    state.blocks[index].selected = true;
    state.grabOffsetX = worldClickPos.x - state.blocks[index].rect.x;
    state.grabOffsetY = worldClickPos.y - state.blocks[index].rect.y;

    removeBlockAndSpliceItsStack(state, clickedId, false);
    layoutAllBlocks(state);
    bringStackToFront(state, clickedId);

    state.draggedId = clickedId;
    state.hoveredId = clickedId;
    state.selectedIdLast = clickedId;
    state.buildStatusText.clear();
}

// Snap the dragged Block (and its attached stack, if there's any) into the best nearby target!
static void snapDraggedBlock(EditorState& state)
{
    SnapTarget snap = findSnapTarget(state, state.draggedId);
    if (!snap.valid)
        return;

    int draggedIndex = findBlockIndexById(state, state.draggedId);
    int targetIndex = findBlockIndexById(state, snap.targetId);
    int lowestInChainId = findLowestInChainId(state, state.draggedId);
    int lowestInChainIndex = findBlockIndexById(state, lowestInChainId);
    if (draggedIndex == -1 || targetIndex == -1 || lowestInChainIndex == -1 )
        return;

    if (snap.insideContainer)
    {
        int oldFirstId = state.blocks[targetIndex].firstChildId;

        state.blocks[targetIndex].firstChildId = state.draggedId;
        state.blocks[draggedIndex].prevId = -1;
        setParentForChain(state, state.draggedId, snap.targetId);

        if (oldFirstId != -1)
        {
            int oldFirstIndex = findBlockIndexById(state, oldFirstId);
            state.blocks[lowestInChainIndex].nextId = oldFirstId;
            if (oldFirstIndex != -1)
                state.blocks[oldFirstIndex].prevId = lowestInChainId;
        }
    }
    else // If NOT inside Container
    {
        int oldNextId = state.blocks[targetIndex].nextId;
        int newParentId = state.blocks[targetIndex].parentId;

        state.blocks[targetIndex].nextId = state.draggedId;
        state.blocks[draggedIndex].prevId = snap.targetId;
        setParentForChain(state, state.draggedId, newParentId);

        if (oldNextId != -1)
        {
            int oldNextIndex = findBlockIndexById(state, oldNextId);
            state.blocks[lowestInChainIndex].nextId = oldNextId;
            if (oldNextIndex != -1)
                state.blocks[oldNextIndex].prevId = lowestInChainId;
        }
    }

    layoutAllBlocks(state);
    bringStackToFront(state, findRootId(state, snap.targetId));
}

// Unload Block's Text objects from memory
void cleanupEditor(EditorState& state)
{
    stopEditingArgument(state);

    for (Block& b : state.blocks)
        destroyBlockTexts(b);

    for (Block& b : state.templatePaneBlocks)
        destroyBlockTexts(b);

    if (state.runningGameProcess)
    {
        SDL_DestroyProcess(state.runningGameProcess);
        state.runningGameProcess = nullptr;
    }

    destroyCachedText(state.codeMainTextCache);
    destroyCachedText(state.codeCloseTextCache);
    destroyCachedText(state.codeIncludeTextCache);
    destroyCachedText(state.codeTitleTextCache);
    destroyCachedText(state.runButtonTextCache);
    destroyCachedText(state.statusBarTextCache);
    destroyCachedText(state.templateHeaderTextCache);
    for (int i = 0; i < state.templateBlockTextCaches.size(); i++)
        destroyCachedText(state.templateBlockTextCaches[i]);
    for (int i = 0; i < state.codeLineTextCaches.size(); i++)
        destroyCachedText(state.codeLineTextCaches[i]);

    cancelToolchainDownload(state.setupDownload);
    if (state.setupDownload.mutex)
    {
        SDL_DestroyMutex(state.setupDownload.mutex);
        state.setupDownload.mutex = nullptr;
    }

    destroyCachedText(state.plaqueTitleCache);
    destroyCachedText(state.plaqueButton1Cache);
    destroyCachedText(state.plaqueButton2Cache);
    for (CachedText& cachedText : state.plaqueBodyCaches)
        destroyCachedText(cachedText);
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

    // Reset Blocks selection if shift is not being held
    if (!(SDL_GetModState() & SDL_KMOD_SHIFT))
    {
        state.selectedIdLast = -1;
        for (Block& b : state.blocks)
            b.selected = false;
    }

    // Check click on the Run button
    SDL_FPoint clickPos = { button.x, button.y };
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
        for (int i = int(state.templatePaneBlocks.size()) - 1; i >= 0; i--)
        {
            const SDL_FRect& templateRect = state.templatePaneBlocks[i].rect;
            if (SDL_PointInRectFloat(&clickPos, &templateRect))
            {
                // if Double-click on a template block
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
    if (button.x <= state.templatePane.w && button.y < 44.0f) return;

    // If clicked in the Blocks zone: panning if SPACE is held (do not interact with Blocks)
    if (SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_SPACE])
    {
        state.panning = true;
        return;
    }

    // Interact with Blocks if not holding SPACE
    SDL_FPoint worldClickPos = screenToWorld(button.x, button.y, state);
    int hitIndex = findTopBlockAt(state, worldClickPos);
    if (hitIndex == -1)
        return;

    // If clicked while holding ALT, open its docs URL instead of dragging
    if (SDL_GetModState() & SDL_KMOD_ALT)
    {
        SDL_OpenURL(state.blocks[hitIndex].docUrl.c_str());
        return;
    }

    // Check if clicked directly inside an editable argument pill
    Block& hitBlock = state.blocks[hitIndex];
    SDL_FPoint localClick = { worldClickPos.x - hitBlock.rect.x, worldClickPos.y - hitBlock.rect.y };
    for (int i = 0; i < int(hitBlock.argumentLocalRects.size()); i++)
        if (SDL_PointInRectFloat(&localClick, &hitBlock.argumentLocalRects[i]))
        {
            hitBlock.selected = true;
            state.selectedIdLast = hitBlock.id;
            startEditingArgument(state, hitBlock.id, i);
            return;
        }

    // Select the Block first; only detach & drag once the mouse moves >= 5 px! :D
    hitBlock.selected = true;
    state.selectedIdLast = hitBlock.id;
    state.grabOffsetX = worldClickPos.x - hitBlock.rect.x;
    state.grabOffsetY = worldClickPos.y - hitBlock.rect.y;
    state.pendingDragId = hitBlock.id;
    // Double-click hold to extract 1 single Block!
    state.pendingDragSingle = (button.clicks >= 2);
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

    // Drag codePande divider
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

    // Calculate camera-shifted canvas position while panning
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

            if (templateIndex >= 0 && templateIndex < int(state.templatePaneBlocks.size()))
            {
                const SDL_FRect& templateRect = state.templatePaneBlocks[templateIndex].rect;
                SDL_FPoint worldPressPos = screenToWorld(state.pressMouseX, state.pressMouseY, state);
                float offsetX = (state.pressMouseX - templateRect.x) / state.zoom;
                float offsetY = (state.pressMouseY - templateRect.y) / state.zoom;

                int newId = spawnBlock(
                    state.blocks,
                    state.blockTemplates[templateIndex],
                    state,
                    worldPressPos.x - offsetX,
                    worldPressPos.y - offsetY
                );
                layoutAllBlocks(state);
                bringStackToFront(state, newId);

                for (Block& b : state.blocks)
                    b.selected = (b.id == newId);

                state.grabOffsetX = offsetX;
                state.grabOffsetY = offsetY;
                state.draggedId = newId;
                state.hoveredId = newId;
                state.selectedIdLast = newId;
                state.buildStatusText.clear();
            }
        }
    }
    
    // Start dragging a canvas block once mouse moves 5+ pixel (single block if double-click-held!)
    if (state.pendingDragId != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(motion.x - state.pressMouseX, motion.y - state.pressMouseY);
        if (dist >= 5.0f)
        {
            int pendingIndex = findBlockIndexById(state, state.pendingDragId);
            if (pendingIndex != -1)
            {
                SDL_FPoint startWorldPos = {
                    state.blocks[pendingIndex].rect.x + state.grabOffsetX,
                    state.blocks[pendingIndex].rect.y + state.grabOffsetY
                };

                if (state.pendingDragSingle)
                    startDraggingSingleBlock(state, pendingIndex, startWorldPos);
                else
                    startDraggingBlock(state, pendingIndex, startWorldPos);
            }
            state.pendingDragId = -1;
            state.pendingDragSingle = false;
        }
    }

    // Apply camera-shifted drag offset to the dragged Block's position
    int draggedIndex = findBlockIndexById(state, state.draggedId);
    if (draggedIndex != -1)
    {
        state.blocks[draggedIndex].rect.x = state.worldMouseX - state.grabOffsetX;
        state.blocks[draggedIndex].rect.y = state.worldMouseY - state.grabOffsetY;
        layoutAllBlocks(state);
    }

    // Show description on Hover (only in the canvas zone between Template Pane and Code Pane)
    state.hoveredId = -1;
    if (state.mousePosX > state.templatePane.w && state.mousePosX < state.dividerX)
    {
        int hitIndex = findTopBlockAt(state, screenToWorld(state.mousePosX, state.mousePosY, state));
        if (hitIndex != -1)
            state.hoveredId = state.blocks[hitIndex].id;
    }
}

// Mouse Wheel handle
static void handleMouseWheel(const SDL_MouseWheelEvent& wheel, EditorState& state)
{
    if (getPlaqueMode(state) != SetupPlaqueMode::None) return;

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

    // Mouse stays at the same point on the canvas after zoom
    state.camX = canvasBeforeZoom.x - wheel.mouse_x / state.zoom;
    state.camY = canvasBeforeZoom.y - wheel.mouse_y / state.zoom;
}

// Keyboard Key DOWN handle (spawn Blocks with 1 / 2 / 3 at the cursor!)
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
        int index = findBlockIndexById(state, state.editingBlockId);
        if (index == -1 || state.editingArgumentIndex < 0 || state.editingArgumentIndex >= int(state.blocks[index].arguments.size()))
        {
            stopEditingArgument(state);
            return;
        }

        Block& b = state.blocks[index];

        std::string& argument = b.arguments[state.editingArgumentIndex];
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
            b.label = buildBlockCode(b.codeFormat, b.arguments);
            b.partsNeedToUpdate = true;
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
            b.label = buildBlockCode(b.codeFormat, b.arguments);
            b.partsNeedToUpdate = true;
            state.cursorResetTick = SDL_GetTicks();
            break;

        case SDLK_TAB:
            if (!b.arguments.empty())
            {
                int dir = (SDL_GetModState() & SDL_KMOD_SHIFT) ? -1 : 1;
                int count = int(b.arguments.size());
                state.editingArgumentIndex = (state.editingArgumentIndex + dir + count) % count;
                state.editingCursorPos = int(b.arguments[state.editingArgumentIndex].size());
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
                    b.label = buildBlockCode(b.codeFormat, b.arguments);
                    b.partsNeedToUpdate = true;
                    state.cursorResetTick = SDL_GetTicks();
                }
            }
            break;
        }
        return; // Don't delete blocks or spawn templates while typing :3
    }

    if (key.repeat)
        return;

    int templateNumber = -1;

    switch (key.key)
    {
        case SDLK_1: templateNumber = 3; break;
        case SDLK_2: templateNumber = 4; break;
        case SDLK_3: templateNumber = 5; break;
        case SDLK_BACKSPACE: deleteSelectedBlocks(state, false); break; // Delete single Block and splice its stack
        case SDLK_DELETE: deleteSelectedBlocks(state, true); break; // Delete Block with its contents and splice its stack
        case SDLK_R:
            if (SDL_GetModState() & SDL_KMOD_CTRL)
                triggerBuildAndRun(state);
            break;
    }

    if (templateNumber >= 0 && templateNumber < int(state.blockTemplates.size()))
    {
        spawnBlock(state.blocks, state.blockTemplates[templateNumber], state, state.worldMouseX, state.worldMouseY);
        layoutAllBlocks(state);
    }
}

// Handle typed characters while editing a Block's argument pill
static void handleTextInput(const SDL_TextInputEvent& textEvent, EditorState& state)
{
    int index = findBlockIndexById(state, state.editingBlockId);
    if (index == -1)
        return;

    Block& b = state.blocks[index];
    if (state.editingArgumentIndex < 0 || state.editingArgumentIndex >= int(b.arguments.size()))
        return;

    // Filter out control characters (Enter/Tab)
    std::string clean;
    for (const char* p = textEvent.text; p && *p; p++)
        if (static_cast<unsigned char>(*p) >= 32)
            clean.push_back(*p);

    if (clean.empty())
        return;

    std::string& argument = b.arguments[state.editingArgumentIndex];
    state.editingCursorPos = std::clamp(state.editingCursorPos, 0, int(argument.size()));
    argument.insert(state.editingCursorPos, clean);
    state.editingCursorPos += int(clean.size());
    state.cursorResetTick = SDL_GetTicks();

    b.label = buildBlockCode(b.codeFormat, b.arguments);
    b.partsNeedToUpdate = true;
}

// ===================================================================
// Event handle function :p
// ===================================================================
void handleEvent(const SDL_Event& event, EditorState& state, bool& running)
{
    switch (event.type)
    {
    case SDL_EVENT_QUIT:
        running = false;
        break;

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
}

#pragma endregion