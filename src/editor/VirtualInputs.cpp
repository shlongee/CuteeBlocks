// VirtualInputs.cpp : Unified pill text engine, Undo/Redo, Calculator Keypad, CapsLock Keyboard, and Dropdown Picker
// link:HOW_IT_WORKS.md:Mouse-Only%20Inputs%20and%20Popups

#include "VirtualInputs.h"
#include "CuteeUtils.h"
#include "CuteeTheme.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <imgui_stdlib.h>

#pragma region UTF-8 & Undo Helpers

static int clampToUtf8Boundary(const std::string& text, int pos)
{
    pos = std::clamp(pos, 0, int(text.size()));
    while (pos > 0 && pos < int(text.size()) && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80)
        pos--;
    return pos;
}

static int prevUtf8Index(const std::string& text, int pos)
{
    pos = clampToUtf8Boundary(text, pos);
    if (pos <= 0)
        return 0;
    pos--;
    while (pos > 0 && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80)
        pos--;
    return pos;
}

static int nextUtf8Index(const std::string& text, int pos)
{
    pos = clampToUtf8Boundary(text, pos);
    int len = int(text.size());
    if (pos >= len)
        return len;
    pos++;
    while (pos < len && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80)
        pos++;
    return pos;
}

static bool isWordChar(unsigned char ch)
{
    return std::isalnum(ch) || ch == '_' || ch >= 0x80;
}

static int prevWordIndex(const std::string& text, int pos)
{
    pos = clampToUtf8Boundary(text, pos);
    while (pos > 0 && !isWordChar(static_cast<unsigned char>(text[pos - 1])))
        pos--;
    while (pos > 0 && isWordChar(static_cast<unsigned char>(text[pos - 1])))
        pos--;
    return clampToUtf8Boundary(text, pos);
}

static int nextWordIndex(const std::string& text, int pos)
{
    int len = int(text.size());
    pos = clampToUtf8Boundary(text, pos);
    while (pos < len && isWordChar(static_cast<unsigned char>(text[pos])))
        pos++;
    while (pos < len && !isWordChar(static_cast<unsigned char>(text[pos])))
        pos++;
    return clampToUtf8Boundary(text, pos);
}

