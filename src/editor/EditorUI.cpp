// EditorUI.cpp : Sleek Top Toolbar, Block Templates sidebar, Generated C++ window, Status bar, and Modals

#include "EditorUI.h"
#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CuteeTheme.h"
#include "ProjectIO.h"
#include "Settings.h"
#include "Tutorial.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <imgui_internal.h> // For DockBuilderSplitNode & FindWindowByName
#include <imgui_stdlib.h>   // For ImGui::InputTextWithHint with std::string
#include <vector>

#pragma region Helpers & Custom Vector Icons

static float getToolbarHeight()
{
    float s = ImGui::GetStyle().FontScaleDpi;
    return ImGui::GetFrameHeight() + 12.0f * s;
}

// Draws a tooltip with proper padding even when called inside a zero-padding dock host
static void showCuteTooltip(const char* text)
{
    float s = ImGui::GetStyle().FontScaleDpi;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10.0f * s, 7.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(8.0f * s, 5.0f * s));
    if (ImGui::BeginItemTooltip())
    {
        ImGui::TextUnformatted(text);
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(4);
}

static void drawCurvyArrowIcon(ImDrawList* dl, ImVec2 center, float btnH, ImU32 col, bool isRedo)
{
    float r      = btnH * 0.24f;
    float stroke = std::max(2.0f, btnH * 0.10f);
    float dir    = isRedo ? -1.0f : 1.0f; // Undo curves on the right and points left; Redo mirrors it

    ImVec2 arcCenter(center.x + dir * (r * 0.20f), center.y + r * 0.35f);

    // 1. Curved arrow body
    dl->PathClear();
    if (!isRedo)
        dl->PathArcTo(arcCenter, r, 1.5f, -1.5f, 16); // Bottom-right -> Top
    else
        dl->PathArcTo(arcCenter, r, 1.5f,  5.0f, 16); // Bottom-left  -> Top
    dl->PathStroke(col, ImDrawFlags_None, stroke);

    // 2. Triangle arrowhead at the top of the arc
    ImVec2 topPt(arcCenter.x, arcCenter.y - r);
    float headLen   = btnH * 0.22f;
    float headHalfH = btnH * 0.17f;

    ImVec2 pTip(topPt.x - dir * headLen,         topPt.y);
    ImVec2 pTop(topPt.x + dir * (stroke * 0.4f), topPt.y - headHalfH);
    ImVec2 pBot(topPt.x + dir * (stroke * 0.4f), topPt.y + headHalfH);

    dl->AddTriangleFilled(pTip, pTop, pBot, col);
}

static void drawGearIcon(ImDrawList* dl, ImVec2 center, float btnH, ImU32 col)
{
    constexpr float PI = 3.14159265f;
    float ringR     = btnH * 0.25f;
    float ringThick = std::max(2.0f, btnH * 0.13f);
    float toothLen  = btnH * 0.39f;
    float toothW    = std::max(2.2f, btnH * 0.14f);

    dl->AddCircle(center, ringR, col, 24, ringThick);

    for (int i = 0; i < 8; i++)
    {
        float a  = float(i) * (PI / 4.0f);
        float cx = std::cos(a);
        float sy = std::sin(a);
        ImVec2 p0(center.x + cx * ringR,    center.y + sy * ringR);
        ImVec2 p1(center.x + cx * toothLen, center.y + sy * toothLen);
        dl->AddLine(p0, p1, col, toothW);
    }
}


static void focusCanvasOnBlock(EditorState& state, int blockId)
{
    Block* target = findBlock(state, blockId);
    if (!target)
        return;

    // Unfold any folded ancestor container so the target block is visible
    bool unfoldedAny = false;
    int curId = target->parentId;
    int maxSteps = int(state.blocks.size()) + 1;
    for (int step = 0; curId != -1 && step < maxSteps; step++)
    {
        Block* parent = findBlock(state, curId);
        if (!parent)
            break;
        if (parent->viewMode == ContainerViewMode::Folded)
        {
            parent->viewMode = ContainerViewMode::Expanded;
            parent->partsNeedToUpdate = true;
            unfoldedAny = true;
        }
        curId = parent->parentId;
    }
    if (unfoldedAny)
        layoutAllBlocks(state);

    // Switch to the block's Script Tab if it's on another tab
    if (target->tabId != state.activeTabId)
        switchActiveTab(state, target->tabId);

    selectSingleBlock(state, blockId);

    // Center the canvas camera on the target block
    float s = ImGui::GetStyle().FontScaleDpi;
    float ez = std::max(0.01f, state.zoom * s);
    float centerX = target->rect.x + target->rect.w * 0.5f;
    float centerY = target->rect.y + target->headerHeight * 0.5f;

    if (state.canvasSize.x > 1.0f && state.canvasSize.y > 1.0f)
    {
        state.camX = centerX - (state.canvasSize.x * 0.5f) / ez;
        state.camY = centerY - (state.canvasSize.y * 0.5f) / ez;
        syncActiveTabCamera(state);
    }
}

#pragma endregion

#pragma region Top Toolbar & Bottom Status Bar

static void openLanguagesFolder()
{
    std::filesystem::path langDir = findAppRootDir() / "languages";
    std::error_code ec;
    std::filesystem::create_directories(langDir, ec);
    std::string url = "file:///" + toUtf8(langDir);
    SDL_OpenURL(url.c_str());
}

static void syncDefaultTabNames(EditorState& state)
{
    std::string newMain = tr(state, "tab.main", "Main");
    for (ScriptTab& tab : state.tabs)
    {
        bool isDefaultMain = (tab.name == "Main");
        if (!isDefaultMain)
        {
            for (const LanguagePack& lp : state.languages)
            {
                if (auto it = lp.ui.find("tab.main"); it != lp.ui.end() && tab.name == it->second)
                {
                    isDefaultMain = true;
                    break;
                }
            }
        }
        if (isDefaultMain)
            tab.name = newMain;
    }
}

static void drawTopToolbar(EditorState& state)
{
    const CuteeColors& tc = state.theme.colors;
    ImGuiStyle& style = ImGui::GetStyle();
    float s = style.FontScaleDpi;
    float toolbarH = getToolbarHeight();
    float btnH = ImGui::GetFrameHeight();
    float padY = (toolbarH - btnH) * 0.5f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, tc.windowBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##TopToolbar", ImVec2(0.0f, toolbarH), false, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * s, 6.0f * s));
    ImGui::SetCursorPos(ImVec2(12.0f * s, padY));

    float padX     = style.FramePadding.x * 2.0f;
    const char* fileLbl = tr(state, "toolbar.file", "File");
    float fileBtnW = ImGui::CalcTextSize(fileLbl).x + padX;
    float iconBtnW = btnH;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (ImGui::Button(fileLbl, ImVec2(fileBtnW, btnH)))
        ImGui::OpenPopup("##TopFileMenu");

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10.0f * s, 8.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(12.0f * s, 6.0f * s));
    if (ImGui::BeginPopup("##TopFileMenu"))
    {
        if (ImGui::MenuItem(tr(state, "menu.new", "New Blank Project"), "Ctrl+N"))
            requestProjectAction(state, PendingUnsavedAction::NewProject);
        if (ImGui::MenuItem(tr(state, "menu.open", "Open Project..."), "Ctrl+O"))
            requestProjectAction(state, PendingUnsavedAction::OpenProject);

        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "menu.save", "Save"), "Ctrl+S"))
            openProjectSaveDialog(state, false);
        if (ImGui::MenuItem(tr(state, "menu.save_as", "Save As..."), "Ctrl+Shift+S"))
            openProjectSaveDialog(state, true);

        ImGui::Separator();

        if (ImGui::BeginMenu(tr(state, "menu.examples", "Examples")))
        {
            if (ImGui::MenuItem(tr(state, "menu.example_whiskers", "Whiskers Goes Fishing :3")))
                requestProjectAction(state, PendingUnsavedAction::LoadStarter);
            if (ImGui::MenuItem(tr(state, "menu.example_noodle", "Noodle Jump (Neon Unity Clone!)")))
                requestProjectAction(state, PendingUnsavedAction::LoadNoodleJump);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem(tr(state, "menu.open_folder", "Open Game Folder")))
            openGameOutputFolder();

        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "menu.exit", "Exit"), "Alt+F4"))
            requestProjectAction(state, PendingUnsavedAction::QuitApp);

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);

    ImGui::SameLine(0.0f, 12.0f * s);
    bool canUndo = (state.draggedId == -1) && canUndoBlockHistory(state);
    if (ImGui::InvisibleButton("##UndoBtn", ImVec2(iconBtnW, btnH)) && canUndo)
        undoBlockHistory(state);
    bool undoHov = ImGui::IsItemHovered();
    bool undoAct = ImGui::IsItemActive();
    ImU32 undoCol = !canUndo ? vec4ToU32(tc.iconDisabled)
                             : vec4ToU32((undoHov || undoAct) ? tc.accent : tc.textPrimary);
    {
        ImVec2 uMin = ImGui::GetItemRectMin(), uMax = ImGui::GetItemRectMax();
        drawCurvyArrowIcon(dl, ImVec2((uMin.x + uMax.x) * 0.5f, (uMin.y + uMax.y) * 0.5f), btnH, undoCol, false);
    }
    if (undoHov)
        showCuteTooltip(tr(state, "toolbar.undo_tip", "Undo (Ctrl+Z)"));

    ImGui::SameLine(0.0f, 4.0f * s);
    bool canRedo = (state.draggedId == -1) && canRedoBlockHistory(state);
    if (ImGui::InvisibleButton("##RedoBtn", ImVec2(iconBtnW, btnH)) && canRedo)
        redoBlockHistory(state);
    bool redoHov = ImGui::IsItemHovered();
    bool redoAct = ImGui::IsItemActive();
    ImU32 redoCol = !canRedo ? vec4ToU32(tc.iconDisabled)
                             : vec4ToU32((redoHov || redoAct) ? tc.accent : tc.textPrimary);
    {
        ImVec2 rMin = ImGui::GetItemRectMin(), rMax = ImGui::GetItemRectMax();
        drawCurvyArrowIcon(dl, ImVec2((rMin.x + rMax.x) * 0.5f, (rMin.y + rMax.y) * 0.5f), btnH, redoCol, true);
    }
    if (redoHov)
        showCuteTooltip(tr(state, "toolbar.redo_tip", "Redo (Ctrl+Shift+Z / Ctrl+Y)"));

    ImGui::SameLine(0.0f, 16.0f * s);
    bool isEasy = (state.editorMode == EditorMode::Easy);
    const char* easyLbl = tr(state, "toolbar.mode_easy", "Mode: Easy");
    const char* realLbl = tr(state, "toolbar.mode_real", "Mode: Real");
    const char* modeLbl = isEasy ? easyLbl : realLbl;
    float modeBtnW = std::max(ImGui::CalcTextSize(easyLbl).x, ImGui::CalcTextSize(realLbl).x) + padX;
    if (isEasy)
    {
        ImGui::PushStyleColor(ImGuiCol_Button,        tc.toggleActiveBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.toggleActiveHovered);
    }
    if (ImGui::Button(modeLbl, ImVec2(modeBtnW, btnH)))
    {
        stopEditingArgument(state);
        state.editorMode = isEasy ? EditorMode::Real : EditorMode::Easy;
        if (state.editorMode == EditorMode::Easy)
            state.hideFloatSuffix = true;
        refreshAllBlocksForMode(state);
        saveAppSettings(state);
    }
    if (isEasy)
        ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered())
        showCuteTooltip(tr(state, "toolbar.mode_tip", "Switch between Easy Blocks and Real C++ Blocks"));

    float dragLeft = (ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x) + 10.0f * s;

    float zoomW       = ImGui::CalcTextSize("250%").x;
    float groupGap    = 16.0f * s;
    float winCtrlW    = state.borderlessWindow ? (iconBtnW * 3.0f + 16.0f * s + 14.0f * s) : 0.0f;
    float rightTotalW = zoomW + groupGap + iconBtnW + groupGap + iconBtnW + winCtrlW + 14.0f * s;

    float rightStart = ImGui::GetWindowWidth() - rightTotalW;
    state.dragZoneLeftX  = dragLeft;
    state.dragZoneRightX = std::max(dragLeft, rightStart - 10.0f * s);
    state.dragZoneHeight = toolbarH;

    if (rightStart > ImGui::GetCursorPosX() + 12.0f * s)
        ImGui::SameLine(rightStart);
    else
        ImGui::SameLine(0.0f, groupGap);

    ImVec2 zoomPos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(zoomW, btnH));
    char zoomBuf[16];
    std::snprintf(zoomBuf, sizeof(zoomBuf), "%d%%", int(state.zoom * 100.0f + 0.5f));
    ImVec2 curZoomSz = ImGui::CalcTextSize(zoomBuf);
    dl->AddText(
        ImVec2(zoomPos.x + (zoomW - curZoomSz.x) * 0.5f, zoomPos.y + (btnH - curZoomSz.y) * 0.5f),
        vec4ToU32(tc.textDisabled),
        zoomBuf
    );

    ImGui::SameLine(0.0f, groupGap);
    if (ImGui::InvisibleButton("##SettingsBtn", ImVec2(iconBtnW, btnH)))
    {
        state.settingsModalOpen  = true;
        state.settingsJustOpened = true;
    }
    bool setHov = ImGui::IsItemHovered();
    bool setAct = ImGui::IsItemActive();
    ImVec2 stMin = ImGui::GetItemRectMin(), stMax = ImGui::GetItemRectMax();
    state.tutorial.settingsButtonRect = ImVec4(stMin.x - 4.0f * s, stMin.y - 4.0f * s, stMax.x + 4.0f * s, stMax.y + 4.0f * s);
    drawGearIcon(dl, ImVec2((stMin.x + stMax.x) * 0.5f, (stMin.y + stMax.y) * 0.5f), btnH,
                 vec4ToU32((setHov || setAct) ? tc.accent : tc.textPrimary));
    if (setHov)
        showCuteTooltip(tr(state, "toolbar.settings_tip", "Settings"));

    ImGui::SameLine(0.0f, groupGap);
    if (ImGui::InvisibleButton("##RunBtn", ImVec2(iconBtnW, btnH)))
        triggerBuildAndRun(state);

    bool runHovered = ImGui::IsItemHovered();
    bool runActive  = ImGui::IsItemActive();
    if (runHovered)
        showCuteTooltip(tr(state, "toolbar.run_tip", "Run (F5)"));

    ImVec2 rMin = ImGui::GetItemRectMin();
    ImVec2 rMax = ImGui::GetItemRectMax();
    state.tutorial.runButtonRect = ImVec4(rMin.x - 4.0f * s, rMin.y - 4.0f * s, rMax.x + 4.0f * s, rMax.y + 4.0f * s);
    float cx = (rMin.x + rMax.x) * 0.5f;
    float cy = (rMin.y + rMax.y) * 0.5f;
    float trSz = btnH * 0.34f;
    float r    = btnH * 0.11f;
    ImVec2 p0(cx - trSz * 0.55f, cy - trSz * 0.80f);
    ImVec2 p1(cx - trSz * 0.55f, cy + trSz * 0.80f);
    ImVec2 p2(cx + trSz * 0.85f, cy);

    ImU32 triCol = vec4ToU32(runActive ? tc.runButtonActive : (runHovered ? tc.runButtonHovered : tc.runButton));
    auto drawSmoothEdge = [&](ImVec2 a, ImVec2 b) {
        ImVec2 dir(b.x - a.x, b.y - a.y);
        float len = std::hypot(dir.x, dir.y);
        if (len < 0.001f) return;
        ImVec2 n(dir.y / len * r, -dir.x / len * r);
        dl->AddQuadFilled(ImVec2(a.x + n.x, a.y + n.y), ImVec2(b.x + n.x, b.y + n.y), b, a, triCol);
    };
    dl->AddTriangleFilled(p0, p1, p2, triCol);
    dl->AddCircleFilled(p0, r, triCol, 12);
    dl->AddCircleFilled(p1, r, triCol, 12);
    dl->AddCircleFilled(p2, r, triCol, 12);
    drawSmoothEdge(p0, p2);
    drawSmoothEdge(p2, p1);
    drawSmoothEdge(p1, p0);

    if (state.borderlessWindow && state.mainWindow)
    {
        ImGui::SameLine(0.0f, 16.0f * s);

        if (ImGui::InvisibleButton("##WinMinBtn", ImVec2(iconBtnW, btnH)))
            SDL_MinimizeWindow(state.mainWindow);
        {
            bool hov = ImGui::IsItemHovered();
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            if (hov) dl->AddRectFilled(a, b, vec4ToU32(tc.buttonHovered), 4.0f * s);
            float mx = (a.x + b.x) * 0.5f, my = (a.y + b.y) * 0.5f, hw = btnH * 0.22f;
            dl->AddLine(ImVec2(mx - hw, my + 1.0f), ImVec2(mx + hw, my + 1.0f), vec4ToU32(hov ? tc.accent : tc.textPrimary), std::max(1.5f, 1.8f * s));
            if (hov) showCuteTooltip(tr(state, "toolbar.min_tip", "Minimize"));
        }

        ImGui::SameLine(0.0f, 2.0f * s);
        if (ImGui::InvisibleButton("##WinMaxBtn", ImVec2(iconBtnW, btnH)))
        {
            if (SDL_GetWindowFlags(state.mainWindow) & SDL_WINDOW_MAXIMIZED)
                SDL_RestoreWindow(state.mainWindow);
            else
                SDL_MaximizeWindow(state.mainWindow);
        }
        {
            bool hov = ImGui::IsItemHovered();
            bool isMax = (SDL_GetWindowFlags(state.mainWindow) & SDL_WINDOW_MAXIMIZED) != 0;
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            if (hov) dl->AddRectFilled(a, b, vec4ToU32(tc.buttonHovered), 4.0f * s);
            float mx = (a.x + b.x) * 0.5f, my = (a.y + b.y) * 0.5f, hs = btnH * 0.20f;
            ImU32 col = vec4ToU32(hov ? tc.accent : tc.textPrimary);
            float th = std::max(1.4f, 1.6f * s);
            if (isMax)
            {
                dl->AddRect(ImVec2(mx - hs + 2.0f, my - hs - 1.5f), ImVec2(mx + hs + 2.0f, my + hs - 1.5f), col, 0.0f, 0, th);
                dl->AddRectFilled(ImVec2(mx - hs - 1.5f, my - hs + 1.5f), ImVec2(mx + hs - 1.5f, my + hs + 1.5f), vec4ToU32(hov ? tc.buttonHovered : tc.windowBg));
                dl->AddRect(ImVec2(mx - hs - 1.5f, my - hs + 1.5f), ImVec2(mx + hs - 1.5f, my + hs + 1.5f), col, 0.0f, 0, th);
            }
            else
            {
                dl->AddRect(ImVec2(mx - hs, my - hs), ImVec2(mx + hs, my + hs), col, 0.0f, 0, th);
            }
            if (hov) showCuteTooltip(tr(state, "toolbar.max_tip", "Maximize / Restore"));
        }

        ImGui::SameLine(0.0f, 2.0f * s);
        if (ImGui::InvisibleButton("##WinCloseBtn", ImVec2(iconBtnW, btnH)))
            requestProjectAction(state, PendingUnsavedAction::QuitApp);
        {
            bool hov = ImGui::IsItemHovered();
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            if (hov) dl->AddRectFilled(a, b, vec4ToU32(tc.dangerButtonHovered), 4.0f * s);
            float mx = (a.x + b.x) * 0.5f, my = (a.y + b.y) * 0.5f, hs = btnH * 0.20f;
            ImU32 col = vec4ToU32(hov ? hexVec4(0xFFFFFF) : tc.textPrimary);
            float th = std::max(1.5f, 1.8f * s);
            dl->AddLine(ImVec2(mx - hs, my - hs), ImVec2(mx + hs, my + hs), col, th);
            dl->AddLine(ImVec2(mx + hs, my - hs), ImVec2(mx - hs, my + hs), col, th);
            if (hov) showCuteTooltip(tr(state, "toolbar.close_tip", "Close"));
        }
    }

    ImVec2 tbPos = ImGui::GetWindowPos();
    ImVec2 tbSz  = ImGui::GetWindowSize();
    dl->AddLine(
        ImVec2(tbPos.x, tbPos.y + tbSz.y - 0.5f),
        ImVec2(tbPos.x + tbSz.x, tbPos.y + tbSz.y - 0.5f),
        vec4ToU32(tc.border), 1.0f
    );

    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

