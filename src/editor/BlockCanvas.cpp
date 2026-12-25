// BlockCanvas.cpp : Canvas camera, dot grid, SDF block drawing, pill editing, marquee select, RMB menus, and input
// link:HOW_IT_WORKS.md:Dragging%20and%20Snapping

#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CuteeTheme.h"
#include "ProjectIO.h"
#include <algorithm>
#include <cmath>
#include <imgui_internal.h> // Needed for ImGui::ClearActiveID()
#include <imgui_stdlib.h>   // Needed for inline tab rename InputText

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

static void initPopupSelectionForActiveArg(EditorState& state, int blockId, int argumentIndex, int branchIndex)
{
    const std::vector<ArgSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
    int len = (slots && argumentIndex >= 0 && argumentIndex < int(slots->size()))
        ? int((*slots)[argumentIndex].literal.size())
        : 0;

    if (state.mouseInputsEnabled)
    {
        state.fieldPopup.cursorPos = len;
        state.fieldPopup.selAnchor = len;
    }
    else
    {
        state.fieldPopup.selAnchor = 0;
        state.fieldPopup.cursorPos = len;
    }
    state.fieldPopup.filterTokenStart =
        (len == 0 || state.fieldPopup.cursorPos != state.fieldPopup.selAnchor) ? 0 : -1;
    state.fieldPopup.lastEditTime = ImGui::GetTime();
}

void startEditingArgument(EditorState& state, int blockId, int argumentIndex, ImVec2 pillMin, ImVec2 pillMax, int branchIndex)
{
    if (state.editingBlockId != -1)
        commitPillUndoTracking(state);

    ImGui::ClearActiveID();
    state.activeTextTarget = ActiveTextTarget::BlockPill;
    state.editingBlockId = blockId;
    state.editingArgumentIndex = argumentIndex;
    state.editingBranchIndex = branchIndex;
    state.editingJustStarted = true;

    state.fieldPopup = FieldPopupState{};
    state.fieldPopup.justOpened = true;
    state.fieldPopup.anchorMin = pillMin;
    state.fieldPopup.anchorMax = pillMax;
    state.fieldPopup.pillClickedThisFrame = true;

    beginPillUndoTracking(state, blockId, argumentIndex, branchIndex);
    if (state.hideFloatSuffix)
    {
        if (std::vector<ArgSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
            slots && argumentIndex >= 0 && argumentIndex < int(slots->size()))
        {
            ArgSlot& s = (*slots)[argumentIndex];
            if (s.reporterBlockId == -1)
                s.literal = formatSlotLiteralForDisplay(state, s);
        }
    }
    initPopupSelectionForActiveArg(state, blockId, argumentIndex, branchIndex);
    ensurePillTextInputActive();
}

void stopEditingArgument(EditorState& state)
{
    if (state.editingBlockId != -1 || state.activeTextTarget != ActiveTextTarget::None)
    {
        if (state.editingBlockId != -1)
        {
            if (std::vector<ArgSlot>* slots = getEditableSlotVector(state, state.editingBlockId, state.editingBranchIndex);
                slots && state.editingArgumentIndex >= 0 && state.editingArgumentIndex < int(slots->size()))
            {
                ArgSlot& s = (*slots)[state.editingArgumentIndex];
                if (s.reporterBlockId == -1)
                {
                    if (Block* eb = findBlock(state, state.editingBlockId))
                    {
                        normalizeSlotOnCommit(state, *eb, state.editingBranchIndex, state.editingArgumentIndex);
                        markBlockAndAncestorsDirty(state, state.editingBlockId);
                    }
                    markBlockAndAncestorsDirty(state, state.editingBlockId);
                }
            }
            commitPillUndoTracking(state);
        }

        ImGui::ClearActiveID();
        state.activeTextTarget = ActiveTextTarget::None;
        state.editingBlockId = -1;
        state.editingArgumentIndex = -1;
        state.editingBranchIndex = -1;
        state.editingJustStarted = false;
        state.fieldPopup.windowHovered = false;
        state.fieldPopup.pillHovered = false;
        state.fieldPopup.draggingSelection = false;
        state.fieldPopup.popupMin = {};
        state.fieldPopup.popupMax = {};
        stopPillTextInputIfIdle();
    }
}

void focusCanvasOnBlock(EditorState& state, int blockId)
{
    const Block* b = findBlock(state, blockId);
    if (!b)
        return;

    if (b->tabId != state.activeTabId)
        switchActiveTab(state, b->tabId);

    selectSingleBlock(state, blockId);

    if (state.canvasSize.x <= 10.0f || state.canvasSize.y <= 10.0f)
        return;

    float dpi = std::max(0.1f, ImGui::GetStyle().FontScaleDpi);
    float padFactor = 0.72f;

    float maxZoomW = (state.canvasSize.x * padFactor) / (std::max(120.0f, b->rect.w) * dpi);
    float maxZoomH = (state.canvasSize.y * padFactor) / (std::max(44.0f, b->rect.h) * dpi);

    float targetZoom = (b->kind == BlockKind::Container)
        ? std::clamp(std::min(maxZoomW, maxZoomH), 0.65f, 1.25f)
        : std::clamp(std::min(1.05f, maxZoomW), 0.55f, 1.15f);

    state.zoom = targetZoom;
    float ez = effectiveZoom(state);

    float visibleW = state.canvasSize.x / ez;
    float visibleH = state.canvasSize.y / ez;

    state.camX = (b->rect.x + b->rect.w * 0.5f) - visibleW * 0.5f;
    if (b->rect.h <= visibleH * 0.85f)
        state.camY = (b->rect.y + b->rect.h * 0.5f) - visibleH * 0.5f;
    else
        state.camY = b->rect.y - 40.0f / ez;

    syncActiveTabCamera(state);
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
static int valueTypeToShapeId(ValueType vt)
{
    switch (vt)
    {
    case ValueType::Bool:       return 1; // Pointed Hexagon < >
    case ValueType::String:     return 2; // Tight String [ ]
    case ValueType::Color:      return 3; // Swatch Pill
    case ValueType::Vector2:
    case ValueType::Vector3:
    case ValueType::Rect:
    case ValueType::Struct:     return 4; // Octagon
    case ValueType::Resource:
    case ValueType::List:       return 5; // Tag
    case ValueType::Number:
    case ValueType::Any:
    case ValueType::Comparable:
    default:                    return 0; // Capsule ( )
    }
}

void drawTypedPillShape(ImDrawList* drawList, ImVec2 pillMin, ImVec2 pillMax,
    ValueType vt, float ez, ImU32 fillCol, ImU32 borderCol, float borderThick)
{
    float pillW = pillMax.x - pillMin.x;
    float pillH = pillMax.y - pillMin.y;
    float midY  = (pillMin.y + pillMax.y) * 0.5f;
    int shapeId = valueTypeToShapeId(vt);

    if (shapeId == 1) // Pointed Hexagon < >
    {
        float tip = std::min(pillH * 0.42f, pillW * 0.28f);
        ImVec2 pts[6] = {
            ImVec2(pillMin.x + tip, pillMin.y),
            ImVec2(pillMax.x - tip, pillMin.y),
            ImVec2(pillMax.x,       midY),
            ImVec2(pillMax.x - tip, pillMax.y),
            ImVec2(pillMin.x + tip, pillMax.y),
            ImVec2(pillMin.x,       midY)
        };
        drawList->AddConvexPolyFilled(pts, 6, fillCol);
        if (borderThick > 0.0f)
            drawList->AddPolyline(pts, 6, borderCol, ImDrawFlags_Closed, borderThick);
        return;
    }

    if (shapeId == 4 || shapeId == 5) // Octagon / Resource Tag
    {
        float cut = std::min(pillH * (shapeId == 5 ? 0.34f : 0.26f), pillW * 0.22f);
        ImVec2 pts[8] = {
            ImVec2(pillMin.x + cut, pillMin.y),
            ImVec2(pillMax.x - cut, pillMin.y),
            ImVec2(pillMax.x,       pillMin.y + cut),
            ImVec2(pillMax.x,       pillMax.y - cut),
            ImVec2(pillMax.x - cut, pillMax.y),
            ImVec2(pillMin.x + cut, pillMax.y),
            ImVec2(pillMin.x,       pillMax.y - cut),
            ImVec2(pillMin.x,       pillMin.y + cut)
        };
        drawList->AddConvexPolyFilled(pts, 8, fillCol);
        if (borderThick > 0.0f)
            drawList->AddPolyline(pts, 8, borderCol, ImDrawFlags_Closed, borderThick);
        return;
    }

    float rounding = (shapeId == 2) ? (3.0f * ez) : ((shapeId == 3) ? (6.0f * ez) : (pillH * 0.5f));
    drawList->AddRectFilled(pillMin, pillMax, fillCol, rounding);
    if (borderThick > 0.0f)
        drawList->AddRect(pillMin, pillMax, borderCol, rounding, 0, borderThick);
}

static void drawRowTextAndPills(ImDrawList* drawList, EditorState& state, const Block& b, int branchIndex,
    const std::vector<ArgSlot>& slots, const std::vector<std::string>& staticParts,
    const std::vector<float>& staticLocalX, const std::vector<SDL_FRect>& slotLocalRects,
    ImVec2 rowScreenPos, float rowH, float yBias,
    const Block* draggedReporter, const SlotSnapTarget& activeSlotSnap)
{
    float ez = effectiveZoom(state);
    float fontSize = std::max(6.0f, 16.0f * ez);
    float textH = state.blockFont ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "Ay").y : fontSize;
    float textY = rowScreenPos.y + (rowH - textH) * 0.5f + yBias;
    const CuteeColors& tc = state.theme.colors;
    bool isBranchRow = (branchIndex > 0);

    for (int i = 0; i < int(staticParts.size()); i++)
    {
        if (!staticParts[i].empty())
        {
            drawBoldText(drawList, state.blockFont, fontSize,
                ImVec2(rowScreenPos.x + staticLocalX[i] * ez, textY),
                vec4ToU32(tc.blockText), staticParts[i]);
        }
    }

    for (int i = 0; i < int(slotLocalRects.size()) && i < int(slots.size()); i++)
    {
        const ArgSlot& slot = slots[i];
        const SDL_FRect& localPill = slotLocalRects[i];
        ImVec2 pillMin(rowScreenPos.x + localPill.x * ez, rowScreenPos.y + localPill.y * ez);
        ImVec2 pillMax(pillMin.x + localPill.w * ez, pillMin.y + localPill.h * ez);

        bool isCompatibleTarget = draggedReporter &&
            !isInSubtree(state, draggedReporter->id, b.id) &&
            !isBlockBeingDragged(state, b.id) &&
            canReporterSnapIntoSlot(state, b, branchIndex, i, *draggedReporter);
        bool isActiveSnap = isCompatibleTarget && activeSlotSnap.valid &&
            activeSlotSnap.targetBlockId == b.id &&
            activeSlotSnap.branchIndex == branchIndex &&
            activeSlotSnap.slotIndex == i;

        if (slot.reporterBlockId != -1)
        {
            // Highlight occupied slot edge cleanly if a compatible Reporter is hovering to swap/pop it out
            if (isActiveSnap)
                drawTypedPillShape(drawList, pillMin, pillMax, slot.expectedType, ez, 0, IM_COL32(255, 0, 220, 255), 3.0f * ez);
            continue;
        }

        float pillW = pillMax.x - pillMin.x;
        float pillH = pillMax.y - pillMin.y;

        const FieldSpec* field = isBranchRow ? nullptr : getBlockFieldSpec(state, b, i);
        bool isDropdown = (field && field->kind == FieldKind::Dropdown);
        bool isBoolDropdown = (slot.expectedType == ValueType::Bool && slot.acceptsReporter && !isDropdown);

        bool isEditingThis = (state.editingBlockId == b.id &&
                              state.editingBranchIndex == branchIndex &&
                              state.editingArgumentIndex == i);
        bool isUnifiedTextPill = isEditingThis && ((!isDropdown && !isBoolDropdown) || state.fieldPopup.forceKeyboard);
        if (isUnifiedTextPill)
            continue;

        ImU32 borderCol = vec4ToU32(withAlpha(tc.border, 0.65f));
        float borderThick = 1.0f * ez;
        if (isActiveSnap)
        {
            borderCol = IM_COL32(255, 0, 220, 255);
            borderThick = 3.0f * ez;
        }
        else if (isCompatibleTarget)
        {
            borderCol = vec4ToU32(withAlpha(tc.accent, 0.78f));
            borderThick = 1.7f * ez;
        }
        else if (isEditingThis)
        {
            borderCol = vec4ToU32(tc.accent);
            borderThick = 1.5f * ez;
        }

        drawTypedPillShape(drawList, pillMin, pillMax, slot.expectedType, ez, vec4ToU32(tc.pillBg), borderCol, borderThick);

        float leftPad  = (slot.expectedType == ValueType::Bool) ? (10.0f * ez) : (7.0f * ez);
        float rightPad = isDropdown ? (16.0f * ez) : leftPad;

        SDL_Color pillSw{};
        if (slot.expectedType == ValueType::Color &&
            tryResolvePillColorSwatch(state, field, slot.literal, pillSw))
        {
            float dotR = 5.5f * ez;
            ImVec2 dotC(pillMin.x + 11.0f * ez, pillMin.y + pillH * 0.5f);
            drawList->AddCircleFilled(dotC, dotR, IM_COL32(pillSw.r, pillSw.g, pillSw.b, pillSw.a));
            drawList->AddCircle(dotC, dotR, vec4ToU32(tc.textPrimary), 0, 1.0f);
            leftPad += 14.0f * ez;
        }

        std::string arg = formatSlotLiteralForDisplay(state, slot);
        float argW = (state.blockFont && !arg.empty())
            ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, arg.c_str(), arg.c_str() + arg.size()).x + 0.7f
            : 0.0f;

        float pillTextX = 0.0f;
        bool hasLeftOrRightIcon = isDropdown || (leftPad > ((slot.expectedType == ValueType::Bool) ? (10.5f * ez) : (7.5f * ez)));
        if (!hasLeftOrRightIcon)
        {
            pillTextX = pillMin.x + (pillW - argW) * 0.5f;
        }
        else
        {
            float innerW = std::max(1.0f, pillW - leftPad - rightPad);
            pillTextX = pillMin.x + leftPad + std::max(0.0f, (innerW - argW) * 0.5f);
        }
        float pillTextY = pillMin.y + (pillH - textH) * 0.5f;
        drawBoldText(drawList, state.blockFont, fontSize, ImVec2(pillTextX, pillTextY), vec4ToU32(tc.pillText), arg);

        if (isDropdown)
        {
            float ax = pillMax.x - 10.0f * ez;
            float ay = pillMin.y + pillH * 0.5f;
            float sz = 4.2f * ez;
            drawList->AddTriangleFilled(
                ImVec2(ax - sz, ay - sz * 0.45f),
                ImVec2(ax + sz, ay - sz * 0.45f),
                ImVec2(ax, ay + sz * 0.65f),
                vec4ToU32(tc.accent)
            );
        }
    }
}

