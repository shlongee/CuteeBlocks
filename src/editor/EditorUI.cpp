// EditorUI.cpp : Top Toolbar, Block Templates sidebar, Generated C++ window, Status bar & Modals

#include "EditorUI.h"
#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CodeSync.h"
#include "Compiler.h"
#include "CuteeTheme.h"
#include "CuteeUtils.h"
#include "Localization.h"
#include "ProjectIO.h"
#include "Settings.h"
#include "Tutorial.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <imgui_internal.h> // For DockBuilderSplitNode, FindWindowByName & OpenPopupStack
#include <imgui_stdlib.h>   // For ImGui::InputTextWithHint with std::string
#include <unordered_map>
#include <vector>

#pragma region Helpers & Custom Vector Icons

static float getToolbarHeight()
{
    return ImGui::GetFrameHeight() + 12.0f * ImGui::GetStyle().FontScaleDpi;
}

static bool canEscapeCloseCurrentModal()
{
    ImGuiContext* context = ImGui::GetCurrentContext();
    return context && context->OpenPopupStack.Size <= 1 && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
}

static void showCuteTooltip(const char* text)
{
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * dpiScale, 7.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 5.0f * dpiScale));
    if (ImGui::BeginItemTooltip())
    {
        ImGui::TextUnformatted(text);
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(4);
}

static void drawCurvyArrowIcon(ImDrawList* drawList, ImVec2 center, float buttonHeight, ImU32 color, bool isRedo)
{
    float radius    = buttonHeight * 0.24f;
    float thickness = std::max(2.0f, buttonHeight * 0.10f);
    float direction = isRedo ? -1.0f : 1.0f;

    ImVec2 arcCenter(center.x + direction * (radius * 0.20f), center.y + radius * 0.35f);
    drawList->PathClear();
    if (!isRedo)
        drawList->PathArcTo(arcCenter, radius, 1.5f, -1.5f, 16);
    else
        drawList->PathArcTo(arcCenter, radius, 1.5f, 5.0f, 16);
    drawList->PathStroke(color, ImDrawFlags_None, thickness);

    ImVec2 topPoint(arcCenter.x, arcCenter.y - radius);
    float headLength     = buttonHeight * 0.22f;
    float headHalfHeight = buttonHeight * 0.17f;
    drawList->AddTriangleFilled(
        ImVec2(topPoint.x - direction * headLength, topPoint.y),
        ImVec2(topPoint.x + direction * (thickness * 0.4f), topPoint.y - headHalfHeight),
        ImVec2(topPoint.x + direction * (thickness * 0.4f), topPoint.y + headHalfHeight),
        color
    );
}

static void drawGearIcon(ImDrawList* drawList, ImVec2 center, float buttonHeight, ImU32 color)
{
    constexpr float kPi = 3.14159265f;
    float ringRadius    = buttonHeight * 0.25f;
    float ringThickness = std::max(2.0f, buttonHeight * 0.13f);
    float toothLength   = buttonHeight * 0.39f;
    float toothWidth    = std::max(2.2f, buttonHeight * 0.14f);

    drawList->AddCircle(center, ringRadius, color, 24, ringThickness);
    for (int index = 0; index < 8; index++)
    {
        float angle = float(index) * (kPi / 4.0f);
        float cosA  = std::cos(angle);
        float sinA  = std::sin(angle);
        drawList->AddLine(
            ImVec2(center.x + cosA * ringRadius, center.y + sinA * ringRadius),
            ImVec2(center.x + cosA * toothLength, center.y + sinA * toothLength),
            color, toothWidth
        );
    }
}

static void openLanguagesFolder()
{
    openFolderInOs(findAppRootDir() / "languages");
}

static void syncDefaultTabNames(EditorState& state)
{
    std::string localizedMain = translateText(state, "tab.main", "Main");
    for (ScriptTab& tab : state.tabs)
    {
        bool isDefaultMain = (tab.name == "Main");
        if (!isDefaultMain)
        {
            for (const LanguagePack& language : state.settings.languages)
            {
                if (auto iterator = language.ui.find("tab.main"); iterator != language.ui.end() && tab.name == iterator->second)
                {
                    isDefaultMain = true;
                    break;
                }
            }
        }
        if (isDefaultMain)
            tab.name = localizedMain;
    }
}

#pragma endregion

#pragma region Top Toolbar & Bottom Status Bar

static void drawTopToolbar(EditorState& state)
{
    const CuteeColors& themeColors = state.theme.colors;
    ImGuiStyle& style  = ImGui::GetStyle();
    float dpiScale     = style.FontScaleDpi;
    float toolbarH     = getToolbarHeight();
    float buttonHeight = ImGui::GetFrameHeight();
    float paddingY     = (toolbarH - buttonHeight) * 0.5f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, themeColors.windowBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##TopToolbar", ImVec2(0.0f, toolbarH), false, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 6.0f * dpiScale));
    ImGui::SetCursorPos(ImVec2(12.0f * dpiScale, paddingY));

    float framePadX       = style.FramePadding.x * 2.0f;
    const char* fileLabel = translateText(state, "toolbar.file", "File");
    float fileButtonW     = ImGui::CalcTextSize(fileLabel).x + framePadX;
    float iconButtonW     = buttonHeight;
    ImDrawList* drawList  = ImGui::GetWindowDrawList();

    if (ImGui::Button(fileLabel, ImVec2(fileButtonW, buttonHeight)))
        ImGui::OpenPopup("##TopFileMenu");

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * dpiScale, 8.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f * dpiScale, 6.0f * dpiScale));
    if (ImGui::BeginPopup("##TopFileMenu"))
    {
        if (ImGui::MenuItem(translateText(state, "menu.new", "New Blank Project"), "Ctrl+N"))
            requestProjectAction(state, PendingUnsavedAction::NewProject);
        if (ImGui::MenuItem(translateText(state, "menu.open", "Open Project..."), "Ctrl+O"))
            requestProjectAction(state, PendingUnsavedAction::OpenProject);

        ImGui::Separator();

        if (ImGui::MenuItem(translateText(state, "menu.save", "Save"), "Ctrl+S"))
        {
            stopEditingArgument(state);
            openProjectSaveDialog(state, false);
        }
        if (ImGui::MenuItem(translateText(state, "menu.save_as", "Save As..."), "Ctrl+Shift+S"))
        {
            stopEditingArgument(state);
            openProjectSaveDialog(state, true);
        }

        ImGui::Separator();

        if (ImGui::BeginMenu(translateText(state, "menu.examples", "Examples")))
        {
            if (ImGui::MenuItem(translateText(state, "menu.example_whiskers", "Whiskers Goes Fishing :3")))
                requestProjectAction(state, PendingUnsavedAction::LoadStarter);
            if (ImGui::MenuItem(translateText(state, "menu.example_noodle", "Noodle Jump (Neon Unity Clone!)")))
                requestProjectAction(state, PendingUnsavedAction::LoadNoodleJump);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(translateText(state, "menu.open_folder", "Open Game Folder")))
            openGameOutputFolder();

        ImGui::Separator();

        if (ImGui::MenuItem(translateText(state, "menu.exit", "Exit"), "Alt+F4"))
            requestProjectAction(state, PendingUnsavedAction::QuitApp);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);

    ImGui::SameLine(0.0f, 12.0f * dpiScale);
    bool canUndo = (state.interaction.draggedBlockId == -1) && canUndoBlockHistory(state);
    if (ImGui::InvisibleButton("##UndoBtn", ImVec2(iconButtonW, buttonHeight)) && canUndo)
        undoBlockHistory(state);
    bool undoHovered = ImGui::IsItemHovered();
    bool undoActive  = ImGui::IsItemActive();
    ImU32 undoColor  = !canUndo ? vec4ToU32(themeColors.iconDisabled)
                                : vec4ToU32((undoHovered || undoActive) ? themeColors.accent : themeColors.textPrimary);
    {
        ImVec2 rectMin = ImGui::GetItemRectMin(), rectMax = ImGui::GetItemRectMax();
        drawCurvyArrowIcon(drawList, ImVec2((rectMin.x + rectMax.x) * 0.5f, (rectMin.y + rectMax.y) * 0.5f), buttonHeight, undoColor, false);
    }
    if (undoHovered)
        showCuteTooltip(translateText(state, "toolbar.undo_tip", "Undo (Ctrl+Z)"));

    ImGui::SameLine(0.0f, 4.0f * dpiScale);
    bool canRedo = (state.interaction.draggedBlockId == -1) && canRedoBlockHistory(state);
    if (ImGui::InvisibleButton("##RedoBtn", ImVec2(iconButtonW, buttonHeight)) && canRedo)
        redoBlockHistory(state);
    bool redoHovered = ImGui::IsItemHovered();
    bool redoActive  = ImGui::IsItemActive();
    ImU32 redoColor  = !canRedo ? vec4ToU32(themeColors.iconDisabled)
                                : vec4ToU32((redoHovered || redoActive) ? themeColors.accent : themeColors.textPrimary);
    {
        ImVec2 rectMin = ImGui::GetItemRectMin(), rectMax = ImGui::GetItemRectMax();
        drawCurvyArrowIcon(drawList, ImVec2((rectMin.x + rectMax.x) * 0.5f, (rectMin.y + rectMax.y) * 0.5f), buttonHeight, redoColor, true);
    }
    if (redoHovered)
        showCuteTooltip(translateText(state, "toolbar.redo_tip", "Redo (Ctrl+Shift+Z / Ctrl+Y)"));

    ImGui::SameLine(0.0f, 16.0f * dpiScale);
    bool isEasyMode       = (state.settings.editorMode == EditorMode::Easy);
    const char* easyLabel = translateText(state, "toolbar.mode_easy", "Mode: Easy");
    const char* realLabel = translateText(state, "toolbar.mode_real", "Mode: Real");
    const char* modeLabel = isEasyMode ? easyLabel : realLabel;
    float modeButtonWidth = std::max(ImGui::CalcTextSize(easyLabel).x, ImGui::CalcTextSize(realLabel).x) + framePadX;

    if (isEasyMode)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, themeColors.toggleActiveBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.toggleActiveHovered);
    }
    if (ImGui::Button(modeLabel, ImVec2(modeButtonWidth, buttonHeight)))
    {
        stopEditingArgument(state);
        state.settings.editorMode = isEasyMode ? EditorMode::Real : EditorMode::Easy;
        refreshAllBlocksForMode(state);
        saveAppSettings(state);
    }
    if (isEasyMode)
        ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered())
        showCuteTooltip(translateText(state, "toolbar.mode_tip", "Switch between Easy Blocks and Real C++ Blocks"));

    ImVec2 modeMin = ImGui::GetItemRectMin(), modeMax = ImGui::GetItemRectMax();
    state.tutorial.modeButtonRect = ImVec4(modeMin.x - 3.0f * dpiScale, modeMin.y - 3.0f * dpiScale, modeMax.x + 3.0f * dpiScale, modeMax.y + 3.0f * dpiScale);

    float dragLeftX         = (ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x) + 10.0f * dpiScale;
    float zoomWidth         = ImGui::CalcTextSize("250%").x;
    float groupGap          = 16.0f * dpiScale;
    float windowCtrlWidth   = state.window.borderlessWindow ? (iconButtonW * 3.0f + 16.0f * dpiScale + 14.0f * dpiScale) : 0.0f;
    float rightSectionWidth = zoomWidth + groupGap + iconButtonW + groupGap + iconButtonW + windowCtrlWidth + 14.0f * dpiScale;
    float rightStartX       = ImGui::GetWindowWidth() - rightSectionWidth;

    state.window.dragZoneLeftX  = dragLeftX;
    state.window.dragZoneRightX = std::max(dragLeftX, rightStartX - 10.0f * dpiScale);
    state.window.dragZoneHeight = toolbarH;

    if (rightStartX > ImGui::GetCursorPosX() + 12.0f * dpiScale)
        ImGui::SameLine(rightStartX);
    else
        ImGui::SameLine(0.0f, groupGap);

    ImVec2 zoomPos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(zoomWidth, buttonHeight));
    char zoomBuffer[16];
    std::snprintf(zoomBuffer, sizeof(zoomBuffer), "%d%%", int(state.camera.zoom * 100.0f + 0.5f));
    ImVec2 zoomTextSize = ImGui::CalcTextSize(zoomBuffer);
    drawList->AddText(
        ImVec2(zoomPos.x + (zoomWidth - zoomTextSize.x) * 0.5f, zoomPos.y + (buttonHeight - zoomTextSize.y) * 0.5f),
        vec4ToU32(themeColors.textDisabled), zoomBuffer
    );

    ImGui::SameLine(0.0f, groupGap);
    if (ImGui::InvisibleButton("##SettingsBtn", ImVec2(iconButtonW, buttonHeight)))
    {
        state.modals.settingsOpen = true;
        state.settings.justOpened = true;
    }
    bool settingsHovered = ImGui::IsItemHovered();
    bool settingsActive  = ImGui::IsItemActive();
    ImVec2 stMin = ImGui::GetItemRectMin(), stMax = ImGui::GetItemRectMax();
    state.tutorial.settingsButtonRect = ImVec4(stMin.x - 4.0f * dpiScale, stMin.y - 4.0f * dpiScale, stMax.x + 4.0f * dpiScale, stMax.y + 4.0f * dpiScale);
    drawGearIcon(drawList, ImVec2((stMin.x + stMax.x) * 0.5f, (stMin.y + stMax.y) * 0.5f), buttonHeight,
                 vec4ToU32((settingsHovered || settingsActive) ? themeColors.accent : themeColors.textPrimary));
    if (settingsHovered)
        showCuteTooltip(translateText(state, "toolbar.settings_tip", "Settings"));

    ImGui::SameLine(0.0f, groupGap);
    if (ImGui::InvisibleButton("##RunBtn", ImVec2(iconButtonW, buttonHeight)))
    {
        stopEditingArgument(state);
        triggerBuildAndRun(state);
    }
    bool runHovered = ImGui::IsItemHovered();
    bool runActive  = ImGui::IsItemActive();
    if (runHovered)
        showCuteTooltip(translateText(state, "toolbar.run_tip", "Run (F5)"));

    ImVec2 runMin = ImGui::GetItemRectMin(), runMax = ImGui::GetItemRectMax();
    state.tutorial.runButtonRect = ImVec4(runMin.x - 4.0f * dpiScale, runMin.y - 4.0f * dpiScale, runMax.x + 4.0f * dpiScale, runMax.y + 4.0f * dpiScale);
    float centerX      = (runMin.x + runMax.x) * 0.5f;
    float centerY      = (runMin.y + runMax.y) * 0.5f;
    float triangleSize = buttonHeight * 0.34f;
    float cornerRadius = buttonHeight * 0.11f;
    ImVec2 p0(centerX - triangleSize * 0.55f, centerY - triangleSize * 0.80f);
    ImVec2 p1(centerX - triangleSize * 0.55f, centerY + triangleSize * 0.80f);
    ImVec2 p2(centerX + triangleSize * 0.85f, centerY);

    ImU32 triangleColor = vec4ToU32(runActive ? themeColors.runButtonActive : (runHovered ? themeColors.runButtonHovered : themeColors.runButton));
    auto drawSmoothEdge = [&](ImVec2 startPoint, ImVec2 endPoint) {
        ImVec2 delta(endPoint.x - startPoint.x, endPoint.y - startPoint.y);
        float length = std::hypot(delta.x, delta.y);
        if (length < 0.001f)
            return;
        ImVec2 normal(delta.y / length * cornerRadius, -delta.x / length * cornerRadius);
        drawList->AddQuadFilled(ImVec2(startPoint.x + normal.x, startPoint.y + normal.y),
                                ImVec2(endPoint.x + normal.x, endPoint.y + normal.y),
                                endPoint, startPoint, triangleColor);
    };
    drawList->AddTriangleFilled(p0, p1, p2, triangleColor);
    drawList->AddCircleFilled(p0, cornerRadius, triangleColor, 12);
    drawList->AddCircleFilled(p1, cornerRadius, triangleColor, 12);
    drawList->AddCircleFilled(p2, cornerRadius, triangleColor, 12);
    drawSmoothEdge(p0, p2);
    drawSmoothEdge(p2, p1);
    drawSmoothEdge(p1, p0);

    if (state.window.borderlessWindow && state.window.mainWindow)
    {
        ImGui::SameLine(0.0f, 16.0f * dpiScale);

        if (ImGui::InvisibleButton("##WinMinBtn", ImVec2(iconButtonW, buttonHeight)))
            SDL_MinimizeWindow(state.window.mainWindow);
        {
            bool hovered = ImGui::IsItemHovered();
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            if (hovered) drawList->AddRectFilled(a, b, vec4ToU32(themeColors.buttonHovered), 4.0f * dpiScale);
            float midX = (a.x + b.x) * 0.5f, midY = (a.y + b.y) * 0.5f, halfW = buttonHeight * 0.22f;
            drawList->AddLine(ImVec2(midX - halfW, midY + 1.0f), ImVec2(midX + halfW, midY + 1.0f),
                              vec4ToU32(hovered ? themeColors.accent : themeColors.textPrimary), std::max(1.5f, 1.8f * dpiScale));
            if (hovered) showCuteTooltip(translateText(state, "toolbar.min_tip", "Minimize"));
        }

        ImGui::SameLine(0.0f, 2.0f * dpiScale);
        if (ImGui::InvisibleButton("##WinMaxBtn", ImVec2(iconButtonW, buttonHeight)))
        {
            if (SDL_GetWindowFlags(state.window.mainWindow) & SDL_WINDOW_MAXIMIZED)
                SDL_RestoreWindow(state.window.mainWindow);
            else
                SDL_MaximizeWindow(state.window.mainWindow);
        }
        {
            bool hovered     = ImGui::IsItemHovered();
            bool isMaximized = (SDL_GetWindowFlags(state.window.mainWindow) & SDL_WINDOW_MAXIMIZED) != 0;
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            if (hovered) drawList->AddRectFilled(a, b, vec4ToU32(themeColors.buttonHovered), 4.0f * dpiScale);
            float midX = (a.x + b.x) * 0.5f, midY = (a.y + b.y) * 0.5f, halfSize = buttonHeight * 0.20f;
            ImU32 iconColor = vec4ToU32(hovered ? themeColors.accent : themeColors.textPrimary);
            float thickness = std::max(1.4f, 1.6f * dpiScale);
            if (isMaximized)
            {
                drawList->AddRect(ImVec2(midX - halfSize + 2.0f, midY - halfSize - 1.5f),
                                  ImVec2(midX + halfSize + 2.0f, midY + halfSize - 1.5f), iconColor, 0.0f, 0, thickness);
                drawList->AddRectFilled(ImVec2(midX - halfSize - 1.5f, midY - halfSize + 1.5f),
                                        ImVec2(midX + halfSize - 1.5f, midY + halfSize + 1.5f),
                                        vec4ToU32(hovered ? themeColors.buttonHovered : themeColors.windowBg));
                drawList->AddRect(ImVec2(midX - halfSize - 1.5f, midY - halfSize + 1.5f),
                                  ImVec2(midX + halfSize - 1.5f, midY + halfSize + 1.5f), iconColor, 0.0f, 0, thickness);
            }
            else
            {
                drawList->AddRect(ImVec2(midX - halfSize, midY - halfSize),
                                  ImVec2(midX + halfSize, midY + halfSize), iconColor, 0.0f, 0, thickness);
            }
            if (hovered) showCuteTooltip(translateText(state, "toolbar.max_tip", "Maximize / Restore"));
        }

        ImGui::SameLine(0.0f, 2.0f * dpiScale);
        if (ImGui::InvisibleButton("##WinCloseBtn", ImVec2(iconButtonW, buttonHeight)))
            requestProjectAction(state, PendingUnsavedAction::QuitApp);
        {
            bool hovered = ImGui::IsItemHovered();
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            if (hovered) drawList->AddRectFilled(a, b, vec4ToU32(themeColors.dangerButtonHovered), 4.0f * dpiScale);
            float midX = (a.x + b.x) * 0.5f, midY = (a.y + b.y) * 0.5f, halfSize = buttonHeight * 0.20f;
            ImU32 iconColor = vec4ToU32(hovered ? hexToVec4(0xFFFFFF) : themeColors.textPrimary);
            float thickness = std::max(1.5f, 1.8f * dpiScale);
            drawList->AddLine(ImVec2(midX - halfSize, midY - halfSize), ImVec2(midX + halfSize, midY + halfSize), iconColor, thickness);
            drawList->AddLine(ImVec2(midX + halfSize, midY - halfSize), ImVec2(midX - halfSize, midY + halfSize), iconColor, thickness);
            if (hovered) showCuteTooltip(translateText(state, "toolbar.close_tip", "Close"));
        }
    }

    ImVec2 barPos  = ImGui::GetWindowPos();
    ImVec2 barSize = ImGui::GetWindowSize();
    drawList->AddLine(ImVec2(barPos.x, barPos.y + barSize.y - 0.5f),
                      ImVec2(barPos.x + barSize.x, barPos.y + barSize.y - 0.5f),
                      vec4ToU32(themeColors.border), 1.0f);

    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

static void openDetailsModal(EditorState& state, bool isError, const std::string& title,
    const std::string& body, const std::string& code, const std::string& docUrl)
{
    state.modals.detailsIsError = isError;
    state.modals.detailsTitle   = title;
    state.modals.detailsBody    = body;
    state.modals.detailsCode    = code;
    state.modals.detailsDocUrl  = docUrl;
    state.modals.detailsOpen    = true;
}