static void openDetailsModal(EditorState& state, bool isError, const std::string& title,
    const std::string& body, const std::string& code, const std::string& docUrl)
{
    state.detailsModalIsError = isError;
    state.detailsModalTitle   = title;
    state.detailsModalBody    = body;
    state.detailsModalCode    = code;
    state.detailsModalDocUrl  = docUrl;
    state.detailsModalOpen    = true;
}

static void drawBottomStatusBar(EditorState& state, float statusH)
{
    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, tc.windowBg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##BottomStatusBar", ImVec2(0.0f, statusH), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    ImVec2 sMin = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddLine(
        ImVec2(sMin.x, sMin.y + 0.5f),
        ImVec2(sMin.x + ImGui::GetWindowWidth(), sMin.y + 0.5f),
        vec4ToU32(tc.border), 1.0f
    );

    if (!state.buildStatusText.empty() && !state.buildStatusError)
    {
        if (SDL_GetTicks() - state.buildStatusTimestamp > 5000)
        {
            state.buildStatusText.clear();
            state.buildStatusFullLog.clear();
        }
    }

    const Block* descBlock = findBlock(state, state.selectedIdLast);
    if (!descBlock)
        descBlock = findBlock(state, state.hoveredId);

    bool isError = (state.buildStatusError && !state.buildStatusText.empty());
    bool isSuccess = (!isError && !state.buildStatusText.empty());

    std::string rawText;
    ImVec4 textCol = tc.statusText;
    bool isDisabled = false;
    bool canReadMore = false;

    std::string modalTitle, modalBody, modalCode, modalDocUrl;

    if (isError)
    {
        rawText = state.buildStatusText;
        textCol = tc.statusError;
        canReadMore = !state.buildStatusFullLog.empty() || rawText.size() > 60;
        modalTitle = tr(state, "details.error_title", "Compiler Error Log");
        modalBody  = state.buildStatusFullLog.empty() ? state.buildStatusText : state.buildStatusFullLog;
    }
    else if (descBlock)
    {
        const std::string& activeInfo = getActiveBlockInfo(state, *descBlock);
        if (!descBlock->warningText.empty())
        {
            rawText = "! " + descBlock->warningText;
            textCol = tc.statusWarning;
            canReadMore = true;
            modalTitle  = tr(state, "details.warning_title", "Block Warning");
            modalBody   = descBlock->warningText + "\n\n" + activeInfo;
            modalCode   = getBlockFullCppText(state, *descBlock);
            modalDocUrl = descBlock->docUrl;
        }
        else
        {
            rawText = activeInfo;
            std::string cppOneLine = getBlockCppPreview(state, *descBlock);
            std::string cppFull    = getBlockFullCppText(state, *descBlock);
            if (!cppOneLine.empty() && cppOneLine != descBlock->label)
                rawText += std::string("  |  ") + tr(state, "sidebar.cpp_prefix", "C++:") + " " + cppOneLine;
            if (!descBlock->docUrl.empty())
                rawText += std::string("  ") + tr(state, "status.docs_hint", "(Alt+Click for docs)");

            canReadMore = (cppFull.find('\n') != std::string::npos) || !descBlock->docUrl.empty() || rawText.size() > 80;
            modalTitle  = descBlock->label.empty() ? tr(state, "details.block_title", "Block Details") : descBlock->label;
            modalBody   = activeInfo;
            modalCode   = cppFull;
            modalDocUrl = descBlock->docUrl;
        }
    }
    else if (isSuccess)
    {
        rawText = state.buildStatusText;
        textCol = tc.statusSuccess;
    }
    else
    {
        rawText = tr(state, "status.tip", "Tip: Left-drag empty canvas to box-select | Right-click for menu | Double-click-drag to separate");
        isDisabled = true;
    }

    for (char& ch : rawText)
    {
        if (ch == '\n' || ch == '\r')
            ch = ' ';
    }

    float textH = ImGui::GetTextLineHeight();
    float padX = 12.0f * s;
    float posY = (statusH - textH) * 0.5f;

    const char* readMoreLabel = tr(state, "status.read_more", "Click here to read more");
    const char* dismissLabel  = tr(state, "status.dismiss", "[Dismiss]");
    float readMoreW = ImGui::CalcTextSize(readMoreLabel).x + 12.0f * s;
    float dismissW  = isError ? (ImGui::CalcTextSize(dismissLabel).x + 12.0f * s) : 0.0f;
    float rightReserve = (canReadMore ? readMoreW + 10.0f * s : 0.0f) + (isError ? dismissW + 8.0f * s : 0.0f) + padX;
    float maxMainW = std::max(40.0f * s, ImGui::GetWindowWidth() - padX - rightReserve);

    bool wasTruncated = false;
    std::string shownText = rawText;
    if (ImGui::CalcTextSize(shownText.c_str()).x > maxMainW)
    {
        wasTruncated = true;
        float ellW = ImGui::CalcTextSize("...").x;
        float targetW = std::max(10.0f * s, maxMainW - ellW);
        while (!shownText.empty() && ImGui::CalcTextSize(shownText.c_str()).x > targetW)
        {
            shownText.pop_back();
            while (!shownText.empty() && (static_cast<unsigned char>(shownText.back()) & 0xC0) == 0x80)
                shownText.pop_back();
        }
        shownText += "...";
    }

    ImGui::SetCursorPos(ImVec2(padX, posY));
    if (isDisabled)
        ImGui::TextDisabled("%s", shownText.c_str());
    else
        ImGui::TextColored(textCol, "%s", shownText.c_str());

    if ((wasTruncated || canReadMore) && ImGui::IsItemClicked())
        openDetailsModal(state, isError, modalTitle, modalBody, modalCode, modalDocUrl);

    if (wasTruncated || canReadMore)
    {
        ImGui::SameLine(0.0f, 8.0f * s);
        ImGui::SetCursorPosY(posY);
        ImGui::PushStyleColor(ImGuiCol_Text, tc.accent);
        ImGui::TextUnformatted(readMoreLabel);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked())
            openDetailsModal(state, isError, modalTitle, modalBody, modalCode, modalDocUrl);
    }

    if (isError)
    {
        float disX = ImGui::GetWindowWidth() - dismissW - padX;
        if (disX > ImGui::GetCursorPosX() + 8.0f * s)
        {
            ImGui::SameLine(disX);
            ImGui::SetCursorPosY(posY);
            ImGui::TextDisabled("%s", dismissLabel);
            if (ImGui::IsItemHovered())
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked())
            {
                state.buildStatusText.clear();
                state.buildStatusFullLog.clear();
                state.buildStatusError = false;
            }
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

#pragma endregion

#pragma region Left Sidebar & Code Pane

static std::string buildTemplatePreviewText(const EditorState& state, const BlockTemplate& tmplt)
{
    std::vector<std::string> previewArgs = tmplt.defaultArguments;
    if (state.hideFloatSuffix)
    {
        for (size_t i = 0; i < previewArgs.size() && i < tmplt.fields.size(); i++)
        {
            if (tmplt.fields[i].numericKind == NumericKind::Float &&
                previewArgs[i].size() >= 2 &&
                (previewArgs[i].back() == 'f' || previewArgs[i].back() == 'F'))
            {
                ArgSlot tmp;
                tmp.expectedType = ValueType::Number;
                tmp.numericKind = NumericKind::Float;
                tmp.literal = previewArgs[i];
                previewArgs[i] = formatSlotLiteralForDisplay(state, tmp);
            }
        }
    }
    return buildBlockCode(getActiveTemplateFormat(state, tmplt), previewArgs);
}

static ImVec4 blendVec4(const ImVec4& a, const ImVec4& b, float t)
{
    return ImVec4(
        a.x + (b.x - a.x) * t,
        a.y + (b.y - a.y) * t,
        a.z + (b.z - a.z) * t,
        1.0f
    );
}

static void drawCategoryIcon(ImDrawList* dl, ImVec2 c, float r, ImU32 col, const std::string& category)
{
    float thick = std::max(1.4f, r * 0.24f);

    // Easy 0..16 graph-paper helper: (0,0)=top-left, (8,8)=center, (16,16)=bottom-right!
    auto pt = [&](float x, float y) {
        return ImVec2(c.x + (x - 8.0f) / 8.0f * r, c.y + (y - 8.0f) / 8.0f * r);
    };

    auto has = [&](const char* kw) { return containsIgnoreCase(category, kw); };

    if (has("My Variables")) // 4-point sparkle star
    {
        ImVec2 pts[8] = {
            ImVec2(c.x, c.y - r), ImVec2(c.x + r * 0.28f, c.y - r * 0.28f),
            ImVec2(c.x + r, c.y), ImVec2(c.x + r * 0.28f, c.y + r * 0.28f),
            ImVec2(c.x, c.y + r), ImVec2(c.x - r * 0.28f, c.y + r * 0.28f),
            ImVec2(c.x - r, c.y), ImVec2(c.x - r * 0.28f, c.y - r * 0.28f)
        };
        dl->AddPolyline(pts, 8, col, ImDrawFlags_Closed, thick);
    }
    else if (has("Entry")) // Play flag triangle
    {
        dl->AddTriangleFilled(
            ImVec2(c.x - r * 0.55f, c.y - r * 0.72f),
            ImVec2(c.x - r * 0.55f, c.y + r * 0.72f),
            ImVec2(c.x + r * 0.75f, c.y), col);
    }
    else if (has("Control") || has("Loop")) // Mini C-block silhouette (matches CuteeBlocks!)
    {
        ImVec2 cblk[8] = {
            pt(2.0f, 1.5f), pt(14.0f, 1.5f), pt(14.0f, 5.2f), pt(6.0f, 5.2f),
            pt(6.0f, 10.8f), pt(12.5f, 10.8f), pt(12.5f, 14.5f), pt(2.0f, 14.5f)
        };
        dl->AddPolyline(cblk, 8, col, ImDrawFlags_Closed, thick);
    }
    else if (has("Math")) // Bold 4-quadrant +, -, x, =
    {
        // + (top-left)
        dl->AddLine(pt(1.5f, 4.0f), pt(6.5f, 4.0f), col, thick);
        dl->AddLine(pt(4.0f, 1.5f), pt(4.0f, 6.5f), col, thick);
        // - (top-right)
        dl->AddLine(pt(9.5f, 4.0f), pt(14.5f, 4.0f), col, thick);
        // x (bottom-left)
        dl->AddLine(pt(2.0f, 10.0f), pt(6.0f, 14.0f), col, thick);
        dl->AddLine(pt(6.0f, 10.0f), pt(2.0f, 14.0f), col, thick);
        // = (bottom-right)
        dl->AddLine(pt(9.5f, 10.8f), pt(14.5f, 10.8f), col, thick);
        dl->AddLine(pt(9.5f, 13.2f), pt(14.5f, 13.2f), col, thick);
    }
    else if (has("Collisions")) // Two overlapping circles
    {
        dl->AddCircle(ImVec2(c.x - r * 0.32f, c.y), r * 0.56f, col, 14, thick);
        dl->AddCircle(ImVec2(c.x + r * 0.32f, c.y), r * 0.56f, col, 14, thick);
    }
    else if (has("Logic")) // Pointed hexagon < >
    {
        ImVec2 pts[6] = {
            ImVec2(c.x - r * 0.40f, c.y - r * 0.62f), ImVec2(c.x + r * 0.40f, c.y - r * 0.62f),
            ImVec2(c.x + r * 0.90f, c.y),
            ImVec2(c.x + r * 0.40f, c.y + r * 0.62f), ImVec2(c.x - r * 0.40f, c.y + r * 0.62f),
            ImVec2(c.x - r * 0.90f, c.y)
        };
        dl->AddPolyline(pts, 6, col, ImDrawFlags_Closed, thick);
    }
    else if (has("Vectors")) // X/Y axes + diagonal vector arrow
    {
        dl->AddLine(pt(2.5f, 2.5f), pt(2.5f, 13.5f), col, thick);
        dl->AddLine(pt(2.5f, 13.5f), pt(13.5f, 13.5f), col, thick);
        dl->AddLine(pt(2.5f, 13.5f), pt(12.5f, 3.5f), col, thick);
        ImVec2 tip[3] = { pt(8.5f, 3.5f), pt(12.5f, 3.5f), pt(12.5f, 7.5f) };
        dl->AddPolyline(tip, 3, col, ImDrawFlags_None, thick);
    }
    else if (has("Colors")) // Clean solid paint droplet
    {
        ImVec2 tip = pt(8.0f, 1.8f);
        dl->AddTriangleFilled(tip, pt(13.0f, 9.6f), pt(3.0f, 9.6f), col);
        dl->AddCircleFilled(pt(8.0f, 9.9f), r * 0.62f, col);
    }
    else if (has("Shapes") || has("Drawing")) // Paint brush / splatter circle + square
    {
        dl->AddCircleFilled(ImVec2(c.x - r * 0.26f, c.y - r * 0.22f), r * 0.48f, col);
        dl->AddRect(ImVec2(c.x - r * 0.12f, c.y - r * 0.08f), ImVec2(c.x + r * 0.80f, c.y + r * 0.80f), col, 1.5f, 0, thick);
    }
    else if (has("Window")) // Mini window frame with titlebar
    {
        dl->AddRect(ImVec2(c.x - r * 0.82f, c.y - r * 0.68f), ImVec2(c.x + r * 0.82f, c.y + r * 0.68f), col, 2.0f, 0, thick);
        dl->AddLine(ImVec2(c.x - r * 0.82f, c.y - r * 0.22f), ImVec2(c.x + r * 0.82f, c.y - r * 0.22f), col, thick);
    }
    else if (has("Audio")) // Speaker + wave
    {
        ImVec2 body[4] = {
            ImVec2(c.x - r * 0.72f, c.y - r * 0.28f), ImVec2(c.x - r * 0.35f, c.y - r * 0.28f),
            ImVec2(c.x + r * 0.08f, c.y - r * 0.68f), ImVec2(c.x + r * 0.08f, c.y + r * 0.68f)
        };
        dl->AddRectFilled(body[0], ImVec2(c.x - r * 0.32f, c.y + r * 0.28f), col);
        dl->AddTriangleFilled(ImVec2(c.x - r * 0.40f, c.y), body[2], body[3], col);
        dl->PathClear();
        dl->PathArcTo(ImVec2(c.x + r * 0.05f, c.y), r * 0.48f, -0.75f, 0.75f, 8);
        dl->PathStroke(col, ImDrawFlags_None, thick * 0.9f);
    }
    else if (has("Input")) // Crisp rounded keycap with up arrow
    {
        dl->AddRect(pt(1.5f, 1.5f), pt(14.5f, 14.5f), col, 3.0f, 0, thick);
        ImVec2 arrow[3] = { pt(5.0f, 9.5f), pt(8.0f, 5.8f), pt(11.0f, 9.5f) };
        dl->AddPolyline(arrow, 3, col, ImDrawFlags_None, thick);
        dl->AddLine(pt(8.0f, 6.2f), pt(8.0f, 11.5f), col, thick);
    }
    else if (has("Screen") || has("Time")) // Clock face + hands
    {
        dl->AddCircle(c, r * 0.76f, col, 16, thick);
        dl->AddLine(c, ImVec2(c.x, c.y - r * 0.48f), col, thick);
        dl->AddLine(c, ImVec2(c.x + r * 0.38f, c.y + r * 0.14f), col, thick);
    }
    else if (has("Textures")) // Image frame with mountain peak
    {
        dl->AddRect(ImVec2(c.x - r * 0.80f, c.y - r * 0.66f), ImVec2(c.x + r * 0.80f, c.y + r * 0.66f), col, 1.5f, 0, thick);
        ImVec2 peak[4] = {
            ImVec2(c.x - r * 0.65f, c.y + r * 0.50f), ImVec2(c.x - r * 0.15f, c.y - r * 0.05f),
            ImVec2(c.x + r * 0.20f, c.y + r * 0.28f), ImVec2(c.x + r * 0.62f, c.y - r * 0.15f)
        };
        dl->AddPolyline(peak, 4, col, ImDrawFlags_None, thick * 0.9f);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.36f, c.y - r * 0.28f), r * 0.16f, col);
    }
    else if (has("Camera") || has("3D")) // Wireframe diamond/cube
    {
        ImVec2 pts[6] = {
            ImVec2(c.x, c.y - r * 0.82f), ImVec2(c.x + r * 0.72f, c.y - r * 0.40f),
            ImVec2(c.x + r * 0.72f, c.y + r * 0.40f), ImVec2(c.x, c.y + r * 0.82f),
            ImVec2(c.x - r * 0.72f, c.y + r * 0.40f), ImVec2(c.x - r * 0.72f, c.y - r * 0.40f)
        };
        dl->AddPolyline(pts, 6, col, ImDrawFlags_Closed, thick);
        dl->AddLine(c, pts[1], col, thick * 0.8f);
        dl->AddLine(c, pts[3], col, thick * 0.8f);
        dl->AddLine(c, pts[5], col, thick * 0.8f);
    }
    else if (has("Console") || has("Notes")) // Terminal >_
    {
        ImVec2 chevron[3] = {
            ImVec2(c.x - r * 0.65f, c.y - r * 0.42f),
            ImVec2(c.x - r * 0.15f, c.y),
            ImVec2(c.x - r * 0.65f, c.y + r * 0.42f)
        };
        dl->AddPolyline(chevron, 3, col, ImDrawFlags_None, thick);
        dl->AddLine(ImVec2(c.x + r * 0.05f, c.y + r * 0.42f), ImVec2(c.x + r * 0.70f, c.y + r * 0.42f), col, thick);
    }
    else if (has("Text")) // Stylized letter "A"
    {
        dl->AddLine(ImVec2(c.x, c.y - r * 0.72f), ImVec2(c.x - r * 0.58f, c.y + r * 0.68f), col, thick);
        dl->AddLine(ImVec2(c.x, c.y - r * 0.72f), ImVec2(c.x + r * 0.58f, c.y + r * 0.68f), col, thick);
        dl->AddLine(ImVec2(c.x - r * 0.34f, c.y + r * 0.18f), ImVec2(c.x + r * 0.34f, c.y + r * 0.18f), col, thick);
    }
    else if (has("Variables")) // Mini variable capsule pill (matches variable blocks!)
    {
        dl->AddRect(pt(1.0f, 4.2f), pt(15.0f, 11.8f), col, r * 0.48f, 0, thick);
        dl->AddCircleFilled(pt(5.2f, 8.0f), r * 0.16f, col);
        dl->AddLine(pt(8.0f, 8.0f), pt(12.2f, 8.0f), col, thick);
    }
    else if (has("Functions")) // Connected twin squares
    {
        dl->AddRectFilled(ImVec2(c.x - r * 0.74f, c.y - r * 0.66f), ImVec2(c.x - r * 0.06f, c.y + r * 0.04f), col, 2.0f);
        dl->AddRect(ImVec2(c.x + r * 0.06f, c.y - r * 0.04f), ImVec2(c.x + r * 0.74f, c.y + r * 0.66f), col, 2.0f, 0, thick);
    }
    else if (has("Structs") || has("Enums")) // Clean 2-column blueprint struct table
    {
        dl->AddRect(pt(1.5f, 2.0f), pt(14.5f, 14.0f), col, 2.0f, 0, thick);
        dl->AddLine(pt(1.5f, 6.0f), pt(14.5f, 6.0f), col, thick);
        dl->AddLine(pt(6.5f, 6.0f), pt(6.5f, 14.0f), col, thick);
    }
    else if (has("Lists")) // 3 stacked bullet bars
    {
        for (int row = -1; row <= 1; row++)
        {
            float y = c.y + float(row) * r * 0.50f;
            dl->AddCircleFilled(ImVec2(c.x - r * 0.56f, y), thick * 0.65f, col);
            dl->AddLine(ImVec2(c.x - r * 0.18f, y), ImVec2(c.x + r * 0.74f, y), col, thick);
        }
    }
    else if (has("Advanced")) // Mini gear ring
    {
        dl->AddCircle(c, r * 0.52f, col, 12, thick);
        for (int i = 0; i < 6; i++)
        {
            float ang = float(i) * 1.0471975f;
            dl->AddLine(
                ImVec2(c.x + std::cos(ang) * r * 0.52f, c.y + std::sin(ang) * r * 0.52f),
                ImVec2(c.x + std::cos(ang) * r * 0.85f, c.y + std::sin(ang) * r * 0.85f),
                col, thick);
        }
    }
    else if (has("Post-Processing")) // Radiant sun / bloom glow
    {
        dl->AddCircleFilled(pt(8, 8), r * 0.36f, col);
        for (int i = 0; i < 8; i++)
        {
            float ang = float(i) * 0.785398f;
            dl->AddLine(
                ImVec2(c.x + std::cos(ang) * r * 0.54f, c.y + std::sin(ang) * r * 0.54f),
                ImVec2(c.x + std::cos(ang) * r * 0.90f, c.y + std::sin(ang) * r * 0.90f),
                col, thick);
        }
    }
    else if (has("Particles")) // Triple sparkle burst
    {
        auto drawSpark = [&](float px, float py, float sr) {
            ImVec2 ctr = pt(px, py);
            dl->AddLine(ImVec2(ctr.x - sr, ctr.y), ImVec2(ctr.x + sr, ctr.y), col, thick * 0.85f);
            dl->AddLine(ImVec2(ctr.x, ctr.y - sr), ImVec2(ctr.x, ctr.y + sr), col, thick * 0.85f);
        };
        drawSpark(5.5f, 6.0f, r * 0.42f);
        drawSpark(12.0f, 4.5f, r * 0.28f);
        drawSpark(11.0f, 11.5f, r * 0.34f);
    }
    else
    {
        dl->AddRectFilled(ImVec2(c.x - r * 0.5f, c.y - r * 0.5f), ImVec2(c.x + r * 0.5f, c.y + r * 0.5f), col, 2.0f);
    }
}

