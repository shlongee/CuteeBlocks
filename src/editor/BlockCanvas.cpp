// BlockCanvas.cpp : Canvas camera, dot grid, SDF block drawing, pill editing, and drag/snap input
// link:HOW_IT_WORKS.md:Dragging%20and%20Snapping

#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CuteeTheme.h"
#include <algorithm>
#include <cmath>
#include <imgui_stdlib.h>
#include <imgui_internal.h>

#pragma region Camera & Coordinate Helpers

float effectiveZoom(const EditorState& state)
{
    return state.zoom * ImGui::GetStyle().FontScaleDpi;
}

ImVec2 screenToWorld(ImVec2 screenPos, const EditorState& state)
{
    float ez = effectiveZoom(state);
    return {
        (screenPos.x - state.canvasOrigin.x) / ez + state.camX,
        (screenPos.y - state.canvasOrigin.y) / ez + state.camY
    };
}

ImVec2 worldToScreen(float worldX, float worldY, const EditorState& state)
{
    float ez = effectiveZoom(state);
    return {
        state.canvasOrigin.x + (worldX - state.camX) * ez,
        state.canvasOrigin.y + (worldY - state.camY) * ez
    };
}

void startEditingArgument(EditorState& state, int blockId, int argumentIndex, ImVec2 pillMin, ImVec2 pillMax)
{
    ImGui::ClearActiveID();
    state.editingBlockId = blockId;
    state.editingArgumentIndex = argumentIndex;
    state.editingJustStarted = true;

    state.fieldPopup = FieldPopupState{};
    state.fieldPopup.justOpened = true;
    state.fieldPopup.anchorMin = pillMin;
    state.fieldPopup.anchorMax = pillMax;
    state.fieldPopup.pillClickedThisFrame = true;
}

void stopEditingArgument(EditorState& state)
{
    if (state.editingBlockId != -1)
        ImGui::ClearActiveID();
    state.editingBlockId = -1;
    state.editingArgumentIndex = -1;
    state.editingJustStarted = false;
    state.fieldPopup.windowHovered = false;
}

#pragma endregion

#pragma region Drawing Helpers

static SdfDrawCallbackData makeCallbackData(EditorState& state)
{
    SdfDrawCallbackData cbData;
    cbData.renderer = &state.canvasRenderer;
    cbData.displayPos = ImGui::GetMainViewport()->Pos;
    cbData.displaySize = ImGui::GetIO().DisplaySize;
    cbData.fbScale = ImGui::GetIO().DisplayFramebufferScale;
    cbData.fbHeight = int(cbData.displaySize.y * cbData.fbScale.y);
    cbData.timeSeconds = float(ImGui::GetTime());
    return cbData;
}

// Submit one GPU SDF block draw command + draw its crisp text and pill boxes right on top
// link:HOW_IT_WORKS.md:Rendering%20and%20OpenGL%20Scissor
static void drawSdfBlockAndOverlay(ImDrawList* drawList, EditorState& state, Block& b, bool isDragged)
{
    float ez = effectiveZoom(state);
    ImVec2 screenPos = worldToScreen(b.rect.x, b.rect.y, state);
    float w = b.rect.w * ez;
    float h = b.rect.h * ez;

    SdfDrawCallbackData cbData = makeCallbackData(state);
    SdfBlockDrawItem& it = cbData.item;
    it.bodyRect = ImVec4(screenPos.x, screenPos.y, screenPos.x + w, screenPos.y + h);
    it.color = ImVec4(b.color.r / 255.0f, b.color.g / 255.0f, b.color.b / 255.0f, b.color.a / 255.0f);
    it.blockKind = (b.kind == BlockKind::Hat) ? 2 : ((b.kind == BlockKind::Container) ? 1 : 0);
    it.cornerRadius = BLOCK_CORNER_RADIUS * ez;
    it.filletRadius = 5.0f * ez;
    it.zoom = ez;
    it.selected = b.selected;
    it.hovered = (state.hoveredId == b.id) || isDragged;
    it.dragged = isDragged;

    if (b.kind == BlockKind::Container)
    {
        float headerH = CONTAINER_HEADER_H * ez;
        float spineW = CONTAINER_SPINE_W * ez;
        float innerH = b.innerHeight * ez;
        float footerH = CONTAINER_FOOTER_H * ez;

        it.headerRect = ImVec4(screenPos.x, screenPos.y, screenPos.x + w, screenPos.y + headerH);
        it.spineRect = ImVec4(screenPos.x, screenPos.y + headerH, screenPos.x + spineW, screenPos.y + headerH + innerH);
        it.footerRect = ImVec4(screenPos.x, screenPos.y + headerH + innerH, screenPos.x + w, screenPos.y + headerH + innerH + footerH);
    }

    state.frameDrawCallbacks.push_back(cbData);
    drawList->AddCallback(BlockCanvasRenderer::renderCallback, &state.frameDrawCallbacks.back());
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

    // Draw zoomed text and argument pill boxes on top of the SDF shape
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
    float ez = effectiveZoom(state);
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

#pragma endregion

#pragma region Canvas Mouse & Keyboard Input

static void handleCanvasInteractions(EditorState& state)
{
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 mousePos = io.MousePos;
    ImVec2 worldMouse = screenToWorld(mousePos, state);

    // Keep hover and clicks strictly inside the canvas region below the "Canvas" header bar
    bool mouseInsideCanvasArea =
        mousePos.x >= state.canvasOrigin.x && mousePos.x <= state.canvasOrigin.x + state.canvasSize.x &&
        mousePos.y >= state.canvasOrigin.y && mousePos.y <= state.canvasOrigin.y + state.canvasSize.y;
    bool canvasHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouseInsideCanvasArea;

    // Update hover highlight
    state.hoveredId = -1;
    if (canvasHovered && state.draggedId == -1)
        state.hoveredId = findTopBlockAt(state, worldMouse);

    // Mouse wheel zoom centered on mouse cursor
    if (canvasHovered && std::abs(io.MouseWheel) > 0.001f)
    {
        ImVec2 worldBefore = screenToWorld(mousePos, state);
        state.zoom = std::clamp(state.zoom + io.MouseWheel * 0.1f, 0.35f, 2.5f);
        float ez = effectiveZoom(state);
        state.camX = worldBefore.x - (mousePos.x - state.canvasOrigin.x) / ez;
        state.camY = worldBefore.y - (mousePos.y - state.canvasOrigin.y) / ez;
    }

    // Middle-mouse or Space + Left-Mouse panning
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

    // Start dragging a new block out of the Left Template Sidebar once mouse moves >= 5px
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

    // Left click inside Canvas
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
            // Alt+Click opens documentation URL in browser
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

    // Step 3 (mouse-only): RMB context menu on block / selection / blank canvas will go right here :3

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

    // Move currently dragged block and check whether mouse is over the left Delete Zone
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

    // Keyboard shortcuts on Canvas (only when not typing in search box, pill, or code editor)
    if (!io.WantTextInput && state.editingBlockId == -1)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
            deleteSelectedBlocks(state, false);
        else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
            deleteSelectedBlocks(state, true);
    }
}

