#include "VirtualInputs.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <imgui_stdlib.h>

#pragma region Hex & Text Helpers

static constexpr ImVec4 hexVec4(Uint32 rgb, float alpha = 1.0f)
{
    return ImVec4(
        ((rgb >> 16) & 0xFF) / 255.0f,
        ((rgb >> 8) & 0xFF) / 255.0f,
        (rgb & 0xFF) / 255.0f,
        alpha
    );
}

static constexpr ImU32 hexU32(Uint32 rgb, Uint8 alpha = 0xFF)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}

static bool containsIgnoreCase(const std::string& text, const std::string& query)
{
    if (query.empty())
        return true;

    auto it = std::search(
        text.begin(), text.end(),
        query.begin(), query.end(),
        [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); }
    );
    return it != text.end();
}

// Inserts `chunk` at the caret, or replaces ONLY the mouse-selected characters :D
static void insertOrReplaceSelection(FieldPopupState& popup, std::string& value, const std::string& chunk, bool& outValueEdited)
{
    int len = int(value.size());
    popup.cursorPos = std::clamp(popup.cursorPos, 0, len);
    popup.selAnchor = std::clamp(popup.selAnchor, 0, len);

    int selMin = std::min(popup.cursorPos, popup.selAnchor);
    int selMax = std::max(popup.cursorPos, popup.selAnchor);

    value.replace(selMin, selMax - selMin, chunk);
    popup.cursorPos = selMin + int(chunk.size());
    popup.selAnchor = popup.cursorPos;
    outValueEdited = true;
}

// Deletes the mouse-selected characters, or 1 UTF-8 character right before the caret
static void deleteSelectionOrBackspace(FieldPopupState& popup, std::string& value, bool& outValueEdited)
{
    int len = int(value.size());
    popup.cursorPos = std::clamp(popup.cursorPos, 0, len);
    popup.selAnchor = std::clamp(popup.selAnchor, 0, len);

    if (popup.cursorPos != popup.selAnchor)
    {
        int selMin = std::min(popup.cursorPos, popup.selAnchor);
        int selMax = std::max(popup.cursorPos, popup.selAnchor);
        value.erase(selMin, selMax - selMin);
        popup.cursorPos = selMin;
        popup.selAnchor = selMin;
        outValueEdited = true;
        return;
    }

    if (popup.cursorPos <= 0)
        return;

    int prev = popup.cursorPos - 1;
    while (prev > 0 && (static_cast<unsigned char>(value[prev]) & 0xC0) == 0x80)
        prev--;
    value.erase(prev, popup.cursorPos - prev);
    popup.cursorPos = prev;
    popup.selAnchor = prev;
    outValueEdited = true;
}

// Finds the closest UTF-8 character boundary to a local X pixel position inside the readout box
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
        i++;
        while (i < len && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80)
            i++;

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