static void drawBottomStatusBar(EditorState& state, float statusHeight)
{
    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, themeColors.windowBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##BottomStatusBar", ImVec2(0.0f, statusHeight), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    ImVec2 barMin = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(barMin.x, barMin.y + 0.5f),
        ImVec2(barMin.x + ImGui::GetWindowWidth(), barMin.y + 0.5f),
        vec4ToU32(themeColors.border), 1.0f
    );

    if (!state.status.text.empty() && !state.status.isError && (SDL_GetTicks() - state.status.timestamp > 5000))
    {
        state.status.text.clear();
        state.status.fullLog.clear();
    }

    // Reserve right-side space for a compact live progress bar while toolchain download is minimized
    bool showMiniDownload = false;
    float miniProgress    = 0.0f;
    std::string miniLabel;
    if (state.setupDownload.mutex)
    {
        SDL_LockMutex(state.setupDownload.mutex);
        if (state.setupDownload.mode == SetupPlaqueMode::Downloading && state.setupDownload.minimized)
        {
            showMiniDownload = true;
            float sum = 0.0f;
            std::size_t count = state.setupDownload.items.size();
            for (const DownloadItemProgress& item : state.setupDownload.items)
            {
                sum += std::clamp(item.progress, 0.0f, 1.0f);
                if (miniLabel.empty() && item.phase != "Done! :D")
                    miniLabel = item.name + " - " + item.phase;
            }
            miniProgress = (count > 0) ? (sum / float(count)) : 0.0f;
            if (miniLabel.empty())
                miniLabel = translateText(state, "setup.downloading_short", "Downloading...");
        }
        SDL_UnlockMutex(state.setupDownload.mutex);
    }

    float paddingX          = 12.0f * dpiScale;
    float textHeight        = ImGui::GetTextLineHeight();
    float posY              = (statusHeight - textHeight) * 0.5f;
    float miniDownloadTotal = 0.0f;
    if (showMiniDownload)
    {
        const char* showLabel = translateText(state, "setup.show", "Show");
        float showButtonW     = ImGui::CalcTextSize(showLabel).x + 16.0f * dpiScale;
        float barW            = 120.0f * dpiScale;
        float textW           = std::min(190.0f * dpiScale, ImGui::CalcTextSize(miniLabel.c_str()).x);
        miniDownloadTotal     = textW + 8.0f * dpiScale + barW + 8.0f * dpiScale + showButtonW + 14.0f * dpiScale;
    }

    const Block* describedBlock = findBlock(state, state.interaction.lastSelectedBlockId);
    if (!describedBlock)
        describedBlock = findBlock(state, state.interaction.hoveredBlockId);

    bool isError   = (state.status.isError && !state.status.text.empty());
    bool isSuccess = (!isError && !state.status.text.empty());

    std::string rawText;
    ImVec4 textColor = themeColors.statusText;
    bool isDisabled  = false;
    bool canReadMore = false;
    std::string modalTitle, modalBody, modalCode, modalDocUrl;

    if (isError)
    {
        rawText     = state.status.text;
        textColor   = themeColors.statusError;
        canReadMore = !state.status.fullLog.empty() || countUtf8Codepoints(rawText) > 60;
        modalTitle  = translateText(state, "details.error_title", "Compiler Error Log");
        modalBody   = state.status.fullLog.empty() ? state.status.text : state.status.fullLog;
    }
    else if (describedBlock)
    {
        const std::string& activeInfo = getActiveBlockInfo(state, *describedBlock);
        if (!describedBlock->warningText.empty())
        {
            rawText     = "! " + describedBlock->warningText;
            textColor   = themeColors.statusWarning;
            canReadMore = true;
            modalTitle  = translateText(state, "details.warning_title", "Block Warning");
            modalBody   = describedBlock->warningText + "\n\n" + activeInfo;
            modalCode   = getBlockFullCppText(state, *describedBlock);
            modalDocUrl = describedBlock->docUrl;
        }
        else
        {
            rawText = activeInfo;
            std::string cppOneLine = getBlockCppPreview(state, *describedBlock);
            std::string cppFull    = getBlockFullCppText(state, *describedBlock);
            if (!cppOneLine.empty() && cppOneLine != describedBlock->label)
                rawText += std::string("  |  ") + translateText(state, "sidebar.cpp_prefix", "C++:") + " " + cppOneLine;
            if (!describedBlock->docUrl.empty())
                rawText += std::string("  ") + translateText(state, "status.docs_hint", "(Alt+Click for docs)");

            canReadMore = (cppFull.find('\n') != std::string::npos) || !describedBlock->docUrl.empty() || countUtf8Codepoints(rawText) > 80;
            modalTitle  = describedBlock->label.empty() ? translateText(state, "details.block_title", "Block Details") : describedBlock->label;
            modalBody   = activeInfo;
            modalCode   = cppFull;
            modalDocUrl = describedBlock->docUrl;
        }
    }
    else if (isSuccess)
    {
        rawText   = state.status.text;
        textColor = themeColors.statusSuccess;
    }
    else
    {
        rawText    = translateText(state, "status.tip", "Tip: Left-drag empty canvas to box-select | Right-click for menu | Double-click-drag to separate");
        isDisabled = true;
    }

    for (char& ch : rawText)
    {
        if (ch == '\n' || ch == '\r')
            ch = ' ';
    }

    const char* readMoreText = translateText(state, "status.read_more", "Click here to read more");
    const char* dismissText  = translateText(state, "status.dismiss", "[Dismiss]");
    float readMoreWidth      = ImGui::CalcTextSize(readMoreText).x + 12.0f * dpiScale;
    float dismissWidth       = isError ? (ImGui::CalcTextSize(dismissText).x + 12.0f * dpiScale) : 0.0f;
    float rightReserve       = miniDownloadTotal +
                               (canReadMore ? readMoreWidth + 10.0f * dpiScale : 0.0f) +
                               (isError ? dismissWidth + 8.0f * dpiScale : 0.0f) + paddingX;
    float maxMainWidth       = std::max(40.0f * dpiScale, ImGui::GetWindowWidth() - paddingX - rightReserve);

    bool wasTruncated = false;
    std::string shownText = rawText;
    if (ImGui::CalcTextSize(shownText.c_str()).x > maxMainWidth)
    {
        wasTruncated = true;
        float targetWidth = std::max(10.0f * dpiScale, maxMainWidth - ImGui::CalcTextSize("...").x);
        while (!shownText.empty() && ImGui::CalcTextSize(shownText.c_str()).x > targetWidth)
        {
            shownText.pop_back();
            while (!shownText.empty() && (static_cast<unsigned char>(shownText.back()) & 0xC0) == 0x80)
                shownText.pop_back();
        }
        shownText += "...";
    }

    ImGui::SetCursorPos(ImVec2(paddingX, posY));
    if (isDisabled)
        ImGui::TextDisabled("%s", shownText.c_str());
    else
        ImGui::TextColored(textColor, "%s", shownText.c_str());

    if ((wasTruncated || canReadMore) && ImGui::IsItemClicked())
        openDetailsModal(state, isError, modalTitle, modalBody, modalCode, modalDocUrl);

    if (wasTruncated || canReadMore)
    {
        ImGui::SameLine(0.0f, 8.0f * dpiScale);
        ImGui::SetCursorPosY(posY);
        ImGui::PushStyleColor(ImGuiCol_Text, themeColors.accent);
        ImGui::TextUnformatted(readMoreText);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            openDetailsModal(state, isError, modalTitle, modalBody, modalCode, modalDocUrl);
    }

    if (isError)
    {
        float dismissX = ImGui::GetWindowWidth() - miniDownloadTotal - dismissWidth - paddingX;
        if (dismissX > ImGui::GetCursorPosX() + 8.0f * dpiScale)
        {
            ImGui::SameLine(dismissX);
            ImGui::SetCursorPosY(posY);
            ImGui::TextDisabled("%s", dismissText);
            if (ImGui::IsItemHovered())
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
            {
                state.status.text.clear();
                state.status.fullLog.clear();
                state.status.isError = false;
                state.status.errorBlockIds.clear();
                if (state.codePane.initialized)
                {
                    state.codePane.editor.ClearMarkers();
                    state.codePane.editor.ClearSquiggles();
                    applyCodePaneBlockHighlights(state);
                }
            }
        }
    }

    if (showMiniDownload)
    {
        const char* showLabel = translateText(state, "setup.show", "Show");
        float showButtonW     = ImGui::CalcTextSize(showLabel).x + 16.0f * dpiScale;
        float barW            = 120.0f * dpiScale;
        float barH            = std::max(10.0f * dpiScale, statusHeight - 12.0f * dpiScale);
        float buttonH         = std::max(18.0f * dpiScale, statusHeight - 8.0f * dpiScale);

        std::string clippedLabel = miniLabel;
        float maxLabelW = 190.0f * dpiScale;
        if (ImGui::CalcTextSize(clippedLabel.c_str()).x > maxLabelW)
        {
            float targetW = std::max(10.0f * dpiScale, maxLabelW - ImGui::CalcTextSize("...").x);
            while (!clippedLabel.empty() && ImGui::CalcTextSize(clippedLabel.c_str()).x > targetW)
            {
                clippedLabel.pop_back();
                while (!clippedLabel.empty() && (static_cast<unsigned char>(clippedLabel.back()) & 0xC0) == 0x80)
                    clippedLabel.pop_back();
            }
            clippedLabel += "...";
        }
        float labelW = ImGui::CalcTextSize(clippedLabel.c_str()).x;
        float startX = ImGui::GetWindowWidth() - paddingX - (labelW + 8.0f * dpiScale + barW + 8.0f * dpiScale + showButtonW);

        ImGui::SetCursorPos(ImVec2(std::max(paddingX, startX), posY));
        ImGui::TextColored(themeColors.accent, "%s", clippedLabel.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            state.setupDownload.minimized = false;

        ImGui::SameLine(0.0f, 8.0f * dpiScale);
        ImGui::SetCursorPosY((statusHeight - barH) * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, themeColors.accent);
        ImGui::ProgressBar(miniProgress, ImVec2(barW, barH), "");
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            state.setupDownload.minimized = false;

        ImGui::SameLine(0.0f, 8.0f * dpiScale);
        ImGui::SetCursorPosY((statusHeight - buttonH) * 0.5f);
        if (ImGui::Button(showLabel, ImVec2(showButtonW, buttonH)))
            state.setupDownload.minimized = false;
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

#pragma endregion

#pragma region Template Sidebar & Code Pane

static std::string buildTemplatePreviewText(const EditorState& state, const BlockTemplate& blockTemplate)
{
    std::vector<std::string> previewArguments = blockTemplate.defaultArguments;
    if (state.settings.hideFloatSuffix)
    {
        for (std::size_t index = 0; index < previewArguments.size() && index < blockTemplate.fields.size(); index++)
        {
            const FieldSpec& field = blockTemplate.fields[index];
            if (field.valueType == ValueType::Number && isPlainDecimalNumber(previewArguments[index]))
            {
                ArgumentSlot temporarySlot;
                temporarySlot.expectedType = ValueType::Number;
                temporarySlot.numericKind  = field.numericKind;
                temporarySlot.literal      = previewArguments[index];
                previewArguments[index]    = formatSlotLiteralForDisplay(state, temporarySlot);
            }
        }
    }
    return buildBlockCode(getActiveTemplateFormat(state, blockTemplate), previewArguments);
}

static ImVec4 blendVec4(const ImVec4& from, const ImVec4& to, float factor)
{
    return ImVec4(
        from.x + (to.x - from.x) * factor,
        from.y + (to.y - from.y) * factor,
        from.z + (to.z - from.z) * factor,
        1.0f
    );
}

static void drawCategoryIcon(ImDrawList* drawList, ImVec2 center, float radius, ImU32 color, const std::string& category)
{
    float thickness = std::max(1.4f, radius * 0.24f);
    auto gridPoint = [&](float x, float y) {
        return ImVec2(center.x + (x - 8.0f) / 8.0f * radius, center.y + (y - 8.0f) / 8.0f * radius);
    };
    auto hasKeyword = [&](const char* keyword) { return containsIgnoreCase(category, keyword); };

    if (hasKeyword("My Variables"))
    {
        ImVec2 points[8] = {
            ImVec2(center.x, center.y - radius), ImVec2(center.x + radius * 0.28f, center.y - radius * 0.28f),
            ImVec2(center.x + radius, center.y), ImVec2(center.x + radius * 0.28f, center.y + radius * 0.28f),
            ImVec2(center.x, center.y + radius), ImVec2(center.x - radius * 0.28f, center.y + radius * 0.28f),
            ImVec2(center.x - radius, center.y), ImVec2(center.x - radius * 0.28f, center.y - radius * 0.28f)
        };
        drawList->AddPolyline(points, 8, color, ImDrawFlags_Closed, thickness);
    }
    else if (hasKeyword("Entry"))
    {
        drawList->AddTriangleFilled(
            ImVec2(center.x - radius * 0.55f, center.y - radius * 0.72f),
            ImVec2(center.x - radius * 0.55f, center.y + radius * 0.72f),
            ImVec2(center.x + radius * 0.75f, center.y), color);
    }
    else if (hasKeyword("Control") || hasKeyword("Loop"))
    {
        ImVec2 shape[8] = {
            gridPoint(2.0f, 1.5f), gridPoint(14.0f, 1.5f), gridPoint(14.0f, 5.2f), gridPoint(6.0f, 5.2f),
            gridPoint(6.0f, 10.8f), gridPoint(12.5f, 10.8f), gridPoint(12.5f, 14.5f), gridPoint(2.0f, 14.5f)
        };
        drawList->AddPolyline(shape, 8, color, ImDrawFlags_Closed, thickness);
    }
    else if (hasKeyword("Math"))
    {
        drawList->AddLine(gridPoint(1.5f, 4.0f), gridPoint(6.5f, 4.0f), color, thickness);
        drawList->AddLine(gridPoint(4.0f, 1.5f), gridPoint(4.0f, 6.5f), color, thickness);
        drawList->AddLine(gridPoint(9.5f, 4.0f), gridPoint(14.5f, 4.0f), color, thickness);
        drawList->AddLine(gridPoint(2.0f, 10.0f), gridPoint(6.0f, 14.0f), color, thickness);
        drawList->AddLine(gridPoint(6.0f, 10.0f), gridPoint(2.0f, 14.0f), color, thickness);
        drawList->AddLine(gridPoint(9.5f, 10.8f), gridPoint(14.5f, 10.8f), color, thickness);
        drawList->AddLine(gridPoint(9.5f, 13.2f), gridPoint(14.5f, 13.2f), color, thickness);
    }
    else if (hasKeyword("Collisions"))
    {
        drawList->AddCircle(ImVec2(center.x - radius * 0.32f, center.y), radius * 0.56f, color, 14, thickness);
        drawList->AddCircle(ImVec2(center.x + radius * 0.32f, center.y), radius * 0.56f, color, 14, thickness);
    }
    else if (hasKeyword("Logic"))
    {
        ImVec2 points[6] = {
            ImVec2(center.x - radius * 0.40f, center.y - radius * 0.62f), ImVec2(center.x + radius * 0.40f, center.y - radius * 0.62f),
            ImVec2(center.x + radius * 0.90f, center.y),
            ImVec2(center.x + radius * 0.40f, center.y + radius * 0.62f), ImVec2(center.x - radius * 0.40f, center.y + radius * 0.62f),
            ImVec2(center.x - radius * 0.90f, center.y)
        };
        drawList->AddPolyline(points, 6, color, ImDrawFlags_Closed, thickness);
    }
    else if (hasKeyword("Vectors"))
    {
        drawList->AddLine(gridPoint(2.5f, 2.5f), gridPoint(2.5f, 13.5f), color, thickness);
        drawList->AddLine(gridPoint(2.5f, 13.5f), gridPoint(13.5f, 13.5f), color, thickness);
        drawList->AddLine(gridPoint(2.5f, 13.5f), gridPoint(12.5f, 3.5f), color, thickness);
        ImVec2 tip[3] = { gridPoint(8.5f, 3.5f), gridPoint(12.5f, 3.5f), gridPoint(12.5f, 7.5f) };
        drawList->AddPolyline(tip, 3, color, ImDrawFlags_None, thickness);
    }
    else if (hasKeyword("Colors"))
    {
        drawList->AddTriangleFilled(gridPoint(8.0f, 1.8f), gridPoint(13.0f, 9.6f), gridPoint(3.0f, 9.6f), color);
        drawList->AddCircleFilled(gridPoint(8.0f, 9.9f), radius * 0.62f, color);
    }
    else if (hasKeyword("Shapes") || hasKeyword("Drawing"))
    {
        drawList->AddCircleFilled(ImVec2(center.x - radius * 0.26f, center.y - radius * 0.22f), radius * 0.48f, color);
        drawList->AddRect(ImVec2(center.x - radius * 0.12f, center.y - radius * 0.08f),
                          ImVec2(center.x + radius * 0.80f, center.y + radius * 0.80f), color, 1.5f, 0, thickness);
    }
    else if (hasKeyword("Window"))
    {
        drawList->AddRect(ImVec2(center.x - radius * 0.82f, center.y - radius * 0.68f),
                          ImVec2(center.x + radius * 0.82f, center.y + radius * 0.68f), color, 2.0f, 0, thickness);
        drawList->AddLine(ImVec2(center.x - radius * 0.82f, center.y - radius * 0.22f),
                          ImVec2(center.x + radius * 0.82f, center.y - radius * 0.22f), color, thickness);
    }
    else if (hasKeyword("Audio"))
    {
        drawList->AddRectFilled(ImVec2(center.x - radius * 0.72f, center.y - radius * 0.28f),
                                ImVec2(center.x - radius * 0.32f, center.y + radius * 0.28f), color);
        drawList->AddTriangleFilled(ImVec2(center.x - radius * 0.40f, center.y),
                                    ImVec2(center.x + radius * 0.08f, center.y - radius * 0.68f),
                                    ImVec2(center.x + radius * 0.08f, center.y + radius * 0.68f), color);
        drawList->PathClear();
        drawList->PathArcTo(ImVec2(center.x + radius * 0.05f, center.y), radius * 0.48f, -0.75f, 0.75f, 8);
        drawList->PathStroke(color, ImDrawFlags_None, thickness * 0.9f);
    }
    else if (hasKeyword("Input"))
    {
        drawList->AddRect(gridPoint(1.5f, 1.5f), gridPoint(14.5f, 14.5f), color, 3.0f, 0, thickness);
        ImVec2 arrow[3] = { gridPoint(5.0f, 9.5f), gridPoint(8.0f, 5.8f), gridPoint(11.0f, 9.5f) };
        drawList->AddPolyline(arrow, 3, color, ImDrawFlags_None, thickness);
        drawList->AddLine(gridPoint(8.0f, 6.2f), gridPoint(8.0f, 11.5f), color, thickness);
    }
    else if (hasKeyword("Screen") || hasKeyword("Time"))
    {
        drawList->AddCircle(center, radius * 0.76f, color, 16, thickness);
        drawList->AddLine(center, ImVec2(center.x, center.y - radius * 0.48f), color, thickness);
        drawList->AddLine(center, ImVec2(center.x + radius * 0.38f, center.y + radius * 0.14f), color, thickness);
    }
    else if (hasKeyword("Textures"))
    {
        drawList->AddRect(ImVec2(center.x - radius * 0.80f, center.y - radius * 0.66f),
                          ImVec2(center.x + radius * 0.80f, center.y + radius * 0.66f), color, 1.5f, 0, thickness);
        ImVec2 peak[4] = {
            ImVec2(center.x - radius * 0.65f, center.y + radius * 0.50f), ImVec2(center.x - radius * 0.15f, center.y - radius * 0.05f),
            ImVec2(center.x + radius * 0.20f, center.y + radius * 0.28f), ImVec2(center.x + radius * 0.62f, center.y - radius * 0.15f)
        };
        drawList->AddPolyline(peak, 4, color, ImDrawFlags_None, thickness * 0.9f);
        drawList->AddCircleFilled(ImVec2(center.x - radius * 0.36f, center.y - radius * 0.28f), radius * 0.16f, color);
    }
    else if (hasKeyword("Camera") || hasKeyword("3D"))
    {
        ImVec2 points[6] = {
            ImVec2(center.x, center.y - radius * 0.82f), ImVec2(center.x + radius * 0.72f, center.y - radius * 0.40f),
            ImVec2(center.x + radius * 0.72f, center.y + radius * 0.40f), ImVec2(center.x, center.y + radius * 0.82f),
            ImVec2(center.x - radius * 0.72f, center.y + radius * 0.40f), ImVec2(center.x - radius * 0.72f, center.y - radius * 0.40f)
        };
        drawList->AddPolyline(points, 6, color, ImDrawFlags_Closed, thickness);
        drawList->AddLine(center, points[1], color, thickness * 0.8f);
        drawList->AddLine(center, points[3], color, thickness * 0.8f);
        drawList->AddLine(center, points[5], color, thickness * 0.8f);
    }
    else if (hasKeyword("Console") || hasKeyword("Notes"))
    {
        ImVec2 chevron[3] = {
            ImVec2(center.x - radius * 0.65f, center.y - radius * 0.42f),
            ImVec2(center.x - radius * 0.15f, center.y),
            ImVec2(center.x - radius * 0.65f, center.y + radius * 0.42f)
        };
        drawList->AddPolyline(chevron, 3, color, ImDrawFlags_None, thickness);
        drawList->AddLine(ImVec2(center.x + radius * 0.05f, center.y + radius * 0.42f),
                          ImVec2(center.x + radius * 0.70f, center.y + radius * 0.42f), color, thickness);
    }
    else if (hasKeyword("Text"))
    {
        drawList->AddLine(ImVec2(center.x, center.y - radius * 0.72f), ImVec2(center.x - radius * 0.58f, center.y + radius * 0.68f), color, thickness);
        drawList->AddLine(ImVec2(center.x, center.y - radius * 0.72f), ImVec2(center.x + radius * 0.58f, center.y + radius * 0.68f), color, thickness);
        drawList->AddLine(ImVec2(center.x - radius * 0.34f, center.y + radius * 0.18f), ImVec2(center.x + radius * 0.34f, center.y + radius * 0.18f), color, thickness);
    }
    else if (hasKeyword("Variables"))
    {
        drawList->AddRect(gridPoint(1.0f, 4.2f), gridPoint(15.0f, 11.8f), color, radius * 0.48f, 0, thickness);
        drawList->AddCircleFilled(gridPoint(5.2f, 8.0f), radius * 0.16f, color);
        drawList->AddLine(gridPoint(8.0f, 8.0f), gridPoint(12.2f, 8.0f), color, thickness);
    }
    else if (hasKeyword("Functions"))
    {
        drawList->AddRectFilled(ImVec2(center.x - radius * 0.74f, center.y - radius * 0.66f),
                                ImVec2(center.x - radius * 0.06f, center.y + radius * 0.04f), color, 2.0f);
        drawList->AddRect(ImVec2(center.x + radius * 0.06f, center.y - radius * 0.04f),
                          ImVec2(center.x + radius * 0.74f, center.y + radius * 0.66f), color, 2.0f, 0, thickness);
    }
    else if (hasKeyword("Structs") || hasKeyword("Enums"))
    {
        drawList->AddRect(gridPoint(1.5f, 2.0f), gridPoint(14.5f, 14.0f), color, 2.0f, 0, thickness);
        drawList->AddLine(gridPoint(1.5f, 6.0f), gridPoint(14.5f, 6.0f), color, thickness);
        drawList->AddLine(gridPoint(6.5f, 6.0f), gridPoint(6.5f, 14.0f), color, thickness);
    }
    else if (hasKeyword("Lists"))
    {
        for (int row = -1; row <= 1; row++)
        {
            float y = center.y + float(row) * radius * 0.50f;
            drawList->AddCircleFilled(ImVec2(center.x - radius * 0.56f, y), thickness * 0.65f, color);
            drawList->AddLine(ImVec2(center.x - radius * 0.18f, y), ImVec2(center.x + radius * 0.74f, y), color, thickness);
        }
    }
    else if (hasKeyword("Advanced"))
    {
        drawList->AddCircle(center, radius * 0.52f, color, 12, thickness);
        for (int index = 0; index < 6; index++)
        {
            float angle = float(index) * 1.0471975f;
            drawList->AddLine(
                ImVec2(center.x + std::cos(angle) * radius * 0.52f, center.y + std::sin(angle) * radius * 0.52f),
                ImVec2(center.x + std::cos(angle) * radius * 0.85f, center.y + std::sin(angle) * radius * 0.85f),
                color, thickness
            );
        }
    }
    else if (hasKeyword("Post-Processing"))
    {
        drawList->AddCircleFilled(gridPoint(8.0f, 8.0f), radius * 0.36f, color);
        for (int index = 0; index < 8; index++)
        {
            float angle = float(index) * 0.785398f;
            drawList->AddLine(
                ImVec2(center.x + std::cos(angle) * radius * 0.54f, center.y + std::sin(angle) * radius * 0.54f),
                ImVec2(center.x + std::cos(angle) * radius * 0.90f, center.y + std::sin(angle) * radius * 0.90f),
                color, thickness
            );
        }
    }
    else if (hasKeyword("Particles"))
    {
        auto drawSpark = [&](float px, float py, float sparkRadius) {
            ImVec2 point = gridPoint(px, py);
            drawList->AddLine(ImVec2(point.x - sparkRadius, point.y), ImVec2(point.x + sparkRadius, point.y), color, thickness * 0.85f);
            drawList->AddLine(ImVec2(point.x, point.y - sparkRadius), ImVec2(point.x, point.y + sparkRadius), color, thickness * 0.85f);
        };
        drawSpark(5.5f, 6.0f, radius * 0.42f);
        drawSpark(12.0f, 4.5f, radius * 0.28f);
        drawSpark(11.0f, 11.5f, radius * 0.34f);
    }
    else
    {
        drawList->AddRectFilled(ImVec2(center.x - radius * 0.5f, center.y - radius * 0.5f),
                                ImVec2(center.x + radius * 0.5f, center.y + radius * 0.5f), color, 2.0f);
    }
}

#pragma region Data Manager Pane & Packs Browser

static std::string makeUniqueDeclName(const EditorState& state, const std::string& prefix)
{
    auto nameExists = [&](const std::string& candidate) {
        for (const auto& [id, block] : state.blocks)
        {
            if ((block.templateId == "cpp.var_typed" || block.templateId == "cpp.global_var" ||
                 block.templateId == "cpp.var_of_type" || block.templateId == "cpp.global_struct_var" ||
                 block.templateId == "cpp.list_create" || block.templateId == "cpp.global_list") &&
                block.slots.size() >= 2 && block.slots[1].literal == candidate)
            {
                return true;
            }
            if ((block.templateId == "raylib.var_color" || block.templateId == "raylib.global_color" ||
                 block.templateId == "cpp.struct" || block.templateId == "cpp.enum" ||
                 block.templateId == "cpp.func_void") &&
                !block.slots.empty() && block.slots[0].literal == candidate)
            {
                return true;
            }
            if (block.templateId == "cpp.func_typed" && block.slots.size() >= 2 && block.slots[1].literal == candidate)
                return true;
        }
        return false;
    };

    int suffix = 1;
    while (nameExists(prefix + std::to_string(suffix)))
        suffix++;
    return prefix + std::to_string(suffix);
}

static void createQuickDeclaration(EditorState& state, const char* templateId,
    const std::string& baseName, const std::vector<std::string>& customArgs, bool)
{
    const BlockTemplate* tpl = findTemplateById(state.blockTemplates, templateId);
    if (!tpl)
        return;

    pushCurrentUndoSnapshot(state);

    // Spawn directly in the center of the visible Canvas viewport
    ImVec2 centerScreen(
        state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
        state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f
    );
    ImVec2 worldCenter = screenToWorld(centerScreen, state);
    float spawnX = worldCenter.x - 100.0f;
    float spawnY = worldCenter.y - 22.0f;

    int newId = spawnBlock(state, *tpl, spawnX, spawnY);
    if (!customArgs.empty())
        setBlockArguments(state, newId, customArgs);

    layoutAllBlocks(state);
    bringStackToFront(state, newId);
    selectSingleBlock(state, newId);
    state.interaction.dynamicSymbolsDirty = true;
    markCodeNeedToUpdate(state);

    if (!baseName.empty())
    {
        state.modals.renameTargetBlockId = newId;
        state.modals.renameOldName       = baseName;
        state.modals.renameNewName       = baseName;
        state.modals.renameSymbolOpen    = true;
    }
}

static bool moveChildBlockInChain(EditorState& state, int containerId, int childId, int delta)
{
    Block* container = findBlock(state, containerId);
    if (!container || container->branches.empty())
        return false;

    std::vector<int> ids;
    int cur   = container->branches[0].firstChildId;
    int guard = 0;
    while (cur != -1 && guard++ <= int(state.blocks.size()) + 1)
    {
        const Block* b = findBlock(state, cur);
        if (!b)
            break;
        ids.push_back(cur);
        cur = b->nextId;
    }

    int idx = -1;
    for (int i = 0; i < int(ids.size()); i++)
        if (ids[i] == childId) { idx = i; break; }

    int targetIdx = idx + delta;
    if (idx < 0 || targetIdx < 0 || targetIdx >= int(ids.size()))
        return false;

    pushCurrentUndoSnapshot(state);
    std::swap(ids[idx], ids[targetIdx]);

    container->branches[0].firstChildId = ids[0];
    for (int i = 0; i < int(ids.size()); i++)
    {
        if (Block* b = findBlock(state, ids[i]))
        {
            b->prevId = (i == 0) ? -1 : ids[i - 1];
            b->nextId = (i + 1 == int(ids.size())) ? -1 : ids[i + 1];
        }
    }

    layoutAllBlocks(state);
    state.interaction.dynamicSymbolsDirty = true;
    markCodeNeedToUpdate(state);
    return true;
}

struct DataDeclEntry
{
    int         blockId = -1;
    int         category = 1; // 1=Var, 2=Color, 3=List, 4=Struct, 5=Enum, 6=Func
    int         priority = 20;
    int         tabOrder = 0;
    float       posY = 0.0f;
    bool        isGlobal = false;
    std::string name;
    std::string badge;
    std::string previewValue;
    std::string scopeLabel;
    SDL_Color   badgeColor{};
    bool        isColor = false;
    SDL_Color   swatch{};
};

// Deletes ONE declaration (plus its own inner children/reporters) while splicing its prev/next siblings together
static void deleteDeclarationOnly(EditorState& state, int declId)
{
    Block* target = findBlock(state, declId);
    if (!target)
        return;

    pushCurrentUndoSnapshot(state);

    int prevId      = target->prevId;
    int nextId      = target->nextId;
    int parentId    = target->parentId;
    int branchIndex = target->parentBranchIndex;

    if (prevId != -1)
    {
        if (Block* prev = findBlock(state, prevId))
            prev->nextId = nextId;
    }
    else if (parentId != -1)
    {
        if (Block* parent = findBlock(state, parentId);
            parent && branchIndex >= 0 && branchIndex < int(parent->branches.size()) &&
            parent->branches[branchIndex].firstChildId == declId)
        {
            parent->branches[branchIndex].firstChildId = nextId;
        }
    }
    if (nextId != -1)
    {
        if (Block* next = findBlock(state, nextId))
            next->prevId = prevId;
    }

    // Collect ONLY this block + its inner branch children & nested reporters (NEVER follow target->nextId!)
    std::vector<int> toDelete;
    auto collectOwned = [&](auto&& self, int id, int depth) -> void {
        if (id == -1 || depth > int(state.blocks.size()) + 1)
            return;
        const Block* b = findBlock(state, id);
        if (!b)
            return;
        toDelete.push_back(id);
        for (const ArgumentSlot& s : b->slots)
            if (s.reporterBlockId != -1)
                self(self, s.reporterBlockId, depth + 1);
        for (const BlockBranch& br : b->branches)
        {
            for (const ArgumentSlot& s : br.slots)
                if (s.reporterBlockId != -1)
                    self(self, s.reporterBlockId, depth + 1);
            int childId = br.firstChildId;
            int guard   = 0;
            while (childId != -1 && guard++ <= int(state.blocks.size()) + 1)
            {
                const Block* child = findBlock(state, childId);
                if (!child)
                    break;
                int childNext = child->nextId;
                self(self, childId, depth + 1);
                childId = childNext;
            }
        }
    };
    collectOwned(collectOwned, declId, 0);

    std::sort(toDelete.begin(), toDelete.end());
    toDelete.erase(std::unique(toDelete.begin(), toDelete.end()), toDelete.end());

    for (int id : toDelete)
    {
        if (id == state.textEdit.editingBlockId)
            stopEditingArgument(state);
        state.blocks.erase(id);
    }
    std::erase_if(state.zOrder, [&](int id) {
        return std::find(toDelete.begin(), toDelete.end(), id) != toDelete.end();
    });

    state.interaction.hoveredBlockId      = -1;
    state.interaction.lastSelectedBlockId = -1;
    state.interaction.selectionDirty      = true;
    state.interaction.dynamicSymbolsDirty = true;
    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
}

static int appendChildToContainer(EditorState& state, int containerId, const char* childTemplateId,
    const std::vector<std::string>& args)
{
    Block* container = findBlock(state, containerId);
    const BlockTemplate* tpl = findTemplateById(state.blockTemplates, childTemplateId);
    if (!container || !tpl)
        return -1;

    pushCurrentUndoSnapshot(state);
    if (container->branches.empty())
        container->branches.resize(1);

    int prevTab = state.activeTabId;
    state.activeTabId = container->tabId;
    int newId = spawnBlock(state, *tpl, container->rect.x + 24.0f, container->rect.y + 44.0f);
    state.activeTabId = prevTab;

    if (!args.empty())
        setBlockArguments(state, newId, args);

    Block* newChild = findBlock(state, newId);
    if (!newChild)
        return -1;
    newChild->tabId             = container->tabId;
    newChild->parentId          = containerId;
    newChild->parentBranchIndex = 0;

    if (container->branches[0].firstChildId == -1)
    {
        container->branches[0].firstChildId = newId;
    }
    else
    {
        int tailId = findLowestInChainId(state, container->branches[0].firstChildId);
        if (Block* tail = findBlock(state, tailId))
        {
            tail->nextId     = newId;
            newChild->prevId = tailId;
        }
    }

    markBlockAndAncestorsDirty(state, containerId);
    layoutAllBlocks(state);
    state.interaction.dynamicSymbolsDirty = true;
    markCodeNeedToUpdate(state);
    return newId;
}

static void duplicateDeclarationWithUniqueName(EditorState& state, const DataDeclEntry& entry)
{
    const Block* src = findBlock(state, entry.blockId);
    if (!src)
        return;

    std::string newName = makeUniqueDeclName(state, entry.name);
    std::vector<std::string> args;
    for (const ArgumentSlot& s : src->slots)
        args.push_back(s.literal);

    int nameSlot = (src->templateId == "cpp.func_typed" ||
                    src->templateId == "cpp.global_var" || src->templateId == "cpp.var_typed" ||
                    src->templateId == "cpp.global_struct_var" || src->templateId == "cpp.var_of_type" ||
                    src->templateId == "cpp.global_list" || src->templateId == "cpp.list_create") ? 1 : 0;
    if (nameSlot < int(args.size()))
        args[nameSlot] = newName;

    createQuickDeclaration(state, src->templateId.c_str(), "", args, entry.isGlobal);

    // Clone inner fields/values for structs and enums
    int dstId = state.interaction.lastSelectedBlockId;
    if (src->kind == BlockKind::Container && !src->branches.empty() && dstId != -1 && dstId != src->id)
    {
        int childId = src->branches[0].firstChildId;
        int guard   = 0;
        while (childId != -1 && guard++ <= int(state.blocks.size()) + 1)
        {
            const Block* ch = findBlock(state, childId);
            if (!ch)
                break;
            std::vector<std::string> chArgs;
            for (const ArgumentSlot& s : ch->slots)
                chArgs.push_back(s.literal);
            appendChildToContainer(state, dstId, ch->templateId.c_str(), chArgs);
            childId = ch->nextId;
        }
    }
}

static bool drawMiniReorderChevron(const char* widgetId, ImDrawList* drawList,
    ImVec2 size, bool pointUp, const CuteeColors& themeColors, float dpiScale)
{
    ImVec2 bMin = ImGui::GetCursorScreenPos();
    ImVec2 bMax(bMin.x + size.x, bMin.y + size.y);
    bool clicked = ImGui::InvisibleButton(widgetId, size);
    bool hovered = ImGui::IsItemHovered();
    bool active  = ImGui::IsItemActive();

    ImU32 fillCol = vec4ToU32(active ? themeColors.buttonActive : (hovered ? themeColors.buttonHovered : themeColors.buttonBg));
    ImU32 iconCol = vec4ToU32(hovered ? themeColors.accent : themeColors.textPrimary);
    drawList->AddRectFilled(bMin, bMax, fillCol, 3.0f * dpiScale);

    float cx = (bMin.x + bMax.x) * 0.5f;
    float cy = (bMin.y + bMax.y) * 0.5f;
    float rx = std::min(size.x, size.y) * 0.24f;
    float ry = std::min(size.x, size.y) * 0.14f;
    float dy = pointUp ? ry : -ry;
    ImVec2 pts[3] = {
        ImVec2(cx - rx, cy + dy),
        ImVec2(cx,      cy - dy),
        ImVec2(cx + rx, cy + dy)
    };
    drawList->AddPolyline(pts, 3, iconCol, ImDrawFlags_None, std::max(1.5f, 1.7f * dpiScale));
    return clicked;
}

static std::vector<std::pair<std::string, std::string>> getStructFieldsForType(const EditorState& state, const std::string& typeName)
{
    std::vector<std::pair<std::string, std::string>> fields;
    if (typeName.empty())
        return fields;

    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b || b->templateId != "cpp.struct" || b->slots.empty() || b->slots[0].literal != typeName)
            continue;
        int childId = b->branches.empty() ? -1 : b->branches[0].firstChildId;
        int guard   = 0;
        while (childId != -1 && guard++ <= int(state.blocks.size()) + 1)
        {
            const Block* f = findBlock(state, childId);
            if (!f)
                break;
            if ((f->templateId == "cpp.struct_field" || f->templateId == "cpp.struct_field_custom") &&
                f->slots.size() >= 2 && !f->slots[1].literal.empty())
            {
                fields.push_back({ f->slots[0].literal, f->slots[1].literal });
            }
            childId = f->nextId;
        }
        break;
    }
    return fields;
}

