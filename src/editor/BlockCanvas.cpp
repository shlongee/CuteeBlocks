// BlockCanvas.cpp : Canvas camera, dot grid, SDF block drawing, pill editing, marquee select, RMB menus & input

#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CuteeTheme.h"
#include "Localization.h"
#include "ProjectIO.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui_internal.h> // For ImGui::ClearActiveID()

#pragma region Camera & Coordinate Helpers

float effectiveZoom(const EditorState& state)
{
    return state.camera.zoom * ImGui::GetStyle().FontScaleDpi;
}

ImVec2 screenToWorld(ImVec2 screenPosition, const EditorState& state)
{
    float scale = effectiveZoom(state);
    return {
        (screenPosition.x - state.interaction.canvasOrigin.x) / scale + state.camera.x,
        (screenPosition.y - state.interaction.canvasOrigin.y) / scale + state.camera.y
    };
}

ImVec2 worldToScreen(float worldX, float worldY, const EditorState& state)
{
    float scale = effectiveZoom(state);
    return {
        state.interaction.canvasOrigin.x + (worldX - state.camera.x) * scale,
        state.interaction.canvasOrigin.y + (worldY - state.camera.y) * scale
    };
}

static void initPopupSelectionForActiveArgument(EditorState& state, int blockId, int argumentIndex, int branchIndex)
{
    const std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
    int length = (slots && argumentIndex >= 0 && argumentIndex < int(slots->size()))
        ? int((*slots)[argumentIndex].literal.size())
        : 0;

    if (state.textEdit.mouseInputsEnabled)
    {
        state.textEdit.fieldPopup.cursorPosition  = length;
        state.textEdit.fieldPopup.selectionAnchor = length;
    }
    else
    {
        state.textEdit.fieldPopup.selectionAnchor = 0;
        state.textEdit.fieldPopup.cursorPosition  = length;
    }
    state.textEdit.fieldPopup.filterTokenStart =
        (length == 0 || state.textEdit.fieldPopup.cursorPosition != state.textEdit.fieldPopup.selectionAnchor) ? 0 : -1;
    state.textEdit.fieldPopup.lastEditTime = ImGui::GetTime();
}

void startEditingArgument(EditorState& state, int blockId, int argumentIndex,
    ImVec2 pillMin, ImVec2 pillMax, int branchIndex)
{
    if (state.textEdit.editingBlockId != -1)
        commitPillUndoTracking(state);

    ImGui::ClearActiveID();
    state.textEdit.activeTarget         = ActiveTextTarget::BlockPill;
    state.textEdit.editingBlockId       = blockId;
    state.textEdit.editingArgumentIndex = argumentIndex;
    state.textEdit.editingBranchIndex   = branchIndex;
    state.textEdit.editingJustStarted   = true;

    state.textEdit.fieldPopup                      = FieldPopupState{};
    state.textEdit.fieldPopup.justOpened           = true;
    state.textEdit.fieldPopup.anchorMin            = pillMin;
    state.textEdit.fieldPopup.anchorMax            = pillMax;
    state.textEdit.fieldPopup.pillClickedThisFrame = true;

    beginPillUndoTracking(state, blockId, argumentIndex, branchIndex);
    if (state.settings.hideFloatSuffix)
    {
        if (std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, blockId, branchIndex);
            slots && argumentIndex >= 0 && argumentIndex < int(slots->size()))
        {
            ArgumentSlot& slot = (*slots)[argumentIndex];
            if (slot.reporterBlockId == -1)
                slot.literal = formatSlotLiteralForDisplay(state, slot);
        }
    }
    initPopupSelectionForActiveArgument(state, blockId, argumentIndex, branchIndex);
    ensurePillTextInputActive();
}

void stopEditingArgument(EditorState& state, bool clearActiveId)
{
    if (state.textEdit.editingBlockId == -1 && state.textEdit.activeTarget == ActiveTextTarget::None)
        return;

    if (state.textEdit.editingBlockId != -1)
    {
        if (std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, state.textEdit.editingBlockId, state.textEdit.editingBranchIndex);
            slots && state.textEdit.editingArgumentIndex >= 0 && state.textEdit.editingArgumentIndex < int(slots->size()))
        {
            ArgumentSlot& slot = (*slots)[state.textEdit.editingArgumentIndex];
            if (slot.reporterBlockId == -1)
            {
                if (Block* editBlock = findBlock(state, state.textEdit.editingBlockId))
                    normalizeSlotOnCommit(state, *editBlock, state.textEdit.editingBranchIndex, state.textEdit.editingArgumentIndex);
                markBlockAndAncestorsDirty(state, state.textEdit.editingBlockId);
                markCodeNeedToUpdate(state);
            }
        }
        commitPillUndoTracking(state);
    }

    // Skip ClearActiveID when closing from an outside click so the newly clicked button or scrollbar keeps working
    if (clearActiveId)
        ImGui::ClearActiveID();

    state.textEdit.activeTarget                 = ActiveTextTarget::None;
    state.textEdit.editingBlockId               = -1;
    state.textEdit.editingArgumentIndex         = -1;
    state.textEdit.editingBranchIndex           = -1;
    state.textEdit.editingJustStarted           = false;
    state.textEdit.fieldPopup.windowHovered     = false;
    state.textEdit.fieldPopup.pillHovered       = false;
    state.textEdit.fieldPopup.draggingSelection = false;
    state.textEdit.fieldPopup.popupMin          = {};
    state.textEdit.fieldPopup.popupMax          = {};
    stopPillTextInputIfIdle();
}

void focusCanvasOnBlock(EditorState& state, int blockId)
{
    Block* target = findBlock(state, blockId);
    if (!target)
        return;

    pushCameraNavSnapshot(state);

    // Unfold any folded ancestor container so the target block becomes visible on canvas
    bool unfoldedAny = false;
    int currentId    = target->parentId;
    int maxSteps     = int(state.blocks.size()) + 1;
    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        Block* parent = findBlock(state, currentId);
        if (!parent)
            break;
        if (parent->viewMode == ContainerViewMode::Folded)
        {
            parent->viewMode          = ContainerViewMode::Expanded;
            parent->partsNeedToUpdate = true;
            unfoldedAny               = true;
        }
        currentId = parent->parentId;
    }
    if (unfoldedAny)
        layoutAllBlocks(state);

    if (target->tabId != state.activeTabId)
        switchActiveTab(state, target->tabId);

    selectSingleBlock(state, blockId);

    float scale   = std::max(0.01f, effectiveZoom(state));
    float centerX = target->rect.x + target->rect.w * 0.5f;
    float centerY = target->rect.y + target->headerHeight * 0.5f;
    if (state.interaction.canvasSize.x > 1.0f && state.interaction.canvasSize.y > 1.0f)
    {
        state.camera.x = centerX - (state.interaction.canvasSize.x * 0.5f) / scale;
        state.camera.y = centerY - (state.interaction.canvasSize.y * 0.5f) / scale;
        syncActiveTabCamera(state);
    }
}

static CameraNavEntry captureCurrentCamera(const EditorState& state)
{
    return { state.activeTabId, state.camera.x, state.camera.y, state.camera.zoom };
}

static bool cameraViewsDiffer(const CameraNavEntry& a, const CameraNavEntry& b)
{
    return a.tabId != b.tabId ||
           std::abs(a.x - b.x) > 40.0f ||
           std::abs(a.y - b.y) > 40.0f ||
           std::abs(a.zoom - b.zoom) > 0.08f;
}

bool canNavigateCameraBack(const EditorState& state)    { return !state.camera.navBackStack.empty(); }
bool canNavigateCameraForward(const EditorState& state) { return !state.camera.navForwardStack.empty(); }

void pushCameraNavSnapshot(EditorState& state)
{
    if (state.camera.suppressNavPush)
        return;

    CameraNavEntry current = captureCurrentCamera(state);
    if (!state.camera.navBackStack.empty() && !cameraViewsDiffer(state.camera.navBackStack.back(), current))
        return;

    constexpr std::size_t kMaxNavEntries = 50;
    if (state.camera.navBackStack.size() >= kMaxNavEntries)
        state.camera.navBackStack.erase(state.camera.navBackStack.begin());
    state.camera.navBackStack.push_back(current);
    state.camera.navForwardStack.clear();
    state.camera.lastStableView    = current;
    state.camera.hasLastStableView = true;
}

static void applyCameraNavEntry(EditorState& state, const CameraNavEntry& target)
{
    state.camera.suppressNavPush = true;
    if (target.tabId != state.activeTabId && findTabById(state, target.tabId))
        switchActiveTab(state, target.tabId);
    state.camera.x    = target.x;
    state.camera.y    = target.y;
    state.camera.zoom = std::clamp(target.zoom, 0.15f, 2.5f);
    syncActiveTabCamera(state);
    state.camera.lastStableView    = captureCurrentCamera(state);
    state.camera.hasLastStableView = true;
    state.camera.pendingNavCommit  = false;
    state.camera.suppressNavPush   = false;
}

void navigateCameraBack(EditorState& state)
{
    if (state.camera.navBackStack.empty())
        return;
    state.camera.navForwardStack.push_back(captureCurrentCamera(state));
    CameraNavEntry prev = state.camera.navBackStack.back();
    state.camera.navBackStack.pop_back();
    applyCameraNavEntry(state, prev);
}

void navigateCameraForward(EditorState& state)
{
    if (state.camera.navForwardStack.empty())
        return;
    state.camera.navBackStack.push_back(captureCurrentCamera(state));
    CameraNavEntry next = state.camera.navForwardStack.back();
    state.camera.navForwardStack.pop_back();
    applyCameraNavEntry(state, next);
}

#pragma endregion

#pragma region Drawing Helpers

static SdfDrawCallbackData makeCallbackData(EditorState& state)
{
    SdfDrawCallbackData data;
    data.renderer          = &state.canvasRenderer;
    data.displayPosition   = ImGui::GetMainViewport()->Pos;
    data.displaySize       = ImGui::GetIO().DisplaySize;
    data.framebufferScale  = ImGui::GetIO().DisplayFramebufferScale;
    data.framebufferHeight = int(std::lround(data.displaySize.y * data.framebufferScale.y));
    return data;
}

static int valueTypeToShapeId(ValueType valueType)
{
    switch (valueType)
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
    ValueType valueType, float effectiveScale, ImU32 fillColor, ImU32 borderColor, float borderThickness)
{
    float pillWidth  = pillMax.x - pillMin.x;
    float pillHeight = pillMax.y - pillMin.y;
    float midY       = (pillMin.y + pillMax.y) * 0.5f;
    int shapeId      = valueTypeToShapeId(valueType);

    if (shapeId == 1) // Pointed Hexagon < >
    {
        float tip = std::min(pillHeight * 0.42f, pillWidth * 0.28f);
        ImVec2 points[6] = {
            ImVec2(pillMin.x + tip, pillMin.y),
            ImVec2(pillMax.x - tip, pillMin.y),
            ImVec2(pillMax.x,       midY),
            ImVec2(pillMax.x - tip, pillMax.y),
            ImVec2(pillMin.x + tip, pillMax.y),
            ImVec2(pillMin.x,       midY)
        };
        drawList->AddConvexPolyFilled(points, 6, fillColor);
        if (borderThickness > 0.0f)
            drawList->AddPolyline(points, 6, borderColor, ImDrawFlags_Closed, borderThickness);
        return;
    }

    if (shapeId == 4 || shapeId == 5) // Octagon / Resource Tag
    {
        float cut = std::min(pillHeight * (shapeId == 5 ? 0.34f : 0.26f), pillWidth * 0.22f);
        ImVec2 points[8] = {
            ImVec2(pillMin.x + cut, pillMin.y),
            ImVec2(pillMax.x - cut, pillMin.y),
            ImVec2(pillMax.x,       pillMin.y + cut),
            ImVec2(pillMax.x,       pillMax.y - cut),
            ImVec2(pillMax.x - cut, pillMax.y),
            ImVec2(pillMin.x + cut, pillMax.y),
            ImVec2(pillMin.x,       pillMax.y - cut),
            ImVec2(pillMin.x,       pillMin.y + cut)
        };
        drawList->AddConvexPolyFilled(points, 8, fillColor);
        if (borderThickness > 0.0f)
            drawList->AddPolyline(points, 8, borderColor, ImDrawFlags_Closed, borderThickness);
        return;
    }

    float rounding = (shapeId == 2) ? (3.0f * effectiveScale) : ((shapeId == 3) ? (6.0f * effectiveScale) : (pillHeight * 0.5f));
    drawList->AddRectFilled(pillMin, pillMax, fillColor, rounding);
    if (borderThickness > 0.0f)
        drawList->AddRect(pillMin, pillMax, borderColor, rounding, 0, borderThickness);
}