static void drawInlineMutatorMiniBtn(ImDrawList* dl, EditorState& state, int blockId, int branchIdx,
    MutatorAction action, const char* label, ImVec2 pos, ImVec2 size, float ez, bool enabled = true)
{
    const CuteeColors& tc = state.theme.colors;
    ImVec2 pMax(pos.x + size.x, pos.y + size.y);
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool hovered = enabled && (mouse.x >= pos.x && mouse.x <= pMax.x && mouse.y >= pos.y && mouse.y <= pMax.y);

    ImU32 fillCol = !enabled ? vec4ToU32(withAlpha(tc.pillBg, 0.35f))
                             : (hovered ? vec4ToU32(tc.frameHovered) : vec4ToU32(withAlpha(tc.pillBg, 0.85f)));
    ImU32 bdrCol  = hovered ? vec4ToU32(tc.accent) : vec4ToU32(withAlpha(tc.border, 0.7f));
    ImU32 txtCol  = !enabled ? vec4ToU32(tc.iconDisabled) : (hovered ? vec4ToU32(tc.accent) : vec4ToU32(tc.pillText));

    dl->AddRectFilled(pos, pMax, fillCol, 4.0f * ez);
    dl->AddRect(pos, pMax, bdrCol, 4.0f * ez, 0, 1.0f * ez);

    float fontSize = std::max(6.0f, 12.0f * ez);
    ImVec2 tSz = state.uiFont ? state.uiFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label) : ImVec2(10.0f, fontSize);
    drawBoldText(dl, state.uiFont, fontSize,
        ImVec2(pos.x + (size.x - tSz.x) * 0.5f, pos.y + (size.y - tSz.y) * 0.5f), txtCol, label);

    if (enabled)
        state.mutatorHitRects.push_back({ { pos.x, pos.y, size.x, size.y }, blockId, branchIdx, action });
}

static void drawArrowToggleIcon(ImDrawList* drawList, ImVec2 pos, float btnSz, float ez, bool isInline, ImU32 col)
{
    float cx = pos.x + btnSz * 0.5f;
    float cy = pos.y + btnSz * 0.5f;
    float r  = 4.5f * ez;
    float th = std::max(1.3f, 1.6f * ez);
    if (isInline)
    {
        drawList->AddLine(ImVec2(cx, cy - r), ImVec2(cx, cy + r * 0.6f), col, th);
        ImVec2 tip[3] = { ImVec2(cx - r * 0.55f, cy + r * 0.1f), ImVec2(cx, cy + r * 0.85f), ImVec2(cx + r * 0.55f, cy + r * 0.1f) };
        drawList->AddPolyline(tip, 3, col, ImDrawFlags_None, th);
    }
    else
    {
        drawList->AddLine(ImVec2(cx - r, cy), ImVec2(cx + r * 0.6f, cy), col, th);
        ImVec2 tip[3] = { ImVec2(cx + r * 0.1f, cy - r * 0.55f), ImVec2(cx + r * 0.85f, cy), ImVec2(cx + r * 0.1f, cy + r * 0.55f) };
        drawList->AddPolyline(tip, 3, col, ImDrawFlags_None, th);
    }
}