static void spawnStructFieldGetter(EditorState& state, const std::string& instanceName,
    const std::string& fieldType, const std::string& fieldName)
{
    const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "builtin.var_get");
    if (!tpl)
        return;

    ImVec2 centerScreen(
        state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
        state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f
    );
    ImVec2 worldCenter = screenToWorld(centerScreen, state);
    pushCurrentUndoSnapshot(state);
    int newId = spawnBlock(state, *tpl, worldCenter.x - 45.0f, worldCenter.y - 15.0f);
    if (Block* b = findBlock(state, newId))
    {
        std::string fullName = instanceName + "." + fieldName;
        setBlockArguments(state, newId, { fullName });
        if (fieldType == "bool")            b->returnType = ValueType::Bool;
        else if (fieldType == "std::string") b->returnType = ValueType::String;
        else if (fieldType == "Color")      b->returnType = ValueType::Color;
        else if (fieldType == "Vector2")    b->returnType = ValueType::Vector2;
        else if (fieldType == "Vector3")    b->returnType = ValueType::Vector3;
        else if (fieldType == "Rectangle")  b->returnType = ValueType::Rect;
        else                                b->returnType = ValueType::Number;

        if (fieldType == "int")         b->returnNumericKind = NumericKind::Int;
        else if (fieldType == "float")  b->returnNumericKind = NumericKind::Float;
        else if (fieldType == "double") b->returnNumericKind = NumericKind::Double;

        b->info = "Reads struct field '" + fullName + "' (" + fieldType + ")";
        markBlockAndAncestorsDirty(state, newId);
    }
    layoutAllBlocks(state);
    bringStackToFront(state, newId);
    selectSingleBlock(state, newId);
}

static void spawnStructFieldSetter(EditorState& state, const std::string& instanceName, const std::string& fieldName)
{
    const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.field_assign");
    if (!tpl)
        return;

    ImVec2 centerScreen(
        state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
        state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f
    );
    ImVec2 worldCenter = screenToWorld(centerScreen, state);
    pushCurrentUndoSnapshot(state);
    int newId = spawnBlock(state, *tpl, worldCenter.x - 90.0f, worldCenter.y - 22.0f);
    setBlockArguments(state, newId, { instanceName, fieldName, "=", "0" });
    layoutAllBlocks(state);
    bringStackToFront(state, newId);
    selectSingleBlock(state, newId);
}

