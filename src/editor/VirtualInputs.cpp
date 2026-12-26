// VirtualInputs.cpp : Unified pill text engine, Undo/Redo, Calculator Keypad, EN/RU Keyboard & Dropdown Picker

#include "VirtualInputs.h"
#include "CuteeTheme.h"
#include "CuteeUtils.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <imgui_stdlib.h>

#pragma region UTF-8 & Undo Helpers

static int clampToUtf8Boundary(const std::string& text, int position)
{
    position = std::clamp(position, 0, int(text.size()));
    while (position > 0 && position < int(text.size()) &&
           (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80)
    {
        position--;
    }
    return position;
}

static int previousUtf8Index(const std::string& text, int position)
{
    position = clampToUtf8Boundary(text, position);
    if (position <= 0)
        return 0;
    position--;
    while (position > 0 && (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80)
        position--;
    return position;
}

static int nextUtf8Index(const std::string& text, int position)
{
    position = clampToUtf8Boundary(text, position);
    int length = int(text.size());
    if (position >= length)
        return length;
    position++;
    while (position < length && (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80)
        position++;
    return position;
}

static bool isWordByte(unsigned char ch)
{
    return std::isalnum(ch) || ch == '_' || ch >= 0x80;
}

static int previousWordIndex(const std::string& text, int position)
{
    position = clampToUtf8Boundary(text, position);
    while (position > 0 && !isWordByte(static_cast<unsigned char>(text[position - 1])))
        position--;
    while (position > 0 && isWordByte(static_cast<unsigned char>(text[position - 1])))
        position--;
    return clampToUtf8Boundary(text, position);
}

static int nextWordIndex(const std::string& text, int position)
{
    int length = int(text.size());
    position = clampToUtf8Boundary(text, position);
    while (position < length && isWordByte(static_cast<unsigned char>(text[position])))
        position++;
    while (position < length && !isWordByte(static_cast<unsigned char>(text[position])))
        position++;
    return clampToUtf8Boundary(text, position);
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

static void armFilterTokenFromCaret(FieldPopupState& popup, const std::string& value)
{
    int position = clampToUtf8Boundary(value, popup.cursorPosition);
    while (position > 0 && !isTokenDelimiter(value[position - 1]))
        position--;
    popup.filterTokenStart = position;
}

static void updateFilterTokenAnchor(FieldPopupState& popup, const std::string& value)
{
    popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor);

    if (popup.cursorPosition != popup.selectionAnchor)
    {
        popup.filterTokenStart = std::min(popup.cursorPosition, popup.selectionAnchor);
        return;
    }

    if (value.empty())
    {
        popup.filterTokenStart = 0;
        return;
    }

    if (popup.cursorPosition > 0 && isTokenDelimiter(value[popup.cursorPosition - 1]))
    {
        popup.filterTokenStart = popup.cursorPosition;
        return;
    }

    if (popup.filterTokenStart >= 0)
    {
        if (popup.cursorPosition < popup.filterTokenStart)
        {
            popup.filterTokenStart = -1;
            return;
        }
        for (int index = popup.filterTokenStart; index < popup.cursorPosition; index++)
        {
            if (isTokenDelimiter(value[index]))
            {
                popup.filterTokenStart = -1;
                return;
            }
        }
    }
}

static std::string getActiveAutocompleteQuery(const FieldPopupState& popup, const std::string& value)
{
    if (popup.cursorPosition != popup.selectionAnchor || popup.filterTokenStart < 0 ||
        popup.cursorPosition <= popup.filterTokenStart || popup.cursorPosition > int(value.size()))
    {
        return {};
    }

    std::string query = value.substr(popup.filterTokenStart, popup.cursorPosition - popup.filterTokenStart);
    bool allDigits = !query.empty() && std::all_of(query.begin(), query.end(),
        [](unsigned char ch) { return std::isdigit(ch) != 0; });
    return allDigits ? std::string{} : query;
}

static const char* getChipHeaderLabel(const FieldSpec& field, const VirtualInputStrings& strings)
{
    if (field.suggest == "funcs")   return strings.funcs;
    if (field.suggest == "types")   return strings.types;
    if (field.suggest == "lists")   return strings.lists;
    if (field.suggest == "structs") return strings.structs;
    if (field.suggest == "colors")  return strings.colors;
    return strings.vars;
}

static void pushTextUndoSnapshot(FieldPopupState& popup, const std::string& value, int maxUndoSteps)
{
    int limit = std::max(1, maxUndoSteps);
    if (!popup.undoStack.empty())
    {
        const PillTextUndoEntry& top = popup.undoStack.back();
        if (top.text == value && top.cursorPosition == popup.cursorPosition && top.selectionAnchor == popup.selectionAnchor)
        {
            popup.redoStack.clear();
            return;
        }
    }

    if (int(popup.undoStack.size()) >= limit)
    {
        popup.undoStack.erase(
            popup.undoStack.begin(),
            popup.undoStack.begin() + (int(popup.undoStack.size()) - limit + 1)
        );
    }

    popup.undoStack.push_back({ value, popup.cursorPosition, popup.selectionAnchor });
    popup.redoStack.clear();
}

static bool performTextUndo(FieldPopupState& popup, std::string& value)
{
    if (popup.undoStack.empty())
        return false;

    popup.redoStack.push_back({ value, popup.cursorPosition, popup.selectionAnchor });
    PillTextUndoEntry previous = std::move(popup.undoStack.back());
    popup.undoStack.pop_back();

    value                 = std::move(previous.text);
    popup.cursorPosition  = clampToUtf8Boundary(value, previous.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, previous.selectionAnchor);
    popup.filterTokenStart = -1;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    return true;
}

static bool performTextRedo(FieldPopupState& popup, std::string& value)
{
    if (popup.redoStack.empty())
        return false;

    popup.undoStack.push_back({ value, popup.cursorPosition, popup.selectionAnchor });
    PillTextUndoEntry next = std::move(popup.redoStack.back());
    popup.redoStack.pop_back();

    value                 = std::move(next.text);
    popup.cursorPosition  = clampToUtf8Boundary(value, next.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, next.selectionAnchor);
    popup.filterTokenStart = -1;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    return true;
}

static void insertOrReplaceSelection(FieldPopupState& popup, std::string& value, const std::string& chunk,
    int maxUndoSteps, bool& outValueEdited)
{
    pushTextUndoSnapshot(popup, value, maxUndoSteps);

    popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor);

    int selectionMin = std::min(popup.cursorPosition, popup.selectionAnchor);
    int selectionMax = std::max(popup.cursorPosition, popup.selectionAnchor);

    if (selectionMin != selectionMax)
        popup.filterTokenStart = selectionMin;

    value.replace(selectionMin, selectionMax - selectionMin, chunk);
    popup.cursorPosition  = selectionMin + int(chunk.size());
    popup.selectionAnchor = popup.cursorPosition;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

static void applyChipAutocomplete(FieldPopupState& popup, std::string& value, const std::string& chipName,
    int maxUndoSteps, bool& outValueEdited)
{
    popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor);

    if (popup.cursorPosition == popup.selectionAnchor &&
        popup.filterTokenStart >= 0 &&
        popup.cursorPosition > popup.filterTokenStart &&
        popup.cursorPosition <= int(value.size()))
    {
        pushTextUndoSnapshot(popup, value, maxUndoSteps);
        value.replace(popup.filterTokenStart, popup.cursorPosition - popup.filterTokenStart, chipName);
        popup.cursorPosition  = popup.filterTokenStart + int(chipName.size());
        popup.selectionAnchor = popup.cursorPosition;
        popup.filterTokenStart = -1;
        popup.lastEditTime = ImGui::GetTime();
        outValueEdited = true;
    }
    else
    {
        insertOrReplaceSelection(popup, value, chipName, maxUndoSteps, outValueEdited);
        popup.filterTokenStart = -1;
    }
}

static void replaceAllText(FieldPopupState& popup, std::string& value, const std::string& newValue,
    int maxUndoSteps, bool& outValueEdited)
{
    if (value == newValue)
        return;

    pushTextUndoSnapshot(popup, value, maxUndoSteps);
    value                  = newValue;
    popup.cursorPosition   = int(value.size());
    popup.selectionAnchor  = popup.cursorPosition;
    popup.filterTokenStart = value.empty() ? 0 : -1;
    popup.lastEditTime     = ImGui::GetTime();
    outValueEdited         = true;
}

static void deleteSelectionOrBackspace(FieldPopupState& popup, std::string& value,
    int maxUndoSteps, bool wholeWord, bool& outValueEdited)
{
    popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor);

    if (popup.cursorPosition != popup.selectionAnchor)
    {
        pushTextUndoSnapshot(popup, value, maxUndoSteps);
        int selectionMin = std::min(popup.cursorPosition, popup.selectionAnchor);
        int selectionMax = std::max(popup.cursorPosition, popup.selectionAnchor);
        value.erase(selectionMin, selectionMax - selectionMin);
        popup.cursorPosition  = selectionMin;
        popup.selectionAnchor = selectionMin;
        updateFilterTokenAnchor(popup, value);
        popup.lastEditTime = ImGui::GetTime();
        outValueEdited = true;
        return;
    }

    if (popup.cursorPosition <= 0)
        return;

    pushTextUndoSnapshot(popup, value, maxUndoSteps);
    int previous = wholeWord ? previousWordIndex(value, popup.cursorPosition) : previousUtf8Index(value, popup.cursorPosition);
    value.erase(previous, popup.cursorPosition - previous);
    popup.cursorPosition  = previous;
    popup.selectionAnchor = previous;
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

static void deleteSelectionOrForwardDelete(FieldPopupState& popup, std::string& value,
    int maxUndoSteps, bool wholeWord, bool& outValueEdited)
{
    popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor);

    if (popup.cursorPosition != popup.selectionAnchor)
    {
        deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
        return;
    }

    if (popup.cursorPosition >= int(value.size()))
        return;

    pushTextUndoSnapshot(popup, value, maxUndoSteps);
    int next = wholeWord ? nextWordIndex(value, popup.cursorPosition) : nextUtf8Index(value, popup.cursorPosition);
    value.erase(popup.cursorPosition, next - popup.cursorPosition);
    updateFilterTokenAnchor(popup, value);
    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

static int findCharIndexAtX(ImFont* font, float fontSize, const std::string& text, float targetX)
{
    if (text.empty() || !font || targetX <= 0.0f)
        return 0;

    int bestIndex = 0;
    float bestDistance = std::abs(targetX);
    int index = 0;
    int length = int(text.size());

    while (index < length)
    {
        index = nextUtf8Index(text, index);
        float measuredX = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text.c_str(), text.c_str() + index).x;
        float distance  = std::abs(targetX - measuredX);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestIndex    = index;
        }
    }
    return bestIndex;
}