static void drawSdfBlockAndOverlay(ImDrawList* drawList, EditorState& state, Block& b, bool isDragged,
    const Block* draggedReporter, const SlotSnapTarget& activeSlotSnap, bool previewInlineMorph = false)
{
    float ez = effectiveZoom(state);
    ImVec2 screenPos = worldToScreen(b.rect.x, b.rect.y, state);
    float w = b.rect.w * ez;
    float h = b.rect.h * ez;
    bool isEmptySwitch = (b.kind == BlockKind::Container && b.mutatorKind == "switch" && b.branches.empty());
    bool isExpandedContainer = (b.kind == BlockKind::Container && b.viewMode == ContainerViewMode::Expanded && !isEmptySwitch);
    bool isSingleInline = isExpandedContainer && b.branches.size() == 1 && b.branches[0].isInline;
    bool attachedInline = isBlockAttachedInline(state, b);

    SdfDrawCallbackData cbData = makeCallbackData(state);
    SdfBlockDrawItem& it = cbData.item;
    it.bodyRect = ImVec4(screenPos.x, screenPos.y, screenPos.x + w, screenPos.y + h);
    it.color = ImVec4(b.color.r / 255.0f, b.color.g / 255.0f, b.color.b / 255.0f, b.color.a / 255.0f);

    if (b.kind == BlockKind::Hat)                                it.blockKind = 2;
    else if (isExpandedContainer && !isSingleInline)             it.blockKind = 1;
    else if (b.kind == BlockKind::Cap)                           it.blockKind = 3;
    else if (b.kind == BlockKind::Reporter)                      it.blockKind = 4;
    else                                                         it.blockKind = 0;

    if (isSingleInline)
    {
        it.connFlags = 1;
        it.sideNotchY = screenPos.y + b.headerHeight * 0.5f * ez;
    }
    else if ((attachedInline && !isDragged) || previewInlineMorph)
    {
        it.connFlags = (2 | 4 | 8);
        it.sideNotchY = screenPos.y + b.headerHeight * 0.5f * ez;
    }

    it.valueShape = (b.kind == BlockKind::Reporter) ? valueTypeToShapeId(b.returnType) : 0;
    it.cornerRadius = BLOCK_CORNER_RADIUS * ez;
    it.filletRadius = 5.0f * ez;
    it.zoom = ez;
    it.selected = b.selected;
    it.hovered = (state.hoveredId == b.id) || isDragged;
    it.dragged = isDragged;
    it.accentColor = (b.selected || isDragged)
        ? state.theme.colors.blockSelectOutline
        : state.theme.colors.blockHoverOutline;

    bool hasCompileError = std::find(state.errorBlockIds.begin(), state.errorBlockIds.end(), b.id) != state.errorBlockIds.end();
    if (hasCompileError)
    {
        it.selected = true;
        it.accentColor = state.theme.colors.statusError;
    }

    if (isExpandedContainer && !isSingleInline)
    {
        float headerH = b.headerHeight * ez;
        float spineW  = CONTAINER_SPINE_W * ez;
        float footerH = getContainerFooterHeight(b) * ez;
        float footerTopY = screenPos.y + h - footerH;

        float br0Right = screenPos.x + (b.branches[0].isInline ? b.branches[0].barWidth : b.rect.w) * ez;
        float mainHeaderBot = (b.mutatorKind == "switch" && !b.branches.empty())
            ? (screenPos.y + b.branches[0].localOffsetY * ez)
            : (screenPos.y + headerH);

        it.headerRect = ImVec4(screenPos.x, screenPos.y, br0Right, mainHeaderBot);
        it.spineRect  = ImVec4(screenPos.x, screenPos.y, screenPos.x + spineW, screenPos.y + h);
        it.footerRect = ImVec4(screenPos.x, footerTopY, screenPos.x + w, screenPos.y + h);

        int bCount = std::clamp(int(b.branches.size()), 1, kMaxSdfBranches);
        it.branchCount = bCount;
        it.branchInlineMask = 0;

        for (int bi = 0; bi < bCount; bi++)
        {
            const BlockBranch& br = b.branches[bi];
            float barTop = (bi == 0) ? screenPos.y : (screenPos.y + (br.localOffsetY - br.headerHeight) * ez);
            float barH   = (bi == 0) ? headerH : (br.headerHeight * ez);
            float barBot = barTop + barH;

            if (br.isInline)
            {
                it.branchInlineMask |= (1 << bi);
                it.branchMouths[bi] = ImVec2(barTop, barBot);
            }
            else
            {
                float mTop = screenPos.y + br.localOffsetY * ez;
                float mBot = mTop + br.innerHeight * ez;
                it.branchMouths[bi] = ImVec2(mTop, mBot);
            }

            if (bi > 0)
            {
                float barRight = screenPos.x + (br.isInline ? br.barWidth : b.rect.w) * ez;
                it.branchBars[bi] = ImVec4(screenPos.x, barTop, barRight, barBot);
            }
        }
    }

    state.frameDrawCallbacks.push_back(cbData);
    drawList->AddCallback(BlockCanvasRenderer::renderCallback, &state.frameDrawCallbacks.back());
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

    float headerH = b.headerHeight * ez;
    float hatBias = (b.kind == BlockKind::Hat) ? (4.0f * ez) : 0.0f;
    ImVec2 mouse = ImGui::GetIO().MousePos;

    // Top-left Fold / Unfold chevron on every Container
    if (b.kind == BlockKind::Container && !isDragged)
    {
        float btnSz = 16.0f * ez;
        ImVec2 fPos(screenPos.x + 6.0f * ez, screenPos.y + (headerH - btnSz) * 0.5f);
        bool fHov = (mouse.x >= fPos.x && mouse.x <= fPos.x + btnSz && mouse.y >= fPos.y && mouse.y <= fPos.y + btnSz);
        ImU32 chevCol = fHov ? vec4ToU32(state.theme.colors.accent) : hexU32(0xFFFFFF, 0xCC);
        float cx = fPos.x + btnSz * 0.5f;
        float cy = fPos.y + btnSz * 0.5f;
        float cr = 4.2f * ez;
        if (b.viewMode == ContainerViewMode::Folded)
        {
            ImVec2 pts[3] = { ImVec2(cx - cr * 0.45f, cy - cr), ImVec2(cx + cr * 0.55f, cy), ImVec2(cx - cr * 0.45f, cy + cr) };
            drawList->AddPolyline(pts, 3, chevCol, ImDrawFlags_None, std::max(1.4f, 1.8f * ez));
        }
        else
        {
            ImVec2 pts[3] = { ImVec2(cx - cr, cy - cr * 0.45f), ImVec2(cx, cy + cr * 0.55f), ImVec2(cx + cr, cy - cr * 0.45f) };
            drawList->AddPolyline(pts, 3, chevCol, ImDrawFlags_None, std::max(1.4f, 1.8f * ez));
        }
        state.mutatorHitRects.push_back({ { fPos.x, fPos.y, btnSz, btnSz }, b.id, -1, MutatorAction::ToggleFold });
    }

    // Selected-only right-aligned -> / v inline toggle for branch 0
    if (isExpandedContainer && b.selected && !isDragged && b.mutatorKind != "switch" &&
        !b.branches.empty() && (b.branches[0].isInline || canBranchUseInlineMode(state, b, 0)))
    {
        float btnSz = 16.0f * ez;
        float br0Right = screenPos.x + (b.branches[0].isInline ? b.branches[0].barWidth : b.rect.w) * ez;
        ImVec2 iPos(br0Right - btnSz - 8.0f * ez, screenPos.y + (headerH - btnSz) * 0.5f);
        bool iHov = (mouse.x >= iPos.x && mouse.x <= iPos.x + btnSz && mouse.y >= iPos.y && mouse.y <= iPos.y + btnSz);
        ImU32 iCol = iHov ? vec4ToU32(state.theme.colors.accent) : hexU32(0xFFFFFF, 0xCC);
        drawArrowToggleIcon(drawList, iPos, btnSz, ez, b.branches[0].isInline, iCol);
        state.mutatorHitRects.push_back({ { iPos.x, iPos.y, btnSz, btnSz }, b.id, 0, MutatorAction::ToggleInline });
    }

    drawRowTextAndPills(
        drawList, state, b, -1, b.slots, b.staticParts, b.staticLocalX, b.slotLocalRects,
        screenPos, headerH, hatBias, draggedReporter, activeSlotSnap
    );

    if (b.kind == BlockKind::Container && b.viewMode == ContainerViewMode::Folded)
    {
        int innerCount = countBlocksInContainer(state, b);
        char badgeBuf[32];
        std::snprintf(badgeBuf, sizeof(badgeBuf), "{ ... %d }", innerCount);
        float badgeFontSz = std::max(6.0f, 13.0f * ez);
        ImVec2 bSz = state.uiFont ? state.uiFont->CalcTextSizeA(badgeFontSz, FLT_MAX, 0.0f, badgeBuf) : ImVec2(48.0f * ez, badgeFontSz);
        float bw = bSz.x + 14.0f * ez;
        float bh = 22.0f * ez;
        ImVec2 bMin(screenPos.x + w - bw - 10.0f * ez, screenPos.y + (headerH - bh) * 0.5f);
        drawList->AddRectFilled(bMin, ImVec2(bMin.x + bw, bMin.y + bh), vec4ToU32(withAlpha(state.theme.colors.pillBg, 0.85f)), 6.0f * ez);
        drawBoldText(drawList, state.uiFont, badgeFontSz,
            ImVec2(bMin.x + (bw - bSz.x) * 0.5f, bMin.y + (bh - bSz.y) * 0.5f),
            vec4ToU32(state.theme.colors.textDisabled), badgeBuf);
    }

    // Extra branch bars (else if / else / case / default)
    if (isExpandedContainer)
    {
        size_t firstBarIdx = (b.mutatorKind == "switch") ? 0 : 1;
        for (size_t bi = firstBarIdx; bi < b.branches.size(); bi++)
        {
            const BlockBranch& br = b.branches[bi];
            ImVec2 barPos(screenPos.x, screenPos.y + (br.localOffsetY - br.headerHeight) * ez);
            drawRowTextAndPills(
                drawList, state, b, int(bi), br.slots, br.staticParts, br.staticLocalX, br.slotLocalRects,
                barPos, br.headerHeight * ez, 0.0f, draggedReporter, activeSlotSnap
            );

            if (b.selected && !isDragged && (b.mutatorKind == "if" || b.mutatorKind == "switch"))
            {
                float btnS = 18.0f * ez;
                float btnY = barPos.y + (br.headerHeight * ez - btnS) * 0.5f;
                float barRight = screenPos.x + (br.isInline ? br.barWidth : b.rect.w) * ez;
                float rightEdge = barRight - 8.0f * ez;
                bool isFixedTail = (br.kind == BranchKind::Else || br.kind == BranchKind::Default);

                drawInlineMutatorMiniBtn(drawList, state, b.id, int(bi), MutatorAction::RemoveBranch,
                    "x", ImVec2(rightEdge - btnS, btnY), ImVec2(btnS, btnS), ez, true);

                float nextX = rightEdge - btnS * 2.0f - 4.0f * ez;
                if (!isFixedTail)
                {
                    bool canDown = (int(bi) + 1 < int(b.branches.size())) &&
                        b.branches[bi + 1].kind != BranchKind::Else &&
                        b.branches[bi + 1].kind != BranchKind::Default;
                    bool canUp = (bi > firstBarIdx);
                    drawInlineMutatorMiniBtn(drawList, state, b.id, int(bi), MutatorAction::MoveBranchDown,
                        "v", ImVec2(nextX, btnY), ImVec2(btnS, btnS), ez, canDown);
                    nextX -= btnS + 4.0f * ez;
                    drawInlineMutatorMiniBtn(drawList, state, b.id, int(bi), MutatorAction::MoveBranchUp,
                        "^", ImVec2(nextX, btnY), ImVec2(btnS, btnS), ez, canUp);
                    nextX -= btnS + 4.0f * ez;
                }

                if (b.mutatorKind == "if" && (br.isInline || canBranchUseInlineMode(state, b, int(bi))))
                {
                    ImVec2 iPos(nextX, btnY);
                    bool iHov = (mouse.x >= iPos.x && mouse.x <= iPos.x + btnS && mouse.y >= iPos.y && mouse.y <= iPos.y + btnS);
                    ImU32 iCol = iHov ? vec4ToU32(state.theme.colors.accent) : hexU32(0xFFFFFF, 0xCC);
                    drawArrowToggleIcon(drawList, iPos, btnS, ez, br.isInline, iCol);
                    state.mutatorHitRects.push_back({ { iPos.x, iPos.y, btnS, btnS }, b.id, int(bi), MutatorAction::ToggleInline });
                }
            }
        }
    }

    // Selected-only bottom action strip (WORKS for expanded if/switch, inline if, AND empty switch!)
    if ((isExpandedContainer || isEmptySwitch) && b.selected && !isDragged &&
        (b.mutatorKind == "if" || b.mutatorKind == "switch") && int(b.branches.size()) < kMaxSdfBranches)
    {
        float footerH = getContainerFooterHeight(b) * ez;
        if (isSingleInline || isEmptySwitch)
        {
            drawList->AddLine(
                ImVec2(screenPos.x + 2.0f * ez, screenPos.y + h - footerH),
                ImVec2(screenPos.x + w - 2.0f * ez, screenPos.y + h - footerH),
                vec4ToU32(withAlpha(state.theme.colors.blockText, 0.22f)), 1.0f
            );
        }

        float btnH = 21.0f * ez;
        float btnY = screenPos.y + h - footerH + (footerH - btnH) * 0.5f;
        float curX = (isSingleInline || isEmptySwitch)
            ? (screenPos.x + 12.0f * ez)
            : (screenPos.x + CONTAINER_SPINE_W * ez + 22.0f * ez);

        float barStartX = screenPos.x;
        float barWidth = w;

        if (b.mutatorKind == "if")
        {
            bool hasElse = !b.branches.empty() && b.branches.back().kind == BranchKind::Else;
            float w1 = 68.0f * ez;
            float w2 = 54.0f * ez;
            float gap = 6.0f * ez;
            float totalW = hasElse ? w1 : (w1 + gap + w2);
            float curX = barStartX + (barWidth - totalW) * 0.5f;

            drawInlineMutatorMiniBtn(drawList, state, b.id, -1, MutatorAction::AddElseIf,
                "+ else if", ImVec2(curX, btnY), ImVec2(w1, btnH), ez, true);
            if (!hasElse)
            {
                curX += w1 + gap;
                drawInlineMutatorMiniBtn(drawList, state, b.id, -1, MutatorAction::AddElse,
                    "+ else", ImVec2(curX, btnY), ImVec2(w2, btnH), ez, true);
            }
        }
        else
        {
            bool hasDef = !b.branches.empty() && b.branches.back().kind == BranchKind::Default;
            float w1 = 56.0f * ez;
            float w2 = 70.0f * ez;
            float gap = 6.0f * ez;
            float totalW = hasDef ? w1 : (w1 + gap + w2);
            float curX = barStartX + (barWidth - totalW) * 0.5f;

            drawInlineMutatorMiniBtn(drawList, state, b.id, -1, MutatorAction::AddCase,
                "+ case", ImVec2(curX, btnY), ImVec2(w1, btnH), ez, true);
            if (!hasDef)
            {
                curX += w1 + gap;
                drawInlineMutatorMiniBtn(drawList, state, b.id, -1, MutatorAction::AddDefault,
                    "+ default", ImVec2(curX, btnY), ImVec2(w2, btnH), ez, true);
            }
        }
    }

    if (!b.warningText.empty())
    {
        float r = 8.5f * ez;
        ImVec2 c(screenPos.x + w - 2.0f * ez, screenPos.y + 4.0f * ez);
        ImVec2 p0(c.x, c.y - r);
        ImVec2 p1(c.x + r * 0.95f, c.y + r * 0.78f);
        ImVec2 p2(c.x - r * 0.95f, c.y + r * 0.78f);
        drawList->AddTriangleFilled(p0, p1, p2, vec4ToU32(state.theme.colors.statusWarning));

        float centroidY = (p0.y + p1.y + p2.y) / 3.0f;
        ImU32 bangCol = hexU32(0x000020);
        float barHalfW = std::max(0.8f, 1.1f * ez);
        drawList->AddRectFilled(
            ImVec2(c.x - barHalfW, centroidY - r * 0.42f),
            ImVec2(c.x + barHalfW, centroidY + r * 0.14f),
            bangCol, barHalfW
        );
        drawList->AddCircleFilled(ImVec2(c.x, centroidY + r * 0.36f), barHalfW * 1.05f, bangCol, 10);
    }
}