static void drawDataManagerPane(EditorState& state)
{
    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale    = ImGui::GetStyle().FontScaleDpi;
    bool isLightTheme = state.theme.baseIsLight;

    // 1. Quick-Create Buttons (wrapping)
    ImGui::TextDisabled("%s", translateText(state, "data.quick_create", "Quick Create:"));
    float availW = ImGui::GetContentRegionAvail().x;
    float rowX   = 0.0f;
    auto quickBtn = [&](const char* label, const char* tplId, const char* prefix, int kind) {
        float w = ImGui::CalcTextSize(label).x + 14.0f * dpiScale;
        if (rowX > 0.0f && rowX + w > availW)
            rowX = 0.0f;
        else if (rowX > 0.0f)
            ImGui::SameLine(0.0f, 4.0f * dpiScale);

        if (ImGui::SmallButton(label))
        {
            std::string name = makeUniqueDeclName(state, prefix);
            if (kind == 1)      createQuickDeclaration(state, tplId, name, { "int", name, "0" }, true);
            else if (kind == 2) createQuickDeclaration(state, tplId, name, { "float", name, "0.0f" }, true);
            else if (kind == 3) createQuickDeclaration(state, tplId, name, { "bool", name, "false" }, true);
            else if (kind == 4) createQuickDeclaration(state, tplId, name, { "std::string", name, "\"\"" }, true);
            else if (kind == 5) createQuickDeclaration(state, tplId, name, { name, "WHITE" }, true);
            else if (kind == 6) createQuickDeclaration(state, tplId, name, { "int", name }, true);
            else if (kind == 7) createQuickDeclaration(state, tplId, name, { name }, true);
            else if (kind == 8) createQuickDeclaration(state, tplId, name, { name }, true);
            else if (kind == 9) createQuickDeclaration(state, tplId, name, { name, "" }, true);
        }
        rowX += w + 4.0f * dpiScale;
    };

    quickBtn("+ int",    "cpp.global_var",      "var",    1);
    quickBtn("+ float",  "cpp.global_var",      "num",    2);
    quickBtn("+ bool",   "cpp.global_var",      "flag",   3);
    quickBtn("+ str",    "cpp.global_var",      "text",   4);
    quickBtn("+ Color",  "raylib.global_color", "color",  5);
    quickBtn("+ List",   "cpp.global_list",     "list",   6);
    quickBtn("+ Struct", "cpp.struct",          "Data",   7);
    quickBtn("+ Enum",   "cpp.enum",            "State",  8);
    quickBtn("+ Func",   "cpp.func_void",       "DoTask", 9);

    ImGui::Spacing();

    // 2. Search box
    float clearW = ImGui::GetFrameHeight();
    ImGui::SetNextItemWidth(std::max(60.0f * dpiScale, ImGui::GetContentRegionAvail().x - clearW - 6.0f * dpiScale));
    ImGui::InputTextWithHint("##DataSearchBox", translateText(state, "data.search_hint", "Filter variables, colors, funcs..."), &state.sidebar.dataSearch);
    ImGui::SameLine(0.0f, 6.0f * dpiScale);
    ImGui::BeginDisabled(state.sidebar.dataSearch.empty());
    if (ImGui::Button("X##ClearDataSearch", ImVec2(clearW, clearW)))
        state.sidebar.dataSearch.clear();
    ImGui::EndDisabled();

    // 3. Filter chips (wrapping)
    static const char* kFilterLabels[7] = { "All", "Vars", "Colors", "Lists", "Structs", "Enums", "Funcs" };
    rowX   = 0.0f;
    availW = ImGui::GetContentRegionAvail().x;
    for (int f = 0; f < 7; f++)
    {
        const char* label = translateText(state, (std::string("data.filter_") + kFilterLabels[f]).c_str(), kFilterLabels[f]);
        float w = ImGui::CalcTextSize(label).x + 14.0f * dpiScale;
        if (rowX > 0.0f && rowX + w > availW)
            rowX = 0.0f;
        else if (rowX > 0.0f)
            ImGui::SameLine(0.0f, 4.0f * dpiScale);

        bool active = (state.sidebar.dataFilter == f);
        ImGui::PushStyleColor(ImGuiCol_Button, active ? themeColors.tabSelected : themeColors.tabBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.tabHovered);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? themeColors.panelHeaderText : themeColors.textDisabled);
        if (ImGui::SmallButton((std::string(label) + "##DataFilter_" + std::to_string(f)).c_str()))
            state.sidebar.dataFilter = f;
        ImGui::PopStyleColor(3);
        rowX += w + 4.0f * dpiScale;
    }

    ImGui::Separator();

    // 4. Collect declarations from live graph
    auto tabOrderOf = [&](int tabId) -> int {
        for (int i = 0; i < int(state.tabs.size()); i++)
            if (state.tabs[i].id == tabId) return i;
        return 0;
    };

    std::vector<DataDeclEntry> entries;
    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (!block)
            continue;

        DataDeclEntry entry;
        entry.blockId    = id;
        entry.isGlobal   = block->isTopLevel;
        entry.priority   = block->topLevelPriority;
        entry.tabOrder   = tabOrderOf(block->tabId);
        entry.posY       = block->rect.y;
        entry.badgeColor = block->color;
        if (const ScriptTab* tab = findTabById(state, block->tabId))
            entry.scopeLabel = block->isTopLevel ? translateText(state, "data.global", "Global") : tab->name;

        const std::string& tid = block->templateId;
        if ((tid == "cpp.global_var" || tid == "cpp.var_typed" ||
             tid == "cpp.global_struct_var" || tid == "cpp.var_of_type") && block->slots.size() >= 3)
        {
            entry.category     = 1;
            entry.name         = block->slots[1].literal;
            entry.badge        = block->slots[0].literal;
            entry.previewValue = block->slots[2].literal;
        }
        else if ((tid == "raylib.global_color" || tid == "raylib.var_color") && block->slots.size() >= 2)
        {
            entry.category     = 2;
            entry.name         = block->slots[0].literal;
            entry.badge        = "clr";
            entry.previewValue = block->slots[1].literal;
            entry.isColor      = tryResolvePillColorSwatch(state, getBlockFieldSpec(state, *block, 1), block->slots[1].literal, entry.swatch);
        }
        else if ((tid == "cpp.global_list" || tid == "cpp.list_create") && block->slots.size() >= 2)
        {
            entry.category     = 3;
            entry.name         = block->slots[1].literal;
            entry.badge        = "lst";
            entry.previewValue = block->slots[0].literal;
        }
        else if (tid == "cpp.struct" && !block->slots.empty())
        {
            entry.category = 4;
            entry.name     = block->slots[0].literal;
            entry.badge    = "struct";
        }
        else if (tid == "cpp.enum" && !block->slots.empty())
        {
            entry.category = 5;
            entry.name     = block->slots[0].literal;
            entry.badge    = "enum";
        }
        else if (block->isFunction && !block->slots.empty())
        {
            entry.category     = 6;
            entry.name         = (tid == "cpp.func_typed" && block->slots.size() >= 2) ? block->slots[1].literal : block->slots[0].literal;
            entry.badge        = "fn";
            entry.previewValue = (tid == "cpp.func_typed" && block->slots.size() >= 3) ? block->slots[2].literal : (block->slots.size() >= 2 ? block->slots[1].literal : "");
        }
        else
        {
            continue;
        }

        if (state.sidebar.dataFilter != 0 && entry.category != state.sidebar.dataFilter)
            continue;
        if (!containsIgnoreCase(entry.name, state.sidebar.dataSearch) &&
            !containsIgnoreCase(entry.badge, state.sidebar.dataSearch))
        {
            continue;
        }
        entries.push_back(std::move(entry));
    }

    std::sort(entries.begin(), entries.end(), [](const DataDeclEntry& a, const DataDeclEntry& b) {
        if (a.isGlobal != b.isGlobal) return a.isGlobal > b.isGlobal;
        if (a.priority != b.priority) return a.priority < b.priority;
        if (a.tabOrder != b.tabOrder) return a.tabOrder < b.tabOrder;
        if (std::abs(a.posY - b.posY) > 0.01f) return a.posY < b.posY;
        return a.blockId < b.blockId;
    });

    // Check drag state BEFORE clearing it at the END of the frame so releasing a drag NEVER jumps the camera!
    const bool dragActiveAtStart = (state.sidebar.dataDragBlockId != -1);
    const bool dragEndedNow      = dragActiveAtStart && !ImGui::IsMouseDown(ImGuiMouseButton_Left);
    const bool blockFocusClick   = dragActiveAtStart || dragEndedNow || state.sidebar.dataDragMoved;

    // Gather type dropdown options for struct fields once per frame
    std::vector<std::string> structTypeChoices = {
        "int", "float", "double", "bool", "std::string",
        "Color", "Vector2", "Vector3", "Rectangle",
        "Texture2D", "Font", "Sound", "Music", "Model"
    };
    for (const std::string& customT : collectDeclaredTypes(state))
    {
        if (std::find(structTypeChoices.begin(), structTypeChoices.end(), customT) == structTypeChoices.end())
            structTypeChoices.push_back(customT);
    }

    ImGui::BeginChild("##DataManagerList", ImVec2(0.0f, 0.0f), false);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImVec2 mouse         = ImGui::GetIO().MousePos;
    int pendingDeleteId  = -1;
    int liveSwapTargetId = -1;
    bool liveSwapAfter   = false;
    int focusOnClickId   = -1;
    int pendingMoveCont  = -1;
    int pendingMoveChild = -1;
    int pendingMoveDelta = 0;

    if (entries.empty())
    {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", translateText(state, "data.empty", "No matching items yet. Use Quick Create above!"));
    }

    for (const DataDeclEntry& entry : entries)
    {
        ImGui::PushID(entry.blockId);

        std::vector<std::pair<std::string, std::string>> instanceFields;
        if (entry.category == 1)
            instanceFields = getStructFieldsForType(state, entry.badge);
        bool isStructInstance = !instanceFields.empty();
        bool isContainerDecl  = (entry.category == 4 || entry.category == 5 || entry.category == 6 || isStructInstance);
        bool isOpen           = isContainerDecl && state.sidebar.dataOpenState[entry.blockId];
        bool isBeingDragged  = (state.sidebar.dataDragBlockId == entry.blockId);

        float cardH   = 34.0f * dpiScale;
        float cardW   = std::max(120.0f * dpiScale, ImGui::GetContentRegionAvail().x);
        ImVec2 rowMin = ImGui::GetCursorScreenPos();
        ImVec2 rowMax(rowMin.x + cardW, rowMin.y + cardH);

        // Header rounding matches Block Templates subfolders (flat bottom when unfolded!)
        ImDrawFlags headerRoundFlags = isOpen ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll;
        ImDrawFlags barRoundFlags    = isOpen ? ImDrawFlags_RoundCornersTopLeft : ImDrawFlags_RoundCornersLeft;

        // Dimmed block-colored card background matching Block Templates category style
        ImVec4 blockVec(entry.badgeColor.r / 255.0f, entry.badgeColor.g / 255.0f, entry.badgeColor.b / 255.0f, 1.0f);
        bool hoverRow = (mouse.x >= rowMin.x && mouse.x <= rowMax.x && mouse.y >= rowMin.y && mouse.y <= rowMax.y);
        float blendAmt = isBeingDragged
            ? (isLightTheme ? 0.36f : 0.50f)
            : (hoverRow ? (isLightTheme ? 0.28f : 0.40f) : (isLightTheme ? 0.22f : 0.36f));
        ImVec4 cardFill = blendVec4(themeColors.windowBg, blockVec, blendAmt);
        drawList->AddRectFilled(rowMin, rowMax, vec4ToU32(cardFill), 6.0f * dpiScale, headerRoundFlags);
        drawList->AddRectFilled(rowMin, ImVec2(rowMin.x + 4.0f * dpiScale, rowMax.y),
                                vec4ToU32(blockVec), 4.0f * dpiScale, barRoundFlags);
        if (isBeingDragged)
            drawList->AddRect(rowMin, rowMax, vec4ToU32(themeColors.accent), 6.0f * dpiScale, headerRoundFlags, 1.5f);
        else if (hoverRow && !dragActiveAtStart)
            drawList->AddRect(rowMin, rowMax, vec4ToU32(withAlpha(themeColors.accent, 0.70f)), 6.0f * dpiScale, headerRoundFlags, 1.0f);

        float leftX = rowMin.x + 8.0f * dpiScale;

        // Fold/Unfold chevron matching Block Templates (> folded, v unfolded)
        if (isContainerDecl)
        {
            float chevBtnW = 18.0f * dpiScale;
            ImGui::SetCursorScreenPos(ImVec2(leftX, rowMin.y + (cardH - chevBtnW) * 0.5f));
            if (ImGui::InvisibleButton("##DataFoldChev", ImVec2(chevBtnW, chevBtnW)))
                state.sidebar.dataOpenState[entry.blockId] = !isOpen;
            bool chevHov  = ImGui::IsItemHovered();
            ImU32 chevCol = vec4ToU32(chevHov ? themeColors.accent : (isLightTheme ? themeColors.textPrimary : hexToVec4(0xFFFFFF)));
            float cx = leftX + chevBtnW * 0.5f;
            float cy = rowMin.y + cardH * 0.5f;
            float cs = 4.2f * dpiScale;
            if (isOpen)
            {
                ImVec2 pts[3] = { ImVec2(cx - cs, cy - cs * 0.45f), ImVec2(cx, cy + cs * 0.55f), ImVec2(cx + cs, cy - cs * 0.45f) };
                drawList->AddPolyline(pts, 3, chevCol, ImDrawFlags_None, std::max(1.5f, 1.8f * dpiScale));
            }
            else
            {
                ImVec2 pts[3] = { ImVec2(cx - cs * 0.45f, cy - cs), ImVec2(cx + cs * 0.55f, cy), ImVec2(cx - cs * 0.45f, cy + cs) };
                drawList->AddPolyline(pts, 3, chevCol, ImDrawFlags_None, std::max(1.5f, 1.8f * dpiScale));
            }
            leftX += chevBtnW + 4.0f * dpiScale;
        }

        // Color swatch picker
        if (entry.isColor)
        {
            float sw = 15.0f * dpiScale;
            ImVec2 swMin(leftX, rowMin.y + (cardH - sw) * 0.5f);
            ImGui::SetCursorScreenPos(swMin);
            if (ImGui::InvisibleButton("##SwatchPick", ImVec2(sw, sw)))
                ImGui::OpenPopup("##DataColorEdit");
            drawList->AddRectFilled(swMin, ImVec2(swMin.x + sw, swMin.y + sw),
                                    IM_COL32(entry.swatch.r, entry.swatch.g, entry.swatch.b, entry.swatch.a), 3.0f * dpiScale);
            drawList->AddRect(swMin, ImVec2(swMin.x + sw, swMin.y + sw), vec4ToU32(themeColors.border), 3.0f * dpiScale);
            leftX += sw + 6.0f * dpiScale;

            if (ImGui::BeginPopup("##DataColorEdit"))
            {
                Block* colorBlock = findBlock(state, entry.blockId);
                if (colorBlock && colorBlock->slots.size() >= 2)
                {
                    float rgba[4] = { entry.swatch.r / 255.0f, entry.swatch.g / 255.0f, entry.swatch.b / 255.0f, entry.swatch.a / 255.0f };
                    if (ImGui::ColorPicker4("##LiveColorPicker", rgba, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_PickerHueWheel))
                    {
                        colorBlock->slots[1].literal       = formatRaylibColorLiteral(rgba);
                        colorBlock->slots[1].shadowLiteral = colorBlock->slots[1].literal;
                        markBlockAndAncestorsDirty(state, colorBlock->id);
                        state.interaction.dynamicSymbolsDirty = true;
                        markCodeNeedToUpdate(state);
                    }
                }
                ImGui::EndPopup();
            }
        }

        // Full-width interactive card body (no R / x clutter — RMB menu has everything!)
        float hitW = std::max(40.0f * dpiScale, (rowMax.x - 6.0f * dpiScale) - leftX);
        ImGui::SetCursorScreenPos(ImVec2(leftX, rowMin.y + 2.0f * dpiScale));
        ImGui::InvisibleButton("##DataCardHit", ImVec2(hitW, cardH - 4.0f * dpiScale));
        bool cardHovered = ImGui::IsItemHovered();
        bool cardActive  = ImGui::IsItemActive();

        if (entry.isGlobal && cardActive && !dragActiveAtStart &&
            ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f))
        {
            state.sidebar.dataDragBlockId     = entry.blockId;
            state.sidebar.dataDragPriority    = entry.priority;
            state.sidebar.dataDragMoved       = false;
            state.sidebar.dataDragHasSnapshot = false;
        }

        // Focus ONLY on a clean non-drag click release
        if (cardHovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !blockFocusClick)
            focusOnClickId = entry.blockId;

        if (cardHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            focusOnClickId = -1;
            ImVec2 centerScreen(state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
                                state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f);
            ImVec2 worldCenter = screenToWorld(centerScreen, state);
            for (const DynamicSymbolItem& sym : state.interaction.dynamicSymbols)
            {
                if (sym.name == entry.name)
                {
                    int spawnedId = spawnDynamicSymbolBlock(state, sym, worldCenter.x - 40.0f, worldCenter.y - 16.0f);
                    layoutAllBlocks(state);
                    selectSingleBlock(state, spawnedId);
                    break;
                }
            }
        }

        if (cardHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            ImGui::OpenPopup("##DataItemContextMenu");

        if (ImGui::BeginPopup("##DataItemContextMenu"))
        {
            if (ImGui::MenuItem(translateText(state, "data.ctx_jump", "Jump to Block on Canvas")))
                focusOnClickId = entry.blockId;
            if (ImGui::MenuItem(translateText(state, "data.ctx_rename", "Rename Everywhere...")))
            {
                state.modals.renameTargetBlockId = entry.blockId;
                state.modals.renameOldName       = entry.name;
                state.modals.renameNewName       = entry.name;
                state.modals.renameSymbolOpen    = true;
            }
            if (ImGui::MenuItem(translateText(state, "data.ctx_spawn_ref", "Spawn Getter / Caller")))
            {
                ImVec2 centerScreen(state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
                                    state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f);
                ImVec2 worldCenter = screenToWorld(centerScreen, state);
                for (const DynamicSymbolItem& sym : state.interaction.dynamicSymbols)
                {
                    if (sym.name == entry.name)
                    {
                        int spawnedId = spawnDynamicSymbolBlock(state, sym, worldCenter.x - 40.0f, worldCenter.y - 16.0f);
                        layoutAllBlocks(state);
                        selectSingleBlock(state, spawnedId);
                        break;
                    }
                }
            }
            if (ImGui::MenuItem(translateText(state, "data.ctx_duplicate", "Duplicate Declaration")))
                duplicateDeclarationWithUniqueName(state, entry);

            ImGui::Separator();

            if (ImGui::MenuItem(translateText(state, "data.ctx_copy_name", "Copy Name")))
                ImGui::SetClipboardText(entry.name.c_str());
            if (ImGui::MenuItem(translateText(state, "data.ctx_copy_cpp", "Copy C++ Declaration")))
            {
                if (const Block* b = findBlock(state, entry.blockId))
                    ImGui::SetClipboardText(getBlockFullCppText(state, *b).c_str());
            }

            if (isContainerDecl)
            {
                ImGui::Separator();
                if (ImGui::MenuItem(isOpen ? translateText(state, "data.ctx_fold", "Fold") : translateText(state, "data.ctx_unfold", "Unfold")))
                    state.sidebar.dataOpenState[entry.blockId] = !isOpen;
                if (entry.category == 4 && ImGui::MenuItem(translateText(state, "data.add_field", "+ Field")))
                {
                    state.sidebar.dataOpenState[entry.blockId] = true;
                    appendChildToContainer(state, entry.blockId, "cpp.struct_field", { "float", makeUniqueDeclName(state, "field"), "0" });
                }
                if (entry.category == 5 && ImGui::MenuItem(translateText(state, "data.add_enum_val", "+ Value")))
                {
                    state.sidebar.dataOpenState[entry.blockId] = true;
                    appendChildToContainer(state, entry.blockId, "cpp.enum_value", { makeUniqueDeclName(state, "STATE_") });
                }
            }

            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, themeColors.statusError);
            if (ImGui::MenuItem(translateText(state, "data.ctx_delete", "Delete Declaration")))
                pendingDeleteId = entry.blockId;
            ImGui::PopStyleColor();
            ImGui::EndPopup();
        }

        // Detect live swap target while dragging a global card vertically
        if (state.sidebar.dataDragBlockId != -1 &&
            state.sidebar.dataDragBlockId != entry.blockId &&
            entry.isGlobal &&
            entry.priority == state.sidebar.dataDragPriority &&
            mouse.y >= rowMin.y && mouse.y <= rowMax.y)
        {
            liveSwapTargetId = entry.blockId;
            liveSwapAfter    = (mouse.y > (rowMin.y + rowMax.y) * 0.5f);
        }

        // Draw crisp badge + name + subtle scope pill
        ImU32 mainTextCol = isLightTheme ? vec4ToU32(themeColors.textPrimary) : hexToU32(0xFFFFFF);
        std::string badgeText = "[" + entry.badge + "] ";
        float textY = rowMin.y + (cardH - ImGui::GetTextLineHeight()) * 0.5f;
        drawList->AddText(ImVec2(leftX, textY), vec4ToU32(withAlpha(isLightTheme ? themeColors.textPrimary : hexToVec4(0xFFFFFF), 0.72f)), badgeText.c_str());
        float nameX = leftX + ImGui::CalcTextSize(badgeText.c_str()).x;
        drawList->AddText(ImVec2(nameX, textY), mainTextCol, entry.name.c_str());

        if (!entry.scopeLabel.empty())
        {
            float sw = ImGui::CalcTextSize(entry.scopeLabel.c_str()).x;
            float sx = rowMax.x - sw - 10.0f * dpiScale;
            if (sx > nameX + ImGui::CalcTextSize(entry.name.c_str()).x + 10.0f * dpiScale)
                drawList->AddText(ImVec2(sx, textY), vec4ToU32(withAlpha(isLightTheme ? themeColors.textPrimary : hexToVec4(0xFFFFFF), 0.55f)), entry.scopeLabel.c_str());
        }

        // Register exact row bounds with ImGui (zero boundary assertions!)
        ImGui::SetCursorScreenPos(rowMin);
        ImGui::Dummy(ImVec2(cardW, cardH));

        // Expanded subfolder-styled body for structs, enums, and functions (matches Block Templates!)
        if (isOpen)
        {
            Block* container = findBlock(state, entry.blockId);
            if (container)
            {
                ImVec2 bodyMin(rowMin.x, rowMax.y);
                ImDrawListSplitter splitter;
                splitter.Split(drawList, 2);
                splitter.SetCurrentChannel(drawList, 1);

                ImGui::Dummy(ImVec2(1.0f, 6.0f * dpiScale));
                ImGui::Indent(10.0f * dpiScale);
                float bodyContentRightPad = 8.0f * dpiScale;

                if (entry.category == 4) // Struct fields
                {
                    int childId = container->branches.empty() ? -1 : container->branches[0].firstChildId;
                    int guard   = 0;
                    while (childId != -1 && guard++ <= int(state.blocks.size()) + 1)
                    {
                        Block* field = findBlock(state, childId);
                        if (!field)
                            break;
                        int nextChild = field->nextId;
                        ImGui::PushID(childId);
                        if (field->slots.size() >= 3)
                        {
                            float rowH   = ImGui::GetFrameHeight();
                            float innerW = std::max(80.0f * dpiScale, ImGui::GetContentRegionAvail().x - bodyContentRightPad);
                            float moveW  = rowH;
                            float rightW = moveW * 2.0f + 4.0f * dpiScale;
                            float colW   = std::max(34.0f * dpiScale, (innerW - rightW - 10.0f * dpiScale) / 3.0f);

                            // Quick type dropdown
                            ImGui::SetNextItemWidth(colW);
                            if (ImGui::BeginCombo("##FT", field->slots[0].literal.c_str(), ImGuiComboFlags_NoArrowButton))
                            {
                                for (const std::string& typeOpt : structTypeChoices)
                                {
                                    bool sel = (field->slots[0].literal == typeOpt);
                                    if (ImGui::Selectable(typeOpt.c_str(), sel))
                                    {
                                        pushCurrentUndoSnapshot(state);
                                        field->slots[0].literal       = typeOpt;
                                        field->slots[0].shadowLiteral = typeOpt;
                                        markBlockAndAncestorsDirty(state, childId);
                                        state.interaction.dynamicSymbolsDirty = true;
                                        markCodeNeedToUpdate(state);
                                    }
                                    if (sel)
                                        ImGui::SetItemDefaultFocus();
                                }
                                ImGui::EndCombo();
                            }

                            ImGui::SameLine(0.0f, 3.0f * dpiScale);
                            ImGui::SetNextItemWidth(colW);
                            if (ImGui::InputText("##FN", &field->slots[1].literal))
                            {
                                field->slots[1].shadowLiteral = field->slots[1].literal;
                                markBlockAndAncestorsDirty(state, childId);
                                state.interaction.dynamicSymbolsDirty = true;
                                markCodeNeedToUpdate(state);
                            }

                            ImGui::SameLine(0.0f, 3.0f * dpiScale);
                            ImGui::SetNextItemWidth(colW);
                            if (ImGui::InputText("##FV", &field->slots[2].literal))
                            {
                                field->slots[2].shadowLiteral = field->slots[2].literal;
                                markBlockAndAncestorsDirty(state, childId);
                                state.interaction.dynamicSymbolsDirty = true;
                                markCodeNeedToUpdate(state);
                            }

                            ImGui::SameLine(0.0f, 4.0f * dpiScale);
                            if (drawMiniReorderChevron("##FUp", drawList, ImVec2(moveW, rowH), true, themeColors, dpiScale))
                            {
                                pendingMoveCont  = entry.blockId;
                                pendingMoveChild = childId;
                                pendingMoveDelta = -1;
                            }
                            ImGui::SameLine(0.0f, 2.0f * dpiScale);
                            if (drawMiniReorderChevron("##FDn", drawList, ImVec2(moveW, rowH), false, themeColors, dpiScale))
                            {
                                pendingMoveCont  = entry.blockId;
                                pendingMoveChild = childId;
                                pendingMoveDelta = 1;
                            }

                            if (ImGui::BeginPopupContextItem("##FieldCtx"))
                            {
                                if (ImGui::MenuItem(translateText(state, "data.del_field", "Delete Field")))
                                    pendingDeleteId = childId;
                                ImGui::EndPopup();
                            }
                        }
                        ImGui::PopID();
                        childId = nextChild;
                    }
                    if (ImGui::SmallButton(translateText(state, "data.add_field", "+ Field")))
                        appendChildToContainer(state, entry.blockId, "cpp.struct_field", { "float", makeUniqueDeclName(state, "field"), "0" });
                }
                else if (entry.category == 5) // Enum values
                {
                    int childId = container->branches.empty() ? -1 : container->branches[0].firstChildId;
                    int guard   = 0;
                    while (childId != -1 && guard++ <= int(state.blocks.size()) + 1)
                    {
                        Block* ev = findBlock(state, childId);
                        if (!ev)
                            break;
                        int nextChild = ev->nextId;
                        ImGui::PushID(childId);
                        if (!ev->slots.empty())
                        {
                            float rowH   = ImGui::GetFrameHeight();
                            float moveW  = rowH;
                            float rightW = moveW * 2.0f + 4.0f * dpiScale;
                            float textW  = std::max(60.0f * dpiScale, ImGui::GetContentRegionAvail().x - bodyContentRightPad - rightW - 4.0f * dpiScale);
                            ImGui::SetNextItemWidth(textW);
                            if (ImGui::InputText("##EV", &ev->slots[0].literal))
                            {
                                ev->slots[0].shadowLiteral = ev->slots[0].literal;
                                markBlockAndAncestorsDirty(state, childId);
                                state.interaction.dynamicSymbolsDirty = true;
                                markCodeNeedToUpdate(state);
                            }
                            ImGui::SameLine(0.0f, 4.0f * dpiScale);
                            if (drawMiniReorderChevron("##EUp", drawList, ImVec2(moveW, rowH), true, themeColors, dpiScale))
                            {
                                pendingMoveCont  = entry.blockId;
                                pendingMoveChild = childId;
                                pendingMoveDelta = -1;
                            }
                            ImGui::SameLine(0.0f, 2.0f * dpiScale);
                            if (drawMiniReorderChevron("##EDn", drawList, ImVec2(moveW, rowH), false, themeColors, dpiScale))
                            {
                                pendingMoveCont  = entry.blockId;
                                pendingMoveChild = childId;
                                pendingMoveDelta = 1;
                            }
                            if (ImGui::BeginPopupContextItem("##EnumValCtx"))
                            {
                                if (ImGui::MenuItem(translateText(state, "data.del_enum_val", "Delete Value")))
                                    pendingDeleteId = childId;
                                ImGui::EndPopup();
                            }
                        }
                        ImGui::PopID();
                        childId = nextChild;
                    }
                    if (ImGui::SmallButton(translateText(state, "data.add_enum_val", "+ Value")))
                        appendChildToContainer(state, entry.blockId, "cpp.enum_value", { makeUniqueDeclName(state, "STATE_") });
                }
                else if (entry.category == 6) // Function parameters
                {
                    int paramSlot = (container->templateId == "cpp.func_typed") ? 2 : 1;
                    if (paramSlot < int(container->slots.size()))
                    {
                        ImGui::TextDisabled("%s", translateText(state, "data.func_params", "Parameters:"));
                        ImGui::SetNextItemWidth(std::max(80.0f * dpiScale, ImGui::GetContentRegionAvail().x - bodyContentRightPad));
                        if (ImGui::InputText("##FnParams", &container->slots[paramSlot].literal))
                        {
                            container->slots[paramSlot].shadowLiteral = container->slots[paramSlot].literal;
                            markBlockAndAncestorsDirty(state, container->id);
                            state.interaction.dynamicSymbolsDirty = true;
                            markCodeNeedToUpdate(state);
                        }
                    }
                }
                else if (isStructInstance) // Quick getter/setter spawner for struct instance fields (e.g. whiskers.speed)
                {
                    for (std::size_t fi = 0; fi < instanceFields.size(); fi++)
                    {
                        const std::string& fType = instanceFields[fi].first;
                        const std::string& fName = instanceFields[fi].second;
                        std::string fullName     = entry.name + "." + fName;
                        ImGui::PushID(int(fi));

                        float rowH   = ImGui::GetFrameHeight();
                        float addW   = 24.0f * dpiScale;
                        float innerW = std::max(80.0f * dpiScale, ImGui::GetContentRegionAvail().x - bodyContentRightPad - addW - 4.0f * dpiScale);
                        std::string rowLabel = "[" + fType + "] " + fullName;
                        if (ImGui::Selectable(rowLabel.c_str(), false, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(innerW, rowH)))
                        {
                            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                                spawnStructFieldGetter(state, entry.name, fType, fName);
                        }
                        if (ImGui::BeginPopupContextItem("##InstFieldCtx"))
                        {
                            if (ImGui::MenuItem(("Spawn Getter (" + fullName + ")").c_str()))
                                spawnStructFieldGetter(state, entry.name, fType, fName);
                            if (ImGui::MenuItem(("Spawn Setter (" + fullName + " = ...)").c_str()))
                                spawnStructFieldSetter(state, entry.name, fName);
                            if (ImGui::MenuItem("Copy Name"))
                                ImGui::SetClipboardText(fullName.c_str());
                            ImGui::EndPopup();
                        }

                        ImGui::SameLine(0.0f, 4.0f * dpiScale);
                        if (ImGui::Button("+##SpawnGF", ImVec2(addW, rowH)))
                            spawnStructFieldGetter(state, entry.name, fType, fName);
                        if (ImGui::IsItemHovered())
                            showCuteTooltip(("Spawn " + fullName + " getter on Canvas").c_str());

                        ImGui::PopID();
                    }
                }

                ImGui::Unindent(10.0f * dpiScale);
                ImGui::Dummy(ImVec2(1.0f, 8.0f * dpiScale));
                float bodyEndY = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y;

                ImVec4 bodyBg = blendVec4(themeColors.windowBg, blockVec, isLightTheme ? 0.10f : 0.16f);
                splitter.SetCurrentChannel(drawList, 0);
                drawList->AddRectFilled(bodyMin, ImVec2(bodyMin.x + cardW, bodyEndY), vec4ToU32(bodyBg), 6.0f * dpiScale, ImDrawFlags_RoundCornersBottom);
                drawList->AddRectFilled(bodyMin, ImVec2(bodyMin.x + 4.0f * dpiScale, bodyEndY), vec4ToU32(withAlpha(blockVec, 0.65f)), 4.0f * dpiScale, ImDrawFlags_RoundCornersBottomLeft);
                splitter.Merge(drawList);

                ImGui::Dummy(ImVec2(1.0f, 2.0f * dpiScale));
            }
        }

        ImGui::PopID();
    }

    if (liveSwapTargetId != -1 && state.sidebar.dataDragBlockId != -1)
    {
        if (!state.sidebar.dataDragHasSnapshot)
        {
            pushCurrentUndoSnapshot(state);
            state.sidebar.dataDragHasSnapshot = true;
        }
        if (reorderTopLevelDeclaration(state, state.sidebar.dataDragBlockId, liveSwapTargetId, liveSwapAfter, false))
            state.sidebar.dataDragMoved = true;
    }

    if (pendingMoveCont != -1 && pendingMoveChild != -1)
        moveChildBlockInChain(state, pendingMoveCont, pendingMoveChild, pendingMoveDelta);

    // Clear drag state AFTER the loop so releasing a drag never triggers a focus click!
    if (dragEndedNow)
    {
        state.sidebar.dataDragBlockId     = -1;
        state.sidebar.dataDragPriority    = 0;
        state.sidebar.dataDragMoved       = false;
        state.sidebar.dataDragHasSnapshot = false;
    }

    if (focusOnClickId != -1)
        focusCanvasOnBlock(state, focusOnClickId);

    if (pendingDeleteId != -1)
        deleteDeclarationOnly(state, pendingDeleteId);

    ImGui::EndChild();
}