static void drawPossiblyBoldText(ImDrawList* drawList, ImFont* font, float fontSize, ImVec2 position,
    ImU32 color, const char* begin, const char* end, bool bold)
{
    drawList->AddText(font, fontSize, position, color, begin, end);
    if (bold)
        drawList->AddText(font, fontSize, ImVec2(position.x + 0.7f, position.y), color, begin, end);
}

static float measureBadgeTextWidth(ImFont* font, float badgeFontSize, const char* text)
{
    if (!text || !text[0])
        return 0.0f;
    return font ? font->CalcTextSizeA(badgeFontSize, FLT_MAX, 0.0f, text).x : ImGui::CalcTextSize(text).x;
}

#pragma endregion

#pragma region SDL Text Input & Unified Keyboard Handler

void ensurePillTextInputActive()
{
    ImGui::GetIO().WantTextInput = true;
    SDL_Window* window = SDL_GetKeyboardFocus();
    if (window && !SDL_TextInputActive(window))
        SDL_StartTextInput(window);
}

void stopPillTextInputIfIdle()
{
    SDL_Window* window = SDL_GetKeyboardFocus();
    if (window && SDL_TextInputActive(window) && !ImGui::GetIO().WantTextInput)
        SDL_StopTextInput(window);
}

void drawInteractiveReadout(FieldPopupState& popup, const char* widgetId, ImVec2 boxSize,
    std::string& value, float& scrollX, const ReadoutStyle& style,
    bool& outHovered, bool& outActive, bool allowClickActivate)
{
    if (popup.cursorPosition < 0)
    {
        popup.cursorPosition  = int(value.size());
        popup.selectionAnchor = popup.cursorPosition;
    }
    popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor);

    ImFont* font     = style.font ? style.font : ImGui::GetFont();
    float   fontSize = (style.fontSize > 0.0f) ? style.fontSize : ImGui::GetFontSize();
    float   paddingX = style.paddingX;
    float   visibleW = std::max(10.0f, boxSize.x - paddingX * 2.0f);

    auto measurePrefix = [&](int byteOffset) -> float {
        if (!font || byteOffset <= 0)
            return 0.0f;
        byteOffset = clampToUtf8Boundary(value, byteOffset);
        return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, value.c_str(), value.c_str() + byteOffset).x;
    };

    float fullTextWidth = measurePrefix(int(value.size()));
    float caretLocalX   = measurePrefix(popup.cursorPosition);

    if (fullTextWidth <= visibleW)
    {
        scrollX = 0.0f;
    }
    else
    {
        if (caretLocalX - scrollX > visibleW)
            scrollX = caretLocalX - visibleW;
        if (caretLocalX - scrollX < 0.0f)
            scrollX = caretLocalX;
        scrollX = std::clamp(scrollX, 0.0f, std::max(0.0f, fullTextWidth - visibleW));
    }

    float centerOffset = (style.centerWhenFits && fullTextWidth < visibleW) ? ((visibleW - fullTextWidth) * 0.5f) : 0.0f;

    ImVec2 rectMin = ImGui::GetCursorScreenPos();
    ImVec2 rectMax(rectMin.x + boxSize.x, rectMin.y + boxSize.y);
    ImGui::InvisibleButton(widgetId, boxSize);

    outHovered = ImGui::IsItemHovered();
    outActive  = ImGui::IsItemActive();

    if (outHovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);

    if (allowClickActivate && ImGui::IsItemActivated())
    {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            popup.selectionAnchor = 0;
            popup.cursorPosition  = int(value.size());
        }
        else
        {
            float relativeX = ImGui::GetIO().MousePos.x - (rectMin.x + paddingX + centerOffset) + scrollX;
            int charIndex = findCharIndexAtX(font, fontSize, value, relativeX);
            popup.cursorPosition  = charIndex;
            popup.selectionAnchor = charIndex;
        }
        popup.lastEditTime = ImGui::GetTime();
        armFilterTokenFromCaret(popup, value);
        updateFilterTokenAnchor(popup, value);
    }
    else if (outActive && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
    {
        float relativeX = ImGui::GetIO().MousePos.x - (rectMin.x + paddingX + centerOffset) + scrollX;
        popup.cursorPosition = findCharIndexAtX(font, fontSize, value, relativeX);
        popup.lastEditTime   = ImGui::GetTime();
        popup.filterTokenStart = -1;
        updateFilterTokenAnchor(popup, value);
    }

    ImU32 bgColor          = style.backgroundColor ? style.backgroundColor : hexToU32(0x000040);
    ImU32 borderColor      = style.borderColor ? style.borderColor : hexToU32(0x002060);
    ImU32 activeBorderCol  = style.activeBorderColor ? style.activeBorderColor : hexToU32(0x00FFFF);
    ImU32 textColor        = style.textColor ? style.textColor : hexToU32(0xFFFF80);
    ImU32 selectionColor   = style.selectionColor ? style.selectionColor : hexToU32(0x2050D0, 0xA0);
    ImU32 caretColor       = style.caretColor ? style.caretColor : hexToU32(0xFFFF00);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(rectMin, rectMax, bgColor, style.rounding);
    drawList->AddRect(rectMin, rectMax, (outHovered || outActive) ? activeBorderCol : borderColor, style.rounding, 0, 1.5f);

    drawList->PushClipRect(ImVec2(rectMin.x + 2.0f, rectMin.y), ImVec2(rectMax.x - 2.0f, rectMax.y), true);

    float textX      = rectMin.x + paddingX + centerOffset - scrollX;
    float textHeight = font ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "Ay").y : fontSize;
    float textY      = rectMin.y + (boxSize.y - textHeight) * 0.5f;

    if (popup.cursorPosition != popup.selectionAnchor)
    {
        int selectionMin = std::min(popup.cursorPosition, popup.selectionAnchor);
        int selectionMax = std::max(popup.cursorPosition, popup.selectionAnchor);
        float x0 = textX + measurePrefix(selectionMin);
        float x1 = textX + measurePrefix(selectionMax);
        drawList->AddRectFilled(ImVec2(x0, rectMin.y + 3.0f), ImVec2(x1, rectMax.y - 3.0f), selectionColor, 2.0f);
    }

    if (value.empty() && style.emptyPlaceholder && style.emptyPlaceholder[0])
    {
        ImU32 placeholderColor = style.placeholderColor ? style.placeholderColor : hexToU32(0x80A0FF, 0x90);
        drawPossiblyBoldText(drawList, font, fontSize, ImVec2(textX, textY), placeholderColor,
                             style.emptyPlaceholder, style.emptyPlaceholder + std::strlen(style.emptyPlaceholder), style.boldText);
    }
    else if (!value.empty())
    {
        drawPossiblyBoldText(drawList, font, fontSize, ImVec2(textX, textY), textColor,
                             value.c_str(), value.c_str() + value.size(), style.boldText);
    }

    if (style.showCaret && int((ImGui::GetTime() - popup.lastEditTime) * 2.0) % 2 == 0)
    {
        float caretX = textX + measurePrefix(popup.cursorPosition);
        drawList->AddLine(ImVec2(caretX, rectMin.y + 4.0f), ImVec2(caretX, rectMax.y - 4.0f), caretColor, 2.0f);
    }

    drawList->PopClipRect();
}