// Encodes one Unicode code point (from ImGui::GetIO().InputQueueCharacters) into UTF-8 bytes
static std::string codepointToUtf8(unsigned int cp)
{
    std::string out;
    if (cp <= 0x7F)
    {
        out.push_back(char(cp));
    }
    else if (cp <= 0x7FF)
    {
        out.push_back(char(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(char(0x80 | (cp & 0x3F)));
    }
    else if (cp <= 0xFFFF)
    {
        out.push_back(char(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(char(0x80 | (cp & 0x3F)));
    }
    else if (cp <= 0x10FFFF)
    {
        out.push_back(char(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(char(0x80 | (cp & 0x3F)));
    }
    return out;
}

static bool isTokenDelimiter(char ch)
{
    switch (ch)
    {
    case ' ': case '\t':
    case '+': case '-': case '*': case '/': case '%':
    case '(': case ')': case '[': case ']': case '{': case '}':
    case ',': case '=': case '<': case '>': case '!':
    case '&': case '|': case '?': case '^': case '~': case ';':
        return true;
    default:
        return false;
    }
}

static void updateFilterTokenAnchor(FieldPopupState& popup, const std::string& value)
{
    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor);

    if (popup.cursorPos != popup.selAnchor)
    {
        popup.filterTokenStart = std::min(popup.cursorPos, popup.selAnchor);
        return;
    }

    if (value.empty())
    {
        popup.filterTokenStart = 0;
        return;
    }

    if (popup.cursorPos > 0 && isTokenDelimiter(value[popup.cursorPos - 1]))
    {
        popup.filterTokenStart = popup.cursorPos;
        return;
    }

    if (popup.filterTokenStart >= 0)
    {
        if (popup.cursorPos < popup.filterTokenStart)
        {
            popup.filterTokenStart = -1;
            return;
        }
        for (int i = popup.filterTokenStart; i < popup.cursorPos; i++)
        {
            if (isTokenDelimiter(value[i]))
            {
                popup.filterTokenStart = -1;
                return;
            }
        }
    }
}

static std::string getActiveAutocompleteQuery(const FieldPopupState& popup, const std::string& value)
{
    if (popup.cursorPos != popup.selAnchor || popup.filterTokenStart < 0 ||
        popup.cursorPos <= popup.filterTokenStart || popup.cursorPos > int(value.size()))
        return {};

    std::string query = value.substr(popup.filterTokenStart, popup.cursorPos - popup.filterTokenStart);

    // Don't filter chips away when entering plain numbers on the keypad
    bool allDigits = !query.empty() && std::all_of(query.begin(), query.end(),
        [](unsigned char ch) { return std::isdigit(ch) != 0; });
    return allDigits ? std::string{} : query;
}

static std::vector<std::string> filterChipsForQuery(const std::vector<std::string>& chips, const std::string& query)
{
    if (query.empty())
        return chips;

    std::vector<std::string> prefixMatches;
    std::vector<std::string> substringMatches;

    for (const std::string& chip : chips)
    {
        if (!containsIgnoreCase(chip, query))
            continue;

        bool startsWithQuery = chip.size() >= query.size() &&
            containsIgnoreCase(chip.substr(0, query.size()), query);
        if (startsWithQuery)
            prefixMatches.push_back(chip);
        else
            substringMatches.push_back(chip);
    }

    prefixMatches.insert(prefixMatches.end(), substringMatches.begin(), substringMatches.end());
    return prefixMatches;
}

static const char* getChipHeaderLabel(const FieldSpec& field, const VirtualInputStrings& str)
{
    if (field.suggest == "funcs")   return str.funcs;
    if (field.suggest == "types")   return str.types;
    if (field.suggest == "lists")   return str.lists;
    if (field.suggest == "structs") return str.structs;
    if (field.suggest == "colors")  return str.colors;
    return str.vars;
}

static void pushTextUndoSnapshot(FieldPopupState& popup, const std::string& value, int maxUndoSteps)
{
    int limit = std::max(1, maxUndoSteps);
    if (!popup.undoStack.empty())
    {
        const PillTextUndoEntry& top = popup.undoStack.back();
        if (top.text == value && top.cursorPos == popup.cursorPos && top.selAnchor == popup.selAnchor)
        {
            popup.redoStack.clear();
            return;
        }
    }

    if (int(popup.undoStack.size()) >= limit)
        popup.undoStack.erase(popup.undoStack.begin(), popup.undoStack.begin() + (int(popup.undoStack.size()) - limit + 1));

    popup.undoStack.push_back({ value, popup.cursorPos, popup.selAnchor });
    popup.redoStack.clear();
}

static bool performTextUndo(FieldPopupState& popup, std::string& value)
{
    if (popup.undoStack.empty())
        return false;

    popup.redoStack.push_back({ value, popup.cursorPos, popup.selAnchor });
    PillTextUndoEntry prev = std::move(popup.undoStack.back());
    popup.undoStack.pop_back();

    value = std::move(prev.text);
    popup.cursorPos = clampToUtf8Boundary(value, prev.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, prev.selAnchor);
    popup.filterTokenStart = -1;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    return true;
}

static bool performTextRedo(FieldPopupState& popup, std::string& value)
{
    if (popup.redoStack.empty())
        return false;

    popup.undoStack.push_back({ value, popup.cursorPos, popup.selAnchor });
    PillTextUndoEntry next = std::move(popup.redoStack.back());
    popup.redoStack.pop_back();

    value = std::move(next.text);
    popup.cursorPos = clampToUtf8Boundary(value, next.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, next.selAnchor);
    popup.filterTokenStart = -1;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    return true;
}

// Inserts `chunk` at the caret, or replaces only the selected characters
static void insertOrReplaceSelection(FieldPopupState& popup, std::string& value, const std::string& chunk,
    int maxUndoSteps, bool& outValueEdited)
{
    pushTextUndoSnapshot(popup, value, maxUndoSteps);

    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor);

    int selMin = std::min(popup.cursorPos, popup.selAnchor);
    int selMax = std::max(popup.cursorPos, popup.selAnchor);

    // Replacing a selection arms token autocomplete starting right where new typing begins
    if (selMin != selMax)
        popup.filterTokenStart = selMin;

    value.replace(selMin, selMax - selMin, chunk);
    popup.cursorPos = selMin + int(chunk.size());
    popup.selAnchor = popup.cursorPos;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

static void applyChipAutocomplete(FieldPopupState& popup, std::string& value, const std::string& chip,
    int maxUndoSteps, bool& outValueEdited)
{
    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor);

    if (popup.cursorPos == popup.selAnchor &&
        popup.filterTokenStart >= 0 &&
        popup.cursorPos > popup.filterTokenStart &&
        popup.cursorPos <= int(value.size()))
    {
        pushTextUndoSnapshot(popup, value, maxUndoSteps);
        value.replace(popup.filterTokenStart, popup.cursorPos - popup.filterTokenStart, chip);
        popup.cursorPos = popup.filterTokenStart + int(chip.size());
        popup.selAnchor = popup.cursorPos;
        popup.filterTokenStart = -1;
        popup.lastEditTime = ImGui::GetTime();
        outValueEdited = true;
    }
    else
    {
        insertOrReplaceSelection(popup, value, chip, maxUndoSteps, outValueEdited);
        popup.filterTokenStart = -1;
    }
}

static void replaceAllText(FieldPopupState& popup, std::string& value, const std::string& newValue,
    int maxUndoSteps, bool& outValueEdited)
{
    if (value == newValue)
        return;

    pushTextUndoSnapshot(popup, value, maxUndoSteps);
    value = newValue;
    popup.cursorPos = int(value.size());
    popup.selAnchor = popup.cursorPos;
    popup.filterTokenStart = value.empty() ? 0 : -1;
    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

static void deleteSelectionOrBackspace(FieldPopupState& popup, std::string& value,
    int maxUndoSteps, bool wholeWord, bool& outValueEdited)
{
    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor);

    if (popup.cursorPos != popup.selAnchor)
    {
        pushTextUndoSnapshot(popup, value, maxUndoSteps);
        int selMin = std::min(popup.cursorPos, popup.selAnchor);
        int selMax = std::max(popup.cursorPos, popup.selAnchor);
        value.erase(selMin, selMax - selMin);
        popup.cursorPos = selMin;
        popup.selAnchor = selMin;
        updateFilterTokenAnchor(popup, value);
        popup.lastEditTime = ImGui::GetTime();
        outValueEdited = true;
        return;
    }

    if (popup.cursorPos <= 0)
        return;

    pushTextUndoSnapshot(popup, value, maxUndoSteps);
    int prev = wholeWord ? prevWordIndex(value, popup.cursorPos) : prevUtf8Index(value, popup.cursorPos);
    value.erase(prev, popup.cursorPos - prev);
    popup.cursorPos = prev;
    popup.selAnchor = prev;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

static void deleteSelectionOrForwardDelete(FieldPopupState& popup, std::string& value,
    int maxUndoSteps, bool wholeWord, bool& outValueEdited)
{
    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor);

    if (popup.cursorPos != popup.selAnchor)
    {
        deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
        return;
    }

    if (popup.cursorPos >= int(value.size()))
        return;

    pushTextUndoSnapshot(popup, value, maxUndoSteps);
    int next = wholeWord ? nextWordIndex(value, popup.cursorPos) : nextUtf8Index(value, popup.cursorPos);
    value.erase(popup.cursorPos, next - popup.cursorPos);
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

// Finds the closest UTF-8 character boundary to a local X pixel position inside a readout box
static int findCharIndexAtX(ImFont* font, float fontSize, const std::string& text, float targetX)
{
    if (text.empty() || !font || targetX <= 0.0f)
        return 0;

    int bestIdx = 0;
    float bestDist = std::abs(targetX);

    int i = 0;
    int len = int(text.size());
    while (i < len)
    {
        i = nextUtf8Index(text, i);
        float x = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str(), text.c_str() + i).x;
        float dist = std::abs(targetX - x);
        if (dist < bestDist)
        {
            bestDist = dist;
            bestIdx = i;
        }
    }
    return bestIdx;
}

static void drawPossiblyBoldText(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, ImU32 col,
    const char* begin, const char* end, bool bold)
{
    dl->AddText(font, fontSize, pos, col, begin, end);
    if (bold)
        dl->AddText(font, fontSize, ImVec2(pos.x + 0.7f, pos.y), col, begin, end);
}

#pragma endregion

#pragma region SDL Text Input & Unified Keyboard Handler

void ensurePillTextInputActive()
{
    ImGui::GetIO().WantTextInput = true;
    SDL_Window* win = SDL_GetKeyboardFocus();
    if (win && !SDL_TextInputActive(win))
        SDL_StartTextInput(win);
}

void stopPillTextInputIfIdle()
{
    SDL_Window* win = SDL_GetKeyboardFocus();
    if (win && SDL_TextInputActive(win) && !ImGui::GetIO().WantTextInput)
        SDL_StopTextInput(win);
}

void drawInteractiveReadout(FieldPopupState& popup, const char* id, ImVec2 boxSize,
    std::string& value, float& scrollX, const ReadoutStyle& style,
    bool& outHovered, bool& outActive, bool allowClickActivate)
{
    if (popup.cursorPos < 0)
    {
        popup.cursorPos = int(value.size());
        popup.selAnchor = popup.cursorPos;
    }
    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor);

    ImFont* font = style.font ? style.font : ImGui::GetFont();
    float   fontSize = (style.fontSize > 0.0f) ? style.fontSize : ImGui::GetFontSize();
    float   padX = style.padX;
    float   visibleW = std::max(10.0f, boxSize.x - padX * 2.0f);

    auto measurePrefix = [&](int pos) -> float {
        if (!font || pos <= 0)
            return 0.0f;
        pos = clampToUtf8Boundary(value, pos);
        return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, value.c_str(), value.c_str() + pos).x;
        };

    float fullTextW = measurePrefix(int(value.size()));
    float cursorLocalX = measurePrefix(popup.cursorPos);

    if (fullTextW <= visibleW)
        scrollX = 0.0f;
    else
    {
        if (cursorLocalX - scrollX > visibleW)
            scrollX = cursorLocalX - visibleW;
        if (cursorLocalX - scrollX < 0.0f)
            scrollX = cursorLocalX;
        scrollX = std::clamp(scrollX, 0.0f, std::max(0.0f, fullTextW - visibleW));
    }

    float centerOffset = (style.centerWhenFits && fullTextW < visibleW) ? ((visibleW - fullTextW) * 0.5f) : 0.0f;

    ImVec2 pMin = ImGui::GetCursorScreenPos();
    ImVec2 pMax(pMin.x + boxSize.x, pMin.y + boxSize.y);
    ImGui::InvisibleButton(id, boxSize);

    outHovered = ImGui::IsItemHovered();
    outActive = ImGui::IsItemActive();

    if (outHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);

    if (allowClickActivate && ImGui::IsItemActivated())
    {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            popup.selAnchor = 0;
            popup.cursorPos = int(value.size());
        }
        else
        {
            float relX = ImGui::GetIO().MousePos.x - (pMin.x + padX + centerOffset) + scrollX;
            int idx = findCharIndexAtX(font, fontSize, value, relX);
            popup.cursorPos = idx;
            popup.selAnchor = idx;
        }
        popup.lastEditTime = ImGui::GetTime();
        popup.filterTokenStart = -1;
        updateFilterTokenAnchor(popup, value);
    }
    else if (outActive && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
    {
        float relX = ImGui::GetIO().MousePos.x - (pMin.x + padX + centerOffset) + scrollX;
        popup.cursorPos = findCharIndexAtX(font, fontSize, value, relX);
        popup.lastEditTime = ImGui::GetTime();
        popup.filterTokenStart = -1;
        updateFilterTokenAnchor(popup, value);
    }

    ImU32 bgCol = style.bgColor ? style.bgColor : hexU32(0x000040);
    ImU32 borderCol = style.borderColor ? style.borderColor : hexU32(0x002060);
    ImU32 activeBdrCol = style.activeBorderColor ? style.activeBorderColor : hexU32(0x00FFFF);
    ImU32 textCol = style.textColor ? style.textColor : hexU32(0xFFFF80);
    ImU32 selCol = style.selectionColor ? style.selectionColor : hexU32(0x2050D0, 0xA0);
    ImU32 caretCol = style.caretColor ? style.caretColor : hexU32(0xFFFF00);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pMin, pMax, bgCol, style.rounding);
    dl->AddRect(pMin, pMax, (outHovered || outActive) ? activeBdrCol : borderCol, style.rounding, 0, 1.5f);

    dl->PushClipRect(ImVec2(pMin.x + 2.0f, pMin.y), ImVec2(pMax.x - 2.0f, pMax.y), true);

    float textX = pMin.x + padX + centerOffset - scrollX;
    float textH = font ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "Ay").y : fontSize;
    float textY = pMin.y + (boxSize.y - textH) * 0.5f;

    // Selection highlight
    if (popup.cursorPos != popup.selAnchor)
    {
        int selMin = std::min(popup.cursorPos, popup.selAnchor);
        int selMax = std::max(popup.cursorPos, popup.selAnchor);
        float x0 = textX + measurePrefix(selMin);
        float x1 = textX + measurePrefix(selMax);
        dl->AddRectFilled(ImVec2(x0, pMin.y + 3.0f), ImVec2(x1, pMax.y - 3.0f), selCol, 2.0f);
    }

    if (value.empty() && style.emptyPlaceholder && style.emptyPlaceholder[0])
    {
        ImU32 phCol = style.placeholderColor ? style.placeholderColor : hexU32(0x80A0FF, 0x90);
        drawPossiblyBoldText(dl, font, fontSize, ImVec2(textX, textY), phCol,
            style.emptyPlaceholder, style.emptyPlaceholder + std::strlen(style.emptyPlaceholder), style.boldText);
    }
    else if (!value.empty())
        drawPossiblyBoldText(dl, font, fontSize, ImVec2(textX, textY), textCol,
            value.c_str(), value.c_str() + value.size(), style.boldText);

    // Blinking caret (stays solid for 0.5s right after any edit or cursor move)
    if (style.showCaret && int((ImGui::GetTime() - popup.lastEditTime) * 2.0) % 2 == 0)
    {
        float cx = textX + measurePrefix(popup.cursorPos);
        dl->AddLine(ImVec2(cx, pMin.y + 4.0f), ImVec2(cx, pMax.y - 4.0f), caretCol, 2.0f);
    }

    dl->PopClipRect();
}