static void drawRenameSymbolModal(EditorState& state)
{
    if (!state.modals.renameSymbolOpen)
        return;

    if (!ImGui::IsPopupOpen("RenameSymbolModal"))
        ImGui::OpenPopup("RenameSymbolModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(400.0f * dpiScale, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * dpiScale, 14.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    if (ImGui::BeginPopupModal("RenameSymbolModal", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(themeColors.accent, "%s", translateText(state, "data.rename_title", "Rename Everywhere"));
        ImGui::TextDisabled("%s %s", translateText(state, "data.rename_from", "Current name:"), state.modals.renameOldName.c_str());
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        bool submitted = ImGui::InputText("##NewSymbolName", &state.modals.renameNewName, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
        if (ImGui::Button(translateText(state, "vk.ok", "OK"), ImVec2(110.0f * dpiScale, 30.0f * dpiScale)) || submitted)
        {
            int count = renameSymbolEverywhere(state, state.modals.renameTargetBlockId, state.modals.renameOldName, state.modals.renameNewName);
            state.status.text      = "Renamed '" + state.modals.renameOldName + "' -> '" + state.modals.renameNewName + "' (" + std::to_string(count) + " places)";
            state.status.isError   = false;
            state.status.timestamp = SDL_GetTicks();
            state.modals.renameSymbolOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button(translateText(state, "setup.cancel", "Cancel"), ImVec2(110.0f * dpiScale, 30.0f * dpiScale)) || canEscapeCloseCurrentModal())
        {
            state.modals.renameSymbolOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
}

static void drawPacksBrowserModal(EditorState& state)
{
    if (!state.modals.packsBrowserOpen)
        return;

    if (!ImGui::IsPopupOpen("PacksBrowserModal"))
        ImGui::OpenPopup("PacksBrowserModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(580.0f * dpiScale, 460.0f * dpiScale), ImGuiCond_Appearing);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * dpiScale, 14.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    bool keepOpen = true;
    if (ImGui::BeginPopupModal("PacksBrowserModal", &keepOpen, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::TextColored(themeColors.accent, "%s", translateText(state, "packs.browser_title", "Installed Block Packs"));
        ImGui::TextDisabled("%s", translateText(state, "packs.browser_sub", "Browse pack descriptions, SDK requirements, and jump straight to their blocks."));
        ImGui::Separator();

        float listH = std::max(120.0f * dpiScale, ImGui::GetContentRegionAvail().y - 42.0f * dpiScale);
        ImGui::BeginChild("##PacksCardsScroll", ImVec2(0.0f, listH), false);

        for (const BlockPack& pack : state.packs)
        {
            int blockCount = 0;
            for (const BlockTemplate& tpl : state.blockTemplates)
                if (tpl.packId == pack.id && tpl.id != "builtin.var_get")
                    blockCount++;

            ImGui::PushID(pack.id.c_str());
            ImGui::PushStyleColor(ImGuiCol_ChildBg, themeColors.frameBg);
            ImGui::BeginChild("##PackCard", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders);
            ImGui::TextColored(themeColors.accent, "%s", translatePackName(state, pack.id, pack.name).c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("v%s  |  %d blocks", pack.version.c_str(), blockCount);
            if (!pack.description.empty())
                ImGui::TextWrapped("%s", pack.description.c_str());
            if (!pack.requiredSdks.empty())
            {
                std::string sdkList = "SDK: ";
                for (std::size_t i = 0; i < pack.requiredSdks.size(); i++)
                {
                    if (i > 0) sdkList += ", ";
                    sdkList += pack.requiredSdks[i].displayName;
                }
                ImGui::TextDisabled("%s", sdkList.c_str());
            }
            if (ImGui::SmallButton(translateText(state, "packs.show_blocks", "Show These Blocks")))
            {
                state.sidebar.activeLeftTab    = 0;
                state.sidebar.activePackFilter = pack.id;
                state.modals.packsBrowserOpen  = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndChild();
            ImGui::PopStyleColor();
            ImGui::Spacing();
            ImGui::PopID();
        }

        ImGui::EndChild();
        ImGui::Separator();

        if (ImGui::Button(translateText(state, "sidebar.open_packs", "Open packs/ Folder")))
            openFolderInOs(findAppRootDir() / "packs");

        const char* closeLabel = translateText(state, "details.close", "Close");
        float closeW = std::max(90.0f * dpiScale, ImGui::CalcTextSize(closeLabel).x + 22.0f * dpiScale);
        ImGui::SameLine(ImGui::GetWindowWidth() - closeW - 16.0f * dpiScale);
        if (ImGui::Button(closeLabel, ImVec2(closeW, 0.0f)) || canEscapeCloseCurrentModal())
        {
            state.modals.packsBrowserOpen = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
    if (!keepOpen)
        state.modals.packsBrowserOpen = false;
}

#pragma endregion

static void drawTemplateSidebar(EditorState& state)
{
    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale    = ImGui::GetStyle().FontScaleDpi;
    bool isLightTheme = state.theme.baseIsLight;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * dpiScale, 8.0f * dpiScale));
    ImGui::Begin("Block Templates", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    ImVec2 windowPos  = ImGui::GetWindowPos();
    ImVec2 windowSize = ImGui::GetWindowSize();
    state.interaction.templatePaneRect = ImVec4(windowPos.x, windowPos.y, windowPos.x + windowSize.x, windowPos.y + windowSize.y);

    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && io.KeyCtrl && std::abs(io.MouseWheel) > 0.001f)
    {
        state.sidebar.templateScale = std::clamp(state.sidebar.templateScale + io.MouseWheel * 0.1f, 0.6f, 2.0f);
        io.MouseWheel = 0.0f;
    }
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        ImGui::SetWindowFocus();
    }

    // Compact segmented toggle: Blocks (new templates) | Data (existing variables, colors, structs, funcs)
    {
        float availW   = ImGui::GetContentRegionAvail().x;
        float halfW    = (availW - 4.0f * dpiScale) * 0.5f;
        float toggleH  = ImGui::GetFrameHeight();
        bool onBlocks  = (state.sidebar.activeLeftTab == 0);

        ImGui::PushStyleColor(ImGuiCol_Button, onBlocks ? themeColors.toggleActiveBg : themeColors.tabBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, onBlocks ? themeColors.toggleActiveHovered : themeColors.tabHovered);
        if (ImGui::Button(translateText(state, "sidebar.tab_blocks", "Blocks"), ImVec2(halfW, toggleH)))
            state.sidebar.activeLeftTab = 0;
        ImGui::PopStyleColor(2);

        ImGui::SameLine(0.0f, 4.0f * dpiScale);
        ImGui::PushStyleColor(ImGuiCol_Button, !onBlocks ? themeColors.toggleActiveBg : themeColors.tabBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, !onBlocks ? themeColors.toggleActiveHovered : themeColors.tabHovered);
        if (ImGui::Button(translateText(state, "sidebar.tab_data", "Data"), ImVec2(halfW, toggleH)))
            state.sidebar.activeLeftTab = 1;
        ImGui::PopStyleColor(2);
    }
    ImGui::Spacing();

    if (state.sidebar.activeLeftTab == 1)
    {
        drawDataManagerPane(state);
        ImGui::End();
        return;
    }

    float clearButtonW = ImGui::GetFrameHeight();
    float searchWidth  = std::max(60.0f * dpiScale, ImGui::GetContentRegionAvail().x - clearButtonW - 6.0f * dpiScale);
    float searchHeight = ImGui::GetFrameHeight();

    bool editingSearch = (state.textEdit.activeTarget == ActiveTextTarget::TemplateSearch);
    if (editingSearch)
    {
        if (state.textEdit.editingJustStarted)
        {
            state.textEdit.editingJustStarted = false;
            ensurePillTextInputActive();
        }
        else
        {
            bool keyboardEdited = false, closeRequested = false;
            int tabDirection = 0;
            handleActivePillKeyboardInput(
                state.textEdit.fieldPopup, state.sidebar.templateSearch, state.textEdit.maxTextUndoSteps,
                keyboardEdited, closeRequested, tabDirection
            );
            if (closeRequested)
                stopEditingArgument(state);
        }
    }

    ReadoutStyle searchStyle;
    searchStyle.font              = state.uiFont;
    searchStyle.fontSize          = ImGui::GetFontSize();
    searchStyle.paddingX          = 8.0f * dpiScale;
    searchStyle.rounding          = 0.0f;
    searchStyle.backgroundColor   = vec4ToU32(themeColors.frameBg);
    searchStyle.borderColor       = vec4ToU32(editingSearch ? themeColors.accent : themeColors.border);
    searchStyle.activeBorderColor = vec4ToU32(themeColors.accent);
    searchStyle.textColor         = vec4ToU32(themeColors.textPrimary);
    searchStyle.selectionColor    = vec4ToU32(themeColors.pillSelectionBg);
    searchStyle.caretColor        = vec4ToU32(themeColors.pillCaret);
    searchStyle.placeholderColor  = vec4ToU32(themeColors.textDisabled);
    searchStyle.emptyPlaceholder  = translateText(state, "sidebar.search_hint", "Search blocks...");
    searchStyle.showCaret         = editingSearch;

    float dummyScroll = 0.0f;
    FieldPopupState& activeReadoutState = editingSearch ? state.textEdit.fieldPopup : state.textEdit.idleSearchReadout;
    if (!editingSearch)
    {
        state.textEdit.idleSearchReadout.cursorPosition  = -1;
        state.textEdit.idleSearchReadout.selectionAnchor = -1;
    }

    bool searchHovered = false, searchActive = false;
    ImVec2 searchMin = ImGui::GetCursorScreenPos();
    ImVec2 searchMax(searchMin.x + searchWidth, searchMin.y + searchHeight);

    state.tutorial.searchBarRect = ImVec4(searchMin.x, searchMin.y, searchMax.x, searchMax.y);

    drawInteractiveReadout(
        activeReadoutState, "##TemplateSearchBox", ImVec2(searchWidth, searchHeight), state.sidebar.templateSearch,
        editingSearch ? state.textEdit.fieldPopup.readoutScrollX : dummyScroll,
        searchStyle, searchHovered, searchActive, editingSearch
    );

    if (!editingSearch && searchHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        stopEditingArgument(state);
        state.textEdit.activeTarget                    = ActiveTextTarget::TemplateSearch;
        state.textEdit.editingJustStarted              = true;
        state.textEdit.fieldPopup                      = FieldPopupState{};
        state.textEdit.fieldPopup.justOpened           = true;
        state.textEdit.fieldPopup.anchorMin            = searchMin;
        state.textEdit.fieldPopup.anchorMax            = searchMax;
        state.textEdit.fieldPopup.placeBesidePanel     = true;
        state.textEdit.fieldPopup.avoidRect            = state.interaction.templatePaneRect;
        state.textEdit.fieldPopup.pillClickedThisFrame = true;
        state.textEdit.fieldPopup.cursorPosition       = int(state.sidebar.templateSearch.size());
        state.textEdit.fieldPopup.selectionAnchor      = state.textEdit.fieldPopup.cursorPosition;
        state.textEdit.fieldPopup.lastEditTime         = ImGui::GetTime();
        ensurePillTextInputActive();
    }
    if (editingSearch)
        state.textEdit.fieldPopup.pillHovered = searchHovered || searchActive;

    ImGui::SameLine(0.0f, 6.0f * dpiScale);
    ImGui::BeginDisabled(state.sidebar.templateSearch.empty());
    if (ImGui::Button("X##ClearTemplateSearch", ImVec2(clearButtonW, searchHeight)))
    {
        state.sidebar.templateSearch.clear();
        state.textEdit.fieldPopup.cursorPosition       = 0;
        state.textEdit.fieldPopup.selectionAnchor      = 0;
        state.textEdit.fieldPopup.pillClickedThisFrame = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        showCuteTooltip(translateText(state, "sidebar.clear_search", "Clear Search"));

    // Wrapping Pack Filter Chip Grid + Packs Browser button (zero horizontal scrolling!)
    {
        float chipH         = ImGui::GetFrameHeight();
        float availW        = ImGui::GetContentRegionAvail().x;
        float rowX          = 0.0f;
        ImVec2 packBarStart = ImGui::GetCursorScreenPos();
        ImVec2 packBarMax   = packBarStart;

        auto drawFilterChip = [&](const char* label, const std::string& packId) {
            bool isAll    = packId.empty();
            bool selected = isAll ? state.sidebar.activePackFilter.empty() : (state.sidebar.activePackFilter == packId);
            float buttonW = ImGui::CalcTextSize(label).x + 16.0f * dpiScale;
            if (rowX > 0.0f && rowX + buttonW > availW)
                rowX = 0.0f;
            else if (rowX > 0.0f)
                ImGui::SameLine(0.0f, 4.0f * dpiScale);

            ImGui::PushStyleColor(ImGuiCol_Button, selected ? themeColors.tabSelected : themeColors.tabBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.tabHovered);
            ImGui::PushStyleColor(ImGuiCol_Text, selected ? themeColors.panelHeaderText : themeColors.textDisabled);
            std::string chipId = std::string(label) + "##PackChip_" + (isAll ? "All" : packId);
            if (ImGui::Button(chipId.c_str(), ImVec2(buttonW, chipH)))
            {
                if (isAll)
                    state.sidebar.activePackFilter.clear();
                else
                    state.sidebar.activePackFilter = (state.sidebar.activePackFilter == packId) ? "" : packId;
            }
            ImGui::PopStyleColor(3);
            ImVec2 rMax = ImGui::GetItemRectMax();
            packBarMax.x = std::max(packBarMax.x, rMax.x);
            packBarMax.y = std::max(packBarMax.y, rMax.y);
            rowX += buttonW + 4.0f * dpiScale;
        };

        drawFilterChip(translateText(state, "sidebar.all", "All"), "");
        for (const BlockPack& pack : state.packs)
            drawFilterChip(translatePackName(state, pack.id, pack.name).c_str(), pack.id);

        const char* packsBtnLabel = translateText(state, "sidebar.packs_btn", "Packs...");
        float packsBtnW = ImGui::CalcTextSize(packsBtnLabel).x + 16.0f * dpiScale;
        if (rowX > 0.0f && rowX + packsBtnW > availW)
            rowX = 0.0f;
        else if (rowX > 0.0f)
            ImGui::SameLine(0.0f, 4.0f * dpiScale);
        if (ImGui::Button(packsBtnLabel, ImVec2(packsBtnW, chipH)))
            state.modals.packsBrowserOpen = true;
        ImVec2 rMax = ImGui::GetItemRectMax();
        packBarMax.x = std::max(packBarMax.x, rMax.x);
        packBarMax.y = std::max(packBarMax.y, rMax.y);

        state.tutorial.packFilterRect = ImVec4(packBarStart.x, packBarStart.y, packBarMax.x, packBarMax.y);
    }

    ImGui::Spacing();

    std::string modePrefix = (state.settings.editorMode == EditorMode::Easy) ? "easy:" : "real:";
    std::string viewKey    = modePrefix + (state.sidebar.activePackFilter.empty() ? "__ALL__" : state.sidebar.activePackFilter);
    if (state.sidebar.previousViewKey != viewKey)
    {
        state.sidebar.previousViewKey     = viewKey;
        state.sidebar.restoreScrollFrames = 2;
    }

    ImGuiWindowFlags listFlags = ImGuiWindowFlags_HorizontalScrollbar | (io.KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : 0);
    ImGui::BeginChild("##TemplateScrollList", ImVec2(0.0f, 0.0f), false, listFlags);

    ImVec2 scrollChildPos = ImGui::GetWindowPos();
    ImVec2 scrollChildSize = ImGui::GetWindowSize();
    state.tutorial.highlightTemplateRect = {};

    if (state.sidebar.restoreScrollFrames > 0)
    {
        float targetY = 0.0f;
        if (auto iterator = state.sidebar.templateScrollPositions.find(viewKey); iterator != state.sidebar.templateScrollPositions.end())
            targetY = iterator->second;
        ImGui::SetScrollY(std::clamp(targetY, 0.0f, ImGui::GetScrollMaxY()));
        state.sidebar.restoreScrollFrames--;
    }
    else if (state.sidebar.templateSearch.empty())
    {
        state.sidebar.templateScrollPositions[viewKey] = ImGui::GetScrollY();
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float scale          = state.sidebar.templateScale * dpiScale;
    float fontSize       = 17.0f * scale;
    float paddingX       = 14.0f * scale;
    float headerHeight   = 32.0f * dpiScale;
    float headerWidth    = std::max(140.0f * dpiScale, ImGui::GetContentRegionAvail().x - 2.0f * dpiScale);

    if (state.interaction.dynamicSymbolsDirty)
        rebuildDynamicSymbolsAndWarnings(state);

    auto beginStyledFolder = [&](const std::string& folderKey, const std::string& title,
                                 const std::string& packTag, const std::string& iconHint,
                                 SDL_Color rawAccent, int itemCount,
                                 ImVec2& outBodyMin, float& outBodyWidth, ImDrawListSplitter& splitter) -> bool
    {
        bool searching = !state.sidebar.templateSearch.empty();
        bool isOpen    = searching ? true : state.sidebar.templateFolderOpenState[folderKey];

        ImVec4 categoryColor(rawAccent.r / 255.0f, rawAccent.g / 255.0f, rawAccent.b / 255.0f, 1.0f);
        ImVec2 headerMin = ImGui::GetCursorScreenPos();
        ImVec2 headerMax(headerMin.x + headerWidth, headerMin.y + headerHeight);

        ImGui::PushID(folderKey.c_str());
        bool clicked = ImGui::InvisibleButton("##CatHdrBtn", ImVec2(headerWidth, headerHeight));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        if (clicked && !searching)
        {
            isOpen = !isOpen;
            state.sidebar.templateFolderOpenState[folderKey] = isOpen;
        }

        ImVec4 headerFill = isLightTheme
            ? blendVec4(themeColors.windowBg, categoryColor, hovered ? 0.36f : (isOpen ? 0.32f : 0.22f))
            : blendVec4(themeColors.windowBg, categoryColor, hovered ? 0.60f : (isOpen ? 0.50f : 0.38f));

        drawList->AddRectFilled(headerMin, headerMax, vec4ToU32(headerFill), 6.0f * dpiScale,
                                isOpen ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll);
        drawList->AddRectFilled(headerMin, ImVec2(headerMin.x + 4.0f * dpiScale, headerMax.y),
                                vec4ToU32(categoryColor), 4.0f * dpiScale,
                                isOpen ? ImDrawFlags_RoundCornersTopLeft : ImDrawFlags_RoundCornersLeft);

        ImU32 foregroundColor = isLightTheme ? vec4ToU32(themeColors.textPrimary) : hexToU32(0xFFFFFF);
        float chevronX = headerMin.x + 15.0f * dpiScale;
        float chevronY = (headerMin.y + headerMax.y) * 0.5f;
        float chevronS = 4.2f * dpiScale;
        if (isOpen)
        {
            ImVec2 points[3] = { ImVec2(chevronX - chevronS, chevronY - chevronS * 0.45f), ImVec2(chevronX, chevronY + chevronS * 0.55f), ImVec2(chevronX + chevronS, chevronY - chevronS * 0.45f) };
            drawList->AddPolyline(points, 3, foregroundColor, ImDrawFlags_None, std::max(1.5f, 1.8f * dpiScale));
        }
        else
        {
            ImVec2 points[3] = { ImVec2(chevronX - chevronS * 0.45f, chevronY - chevronS), ImVec2(chevronX + chevronS * 0.55f, chevronY), ImVec2(chevronX - chevronS * 0.45f, chevronY + chevronS) };
            drawList->AddPolyline(points, 3, foregroundColor, ImDrawFlags_None, std::max(1.5f, 1.8f * dpiScale));
        }

        drawCategoryIcon(drawList, ImVec2(headerMin.x + 34.0f * dpiScale, chevronY), 7.5f * dpiScale, foregroundColor, iconHint);

        float titleFontSize = ImGui::GetFontSize();
        ImVec2 titleSize = state.uiFont ? state.uiFont->CalcTextSizeA(titleFontSize, FLT_MAX, 0.0f, title.c_str()) : ImVec2(80.0f, titleFontSize);
        drawBoldText(drawList, state.uiFont, titleFontSize,
                     ImVec2(headerMin.x + 48.0f * dpiScale, headerMin.y + (headerHeight - titleSize.y) * 0.5f),
                     foregroundColor, title);

        char countBuffer[16];
        std::snprintf(countBuffer, sizeof(countBuffer), "%d", itemCount);
        float countFontSize = titleFontSize * 0.85f;
        ImVec2 countSize = state.uiFont ? state.uiFont->CalcTextSizeA(countFontSize, FLT_MAX, 0.0f, countBuffer) : ImGui::CalcTextSize(countBuffer);
        float badgeWidth  = countSize.x + 12.0f * dpiScale;
        float badgeHeight = countSize.y + 4.0f * dpiScale;
        ImVec2 badgeMin(headerMax.x - badgeWidth - 8.0f * dpiScale, headerMin.y + (headerHeight - badgeHeight) * 0.5f);
        ImVec2 badgeMax(headerMax.x - 8.0f * dpiScale, badgeMin.y + badgeHeight);
        drawList->AddRectFilled(badgeMin, badgeMax, vec4ToU32(withAlpha(themeColors.windowBg, isLightTheme ? 0.55f : 0.42f)), 8.0f * dpiScale);
        drawList->AddText(state.uiFont, countFontSize,
                          ImVec2(badgeMin.x + (badgeWidth - countSize.x) * 0.5f, badgeMin.y + (badgeHeight - countSize.y) * 0.5f),
                          foregroundColor, countBuffer);

        if (!packTag.empty())
        {
            float tagFontSize = titleFontSize * 0.80f;
            ImVec2 tagSize = state.uiFont ? state.uiFont->CalcTextSizeA(tagFontSize, FLT_MAX, 0.0f, packTag.c_str()) : ImVec2(40.0f, tagFontSize);
            float tagRight = badgeMin.x - 7.0f * dpiScale;
            float titleRight = headerMin.x + 48.0f * dpiScale + titleSize.x + 10.0f * dpiScale;
            if (tagRight - tagSize.x > titleRight)
            {
                drawList->AddText(state.uiFont, tagFontSize,
                                  ImVec2(tagRight - tagSize.x, headerMin.y + (headerHeight - tagSize.y) * 0.5f),
                                  vec4ToU32(withAlpha(isLightTheme ? themeColors.textPrimary : hexToVec4(0xFFFFFF), 0.62f)),
                                  packTag.c_str());
            }
        }

        if (!isOpen)
        {
            ImGui::Dummy(ImVec2(1.0f, 3.0f * dpiScale));
            return false;
        }

        outBodyMin   = ImVec2(headerMin.x, headerMax.y);
        outBodyWidth = headerWidth;
        splitter.Split(drawList, 2);
        splitter.SetCurrentChannel(drawList, 1);

        ImGui::Dummy(ImVec2(1.0f, 6.0f * dpiScale));
        ImGui::Indent(10.0f * dpiScale);
        return true;
    };

    auto endStyledFolder = [&](SDL_Color rawAccent, ImVec2 bodyMin, float bodyWidth, ImDrawListSplitter& splitter) {
        ImGui::Unindent(10.0f * dpiScale);
        ImGui::Dummy(ImVec2(1.0f, 8.0f * dpiScale));
        float bodyEndY = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y;

        ImVec4 categoryColor(rawAccent.r / 255.0f, rawAccent.g / 255.0f, rawAccent.b / 255.0f, 1.0f);
        ImVec4 bodyBackground = blendVec4(themeColors.windowBg, categoryColor, isLightTheme ? 0.10f : 0.16f);

        splitter.SetCurrentChannel(drawList, 0);
        drawList->AddRectFilled(bodyMin, ImVec2(bodyMin.x + bodyWidth, bodyEndY), vec4ToU32(bodyBackground), 6.0f * dpiScale, ImDrawFlags_RoundCornersBottom);
        drawList->AddRectFilled(bodyMin, ImVec2(bodyMin.x + 4.0f * dpiScale, bodyEndY), vec4ToU32(withAlpha(categoryColor, 0.65f)), 4.0f * dpiScale, ImDrawFlags_RoundCornersBottomLeft);
        splitter.Merge(drawList);

        ImGui::Dummy(ImVec2(1.0f, 4.0f * dpiScale));
    };

    // 1. Live "My Variables & Functions" dynamic folder
    if (!state.interaction.dynamicSymbols.empty() && state.sidebar.activePackFilter.empty())
    {
        std::vector<int> visibleSymbols;
        for (int index = 0; index < int(state.interaction.dynamicSymbols.size()); index++)
        {
            if (containsIgnoreCase(state.interaction.dynamicSymbols[index].displayLabel, state.sidebar.templateSearch))
                visibleSymbols.push_back(index);
        }

        auto symbolSortOrder = [](const DynamicSymbolItem& symbol) -> int {
            if (symbol.kind == BlockKind::Statement) return 5;
            if (symbol.returnType == ValueType::Number || symbol.returnType == ValueType::Bool || symbol.returnType == ValueType::String) return 0;
            if (symbol.returnType == ValueType::Color) return 1;
            if (symbol.returnType == ValueType::Struct || symbol.returnType == ValueType::Vector2 || symbol.returnType == ValueType::Vector3 || symbol.returnType == ValueType::Rect) return 2;
            if (symbol.returnType == ValueType::List) return 3;
            return 4;
        };
        std::stable_sort(visibleSymbols.begin(), visibleSymbols.end(), [&](int left, int right) {
            return symbolSortOrder(state.interaction.dynamicSymbols[left]) < symbolSortOrder(state.interaction.dynamicSymbols[right]);
        });

        auto symbolBadgeLabel = [](const DynamicSymbolItem& symbol) -> const char* {
            if (symbol.kind == BlockKind::Statement) return "fn";
            if (symbol.returnType == ValueType::Number)
            {
                if (symbol.numericKind == NumericKind::Float)  return "flt";
                if (symbol.numericKind == NumericKind::Double) return "dbl";
                return "int";
            }
            if (symbol.returnType == ValueType::Bool)     return "bool";
            if (symbol.returnType == ValueType::String)   return "str";
            if (symbol.returnType == ValueType::Color)    return "clr";
            if (symbol.returnType == ValueType::List)     return "lst";
            if (symbol.returnType == ValueType::Resource) return "res";
            return "obj";
        };

        if (!visibleSymbols.empty())
        {
            SDL_Color dynamicColor = { 0xC0, 0x3A, 0x8C, 0xFF };
            ImVec2 bodyMin{};
            float bodyWidth = headerWidth;
            ImDrawListSplitter splitter;
            std::string dynamicKey   = viewKey + ":__DYNAMIC_SYMBOLS__";
            std::string dynamicTitle = translateCategory(state, "My Variables & Functions", "My Variables & Functions");
            if (beginStyledFolder(dynamicKey, dynamicTitle, "", "My Variables", dynamicColor, int(visibleSymbols.size()), bodyMin, bodyWidth, splitter))
            {
                for (int symbolIndex : visibleSymbols)
                {
                    const DynamicSymbolItem& symbol = state.interaction.dynamicSymbols[symbolIndex];
                    const char* badgeText = symbolBadgeLabel(symbol);
                    float badgeFontSize   = fontSize * 0.72f;
                    ImVec2 badgeSize = state.uiFont ? state.uiFont->CalcTextSizeA(badgeFontSize, FLT_MAX, 0.0f, badgeText) : ImVec2(20.0f * scale, badgeFontSize);
                    float badgeWidth = badgeSize.x + 10.0f * scale;

                    ImGui::PushID(100000 + symbolIndex);
                    ImVec2 cardPos = ImGui::GetCursorScreenPos();
                    ImVec2 textSize = state.blockFont
                        ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, symbol.displayLabel.c_str(), symbol.displayLabel.c_str() + symbol.displayLabel.size())
                        : ImVec2(60.0f * scale, fontSize);

                    float cardWidth  = std::max(72.0f * scale, textSize.x + paddingX * 2.0f + badgeWidth + 6.0f * scale);
                    float cardHeight = std::max(32.0f * scale, textSize.y + 10.0f * scale);

                    ImGui::InvisibleButton("##DynSymCard", ImVec2(cardWidth, cardHeight));
                    bool hovered = ImGui::IsItemHovered();
                    ImU32 fillColor   = IM_COL32(symbol.color.r, symbol.color.g, symbol.color.b, symbol.color.a);
                    ImVec2 cardMax(cardPos.x + cardWidth, cardPos.y + cardHeight);
                    ImU32 borderColor = hovered ? vec4ToU32(themeColors.accent) : 0;

                    if (symbol.kind == BlockKind::Reporter)
                        drawTypedPillShape(drawList, cardPos, cardMax, symbol.returnType, scale, fillColor, borderColor, hovered ? 1.5f : 0.0f);
                    else
                    {
                        drawList->AddRectFilled(cardPos, cardMax, fillColor, 4.0f * scale);
                        if (hovered) drawList->AddRect(cardPos, cardMax, borderColor, 4.0f * scale, 0, 1.5f);
                    }

                    drawBoldText(drawList, state.blockFont, fontSize,
                                 ImVec2(cardPos.x + paddingX, cardPos.y + (cardHeight - textSize.y) * 0.5f),
                                 vec4ToU32(themeColors.blockText), symbol.displayLabel);

                    float badgeHeight = badgeSize.y + 4.0f * scale;
                    ImVec2 badgeMin(cardMax.x - paddingX * 0.65f - badgeWidth, cardPos.y + (cardHeight - badgeHeight) * 0.5f);
                    ImVec2 badgeMax(badgeMin.x + badgeWidth, badgeMin.y + badgeHeight);
                    drawList->AddRectFilled(badgeMin, badgeMax, hexToU32(0x000000, 0x48), 4.0f * scale);
                    drawList->AddText(state.uiFont, badgeFontSize,
                                      ImVec2(badgeMin.x + (badgeWidth - badgeSize.x) * 0.5f, badgeMin.y + (badgeHeight - badgeSize.y) * 0.5f),
                                      hexToU32(0xFFFFFF, 0xE6), badgeText);

                    if (hovered)
                    {
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * dpiScale, 8.0f * dpiScale));
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
                        if (ImGui::BeginItemTooltip())
                        {
                            ImGui::TextUnformatted(symbol.info.c_str());
                            ImGui::TextDisabled("%s", translateText(state, "sidebar.sym_drag_tip", "Drag onto Canvas or into a slot!"));
                            ImGui::EndTooltip();
                        }
                        ImGui::PopStyleVar(3);
                    }

                    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    {
                        state.interaction.pendingSymbolIndex = -1;
                        ImVec2 centerScreen(state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
                                            state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f);
                        ImVec2 worldCenter = screenToWorld(centerScreen, state);
                        int newId = spawnDynamicSymbolBlock(state, symbol, worldCenter.x - 40.0f, worldCenter.y - 16.0f);
                        layoutAllBlocks(state);
                        selectSingleBlock(state, newId);
                    }
                    else if (ImGui::IsItemActivated())
                    {
                        state.interaction.pendingSymbolIndex   = symbolIndex;
                        state.interaction.pendingTemplateIndex = -1;
                        state.interaction.pressMousePosition   = ImGui::GetIO().MousePos;
                    }
                    ImGui::PopID();
                }
                endStyledFolder(dynamicColor, bodyMin, bodyWidth, splitter);
            }
        }
    }

    // 2. Group visible pack templates into category folders
    struct TemplateCategoryGroup
    {
        std::string      key;
        std::string      title;
        std::string      packTag;
        std::string      iconHint;
        SDL_Color        accentColor{};
        std::vector<int> indices;
    };
    std::vector<TemplateCategoryGroup> groups;
    std::unordered_map<std::string, std::size_t> groupMap;

    for (int index = 0; index < int(state.blockTemplates.size()); index++)
    {
        const BlockTemplate& blockTemplate = state.blockTemplates[index];
        if (blockTemplate.id == "builtin.var_get")
            continue;
        if (blockTemplate.paletteHidden)
            continue;
        if (state.settings.editorMode == EditorMode::Easy && blockTemplate.easyHidden)
            continue;
        if (!state.sidebar.activePackFilter.empty() && blockTemplate.packId != state.sidebar.activePackFilter)
            continue;

        std::string categoryTitle  = translateCategory(state, blockTemplate.category, blockTemplate.category);
        std::string displayPreview = buildTemplatePreviewText(state, blockTemplate);
        if (!containsIgnoreCase(displayPreview, state.sidebar.templateSearch) &&
            !containsIgnoreCase(categoryTitle, state.sidebar.templateSearch) &&
            !containsIgnoreCase(blockTemplate.category, state.sidebar.templateSearch))
        {
            continue;
        }

        std::string groupKey = blockTemplate.packId + ":" + blockTemplate.category;
        if (auto iterator = groupMap.find(groupKey); iterator == groupMap.end())
        {
            std::string packTag;
            if (state.sidebar.activePackFilter.empty())
            {
                if (const BlockPack* pack = findPackById(state.packs, blockTemplate.packId))
                    packTag = translatePackName(state, pack->id, pack->name);
            }
            groupMap[groupKey] = groups.size();
            groups.push_back({ groupKey, categoryTitle, std::move(packTag), blockTemplate.category, blockTemplate.color, { index } });
        }
        else
        {
            groups[iterator->second].indices.push_back(index);
        }
    }

    // Auto-collapse unrelated folders & scroll to top once whenever the tutorial targets a new block card
    if (state.tutorial.active && !state.tutorial.highlightTemplateId.empty())
    {
        if (state.tutorial.highlightTemplateId != state.tutorial.previousHighlightTemplateId)
        {
            state.tutorial.previousHighlightTemplateId = state.tutorial.highlightTemplateId;
            std::string prefix = viewKey + ":";
            for (auto& [key, isOpen] : state.sidebar.templateFolderOpenState)
            {
                if (key.starts_with(prefix))
                    isOpen = false;
            }
            for (const TemplateCategoryGroup& candidateGroup : groups)
            {
                for (int candidateIndex : candidateGroup.indices)
                {
                    if (state.blockTemplates[candidateIndex].id == state.tutorial.highlightTemplateId)
                    {
                        state.sidebar.templateFolderOpenState[viewKey + ":" + candidateGroup.key] = true;
                        break;
                    }
                }
            }
            state.sidebar.templateScrollPositions[viewKey] = 0.0f;
            state.sidebar.restoreScrollFrames = 2;
        }
    }
    else if (state.tutorial.highlightTemplateId.empty())
    {
        state.tutorial.previousHighlightTemplateId.clear();
    }

    for (const TemplateCategoryGroup& group : groups)
    {
        ImVec2 bodyMin{};
        float bodyWidth = headerWidth;
        ImDrawListSplitter splitter;

        if (!beginStyledFolder(viewKey + ":" + group.key, group.title, group.packTag, group.iconHint, group.accentColor, int(group.indices.size()), bodyMin, bodyWidth, splitter))
            continue;

        for (int index : group.indices)
        {
            const BlockTemplate& blockTemplate = state.blockTemplates[index];
            std::string displayPreview = buildTemplatePreviewText(state, blockTemplate);

            ImGui::PushID(index);
            ImVec2 cardPos = ImGui::GetCursorScreenPos();
            ImVec2 textSize = state.blockFont
                ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, displayPreview.c_str(), displayPreview.c_str() + displayPreview.size())
                : ImVec2(100.0f * scale, fontSize);

            float cardWidth  = std::max(72.0f * scale, textSize.x + paddingX * 2.0f);
            float cardHeight = std::max(38.0f * scale, textSize.y + 14.0f * scale);

            ImGui::InvisibleButton("##TemplateCard", ImVec2(cardWidth, cardHeight));
            bool hovered = ImGui::IsItemHovered();
            ImU32 fillColor   = IM_COL32(blockTemplate.color.r, blockTemplate.color.g, blockTemplate.color.b, blockTemplate.color.a);
            ImVec2 cardMax(cardPos.x + cardWidth, cardPos.y + cardHeight);
            ImU32 borderColor = hovered ? vec4ToU32(themeColors.accent) : 0;

            if (state.tutorial.active && blockTemplate.id == state.tutorial.highlightTemplateId)
            {
                float viewTop = scrollChildPos.y;
                float viewBot = scrollChildPos.y + scrollChildSize.y;
                if (cardMax.y > viewTop + 4.0f && cardPos.y < viewBot - 4.0f)
                {
                    state.tutorial.highlightTemplateRect = ImVec4(
                        cardPos.x - 3.0f,
                        std::max(viewTop, cardPos.y - 3.0f),
                        std::min(scrollChildPos.x + scrollChildSize.x, cardMax.x + 3.0f),
                        std::min(viewBot, cardMax.y + 3.0f)
                    );
                }
            }

            if (blockTemplate.kind == BlockKind::Reporter)
                drawTypedPillShape(drawList, cardPos, cardMax, blockTemplate.returnType, scale, fillColor, borderColor, hovered ? 1.5f : 0.0f);
            else
            {
                drawList->AddRectFilled(cardPos, cardMax, fillColor, 4.0f * scale);
                if (hovered) drawList->AddRect(cardPos, cardMax, borderColor, 4.0f * scale, 0, 1.5f);
            }

            drawBoldText(drawList, state.blockFont, fontSize,
                         ImVec2(cardPos.x + paddingX, cardPos.y + (cardHeight - textSize.y) * 0.5f),
                         vec4ToU32(themeColors.blockText), displayPreview);

            if (hovered)
            {
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * dpiScale, 8.0f * dpiScale));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 5.0f * dpiScale));
                if (ImGui::BeginItemTooltip())
                {
                    ImGui::PushTextWrapPos(340.0f * dpiScale);
                    ImGui::TextUnformatted(getActiveTemplateInfo(state, blockTemplate).c_str());
                    if (displayPreview != blockTemplate.previewLabel)
                        ImGui::TextDisabled("%s %s", translateText(state, "sidebar.cpp_prefix", "C++:"), blockTemplate.previewLabel.c_str());
                    ImGui::TextDisabled("%s", translateText(state, "sidebar.drag_tip", "Drag onto Canvas, or Double-click to spawn :3"));
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                ImGui::PopStyleVar(4);
            }

            if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                state.interaction.pendingTemplateIndex = -1;
                ImVec2 centerScreen(state.interaction.canvasOrigin.x + state.interaction.canvasSize.x * 0.5f,
                                    state.interaction.canvasOrigin.y + state.interaction.canvasSize.y * 0.5f);
                spawnTemplateInCenter(state, blockTemplate, screenToWorld(centerScreen, state));
            }
            else if (ImGui::IsItemActivated())
            {
                state.interaction.pendingTemplateIndex = index;
                state.interaction.pendingSymbolIndex   = -1;
                state.interaction.pressMousePosition   = ImGui::GetIO().MousePos;
            }
            ImGui::PopID();
        }
        endStyledFolder(group.accentColor, bodyMin, bodyWidth, splitter);
    }

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
        ImGui::OpenPopup("##TemplatePaneContextMenu");

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * dpiScale, 8.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f * dpiScale, 6.0f * dpiScale));
    if (ImGui::BeginPopup("##TemplatePaneContextMenu"))
    {
        if (ImGui::MenuItem(translateText(state, "sidebar.expand_all", "Expand All Folders")))
        {
            if (!state.interaction.dynamicSymbols.empty() && state.sidebar.activePackFilter.empty())
                state.sidebar.templateFolderOpenState[viewKey + ":__DYNAMIC_SYMBOLS__"] = true;
            for (const TemplateCategoryGroup& group : groups)
                state.sidebar.templateFolderOpenState[viewKey + ":" + group.key] = true;
        }
        if (ImGui::MenuItem(translateText(state, "sidebar.collapse_all", "Collapse All Folders")))
        {
            if (!state.interaction.dynamicSymbols.empty() && state.sidebar.activePackFilter.empty())
                state.sidebar.templateFolderOpenState[viewKey + ":__DYNAMIC_SYMBOLS__"] = false;
            for (const TemplateCategoryGroup& group : groups)
                state.sidebar.templateFolderOpenState[viewKey + ":" + group.key] = false;
        }
        ImGui::Separator();
        if (ImGui::MenuItem(translateText(state, "sidebar.reset_filter", "Reset Filter to \"All\""), nullptr, false, !state.sidebar.activePackFilter.empty()))
            state.sidebar.activePackFilter.clear();
        if (ImGui::MenuItem(translateText(state, "sidebar.clear_search", "Clear Search"), nullptr, false, !state.sidebar.templateSearch.empty()))
            state.sidebar.templateSearch.clear();
        if (ImGui::MenuItem(translateText(state, "sidebar.scroll_top", "Scroll to Top")))
        {
            state.sidebar.templateScrollPositions[viewKey] = 0.0f;
            state.sidebar.restoreScrollFrames = 2;
        }
        ImGui::Separator();
        bool isEasyMode = (state.settings.editorMode == EditorMode::Easy);
        if (ImGui::MenuItem(isEasyMode
                ? translateText(state, "sidebar.switch_to_real", "Switch to Real Mode")
                : translateText(state, "sidebar.switch_to_easy", "Switch to Easy Mode")))
        {
            stopEditingArgument(state);
            state.settings.editorMode = isEasyMode ? EditorMode::Real : EditorMode::Easy;
            refreshAllBlocksForMode(state);
            saveAppSettings(state);
        }
        if (ImGui::MenuItem(translateText(state, "sidebar.reset_zoom", "Reset Sidebar Zoom (100%)")))
        {
            state.sidebar.templateScale = 1.0f;
            saveAppSettings(state);
        }
        ImGui::Separator();
        if (ImGui::MenuItem(translateText(state, "sidebar.open_packs", "Open packs/ Folder")))
            openFolderInOs(findAppRootDir() / "packs");
        if (ImGui::MenuItem(translateText(state, "sidebar.open_langs", "Open languages/ Folder")))
            openLanguagesFolder();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);

    ImGui::EndChild();
    ImGui::End();
}

