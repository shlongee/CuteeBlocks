#include "Editor.h"
#include <algorithm>
#include <cmath>
#include <SDL3_ttf/SDL_ttf.h>

#pragma region Helpers

// Used by std::sort so higher Blocks (smaller Y) appear first in the Code Pane
static bool isHigher(const Block& a, const Block& b)
{
    return a.rect.y < b.rect.y;
}

// Converts screen pixel coords into world canvas coords (accounting for zoom & camera!)
static SDL_FPoint screenToWorld(float screenX, float screenY, const EditorState& state)
{
    return { screenX / state.zoom + state.camX, screenY / state.zoom + state.camY };
}

// Checks Blocks top-to-bottom (back of vector first) and returns the hit index, or -1 if none!
static int findTopBlockAt(const EditorState& state, SDL_FPoint worldPos)
{
    for (int i = int(state.blocks.size()) - 1; i >= 0; i--)
    {
        if (SDL_PointInRectFloat(&worldPos, &state.blocks[i].rect))
            return i;
    }

    return -1;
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
    state.descriptionBar = { state.templatePane.w + 12.0f, state.windowHeight - 42.0f, state.dividerX - state.descriptionBar.x - 12.0f, 30.0f };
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
    SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "#include <iostream>");
    lineY += state.lineStep;
    SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "int main() {");
    lineY += state.lineStep;

    // Draw Blocks code lines in order defined by Y values of each Block
    state.codeOrder = state.blocks;
    std::sort(state.codeOrder.begin(), state.codeOrder.end(), isHigher);

    for (const Block& b : state.codeOrder)
    {
        if (b.selected)
        {
            SDL_FRect lineBg = { state.dividerX + 8.0f, lineY - 3.0f, state.windowWidth - state.dividerX - 16.0f, 14.0f };
            SDL_SetRenderDrawColor(renderer, 70, 78, 115, 255);
            SDL_RenderFillRect(renderer, &lineBg);
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
        }

        std::string line = " " + b.label;
        SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, line.c_str());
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
        SDL_RenderDebugText(renderer, b.rect.x + 12.0f, b.rect.y + 26.0f, b.label.c_str());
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
        SDL_FRect cameraShiftedRect = { b.rect.x - state.camX, b.rect.y - state.camY, b.rect.w, b.rect.h };

        // Block body
        SDL_SetRenderDrawColor(renderer, b.color.r, b.color.g, b.color.b, b.color.a);
        SDL_RenderFillRect(renderer, &cameraShiftedRect);

        // White outline & Description bar if selected
        if (b.selected)
        {
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_RenderRect(renderer, &cameraShiftedRect);
        }

        // Create the text object once when first drawn
        if (!b.textObj && !b.label.empty())
        {
            b.textObj = TTF_CreateText(textEngine, font, b.label.c_str(), b.label.size());
            if (b.textObj)
                TTF_SetTextColor(b.textObj, 255, 255, 255, 255);
        }

        if (b.textObj)
            TTF_DrawRendererText(b.textObj, cameraShiftedRect.x + 12.0f, cameraShiftedRect.y + 26.0f);
    }

    // Reset scale back to 1.0x so the Text and UI elements draw at normal screen size!
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);

    // Drawing Description bar for last selected block or on Hover
    if (state.selectedIndexLast != -1)
        drawDescriptionBar(renderer, state, state.blocks[state.selectedIndexLast]);
    else if (state.hoveredIndex != -1)
        drawDescriptionBar(renderer, state, state.blocks[state.hoveredIndex]);
}

#pragma endregion

#pragma region Block Actions

// ===================================================================
// Spawn Blocks function!
// ===================================================================
void spawnBlock(std::vector<Block>& blocks, const BlockTemplate& tmplt, EditorState& state, float x, float y)
{
    // Fit Block width to its label text (8px per char + 12px padding on each side), min 60px!
    float widthAutoFitting = std::max(60.0f, (float)tmplt.label.size() * 8.0f + 24.0f);

    Block b =
    {
        { x, y, widthAutoFitting, 60.0f },
        tmplt.color,
        tmplt.label,
        tmplt.info,
        tmplt.docUrl,
        state.nextId++
    };

    blocks.push_back(b);
}