// Interactive mouse readout box: click between letters to place caret, drag to select, double-click to select all :3
static void drawInteractiveReadout(FieldPopupState& popup, const char* id, float boxW, float boxH,
    std::string& value, ImU32 textCol, const char* emptyPlaceholder)
{
    if (popup.cursorPos < 0)
    {
        popup.cursorPos = int(value.size());
        popup.selAnchor = popup.cursorPos;
    }
    popup.cursorPos = std::clamp(popup.cursorPos, 0, int(value.size()));
    popup.selAnchor = std::clamp(popup.selAnchor, 0, int(value.size()));

    ImFont* font = ImGui::GetFont();
    float fontSize = ImGui::GetFontSize();
    float padX = 8.0f * ImGui::GetStyle().FontScaleDpi;
    float visibleW = std::max(20.0f, boxW - padX * 2.0f);

    auto measurePrefix = [&](int pos) -> float {
        if (!font || pos <= 0)
            return 0.0f;
        pos = std::clamp(pos, 0, int(value.size()));
        return font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, value.c_str(), value.c_str() + pos).x;
        };

    float cursorLocalX = measurePrefix(popup.cursorPos);
    if (cursorLocalX - popup.readoutScrollX > visibleW)
        popup.readoutScrollX = cursorLocalX - visibleW;
    if (cursorLocalX - popup.readoutScrollX < 0.0f)
        popup.readoutScrollX = cursorLocalX;
    popup.readoutScrollX = std::max(0.0f, popup.readoutScrollX);

    ImVec2 pMin = ImGui::GetCursorScreenPos();
    ImVec2 pMax(pMin.x + boxW, pMin.y + boxH);
    ImGui::InvisibleButton(id, ImVec2(boxW, boxH));

    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    popup.draggingSelection = active;

    if (hovered)
        ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);

    if (ImGui::IsItemActivated())
    {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            popup.selAnchor = 0;
            popup.cursorPos = int(value.size());
        }
        else
        {
            float relX = ImGui::GetIO().MousePos.x - (pMin.x + padX) + popup.readoutScrollX;
            int idx = findCharIndexAtX(font, fontSize, value, relX);
            popup.cursorPos = idx;
            popup.selAnchor = idx;
        }
    }
    else if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
    {
        float relX = ImGui::GetIO().MousePos.x - (pMin.x + padX) + popup.readoutScrollX;
        popup.cursorPos = findCharIndexAtX(font, fontSize, value, relX);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pMin, pMax, hexU32(0x000040), 4.0f);
    dl->AddRect(pMin, pMax, (hovered || active) ? hexU32(0x00FFFF) : hexU32(0x002060), 4.0f);

    dl->PushClipRect(ImVec2(pMin.x + 2.0f, pMin.y), ImVec2(pMax.x - 2.0f, pMax.y), true);

    float textX = pMin.x + padX - popup.readoutScrollX;
    float textH = font ? font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, "Ay").y : fontSize;
    float textY = pMin.y + (boxH - textH) * 0.5f;

    // Drag selection highlight (#2050D0)
    if (popup.cursorPos != popup.selAnchor)
    {
        int selMin = std::min(popup.cursorPos, popup.selAnchor);
        int selMax = std::max(popup.cursorPos, popup.selAnchor);
        float x0 = textX + measurePrefix(selMin);
        float x1 = textX + measurePrefix(selMax);
        dl->AddRectFilled(ImVec2(x0, pMin.y + 4.0f), ImVec2(x1, pMax.y - 4.0f), hexU32(0x2050D0, 0xA0), 2.0f);
    }

    if (value.empty() && emptyPlaceholder && emptyPlaceholder[0])
        dl->AddText(font, fontSize, ImVec2(textX, textY), hexU32(0x80A0FF, 0x90), emptyPlaceholder);
    else if (!value.empty())
        dl->AddText(font, fontSize, ImVec2(textX, textY), textCol, value.c_str(), value.c_str() + value.size());

    // Blinking yellow caret (#FFFF00)
    if (int(ImGui::GetTime() * 2.0) % 2 == 0)
    {
        float cx = textX + measurePrefix(popup.cursorPos);
        dl->AddLine(ImVec2(cx, pMin.y + 5.0f), ImVec2(cx, pMax.y - 5.0f), hexU32(0xFFFF00), 2.0f);
    }

    dl->PopClipRect();
}

#pragma endregion

#pragma region Dropdown Picker

static bool drawDropdownContent(FieldPopupState& popup, const FieldSpec& field, std::string& value, bool& outValueEdited)
{
    bool keepOpen = true;
    float s = ImGui::GetStyle().FontScaleDpi;

    // Header + optional "Custom" button to enter a custom value/variable by hand
    ImGui::TextColored(hexVec4(0x00FFFF), "%s", field.label.empty() ? "Choose Option" : field.label.c_str());
    float switchW = ImGui::CalcTextSize("Custom").x + 16.0f * s;
    ImGui::SameLine(std::max(140.0f * s, 240.0f * s - switchW));
    if (ImGui::SmallButton("Custom"))
    {
        popup.forceKeyboard = true;
        popup.justOpened = true;
    }

    ImGui::SetNextItemWidth(230.0f * s);
    ImGui::InputTextWithHint("##DropdownSearch", "Filter...", &popup.searchFilter);

    float scrollH = std::min(240.0f * s, std::max(72.0f * s, float(field.options.size()) * 32.0f * s + 8.0f * s));
    ImGui::BeginChild("##DropdownScroll", ImVec2(230.0f * s, scrollH), false);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    for (int optIdx = 0; optIdx < int(field.options.size()); optIdx++)
    {
        const DropdownOption& opt = field.options[optIdx];

        if (!containsIgnoreCase(opt.label, popup.searchFilter) &&
            !containsIgnoreCase(opt.value, popup.searchFilter))
            continue;

        ImGui::PushID(optIdx);

        bool selected = (value == opt.value);
        if (selected)
            ImGui::PushStyleColor(ImGuiCol_Header, hexVec4(0x004080));

        if (opt.hasSwatch)
        {
            ImVec2 pos = ImGui::GetCursorScreenPos();
            float rowH = ImGui::GetFrameHeight();
            float sq = rowH - 8.0f * s;
            ImGui::Dummy(ImVec2(sq + 4.0f * s, rowH));
            dl->AddRectFilled(
                ImVec2(pos.x + 2.0f * s, pos.y + 4.0f * s),
                ImVec2(pos.x + 2.0f * s + sq, pos.y + 4.0f * s + sq),
                IM_COL32(opt.swatch.r, opt.swatch.g, opt.swatch.b, opt.swatch.a), 3.0f
            );
            dl->AddRect(
                ImVec2(pos.x + 2.0f * s, pos.y + 4.0f * s),
                ImVec2(pos.x + 2.0f * s + sq, pos.y + 4.0f * s + sq),
                hexU32(0xFFFFBF), 3.0f
            );
            ImGui::SameLine();
        }

        if (ImGui::Selectable(opt.label.c_str(), selected))
        {
            value = opt.value;
            popup.cursorPos = int(value.size());
            popup.selAnchor = popup.cursorPos;
            outValueEdited = true;
            keepOpen = false;
        }

        if (selected)
            ImGui::PopStyleColor();

        ImGui::PopID();
    }

    ImGui::EndChild();
    return keepOpen;
}

