// CuteeTheme.cpp : Built-in presets (Twilight Dark, Cutee Light), live color application, and bold text helper

#include "BlockTree.h"
#include "CuteeTheme.h"
#include "CodeGenerator.h"
#include "Editor.h"
#include <algorithm>

#pragma region Built-in Theme Presets

CuteeColors makeTwilightDarkColors()
{
    CuteeColors c;

    // Windows & Text
    c.windowBg             = hexToVec4(0x000040);
    c.popupBg              = hexToVec4(0x000040, 0.98f);
    c.modalDimBg           = hexToVec4(0x000014, 0.65f);
    c.panelHeaderBg        = hexToVec4(0x000040);
    c.panelHeaderFocusedBg = hexToVec4(0x002060);
    c.panelHeaderText      = hexToVec4(0xFFFFBF);
    c.border               = hexToVec4(0x002060);
    c.accent               = hexToVec4(0x00FFFF);
    c.textPrimary          = hexToVec4(0xFFFFBF);
    c.textDisabled         = hexToVec4(0x80A0FF);

    // Buttons & Controls
    c.frameBg             = hexToVec4(0x002060);
    c.frameHovered        = hexToVec4(0x004080);
    c.frameActive         = hexToVec4(0x0060D0);
    c.buttonBg            = hexToVec4(0x002060);
    c.buttonHovered       = hexToVec4(0x004080);
    c.buttonActive        = hexToVec4(0x0080FF);
    c.iconDisabled        = hexToVec4(0x525C8E);
    c.tabBg               = hexToVec4(0x000040);
    c.tabHovered          = hexToVec4(0x004080);
    c.tabSelected         = hexToVec4(0x002060);
    c.toggleActiveBg      = hexToVec4(0x008080);
    c.toggleActiveHovered = hexToVec4(0x00B0B0);
    c.runButton           = hexToVec4(0x00FF80);
    c.runButtonHovered    = hexToVec4(0x80FFC0);
    c.runButtonActive     = hexToVec4(0xFFFFBF);
    c.okButton            = hexToVec4(0x008040);
    c.okButtonHovered     = hexToVec4(0x00B85C);
    c.dangerButton        = hexToVec4(0x800040);
    c.dangerButtonHovered = hexToVec4(0xB00060);

    // Canvas & Blocks
    c.canvasBg           = hexToVec4(0x000030);
    c.canvasDotGrid      = hexToVec4(0x002060, 0.67f);
    c.marqueeFill        = hexToVec4(0x00FFFF, 0.16f);
    c.marqueeBorder      = hexToVec4(0x00FFFF, 0.82f);
    c.blockHoverOutline  = hexToVec4(0x00FFFF);
    c.blockSelectOutline = hexToVec4(0x00FFFF);
    c.snapBar            = hexToVec4(0x00FFFF);
    c.blockText          = hexToVec4(0xFFFFFF);
    c.pillBg             = hexToVec4(0x000040);
    c.pillEditingBg      = hexToVec4(0x000030);
    c.pillText           = hexToVec4(0xFFFFFF);
    c.pillSelectionBg    = hexToVec4(0x2050D0, 0.69f);
    c.pillCaret          = hexToVec4(0xFFFF00);

    // Virtual Inputs & Popups
    c.fieldPopupBg       = hexToVec4(0x000030, 0.98f);
    c.fieldPopupBorder   = hexToVec4(0x00FFFF);
    c.readoutBg          = hexToVec4(0x000040);
    c.readoutText        = hexToVec4(0xFFFF80);
    c.calcReadoutText    = hexToVec4(0xFFFF00);
    c.shiftActiveBg      = hexToVec4(0x6020D0);
    c.shiftActiveHovered = hexToVec4(0x8040FF);
    c.capsBg             = hexToVec4(0xB000FF);
    c.capsHovered        = hexToVec4(0xD040FF);
    c.capsText           = hexToVec4(0x00FFFF);
    c.varChipBg          = hexToVec4(0x004080);
    c.varChipText        = hexToVec4(0x00FF80);

    // Code Editor (C++) -- codeComment intentionally kept crisp bright (#FFFFFA)
    c.codeBg                = hexToVec4(0x000040);
    c.codeText              = hexToVec4(0xFFFFBF);
    c.codeKeyword           = hexToVec4(0xFFFF00);
    c.codeNumber            = hexToVec4(0xFF00FF);
    c.codeString            = hexToVec4(0xFFFF80);
    c.codePunctuation       = hexToVec4(0xFF00FF);
    c.codePreprocessor      = hexToVec4(0x0080FF);
    c.codeIdentifier        = hexToVec4(0x00FF80);
    c.codeComment           = hexToVec4(0xFFFFFA);
    c.codeCursor            = hexToVec4(0xFFFF00);
    c.codeSelection         = hexToVec4(0x2050D0, 0.50f);
    c.codeLineNumber        = hexToVec4(0x6040A0);
    c.codeCurrentLineNumber = hexToVec4(0xBABDD9);
    c.codeCurrentLineBg     = hexToVec4(0x002060, 0.50f);

    // Status & Notifications
    c.statusText    = hexToVec4(0xFFFFFF);
    c.statusSuccess = hexToVec4(0x00FF80);
    c.statusWarning = hexToVec4(0xFFFF00);
    c.statusError   = hexToVec4(0xFF6070);

    return c;
}