static void drawRowTextAndPills(ImDrawList* drawList, EditorState& state, const Block& block, int branchIndex,
    const std::vector<ArgumentSlot>& slots, const std::vector<std::string>& staticParts,
    const std::vector<float>& staticLocalX, const std::vector<SDL_FRect>& slotLocalRects,
    ImVec2 rowScreenPos, float rowHeight, float yBias,
    const Block* draggedReporter, const SlotSnapTarget& activeSlotSnap)
{
    float scale          = effectiveZoom(state);
    float fontSize       = std::max(6.0f, 16.0f * scale);
    float textHeight     = state.blockFont ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "Ay").y : fontSize;
    float textY          = rowScreenPos.y + (rowHeight - textHeight) * 0.5f + yBias;
    const CuteeColors& themeColors = state.theme.colors;
    bool isBranchRow     = (branchIndex >= 0);
    bool drawTextDetails = (scale >= 0.32f);

    if (drawTextDetails)
    {
        for (int index = 0; index < int(staticParts.size()); index++)
        {
            if (!staticParts[index].empty())
            {
                drawBoldText(drawList, state.blockFont, fontSize,
                             ImVec2(rowScreenPos.x + staticLocalX[index] * scale, textY),
                             vec4ToU32(themeColors.blockText), staticParts[index]);
            }
        }
    }

    for (int index = 0; index < int(slotLocalRects.size()) && index < int(slots.size()); index++)
    {
        const ArgumentSlot& slot   = slots[index];
        const SDL_FRect& localPill = slotLocalRects[index];
        ImVec2 pillMin(rowScreenPos.x + localPill.x * scale, rowScreenPos.y + localPill.y * scale);
        ImVec2 pillMax(pillMin.x + localPill.w * scale, pillMin.y + localPill.h * scale);

        bool isCompatibleTarget = draggedReporter &&
            !isInSubtree(state, draggedReporter->id, block.id) &&
            !isBlockBeingDragged(state, block.id) &&
            canReporterSnapIntoSlot(state, block, branchIndex, index, *draggedReporter);
        bool isActiveSnap = isCompatibleTarget && activeSlotSnap.valid &&
            activeSlotSnap.targetBlockId == block.id &&
            activeSlotSnap.branchIndex == branchIndex &&
            activeSlotSnap.slotIndex == index;

        if (slot.reporterBlockId != -1)
        {
            if (isActiveSnap)
                drawTypedPillShape(drawList, pillMin, pillMax, slot.expectedType, scale, 0, IM_COL32(255, 0, 220, 255), 3.0f * scale);
            continue;
        }

        float pillWidth  = pillMax.x - pillMin.x;
        float pillHeight = pillMax.y - pillMin.y;

        const FieldSpec* field = isBranchRow ? nullptr : getBlockFieldSpec(state, block, index);
        bool isDropdown        = (field && field->kind == FieldKind::Dropdown);
        bool isBoolDropdown    = (slot.expectedType == ValueType::Bool && slot.acceptsReporter && !isDropdown);

        bool isEditingThis = (state.textEdit.editingBlockId == block.id &&
                              state.textEdit.editingBranchIndex == branchIndex &&
                              state.textEdit.editingArgumentIndex == index);
        bool isUnifiedTextPill = isEditingThis && ((!isDropdown && !isBoolDropdown) || state.textEdit.fieldPopup.forceKeyboard);
        if (isUnifiedTextPill)
            continue;

        ImU32 borderColor     = vec4ToU32(withAlpha(themeColors.border, 0.65f));
        float borderThickness = 1.0f * scale;
        if (isActiveSnap)
        {
            borderColor     = IM_COL32(255, 0, 220, 255);
            borderThickness = 3.0f * scale;
        }
        else if (isCompatibleTarget)
        {
            borderColor     = vec4ToU32(withAlpha(themeColors.accent, 0.78f));
            borderThickness = 1.7f * scale;
        }
        else if (isEditingThis)
        {
            borderColor     = vec4ToU32(themeColors.accent);
            borderThickness = 1.5f * scale;
        }

        drawTypedPillShape(drawList, pillMin, pillMax, slot.expectedType, scale, vec4ToU32(themeColors.pillBg), borderColor, borderThickness);

        if (!drawTextDetails)
            continue;

        float baseLeftPad = (slot.expectedType == ValueType::Bool) ? (10.0f * scale) : (7.0f * scale);
        float leftPad     = baseLeftPad;
        float rightPad    = isDropdown ? (16.0f * scale) : baseLeftPad;

        SDL_Color swatchColor{};
        bool hasSwatch = (slot.expectedType == ValueType::Color) &&
                         tryResolvePillColorSwatch(state, field, slot.literal, swatchColor);
        if (hasSwatch)
        {
            float dotRadius = 5.5f * scale;
            ImVec2 dotCenter(pillMin.x + 11.0f * scale, pillMin.y + pillHeight * 0.5f);
            drawList->AddCircleFilled(dotCenter, dotRadius, IM_COL32(swatchColor.r, swatchColor.g, swatchColor.b, swatchColor.a));
            drawList->AddCircle(dotCenter, dotRadius, vec4ToU32(themeColors.textPrimary), 0, 1.0f);
            leftPad += 14.0f * scale;
        }

        std::string displayText = formatSlotLiteralForDisplay(state, slot);
        float textWidth = (state.blockFont && !displayText.empty())
            ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, displayText.c_str(), displayText.c_str() + displayText.size()).x + 0.7f
            : 0.0f;

        float pillTextX = (!isDropdown && !hasSwatch)
            ? (pillMin.x + (pillWidth - textWidth) * 0.5f)
            : (pillMin.x + leftPad + std::max(0.0f, (std::max(1.0f, pillWidth - leftPad - rightPad) - textWidth) * 0.5f));
        float pillTextY = pillMin.y + (pillHeight - textHeight) * 0.5f;
        drawBoldText(drawList, state.blockFont, fontSize, ImVec2(pillTextX, pillTextY), vec4ToU32(themeColors.pillText), displayText);

        if (isDropdown)
        {
            float arrowX = pillMax.x - 10.0f * scale;
            float arrowY = pillMin.y + pillHeight * 0.5f;
            float size   = 4.2f * scale;
            drawList->AddTriangleFilled(
                ImVec2(arrowX - size, arrowY - size * 0.45f),
                ImVec2(arrowX + size, arrowY - size * 0.45f),
                ImVec2(arrowX, arrowY + size * 0.65f),
                vec4ToU32(themeColors.accent)
            );
        }
    }
}

static void drawInlineMutatorMiniButton(ImDrawList* drawList, EditorState& state, int blockId, int branchIndex,
    MutatorAction action, const char* label, ImVec2 position, ImVec2 size, float scale, bool enabled = true)
{
    const CuteeColors& themeColors = state.theme.colors;
    ImVec2 rectMax(position.x + size.x, position.y + size.y);
    ImVec2 mouse   = ImGui::GetIO().MousePos;
    bool isHovered = enabled && (mouse.x >= position.x && mouse.x <= rectMax.x && mouse.y >= position.y && mouse.y <= rectMax.y);

    ImU32 fillColor   = !enabled ? vec4ToU32(withAlpha(themeColors.pillBg, 0.35f))
                                 : (isHovered ? vec4ToU32(themeColors.frameHovered) : vec4ToU32(withAlpha(themeColors.pillBg, 0.85f)));
    ImU32 borderColor = isHovered ? vec4ToU32(themeColors.accent) : vec4ToU32(withAlpha(themeColors.border, 0.7f));
    ImU32 textColor   = !enabled ? vec4ToU32(themeColors.iconDisabled) : (isHovered ? vec4ToU32(themeColors.accent) : vec4ToU32(themeColors.pillText));

    drawList->AddRectFilled(position, rectMax, fillColor, 4.0f * scale);
    drawList->AddRect(position, rectMax, borderColor, 4.0f * scale, 0, 1.0f * scale);

    float fontSize = std::max(6.0f, 12.0f * scale);
    ImVec2 textSize = state.uiFont ? state.uiFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, label) : ImVec2(10.0f, fontSize);
    drawBoldText(drawList, state.uiFont, fontSize,
                 ImVec2(position.x + (size.x - textSize.x) * 0.5f, position.y + (size.y - textSize.y) * 0.5f),
                 textColor, label);

    if (enabled)
        state.interaction.mutatorHitRects.push_back({ { position.x, position.y, size.x, size.y }, blockId, branchIndex, action });
}

static void drawArrowToggleIcon(ImDrawList* drawList, ImVec2 position, float buttonSize, float scale, bool isInline, ImU32 color)
{
    float centerX   = position.x + buttonSize * 0.5f;
    float centerY   = position.y + buttonSize * 0.5f;
    float radius    = 4.5f * scale;
    float thickness = std::max(1.3f, 1.6f * scale);
    if (isInline)
    {
        drawList->AddLine(ImVec2(centerX, centerY - radius), ImVec2(centerX, centerY + radius * 0.6f), color, thickness);
        ImVec2 tip[3] = {
            ImVec2(centerX - radius * 0.55f, centerY + radius * 0.1f),
            ImVec2(centerX, centerY + radius * 0.85f),
            ImVec2(centerX + radius * 0.55f, centerY + radius * 0.1f)
        };
        drawList->AddPolyline(tip, 3, color, ImDrawFlags_None, thickness);
    }
    else
    {
        drawList->AddLine(ImVec2(centerX - radius, centerY), ImVec2(centerX + radius * 0.6f, centerY), color, thickness);
        ImVec2 tip[3] = {
            ImVec2(centerX + radius * 0.1f, centerY - radius * 0.55f),
            ImVec2(centerX + radius * 0.85f, centerY),
            ImVec2(centerX + radius * 0.1f, centerY + radius * 0.55f)
        };
        drawList->AddPolyline(tip, 3, color, ImDrawFlags_None, thickness);
    }
}