#pragma endregion

#pragma region Calculator Keypad (Numbers + Quick Vars)

static bool drawCalculatorKeypad(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const std::vector<std::string>& declaredVars, bool& outValueEdited)
{
    bool keepOpen = true;
    float s = ImGui::GetStyle().FontScaleDpi;

    // Header + Live value readout + [abc] switch
    ImGui::TextColored(hexVec4(0x00FFFF), "%s", field.label.empty() ? "Number" : field.label.c_str());
    float abcW = ImGui::CalcTextSize("abc").x + 16.0f * s;
    ImGui::SameLine(std::max(140.0f * s, 196.0f * s - abcW));
    if (ImGui::SmallButton("abc"))
    {
        popup.forceKeyboard = true;
        popup.justOpened = true;
    }

    // Interactive readout box (click to move caret, drag to select!)
    float readoutW = (declaredVars.empty() ? 196.0f : 292.0f) * s;
    drawInteractiveReadout(popup, "##CalcReadout", readoutW, 32.0f * s, value, hexU32(0xFFFF00), "0");

    float keyW = 44.0f * s;
    float keyH = 34.0f * s;

    ImGui::BeginGroup();
    const char* rows[4][4] = {
        { "7", "8", "9", "<-" },
        { "4", "5", "6", "C" },
        { "1", "2", "3", "+/-" },
        { "0", ".", "-", "OK" }
    };

    for (int r = 0; r < 4; r++)
    {
        for (int c = 0; c < 4; c++)
        {
            if (c > 0)
                ImGui::SameLine();

            const char* key = rows[r][c];
            bool isOk = (key[0] == 'O');
            bool isClear = (key[0] == 'C');
            bool isDel = (std::string(key) == "<-");

            int pushedCols = 0;
            if (isOk)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x008040));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hexVec4(0x00B85C));
                pushedCols = 2;
            }
            else if (isClear || isDel)
            {
                ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x800040));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hexVec4(0xB00060));
                pushedCols = 2;
            }

            if (ImGui::Button(key, ImVec2(keyW, keyH)))
            {
                if (isOk)
                {
                    keepOpen = false;
                }
                else if (isClear)
                {
                    value.clear();
                    popup.cursorPos = 0;
                    popup.selAnchor = 0;
                    outValueEdited = true;
                }
                else if (isDel)
                {
                    deleteSelectionOrBackspace(popup, value, outValueEdited);
                }
                else if (std::string(key) == "+/-")
                {
                    int delta = 0;
                    if (!value.empty() && value[0] == '-')
                    {
                        value.erase(0, 1);
                        delta = -1;
                    }
                    else
                    {
                        value.insert(value.begin(), '-');
                        delta = 1;
                    }
                    popup.cursorPos = std::clamp(popup.cursorPos + delta, 0, int(value.size()));
                    popup.selAnchor = std::clamp(popup.selAnchor + delta, 0, int(value.size()));
                    outValueEdited = true;
                }
                else if (std::string(key) == ".")
                {
                    int selMin = std::min(popup.cursorPos, popup.selAnchor);
                    int selMax = std::max(popup.cursorPos, popup.selAnchor);
                    bool dotOutsideSelection =
                        (value.substr(0, selMin).find('.') != std::string::npos) ||
                        (value.substr(selMax).find('.') != std::string::npos);

                    if (!dotOutsideSelection)
                        insertOrReplaceSelection(popup, value, ".", outValueEdited);
                }
                else
                {
                    insertOrReplaceSelection(popup, value, key, outValueEdited);
                }
            }

            if (pushedCols > 0)
                ImGui::PopStyleColor(pushedCols);
        }
    }
    ImGui::EndGroup();

    // Quick variable chips right next to keypad (so mouse-only users can insert x, y, score in just 1 click :D)
    if (!declaredVars.empty())
    {
        ImGui::SameLine();
        ImGui::BeginChild("##CalcVarsList", ImVec2(92.0f * s, keyH * 4.0f + ImGui::GetStyle().ItemSpacing.y * 3.0f), false);
        ImGui::TextColored(hexVec4(0x00FF80), "Vars:");

        ImGui::PushID("CalcVars");
        for (int vi = 0; vi < int(declaredVars.size()); vi++)
        {
            const std::string& varName = declaredVars[vi];
            ImGui::PushID(vi);
            ImGui::PushStyleColor(ImGuiCol_Text, hexVec4(0x00FF80));
            if (ImGui::Button(varName.c_str(), ImVec2(-1.0f, 26.0f * s)))
            {
                value = varName;
                popup.cursorPos = int(value.size());
                popup.selAnchor = popup.cursorPos;
                outValueEdited = true;
                keepOpen = false;
            }
            ImGui::PopStyleColor();
            ImGui::PopID();
        }
        ImGui::PopID();

        ImGui::EndChild();
    }

    return keepOpen;
}