void handleActivePillKeyboardInput(FieldPopupState& popup, std::string& value, int maxUndoSteps,
    bool& outEdited, bool& outCloseRequested, int& outTabDirection)
{
    outEdited         = false;
    outCloseRequested = false;
    outTabDirection   = 0;

    ensurePillTextInputActive();

    if (popup.cursorPosition < 0)
    {
        popup.cursorPosition  = int(value.size());
        popup.selectionAnchor = popup.cursorPosition;
    }
    popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition);
    popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor);

    ImGuiIO& io = ImGui::GetIO();
    bool ctrl   = io.KeyCtrl;
    bool shift  = io.KeyShift;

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

    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_A, false))
    {
        popup.selectionAnchor = 0;
        popup.cursorPosition  = int(value.size());
        popup.lastEditTime    = ImGui::GetTime();
        updateFilterTokenAnchor(popup, value);
    }
    if (ctrl && (ImGui::IsKeyPressed(ImGuiKey_C, false) || ImGui::IsKeyPressed(ImGuiKey_X, false)))
    {
        if (popup.cursorPosition != popup.selectionAnchor)
        {
            int selectionMin = std::min(popup.cursorPosition, popup.selectionAnchor);
            int selectionMax = std::max(popup.cursorPosition, popup.selectionAnchor);
            ImGui::SetClipboardText(value.substr(selectionMin, selectionMax - selectionMin).c_str());
            if (ImGui::IsKeyPressed(ImGuiKey_X, false))
                deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outEdited);
        }
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_V, false))
    {
        if (const char* clipboardText = ImGui::GetClipboardText())
        {
            std::string sanitized;
            for (const char* ptr = clipboardText; *ptr; ptr++)
            {
                if (*ptr != '\r' && *ptr != '\n')
                    sanitized.push_back(*ptr);
            }
            if (!sanitized.empty())
                insertOrReplaceSelection(popup, value, sanitized, maxUndoSteps, outEdited);
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true))
    {
        if (!shift && popup.cursorPosition != popup.selectionAnchor)
            popup.cursorPosition = std::min(popup.cursorPosition, popup.selectionAnchor);
        else
            popup.cursorPosition = ctrl ? previousWordIndex(value, popup.cursorPosition) : previousUtf8Index(value, popup.cursorPosition);
        if (!shift)
            popup.selectionAnchor = popup.cursorPosition;
        popup.lastEditTime = ImGui::GetTime();
        armFilterTokenFromCaret(popup, value);
        updateFilterTokenAnchor(popup, value);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true))
    {
        if (!shift && popup.cursorPosition != popup.selectionAnchor)
            popup.cursorPosition = std::max(popup.cursorPosition, popup.selectionAnchor);
        else
            popup.cursorPosition = ctrl ? nextWordIndex(value, popup.cursorPosition) : nextUtf8Index(value, popup.cursorPosition);
        if (!shift)
            popup.selectionAnchor = popup.cursorPosition;
        popup.lastEditTime = ImGui::GetTime();
        armFilterTokenFromCaret(popup, value);
        updateFilterTokenAnchor(popup, value);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Home, false))
    {
        popup.cursorPosition = 0;
        if (!shift)
            popup.selectionAnchor = 0;
        popup.lastEditTime     = ImGui::GetTime();
        popup.filterTokenStart = 0;
        updateFilterTokenAnchor(popup, value);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_End, false))
    {
        popup.cursorPosition = int(value.size());
        if (!shift)
            popup.selectionAnchor = popup.cursorPosition;
        popup.lastEditTime = ImGui::GetTime();
        armFilterTokenFromCaret(popup, value);
        updateFilterTokenAnchor(popup, value);
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true))
        deleteSelectionOrBackspace(popup, value, maxUndoSteps, ctrl, outEdited);
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, true))
        deleteSelectionOrForwardDelete(popup, value, maxUndoSteps, ctrl, outEdited);

    if (!ctrl && !io.InputQueueCharacters.empty())
    {
        std::string typedText;
        for (int index = 0; index < io.InputQueueCharacters.Size; index++)
        {
            unsigned int codepoint = io.InputQueueCharacters[index];
            if (codepoint >= 32)
                appendUtf8Codepoint(typedText, codepoint);
        }
        if (!typedText.empty())
            insertOrReplaceSelection(popup, value, typedText, maxUndoSteps, outEdited);
    }
}

#pragma endregion

#pragma region Dropdown Picker & Color Wheel

static void splitDropdownLabel(const std::string& rawLabel, std::string& outMainText, std::string& outDescription)
{
    outMainText = rawLabel;
    outDescription.clear();

    std::size_t doubleSpacePos = rawLabel.find("  ");
    if (doubleSpacePos != std::string::npos)
    {
        outMainText = rawLabel.substr(0, doubleSpacePos);
        std::size_t descStart = doubleSpacePos;
        while (descStart < rawLabel.size() && rawLabel[descStart] == ' ')
            descStart++;
        outDescription = rawLabel.substr(descStart);
        return;
    }

    std::size_t parenPos = rawLabel.find(" (");
    if (parenPos != std::string::npos)
    {
        outMainText    = rawLabel.substr(0, parenPos);
        outDescription = rawLabel.substr(parenPos + 1);
    }
}

static bool drawBadgedChipButton(const char* label, const char* badge, ImU32 badgeColor,
    const CuteeColors& colors, float height, float dpiScale, float fixedWidth = 0.0f)
{
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImFont* font         = ImGui::GetFont();
    bool hasBadge        = badge && badge[0];
    float fontSize       = ImGui::GetFontSize();
    float badgeFontSize  = fontSize * 0.80f;
    float badgeTextWidth = hasBadge ? measureBadgeTextWidth(font, badgeFontSize, badge) : 0.0f;
    float badgeWidth     = hasBadge ? (badgeTextWidth + 10.0f * dpiScale) : 0.0f;
    float textWidth      = ImGui::CalcTextSize(label).x;
    float chipWidth      = (fixedWidth > 0.0f) ? fixedWidth : (badgeWidth + textWidth + (hasBadge ? 18.0f : 16.0f) * dpiScale);

    ImVec2 chipMin = ImGui::GetCursorScreenPos();
    ImVec2 chipMax(chipMin.x + chipWidth, chipMin.y + height);
    bool clicked   = ImGui::InvisibleButton("##BadgedChip", ImVec2(chipWidth, height));
    bool isHovered = ImGui::IsItemHovered();

    drawList->AddRectFilled(chipMin, chipMax, vec4ToU32(isHovered ? colors.frameHovered : colors.varChipBg), 5.0f * dpiScale);
    if (isHovered)
        drawList->AddRect(chipMin, chipMax, vec4ToU32(colors.accent), 5.0f * dpiScale, 0, 1.0f);

    float currentX = chipMin.x + 5.0f * dpiScale;
    if (hasBadge)
    {
        float badgeHeight = height - 6.0f * dpiScale;
        ImVec2 badgeMin(currentX, chipMin.y + 3.0f * dpiScale);
        ImVec2 badgeMax(badgeMin.x + badgeWidth, badgeMin.y + badgeHeight);
        drawList->AddRectFilled(badgeMin, badgeMax, badgeColor, 3.0f * dpiScale);
        drawList->AddText(font, badgeFontSize,
                          ImVec2(badgeMin.x + (badgeWidth - badgeTextWidth) * 0.5f,
                                 badgeMin.y + (badgeHeight - badgeFontSize) * 0.5f),
                          hexToU32(0xFFFFFF), badge);
        currentX = badgeMax.x + 5.0f * dpiScale;
    }

    drawList->AddText(ImVec2(currentX, chipMin.y + (height - ImGui::GetTextLineHeight()) * 0.5f),
                      vec4ToU32(colors.varChipText), label);
    return clicked;
}

