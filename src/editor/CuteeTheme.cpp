// CuteeTheme.cpp : Built-in presets (Twilight Dark, Cutee Light), live color application, and bold text helper

#include "CuteeTheme.h"
#include "CodeGenerator.h"
#include "Editor.h"

#pragma region Built-in Theme Presets

CuteeColors makeTwilightDarkColors()
{
    CuteeColors c;

    // Windows & Text
    c.windowBg 			   = hexVec4(0x000040);
    c.popupBg 			   = hexVec4(0x000040, 0.98f);
    c.modalDimBg 		   = hexVec4(0x000014, 0.65f);
    c.panelHeaderBg 	   = hexVec4(0x000040);
    c.panelHeaderFocusedBg = hexVec4(0x002060);
    c.panelHeaderText 	   = hexVec4(0xFFFFBF);
    c.border 			   = hexVec4(0x002060);
    c.accent 			   = hexVec4(0x00FFFF);
    c.textPrimary 		   = hexVec4(0xFFFFBF);
    c.textDisabled 		   = hexVec4(0x80A0FF);

    // Buttons & Controls
    c.frameBg 			  = hexVec4(0x002060);
    c.frameHovered 		  = hexVec4(0x004080);
    c.frameActive 		  = hexVec4(0x0060D0);
    c.buttonBg 			  = hexVec4(0x002060);
    c.buttonHovered 	  = hexVec4(0x004080);
    c.buttonActive 		  = hexVec4(0x0080FF);
    c.iconDisabled        = hexVec4(0x525C8E);
    c.tabBg 			  = hexVec4(0x000040);
    c.tabHovered 		  = hexVec4(0x004080);
    c.tabSelected 		  = hexVec4(0x002060);
    c.toggleActiveBg 	  = hexVec4(0x008080);
    c.toggleActiveHovered = hexVec4(0x00B0B0);
    c.runButton 		  = hexVec4(0x00FF80);
    c.runButtonHovered 	  = hexVec4(0x80FFC0);
    c.runButtonActive 	  = hexVec4(0xFFFFBF);
    c.okButton 			  = hexVec4(0x008040);
    c.okButtonHovered 	  = hexVec4(0x00B85C);
    c.dangerButton 		  = hexVec4(0x800040);
    c.dangerButtonHovered = hexVec4(0xB00060);

    // Canvas & Blocks
    c.canvasBg 			 = hexVec4(0x000030);
    c.canvasDotGrid 	 = hexVec4(0x002060, 0.67f);
    c.marqueeFill 		 = hexVec4(0x00FFFF, 0.16f);
    c.marqueeBorder 	 = hexVec4(0x00FFFF, 0.82f);
    c.blockHoverOutline  = hexVec4(0x00FFFF);
    c.blockSelectOutline = hexVec4(0x00FFFF);
    c.snapBar 			 = hexVec4(0x00FFFF);
    c.blockText 		 = hexVec4(0xFFFFFF);
    c.pillBg 			 = hexVec4(0x000040);
    c.pillEditingBg 	 = hexVec4(0x000030);
    c.pillText 			 = hexVec4(0xFFFFFF);
    c.pillSelectionBg 	 = hexVec4(0x2050D0, 0.69f);
    c.pillCaret 		 = hexVec4(0xFFFF00);

    // Virtual Inputs & Popups
    c.fieldPopupBg 		 = hexVec4(0x000030, 0.98f);
    c.fieldPopupBorder 	 = hexVec4(0x00FFFF);
    c.readoutBg 		 = hexVec4(0x000040);
    c.readoutText 		 = hexVec4(0xFFFF80);
    c.calcReadoutText 	 = hexVec4(0xFFFF00);
    c.shiftActiveBg 	 = hexVec4(0x6020D0);
    c.shiftActiveHovered = hexVec4(0x8040FF);
    c.capsBg 			 = hexVec4(0xB000FF);
    c.capsHovered 		 = hexVec4(0xD040FF);
    c.capsText 			 = hexVec4(0x00FFFF);
    c.varChipBg 		 = hexVec4(0x004080);
    c.varChipText 		 = hexVec4(0x00FF80);

    // Code Editor (C++)
    c.codeBg 				= hexVec4(0x000040);
    c.codeText 				= hexVec4(0xFFFFBF);
    c.codeKeyword 			= hexVec4(0xFFFF00);
    c.codeNumber 			= hexVec4(0xFF00FF);
    c.codeString 			= hexVec4(0xFFFF80);
    c.codePunctuation 		= hexVec4(0xFF00FF);
    c.codePreprocessor 		= hexVec4(0x0080FF);
    c.codeIdentifier 		= hexVec4(0x00FF80);
    c.codeComment 			= hexVec4(0xFFFFFA);
    c.codeCursor 			= hexVec4(0xFFFF00);
    c.codeSelection 		= hexVec4(0x2050D0, 0.50f);
    c.codeLineNumber 		= hexVec4(0x6040A0);
    c.codeCurrentLineNumber = hexVec4(0xBABDD9);
    c.codeCurrentLineBg 	= hexVec4(0x002060, 0.50f);

    // Status & Notifications
    c.statusText 	= hexVec4(0xFFFFFF);
    c.statusSuccess = hexVec4(0x00FF80);
    c.statusWarning = hexVec4(0xFFFF00);
    c.statusError 	= hexVec4(0xFF6070);

    return c;
}

