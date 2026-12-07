#include "Editor.h"
#include <algorithm>
#include <cmath>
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

#pragma endregion

#pragma region Sync

// Update codePane values
static void syncCodePane(EditorState& state)
{
    // Divider is always 10px+ away from the sides of the window
    float dividerMargin = 10.0f;
    state.dividerX = std::clamp(
        state.dividerX,
        dividerMargin, 
        std::max(dividerMargin, state.windowWidth - dividerMargin)
    );

    state.codePane = { state.dividerX, 0.0f, state.windowWidth - state.dividerX, state.windowHeight };
}

// Update descriptionBar values
static void syncDescriptionBar(EditorState& state)
{
    float barX = state.templatePane.w + 12.0f;
    float barY = state.windowHeight - 42.0f;
    float barW = std::max(0.0f, state.dividerX - barX - 12.0f); // Keeps the width from going negative if divider is dragged off the screen :3
    state.descriptionBar = { barX, barY, barW, 30.0f };
}

// Update templatePane values
static void syncTemplatePane(EditorState& state)
{
    state.templatePane = { 0.0f, 0.0f, state.windowWidth * 0.25f, state.windowHeight };
}

// Sync sizes of all the UI panes and pop-ups
static void syncUI(EditorState& state)
{
    syncTemplatePane(state);
    syncCodePane(state);
    syncDescriptionBar(state);
}

#pragma endregion

#pragma region Rendering


// Drawing Description Bar
static void drawDescriptionBar(SDL_Renderer* renderer, const EditorState& state, const Block& b)
{
    SDL_SetRenderDrawColor(renderer, 0, 0, 67, 255);
    SDL_RenderFillRect(renderer, &state.descriptionBar);
    SDL_SetRenderDrawColor(renderer, 255, 0, 255, 255);
    SDL_RenderDebugText(renderer, state.descriptionBar.x + 6.0f, state.descriptionBar.y + 13.0f, b.info.c_str());
}

// Recursively walk a Block chain and push indented C++ lines + matching Block IDs
static void collectCodeLines(const EditorState& state, int startId, int indent,
                             std::vector<std::string>& outLines, std::vector<int>& outIds)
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

// ===================================================================
// Code Pane function
// ===================================================================
void drawCodePane(SDL_Renderer* renderer, EditorState& state)
{
    // Draw Code Pane background
    SDL_SetRenderDrawColor(renderer, 0, 0, 67, 255);
    SDL_RenderFillRect(renderer, &state.codePane);

    // Draw fixed C++ header lines
    SDL_SetRenderDrawColor(renderer, 255, 255, 0, 255);
    SDL_RenderDebugText(renderer, state.dividerX + 16.0f, 16.0f, "// Generated C++:");
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);

    float lineY = 48.0f;
    SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "#include <raylib.h>");
    lineY += state.lineStep;
    SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "int main() {");
    lineY += state.lineStep;

    // Collect root stacks (blocks not attached under or inside anything) and sort roots by Y
    std::vector<int> rootIndices;
    for (int i = 0; i < int(state.blocks.size()); i++)
        if (state.blocks[i].prevId == -1 && state.blocks[i].parentId == -1)
            rootIndices.push_back(i);

    // Sort those positions by each Block's Y position (smaller Y means higher on screen
    // Sorting is in range of rootIndices.begin (first) position and rootIndices.end (last position)
    // [&]... is called the lambda expression. 
    // It's used as a short unnamed (undefined) function to not define a separate named function outside this place
    // it actually consists of all the parts of a basic function -> [](`parameter list`) {`body`;}  <- semicolons are used in the body
    // the symbol in square brackets is called the capture clause, it defines what this unnamed function may access from outside
    // & -- specifies that this function may read and modify any local variable from the outside function: drawCodePane(SDL_Renderer*, EditorState&)
    // idxA and idxB are the values from the sortedIndices, that the std::sort decides to compare
    // std::sort picks values based on the Introsort algorithm, for example: idxA = rootIndices[1]; idxB = rootIndices[0]
    // `return` sends True or False from the lambda back to the std::sort
    // True tells std::sort: "idxA belongs Before idxB in the final sorted list" (and False means it does not)
    std::sort(rootIndices.begin(), rootIndices.end(), [&](int idxA, int idxB) {
        return state.blocks[idxA].rect.y < state.blocks[idxB].rect.y;
    });

    // Generate indented C++ lines from each root stack's tree! :D
    std::vector<std::string> lines;
    state.codeOrder.clear();
    for (int rootIndex : rootIndices)
        collectCodeLines(state, state.blocks[rootIndex].id, 1, lines, state.codeOrder);

    // Draw every generated line and highlight selected Blocks
    for (int i = 0; i < int(lines.size()); i++)
    {
        int blockIndex = findBlockIndexById(state, state.codeOrder[i]);
        if (blockIndex != -1 && state.blocks[blockIndex].selected)
        {
            SDL_FRect lineBg = { state.dividerX + 8.0f, lineY - 3.0f, state.windowWidth - state.dividerX - 16.0f, 14.0f };
            SDL_SetRenderDrawColor(renderer, 70, 78, 115, 255);
            SDL_RenderFillRect(renderer, &lineBg);
        }

        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, lines[i].c_str());
        lineY += state.lineStep;
    }

    SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "}");
}