static bool drawDropdownContent(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, int maxUndoSteps, const VirtualInputStrings& strings,
    const std::vector<TypedSuggestionChip>& typedChips, bool openedThisFrame, bool& outValueEdited)
{
    bool keepOpen  = true;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    bool hasSwatches = std::any_of(field.options.begin(), field.options.end(),
        [](const DropdownOption& option) { return option.hasSwatch; });

    if (hasSwatches && openedThisFrame)
    {
        // Use caller-resolved Color variable swatch when available; otherwise parse literal/preset
        if (!popup.hasInitialColor)
        {
            if (!parseRaylibColorFloats(value, popup.pickedRgba))
            {
                for (const DropdownOption& option : field.options)
                {
                    if (option.value == value && option.hasSwatch)
                    {
                        popup.pickedRgba[0] = option.swatch.r / 255.0f;
                        popup.pickedRgba[1] = option.swatch.g / 255.0f;
                        popup.pickedRgba[2] = option.swatch.b / 255.0f;
                        popup.pickedRgba[3] = option.swatch.a / 255.0f;
                        break;
                    }
                }
            }
        }
        popup.hasInitialColor = false;
        for (int channel = 0; channel < 4; channel++)
            popup.originalRgba[channel] = popup.pickedRgba[channel];
    }

    if (hasSwatches)
    {
        float panelWidth = 286.0f * dpiScale;
        const char* titleText = field.label.empty() ? strings.chooseOption : field.label.c_str();
        ImGui::TextColored(colors.accent, "%s", titleText);
        float switchWidth = ImGui::CalcTextSize(strings.custom).x + 16.0f * dpiScale;
        ImGui::SameLine(panelWidth - switchWidth + ImGui::GetStyle().WindowPadding.x);
        if (ImGui::SmallButton(strings.custom))
        {
            popup.forceKeyboard = true;
            popup.justOpened    = true;
        }

        ImGui::SetNextItemWidth(panelWidth);
        ImGui::ColorPicker4("##CustomRaylibColor", popup.pickedRgba,
            ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_AlphaBar |
            ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_DisplayHex |
            ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview);

        {
            float swatchHeight = 26.0f * dpiScale;
            float boxWidth     = (panelWidth - 26.0f * dpiScale) * 0.5f;
            ImDrawList* drawList = ImGui::GetWindowDrawList();

            ImVec2 oldMin = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##OldColorSwatch", ImVec2(boxWidth, swatchHeight)))
            {
                for (int channel = 0; channel < 4; channel++)
                    popup.pickedRgba[channel] = popup.originalRgba[channel];
            }
            bool oldHovered = ImGui::IsItemHovered();
            ImU32 oldColor = ImGui::ColorConvertFloat4ToU32(
                ImVec4(popup.originalRgba[0], popup.originalRgba[1], popup.originalRgba[2], popup.originalRgba[3]));
            drawList->AddRectFilled(oldMin, ImVec2(oldMin.x + boxWidth, oldMin.y + swatchHeight), oldColor, 4.0f * dpiScale);
            drawList->AddRect(oldMin, ImVec2(oldMin.x + boxWidth, oldMin.y + swatchHeight),
                              vec4ToU32(oldHovered ? colors.accent : colors.border), 4.0f * dpiScale, 0, oldHovered ? 1.8f : 1.0f);
            if (oldHovered)
                ImGui::SetTooltip("%s", strings.resetColorTip);

            ImGui::SameLine(0.0f, 4.0f * dpiScale);
            ImVec2 arrowPos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(18.0f * dpiScale, swatchHeight));
            drawList->AddText(ImVec2(arrowPos.x + 4.0f * dpiScale, arrowPos.y + (swatchHeight - ImGui::GetTextLineHeight()) * 0.5f),
                              vec4ToU32(colors.textDisabled), "->");

            ImGui::SameLine(0.0f, 4.0f * dpiScale);
            ImVec2 newMin = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(boxWidth, swatchHeight));
            ImU32 newColor = ImGui::ColorConvertFloat4ToU32(
                ImVec4(popup.pickedRgba[0], popup.pickedRgba[1], popup.pickedRgba[2], popup.pickedRgba[3]));
            drawList->AddRectFilled(newMin, ImVec2(newMin.x + boxWidth, newMin.y + swatchHeight), newColor, 4.0f * dpiScale);
            drawList->AddRect(newMin, ImVec2(newMin.x + boxWidth, newMin.y + swatchHeight),
                              vec4ToU32(colors.border), 4.0f * dpiScale, 0, 1.0f);
        }

        ImGui::PushStyleColor(ImGuiCol_Button, colors.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.okButtonHovered);
        if (ImGui::Button(strings.applyColor, ImVec2(panelWidth, 28.0f * dpiScale)))
        {
            replaceAllText(popup, value, formatRaylibColorLiteral(popup.pickedRgba), maxUndoSteps, outValueEdited);
            keepOpen = false;
        }
        ImGui::PopStyleColor(2);

        if (!typedChips.empty())
        {
            ImGui::Separator();
            ImGui::TextColored(colors.varChipText, "%s", strings.colors);

            float toggleReserve = 48.0f * dpiScale;
            float rowX          = 0.0f;
            int   shownCount    = 0;
            bool  truncated     = false;
            ImFont* font        = ImGui::GetFont();
            float badgeFontSize = ImGui::GetFontSize() * 0.80f;

            ImGui::PushID("ColorVarChips");
            for (int index = 0; index < int(typedChips.size()); index++)
            {
                const TypedSuggestionChip& chip = typedChips[index];
                bool hasBadge    = !chip.badge.empty();
                float badgeWidth = hasBadge ? (measureBadgeTextWidth(font, badgeFontSize, chip.badge.c_str()) + 10.0f * dpiScale) : 0.0f;
                float chipWidth  = badgeWidth + ImGui::CalcTextSize(chip.name.c_str()).x + (hasBadge ? 18.0f : 16.0f) * dpiScale;

                if (!popup.variablesExpanded)
                {
                    bool isLast = (index + 1 == int(typedChips.size()));
                    float limit = isLast ? panelWidth : (panelWidth - toggleReserve);
                    if (shownCount > 0 && rowX + chipWidth > limit)
                    {
                        truncated = true;
                        break;
                    }
                    if (shownCount > 0)
                        ImGui::SameLine(0.0f, 4.0f * dpiScale);
                }
                else if (shownCount > 0 && rowX + chipWidth < panelWidth)
                {
                    ImGui::SameLine(0.0f, 4.0f * dpiScale);
                }
                else if (shownCount > 0)
                {
                    rowX = 0.0f;
                }

                ImGui::PushID(index);
                if (drawBadgedChipButton(chip.name.c_str(), chip.badge.c_str(), chip.badgeColor, colors, 24.0f * dpiScale, dpiScale))
                {
                    replaceAllText(popup, value, chip.name, maxUndoSteps, outValueEdited);
                    keepOpen = false;
                }
                ImGui::PopID();
                rowX += chipWidth + 4.0f * dpiScale;
                shownCount++;
            }

            if (truncated)
            {
                char moreBuffer[16];
                std::snprintf(moreBuffer, sizeof(moreBuffer), "+%d", int(typedChips.size()) - shownCount);
                ImGui::SameLine(0.0f, 4.0f * dpiScale);
                if (ImGui::Button(moreBuffer, ImVec2(42.0f * dpiScale, 24.0f * dpiScale)))
                    popup.variablesExpanded = true;
            }
            else if (popup.variablesExpanded && int(typedChips.size()) > 2)
            {
                float foldWidth = ImGui::CalcTextSize(strings.foldVars).x + 14.0f * dpiScale;
                if (rowX + foldWidth < panelWidth)
                    ImGui::SameLine(0.0f, 4.0f * dpiScale);
                if (ImGui::Button(strings.foldVars, ImVec2(foldWidth, 24.0f * dpiScale)))
                    popup.variablesExpanded = false;
            }
            ImGui::PopID();
        }

        ImGui::Separator();
        float swatchSize = 22.0f * dpiScale;
        float swatchX    = 0.0f;
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        for (int index = 0; index < int(field.options.size()); index++)
        {
            const DropdownOption& option = field.options[index];
            if (!option.hasSwatch)
                continue;
            if (swatchX > 0.0f && swatchX + swatchSize > panelWidth)
                swatchX = 0.0f;
            else if (swatchX > 0.0f)
                ImGui::SameLine(0.0f, 4.0f * dpiScale);

            ImGui::PushID(index);
            ImVec2 position = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##SwatchBtn", ImVec2(swatchSize, swatchSize)))
            {
                replaceAllText(popup, value, option.value, maxUndoSteps, outValueEdited);
                keepOpen = false;
            }
            bool isHovered  = ImGui::IsItemHovered();
            bool isSelected = (value == option.value);
            drawList->AddRectFilled(position, ImVec2(position.x + swatchSize, position.y + swatchSize),
                                    IM_COL32(option.swatch.r, option.swatch.g, option.swatch.b, option.swatch.a), 4.0f * dpiScale);
            drawList->AddRect(position, ImVec2(position.x + swatchSize, position.y + swatchSize),
                              (isHovered || isSelected) ? vec4ToU32(colors.accent) : vec4ToU32(colors.border),
                              4.0f * dpiScale, 0, (isHovered || isSelected) ? 2.0f : 1.0f);
            if (isHovered)
                ImGui::SetTooltip("%s", option.label.c_str());
            ImGui::PopID();
            swatchX += swatchSize + 4.0f * dpiScale;
        }
        return keepOpen;
    }

    // Standard auto-sized, column-aligned dropdown list
    struct FilteredOption { int index; std::string mainText; std::string description; };
    std::vector<FilteredOption> visibleOptions;
    float rowHeight   = ImGui::GetFrameHeight();
    float leftPadding = 10.0f * dpiScale;
    float columnGap   = 16.0f * dpiScale;
    float rightPad    = 14.0f * dpiScale;
    float maxMainW    = 0.0f;
    float maxDescW    = 0.0f;

    for (int index = 0; index < int(field.options.size()); index++)
    {
        const DropdownOption& option = field.options[index];
        if (!containsIgnoreCase(option.label, popup.searchFilter) &&
            !containsIgnoreCase(option.value, popup.searchFilter))
        {
            continue;
        }

        FilteredOption filtered{ index, "", "" };
        splitDropdownLabel(option.label, filtered.mainText, filtered.description);
        maxMainW = std::max(maxMainW, ImGui::CalcTextSize(filtered.mainText.c_str()).x);
        if (!filtered.description.empty())
            maxDescW = std::max(maxDescW, ImGui::CalcTextSize(filtered.description.c_str()).x);
        visibleOptions.push_back(std::move(filtered));
    }

    const char* titleText = field.label.empty() ? strings.chooseOption : field.label.c_str();
    float headerMinWidth  = ImGui::CalcTextSize(titleText).x + ImGui::CalcTextSize(strings.custom).x + 36.0f * dpiScale;
    float contentWidth    = leftPadding + maxMainW + (maxDescW > 0.0f ? (columnGap + maxDescW) : 0.0f) + rightPad;
    float popupWidth      = std::clamp(std::max(contentWidth, headerMinWidth), 180.0f * dpiScale, 440.0f * dpiScale);

    ImGui::TextColored(colors.accent, "%s", titleText);
    float switchWidth = ImGui::CalcTextSize(strings.custom).x + 16.0f * dpiScale;
    ImGui::SameLine(popupWidth - switchWidth + ImGui::GetStyle().WindowPadding.x);
    if (ImGui::SmallButton(strings.custom))
    {
        popup.forceKeyboard = true;
        popup.justOpened    = true;
    }

    if (field.options.size() > 6 || !popup.searchFilter.empty())
    {
        ImGui::SetNextItemWidth(popupWidth);
        ImGui::InputTextWithHint("##DropdownSearch", strings.filter, &popup.searchFilter);
    }

    float itemStep      = rowHeight + 2.0f * dpiScale;
    float desiredHeight = float(visibleOptions.size()) * itemStep + 4.0f * dpiScale;
    float scrollHeight  = std::min(260.0f * dpiScale, std::max(rowHeight + 4.0f * dpiScale, desiredHeight));
    float scrollWidth   = popupWidth + ((desiredHeight > 260.0f * dpiScale) ? ImGui::GetStyle().ScrollbarSize : 0.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 2.0f * dpiScale));
    ImGui::BeginChild("##DropdownScroll", ImVec2(scrollWidth, scrollHeight), false);
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    for (const FilteredOption& filtered : visibleOptions)
    {
        const DropdownOption& option = field.options[filtered.index];
        ImGui::PushID(filtered.index);

        bool selected = (value == option.value);
        if (selected)
            ImGui::PushStyleColor(ImGuiCol_Header, colors.frameHovered);

        ImVec2 rowMin = ImGui::GetCursorScreenPos();
        if (ImGui::Selectable("##OptRow", selected, ImGuiSelectableFlags_None, ImVec2(0.0f, rowHeight)))
        {
            replaceAllText(popup, value, option.value, maxUndoSteps, outValueEdited);
            keepOpen = false;
        }
        if (selected)
            ImGui::PopStyleColor();

        float textY = rowMin.y + (rowHeight - ImGui::GetTextLineHeight()) * 0.5f;
        float mainX = rowMin.x + leftPadding;
        drawList->AddText(ImVec2(mainX, textY), vec4ToU32(colors.textPrimary), filtered.mainText.c_str());
        if (!filtered.description.empty())
            drawList->AddText(ImVec2(mainX + maxMainW + columnGap, textY), vec4ToU32(colors.textDisabled), filtered.description.c_str());

        ImGui::PopID();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    return keepOpen;
}