static void drawGlowingSnapBar(ImDrawList* drawList, EditorState& state, const SnapTarget& snap)
{
    float ez = effectiveZoom(state);
    ImVec2 p = worldToScreen(snap.previewX, snap.previewY, state);

    SdfDrawCallbackData cbData = makeCallbackData(state);
    if (snap.inlineRight)
    {
        float h = snap.previewW * ez;
        cbData.item.bodyRect = ImVec4(p.x, p.y, p.x, p.y + h);
        cbData.item.isVerticalSnapBar = true;
        cbData.item.sideNotchY = p.y + h * 0.5f;
    }
    else
    {
        float w = snap.previewW * ez;
        cbData.item.bodyRect = ImVec4(p.x, p.y, p.x + w, p.y);
        cbData.item.isVerticalSnapBar = false;
    }
    cbData.item.zoom = ez;
    cbData.item.isSnapBar = true;
    cbData.item.accentColor = state.theme.colors.snapBar;

    state.frameDrawCallbacks.push_back(cbData);
    drawList->AddCallback(BlockCanvasRenderer::renderCallback, &state.frameDrawCallbacks.back());
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

static void drawCanvasDotGrid(ImDrawList* drawList, const EditorState& state)
{
    if (!state.showCanvasGrid) return;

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
            drawList->AddCircleFilled(ImVec2(state.canvasOrigin.x + x, state.canvasOrigin.y + y), dotRadius, vec4ToU32(state.theme.colors.canvasDotGrid));
    }
}

static void drawMarqueeSelectionBox(ImDrawList* drawList, const EditorState& state)
{
    if (!state.boxSelectActive)
        return;

    ImVec2 p0 = worldToScreen(state.boxSelectStartWorld.x, state.boxSelectStartWorld.y, state);
    ImVec2 p1 = worldToScreen(state.boxSelectEndWorld.x, state.boxSelectEndWorld.y, state);

    ImVec2 rMin(std::min(p0.x, p1.x), std::min(p0.y, p1.y));
    ImVec2 rMax(std::max(p0.x, p1.x), std::max(p0.y, p1.y));

    drawList->AddRectFilled(rMin, rMax, vec4ToU32(state.theme.colors.marqueeFill), 2.0f);
    drawList->AddRect(rMin, rMax, vec4ToU32(state.theme.colors.marqueeBorder), 2.0f, 0, 1.5f);
}

#pragma endregion

#pragma region Right-Click Context Menu

static void openBlockPillForEdit(EditorState& state, int blockId, int argIndex, int branchIndex = 0)
{
    const Block* b = findBlock(state, blockId);
    if (!b)
        return;

    const std::vector<SDL_FRect>* rects = (branchIndex < 0)
        ? &b->slotLocalRects
        : ((branchIndex > 0 && branchIndex < int(b->branches.size())) ? &b->branches[branchIndex].slotLocalRects : nullptr);
    if (!rects || argIndex < 0 || argIndex >= int(rects->size()))
        return;

    float originY = (branchIndex < 0)
        ? b->rect.y
        : (b->rect.y + b->branches[branchIndex].localOffsetY - b->branches[branchIndex].headerHeight);

    float ez = effectiveZoom(state);
    ImVec2 rowScreen = worldToScreen(b->rect.x, originY, state);
    const SDL_FRect& lp = (*rects)[argIndex];
    ImVec2 pillMin(rowScreen.x + lp.x * ez, rowScreen.y + lp.y * ez);
    ImVec2 pillMax(pillMin.x + lp.w * ez, pillMin.y + lp.h * ez);

    startEditingArgument(state, blockId, argIndex, pillMin, pillMax, branchIndex);
    selectSingleBlock(state, blockId);
}

static void drawCanvasContextMenu(EditorState& state)
{
    if (!ImGui::BeginPopup("##CanvasContextMenu"))
        return;

    int selectedCount = countSelectedBlocks(state);

    if (state.contextBlockId != -1 && selectedCount <= 1)
    {
        Block* b = findBlock(state, state.contextBlockId);
        if (!b)
        {
            ImGui::EndPopup();
            return;
        }

        if (!b->slots.empty())
        {
            if (ImGui::MenuItem(tr(state, "canvas.edit_value", "Edit Value...")))
                openBlockPillForEdit(state, b->id, 0);
            ImGui::Separator();
        }

        if (ImGui::MenuItem(tr(state, "canvas.select_stack", "Select Stack")))
            selectWholeStack(state, b->id);

        if (b->kind == BlockKind::Container)
        {
            if (ImGui::MenuItem(b->viewMode == ContainerViewMode::Folded
                ? tr(state, "canvas.unfold", "Unfold Container")
                : tr(state, "canvas.fold", "Fold Container")))
            {
                toggleContainerFold(state, b->id);
            }
            if (b->viewMode == ContainerViewMode::Expanded && !b->branches.empty() &&
                (b->branches[0].isInline || canContainerUseInlineMode(state, *b)))
            {
                if (ImGui::MenuItem(b->branches[0].isInline
                    ? tr(state, "canvas.inline_disable", "Expand to C-Shape")
                    : tr(state, "canvas.inline_enable", "Inline (1-Line Mode)")))
                {
                    toggleContainerInline(state, b->id);
                }
            }
        }

        if (state.tabs.size() > 1 && ImGui::BeginMenu(tr(state, "canvas.move_stack_tab", "Move Stack to Tab")))
        {
            for (const ScriptTab& tab : state.tabs)
            {
                if (tab.id == b->tabId)
                    continue;
                std::string label = tab.name + "###MoveTab_" + std::to_string(tab.id);
                if (ImGui::MenuItem(label.c_str()))
                {
                    moveStackToTab(state, b->id, tab.id);
                    break;
                }
            }
            ImGui::EndMenu();
        }

        bool connectedAbove = (b->prevId != -1 || b->parentId != -1);
        bool connectedBelow = (b->nextId != -1);
        if (connectedAbove || connectedBelow)
        {
            if (ImGui::MenuItem(tr(state, "canvas.pull_out_one", "Pull Out (1 Block)")))
                pullOutSingleBlock(state, b->id);
        }
        if (connectedAbove && connectedBelow)
        {
            if (ImGui::MenuItem(tr(state, "canvas.split_here", "Split Stack Here")))
                splitStackAbove(state, b->id);
        }

        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "canvas.dup_block", "Duplicate Block"), "Ctrl+D"))
            duplicateSingleBlock(state, b->id, &state.contextWorldPos);
        if (ImGui::MenuItem(tr(state, "canvas.dup_stack", "Duplicate Stack"), "Ctrl+Shift+D"))
            duplicateBlockStack(state, b->id, &state.contextWorldPos);

        if (ImGui::MenuItem(tr(state, "canvas.copy_block", "Copy Single Block"), "Ctrl+C"))
            copySingleBlock(state, b->id);
        if (ImGui::MenuItem(tr(state, "canvas.copy_stack", "Copy Block Stack"), "Ctrl+Shift+C"))
            copyBlockStack(state, b->id);

        if (ImGui::MenuItem(tr(state, "canvas.paste_here", "Paste Here"), "Ctrl+V", false, !state.clipboard.empty()))
            pasteClipboard(state, state.contextWorldPos);

        if (!b->docUrl.empty())
        {
            ImGui::Separator();
            if (ImGui::MenuItem(tr(state, "canvas.open_docs", "Open Docs"), "Alt+Click"))
                SDL_OpenURL(b->docUrl.c_str());
        }

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Text, state.theme.colors.statusError);
        if (ImGui::MenuItem(tr(state, "canvas.del_single", "Delete Single (Keep Stack)"), "Backspace"))
            deleteSelectedBlocks(state, false);
        if (ImGui::MenuItem(tr(state, "canvas.del_stack", "Delete Stack(s)"), "Delete"))
            deleteSelectedBlocks(state, true);
        ImGui::PopStyleColor();
    }
    else if (state.contextBlockId != -1 && selectedCount > 1)
    {
        ImGui::TextDisabled(tr(state, "canvas.selected_count", "%d blocks selected"), selectedCount);
        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "canvas.pull_out_sel", "Pull Out Selected")))
            pullOutSelectedBlocks(state);

        if (state.tabs.size() > 1 && ImGui::BeginMenu(tr(state, "canvas.move_sel_tab", "Move Selected to Tab")))
        {
            for (const ScriptTab& tab : state.tabs)
            {
                if (tab.id == state.activeTabId)
                    continue;
                std::string label = tab.name + "###MoveSelTab_" + std::to_string(tab.id);
                if (ImGui::MenuItem(label.c_str()))
                {
                    moveSelectedToTab(state, tab.id);
                    break;
                }
            }
            ImGui::EndMenu();
        }

        if (ImGui::MenuItem(tr(state, "canvas.copy_sel", "Copy Selected"), "Ctrl+C"))
            copySelectedBlocks(state);
        if (ImGui::MenuItem(tr(state, "canvas.copy_sel_stacks", "Copy Selected Stack(s)"), "Ctrl+Shift+C"))
            copySelectedStacks(state);
        if (ImGui::MenuItem(tr(state, "canvas.dup_sel", "Duplicate Selected"), "Ctrl+D"))
            duplicateSelectedBlocks(state, &state.contextWorldPos);
        if (ImGui::MenuItem(tr(state, "canvas.dup_sel_stacks", "Duplicate Selected Stack(s)"), "Ctrl+Shift+D"))
            duplicateSelectedStacks(state, &state.contextWorldPos);
        if (ImGui::MenuItem(tr(state, "canvas.paste_here", "Paste Here"), "Ctrl+V", false, !state.clipboard.empty()))
            pasteClipboard(state, state.contextWorldPos);

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Text, state.theme.colors.statusError);
        if (ImGui::MenuItem(tr(state, "canvas.del_sel_keep", "Delete Selected (Keep Inside)"), "Backspace"))
            deleteSelectedBlocks(state, false);
        if (ImGui::MenuItem(tr(state, "canvas.del_sel_all", "Delete Selected (+ Inside)"), "Delete"))
            deleteSelectedBlocks(state, true);
        ImGui::PopStyleColor();
    }
    else
    {
        if (ImGui::MenuItem(tr(state, "canvas.undo", "Undo"), "Ctrl+Z", false, canUndoBlockHistory(state)))
            undoBlockHistory(state);
        if (ImGui::MenuItem(tr(state, "canvas.redo", "Redo"), "Ctrl+Shift+Z", false, canRedoBlockHistory(state)))
            redoBlockHistory(state);

        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "canvas.paste_here", "Paste Here"), "Ctrl+V", false, !state.clipboard.empty()))
            pasteClipboard(state, state.contextWorldPos);

        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "canvas.select_all", "Select All"), "Ctrl+A", false, !state.blocks.empty()))
            selectAllBlocks(state);
        if (ImGui::MenuItem(tr(state, "canvas.clear_sel", "Clear Selection"), nullptr, false, selectedCount > 0))
            clearSelection(state);

        ImGui::Separator();

        if (ImGui::MenuItem(state.mouseInputsEnabled
            ? tr(state, "canvas.mouse_keys_on", "Mouse Keys: ON")
            : tr(state, "canvas.mouse_keys_off", "Mouse Keys: OFF")))
        {
            state.mouseInputsEnabled = !state.mouseInputsEnabled;
        }
        if (ImGui::MenuItem(tr(state, "canvas.reset_view", "Reset View (100%)")))
        {
            state.camX = 0.0f;
            state.camY = 0.0f;
            state.zoom = 1.0f;
            syncActiveTabCamera(state);
        }

        if (ImGui::MenuItem(tr(state, "canvas.reset_layout", "Reset Layout")))
            state.resetLayoutRequested = true;

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Text, state.theme.colors.statusSuccess);
        if (ImGui::MenuItem(tr(state, "canvas.run", "Run (Build & Launch)"), "F5"))
            triggerBuildAndRun(state);
        ImGui::PopStyleColor();
    }

    ImGui::EndPopup();
}