static void drawTemplateSidebar(EditorState& state)
{
    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    bool isLightTheme = (tc.windowBg.x + tc.windowBg.y + tc.windowBg.z) > 1.5f;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * s, 8.0f * s));
    ImGui::Begin("Block Templates", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    ImVec2 winPos  = ImGui::GetWindowPos();
    ImVec2 winSize = ImGui::GetWindowSize();
    state.templatePaneRect = ImVec4(winPos.x, winPos.y, winPos.x + winSize.x, winPos.y + winSize.y);

    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && io.KeyCtrl && std::abs(io.MouseWheel) > 0.001f)
    {
        state.templateScale = std::clamp(state.templateScale + io.MouseWheel * 0.1f, 0.6f, 2.0f);
        io.MouseWheel = 0.0f;
    }
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        ImGui::SetWindowFocus();
    }

    float clearBtnW = ImGui::GetFrameHeight();
    float searchW   = std::max(60.0f * s, ImGui::GetContentRegionAvail().x - clearBtnW - 6.0f * s);
    float searchH   = ImGui::GetFrameHeight();

    bool editingSearch = (state.activeTextTarget == ActiveTextTarget::TemplateSearch);
    if (editingSearch)
    {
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
                state.fieldPopup, state.templateSearch, state.maxTextUndoSteps,
                kbEdited, closeRequested, tabDir
            );
            if (closeRequested)
                stopEditingArgument(state);
        }
    }

    ReadoutStyle searchStyle;
    searchStyle.font              = state.uiFont;
    searchStyle.fontSize          = ImGui::GetFontSize();
    searchStyle.padX              = 8.0f * s;
    searchStyle.rounding          = 0.0f;
    searchStyle.bgColor           = vec4ToU32(tc.frameBg);
    searchStyle.borderColor       = vec4ToU32(editingSearch ? tc.accent : tc.border);
    searchStyle.activeBorderColor = vec4ToU32(tc.accent);
    searchStyle.textColor         = vec4ToU32(tc.textPrimary);
    searchStyle.selectionColor    = vec4ToU32(tc.pillSelectionBg);
    searchStyle.caretColor        = vec4ToU32(tc.pillCaret);
    searchStyle.placeholderColor  = vec4ToU32(tc.textDisabled);
    searchStyle.emptyPlaceholder  = tr(state, "sidebar.search_hint", "Search blocks...");
    searchStyle.showCaret         = editingSearch;

    float dummyScroll = 0.0f;
    static FieldPopupState idleSearchReadout;
    FieldPopupState& activeReadoutState = editingSearch ? state.fieldPopup : idleSearchReadout;
    if (!editingSearch)
    {
        idleSearchReadout.cursorPos = -1;
        idleSearchReadout.selAnchor = -1;
    }

    bool searchHovered = false, searchActive = false;
    ImVec2 searchMin = ImGui::GetCursorScreenPos();
    ImVec2 searchMax(searchMin.x + searchW, searchMin.y + searchH);

    drawInteractiveReadout(
        activeReadoutState, "##TemplateSearchBox", ImVec2(searchW, searchH), state.templateSearch,
        editingSearch ? state.fieldPopup.readoutScrollX : dummyScroll,
        searchStyle, searchHovered, searchActive, editingSearch
    );

    if (!editingSearch && searchHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        stopEditingArgument(state);
        state.activeTextTarget                = ActiveTextTarget::TemplateSearch;
        state.editingJustStarted              = true;
        state.fieldPopup                      = FieldPopupState{};
        state.fieldPopup.justOpened           = true;
        state.fieldPopup.anchorMin            = searchMin;
        state.fieldPopup.anchorMax            = searchMax;
        state.fieldPopup.pillClickedThisFrame = true;
        state.fieldPopup.cursorPos            = int(state.templateSearch.size());
        state.fieldPopup.selAnchor            = state.fieldPopup.cursorPos;
        state.fieldPopup.lastEditTime         = ImGui::GetTime();
        ensurePillTextInputActive();
    }

    if (editingSearch)
        state.fieldPopup.pillHovered = searchHovered || searchActive;

    ImGui::SameLine(0.0f, 6.0f * s);
    bool hasSearch = !state.templateSearch.empty();
    ImGui::BeginDisabled(!hasSearch);
    if (ImGui::Button("X##ClearTemplateSearch", ImVec2(clearBtnW, searchH)))
    {
        state.templateSearch.clear();
        state.fieldPopup.cursorPos = 0;
        state.fieldPopup.selAnchor = 0;
        state.fieldPopup.pillClickedThisFrame = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        showCuteTooltip(tr(state, "sidebar.clear_search", "Clear Search"));

    // Horizontal Pack Filter Bar (borderless < / > arrows + mouse wheel scroll)
    {
        static float packScrollX = 0.0f;
        static float lastMaxPackScroll = 0.0f;
        float barH   = ImGui::GetFrameHeight() + 2.0f * s;
        float arrowW = 18.0f * s;
        float availW = ImGui::GetContentRegionAvail().x;

        const char* allLbl = tr(state, "sidebar.all", "All");
        float totalBtnsW = ImGui::CalcTextSize(allLbl).x + 18.0f * s;
        for (const BlockPack& pack : state.packs)
        {
            std::string pName = trPackName(state, pack.id, pack.name);
            totalBtnsW += ImGui::CalcTextSize(pName.c_str()).x + 18.0f * s + 4.0f * s;
        }

        bool needArrows = (totalBtnsW > availW);
        float stripW = needArrows ? std::max(40.0f * s, availW - (arrowW * 2.0f + 8.0f * s)) : availW;

        auto drawPackScrollArrow = [&](const char* id, bool isRight, bool enabled) -> bool {
            bool clicked = ImGui::InvisibleButton(id, ImVec2(arrowW, barH));
            bool hov = ImGui::IsItemHovered();
            bool act = ImGui::IsItemActive();
            ImU32 col = !enabled ? vec4ToU32(tc.iconDisabled)
                                 : vec4ToU32((hov || act) ? tc.accent : tc.textPrimary);
            ImVec2 rMin = ImGui::GetItemRectMin();
            ImVec2 rMax = ImGui::GetItemRectMax();
            float cx = (rMin.x + rMax.x) * 0.5f;
            float cy = (rMin.y + rMax.y) * 0.5f;
            float rx = arrowW * 0.18f;
            float ry = barH * 0.22f;
            float dir = isRight ? 1.0f : -1.0f;
            ImVec2 pts[3] = {
                ImVec2(cx - dir * rx, cy - ry),
                ImVec2(cx + dir * rx, cy),
                ImVec2(cx - dir * rx, cy + ry)
            };
            ImGui::GetWindowDrawList()->AddPolyline(pts, 3, col, ImDrawFlags_None, std::max(1.8f, 2.0f * s));
            return clicked && enabled;
        };

        if (needArrows)
        {
            if (drawPackScrollArrow("##PackScrollLeft", false, packScrollX > 0.5f))
                packScrollX = std::max(0.0f, packScrollX - 90.0f * s);
            ImGui::SameLine(0.0f, 4.0f * s);
        }

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,   ImVec2(4.0f * s, 0.0f));
        ImGui::BeginChild("##PackFilterStrip", ImVec2(stripW, barH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        float maxScroll = ImGui::GetScrollMaxX();
        lastMaxPackScroll = maxScroll;
        packScrollX = std::clamp(packScrollX, 0.0f, maxScroll);

        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
        {
            float wheel = io.MouseWheel;
            if (std::abs(wheel) > 0.001f)
            {
                packScrollX = std::clamp(packScrollX - wheel * 45.0f * s, 0.0f, maxScroll);
                io.MouseWheel = 0.0f;
            }
        }
        ImGui::SetScrollX(packScrollX);

        auto drawFilterChip = [&](const char* label, const std::string& packId) {
            bool isAll    = packId.empty();
            bool selected = isAll ? state.activePackFilter.empty() : (state.activePackFilter == packId);
            ImGui::PushStyleColor(ImGuiCol_Button,        selected ? tc.tabSelected : tc.tabBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.tabHovered);
            ImGui::PushStyleColor(ImGuiCol_Text,          selected ? tc.panelHeaderText : tc.textDisabled);
            float btnW = ImGui::CalcTextSize(label).x + 18.0f * s;
            std::string idStr = std::string(label) + "##PackChip_" + (isAll ? "All" : packId);
            if (ImGui::Button(idStr.c_str(), ImVec2(btnW, barH)))
            {
                if (isAll) state.activePackFilter.clear();
                else       state.activePackFilter = (state.activePackFilter == packId) ? "" : packId;
            }
            ImGui::PopStyleColor(3);
        };

        drawFilterChip(allLbl, "");
        for (const BlockPack& pack : state.packs)
        {
            ImGui::SameLine();
            std::string pName = trPackName(state, pack.id, pack.name);
            drawFilterChip(pName.c_str(), pack.id);
        }

        ImGui::EndChild();
        ImGui::PopStyleVar(2);

        if (needArrows)
        {
            ImGui::SameLine(0.0f, 4.0f * s);
            if (drawPackScrollArrow("##PackScrollRight", true, packScrollX < lastMaxPackScroll - 0.5f))
                packScrollX = std::min(std::max(0.0f, totalBtnsW - stripW), packScrollX + 90.0f * s);
        }
    }

    ImGui::Spacing();

    std::string modePrefix = (state.editorMode == EditorMode::Easy) ? "easy:" : "real:";
    std::string viewKey = modePrefix + (state.activePackFilter.empty() ? "__ALL__" : state.activePackFilter);
    static std::string prevViewKey;
    static int restoreScrollFrames = 0;

    if (prevViewKey != viewKey)
    {
        prevViewKey = viewKey;
        restoreScrollFrames = 2;
    }

    ImGuiWindowFlags listFlags = ImGuiWindowFlags_HorizontalScrollbar;
    if (io.KeyCtrl)
        listFlags |= ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::BeginChild("##TemplateScrollList", ImVec2(0.0f, 0.0f), false, listFlags);

    if (restoreScrollFrames > 0)
    {
        float targetY = 0.0f;
        if (auto it = state.templateScrollPositions.find(viewKey); it != state.templateScrollPositions.end())
            targetY = it->second;
        ImGui::SetScrollY(std::clamp(targetY, 0.0f, ImGui::GetScrollMaxY()));
        restoreScrollFrames--;
    }
    else if (state.templateSearch.empty())
    {
        state.templateScrollPositions[viewKey] = ImGui::GetScrollY();
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    float scale    = state.templateScale * s;
    float fontSize = 17.0f * scale;
    float padX     = 14.0f * scale;
    float hdrH     = std::max(30.0f * s, 32.0f * s);
    float hdrW     = std::max(140.0f * s, ImGui::GetContentRegionAvail().x - 2.0f * s);

    if (state.dynamicSymbolsDirty)
        rebuildDynamicSymbolsAndWarnings(state);

    // Formats template default arguments for the active mode (hides trailing 'f' in Easy Mode!)
    auto buildTemplatePreview = [&](const BlockTemplate& tmplt) -> std::string {
        const std::string& fmt = getActiveTemplateFormat(state, tmplt);
        if (state.editorMode == EditorMode::Easy)
            state.hideFloatSuffix = true;

        std::vector<std::string> dispArgs = tmplt.defaultArguments;
        for (size_t i = 0; i < dispArgs.size() && i < tmplt.fields.size(); i++)
        {
            const FieldSpec& f = tmplt.fields[i];
            if (f.valueType == ValueType::Number && dispArgs[i].size() >= 2 &&
                (dispArgs[i].back() == 'f' || dispArgs[i].back() == 'F'))
            {
                bool isDec = true;
                size_t start = (dispArgs[i][0] == '-' || dispArgs[i][0] == '+') ? 1 : 0;
                for (size_t k = start; k + 1 < dispArgs[i].size(); k++)
                {
                    unsigned char ch = static_cast<unsigned char>(dispArgs[i][k]);
                    if (!std::isdigit(ch) && ch != '.') { isDec = false; break; }
                }
                if (isDec && dispArgs[i].size() - 1 > start)
                    dispArgs[i].pop_back();
            }
        }
        return buildBlockCode(fmt, dispArgs);
    };

    auto getSymbolShortBadge = [](const DynamicSymbolItem& sym) -> const char* {
        if (sym.kind != BlockKind::Reporter) return "fn";
        switch (sym.returnType)
        {
        case ValueType::Number:
            if (sym.numericKind == NumericKind::Int)    return "int";
            if (sym.numericKind == NumericKind::Double) return "dbl";
            return "flt";
        case ValueType::Bool:     return "bool";
        case ValueType::String:   return "str";
        case ValueType::Color:    return "clr";
        case ValueType::Vector2:
        case ValueType::Vector3:
        case ValueType::Rect:     return "vec";
        case ValueType::Struct:   return "obj";
        case ValueType::List:     return "lst";
        case ValueType::Resource: return "res";
        default:                  return "val";
        }
    };

    auto getSymbolSortRank = [](const DynamicSymbolItem& sym) -> int {
        if (sym.kind != BlockKind::Reporter) return 90;
        switch (sym.returnType)
        {
        case ValueType::Number:   return 10 + int(sym.numericKind);
        case ValueType::Bool:     return 20;
        case ValueType::String:   return 30;
        case ValueType::Color:    return 40;
        case ValueType::Vector2:
        case ValueType::Vector3:
        case ValueType::Rect:     return 50;
        case ValueType::Struct:   return 60;
        case ValueType::List:     return 70;
        case ValueType::Resource: return 80;
        default:                  return 85;
        }
    };

    auto beginStyledFolder = [&](const std::string& folderKey, const std::string& title,
                                 const std::string& packTag, const std::string& iconHint,
                                 SDL_Color rawAccent, int count,
                                 ImVec2& outBodyMin, float& outBodyWidth, ImDrawListSplitter& splitter) -> bool
    {
        bool searching = !state.templateSearch.empty();
        bool isOpen = searching ? true : state.templateFolderOpenState[folderKey];

        ImVec4 catCol(rawAccent.r / 255.0f, rawAccent.g / 255.0f, rawAccent.b / 255.0f, 1.0f);
        ImVec2 hdrMin = ImGui::GetCursorScreenPos();
        ImVec2 hdrMax(hdrMin.x + hdrW, hdrMin.y + hdrH);

        ImGui::PushID(folderKey.c_str());
        bool clicked = ImGui::InvisibleButton("##CatHdrBtn", ImVec2(hdrW, hdrH));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        if (clicked && !searching)
        {
            isOpen = !isOpen;
            state.templateFolderOpenState[folderKey] = isOpen;
        }

        ImVec4 hdrFillVec = isLightTheme
            ? blendVec4(tc.windowBg, catCol, hovered ? 0.36f : (isOpen ? 0.32f : 0.22f))
            : blendVec4(tc.windowBg, catCol, hovered ? 0.60f : (isOpen ? 0.50f : 0.38f));

        ImDrawFlags roundFlags = isOpen ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll;
        drawList->AddRectFilled(hdrMin, hdrMax, vec4ToU32(hdrFillVec), 6.0f * s, roundFlags);
        drawList->AddRectFilled(hdrMin, ImVec2(hdrMin.x + 4.0f * s, hdrMax.y),
                                vec4ToU32(catCol), 4.0f * s,
                                isOpen ? ImDrawFlags_RoundCornersTopLeft : ImDrawFlags_RoundCornersLeft);

        ImU32 fgCol = isLightTheme ? vec4ToU32(tc.textPrimary) : hexU32(0xFFFFFF);
        float chevX = hdrMin.x + 15.0f * s;
        float chevY = (hdrMin.y + hdrMax.y) * 0.5f;
        float cs = 4.2f * s;
        if (isOpen)
        {
            ImVec2 pts[3] = { ImVec2(chevX - cs, chevY - cs * 0.45f), ImVec2(chevX, chevY + cs * 0.55f), ImVec2(chevX + cs, chevY - cs * 0.45f) };
            drawList->AddPolyline(pts, 3, fgCol, ImDrawFlags_None, std::max(1.5f, 1.8f * s));
        }
        else
        {
            ImVec2 pts[3] = { ImVec2(chevX - cs * 0.45f, chevY - cs), ImVec2(chevX + cs * 0.55f, chevY), ImVec2(chevX - cs * 0.45f, chevY + cs) };
            drawList->AddPolyline(pts, 3, fgCol, ImDrawFlags_None, std::max(1.5f, 1.8f * s));
        }

        drawCategoryIcon(drawList, ImVec2(hdrMin.x + 34.0f * s, chevY), 7.5f * s, fgCol, iconHint);

        float titleFontSz = ImGui::GetFontSize();
        ImVec2 tSz = state.uiFont ? state.uiFont->CalcTextSizeA(titleFontSz, FLT_MAX, 0.0f, title.c_str()) : ImVec2(80.0f, titleFontSz);
        drawBoldText(drawList, state.uiFont, titleFontSz,
                     ImVec2(hdrMin.x + 48.0f * s, hdrMin.y + (hdrH - tSz.y) * 0.5f), fgCol, title);

        char countBuf[16];
        std::snprintf(countBuf, sizeof(countBuf), "%d", count);
        float cFontSz = titleFontSz * 0.85f;
        ImVec2 cSz = ImGui::CalcTextSize(countBuf);
        ImVec2 badgeMin(hdrMax.x - cSz.x - 16.0f * s, hdrMin.y + (hdrH - (cSz.y + 4.0f * s)) * 0.5f);
        ImVec2 badgeMax(hdrMax.x - 8.0f * s, badgeMin.y + cSz.y + 4.0f * s);
        drawList->AddRectFilled(badgeMin, badgeMax, vec4ToU32(withAlpha(tc.windowBg, isLightTheme ? 0.55f : 0.42f)), 8.0f * s);
        drawList->AddText(state.uiFont, cFontSz,
                          ImVec2(badgeMin.x + (badgeMax.x - badgeMin.x - cSz.x * 0.85f) * 0.5f,
                                 badgeMin.y + (badgeMax.y - badgeMin.y - cFontSz) * 0.5f),
                          fgCol, countBuf);

        if (!packTag.empty())
        {
            float pFontSz = titleFontSz * 0.80f;
            ImVec2 pSz = state.uiFont ? state.uiFont->CalcTextSizeA(pFontSz, FLT_MAX, 0.0f, packTag.c_str()) : ImVec2(40.0f, pFontSz);
            float tagRight = badgeMin.x - 7.0f * s;
            float titleRight = hdrMin.x + 48.0f * s + tSz.x + 10.0f * s;
            if (tagRight - pSz.x > titleRight)
            {
                drawList->AddText(state.uiFont, pFontSz,
                    ImVec2(tagRight - pSz.x, hdrMin.y + (hdrH - pSz.y) * 0.5f),
                    vec4ToU32(withAlpha(isLightTheme ? tc.textPrimary : hexVec4(0xFFFFFF), 0.62f)),
                    packTag.c_str());
            }
        }

        if (!isOpen)
        {
            ImGui::Dummy(ImVec2(1.0f, 3.0f * s));
            return false;
        }

        outBodyMin = ImVec2(hdrMin.x, hdrMax.y);
        outBodyWidth = hdrW;
        splitter.Split(drawList, 2);
        splitter.SetCurrentChannel(drawList, 1);

        ImGui::Dummy(ImVec2(1.0f, 6.0f * s));
        ImGui::Indent(10.0f * s);
        return true;
    };

    auto endStyledFolder = [&](SDL_Color rawAccent, ImVec2 bodyMin, float bodyWidth, ImDrawListSplitter& splitter)
    {
        ImGui::Unindent(10.0f * s);
        ImGui::Dummy(ImVec2(1.0f, 8.0f * s));
        float bodyEndY = ImGui::GetCursorScreenPos().y - ImGui::GetStyle().ItemSpacing.y;

        ImVec4 catCol(rawAccent.r / 255.0f, rawAccent.g / 255.0f, rawAccent.b / 255.0f, 1.0f);
        ImVec4 bodyBg = isLightTheme
            ? blendVec4(tc.windowBg, catCol, 0.10f)
            : blendVec4(tc.windowBg, catCol, 0.16f);

        splitter.SetCurrentChannel(drawList, 0);
        ImVec2 bodyMax(bodyMin.x + bodyWidth, bodyEndY);
        drawList->AddRectFilled(bodyMin, bodyMax, vec4ToU32(bodyBg), 6.0f * s, ImDrawFlags_RoundCornersBottom);
        drawList->AddRectFilled(bodyMin, ImVec2(bodyMin.x + 4.0f * s, bodyEndY),
                                vec4ToU32(withAlpha(catCol, 0.65f)), 4.0f * s, ImDrawFlags_RoundCornersBottomLeft);
        splitter.Merge(drawList);

        ImGui::Dummy(ImVec2(1.0f, 4.0f * s));
    };

    // 1. Live "My Variables & Functions" dynamic folder (sorted by type + crisp right-aligned type badges!)
    if (!state.dynamicSymbols.empty() && state.activePackFilter.empty())
    {
        std::vector<int> visibleSyms;
        for (int si = 0; si < int(state.dynamicSymbols.size()); si++)
        {
            if (containsIgnoreCase(state.dynamicSymbols[si].displayLabel, state.templateSearch))
                visibleSyms.push_back(si);
        }

        auto symSortOrder = [](const DynamicSymbolItem& sym) -> int {
            if (sym.kind == BlockKind::Statement)           return 5; // Functions
            if (sym.returnType == ValueType::Number ||
                sym.returnType == ValueType::Bool ||
                sym.returnType == ValueType::String)        return 0; // Primitives
            if (sym.returnType == ValueType::Color)         return 1; // Colors
            if (sym.returnType == ValueType::Struct ||
                sym.returnType == ValueType::Vector2 ||
                sym.returnType == ValueType::Vector3 ||
                sym.returnType == ValueType::Rect)          return 2; // Structs
            if (sym.returnType == ValueType::List)          return 3; // Lists
            return 4;                                                 // Resources
        };

        std::stable_sort(visibleSyms.begin(), visibleSyms.end(), [&](int a, int b) {
            return symSortOrder(state.dynamicSymbols[a]) < symSortOrder(state.dynamicSymbols[b]);
        });

        auto symBadgeLabel = [](const DynamicSymbolItem& sym) -> const char* {
            if (sym.kind == BlockKind::Statement)           return "fn";
            if (sym.returnType == ValueType::Number)
            {
                if (sym.numericKind == NumericKind::Float)  return "flt";
                if (sym.numericKind == NumericKind::Double) return "dbl";
                return "int";
            }
            if (sym.returnType == ValueType::Bool)          return "bool";
            if (sym.returnType == ValueType::String)        return "str";
            if (sym.returnType == ValueType::Color)         return "clr";
            if (sym.returnType == ValueType::List)          return "lst";
            if (sym.returnType == ValueType::Resource)      return "res";
            return "obj";
        };

        if (!visibleSyms.empty())
        {
            SDL_Color dynColor = { 0xC0, 0x3A, 0x8C, 0xFF };
            ImVec2 bodyMin{};
            float bodyW = hdrW;
            ImDrawListSplitter splitter;
            std::string dynKey = viewKey + ":__DYNAMIC_SYMBOLS__";
            std::string dynTitle = trCategory(state, "My Variables & Functions", "My Variables & Functions");
            if (beginStyledFolder(dynKey, dynTitle, "", "My Variables", dynColor, int(visibleSyms.size()), bodyMin, bodyW, splitter))
            {
                for (int si : visibleSyms)
                {
                    const DynamicSymbolItem& sym = state.dynamicSymbols[si];
                    const char* badgeTxt = symBadgeLabel(sym);
                    float badgeFontSz = fontSize * 0.72f;
                    ImVec2 badgeSz = state.uiFont
                        ? state.uiFont->CalcTextSizeA(badgeFontSz, FLT_MAX, 0.0f, badgeTxt)
                        : ImVec2(20.0f * scale, badgeFontSz);
                    float badgeW = badgeSz.x + 10.0f * scale;

                    ImGui::PushID(100000 + si);
                    ImVec2 cardPos = ImGui::GetCursorScreenPos();
                    ImVec2 textSz = state.blockFont
                        ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, sym.displayLabel.c_str(), sym.displayLabel.c_str() + sym.displayLabel.size())
                        : ImVec2(60.0f * scale, fontSize);

                    float cardW = std::max(72.0f * scale, textSz.x + padX * 2.0f + badgeW + 6.0f * scale);
                    float cardH = std::max(32.0f * scale, textSz.y + 10.0f * scale);

                    ImGui::InvisibleButton("##DynSymCard", ImVec2(cardW, cardH));
                    bool hovered = ImGui::IsItemHovered();

                    ImU32 fillU32 = IM_COL32(sym.color.r, sym.color.g, sym.color.b, sym.color.a);
                    ImVec2 cardMax(cardPos.x + cardW, cardPos.y + cardH);
                    ImU32 bdrU32 = hovered ? vec4ToU32(tc.accent) : 0;

                    if (sym.kind == BlockKind::Reporter)
                        drawTypedPillShape(drawList, cardPos, cardMax, sym.returnType, scale, fillU32, bdrU32, hovered ? 1.5f : 0.0f);
                    else
                    {
                        drawList->AddRectFilled(cardPos, cardMax, fillU32, 4.0f * scale);
                        if (hovered)
                            drawList->AddRect(cardPos, cardMax, bdrU32, 4.0f * scale, 0, 1.5f);
                    }

                    ImVec2 textPos(cardPos.x + padX, cardPos.y + (cardH - textSz.y) * 0.5f);
                    drawBoldText(drawList, state.blockFont, fontSize, textPos, vec4ToU32(tc.blockText), sym.displayLabel);

                    // Subtle right-aligned type badge inside the chip
                    float bH = badgeSz.y + 4.0f * scale;
                    ImVec2 bMin(cardMax.x - padX * 0.65f - badgeW, cardPos.y + (cardH - bH) * 0.5f);
                    ImVec2 bMax(bMin.x + badgeW, bMin.y + bH);
                    drawList->AddRectFilled(bMin, bMax, hexU32(0x000000, 0x48), 4.0f * scale);
                    drawList->AddText(state.uiFont, badgeFontSz,
                        ImVec2(bMin.x + (badgeW - badgeSz.x) * 0.5f, bMin.y + (bH - badgeSz.y) * 0.5f),
                        hexU32(0xFFFFFF, 0xE6), badgeTxt);

                    if (hovered)
                    {
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10.0f * s, 8.0f * s));
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   6.0f);
                        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
                        if (ImGui::BeginItemTooltip())
                        {
                            ImGui::TextUnformatted(sym.info.c_str());
                            ImGui::TextDisabled("%s", tr(state, "sidebar.sym_drag_tip", "Drag onto Canvas or into a slot!"));
                            ImGui::EndTooltip();
                        }
                        ImGui::PopStyleVar(3);
                    }

                    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    {
                        state.pendingSymbolIndex = -1;
                        ImVec2 centerScreen(state.canvasOrigin.x + state.canvasSize.x * 0.5f,
                                            state.canvasOrigin.y + state.canvasSize.y * 0.5f);
                        ImVec2 wc = screenToWorld(centerScreen, state);
                        int id = spawnDynamicSymbolBlock(state, sym, wc.x - 40.0f, wc.y - 16.0f);
                        layoutAllBlocks(state);
                        selectSingleBlock(state, id);
                    }
                    else if (ImGui::IsItemActivated())
                    {
                        state.pendingSymbolIndex = si;
                        state.pendingTemplateIndex = -1;
                        state.pressMousePos = ImGui::GetIO().MousePos;
                    }

                    ImGui::PopID();
                }
                endStyledFolder(dynColor, bodyMin, bodyW, splitter);
            }
        }
    }

    // 2. Group visible templates into styled folders
    struct TemplateCategoryGroup
    {
        std::string key;
        std::string title;
        std::string packTag;
        std::string iconHint;
        SDL_Color accentColor{};
        std::vector<int> indices;
    };
    std::vector<TemplateCategoryGroup> groups;
    std::unordered_map<std::string, size_t> groupMap;

    for (int i = 0; i < int(state.blockTemplates.size()); i++)
    {
        const BlockTemplate& tmplt = state.blockTemplates[i];
        if (tmplt.id == "builtin.var_get")
            continue;
        if (state.editorMode == EditorMode::Easy && tmplt.easyHidden)
            continue;
        if (!state.activePackFilter.empty() && tmplt.packId != state.activePackFilter)
            continue;

        std::string catTitle = trCategory(state, tmplt.category, tmplt.category);
        std::string displayPreview = buildTemplatePreviewText(state, tmplt);
        if (!containsIgnoreCase(displayPreview, state.templateSearch) &&
            !containsIgnoreCase(catTitle, state.templateSearch) &&
            !containsIgnoreCase(tmplt.category, state.templateSearch))
            continue;

        std::string gKey = tmplt.packId + ":" + tmplt.category;
        auto itG = groupMap.find(gKey);
        if (itG == groupMap.end())
        {
            std::string pTag;
            if (state.activePackFilter.empty())
            {
                if (const BlockPack* pk = findPackById(state.packs, tmplt.packId))
                    pTag = trPackName(state, pk->id, pk->name);
            }
            groupMap[gKey] = groups.size();
            groups.push_back({ gKey, catTitle, std::move(pTag), tmplt.category, tmplt.color, { i } });
        }
        else
        {
            groups[itG->second].indices.push_back(i);
        }
    }

    for (const TemplateCategoryGroup& grp : groups)
    {
        ImVec2 bodyMin{};
        float bodyW = hdrW;
        ImDrawListSplitter splitter;
        std::string folderKey = viewKey + ":" + grp.key;

        if (!beginStyledFolder(folderKey, grp.title, grp.packTag, grp.iconHint, grp.accentColor, int(grp.indices.size()), bodyMin, bodyW, splitter))
            continue;

        for (int i : grp.indices)
        {
            const BlockTemplate& tmplt = state.blockTemplates[i];
            std::string displayPreview = buildTemplatePreview(tmplt);

            ImGui::PushID(i);
            ImVec2 cardPos = ImGui::GetCursorScreenPos();

            ImVec2 textSz = state.blockFont
                ? state.blockFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, displayPreview.c_str(), displayPreview.c_str() + displayPreview.size())
                : ImVec2(100.0f * scale, fontSize);

            float cardW = std::max(72.0f * scale, textSz.x + padX * 2.0f);
            float cardH = std::max(38.0f * scale, textSz.y + 14.0f * scale);

            ImGui::InvisibleButton("##TemplateCard", ImVec2(cardW, cardH));
            bool hovered = ImGui::IsItemHovered();

            ImU32 fillU32 = IM_COL32(tmplt.color.r, tmplt.color.g, tmplt.color.b, tmplt.color.a);
            ImVec2 cardMax(cardPos.x + cardW, cardPos.y + cardH);
            ImU32 bdrU32 = hovered ? vec4ToU32(tc.accent) : 0;

            if (tmplt.kind == BlockKind::Reporter)
                drawTypedPillShape(drawList, cardPos, cardMax, tmplt.returnType, scale, fillU32, bdrU32, hovered ? 1.5f : 0.0f);
            else
            {
                drawList->AddRectFilled(cardPos, cardMax, fillU32, 4.0f * scale);
                if (hovered)
                    drawList->AddRect(cardPos, cardMax, bdrU32, 4.0f * scale, 0, 1.5f);
            }

            ImVec2 textPos(cardPos.x + padX, cardPos.y + (cardH - textSz.y) * 0.5f);
            drawBoldText(drawList, state.blockFont, fontSize, textPos, vec4ToU32(tc.blockText), displayPreview);

            if (hovered)
            {
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10.0f * s, 8.0f * s));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   6.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(8.0f * s, 5.0f * s));
                if (ImGui::BeginItemTooltip())
                {
                    ImGui::PushTextWrapPos(340.0f * s);
                    ImGui::TextUnformatted(getActiveTemplateInfo(state, tmplt).c_str());
                    if (displayPreview != tmplt.previewLabel)
                        ImGui::TextDisabled("%s %s", tr(state, "sidebar.cpp_prefix", "C++:"), tmplt.previewLabel.c_str());
                    ImGui::TextDisabled("%s", tr(state, "sidebar.drag_tip", "Drag onto Canvas, or Double-click to spawn :3"));
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                ImGui::PopStyleVar(4);
            }

            if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                state.pendingTemplateIndex = -1;
                ImVec2 centerScreen(state.canvasOrigin.x + state.canvasSize.x * 0.5f,
                                    state.canvasOrigin.y + state.canvasSize.y * 0.5f);
                spawnTemplateInCenter(state, tmplt, screenToWorld(centerScreen, state));
            }
            else if (ImGui::IsItemActivated())
            {
                state.pendingTemplateIndex = i;
                state.pendingSymbolIndex = -1;
                state.pressMousePos = ImGui::GetIO().MousePos;
            }

            ImGui::PopID();
        }

        endStyledFolder(grp.accentColor, bodyMin, bodyW, splitter);
    }

    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        ImGui::OpenPopup("##TemplatePaneContextMenu");
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(10.0f * s, 8.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(12.0f * s, 6.0f * s));
    if (ImGui::BeginPopup("##TemplatePaneContextMenu"))
    {
        if (ImGui::MenuItem(tr(state, "sidebar.expand_all", "Expand All Folders")))
        {
            if (!state.dynamicSymbols.empty() && state.activePackFilter.empty())
                state.templateFolderOpenState[viewKey + ":__DYNAMIC_SYMBOLS__"] = true;
            for (const TemplateCategoryGroup& grp : groups)
                state.templateFolderOpenState[viewKey + ":" + grp.key] = true;
        }
        if (ImGui::MenuItem(tr(state, "sidebar.collapse_all", "Collapse All Folders")))
        {
            if (!state.dynamicSymbols.empty() && state.activePackFilter.empty())
                state.templateFolderOpenState[viewKey + ":__DYNAMIC_SYMBOLS__"] = false;
            for (const TemplateCategoryGroup& grp : groups)
                state.templateFolderOpenState[viewKey + ":" + grp.key] = false;
        }

        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "sidebar.reset_filter", "Reset Filter to \"All\""), nullptr, false, !state.activePackFilter.empty()))
            state.activePackFilter.clear();
        if (ImGui::MenuItem(tr(state, "sidebar.clear_search", "Clear Search"), nullptr, false, !state.templateSearch.empty()))
            state.templateSearch.clear();
        if (ImGui::MenuItem(tr(state, "sidebar.scroll_top", "Scroll to Top")))
        {
            state.templateScrollPositions[viewKey] = 0.0f;
            restoreScrollFrames = 2;
        }

        ImGui::Separator();

        bool isEasy = (state.editorMode == EditorMode::Easy);
        if (ImGui::MenuItem(isEasy
            ? tr(state, "sidebar.switch_to_real", "Switch to Real Mode")
            : tr(state, "sidebar.switch_to_easy", "Switch to Easy Mode")))
        {
            stopEditingArgument(state);
            state.editorMode = isEasy ? EditorMode::Real : EditorMode::Easy;
            refreshAllBlocksForMode(state);
            saveAppSettings(state);
        }
        if (ImGui::MenuItem(tr(state, "sidebar.reset_zoom", "Reset Sidebar Zoom (100%)")))
        {
            state.templateScale = 1.0f;
            saveAppSettings(state);
        }

        ImGui::Separator();

        if (ImGui::MenuItem(tr(state, "sidebar.open_packs", "Open packs/ Folder")))
        {
            std::filesystem::path packsDir = findAppRootDir() / "packs";
            std::string url = "file:///" + toUtf8(packsDir);
            SDL_OpenURL(url.c_str());
        }
        if (ImGui::MenuItem(tr(state, "sidebar.open_langs", "Open languages/ Folder")))
            openLanguagesFolder();

        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(4);

    ImGui::EndChild();
    ImGui::End();
}