CuteeColors makeCuteeLightColors()
{
    CuteeColors c;

    // Windows & Text
    c.windowBg 			   = hexVec4(0xF3F5FB);
    c.popupBg 			   = hexVec4(0xFFFFFF, 0.98f);
    c.modalDimBg           = hexVec4(0x101830, 0.45f);
    c.panelHeaderBg 	   = hexVec4(0xE3E8F6);
    c.panelHeaderFocusedBg = hexVec4(0xCFD9F2);
    c.panelHeaderText 	   = hexVec4(0x1C2338);
    c.border 			   = hexVec4(0xC2CCE3);
    c.accent 			   = hexVec4(0x0077DD);
    c.textPrimary 		   = hexVec4(0x1E2438);
    c.textDisabled 		   = hexVec4(0x6B789C);

    // Buttons & Controls
    c.frameBg 			  = hexVec4(0xE1E7F5);
    c.frameHovered 		  = hexVec4(0xCFD9F0);
    c.frameActive 		  = hexVec4(0xB5C7EC);
    c.buttonBg 			  = hexVec4(0xDCE3F4);
    c.buttonHovered 	  = hexVec4(0xC7D3EE);
    c.buttonActive 		  = hexVec4(0x8FB3EC);
    c.iconDisabled        = hexVec4(0x9BA6C4);
    c.tabBg 			  = hexVec4(0xE8EDF8);
    c.tabHovered 		  = hexVec4(0xCFD9F0);
    c.tabSelected 		  = hexVec4(0xB9C9ED);
    c.toggleActiveBg 	  = hexVec4(0x0D8A8A);
    c.toggleActiveHovered = hexVec4(0x14A6A6);
    c.runButton 		  = hexVec4(0x11A85B);
    c.runButtonHovered 	  = hexVec4(0x1CC46F);
    c.runButtonActive 	  = hexVec4(0x0B7A41);
    c.okButton 			  = hexVec4(0x199357);
    c.okButtonHovered 	  = hexVec4(0x22B06B);
    c.dangerButton 		  = hexVec4(0xD14368);
    c.dangerButtonHovered = hexVec4(0xE55B7E);

    // Canvas & Blocks (pills stay dark navy so white text stays readable on colorful blocks)
    c.canvasBg 			 = hexVec4(0xE9EEF8);
    c.canvasDotGrid 	 = hexVec4(0xAEBAD4, 0.80f);
    c.marqueeFill 		 = hexVec4(0x0077DD, 0.14f);
    c.marqueeBorder 	 = hexVec4(0x0077DD, 0.85f);
    c.blockHoverOutline  = hexVec4(0x0066CC);
    c.blockSelectOutline = hexVec4(0x0055BB);
    c.snapBar 			 = hexVec4(0x0077EE);
    c.blockText 		 = hexVec4(0xFFFFFF);
    c.pillBg 			 = hexVec4(0x1E2746);
    c.pillEditingBg 	 = hexVec4(0x141C36);
    c.pillText 			 = hexVec4(0xFFFFFF);
    c.pillSelectionBg 	 = hexVec4(0x3B74FF, 0.69f);
    c.pillCaret 		 = hexVec4(0xFFE033);

    // Virtual Inputs & Popups
    c.fieldPopupBg 		 = hexVec4(0xF9FBFF, 0.98f);
    c.fieldPopupBorder 	 = hexVec4(0x0077DD);
    c.readoutBg 		 = hexVec4(0xFFFFFF);
    c.readoutText 		 = hexVec4(0x1C2338);
    c.calcReadoutText 	 = hexVec4(0x0055BB);
    c.shiftActiveBg 	 = hexVec4(0x8F6BFF);
    c.shiftActiveHovered = hexVec4(0xA688FF);
    c.capsBg 			 = hexVec4(0x9E1EE6);
    c.capsHovered 		 = hexVec4(0xB545F2);
    c.capsText 			 = hexVec4(0xFFFFFF);
    c.varChipBg 		 = hexVec4(0xDCE8FC);
    c.varChipText 		 = hexVec4(0x0E7B46);

    // Code Editor (C++)
    c.codeBg 				= hexVec4(0xFFFFFF);
    c.codeText 				= hexVec4(0x1F2430);
    c.codeKeyword 			= hexVec4(0x7A28B8);
    c.codeNumber 			= hexVec4(0xC8207A);
    c.codeString 			= hexVec4(0xB06B00);
    c.codePunctuation 		= hexVec4(0x9B2C8A);
    c.codePreprocessor 		= hexVec4(0x0066CC);
    c.codeIdentifier 		= hexVec4(0x0D7A5F);
    c.codeComment 			= hexVec4(0x6B758C);
    c.codeCursor 			= hexVec4(0x0066CC);
    c.codeSelection 		= hexVec4(0x80B5FF, 0.45f);
    c.codeLineNumber 		= hexVec4(0x94A0BD);
    c.codeCurrentLineNumber = hexVec4(0x2D3652);
    c.codeCurrentLineBg 	= hexVec4(0xEBF1FC);

    // Status & Notifications
    c.statusText 	= hexVec4(0x1E2438);
    c.statusSuccess = hexVec4(0x0E8F4E);
    c.statusWarning = hexVec4(0xB87800);
    c.statusError 	= hexVec4(0xD1283B);

    return c;
}