static void drawSdfBlockAndOverlay(ImDrawList* drawList, EditorState& state, Block& block, bool isDragged,
    const Block* draggedReporter, const SlotSnapTarget& activeSlotSnap, bool previewInlineMorph = false)
{
    float scale          = effectiveZoom(state);
    bool drawOverlays    = (scale >= 0.32f);
    ImVec2 screenPos     = worldToScreen(block.rect.x, block.rect.y, state);
    float width          = block.rect.w * scale;
    float height         = block.rect.h * scale;
    bool isEmptySwitch   = (block.kind == BlockKind::Container && block.mutatorKind == "switch" && block.branches.empty());
    bool isExpanded      = (block.kind == BlockKind::Container && block.viewMode == ContainerViewMode::Expanded && !isEmptySwitch);
    bool isSingleInline  = isExpanded && block.branches.size() == 1 && block.branches[0].isInline;
    bool attachedInline  = isBlockAttachedInline(state, block);
    bool showRepFooter   = (block.kind == BlockKind::Reporter) && !isDragged && isReporterMutatorExpanded(state, block);

    SdfDrawCallbackData callbackData = makeCallbackData(state);
    SdfBlockDrawItem& item = callbackData.item;
    item.bodyRect = ImVec4(screenPos.x, screenPos.y, screenPos.x + width, screenPos.y + height);
    item.color    = ImVec4(block.color.r / 255.0f, block.color.g / 255.0f, block.color.b / 255.0f, block.color.a / 255.0f);

    if (block.kind == BlockKind::Hat)                     item.blockKind = 2;
    else if (isExpanded && !isSingleInline)               item.blockKind = 1;
    else if (block.kind == BlockKind::Cap)                item.blockKind = 3;
    else if (block.kind == BlockKind::Reporter)           item.blockKind = 4;
    else                                                  item.blockKind = 0;

    if (isSingleInline)
    {
        item.connectionFlags = 1;
        item.sideNotchY      = screenPos.y + block.headerHeight * 0.5f * scale;
    }
    else if ((attachedInline && !isDragged) || previewInlineMorph)
    {
        item.connectionFlags = (2 | 4 | 8);
        item.sideNotchY      = screenPos.y + block.headerHeight * 0.5f * scale;
    }

    item.valueShape  = (block.kind == BlockKind::Reporter)
        ? (showRepFooter ? 3 : valueTypeToShapeId(block.returnType))
        : 0;
    item.zoom        = scale;
    item.selected    = block.selected;
    item.hovered     = (state.interaction.hoveredBlockId == block.id) || isDragged;
    item.accentColor = (block.selected || isDragged)
        ? state.theme.colors.blockSelectOutline
        : state.theme.colors.blockHoverOutline;

    bool hasCompileError = std::find(state.status.errorBlockIds.begin(), state.status.errorBlockIds.end(), block.id) !=
                           state.status.errorBlockIds.end();
    if (hasCompileError)
    {
        item.selected    = true;
        item.accentColor = state.theme.colors.statusError;
    }

    if (isExpanded && !isSingleInline)
    {
        float headerHeight  = block.headerHeight * scale;
        float spineWidth    = kContainerSpineWidth * scale;
        float footerHeight  = getContainerFooterHeight(block) * scale;
        float footerTopY    = screenPos.y + height - footerHeight;
        float branch0Right  = screenPos.x + (block.branches[0].isInline ? block.branches[0].barWidth : block.rect.w) * scale;
        float mainHeaderBot = (block.mutatorKind == "switch" && !block.branches.empty())
            ? (screenPos.y + block.branches[0].localOffsetY * scale)
            : (screenPos.y + headerHeight);

        item.headerRect = ImVec4(screenPos.x, screenPos.y, branch0Right, mainHeaderBot);
        item.spineRect  = ImVec4(screenPos.x, screenPos.y, screenPos.x + spineWidth, screenPos.y + height);
        item.footerRect = ImVec4(screenPos.x, footerTopY, screenPos.x + width, screenPos.y + height);

        int branchCount       = std::clamp(int(block.branches.size()), 1, kMaxSdfBranches);
        item.branchCount      = branchCount;
        item.branchInlineMask = 0;

        for (int branchIndex = 0; branchIndex < branchCount; branchIndex++)
        {
            const BlockBranch& branch = block.branches[branchIndex];
            float barTop    = (branchIndex == 0) ? screenPos.y : (screenPos.y + (branch.localOffsetY - branch.headerHeight) * scale);
            float barHeight = (branchIndex == 0) ? headerHeight : (branch.headerHeight * scale);
            float barBottom = barTop + barHeight;

            if (branch.isInline)
            {
                item.branchInlineMask |= (1 << branchIndex);
                item.branchMouths[branchIndex] = ImVec2(barTop, barBottom);
            }
            else
            {
                float mouthTop = screenPos.y + branch.localOffsetY * scale;
                item.branchMouths[branchIndex] = ImVec2(mouthTop, mouthTop + branch.innerHeight * scale);
            }

            if (branchIndex > 0)
            {
                float barRight = screenPos.x + (branch.isInline ? branch.barWidth : block.rect.w) * scale;
                item.branchBars[branchIndex] = ImVec4(screenPos.x, barTop, barRight, barBottom);
            }
        }
    }

    state.frameDrawCallbacks.push_back(callbackData);
    drawList->AddCallback(BlockCanvasRenderer::renderCallback, &state.frameDrawCallbacks.back());
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

    float headerHeight = block.headerHeight * scale;
    float hatBias      = (block.kind == BlockKind::Hat) ? (4.0f * scale) : 0.0f;
    ImVec2 mouse       = ImGui::GetIO().MousePos;

    // Top-left Fold / Unfold chevron on every Container
    if (drawOverlays && block.kind == BlockKind::Container && !isDragged)
    {
        float buttonSize = 16.0f * scale;
        ImVec2 buttonPos(screenPos.x + 6.0f * scale, screenPos.y + (headerHeight - buttonSize) * 0.5f);
        bool hovered = (mouse.x >= buttonPos.x && mouse.x <= buttonPos.x + buttonSize &&
                        mouse.y >= buttonPos.y && mouse.y <= buttonPos.y + buttonSize);
        ImU32 chevronColor = hovered ? vec4ToU32(state.theme.colors.accent) : hexToU32(0xFFFFFF, 0xCC);
        float centerX = buttonPos.x + buttonSize * 0.5f;
        float centerY = buttonPos.y + buttonSize * 0.5f;
        float radius  = 4.2f * scale;
        if (block.viewMode == ContainerViewMode::Folded)
        {
            ImVec2 points[3] = { ImVec2(centerX - radius * 0.45f, centerY - radius), ImVec2(centerX + radius * 0.55f, centerY), ImVec2(centerX - radius * 0.45f, centerY + radius) };
            drawList->AddPolyline(points, 3, chevronColor, ImDrawFlags_None, std::max(1.4f, 1.8f * scale));
        }
        else
        {
            ImVec2 points[3] = { ImVec2(centerX - radius, centerY - radius * 0.45f), ImVec2(centerX, centerY + radius * 0.55f), ImVec2(centerX + radius, centerY - radius * 0.45f) };
            drawList->AddPolyline(points, 3, chevronColor, ImDrawFlags_None, std::max(1.4f, 1.8f * scale));
        }
        state.interaction.mutatorHitRects.push_back({ { buttonPos.x, buttonPos.y, buttonSize, buttonSize }, block.id, -1, MutatorAction::ToggleFold });
    }

    // Selected-only inline toggle button on branch 0 header
    if (drawOverlays && isExpanded && block.selected && !isDragged && block.mutatorKind != "switch" &&
        !block.branches.empty() && (block.branches[0].isInline || canBranchUseInlineMode(state, block, 0)))
    {
        float buttonSize   = 16.0f * scale;
        float branch0Right = screenPos.x + (block.branches[0].isInline ? block.branches[0].barWidth : block.rect.w) * scale;
        ImVec2 buttonPos(branch0Right - buttonSize - 8.0f * scale, screenPos.y + (headerHeight - buttonSize) * 0.5f);
        bool hovered = (mouse.x >= buttonPos.x && mouse.x <= buttonPos.x + buttonSize &&
                        mouse.y >= buttonPos.y && mouse.y <= buttonPos.y + buttonSize);
        drawArrowToggleIcon(drawList, buttonPos, buttonSize, scale, block.branches[0].isInline,
                            hovered ? vec4ToU32(state.theme.colors.accent) : hexToU32(0xFFFFFF, 0xCC));
        state.interaction.mutatorHitRects.push_back({ { buttonPos.x, buttonPos.y, buttonSize, buttonSize }, block.id, 0, MutatorAction::ToggleInline });
    }

    drawRowTextAndPills(drawList, state, block, -1, block.slots, block.staticParts, block.staticLocalX,
                        block.slotLocalRects, screenPos, headerHeight, hatBias, draggedReporter, activeSlotSnap);

    if (drawOverlays && block.kind == BlockKind::Container && block.viewMode == ContainerViewMode::Folded)
    {
        char badgeBuffer[32];
        std::snprintf(badgeBuffer, sizeof(badgeBuffer), "{ ... %d }", countBlocksInContainer(state, block));
        float badgeFontSize  = std::max(6.0f, 13.0f * scale);
        ImVec2 badgeTextSize = state.uiFont ? state.uiFont->CalcTextSizeA(badgeFontSize, FLT_MAX, 0.0f, badgeBuffer) : ImVec2(48.0f * scale, badgeFontSize);
        float badgeWidth  = badgeTextSize.x + 14.0f * scale;
        float badgeHeight = 22.0f * scale;
        ImVec2 badgeMin(screenPos.x + width - badgeWidth - 10.0f * scale, screenPos.y + (headerHeight - badgeHeight) * 0.5f);
        drawList->AddRectFilled(badgeMin, ImVec2(badgeMin.x + badgeWidth, badgeMin.y + badgeHeight),
                                vec4ToU32(withAlpha(state.theme.colors.pillBg, 0.85f)), 6.0f * scale);
        drawBoldText(drawList, state.uiFont, badgeFontSize,
                     ImVec2(badgeMin.x + (badgeWidth - badgeTextSize.x) * 0.5f, badgeMin.y + (badgeHeight - badgeTextSize.y) * 0.5f),
                     vec4ToU32(state.theme.colors.textDisabled), badgeBuffer);
    }

    // Tiny badge when asset embedding is enabled (visible even when unselected)
    if (drawOverlays && block.embedAsset && isEmbeddableAssetBlock(block))
    {
        const char* tag = "EXE";
        float tSize = std::max(6.0f, 10.5f * scale);
        ImVec2 sz = state.uiFont ? state.uiFont->CalcTextSizeA(tSize, FLT_MAX, 0.0f, tag) : ImVec2(24.0f * scale, tSize);
        ImVec2 bMin(screenPos.x + width - sz.x - 14.0f * scale, screenPos.y + 4.0f * scale);
        ImVec2 bMax(bMin.x + sz.x + 8.0f * scale, bMin.y + sz.y + 3.0f * scale);
        drawList->AddRectFilled(bMin, bMax, vec4ToU32(state.theme.colors.okButton), 3.0f * scale);
        drawBoldText(drawList, state.uiFont, tSize, ImVec2(bMin.x + 4.0f * scale, bMin.y + 1.5f * scale), hexToU32(0xFFFFFF), tag);
    }

    // Selected-only "[ ] Embed in Game.exe" toggle inside Load* asset blocks
    if (drawOverlays && block.selected && !isDragged && isEmbeddableAssetBlock(block))
    {
        float dividerY = screenPos.y + headerHeight;
        drawList->AddLine(
            ImVec2(screenPos.x + 6.0f * scale, dividerY),
            ImVec2(screenPos.x + width - 6.0f * scale, dividerY),
            vec4ToU32(withAlpha(state.theme.colors.blockText, 0.25f)), 1.0f
        );
        float bh = 18.0f * scale;
        float bw = 112.0f * scale;
        float bx = screenPos.x + (width - bw) * 0.5f;
        float by = dividerY + (24.0f * scale - bh) * 0.5f;
        drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::ToggleEmbedAsset,
                                    block.embedAsset ? "[x] Embed in .exe" : "[ ] Embed in .exe",
                                    ImVec2(bx, by), ImVec2(bw, bh), scale, true);
    }

    if (isExpanded)
    {
        std::size_t firstBarIndex = (block.mutatorKind == "switch") ? 0 : 1;
        for (std::size_t branchIndex = firstBarIndex; branchIndex < block.branches.size(); branchIndex++)
        {
            const BlockBranch& branch = block.branches[branchIndex];
            ImVec2 barPos(screenPos.x, screenPos.y + (branch.localOffsetY - branch.headerHeight) * scale);
            drawRowTextAndPills(drawList, state, block, int(branchIndex), branch.slots, branch.staticParts,
                                branch.staticLocalX, branch.slotLocalRects, barPos, branch.headerHeight * scale,
                                0.0f, draggedReporter, activeSlotSnap);

            if (drawOverlays && block.selected && !isDragged && (block.mutatorKind == "if" || block.mutatorKind == "switch"))
            {
                float buttonSize = 18.0f * scale;
                float buttonY    = barPos.y + (branch.headerHeight * scale - buttonSize) * 0.5f;
                float barRight   = screenPos.x + (branch.isInline ? branch.barWidth : block.rect.w) * scale;
                float rightEdge  = barRight - 8.0f * scale;
                bool isFixedTail = (branch.kind == BranchKind::Else || branch.kind == BranchKind::Default);

                drawInlineMutatorMiniButton(drawList, state, block.id, int(branchIndex), MutatorAction::RemoveBranch,
                                            "x", ImVec2(rightEdge - buttonSize, buttonY), ImVec2(buttonSize, buttonSize), scale, true);

                float nextX = rightEdge - buttonSize * 2.0f - 4.0f * scale;
                if (!isFixedTail)
                {
                    bool canMoveDown = (int(branchIndex) + 1 < int(block.branches.size())) &&
                                       block.branches[branchIndex + 1].kind != BranchKind::Else &&
                                       block.branches[branchIndex + 1].kind != BranchKind::Default;
                    bool canMoveUp = (branchIndex > firstBarIndex);
                    drawInlineMutatorMiniButton(drawList, state, block.id, int(branchIndex), MutatorAction::MoveBranchDown,
                                                "v", ImVec2(nextX, buttonY), ImVec2(buttonSize, buttonSize), scale, canMoveDown);
                    nextX -= buttonSize + 4.0f * scale;
                    drawInlineMutatorMiniButton(drawList, state, block.id, int(branchIndex), MutatorAction::MoveBranchUp,
                                                "^", ImVec2(nextX, buttonY), ImVec2(buttonSize, buttonSize), scale, canMoveUp);
                    nextX -= buttonSize + 4.0f * scale;
                }

                if (block.mutatorKind == "if" && (branch.isInline || canBranchUseInlineMode(state, block, int(branchIndex))))
                {
                    ImVec2 iconPos(nextX, buttonY);
                    bool hovered = (mouse.x >= iconPos.x && mouse.x <= iconPos.x + buttonSize &&
                                    mouse.y >= iconPos.y && mouse.y <= iconPos.y + buttonSize);
                    drawArrowToggleIcon(drawList, iconPos, buttonSize, scale, branch.isInline,
                                        hovered ? vec4ToU32(state.theme.colors.accent) : hexToU32(0xFFFFFF, 0xCC));
                    state.interaction.mutatorHitRects.push_back({ { iconPos.x, iconPos.y, buttonSize, buttonSize }, block.id, int(branchIndex), MutatorAction::ToggleInline });
                }
            }
        }
    }

    // Selected-only bottom mutator action strip inside `if`, `switch`, and `while`
    bool hasLogicChild = !block.slots.empty() && block.slots[0].reporterBlockId != -1 &&
                         findBlock(state, block.slots[0].reporterBlockId) &&
                         findBlock(state, block.slots[0].reporterBlockId)->templateId == "cpp.logic_expr";

    if (drawOverlays && (isExpanded || isEmptySwitch) && block.selected && !isDragged &&
        (block.mutatorKind == "if" || block.mutatorKind == "switch" || block.templateId == "cpp.while") &&
        int(block.branches.size()) < kMaxSdfBranches)
    {
        float footerHeight = getContainerFooterHeight(block) * scale;
        if (isSingleInline || isEmptySwitch)
        {
            drawList->AddLine(
                ImVec2(screenPos.x + 2.0f * scale, screenPos.y + height - footerHeight),
                ImVec2(screenPos.x + width - 2.0f * scale, screenPos.y + height - footerHeight),
                vec4ToU32(withAlpha(state.theme.colors.blockText, 0.22f)), 1.0f
            );
        }

        float buttonHeight = 21.0f * scale;
        float buttonY      = screenPos.y + height - footerHeight + (footerHeight - buttonHeight) * 0.5f;
        float gap          = 6.0f * scale;

        if (block.mutatorKind == "if")
        {
            bool hasElse     = !block.branches.empty() && block.branches.back().kind == BranchKind::Else;
            bool showLogic   = !hasLogicChild;
            float widthFirst = 68.0f * scale;
            float widthElse  = 54.0f * scale;
            float widthLogic = 54.0f * scale;
            float totalWidth = widthFirst + (hasElse ? 0.0f : (gap + widthElse)) + (showLogic ? (gap + widthLogic) : 0.0f);
            float startX     = screenPos.x + (width - totalWidth) * 0.5f;

            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::AddElseIf,
                                        "+ else if", ImVec2(startX, buttonY), ImVec2(widthFirst, buttonHeight), scale, true);
            float curX = startX + widthFirst;
            if (!hasElse)
            {
                curX += gap;
                drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::AddElse,
                                            "+ else", ImVec2(curX, buttonY), ImVec2(widthElse, buttonHeight), scale, true);
                curX += widthElse;
            }
            if (showLogic)
            {
                curX += gap;
                drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::InsertLogicBlock,
                                            "+ Logic", ImVec2(curX, buttonY), ImVec2(widthLogic, buttonHeight), scale, true);
            }
        }
        else if (block.templateId == "cpp.while")
        {
            if (!hasLogicChild)
            {
                float widthLogic = 62.0f * scale;
                float startX     = screenPos.x + (width - widthLogic) * 0.5f;
                drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::InsertLogicBlock,
                                            "+ Logic", ImVec2(startX, buttonY), ImVec2(widthLogic, buttonHeight), scale, true);
            }
        }
        else
        {
            bool hasDefault    = !block.branches.empty() && block.branches.back().kind == BranchKind::Default;
            float widthCase    = 56.0f * scale;
            float widthDefault = 70.0f * scale;
            float totalWidth   = hasDefault ? widthCase : (widthCase + gap + widthDefault);
            float startX       = screenPos.x + (width - totalWidth) * 0.5f;

            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::AddCase,
                                        "+ case", ImVec2(startX, buttonY), ImVec2(widthCase, buttonHeight), scale, true);
            if (!hasDefault)
            {
                drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::AddDefault,
                                            "+ default", ImVec2(startX + widthCase + gap, buttonY), ImVec2(widthDefault, buttonHeight), scale, true);
            }
        }
    }

    // Selected-only bottom footer strip INSIDE unified Math & Logic blocks (hidden automatically mid-drag!)
    if (drawOverlays && showRepFooter)
    {
        float footerHeight = kReporterMutatorFooterHeight * scale;
        float dividerY     = screenPos.y + headerHeight;
        drawList->AddLine(
            ImVec2(screenPos.x + 6.0f * scale, dividerY),
            ImVec2(screenPos.x + width - 6.0f * scale, dividerY),
            vec4ToU32(withAlpha(state.theme.colors.blockText, 0.25f)), 1.0f
        );

        float bh  = 20.0f * scale;
        float by  = dividerY + (footerHeight - bh) * 0.5f;
        float gap = 4.0f * scale;

        if (block.templateId == "cpp.math_expr")
        {
            bool placingHere = (state.interaction.mathPlaceBlockId == block.id && state.interaction.mathPlaceMode != 0);
            float totalW = (24.0f + 24.0f + 24.0f + 24.0f + 28.0f + 16.0f) * scale;
            float bx     = screenPos.x + (width - totalW) * 0.5f;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::MathAddTerm, "+", ImVec2(bx, by), ImVec2(24.0f * scale, bh), scale, true);
            bx += 24.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::MathRemoveTerm, "-", ImVec2(bx, by), ImVec2(24.0f * scale, bh), scale, block.slots.size() >= 2);
            bx += 24.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::MathPlaceOpen, "(", ImVec2(bx, by), ImVec2(24.0f * scale, bh), scale, true);
            bx += 24.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::MathPlaceClose, ")", ImVec2(bx, by), ImVec2(24.0f * scale, bh), scale, true);
            bx += 24.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::MathOpenFuncMenu, "fn", ImVec2(bx, by), ImVec2(28.0f * scale, bh), scale, true);

            if (placingHere)
            {
                if (state.interaction.mathPlaceMode == 1 || state.interaction.mathPlaceMode == 2)
                {
                    int gapCount = int(block.slotLocalRects.size()) + 1;
                    for (int g = 0; g < gapCount; g++)
                    {
                        float gx = screenPos.x + 8.0f * scale;
                        if (g < int(block.slotLocalRects.size()))
                            gx = screenPos.x + (block.slotLocalRects[g].x - 3.0f) * scale;
                        else if (!block.slotLocalRects.empty())
                            gx = screenPos.x + (block.slotLocalRects.back().x + block.slotLocalRects.back().w + 3.0f) * scale;
                        float gw = 10.0f * scale;
                        float gh = 22.0f * scale;
                        float gy = screenPos.y + (headerHeight - gh) * 0.5f;
                        drawList->AddRectFilled(ImVec2(gx - 2.0f * scale, gy), ImVec2(gx + 2.0f * scale, gy + gh),
                                                vec4ToU32(state.theme.colors.accent), 2.0f * scale);
                        state.interaction.mutatorHitRects.push_back({ { gx - gw * 0.5f, gy, gw, gh }, block.id, g, MutatorAction::MathPlaceAt });
                    }
                }
                else if (state.interaction.mathPlaceMode == 3)
                {
                    for (int si = 0; si < int(block.slots.size()) && si < int(block.slotLocalRects.size()); si++)
                    {
                        if (!block.slots[si].expectedTypeName.empty())
                            continue;
                        const SDL_FRect& sr = block.slotLocalRects[si];
                        ImVec2 sMin(screenPos.x + sr.x * scale, screenPos.y + sr.y * scale);
                        ImVec2 sMax(sMin.x + sr.w * scale, sMin.y + sr.h * scale);
                        drawList->AddRect(sMin, sMax, vec4ToU32(state.theme.colors.accent), 5.0f * scale, 0, 2.2f * scale);
                        state.interaction.mutatorHitRects.push_back({ { sMin.x, sMin.y, sMax.x - sMin.x, sMax.y - sMin.y }, block.id, si, MutatorAction::MathWrapOperand });
                    }
                }
            }
        }
        else // cpp.logic_expr
        {
            bool placingHere = (state.interaction.mathPlaceBlockId == block.id &&
                                (state.interaction.mathPlaceMode == 1 || state.interaction.mathPlaceMode == 2));
            bool showCmp = (block.slots.size() == 1 || block.slots.size() == 3);
            float totalW = (36.0f + 34.0f + 22.0f + 20.0f + 22.0f + 22.0f + (showCmp ? (34.0f + 4.0f) : 0.0f) + 20.0f) * scale;
            float bx     = screenPos.x + (width - totalW) * 0.5f;

            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::LogicAddAnd, "+&&", ImVec2(bx, by), ImVec2(36.0f * scale, bh), scale, true);
            bx += 36.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::LogicAddOr, "+||", ImVec2(bx, by), ImVec2(34.0f * scale, bh), scale, true);
            bx += 34.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::LogicRemoveTerm, "-", ImVec2(bx, by), ImVec2(22.0f * scale, bh), scale, block.slots.size() >= 2);
            bx += 22.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::LogicToggleNot, "!", ImVec2(bx, by), ImVec2(20.0f * scale, bh), scale, true);
            bx += 20.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::MathPlaceOpen, "(", ImVec2(bx, by), ImVec2(22.0f * scale, bh), scale, true);
            bx += 22.0f * scale + gap;
            drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::MathPlaceClose, ")", ImVec2(bx, by), ImVec2(22.0f * scale, bh), scale, true);
            bx += 22.0f * scale + gap;
            if (showCmp)
                drawInlineMutatorMiniButton(drawList, state, block.id, -1, MutatorAction::LogicToggleCompare, "cmp", ImVec2(bx, by), ImVec2(34.0f * scale, bh), scale, true);

            if (placingHere)
            {
                int gapCount = int(block.slotLocalRects.size()) + 1;
                for (int g = 0; g < gapCount; g++)
                {
                    float gx = screenPos.x + 8.0f * scale;
                    if (g < int(block.slotLocalRects.size()))
                        gx = screenPos.x + (block.slotLocalRects[g].x - 3.0f) * scale;
                    else if (!block.slotLocalRects.empty())
                        gx = screenPos.x + (block.slotLocalRects.back().x + block.slotLocalRects.back().w + 3.0f) * scale;
                    float gw = 10.0f * scale;
                    float gh = 22.0f * scale;
                    float gy = screenPos.y + (headerHeight - gh) * 0.5f;
                    drawList->AddRectFilled(ImVec2(gx - 2.0f * scale, gy), ImVec2(gx + 2.0f * scale, gy + gh),
                                            vec4ToU32(state.theme.colors.accent), 2.0f * scale);
                    state.interaction.mutatorHitRects.push_back({ { gx - gw * 0.5f, gy, gw, gh }, block.id, g, MutatorAction::MathPlaceAt });
                }
            }
        }
    }

    if (!block.warningText.empty())
    {
        float radius = std::max(4.0f, 8.5f * scale);
        ImVec2 center(screenPos.x + width - 2.0f * scale, screenPos.y + 4.0f * scale);
        ImVec2 top(center.x, center.y - radius);
        ImVec2 right(center.x + radius * 0.95f, center.y + radius * 0.78f);
        ImVec2 left(center.x - radius * 0.95f, center.y + radius * 0.78f);
        drawList->AddTriangleFilled(top, right, left, vec4ToU32(state.theme.colors.statusWarning));

        if (drawOverlays)
        {
            float centroidY = (top.y + right.y + left.y) / 3.0f;
            ImU32 bangColor = hexToU32(0x000020);
            float halfBarW  = std::max(0.8f, 1.1f * scale);
            drawList->AddRectFilled(
                ImVec2(center.x - halfBarW, centroidY - radius * 0.42f),
                ImVec2(center.x + halfBarW, centroidY + radius * 0.14f),
                bangColor, halfBarW
            );
            drawList->AddCircleFilled(ImVec2(center.x, centroidY + radius * 0.36f), halfBarW * 1.05f, bangColor, 10);
        }
    }
}