CuteeColors makeCuteeLightColors()
{
    CuteeColors c;

    // Windows & Text
    c.windowBg             = hexToVec4(0xF3F5FB);
    c.popupBg              = hexToVec4(0xFFFFFF, 0.98f);
    c.modalDimBg           = hexToVec4(0x101830, 0.45f);
    c.panelHeaderBg        = hexToVec4(0xE3E8F6);
    c.panelHeaderFocusedBg = hexToVec4(0xCFD9F2);
    c.panelHeaderText      = hexToVec4(0x1C2338);
    c.border               = hexToVec4(0xC2CCE3);
    c.accent               = hexToVec4(0x0077DD);
    c.textPrimary          = hexToVec4(0x1E2438);
    c.textDisabled         = hexToVec4(0x6B789C);

    // Buttons & Controls
    c.frameBg             = hexToVec4(0xE1E7F5);
    c.frameHovered        = hexToVec4(0xCFD9F0);
    c.frameActive         = hexToVec4(0xB5C7EC);
    c.buttonBg            = hexToVec4(0xDCE3F4);
    c.buttonHovered       = hexToVec4(0xC7D3EE);
    c.buttonActive        = hexToVec4(0x8FB3EC);
    c.iconDisabled        = hexToVec4(0x9BA6C4);
    c.tabBg               = hexToVec4(0xE8EDF8);
    c.tabHovered          = hexToVec4(0xCFD9F0);
    c.tabSelected         = hexToVec4(0xB9C9ED);
    c.toggleActiveBg      = hexToVec4(0x0D8A8A);
    c.toggleActiveHovered = hexToVec4(0x14A6A6);
    c.runButton           = hexToVec4(0x11A85B);
    c.runButtonHovered    = hexToVec4(0x1CC46F);
    c.runButtonActive     = hexToVec4(0x0B7A41);
    c.okButton            = hexToVec4(0x199357);
    c.okButtonHovered     = hexToVec4(0x22B06B);
    c.dangerButton        = hexToVec4(0xD14368);
    c.dangerButtonHovered = hexToVec4(0xE55B7E);

    // Canvas & Blocks (pills stay dark navy so white text stays readable on colorful blocks)
    c.canvasBg           = hexToVec4(0xE9EEF8);
    c.canvasDotGrid      = hexToVec4(0xAEBAD4, 0.80f);
    c.marqueeFill        = hexToVec4(0x0077DD, 0.14f);
    c.marqueeBorder      = hexToVec4(0x0077DD, 0.85f);
    c.blockHoverOutline  = hexToVec4(0x0066CC);
    c.blockSelectOutline = hexToVec4(0x0055BB);
    c.snapBar            = hexToVec4(0x0077EE);
    c.blockText          = hexToVec4(0xFFFFFF);
    c.pillBg             = hexToVec4(0x1E2746);
    c.pillEditingBg      = hexToVec4(0x141C36);
    c.pillText           = hexToVec4(0xFFFFFF);
    c.pillSelectionBg    = hexToVec4(0x3B74FF, 0.69f);
    c.pillCaret          = hexToVec4(0xFFE033);

    // Virtual Inputs & Popups
    c.fieldPopupBg       = hexToVec4(0xF9FBFF, 0.98f);
    c.fieldPopupBorder   = hexToVec4(0x0077DD);
    c.readoutBg          = hexToVec4(0xFFFFFF);
    c.readoutText        = hexToVec4(0x1C2338);
    c.calcReadoutText    = hexToVec4(0x0055BB);
    c.shiftActiveBg      = hexToVec4(0x8F6BFF);
    c.shiftActiveHovered = hexToVec4(0xA688FF);
    c.capsBg             = hexToVec4(0x9E1EE6);
    c.capsHovered        = hexToVec4(0xB545F2);
    c.capsText           = hexToVec4(0xFFFFFF);
    c.varChipBg          = hexToVec4(0xDCE8FC);
    c.varChipText        = hexToVec4(0x0E7B46);

    // Code Editor (C++)
    c.codeBg                = hexToVec4(0xFFFFFF);
    c.codeText              = hexToVec4(0x1F2430);
    c.codeKeyword           = hexToVec4(0x7A28B8);
    c.codeNumber            = hexToVec4(0xC8207A);
    c.codeString            = hexToVec4(0xB06B00);
    c.codePunctuation       = hexToVec4(0x9B2C8A);
    c.codePreprocessor      = hexToVec4(0x0066CC);
    c.codeIdentifier        = hexToVec4(0x0D7A5F);
    c.codeComment           = hexToVec4(0x6B758C);
    c.codeCursor            = hexToVec4(0x0066CC);
    c.codeSelection         = hexToVec4(0x80B5FF, 0.45f);
    c.codeLineNumber        = hexToVec4(0x94A0BD);
    c.codeCurrentLineNumber = hexToVec4(0x2D3652);
    c.codeCurrentLineBg     = hexToVec4(0xEBF1FC);

    // Status & Notifications
    c.statusText    = hexToVec4(0x1E2438);
    c.statusSuccess = hexToVec4(0x0E8F4E);
    c.statusWarning = hexToVec4(0xB87800);
    c.statusError   = hexToVec4(0xD1283B);

    return c;
}