#pragma endregion

#pragma region Theme Application

void applyCuteeTheme(EditorState& state, float dpiScale)
{
    ImGuiStyle& style = ImGui::GetStyle();
    if (state.theme.preset == ThemePreset::CuteeLight)
        ImGui::StyleColorsLight();
    else
        ImGui::StyleColorsDark();

    // Only apply sizing once at startup (when dpiScale > 0) so live color edits don't compound scaling
    if (dpiScale > 0.0f)
    {
        style.WindowRounding = 0.0f;
        style.ChildRounding = 0.0f;
        style.FrameRounding = 0.0f;
        style.TabRounding = 0.0f;
        style.PopupRounding = 6.0f;
        style.ScrollbarRounding = 4.0f;
        style.GrabRounding = 4.0f;

        style.WindowPadding = ImVec2(8.0f, 8.0f);
        style.FramePadding = ImVec2(10.0f, 5.0f);
        style.ItemSpacing = ImVec2(8.0f, 6.0f);
        style.WindowBorderSize = 1.0f;
        style.FrameBorderSize = 0.0f;

        style.ScaleAllSizes(dpiScale);
        style.FontScaleDpi = dpiScale;
    }

    const CuteeColors& tc = state.theme.colors;
    ImVec4* c = style.Colors;

    c[ImGuiCol_WindowBg] 			 = tc.windowBg;
    c[ImGuiCol_ChildBg] 			 = tc.windowBg;
    c[ImGuiCol_PopupBg] 			 = tc.popupBg;
    c[ImGuiCol_ModalWindowDimBg] 	 = tc.modalDimBg;
    c[ImGuiCol_Border] 				 = tc.border;
    c[ImGuiCol_FrameBg] 			 = tc.frameBg;
    c[ImGuiCol_FrameBgHovered] 		 = tc.frameHovered;
    c[ImGuiCol_FrameBgActive] 		 = tc.frameActive;
    c[ImGuiCol_TitleBg] 			 = tc.panelHeaderBg;
    c[ImGuiCol_TitleBgActive] 		 = tc.panelHeaderFocusedBg;
    c[ImGuiCol_Header] 				 = tc.frameBg;
    c[ImGuiCol_HeaderHovered] 		 = tc.frameHovered;
    c[ImGuiCol_HeaderActive] 		 = tc.buttonActive;
    c[ImGuiCol_Tab] 				 = tc.tabBg;
    c[ImGuiCol_TabHovered] 			 = tc.tabHovered;
    c[ImGuiCol_TabSelected] 		 = tc.tabSelected;
    c[ImGuiCol_TabSelectedOverline]  = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TabDimmed] 			 = tc.tabBg;
    c[ImGuiCol_TabDimmedSelected] 	 = tc.tabBg;
    c[ImGuiCol_Button] 				 = tc.buttonBg;
    c[ImGuiCol_ButtonHovered] 		 = tc.buttonHovered;
    c[ImGuiCol_ButtonActive] 		 = tc.buttonActive;
    c[ImGuiCol_CheckMark] 			 = tc.accent;
    c[ImGuiCol_SliderGrab] 			 = tc.accent;
    c[ImGuiCol_SliderGrabActive] 	 = tc.buttonActive;
    c[ImGuiCol_ScrollbarBg] 		 = tc.windowBg;
    c[ImGuiCol_ScrollbarGrab] 		 = tc.buttonBg;
    c[ImGuiCol_ScrollbarGrabHovered] = tc.buttonHovered;
    c[ImGuiCol_ScrollbarGrabActive]  = tc.buttonHovered;
    c[ImGuiCol_DockingPreview] 		 = withAlpha(tc.accent, 0.50f);
    c[ImGuiCol_DockingEmptyBg] 		 = tc.windowBg;
    c[ImGuiCol_Separator] 			 = tc.border;
    c[ImGuiCol_SeparatorHovered] 	 = tc.accent;
    c[ImGuiCol_SeparatorActive] 	 = tc.codeNumber;
    c[ImGuiCol_PlotHistogram] 		 = tc.statusSuccess;
    c[ImGuiCol_Text] 				 = tc.textPrimary;
    c[ImGuiCol_TextDisabled] 		 = tc.textDisabled;

    if (state.codeEditorInitialized)
        applyCodeEditorPalette(state);
}