static void drawGlowingSnapBar(ImDrawList* drawList, EditorState& state, const SnapTarget& snap)
{
    float scale     = effectiveZoom(state);
    ImVec2 position = worldToScreen(snap.previewX, snap.previewY, state);

    SdfDrawCallbackData callbackData = makeCallbackData(state);
    if (snap.inlineRight)
    {
        float height = snap.previewExtent * scale;
        callbackData.item.bodyRect          = ImVec4(position.x, position.y, position.x, position.y + height);
        callbackData.item.isVerticalSnapBar = true;
        callbackData.item.sideNotchY        = position.y + height * 0.5f;
    }
    else
    {
        float width = snap.previewExtent * scale;
        callbackData.item.bodyRect          = ImVec4(position.x, position.y, position.x + width, position.y);
        callbackData.item.isVerticalSnapBar = false;
    }
    callbackData.item.zoom        = scale;
    callbackData.item.isSnapBar   = true;
    callbackData.item.accentColor = state.theme.colors.snapBar;

    state.frameDrawCallbacks.push_back(callbackData);
    drawList->AddCallback(BlockCanvasRenderer::renderCallback, &state.frameDrawCallbacks.back());
    drawList->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

static void drawCanvasDotGrid(ImDrawList* drawList, const EditorState& state)
{
    if (!state.settings.showCanvasGrid)
        return;

    float scale    = effectiveZoom(state);
    float gridStep = 28.0f * scale;
    if (gridStep < 10.0f)
        return;

    float offsetX = std::fmod(-state.camera.x * scale, gridStep);
    float offsetY = std::fmod(-state.camera.y * scale, gridStep);
    if (offsetX < 0.0f) offsetX += gridStep;
    if (offsetY < 0.0f) offsetY += gridStep;

    float dotRadius = std::clamp(1.3f * scale, 0.9f, 2.2f);
    ImU32 dotColor  = vec4ToU32(state.theme.colors.canvasDotGrid);
    for (float y = offsetY; y < state.interaction.canvasSize.y; y += gridStep)
    {
        for (float x = offsetX; x < state.interaction.canvasSize.x; x += gridStep)
            drawList->AddCircleFilled(ImVec2(state.interaction.canvasOrigin.x + x, state.interaction.canvasOrigin.y + y), dotRadius, dotColor);
    }
}

static void drawMarqueeSelectionBox(ImDrawList* drawList, const EditorState& state)
{
    if (!state.interaction.boxSelectActive)
        return;

    ImVec2 p0 = worldToScreen(state.interaction.boxSelectStartWorld.x, state.interaction.boxSelectStartWorld.y, state);
    ImVec2 p1 = worldToScreen(state.interaction.boxSelectEndWorld.x, state.interaction.boxSelectEndWorld.y, state);
    ImVec2 rectMin(std::min(p0.x, p1.x), std::min(p0.y, p1.y));
    ImVec2 rectMax(std::max(p0.x, p1.x), std::max(p0.y, p1.y));

    drawList->AddRectFilled(rectMin, rectMax, vec4ToU32(state.theme.colors.marqueeFill), 2.0f);
    drawList->AddRect(rectMin, rectMax, vec4ToU32(state.theme.colors.marqueeBorder), 2.0f, 0, 1.5f);
}

#pragma endregion

#pragma region Right-Click Context Menu

static void openBlockPillForEdit(EditorState& state, int blockId, int argumentIndex, int branchIndex = -1)
{
    const Block* block = findBlock(state, blockId);
    if (!block)
        return;

    const std::vector<SDL_FRect>* slotRects = (branchIndex < 0)
        ? &block->slotLocalRects
        : ((branchIndex < int(block->branches.size())) ? &block->branches[branchIndex].slotLocalRects : nullptr);
    if (!slotRects || argumentIndex < 0 || argumentIndex >= int(slotRects->size()))
        return;

    float originY = (branchIndex < 0)
        ? block->rect.y
        : (block->rect.y + block->branches[branchIndex].localOffsetY - block->branches[branchIndex].headerHeight);

    float scale = effectiveZoom(state);
    ImVec2 rowScreen = worldToScreen(block->rect.x, originY, state);
    const SDL_FRect& localPill = (*slotRects)[argumentIndex];
    ImVec2 pillMin(rowScreen.x + localPill.x * scale, rowScreen.y + localPill.y * scale);
    ImVec2 pillMax(pillMin.x + localPill.w * scale, pillMin.y + localPill.h * scale);

    startEditingArgument(state, blockId, argumentIndex, pillMin, pillMax, branchIndex);
    selectSingleBlock(state, blockId);
}

static void drawCanvasContextMenu(EditorState& state)
{
    if (!ImGui::BeginPopup("##CanvasContextMenu"))
        return;

    int selectedCount = countSelectedBlocks(state);

    if (state.interaction.contextBlockId != -1 && selectedCount <= 1)
    {
        Block* block = findBlock(state, state.interaction.contextBlockId);
        if (!block)
        {
            ImGui::EndPopup();
            return;
        }

        int firstEditableSlot = -1;
        for (int slotIndex = 0; slotIndex < int(block->slots.size()); slotIndex++)
        {
            if (block->slots[slotIndex].reporterBlockId == -1)
            {
                firstEditableSlot = slotIndex;
                break;
            }
        }
        if (firstEditableSlot != -1)
        {
            if (ImGui::MenuItem(translateText(state, "canvas.edit_value", "Edit Value...")))
                openBlockPillForEdit(state, block->id, firstEditableSlot, -1);
            ImGui::Separator();
        }

        // Quick jump from any function call block straight to its definition (pairs with Alt+Left Navigate Back!)
        std::string callFuncName;
        if ((block->templateId == "cpp.call_func" || block->templateId == "cpp.val_call_expr") && !block->slots.empty())
            callFuncName = block->slots[0].literal;
        else if (block->templateId == "cpp.call_assign" && block->slots.size() >= 2)
            callFuncName = block->slots[1].literal;

        if (!callFuncName.empty())
        {
            int targetFnId = -1;
            for (int id : state.zOrder)
            {
                const Block* fn = findBlock(state, id);
                if (!fn || !fn->isFunction)
                    continue;
                std::string fnName = (fn->templateId == "cpp.func_typed" && fn->slots.size() >= 2) ? fn->slots[1].literal
                                   : (!fn->slots.empty() ? fn->slots[0].literal : "");
                if (fnName == callFuncName)
                {
                    targetFnId = id;
                    break;
                }
            }
            if (targetFnId != -1)
            {
                std::string goLabel = std::string(translateText(state, "canvas.go_to_func", "Go to Function")) + " '" + callFuncName + "'";
                if (ImGui::MenuItem(goLabel.c_str()))
                    focusCanvasOnBlock(state, targetFnId);
                ImGui::Separator();
            }
        }

        if (ImGui::MenuItem(translateText(state, "canvas.select_stack", "Select Stack")))
            selectWholeStack(state, block->id);

        if (block->kind == BlockKind::Container)
        {
            if (ImGui::MenuItem(block->viewMode == ContainerViewMode::Folded
                    ? translateText(state, "canvas.unfold", "Unfold Container")
                    : translateText(state, "canvas.fold", "Fold Container")))
            {
                toggleContainerFold(state, block->id);
            }
            if (block->viewMode == ContainerViewMode::Expanded && !block->branches.empty() &&
                (block->branches[0].isInline || canContainerUseInlineMode(state, *block)))
            {
                if (ImGui::MenuItem(block->branches[0].isInline
                        ? translateText(state, "canvas.inline_disable", "Expand to C-Shape")
                        : translateText(state, "canvas.inline_enable", "Inline (1-Line Mode)")))
                {
                    toggleContainerInline(state, block->id);
                }
            }
        }

        if (state.tabs.size() > 1 && ImGui::BeginMenu(translateText(state, "canvas.move_stack_tab", "Move Stack to Tab")))
        {
            for (const ScriptTab& tab : state.tabs)
            {
                if (tab.id == block->tabId)
                    continue;
                std::string label = tab.name + "###MoveTab_" + std::to_string(tab.id);
                if (ImGui::MenuItem(label.c_str()))
                {
                    moveStackToTab(state, block->id, tab.id);
                    break;
                }
            }
            ImGui::EndMenu();
        }

        bool connectedAbove = (block->prevId != -1 || block->parentId != -1);
        bool connectedBelow = (block->nextId != -1);
        if (connectedAbove || connectedBelow)
        {
            if (ImGui::MenuItem(translateText(state, "canvas.pull_out_one", "Pull Out (1 Block)")))
                pullOutSingleBlock(state, block->id);
        }
        if (connectedAbove && connectedBelow)
        {
            if (ImGui::MenuItem(translateText(state, "canvas.split_here", "Split Stack Here")))
                splitStackAbove(state, block->id);
        }

        ImGui::Separator();

        {
            std::vector<int> dummyIds;
            int dummyHead = -1, dummyTail = -1;
            bool canExtract = canExtractSelectedToFunction(state, dummyIds, dummyHead, dummyTail);
            if (ImGui::MenuItem(translateText(state, "canvas.extract_func", "Extract to Function..."), nullptr, false, canExtract))
            {
                std::string newFnName;
                int newFnId = extractSelectedToFunction(state, newFnName);
                if (newFnId != -1)
                {
                    state.modals.renameTargetBlockId = newFnId;
                    state.modals.renameOldName       = newFnName;
                    state.modals.renameNewName       = newFnName;
                    state.modals.renameSymbolOpen    = true;
                }
            }
            if (!canExtract && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", translateText(state, "canvas.extract_tip", "Select a contiguous chain of statements in the same stack."));
        }

        if (ImGui::MenuItem(translateText(state, "canvas.dup_block", "Duplicate Block"), "Ctrl+D"))
            duplicateSingleBlock(state, block->id, &state.interaction.contextWorldPosition);
        if (ImGui::MenuItem(translateText(state, "canvas.dup_stack", "Duplicate Stack"), "Ctrl+Shift+D"))
            duplicateBlockStack(state, block->id, &state.interaction.contextWorldPosition);

        if (ImGui::MenuItem(translateText(state, "canvas.copy_block", "Copy Single Block"), "Ctrl+C"))
            copySingleBlock(state, block->id);
        if (ImGui::MenuItem(translateText(state, "canvas.copy_stack", "Copy Block Stack"), "Ctrl+Shift+C"))
            copyBlockStack(state, block->id);

        if (ImGui::MenuItem(translateText(state, "canvas.paste_here", "Paste Here"), "Ctrl+V", false, !state.interaction.clipboard.empty()))
            pasteClipboard(state, state.interaction.contextWorldPosition);

        if (!block->docUrl.empty())
        {
            ImGui::Separator();
            if (ImGui::MenuItem(translateText(state, "canvas.open_docs", "Open Docs"), "Alt+Click"))
                SDL_OpenURL(block->docUrl.c_str());
        }

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Text, state.theme.colors.statusError);
        if (ImGui::MenuItem(translateText(state, "canvas.del_single", "Delete Single (Keep Stack)"), "Backspace"))
            deleteSelectedBlocks(state, false);
        if (ImGui::MenuItem(translateText(state, "canvas.del_stack", "Delete Stack(s)"), "Delete"))
            deleteSelectedBlocks(state, true);
        ImGui::PopStyleColor();
    }
    else if (state.interaction.contextBlockId != -1 && selectedCount > 1)
    {
        ImGui::TextDisabled(translateText(state, "canvas.selected_count", "%d blocks selected"), selectedCount);
        ImGui::Separator();

        if (ImGui::MenuItem(translateText(state, "canvas.pull_out_sel", "Pull Out Selected")))
            pullOutSelectedBlocks(state);

        {
            std::vector<int> dummyIds;
            int dummyHead = -1, dummyTail = -1;
            bool canExtract = canExtractSelectedToFunction(state, dummyIds, dummyHead, dummyTail);
            if (ImGui::MenuItem(translateText(state, "canvas.extract_func", "Extract to Function..."), nullptr, false, canExtract))
            {
                std::string newFnName;
                int newFnId = extractSelectedToFunction(state, newFnName);
                if (newFnId != -1)
                {
                    state.modals.renameTargetBlockId = newFnId;
                    state.modals.renameOldName       = newFnName;
                    state.modals.renameNewName       = newFnName;
                    state.modals.renameSymbolOpen    = true;
                }
            }
            if (!canExtract && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", translateText(state, "canvas.extract_tip", "Select a contiguous chain of statements in the same stack."));
        }

        if (state.tabs.size() > 1 && ImGui::BeginMenu(translateText(state, "canvas.move_sel_tab", "Move Selected to Tab")))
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

        if (ImGui::MenuItem(translateText(state, "canvas.copy_sel", "Copy Selected"), "Ctrl+C"))
            copySelectedBlocks(state);
        if (ImGui::MenuItem(translateText(state, "canvas.copy_sel_stacks", "Copy Selected Stack(s)"), "Ctrl+Shift+C"))
            copySelectedStacks(state);
        if (ImGui::MenuItem(translateText(state, "canvas.dup_sel", "Duplicate Selected"), "Ctrl+D"))
            duplicateSelectedBlocks(state, &state.interaction.contextWorldPosition);
        if (ImGui::MenuItem(translateText(state, "canvas.dup_sel_stacks", "Duplicate Selected Stack(s)"), "Ctrl+Shift+D"))
            duplicateSelectedStacks(state, &state.interaction.contextWorldPosition);
        if (ImGui::MenuItem(translateText(state, "canvas.paste_here", "Paste Here"), "Ctrl+V", false, !state.interaction.clipboard.empty()))
            pasteClipboard(state, state.interaction.contextWorldPosition);

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Text, state.theme.colors.statusError);
        if (ImGui::MenuItem(translateText(state, "canvas.del_sel_keep", "Delete Selected (Keep Inside)"), "Backspace"))
            deleteSelectedBlocks(state, false);
        if (ImGui::MenuItem(translateText(state, "canvas.del_sel_all", "Delete Selected (+ Inside)"), "Delete"))
            deleteSelectedBlocks(state, true);
        ImGui::PopStyleColor();
    }
    else
    {
        if (ImGui::MenuItem(translateText(state, "canvas.undo", "Undo"), "Ctrl+Z", false, canUndoBlockHistory(state)))
            undoBlockHistory(state);
        if (ImGui::MenuItem(translateText(state, "canvas.redo", "Redo"), "Ctrl+Shift+Z", false, canRedoBlockHistory(state)))
            redoBlockHistory(state);

        ImGui::Separator();

        if (ImGui::MenuItem(translateText(state, "canvas.nav_back", "Navigate Back"), "Alt+Left", false, canNavigateCameraBack(state)))
            navigateCameraBack(state);
        if (ImGui::MenuItem(translateText(state, "canvas.nav_forward", "Navigate Forward"), "Alt+Right", false, canNavigateCameraForward(state)))
            navigateCameraForward(state);

        ImGui::Separator();

        if (ImGui::MenuItem(translateText(state, "canvas.paste_here", "Paste Here"), "Ctrl+V", false, !state.interaction.clipboard.empty()))
            pasteClipboard(state, state.interaction.contextWorldPosition);

        ImGui::Separator();

        if (ImGui::MenuItem(translateText(state, "canvas.select_all", "Select All"), "Ctrl+A", false, !state.blocks.empty()))
            selectAllBlocks(state);
        if (ImGui::MenuItem(translateText(state, "canvas.clear_sel", "Clear Selection"), nullptr, false, selectedCount > 0))
            clearSelection(state);

        ImGui::Separator();

        if (ImGui::MenuItem(state.textEdit.mouseInputsEnabled
                ? translateText(state, "canvas.mouse_keys_on", "Mouse Keys: ON")
                : translateText(state, "canvas.mouse_keys_off", "Mouse Keys: OFF")))
        {
            state.textEdit.mouseInputsEnabled = !state.textEdit.mouseInputsEnabled;
        }
        if (ImGui::MenuItem(translateText(state, "canvas.reset_view", "Reset View (100%)")))
        {
            state.camera.x    = 0.0f;
            state.camera.y    = 0.0f;
            state.camera.zoom = 1.0f;
            syncActiveTabCamera(state);
        }
        if (ImGui::MenuItem(translateText(state, "canvas.reset_layout", "Reset Layout")))
            state.resetLayoutRequested = true;

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Text, state.theme.colors.statusSuccess);
        if (ImGui::MenuItem(translateText(state, "canvas.run", "Run (Build & Launch)"), "F5"))
            triggerBuildAndRun(state);
        ImGui::PopStyleColor();
    }

    ImGui::EndPopup();
}