#pragma endregion

#pragma region Canvas Mouse & Keyboard Input

// Checks using the current frame's mouse position so clicking onto another pill switches cleanly in 1 click
static bool isMouseOverOpenPillOrPopup(const EditorState& state, ImVec2 mousePos)
{
    if (state.editingBlockId == -1)
        return false;

    if (state.fieldPopup.draggingSelection)
        return true;

    if (mousePos.x >= state.fieldPopup.popupMin.x && mousePos.x <= state.fieldPopup.popupMax.x &&
        mousePos.y >= state.fieldPopup.popupMin.y && mousePos.y <= state.fieldPopup.popupMax.y)
        return true;

    const Block* editBlock = findBlock(state, state.editingBlockId);
    if (!editBlock)
        return false;

    const std::vector<SDL_FRect>* rects = (state.editingBranchIndex < 0)
        ? &editBlock->slotLocalRects
        : ((state.editingBranchIndex > 0 && state.editingBranchIndex < int(editBlock->branches.size()))
            ? &editBlock->branches[state.editingBranchIndex].slotLocalRects : nullptr);

    if (rects && state.editingArgumentIndex >= 0 && state.editingArgumentIndex < int(rects->size()))
    {
        float ez = effectiveZoom(state);
        float originY = (state.editingBranchIndex < 0)
            ? editBlock->rect.y
            : (editBlock->rect.y + editBlock->branches[state.editingBranchIndex].localOffsetY -
                editBlock->branches[state.editingBranchIndex].headerHeight);
        const SDL_FRect& lp = (*rects)[state.editingArgumentIndex];
        ImVec2 rowScreen = worldToScreen(editBlock->rect.x, originY, state);
        ImVec2 pMin(rowScreen.x + lp.x * ez, rowScreen.y + lp.y * ez);
        ImVec2 pMax(pMin.x + lp.w * ez, pMin.y + lp.h * ez);

        if (mousePos.x >= pMin.x && mousePos.x <= pMax.x &&
            mousePos.y >= pMin.y && mousePos.y <= pMax.y)
            return true;
    }

    return false;
}

static void resolvePendingCollapseNow(EditorState& state)
{
    if (state.pendingCollapseSelectId != -1)
    {
        selectSingleBlock(state, state.pendingCollapseSelectId);
        state.pendingCollapseSelectId = -1;
    }
}