#pragma endregion

#pragma region Floating Keyboard (Text / Variables / Custom Code)

static bool drawCuteKeyboard(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    const std::vector<std::string>& declaredVars, bool& outValueEdited)
{
    bool keepOpen = true;
    float s = ImGui::GetStyle().FontScaleDpi;

    ImGui::TextColored(hexVec4(0x00FFFF), "%s", field.label.empty() ? "Keyboard" : field.label.c_str());

    if (field.kind == FieldKind::Number || field.kind == FieldKind::Dropdown)
    {
        const char* backLbl = (field.kind == FieldKind::Number) ? "123 Pad" : "Options";
        float backW = ImGui::CalcTextSize(backLbl).x + 16.0f * s;
        ImGui::SameLine(std::max(240.0f * s, 390.0f * s - backW));
        if (ImGui::SmallButton(backLbl))
            popup.forceKeyboard = false;
    }

    // Interactive text preview readout (click to move caret, drag to select!)
    drawInteractiveReadout(popup, "##KbPreview", 390.0f * s, 32.0f * s, value, hexU32(0xFFFF80), "");

    // Quick Variable Chips row (super handy for Variable / Code fields!)
    if (!declaredVars.empty() && (field.kind == FieldKind::Variable || field.kind == FieldKind::Code))
    {
        float xCursor = 0.0f;
        ImGui::PushID("KbVars");
        for (int i = 0; i < int(declaredVars.size()); i++)
        {
            ImGui::PushID(i);
            const std::string& v = declaredVars[i];
            float chipW = ImGui::CalcTextSize(v.c_str()).x + 18.0f * s;
            if (i > 0 && xCursor + chipW < 390.0f * s)
                ImGui::SameLine();
            else
                xCursor = 0.0f;

            ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x004080));
            ImGui::PushStyleColor(ImGuiCol_Text, hexVec4(0x00FF80));
            if (ImGui::Button(v.c_str(), ImVec2(chipW, 25.0f * s)))
            {
                if (field.kind == FieldKind::Variable)
                {
                    value = v;
                    popup.cursorPos = int(value.size());
                    popup.selAnchor = popup.cursorPos;
                    outValueEdited = true;
                    keepOpen = false;
                }
                else
                {
                    insertOrReplaceSelection(popup, value, v, outValueEdited);
                }
            }
            ImGui::PopStyleColor(2);
            xCursor += chipW + 6.0f * s;
            ImGui::PopID();
        }
        ImGui::PopID();
    }

    float keyW = 33.0f * s;
    float keyH = 30.0f * s;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f * s, 4.0f * s));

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
            if (isDel) ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x800040));
            if (ImGui::Button(kDigitRow[i], ImVec2(isDel ? 44.0f * s : keyW, keyH)))
            {
                if (isDel) deleteSelectionOrBackspace(popup, value, outValueEdited);
                else       insertOrReplaceSelection(popup, value, kDigitRow[i], outValueEdited);
            }
            if (isDel) ImGui::PopStyleColor();
        }

        for (int r = 0; r < 3; r++)
        {
            if (r == 2)
            {
                // Snapshot Shift state BEFORE button click so Push & Pop always match! :o
                bool wasShift = popup.keyboardShift;
                if (wasShift) ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x8000FF));
                if (ImGui::Button("Shift", ImVec2(44.0f * s, keyH)))
                    popup.keyboardShift = !popup.keyboardShift;
                if (wasShift) ImGui::PopStyleColor();
                ImGui::SameLine();
            }

            for (int c = 0; c < 10; c++)
            {
                if (c > 0) ImGui::SameLine();
                const char* ch = popup.keyboardShift ? kUpperRows[r][c] : kLowerRows[r][c];
                if (ImGui::Button(ch, ImVec2(keyW, keyH)))
                {
                    insertOrReplaceSelection(popup, value, ch, outValueEdited);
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
                if (isDel) ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x800040));
                if (ImGui::Button(sym, ImVec2(35.0f * s, keyH)))
                {
                    if (isDel) deleteSelectionOrBackspace(popup, value, outValueEdited);
                    else       insertOrReplaceSelection(popup, value, sym, outValueEdited);
                }
                if (isDel) ImGui::PopStyleColor();
            }
        }
    }

    // Bottom action row: [!@# / ABC]  [Clear]  [Space]  [OK]
    bool wasSymbols = popup.keyboardSymbols;
    const char* modeLbl = wasSymbols ? "ABC" : "!@#";
    if (wasSymbols) ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x8000FF));
    if (ImGui::Button(modeLbl, ImVec2(54.0f * s, keyH)))
        popup.keyboardSymbols = !popup.keyboardSymbols;
    if (wasSymbols) ImGui::PopStyleColor();

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x800040));
    if (ImGui::Button("Clear", ImVec2(62.0f * s, keyH)))
    {
        value.clear();
        popup.cursorPos = 0;
        popup.selAnchor = 0;
        outValueEdited = true;
    }
    ImGui::PopStyleColor();

    ImGui::SameLine();
    if (ImGui::Button("Space", ImVec2(174.0f * s, keyH)))
        insertOrReplaceSelection(popup, value, " ", outValueEdited);

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, hexVec4(0x008040));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hexVec4(0x00B85C));
    if (ImGui::Button("OK", ImVec2(88.0f * s, keyH)))
        keepOpen = false;
    ImGui::PopStyleColor(2);

    ImGui::PopStyleVar();
    return keepOpen;
}