void handleActivePillKeyboardInput(FieldPopupState& popup, std::string& value, int maxUndoSteps,
    bool& outEdited, bool& outCloseRequested, int& outTabDirection)
{
    outEdited = false;
    outCloseRequested = false;
    outTabDirection = 0;

    ensurePillTextInputActive();

    if (popup.cursorPos < 0)
    {
        popup.cursorPos = int(value.size());
        popup.selAnchor = popup.cursorPos;
    }
    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos);
    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor);

    ImGuiIO& io = ImGui::GetIO();
    bool ctrl = io.KeyCtrl;
    bool shift = io.KeyShift;

    // 1. Enter / Escape / Tab
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))
    {
        outCloseRequested = true;
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
    {
        outTabDirection = shift ? -1 : 1;
        return;
    }

    // 2. Undo (Ctrl+Z) & Redo (Ctrl+Shift+Z or Ctrl+Y)
    if (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_Z, true))
    {
        outEdited = performTextUndo(popup, value);
        return;
    }
    if ((ctrl && shift && ImGui::IsKeyPressed(ImGuiKey_Z, true)) ||
        (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_Y, true)))
    {
        outEdited = performTextRedo(popup, value);
        return;
    }

    // 3. Select All / Copy / Cut / Paste
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_A, false))
    {
        popup.selAnchor = 0;
        popup.cursorPos = int(value.size());
        popup.lastEditTime = ImGui::GetTime();
        updateFilterTokenAnchor(popup, value);
    }
    if (ctrl && (ImGui::IsKeyPressed(ImGuiKey_C, false) || ImGui::IsKeyPressed(ImGuiKey_X, false)))
    {
        if (popup.cursorPos != popup.selAnchor)
        {
            int selMin = std::min(popup.cursorPos, popup.selAnchor);
            int selMax = std::max(popup.cursorPos, popup.selAnchor);
            std::string selected = value.substr(selMin, selMax - selMin);
            ImGui::SetClipboardText(selected.c_str());

            if (ImGui::IsKeyPressed(ImGuiKey_X, false))
                deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outEdited);
        }
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_V, false))
    {
        if (const char* clip = ImGui::GetClipboardText())
        {
            std::string sanitized;
            for (const char* p = clip; *p; p++)
            {
                if (*p != '\r' && *p != '\n')
                    sanitized.push_back(*p);
            }
            if (!sanitized.empty())
                insertOrReplaceSelection(popup, value, sanitized, maxUndoSteps, outEdited);
        }
    }

    // 4. Caret movement (Left, Right, Home, End)
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true))
    {
        if (!shift && popup.cursorPos != popup.selAnchor)
            popup.cursorPos = std::min(popup.cursorPos, popup.selAnchor);
        else
            popup.cursorPos = ctrl ? prevWordIndex(value, popup.cursorPos) : prevUtf8Index(value, popup.cursorPos);

        if (!shift)
            popup.selAnchor = popup.cursorPos;
        popup.lastEditTime = ImGui::GetTime();
        popup.filterTokenStart = -1; 
        updateFilterTokenAnchor(popup, value);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true))
    {
        if (!shift && popup.cursorPos != popup.selAnchor)
            popup.cursorPos = std::max(popup.cursorPos, popup.selAnchor);
        else
            popup.cursorPos = ctrl ? nextWordIndex(value, popup.cursorPos) : nextUtf8Index(value, popup.cursorPos);

        if (!shift)
            popup.selAnchor = popup.cursorPos;
        popup.lastEditTime = ImGui::GetTime();
        popup.filterTokenStart = -1; 
        updateFilterTokenAnchor(popup, value);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false))
    {
        popup.cursorPos = 0;
        if (!shift)
            popup.selAnchor = 0;
        popup.lastEditTime = ImGui::GetTime();
        popup.filterTokenStart = -1; 
        updateFilterTokenAnchor(popup, value);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_End, false))
    {
        popup.cursorPos = int(value.size());
        if (!shift)
            popup.selAnchor = popup.cursorPos;
        popup.lastEditTime = ImGui::GetTime();
        popup.filterTokenStart = -1; 
        updateFilterTokenAnchor(popup, value);
    }

    // 5. Backspace & Delete
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true))
        deleteSelectionOrBackspace(popup, value, maxUndoSteps, ctrl, outEdited);

    if (ImGui::IsKeyPressed(ImGuiKey_Delete, true))
        deleteSelectionOrForwardDelete(popup, value, maxUndoSteps, ctrl, outEdited);

    // 6. Typed printable characters from physical keyboard
    if (!ctrl && !io.InputQueueCharacters.empty())
    {
        std::string typed;
        for (int i = 0; i < io.InputQueueCharacters.Size; i++)
        {
            unsigned int cp = io.InputQueueCharacters[i];
            if (cp >= 32)
                typed += codepointToUtf8(cp);
        }
        if (!typed.empty())
            insertOrReplaceSelection(popup, value, typed, maxUndoSteps, outEdited);
    }
}

