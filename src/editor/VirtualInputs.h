#pragma once

#include "Packs.h"
#include <imgui.h>
#include <string>
#include <vector>

#pragma region State

// Holds UI state for the Floating Calculator Keypad, Cute QWERTY Keyboard & Dropdown Picker :3
struct FieldPopupState
{
	bool justOpened 		  = false;
	bool forceKeyboard 		  = false;
	bool keyboardShift 		  = false;
	bool keyboardSymbols 	  = false;
	bool windowHovered 		  = false; // Prevents closing the active pill when clicking floating keys
	bool pillClickedThisFrame = false; // Keeps popup open on the exact click that opened it!
	bool draggingSelection    = false;
	int cursorPos         = -1;    // Byte offset of caret inside active text (-1 = initialize to end)
	int selAnchor         = -1;    // Selection start byte offset (== cursorPos when nothing is selected)
	float readoutScrollX  = 0.0f;
	ImVec2 anchorMin{};
	ImVec2 anchorMax{};
	std::string searchFilter;
};

#pragma endregion

#pragma region Public Functions

// Draws the floating Calculator Keypad, QWERTY Keyboard, or Dropdown Picker right under the clicked pill
// Returns false when the popup wants to close (e.g. user clicked OK, picked a dropdown item, or hit Escape)
bool drawFloatingFieldPopup(
	FieldPopupState& popup,
	const FieldSpec& field,
	std::string& value,
	bool mouseInputsEnabled,
	const std::vector<std::string>& declaredVars,
	bool& outValueEdited
);

#pragma endregion