static void drawCodePaneWindow(EditorState& state)
{
    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Generated C++", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    ImVec2 codePos  = ImGui::GetWindowPos();
    ImVec2 codeSize = ImGui::GetWindowSize();
    state.tutorial.codePaneRect = ImVec4(codePos.x, codePos.y, codePos.x + codeSize.x, codePos.y + codeSize.y);

    bool codeFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    state.codePane.focused = codeFocused;

    // Compact mode bar: [Blocks | Edit C++]  [Auto] [Sync]   Status
    float barH = ImGui::GetFrameHeight() + 6.0f * dpiScale;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, themeColors.panelHeaderBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * dpiScale, 3.0f * dpiScale));
    ImGui::BeginChild("##CodeModeBar", ImVec2(0.0f, barH), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    ImGui::SetCursorPos(ImVec2(6.0f * dpiScale, 3.0f * dpiScale));
    bool inBlocksView = !state.codePane.editMode;
    ImGui::PushStyleColor(ImGuiCol_Button, inBlocksView ? themeColors.toggleActiveBg : themeColors.tabBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, inBlocksView ? themeColors.toggleActiveHovered : themeColors.tabHovered);
    if (ImGui::SmallButton(translateText(state, "code.mode_blocks", "Blocks")))
        setCodePaneEditMode(state, false);
    ImGui::PopStyleColor(2);

    ImGui::SameLine(0.0f, 4.0f * dpiScale);
    ImGui::PushStyleColor(ImGuiCol_Button, !inBlocksView ? themeColors.toggleActiveBg : themeColors.tabBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, !inBlocksView ? themeColors.toggleActiveHovered : themeColors.tabHovered);
    if (ImGui::SmallButton(translateText(state, "code.mode_edit", "Edit C++")))
        setCodePaneEditMode(state, true);
    ImGui::PopStyleColor(2);

    if (state.codePane.editMode)
    {
        ImGui::SameLine(0.0f, 10.0f * dpiScale);
        ImGui::Checkbox(translateText(state, "code.auto_sync", "Auto"), &state.codePane.autoSync);
        ImGui::SameLine(0.0f, 6.0f * dpiScale);
        if (ImGui::SmallButton(translateText(state, "code.sync_now", "Sync")))
        {
            std::string status;
            syncCppSourceToBlocks(state, state.codePane.editor.GetText(), status);
        }
        if (ImGui::IsItemHovered())
            showCuteTooltip(translateText(state, "code.sync_tip", "Apply C++ edits to Canvas blocks (Alt+Enter)"));

        if (!state.codePane.syncStatus.empty())
        {
            ImGui::SameLine(0.0f, 10.0f * dpiScale);
            ImGui::TextColored(
                state.codePane.syncHasError ? themeColors.statusWarning : themeColors.statusSuccess,
                "%s", state.codePane.syncStatus.c_str()
            );
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (state.codePane.editMode)
    {
        pollCodeSync(state);
    }
    else
    {
        bool explicitJump = (state.codePane.syncScrollToBlockId != -1);
        if (explicitJump)
            state.codePane.restoreScrollFrames = 0;

        rebuildCodeCacheIfNeeded(state);
        if (state.codeTextJustUpdated)
        {
            state.codeTextJustUpdated = false;
            if (!explicitJump)
                state.codePane.restoreScrollFrames = 2;
        }

        if (state.codePane.syncScrollToBlockId != -1)
        {
            int targetId = state.codePane.syncScrollToBlockId;
            state.codePane.syncScrollToBlockId = -1;
            for (int index = 0; index < int(state.codeCache.lineBlockIds.size()); index++)
            {
                if (state.codeCache.lineBlockIds[index] == targetId)
                {
                    state.codePane.editor.SelectLine(std::size_t(index));
                    state.codePane.editor.ScrollToLine(std::size_t(index), TextEditor::Scroll::alignMiddle);
                    state.codePane.lastSyncedLine = std::size_t(index);
                    break;
                }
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
            state.codePane.fontSize = std::clamp(state.codePane.fontSize + io.MouseWheel * 1.5f, 10.0f, 36.0f);
            io.MouseWheel = 0.0f;
        }
    }

    if (state.codeFont)
        ImGui::PushFont(state.codeFont, state.codePane.fontSize);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, themeColors.codeBg);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, themeColors.windowBg);
    state.codePane.editor.Render("##GeneratedCppEditor", ImVec2(-1.0f, -1.0f));

    if (!state.codePane.editMode)
    {
        bool clickedInsideTextArea = false;
        ImGuiWindow* codeHostWindow = ImGui::GetCurrentWindow();
        if (codeHostWindow && !codeHostWindow->DC.ChildWindows.empty())
        {
            ImGuiWindow* editorChild = codeHostWindow->DC.ChildWindows[0];
            if (state.codePane.restoreScrollFrames > 0)
            {
                ImGui::SetScrollX(editorChild, std::clamp(state.codePane.savedScrollX, 0.0f, editorChild->ScrollMax.x));
                ImGui::SetScrollY(editorChild, std::clamp(state.codePane.savedScrollY, 0.0f, editorChild->ScrollMax.y));
                state.codePane.restoreScrollFrames--;
            }
            else
            {
                state.codePane.savedScrollX = editorChild->Scroll.x;
                state.codePane.savedScrollY = editorChild->Scroll.y;
            }

            ImVec2 mouse = io.MousePos;
            bool insideContent = mouse.x >= editorChild->InnerRect.Min.x && mouse.x <= editorChild->InnerRect.Max.x &&
                                 mouse.y >= editorChild->InnerRect.Min.y && mouse.y <= editorChild->InnerRect.Max.y;
            clickedInsideTextArea = insideContent && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        }

        if (state.codePane.suppressFocusFrames > 0)
        {
            state.codePane.suppressFocusFrames--;
            state.codePane.lastSyncedLine = state.codePane.editor.GetMainCursorPosition().line;
        }
        else if (codeFocused && state.codePane.restoreScrollFrames == 0)
        {
            std::size_t cursorLine = state.codePane.editor.GetMainCursorPosition().line;
            if (cursorLine != state.codePane.lastSyncedLine || clickedInsideTextArea)
            {
                state.codePane.lastSyncedLine = cursorLine;
                if (cursorLine < state.codeCache.lineBlockIds.size())
                {
                    int clickedBlockId = state.codeCache.lineBlockIds[cursorLine];
                    if (clickedBlockId != -1)
                        focusCanvasOnBlock(state, clickedBlockId);
                }
            }
        }
    }

    ImGui::PopStyleColor(2);
    if (state.codeFont)
        ImGui::PopFont();
    ImGui::End();
}

#pragma endregion

#pragma region Modals (First Launch, Welcome, Unsaved, Settings, Setup, Details, Packs)

static void SDLCALL onStorageFolderDialogDone(void* userData, const char* const* fileList, int)
{
    EditorState* state = static_cast<EditorState*>(userData);
    if (!state || !state->modals.storageDialogMutex || !fileList || !fileList[0] || !fileList[0][0])
        return;

    SDL_LockMutex(state->modals.storageDialogMutex);
    state->modals.pendingStoragePath    = fileList[0];
    state->modals.hasPendingStoragePath = true;
    SDL_UnlockMutex(state->modals.storageDialogMutex);
}

static void drawFirstLaunchModal(EditorState& state)
{
    if (!state.modals.firstLaunchOpen)
        return;

    if (!ImGui::IsPopupOpen("FirstLaunchSetupModal"))
        ImGui::OpenPopup("FirstLaunchSetupModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * dpiScale, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f * dpiScale, 18.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f * dpiScale, 10.0f * dpiScale));

    if (ImGui::BeginPopupModal("FirstLaunchSetupModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(themeColors.accent, "%s", translateText(state, "first_launch.title", "Welcome to CuteeBlocks! :3"));
        ImGui::TextWrapped("%s", translateText(state, "first_launch.subtitle", "Pick your language, theme, and mode:"));
        ImGui::Separator();

        ImGui::TextUnformatted(translateText(state, "first_launch.language", "Language"));
        float langWidth = std::max(100.0f * dpiScale, (ImGui::GetContentRegionAvail().x - 10.0f * dpiScale) * 0.5f);
        for (std::size_t index = 0; index < state.settings.languages.size(); index++)
        {
            const LanguagePack& language = state.settings.languages[index];
            if (index % 2 == 1)
                ImGui::SameLine();
            bool active = (state.settings.languageId == language.id);
            if (active)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, themeColors.toggleActiveBg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.toggleActiveHovered);
            }
            if (ImGui::Button((language.name + "##FL_Lang_" + language.id).c_str(), ImVec2(langWidth, 34.0f * dpiScale)))
            {
                state.settings.languageId = language.id;
                syncDefaultTabNames(state);
            }
            if (active)
                ImGui::PopStyleColor(2);
        }

        ImGui::Spacing();
        ImGui::TextUnformatted(translateText(state, "first_launch.theme", "Theme"));
        float halfWidth = (ImGui::GetContentRegionAvail().x - 10.0f * dpiScale) * 0.5f;
        bool isDark = !state.theme.baseIsLight;

        if (!isDark) { ImGui::PushStyleColor(ImGuiCol_Button, themeColors.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.toggleActiveHovered); }
        if (ImGui::Button(translateText(state, "first_launch.theme_light", "Cutee Light"), ImVec2(halfWidth, 34.0f * dpiScale)))
        {
            setThemePreset(state, ThemePreset::CuteeLight);
            applyCuteeTheme(state);
        }
        if (!isDark) ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (isDark) { ImGui::PushStyleColor(ImGuiCol_Button, themeColors.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.toggleActiveHovered); }
        if (ImGui::Button(translateText(state, "first_launch.theme_dark", "Twilight Dark"), ImVec2(halfWidth, 34.0f * dpiScale)))
        {
            setThemePreset(state, ThemePreset::TwilightDark);
            applyCuteeTheme(state);
        }
        if (isDark) ImGui::PopStyleColor(2);

        ImGui::Spacing();
        ImGui::TextUnformatted(translateText(state, "first_launch.mode", "Starting Block Mode"));
        bool isEasy = (state.settings.editorMode == EditorMode::Easy);

        if (isEasy) { ImGui::PushStyleColor(ImGuiCol_Button, themeColors.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.toggleActiveHovered); }
        if (ImGui::Button(translateText(state, "first_launch.mode_easy", "Easy Blocks"), ImVec2(halfWidth, 34.0f * dpiScale)))
        {
            state.settings.editorMode      = EditorMode::Easy;
            state.settings.hideFloatSuffix = true;
        }
        if (isEasy) ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (!isEasy) { ImGui::PushStyleColor(ImGuiCol_Button, themeColors.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.toggleActiveHovered); }
        if (ImGui::Button(translateText(state, "first_launch.mode_real", "Real Blocks"), ImVec2(halfWidth, 34.0f * dpiScale)))
        {
            state.settings.editorMode      = EditorMode::Real;
            state.settings.hideFloatSuffix = false;
        }
        if (!isEasy) ImGui::PopStyleColor(2);

        if (state.modals.askStorageChoice)
        {
            ImGui::Separator();
            ImGui::TextUnformatted(translateText(state, "first_launch.storage", "Where to store CuteeBlocks! files?"));

            std::filesystem::path osDefaultDir = getDefaultOsDataDir();
            if (ImGui::RadioButton(translateText(state, "first_launch.storage_os", "App Data Folder (keeps Desktop clean)"), state.modals.storageChoiceMode == 0))
                state.modals.storageChoiceMode = 0;
            if (state.modals.storageChoiceMode == 0)
                ImGui::TextDisabled("  %s", toUtf8(osDefaultDir).c_str());

            if (ImGui::RadioButton(translateText(state, "first_launch.storage_portable", "Portable (next to CuteeBlocks.exe)"), state.modals.storageChoiceMode == 1))
                state.modals.storageChoiceMode = 1;
            if (state.modals.storageChoiceMode == 1 && isRunningFromClutteredFolder())
                ImGui::TextColored(themeColors.statusWarning, "  %s", translateText(state, "first_launch.storage_warn", "Heads up: this creates folders in your Desktop/Downloads!"));

            if (ImGui::RadioButton(translateText(state, "first_launch.storage_custom", "Custom Folder..."), state.modals.storageChoiceMode == 2))
                state.modals.storageChoiceMode = 2;
            if (state.modals.storageChoiceMode == 2)
            {
                if (ImGui::Button(translateText(state, "first_launch.browse", "Browse...")))
                {
                    if (!state.modals.storageDialogMutex)
                        state.modals.storageDialogMutex = SDL_CreateMutex();
                    SDL_ShowOpenFolderDialog(onStorageFolderDialogDone, &state, state.window.mainWindow, nullptr, false);
                }
                if (!state.modals.customStoragePath.empty())
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", state.modals.customStoragePath.c_str());
                }
            }
        }

        ImGui::Separator();
        ImGui::Spacing();
        ImGui::Checkbox(translateText(state, "settings.borderless", "Hide Windows Title Bar (Borderless Window)"), &state.window.borderlessWindow);

        ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
        if (ImGui::Button(translateText(state, "first_launch.start", "Let's Go! :3"), ImVec2(-1.0f, 38.0f * dpiScale)))
        {
            state.settings.firstLaunchDone = true;
            state.modals.firstLaunchOpen   = false;
            state.modals.welcomeOpen       = true;
            refreshAllBlocksForMode(state);
            if (state.modals.askStorageChoice)
            {
                std::filesystem::path chosenRoot;
                if (state.modals.storageChoiceMode == 1)
                    chosenRoot = fromUtf8(SDL_GetBasePath());
                else if (state.modals.storageChoiceMode == 2 && !state.modals.customStoragePath.empty())
                    chosenRoot = fromUtf8(state.modals.customStoragePath.c_str());
                else
                    chosenRoot = getDefaultOsDataDir();

                saveChosenAppRootDir(chosenRoot);
                setDeferDiskWrites(false);
                state.modals.askStorageChoice = false;
                loadBlockPacks(state.packs, state.blockTemplates);
                loadLanguagePacks(state.settings.languages);
                syncDefaultTabNames(state);
            }
            saveAppSettings(state);
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);
}

static void drawWelcomeModal(EditorState& state)
{
    if (!state.modals.welcomeOpen)
        return;

    if (!ImGui::IsPopupOpen("WelcomeCuteeModal"))
        ImGui::OpenPopup("WelcomeCuteeModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(450.0f * dpiScale, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * dpiScale, 16.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f * dpiScale, 10.0f * dpiScale));

    if (ImGui::BeginPopupModal("WelcomeCuteeModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(themeColors.accent, "%s", translateText(state, "welcome.title", "Welcome to CuteeBlocks! :3"));
        ImGui::TextDisabled("%s", translateText(state, "welcome.subtitle", "Choose where you want to start:"));
        ImGui::Separator();

        float buttonHeight = 36.0f * dpiScale;
        std::error_code errorCode;
        bool hasLastProject = !state.settings.lastProjectPath.empty() &&
                              std::filesystem::exists(fromUtf8(state.settings.lastProjectPath.c_str()), errorCode);
        if (hasLastProject)
        {
            std::string lastFileName = toUtf8(fromUtf8(state.settings.lastProjectPath.c_str()).filename());
            std::string continueText = std::string(translateText(state, "welcome.continue", "Continue")) + ": " + lastFileName;

            ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
            if (ImGui::Button(continueText.c_str(), ImVec2(-1.0f, buttonHeight)))
            {
                if (loadProjectFromFile(state, state.settings.lastProjectPath))
                    ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(2);
        }

        if (!state.settings.tutorialCompleted)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, themeColors.toggleActiveBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.toggleActiveHovered);
            if (ImGui::Button(translateText(state, "welcome.tutorial_kitty", "Start Interactive Tutorial (Build a Game!)"), ImVec2(-1.0f, buttonHeight)))
            {
                startInteractiveTutorial(state);
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(2);
        }

        if (ImGui::Button(translateText(state, "welcome.new_blank", "New Blank Project"), ImVec2(-1.0f, buttonHeight)))
        {
            createNewBlankProject(state);
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::Button(translateText(state, "welcome.open", "Open Project..."), ImVec2(-1.0f, buttonHeight)))
            openProjectOpenDialog(state);
        if (ImGui::Button(translateText(state, "welcome.starter", "Load Starter Mini-Game"), ImVec2(-1.0f, buttonHeight)))
        {
            loadStarterMiniGameProject(state);
            ImGui::CloseCurrentPopup();
        }
        if (ImGui::Button(translateText(state, "welcome.noodle", "Load Example: Noodle Jump"), ImVec2(-1.0f, buttonHeight)))
        {
            loadNoodleJumpExampleProject(state);
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);
}

static void drawUnsavedChangesModal(EditorState& state)
{
    if (!state.modals.unsavedOpen)
        return;

    if (!ImGui::IsPopupOpen("UnsavedChangesModal"))
        ImGui::OpenPopup("UnsavedChangesModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.0f * dpiScale, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * dpiScale, 16.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f * dpiScale, 10.0f * dpiScale));

    if (ImGui::BeginPopupModal("UnsavedChangesModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        std::string projectName = !state.project.currentPath.empty()
            ? toUtf8(fromUtf8(state.project.currentPath.c_str()).filename())
            : state.project.displayName;

        ImGui::TextColored(themeColors.statusWarning, "%s", translateText(state, "unsaved.title", "Unsaved Changes :o"));
        ImGui::TextWrapped(translateText(state, "unsaved.prompt", "Save changes to \"%s\" before closing it?"), projectName.c_str());
        ImGui::Separator();

        float buttonWidth  = 132.0f * dpiScale;
        float buttonHeight = 32.0f * dpiScale;

        ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
        if (ImGui::Button(translateText(state, "unsaved.save", "Save"), ImVec2(buttonWidth, buttonHeight)))
        {
            PendingUnsavedAction action        = state.project.pendingConfirmAction;
            state.project.pendingConfirmAction = PendingUnsavedAction::None;
            state.modals.unsavedOpen           = false;
            ImGui::CloseCurrentPopup();
            openProjectSaveDialog(state, false, action);
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, themeColors.dangerButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.dangerButtonHovered);
        if (ImGui::Button(translateText(state, "unsaved.dont_save", "Don't Save"), ImVec2(buttonWidth, buttonHeight)))
        {
            PendingUnsavedAction action        = state.project.pendingConfirmAction;
            state.project.pendingConfirmAction = PendingUnsavedAction::None;
            state.modals.unsavedOpen           = false;
            ImGui::CloseCurrentPopup();
            executeUnsavedActionNow(state, action);
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (ImGui::Button(translateText(state, "unsaved.cancel", "Cancel"), ImVec2(buttonWidth, buttonHeight)) || canEscapeCloseCurrentModal())
        {
            state.project.pendingConfirmAction = PendingUnsavedAction::None;
            state.modals.unsavedOpen           = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);
}

static void drawSettingsModal(EditorState& state)
{
    if (!state.modals.settingsOpen)
    {
        state.settings.previousPopupStackSize = 0;
        return;
    }

    if (!ImGui::IsPopupOpen("CuteeSettingsModal"))
        ImGui::OpenPopup("CuteeSettingsModal");

    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    const ImGuiViewport* viewport = ImGui::GetMainViewport();

    if (state.settings.justOpened)
    {
        refreshSavedThemesList(state);
        state.settings.restoreGeneralScrollFrames = 2;
        state.settings.restoreColorsScrollFrames  = 2;

        float maxWidth  = std::max(360.0f * dpiScale, viewport->WorkSize.x - 64.0f * dpiScale);
        float maxHeight = std::max(280.0f * dpiScale, viewport->WorkSize.y - 96.0f * dpiScale);

        if (!state.settings.hasSavedWindow)
        {
            ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(std::min(760.0f * dpiScale, maxWidth), std::min(560.0f * dpiScale, maxHeight)), ImGuiCond_Always);
        }
        else
        {
            float width  = std::clamp(state.settings.windowSize.x, 360.0f * dpiScale, maxWidth);
            float height = std::clamp(state.settings.windowSize.y, 280.0f * dpiScale, maxHeight);
            float posX   = std::clamp(state.settings.windowPosition.x, viewport->WorkPos.x + 8.0f * dpiScale, viewport->WorkPos.x + viewport->WorkSize.x - width - 8.0f * dpiScale);
            float posY   = std::clamp(state.settings.windowPosition.y, viewport->WorkPos.y + 8.0f * dpiScale, viewport->WorkPos.y + viewport->WorkSize.y - height - 8.0f * dpiScale);
            ImGui::SetNextWindowPos(ImVec2(posX, posY), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f * dpiScale, 12.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 6.0f * dpiScale));

    bool keepOpen = true;
    if (!ImGui::BeginPopupModal("CuteeSettingsModal", &keepOpen, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::PopStyleVar(4);
        if (!keepOpen && state.modals.settingsOpen)
        {
            state.modals.settingsOpen = false;
            saveAppSettings(state);
        }
        return;
    }

    state.settings.windowPosition = ImGui::GetWindowPos();
    state.settings.windowSize     = ImGui::GetWindowSize();
    state.settings.hasSavedWindow = true;

    ImGuiContext* context      = ImGui::GetCurrentContext();
    int currentPopupStackSize  = context ? context->OpenPopupStack.Size : 1;
    ImVec2 mouse               = ImGui::GetIO().MousePos;
    bool mouseOutsideSettings  =
        mouse.x < state.settings.windowPosition.x || mouse.x > state.settings.windowPosition.x + state.settings.windowSize.x ||
        mouse.y < state.settings.windowPosition.y || mouse.y > state.settings.windowPosition.y + state.settings.windowSize.y;

    bool clickedOutside = !state.settings.justOpened &&
                          !ImGui::IsAnyItemActive() &&
                          mouseOutsideSettings &&
                          state.settings.previousPopupStackSize <= 1 &&
                          currentPopupStackSize <= 1 &&
                          (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right));

    if (clickedOutside)
    {
        saveAppSettings(state);
        state.modals.settingsOpen             = false;
        state.settings.previousPopupStackSize = 0;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        ImGui::PopStyleVar(4);
        return;
    }
    state.settings.previousPopupStackSize = currentPopupStackSize;

    const CuteeColors& themeColors = state.theme.colors;
    ImGui::TextColored(themeColors.accent, "%s", translateText(state, "settings.title", "CuteeBlocks! Settings"));
    ImGui::Separator();

    if (ImGui::BeginTabBar("##SettingsTabs"))
    {
        ImGuiTabItemFlags generalFlags = (state.settings.justOpened && state.settings.activeTab == 0) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(translateText(state, "settings.tab_general", "General"), nullptr, generalFlags))
        {
            state.settings.activeTab = 0;
            float bodyHeight = std::max(120.0f * dpiScale, ImGui::GetContentRegionAvail().y - 44.0f * dpiScale);
            ImGui::BeginChild("##GeneralSettingsScroll", ImVec2(0.0f, bodyHeight), false);
            if (state.settings.restoreGeneralScrollFrames > 0)
            {
                ImGui::SetScrollY(state.settings.generalScrollY);
                state.settings.restoreGeneralScrollFrames--;
            }
            else
            {
                state.settings.generalScrollY = ImGui::GetScrollY();
            }

            ImGui::Spacing();
            int currentLanguageIndex = 0;
            for (int index = 0; index < int(state.settings.languages.size()); index++)
            {
                if (state.settings.languages[index].id == state.settings.languageId)
                {
                    currentLanguageIndex = index;
                    break;
                }
            }
            const char* previewLanguage = state.settings.languages.empty() ? "English" : state.settings.languages[currentLanguageIndex].name.c_str();
            ImGui::SetNextItemWidth(200.0f * dpiScale);
            if (ImGui::BeginCombo(translateText(state, "settings.language", "Language"), previewLanguage))
            {
                for (int index = 0; index < int(state.settings.languages.size()); index++)
                {
                    bool selected = (index == currentLanguageIndex);
                    if (ImGui::Selectable(state.settings.languages[index].name.c_str(), selected))
                    {
                        state.settings.languageId = state.settings.languages[index].id;
                        syncDefaultTabNames(state);
                        refreshAllBlocksForMode(state);
                        saveAppSettings(state);
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            if (ImGui::Button(translateText(state, "settings.open_langs", "Open languages/ Folder")))
                openLanguagesFolder();

            ImGui::SameLine();
            ImGui::BeginDisabled(state.settings.ignoredUpdateFiles.empty());
            if (ImGui::Button(translateText(state, "settings.reset_ignored_updates", "Reset Update Prompts")))
            {
                state.settings.ignoredUpdateFiles.clear();
                saveAppSettings(state);
            }
            ImGui::EndDisabled();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Checkbox(translateText(state, "settings.mouse_keys", "Mouse Keys (Floating Calculator & Keyboard)"), &state.textEdit.mouseInputsEnabled))
                saveAppSettings(state);
            if (ImGui::Checkbox(translateText(state, "settings.grid", "Show Canvas Dot Grid"), &state.settings.showCanvasGrid))
                saveAppSettings(state);
            if (ImGui::Checkbox(translateText(state, "settings.borderless", "Hide Windows Title Bar (Borderless Window)"), &state.window.borderlessWindow))
                saveAppSettings(state);
            if (ImGui::Checkbox(translateText(state, "settings.hide_float_f", "Hide trailing 'f' on float numbers"), &state.settings.hideFloatSuffix))
            {
                refreshAllBlocksForMode(state);
                saveAppSettings(state);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::SetNextItemWidth(240.0f * dpiScale);
            ImGui::SliderInt(translateText(state, "settings.undo_blocks", "Block Undo Steps"), &state.history.maxBlockUndoSteps, 10, 500);
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::SetNextItemWidth(240.0f * dpiScale);
            ImGui::SliderInt(translateText(state, "settings.undo_text", "Pill Text Undo Steps"), &state.textEdit.maxTextUndoSteps, 10, 200);
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::SetNextItemWidth(240.0f * dpiScale);
            ImGui::SliderFloat(translateText(state, "settings.sidebar_scale", "Template Sidebar Scale"), &state.sidebar.templateScale, 0.6f, 2.0f, "%.2fx");
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::SetNextItemWidth(240.0f * dpiScale);
            ImGui::SliderFloat(translateText(state, "settings.code_font_size", "Code Editor Font Size"), &state.codePane.fontSize, 10.0f, 36.0f, "%.0f px");
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button(translateText(state, "settings.reset_defaults", "Reset General Defaults")))
            {
                state.textEdit.mouseInputsEnabled = true;
                state.settings.showCanvasGrid     = true;
                state.window.borderlessWindow     = false;
                state.settings.hideFloatSuffix    = (state.settings.editorMode == EditorMode::Easy);
                state.history.maxBlockUndoSteps   = 100;
                state.textEdit.maxTextUndoSteps   = 50;
                state.sidebar.templateScale       = 1.0f;
                state.codePane.fontSize           = 18.0f;
                refreshAllBlocksForMode(state);
                saveAppSettings(state);
            }
            ImGui::SameLine();
            if (ImGui::Button(translateText(state, "settings.replay_kitty", "Replay Interactive Tutorial")))
            {
                saveAppSettings(state);
                state.modals.settingsOpen = false;
                ImGui::CloseCurrentPopup();
                requestProjectAction(state, PendingUnsavedAction::StartTutorial);
            }

            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        ImGuiTabItemFlags colorsFlags = (state.settings.justOpened && state.settings.activeTab == 1) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(translateText(state, "settings.tab_themes", "Themes & Colors"), nullptr, colorsFlags))
        {
            state.settings.activeTab = 1;
            ImGui::Spacing();

            bool usingSavedTheme = !state.activeSavedThemePath.empty();
            std::string activeThemeLabel;
            if (usingSavedTheme)
                activeThemeLabel = toUtf8(fromUtf8(state.activeSavedThemePath.c_str()).stem()) + (state.activeSavedThemeModified ? "*" : "");
            else if (state.theme.preset == ThemePreset::CuteeLight)
                activeThemeLabel = translateText(state, "settings.preset_light", "Cutee Light");
            else if (state.theme.preset == ThemePreset::Custom)
                activeThemeLabel = translateText(state, "settings.preset_custom", "Custom");
            else
                activeThemeLabel = translateText(state, "settings.preset_dark", "Twilight Dark");

            float buttonHeight = ImGui::GetFrameHeight() + 4.0f * dpiScale;
            ImGui::SetNextItemWidth(220.0f * dpiScale);
            if (ImGui::BeginCombo(translateText(state, "settings.theme_preset", "Theme Preset"), activeThemeLabel.c_str()))
            {
                auto drawBuiltIn = [&](ThemePreset preset, const char* label) {
                    bool selected = !usingSavedTheme && (state.theme.preset == preset);
                    if (ImGui::Selectable(label, selected))
                    {
                        state.activeSavedThemePath.clear();
                        state.activeSavedThemeModified = false;
                        setThemePreset(state, preset);
                        applyCuteeTheme(state);
                        saveAppSettings(state);
                    }
                    if (selected)
                        ImGui::SetItemDefaultFocus();
                };

                drawBuiltIn(ThemePreset::TwilightDark, translateText(state, "settings.preset_dark", "Twilight Dark"));
                drawBuiltIn(ThemePreset::CuteeLight, translateText(state, "settings.preset_light", "Cutee Light"));
                if (!usingSavedTheme && state.theme.preset == ThemePreset::Custom)
                    ImGui::Selectable(translateText(state, "settings.preset_custom", "Custom"), true);

                if (!state.savedThemes.empty())
                {
                    ImGui::Separator();
                    for (std::size_t index = 0; index < state.savedThemes.size(); index++)
                    {
                        const SavedThemeEntry& entry = state.savedThemes[index];
                        bool selected = usingSavedTheme && (state.activeSavedThemePath == entry.filePath);
                        if (ImGui::Selectable((entry.name + "##SavedTheme_" + std::to_string(index)).c_str(), selected))
                        {
                            state.activeSavedThemePath     = entry.filePath;
                            state.activeSavedThemeModified = false;
                            state.theme.preset             = ThemePreset::Custom;
                            state.theme.baseIsLight        = entry.baseIsLight;
                            state.theme.colors             = entry.colors;
                            applyCuteeTheme(state);
                            saveAppSettings(state);
                        }
                        if (selected)
                            ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            ImGui::SameLine();
            if (ImGui::Button(translateText(state, "settings.import_theme", "Import Theme..."), ImVec2(0.0f, buttonHeight)))
                openThemeImportDialog(state);
            ImGui::SameLine();
            if (ImGui::Button(usingSavedTheme
                    ? translateText(state, "settings.save_as_new", "Save As New...")
                    : translateText(state, "settings.export_theme", "Export Theme..."), ImVec2(0.0f, buttonHeight)))
            {
                openThemeExportDialog(state);
            }

            ImGui::Spacing();
            if (usingSavedTheme)
            {
                ImGui::BeginDisabled(!state.activeSavedThemeModified);
                ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
                if (ImGui::Button(translateText(state, "settings.save_theme", "Save (Overwrite) Theme"), ImVec2(0.0f, buttonHeight)))
                {
                    std::string error;
                    bool saved = saveThemeOverwriteActive(state, error);
                    state.status.text      = saved ? translateText(state, "settings.theme_saved", "Saved theme changes! :D") : error;
                    state.status.isError   = !saved;
                    state.status.timestamp = SDL_GetTicks();
                }
                ImGui::PopStyleColor(2);
                ImGui::EndDisabled();

                ImGui::SameLine();
                ImGui::BeginDisabled(!state.activeSavedThemeModified);
                if (ImGui::Button(translateText(state, "settings.revert_theme", "Revert to Saved"), ImVec2(0.0f, buttonHeight)))
                {
                    std::string error;
                    if (revertActiveSavedTheme(state, error))
                    {
                        applyCuteeTheme(state);
                        state.status.text      = translateText(state, "settings.theme_reverted", "Reverted theme to saved file!");
                        state.status.isError   = false;
                        state.status.timestamp = SDL_GetTicks();
                    }
                    else
                    {
                        state.status.text      = error;
                        state.status.isError   = true;
                        state.status.timestamp = SDL_GetTicks();
                    }
                }
                ImGui::EndDisabled();
            }
            else
            {
                if (ImGui::Button(translateText(state, "settings.reset_dark", "Reset to Twilight Dark"), ImVec2(0.0f, buttonHeight)))
                {
                    setThemePreset(state, ThemePreset::TwilightDark);
                    applyCuteeTheme(state);
                    saveAppSettings(state);
                }
                ImGui::SameLine();
                if (ImGui::Button(translateText(state, "settings.reset_light", "Reset to Cutee Light"), ImVec2(0.0f, buttonHeight)))
                {
                    setThemePreset(state, ThemePreset::CuteeLight);
                    applyCuteeTheme(state);
                    saveAppSettings(state);
                }
            }

            ImGui::Spacing();
            float clearButtonW = ImGui::GetFrameHeight();
            ImGui::SetNextItemWidth(std::max(100.0f * dpiScale, ImGui::GetContentRegionAvail().x - clearButtonW - 6.0f * dpiScale));
            ImGui::InputTextWithHint("##ThemeColorSearch", translateText(state, "settings.filter_colors", "Filter colors..."), &state.settings.themeColorSearch);
            ImGui::SameLine(0.0f, 6.0f * dpiScale);
            ImGui::BeginDisabled(state.settings.themeColorSearch.empty());
            if (ImGui::Button("X##ClearThemeColorSearch", ImVec2(clearButtonW, clearButtonW)))
                state.settings.themeColorSearch.clear();
            ImGui::EndDisabled();

            float listHeight = std::max(140.0f * dpiScale, ImGui::GetContentRegionAvail().y - 44.0f * dpiScale);
            ImGui::BeginChild("##ThemeColorList", ImVec2(0.0f, listHeight), true);
            if (state.settings.restoreColorsScrollFrames > 0)
            {
                ImGui::SetScrollY(state.settings.colorsScrollY);
                state.settings.restoreColorsScrollFrames--;
            }
            else
            {
                state.settings.colorsScrollY = ImGui::GetScrollY();
            }

            std::vector<ThemeColorSlot> slots = getThemeColorSlots(state.theme.colors);
            std::string currentCategory;
            bool categoryOpen = true;

            for (const ThemeColorSlot& slot : slots)
            {
                std::string categoryKey = std::string("theme_cat.") + slot.category;
                std::string colorKey    = std::string("theme_col.") + slot.key;
                const char* catLabel    = translateText(state, categoryKey.c_str(), slot.category);
                const char* colLabel    = translateText(state, colorKey.c_str(), slot.label);

                if (!containsIgnoreCase(colLabel, state.settings.themeColorSearch) &&
                    !containsIgnoreCase(catLabel, state.settings.themeColorSearch) &&
                    !containsIgnoreCase(slot.label, state.settings.themeColorSearch) &&
                    !containsIgnoreCase(slot.category, state.settings.themeColorSearch))
                {
                    continue;
                }

                if (currentCategory != slot.category)
                {
                    currentCategory = slot.category;
                    if (!state.settings.themeColorSearch.empty())
                        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                    categoryOpen = ImGui::CollapsingHeader(catLabel, ImGuiTreeNodeFlags_DefaultOpen);
                }
                if (!categoryOpen)
                    continue;

                ImGui::PushID(slot.key);
                ImGui::SetNextItemWidth(220.0f * dpiScale);
                ImGuiColorEditFlags colorFlags = ImGuiColorEditFlags_AlphaBar |
                                                 ImGuiColorEditFlags_AlphaPreviewHalf |
                                                 ImGuiColorEditFlags_DisplayHex;
                if (ImGui::ColorEdit4(colLabel, &slot.value->x, colorFlags))
                {
                    state.theme.preset = ThemePreset::Custom;
                    if (!state.activeSavedThemePath.empty())
                        state.activeSavedThemeModified = true;
                    applyCuteeTheme(state);
                }
                if (ImGui::IsItemDeactivatedAfterEdit())
                    saveAppSettings(state);
                ImGui::PopID();
            }

            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        ImGuiTabItemFlags codeStyleFlags = (state.settings.justOpened && state.settings.activeTab == 2) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(translateText(state, "settings.tab_code_style", "Code Style"), nullptr, codeStyleFlags))
        {
            state.settings.activeTab = 2;
            float bodyHeight = std::max(120.0f * dpiScale, ImGui::GetContentRegionAvail().y - 44.0f * dpiScale);
            ImGui::BeginChild("##CodeStyleScroll", ImVec2(0.0f, bodyHeight), false);

            auto& bgStyle = state.codePane.bgStyle;
            bool changed  = false;
            auto sliderF = [&](const char* label, float* value, float minV, float maxV, const char* fmt = "%.1f") {
                ImGui::SetNextItemWidth(220.0f * dpiScale);
                if (ImGui::SliderFloat(label, value, minV, maxV, fmt))
                    changed = true;
                if (ImGui::IsItemDeactivatedAfterEdit())
                    saveAppSettings(state);
            };

            if (ImGui::CollapsingHeader(translateText(state, "settings.cs_spacing", "Spacing & Spine"), ImGuiTreeNodeFlags_DefaultOpen))
            {
                sliderF("Line Spacing", &bgStyle.lineSpacing, 1.0f, 2.5f, "%.2fx");
                sliderF("Nesting Step Y (px)", &bgStyle.stepY, 0.5f, 10.0f);
                sliderF("Outer Block Pad X (px)", &bgStyle.blockPadX, 0.0f, 16.0f);
                sliderF("Inner Reporter Pad X (px)", &bgStyle.innerPadX, 0.0f, 12.0f);
                sliderF("Argument Pill Pad X (px)", &bgStyle.pillPadX, 0.0f, 12.0f);
                sliderF("Spine Width (glyphs)", &bgStyle.spineWidthGlyphs, 0.5f, 4.0f, "%.2f");
            }

            if (ImGui::CollapsingHeader(translateText(state, "settings.cs_shapes", "Rounding & Borders"), ImGuiTreeNodeFlags_DefaultOpen))
            {
                sliderF("Block Rounding (px)", &bgStyle.blockRounding, 0.0f, 12.0f);
                sliderF("String Rounding (px)", &bgStyle.stringRounding, 0.0f, 12.0f);
                sliderF("Color Rounding (px)", &bgStyle.colorRounding, 0.0f, 12.0f);
                sliderF("Border Thickness (px)", &bgStyle.borderThickness, 0.0f, 4.0f);
                sliderF("Hexagon Tip Max (px)", &bgStyle.hexTipMax, 1.0f, 14.0f);
                sliderF("Octagon Cut Max (px)", &bgStyle.octagonCutMax, 1.0f, 12.0f);
            }

            if (ImGui::CollapsingHeader(translateText(state, "settings.cs_types", "Per-Type Height & Width"), ImGuiTreeNodeFlags_DefaultOpen))
            {
                static const char* kTypeLabels[8] = {
                    "Block (Statement / Container)",
                    "Number / Any (Capsule)",
                    "Bool (Hexagon < >)",
                    "String",
                    "Color",
                    "Vec / Struct / Resource (Octagon)",
                    "Function / Call Arg",
                    "Dropdown / Key (e.g. KEY_D)"
                };
                for (int i = 0; i < 8; i++)
                {
                    ImGui::PushID(i);
                    ImGui::TextUnformatted(kTypeLabels[i]);
                    ImGui::SetNextItemWidth(160.0f * dpiScale);
                    if (ImGui::SliderFloat("Height Inset", &bgStyle.shapeInsetY[i], -6.0f, 12.0f, "%.1f px"))
                        changed = true;
                    if (ImGui::IsItemDeactivatedAfterEdit())
                        saveAppSettings(state);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(160.0f * dpiScale);
                    if (ImGui::SliderFloat("Extra Pad X", &bgStyle.shapePadX[i], -6.0f, 12.0f, "%.1f px"))
                        changed = true;
                    if (ImGui::IsItemDeactivatedAfterEdit())
                        saveAppSettings(state);
                    ImGui::PopID();
                }
            }

            ImGui::Spacing();
            if (ImGui::Button(translateText(state, "settings.cs_reset", "Reset Code Style Defaults")))
            {
                bgStyle = TextEditor::CodeBgStyle{};
                changed = true;
                saveAppSettings(state);
            }

            if (changed && state.codePane.initialized)
                state.codePane.editor.SetCodeBgStyle(bgStyle);

            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        ImGuiTabItemFlags controlsFlags = (state.settings.justOpened && state.settings.activeTab == 3) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(translateText(state, "settings.tab_controls", "Controls"), nullptr, controlsFlags))
        {
            state.settings.activeTab = 3;
            float bodyHeight = std::max(140.0f * dpiScale, ImGui::GetContentRegionAvail().y - 44.0f * dpiScale);
            ImGui::BeginChild("##ControlsSettingsScroll", ImVec2(0.0f, bodyHeight), false);
            drawControlsSettingsTab(state);
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    state.settings.justOpened = false;

    ImGui::Separator();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", translateText(state, "settings.saved_note", "Saved automatically to settings.json"));

    const char* closeLabel = translateText(state, "settings.close", "Close");
    float closeWidth = std::max(90.0f * dpiScale, ImGui::CalcTextSize(closeLabel).x + 24.0f * dpiScale);
    ImGui::SameLine(ImGui::GetWindowWidth() - closeWidth - 14.0f * dpiScale);
    if (ImGui::Button(closeLabel, ImVec2(closeWidth, 0.0f)) || canEscapeCloseCurrentModal())
    {
        saveAppSettings(state);
        state.modals.settingsOpen = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
    ImGui::PopStyleVar(4);
    if (!keepOpen && state.modals.settingsOpen)
    {
        state.modals.settingsOpen = false;
        saveAppSettings(state);
    }
}

static void drawSetupPlaqueModal(EditorState& state)
{
    if (!state.setupDownload.mutex)
        return;

    SDL_LockMutex(state.setupDownload.mutex);
    SetupPlaqueMode mode                    = state.setupDownload.mode;
    bool minimized                          = state.setupDownload.minimized;
    bool needCompiler                       = state.setupDownload.needCompiler;
    std::vector<SdkSpec> missingSdks        = state.setupDownload.missingSdks;
    bool folderExists                       = state.setupDownload.folderExists;
    std::string errorMessage                = state.setupDownload.errorMessage;
    std::vector<DownloadItemProgress> items = state.setupDownload.items;
    SDL_UnlockMutex(state.setupDownload.mutex);

    if (mode == SetupPlaqueMode::None || minimized)
        return;

    if (!ImGui::IsPopupOpen("SetupToolchainModal"))
        ImGui::OpenPopup("SetupToolchainModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(540.0f * dpiScale, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * dpiScale, 14.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 6.0f * dpiScale));

    if (ImGui::BeginPopupModal("SetupToolchainModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        if (mode == SetupPlaqueMode::ConfirmDownload)
        {
            ImGui::TextColored(themeColors.statusWarning, "%s", translateText(state, "setup.missing_title", "Missing tools :c"));
            ImGui::Spacing();

            std::string sdkNames;
            for (std::size_t index = 0; index < missingSdks.size(); index++)
            {
                if (index > 0) sdkNames += ", ";
                sdkNames += missingSdks[index].displayName;
            }

            if (needCompiler && !sdkNames.empty())
                ImGui::TextWrapped(translateText(state, "setup.missing_both", "Required Compiler and %s not found, click Download to auto-download them :3"), sdkNames.c_str());
            else if (needCompiler)
                ImGui::TextWrapped("%s", translateText(state, "setup.missing_compiler", "Required Compiler not found, click Download to auto-download it :3"));
            else
                ImGui::TextWrapped(translateText(state, "setup.missing_sdks", "Required %s not found, click Download to auto-download it :3"), sdkNames.c_str());

            ImGui::Spacing();
            ImGui::TextWrapped("%s", folderExists
                ? translateText(state, "setup.folder_update", "Missing components will be downloaded into \"Compilers+Libraries\"!")
                : translateText(state, "setup.folder_create", "A new folder named \"Compilers+Libraries\" will be created with all the required components!"));

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
            if (ImGui::Button(translateText(state, "setup.download", "Download"), ImVec2(128.0f * dpiScale, 34.0f * dpiScale)) ||
                ImGui::IsKeyPressed(ImGuiKey_Enter, false))
            {
                startToolchainDownload(state.setupDownload);
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button(translateText(state, "setup.cancel", "Cancel"), ImVec2(118.0f * dpiScale, 34.0f * dpiScale)) ||
                canEscapeCloseCurrentModal())
            {
                cancelToolchainDownload(state.setupDownload);
            }
        }
        else if (mode == SetupPlaqueMode::Downloading)
        {
            ImGui::TextColored(themeColors.accent, "%s", translateText(state, "setup.started", "Download started! :D"));
            ImGui::Spacing();

            for (const DownloadItemProgress& item : items)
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
                ImGui::ProgressBar(std::clamp(item.progress, 0.0f, 1.0f), ImVec2(-1.0f, 20.0f * dpiScale));
                ImGui::Spacing();
            }

            if (ImGui::Button(translateText(state, "setup.minimize", "Minimize"), ImVec2(118.0f * dpiScale, 34.0f * dpiScale)))
            {
                state.setupDownload.minimized = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(translateText(state, "setup.cancel", "Cancel"), ImVec2(118.0f * dpiScale, 34.0f * dpiScale)) ||
                canEscapeCloseCurrentModal())
            {
                cancelToolchainDownload(state.setupDownload);
            }
        }
        else if (mode == SetupPlaqueMode::Error)
        {
            ImGui::TextColored(themeColors.statusError, "%s", translateText(state, "setup.failed", "Download Failed :c"));
            ImGui::Spacing();
            ImGui::TextWrapped("%s", errorMessage.c_str());
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
            if (ImGui::Button(translateText(state, "setup.retry", "Retry"), ImVec2(118.0f * dpiScale, 34.0f * dpiScale)) ||
                ImGui::IsKeyPressed(ImGuiKey_Enter, false))
            {
                if (state.setupDownload.isAssetDownload)
                    startStarterAssetsDownload(state.setupDownload, state.setupDownload.assetZipUrl, state.setupDownload.assetDestDir);
                else
                    startToolchainDownload(state.setupDownload);
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button(translateText(state, "setup.cancel", "Cancel"), ImVec2(118.0f * dpiScale, 34.0f * dpiScale)) ||
                canEscapeCloseCurrentModal())
            {
                cancelToolchainDownload(state.setupDownload);
            }
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);
}

static void drawStatusDetailsModal(EditorState& state)
{
    if (!state.modals.detailsOpen)
        return;

    if (!ImGui::IsPopupOpen("StatusDetailsModal"))
        ImGui::OpenPopup("StatusDetailsModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(600.0f * dpiScale, 400.0f * dpiScale), ImGuiCond_Appearing);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * dpiScale, 14.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 8.0f * dpiScale));

    static int         currentErrorIndex = 0;
    static std::size_t lastErrorCount    = 0;
    static Uint64      lastTimestamp     = 0;
    if (state.status.timestamp != lastTimestamp || state.status.errorBlockIds.size() != lastErrorCount)
    {
        currentErrorIndex = 0;
        lastTimestamp     = state.status.timestamp;
        lastErrorCount    = state.status.errorBlockIds.size();
    }

    bool keepOpen = true;
    if (ImGui::BeginPopupModal("StatusDetailsModal", &keepOpen, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::TextColored(state.modals.detailsIsError ? themeColors.statusError : themeColors.accent, "%s", state.modals.detailsTitle.c_str());
        ImGui::Separator();

        float scrollHeight = std::max(100.0f * dpiScale, ImGui::GetContentRegionAvail().y - 38.0f * dpiScale);
        ImGui::BeginChild("##DetailsScrollRegion", ImVec2(0.0f, scrollHeight), true);

        if (!state.modals.detailsBody.empty())
        {
            if (state.modals.detailsIsError && state.codeFont)
                ImGui::PushFont(state.codeFont, std::max(13.0f, state.codePane.fontSize * 0.85f));
            ImGui::TextWrapped("%s", state.modals.detailsBody.c_str());
            if (state.modals.detailsIsError && state.codeFont)
                ImGui::PopFont();
        }

        if (!state.modals.detailsCode.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(themeColors.accent, "%s", translateText(state, "details.cpp_equiv", "C++ Equivalent:"));
            if (state.codeFont)
                ImGui::PushFont(state.codeFont, std::max(13.0f, state.codePane.fontSize * 0.85f));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, themeColors.codeBg);
            ImGui::BeginChild("##DetailsCodeBox", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders);
            ImGui::TextColored(themeColors.codeText, "%s", state.modals.detailsCode.c_str());
            ImGui::EndChild();
            ImGui::PopStyleColor();
            if (state.codeFont)
                ImGui::PopFont();
        }
        ImGui::EndChild();
        ImGui::Separator();

        const char* copyLabel = translateText(state, "details.copy", "Copy Text");
        float copyWidth = std::max(105.0f * dpiScale, ImGui::CalcTextSize(copyLabel).x + 22.0f * dpiScale);
        if (ImGui::Button(copyLabel, ImVec2(copyWidth, 0.0f)))
        {
            std::string copied = state.modals.detailsBody;
            if (!state.modals.detailsCode.empty())
                copied += "\n\n" + state.modals.detailsCode;
            ImGui::SetClipboardText(copied.c_str());
        }

        if (state.modals.detailsIsError && !state.status.errorBlockIds.empty())
        {
            int errorCount = int(state.status.errorBlockIds.size());
            currentErrorIndex = std::clamp(currentErrorIndex, 0, errorCount - 1);

            auto jumpToIndex = [&](int targetIdx) {
                int targetBlockId = state.status.errorBlockIds[targetIdx];
                focusCanvasOnBlock(state, targetBlockId);
                state.codePane.syncScrollToBlockId = targetBlockId;
                state.modals.detailsOpen           = false;
                ImGui::CloseCurrentPopup();
            };

            ImGui::SameLine();
            std::string jumpLabel = std::string(translateText(state, "details.jump_error", "Jump to Error Block"));
            if (errorCount > 1)
                jumpLabel += " (" + std::to_string(currentErrorIndex + 1) + "/" + std::to_string(errorCount) + ")";
            float jumpWidth = std::max(140.0f * dpiScale, ImGui::CalcTextSize(jumpLabel.c_str()).x + 22.0f * dpiScale);
            if (ImGui::Button(jumpLabel.c_str(), ImVec2(jumpWidth, 0.0f)))
                jumpToIndex(currentErrorIndex);

            if (errorCount > 1)
            {
                ImGui::SameLine();
                if (ImGui::Button("<##PrevErrBlock"))
                    currentErrorIndex = (currentErrorIndex + errorCount - 1) % errorCount;
                ImGui::SameLine();
                if (ImGui::Button(">##NextErrBlock"))
                    currentErrorIndex = (currentErrorIndex + 1) % errorCount;
            }
        }

        if (!state.modals.detailsDocUrl.empty())
        {
            ImGui::SameLine();
            const char* docsLabel = translateText(state, "details.docs", "Open Docs");
            float docsWidth = std::max(105.0f * dpiScale, ImGui::CalcTextSize(docsLabel).x + 22.0f * dpiScale);
            if (ImGui::Button(docsLabel, ImVec2(docsWidth, 0.0f)))
                SDL_OpenURL(state.modals.detailsDocUrl.c_str());
        }

        const char* closeLabel = translateText(state, "details.close", "Close");
        float closeWidth = std::max(90.0f * dpiScale, ImGui::CalcTextSize(closeLabel).x + 22.0f * dpiScale);
        ImGui::SameLine(ImGui::GetWindowWidth() - closeWidth - 16.0f * dpiScale);
        if (ImGui::Button(closeLabel, ImVec2(closeWidth, 0.0f)) || canEscapeCloseCurrentModal())
        {
            state.modals.detailsOpen = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);
    if (!keepOpen)
        state.modals.detailsOpen = false;
}

static void drawPackUpdateModal(EditorState& state)
{
    if (!state.modals.packUpdateOpen)
        return;

    if (!ImGui::IsPopupOpen("PackUpdateModal"))
        ImGui::OpenPopup("PackUpdateModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * dpiScale, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * dpiScale, 16.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    if (ImGui::BeginPopupModal("PackUpdateModal", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(themeColors.statusWarning, "%s", translateText(state, "pack_update.title", "Updated Built-In Files Available"));
        ImGui::Separator();
        ImGui::TextWrapped("%s", translateText(state, "pack_update.body", "These default files in packs/ or languages/ differ from the built-in version. Overwrite them with the latest defaults?"));
        ImGui::Spacing();
        for (const OutdatedPackInfo& info : state.modals.outdatedPacks)
            ImGui::BulletText("packs/%s", info.filename.c_str());
        for (const OutdatedLanguageInfo& info : state.modals.outdatedLanguages)
            ImGui::BulletText("languages/%s", info.filename.c_str());
        ImGui::Spacing();
        ImGui::Checkbox(translateText(state, "pack_update.dont_ask", "Do not suggest updating these files anymore"), &state.modals.packUpdateDontAskAgain);
        ImGui::Spacing();
        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
        if (ImGui::Button(translateText(state, "pack_update.overwrite", "Update Files"), ImVec2(160.0f * dpiScale, 32.0f * dpiScale)))
        {
            // Preserve clean project state when refreshing built-in files on startup
            bool wasDirty     = state.project.dirty;
            bool prevSuppress = state.project.suppressDirtyTracking;
            if (!wasDirty)
                state.project.suppressDirtyTracking = true;

            if (!state.modals.outdatedPacks.empty())
            {
                overwriteOutdatedDefaultPacks(state.modals.outdatedPacks);
                loadBlockPacks(state.packs, state.blockTemplates);
                refreshBlockMetadataFromTemplates(state);
            }
            if (!state.modals.outdatedLanguages.empty())
            {
                overwriteOutdatedDefaultLanguages(state.modals.outdatedLanguages);
                loadLanguagePacks(state.settings.languages);
                syncDefaultTabNames(state);
            }
            refreshAllBlocksForMode(state);
            markCodeNeedToUpdate(state);

            state.project.suppressDirtyTracking  = prevSuppress;
            state.modals.outdatedPacks.clear();
            state.modals.outdatedLanguages.clear();
            state.modals.packUpdateDontAskAgain = false;
            state.modals.packUpdateOpen         = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button(translateText(state, "pack_update.keep", "Keep Mine"), ImVec2(140.0f * dpiScale, 32.0f * dpiScale)))
        {
            if (state.modals.packUpdateDontAskAgain)
            {
                auto addIgnored = [&](const std::string& key) {
                    auto& ignored = state.settings.ignoredUpdateFiles;
                    if (std::find(ignored.begin(), ignored.end(), key) == ignored.end())
                        ignored.push_back(key);
                };
                for (const OutdatedPackInfo& info : state.modals.outdatedPacks)
                    addIgnored("packs/" + info.filename);
                for (const OutdatedLanguageInfo& info : state.modals.outdatedLanguages)
                    addIgnored("languages/" + info.filename);
                saveAppSettings(state);
            }

            state.modals.outdatedPacks.clear();
            state.modals.outdatedLanguages.clear();
            state.modals.packUpdateDontAskAgain = false;
            state.modals.packUpdateOpen         = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
}

static void drawMissingPackModal(EditorState& state)
{
    if (!state.modals.missingPackOpen)
        return;

    if (!ImGui::IsPopupOpen("MissingPackModal"))
        ImGui::OpenPopup("MissingPackModal");

    const CuteeColors& themeColors = state.theme.colors;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * dpiScale, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * dpiScale, 16.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    if (ImGui::BeginPopupModal("MissingPackModal", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(themeColors.statusError, "%s", translateText(state, "pack_missing.title", "Missing Pack Blocks Detected"));
        ImGui::Separator();
        ImGui::TextWrapped("%s", translateText(state, "pack_missing.body", "This project uses block templates from packs that are not installed. They were loaded safely as placeholder blocks so nothing is lost when you save!"));
        ImGui::Spacing();
        for (const std::string& templateId : state.modals.missingTemplateIds)
            ImGui::BulletText("%s", templateId.c_str());
        ImGui::Separator();
        if (ImGui::Button(translateText(state, "vk.ok", "OK"), ImVec2(110.0f * dpiScale, 30.0f * dpiScale)))
        {
            state.modals.missingPackOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
}

#pragma endregion

#pragma region Main Render & Lifecycle

void updateSetupPlaque(EditorState& state)
{
    pollThemeDialogs(state);
    pollProjectDialogs(state);

    if (state.modals.storageDialogMutex)
    {
        SDL_LockMutex(state.modals.storageDialogMutex);
        if (state.modals.hasPendingStoragePath)
        {
            state.modals.customStoragePath     = std::move(state.modals.pendingStoragePath);
            state.modals.hasPendingStoragePath = false;
            state.modals.storageChoiceMode     = 2;
        }
        SDL_UnlockMutex(state.modals.storageDialogMutex);
    }

    bool wasAssetDownload = state.setupDownload.isAssetDownload;
    if (pollToolchainDownload(state.setupDownload))
    {
        if (wasAssetDownload)
        {
            state.setupDownload.isAssetDownload   = false;
            state.interaction.dynamicSymbolsDirty = true;
            state.status.text                     = translateText(state, "setup.assets_done", "Example assets downloaded! :D");
            state.status.isError                  = false;
            state.status.timestamp                = SDL_GetTicks();
        }
        else
        {
            triggerBuildAndRun(state);
        }
    }
}

void renderEditorUI(EditorState& state)
{
    ensureKeybindsInitialized(state.keybinds);
    state.frameDrawCallbacks.clear();
    state.textEdit.fieldPopup.pillClickedThisFrame = false;

    ImGuiIO& io = ImGui::GetIO();
    bool setupBlocking = (state.setupDownload.mode != SetupPlaqueMode::None && !state.setupDownload.minimized);
    bool anyModalOpen  = state.modals.settingsOpen || state.modals.welcomeOpen || state.modals.unsavedOpen ||
                         state.modals.detailsOpen || state.modals.firstLaunchOpen || state.modals.packUpdateOpen ||
                         state.modals.missingPackOpen || state.modals.packsBrowserOpen || state.modals.renameSymbolOpen ||
                         setupBlocking;
    bool popupOpen     = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    bool typingInText  = io.WantTextInput || state.textEdit.activeTarget != ActiveTextTarget::None ||
                         state.textEdit.editingBlockId != -1 || state.codePane.focused || state.codePane.editMode;

    // Run / Save hotkeys work even while editing a pill (auto-committing first); New/Open stay off during text input
    if (!anyModalOpen && !popupOpen)
    {
        if (isHotkeyPressed(state, HotkeyAction::RunBuild, false))
        {
            stopEditingArgument(state);
            triggerBuildAndRun(state);
        }
        else if (isHotkeyPressed(state, HotkeyAction::SaveProjectAs, false))
        {
            stopEditingArgument(state);
            openProjectSaveDialog(state, true);
        }
        else if (isHotkeyPressed(state, HotkeyAction::SaveProject, false))
        {
            stopEditingArgument(state);
            openProjectSaveDialog(state, false);
        }
        else if (!typingInText)
        {
            if (isHotkeyPressed(state, HotkeyAction::OpenProject, false))
                requestProjectAction(state, PendingUnsavedAction::OpenProject);
            else if (isHotkeyPressed(state, HotkeyAction::NewProject, false))
                requestProjectAction(state, PendingUnsavedAction::NewProject);
        }
    }

    // Global Block Undo / Redo & Camera Navigation hotkeys
    if (!anyModalOpen && !typingInText && state.interaction.draggedBlockId == -1 && !popupOpen)
    {
        if (isHotkeyPressed(state, HotkeyAction::Redo, true))
            redoBlockHistory(state);
        else if (isHotkeyPressed(state, HotkeyAction::Undo, true))
            undoBlockHistory(state);

        if (isHotkeyPressed(state, HotkeyAction::NavBack, false))
            navigateCameraBack(state);
        else if (isHotkeyPressed(state, HotkeyAction::NavForward, false))
            navigateCameraForward(state);
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags hostFlags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
                                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                 ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::Begin("##MainDockHost", nullptr, hostFlags);
    ImGui::PopStyleVar(4);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    drawTopToolbar(state);

    float toolbarHeight = getToolbarHeight();
    float statusHeight  = ImGui::GetFrameHeight() + 8.0f * ImGui::GetStyle().FontScaleDpi;
    ImVec2 dockSize(viewport->WorkSize.x, std::max(100.0f, viewport->WorkSize.y - toolbarHeight - statusHeight));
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

        ImGui::DockBuilderDockWindow("Block Templates", dockLeft);
        ImGui::DockBuilderDockWindow("Canvas", dockCenter);
        ImGui::DockBuilderDockWindow("Generated C++", dockRight);
        ImGui::DockBuilderFinish(dockspaceId);
    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, -statusHeight), dockFlags);
    drawBottomStatusBar(state, statusHeight);
    ImGui::PopStyleVar();
    ImGui::End();

    drawTemplateSidebar(state);
    drawBlockCanvasWindow(state);
    drawCodePaneWindow(state);

    if (!anyModalOpen)
        drawInteractiveTutorial(state);

    VirtualInputStrings virtualStrings;
    virtualStrings.chooseOption         = translateText(state, "vk.choose_option", virtualStrings.chooseOption);
    virtualStrings.custom               = translateText(state, "vk.custom", virtualStrings.custom);
    virtualStrings.colorPicker          = translateText(state, "vk.color_picker", virtualStrings.colorPicker);
    virtualStrings.applyColor           = translateText(state, "vk.apply_color", virtualStrings.applyColor);
    virtualStrings.resetColorTip        = translateText(state, "vk.reset_color_tip", virtualStrings.resetColorTip);
    virtualStrings.back                 = translateText(state, "vk.back", virtualStrings.back);
    virtualStrings.filter               = translateText(state, "vk.filter", virtualStrings.filter);
    virtualStrings.number               = translateText(state, "vk.number", virtualStrings.number);
    virtualStrings.keyboard             = translateText(state, "vk.keyboard", virtualStrings.keyboard);
    virtualStrings.numPad               = translateText(state, "vk.num_pad", virtualStrings.numPad);
    virtualStrings.options              = translateText(state, "vk.options", virtualStrings.options);
    virtualStrings.noMatch              = translateText(state, "vk.no_match", virtualStrings.noMatch);
    virtualStrings.vars                 = translateText(state, "vk.vars", virtualStrings.vars);
    virtualStrings.funcs                = translateText(state, "vk.funcs", virtualStrings.funcs);
    virtualStrings.types                = translateText(state, "vk.types", virtualStrings.types);
    virtualStrings.lists                = translateText(state, "vk.lists", virtualStrings.lists);
    virtualStrings.structs              = translateText(state, "vk.structs", virtualStrings.structs);
    virtualStrings.colors               = translateText(state, "vk.colors", virtualStrings.colors);
    virtualStrings.shift                = translateText(state, "vk.shift", virtualStrings.shift);
    virtualStrings.caps                 = translateText(state, "vk.caps", virtualStrings.caps);
    virtualStrings.shiftTip             = translateText(state, "vk.shift_tip", virtualStrings.shiftTip);
    virtualStrings.clear                = translateText(state, "vk.clear", virtualStrings.clear);
    virtualStrings.space                = translateText(state, "vk.space", virtualStrings.space);
    virtualStrings.ok                   = translateText(state, "vk.ok", virtualStrings.ok);
    virtualStrings.foldVars             = translateText(state, "vk.fold_vars", virtualStrings.foldVars);
    virtualStrings.defaultRussianLayout = (state.settings.languageId == "ru");

    if (state.textEdit.activeTarget == ActiveTextTarget::BlockPill)
    {
        Block* editBlock = findBlock(state, state.textEdit.editingBlockId);
        std::vector<ArgumentSlot>* editSlots = editBlock
            ? getEditableSlotVector(state, editBlock->id, state.textEdit.editingBranchIndex)
            : nullptr;

        if (editBlock && editSlots &&
            state.textEdit.editingArgumentIndex >= 0 &&
            state.textEdit.editingArgumentIndex < int(editSlots->size()))
        {
            const FieldSpec* fieldSpec = (state.textEdit.editingBranchIndex < 0)
                ? getBlockFieldSpec(state, *editBlock, state.textEdit.editingArgumentIndex)
                : nullptr;
            FieldSpec fallbackField{ FieldKind::Text, "Value" };
            FieldSpec translatedField = fieldSpec ? *fieldSpec : fallbackField;
            ArgumentSlot& activeSlot  = (*editSlots)[state.textEdit.editingArgumentIndex];

            if (translatedField.acceptsReporter && translatedField.kind != FieldKind::Dropdown)
            {
                if (activeSlot.expectedType == ValueType::Bool)
                {
                    translatedField.kind    = FieldKind::Dropdown;
                    translatedField.options = {
                        { translateText(state, "opt.true", "true  (true)"), "true", {}, false },
                        { translateText(state, "opt.false", "false (false)"), "false", {}, false }
                    };
                }
                else if (activeSlot.expectedType == ValueType::Number)
                {
                    translatedField.kind = FieldKind::Number;
                }
                else if (activeSlot.expectedType == ValueType::String)
                {
                    translatedField.kind = FieldKind::Text;
                }
            }

            if (!translatedField.label.empty())
                translatedField.label = translateText(state, ("field." + translatedField.label).c_str(), translatedField.label.c_str());

            for (DropdownOption& option : translatedField.options)
            {
                std::string presetKey = !translatedField.preset.empty()
                    ? ("opt." + translatedField.preset + "." + option.value)
                    : "";
                const char* localizedHit = !presetKey.empty() ? translateText(state, presetKey.c_str(), nullptr) : nullptr;
                option.label = localizedHit
                    ? localizedHit
                    : translateText(state, ("opt." + option.value).c_str(), option.label.c_str());
            }

            if (state.textEdit.fieldPopup.justOpened && activeSlot.expectedType == ValueType::Color)
            {
                SDL_Color resolved{};
                if (tryResolvePillColorSwatch(state, &translatedField, activeSlot.literal, resolved))
                {
                    state.textEdit.fieldPopup.pickedRgba[0]   = resolved.r / 255.0f;
                    state.textEdit.fieldPopup.pickedRgba[1]   = resolved.g / 255.0f;
                    state.textEdit.fieldPopup.pickedRgba[2]   = resolved.b / 255.0f;
                    state.textEdit.fieldPopup.pickedRgba[3]   = resolved.a / 255.0f;
                    state.textEdit.fieldPopup.hasInitialColor = true;
                }
            }

            std::vector<TypedSuggestionChip> typedChips = collectTypedSuggestionsForField(state, translatedField, &activeSlot);
            bool virtualEdited = false;
            bool keepOpen = drawFloatingFieldPopup(
                state.textEdit.fieldPopup, translatedField, activeSlot.literal, state.theme.colors,
                state.textEdit.mouseInputsEnabled, state.textEdit.maxTextUndoSteps, virtualEdited,
                virtualStrings, typedChips
            );

            if (virtualEdited)
            {
                activeSlot.shadowLiteral = activeSlot.literal;
                measureBlockParts(state, *editBlock, state.blockFont);
                layoutAllBlocks(state);
                if (state.textEdit.editingBranchIndex < 0)
                    editBlock->label = buildBlockCode(getBlockDisplayFormat(state, *editBlock), collectSlotTexts(state, editBlock->slots));
                markBlockAndAncestorsDirty(state, editBlock->id);
                markCodeNeedToUpdate(state);
            }

            bool clickedOutside = (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) &&
                                  !state.textEdit.fieldPopup.windowHovered &&
                                  !state.textEdit.fieldPopup.pillHovered &&
                                  !state.textEdit.fieldPopup.pillClickedThisFrame;
            if (!keepOpen)
                stopEditingArgument(state, true);
            else if (clickedOutside)
                stopEditingArgument(state, false);
        }
        else
        {
            stopEditingArgument(state);
        }
    }
    else if (state.textEdit.activeTarget == ActiveTextTarget::TemplateSearch)
    {
        state.textEdit.fieldPopup.placeBesidePanel = true;
        state.textEdit.fieldPopup.avoidRect        = state.interaction.templatePaneRect;

        FieldSpec searchField{ FieldKind::Text, translateText(state, "sidebar.search_hint", "Search blocks..."), "", "none" };
        bool virtualEdited = false;
        bool keepOpen = drawFloatingFieldPopup(
            state.textEdit.fieldPopup, searchField, state.sidebar.templateSearch, state.theme.colors,
            state.textEdit.mouseInputsEnabled, state.textEdit.maxTextUndoSteps, virtualEdited, virtualStrings
        );

        bool clickedOutside = (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) &&
                              !state.textEdit.fieldPopup.windowHovered &&
                              !state.textEdit.fieldPopup.pillHovered &&
                              !state.textEdit.fieldPopup.pillClickedThisFrame;
        if (!keepOpen)
            stopEditingArgument(state, true);
        else if (clickedOutside)
            stopEditingArgument(state, false);
    }
    else if (state.textEdit.activeTarget == ActiveTextTarget::TabRename)
    {
        FieldSpec tabField{ FieldKind::Text, translateText(state, "tab.menu_rename", "Rename"), "", "none" };
        bool virtualEdited = false;
        bool keepOpen = drawFloatingFieldPopup(
            state.textEdit.fieldPopup, tabField, state.tabRenameBuffer, state.theme.colors,
            state.textEdit.mouseInputsEnabled, state.textEdit.maxTextUndoSteps, virtualEdited, virtualStrings
        );

        bool clickedOutside = (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right)) &&
                              !state.textEdit.fieldPopup.windowHovered &&
                              !state.textEdit.fieldPopup.pillHovered &&
                              !state.textEdit.fieldPopup.pillClickedThisFrame;
        if (!keepOpen || clickedOutside)
        {
            if (state.renamingTabId != -1)
            {
                renameScriptTab(state, state.renamingTabId, state.tabRenameBuffer);
                state.renamingTabId = -1;
            }
            stopEditingArgument(state, !clickedOutside);
        }
    }

    if (state.tutorial.active && state.textEdit.activeTarget != ActiveTextTarget::None &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
    {
        if (ImGuiWindow* popupWindow = ImGui::FindWindowByName("##CuteFieldPopup"); popupWindow && popupWindow->WasActive)
            ImGui::BringWindowToDisplayFront(popupWindow);
    }

    // Single-priority modal dispatcher so two root modals never ping-pong OpenPopup() against each other
    if (state.modals.packUpdateOpen)
        drawPackUpdateModal(state);
    else if (state.modals.firstLaunchOpen)
        drawFirstLaunchModal(state);
    else if (state.modals.welcomeOpen)
        drawWelcomeModal(state);
    else if (state.modals.unsavedOpen)
        drawUnsavedChangesModal(state);
    else if (setupBlocking)
        drawSetupPlaqueModal(state);
    else if (state.modals.missingPackOpen)
        drawMissingPackModal(state);
    else if (state.modals.detailsOpen)
        drawStatusDetailsModal(state);
    else if (state.modals.renameSymbolOpen)
        drawRenameSymbolModal(state);
    else if (state.modals.packsBrowserOpen)
        drawPacksBrowserModal(state);
    else if (state.modals.settingsOpen)
        drawSettingsModal(state);
    else
        state.settings.previousPopupStackSize = 0;
}

void cleanupEditor(EditorState& state)
{
    saveAppSettings(state);
    state.canvasRenderer.shutdown();

    if (state.status.runningGameProcess)
    {
        SDL_DestroyProcess(state.status.runningGameProcess);
        state.status.runningGameProcess = nullptr;
    }
    if (state.themeDialogMutex)
    {
        SDL_DestroyMutex(state.themeDialogMutex);
        state.themeDialogMutex = nullptr;
    }
    if (state.project.dialogMutex)
    {
        SDL_DestroyMutex(state.project.dialogMutex);
        state.project.dialogMutex = nullptr;
    }

    cancelToolchainDownload(state.setupDownload);
    if (state.setupDownload.mutex)
    {
        SDL_DestroyMutex(state.setupDownload.mutex);
        state.setupDownload.mutex = nullptr;
    }

    if (state.modals.storageDialogMutex)
    {
        SDL_DestroyMutex(state.modals.storageDialogMutex);
        state.modals.storageDialogMutex = nullptr;
    }

    if (state.codePane.initialized)
        state.codePane.editor.ClearLineDecorator();

}

#pragma endregion