#pragma endregion

#pragma region Dropdown Picker

static bool parseColorLiteralRgba(const std::string& val, float outRgba[4])
{
    outRgba[0] = 1.0f; outRgba[1] = 0.0f; outRgba[2] = 1.0f; outRgba[3] = 1.0f;

    size_t open = val.find('{');
    size_t close = val.rfind('}');
    if (open == std::string::npos || close == std::string::npos || close <= open)
        return false;

    std::string inner = val.substr(open + 1, close - open - 1);
    int vals[4] = { 255, 0, 255, 255 };
    int count = 0;
    size_t pos = 0;
    while (pos < inner.size() && count < 4)
    {
        size_t comma = inner.find(',', pos);
        std::string part = (comma == std::string::npos) ? inner.substr(pos) : inner.substr(pos, comma - pos);
        try { vals[count++] = std::clamp(std::stoi(part), 0, 255); }
        catch (...) { return false; }
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }

    if (count < 3) return false;
    outRgba[0] = vals[0] / 255.0f;
    outRgba[1] = vals[1] / 255.0f;
    outRgba[2] = vals[2] / 255.0f;
    outRgba[3] = vals[3] / 255.0f;
    return true;
}

static std::string formatRaylibColorLiteral(const float rgba[4])
{
    int r = std::clamp(int(rgba[0] * 255.0f + 0.5f), 0, 255);
    int g = std::clamp(int(rgba[1] * 255.0f + 0.5f), 0, 255);
    int b = std::clamp(int(rgba[2] * 255.0f + 0.5f), 0, 255);
    int a = std::clamp(int(rgba[3] * 255.0f + 0.5f), 0, 255);
    return "Color{ " + std::to_string(r) + ", " + std::to_string(g) + ", " +
        std::to_string(b) + ", " + std::to_string(a) + " }";
}

static void splitDropdownLabel(const std::string& raw, std::string& outMain, std::string& outDesc)
{
    outMain = raw;
    outDesc.clear();

    // Split at 2+ consecutive spaces (e.g. "int         (whole number)" or "+=  Add by")
    size_t dblSpace = raw.find("  ");
    if (dblSpace != std::string::npos)
    {
        outMain = raw.substr(0, dblSpace);
        size_t descStart = dblSpace;
        while (descStart < raw.size() && raw[descStart] == ' ')
            descStart++;
        outDesc = raw.substr(descStart);
        return;
    }

    // Fallback: split right before " (" if present
    size_t paren = raw.find(" (");
    if (paren != std::string::npos)
    {
        outMain = raw.substr(0, paren);
        outDesc = raw.substr(paren + 1);
    }
}

static bool drawBadgedChipButton(const char* label, const char* badge, ImU32 badgeCol,
    const CuteeColors& colors, float height, float s, float fixedW = 0.0f)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();
    bool hasBadge = badge && badge[0];
    float fontSz = ImGui::GetFontSize();
    float badgeFontSz = fontSz * 0.80f;
    float bW = hasBadge ? (ImGui::CalcTextSize(badge).x * 0.80f + 10.0f * s) : 0.0f;
    float tW = ImGui::CalcTextSize(label).x;
    float chipW = (fixedW > 0.0f) ? fixedW : (bW + tW + (hasBadge ? 18.0f : 16.0f) * s);

    ImVec2 pMin = ImGui::GetCursorScreenPos();
    ImVec2 pMax(pMin.x + chipW, pMin.y + height);
    bool clicked = ImGui::InvisibleButton("##BadgedChip", ImVec2(chipW, height));
    bool hov = ImGui::IsItemHovered();

    dl->AddRectFilled(pMin, pMax, vec4ToU32(hov ? colors.frameHovered : colors.varChipBg), 5.0f * s);
    if (hov)
        dl->AddRect(pMin, pMax, vec4ToU32(colors.accent), 5.0f * s, 0, 1.0f);

    float curX = pMin.x + 5.0f * s;
    if (hasBadge)
    {
        float bH = height - 6.0f * s;
        ImVec2 bMin(curX, pMin.y + 3.0f * s);
        ImVec2 bMax(bMin.x + bW, bMin.y + bH);
        dl->AddRectFilled(bMin, bMax, badgeCol, 3.0f * s);
        float bwText = ImGui::CalcTextSize(badge).x * 0.80f;
        dl->AddText(ImGui::GetFont(), badgeFontSz,
            ImVec2(bMin.x + (bW - bwText) * 0.5f, bMin.y + (bH - badgeFontSz) * 0.5f),
            hexU32(0xFFFFFF), badge);
        curX = bMax.x + 5.0f * s;
    }

    dl->AddText(ImVec2(curX, pMin.y + (height - ImGui::GetTextLineHeight()) * 0.5f),
        vec4ToU32(colors.varChipText), label);

    return clicked;
}