static void drawCodePaneWindow(EditorState& state)
{
    const CuteeColors& tc = state.theme.colors;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Generated C++", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    ImVec2 codePos = ImGui::GetWindowPos();
    ImVec2 codeSz  = ImGui::GetWindowSize();
    state.tutorial.codePaneRect = ImVec4(codePos.x, codePos.y, codePos.x + codeSz.x, codePos.y + codeSz.y);

    bool codeFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    state.codeEditorFocused = codeFocused;

    static float savedCodeScrollX = 0.0f;
    static float savedCodeScrollY = 0.0f;
    static int   restoreCodeScrollFrames = 0;

    bool explicitJump = (state.syncCodeScrollToBlockId != -1);
    if (explicitJump)
        restoreCodeScrollFrames = 0;

    rebuildCodeCacheIfNeeded(state);
    if (state.codeTextJustUpdated)
    {
        state.codeTextJustUpdated = false;
        if (!explicitJump)
            restoreCodeScrollFrames = 2; // Override TextEditor::SetText()'s scroll reset cleanly
    }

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

    ImGui::PushStyleColor(ImGuiCol_ChildBg,     tc.codeBg);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, tc.windowBg);
    state.codeEditor.Render("##GeneratedCppEditor", ImVec2(-1.0f, -1.0f));

    ImGuiWindow* codeHostWin = ImGui::GetCurrentWindow();
    if (!codeHostWin->DC.ChildWindows.empty())
    {
        ImGuiWindow* editorChild = codeHostWin->DC.ChildWindows[0];
        if (restoreCodeScrollFrames > 0)
        {
            ImGui::SetScrollX(editorChild, std::clamp(savedCodeScrollX, 0.0f, editorChild->ScrollMax.x));
            ImGui::SetScrollY(editorChild, std::clamp(savedCodeScrollY, 0.0f, editorChild->ScrollMax.y));
            restoreCodeScrollFrames--;
        }
        else
        {
            savedCodeScrollX = editorChild->Scroll.x;
            savedCodeScrollY = editorChild->Scroll.y;
        }
    }

    if (codeFocused && restoreCodeScrollFrames == 0)
    {
        size_t cursorLine = state.codeEditor.GetMainCursorPosition().line;
        bool clickedInCode = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
                             ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        if (cursorLine != state.lastSyncedCodeLine || clickedInCode)
        {
            state.lastSyncedCodeLine = cursorLine;
            if (cursorLine < state.codeCache.lineBlockIds.size())
            {
                int clickedBlockId = state.codeCache.lineBlockIds[cursorLine];
                if (clickedBlockId != -1)
                    focusCanvasOnBlock(state, clickedBlockId);
            }
        }
    }

    ImGui::PopStyleColor(2);

    if (state.codeFont)
        ImGui::PopFont();

    ImGui::End();
}