// ===================================================================
// Template Pane function
// ===================================================================
void drawTemplatePane(SDL_Renderer* renderer, EditorState& state)
{
    // Draw Template Pane background
    SDL_SetRenderDrawColor(renderer, 0, 0, 67, 255);
    SDL_RenderFillRect(renderer, &state.templatePane);

    // Draw text
    SDL_SetRenderDrawColor(renderer, 255, 255, 0, 255);
    SDL_RenderDebugText(renderer, 16.0f, 16.0f, "Existing Block templates:");
}
void drawTemplatePaneBlocks(SDL_Renderer* renderer, const EditorState& state)
{
    // Repeat for template Blocks but without cameraShift and zoom :3
    for (const Block& b : state.templatePaneBlocks)
    {
        // Block body
        SDL_SetRenderDrawColor(renderer, b.color.r, b.color.g, b.color.b, b.color.a);
        SDL_RenderFillRect(renderer, &b.rect);

        // White outline & Description bar if selected
        if (b.selected)
        {
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderRect(renderer, &b.rect);
        }

        // Block label text
        SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        SDL_RenderDebugText(renderer, b.rect.x + 12.0f, b.rect.y + 20.0f, b.label.c_str());
    }
}

// ===================================================================
// Block rendering function!
// ===================================================================
void drawBlocks(SDL_Renderer* renderer, EditorState& state, TTF_TextEngine* textEngine, TTF_Font* font)
{
    // Zoom in/out before drawing world-space Blocks
    SDL_SetRenderScale(renderer, state.zoom, state.zoom);

    // `Block&` edits the real item, `const Block&` just reads it without copying!
    for (Block& b : state.blocks) // for each b in blocks
    {
        // Create the text object once when first drawn; Fit Block width to real font size!
        if (!b.textObj && textEngine && font && !b.label.empty())
        {
            b.textObj = TTF_CreateText(textEngine, font, b.label.c_str(), b.label.size());
            if (b.textObj)
            {
                TTF_SetTextColor(b.textObj, 255, 255, 255, 255);
                int textW = 0;
                int textH = 0;
                if (TTF_GetTextSize(b.textObj, &textW, &textH))
                    b.rect.w = std::max(60.0f, float(textW) + 24.0f);
            }
        }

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

            if (b.textObj)
                TTF_DrawRendererText(b.textObj, camRect.x + 12.0f, camRect.y + 12.0f);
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

            if (b.textObj)
                TTF_DrawRendererText(b.textObj, camRect.x + 12.0f, camRect.y + 14.0f);
        }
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

    // Drawing Description bar for last selected block or on Hover
    int descIndex = findBlockIndexById(state, state.selectedIdLast);

    if (descIndex == -1)
        descIndex = findBlockIndexById(state, state.hoveredId);

    if (descIndex != -1)
        drawDescriptionBar(renderer, state, state.blocks[descIndex]);
}

#pragma endregion

#pragma region Block Actions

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
    // Fit Block width to its label text: 8px per char + 12px padding on each side, min 60px!
    float widthAutoFitting = std::max(60.0f, (float)tmplt.label.size() * 8.0f + 24.0f);

    Block b{};
    b.rect = { x, y, widthAutoFitting, BLOCK_HEIGHT };
    b.color = tmplt.color;
    b.label = tmplt.label;
    b.info = tmplt.info;
    b.docUrl = tmplt.docUrl;
    b.id = state.nextId++;
    b.kind = tmplt.kind;

    blocks.push_back(b);
    return b.id;
}

// Delete the selected Blocks
static void deleteBlock(EditorState& state)
{
    // Add every selected block to the vector array
    std::vector<int> toDeleteIds;
    for (const Block& b : state.blocks)
        if (b.selected)
            toDeleteIds.push_back(b.id);

    // For every Block that was selected
    for (int id : toDeleteIds)
    {
        // Unlink Block from everything
        unlinkBlockCompletely(state, id);
        // Free its cached SDL_ttf text objects
        int index = findBlockIndexById(state, id);
        if (index != -1 && state.blocks[index].textObj)
        {
            TTF_DestroyText(state.blocks[index].textObj);
            state.blocks[index].textObj = nullptr;
        }
    }

    std::erase_if(state.blocks, [](const Block& block) { return block.selected; });
    //            └─────┬────┘           └─────┬─────┘          └───────┬─────┘
    //  Delete    [from blocks]             [block]      if it's   [selected]

    // Reset index-based fields, because array indexes shrink after erasing a thing from it
    state.hoveredId = -1;
    state.draggedId = -1;
    state.selectedIdLast = -1;

    // Reposition all the existing blocks
    layoutAllBlocks(state);
}