#pragma endregion

#pragma region Calculator Keypad

static bool currentTokenHasDecimalDot(const std::string& value, int selectionMin, int selectionMax)
{
    int leftBound = selectionMin;
    while (leftBound > 0 && (std::isdigit(static_cast<unsigned char>(value[leftBound - 1])) || value[leftBound - 1] == '.'))
        leftBound--;

    int rightBound = selectionMax;
    while (rightBound < int(value.size()) && (std::isdigit(static_cast<unsigned char>(value[rightBound])) || value[rightBound] == '.'))
        rightBound++;

    return (value.substr(leftBound, selectionMin - leftBound).find('.') != std::string::npos) ||
           (value.substr(selectionMax, rightBound - selectionMax).find('.') != std::string::npos);
}

static void toggleSignSmart(FieldPopupState& popup, std::string& value, int maxUndoSteps, bool& outValueEdited)
{
    pushTextUndoSnapshot(popup, value, maxUndoSteps);

    if (value.empty())
    {
        value = "-";
        popup.cursorPosition = popup.selectionAnchor = 1;
    }
    else if (value.size() >= 3 && value.starts_with("-(") && value.back() == ')')
    {
        value = value.substr(2, value.size() - 3);
        popup.cursorPosition = popup.selectionAnchor = int(value.size());
    }
    else
    {
        std::size_t scanStart = (value[0] == '-' || value[0] == '+') ? 1 : 0;
        bool hasInfixOperator = false;
        for (std::size_t index = scanStart; index < value.size(); index++)
        {
            char ch = value[index];
            if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == '%' || ch == ' ')
            {
                hasInfixOperator = true;
                break;
            }
        }

        if (hasInfixOperator)
        {
            value = "-(" + value + ")";
            popup.cursorPosition = popup.selectionAnchor = int(value.size());
        }
        else if (value[0] == '-')
        {
            value.erase(0, 1);
            popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition - 1);
            popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor - 1);
        }
        else
        {
            value.insert(value.begin(), '-');
            popup.cursorPosition  = clampToUtf8Boundary(value, popup.cursorPosition + 1);
            popup.selectionAnchor = clampToUtf8Boundary(value, popup.selectionAnchor + 1);
        }
    }

    popup.lastEditTime = ImGui::GetTime();
    outValueEdited = true;
}