#pragma endregion

#pragma region Theme Application

void setThemePreset(EditorState& state, ThemePreset preset)
{
    state.theme.preset = preset;
    if (preset == ThemePreset::CuteeLight)
    {
        state.theme.baseIsLight = true;
        state.theme.colors      = makeCuteeLightColors();
    }
    else
    {
        state.theme.baseIsLight = false;
        state.theme.colors      = makeTwilightDarkColors();
    }
}

void applyCuteeTheme(EditorState& state, float dpiScale)
{
    ImGuiStyle& style = ImGui::GetStyle();
    if (state.theme.baseIsLight)
        ImGui::StyleColorsLight();
    else
        ImGui::StyleColorsDark();

    // Only apply sizing once at startup (when dpiScale > 0) so live color edits never compound scaling
    if (dpiScale > 0.0f)
    {
        style.WindowRounding    = 0.0f;
        style.ChildRounding     = 0.0f;
        style.FrameRounding     = 0.0f;
        style.TabRounding       = 0.0f;
        style.PopupRounding     = 6.0f;
        style.ScrollbarRounding = 4.0f;
        style.GrabRounding      = 4.0f;

        style.WindowPadding    = ImVec2(8.0f, 8.0f);
        style.FramePadding     = ImVec2(10.0f, 5.0f);
        style.ItemSpacing      = ImVec2(8.0f, 6.0f);
        style.WindowBorderSize = 1.0f;
        style.FrameBorderSize  = 0.0f;

        style.ScaleAllSizes(dpiScale);
        style.FontScaleDpi = dpiScale;
    }

    const CuteeColors& themeColors = state.theme.colors;
    ImVec4* colors = style.Colors;

    colors[ImGuiCol_WindowBg]             = themeColors.windowBg;
    colors[ImGuiCol_ChildBg]              = themeColors.windowBg;
    colors[ImGuiCol_PopupBg]              = themeColors.popupBg;
    colors[ImGuiCol_ModalWindowDimBg]     = themeColors.modalDimBg;
    colors[ImGuiCol_Border]               = themeColors.border;
    colors[ImGuiCol_FrameBg]              = themeColors.frameBg;
    colors[ImGuiCol_FrameBgHovered]       = themeColors.frameHovered;
    colors[ImGuiCol_FrameBgActive]        = themeColors.frameActive;
    colors[ImGuiCol_TitleBg]              = themeColors.panelHeaderBg;
    colors[ImGuiCol_TitleBgActive]        = themeColors.panelHeaderFocusedBg;
    colors[ImGuiCol_Header]               = themeColors.frameBg;
    colors[ImGuiCol_HeaderHovered]        = themeColors.frameHovered;
    colors[ImGuiCol_HeaderActive]         = themeColors.buttonActive;
    colors[ImGuiCol_Tab]                  = themeColors.tabBg;
    colors[ImGuiCol_TabHovered]           = themeColors.tabHovered;
    colors[ImGuiCol_TabSelected]          = themeColors.tabSelected;
    colors[ImGuiCol_TabSelectedOverline]  = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    colors[ImGuiCol_TabDimmed]            = themeColors.tabBg;
    colors[ImGuiCol_TabDimmedSelected]    = themeColors.tabBg;
    colors[ImGuiCol_Button]               = themeColors.buttonBg;
    colors[ImGuiCol_ButtonHovered]        = themeColors.buttonHovered;
    colors[ImGuiCol_ButtonActive]         = themeColors.buttonActive;
    colors[ImGuiCol_CheckMark]            = themeColors.accent;
    colors[ImGuiCol_SliderGrab]           = themeColors.accent;
    colors[ImGuiCol_SliderGrabActive]     = themeColors.buttonActive;
    colors[ImGuiCol_ScrollbarBg]          = themeColors.windowBg;
    colors[ImGuiCol_ScrollbarGrab]        = themeColors.buttonBg;
    colors[ImGuiCol_ScrollbarGrabHovered] = themeColors.buttonHovered;
    colors[ImGuiCol_ScrollbarGrabActive]  = themeColors.buttonHovered;
    colors[ImGuiCol_DockingPreview]       = withAlpha(themeColors.accent, 0.50f);
    colors[ImGuiCol_DockingEmptyBg]       = themeColors.windowBg;
    colors[ImGuiCol_Separator]            = themeColors.border;
    colors[ImGuiCol_SeparatorHovered]     = themeColors.accent;
    colors[ImGuiCol_SeparatorActive]      = themeColors.codeNumber;
    colors[ImGuiCol_PlotHistogram]        = themeColors.statusSuccess;
    colors[ImGuiCol_Text]                 = themeColors.textPrimary;
    colors[ImGuiCol_TextDisabled]         = themeColors.textDisabled;

    if (state.codePane.initialized)
    {
        applyCodeEditorPalette(state);
        applyCodePaneBlockHighlights(state);
    }
}

