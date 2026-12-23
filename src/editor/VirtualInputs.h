// VirtualInputs.h : Unified pill text editing, Undo/Redo history, floating Calculator, QWERTY Keyboard, and Dropdown Picker
// link:HOW_IT_WORKS.md:Mouse-Only%20Inputs%20and%20Popups
#pragma once

#include "Packs.h"
#include <imgui.h>
#include <string>
#include <vector>

#pragma region State

struct CuteeColors;

// One text undo/redo snapshot for the currently edited argument pill
struct PillTextUndoEntry
{
	std::string text;
	int cursorPos = 0;
	int selAnchor = 0;
};

// Styling options for drawing the interactive text readout (used on both the canvas pill and inside floating popups)
struct ReadoutStyle
{
	ImFont* font = nullptr;
	float fontSize = 0.0f;       // 0.0 = use current ImGui font size
	float padX = 8.0f;
	float rounding = 4.0f;
	ImU32 bgColor = 0;
	ImU32 borderColor = 0;
	ImU32 activeBorderColor = 0;
	ImU32 textColor = 0;
	ImU32 selectionColor = 0;
	ImU32 caretColor = 0;
	ImU32 placeholderColor = 0;
	const char* emptyPlaceholder = "";
	bool boldText = false;
	bool centerWhenFits = false; // Centers text inside canvas pills when there's extra room
	bool showCaret = true;
};

struct TypedSuggestionChip
{
	std::string name;
	std::string badge;       // e.g. "i", "f", "d", "b", "s", "c", "{}", "[]", "fn", "R"
	ImU32 badgeColor = 0;
};

// Holds shared caret, selection, undo history, and keyboard/dropdown state for the active pill
struct FieldPopupState
{
	bool justOpened = false;
	bool forceKeyboard = false;
	bool keyboardShift = false; // One-shot shift (resets after typing 1 character)
	bool capsLock = false; // Double-click Shift to lock uppercase until clicked again
	bool keyboardSymbols = false;
	bool windowHovered = false; // Prevents closing the active pill when clicking floating keys
	bool pillHovered = false; // Prevents closing when clicking/dragging inside the canvas pill itself
	bool pillClickedThisFrame = false; // Keeps popup open on the exact click that opened it
	bool draggingSelection = false;
	bool varsExpanded = false; // Single-line foldable chips row inside Virtual Inputs

	int cursorPos = -1; // Byte offset of caret inside active text (-1 = initialize to end)
	int selAnchor = -1; // Selection start byte offset (== cursorPos when nothing is selected)
	int filterTokenStart = -1; // Start byte index of token being typed for autocomplete (-1 = inactive)
	float readoutScrollX = 0.0f;
	float pillScrollX = 0.0f; // Separate scroll offset for the canvas pill so different box widths don't fight
	double lastEditTime = 0.0;  // Keeps the blinking caret solid immediately after typing or moving

	ImVec2 anchorMin{};
	ImVec2 anchorMax{};
	ImVec2 popupMin{}; // Live screen bounds of the floating popup window
	ImVec2 popupMax{};
	std::string searchFilter;

	std::vector<PillTextUndoEntry> undoStack;
	std::vector<PillTextUndoEntry> redoStack;
};

#pragma endregion

#pragma region Public Functions

// Ensures SDL3 delivers keyboard text input events while a text pill is open
void ensurePillTextInputActive();
void stopPillTextInputIfIdle();

// Draws an interactive click/drag-selectable text box sharing `popup.cursorPos` and `popup.selAnchor`
void drawInteractiveReadout(
	FieldPopupState& popup,
	const char* id,
	ImVec2 boxSize,
	std::string& value,
	float& scrollX,
	const ReadoutStyle& style,
	bool& outHovered,
	bool& outActive,
	bool allowClickActivate = true
);

// Processes real keyboard typing, arrow keys, selection, clipboard, Undo/Redo, Enter/Escape, and Tab for the active pill
void handleActivePillKeyboardInput(
	FieldPopupState& popup,
	std::string& value,
	int maxUndoSteps,
	bool& outEdited,
	bool& outCloseRequested,
	int& outTabDirection
);

struct VirtualInputStrings
{
	const char* chooseOption = "Choose Option";
	const char* custom = "Custom";
	const char* colorPicker = "Custom Color Picker...";
	const char* applyColor = "Apply Color";
	const char* back = "Back";
	const char* filter = "Filter...";
	const char* number = "Number";
	const char* keyboard = "Keyboard";
	const char* numPad = "123 Pad";
	const char* options = "Options";
	const char* noMatch = "(no match)";
	const char* vars = "Vars:";
	const char* funcs = "Funcs:";
	const char* types = "Types:";
	const char* lists = "Lists:";
	const char* structs = "Structs:";
	const char* colors = "Colors:";
	const char* shift = "Shift";
	const char* caps = "CAPS";
	const char* shiftTip = "Click: Shift | Double-click: CAPS LOCK";
	const char* clear = "Clear";
	const char* space = "Space";
	const char* ok = "OK";
	const char* foldVars = "Less";
};

// Draws the floating Calculator Keypad, QWERTY Keyboard, or Dropdown Picker right under the clicked pill
// Returns false when the popup wants to close (e.g. user clicked OK, picked a dropdown item, or hit Escape)
bool drawFloatingFieldPopup(
	FieldPopupState& popup,
	const FieldSpec& field,
	std::string& value,
	const CuteeColors& colors,
	bool mouseInputsEnabled,
	int maxUndoSteps,
	const std::vector<std::string>& declaredVars,
	bool& outValueEdited,
	const VirtualInputStrings& strings = VirtualInputStrings{},
	const std::vector<TypedSuggestionChip>& typedChips = {}
);

#pragma endregion