static bool drawDropdownContent(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, int maxUndoSteps, const VirtualInputStrings& str,
    const std::vector<TypedSuggestionChip>& typedChips, bool openedThisFrame, bool& outValueEdited)
{
    bool keepOpen = true;
    float s = ImGui::GetStyle().FontScaleDpi;

    static float pickedRgba[4] = { 1.0f, 0.3f, 0.8f, 1.0f };
    static float originalRgba[4] = { 1.0f, 0.3f, 0.8f, 1.0f };
    bool hasSwatches = std::any_of(field.options.begin(), field.options.end(),
        [](const DropdownOption& o) { return o.hasSwatch; });

    if (hasSwatches && openedThisFrame)
    {
        for (int k = 0; k < 4; k++) originalRgba[k] = pickedRgba[k];

        if (!parseColorLiteralRgba(value, pickedRgba))
        {
            for (const DropdownOption& opt : field.options)
            {
                if (opt.value == value && opt.hasSwatch)
                {
                    pickedRgba[0] = opt.swatch.r / 255.0f;
                    pickedRgba[1] = opt.swatch.g / 255.0f;
                    pickedRgba[2] = opt.swatch.b / 255.0f;
                    pickedRgba[3] = opt.swatch.a / 255.0f;
                    break;
                }
            }
        }
    }

    if (hasSwatches)
    {
        float panelW = 286.0f * s;
        const char* titleTxt = field.label.empty() ? str.chooseOption : field.label.c_str();
        ImGui::TextColored(colors.accent, "%s", titleTxt);
        float switchW = ImGui::CalcTextSize(str.custom).x + 16.0f * s;
        ImGui::SameLine(panelW - switchW + ImGui::GetStyle().WindowPadding.x);
        if (ImGui::SmallButton(str.custom))
        {
            popup.forceKeyboard = true;
            popup.justOpened = true;
        }

        ImGui::SetNextItemWidth(panelW);
        ImGui::ColorPicker4("##CustomRaylibColor", pickedRgba,
            ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_AlphaBar |
            ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_DisplayHex |
            ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview);

        ImGui::PushStyleColor(ImGuiCol_Button, colors.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.okButtonHovered);

        {
            float swH = 26.0f * s;
            float boxW = (panelW - 26.0f * s) * 0.5f;
            ImDrawList* dl = ImGui::GetWindowDrawList();

            ImVec2 oldMin = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##OldColorSwatch", ImVec2(boxW, swH)))
                for (int k = 0; k < 4; k++) pickedRgba[k] = originalRgba[k];
            bool oldHov = ImGui::IsItemHovered();
            ImU32 oldCol = ImGui::ColorConvertFloat4ToU32(ImVec4(originalRgba[0], originalRgba[1], originalRgba[2], originalRgba[3]));
            dl->AddRectFilled(oldMin, ImVec2(oldMin.x + boxW, oldMin.y + swH), oldCol, 4.0f * s);
            dl->AddRect(oldMin, ImVec2(oldMin.x + boxW, oldMin.y + swH), vec4ToU32(oldHov ? colors.accent : colors.border), 4.0f * s, 0, oldHov ? 1.8f : 1.0f);
            if (oldHov) ImGui::SetTooltip("Original color (click to reset)");

            ImGui::SameLine(0.0f, 4.0f * s);
            ImVec2 midPos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(18.0f * s, swH));
            dl->AddText(ImVec2(midPos.x + 4.0f * s, midPos.y + (swH - ImGui::GetTextLineHeight()) * 0.5f), vec4ToU32(colors.textDisabled), "->");

            ImGui::SameLine(0.0f, 4.0f * s);
            ImVec2 newMin = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(boxW, swH));
            ImU32 newCol = ImGui::ColorConvertFloat4ToU32(ImVec4(pickedRgba[0], pickedRgba[1], pickedRgba[2], pickedRgba[3]));
            dl->AddRectFilled(newMin, ImVec2(newMin.x + boxW, newMin.y + swH), newCol, 4.0f * s);
            dl->AddRect(newMin, ImVec2(newMin.x + boxW, newMin.y + swH), vec4ToU32(colors.border), 4.0f * s, 0, 1.0f);
        }

        if (ImGui::Button(str.applyColor, ImVec2(panelW, 28.0f * s)))
        {
            replaceAllText(popup, value, formatRaylibColorLiteral(pickedRgba), maxUndoSteps, outValueEdited);
            keepOpen = false;
        }
        ImGui::PopStyleColor(2);

        // Single-line foldable Color variable chips
        if (!typedChips.empty())
        {
            ImGui::Separator();
            ImGui::TextColored(colors.varChipText, "%s", str.colors);

            float toggleReserve = 48.0f * s;
            float xCur = 0.0f;
            int shown = 0;
            bool truncated = false;

            ImGui::PushID("ColorVarChips");
            for (int vi = 0; vi < int(typedChips.size()); vi++)
            {
                const TypedSuggestionChip& ch = typedChips[vi];
                bool hasBadge = !ch.badge.empty();
                float bW = hasBadge ? (ImGui::CalcTextSize(ch.badge.c_str()).x * 0.80f + 10.0f * s) : 0.0f;
                float chipW = bW + ImGui::CalcTextSize(ch.name.c_str()).x + (hasBadge ? 18.0f : 16.0f) * s;

                if (!popup.varsExpanded)
                {
                    bool isLast = (vi + 1 == int(typedChips.size()));
                    float limit = isLast ? panelW : (panelW - toggleReserve);
                    if (shown > 0 && xCur + chipW > limit)
                    {
                        truncated = true;
                        break;
                    }
                    if (shown > 0)
                        ImGui::SameLine(0.0f, 4.0f * s);
                }
                else if (shown > 0 && xCur + chipW < panelW)
                {
                    ImGui::SameLine(0.0f, 4.0f * s);
                }
                else if (shown > 0)
                {
                    xCur = 0.0f;
                }

                ImGui::PushID(vi);
                if (drawBadgedChipButton(ch.name.c_str(), ch.badge.c_str(), ch.badgeColor, colors, 24.0f * s, s))
                {
                    replaceAllText(popup, value, ch.name, maxUndoSteps, outValueEdited);
                    keepOpen = false;
                }
                ImGui::PopID();
                xCur += chipW + 4.0f * s;
                shown++;
            }

            if (truncated)
            {
                char moreBuf[16];
                std::snprintf(moreBuf, sizeof(moreBuf), "+%d", int(typedChips.size()) - shown);
                ImGui::SameLine(0.0f, 4.0f * s);
                if (ImGui::Button(moreBuf, ImVec2(42.0f * s, 24.0f * s)))
                    popup.varsExpanded = true;
            }
            else if (popup.varsExpanded && int(typedChips.size()) > 2)
            {
                float fw = ImGui::CalcTextSize(str.foldVars).x + 14.0f * s;
                if (xCur + fw < panelW) ImGui::SameLine(0.0f, 4.0f * s);
                if (ImGui::Button(str.foldVars, ImVec2(fw, 24.0f * s)))
                    popup.varsExpanded = false;
            }
            ImGui::PopID();
        }

        // Compact clickable Raylib preset swatch grid
        ImGui::Separator();
        float sq = 22.0f * s;
        float xSw = 0.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        for (int oi = 0; oi < int(field.options.size()); oi++)
        {
            const DropdownOption& opt = field.options[oi];
            if (!opt.hasSwatch) continue;
            if (xSw > 0.0f && xSw + sq > panelW)
                xSw = 0.0f;
            else if (xSw > 0.0f)
                ImGui::SameLine(0.0f, 4.0f * s);

            ImGui::PushID(oi);
            ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##SwatchBtn", ImVec2(sq, sq)))
            {
                replaceAllText(popup, value, opt.value, maxUndoSteps, outValueEdited);
                keepOpen = false;
            }
            bool hov = ImGui::IsItemHovered();
            dl->AddRectFilled(p, ImVec2(p.x + sq, p.y + sq),
                IM_COL32(opt.swatch.r, opt.swatch.g, opt.swatch.b, opt.swatch.a), 4.0f * s);
            dl->AddRect(p, ImVec2(p.x + sq, p.y + sq),
                hov || value == opt.value ? vec4ToU32(colors.accent) : vec4ToU32(colors.border),
                4.0f * s, 0, (hov || value == opt.value) ? 2.0f : 1.0f);
            if (hov)
                ImGui::SetTooltip("%s", opt.label.c_str());
            ImGui::PopID();
            xSw += sq + 4.0f * s;
        }

        return keepOpen;
    }

    // Standard auto-sized, column-aligned dropdown (Type, Operators, Keys, Booleans...)
    struct FilteredOpt { int idx; std::string main; std::string desc; };
    std::vector<FilteredOpt> visibleOpts;
    float rowH = ImGui::GetFrameHeight();
    float leftPad = 10.0f * s;
    float colGap = 16.0f * s;
    float rightPad = 14.0f * s;
    float maxMainW = 0.0f;
    float maxDescW = 0.0f;

    for (int i = 0; i < int(field.options.size()); i++)
    {
        const DropdownOption& opt = field.options[i];
        if (!containsIgnoreCase(opt.label, popup.searchFilter) &&
            !containsIgnoreCase(opt.value, popup.searchFilter))
            continue;

        FilteredOpt fo;
        fo.idx = i;
        splitDropdownLabel(opt.label, fo.main, fo.desc);
        maxMainW = std::max(maxMainW, ImGui::CalcTextSize(fo.main.c_str()).x);
        if (!fo.desc.empty())
            maxDescW = std::max(maxDescW, ImGui::CalcTextSize(fo.desc.c_str()).x);
        visibleOpts.push_back(std::move(fo));
    }

    const char* titleTxt = field.label.empty() ? str.chooseOption : field.label.c_str();
    float headerMinW = ImGui::CalcTextSize(titleTxt).x + ImGui::CalcTextSize(str.custom).x + 36.0f * s;
    float contentW = leftPad + maxMainW + (maxDescW > 0.0f ? (colGap + maxDescW) : 0.0f) + rightPad;
    float popupW = std::clamp(std::max(contentW, headerMinW), 180.0f * s, 440.0f * s);

    ImGui::TextColored(colors.accent, "%s", titleTxt);
    float switchW = ImGui::CalcTextSize(str.custom).x + 16.0f * s;
    ImGui::SameLine(popupW - switchW + ImGui::GetStyle().WindowPadding.x);
    if (ImGui::SmallButton(str.custom))
    {
        popup.forceKeyboard = true;
        popup.justOpened = true;
    }

    if (field.options.size() > 6 || !popup.searchFilter.empty())
    {
        ImGui::SetNextItemWidth(popupW);
        ImGui::InputTextWithHint("##DropdownSearch", str.filter, &popup.searchFilter);
    }

    float itemStep = rowH + 2.0f * s;
    float desiredH = float(visibleOpts.size()) * itemStep + 4.0f * s;
    float scrollH = std::min(260.0f * s, std::max(rowH + 4.0f * s, desiredH));
    float scrollW = popupW + ((desiredH > 260.0f * s) ? ImGui::GetStyle().ScrollbarSize : 0.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 2.0f * s));
    ImGui::BeginChild("##DropdownScroll", ImVec2(scrollW, scrollH), false);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    for (const FilteredOpt& fo : visibleOpts)
    {
        const DropdownOption& opt = field.options[fo.idx];
        ImGui::PushID(fo.idx);

        bool selected = (value == opt.value);
        if (selected)
            ImGui::PushStyleColor(ImGuiCol_Header, colors.frameHovered);

        ImVec2 rowMin = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##OptRow", selected, ImGuiSelectableFlags_None, ImVec2(0.0f, rowH)))
        {
            replaceAllText(popup, value, opt.value, maxUndoSteps, outValueEdited);
            keepOpen = false;
        }
        if (selected)
            ImGui::PopStyleColor();

        float textY = rowMin.y + (rowH - ImGui::GetTextLineHeight()) * 0.5f;
        float mainX = rowMin.x + leftPad;
        dl->AddText(ImVec2(mainX, textY), vec4ToU32(colors.textPrimary), fo.main.c_str());

        if (!fo.desc.empty())
            dl->AddText(ImVec2(mainX + maxMainW + colGap, textY), vec4ToU32(colors.textDisabled), fo.desc.c_str());

        ImGui::PopID();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    return keepOpen;
}