static bool drawCalculatorKeypad(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, int maxUndoSteps, const std::vector<TypedSuggestionChip>& typedChips,
    const VirtualInputStrings& strings, bool& outValueEdited)
{
    bool keepOpen  = true;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;

    ImGui::TextColored(colors.accent, "%s", field.label.empty() ? strings.number : field.label.c_str());
    float abcWidth = ImGui::CalcTextSize("abc").x + 16.0f * dpiScale;
    ImGui::SameLine(std::max(140.0f * dpiScale, 196.0f * dpiScale - abcWidth));
    if (ImGui::SmallButton("abc"))
    {
        popup.forceKeyboard = true;
        popup.justOpened    = true;
    }

    float varsPaneWidth = 0.0f;
    if (!typedChips.empty())
    {
        ImFont* font        = ImGui::GetFont();
        float badgeFontSize = ImGui::GetFontSize() * 0.80f;
        float maxChipWidth  = ImGui::CalcTextSize(getChipHeaderLabel(field, strings)).x + 12.0f * dpiScale;
        for (const TypedSuggestionChip& chip : typedChips)
        {
            float badgeWidth = !chip.badge.empty() ? (measureBadgeTextWidth(font, badgeFontSize, chip.badge.c_str()) + 10.0f * dpiScale) : 0.0f;
            maxChipWidth = std::max(maxChipWidth, badgeWidth + ImGui::CalcTextSize(chip.name.c_str()).x + 22.0f * dpiScale);
        }
        varsPaneWidth = std::clamp(maxChipWidth + 10.0f * dpiScale, 118.0f * dpiScale, 230.0f * dpiScale);
    }

    float readoutWidth = typedChips.empty()
        ? (196.0f * dpiScale)
        : (196.0f * dpiScale + ImGui::GetStyle().ItemSpacing.x + varsPaneWidth);

    ReadoutStyle readoutStyle;
    readoutStyle.paddingX          = 8.0f * dpiScale;
    readoutStyle.backgroundColor   = vec4ToU32(colors.readoutBg);
    readoutStyle.borderColor       = vec4ToU32(colors.border);
    readoutStyle.activeBorderColor = vec4ToU32(colors.accent);
    readoutStyle.textColor         = vec4ToU32(colors.calcReadoutText);
    readoutStyle.selectionColor    = vec4ToU32(colors.pillSelectionBg);
    readoutStyle.caretColor        = vec4ToU32(colors.pillCaret);
    readoutStyle.placeholderColor  = vec4ToU32(withAlpha(colors.textDisabled, 0.60f));
    readoutStyle.emptyPlaceholder  = "0";

    bool readoutHovered = false;
    bool readoutActive  = false;
    drawInteractiveReadout(popup, "##CalcReadout", ImVec2(readoutWidth, 32.0f * dpiScale), value,
                           popup.readoutScrollX, readoutStyle, readoutHovered, readoutActive);
    popup.draggingSelection = readoutActive;

    float keyWidth  = 44.0f * dpiScale;
    float keyHeight = 34.0f * dpiScale;

    ImGui::BeginGroup();
    const char* rows[4][4] = {
        { "7", "8", "9", "<-" },
        { "4", "5", "6", "C" },
        { "1", "2", "3", "+/-" },
        { "0", ".", "-", strings.ok }
    };

    for (int row = 0; row < 4; row++)
    {
        for (int col = 0; col < 4; col++)
        {
            if (col > 0)
                ImGui::SameLine();

            const char* key = rows[row][col];
            bool isOk     = (row == 3 && col == 3);
            bool isClear  = (row == 1 && col == 3);
            bool isDelete = (row == 0 && col == 3);

            int pushedColors = 0;
            if (isOk)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, colors.okButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.okButtonHovered);
                pushedColors = 2;
            }
            else if (isClear || isDelete)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
                pushedColors = 2;
            }

            if (ImGui::Button(key, ImVec2(keyWidth, keyHeight)))
            {
                if (isOk)
                    keepOpen = false;
                else if (isClear)
                    replaceAllText(popup, value, "", maxUndoSteps, outValueEdited);
                else if (isDelete)
                    deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
                else if (row == 2 && col == 3)
                    toggleSignSmart(popup, value, maxUndoSteps, outValueEdited);
                else if (row == 3 && col == 1)
                {
                    int selectionMin = std::min(popup.cursorPosition, popup.selectionAnchor);
                    int selectionMax = std::max(popup.cursorPosition, popup.selectionAnchor);
                    if (!currentTokenHasDecimalDot(value, selectionMin, selectionMax))
                        insertOrReplaceSelection(popup, value, ".", maxUndoSteps, outValueEdited);
                }
                else
                {
                    insertOrReplaceSelection(popup, value, key, maxUndoSteps, outValueEdited);
                }
            }

            if (pushedColors > 0)
                ImGui::PopStyleColor(pushedColors);
        }
    }
    ImGui::EndGroup();

    if (!typedChips.empty())
    {
        std::string filterQuery = getActiveAutocompleteQuery(popup, value);
        std::vector<TypedSuggestionChip> visibleChips;
        for (const TypedSuggestionChip& chip : typedChips)
        {
            if (filterQuery.empty() || containsIgnoreCase(chip.name, filterQuery))
                visibleChips.push_back(chip);
        }

        ImGui::SameLine();
        ImGui::BeginChild("##CalcVarsList", ImVec2(varsPaneWidth, keyHeight * 4.0f + ImGui::GetStyle().ItemSpacing.y * 3.0f), false);
        ImGui::TextColored(colors.varChipText, "%s", getChipHeaderLabel(field, strings));

        if (visibleChips.empty())
        {
            ImGui::TextDisabled("%s", strings.noMatch);
        }
        else
        {
            constexpr int kMaxCollapsed = 3;
            bool needToggle = (int(visibleChips.size()) > kMaxCollapsed) && filterQuery.empty();
            int showCount   = (!popup.variablesExpanded && needToggle) ? kMaxCollapsed : int(visibleChips.size());
            float chipWidth = std::max(60.0f * dpiScale, ImGui::GetContentRegionAvail().x);

            ImGui::PushID("CalcVars");
            for (int index = 0; index < showCount; index++)
            {
                const TypedSuggestionChip& chip = visibleChips[index];
                ImGui::PushID(index);
                if (drawBadgedChipButton(chip.name.c_str(), chip.badge.c_str(), chip.badgeColor, colors, 26.0f * dpiScale, dpiScale, chipWidth))
                    applyChipAutocomplete(popup, value, chip.name, maxUndoSteps, outValueEdited);
                ImGui::PopID();
            }

            if (needToggle)
            {
                if (!popup.variablesExpanded)
                {
                    char moreBuffer[16];
                    std::snprintf(moreBuffer, sizeof(moreBuffer), "+%d", int(visibleChips.size()) - showCount);
                    if (ImGui::Button(moreBuffer, ImVec2(chipWidth, 24.0f * dpiScale)))
                        popup.variablesExpanded = true;
                }
                else if (ImGui::Button(strings.foldVars, ImVec2(chipWidth, 24.0f * dpiScale)))
                {
                    popup.variablesExpanded = false;
                }
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    }

    return keepOpen;
}

#pragma endregion

#pragma region Floating EN/RU Keyboard

static bool drawCuteKeyboard(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, int maxUndoSteps, const std::vector<TypedSuggestionChip>& typedChips,
    const VirtualInputStrings& strings, bool& outValueEdited)
{
    bool keepOpen  = true;
    float dpiScale = ImGui::GetStyle().FontScaleDpi;
    constexpr float kBaseWidth = 404.0f;

    ImGui::TextColored(colors.accent, "%s", field.label.empty() ? strings.keyboard : field.label.c_str());

    if (field.kind == FieldKind::Number || field.kind == FieldKind::Dropdown)
    {
        const char* backLabel = (field.kind == FieldKind::Number) ? strings.numPad : strings.options;
        float backWidth = ImGui::CalcTextSize(backLabel).x + 16.0f * dpiScale;
        ImGui::SameLine(std::max(240.0f * dpiScale, kBaseWidth * dpiScale - backWidth));
        if (ImGui::SmallButton(backLabel))
            popup.forceKeyboard = false;
    }

    ReadoutStyle readoutStyle;
    readoutStyle.paddingX          = 8.0f * dpiScale;
    readoutStyle.backgroundColor   = vec4ToU32(colors.readoutBg);
    readoutStyle.borderColor       = vec4ToU32(colors.border);
    readoutStyle.activeBorderColor = vec4ToU32(colors.accent);
    readoutStyle.textColor         = vec4ToU32(colors.readoutText);
    readoutStyle.selectionColor    = vec4ToU32(colors.pillSelectionBg);
    readoutStyle.caretColor        = vec4ToU32(colors.pillCaret);

    bool readoutHovered = false;
    bool readoutActive  = false;
    drawInteractiveReadout(popup, "##KbPreview", ImVec2(kBaseWidth * dpiScale, 32.0f * dpiScale), value,
                           popup.readoutScrollX, readoutStyle, readoutHovered, readoutActive);
    popup.draggingSelection = readoutActive;

    // Single-line foldable type-badged autocomplete chips
    if (!typedChips.empty() && field.suggest != "none")
    {
        std::string filterQuery = getActiveAutocompleteQuery(popup, value);
        std::vector<TypedSuggestionChip> visibleChips;
        for (const TypedSuggestionChip& chip : typedChips)
        {
            if (filterQuery.empty() || containsIgnoreCase(chip.name, filterQuery))
                visibleChips.push_back(chip);
        }

        if (visibleChips.empty())
        {
            ImGui::Dummy(ImVec2(1.0f, 25.0f * dpiScale));
        }
        else
        {
            float maxRowWidth   = kBaseWidth * dpiScale;
            float toggleReserve = 48.0f * dpiScale;
            float rowX          = 0.0f;
            int   shownCount    = 0;
            bool  truncated     = false;
            ImFont* font        = ImGui::GetFont();
            float badgeFontSize = ImGui::GetFontSize() * 0.80f;

            ImGui::PushID("KbVars");
            for (int index = 0; index < int(visibleChips.size()); index++)
            {
                const TypedSuggestionChip& chip = visibleChips[index];
                bool hasBadge    = !chip.badge.empty();
                float badgeWidth = hasBadge ? (measureBadgeTextWidth(font, badgeFontSize, chip.badge.c_str()) + 10.0f * dpiScale) : 0.0f;
                float chipWidth  = badgeWidth + ImGui::CalcTextSize(chip.name.c_str()).x + (hasBadge ? 18.0f : 16.0f) * dpiScale;

                if (!popup.variablesExpanded && filterQuery.empty())
                {
                    bool isLast = (index + 1 == int(visibleChips.size()));
                    float limit = isLast ? maxRowWidth : (maxRowWidth - toggleReserve);
                    if (shownCount > 0 && rowX + chipWidth > limit)
                    {
                        truncated = true;
                        break;
                    }
                    if (shownCount > 0)
                        ImGui::SameLine(0.0f, 5.0f * dpiScale);
                }
                else if (shownCount > 0 && rowX + chipWidth < maxRowWidth)
                {
                    ImGui::SameLine(0.0f, 5.0f * dpiScale);
                }
                else if (shownCount > 0)
                {
                    rowX = 0.0f;
                }

                ImGui::PushID(index);
                if (drawBadgedChipButton(chip.name.c_str(), chip.badge.c_str(), chip.badgeColor, colors, 25.0f * dpiScale, dpiScale))
                {
                    if (field.kind == FieldKind::Variable)
                    {
                        replaceAllText(popup, value, chip.name, maxUndoSteps, outValueEdited);
                        keepOpen = false;
                    }
                    else
                    {
                        applyChipAutocomplete(popup, value, chip.name, maxUndoSteps, outValueEdited);
                    }
                }
                ImGui::PopID();
                rowX += chipWidth + 5.0f * dpiScale;
                shownCount++;
            }

            if (truncated)
            {
                char moreBuffer[16];
                std::snprintf(moreBuffer, sizeof(moreBuffer), "+%d", int(visibleChips.size()) - shownCount);
                ImGui::SameLine(0.0f, 5.0f * dpiScale);
                if (ImGui::Button(moreBuffer, ImVec2(42.0f * dpiScale, 25.0f * dpiScale)))
                    popup.variablesExpanded = true;
            }
            else if (popup.variablesExpanded && int(visibleChips.size()) > 2)
            {
                float foldWidth = ImGui::CalcTextSize(strings.foldVars).x + 14.0f * dpiScale;
                if (rowX + foldWidth < maxRowWidth)
                    ImGui::SameLine(0.0f, 5.0f * dpiScale);
                if (ImGui::Button(strings.foldVars, ImVec2(foldWidth, 25.0f * dpiScale)))
                    popup.variablesExpanded = false;
            }
            ImGui::PopID();
        }
    }

    float keyHeight = 30.0f * dpiScale;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f * dpiScale, 4.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2.0f * dpiScale, 0.0f));

    bool physicalShift  = ImGui::GetIO().KeyShift;
    bool effectiveUpper = (popup.capsLock != (popup.keyboardShift || physicalShift));

    auto drawShiftButton = [&](float width) {
        bool wasCaps  = popup.capsLock;
        bool wasShift = (popup.keyboardShift || physicalShift);
        std::string shiftLabel = std::string(wasCaps ? strings.caps : strings.shift) + "##ShiftKey";

        int pushedColors = 0;
        if (wasCaps)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, colors.capsBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.capsHovered);
            ImGui::PushStyleColor(ImGuiCol_Text, colors.capsText);
            pushedColors = 3;
        }
        else if (wasShift)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, colors.shiftActiveBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.shiftActiveHovered);
            ImGui::PushStyleColor(ImGuiCol_Text, hexToVec4(0xFFFFFF));
            pushedColors = 3;
        }

        bool clicked      = ImGui::Button(shiftLabel.c_str(), ImVec2(width, keyHeight));
        bool hovered      = ImGui::IsItemHovered();
        bool doubleClick  = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        if (pushedColors > 0)
            ImGui::PopStyleColor(pushedColors);

        if (hovered)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * dpiScale, 6.0f * dpiScale));
            ImGui::SetTooltip("%s", strings.shiftTip);
            ImGui::PopStyleVar();
        }

        if (doubleClick)
        {
            popup.capsLock      = true;
            popup.keyboardShift = false;
        }
        else if (clicked)
        {
            if (popup.capsLock)
            {
                popup.capsLock      = false;
                popup.keyboardShift = false;
            }
            else
            {
                popup.keyboardShift = !popup.keyboardShift;
            }
        }
    };

    if (!popup.keyboardSymbols)
    {
        static const char* kDigitRow[11] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "<-" };
        for (int index = 0; index < 11; index++)
        {
            if (index > 0)
                ImGui::SameLine();
            bool isDelete = (index == 10);
            if (isDelete)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
            }
            if (ImGui::Button(kDigitRow[index], ImVec2((isDelete ? 50.0f : 32.0f) * dpiScale, keyHeight)))
            {
                if (isDelete)
                    deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
                else
                    insertOrReplaceSelection(popup, value, kDigitRow[index], maxUndoSteps, outValueEdited);
            }
            if (isDelete)
                ImGui::PopStyleColor(2);
        }

        if (!popup.keyboardRussian)
        {
            static const char* kEnLower[3][10] = {
                { "q", "w", "e", "r", "t", "y", "u", "i", "o", "p" },
                { "a", "s", "d", "f", "g", "h", "j", "k", "l", "_" },
                { "z", "x", "c", "v", "b", "n", "m", ".", ",", "-" }
            };
            static const char* kEnUpper[3][10] = {
                { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P" },
                { "A", "S", "D", "F", "G", "H", "J", "K", "L", "_" },
                { "Z", "X", "C", "V", "B", "N", "M", "!", "?", ":" }
            };
            float keyWidth = 34.0f * dpiScale;

            for (int row = 0; row < 3; row++)
            {
                if (row == 2)
                {
                    drawShiftButton(52.0f * dpiScale);
                    ImGui::SameLine();
                }
                for (int col = 0; col < 10; col++)
                {
                    if (col > 0)
                        ImGui::SameLine();
                    const char* label = effectiveUpper ? kEnUpper[row][col] : kEnLower[row][col];
                    float thisWidth = (row == 2) ? (31.5f * dpiScale) : keyWidth;
                    if (ImGui::Button(label, ImVec2(thisWidth, keyHeight)))
                    {
                        insertOrReplaceSelection(popup, value, label, maxUndoSteps, outValueEdited);
                        popup.keyboardShift = false;
                    }
                }
            }
        }
        else
        {
            static const char* kRuLower[2][12] = {
                { "й", "ц", "у", "к", "е", "н", "г", "ш", "щ", "з", "х", "ъ" },
                { "ф", "ы", "в", "а", "п", "р", "о", "л", "д", "ж", "э", "ё" }
            };
            static const char* kRuUpper[2][12] = {
                { "Й", "Ц", "У", "К", "Е", "Н", "Г", "Ш", "Щ", "З", "Х", "Ъ" },
                { "Ф", "Ы", "В", "А", "П", "Р", "О", "Л", "Д", "Ж", "Э", "Ё" }
            };
            static const char* kRuBottomLower[10] = { "я", "ч", "с", "м", "и", "т", "ь", "б", "ю", "." };
            static const char* kRuBottomUpper[10] = { "Я", "Ч", "С", "М", "И", "Т", "Ь", "Б", "Ю", "," };

            for (int row = 0; row < 2; row++)
            {
                for (int col = 0; col < 12; col++)
                {
                    if (col > 0)
                        ImGui::SameLine();
                    const char* label = effectiveUpper ? kRuUpper[row][col] : kRuLower[row][col];
                    if (ImGui::Button(label, ImVec2(30.5f * dpiScale, keyHeight)))
                    {
                        insertOrReplaceSelection(popup, value, label, maxUndoSteps, outValueEdited);
                        popup.keyboardShift = false;
                    }
                }
            }

            drawShiftButton(52.0f * dpiScale);
            for (int col = 0; col < 10; col++)
            {
                ImGui::SameLine();
                const char* label = effectiveUpper ? kRuBottomUpper[col] : kRuBottomLower[col];
                if (ImGui::Button(label, ImVec2(31.5f * dpiScale, keyHeight)))
                {
                    insertOrReplaceSelection(popup, value, label, maxUndoSteps, outValueEdited);
                    popup.keyboardShift = false;
                }
            }
        }
    }
    else
    {
        static const char* kSymbolRows[4][10] = {
            { "!", "@", "#", "$", "%", "^", "&", "*", "(", ")" },
            { "[", "]", "{", "}", "<", ">", "=", "+", "-", "/" },
            { ";", ":", "'", "\"", "\\", "|", "~", "`", "_", "." },
            { "==", "!=", "<=", ">=", "&&", "||", "->", "::", "()", "<-" }
        };

        for (int row = 0; row < 4; row++)
        {
            for (int col = 0; col < 10; col++)
            {
                if (col > 0)
                    ImGui::SameLine();
                const char* symbol = kSymbolRows[row][col];
                bool isDelete = (row == 3 && col == 9);
                if (isDelete)
                {
                    ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
                }
                if (ImGui::Button(symbol, ImVec2(37.0f * dpiScale, keyHeight)))
                {
                    if (isDelete)
                        deleteSelectionOrBackspace(popup, value, maxUndoSteps, false, outValueEdited);
                    else
                        insertOrReplaceSelection(popup, value, symbol, maxUndoSteps, outValueEdited);
                }
                if (isDelete)
                    ImGui::PopStyleColor(2);
            }
        }
    }

    // Bottom utility row: [!@# / ABC] [EN / RU] [Clear] [Space] [OK]
    bool wasSymbols = popup.keyboardSymbols;
    if (wasSymbols)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, colors.toggleActiveBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.toggleActiveHovered);
    }
    if (ImGui::Button(wasSymbols ? "ABC" : "!@#", ImVec2(48.0f * dpiScale, keyHeight)))
        popup.keyboardSymbols = !popup.keyboardSymbols;
    if (wasSymbols)
        ImGui::PopStyleColor(2);

    ImGui::SameLine();
    bool wasRussian = popup.keyboardRussian && !popup.keyboardSymbols;
    if (wasRussian)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, colors.toggleActiveBg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.toggleActiveHovered);
    }
    if (ImGui::Button(popup.keyboardRussian ? "RU##KbLang" : "EN##KbLang", ImVec2(40.0f * dpiScale, keyHeight)))
    {
        popup.keyboardRussian = !popup.keyboardRussian;
        popup.keyboardSymbols = false;
    }
    if (wasRussian)
        ImGui::PopStyleColor(2);

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, colors.dangerButton);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.dangerButtonHovered);
    if (ImGui::Button(strings.clear, ImVec2(68.0f * dpiScale, keyHeight)))
        replaceAllText(popup, value, "", maxUndoSteps, outValueEdited);
    ImGui::PopStyleColor(2);

    ImGui::SameLine();
    if (ImGui::Button(strings.space, ImVec2(146.0f * dpiScale, keyHeight)))
        insertOrReplaceSelection(popup, value, " ", maxUndoSteps, outValueEdited);

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, colors.okButton);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.okButtonHovered);
    if (ImGui::Button(strings.ok, ImVec2(84.0f * dpiScale, keyHeight)))
        keepOpen = false;
    ImGui::PopStyleColor(2);

    ImGui::PopStyleVar(2);
    return keepOpen;
}