static void handleCanvasInteractions(EditorState& state)
{
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 mousePos = io.MousePos;
    ImVec2 worldMouse = screenToWorld(mousePos, state);
    bool canvasFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    static int pendingClickSyncId = -1;

    if (state.pendingCollapseSelectId != -1 && state.draggedId == -1 && state.pendingDragId == -1)
    {
        if (ImGui::GetTime() - state.pendingCollapseStartTime >= double(io.MouseDoubleClickTime))
            resolvePendingCollapseNow(state);
    }

    bool mouseInsideCanvasArea =
        mousePos.x >= state.canvasOrigin.x && mousePos.x <= state.canvasOrigin.x + state.canvasSize.x &&
        mousePos.y >= state.canvasOrigin.y && mousePos.y <= state.canvasOrigin.y + state.canvasSize.y;
    bool canvasHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouseInsideCanvasArea;

    state.hoveredId = -1;
    if (canvasHovered && state.draggedId == -1 && !state.boxSelectActive)
        state.hoveredId = findTopBlockAt(state, worldMouse);

    if (canvasHovered && std::abs(io.MouseWheel) > 0.001f)
    {
        ImVec2 worldBefore = screenToWorld(mousePos, state);
        state.zoom = std::clamp(state.zoom + io.MouseWheel * 0.1f, 0.35f, 2.5f);
        float ez = effectiveZoom(state);
        state.camX = worldBefore.x - (mousePos.x - state.canvasOrigin.x) / ez;
        state.camY = worldBefore.y - (mousePos.y - state.canvasOrigin.y) / ez;
    }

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

    // Start dragging a new block from the Left Template Sidebar once mouse moves >= 5px
    if (state.pendingTemplateIndex != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(mousePos.x - state.pressMousePos.x, mousePos.y - state.pressMousePos.y);
        if (dist >= 5.0f && state.pendingTemplateIndex < int(state.blockTemplates.size()))
        {
            const BlockTemplate& tmplt = state.blockTemplates[state.pendingTemplateIndex];
            state.pendingTemplateIndex = -1;

            float halfH = getBlockHeaderHeight(tmplt.kind) * 0.5f;
            beginDragUndoTracking(state);
            int newId = spawnBlock(state, tmplt, worldMouse.x - 60.0f, worldMouse.y - halfH);
            if (Block* nb = findBlock(state, newId))
                measureBlockParts(state, *nb, state.blockFont);
            layoutAllBlocks(state);
            bringStackToFront(state, newId);
            selectSingleBlock(state, newId);

            state.grabOffset = { 60.0f, halfH };
            state.draggedRoots = { { newId, state.grabOffset } };
            state.draggedId = newId;
            state.draggedSnapBlockId = newId;
            state.hoveredId = newId;
        }
    }

    // Start dragging a dynamic symbol block from "My Variables & Functions" once mouse moves >= 5px
    if (state.pendingSymbolIndex != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(mousePos.x - state.pressMousePos.x, mousePos.y - state.pressMousePos.y);
        if (dist >= 5.0f && state.pendingSymbolIndex < int(state.dynamicSymbols.size()))
        {
            const DynamicSymbolItem& sym = state.dynamicSymbols[state.pendingSymbolIndex];
            state.pendingSymbolIndex = -1;

            float halfH = getBlockHeaderHeight(sym.kind) * 0.5f;
            beginDragUndoTracking(state);
            int newId = spawnDynamicSymbolBlock(state, sym, worldMouse.x - 36.0f, worldMouse.y - halfH);
            if (Block* nb = findBlock(state, newId))
                measureBlockParts(state, *nb, state.blockFont);
            layoutAllBlocks(state);
            bringStackToFront(state, newId);
            selectSingleBlock(state, newId);

            state.grabOffset = { 36.0f, halfH };
            state.draggedRoots = { { newId, state.grabOffset } };
            state.draggedId = newId;
            state.draggedSnapBlockId = newId;
            state.hoveredId = newId;
        }
    }

    bool clickingOpenPopupOrPill = isMouseOverOpenPillOrPopup(state, mousePos);
    if (canvasHovered && !state.panning && !clickingOpenPopupOrPill && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        ImGui::SetWindowFocus();
        stopEditingArgument(state);
        pendingClickSyncId = -1;

        bool hitMutatorBtn = false;
        for (int mi = int(state.mutatorHitRects.size()) - 1; mi >= 0; mi--)
        {
            const MutatorHitRect& mr = state.mutatorHitRects[mi];
            if (mousePos.x >= mr.screenRect.x && mousePos.x <= mr.screenRect.x + mr.screenRect.w &&
                mousePos.y >= mr.screenRect.y && mousePos.y <= mr.screenRect.y + mr.screenRect.h)
            {
                hitMutatorBtn = true;
                switch (mr.action)
                {
                case MutatorAction::AddElseIf:      addContainerBranch(state, mr.blockId, BranchKind::ElseIf); break;
                case MutatorAction::AddElse:        addContainerBranch(state, mr.blockId, BranchKind::Else); break;
                case MutatorAction::AddCase:        addContainerBranch(state, mr.blockId, BranchKind::Case); break;
                case MutatorAction::AddDefault:     addContainerBranch(state, mr.blockId, BranchKind::Default); break;
                case MutatorAction::MoveBranchUp:   moveContainerBranch(state, mr.blockId, mr.branchIndex, -1); break;
                case MutatorAction::MoveBranchDown: moveContainerBranch(state, mr.blockId, mr.branchIndex, 1); break;
                case MutatorAction::RemoveBranch:   removeContainerBranch(state, mr.blockId, mr.branchIndex); break;
                case MutatorAction::ToggleFold: toggleContainerFold(state, mr.blockId); break;
                case MutatorAction::ToggleInline: toggleBranchInline(state, mr.blockId, mr.branchIndex); break;
                }
                break;
            }
        }
        if (hitMutatorBtn)
            return;

        int hitId = findTopBlockAt(state, worldMouse);
        if (Block* hitBlock = findBlock(state, hitId))
        {
            if (io.KeyAlt && !hitBlock->docUrl.empty())
            {
                state.pendingCollapseSelectId = -1;
                SDL_OpenURL(hitBlock->docUrl.c_str());
            }
            else
            {
                bool clickedPill = false;
                SDL_FPoint localClick = { worldMouse.x - hitBlock->rect.x, worldMouse.y - hitBlock->rect.y };
                for (int i = 0; i < int(hitBlock->slotLocalRects.size()); i++)
                {
                    if (i < int(hitBlock->slots.size()) && hitBlock->slots[i].reporterBlockId != -1)
                        continue;
                    if (SDL_PointInRectFloat(&localClick, &hitBlock->slotLocalRects[i]))
                    {
                        state.pendingCollapseSelectId = -1;
                        openBlockPillForEdit(state, hitId, i, -1);
                        clickedPill = true;
                        break;
                    }
                }
                if (!clickedPill && hitBlock->kind == BlockKind::Container)
                {
                    for (int bi = (hitBlock->mutatorKind == "switch" ? 0 : 1); bi < int(hitBlock->branches.size()) && !clickedPill; bi++)
                    {
                        const BlockBranch& br = hitBlock->branches[bi];
                        float barY = hitBlock->rect.y + br.localOffsetY - br.headerHeight;
                        SDL_FPoint brLocal = { worldMouse.x - hitBlock->rect.x, worldMouse.y - barY };
                        for (int i = 0; i < int(br.slotLocalRects.size()); i++)
                        {
                            if (i < int(br.slots.size()) && br.slots[i].reporterBlockId != -1)
                                continue;
                            if (SDL_PointInRectFloat(&brLocal, &br.slotLocalRects[i]))
                            {
                                state.pendingCollapseSelectId = -1;
                                openBlockPillForEdit(state, hitId, i, bi);
                                clickedPill = true;
                                break;
                            }
                        }
                    }
                }

                if (!clickedPill)
                {
                    bool isDoubleClick = (io.MouseClickedCount[0] >= 2);
                    if (isDoubleClick)
                        state.pendingCollapseSelectId = -1;

                    if (io.KeyShift)
                    {
                        state.pendingCollapseSelectId = -1;
                        if (hitBlock->selected)
                        {
                            state.pendingDeselectId = hitId;
                            state.selectedIdLast = hitId;
                        }
                        else
                        {
                            hitBlock->selected = true;
                            state.selectedIdLast = hitId;
                            state.pendingDeselectId = -1;
                        }
                    }
                    else
                    {
                        state.pendingDeselectId = -1;
                        if (hitBlock->selected && countSelectedBlocks(state) > 1)
                        {
                            if (!isDoubleClick)
                                state.pendingCollapseSelectId = hitId;
                            state.selectedIdLast = hitId;
                        }
                        else if (!hitBlock->selected)
                        {
                            state.pendingCollapseSelectId = -1;
                            selectSingleBlock(state, hitId);
                        }
                        else
                        {
                            state.selectedIdLast = hitId;
                        }
                    }

                    state.grabOffset = { worldMouse.x - hitBlock->rect.x, worldMouse.y - hitBlock->rect.y };
                    state.pendingDragId = hitId;
                    state.pendingDragSingle = isDoubleClick;
                    state.pressMousePos = mousePos;
                    pendingClickSyncId = hitId; // Only sync CodePane scroll if user finishes a pure click (not a drag!)
                }
            }
        }
        else
        {
            state.pendingCollapseSelectId = -1;
            state.pendingDeselectId = -1;

            state.boxSelectActive = true;
            state.boxSelectAdditive = io.KeyShift;
            state.boxSelectStartWorld = worldMouse;
            state.boxSelectEndWorld = worldMouse;
            state.boxSelectBaseIds.clear();

            if (io.KeyShift)
            {
                for (int id : state.zOrder)
                    if (const Block* b = findBlock(state, id); b && b->selected)
                        state.boxSelectBaseIds.push_back(id);
            }
            else
            {
                clearSelection(state);
            }
        }
    }

    if (state.boxSelectActive)
    {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            state.boxSelectEndWorld = worldMouse;
            float x0 = std::min(state.boxSelectStartWorld.x, state.boxSelectEndWorld.x);
            float y0 = std::min(state.boxSelectStartWorld.y, state.boxSelectEndWorld.y);
            float x1 = std::max(state.boxSelectStartWorld.x, state.boxSelectEndWorld.x);
            float y1 = std::max(state.boxSelectStartWorld.y, state.boxSelectEndWorld.y);

            SDL_FRect worldBox = { x0, y0, std::max(1.0f, x1 - x0), std::max(1.0f, y1 - y0) };
            selectBlocksInBox(state, worldBox, state.boxSelectAdditive ? &state.boxSelectBaseIds : nullptr);
        }
        else
        {
            state.boxSelectActive = false;
            state.boxSelectBaseIds.clear();
        }
    }

    if (canvasHovered && !state.panning && state.draggedId == -1 && !state.boxSelectActive && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        ImGui::SetWindowFocus();
        stopEditingArgument(state);
        state.pendingCollapseSelectId = -1;

        int hitId = findTopBlockAt(state, worldMouse);
        if (Block* hitBlock = findBlock(state, hitId))
        {
            if (!hitBlock->selected)
                selectSingleBlock(state, hitId);
            else
                state.selectedIdLast = hitId;

            state.contextBlockId = hitId;
            state.syncCodeScrollToBlockId = hitId;
        }
        else
        {
            state.contextBlockId = -1;
        }

        state.contextWorldPos = worldMouse;
        ImGui::OpenPopup("##CanvasContextMenu");
    }

    if (state.pendingDragId != -1 && state.draggedId == -1)
    {
        float dist = std::hypot(mousePos.x - state.pressMousePos.x, mousePos.y - state.pressMousePos.y);
        if (dist >= 5.0f)
        {
            int pendingId = state.pendingDragId;
            bool singleMode = state.pendingDragSingle;
            state.pendingDragId = -1;
            state.pendingDragSingle = false;
            state.pendingDeselectId = -1;
            state.pendingCollapseSelectId = -1;
            pendingClickSyncId = -1; // User started dragging: keep CodePane scroll untouched!

            if (Block* pending = findBlock(state, pendingId))
            {
                ImVec2 startWorld(pending->rect.x + state.grabOffset.x, pending->rect.y + state.grabOffset.y);
                beginDragUndoTracking(state);
                beginDraggingSelection(state, pendingId, startWorld, singleMode);
            }
        }
    }

    state.draggingOverDeleteZone = false;
    if (state.draggedId != -1 && !state.draggedRoots.empty())
    {
        for (const DraggedStackRoot& dr : state.draggedRoots)
        {
            if (Block* root = findBlock(state, dr.rootId))
            {
                root->rect.x = worldMouse.x - dr.grabOffset.x;
                root->rect.y = worldMouse.y - dr.grabOffset.y;
            }
        }
        layoutAllBlocks(state);
        markProjectDirty(state); // Moving blocks does not alter C++, so keep CodePane scroll steady!

        state.draggingOverDeleteZone =
            (mousePos.x >= state.templatePaneRect.x && mousePos.x <= state.templatePaneRect.z &&
             mousePos.y >= state.templatePaneRect.y && mousePos.y <= state.templatePaneRect.w);
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if (state.boxSelectActive)
        {
            state.boxSelectActive = false;
            state.boxSelectBaseIds.clear();
        }

        if (state.draggedId == -1)
        {
            if (state.pendingDeselectId != -1)
            {
                if (Block* b = findBlock(state, state.pendingDeselectId))
                    b->selected = false;
            }
            else if (state.pendingCollapseSelectId != -1)
            {
                state.pendingCollapseStartTime = ImGui::GetTime();
            }
            if (pendingClickSyncId != -1)
                state.syncCodeScrollToBlockId = pendingClickSyncId;
        }
        else
        {
            if (state.draggingOverDeleteZone)
            {
                std::vector<int> rootsToDelete;
                for (const DraggedStackRoot& dr : state.draggedRoots)
                    rootsToDelete.push_back(dr.rootId);
                for (int rootId : rootsToDelete)
                    deleteStackById(state, rootId, false);
            }
            else if (state.draggedSnapBlockId != -1)
            {
                int snapId = state.draggedSnapBlockId;
                const Block* snapSrc = findBlock(state, snapId);
                if (snapSrc && snapSrc->kind == BlockKind::Reporter)
                {
                    SlotSnapTarget slotSnap = findSlotSnapTarget(state, snapId, worldMouse);
                    if (slotSnap.valid)
                    {
                        snapDraggedReporterToSlot(state, snapId, slotSnap);
                    }
                }
                else
                {
                    SnapTarget st = findSnapTarget(state, snapId);
                    if (st.valid)
                    {
                        snapDraggedBlock(state);
                    }
                }
            }

            commitDragUndoTracking(state);
            state.draggedId = -1;
            state.draggedSnapBlockId = -1;
            state.draggedRoots.clear();
            state.draggingOverDeleteZone = false;
        }

        pendingClickSyncId = -1;
        state.pendingDragId = -1;
        state.pendingDragSingle = false;
        state.pendingDeselectId = -1;
        state.pendingTemplateIndex = -1;
        state.pendingSymbolIndex = -1;
    }

    if (canvasFocused && !io.WantTextInput && state.editingBlockId == -1 &&
        state.draggedId == -1 && !state.boxSelectActive)
    {
        bool anyShortcutKey =
            ImGui::IsKeyPressed(ImGuiKey_Backspace, false) ||
            ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
            (io.KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_A, false) ||
                ImGui::IsKeyPressed(ImGuiKey_C, false) ||
                ImGui::IsKeyPressed(ImGuiKey_V, false) ||
                ImGui::IsKeyPressed(ImGuiKey_D, false)));
        if (anyShortcutKey)
            resolvePendingCollapseNow(state);

        if (ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
            deleteSelectedBlocks(state, false);
        else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
            deleteSelectedBlocks(state, true);

        if (io.KeyCtrl)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_A, false))
            {
                selectAllBlocks(state);
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_C, false))
            {
                int selectedCount = countSelectedBlocks(state);
                if (selectedCount == 1 && state.selectedIdLast != -1)
                {
                    if (io.KeyShift) copyBlockStack(state, state.selectedIdLast);
                    else             copySingleBlock(state, state.selectedIdLast);
                }
                else if (selectedCount > 0)
                {
                    if (io.KeyShift) copySelectedStacks(state);
                    else             copySelectedBlocks(state);
                }
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_V, false) && !state.clipboard.empty())
            {
                ImVec2 pastePos = mouseInsideCanvasArea
                    ? worldMouse
                    : screenToWorld({ state.canvasOrigin.x + state.canvasSize.x * 0.5f,
                                      state.canvasOrigin.y + state.canvasSize.y * 0.5f }, state);
                pasteClipboard(state, pastePos);
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_D, false))
            {
                ImVec2 dupPos = mouseInsideCanvasArea
                    ? worldMouse
                    : screenToWorld({ state.canvasOrigin.x + state.canvasSize.x * 0.5f,
                                      state.canvasOrigin.y + state.canvasSize.y * 0.5f }, state);
                int selectedCount = countSelectedBlocks(state);
                if (selectedCount == 1 && state.selectedIdLast != -1)
                {
                    if (io.KeyShift) duplicateBlockStack(state, state.selectedIdLast, &dupPos);
                    else             duplicateSingleBlock(state, state.selectedIdLast, &dupPos);
                }
                else if (selectedCount > 0)
                {
                    if (io.KeyShift) duplicateSelectedStacks(state, &dupPos);
                    else             duplicateSelectedBlocks(state, &dupPos);
                }
            }
        }
    }
}

#pragma endregion

#pragma region Script Tab Bar