#pragma endregion

#pragma region Canvas Mouse & Keyboard Input

static bool isMouseOverOpenPillOrPopup(const EditorState& state, ImVec2 mousePosition)
{
    if (state.textEdit.editingBlockId == -1)
        return false;

    const FieldPopupState& popup = state.textEdit.fieldPopup;
    if (popup.draggingSelection)
        return true;

    if (mousePosition.x >= popup.popupMin.x && mousePosition.x <= popup.popupMax.x &&
        mousePosition.y >= popup.popupMin.y && mousePosition.y <= popup.popupMax.y)
    {
        return true;
    }

    const Block* editBlock = findBlock(state, state.textEdit.editingBlockId);
    if (!editBlock)
        return false;

    int branchIndex = state.textEdit.editingBranchIndex;
    const std::vector<SDL_FRect>* slotRects = (branchIndex < 0)
        ? &editBlock->slotLocalRects
        : ((branchIndex < int(editBlock->branches.size())) ? &editBlock->branches[branchIndex].slotLocalRects : nullptr);

    if (slotRects && state.textEdit.editingArgumentIndex >= 0 && state.textEdit.editingArgumentIndex < int(slotRects->size()))
    {
        float scale = effectiveZoom(state);
        float originY = (branchIndex < 0)
            ? editBlock->rect.y
            : (editBlock->rect.y + editBlock->branches[branchIndex].localOffsetY -
               editBlock->branches[branchIndex].headerHeight);
        const SDL_FRect& localPill = (*slotRects)[state.textEdit.editingArgumentIndex];
        ImVec2 rowScreen = worldToScreen(editBlock->rect.x, originY, state);
        ImVec2 pillMin(rowScreen.x + localPill.x * scale, rowScreen.y + localPill.y * scale);
        ImVec2 pillMax(pillMin.x + localPill.w * scale, pillMin.y + localPill.h * scale);

        if (mousePosition.x >= pillMin.x && mousePosition.x <= pillMax.x &&
            mousePosition.y >= pillMin.y && mousePosition.y <= pillMax.y)
        {
            return true;
        }
    }

    return false;
}

static void resolvePendingCollapseNow(EditorState& state)
{
    if (state.interaction.pendingCollapseSelectBlockId != -1)
    {
        selectSingleBlock(state, state.interaction.pendingCollapseSelectBlockId);
        state.interaction.pendingCollapseSelectBlockId = -1;
    }
}