#pragma endregion

#pragma region Public Entry Point

bool drawFloatingFieldPopup(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const CuteeColors& colors, bool mouseInputsEnabled, int maxUndoSteps, bool& outValueEdited,
    const VirtualInputStrings& strings, const std::vector<TypedSuggestionChip>& typedChips)
{
    outValueEdited = false;

    bool isDropdown = (field.kind == FieldKind::Dropdown && !popup.forceKeyboard);
    if (!isDropdown && !mouseInputsEnabled)
    {
        popup.windowHovered     = false;
        popup.draggingSelection = false;
        popup.popupMin          = {};
        popup.popupMax          = {};
        return true;
    }

    bool openedThisFrame = popup.justOpened;
    if (popup.justOpened)
    {
        if (!popup.layoutInitialized)
        {
            popup.keyboardRussian   = strings.defaultRussianLayout;
            popup.layoutInitialized = true;
        }

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        float dpiScale = ImGui::GetStyle().FontScaleDpi;
        float estimatedWidth = (isDropdown ? 286.0f : ((field.kind == FieldKind::Number && !popup.forceKeyboard) ? 330.0f : 424.0f)) * dpiScale;
        float estimatedHeight = 265.0f * dpiScale;

        ImVec2 position(popup.anchorMin.x, popup.anchorMax.y + 6.0f);
        if (popup.placeBesidePanel && popup.avoidRect.z > popup.avoidRect.x)
        {
            float workRight  = viewport->WorkPos.x + viewport->WorkSize.x;
            float rightSpace = workRight - (popup.avoidRect.z + 8.0f * dpiScale);
            float leftSpace  = (popup.avoidRect.x - 8.0f * dpiScale) - viewport->WorkPos.x;

            if (rightSpace >= estimatedWidth || rightSpace >= leftSpace)
                position.x = popup.avoidRect.z + 8.0f * dpiScale;
            else
                position.x = popup.avoidRect.x - estimatedWidth - 8.0f * dpiScale;

            position.y = popup.anchorMin.y;
        }

        if (position.x + estimatedWidth > viewport->WorkPos.x + viewport->WorkSize.x - 8.0f)
            position.x = viewport->WorkPos.x + viewport->WorkSize.x - estimatedWidth - 8.0f;
        if (position.y + estimatedHeight > viewport->WorkPos.y + viewport->WorkSize.y - 8.0f)
            position.y = popup.placeBesidePanel
                ? std::max(viewport->WorkPos.y + 8.0f, viewport->WorkPos.y + viewport->WorkSize.y - estimatedHeight - 8.0f)
                : std::max(viewport->WorkPos.y + 8.0f, popup.anchorMin.y - estimatedHeight - 6.0f);
        position.x = std::max(viewport->WorkPos.x + 8.0f, position.x);
        position.y = std::max(viewport->WorkPos.y + 8.0f, position.y);

        ImGui::SetNextWindowPos(position, ImGuiCond_Always);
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
        ImVec2 windowSize = ImGui::GetWindowSize();
        popup.popupMax = ImVec2(popup.popupMin.x + windowSize.x, popup.popupMin.y + windowSize.y);

        if (isDropdown)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                (!openedThisFrame && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))))
            {
                keepOpen = false;
            }
            else
            {
                keepOpen = drawDropdownContent(popup, field, value, colors, maxUndoSteps, strings, typedChips, openedThisFrame, outValueEdited);
            }
        }
        else if (field.kind == FieldKind::Number && !popup.forceKeyboard)
        {
            keepOpen = drawCalculatorKeypad(popup, field, value, colors, maxUndoSteps, typedChips, strings, outValueEdited);
        }
        else
        {
            keepOpen = drawCuteKeyboard(popup, field, value, colors, maxUndoSteps, typedChips, strings, outValueEdited);
        }

        bool hoveredWindow = ImGui::IsWindowHovered(
            ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        popup.windowHovered = hoveredWindow || popup.draggingSelection;
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    return keepOpen;
}

#pragma endregion