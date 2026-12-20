// Tutorial.cpp : Manual 19-step interactive tutorial guiding new users through building a WASD Raylib game

#include "Tutorial.h"
#include "Editor.h"
#include "ProjectIO.h"
#include "Settings.h"
#include <algorithm>
#include <imgui_internal.h> // Needed for ImGui::BringWindowToDisplayFront so tutorial card stays above the spotlight layer

#pragma region Spotlight Helper

static ImVec4 unionRect(const ImVec4& a, const ImVec4& b)
{
	return ImVec4(
		std::min(a.x, b.x),
		std::min(a.y, b.y),
		std::max(a.z, b.z),
		std::max(a.w, b.w)
	);
}

// Dims everything OUTSIDE `hole` using 4 rectangles so clicks and drags pass straight through the lit area
static void drawClickableSpotlight(ImDrawList* dl, const ImVec2& dispPos, const ImVec2& dispSize,
	const ImVec4& hole, ImU32 dimCol, ImU32 accentCol, bool hasHole)
{
	if (!hasHole || hole.z <= hole.x || hole.w <= hole.y)
	{
		dl->AddRectFilled(dispPos, ImVec2(dispPos.x + dispSize.x, dispPos.y + dispSize.y), dimCol);
		return;
	}

	float x0 = dispPos.x;
	float y0 = dispPos.y;
	float x1 = dispPos.x + dispSize.x;
	float y1 = dispPos.y + dispSize.y;

	float hx0 = std::clamp(hole.x, x0, x1);
	float hy0 = std::clamp(hole.y, y0, y1);
	float hx1 = std::clamp(hole.z, x0, x1);
	float hy1 = std::clamp(hole.w, y0, y1);

	if (hy0 > y0) dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, hy0), dimCol); // Top strip
	if (hy1 < y1) dl->AddRectFilled(ImVec2(x0, hy1), ImVec2(x1, y1), dimCol); // Bottom strip
	if (hx0 > x0) dl->AddRectFilled(ImVec2(x0, hy0), ImVec2(hx0, hy1), dimCol); // Left strip
	if (hx1 < x1) dl->AddRectFilled(ImVec2(hx1, hy0), ImVec2(x1, hy1), dimCol); // Right strip

	dl->AddRect(ImVec2(hx0, hy0), ImVec2(hx1, hy1), accentCol, 4.0f, 0, 2.5f);
}

#pragma endregion

#pragma region Public Lifecycle & Rendering

void startInteractiveTutorial(EditorState& state)
{
	createNewBlankProject(state);
	state.tutorial.active = true;
	state.tutorial.step = 0;
}

void stopInteractiveTutorial(EditorState& state, bool markCompleted)
{
	state.tutorial.active = false;
	if (markCompleted && !state.tutorialCompleted)
	{
		state.tutorialCompleted = true;
		saveAppSettings(state);
	}
}