void applyCodeEditorPalette(EditorState& state)
{
    const CuteeColors& tc = state.theme.colors;
    TextEditor::Palette pal = (state.theme.preset == ThemePreset::CuteeLight)
        ? TextEditor::GetLightPalette()
        : TextEditor::GetDarkPalette();

    auto setCol = [&](TextEditor::Color slot, const ImVec4& col) {
        pal[static_cast<size_t>(slot)] = vec4ToU32(col);
        };

    setCol(TextEditor::Color::text, tc.codeText);
    setCol(TextEditor::Color::keyword, tc.codeKeyword);
    setCol(TextEditor::Color::declaration, tc.codeKeyword);
    setCol(TextEditor::Color::number, tc.codeNumber);
    setCol(TextEditor::Color::string, tc.codeString);
    setCol(TextEditor::Color::punctuation, tc.codePunctuation);
    setCol(TextEditor::Color::preprocessor, tc.codePreprocessor);
    setCol(TextEditor::Color::identifier, tc.codeIdentifier);
    setCol(TextEditor::Color::qualifiedSeparator, tc.codePunctuation);
    setCol(TextEditor::Color::comment, tc.codeComment);
    setCol(TextEditor::Color::background, tc.codeBg);
    setCol(TextEditor::Color::cursor, tc.codeCursor);
    setCol(TextEditor::Color::selection, tc.codeSelection);
    setCol(TextEditor::Color::whitespace, withAlpha(tc.textDisabled, 0.50f));
    setCol(TextEditor::Color::matchingBracketBackground, tc.frameBg);
    setCol(TextEditor::Color::matchingBracketActive, tc.accent);
    setCol(TextEditor::Color::matchingBracketLevel1, tc.codePunctuation);
    setCol(TextEditor::Color::matchingBracketLevel2, tc.codePunctuation);
    setCol(TextEditor::Color::matchingBracketLevel3, tc.codePunctuation);
    setCol(TextEditor::Color::matchingBracketError, tc.statusError);
    setCol(TextEditor::Color::lineNumber, tc.codeLineNumber);
    setCol(TextEditor::Color::currentLineNumber, tc.codeCurrentLineNumber);
    setCol(TextEditor::Color::currentLineHighlight, tc.codeCurrentLineBg);
    setCol(TextEditor::Color::currentLineHighlightBorder, withAlpha(tc.border, 0.65f));

    state.codeEditor.SetPalette(pal);
}

