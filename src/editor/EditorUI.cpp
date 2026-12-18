// EditorUI.cpp : Top toolbar, Block Templates sidebar, Generated C++ window, Status bar, and Download modal

#include "EditorUI.h"
#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CuteeTheme.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui_internal.h> // For DockBuilderSplitNode initial 3-column IDE layout
#include <imgui_stdlib.h>   // For ImGui::InputTextWithHint with std::string
#include <vector>

#pragma region Shared Panel Helpers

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

#pragma endregion

#pragma region Top Toolbar & Status Bar

static void drawTopToolbar(EditorState& state)
{
    ImGuiStyle& style = ImGui::GetStyle();
    float s = style.FontScaleDpi;
    float toolbarH = getToolbarHeight();

    ImGui::PushStyleColor(ImGuiCol_ChildBg, hexVec4(0x000040));
    ImGui::BeginChild("##TopToolbar", ImVec2(0.0f, toolbarH), false, ImGuiWindowFlags_NoScrollbar);
    ImGui::SetCursorPos(ImVec2(12.0f * s, 7.0f * s));

    float padX = style.FramePadding.x * 2.0f;
    float btnH = ImGui::GetFrameHeight();
    float histBtnW = std::max(ImGui::CalcTextSize("Undo").x, ImGui::CalcTextSize("Redo").x) + padX;

    // App badge
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(hexVec4(0xFF00FF), "CuteeBlocks!");

    // Top-left Undo / Redo buttons (placed before dynamic block counts so they never shift horizontally)
    ImGui::SameLine(0.0f, 12.0f * s);
    bool canUndo = (state.draggedId == -1) && canUndoBlockHistory(state);
    ImGui::BeginDisabled(!canUndo);
    if (ImGui::Button("Undo", ImVec2(histBtnW, btnH)))
        undoBlockHistory(state);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Undo (Ctrl+Z)");

    ImGui::SameLine(0.0f, 6.0f * s);
    bool canRedo = (state.draggedId == -1) && canRedoBlockHistory(state);
    ImGui::BeginDisabled(!canRedo);
    if (ImGui::Button("Redo", ImVec2(histBtnW, btnH)))
        redoBlockHistory(state);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Redo (Ctrl+Shift+Z / Ctrl+Y)");

    ImGui::SameLine(0.0f, 10.0f * s);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("| %zu packs | %zu blocks", state.packs.size(), state.blocks.size());

    // Auto-size right-side toolbar buttons from fixed max text widths so nothing jitters
    float zoomW = ImGui::CalcTextSize("250%").x;
    float resetViewW = ImGui::CalcTextSize("Reset View").x + padX;
    float resetLayoutW = ImGui::CalcTextSize("Reset Layout").x + padX;
    const char* mouseKeysLbl = state.mouseInputsEnabled ? "Mouse Keys: ON" : "Mouse Keys: OFF";
    float mouseKeysW = ImGui::CalcTextSize("Mouse Keys: OFF").x + padX;
    float runBtnW = btnH;
    float groupGap = 18.0f * s;
    float resetGap = 14.0f * s; // Subtle extra breathing room between Reset View and Reset Layout
    float rightTotalW = mouseKeysW + groupGap + zoomW + groupGap + resetViewW + resetGap + resetLayoutW + groupGap + runBtnW + 14.0f * s;

    float rightStart = ImGui::GetWindowWidth() - rightTotalW;
    if (rightStart > ImGui::GetCursorPosX() + 12.0f * s)
        ImGui::SameLine(rightStart);
    else
        ImGui::SameLine(0.0f, groupGap);

    ImGui::PushStyleColor(ImGuiCol_Button, state.mouseInputsEnabled ? hexVec4(0x008080) : hexVec4(0x002060));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, state.mouseInputsEnabled ? hexVec4(0x00B0B0) : hexVec4(0x004080));
    if (ImGui::Button(mouseKeysLbl, ImVec2(mouseKeysW, btnH)))
        state.mouseInputsEnabled = !state.mouseInputsEnabled;
    ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Toggle floating calculator & keyboard for mouse-only editing :3");

    ImGui::SameLine(0.0f, groupGap);

    // Fixed-width centered zoom label so "99%" -> "100%" never shifts neighboring buttons
    ImVec2 zoomPos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(zoomW, btnH));
    char zoomBuf[16];
    std::snprintf(zoomBuf, sizeof(zoomBuf), "%d%%", int(state.zoom * 100.0f + 0.5f));
    ImVec2 curZoomSz = ImGui::CalcTextSize(zoomBuf);
    ImGui::GetWindowDrawList()->AddText(
        ImVec2(zoomPos.x + (zoomW - curZoomSz.x) * 0.5f, zoomPos.y + (btnH - curZoomSz.y) * 0.5f),
        hexU32(0x80A0FF),
        zoomBuf
    );

    ImGui::SameLine(0.0f, groupGap);
    if (ImGui::Button("Reset View", ImVec2(resetViewW, btnH)))
    {
        state.camX = 0.0f;
        state.camY = 0.0f;
        state.zoom = 1.0f;
    }

    ImGui::SameLine(0.0f, resetGap);
    if (ImGui::Button("Reset Layout", ImVec2(resetLayoutW, btnH)))
        state.resetLayoutRequested = true;

    // Rounded Play-triangle button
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

    ImGui::EndChild();
    ImGui::PopStyleColor();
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
        ImGui::TextDisabled("Tip: Right-click for menu | Drag blocks to snap | Double-click-drag to pull 1 block | Space+Drag to pan");
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
}