// Select Blocks by clicking on the code lines in the Code Pane
static void selectBlockFromCodePane(float clickY, EditorState& state)
{
    if (clickY < state.codeStartY)
        return;

    int row = int((clickY - state.codeStartY) / (state.lineStep));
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

// Spawn Blocks by clicking on them in the Template Pane
static void spawnBlockFromTemplatePane(float clickX, float clickY, EditorState& state)
{
    SDL_FPoint clickPos = { clickX, clickY };
    // Spawn in the middle of the window at any camPos and zoom
    SDL_FPoint spawnPos = screenToWorld(state.templatePane.w + (state.windowWidth - state.codePane.w - state.templatePane.w) / 2.0f, state.windowHeight / 2.0f, state);;

    for (int i = int(state.templatePaneBlocks.size()) - 1; i >= 0; i--)
    {
        if (SDL_PointInRectFloat(&clickPos, &state.templatePaneBlocks[i].rect))
        {
            spawnBlock(state.blocks, state.blockTemplates[i], state, spawnPos.x, spawnPos.y);
            layoutAllBlocks(state);
        }
    }
    
}

// Pop clicked Block to front (end of vector array) and start dragging it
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
    for (Block& b : state.blocks)
        if (b.textObj)
        {
            TTF_DestroyText(b.textObj);
            b.textObj = nullptr;
        }

    for (Block& b : state.templatePaneBlocks)
        if (b.textObj)
        {
            TTF_DestroyText(b.textObj);
            b.textObj = nullptr;
        }
}

#pragma endregion

#pragma region Event Handling

// Left Mouse Button Click DOWN
static void handleLeftMouseDown(const SDL_MouseButtonEvent& button, EditorState& state)
{
    // Reset Blocks selection if shift is not being held
    if (!(SDL_GetModState() & SDL_KMOD_SHIFT))
    {
        state.selectedIdLast = -1;
        for (Block& b : state.blocks)
            b.selected = false;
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

    // If clicked in the Template Pane zone
    if (button.x <= state.templatePane.w)
    {
        spawnBlockFromTemplatePane(button.x, button.y, state);
        return;
    }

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

    startDraggingBlock(state, hitIndex, worldClickPos);
}

// Left Mouse Button Click UP
static void handleLeftMouseUp(EditorState& state)
{
    state.draggingCodePaneDivider = false;
    state.panning = false;
    snapDraggedBlock(state);
    state.draggedId = -1;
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
        syncCodePane(state);
        syncDescriptionBar(state);
    }

    // Calculate camera-shifted canvas position while panning
    if (state.panning)
    {
        state.camX -= motion.xrel / state.zoom;
        state.camY -= motion.yrel / state.zoom;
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
    // Zoom only works in the Blocks zone
    if (wheel.mouse_x >= state.dividerX)
        return;

    SDL_FPoint canvasBeforeZoom = screenToWorld(wheel.mouse_x, wheel.mouse_y, state);
    state.zoom = std::clamp(state.zoom + wheel.y * 0.1f, 0.25f, 2.5f);

    // Mouse stays at the same point on the canvas after zoom
    state.camX = canvasBeforeZoom.x - wheel.mouse_x / state.zoom;
    state.camY = canvasBeforeZoom.y - wheel.mouse_y / state.zoom;
}

// Keyboard Key DOWN handle (spawn Blocks with 1 / 2 / 3 at the cursor!)
static void handleKeyDown(const SDL_KeyboardEvent& key, EditorState& state)
{
    if (key.repeat)
        return;

    int templateNumber = -1;

    switch (key.key)
    {
    case SDLK_1: templateNumber = 3; break;
    case SDLK_2: templateNumber = 4; break;
    case SDLK_3: templateNumber = 5; break;
    case SDLK_DELETE:
    case SDLK_BACKSPACE: deleteBlock(state); break;
    }

    if (templateNumber >= 0 && templateNumber < int(state.blockTemplates.size()))
    {
        spawnBlock(state.blocks, state.blockTemplates[templateNumber], state, state.worldMouseX, state.worldMouseY);
        layoutAllBlocks(state);
    }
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
            handleLeftMouseUp(state);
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
    }
}

#pragma endregion