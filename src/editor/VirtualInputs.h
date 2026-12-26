// VirtualInputs.h : Unified pill text editing, Undo/Redo history, Calculator Keypad, EN/RU Keyboard & Dropdown Picker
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
    int         cursorPosition = 0;
    int         selectionAnchor = 0;
};

// Styling options for drawing the interactive text readout (canvas pills and floating popups)
struct ReadoutStyle
{
    ImFont*     font = nullptr;
    float       fontSize = 0.0f;       // 0.0 = use current ImGui font size
    float       paddingX = 8.0f;
    float       rounding = 4.0f;
    ImU32       backgroundColor = 0;
    ImU32       borderColor = 0;
    ImU32       activeBorderColor = 0;
    ImU32       textColor = 0;
    ImU32       selectionColor = 0;
    ImU32       caretColor = 0;
    ImU32       placeholderColor = 0;
    const char* emptyPlaceholder = "";
    bool        boldText = false;
    bool        centerWhenFits = false;
    bool        showCaret = true;
};

struct TypedSuggestionChip
{
    std::string name;
    std::string badge;      // e.g. "i", "f", "d", "b", "s", "c", "{}", "[]", "fn", "R"
    ImU32       badgeColor = 0;
};

// Shared caret, selection, undo history, color-picker, and virtual keyboard/dropdown state
struct FieldPopupState
{
    bool justOpened = false;
    bool forceKeyboard = false;
    bool keyboardShift = false;         // One-shot shift (clears after typing 1 character)
    bool capsLock = false;              // Double-click Shift to lock uppercase
    bool keyboardSymbols = false;
    bool keyboardRussian = false;       // Toggle between EN QWERTY and RU ЙЦУКЕН
    bool layoutInitialized = false;     // Syncs EN/RU default once per opened popup
    bool hasInitialColor = false;       // True when caller pre-resolved a Color variable swatch
    bool placeBesidePanel = false;      // Positions popup beside `avoidRect` so search results stay clear
    bool windowHovered = false;         // Keeps active pill open when clicking floating keys
    bool pillHovered = false;           // Keeps popup open when clicking/dragging the canvas pill
    bool pillClickedThisFrame = false;  // Keeps popup open on the opening click frame
    bool draggingSelection = false;
    bool variablesExpanded = false;     // Foldable single-line suggestion chip row

    int    cursorPosition = -1;         // Byte offset of caret inside active text (-1 = end)
    int    selectionAnchor = -1;        // Selection start byte offset (== cursorPosition when collapsed)
    int    filterTokenStart = -1;       // Start byte offset of token being autocompleted (-1 = inactive)
    float  readoutScrollX = 0.0f;
    float  pillScrollX = 0.0f;          // Separate scroll offset for canvas pill width
    double lastEditTime = 0.0;          // Keeps caret solid immediately after typing/moving

    float pickedRgba[4] = { 1.0f, 0.3f, 0.8f, 1.0f };
    float originalRgba[4] = { 1.0f, 0.3f, 0.8f, 1.0f };

    ImVec2      anchorMin{};
    ImVec2      anchorMax{};
    ImVec4      avoidRect{};            // Optional panel rect to avoid overlapping (x0, y0, x1, y1)
    ImVec2      popupMin{};
    ImVec2      popupMax{};
    std::string searchFilter;

    std::vector<PillTextUndoEntry> undoStack;
    std::vector<PillTextUndoEntry> redoStack;
};

struct VirtualInputStrings
{
    const char* chooseOption = "Choose Option";
    const char* custom = "Custom";
    const char* colorPicker = "Custom Color Picker...";
    const char* applyColor = "Apply Color";
    const char* resetColorTip = "Original color (click to reset)";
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
    bool        defaultRussianLayout = false;
};

#pragma endregion

#pragma region Public Functions

// Ensures SDL3 delivers physical keyboard text input events while a text pill is open
void ensurePillTextInputActive();
void stopPillTextInputIfIdle();

// Draws an interactive click/drag-selectable text box sharing `popup.cursorPosition` and `popup.selectionAnchor`
void drawInteractiveReadout(
    FieldPopupState& popup,
    const char* widgetId,
    ImVec2 boxSize,
    std::string& value,
    float& scrollX,
    const ReadoutStyle& style,
    bool& outHovered,
    bool& outActive,
    bool allowClickActivate = true
);

// Handles physical keyboard typing, arrows, selection, clipboard, Undo/Redo, Enter/Escape, and Tab
void handleActivePillKeyboardInput(
    FieldPopupState& popup,
    std::string& value,
    int maxUndoSteps,
    bool& outEdited,
    bool& outCloseRequested,
    int& outTabDirection
);

// Draws the floating Calculator Keypad, EN/RU Keyboard, or Dropdown Picker right under the clicked pill.
// Returns false when the popup wants to close (OK pressed, dropdown option picked, or Escape pressed).
bool drawFloatingFieldPopup(
    FieldPopupState& popup,
    const FieldSpec& field,
    std::string& value,
    const CuteeColors& colors,
    bool mouseInputsEnabled,
    int maxUndoSteps,
    bool& outValueEdited,
    const VirtualInputStrings& strings = VirtualInputStrings{},
    const std::vector<TypedSuggestionChip>& typedChips = {}
);

#pragma endregion