#pragma endregion

#pragma region Modals (Welcome, Unsaved Changes, Settings, Setup Download)

static void drawFirstLaunchModal(EditorState& state)
{
    if (!state.firstLaunchModalOpen)
        return;

    ImGui::OpenPopup("FirstLaunchSetupModal");

    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * s, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(20.0f * s, 18.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(10.0f * s, 10.0f * s));

    if (ImGui::BeginPopupModal("FirstLaunchSetupModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(tc.accent, "%s", tr(state, "first_launch.title", "Welcome to CuteeBlocks! :3"));
        ImGui::TextWrapped("%s", tr(state, "first_launch.subtitle", "Pick your language, theme, and mode:"));
        ImGui::Separator();

        // 1. Language picker (automatically lists any *.json dropped in languages/!)
        ImGui::TextUnformatted(tr(state, "first_launch.language", "Language"));
        float langW = std::max(100.0f * s, (ImGui::GetContentRegionAvail().x - 10.0f * s) * 0.5f);
        for (size_t i = 0; i < state.languages.size(); i++)
        {
            const LanguagePack& lp = state.languages[i];
            if (i % 2 == 1) ImGui::SameLine();
            bool active = (state.languageId == lp.id);
            if (active)
            {
                ImGui::PushStyleColor(ImGuiCol_Button,        tc.toggleActiveBg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.toggleActiveHovered);
            }
            if (ImGui::Button((lp.name + "##FL_Lang_" + lp.id).c_str(), ImVec2(langW, 34.0f * s)))
            {
                state.languageId = lp.id;
                syncDefaultTabNames(state);
            }
            if (active) ImGui::PopStyleColor(2);
        }

        // 2. Theme picker (live preview!)
        ImGui::Spacing();
        ImGui::TextUnformatted(tr(state, "first_launch.theme", "Theme"));
        float halfW = (ImGui::GetContentRegionAvail().x - 10.0f * s) * 0.5f;
        bool isDark = (state.theme.preset != ThemePreset::CuteeLight);

        if (isDark) { ImGui::PushStyleColor(ImGuiCol_Button, tc.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.toggleActiveHovered); }
        if (ImGui::Button(tr(state, "first_launch.theme_dark", "Twilight Dark"), ImVec2(halfW, 34.0f * s)))
        {
            state.theme.preset = ThemePreset::TwilightDark;
            state.theme.colors = makeTwilightDarkColors();
            applyCuteeTheme(state);
        }
        if (isDark) ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (!isDark) { ImGui::PushStyleColor(ImGuiCol_Button, tc.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.toggleActiveHovered); }
        if (ImGui::Button(tr(state, "first_launch.theme_light", "Cutee Light"), ImVec2(halfW, 34.0f * s)))
        {
            state.theme.preset = ThemePreset::CuteeLight;
            state.theme.colors = makeCuteeLightColors();
            applyCuteeTheme(state);
        }
        if (!isDark) ImGui::PopStyleColor(2);

        // 3. Block Mode picker
        ImGui::Spacing();
        ImGui::TextUnformatted(tr(state, "first_launch.mode", "Starting Block Mode"));
        bool isEasy = (state.editorMode == EditorMode::Easy);

        if (isEasy) { ImGui::PushStyleColor(ImGuiCol_Button, tc.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.toggleActiveHovered); }
        if (ImGui::Button(tr(state, "first_launch.mode_easy", "Easy Blocks"), ImVec2(halfW, 34.0f * s)))
            state.editorMode = EditorMode::Easy;
        if (isEasy) ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (!isEasy) { ImGui::PushStyleColor(ImGuiCol_Button, tc.toggleActiveBg); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.toggleActiveHovered); }
        if (ImGui::Button(tr(state, "first_launch.mode_real", "Real Blocks"), ImVec2(halfW, 34.0f * s)))
            state.editorMode = EditorMode::Real;
        if (!isEasy) ImGui::PopStyleColor(2);

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Button,        tc.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);

        ImGui::Spacing();
        ImGui::Checkbox(tr(state, "settings.borderless", "Hide Windows Title Bar (Borderless Window)"), &state.borderlessWindow);

        if (ImGui::Button(tr(state, "first_launch.start", "Let's Go! :3"), ImVec2(-1.0f, 38.0f * s)))
        {
            state.firstLaunchDone = true;
            state.firstLaunchModalOpen = false;
            state.welcomeModalOpen = true;
            refreshAllBlocksForMode(state);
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
    if (!state.welcomeModalOpen)
        return;

    ImGui::OpenPopup("WelcomeCuteeModal");

    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(450.0f * s, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(18.0f * s, 16.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(10.0f * s, 10.0f * s));

    if (ImGui::BeginPopupModal("WelcomeCuteeModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(tc.accent, "%s", tr(state, "welcome.title", "Welcome to CuteeBlocks! :3"));
        ImGui::TextDisabled("%s", tr(state, "welcome.subtitle", "Choose where you want to start:"));
        ImGui::Separator();

        float btnH = 36.0f * s;

        std::error_code ec;
        bool hasLastProject = !state.lastProjectPath.empty() &&
                              std::filesystem::exists(fromUtf8(state.lastProjectPath.c_str()), ec);
        if (hasLastProject)
        {
            std::string lastName = toUtf8(fromUtf8(state.lastProjectPath.c_str()).filename());
            std::string btnLabel = std::string(tr(state, "welcome.continue", "Continue")) + ": " + lastName;

            ImGui::PushStyleColor(ImGuiCol_Button,        tc.okButton);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);
            if (ImGui::Button(btnLabel.c_str(), ImVec2(-1.0f, btnH)))
            {
                if (loadProjectFromFile(state, state.lastProjectPath))
                    ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(2);
        }

        if (!state.tutorialCompleted)
        {
            ImGui::PushStyleColor(ImGuiCol_Button,        tc.toggleActiveBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.toggleActiveHovered);
            if (ImGui::Button(tr(state, "welcome.tutorial_kitty", "Start Interactive Tutorial (Build a Game!)"), ImVec2(-1.0f, btnH)))
            {
                startInteractiveTutorial(state);
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor(2);
        }

        if (ImGui::Button(tr(state, "welcome.new_blank", "New Blank Project"), ImVec2(-1.0f, btnH)))
        {
            createNewBlankProject(state);
            ImGui::CloseCurrentPopup();
        }

        if (ImGui::Button(tr(state, "welcome.open", "Open Project..."), ImVec2(-1.0f, btnH)))
            openProjectOpenDialog(state);

        if (ImGui::Button(tr(state, "welcome.starter", "Load Starter Mini-Game"), ImVec2(-1.0f, btnH)))
        {
            loadStarterMiniGameProject(state);
            ImGui::CloseCurrentPopup();
        }

        if (ImGui::Button(tr(state, "welcome.noodle", "Load Example: Noodle Jump"), ImVec2(-1.0f, btnH)))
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
    if (!state.unsavedModalOpen)
        return;

    ImGui::OpenPopup("UnsavedChangesModal");

    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460.0f * s, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(18.0f * s, 16.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(10.0f * s, 10.0f * s));

    if (ImGui::BeginPopupModal("UnsavedChangesModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        std::string projName = !state.currentProjectPath.empty()
            ? toUtf8(fromUtf8(state.currentProjectPath.c_str()).filename())
            : state.projectDisplayName;

        ImGui::TextColored(tc.statusWarning, "%s", tr(state, "unsaved.title", "Unsaved Changes :o"));
        ImGui::TextWrapped(tr(state, "unsaved.prompt", "Save changes to \"%s\" before closing it?"), projName.c_str());
        ImGui::Separator();

        float btnW = 132.0f * s;
        float btnH = 32.0f * s;

        ImGui::PushStyleColor(ImGuiCol_Button,        tc.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);
        if (ImGui::Button(tr(state, "unsaved.save", "Save"), ImVec2(btnW, btnH)))
        {
            PendingUnsavedAction action = state.pendingConfirmAction;
            state.pendingConfirmAction = PendingUnsavedAction::None;
            state.unsavedModalOpen     = false;
            ImGui::CloseCurrentPopup();
            openProjectSaveDialog(state, false, action);
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button,        tc.dangerButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.dangerButtonHovered);
        if (ImGui::Button(tr(state, "unsaved.dont_save", "Don't Save"), ImVec2(btnW, btnH)))
        {
            PendingUnsavedAction action = state.pendingConfirmAction;
            state.pendingConfirmAction = PendingUnsavedAction::None;
            state.unsavedModalOpen     = false;
            ImGui::CloseCurrentPopup();
            executeUnsavedActionNow(state, action);
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        if (ImGui::Button(tr(state, "unsaved.cancel", "Cancel"), ImVec2(btnW, btnH)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            state.pendingConfirmAction = PendingUnsavedAction::None;
            state.unsavedModalOpen     = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(4);
}

static void drawSettingsModal(EditorState& state)
{
    if (state.settingsModalOpen)
        ImGui::OpenPopup("CuteeSettingsModal");

    float s = ImGui::GetStyle().FontScaleDpi;
    const ImGuiViewport* vp = ImGui::GetMainViewport();

    static int restoreGeneralScrollFrames = 0;
    static int restoreColorsScrollFrames  = 0;
    static int prevPopupStackSize = 0;

    if (!state.settingsModalOpen)
        prevPopupStackSize = 0;

    if (state.settingsJustOpened)
    {
        refreshSavedThemesList(state);
        restoreGeneralScrollFrames = 2;
        restoreColorsScrollFrames  = 2;

        float marginX = 32.0f * s;
        float marginY = 48.0f * s;
        float maxW = std::max(360.0f * s, vp->WorkSize.x - marginX * 2.0f);
        float maxH = std::max(280.0f * s, vp->WorkSize.y - marginY * 2.0f);

        if (!state.hasSavedSettingsWindow)
        {
            float defW = std::min(620.0f * s, maxW);
            float defH = std::min(560.0f * s, maxH);
            ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(defW, defH), ImGuiCond_Always);
        }
        else
        {
            float w = std::clamp(state.settingsWinSize.x, 360.0f * s, maxW);
            float h = std::clamp(state.settingsWinSize.y, 280.0f * s, maxH);
            float x = std::clamp(state.settingsWinPos.x, vp->WorkPos.x + 8.0f * s, vp->WorkPos.x + vp->WorkSize.x - w - 8.0f * s);
            float y = std::clamp(state.settingsWinPos.y, vp->WorkPos.y + 8.0f * s, vp->WorkPos.y + vp->WorkSize.y - h - 8.0f * s);
            ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_Always);
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(14.0f * s, 12.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(8.0f * s, 6.0f * s));

    bool open = true;
    if (!ImGui::BeginPopupModal("CuteeSettingsModal", &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::PopStyleVar(4);
        if (!open && state.settingsModalOpen)
        {
            state.settingsModalOpen = false;
            saveAppSettings(state);
        }
        return;
    }

    state.settingsWinPos         = ImGui::GetWindowPos();
    state.settingsWinSize        = ImGui::GetWindowSize();
    state.hasSavedSettingsWindow = true;

    ImGuiContext* ctx = ImGui::GetCurrentContext();
    int curPopupStackSize = ctx ? ctx->OpenPopupStack.Size : 1;
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool mouseOutsideSettings =
        mouse.x < state.settingsWinPos.x || mouse.x > state.settingsWinPos.x + state.settingsWinSize.x ||
        mouse.y < state.settingsWinPos.y || mouse.y > state.settingsWinPos.y + state.settingsWinSize.y;

    bool clickedOutside = !state.settingsJustOpened &&
                          !ImGui::IsAnyItemActive() &&
                          mouseOutsideSettings &&
                          prevPopupStackSize <= 1 &&
                          curPopupStackSize <= 1 &&
                          (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right));

    if (clickedOutside)
    {
        saveAppSettings(state);
        state.settingsModalOpen = false;
        prevPopupStackSize = 0;
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        ImGui::PopStyleVar(4);
        return;
    }
    prevPopupStackSize = curPopupStackSize;

    const CuteeColors& tc = state.theme.colors;
    ImGui::TextColored(tc.accent, "%s", tr(state, "settings.title", "CuteeBlocks! Settings"));
    ImGui::Separator();

    if (ImGui::BeginTabBar("##SettingsTabs"))
    {
        ImGuiTabItemFlags genTabFlags = (state.settingsJustOpened && state.settingsActiveTab == 0) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(tr(state, "settings.tab_general", "General"), nullptr, genTabFlags))
        {
            state.settingsActiveTab = 0;

            float bodyH = std::max(120.0f * s, ImGui::GetContentRegionAvail().y - 44.0f * s);
            ImGui::BeginChild("##GeneralSettingsScroll", ImVec2(0.0f, bodyH), false);
            if (restoreGeneralScrollFrames > 0)
            {
                ImGui::SetScrollY(state.settingsGeneralScrollY);
                restoreGeneralScrollFrames--;
            }
            else
            {
                state.settingsGeneralScrollY = ImGui::GetScrollY();
            }

            ImGui::Spacing();

            int curLangIdx = 0;
            for (int i = 0; i < int(state.languages.size()); i++)
            {
                if (state.languages[i].id == state.languageId)
                {
                    curLangIdx = i;
                    break;
                }
            }
            const char* previewLang = state.languages.empty() ? "English" : state.languages[curLangIdx].name.c_str();
            ImGui::SetNextItemWidth(200.0f * s);
            if (ImGui::BeginCombo(tr(state, "settings.language", "Language"), previewLang))
            {
                for (int i = 0; i < int(state.languages.size()); i++)
                {
                    bool sel = (i == curLangIdx);
                    if (ImGui::Selectable(state.languages[i].name.c_str(), sel))
                    {
                        state.languageId = state.languages[i].id;
                        syncDefaultTabNames(state);
                        refreshAllBlocksForMode(state);
                        saveAppSettings(state);
                    }
                    if (sel)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            if (ImGui::Button(tr(state, "settings.open_langs", "Open languages/ Folder")))
                openLanguagesFolder();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Checkbox(tr(state, "settings.mouse_keys", "Mouse Keys (Floating Calculator & Keyboard)"), &state.mouseInputsEnabled))
                saveAppSettings(state);

            if (ImGui::Checkbox(tr(state, "settings.grid", "Show Canvas Dot Grid"), &state.showCanvasGrid))
                saveAppSettings(state);

            if (ImGui::Checkbox(tr(state, "settings.borderless", "Hide Windows Title Bar (Borderless Window)"), &state.borderlessWindow))
                saveAppSettings(state);

            if (ImGui::Checkbox(tr(state, "settings.hide_float_f", "Hide trailing 'f' on float numbers"), &state.hideFloatSuffix))
            {
                refreshAllBlocksForMode(state);
                saveAppSettings(state);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::SetNextItemWidth(240.0f * s);
            ImGui::SliderInt(tr(state, "settings.undo_blocks", "Block Undo Steps"), &state.maxBlockUndoSteps, 10, 500);
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::SetNextItemWidth(240.0f * s);
            ImGui::SliderInt(tr(state, "settings.undo_text", "Pill Text Undo Steps"), &state.maxTextUndoSteps, 10, 200);
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::SetNextItemWidth(240.0f * s);
            ImGui::SliderFloat(tr(state, "settings.sidebar_scale", "Template Sidebar Scale"), &state.templateScale, 0.6f, 2.0f, "%.2fx");
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::SetNextItemWidth(240.0f * s);
            ImGui::SliderFloat(tr(state, "settings.code_font_size", "Code Editor Font Size"), &state.codeFontSize, 10.0f, 36.0f, "%.0f px");
            if (ImGui::IsItemDeactivatedAfterEdit())
                saveAppSettings(state);

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button(tr(state, "settings.reset_defaults", "Reset General Defaults")))
            {
                state.mouseInputsEnabled = true;
                state.showCanvasGrid     = true;
                state.borderlessWindow   = false;
                state.hideFloatSuffix    = (state.editorMode == EditorMode::Easy);
                state.maxBlockUndoSteps  = 100;
                state.maxTextUndoSteps   = 50;
                state.templateScale      = 1.0f;
                state.codeFontSize       = 18.0f;
                refreshAllBlocksForMode(state);
                saveAppSettings(state);
            }
            ImGui::SameLine();
            if (ImGui::Button(tr(state, "settings.replay_kitty", "Replay Interactive Tutorial")))
            {
                saveAppSettings(state);
                state.settingsModalOpen = false;
                ImGui::CloseCurrentPopup();
                requestProjectAction(state, PendingUnsavedAction::StartTutorial);
            }

            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        ImGuiTabItemFlags colTabFlags = (state.settingsJustOpened && state.settingsActiveTab == 1) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(tr(state, "settings.tab_themes", "Themes & Colors"), nullptr, colTabFlags))
        {
            state.settingsActiveTab = 1;
            ImGui::Spacing();

            bool usingSavedTheme = !state.activeSavedThemePath.empty();
            std::string activeThemeLabel;
            if (usingSavedTheme)
            {
                std::string stem = toUtf8(fromUtf8(state.activeSavedThemePath.c_str()).stem());
                activeThemeLabel = stem + (state.activeSavedThemeModified ? "*" : "");
            }
            else if (state.theme.preset == ThemePreset::CuteeLight)
                activeThemeLabel = tr(state, "settings.preset_light", "Cutee Light");
            else if (state.theme.preset == ThemePreset::Custom)
                activeThemeLabel = tr(state, "settings.preset_custom", "Custom");
            else
                activeThemeLabel = tr(state, "settings.preset_dark", "Twilight Dark");

            float btnH = ImGui::GetFrameHeight() + 4.0f * s;

            ImGui::SetNextItemWidth(220.0f * s);
            if (ImGui::BeginCombo(tr(state, "settings.theme_preset", "Theme Preset"), activeThemeLabel.c_str()))
            {
                auto drawBuiltIn = [&](ThemePreset preset, const char* label) {
                    bool sel = !usingSavedTheme && (state.theme.preset == preset);
                    if (ImGui::Selectable(label, sel))
                    {
                        state.activeSavedThemePath.clear();
                        state.activeSavedThemeModified = false;
                        state.theme.preset = preset;
                        if (preset == ThemePreset::TwilightDark) state.theme.colors = makeTwilightDarkColors();
                        else if (preset == ThemePreset::CuteeLight) state.theme.colors = makeCuteeLightColors();
                        applyCuteeTheme(state);
                        saveAppSettings(state);
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                };

                drawBuiltIn(ThemePreset::TwilightDark, tr(state, "settings.preset_dark", "Twilight Dark"));
                drawBuiltIn(ThemePreset::CuteeLight,   tr(state, "settings.preset_light", "Cutee Light"));
                if (!usingSavedTheme && state.theme.preset == ThemePreset::Custom)
                    ImGui::Selectable(tr(state, "settings.preset_custom", "Custom"), true);

                if (!state.savedThemes.empty())
                {
                    ImGui::Separator();
                    for (size_t ti = 0; ti < state.savedThemes.size(); ti++)
                    {
                        const SavedThemeEntry& st = state.savedThemes[ti];
                        bool sel = usingSavedTheme && (state.activeSavedThemePath == st.filePath);
                        if (ImGui::Selectable((st.name + "##SavedTheme_" + std::to_string(ti)).c_str(), sel))
                        {
                            state.activeSavedThemePath = st.filePath;
                            state.activeSavedThemeModified = false;
                            state.theme.preset = ThemePreset::Custom;
                            state.theme.colors = st.colors;
                            applyCuteeTheme(state);
                            saveAppSettings(state);
                        }
                        if (sel) ImGui::SetItemDefaultFocus();
                    }
                }

                ImGui::EndCombo();
            }

            ImGui::SameLine();
            if (ImGui::Button(tr(state, "settings.import_theme", "Import Theme..."), ImVec2(0.0f, btnH)))
                openThemeImportDialog(state);

            ImGui::SameLine();
            if (ImGui::Button(usingSavedTheme
                ? tr(state, "settings.save_as_new", "Save As New...")
                : tr(state, "settings.export_theme", "Export Theme..."), ImVec2(0.0f, btnH)))
            {
                openThemeExportDialog(state);
            }

            ImGui::Spacing();

            if (usingSavedTheme)
            {
                ImGui::BeginDisabled(!state.activeSavedThemeModified);
                ImGui::PushStyleColor(ImGuiCol_Button,        tc.okButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);
                if (ImGui::Button(tr(state, "settings.save_theme", "Save (Overwrite) Theme"), ImVec2(0.0f, btnH)))
                {
                    std::string err;
                    if (saveThemeOverwriteActive(state, err))
                    {
                        state.buildStatusText = tr(state, "settings.theme_saved", "Saved theme changes! :D");
                        state.buildStatusError = false;
                        state.buildStatusTimestamp = SDL_GetTicks();
                    }
                    else
                    {
                        state.buildStatusText = err;
                        state.buildStatusError = true;
                        state.buildStatusTimestamp = SDL_GetTicks();
                    }
                }
                ImGui::PopStyleColor(2);
                ImGui::EndDisabled();

                ImGui::SameLine();
                ImGui::BeginDisabled(!state.activeSavedThemeModified);
                if (ImGui::Button(tr(state, "settings.revert_theme", "Revert to Saved"), ImVec2(0.0f, btnH)))
                {
                    std::string err;
                    if (revertActiveSavedTheme(state, err))
                    {
                        applyCuteeTheme(state);
                        state.buildStatusText = tr(state, "settings.theme_reverted", "Reverted theme to saved file!");
                        state.buildStatusError = false;
                        state.buildStatusTimestamp = SDL_GetTicks();
                    }
                }
                ImGui::EndDisabled();
            }
            else
            {
                if (ImGui::Button(tr(state, "settings.reset_dark", "Reset to Twilight Dark"), ImVec2(0.0f, btnH)))
                {
                    state.theme.preset = ThemePreset::TwilightDark;
                    state.theme.colors = makeTwilightDarkColors();
                    applyCuteeTheme(state);
                    saveAppSettings(state);
                }
                ImGui::SameLine();
                if (ImGui::Button(tr(state, "settings.reset_light", "Reset to Cutee Light"), ImVec2(0.0f, btnH)))
                {
                    state.theme.preset = ThemePreset::CuteeLight;
                    state.theme.colors = makeCuteeLightColors();
                    applyCuteeTheme(state);
                    saveAppSettings(state);
                }
            }

            ImGui::Spacing();
            float clrW = ImGui::GetFrameHeight();
            ImGui::SetNextItemWidth(std::max(100.0f * s, ImGui::GetContentRegionAvail().x - clrW - 6.0f * s));
            ImGui::InputTextWithHint("##ThemeColorSearch", tr(state, "settings.filter_colors", "Filter colors..."), &state.themeColorSearch);
            ImGui::SameLine(0.0f, 6.0f * s);
            ImGui::BeginDisabled(state.themeColorSearch.empty());
            if (ImGui::Button("X##ClearThemeColorSearch", ImVec2(clrW, clrW)))
                state.themeColorSearch.clear();
            ImGui::EndDisabled();

            float listH = std::max(140.0f * s, ImGui::GetContentRegionAvail().y - 44.0f * s);
            ImGui::BeginChild("##ThemeColorList", ImVec2(0.0f, listH), true);
            if (restoreColorsScrollFrames > 0)
            {
                ImGui::SetScrollY(state.settingsColorsScrollY);
                restoreColorsScrollFrames--;
            }
            else
            {
                state.settingsColorsScrollY = ImGui::GetScrollY();
            }

            std::vector<ThemeColorSlot> slots = getThemeColorSlots(state.theme.colors);
            std::string currentCategory;
            bool categoryOpen = true;

            for (const ThemeColorSlot& slot : slots)
            {
                std::string catKey = std::string("theme_cat.") + slot.category;
                std::string colKey = std::string("theme_col.") + slot.key;
                const char* catLabel = tr(state, catKey.c_str(), slot.category);
                const char* colLabel = tr(state, colKey.c_str(), slot.label);

                if (!containsIgnoreCase(colLabel, state.themeColorSearch) &&
                    !containsIgnoreCase(catLabel, state.themeColorSearch) &&
                    !containsIgnoreCase(slot.label, state.themeColorSearch) &&
                    !containsIgnoreCase(slot.category, state.themeColorSearch))
                    continue;

                if (currentCategory != slot.category)
                {
                    currentCategory = slot.category;
                    if (!state.themeColorSearch.empty())
                        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                    categoryOpen = ImGui::CollapsingHeader(catLabel, ImGuiTreeNodeFlags_DefaultOpen);
                }
                if (!categoryOpen)
                    continue;

                ImGui::PushID(slot.key);
                ImGui::SetNextItemWidth(220.0f * s);
                ImGuiColorEditFlags colFlags = ImGuiColorEditFlags_AlphaBar
                                             | ImGuiColorEditFlags_AlphaPreviewHalf
                                             | ImGuiColorEditFlags_DisplayHex;
                if (ImGui::ColorEdit4(colLabel, &slot.value->x, colFlags))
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

        ImGui::EndTabBar();
    }

    state.settingsJustOpened = false;

    ImGui::Separator();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", tr(state, "settings.saved_note", "Saved automatically to settings.json"));

    const char* closeLbl = tr(state, "settings.close", "Close");
    float closeW = std::max(90.0f * s, ImGui::CalcTextSize(closeLbl).x + 24.0f * s);
    ImGui::SameLine(ImGui::GetWindowWidth() - closeW - 14.0f * s);
    if (ImGui::Button(closeLbl, ImVec2(closeW, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        saveAppSettings(state);
        state.settingsModalOpen = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
    ImGui::PopStyleVar(4);
    if (!open && state.settingsModalOpen)
    {
        state.settingsModalOpen = false;
        saveAppSettings(state);
    }
}

static void drawSetupPlaqueModal(EditorState& state)
{
    if (!state.setupDownload.mutex)
        return;

    SDL_LockMutex(state.setupDownload.mutex);
    SetupPlaqueMode mode             = state.setupDownload.mode;
    bool needCompiler                = state.setupDownload.needCompiler;
    std::vector<SdkSpec> missingSdks = state.setupDownload.missingSdks;
    bool folderExists                = state.setupDownload.folderExists;
    std::string errorMsg             = state.setupDownload.errorMessage;
    std::vector<DownloadItemProgress> items = state.setupDownload.items;
    SDL_UnlockMutex(state.setupDownload.mutex);

    if (mode == SetupPlaqueMode::None)
        return;

    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    ImGui::OpenPopup("SetupToolchainModal");
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(540.0f * s, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(16.0f * s, 14.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(8.0f * s, 6.0f * s));

    if (ImGui::BeginPopupModal("SetupToolchainModal", nullptr,
                               ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        if (mode == SetupPlaqueMode::ConfirmDownload)
        {
            ImGui::TextColored(tc.statusWarning, "%s", tr(state, "setup.missing_title", "Missing tools :c"));
            ImGui::Spacing();

            std::string sdkNames;
            for (size_t i = 0; i < missingSdks.size(); i++)
            {
                if (i > 0) sdkNames += ", ";
                sdkNames += missingSdks[i].displayName;
            }

            if (needCompiler && !sdkNames.empty())
                ImGui::TextWrapped(tr(state, "setup.missing_both", "Required Compiler and %s not found, click Download to auto-download them :3"), sdkNames.c_str());
            else if (needCompiler)
                ImGui::TextWrapped("%s", tr(state, "setup.missing_compiler", "Required Compiler not found, click Download to auto-download it :3"));
            else
                ImGui::TextWrapped(tr(state, "setup.missing_sdks", "Required %s not found, click Download to auto-download it :3"), sdkNames.c_str());

            ImGui::Spacing();
            ImGui::TextWrapped("%s", folderExists
                ? tr(state, "setup.folder_update", "Missing components will be downloaded into \"Compilers+Libraries\"!")
                : tr(state, "setup.folder_create", "A new folder named \"Compilers+Libraries\" will be created with all the required components!"));

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button,        tc.okButton);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);
            if (ImGui::Button(tr(state, "setup.download", "Download"), ImVec2(128.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Enter))
                startToolchainDownload(state.setupDownload);
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button(tr(state, "setup.cancel", "Cancel"), ImVec2(118.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }
        else if (mode == SetupPlaqueMode::Downloading)
        {
            ImGui::TextColored(tc.accent, "%s", tr(state, "setup.started", "Download started! :D"));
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
                ImGui::ProgressBar(std::clamp(item.progress, 0.0f, 1.0f), ImVec2(-1.0f, 20.0f * s));
                ImGui::Spacing();
            }

            if (ImGui::Button(tr(state, "setup.cancel", "Cancel"), ImVec2(118.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }
        else if (mode == SetupPlaqueMode::Error)
        {
            ImGui::TextColored(tc.statusError, "%s", tr(state, "setup.failed", "Download Failed :c"));
            ImGui::Spacing();
            ImGui::TextWrapped("%s", errorMsg.c_str());
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button,        tc.okButton);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);
            if (ImGui::Button(tr(state, "setup.retry", "Retry"), ImVec2(118.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Enter))
                startToolchainDownload(state.setupDownload);
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button(tr(state, "setup.cancel", "Cancel"), ImVec2(118.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }

        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(4);
}

static void drawStatusDetailsModal(EditorState& state)
{
    if (!state.detailsModalOpen)
        return;

    ImGui::OpenPopup("StatusDetailsModal");

    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(600.0f * s, 400.0f * s), ImGuiCond_Appearing);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(16.0f * s, 14.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(8.0f * s, 8.0f * s));

    bool open = true;
    if (ImGui::BeginPopupModal("StatusDetailsModal", &open, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::TextColored(state.detailsModalIsError ? tc.statusError : tc.accent, "%s", state.detailsModalTitle.c_str());
        ImGui::Separator();

        float footerH = 38.0f * s;
        float scrollH = std::max(100.0f * s, ImGui::GetContentRegionAvail().y - footerH);
        ImGui::BeginChild("##DetailsScrollRegion", ImVec2(0.0f, scrollH), true);

        if (!state.detailsModalBody.empty())
        {
            if (state.detailsModalIsError && state.codeFont)
                ImGui::PushFont(state.codeFont, std::max(13.0f, state.codeFontSize * 0.85f));
            ImGui::TextWrapped("%s", state.detailsModalBody.c_str());
            if (state.detailsModalIsError && state.codeFont)
                ImGui::PopFont();
        }

        if (!state.detailsModalCode.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(tc.accent, "%s", tr(state, "details.cpp_equiv", "C++ Equivalent:"));
            if (state.codeFont)
                ImGui::PushFont(state.codeFont, std::max(13.0f, state.codeFontSize * 0.85f));
            ImGui::PushStyleColor(ImGuiCol_ChildBg, tc.codeBg);
            ImGui::BeginChild("##DetailsCodeBox", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders);
            ImGui::TextColored(tc.codeText, "%s", state.detailsModalCode.c_str());
            ImGui::EndChild();
            ImGui::PopStyleColor();
            if (state.codeFont)
                ImGui::PopFont();
        }

        ImGui::EndChild();
        ImGui::Separator();

        const char* copyLbl = tr(state, "details.copy", "Copy Text");
        float copyW = std::max(105.0f * s, ImGui::CalcTextSize(copyLbl).x + 22.0f * s);
        if (ImGui::Button(copyLbl, ImVec2(copyW, 0.0f)))
        {
            std::string fullCopy = state.detailsModalBody;
            if (!state.detailsModalCode.empty())
                fullCopy += "\n\n" + state.detailsModalCode;
            ImGui::SetClipboardText(fullCopy.c_str());
        }

        if (state.detailsModalIsError && !state.errorBlockIds.empty())
        {
            ImGui::SameLine();
            const char* jumpLbl = tr(state, "details.jump_error", "Jump to Error Block");
            float jumpW = std::max(140.0f * s, ImGui::CalcTextSize(jumpLbl).x + 22.0f * s);
            if (ImGui::Button(jumpLbl, ImVec2(jumpW, 0.0f)))
            {
                focusCanvasOnBlock(state, state.errorBlockIds[0]);
                state.syncCodeScrollToBlockId = state.errorBlockIds[0];
                state.detailsModalOpen = false;
                ImGui::CloseCurrentPopup();
            }
        }

        if (!state.detailsModalDocUrl.empty())
        {
            ImGui::SameLine();
            const char* docsLbl = tr(state, "details.docs", "Open Docs");
            float docsW = std::max(105.0f * s, ImGui::CalcTextSize(docsLbl).x + 22.0f * s);
            if (ImGui::Button(docsLbl, ImVec2(docsW, 0.0f)))
                SDL_OpenURL(state.detailsModalDocUrl.c_str());
        }

        const char* closeLbl = tr(state, "details.close", "Close");
        float closeW = std::max(90.0f * s, ImGui::CalcTextSize(closeLbl).x + 22.0f * s);
        ImGui::SameLine(ImGui::GetWindowWidth() - closeW - 16.0f * s);
        if (ImGui::Button(closeLbl, ImVec2(closeW, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        {
            state.detailsModalOpen = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(4);
    if (!open)
        state.detailsModalOpen = false;
}

static void drawPackUpdateModal(EditorState& state)
{
    if (!state.packUpdateModalOpen) return;
    ImGui::OpenPopup("PackUpdateModal");

    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * s, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(18.0f * s, 16.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    if (ImGui::BeginPopupModal("PackUpdateModal", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(tc.statusWarning, "%s", tr(state, "pack_update.title", "Updated Built-In Packs Available"));
        ImGui::Separator();
        ImGui::TextWrapped("%s", tr(state, "pack_update.body", "These files in packs/ differ from the built-in version. Overwrite them with the latest defaults?"));
        ImGui::Spacing();
        for (const OutdatedPackInfo& info : state.outdatedPacks)
            ImGui::BulletText("%s", info.filename.c_str());
        ImGui::Spacing();
        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Button, tc.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);
        if (ImGui::Button(tr(state, "pack_update.overwrite", "Update Packs"), ImVec2(160.0f * s, 32.0f * s)))
        {
            overwriteOutdatedDefaultPacks(state.outdatedPacks);
            loadBlockPacks(state.packs, state.blockTemplates);
            refreshAllBlocksForMode(state);
            markCodeNeedToUpdate(state);
            state.outdatedPacks.clear();
            state.packUpdateModalOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button(tr(state, "pack_update.keep", "Keep Mine"), ImVec2(140.0f * s, 32.0f * s)))
        {
            state.outdatedPacks.clear();
            state.packUpdateModalOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
}

static void drawMissingPackModal(EditorState& state)
{
    if (!state.missingPackModalOpen) return;
    ImGui::OpenPopup("MissingPackModal");

    const CuteeColors& tc = state.theme.colors;
    float s = ImGui::GetStyle().FontScaleDpi;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(480.0f * s, 0.0f));

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(18.0f * s, 16.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    if (ImGui::BeginPopupModal("MissingPackModal", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::TextColored(tc.statusError, "%s", tr(state, "pack_missing.title", "Missing Pack Blocks Detected"));
        ImGui::Separator();
        ImGui::TextWrapped("%s", tr(state, "pack_missing.body", "This project uses block templates from packs that are not installed. They were loaded safely as placeholder blocks so nothing is lost when you save!"));
        ImGui::Spacing();
        for (const std::string& id : state.missingTemplateIds)
            ImGui::BulletText("%s", id.c_str());
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(110.0f * s, 30.0f * s)))
        {
            state.missingPackModalOpen = false;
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

    if (pollToolchainDownload(state.setupDownload))
        triggerBuildAndRun(state);
}

void renderEditorUI(EditorState& state)
{
    state.frameDrawCallbacks.clear();
    state.fieldPopup.pillClickedThisFrame = false;

    ImGuiIO& io = ImGui::GetIO();
    bool anyModalOpen = state.settingsModalOpen || state.welcomeModalOpen || state.unsavedModalOpen || state.detailsModalOpen || state.firstLaunchModalOpen || state.packUpdateModalOpen || state.missingPackModalOpen ||
                        (state.setupDownload.mode != SetupPlaqueMode::None);

    // Global project shortcuts (F5 Run, Ctrl+S, Ctrl+Shift+S, Ctrl+O, Ctrl+N)
    if (!anyModalOpen && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
    {
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
        {
            stopEditingArgument(state);
            triggerBuildAndRun(state);
        }
        else if (io.KeyCtrl)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_S, false))
            {
                stopEditingArgument(state);
                openProjectSaveDialog(state, io.KeyShift);
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_O, false))
            {
                stopEditingArgument(state);
                requestProjectAction(state, PendingUnsavedAction::OpenProject);
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_N, false))
            {
                stopEditingArgument(state);
                requestProjectAction(state, PendingUnsavedAction::NewProject);
            }
        }
    }

    // Global Block Undo / Redo shortcuts (skipped while typing in search, pill, popup, drag, or C++ editor)
    if (io.KeyCtrl && !anyModalOpen && !io.WantTextInput &&
        state.activeTextTarget == ActiveTextTarget::None && state.editingBlockId == -1 &&
        state.draggedId == -1 && !state.codeEditorFocused &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
    {
        if (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, true))
            undoBlockHistory(state);
        else if ((io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, true)) ||
                 (!io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Y, true)))
            redoBlockHistory(state);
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

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,    ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,   0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,      ImVec2(0.0f, 0.0f));
    ImGui::Begin("##MainDockHost", nullptr, hostFlags);
    ImGui::PopStyleVar(4);

    // Zero spacing strictly between TopToolbar, DockSpace, and BottomStatusBar so separators touch panes cleanly
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    drawTopToolbar(state);

    float toolbarH = getToolbarHeight();
    float statusH  = ImGui::GetFrameHeight() + 8.0f * ImGui::GetStyle().FontScaleDpi;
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

        ImGui::DockBuilderDockWindow("Block Templates", dockLeft);
        ImGui::DockBuilderDockWindow("Canvas",          dockCenter);
        ImGui::DockBuilderDockWindow("Generated C++",   dockRight);
        ImGui::DockBuilderFinish(dockspaceId);
    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, -statusH), dockFlags);
    drawBottomStatusBar(state, statusH);
    ImGui::PopStyleVar();

    ImGui::End();

    drawTemplateSidebar(state);
    drawBlockCanvasWindow(state);
    drawCodePaneWindow(state);

    if (!anyModalOpen)
        drawInteractiveTutorial(state);

    auto buildVirtualStrings = [&]() -> VirtualInputStrings {
         VirtualInputStrings vs;
         vs.chooseOption = tr(state, "vk.choose_option", vs.chooseOption);
         vs.custom       = tr(state, "vk.custom", vs.custom);
         vs.colorPicker  = tr(state, "vk.color_picker", vs.colorPicker);
         vs.applyColor   = tr(state, "vk.apply_color", vs.applyColor);
         vs.back         = tr(state, "vk.back", vs.back);
         vs.filter       = tr(state, "vk.filter", vs.filter);
         vs.number       = tr(state, "vk.number", vs.number);
         vs.keyboard     = tr(state, "vk.keyboard", vs.keyboard);
         vs.numPad       = tr(state, "vk.num_pad", vs.numPad);
         vs.options      = tr(state, "vk.options", vs.options);
         vs.noMatch      = tr(state, "vk.no_match", vs.noMatch);
         vs.vars         = tr(state, "vk.vars", vs.vars);
         vs.funcs        = tr(state, "vk.funcs", vs.funcs);
         vs.types        = tr(state, "vk.types", vs.types);
         vs.lists        = tr(state, "vk.lists", vs.lists);
         vs.structs      = tr(state, "vk.structs", vs.structs);
         vs.colors       = tr(state, "vk.colors", vs.colors);
         vs.shift        = tr(state, "vk.shift", vs.shift);
         vs.caps         = tr(state, "vk.caps", vs.caps);
         vs.shiftTip     = tr(state, "vk.shift_tip", vs.shiftTip);
         vs.clear        = tr(state, "vk.clear", vs.clear);
         vs.space        = tr(state, "vk.space", vs.space);
         vs.ok           = tr(state, "vk.ok", vs.ok);
         vs.foldVars     = tr(state, "vk.fold_vars", vs.foldVars);
         return vs;
     };
     VirtualInputStrings vStr = buildVirtualStrings();

    if (state.activeTextTarget == ActiveTextTarget::BlockPill)
    {
        Block* editBlock = findBlock(state, state.editingBlockId);
        std::vector<ArgSlot>* editSlots = editBlock
            ? getEditableSlotVector(state, editBlock->id, state.editingBranchIndex)
            : nullptr;

        if (editBlock && editSlots && state.editingArgumentIndex >= 0 && state.editingArgumentIndex < int(editSlots->size()))
        {
            const FieldSpec* fieldSpec = (state.editingBranchIndex < 0)
                ? getBlockFieldSpec(state, *editBlock, state.editingArgumentIndex)
                : nullptr;
            FieldSpec fallbackField{ FieldKind::Text, "Value" };
            const FieldSpec& activeField = fieldSpec ? *fieldSpec : fallbackField;

            FieldSpec translatedField = activeField;

            const ArgSlot& activeSlot = (*editSlots)[state.editingArgumentIndex];
            // Dynamically pick true/false dropdown for bool slots & calculator keypad for number slots!
            if (activeField.acceptsReporter && activeField.kind != FieldKind::Dropdown)
            {
                if (activeSlot.expectedType == ValueType::Bool)
                {
                    translatedField.kind = FieldKind::Dropdown;
                    translatedField.options = {
                        { tr(state, "opt.true",  "true  (true)"),  "true",{}, false },
                        { tr(state, "opt.false", "false (false)"), "false",{}, false }
                    };
                }
                else if (activeSlot.expectedType == ValueType::Number)
                {
                    translatedField.kind = FieldKind::Number;
                }
            }

            if (!translatedField.label.empty())
            {
                std::string fKey = "field." + translatedField.label;
                translatedField.label = tr(state, fKey.c_str(), translatedField.label.c_str());
            }
            for (DropdownOption& opt : translatedField.options)
            {
                std::string presetKey = !translatedField.preset.empty()
                    ? ("opt." + translatedField.preset + "." + opt.value)
                    : "";
                const char* hit = !presetKey.empty() ? tr(state, presetKey.c_str(), nullptr) : nullptr;
                if (hit)
                    opt.label = hit;
                else
                    opt.label = tr(state, ("opt." + opt.value).c_str(), opt.label.c_str());
            }

            std::vector<std::string> quickChips = collectSuggestionsForField(state, activeField);
            std::vector<TypedSuggestionChip> typedChips = collectTypedSuggestionsForField(state, translatedField, &activeSlot);

            bool virtualEdited = false;
            bool keepOpen = drawFloatingFieldPopup(
                state.fieldPopup, translatedField,
                (*editSlots)[state.editingArgumentIndex].literal,
                state.theme.colors,
                state.mouseInputsEnabled, state.maxTextUndoSteps, quickChips, virtualEdited, vStr, typedChips
            );

            if (virtualEdited)
            {
                (*editSlots)[state.editingArgumentIndex].shadowLiteral = (*editSlots)[state.editingArgumentIndex].literal;
                measureBlockParts(state, *editBlock, state.blockFont); 
                layoutAllBlocks(state);
                if (state.editingBranchIndex < 0)
                    editBlock->label = buildBlockCode(getBlockDisplayFormat(state, *editBlock), collectSlotTexts(state, editBlock->slots));
                markBlockAndAncestorsDirty(state, editBlock->id);
                markCodeNeedToUpdate(state);
            }

            bool clickedOutside = (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                && !state.fieldPopup.windowHovered
                && !state.fieldPopup.pillHovered
                && !state.fieldPopup.pillClickedThisFrame;
            if (!keepOpen || clickedOutside)
                stopEditingArgument(state);
        }
        else
        {
            stopEditingArgument(state);
        }
    }
    else if (state.activeTextTarget == ActiveTextTarget::TemplateSearch)
    {
        FieldSpec searchField{ FieldKind::Text, tr(state, "sidebar.search_hint", "Search blocks..."), "", "none" };
        static const std::vector<std::string> noChips;
        bool virtualEdited = false;
        bool keepOpen = drawFloatingFieldPopup(
            state.fieldPopup, searchField, state.templateSearch, state.theme.colors,
            state.mouseInputsEnabled, state.maxTextUndoSteps, noChips, virtualEdited, vStr
        );

        bool clickedOutside = (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            && !state.fieldPopup.windowHovered
            && !state.fieldPopup.pillHovered
            && !state.fieldPopup.pillClickedThisFrame;
        if (!keepOpen || clickedOutside)
            stopEditingArgument(state);
    }
    else if (state.activeTextTarget == ActiveTextTarget::TabRename)
    {
        FieldSpec tabField{ FieldKind::Text, tr(state, "tab.menu_rename", "Rename"), "", "none" };
        static const std::vector<std::string> noChips;
        bool virtualEdited = false;
        bool keepOpen = drawFloatingFieldPopup(
            state.fieldPopup, tabField, state.tabRenameBuffer, state.theme.colors,
            state.mouseInputsEnabled, state.maxTextUndoSteps, noChips, virtualEdited, vStr
        );

        bool clickedOutside = (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            && !state.fieldPopup.windowHovered
            && !state.fieldPopup.pillHovered
            && !state.fieldPopup.pillClickedThisFrame;
        if (!keepOpen || clickedOutside)
        {
            if (state.renamingTabId != -1)
            {
                renameScriptTab(state, state.renamingTabId, state.tabRenameBuffer);
                state.renamingTabId = -1;
            }
            stopEditingArgument(state);
        }
    }

    if (state.tutorial.active && state.activeTextTarget != ActiveTextTarget::None &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
    {
        if (ImGuiWindow* fpWin = ImGui::FindWindowByName("##CuteFieldPopup"); fpWin && fpWin->WasActive)
            ImGui::BringWindowToDisplayFront(fpWin);
    }

    drawFirstLaunchModal(state);
    drawWelcomeModal(state);
    drawUnsavedChangesModal(state);
    drawSettingsModal(state);
    drawSetupPlaqueModal(state);
    drawStatusDetailsModal(state);
    drawPackUpdateModal(state); 
    drawMissingPackModal(state);
}

void cleanupEditor(EditorState& state)
{
    saveAppSettings(state);

    state.canvasRenderer.shutdown();

    if (state.runningGameProcess)
    {
        SDL_DestroyProcess(state.runningGameProcess);
        state.runningGameProcess = nullptr;
    }

    if (state.themeDialogMutex)
    {
        SDL_DestroyMutex(state.themeDialogMutex);
        state.themeDialogMutex = nullptr;
    }

    if (state.projectDialogMutex)
    {
        SDL_DestroyMutex(state.projectDialogMutex);
        state.projectDialogMutex = nullptr;
    }

    cancelToolchainDownload(state.setupDownload);
    if (state.setupDownload.mutex)
    {
        SDL_DestroyMutex(state.setupDownload.mutex);
        state.setupDownload.mutex = nullptr;
    }
}

#pragma endregion