static void drawScriptTabBar(EditorState& state)
{
    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    float tabBarH = ImGui::GetFrameHeight() + 6.0f * s;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, tc.panelHeaderBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,   ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,  ImVec2(12.0f * s, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);

    ImGui::BeginChild("##ScriptTabBar", ImVec2(0.0f, tabBarH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        float wheel = ImGui::GetIO().MouseWheel;
        if (std::abs(wheel) > 0.001f)
        {
            float maxScrollX = ImGui::GetScrollMaxX();
            ImGui::SetScrollX(std::clamp(ImGui::GetScrollX() - wheel * 40.0f * s, 0.0f, maxScrollX));
            ImGui::GetIO().MouseWheel = 0.0f;
        }
    }

    static int    prevActiveTabId      = -1;
    static bool   tabRenameJustStarted = false;
    static int    contextTabId         = -1;
    static int    dragHoverTabId       = -1;
    static double dragHoverStartTime   = 0.0;
    bool activeTabChangedExternally    = (state.activeTabId != prevActiveTabId);

    int  switchToTabId       = -1;
    int  startRenameTabId    = -1;
    int  closeTabId          = -1;
    int  commitRenameId      = -1;
    bool cancelRename        = false;
    bool createNewTab        = false;
    bool openTabContextPopup = false;
    int  hoveredOtherTabId   = -1;
    int  dragSwitchTabId     = -1;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float btnH = tabBarH;

    for (size_t i = 0; i < state.tabs.size(); i++)
    {
        const ScriptTab& tab = state.tabs[i];
        bool isActive = (tab.id == state.activeTabId);

        if (i > 0)
            ImGui::SameLine();

        ImGui::PushID(tab.id);

        if (state.renamingTabId == tab.id)
        {
            bool justStarted = tabRenameJustStarted;
            tabRenameJustStarted = false;

            float textW = state.uiFont
                ? state.uiFont->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, state.tabRenameBuffer.c_str()).x
                : ImGui::CalcTextSize(state.tabRenameBuffer.c_str()).x;
            float slotW = std::clamp(textW + 30.0f * s, 84.0f * s, 210.0f * s);

            // Reserve full tab height cleanly so "+" button never shifts vertically!
            ImVec2 slotMin = ImGui::GetCursorScreenPos();
            ImVec2 slotMax(slotMin.x + slotW, slotMin.y + btnH);
            ImGui::Dummy(ImVec2(slotW, btnH));

            dl->AddRectFilled(slotMin, slotMax, vec4ToU32(tc.tabSelected));
            dl->AddLine(ImVec2(slotMax.x - 0.5f, slotMin.y), ImVec2(slotMax.x - 0.5f, slotMax.y), vec4ToU32(tc.border), 1.0f);

            // Inset readout cleanly inside the tab slot (never hits left/right separators!)
            float insetX = 4.0f * s;
            float insetY = 3.0f * s;
            ImVec2 editMin(slotMin.x + insetX, slotMin.y + insetY);
            ImVec2 editSize(std::max(40.0f * s, slotW - insetX * 2.0f), btnH - insetY * 2.0f);
            ImVec2 editMax(editMin.x + editSize.x, editMin.y + editSize.y);

            if (justStarted)
            {
                state.activeTextTarget                = ActiveTextTarget::TabRename;
                state.editingJustStarted              = true;
                state.fieldPopup                      = FieldPopupState{};
                state.fieldPopup.justOpened           = true;
                state.fieldPopup.anchorMin            = editMin;
                state.fieldPopup.anchorMax            = editMax;
                state.fieldPopup.pillClickedThisFrame = true;
                state.fieldPopup.selAnchor            = 0;
                state.fieldPopup.cursorPos            = int(state.tabRenameBuffer.size());
                state.fieldPopup.lastEditTime         = ImGui::GetTime();
                ensurePillTextInputActive();
            }
            else if (state.activeTextTarget == ActiveTextTarget::TabRename)
            {
                state.fieldPopup.anchorMin = editMin;
                state.fieldPopup.anchorMax = editMax;

                if (state.editingJustStarted)
                {
                    state.editingJustStarted = false;
                    ensurePillTextInputActive();
                }
                else
                {
                    bool kbEdited = false, closeRequested = false;
                    int tabDir = 0;
                    handleActivePillKeyboardInput(
                        state.fieldPopup, state.tabRenameBuffer, state.maxTextUndoSteps,
                        kbEdited, closeRequested, tabDir
                    );
                    if (closeRequested)
                    {
                        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                            cancelRename = true;
                        else
                            commitRenameId = tab.id;
                    }
                }
            }
            else
            {
                // Closed externally (e.g. clicking OK on floating keyboard or clicking outside)
                commitRenameId = tab.id;
            }

            ReadoutStyle tabEditStyle;
            tabEditStyle.font              = state.uiFont;
            tabEditStyle.fontSize          = ImGui::GetFontSize();
            tabEditStyle.padX              = 6.0f * s;
            tabEditStyle.rounding          = 3.0f * s;
            tabEditStyle.bgColor           = vec4ToU32(tc.pillEditingBg);
            tabEditStyle.borderColor       = vec4ToU32(tc.accent);
            tabEditStyle.activeBorderColor = vec4ToU32(tc.accent);
            tabEditStyle.textColor         = vec4ToU32(tc.panelHeaderText);
            tabEditStyle.selectionColor    = vec4ToU32(tc.pillSelectionBg);
            tabEditStyle.caretColor        = vec4ToU32(tc.pillCaret);
            tabEditStyle.centerWhenFits    = true;
            tabEditStyle.showCaret         = (state.activeTextTarget == ActiveTextTarget::TabRename);

            ImGui::SetCursorScreenPos(editMin);
            bool editHov = false, editAct = false;
            drawInteractiveReadout(
                state.fieldPopup, "##TabRenameReadout", editSize, state.tabRenameBuffer,
                state.fieldPopup.readoutScrollX, tabEditStyle, editHov, editAct, true
            );
            state.fieldPopup.pillHovered = editHov || editAct;

            // Restore exact row cursor so SameLine() puts the next tab / "+" dead-level!
            ImGui::SetCursorScreenPos(slotMin);
            ImGui::Dummy(ImVec2(slotW, btnH));
        }
        else
        {
            ImGui::PushStyleColor(ImGuiCol_Button,        isActive ? tc.tabSelected : tc.tabBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.tabHovered);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive,  tc.tabSelected);
            ImGui::PushStyleColor(ImGuiCol_Text,          isActive ? tc.panelHeaderText : tc.textDisabled);

            std::string btnLabel = tab.name + "###TabBtn_" + std::to_string(tab.id);
            if (ImGui::Button(btnLabel.c_str(), ImVec2(0.0f, btnH)) && state.draggedId == -1)
                switchToTabId = tab.id;

            ImGui::PopStyleColor(4);

            ImVec2 bMin = ImGui::GetItemRectMin();
            ImVec2 bMax = ImGui::GetItemRectMax();

            dl->AddLine(ImVec2(bMax.x - 0.5f, bMin.y), ImVec2(bMax.x - 0.5f, bMax.y), vec4ToU32(tc.border), 1.0f);

            if (isActive)
            {
                dl->AddLine(ImVec2(bMin.x, bMax.y - 1.5f * s),
                            ImVec2(bMax.x, bMax.y - 1.5f * s),
                            vec4ToU32(tc.accent), 2.0f * s);
                if (activeTabChangedExternally)
                    ImGui::SetScrollHereX(0.5f);
            }

            if (state.draggedId != -1 && !isActive &&
                ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
            {
                hoveredOtherTabId = tab.id;
                dl->AddRect(bMin, bMax, vec4ToU32(tc.accent), 0.0f, 0, 1.5f * s);
            }

            if (ImGui::IsItemHovered())
            {
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                {
                    switchToTabId    = tab.id;
                    startRenameTabId = tab.id;
                }
                else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                {
                    contextTabId        = tab.id;
                    openTabContextPopup = true;
                }
                else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) && state.tabs.size() > 1)
                {
                    closeTabId = tab.id;
                }
            }
        }

        ImGui::PopID();
    }

    if (openTabContextPopup)
        ImGui::OpenPopup("##TabContextMenu");

    if (state.draggedId != -1 && hoveredOtherTabId != -1)
    {
        if (dragHoverTabId != hoveredOtherTabId)
        {
            dragHoverTabId     = hoveredOtherTabId;
            dragHoverStartTime = ImGui::GetTime();
        }
        else if (ImGui::GetTime() - dragHoverStartTime >= 0.20)
        {
            dragSwitchTabId = hoveredOtherTabId;
            dragHoverTabId  = -1;
        }
    }
    else
    {
        dragHoverTabId = -1;
    }

    if (dragSwitchTabId != -1)
    {
        if (const ScriptTab* targetTab = findTabById(state, dragSwitchTabId))
        {
            float targetEz = targetTab->zoom * s;
            ImVec2 mousePos = ImGui::GetIO().MousePos;
            ImVec2 mouseWorldInNewTab(
                (mousePos.x - state.canvasOrigin.x) / targetEz + targetTab->camX,
                (mousePos.y - state.canvasOrigin.y) / targetEz + targetTab->camY
            );
            transferDraggedStacksToTab(state, dragSwitchTabId, mouseWorldInNewTab);
        }
    }

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button,        tc.tabBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.tabHovered);
    if (ImGui::Button("+##AddScriptTab", ImVec2(btnH, btnH)))
        createNewTab = true;
    ImGui::PopStyleColor(2);
    {
        ImVec2 pMax = ImGui::GetItemRectMax();
        ImVec2 pMin = ImGui::GetItemRectMin();
        dl->AddLine(ImVec2(pMax.x - 0.5f, pMin.y), ImVec2(pMax.x - 0.5f, pMax.y), vec4ToU32(tc.border), 1.0f);
    }

    if (ImGui::IsItemHovered())
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10.0f * s, 7.0f * s));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(8.0f * s, 5.0f * s));
        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(tr(state, "tab.new_tip", "New Script Tab"));
            ImGui::EndTooltip();
        }
        ImGui::PopStyleVar(4);
    }

    if (commitRenameId != -1)
    {
        renameScriptTab(state, commitRenameId, state.tabRenameBuffer);
        state.renamingTabId = -1;
        if (state.activeTextTarget == ActiveTextTarget::TabRename)
            stopEditingArgument(state);
    }
    else if (cancelRename)
    {
        state.renamingTabId = -1;
        if (state.activeTextTarget == ActiveTextTarget::TabRename)
            stopEditingArgument(state);
    }

    if (switchToTabId != -1 && switchToTabId != state.activeTabId)
    {
        stopEditingArgument(state);
        switchActiveTab(state, switchToTabId);
    }

    if (startRenameTabId != -1)
    {
        if (const ScriptTab* t = findTabById(state, startRenameTabId))
        {
            stopEditingArgument(state);
            state.renamingTabId   = startRenameTabId;
            state.tabRenameBuffer = t->name;
            tabRenameJustStarted  = true;
        }
    }

    if (closeTabId != -1)
    {
        stopEditingArgument(state);
        deleteScriptTab(state, closeTabId);
    }

    if (createNewTab)
    {
        stopEditingArgument(state);
        createScriptTab(state);
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10.0f * s, 8.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(12.0f * s, 6.0f * s));
    if (ImGui::BeginPopup("##TabContextMenu"))
    {
        int tabIdx = -1;
        for (int i = 0; i < int(state.tabs.size()); i++)
        {
            if (state.tabs[i].id == contextTabId)
            {
                tabIdx = i;
                break;
            }
        }

        if (tabIdx != -1)
        {
            const ScriptTab& ctxTab = state.tabs[tabIdx];
            if (ImGui::MenuItem(tr(state, "tab.menu_new", "New Tab")))
            {
                stopEditingArgument(state);
                createScriptTab(state);
            }
            if (ImGui::MenuItem(tr(state, "tab.menu_rename", "Rename"), tr(state, "tab.hint_dblclick", "Double-Click")))
            {
                stopEditingArgument(state);
                state.renamingTabId   = ctxTab.id;
                state.tabRenameBuffer = ctxTab.name;
                tabRenameJustStarted  = true;
            }
            if (ImGui::MenuItem(tr(state, "tab.menu_duplicate", "Duplicate Tab")))
            {
                stopEditingArgument(state);
                duplicateScriptTab(state, ctxTab.id);
            }

            ImGui::Separator();

            if (ImGui::MenuItem(tr(state, "tab.menu_move_left", "Move Left"), nullptr, false, tabIdx > 0))
                moveScriptTab(state, ctxTab.id, -1);
            if (ImGui::MenuItem(tr(state, "tab.menu_move_right", "Move Right"), nullptr, false, tabIdx + 1 < int(state.tabs.size())))
                moveScriptTab(state, ctxTab.id, 1);

            ImGui::Separator();

            ImGui::PushStyleColor(ImGuiCol_Text, tc.statusError);
            if (ImGui::MenuItem(tr(state, "tab.menu_delete", "Delete Tab"), tr(state, "tab.hint_midclick", "Middle-Click"), false, state.tabs.size() > 1))
            {
                stopEditingArgument(state);
                deleteScriptTab(state, ctxTab.id);
            }
            ImGui::PopStyleColor();
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);

    ImVec2 barPos = ImGui::GetWindowPos();
    ImVec2 barSz  = ImGui::GetWindowSize();
    state.tutorial.scriptTabBarRect = ImVec4(barPos.x, barPos.y, barPos.x + barSz.x, barPos.y + barSz.y);
    dl->AddLine(ImVec2(barPos.x, barPos.y + barSz.y - 0.5f),
                ImVec2(barPos.x + barSz.x, barPos.y + barSz.y - 0.5f),
                vec4ToU32(tc.border), 1.0f);

    prevActiveTabId = state.activeTabId;

    ImGui::EndChild();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor();
}