void applyCodeEditorPalette(EditorState& state)
{
    const CuteeColors& themeColors = state.theme.colors;
    TextEditor::Palette palette = state.theme.baseIsLight
        ? TextEditor::GetLightPalette()
        : TextEditor::GetDarkPalette();

    auto setColor = [&](TextEditor::Color slot, const ImVec4& color) {
        palette[static_cast<std::size_t>(slot)] = vec4ToU32(color);
    };

    setColor(TextEditor::Color::text,                       themeColors.codeText);
    setColor(TextEditor::Color::keyword,                    themeColors.codeKeyword);
    setColor(TextEditor::Color::declaration,                themeColors.codeKeyword);
    setColor(TextEditor::Color::number,                     themeColors.codeNumber);
    setColor(TextEditor::Color::string,                     themeColors.codeString);
    setColor(TextEditor::Color::punctuation,                themeColors.codePunctuation);
    setColor(TextEditor::Color::preprocessor,               themeColors.codePreprocessor);
    setColor(TextEditor::Color::identifier,                 themeColors.codeIdentifier);
    setColor(TextEditor::Color::qualifiedSeparator,         themeColors.codePunctuation);
    setColor(TextEditor::Color::comment,                    themeColors.codeComment);
    setColor(TextEditor::Color::background,                 themeColors.codeBg);
    setColor(TextEditor::Color::cursor,                     themeColors.codeCursor);
    setColor(TextEditor::Color::selection,                  themeColors.codeSelection);
    setColor(TextEditor::Color::whitespace,                 withAlpha(themeColors.textDisabled, 0.50f));
    setColor(TextEditor::Color::matchingBracketBackground,  themeColors.frameBg);
    setColor(TextEditor::Color::matchingBracketActive,      themeColors.accent);
    setColor(TextEditor::Color::matchingBracketLevel1,      themeColors.codePunctuation);
    setColor(TextEditor::Color::matchingBracketLevel2,      themeColors.codePunctuation);
    setColor(TextEditor::Color::matchingBracketLevel3,      themeColors.codePunctuation);
    setColor(TextEditor::Color::matchingBracketError,       themeColors.statusError);
    setColor(TextEditor::Color::lineNumber,                 themeColors.codeLineNumber);
    setColor(TextEditor::Color::currentLineNumber,          themeColors.codeCurrentLineNumber);
    setColor(TextEditor::Color::currentLineHighlight,       themeColors.codeCurrentLineBg);
    setColor(TextEditor::Color::currentLineHighlightBorder, withAlpha(themeColors.border, 0.65f));

    state.codePane.editor.SetPalette(palette);
}