void drawInteractiveTutorial(EditorState& state)
{
	if (!state.tutorial.active)
		return;

	constexpr int TOTAL_STEPS = 19;
	int step = std::clamp(state.tutorial.step, 0, TOTAL_STEPS - 1);

	enum class CardCorner { Center, BottomRight, BottomLeft };
	CardCorner corner = CardCorner::BottomRight;
	bool hasHole = true;
	ImVec4 hole{};

	const char* title = "";
	const char* body  = "";

	ImVec4 templatesAndCanvas = unionRect(state.templatePaneRect, state.tutorial.canvasRect);
	ImVec4 canvasWithTabs     = unionRect(state.tutorial.scriptTabBarRect, state.tutorial.canvasRect);

	switch (step)
	{
	case 0:
		hasHole = false;
		corner  = CardCorner::Center;
		title = "Welcome to CuteeBlocks! (1/19)";
		body  = "CuteeBlocks! lets you build real native C++20 games and apps by snapping visual blocks together—just like Scratch, but compiling straight to a fast standalone Game.exe!\n\n"
				"Click 'Next ->' whenever you're ready to move through each step.";
		break;

	case 1:
		hole   = state.templatePaneRect;
		corner = CardCorner::BottomRight;
		title = "Pane 1: Block Templates (2/19)";
		body  = "This left panel holds all your building blocks, organized into Packs (C++ Core, Easy Raylib, Scratch, Raylib).\n\n"
				"You can filter by pack, search by name, hover any block for a description, or drag/double-click blocks onto the Canvas!";
		break;

	case 2:
		hole   = canvasWithTabs;
		corner = CardCorner::BottomRight;
		title = "Pane 2: Canvas & Script Tabs (3/19)";
		body  = "This center workspace is where you snap blocks together into programs!\n\n"
				"Use Script Tabs along the top to split big projects into tidy pages (like Main, Player, Enemies), zoom with the scroll wheel, and pan with Middle-Mouse or Space+Drag.";
		break;

	case 3:
		hole   = state.tutorial.codePaneRect;
		corner = CardCorner::BottomLeft;
		title = "Pane 3: Generated C++ (4/19)";
		body  = "On the right is real, live C++ code matching your blocks 1:1 with Your Project/main.cpp!\n\n"
				"Whenever you snap or edit a block, the C++ updates instantly—and clicking any line here jumps the Canvas straight to that block!";
		break;

	case 4:
		hole   = state.tutorial.settingsButtonRect;
		corner = CardCorner::BottomLeft;
		title = "Settings & Customization (5/19)";
		body  = "Up here is the Settings gear! Inside you can:\n"
				"• Switch between Twilight Dark, Cutee Light, or customize & share your own theme colors\n"
				"• Toggle Mouse Keys (on-screen keypad/keyboard) and Canvas Dot Grid\n"
				"• Adjust Undo limits, sidebar scale, and code font size.";
		break;

	case 5:
		hole   = state.tutorial.runButtonRect;
		corner = CardCorner::BottomLeft;
		title = "The Run Button (6/19)";
		body  = "And right here is the Run button (shortcut: Ctrl+R)!\n\n"
				"...Of course, to run something, we should probably build something first! :3";
		break;

	case 6:
		hole   = state.tutorial.canvasRect;
		corner = CardCorner::BottomRight;
		title = "How Blocks Work: On Launch (7/19)";
		body  = "See the green 'On launch' block on your Canvas? That represents C++'s int main() entry point.\n\n"
				"Blocks snapped underneath it run top-to-bottom, while C-shaped Container blocks wrap inner code inside { ... } braces.";
		break;

	case 7:
		hole   = templatesAndCanvas;
		corner = CardCorner::BottomRight;
		title = "Libraries & Create Window (8/19)";
		body  = "Instead of writing OS window & graphics code from scratch, we use a library called Raylib.\n\n"
				"1. Click the 'Easy Raylib' tab on the left.\n"
				"2. Drag 'Create Window (800, 450, \"My Game :3\", RAYWHITE)' onto Canvas and snap it under 'On launch'.\n\n"
				"(Those 4 pills set width, height, title, and background color—leave them as-is for now and press Run!)";
		break;

	case 8:
		hole   = state.tutorial.runButtonRect;
		corner = CardCorner::BottomLeft;
		title = "Compiler & Auto-Setup (9/19)";
		body  = "If a 'Missing tools' popup appears when you click Run, hit Download!\n\n"
				"A Compiler (g++) translates our C++ code into a real Windows Game.exe. Right now CuteeBlocks! fetches w64devkit + Raylib for Windows—and in the future, other compilers can target Web, Android, or macOS builds!";
		break;

	case 9:
		hole   = templatesAndCanvas;
		corner = CardCorner::BottomRight;
		title = "Draw Your First Shape! (10/19)";
		body  = "Woohoo, your first window launched! :D\n"
				"It looks clean... but completely blank. Let's draw a character!\n\n"
				"1. Open 'Raylib -> Shapes' on the left.\n"
				"2. Drag 'DrawCircle(400, 225, 40, MAGENTA);' INSIDE 'Create Window'.\n"
				"   (Arguments are Center X, Center Y, Radius, Color.)\n"
				"3. Press Run to see your circle!";
		break;

	case 10:
		hole   = state.tutorial.canvasRect;
		corner = CardCorner::BottomRight;
		title = "Edit Pills & Colors (11/19)";
		body  = "Try customizing your circle!\n"
				"• Click '400' or '225' to open the Calculator Keypad (click 'abc' for the keyboard; double-click Shift for CAPS).\n"
				"• Click 'MAGENTA' to pick another preset color or try Custom Color Picker.\n\n"
				"Press Run again to see your updated circle!";
		break;

	case 11:
		hole   = templatesAndCanvas;
		corner = CardCorner::BottomRight;
		title = "Store Position in a Variable (12/19)";
		body  = "To move the circle, we first store its X position in a Variable block:\n\n"
				"1. From 'C++ Core -> Variables', drag 'float x = 400;' and snap it ABOVE 'Create Window' (right under 'On launch'—so it doesn't reset every frame!).\n"
				"2. Set its value to something like 100.\n"
				"3. Click DrawCircle's first pill, pick 'x' from Vars:, and press Run!";
		break;

	case 12:
		hole   = templatesAndCanvas;
		corner = CardCorner::BottomRight;
		title = "Lock Frame Rate: SetTargetFPS (13/19)";
		body  = "Right now your game loop runs as fast as your CPU allows—which would make movement way too fast!\n\n"
				"From 'Raylib -> Window', drag 'SetTargetFPS(60);' and snap it ABOVE 'Create Window' (next to float x) so the loop runs cleanly 60 times per second.";
		break;

	case 13:
		hole   = templatesAndCanvas;
		corner = CardCorner::BottomRight;
		title = "Make It Move! (14/19)";
		body  = "Now let's change x every frame:\n\n"
				"1. From 'C++ Core -> Variables', drag 'x += 5;' inside 'Create Window' (under DrawCircle).\n"
				"2. Change 5 to 1 (or keep 5) and press Run!\n\n"
				"Watch your circle glide across the window!";
		break;

	case 14:
		hole   = templatesAndCanvas;
		corner = CardCorner::BottomRight;
		title = "Control Movement With Keys (15/19)";
		body  = "Moving on its own is cool, so let's control it with a key!\n\n"
				"1. From 'Raylib -> Input', drag 'if (IsKeyDown(KEY_SPACE))' inside 'Create Window'.\n"
				"2. Keep KEY_SPACE (or pick KEY_D from the dropdown).\n"
				"3. Drag your 'x += 1;' block INSIDE the 'if' mouth, then press Run and hold the key!";
		break;

	case 15:
		hole   = canvasWithTabs;
		corner = CardCorner::BottomRight;
		title = "Organize With Script Tabs (16/19)";
		body  = "Adding 4 keys plus game logic on Main gets messy fast! Let's put player input in its own tab:\n\n"
				"1. Click '+' above Canvas to create a 2nd Script Tab (double-click it to name it 'Player').\n"
				"2. Switch back to 'Main', double-click-drag just the 'if (IsKeyDown(...))' block (with x += inside) to separate it from Create Window.\n"
				"3. Drag it up and hold over '[Player]' for 0.2s to carry it across tabs!";
		break;

	case 16:
		hole   = unionRect(state.templatePaneRect, canvasWithTabs);
		corner = CardCorner::BottomRight;
		title = "Reusable Functions (17/19)";
		body  = "On your 'Player' tab:\n"
				"1. From 'C++ Core -> Functions', drag 'void UpdatePlayer()' onto Canvas, set its second pill to 'float& x' (& lets it update Main's real x!).\n"
				"2. Snap your 'if (IsKeyDown(...))' block inside UpdatePlayer.\n"
				"3. Back on 'Main', drag 'Call UpdatePlayer()' inside Create Window and set the argument pill to 'x'.\n\n"
				"Press Run! Look at Generated C++—UpdatePlayer appears cleanly above main().";
		break;

	case 17:
		hole   = templatesAndCanvas;
		corner = CardCorner::BottomRight;
		title = "Full WASD Movement! (18/19)";
		body  = "Let's turn that into full 4-way WASD movement:\n\n"
				"1. On 'Main', add 'float y = 225;' under 'float x', put 'y' in DrawCircle's 2nd pill, and change UpdatePlayer's call argument to 'x, y'.\n"
				"2. On 'Player', change UpdatePlayer's parameter pill to 'float& x, float& y'.\n"
				"3. Right-click your 'if' block -> Duplicate Stack (or Ctrl+Shift+D) 3 times to make KEY_W (y += -4), KEY_A (x += -4), KEY_S (y += 4), and KEY_D (x += 4)!\n\n"
				"Press Run and drive your character around with WASD!";
		break;

	case 18:
		hasHole = false;
		corner  = CardCorner::Center;
		title = "You Built Your First Game! :D (19/19)";
		body  = "Congratulations!! You just built a real compiled C++ Raylib game with custom functions, multi-tab scripts, and WASD controls!\n\n"
				"Extra tips:\n"
				"• Left-drag blank canvas to box-select (Shift adds)\n"
				"• Right-click blocks or tabs for quick tools\n"
				"• Save your project anytime with File -> Save (Ctrl+S)\n\n"
				"You can replay this tour anytime in Settings—and more advanced tutorials (Structs, Enums, Lists) will live there too!";
		break;
	}

	const CuteeColors& tc = state.theme.colors;
	const ImGuiViewport* vp = ImGui::GetMainViewport();
	float s = ImGui::GetStyle().FontScaleDpi;
	bool popupMenuOpen = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);

	// 1. Dedicated click-through overlay window sitting strictly above IDE panes (never dims the tutorial card below!)
	ImGui::SetNextWindowPos(vp->WorkPos, ImGuiCond_Always);
	ImGui::SetNextWindowSize(vp->WorkSize, ImGuiCond_Always);
	ImGui::SetNextWindowViewport(vp->ID);

	ImGuiWindowFlags spotlightFlags =
		ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
		ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
		ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
		ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus |
		ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

	if (ImGui::Begin("##TutorialSpotlightLayer", nullptr, spotlightFlags))
	{
		if (!popupMenuOpen)
			ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

		ImU32 dimCol = vec4ToU32(withAlpha(tc.modalDimBg, std::max(0.50f, tc.modalDimBg.w)));
		drawClickableSpotlight(ImGui::GetWindowDrawList(), vp->WorkPos, vp->WorkSize, hole, dimCol, vec4ToU32(tc.accent), hasHole);
	}
	ImGui::End();

	// 2. Undimmed floating instruction card brought cleanly in front of the spotlight layer
	static int lastPositionedStep = -1;
	float cardW = 430.0f * s;
	if (lastPositionedStep != step || corner == CardCorner::Center)
	{
		lastPositionedStep = step;
		float marginX = 18.0f * s;
		float marginY = 46.0f * s;
		ImVec2 pos;
		ImVec2 pivot;

		if (corner == CardCorner::Center)
		{
			pos = vp->GetCenter();
			pivot = ImVec2(0.5f, 0.5f);
		}
		else if (corner == CardCorner::BottomRight)
		{
			pos = ImVec2(vp->WorkPos.x + vp->WorkSize.x - marginX, vp->WorkPos.y + vp->WorkSize.y - marginY);
			pivot = ImVec2(1.0f, 1.0f);
		}
		else
		{
			pos = ImVec2(vp->WorkPos.x + marginX, vp->WorkPos.y + vp->WorkSize.y - marginY);
			pivot = ImVec2(0.0f, 1.0f);
		}
		ImGui::SetNextWindowPos(pos, corner == CardCorner::Center ? ImGuiCond_Always : ImGuiCond_Always, pivot);
	}
	ImGui::SetNextWindowSize(ImVec2(cardW, 0.0f));

	ImGui::PushStyleColor(ImGuiCol_WindowBg, tc.popupBg);
	ImGui::PushStyleColor(ImGuiCol_Border, tc.accent);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * s, 14.0f * s));
	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * s, 8.0f * s));

	ImGuiWindowFlags cardFlags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse |
		ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

	if (ImGui::Begin("##CuteeTutorialCard", nullptr, cardFlags))
	{
		if (!popupMenuOpen)
			ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

		ImGui::TextColored(tc.accent, "%s", title);
		ImGui::Separator();
		ImGui::TextWrapped("%s", body);
		ImGui::Separator();

		if (step > 0)
		{
			if (ImGui::Button("<- Back"))
				state.tutorial.step = step - 1;
			ImGui::SameLine();
		}

		if (ImGui::Button("Skip Tour"))
			stopInteractiveTutorial(state, true);

		const char* nextLbl = (step == TOTAL_STEPS - 1) ? "Finish! :D" : "Next ->";
		float nextW = ImGui::CalcTextSize(nextLbl).x + 22.0f * s;
		ImGui::SameLine(ImGui::GetWindowWidth() - nextW - 16.0f * s);

		ImGui::PushStyleColor(ImGuiCol_Button, tc.okButton);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, tc.okButtonHovered);
		if (ImGui::Button(nextLbl, ImVec2(nextW, 0.0f)))
		{
			if (step == TOTAL_STEPS - 1)
				stopInteractiveTutorial(state, true);
			else
				state.tutorial.step = step + 1;
		}
		ImGui::PopStyleColor(2);
	}
	ImGui::End();

	ImGui::PopStyleVar(4);
	ImGui::PopStyleColor(2);
}

#pragma endregion