#pragma endregion

#pragma region Left Sidebar & Code Pane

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

    // Search box + Pack filter tabs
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
    float dpi = ImGui::GetStyle().FontScaleDpi;
    float scale = state.templateScale * dpi;
    float fontSize = 17.0f * scale;
    float padX = 14.0f * scale;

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

        float cardW = std::max(72.0f * scale, textSz.x + padX * 2.0f);
        float cardH = std::max(38.0f * scale, textSz.y + 14.0f * scale);

        ImGui::InvisibleButton("##TemplateCard", ImVec2(cardW, cardH));
        bool hovered = ImGui::IsItemHovered();

        ImU32 fillU32 = IM_COL32(tmplt.color.r, tmplt.color.g, tmplt.color.b, tmplt.color.a);
        ImVec2 cardMax(cardPos.x + cardW, cardPos.y + cardH);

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

        if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            state.pendingTemplateIndex = -1;
            ImVec2 centerScreen(
                state.canvasOrigin.x + state.canvasSize.x * 0.5f,
                state.canvasOrigin.y + state.canvasSize.y * 0.5f
            );
            spawnTemplateInCenter(state, tmplt, screenToWorld(centerScreen, state));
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

static void drawCodePaneWindow(EditorState& state)
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("Generated C++", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    bool codeFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    state.codeEditorFocused = codeFocused;
    drawPaneHeader("Generated C++", codeFocused);

    rebuildCodeCacheIfNeeded(state);

    // Canvas -> Code Editor sync: highlight & scroll to the clicked Block's C++ line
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

    ImGui::PushStyleColor(ImGuiCol_ChildBg, hexVec4(0x000040));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, hexVec4(0x000040));
    state.codeEditor.Render("##GeneratedCppEditor", ImVec2(-1.0f, -1.0f));

    // Code Editor -> Canvas sync: clicking a C++ line highlights its matching Block :3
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

#pragma endregion

#pragma region Missing Tools Modal

static void drawSetupPlaqueModal(EditorState& state)
{
    if (!state.setupDownload.mutex)
        return;

    SDL_LockMutex(state.setupDownload.mutex);
    SetupPlaqueMode mode = state.setupDownload.mode;
    bool needCompiler = state.setupDownload.needCompiler;
    bool needRaylib = state.setupDownload.needRaylib;
    bool folderExists = state.setupDownload.folderExists;
    std::string errorMsg = state.setupDownload.errorMessage;
    std::vector<DownloadItemProgress> items = state.setupDownload.items;
    SDL_UnlockMutex(state.setupDownload.mutex);

    if (mode == SetupPlaqueMode::None)
        return;

    float s = ImGui::GetStyle().FontScaleDpi;
    ImGui::OpenPopup("SetupToolchainModal");
    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(540.0f * s, 0.0f));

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

            ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x008040));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hexVec4(0x00B85C));
            if (ImGui::Button("Download", ImVec2(120.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Enter))
                startToolchainDownload(state.setupDownload);
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(110.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }
        else if (mode == SetupPlaqueMode::Downloading)
        {
            ImGui::TextColored(hexVec4(0x00FFFF), "Download started! :D");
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

            if (ImGui::Button("Cancel", ImVec2(110.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                cancelToolchainDownload(state.setupDownload);
        }
        else if (mode == SetupPlaqueMode::Error)
        {
            ImGui::TextColored(hexVec4(0xFF6070), "Download Failed :c");
            ImGui::Spacing();
            ImGui::TextWrapped("%s", errorMsg.c_str());
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x008040));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hexVec4(0x00B85C));
            if (ImGui::Button("Retry", ImVec2(110.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Enter))
                startToolchainDownload(state.setupDownload);
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::Button("Cancel", ImVec2(110.0f * s, 34.0f * s)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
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

    // Global Block Undo / Redo shortcuts (skipped while typing in search, pill, popup, drag, or C++ editor)
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.WantTextInput && state.editingBlockId == -1 &&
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

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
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

        ImGui::DockBuilderDockWindow("Block Templates", dockLeft);
        ImGui::DockBuilderDockWindow("Canvas", dockCenter);
        ImGui::DockBuilderDockWindow("Generated C++", dockRight);
        ImGui::DockBuilderFinish(dockspaceId);
    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, -statusH), dockFlags);
    drawBottomStatusBar(state, statusH);

    ImGui::End();
    ImGui::PopStyleVar(4);

    // Render the 3 main docked IDE windows
    drawTemplateSidebar(state);
    drawBlockCanvasWindow(state);
    drawCodePaneWindow(state);

    // Render floating calculator / keyboard / dropdown popup on top if a pill is open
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
                state.mouseInputsEnabled, state.maxTextUndoSteps, declaredVars, virtualEdited
            );

            if (virtualEdited)
            {
                editBlock->label = buildBlockCode(editBlock->codeFormat, editBlock->arguments);
                editBlock->partsNeedToUpdate = true;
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