void initCodeEditor(EditorState& state)
{
    if (state.codePane.initialized)
        return;

    state.codePane.editor.SetLanguage(TextEditor::LookupLanguage("C++"));
    applyCodeEditorPalette(state);
    state.codePane.editor.SetReadOnlyEnabled(true); // Read-only until bidirectional C++ -> Block syncing exists
    state.codePane.editor.SetShowSpacesEnabled(false);
    state.codePane.editor.SetShowTabsEnabled(false);

    // Draw a crisp block-colored gutter bar beside each generated C++ line
    state.codePane.editor.SetLineDecorator(1, [&state](TextEditor::Decorator& decorator) {
        if (decorator.line >= state.codeCache.lineBlockIds.size())
            return;

        int blockId = state.codeCache.lineBlockIds[decorator.line];
        const Block* block = findBlock(state, blockId);
        if (!block)
            return;

        ImVec2 origin  = ImGui::GetCursorScreenPos();
        float barWidth = std::max(3.0f, decorator.width * 0.45f);
        float padX     = (decorator.width - barWidth) * 0.5f;
        ImU32 barColor = IM_COL32(block->color.r, block->color.g, block->color.b, 235);
        ImGui::GetWindowDrawList()->AddRectFilled(
            ImVec2(origin.x + padX, origin.y + 1.0f),
            ImVec2(origin.x + padX + barWidth, origin.y + decorator.height - 1.0f),
            barColor, 2.0f
        );
    });

    state.codePane.initialized = true;

    state.codeCache.needToUpdate = true;
    rebuildCodeCacheIfNeeded(state);
    applyCodePaneBlockHighlights(state);
}