#pragma endregion

#pragma region Calculator Keypad (Numbers + Quick Vars)

static bool drawCalculatorKeypad(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, int maxUndoSteps, const std::vector<TypedSuggestionChip>& typedChips,
    const VirtualInputStrings& str, bool& outValueEdited)
{
    bool keepOpen = true;
    float s = ImGui::GetStyle().FontScaleDpi;

    ImGui::TextColored(colors.accent, "%s", field.label.empty() ? str.number : field.label.c_str());
    float abcW = ImGui::CalcTextSize("abc").x + 16.0f * s;
    ImGui::SameLine(std::max(140.0f * s, 196.0f * s - abcW));
    if (ImGui::SmallButton("abc"))
    {
        popup.forceKeyboard = true;
        popup.justOpened = true;
    }

    float varsPaneW = 0.0f;
    if (!typedChips.empty())
    {
        float maxChipW = ImGui::CalcTextSize(getChipHeaderLabel(field, str)).x + 12.0f * s;
        for (const TypedSuggestionChip& ch : typedChips)
        {
            float bW = !ch.badge.empty() ? (ImGui::CalcTextSize(ch.badge.c_str()).x * 0.80f + 10.0f * s) : 0.0f;
            float w = bW + ImGui::CalcTextSize(ch.name.c_str()).x + 22.0f * s;
            maxChipW = std::max(maxChipW, w);
        }
        varsPaneW = std::clamp(maxChipW + 10.0f * s, 118.0f * s, 230.0f * s);
    }

    float readoutW = typedChips.empty() ? (196.0f * s) : (196.0f * s + ImGui::GetStyle().ItemSpacing.x + varsPaneW);

    ReadoutStyle readoutStyle;
    readoutStyle.padX = 8.0f * s;
    readoutStyle.bgColor = vec4ToU32(colors.readoutBg);
    readoutStyle.borderColor = vec4ToU32(colors.border);
    readoutStyle.activeBorderColor = vec4ToU32(colors.accent);
    readoutStyle.textColor = vec4ToU32(colors.calcReadoutText);
    readoutStyle.selectionColor = vec4ToU32(colors.pillSelectionBg);
    readoutStyle.caretColor = vec4ToU32(colors.pillCaret);
    readoutStyle.placeholderColor = vec4ToU32(withAlpha(colors.textDisabled, 0.60f));
    readoutStyle.emptyPlaceholder = "0";
    bool roHovered = false, roActive = false;
    drawInteractiveReadout(popup, "##CalcReadout", ImVec2(readoutW, 32.0f * s), value,
        popup.readoutScrollX, readoutStyle, roHovered, roActive);
    popup.draggingSelection = roActive;

    float keyW = 44.0f * s;
    float keyH = 34.0f * s;

    ImGui::BeginGroup();
    const char* rows[4][4] = {
        { "7", "8", "9", "<-" },
        { "4", "5", "6", "C" },
        { "1", "2", "3", "+/-" },
        { "0", ".", "-", str.ok }
    };

    for (int r = 0; r < 4; r++)
    {
        for (int c = 0; c < 4; c++)
        {
            if (c > 0) ImGui::SameLine();

            const char* key = rows[r][c];
            bool isOk    = (r == 3 && c == 3);
            bool isClear = (r == 1 && c == 3);
            bool isDel   = (r == 0 && c == 3);

            int pushedCols = 0;
            if (isOk)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, colors.okButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.okButtonHovered);
                pushedCols = 2;
            }
            else if (isClear || isDel)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
                pushedCols = 2;
            }

            if (ImGui::Button(key, ImVec2(keyW, keyH)))
            {
                if (isOk) keepOpen = false;
                else if (isClear) replaceAllText(popup, value, "", maxUndoSteps, outValueEdited);
                else if (isDel) deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
                else if (r == 2 && c == 3)
                {
                    pushTextUndoSnapshot(popup, value, maxUndoSteps);
                    int delta = 0;
                    if (!value.empty() && value[0] == '-') { value.erase(0, 1); delta = -1; }
                    else { value.insert(value.begin(), '-'); delta = 1; }
                    popup.cursorPos = clampToUtf8Boundary(value, popup.cursorPos + delta);
                    popup.selAnchor = clampToUtf8Boundary(value, popup.selAnchor + delta);
                    popup.lastEditTime = ImGui::GetTime();
                    outValueEdited = true;
                }
                else if (r == 3 && c == 1)
                {
                    int selMin = std::min(popup.cursorPos, popup.selAnchor);
                    int selMax = std::max(popup.cursorPos, popup.selAnchor);
                    bool dotOutsideSelection =
                        (value.substr(0, selMin).find('.') != std::string::npos) ||
                        (value.substr(selMax).find('.') != std::string::npos);
                    if (!dotOutsideSelection)
                        insertOrReplaceSelection(popup, value, ".", maxUndoSteps, outValueEdited);
                }
                else insertOrReplaceSelection(popup, value, key, maxUndoSteps, outValueEdited);
            }

            if (pushedCols > 0) ImGui::PopStyleColor(pushedCols);
        }
    }
    ImGui::EndGroup();

    if (!typedChips.empty())
    {
        std::string filterQuery = getActiveAutocompleteQuery(popup, value);
        std::vector<TypedSuggestionChip> visibleChips;
        for (const TypedSuggestionChip& ch : typedChips)
        {
            if (filterQuery.empty() || containsIgnoreCase(ch.name, filterQuery))
                visibleChips.push_back(ch);
        }

        ImGui::SameLine();
        ImGui::BeginChild("##CalcVarsList", ImVec2(varsPaneW, keyH * 4.0f + ImGui::GetStyle().ItemSpacing.y * 3.0f), false);
        ImGui::TextColored(colors.varChipText, "%s", getChipHeaderLabel(field, str));

        if (visibleChips.empty())
        {
            ImGui::TextDisabled("%s", str.noMatch);
        }
        else
        {
            int maxCollapsed = 3;
            bool needToggle = (int(visibleChips.size()) > maxCollapsed) && filterQuery.empty();
            int showCount = (!popup.varsExpanded && needToggle) ? maxCollapsed : int(visibleChips.size());
            float chipW = std::max(60.0f * s, ImGui::GetContentRegionAvail().x);

            ImGui::PushID("CalcVars");
            for (int vi = 0; vi < showCount; vi++)
            {
                const TypedSuggestionChip& ch = visibleChips[vi];
                ImGui::PushID(vi);
                if (drawBadgedChipButton(ch.name.c_str(), ch.badge.c_str(), ch.badgeColor, colors, 26.0f * s, s, chipW))
                    applyChipAutocomplete(popup, value, ch.name, maxUndoSteps, outValueEdited);
                ImGui::PopID();
            }

            if (needToggle)
            {
                if (!popup.varsExpanded)
                {
                    char moreBuf[16];
                    std::snprintf(moreBuf, sizeof(moreBuf), "+%d", int(visibleChips.size()) - showCount);
                    if (ImGui::Button(moreBuf, ImVec2(chipW, 24.0f * s)))
                        popup.varsExpanded = true;
                }
                else
                {
                    if (ImGui::Button(str.foldVars, ImVec2(chipW, 24.0f * s)))
                        popup.varsExpanded = false;
                }
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    }

    return keepOpen;
}

#pragma endregion

#pragma region Floating Keyboard (Text / Variables / Custom Code)

static bool drawCuteKeyboard(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, int maxUndoSteps, const std::vector<TypedSuggestionChip>& typedChips,
    const VirtualInputStrings& str, bool& outValueEdited)
{
    bool keepOpen = true;
    float s = ImGui::GetStyle().FontScaleDpi;

    ImGui::TextColored(colors.accent, "%s", field.label.empty() ? str.keyboard : field.label.c_str());

    if (field.kind == FieldKind::Number || field.kind == FieldKind::Dropdown)
    {
        const char* backLbl = (field.kind == FieldKind::Number) ? str.numPad : str.options;
        float backW = ImGui::CalcTextSize(backLbl).x + 16.0f * s;
        ImGui::SameLine(std::max(240.0f * s, 404.0f * s - backW));
        if (ImGui::SmallButton(backLbl))
            popup.forceKeyboard = false;
    }

    ReadoutStyle kbReadoutStyle;
    kbReadoutStyle.padX = 8.0f * s;
    kbReadoutStyle.bgColor = vec4ToU32(colors.readoutBg);
    kbReadoutStyle.borderColor = vec4ToU32(colors.border);
    kbReadoutStyle.activeBorderColor = vec4ToU32(colors.accent);
    kbReadoutStyle.textColor = vec4ToU32(colors.readoutText);
    kbReadoutStyle.selectionColor = vec4ToU32(colors.pillSelectionBg);
    kbReadoutStyle.caretColor = vec4ToU32(colors.pillCaret);
    bool roHovered = false, roActive = false;
    drawInteractiveReadout(popup, "##KbPreview", ImVec2(404.0f * s, 32.0f * s), value,
        popup.readoutScrollX, kbReadoutStyle, roHovered, roActive);
    popup.draggingSelection = roActive;

    // Single-line foldable type-badged chips row
    if (!typedChips.empty() && field.suggest != "none")
    {
        std::string filterQuery = getActiveAutocompleteQuery(popup, value);
        std::vector<TypedSuggestionChip> visibleChips;
        for (const TypedSuggestionChip& ch : typedChips)
        {
            if (filterQuery.empty() || containsIgnoreCase(ch.name, filterQuery))
                visibleChips.push_back(ch);
        }

        if (visibleChips.empty())
        {
            ImGui::Dummy(ImVec2(1.0f, 25.0f * s));
        }
        else
        {
            float maxRowW = 404.0f * s;
            float toggleReserve = 48.0f * s;
            float xCursor = 0.0f;
            int shown = 0;
            bool truncated = false;

            ImGui::PushID("KbVars");
            for (int i = 0; i < int(visibleChips.size()); i++)
            {
                const TypedSuggestionChip& ch = visibleChips[i];
                bool hasBadge = !ch.badge.empty();
                float bW = hasBadge ? (ImGui::CalcTextSize(ch.badge.c_str()).x * 0.80f + 10.0f * s) : 0.0f;
                float chipW = bW + ImGui::CalcTextSize(ch.name.c_str()).x + (hasBadge ? 18.0f : 16.0f) * s;

                if (!popup.varsExpanded && filterQuery.empty())
                {
                    bool isLast = (i + 1 == int(visibleChips.size()));
                    float limit = isLast ? maxRowW : (maxRowW - toggleReserve);
                    if (shown > 0 && xCursor + chipW > limit)
                    {
                        truncated = true;
                        break;
                    }
                    if (shown > 0)
                        ImGui::SameLine(0.0f, 5.0f * s);
                }
                else if (shown > 0 && xCursor + chipW < maxRowW)
                {
                    ImGui::SameLine(0.0f, 5.0f * s);
                }
                else if (shown > 0)
                {
                    xCursor = 0.0f;
                }

                ImGui::PushID(i);
                if (drawBadgedChipButton(ch.name.c_str(), ch.badge.c_str(), ch.badgeColor, colors, 25.0f * s, s))
                {
                    if (field.kind == FieldKind::Variable)
                    {
                        replaceAllText(popup, value, ch.name, maxUndoSteps, outValueEdited);
                        keepOpen = false;
                    }
                    else
                    {
                        applyChipAutocomplete(popup, value, ch.name, maxUndoSteps, outValueEdited);
                    }
                }
                ImGui::PopID();
                xCursor += chipW + 5.0f * s;
                shown++;
            }

            if (truncated)
            {
                char moreBuf[16];
                std::snprintf(moreBuf, sizeof(moreBuf), "+%d", int(visibleChips.size()) - shown);
                ImGui::SameLine(0.0f, 5.0f * s);
                if (ImGui::Button(moreBuf, ImVec2(42.0f * s, 25.0f * s)))
                    popup.varsExpanded = true;
            }
            else if (popup.varsExpanded && int(visibleChips.size()) > 2)
            {
                float fw = ImGui::CalcTextSize(str.foldVars).x + 14.0f * s;
                if (xCursor + fw < maxRowW) ImGui::SameLine(0.0f, 5.0f * s);
                if (ImGui::Button(str.foldVars, ImVec2(fw, 25.0f * s)))
                    popup.varsExpanded = false;
            }
            ImGui::PopID();
        }
    }

    float keyW = 33.0f * s;
    float keyH = 30.0f * s;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * s, 4.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f * s, 0.0f));

    bool physicalShift = ImGui::GetIO().KeyShift;
    bool effectiveUpper = (popup.capsLock != (popup.keyboardShift || physicalShift));

    if (!popup.keyboardSymbols)
    {
        static const char* kLowerRows[3][10] = {
            { "q", "w", "e", "r", "t", "y", "u", "i", "o", "p" },
            { "a", "s", "d", "f", "g", "h", "j", "k", "l", "_" },
            { "z", "x", "c", "v", "b", "n", "m", ".", ",", "-" }
        };
        static const char* kUpperRows[3][10] = {
            { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P" },
            { "A", "S", "D", "F", "G", "H", "J", "K", "L", "_" },
            { "Z", "X", "C", "V", "B", "N", "M", "!", "?", ":" }
        };
        static const char* kDigitRow[11] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "<-" };

        for (int i = 0; i < 11; i++)
        {
            if (i > 0) ImGui::SameLine();
            bool isDel = (i == 10);
            if (isDel)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
            }
            if (ImGui::Button(kDigitRow[i], ImVec2(isDel ? 50.0f * s : keyW, keyH)))
            {
                if (isDel) deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
                else       insertOrReplaceSelection(popup, value, kDigitRow[i], maxUndoSteps, outValueEdited);
            }
            if (isDel) ImGui::PopStyleColor(2);
        }

        for (int r = 0; r < 3; r++)
        {
            if (r == 2)
            {
                bool wasCaps = popup.capsLock;
                bool wasShift = (popup.keyboardShift || physicalShift);
                std::string shiftLbl = std::string(wasCaps ? str.caps : str.shift) + "##ShiftKey";

                int pushedCols = 0;
                if (wasCaps)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button,        colors.okButton);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.okButtonHovered);
                    ImGui::PushStyleColor(ImGuiCol_Text,          hexVec4(0xFFFFFF));
                    pushedCols = 3;
                }
                else if (wasShift)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button,        colors.toggleActiveBg);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.toggleActiveHovered);
                    ImGui::PushStyleColor(ImGuiCol_Text,          hexVec4(0xFFFFFF));
                    pushedCols = 3;
                }

                bool clickedShift    = ImGui::Button(shiftLbl.c_str(), ImVec2(50.0f * s, keyH));
                bool hoveredShift    = ImGui::IsItemHovered();
                bool dblClickedShift = hoveredShift && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);

                if (pushedCols > 0)
                    ImGui::PopStyleColor(pushedCols);

                if (hoveredShift)
                {
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * s, 6.0f * s));
                    ImGui::SetTooltip("%s", str.shiftTip);
                    ImGui::PopStyleVar();
                }

                if (dblClickedShift) { popup.capsLock = true; popup.keyboardShift = false; }
                else if (clickedShift)
                {
                    if (popup.capsLock) { popup.capsLock = false; popup.keyboardShift = false; }
                    else popup.keyboardShift = !popup.keyboardShift;
                }

                ImGui::SameLine();
            }

            for (int c = 0; c < 10; c++)
            {
                if (c > 0) ImGui::SameLine();
                const char* ch = effectiveUpper ? kUpperRows[r][c] : kLowerRows[r][c];
                if (ImGui::Button(ch, ImVec2(keyW, keyH)))
                {
                    insertOrReplaceSelection(popup, value, ch, maxUndoSteps, outValueEdited);
                    if (popup.keyboardShift)
                        popup.keyboardShift = false;
                }
            }
        }
    }
    else
    {
        static const char* kSymRows[4][10] = {
            { "!", "@", "#", "$", "%", "^", "&", "*", "(", ")" },
            { "[", "]", "{", "}", "<", ">", "=", "+", "-", "/" },
            { ";", ":", "'", "\"", "\\", "|", "~", "`", "_", "." },
            { "==", "!=", "<=", ">=", "&&", "||", "->", "::", "()", "<-" }
        };

        for (int r = 0; r < 4; r++)
        {
            for (int c = 0; c < 10; c++)
            {
                if (c > 0) ImGui::SameLine();
                const char* sym = kSymRows[r][c];
                bool isDel = (r == 3 && c == 9);
                if (isDel)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
                }
                if (ImGui::Button(sym, ImVec2(36.0f * s, keyH)))
                {
                    if (isDel) deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
                    else       insertOrReplaceSelection(popup, value, sym, maxUndoSteps, outValueEdited);
                }
                if (isDel) ImGui::PopStyleColor(2);
            }
        }
    }

    bool wasSymbols = popup.keyboardSymbols;
    const char* modeLbl = wasSymbols ? "ABC" : "!@#";
    if (wasSymbols)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, colors.toggleActiveBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.toggleActiveHovered);
    }
    if (ImGui::Button(modeLbl, ImVec2(54.0f * s, keyH)))
        popup.keyboardSymbols = !popup.keyboardSymbols;
    if (wasSymbols) ImGui::PopStyleColor(2);

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
    if (ImGui::Button(str.clear, ImVec2(74.0f * s, keyH)))
        replaceAllText(popup, value, "", maxUndoSteps, outValueEdited);
    ImGui::PopStyleColor(2);

    ImGui::SameLine();
    if (ImGui::Button(str.space, ImVec2(174.0f * s, keyH)))
        insertOrReplaceSelection(popup, value, " ", maxUndoSteps, outValueEdited);

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, colors.okButton);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.okButtonHovered);
    if (ImGui::Button(str.ok, ImVec2(90.0f * s, keyH)))
        keepOpen = false;
    ImGui::PopStyleColor(2);

    ImGui::PopStyleVar(2);
    return keepOpen;
}