static void handleCanvasInteractions(EditorState& state)
{
    ImGuiIO& io        = ImGui::GetIO();
    ImVec2 mousePos    = io.MousePos;
    ImVec2 worldMouse  = screenToWorld(mousePos, state);
    bool canvasFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    // Finish debounced camera history entry once pan/zoom settles
    if (state.camera.pendingNavCommit && !state.camera.panning && (ImGui::GetTime() - state.camera.lastMoveTime > 0.35))
        state.camera.pendingNavCommit = false;

    // Cancel pending Math/Logic brace or function placement on Escape
    if (state.interaction.mathPlaceMode != 0 && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        state.interaction.mathPlaceMode    = 0;
        state.interaction.mathPlaceBlockId = -1;
        state.interaction.mathPlaceFunc.clear();
    }

    if (state.interaction.pendingCollapseSelectBlockId != -1 &&
        state.interaction.draggedBlockId == -1 &&
        state.interaction.pendingDragBlockId == -1 &&
        (ImGui::GetTime() - state.interaction.pendingCollapseStartTime >= double(io.MouseDoubleClickTime)))
    {
        resolvePendingCollapseNow(state);
    }

    bool mouseInsideCanvas =
        mousePos.x >= state.interaction.canvasOrigin.x &&
        mousePos.x <= state.interaction.canvasOrigin.x + state.interaction.canvasSize.x &&
        mousePos.y >= state.interaction.canvasOrigin.y &&
        mousePos.y <= state.interaction.canvasOrigin.y + state.interaction.canvasSize.y;
    bool canvasHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && mouseInsideCanvas;

    state.interaction.hoveredBlockId = -1;
    if (canvasHovered && state.interaction.draggedBlockId == -1 && !state.interaction.boxSelectActive)
        state.interaction.hoveredBlockId = findTopBlockAt(state, worldMouse);

    if (canvasHovered && std::abs(io.MouseWheel) > 0.001f)
    {
        if (!state.camera.pendingNavCommit)
        {
            pushCameraNavSnapshot(state);
            state.camera.pendingNavCommit = true;
        }
        state.camera.lastMoveTime = ImGui::GetTime();

        ImVec2 worldBefore = screenToWorld(mousePos, state);
        float zoomStep     = (state.camera.zoom <= 0.45f) ? 0.05f : 0.1f;
        state.camera.zoom  = std::clamp(state.camera.zoom + io.MouseWheel * zoomStep, 0.15f, 2.5f);
        float scale        = effectiveZoom(state);
        state.camera.x     = worldBefore.x - (mousePos.x - state.interaction.canvasOrigin.x) / scale;
        state.camera.y     = worldBefore.y - (mousePos.y - state.interaction.canvasOrigin.y) / scale;
    }

    bool startPan = isHotkeyMouseClicked(state, HotkeyAction::PanCamera) ||
                    (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsKeyDown(ImGuiKey_Space));
    if (canvasHovered && startPan)
    {
        stopEditingArgument(state);
        if (!state.camera.pendingNavCommit)
        {
            pushCameraNavSnapshot(state);
            state.camera.pendingNavCommit = true;
        }
        state.camera.lastMoveTime = ImGui::GetTime();
        state.camera.panning      = true;
    }
    if (state.camera.panning)
    {
        float scale = effectiveZoom(state);
        state.camera.x -= io.MouseDelta.x / scale;
        state.camera.y -= io.MouseDelta.y / scale;
        state.camera.lastMoveTime = ImGui::GetTime();
        if (!isHotkeyMouseDown(state, HotkeyAction::PanCamera) && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
            state.camera.panning = false;
    }

    // Spawn and begin dragging a template dragged from the left sidebar
    if (state.interaction.pendingTemplateIndex != -1 && state.interaction.draggedBlockId == -1)
    {
        float distance = std::hypot(mousePos.x - state.interaction.pressMousePosition.x,
                                    mousePos.y - state.interaction.pressMousePosition.y);
        if (distance >= 5.0f && state.interaction.pendingTemplateIndex < int(state.blockTemplates.size()))
        {
            const BlockTemplate& blockTemplate = state.blockTemplates[state.interaction.pendingTemplateIndex];
            state.interaction.pendingTemplateIndex = -1;

            float halfHeight = getBlockHeaderHeight(blockTemplate.kind) * 0.5f;
            beginDragUndoTracking(state);
            int newId = spawnBlock(state, blockTemplate, worldMouse.x - 60.0f, worldMouse.y - halfHeight);
            if (Block* newBlock = findBlock(state, newId))
                measureBlockParts(state, *newBlock, state.blockFont);
            layoutAllBlocks(state);
            bringStackToFront(state, newId);
            selectSingleBlock(state, newId);

            state.interaction.grabOffset         = { 60.0f, halfHeight };
            state.interaction.draggedRoots       = { { newId, state.interaction.grabOffset } };
            state.interaction.draggedBlockId     = newId;
            state.interaction.draggedSnapBlockId = newId;
            state.interaction.hoveredBlockId     = newId;
        }
    }

    // Spawn and begin dragging a dynamic symbol from "My Variables & Functions"
    if (state.interaction.pendingSymbolIndex != -1 && state.interaction.draggedBlockId == -1)
    {
        float distance = std::hypot(mousePos.x - state.interaction.pressMousePosition.x,
                                    mousePos.y - state.interaction.pressMousePosition.y);
        if (distance >= 5.0f && state.interaction.pendingSymbolIndex < int(state.interaction.dynamicSymbols.size()))
        {
            const DynamicSymbolItem& symbol = state.interaction.dynamicSymbols[state.interaction.pendingSymbolIndex];
            state.interaction.pendingSymbolIndex = -1;

            float halfHeight = getBlockHeaderHeight(symbol.kind) * 0.5f;
            beginDragUndoTracking(state);
            int newId = spawnDynamicSymbolBlock(state, symbol, worldMouse.x - 36.0f, worldMouse.y - halfHeight);
            if (Block* newBlock = findBlock(state, newId))
                measureBlockParts(state, *newBlock, state.blockFont);
            layoutAllBlocks(state);
            bringStackToFront(state, newId);
            selectSingleBlock(state, newId);

            state.interaction.grabOffset         = { 36.0f, halfHeight };
            state.interaction.draggedRoots       = { { newId, state.interaction.grabOffset } };
            state.interaction.draggedBlockId     = newId;
            state.interaction.draggedSnapBlockId = newId;
            state.interaction.hoveredBlockId     = newId;
        }
    }

    bool clickingOpenPopupOrPill = isMouseOverOpenPillOrPopup(state, mousePos);
    if (canvasHovered && !state.camera.panning && !clickingOpenPopupOrPill && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        ImGui::SetWindowFocus();
        stopEditingArgument(state);
        state.interaction.pendingClickSyncBlockId = -1;

        int topBlockId = findTopBlockAt(state, worldMouse);

        // Hit-test mutator / fold / inline / Math / Logic / Embed buttons inside their owning block
        for (int index = int(state.interaction.mutatorHitRects.size()) - 1; index >= 0; index--)
        {
            const MutatorHitRect& hitRect = state.interaction.mutatorHitRects[index];
            if (mousePos.x >= hitRect.screenRect.x && mousePos.x <= hitRect.screenRect.x + hitRect.screenRect.w &&
                mousePos.y >= hitRect.screenRect.y && mousePos.y <= hitRect.screenRect.y + hitRect.screenRect.h)
            {
                if (topBlockId != hitRect.blockId)
                    continue;

                switch (hitRect.action)
                {
                case MutatorAction::AddElseIf:          addContainerBranch(state, hitRect.blockId, BranchKind::ElseIf); break;
                case MutatorAction::AddElse:            addContainerBranch(state, hitRect.blockId, BranchKind::Else); break;
                case MutatorAction::AddCase:            addContainerBranch(state, hitRect.blockId, BranchKind::Case); break;
                case MutatorAction::AddDefault:         addContainerBranch(state, hitRect.blockId, BranchKind::Default); break;
                case MutatorAction::MoveBranchUp:       moveContainerBranch(state, hitRect.blockId, hitRect.branchIndex, -1); break;
                case MutatorAction::MoveBranchDown:     moveContainerBranch(state, hitRect.blockId, hitRect.branchIndex, 1); break;
                case MutatorAction::RemoveBranch:       removeContainerBranch(state, hitRect.blockId, hitRect.branchIndex); break;
                case MutatorAction::ToggleFold:         toggleContainerFold(state, hitRect.blockId); break;
                case MutatorAction::ToggleInline:       toggleBranchInline(state, hitRect.blockId, hitRect.branchIndex); break;
                case MutatorAction::ToggleEmbedAsset:   toggleBlockEmbedAsset(state, hitRect.blockId); break;
                case MutatorAction::MathAddTerm:        mathAddTerm(state, hitRect.blockId); break;
                case MutatorAction::MathRemoveTerm:     mathRemoveTerm(state, hitRect.blockId); break;
                case MutatorAction::MathToggleParens:   mathToggleParens(state, hitRect.blockId); break;
                case MutatorAction::MathOpenFuncMenu:
                    state.interaction.mathFuncMenuBlockId = hitRect.blockId;
                    ImGui::OpenPopup("##MathFuncMenu");
                    break;
                case MutatorAction::MathPlaceOpen:
                    state.interaction.mathPlaceBlockId = hitRect.blockId;
                    state.interaction.mathPlaceMode    = (state.interaction.mathPlaceMode == 1) ? 0 : 1;
                    break;
                case MutatorAction::MathPlaceClose:
                    state.interaction.mathPlaceBlockId = hitRect.blockId;
                    state.interaction.mathPlaceMode    = (state.interaction.mathPlaceMode == 2) ? 0 : 2;
                    break;
                case MutatorAction::MathPlaceAt:
                    mathInsertParenAt(state, hitRect.blockId, hitRect.branchIndex, state.interaction.mathPlaceMode == 1);
                    state.interaction.mathPlaceBlockId = -1;
                    state.interaction.mathPlaceMode    = 0;
                    break;
                case MutatorAction::MathWrapOperand:
                    mathWrapOperandWithFunc(state, hitRect.blockId, hitRect.branchIndex, state.interaction.mathPlaceFunc);
                    state.interaction.mathPlaceBlockId = -1;
                    state.interaction.mathPlaceMode    = 0;
                    state.interaction.mathPlaceFunc.clear();
                    break;
                case MutatorAction::LogicAddAnd:        logicAddTerm(state, hitRect.blockId, "&&"); break;
                case MutatorAction::LogicAddOr:         logicAddTerm(state, hitRect.blockId, "||"); break;
                case MutatorAction::LogicRemoveTerm:    logicRemoveTerm(state, hitRect.blockId); break;
                case MutatorAction::LogicToggleNot:     logicToggleNot(state, hitRect.blockId); break;
                case MutatorAction::LogicToggleParens:  logicToggleParens(state, hitRect.blockId); break;
                case MutatorAction::LogicToggleCompare: logicToggleCompare(state, hitRect.blockId); break;
                case MutatorAction::InsertLogicBlock:   insertLogicIntoCondition(state, hitRect.blockId); break;
                }
                return;
            }
        }

        if (Block* hitBlock = findBlock(state, topBlockId))
        {
            if (io.KeyAlt && !hitBlock->docUrl.empty())
            {
                state.interaction.pendingCollapseSelectBlockId = -1;
                SDL_OpenURL(hitBlock->docUrl.c_str());
            }
            else
            {
                bool clickedPill = false;
                SDL_FPoint localClick = { worldMouse.x - hitBlock->rect.x, worldMouse.y - hitBlock->rect.y };
                for (int slotIndex = 0; slotIndex < int(hitBlock->slotLocalRects.size()); slotIndex++)
                {
                    if (slotIndex < int(hitBlock->slots.size()) && hitBlock->slots[slotIndex].reporterBlockId != -1)
                        continue;
                    if (SDL_PointInRectFloat(&localClick, &hitBlock->slotLocalRects[slotIndex]))
                    {
                        if (slotIndex < int(hitBlock->slots.size()) &&
                            (hitBlock->slots[slotIndex].expectedTypeName == "__MATH_OPEN__" ||
                             hitBlock->slots[slotIndex].expectedTypeName == "__MATH_CLOSE__" ||
                             hitBlock->slots[slotIndex].expectedTypeName == "__MATH_FN__" ||
                             hitBlock->slots[slotIndex].expectedTypeName == "__MATH_COMMA__"))
                        {
                            if (io.MouseClickedCount[0] >= 2)
                            {
                                mathRemoveTokenAt(state, topBlockId, slotIndex);
                                clickedPill = true;
                            }
                            break; // Single-click selects/drags block normally without deleting braces!
                        }
                        state.interaction.pendingCollapseSelectBlockId = -1;
                        openBlockPillForEdit(state, topBlockId, slotIndex, -1);
                        clickedPill = true;
                        break;
                    }
                }

                if (!clickedPill && hitBlock->kind == BlockKind::Container)
                {
                    int firstBarIndex = (hitBlock->mutatorKind == "switch") ? 0 : 1;
                    for (int branchIndex = firstBarIndex; branchIndex < int(hitBlock->branches.size()) && !clickedPill; branchIndex++)
                    {
                        const BlockBranch& branch = hitBlock->branches[branchIndex];
                        float barY = hitBlock->rect.y + branch.localOffsetY - branch.headerHeight;
                        SDL_FPoint branchLocal = { worldMouse.x - hitBlock->rect.x, worldMouse.y - barY };
                        for (int slotIndex = 0; slotIndex < int(branch.slotLocalRects.size()); slotIndex++)
                        {
                            if (slotIndex < int(branch.slots.size()) && branch.slots[slotIndex].reporterBlockId != -1)
                                continue;
                            if (SDL_PointInRectFloat(&branchLocal, &branch.slotLocalRects[slotIndex]))
                            {
                                state.interaction.pendingCollapseSelectBlockId = -1;
                                openBlockPillForEdit(state, topBlockId, slotIndex, branchIndex);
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
                        state.interaction.pendingCollapseSelectBlockId = -1;

                    if (io.KeyShift)
                    {
                        state.interaction.pendingCollapseSelectBlockId = -1;
                        if (hitBlock->selected)
                        {
                            state.interaction.pendingDeselectBlockId = topBlockId;
                            state.interaction.lastSelectedBlockId    = topBlockId;
                        }
                        else
                        {
                            hitBlock->selected                       = true;
                            state.interaction.lastSelectedBlockId    = topBlockId;
                            state.interaction.pendingDeselectBlockId = -1;
                            state.interaction.selectionDirty         = true;
                        }
                    }
                    else
                    {
                        state.interaction.pendingDeselectBlockId = -1;
                        if (hitBlock->selected && countSelectedBlocks(state) > 1)
                        {
                            if (!isDoubleClick)
                                state.interaction.pendingCollapseSelectBlockId = topBlockId;
                            state.interaction.lastSelectedBlockId = topBlockId;
                        }
                        else if (!hitBlock->selected)
                        {
                            state.interaction.pendingCollapseSelectBlockId = -1;
                            selectSingleBlock(state, topBlockId);
                        }
                        else
                        {
                            state.interaction.lastSelectedBlockId = topBlockId;
                        }
                    }

                    state.interaction.grabOffset              = { worldMouse.x - hitBlock->rect.x, worldMouse.y - hitBlock->rect.y };
                    state.interaction.pendingDragBlockId      = topBlockId;
                    state.interaction.pendingDragSingleOnly   = isDoubleClick;
                    state.interaction.pressMousePosition      = mousePos;
                    state.interaction.pendingClickSyncBlockId = topBlockId;
                }
            }
        }
        else
        {
            state.interaction.mathPlaceMode                = 0;
            state.interaction.mathPlaceBlockId             = -1;
            state.interaction.pendingCollapseSelectBlockId = -1;
            state.interaction.pendingDeselectBlockId       = -1;

            if (isHotkeyMouseClicked(state, HotkeyAction::BoxSelect))
            {
                state.interaction.boxSelectActive     = true;
                state.interaction.boxSelectAdditive   = io.KeyShift;
                state.interaction.boxSelectStartWorld = worldMouse;
                state.interaction.boxSelectEndWorld   = worldMouse;
                state.interaction.boxSelectBaseIds.clear();

                if (io.KeyShift)
                {
                    for (int id : state.zOrder)
                    {
                        if (const Block* block = findBlock(state, id); block && block->selected)
                            state.interaction.boxSelectBaseIds.push_back(id);
                    }
                }
                else
                {
                    clearSelection(state);
                }
            }
            else
            {
                clearSelection(state);
            }
        }
    }

    // Start box-select when rebound to a non-left mouse button
    if (canvasHovered && !state.camera.panning && !state.interaction.boxSelectActive &&
        state.keybinds.bindings[int(HotkeyAction::BoxSelect)].isMouse &&
        state.keybinds.bindings[int(HotkeyAction::BoxSelect)].mouseButton != ImGuiMouseButton_Left &&
        isHotkeyMouseClicked(state, HotkeyAction::BoxSelect) &&
        findTopBlockAt(state, worldMouse) == -1)
    {
        state.interaction.boxSelectActive     = true;
        state.interaction.boxSelectAdditive   = io.KeyShift;
        state.interaction.boxSelectStartWorld = worldMouse;
        state.interaction.boxSelectEndWorld   = worldMouse;
        state.interaction.boxSelectBaseIds.clear();
        clearSelection(state);
    }

    if (state.interaction.boxSelectActive)
    {
        if (isHotkeyMouseDown(state, HotkeyAction::BoxSelect))
        {
            state.interaction.boxSelectEndWorld = worldMouse;
            float x0 = std::min(state.interaction.boxSelectStartWorld.x, state.interaction.boxSelectEndWorld.x);
            float y0 = std::min(state.interaction.boxSelectStartWorld.y, state.interaction.boxSelectEndWorld.y);
            float x1 = std::max(state.interaction.boxSelectStartWorld.x, state.interaction.boxSelectEndWorld.x);
            float y1 = std::max(state.interaction.boxSelectStartWorld.y, state.interaction.boxSelectEndWorld.y);
            SDL_FRect worldBox = { x0, y0, std::max(1.0f, x1 - x0), std::max(1.0f, y1 - y0) };
            selectBlocksInBox(state, worldBox, state.interaction.boxSelectAdditive ? &state.interaction.boxSelectBaseIds : nullptr);
        }
        else
        {
            state.interaction.boxSelectActive = false;
            state.interaction.boxSelectBaseIds.clear();
        }
    }

    if (canvasHovered && !state.camera.panning && state.interaction.draggedBlockId == -1 &&
        !state.interaction.boxSelectActive && isHotkeyMouseClicked(state, HotkeyAction::ContextMenu))
    {
        ImGui::SetWindowFocus();
        stopEditingArgument(state);
        state.interaction.pendingCollapseSelectBlockId = -1;

        int hitId = findTopBlockAt(state, worldMouse);
        if (Block* hitBlock = findBlock(state, hitId))
        {
            if (!hitBlock->selected)
                selectSingleBlock(state, hitId);
            else
                state.interaction.lastSelectedBlockId = hitId;

            state.interaction.contextBlockId   = hitId;
            state.codePane.syncScrollToBlockId = hitId;
        }
        else
        {
            state.interaction.contextBlockId = -1;
        }

        state.interaction.contextWorldPosition = worldMouse;
        ImGui::OpenPopup("##CanvasContextMenu");
    }

    if (state.interaction.pendingDragBlockId != -1 && state.interaction.draggedBlockId == -1)
    {
        float distance = std::hypot(mousePos.x - state.interaction.pressMousePosition.x,
                                    mousePos.y - state.interaction.pressMousePosition.y);
        if (distance >= 5.0f)
        {
            int pendingId   = state.interaction.pendingDragBlockId;
            bool singleOnly = state.interaction.pendingDragSingleOnly;
            state.interaction.pendingDragBlockId           = -1;
            state.interaction.pendingDragSingleOnly        = false;
            state.interaction.pendingDeselectBlockId       = -1;
            state.interaction.pendingCollapseSelectBlockId = -1;
            state.interaction.pendingClickSyncBlockId      = -1;

            if (Block* pending = findBlock(state, pendingId))
            {
                ImVec2 startWorld(pending->rect.x + state.interaction.grabOffset.x,
                                  pending->rect.y + state.interaction.grabOffset.y);
                beginDragUndoTracking(state);
                beginDraggingSelection(state, pendingId, startWorld, singleOnly);
            }
        }
    }

    state.interaction.draggingOverDeleteZone = false;
    if (state.interaction.draggedBlockId != -1 && !state.interaction.draggedRoots.empty())
    {
        state.interaction.draggingOverDeleteZone =
            (mousePos.x >= state.interaction.templatePaneRect.x &&
             mousePos.x <= state.interaction.templatePaneRect.z &&
             mousePos.y >= state.interaction.templatePaneRect.y &&
             mousePos.y <= state.interaction.templatePaneRect.w);

        // Smooth edge auto-pan while dragging blocks (skip over sidebar delete zone & tab bar)
        if (!state.interaction.draggingOverDeleteZone &&
            state.interaction.canvasSize.x > 60.0f &&
            state.interaction.canvasSize.y > 60.0f)
        {
            float dpiScale = ImGui::GetStyle().FontScaleDpi;
            float edgeZone = 48.0f * dpiScale;
            float left     = state.interaction.canvasOrigin.x;
            float top      = state.interaction.canvasOrigin.y;
            float right    = left + state.interaction.canvasSize.x;
            float bottom   = top + state.interaction.canvasSize.y;

            float panDirX = 0.0f;
            float panDirY = 0.0f;
            if (mousePos.x >= left && mousePos.x < left + edgeZone)
                panDirX = -std::clamp((left + edgeZone - mousePos.x) / edgeZone, 0.0f, 1.0f);
            else if (mousePos.x > right - edgeZone && mousePos.x <= right + 24.0f * dpiScale)
                panDirX = std::clamp((mousePos.x - (right - edgeZone)) / edgeZone, 0.0f, 1.0f);

            if (mousePos.y >= top && mousePos.y < top + edgeZone)
                panDirY = -std::clamp((top + edgeZone - mousePos.y) / edgeZone, 0.0f, 1.0f);
            else if (mousePos.y > bottom - edgeZone && mousePos.y <= bottom + 24.0f * dpiScale)
                panDirY = std::clamp((mousePos.y - (bottom - edgeZone)) / edgeZone, 0.0f, 1.0f);

            if (std::abs(panDirX) > 0.001f || std::abs(panDirY) > 0.001f)
            {
                float maxSpeed = 620.0f * dpiScale;
                float scale    = std::max(0.01f, effectiveZoom(state));
                float dt       = std::clamp(io.DeltaTime, 0.0f, 0.05f);
                state.camera.x += (panDirX * maxSpeed * dt) / scale;
                state.camera.y += (panDirY * maxSpeed * dt) / scale;
                syncActiveTabCamera(state);
                worldMouse = screenToWorld(mousePos, state);
            }
        }

        for (const DraggedStackRoot& draggedRoot : state.interaction.draggedRoots)
        {
            if (Block* root = findBlock(state, draggedRoot.rootId))
            {
                root->rect.x = worldMouse.x - draggedRoot.grabOffset.x;
                root->rect.y = worldMouse.y - draggedRoot.grabOffset.y;
            }
        }
        layoutAllBlocks(state);
        markProjectDirty(state);
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if (state.interaction.boxSelectActive)
        {
            state.interaction.boxSelectActive = false;
            state.interaction.boxSelectBaseIds.clear();
        }

        if (state.interaction.draggedBlockId == -1)
        {
            if (state.interaction.pendingDeselectBlockId != -1)
            {
                if (Block* block = findBlock(state, state.interaction.pendingDeselectBlockId))
                {
                    block->selected                  = false;
                    state.interaction.selectionDirty = true;
                }
            }
            else if (state.interaction.pendingCollapseSelectBlockId != -1)
            {
                state.interaction.pendingCollapseStartTime = ImGui::GetTime();
            }
            if (state.interaction.pendingClickSyncBlockId != -1)
                state.codePane.syncScrollToBlockId = state.interaction.pendingClickSyncBlockId;
        }
        else
        {
            int releasedId = state.interaction.draggedBlockId;
            if (state.interaction.draggingOverDeleteZone)
            {
                std::vector<int> rootsToDelete;
                for (const DraggedStackRoot& draggedRoot : state.interaction.draggedRoots)
                    rootsToDelete.push_back(draggedRoot.rootId);
                for (int rootId : rootsToDelete)
                    deleteStackById(state, rootId, false);
                releasedId = -1;
            }
            else if (state.interaction.draggedSnapBlockId != -1)
            {
                int snapId = state.interaction.draggedSnapBlockId;
                const Block* snapSource = findBlock(state, snapId);
                if (snapSource && snapSource->kind == BlockKind::Reporter)
                {
                    SlotSnapTarget slotSnap = findSlotSnapTarget(state, snapId, worldMouse);
                    if (slotSnap.valid)
                        snapDraggedReporterToSlot(state, snapId, slotSnap);
                }
                else
                {
                    SnapTarget stackSnap = findSnapTarget(state, snapId);
                    if (stackSnap.valid)
                        snapDraggedBlock(state);
                }
            }

            commitDragUndoTracking(state);
            state.interaction.draggedBlockId         = -1;
            state.interaction.draggedSnapBlockId     = -1;
            state.interaction.draggedRoots.clear();
            state.interaction.draggingOverDeleteZone = false;
            if (releasedId != -1)
            {
                markBlockAndAncestorsDirty(state, releasedId);
                layoutAllBlocks(state);
            }
        }

        state.interaction.pendingClickSyncBlockId = -1;
        state.interaction.pendingDragBlockId      = -1;
        state.interaction.pendingDragSingleOnly   = false;
        state.interaction.pendingDeselectBlockId  = -1;
        state.interaction.pendingTemplateIndex    = -1;
        state.interaction.pendingSymbolIndex      = -1;
    }

    if (canvasFocused && !io.WantTextInput && state.textEdit.editingBlockId == -1 &&
        state.interaction.draggedBlockId == -1 && !state.interaction.boxSelectActive)
    {
        bool delSingle = isHotkeyPressed(state, HotkeyAction::DeleteSingle, false);
        bool delStack  = isHotkeyPressed(state, HotkeyAction::DeleteStack, false);
        bool selAll    = isHotkeyPressed(state, HotkeyAction::SelectAll, false);
        bool doCopy    = isHotkeyPressed(state, HotkeyAction::Copy, false);
        bool doCopyStk = isHotkeyPressed(state, HotkeyAction::CopyStack, false);
        bool doPaste   = isHotkeyPressed(state, HotkeyAction::Paste, false);
        bool doDup     = isHotkeyPressed(state, HotkeyAction::Duplicate, false);
        bool doDupStk  = isHotkeyPressed(state, HotkeyAction::DuplicateStack, false);

        if (delSingle || delStack || selAll || doCopy || doCopyStk || doPaste || doDup || doDupStk)
            resolvePendingCollapseNow(state);

        if (delSingle)
            deleteSelectedBlocks(state, false);
        else if (delStack)
            deleteSelectedBlocks(state, true);
        else if (selAll)
            selectAllBlocks(state);
        else if (doCopyStk)
        {
            int sc = countSelectedBlocks(state);
            if (sc == 1 && state.interaction.lastSelectedBlockId != -1) copyBlockStack(state, state.interaction.lastSelectedBlockId);
            else if (sc > 0) copySelectedStacks(state);
        }
        else if (doCopy)
        {
            int sc = countSelectedBlocks(state);
            if (sc == 1 && state.interaction.lastSelectedBlockId != -1) copySingleBlock(state, state.interaction.lastSelectedBlockId);
            else if (sc > 0) copySelectedBlocks(state);
        }
        else if (doPaste && !state.interaction.clipboard.empty())
        {
            ImVec2 pastePos = mouseInsideCanvas
                ? worldMouse
                : screenToWorld({ state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
                                  state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f }, state);
            pasteClipboard(state, pastePos);
        }
        else if (doDupStk)
        {
            ImVec2 dupPos = mouseInsideCanvas
                ? worldMouse
                : screenToWorld({ state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
                                  state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f }, state);
            int sc = countSelectedBlocks(state);
            if (sc == 1 && state.interaction.lastSelectedBlockId != -1) duplicateBlockStack(state, state.interaction.lastSelectedBlockId, &dupPos);
            else if (sc > 0) duplicateSelectedStacks(state, &dupPos);
        }
        else if (doDup)
        {
            ImVec2 dupPos = mouseInsideCanvas
                ? worldMouse
                : screenToWorld({ state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
                                  state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f }, state);
            int sc = countSelectedBlocks(state);
            if (sc == 1 && state.interaction.lastSelectedBlockId != -1) duplicateSingleBlock(state, state.interaction.lastSelectedBlockId, &dupPos);
            else if (sc > 0) duplicateSelectedBlocks(state, &dupPos);
        }
    }
}

#pragma endregion

#pragma region Script Tab Bar

static void drawScriptTabBar(EditorState& state)
{
    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale    = ImGui::GetStyle().FontScaleDpi;
    float tabBarH     = ImGui::GetFrameHeight() + 6.0f * dpiScale;
    bool activeTabChangedExternally = (state.activeTabId != state.tabBar.previousActiveTabId);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, themeColors.panelHeaderBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f * dpiScale, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);

    ImGui::BeginChild("##ScriptTabBar", ImVec2(0.0f, tabBarH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
    {
        float wheel = ImGui::GetIO().MouseWheel;
        if (std::abs(wheel) > 0.001f)
        {
            ImGui::SetScrollX(std::clamp(ImGui::GetScrollX() - wheel * 40.0f * dpiScale, 0.0f, ImGui::GetScrollMaxX()));
            ImGui::GetIO().MouseWheel = 0.0f;
        }
    }

    int  switchToTabId       = -1;
    int  startRenameTabId    = -1;
    int  closeTabId          = -1;
    int  commitRenameId      = -1;
    bool cancelRename        = false;
    bool createNewTab        = false;
    bool openTabContextPopup = false;
    int  hoveredOtherTabId   = -1;
    int  dragSwitchTabId     = -1;

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    state.tutorial.highlightTabRect = {};

    for (std::size_t index = 0; index < state.tabs.size(); index++)
    {
        const ScriptTab& tab = state.tabs[index];
        bool isActive = (tab.id == state.activeTabId);
        if (index > 0)
            ImGui::SameLine();

        ImGui::PushID(tab.id);
        if (state.renamingTabId == tab.id)
        {
            bool justStarted = state.tabBar.renameJustStarted;
            state.tabBar.renameJustStarted = false;

            float textWidth = state.uiFont
                ? state.uiFont->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, state.tabRenameBuffer.c_str()).x
                : ImGui::CalcTextSize(state.tabRenameBuffer.c_str()).x;
            float slotWidth = std::clamp(textWidth + 30.0f * dpiScale, 84.0f * dpiScale, 210.0f * dpiScale);

            ImVec2 slotMin = ImGui::GetCursorScreenPos();
            ImVec2 slotMax(slotMin.x + slotWidth, slotMin.y + tabBarH);
            ImGui::Dummy(ImVec2(slotWidth, tabBarH));

            drawList->AddRectFilled(slotMin, slotMax, vec4ToU32(themeColors.tabSelected));
            drawList->AddLine(ImVec2(slotMax.x - 0.5f, slotMin.y), ImVec2(slotMax.x - 0.5f, slotMax.y), vec4ToU32(themeColors.border), 1.0f);

            float insetX = 4.0f * dpiScale;
            float insetY = 3.0f * dpiScale;
            ImVec2 editMin(slotMin.x + insetX, slotMin.y + insetY);
            ImVec2 editSize(std::max(40.0f * dpiScale, slotWidth - insetX * 2.0f), tabBarH - insetY * 2.0f);
            ImVec2 editMax(editMin.x + editSize.x, editMin.y + editSize.y);

            if (justStarted)
            {
                state.textEdit.activeTarget                    = ActiveTextTarget::TabRename;
                state.textEdit.editingJustStarted              = true;
                state.textEdit.fieldPopup                      = FieldPopupState{};
                state.textEdit.fieldPopup.justOpened           = true;
                state.textEdit.fieldPopup.anchorMin            = editMin;
                state.textEdit.fieldPopup.anchorMax            = editMax;
                state.textEdit.fieldPopup.pillClickedThisFrame = true;
                state.textEdit.fieldPopup.selectionAnchor      = 0;
                state.textEdit.fieldPopup.cursorPosition       = int(state.tabRenameBuffer.size());
                state.textEdit.fieldPopup.lastEditTime         = ImGui::GetTime();
                ensurePillTextInputActive();
            }
            else if (state.textEdit.activeTarget == ActiveTextTarget::TabRename)
            {
                state.textEdit.fieldPopup.anchorMin = editMin;
                state.textEdit.fieldPopup.anchorMax = editMax;

                if (state.textEdit.editingJustStarted)
                {
                    state.textEdit.editingJustStarted = false;
                    ensurePillTextInputActive();
                }
                else
                {
                    bool keyboardEdited = false;
                    bool closeRequested = false;
                    int tabDirection    = 0;
                    handleActivePillKeyboardInput(
                        state.textEdit.fieldPopup, state.tabRenameBuffer, state.textEdit.maxTextUndoSteps,
                        keyboardEdited, closeRequested, tabDirection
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
                commitRenameId = tab.id;
            }

            ReadoutStyle tabEditStyle;
            tabEditStyle.font              = state.uiFont;
            tabEditStyle.fontSize          = ImGui::GetFontSize();
            tabEditStyle.paddingX          = 6.0f * dpiScale;
            tabEditStyle.rounding          = 3.0f * dpiScale;
            tabEditStyle.backgroundColor   = vec4ToU32(themeColors.pillEditingBg);
            tabEditStyle.borderColor       = vec4ToU32(themeColors.accent);
            tabEditStyle.activeBorderColor = vec4ToU32(themeColors.accent);
            tabEditStyle.textColor         = vec4ToU32(themeColors.panelHeaderText);
            tabEditStyle.selectionColor    = vec4ToU32(themeColors.pillSelectionBg);
            tabEditStyle.caretColor        = vec4ToU32(themeColors.pillCaret);
            tabEditStyle.centerWhenFits    = true;
            tabEditStyle.showCaret         = (state.textEdit.activeTarget == ActiveTextTarget::TabRename);

            ImGui::SetCursorScreenPos(editMin);
            bool editHovered = false;
            bool editActive  = false;
            drawInteractiveReadout(
                state.textEdit.fieldPopup, "##TabRenameReadout", editSize, state.tabRenameBuffer,
                state.textEdit.fieldPopup.readoutScrollX, tabEditStyle, editHovered, editActive, true
            );
            state.textEdit.fieldPopup.pillHovered = editHovered || editActive;

            ImGui::SetCursorScreenPos(slotMin);
            ImGui::Dummy(ImVec2(slotWidth, tabBarH));
        }
        else
        {
            ImGui::PushStyleColor(ImGuiCol_Button, isActive ? themeColors.tabSelected : themeColors.tabBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.tabHovered);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, themeColors.tabSelected);
            ImGui::PushStyleColor(ImGuiCol_Text, isActive ? themeColors.panelHeaderText : themeColors.textDisabled);

            std::string buttonLabel = tab.name + "###TabBtn_" + std::to_string(tab.id);
            if (ImGui::Button(buttonLabel.c_str(), ImVec2(0.0f, tabBarH)) && state.interaction.draggedBlockId == -1)
                switchToTabId = tab.id;
            ImGui::PopStyleColor(4);

            ImVec2 rectMin = ImGui::GetItemRectMin();
            ImVec2 rectMax = ImGui::GetItemRectMax();

            if (state.tutorial.active && tab.id == state.tutorial.highlightTabId)
                state.tutorial.highlightTabRect = ImVec4(rectMin.x, rectMin.y, rectMax.x, rectMax.y);

            drawList->AddLine(ImVec2(rectMax.x - 0.5f, rectMin.y), ImVec2(rectMax.x - 0.5f, rectMax.y), vec4ToU32(themeColors.border), 1.0f);

            if (isActive)
            {
                drawList->AddLine(ImVec2(rectMin.x, rectMax.y - 1.5f * dpiScale),
                                  ImVec2(rectMax.x, rectMax.y - 1.5f * dpiScale),
                                  vec4ToU32(themeColors.accent), 2.0f * dpiScale);
                if (activeTabChangedExternally)
                    ImGui::SetScrollHereX(0.5f);
            }

            if (state.interaction.draggedBlockId != -1 && !isActive &&
                ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
            {
                hoveredOtherTabId = tab.id;
                drawList->AddRect(rectMin, rectMax, vec4ToU32(themeColors.accent), 0.0f, 0, 1.5f * dpiScale);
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
                    state.tabBar.contextTabId = tab.id;
                    openTabContextPopup       = true;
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

    if (state.interaction.draggedBlockId != -1 && hoveredOtherTabId != -1)
    {
        if (state.tabBar.dragHoverTabId != hoveredOtherTabId)
        {
            state.tabBar.dragHoverTabId     = hoveredOtherTabId;
            state.tabBar.dragHoverStartTime = ImGui::GetTime();
        }
        else if (ImGui::GetTime() - state.tabBar.dragHoverStartTime >= 0.20)
        {
            dragSwitchTabId             = hoveredOtherTabId;
            state.tabBar.dragHoverTabId = -1;
        }
    }
    else
    {
        state.tabBar.dragHoverTabId = -1;
    }

    if (dragSwitchTabId != -1)
    {
        if (const ScriptTab* targetTab = findTabById(state, dragSwitchTabId))
        {
            float targetScale = targetTab->zoom * dpiScale;
            ImVec2 mousePos   = ImGui::GetIO().MousePos;
            ImVec2 worldInTarget(
                (mousePos.x - state.interaction.canvasOrigin.x) / targetScale + targetTab->cameraX,
                (mousePos.y - state.interaction.canvasOrigin.y) / targetScale + targetTab->cameraY
            );
            transferDraggedStacksToTab(state, dragSwitchTabId, worldInTarget);
        }
    }

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, themeColors.tabBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.tabHovered);
    if (ImGui::Button("+##AddScriptTab", ImVec2(tabBarH, tabBarH)))
        createNewTab = true;
    ImGui::PopStyleColor(2);
    {
        ImVec2 rectMin = ImGui::GetItemRectMin();
        ImVec2 rectMax = ImGui::GetItemRectMax();
        drawList->AddLine(ImVec2(rectMax.x - 0.5f, rectMin.y), ImVec2(rectMax.x - 0.5f, rectMax.y), vec4ToU32(themeColors.border), 1.0f);
    }

    if (ImGui::IsItemHovered())
    {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * dpiScale, 7.0f * dpiScale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 5.0f * dpiScale));
        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(translateText(state, "tab.new_tip", "New Script Tab"));
            ImGui::EndTooltip();
        }
        ImGui::PopStyleVar(4);
    }

    if (commitRenameId != -1)
    {
        renameScriptTab(state, commitRenameId, state.tabRenameBuffer);
        state.renamingTabId = -1;
        if (state.textEdit.activeTarget == ActiveTextTarget::TabRename)
            stopEditingArgument(state);
    }
    else if (cancelRename)
    {
        state.renamingTabId = -1;
        if (state.textEdit.activeTarget == ActiveTextTarget::TabRename)
            stopEditingArgument(state);
    }

    if (switchToTabId != -1 && switchToTabId != state.activeTabId)
    {
        stopEditingArgument(state);
        switchActiveTab(state, switchToTabId);
    }

    if (startRenameTabId != -1)
    {
        if (const ScriptTab* tab = findTabById(state, startRenameTabId))
        {
            stopEditingArgument(state);
            state.renamingTabId            = startRenameTabId;
            state.tabRenameBuffer          = tab->name;
            state.tabBar.renameJustStarted = true;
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

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * dpiScale, 8.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f * dpiScale, 6.0f * dpiScale));
    if (ImGui::BeginPopup("##TabContextMenu"))
    {
        int tabIndex = -1;
        for (int index = 0; index < int(state.tabs.size()); index++)
        {
            if (state.tabs[index].id == state.tabBar.contextTabId)
            {
                tabIndex = index;
                break;
            }
        }

        if (tabIndex != -1)
        {
            const ScriptTab& contextTab = state.tabs[tabIndex];
            if (ImGui::MenuItem(translateText(state, "tab.menu_new", "New Tab")))
            {
                stopEditingArgument(state);
                createScriptTab(state);
            }
            if (ImGui::MenuItem(translateText(state, "tab.menu_rename", "Rename"), translateText(state, "tab.hint_dblclick", "Double-Click")))
            {
                stopEditingArgument(state);
                state.renamingTabId            = contextTab.id;
                state.tabRenameBuffer          = contextTab.name;
                state.tabBar.renameJustStarted = true;
            }
            if (ImGui::MenuItem(translateText(state, "tab.menu_duplicate", "Duplicate Tab")))
            {
                stopEditingArgument(state);
                duplicateScriptTab(state, contextTab.id);
            }

            ImGui::Separator();

            if (ImGui::MenuItem(translateText(state, "tab.menu_move_left", "Move Left"), nullptr, false, tabIndex > 0))
                moveScriptTab(state, contextTab.id, -1);
            if (ImGui::MenuItem(translateText(state, "tab.menu_move_right", "Move Right"), nullptr, false, tabIndex + 1 < int(state.tabs.size())))
                moveScriptTab(state, contextTab.id, 1);

            ImGui::Separator();

            ImGui::PushStyleColor(ImGuiCol_Text, themeColors.statusError);
            if (ImGui::MenuItem(translateText(state, "tab.menu_delete", "Delete Tab"), translateText(state, "tab.hint_midclick", "Middle-Click"), false, state.tabs.size() > 1))
            {
                stopEditingArgument(state);
                deleteScriptTab(state, contextTab.id);
            }
            ImGui::PopStyleColor();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);

    ImVec2 barPos  = ImGui::GetWindowPos();
    ImVec2 barSize = ImGui::GetWindowSize();
    state.tutorial.scriptTabBarRect = ImVec4(barPos.x, barPos.y, barPos.x + barSize.x, barPos.y + barSize.y);
    drawList->AddLine(ImVec2(barPos.x, barPos.y + barSize.y - 0.5f),
                      ImVec2(barPos.x + barSize.x, barPos.y + barSize.y - 0.5f),
                      vec4ToU32(themeColors.border), 1.0f);

    state.tabBar.previousActiveTabId = state.activeTabId;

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

    state.interaction.canvasOrigin = ImGui::GetCursorScreenPos();
    state.interaction.canvasSize   = ImGui::GetContentRegionAvail();

    state.tutorial.canvasRect = ImVec4(
        state.interaction.canvasOrigin.x,
        state.interaction.canvasOrigin.y,
        state.interaction.canvasOrigin.x + state.interaction.canvasSize.x,
        state.interaction.canvasOrigin.y + state.interaction.canvasSize.y
    );

    bool anyResized = false;
    for (auto& [id, block] : state.blocks)
    {
        if (block.partsNeedToUpdate)
        {
            measureBlockParts(state, block, state.blockFont);
            anyResized = true;
        }
    }
    if (anyResized)
        layoutAllBlocks(state);

    if (state.interaction.dynamicSymbolsDirty)
        rebuildDynamicSymbolsAndWarnings(state);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 canvasMax(state.interaction.canvasOrigin.x + state.interaction.canvasSize.x,
                     state.interaction.canvasOrigin.y + state.interaction.canvasSize.y);
    drawList->AddRectFilled(state.interaction.canvasOrigin, canvasMax, vec4ToU32(state.theme.colors.canvasBg));

    handleCanvasInteractions(state);

    bool postResized = false;
    for (auto& [id, block] : state.blocks)
    {
        if (block.partsNeedToUpdate)
        {
            measureBlockParts(state, block, state.blockFont);
            postResized = true;
        }
    }

    if (postResized || state.interaction.selectionDirty || state.interaction.boxSelectActive)
    {
        layoutAllBlocks(state);
        state.interaction.selectionDirty = false;
    }

    state.textEdit.fieldPopup.pillHovered = false;

    SnapTarget activeStackSnap{};
    if (state.interaction.canvasSize.x > 1.0f && state.interaction.canvasSize.y > 1.0f)
    {
        ImGui::PushClipRect(state.interaction.canvasOrigin, canvasMax, true);

        drawCanvasDotGrid(drawList, state);

        state.interaction.mutatorHitRects.clear();
        const Block* draggedReporter = nullptr;
        SlotSnapTarget activeSlotSnap{};
        if (state.interaction.draggedBlockId != -1 &&
            state.interaction.draggedSnapBlockId != -1 &&
            !state.interaction.draggingOverDeleteZone)
        {
            draggedReporter = findBlock(state, state.interaction.draggedSnapBlockId);
            if (draggedReporter && draggedReporter->kind == BlockKind::Reporter)
            {
                activeSlotSnap = findSlotSnapTarget(state, state.interaction.draggedSnapBlockId,
                                                    screenToWorld(ImGui::GetIO().MousePos, state));
            }
            else
            {
                if (draggedReporter)
                    activeStackSnap = findSnapTarget(state, state.interaction.draggedSnapBlockId);
                draggedReporter = nullptr;
            }
        }

        float scale = effectiveZoom(state);
        for (int id : state.zOrder)
        {
            if (state.interaction.draggedBlockId != -1 && isBlockBeingDragged(state, id))
                continue;
            if (isBlockHiddenByFoldedAncestor(state, id))
                continue;

            if (Block* block = findBlock(state, id); block && block->tabId == state.activeTabId)
            {
                ImVec2 screenPos   = worldToScreen(block->rect.x, block->rect.y, state);
                float screenWidth  = block->rect.w * scale;
                float screenHeight = block->rect.h * scale;
                float cullPadding  = 140.0f * scale;
                if (screenPos.x + screenWidth < state.interaction.canvasOrigin.x - cullPadding ||
                    screenPos.x > state.interaction.canvasOrigin.x + state.interaction.canvasSize.x + cullPadding ||
                    screenPos.y + screenHeight < state.interaction.canvasOrigin.y - cullPadding ||
                    screenPos.y > state.interaction.canvasOrigin.y + state.interaction.canvasSize.y + cullPadding)
                {
                    continue;
                }

                drawSdfBlockAndOverlay(drawList, state, *block, false, draggedReporter, activeSlotSnap);
            }
        }

        if (activeStackSnap.valid)
            drawGlowingSnapBar(drawList, state, activeStackSnap);

        drawMarqueeSelectionBox(drawList, state);

        // Unified active inline pill editor (supports both header slots -1 and branch slots 0..N-1)
        if (Block* editBlock = findBlock(state, state.textEdit.editingBlockId))
        {
            int branchIndex = state.textEdit.editingBranchIndex;
            const FieldSpec* fieldSpec = (branchIndex < 0)
                ? getBlockFieldSpec(state, *editBlock, state.textEdit.editingArgumentIndex)
                : nullptr;
            FieldSpec fallbackField{ FieldKind::Text, "Value" };
            const FieldSpec& activeField = fieldSpec ? *fieldSpec : fallbackField;

            std::vector<ArgumentSlot>* editSlots = getEditableSlotVector(state, editBlock->id, branchIndex);
            const std::vector<SDL_FRect>* editRects = (branchIndex < 0)
                ? &editBlock->slotLocalRects
                : ((branchIndex < int(editBlock->branches.size())) ? &editBlock->branches[branchIndex].slotLocalRects : nullptr);

            if (editSlots && editRects &&
                state.textEdit.editingArgumentIndex >= 0 &&
                state.textEdit.editingArgumentIndex < int(editSlots->size()) &&
                state.textEdit.editingArgumentIndex < int(editRects->size()))
            {
                ArgumentSlot& activeSlot = (*editSlots)[state.textEdit.editingArgumentIndex];
                bool isBoolDropdown = (activeSlot.expectedType == ValueType::Bool &&
                                       activeSlot.acceptsReporter &&
                                       activeField.kind != FieldKind::Dropdown);
                bool isUnifiedTextPill = ((activeField.kind != FieldKind::Dropdown && !isBoolDropdown) ||
                                          state.textEdit.fieldPopup.forceKeyboard);

                if (isUnifiedTextPill)
                {
                    std::string& value   = activeSlot.literal;
                    bool keyboardEdited  = false;
                    bool closeRequested  = false;
                    int tabDirection     = 0;

                    if (state.textEdit.editingJustStarted)
                    {
                        state.textEdit.editingJustStarted = false;
                        ensurePillTextInputActive();
                    }
                    else
                    {
                        handleActivePillKeyboardInput(
                            state.textEdit.fieldPopup, value, state.textEdit.maxTextUndoSteps,
                            keyboardEdited, closeRequested, tabDirection
                        );
                    }

                    if (keyboardEdited)
                    {
                        activeSlot.shadowLiteral = value;
                        if (branchIndex < 0)
                            editBlock->label = buildBlockCode(getBlockDisplayFormat(state, *editBlock), collectSlotTexts(state, editBlock->slots));
                        measureBlockParts(state, *editBlock, state.blockFont);
                        markBlockAndAncestorsDirty(state, editBlock->id);
                        layoutAllBlocks(state);
                        markCodeNeedToUpdate(state);
                    }

                    float originY = (branchIndex < 0)
                        ? editBlock->rect.y
                        : (editBlock->rect.y + editBlock->branches[branchIndex].localOffsetY -
                           editBlock->branches[branchIndex].headerHeight);
                    const SDL_FRect& localPill = (*editRects)[state.textEdit.editingArgumentIndex];
                    ImVec2 rowScreen = worldToScreen(editBlock->rect.x, originY, state);
                    ImVec2 pillPos(std::round(rowScreen.x + localPill.x * scale), std::round(rowScreen.y + localPill.y * scale));
                    ImVec2 pillSize(std::round(localPill.w * scale), std::round(localPill.h * scale));

                    bool isRoundPill = (activeSlot.expectedType != ValueType::String &&
                                        activeSlot.expectedType != ValueType::Color);
                    const CuteeColors& themeColors = state.theme.colors;
                    ReadoutStyle pillStyle;
                    pillStyle.font              = state.blockFont;
                    pillStyle.fontSize          = std::max(6.0f, 16.0f * scale);
                    pillStyle.paddingX          = 7.0f * scale;
                    pillStyle.rounding          = isRoundPill ? (pillSize.y * 0.5f) : (4.0f * scale);
                    pillStyle.backgroundColor   = vec4ToU32(themeColors.pillEditingBg);
                    pillStyle.borderColor       = vec4ToU32(themeColors.accent);
                    pillStyle.activeBorderColor = vec4ToU32(themeColors.accent);
                    pillStyle.textColor         = vec4ToU32(themeColors.pillText);
                    pillStyle.selectionColor    = vec4ToU32(themeColors.pillSelectionBg);
                    pillStyle.caretColor        = vec4ToU32(themeColors.pillCaret);
                    pillStyle.boldText          = true;
                    pillStyle.centerWhenFits    = true;

                    ImGui::SetCursorScreenPos(pillPos);
                    ImGui::PushID(editBlock->id);
                    ImGui::PushID(branchIndex);
                    ImGui::PushID(state.textEdit.editingArgumentIndex);

                    bool pillHovered = false;
                    bool pillActive  = false;
                    drawInteractiveReadout(
                        state.textEdit.fieldPopup, "##ActiveCanvasPill", pillSize, value,
                        state.textEdit.fieldPopup.pillScrollX, pillStyle, pillHovered, pillActive,
                        !state.textEdit.fieldPopup.pillClickedThisFrame
                    );
                    state.textEdit.fieldPopup.pillHovered = pillHovered || pillActive;

                    ImGui::PopID();
                    ImGui::PopID();
                    ImGui::PopID();

                    if (tabDirection != 0 && !editSlots->empty())
                    {
                        int count   = int(editSlots->size());
                        int nextArg = -1;
                        for (int step = 1; step < count; step++)
                        {
                            int candidate = (state.textEdit.editingArgumentIndex + tabDirection * step + count * step) % count;
                            if ((*editSlots)[candidate].reporterBlockId == -1)
                            {
                                nextArg = candidate;
                                break;
                            }
                        }
                        if (nextArg != -1)
                            openBlockPillForEdit(state, editBlock->id, nextArg, branchIndex);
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

    // Draw dragged stacks on ForegroundDrawList so they glide smoothly over sidebars
    if (state.interaction.draggedBlockId != -1)
    {
        ImDrawList* foregroundDrawList = ImGui::GetForegroundDrawList();
        for (int id : state.zOrder)
        {
            if (isBlockHiddenByFoldedAncestor(state, id))
                continue;

            if (isBlockBeingDragged(state, id))
            {
                if (Block* block = findBlock(state, id); block && block->tabId == state.activeTabId)
                {
                    bool morphInline = (activeStackSnap.valid && activeStackSnap.inlineRight && id == state.interaction.draggedSnapBlockId);
                    drawSdfBlockAndOverlay(foregroundDrawList, state, *block, true, nullptr, SlotSnapTarget{}, morphInline);
                }
            }
        }
    }

    drawCanvasContextMenu(state);

    if (ImGui::BeginPopup("##MathFuncMenu"))
    {
        int bid = state.interaction.mathFuncMenuBlockId;
        struct MathFnChoice { const char* label; const char* cpp; };
        static const MathFnChoice kChoices[] = {
            { "None  (a + b)",        "" },
            { "abs(x)",               "std::abs" },
            { "sqrt(x)",              "std::sqrt" },
            { "round(x)",             "std::round" },
            { "floor(x)",             "std::floor" },
            { "ceil(x)",              "std::ceil" },
            { "sin(x)",               "std::sin" },
            { "cos(x)",               "std::cos" },
            { "tan(x)",               "std::tan" },
            { "asin(x)",              "std::asin" },
            { "acos(x)",              "std::acos" },
            { "atan(x)",              "std::atan" },
            { "exp(x)",               "std::exp" },
            { "log(x)",               "std::log" },
            { "min(a, b)",            "std::min" },
            { "max(a, b)",            "std::max" },
            { "pow(a, b)",            "std::pow" },
            { "atan2(y, x)",          "std::atan2" },
            { "fmod(a, b)",           "std::fmod" },
            { "clamp(v, min, max)",   "std::clamp" },
            { "lerp(a, b, t)",        "std::lerp" }
        };
        for (const MathFnChoice& ch : kChoices)
        {
            if (ch.cpp[0] == '\0')
                continue;
            if (ImGui::MenuItem(ch.label))
            {
                state.interaction.mathPlaceBlockId = bid;
                state.interaction.mathPlaceMode    = 3;
                state.interaction.mathPlaceFunc    = ch.cpp;
            }
        }
        ImGui::EndPopup();
    }

    ImGui::End();
}

#pragma endregion