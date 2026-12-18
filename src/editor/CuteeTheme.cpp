// CuteeTheme.cpp : All IDE colors, spacing, C++ syntax highlight palette, and bold text helper.
// Want to change UI look & feel or syntax colors? Everything is right here! :3

#include "CuteeTheme.h"
#include "CodeGenerator.h"

void applyCuteeTheme(float dpiScale)
{
    ImGuiStyle& style = ImGui::GetStyle();
    ImGui::StyleColorsDark();

    // Sharp clean box geometry for IDE panels, tabs, and inputs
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

    // Saturated twilight palette
    ImVec4* c = style.Colors;
    c[ImGuiCol_WindowBg] = hexVec4(0x000040);
    c[ImGuiCol_ChildBg] = hexVec4(0x000040);
    c[ImGuiCol_PopupBg] = hexVec4(0x000040, 0.98f);
    c[ImGuiCol_Border] = hexVec4(0x002060);
    c[ImGuiCol_FrameBg] = hexVec4(0x002060);
    c[ImGuiCol_FrameBgHovered] = hexVec4(0x004080);
    c[ImGuiCol_FrameBgActive] = hexVec4(0x0060D0);
    c[ImGuiCol_TitleBg] = hexVec4(0x000040);
    c[ImGuiCol_TitleBgActive] = hexVec4(0x002060);
    c[ImGuiCol_Header] = hexVec4(0x002060);
    c[ImGuiCol_HeaderHovered] = hexVec4(0x004080);
    c[ImGuiCol_HeaderActive] = hexVec4(0x0080FF);
    c[ImGuiCol_Tab] = hexVec4(0x000040);
    c[ImGuiCol_TabHovered] = hexVec4(0x004080);
    c[ImGuiCol_TabSelected] = hexVec4(0x002060);
    c[ImGuiCol_TabSelectedOverline] = hexVec4(0x000000, 0.0f); // Remove focus line
    c[ImGuiCol_TabDimmed] = hexVec4(0x000040);
    c[ImGuiCol_TabDimmedSelected] = hexVec4(0x000040);
    c[ImGuiCol_Button] = hexVec4(0x002060);
    c[ImGuiCol_ButtonHovered] = hexVec4(0x004080);
    c[ImGuiCol_ButtonActive] = hexVec4(0x0080FF);
    c[ImGuiCol_ScrollbarBg] = hexVec4(0x000040);
    c[ImGuiCol_ScrollbarGrab] = hexVec4(0x002060);
    c[ImGuiCol_ScrollbarGrabHovered] = hexVec4(0x004080);
    c[ImGuiCol_ScrollbarGrabActive] = hexVec4(0x004080);
    c[ImGuiCol_DockingPreview] = hexVec4(0x00FFFF, 0.50f);
    c[ImGuiCol_DockingEmptyBg] = hexVec4(0x000040);
    c[ImGuiCol_Separator] = hexVec4(0x002060);
    c[ImGuiCol_SeparatorHovered] = hexVec4(0x00FFFF);
    c[ImGuiCol_SeparatorActive] = hexVec4(0xFF00FF);
    c[ImGuiCol_PlotHistogram] = hexVec4(0x00FF80);
    c[ImGuiCol_Text] = hexVec4(0xFFFFBF);
    c[ImGuiCol_TextDisabled] = hexVec4(0x80A0FF);

    style.ScaleAllSizes(dpiScale);
    style.FontScaleDpi = dpiScale;
}

void initCodeEditor(EditorState& state)
{
    if (state.codeEditorInitialized)
        return;

    state.codeEditor.SetLanguage(TextEditor::LookupLanguage("C++"));

    TextEditor::Palette pal = TextEditor::GetDarkPalette();
    auto setCol = [&](TextEditor::Color slot, Uint32 rgb, Uint8 alpha = 0xFF) {
        pal[static_cast<size_t>(slot)] = hexU32(rgb, alpha);
        };

    setCol(TextEditor::Color::text, 0xFFFFBF);
    setCol(TextEditor::Color::keyword, 0xFFFF00);
    setCol(TextEditor::Color::declaration, 0xFFFF00);
    setCol(TextEditor::Color::number, 0xFF00FF);
    setCol(TextEditor::Color::string, 0xFFFF80);
    setCol(TextEditor::Color::punctuation, 0xFF00FF);
    setCol(TextEditor::Color::preprocessor, 0x0080FF);
    setCol(TextEditor::Color::identifier, 0x00FF80);
    setCol(TextEditor::Color::qualifiedSeparator, 0xFF00FF);
    setCol(TextEditor::Color::comment, 0xFFFFFA);
    setCol(TextEditor::Color::background, 0x000040);
    setCol(TextEditor::Color::cursor, 0xFFFF00);
    setCol(TextEditor::Color::selection, 0x2050D0, 0x80);
    setCol(TextEditor::Color::whitespace, 0x4060A0, 0x80);
    setCol(TextEditor::Color::matchingBracketBackground, 0x002060);
    setCol(TextEditor::Color::matchingBracketActive, 0x0080C0);
    setCol(TextEditor::Color::matchingBracketLevel1, 0xFF00FF);
    setCol(TextEditor::Color::matchingBracketLevel2, 0xFF00FF);
    setCol(TextEditor::Color::matchingBracketLevel3, 0xFF00FF);
    setCol(TextEditor::Color::matchingBracketError, 0xFF0000);
    setCol(TextEditor::Color::lineNumber, 0x6040A0);
    setCol(TextEditor::Color::currentLineNumber, 0xBABDD9);
    setCol(TextEditor::Color::currentLineHighlight, 0x002060, 0x80);
    setCol(TextEditor::Color::currentLineHighlightBorder, 0x0A1F56, 0xA6);

    state.codeEditor.SetPalette(pal);
    state.codeEditor.SetReadOnlyEnabled(true); // Read-only until bidirectional C++ -> Block syncing is added
    state.codeEditor.SetShowSpacesEnabled(false);
    state.codeEditor.SetShowTabsEnabled(false);
    state.codeEditorInitialized = true;

    state.codeCache.needToUpdate = true;
    rebuildCodeCacheIfNeeded(state);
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