#pragma endregion

#pragma region Public Entry Point

bool drawFloatingFieldPopup(FieldPopupState& popup, const FieldSpec& field, std::string& value,
    bool mouseInputsEnabled, const std::vector<std::string>& declaredVars, bool& outValueEdited)
{
    outValueEdited = false;

    bool isDropdown = (field.kind == FieldKind::Dropdown && !popup.forceKeyboard);
    if (!isDropdown && !mouseInputsEnabled)
    {
        popup.windowHovered = false;
        return true; // Physical keyboard only mode; let InputText handle everything!
    }

    // Spawn cleanly below the pill on first frame (keeping inside main viewport), then stay draggable :3
    bool openedThisFrame = popup.justOpened;
    if (popup.justOpened)
    {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        float s = ImGui::GetStyle().FontScaleDpi;
        float estW = (isDropdown ? 250.0f : ((field.kind == FieldKind::Number && !popup.forceKeyboard) ? 310.0f : 410.0f)) * s;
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

    ImGui::PushStyleColor(ImGuiCol_WindowBg, hexVec4(0x000030, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_Border, hexVec4(0x00FFFF));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.0f);

    bool keepOpen = true;
    if (ImGui::Begin("##CuteFieldPopup", nullptr, flags))
    {
        popup.windowHovered = popup.draggingSelection || ImGui::IsWindowHovered(
            ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem
        );

        if (ImGui::IsKeyPressed(ImGuiKey_Escape) ||
            (!openedThisFrame && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))))
        {
            keepOpen = false;
        }
        else if (isDropdown)
            keepOpen = drawDropdownContent(popup, field, value, outValueEdited);
        else if (field.kind == FieldKind::Number && !popup.forceKeyboard)
            keepOpen = drawCalculatorKeypad(popup, field, value, declaredVars, outValueEdited);
        else
            keepOpen = drawCuteKeyboard(popup, field, value, declaredVars, outValueEdited);
    }
    ImGui::End();

    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    return keepOpen;
}

#pragma endregion