// Delete the selected Blocks
static void deleteBlock(EditorState& state)
{
    std::erase_if(state.blocks, [](const Block& block) { return block.selected; });
    //            └─────┬────┘  └─────────┬────────┘ └─────────┬───────┘
    //  Delete    [from blocks]   the  [block]  if it's   [selected]

    // Reset index-based fields, because array indexes shrink after erasing a thing from it
    state.hoveredIndex = -1;
    state.draggedIndex = -1;
    state.selectedIndexLast = -1;
}

// Select Blocks by clicking on the code lines in the Code Pane
static void selectBlockFromCodePane(float clickY, EditorState& state)
{
    if (clickY < state.codeStartY)
        return;

    int row = int((clickY - state.codeStartY) / (state.lineStep));
    if (row < 0 || row >= int(state.codeOrder.size()))
        return;
    
    // Match by ID because `codeOrder` is sorted by Y, while `blocks` is in draw order
    for (int i = 0; i < state.blocks.size(); i++)
    {
        bool isMatch = (state.blocks[i].id == state.codeOrder[row].id);
        state.blocks[i].selected = isMatch;
        if (isMatch)
            state.selectedIndexLast = i;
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
            spawnBlock(state.blocks, state.blockTemplates[i], state, spawnPos.x, spawnPos.y);
    }
}

// Pop clicked Block to front (end of vector array) and start dragging it
static void startDraggingBlock(EditorState& state, int index, SDL_FPoint worldClickPos)
{
    state.blocks[index].selected = true;
    state.grabOffsetX = worldClickPos.x - state.blocks[index].rect.x;
    state.grabOffsetY = worldClickPos.y - state.blocks[index].rect.y;

    // Move to the end of `blocks` so it draws on top of all other Blocks
    Block movedBlock = state.blocks[index];
    state.blocks.erase(state.blocks.begin() + index);
    state.blocks.push_back(movedBlock);

    // Set indexes to the last position of 'blocks' (the top Block position)
    state.draggedIndex = int(state.blocks.size()) - 1;
    state.hoveredIndex = int(state.blocks.size()) - 1;
    state.selectedIndexLast = int(state.blocks.size()) - 1;
}

// Snap the dragged Block right underneath a nearby Block when released
static void snapDraggedBlock(EditorState& state)
{
    if (state.draggedIndex == -1)
        return;

    Block& dragged = state.blocks[state.draggedIndex];

    for (int i = 0; i < int(state.blocks.size()); i++)
    {
        if (i == state.draggedIndex)
            continue; // don't snap to itself :3

        const Block& target = state.blocks[i];
        float snapX = target.rect.x;
        float snapY = target.rect.y + target.rect.h;

        if (std::abs(dragged.rect.x - snapX) < 40.0f && std::abs(dragged.rect.y - snapY) < 25.0f)
        {
            dragged.rect.x = snapX;
            dragged.rect.y = snapY;
            break;
        }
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
        state.selectedIndexLast = -1;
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
    state.draggedIndex = -1;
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
    if (state.draggedIndex != -1)
    {
        state.blocks[state.draggedIndex].rect.x = state.worldMouseX - state.grabOffsetX;
        state.blocks[state.draggedIndex].rect.y = state.worldMouseY - state.grabOffsetY;
    }

    // Show description on Hover (only in the Blocks zone)
    state.hoveredIndex = -1;
    if (state.mousePosX < state.dividerX)
        state.hoveredIndex = findTopBlockAt(state, screenToWorld(state.mousePosX, state.mousePosY, state));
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

    if (templateNumber != -1)
        spawnBlock(state.blocks, state.blockTemplates[templateNumber], state, state.worldMouseX, state.worldMouseY);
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