std::vector<ThemeColorSlot> getThemeColorSlots(CuteeColors& c)
{
    return {
        // Windows & Text
        { "windowBg",             "Windows & Text", "Window Background",        &c.windowBg },
        { "popupBg",              "Windows & Text", "Popup / Menu Background",  &c.popupBg },
        { "modalDimBg",           "Windows & Text", "Modal Dim Overlay",        &c.modalDimBg },
        { "panelHeaderBg",        "Windows & Text", "Panel Header",             &c.panelHeaderBg },
        { "panelHeaderFocusedBg", "Windows & Text", "Focused Panel Header",     &c.panelHeaderFocusedBg },
        { "panelHeaderText",      "Windows & Text", "Panel Header Text",        &c.panelHeaderText },
        { "border",               "Windows & Text", "Border & Separators",      &c.border },
        { "accent",               "Windows & Text", "Accent Highlight",         &c.accent },
        { "textPrimary",          "Windows & Text", "Primary Text",             &c.textPrimary },
        { "textDisabled",         "Windows & Text", "Muted / Tip Text",         &c.textDisabled },

        // Buttons & Controls
        { "frameBg",              "Buttons & Controls", "Input / Box Background",     &c.frameBg },
        { "frameHovered",         "Buttons & Controls", "Input Hover",                &c.frameHovered },
        { "frameActive",          "Buttons & Controls", "Input Active",               &c.frameActive },
        { "buttonBg",             "Buttons & Controls", "Button",                     &c.buttonBg },
        { "buttonHovered",        "Buttons & Controls", "Button Hover",               &c.buttonHovered },
        { "buttonActive",         "Buttons & Controls", "Button Press",               &c.buttonActive },
        { "iconDisabled",         "Buttons & Controls", "Disabled Icon",              &c.iconDisabled },
        { "tabBg",                "Buttons & Controls", "Tab",                        &c.tabBg },
        { "tabHovered",           "Buttons & Controls", "Tab Hover",                  &c.tabHovered },
        { "tabSelected",          "Buttons & Controls", "Active Tab",                 &c.tabSelected },
        { "toggleActiveBg",       "Buttons & Controls", "Active Toggle / Easy Mode",  &c.toggleActiveBg },
        { "toggleActiveHovered",  "Buttons & Controls", "Active Toggle Hover",        &c.toggleActiveHovered },
        { "runButton",            "Buttons & Controls", "Run Triangle",               &c.runButton },
        { "runButtonHovered",     "Buttons & Controls", "Run Triangle Hover",         &c.runButtonHovered },
        { "runButtonActive",      "Buttons & Controls", "Run Triangle Press",         &c.runButtonActive },
        { "okButton",             "Buttons & Controls", "Confirm / OK Button",        &c.okButton },
        { "okButtonHovered",      "Buttons & Controls", "Confirm / OK Hover",         &c.okButtonHovered },
        { "dangerButton",         "Buttons & Controls", "Clear / Delete Button",      &c.dangerButton },
        { "dangerButtonHovered",  "Buttons & Controls", "Clear / Delete Hover",       &c.dangerButtonHovered },

        // Canvas & Blocks
        { "canvasBg",             "Canvas & Blocks", "Canvas Background",      &c.canvasBg },
        { "canvasDotGrid",        "Canvas & Blocks", "Canvas Dot Grid",        &c.canvasDotGrid },
        { "marqueeFill",          "Canvas & Blocks", "Selection Box Fill",     &c.marqueeFill },
        { "marqueeBorder",        "Canvas & Blocks", "Selection Box Border",   &c.marqueeBorder },
        { "blockHoverOutline",    "Canvas & Blocks", "Block Hover Outline",    &c.blockHoverOutline },
        { "blockSelectOutline",   "Canvas & Blocks", "Block Selected Outline", &c.blockSelectOutline },
        { "snapBar",              "Canvas & Blocks", "Snap Indicator Bar",     &c.snapBar },
        { "blockText",            "Canvas & Blocks", "Block Label Text",       &c.blockText },
        { "pillBg",               "Canvas & Blocks", "Block Pill Background",  &c.pillBg },
        { "pillEditingBg",        "Canvas & Blocks", "Active Pill Background", &c.pillEditingBg },
        { "pillText",             "Canvas & Blocks", "Block Pill Text",        &c.pillText },
        { "pillSelectionBg",      "Canvas & Blocks", "Pill Text Highlight",    &c.pillSelectionBg },
        { "pillCaret",            "Canvas & Blocks", "Pill Blinking Caret",    &c.pillCaret },

        // Virtual Inputs & Popups
        { "fieldPopupBg",         "Virtual Inputs", "Keypad / Keyboard Bg",     &c.fieldPopupBg },
        { "fieldPopupBorder",     "Virtual Inputs", "Keypad / Keyboard Border", &c.fieldPopupBorder },
        { "readoutBg",            "Virtual Inputs", "Popup Readout Background", &c.readoutBg },
        { "readoutText",          "Virtual Inputs", "Keyboard Readout Text",    &c.readoutText },
        { "calcReadoutText",      "Virtual Inputs", "Calculator Readout Text",  &c.calcReadoutText },
        { "shiftActiveBg",        "Virtual Inputs", "Shift Active Key",         &c.shiftActiveBg },
        { "shiftActiveHovered",   "Virtual Inputs", "Shift Active Hover",       &c.shiftActiveHovered },
        { "capsBg",               "Virtual Inputs", "CAPS Lock Key",            &c.capsBg },
        { "capsHovered",          "Virtual Inputs", "CAPS Lock Hover",          &c.capsHovered },
        { "capsText",             "Virtual Inputs", "CAPS Lock Text",           &c.capsText },
        { "varChipBg",            "Virtual Inputs", "Variable Chip Background", &c.varChipBg },
        { "varChipText",          "Virtual Inputs", "Variable Chip Text",       &c.varChipText },

        // Code Editor (C++)
        { "codeBg",                "Code Editor", "Editor Background",           &c.codeBg },
        { "codeText",              "Code Editor", "Normal Code Text",            &c.codeText },
        { "codeKeyword",           "Code Editor", "Keywords (int, if, while)",   &c.codeKeyword },
        { "codeNumber",            "Code Editor", "Numbers",                     &c.codeNumber },
        { "codeString",            "Code Editor", "Strings",                     &c.codeString },
        { "codePunctuation",       "Code Editor", "Punctuation & Brackets",      &c.codePunctuation },
        { "codePreprocessor",      "Code Editor", "Preprocessor (#include)",     &c.codePreprocessor },
        { "codeIdentifier",        "Code Editor", "Variables & Functions",       &c.codeIdentifier },
        { "codeComment",           "Code Editor", "Comments",                    &c.codeComment },
        { "codeCursor",            "Code Editor", "Editor Cursor",               &c.codeCursor },
        { "codeSelection",         "Code Editor", "Editor Selection",            &c.codeSelection },
        { "codeLineNumber",        "Code Editor", "Line Numbers",                &c.codeLineNumber },
        { "codeCurrentLineNumber", "Code Editor", "Current Line Number",         &c.codeCurrentLineNumber },
        { "codeCurrentLineBg",     "Code Editor", "Current Line Highlight",      &c.codeCurrentLineBg },

        // Status & Notifications
        { "statusText",           "Status & Alerts", "Status Description Text", &c.statusText },
        { "statusSuccess",        "Status & Alerts", "Success / Progress Bar",  &c.statusSuccess },
        { "statusWarning",        "Status & Alerts", "Warning Text",            &c.statusWarning },
        { "statusError",          "Status & Alerts", "Error Text",              &c.statusError }
    };
}

void drawBoldText(ImDrawList* drawList, ImFont* font, float fontSize, ImVec2 position,
    ImU32 color, const std::string& text, float boldOffset)
{
    if (!font || text.empty())
        return;

    const char* begin = text.c_str();
    const char* end   = begin + text.size();
    drawList->AddText(font, fontSize, position, color, begin, end);
    drawList->AddText(font, fontSize, ImVec2(position.x + boldOffset, position.y), color, begin, end);
}

#pragma endregion