#pragma endregion

#pragma region Main Canvas Window

void drawBlockCanvasWindow(EditorState& state)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Canvas", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    bool canvasFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    // Draw the "Canvas" header first so canvasOrigin starts directly below it
    // Header height matching EditorUI's drawPaneHeader
    {
        ImDrawList* headerDl = ImGui::GetWindowDrawList();
        float w = ImGui::GetWindowWidth();
        float h = ImGui::GetFrameHeight() + 6.0f;

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        ImGui::InvisibleButton("##CanvasHeader", ImVec2(w, h));
        ImGui::PopStyleVar();

        if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
            ImGui::SetWindowFocus();

        ImVec2 pMin = ImGui::GetItemRectMin();
        ImVec2 pMax = ImGui::GetItemRectMax();
        headerDl->AddRectFilled(pMin, pMax, canvasFocused ? hexU32(0x002060) : hexU32(0x000040));
        headerDl->AddLine(ImVec2(pMin.x, pMin.y + 0.5f), ImVec2(pMax.x, pMin.y + 0.5f), hexU32(0x002060), 1.0f);
        headerDl->AddLine(ImVec2(pMin.x, pMax.y - 0.5f), ImVec2(pMax.x, pMax.y - 0.5f), hexU32(0x002060), 1.0f);

        ImVec2 textSz = ImGui::CalcTextSize("Canvas");
        ImVec2 textPos(pMin.x + (w - textSz.x) * 0.5f, pMin.y + (h - textSz.y) * 0.5f);
        headerDl->AddText(textPos, hexU32(0xFFFFBF), "Canvas");
    }
    ImGui::PopStyleVar();

    state.canvasOrigin = ImGui::GetCursorScreenPos();
    state.canvasSize = ImGui::GetContentRegionAvail();

    // Measure any block whose argument text changed BEFORE laying out stacks so hitboxes stay accurate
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
    ImVec2 canvasMax(state.canvasOrigin.x + state.canvasSize.x, state.canvasOrigin.y + state.canvasSize.y);
    drawList->AddRectFilled(state.canvasOrigin, canvasMax, hexU32(0x000030));

    handleCanvasInteractions(state);

    if (state.canvasSize.x > 1.0f && state.canvasSize.y > 1.0f)
    {
        // Clip grid dots, SDF blocks (via glScissor cmd->ClipRect), pill overlays, and InputText below the "Canvas" header
        ImGui::PushClipRect(state.canvasOrigin, canvasMax, true);

        drawCanvasDotGrid(drawList, state);

        for (int id : state.zOrder)
        {
            if (state.draggedId != -1 && isInSubtree(state, state.draggedId, id))
                continue; // Dragged stack draws on ForegroundDrawList on top of sidebars

            if (Block* b = findBlock(state, id))
                drawSdfBlockAndOverlay(drawList, state, *b, false);
        }

        // Glowing cyan snap bar if dragging near a valid target
        if (state.draggedId != -1)
        {
            SnapTarget preview = findSnapTarget(state, state.draggedId);
            if (preview.valid)
                drawGlowingSnapBar(drawList, state, preview);
        }

        // Inline ImGui::InputText for text-editable pills (floating popup renders separately in EditorUI)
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

        ImGui::PopClipRect();
    }

    // Draw the currently dragged stack on ForegroundDrawList so it glides over sidebars into the Delete Zone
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

#pragma endregion