void initCodeEditor(EditorState& state)
{
    if (state.codeEditorInitialized)
        return;

    state.codeEditor.SetLanguage(TextEditor::LookupLanguage("C++"));
    applyCodeEditorPalette(state);
    state.codeEditor.SetReadOnlyEnabled(true); // Read-only until bidirectional C++ -> Block syncing is added
    state.codeEditor.SetShowSpacesEnabled(false);
    state.codeEditor.SetShowTabsEnabled(false);
    state.codeEditorInitialized = true;

    state.codeCache.needToUpdate = true;
    rebuildCodeCacheIfNeeded(state);
}

std::vector<ThemeColorSlot> getThemeColorSlots(CuteeColors& c)
{
    return {
        // Windows & Text
        { "windowBg",             "Windows & Text", "Window Background",        &c.windowBg },
        { "popupBg",              "Windows & Text", "Popup / Menu Background",  &c.popupBg },
        { "panelHeaderBg",        "Windows & Text", "Panel Header",             &c.panelHeaderBg },
        { "panelHeaderFocusedBg", "Windows & Text", "Focused Panel Header",     &c.panelHeaderFocusedBg },
        { "panelHeaderText",      "Windows & Text", "Panel Header Text",        &c.panelHeaderText },
        { "border",               "Windows & Text", "Border & Separators",      &c.border },
        { "accent",               "Windows & Text", "Accent Highlight",         &c.accent },
        { "textPrimary",          "Windows & Text", "Primary Text",             &c.textPrimary },
        { "textDisabled",         "Windows & Text", "Muted / Tip Text",         &c.textDisabled },

        // Buttons & Controls
        { "frameBg",              "Buttons & Controls", "Input / Box Background",  &c.frameBg },
        { "frameHovered",         "Buttons & Controls", "Input Hover",             &c.frameHovered },
        { "frameActive",          "Buttons & Controls", "Input Active",            &c.frameActive },
        { "buttonBg",             "Buttons & Controls", "Button",                  &c.buttonBg },
        { "buttonHovered",        "Buttons & Controls", "Button Hover",            &c.buttonHovered },
        { "buttonActive",         "Buttons & Controls", "Button Press",            &c.buttonActive },
        { "iconDisabled",         "Buttons & Controls", "Disabled Icon",           &c.iconDisabled },
        { "tabBg",                "Buttons & Controls", "Tab",                     &c.tabBg },
        { "tabHovered",           "Buttons & Controls", "Tab Hover",               &c.tabHovered },
        { "tabSelected",          "Buttons & Controls", "Active Tab",              &c.tabSelected },
        { "toggleActiveBg",       "Buttons & Controls", "Mouse Keys ON",           &c.toggleActiveBg },
        { "toggleActiveHovered",  "Buttons & Controls", "Mouse Keys ON Hover",     &c.toggleActiveHovered },
        { "runButton",            "Buttons & Controls", "Run Triangle",            &c.runButton },
        { "runButtonHovered",     "Buttons & Controls", "Run Triangle Hover",      &c.runButtonHovered },
        { "runButtonActive",      "Buttons & Controls", "Run Triangle Press",      &c.runButtonActive },
        { "okButton",             "Buttons & Controls", "Confirm / OK Button",     &c.okButton },
        { "okButtonHovered",      "Buttons & Controls", "Confirm / OK Hover",      &c.okButtonHovered },
        { "dangerButton",         "Buttons & Controls", "Clear / Delete Button",   &c.dangerButton },
        { "dangerButtonHovered",  "Buttons & Controls", "Clear / Delete Hover",    &c.dangerButtonHovered },

        // Canvas & Blocks
        { "canvasBg",             "Canvas & Blocks", "Canvas Background",          &c.canvasBg },
        { "canvasDotGrid",        "Canvas & Blocks", "Canvas Dot Grid",            &c.canvasDotGrid },
        { "marqueeFill",          "Canvas & Blocks", "Selection Box Fill",         &c.marqueeFill },
        { "marqueeBorder",        "Canvas & Blocks", "Selection Box Border",       &c.marqueeBorder },
        { "blockHoverOutline",    "Canvas & Blocks", "Block Hover Outline",        &c.blockHoverOutline },
        { "blockSelectOutline",   "Canvas & Blocks", "Block Selected Outline",     &c.blockSelectOutline },
        { "snapBar",              "Canvas & Blocks", "Snap Indicator Bar",         &c.snapBar },
        { "blockText",            "Canvas & Blocks", "Block Label Text",           &c.blockText },
        { "pillBg",               "Canvas & Blocks", "Block Pill Background",      &c.pillBg },
        { "pillEditingBg",        "Canvas & Blocks", "Active Pill Background",     &c.pillEditingBg },
        { "pillText",             "Canvas & Blocks", "Block Pill Text",            &c.pillText },
        { "pillSelectionBg",      "Canvas & Blocks", "Pill Text Highlight",        &c.pillSelectionBg },
        { "pillCaret",            "Canvas & Blocks", "Pill Blinking Caret",        &c.pillCaret },

        // Virtual Inputs & Popups
        { "fieldPopupBg",         "Virtual Inputs", "Keypad / Keyboard Bg",        &c.fieldPopupBg },
        { "fieldPopupBorder",     "Virtual Inputs", "Keypad / Keyboard Border",    &c.fieldPopupBorder },
        { "readoutBg",            "Virtual Inputs", "Popup Readout Background",    &c.readoutBg },
        { "readoutText",          "Virtual Inputs", "Keyboard Readout Text",       &c.readoutText },
        { "calcReadoutText",      "Virtual Inputs", "Calculator Readout Text",     &c.calcReadoutText },
        { "shiftActiveBg",        "Virtual Inputs", "Shift Active Key",            &c.shiftActiveBg },
        { "shiftActiveHovered",   "Virtual Inputs", "Shift Active Hover",          &c.shiftActiveHovered },
        { "capsBg",               "Virtual Inputs", "CAPS Lock Key",               &c.capsBg },
        { "capsHovered",          "Virtual Inputs", "CAPS Lock Hover",             &c.capsHovered },
        { "capsText",             "Virtual Inputs", "CAPS Lock Text",              &c.capsText },
        { "varChipBg",            "Virtual Inputs", "Variable Chip Background",    &c.varChipBg },
        { "varChipText",          "Virtual Inputs", "Variable Chip Text",          &c.varChipText },

        // Code Editor (C++)
        { "codeBg",               "Code Editor", "Editor Background",              &c.codeBg },
        { "codeText",             "Code Editor", "Normal Code Text",               &c.codeText },
        { "codeKeyword",          "Code Editor", "Keywords (int, if, while)",    &c.codeKeyword },
        { "codeNumber",           "Code Editor", "Numbers",                        &c.codeNumber },
        { "codeString",           "Code Editor", "Strings",                        &c.codeString },
        { "codePunctuation",      "Code Editor", "Punctuation & Brackets",         &c.codePunctuation },
        { "codePreprocessor",     "Code Editor", "Preprocessor (#include)",        &c.codePreprocessor },
        { "codeIdentifier",       "Code Editor", "Variables & Functions",          &c.codeIdentifier },
        { "codeComment",          "Code Editor", "Comments",                       &c.codeComment },
        { "codeCursor",           "Code Editor", "Editor Cursor",                  &c.codeCursor },
        { "codeSelection",        "Code Editor", "Editor Selection",               &c.codeSelection },
        { "codeLineNumber",       "Code Editor", "Line Numbers",                   &c.codeLineNumber },
        { "codeCurrentLineNumber","Code Editor", "Current Line Number",            &c.codeCurrentLineNumber },
        { "codeCurrentLineBg",    "Code Editor", "Current Line Highlight",         &c.codeCurrentLineBg },

        // Status & Notifications
        { "statusText",           "Status & Alerts", "Status Description Text",    &c.statusText },
        { "statusSuccess",        "Status & Alerts", "Success / Progress Bar",     &c.statusSuccess },
        { "statusWarning",        "Status & Alerts", "Warning Text",               &c.statusWarning },
        { "statusError",          "Status & Alerts", "Error Text",                 &c.statusError }
    };
}

void drawBoldText(ImDrawList* drawList, ImFont* font, float fontSize, ImVec2 pos, ImU32 color, const std::string& text)
{
    if (!font || text.empty())
        return;

    const char* begin = text.c_str();
    const char* end = begin + text.size();
    drawList->AddText(font, fontSize, pos, color, begin, end);
    drawList->AddText(font, fontSize, ImVec2(pos.x + 0.7f, pos.y), color, begin, end);
}

#pragma endregion