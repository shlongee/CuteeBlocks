// Tutorial.h : Self-healing, tab-aware interactive tutorial with gentle spotlight highlights
#pragma once

#include <imgui.h>
#include <string>

struct EditorState;

#pragma region Tutorial State

struct TutorialState
{
    bool active = false;
    int  step = 0;
    int  lastPositionedStep = -1;
    int  runCount = 0;
    int  stepRunBaseline = 0;
    bool milestoneDone[34]{};

    // Live UI rectangles captured each frame for spotlight cutouts (x0, y0, x1, y1)
    ImVec4 modeButtonRect{};
    ImVec4 settingsButtonRect{};
    ImVec4 runButtonRect{};
    ImVec4 searchBarRect{};
    ImVec4 packFilterRect{};
    ImVec4 scriptTabBarRect{};
    ImVec4 canvasRect{};
    ImVec4 codePaneRect{};

    // Exact tab button and sidebar block card tracking
    int         highlightTabId = -1;
    ImVec4      highlightTabRect{};
    std::string highlightTemplateId;
    std::string previousHighlightTemplateId;
    ImVec4      highlightTemplateRect{};
};

#pragma endregion

#pragma region Public Functions

void startInteractiveTutorial(EditorState& state);
void stopInteractiveTutorial(EditorState& state, bool markCompleted);
void drawInteractiveTutorial(EditorState& state);

#pragma endregion