#pragma endregion

#pragma region Main Canvas Window

void drawBlockCanvasWindow(EditorState& state)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Canvas", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    drawScriptTabBar(state);
    ImGui::PopStyleVar();

    state.canvasOrigin = ImGui::GetCursorScreenPos();
    state.canvasSize = ImGui::GetContentRegionAvail();

    state.tutorial.canvasRect = ImVec4(
        state.canvasOrigin.x,
        state.canvasOrigin.y,
        state.canvasOrigin.x + state.canvasSize.x,
        state.canvasOrigin.y + state.canvasSize.y
    );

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

    if (state.dynamicSymbolsDirty)
        rebuildDynamicSymbolsAndWarnings(state);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 canvasMax(state.canvasOrigin.x + state.canvasSize.x, state.canvasOrigin.y + state.canvasSize.y);
    drawList->AddRectFilled(state.canvasOrigin, canvasMax, vec4ToU32(state.theme.colors.canvasBg));

    handleCanvasInteractions(state);

    bool postResized = false;
    for (auto& [id, b] : state.blocks)
    {
        if (b.partsNeedToUpdate)
        {
            measureBlockParts(state, b, state.blockFont);
            postResized = true;
        }
    }
    size_t selSig = 0;
    for (int id : state.zOrder)
    {
        if (const Block* b = findBlock(state, id); b && b->selected)
            selSig = selSig * 131 + size_t(id + 1);
    }
    static size_t prevSelSig = size_t(-1);
    bool selectionChanged = (selSig != prevSelSig);
    prevSelSig = selSig;

    if (postResized || selectionChanged || state.boxSelectActive)
        layoutAllBlocks(state);

    state.fieldPopup.pillHovered = false;

    SnapTarget activeStackSnap{};
    if (state.canvasSize.x > 1.0f && state.canvasSize.y > 1.0f)
    {
        // Clip grid dots, SDF blocks, snap bar, marquee box, and active pill readout below "Canvas" header
        ImGui::PushClipRect(state.canvasOrigin, canvasMax, true);

        drawCanvasDotGrid(drawList, state);

        state.mutatorHitRects.clear();
        const Block* draggedReporter = nullptr;
        SlotSnapTarget activeSlotSnap;
        if (state.draggedId != -1 && state.draggedSnapBlockId != -1 && !state.draggingOverDeleteZone)
        {
            draggedReporter = findBlock(state, state.draggedSnapBlockId);
            if (draggedReporter && draggedReporter->kind == BlockKind::Reporter)
            {
                activeSlotSnap = findSlotSnapTarget(state, state.draggedSnapBlockId, screenToWorld(ImGui::GetIO().MousePos, state));
            }
            else
            {
                if (draggedReporter)
                    activeStackSnap = findSnapTarget(state, state.draggedSnapBlockId);
                draggedReporter = nullptr;
            }
        }

        for (int id : state.zOrder)
        {
            if (state.draggedId != -1 && isBlockBeingDragged(state, id))
                continue;
            if (isBlockHiddenByFoldedAncestor(state, id))
                continue;

            if (Block* b = findBlock(state, id); b && b->tabId == state.activeTabId)
            {
                float ez = effectiveZoom(state);
                ImVec2 sp = worldToScreen(b->rect.x, b->rect.y, state);
                float sw = b->rect.w * ez;
                float sh = b->rect.h * ez;
                float cullPad = 140.0f * ez;
                if (sp.x + sw < state.canvasOrigin.x - cullPad || sp.x > state.canvasOrigin.x + state.canvasSize.x + cullPad ||
                    sp.y + sh < state.canvasOrigin.y - cullPad || sp.y > state.canvasOrigin.y + state.canvasSize.y + cullPad)
                {
                    continue;
                }

                drawSdfBlockAndOverlay(drawList, state, *b, false, draggedReporter, activeSlotSnap);
            }
        }

        if (activeStackSnap.valid)
            drawGlowingSnapBar(drawList, state, activeStackSnap);

        drawMarqueeSelectionBox(drawList, state);

        // Unified active pill editor (syncs real keyboard typing, Ctrl+Z/Shift+Z/Y, and floating keyboard)
        if (Block* editBlock = findBlock(state, state.editingBlockId))
        {
            const FieldSpec* fieldSpec = (state.editingBranchIndex < 0)
                ? getBlockFieldSpec(state, *editBlock, state.editingArgumentIndex)
                : nullptr;
            FieldSpec fallbackField{ FieldKind::Text, "Value" };
            const FieldSpec& activeField = fieldSpec ? *fieldSpec : fallbackField;

            std::vector<ArgSlot>* editSlots = getEditableSlotVector(state, editBlock->id, state.editingBranchIndex);
            const std::vector<SDL_FRect>* editRects = (state.editingBranchIndex < 0)
                ? &editBlock->slotLocalRects
                : ((state.editingBranchIndex > 0 && state.editingBranchIndex < int(editBlock->branches.size()))
                    ? &editBlock->branches[state.editingBranchIndex].slotLocalRects : nullptr);

            if (editSlots && editRects &&
                state.editingArgumentIndex >= 0 &&
                state.editingArgumentIndex < int(editSlots->size()) &&
                state.editingArgumentIndex < int(editRects->size()))
            {
                ArgSlot& activeSlot = (*editSlots)[state.editingArgumentIndex];
                bool isBoolDropdown = (activeSlot.expectedType == ValueType::Bool &&
                    activeSlot.acceptsReporter &&
                    activeField.kind != FieldKind::Dropdown);
                bool isUnifiedTextPill = ((activeField.kind != FieldKind::Dropdown && !isBoolDropdown) ||
                    state.fieldPopup.forceKeyboard);

                if (isUnifiedTextPill)
                {
                    std::string& arg = activeSlot.literal;

                    bool kbEdited = false;
                    bool closeRequested = false;
                    int tabDir = 0;
                    if (state.editingJustStarted)
                    {
                        state.editingJustStarted = false;
                        ensurePillTextInputActive();
                    }
                    else
                    {
                        handleActivePillKeyboardInput(
                            state.fieldPopup, arg, state.maxTextUndoSteps,
                            kbEdited, closeRequested, tabDir
                        );
                    }

                    if (kbEdited)
                    {
                        (*editSlots)[state.editingArgumentIndex].shadowLiteral = arg;
                        if (state.editingBranchIndex < 0)
                            editBlock->label = buildBlockCode(getBlockDisplayFormat(state, *editBlock), collectSlotTexts(state, editBlock->slots));
                        measureBlockParts(state, *editBlock, state.blockFont);
                        markBlockAndAncestorsDirty(state, editBlock->id);
                        layoutAllBlocks(state);
                        markCodeNeedToUpdate(state);
                    }

                    float ez = effectiveZoom(state);
                    float originY = (state.editingBranchIndex < 0)
                        ? editBlock->rect.y
                        : (editBlock->rect.y + editBlock->branches[state.editingBranchIndex].localOffsetY -
                            editBlock->branches[state.editingBranchIndex].headerHeight);
                    const SDL_FRect& localPill = (*editRects)[state.editingArgumentIndex];
                    ImVec2 blockScreen = worldToScreen(editBlock->rect.x, originY, state);
                    ImVec2 pillPos(std::round(blockScreen.x + localPill.x * ez), std::round(blockScreen.y + localPill.y * ez));
                    ImVec2 pillSize(std::round(localPill.w * ez), std::round(localPill.h * ez));

                    bool isRoundPill = (activeSlot.expectedType != ValueType::String &&
                        activeSlot.expectedType != ValueType::Color);
                    ReadoutStyle pillStyle;
                    pillStyle.font = state.blockFont;
                    pillStyle.fontSize = std::max(6.0f, 16.0f * ez);
                    pillStyle.padX = 7.0f * ez;
                    pillStyle.rounding = isRoundPill ? (pillSize.y * 0.5f) : (4.0f * ez);
                    const CuteeColors& tc = state.theme.colors;
                    pillStyle.bgColor = vec4ToU32(tc.pillEditingBg);
                    pillStyle.borderColor = vec4ToU32(tc.accent);
                    pillStyle.activeBorderColor = vec4ToU32(tc.accent);
                    pillStyle.textColor = vec4ToU32(tc.pillText);
                    pillStyle.selectionColor = vec4ToU32(tc.pillSelectionBg);
                    pillStyle.caretColor = vec4ToU32(tc.pillCaret);
                    pillStyle.boldText = true;
                    pillStyle.centerWhenFits = true;

                    ImGui::SetCursorScreenPos(pillPos);
                    ImGui::PushID(editBlock->id);
                    ImGui::PushID(state.editingBranchIndex);
                    ImGui::PushID(state.editingArgumentIndex);

                    bool pillHovered = false, pillActive = false;
                    drawInteractiveReadout(
                        state.fieldPopup, "##ActiveCanvasPill", pillSize, arg,
                        state.fieldPopup.pillScrollX, pillStyle, pillHovered, pillActive,
                        !state.fieldPopup.pillClickedThisFrame
                    );
                    state.fieldPopup.pillHovered = pillHovered || pillActive;

                    ImGui::PopID();
                    ImGui::PopID();
                    ImGui::PopID();

                    if (tabDir != 0 && !editSlots->empty())
                    {
                        int count = int(editSlots->size());
                        int nextArg = (state.editingArgumentIndex + tabDir + count) % count;
                        openBlockPillForEdit(state, editBlock->id, nextArg, state.editingBranchIndex);
                    }
                    else if (closeRequested)
                    {
                        stopEditingArgument(state);
                    }
                }
            }
        }
        ImGui::PopClipRect();
    }

    // Draw all currently dragged stacks on ForegroundDrawList so they glide smoothly over sidebars
    if (state.draggedId != -1)
    {
        ImDrawList* fgDrawList = ImGui::GetForegroundDrawList();
        for (int id : state.zOrder)
        {
            if (isBlockHiddenByFoldedAncestor(state, id))
                continue;

            if (isBlockBeingDragged(state, id))
            {
                if (Block* b = findBlock(state, id); b && b->tabId == state.activeTabId)
                {
                    bool morphInline = (activeStackSnap.valid && activeStackSnap.inlineRight && id == state.draggedSnapBlockId);
                    drawSdfBlockAndOverlay(fgDrawList, state, *b, true, nullptr, SlotSnapTarget{}, morphInline);
                }
            }
        }
    }

    drawCanvasContextMenu(state);

    ImGui::End();
}

#pragma endregion