#pragma endregion

#pragma region Public Entry Point

bool drawFloatingFieldPopup(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, bool mouseInputsEnabled, int maxUndoSteps,
    const std::vector<std::string>& declaredVars, bool& outValueEdited,
    const VirtualInputStrings& strings,
    const std::vector<TypedSuggestionChip>& typedChips)
{
    outValueEdited = false;

    bool isDropdown = (field.kind == FieldKind::Dropdown && !popup.forceKeyboard);
    if (!isDropdown && !mouseInputsEnabled)
    {
        popup.windowHovered = false;
        popup.draggingSelection = false;
        popup.popupMin = {};
        popup.popupMax = {};
        return true;
    }

    // Fallback: synthesize plain chips if caller only passed raw string names
    std::vector<TypedSuggestionChip> fallbackChips;
    const std::vector<TypedSuggestionChip>& chips = typedChips.empty() ? fallbackChips : typedChips;
    if (typedChips.empty() && !declaredVars.empty())
    {
        fallbackChips.reserve(declaredVars.size());
        for (const std::string& v : declaredVars)
            fallbackChips.push_back({ v, "", 0 });
    }

    bool openedThisFrame = popup.justOpened;
    if (popup.justOpened)
    {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        float s = ImGui::GetStyle().FontScaleDpi;
        float estW = (isDropdown ? 286.0f : ((field.kind == FieldKind::Number && !popup.forceKeyboard) ? 330.0f : 424.0f)) * s;
        float estH = 265.0f * s;

        ImVec2 pos(popup.anchorMin.x, popup.anchorMax.y + 6.0f);
        if (pos.x + estW > vp->WorkPos.x + vp->WorkSize.x - 8.0f)
            pos.x = vp->WorkPos.x + vp->WorkSize.x - estW - 8.0f;
        if (pos.y + estH > vp->WorkPos.y + vp->WorkSize.y - 8.0f)
            pos.y = std::max(vp->WorkPos.y + 8.0f, popup.anchorMin.y - estH - 6.0f);
        pos.x = std::max(vp->WorkPos.x + 8.0f, pos.x);

        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        popup.justOpened = false;
    }

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, colors.fieldPopupBg);
    ImGui::PushStyleColor(ImGuiCol_Border, colors.fieldPopupBorder);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);

    bool keepOpen = true;
    popup.draggingSelection = false;

    if (ImGui::Begin("##CuteFieldPopup", nullptr, flags))
    {
        popup.popupMin = ImGui::GetWindowPos();
        ImVec2 winSz = ImGui::GetWindowSize();
        popup.popupMax = ImVec2(popup.popupMin.x + winSz.x, popup.popupMin.y + winSz.y);

        if (isDropdown)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                (!openedThisFrame && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))))
            {
                keepOpen = false;
            }
            else
            {
                keepOpen = drawDropdownContent(popup, field, value, colors, maxUndoSteps, strings, chips, openedThisFrame, outValueEdited);
            }
        }
        else if (field.kind == FieldKind::Number && !popup.forceKeyboard)
        {
            keepOpen = drawCalculatorKeypad(popup, field, value, colors, maxUndoSteps, chips, strings, outValueEdited);
        }
        else
        {
            keepOpen = drawCuteKeyboard(popup, field, value, colors, maxUndoSteps, chips, strings, outValueEdited);
        }

        bool hoveredWin = ImGui::IsWindowHovered(
            ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem
        );
        popup.windowHovered = hoveredWin || popup.draggingSelection;
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    return keepOpen;
}

#pragma endregion