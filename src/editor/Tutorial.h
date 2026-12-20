// Tutorial.h : Manual 17-step interactive "Build Your First Game" spotlight tour for CuteeBlocks!
#pragma once

#include <imgui.h>

struct EditorState;

#pragma region Tutorial State

struct TutorialState
{
	bool active = false;
	int step = 0;

	// Screen rects captured every frame for spotlight highlighting (x0, y0, x1, y1)
	ImVec4 settingsButtonRect{};
	ImVec4 runButtonRect{};
	ImVec4 scriptTabBarRect{};
	ImVec4 canvasRect{};
	ImVec4 codePaneRect{};
};

#pragma endregion

#pragma region Public Functions

// Resets the canvas to a fresh "On launch" project and starts Step 1/17 of the guided tour
void startInteractiveTutorial(EditorState& state);

// Stops the tutorial cleanly without erasing any blocks you built
void stopInteractiveTutorial(EditorState& state, bool markCompleted);

// Draws the clickable spotlight layer and undimmed floating instruction card above all IDE panes
void drawInteractiveTutorial(EditorState& state);

#pragma endregion