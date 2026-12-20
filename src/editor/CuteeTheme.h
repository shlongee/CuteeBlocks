// CuteeTheme.h : Customizable theme palette (Twilight Dark, Cutee Light, Custom) + ImGui & Code Editor styling
#pragma once

#include "CuteeUtils.h"
#include <imgui.h>
#include <string>
#include <vector>

struct EditorState;

#pragma region Theme Types

enum class ThemePreset
{
    TwilightDark,
    CuteeLight,
    Custom
};

// Every customizable UI, canvas, popup, and C++ syntax color in CuteeBlocks!
struct CuteeColors
{
    // --- Windows & Text ---
    ImVec4 windowBg{};
    ImVec4 popupBg{};
    ImVec4 modalDimBg{};
    ImVec4 panelHeaderBg{};
    ImVec4 panelHeaderFocusedBg{};
    ImVec4 panelHeaderText{};
    ImVec4 border{};
    ImVec4 accent{};
    ImVec4 textPrimary{};
    ImVec4 textDisabled{};

    // --- Buttons & Controls ---
    ImVec4 frameBg{};
    ImVec4 frameHovered{};
    ImVec4 frameActive{};
    ImVec4 buttonBg{};
    ImVec4 buttonHovered{};
    ImVec4 buttonActive{};
    ImVec4 iconDisabled{};
    ImVec4 tabBg{};
    ImVec4 tabHovered{};
    ImVec4 tabSelected{};
    ImVec4 toggleActiveBg{};
    ImVec4 toggleActiveHovered{};
    ImVec4 runButton{};
    ImVec4 runButtonHovered{};
    ImVec4 runButtonActive{};
    ImVec4 okButton{};
    ImVec4 okButtonHovered{};
    ImVec4 dangerButton{};
    ImVec4 dangerButtonHovered{};

    // --- Canvas & Blocks ---
    ImVec4 canvasBg{};
    ImVec4 canvasDotGrid{};
    ImVec4 marqueeFill{};
    ImVec4 marqueeBorder{};
    ImVec4 blockHoverOutline{};
    ImVec4 blockSelectOutline{};
    ImVec4 snapBar{};
    ImVec4 blockText{};
    ImVec4 pillBg{};
    ImVec4 pillEditingBg{};
    ImVec4 pillText{};
    ImVec4 pillSelectionBg{};
    ImVec4 pillCaret{};

    // --- Virtual Inputs & Popups ---
    ImVec4 fieldPopupBg{};
    ImVec4 fieldPopupBorder{};
    ImVec4 readoutBg{};
    ImVec4 readoutText{};
    ImVec4 calcReadoutText{};
    ImVec4 shiftActiveBg{};
    ImVec4 shiftActiveHovered{};
    ImVec4 capsBg{};
    ImVec4 capsHovered{};
    ImVec4 capsText{};
    ImVec4 varChipBg{};
    ImVec4 varChipText{};

    // --- Code Editor (C++) ---
    ImVec4 codeBg{};
    ImVec4 codeText{};
    ImVec4 codeKeyword{};
    ImVec4 codeNumber{};
    ImVec4 codeString{};
    ImVec4 codePunctuation{};
    ImVec4 codePreprocessor{};
    ImVec4 codeIdentifier{};
    ImVec4 codeComment{};
    ImVec4 codeCursor{};
    ImVec4 codeSelection{};
    ImVec4 codeLineNumber{};
    ImVec4 codeCurrentLineNumber{};
    ImVec4 codeCurrentLineBg{};

    // --- Status & Notifications ---
    ImVec4 statusText{};
    ImVec4 statusSuccess{};
    ImVec4 statusWarning{};
    ImVec4 statusError{};
};

struct CuteeThemeState
{
    ThemePreset preset = ThemePreset::TwilightDark;
    CuteeColors colors{};
};

// Points directly to one color field so Settings UI and JSON save/load can loop over all colors cleanly
struct ThemeColorSlot
{
    const char* key;
    const char* category;
    const char* label;
    ImVec4* value;
};

#pragma endregion

#pragma region Theme Functions

CuteeColors makeTwilightDarkColors();
CuteeColors makeCuteeLightColors();

// Apply `state.theme.colors` to ImGui style and C++ syntax editor live (initializes sizes if `dpiScale > 0`)
void applyCuteeTheme(EditorState& state, float dpiScale = 0.0f);

// Apply syntax highlighting colors to ImGuiColorTextEdit
void applyCodeEditorPalette(EditorState& state);

// Configure Code Editor language + palette on startup
void initCodeEditor(EditorState& state);

// List all color fields with JSON keys and friendly UI names
std::vector<ThemeColorSlot> getThemeColorSlots(CuteeColors& colors);

// Draws bold text cleanly without needing a separate bold .ttf font file :3
void drawBoldText(ImDrawList* drawList, ImFont* font, float fontSize, ImVec2 pos, ImU32 color, const std::string& text);

#pragma endregion