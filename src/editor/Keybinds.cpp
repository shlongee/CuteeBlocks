// Keybinds.cpp : Rebindable keyboard & mouse hotkeys, conflict checker & cute live Keyboard/Mouse visualizer

#include "Keybinds.h"
#include "CuteeTheme.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include "Localization.h"
#include "Settings.h"
#include <algorithm>
#include <cmath>
#include <vector>

#pragma region Action Metadata & Defaults

struct HotkeyMeta
{
    HotkeyAction action;
    const char*  id;
    const char*  category;
    const char*  label;
    bool         defaultIsMouse;
    ImGuiKey     defaultKey;
    int          defaultMouse;
    bool         defaultCtrl;
    bool         defaultShift;
    bool         defaultAlt;
};

static const HotkeyMeta kHotkeyMetas[int(HotkeyAction::COUNT)] = {
    { HotkeyAction::RunBuild,       "run",            "File & App",    "Run (Build & Launch)", false, ImGuiKey_F5,        0, false, false, false },
    { HotkeyAction::SaveProject,    "save",           "File & App",    "Save Project",         false, ImGuiKey_S,         0, true,  false, false },
    { HotkeyAction::SaveProjectAs,  "save_as",        "File & App",    "Save Project As",      false, ImGuiKey_S,         0, true,  true,  false },
    { HotkeyAction::OpenProject,    "open",           "File & App",    "Open Project",         false, ImGuiKey_O,         0, true,  false, false },
    { HotkeyAction::NewProject,     "new",            "File & App",    "New Blank Project",    false, ImGuiKey_N,         0, true,  false, false },

    { HotkeyAction::Undo,           "undo",           "Canvas Edit",   "Undo Blocks",          false, ImGuiKey_Z,         0, true,  false, false },
    { HotkeyAction::Redo,           "redo",           "Canvas Edit",   "Redo Blocks",          false, ImGuiKey_Z,         0, true,  true,  false },
    { HotkeyAction::Copy,           "copy",           "Canvas Edit",   "Copy Single",          false, ImGuiKey_C,         0, true,  false, false },
    { HotkeyAction::CopyStack,      "copy_stack",     "Canvas Edit",   "Copy Stack",           false, ImGuiKey_C,         0, true,  true,  false },
    { HotkeyAction::Paste,          "paste",          "Canvas Edit",   "Paste",                false, ImGuiKey_V,         0, true,  false, false },
    { HotkeyAction::Duplicate,      "dup",            "Canvas Edit",   "Duplicate Single",     false, ImGuiKey_D,         0, true,  false, false },
    { HotkeyAction::DuplicateStack, "dup_stack",      "Canvas Edit",   "Duplicate Stack",      false, ImGuiKey_D,         0, true,  true,  false },
    { HotkeyAction::SelectAll,      "select_all",     "Canvas Edit",   "Select All",           false, ImGuiKey_A,         0, true,  false, false },
    { HotkeyAction::DeleteSingle,   "del_single",     "Canvas Edit",   "Delete Single",        false, ImGuiKey_Backspace, 0, false, false, false },
    { HotkeyAction::DeleteStack,    "del_stack",      "Canvas Edit",   "Delete Stack",         false, ImGuiKey_Delete,    0, false, false, false },

    { HotkeyAction::PanCamera,      "pan_camera",     "Canvas Camera", "Pan Camera (Drag)",    true,  ImGuiKey_None, ImGuiMouseButton_Middle, false, false, false },
    { HotkeyAction::BoxSelect,      "box_select",     "Canvas Camera", "Box Select (Drag)",    true,  ImGuiKey_None, ImGuiMouseButton_Left,   false, false, false },
    { HotkeyAction::ContextMenu,    "context_menu",   "Canvas Camera", "Context Menu (Click)", true,  ImGuiKey_None, ImGuiMouseButton_Right,  false, false, false },
    { HotkeyAction::NavBack,        "nav_back",       "Canvas Camera", "Navigate Back",        false, ImGuiKey_LeftArrow,  0, false, false, true },
    { HotkeyAction::NavForward,     "nav_forward",    "Canvas Camera", "Navigate Forward",     false, ImGuiKey_RightArrow, 0, false, false, true },

    { HotkeyAction::SyncCode,       "sync_code",      "Code Pane",     "Sync C++ -> Blocks",   false, ImGuiKey_Enter,     0, false, false, true }
};

void resetKeybindsToDefaults(KeybindState& kb)
{
    for (int i = 0; i < int(HotkeyAction::COUNT); i++)
    {
        const HotkeyMeta& m = kHotkeyMetas[i];
        kb.bindings[i] = {
            m.defaultIsMouse,
            m.defaultKey,
            ImGuiMouseButton(m.defaultMouse),
            m.defaultCtrl,
            m.defaultShift,
            m.defaultAlt
        };
    }
    kb.capturingAction = -1;
    kb.initialized     = true;
}

void ensureKeybindsInitialized(KeybindState& kb)
{
    if (!kb.initialized)
        resetKeybindsToDefaults(kb);
}

#pragma endregion

#pragma region Matching, Formatting & Conflicts

static bool modifiersMatch(const HotkeyBinding& b, const ImGuiIO& io)
{
    return io.KeyCtrl == b.ctrl && io.KeyShift == b.shift && io.KeyAlt == b.alt;
}

bool isHotkeyPressed(const EditorState& state, HotkeyAction action, bool repeat)
{
    const HotkeyBinding& b = state.keybinds.bindings[int(action)];
    if (b.isMouse || b.key == ImGuiKey_None)
        return false;
    const ImGuiIO& io = ImGui::GetIO();
    if (!modifiersMatch(b, io))
        return false;
    if (b.key == ImGuiKey_Enter)
        return ImGui::IsKeyPressed(ImGuiKey_Enter, repeat) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, repeat);
    return ImGui::IsKeyPressed(b.key, repeat);
}

bool isHotkeyMouseClicked(const EditorState& state, HotkeyAction action)
{
    const HotkeyBinding& b = state.keybinds.bindings[int(action)];
    if (!b.isMouse)
        return false;
    const ImGuiIO& io = ImGui::GetIO();
    return modifiersMatch(b, io) && ImGui::IsMouseClicked(b.mouseButton);
}

bool isHotkeyMouseDown(const EditorState& state, HotkeyAction action)
{
    const HotkeyBinding& b = state.keybinds.bindings[int(action)];
    if (!b.isMouse)
        return false;
    return ImGui::IsMouseDown(b.mouseButton);
}

static const char* mouseButtonLabel(ImGuiMouseButton btn)
{
    switch (btn)
    {
    case ImGuiMouseButton_Left:   return "LMB";
    case ImGuiMouseButton_Right:  return "RMB";
    case ImGuiMouseButton_Middle: return "MMB";
    case 3:                       return "Mouse4";
    case 4:                       return "Mouse5";
    default:                      return "Mouse";
    }
}

std::string formatHotkeyBinding(const HotkeyBinding& b)
{
    std::string out;
    if (b.ctrl)  out += "Ctrl+";
    if (b.shift) out += "Shift+";
    if (b.alt)   out += "Alt+";
    if (b.isMouse)
        out += mouseButtonLabel(b.mouseButton);
    else if (b.key != ImGuiKey_None)
        out += ImGui::GetKeyName(b.key);
    else
        out = "Unbound";
    return out;
}

std::string getHotkeyLabel(const EditorState& state, HotkeyAction action)
{
    return formatHotkeyBinding(state.keybinds.bindings[int(action)]);
}

std::vector<HotkeyAction> findHotkeyConflicts(const KeybindState& kb, HotkeyAction action)
{
    std::vector<HotkeyAction> conflicts;
    const HotkeyBinding& target = kb.bindings[int(action)];
    if (!target.isMouse && target.key == ImGuiKey_None)
        return conflicts;

    for (int i = 0; i < int(HotkeyAction::COUNT); i++)
    {
        if (i == int(action))
            continue;
        if (target.matches(kb.bindings[i]))
            conflicts.push_back(HotkeyAction(i));
    }
    return conflicts;
}

#pragma endregion

#pragma region JSON Persistence

void loadKeybindsFromJson(KeybindState& kb, const nlohmann::json& doc)
{
    resetKeybindsToDefaults(kb);
    if (!doc.contains("keybinds") || !doc["keybinds"].is_object())
        return;

    const auto& obj = doc["keybinds"];
    for (int i = 0; i < int(HotkeyAction::COUNT); i++)
    {
        const char* id = kHotkeyMetas[i].id;
        if (!obj.contains(id) || !obj[id].is_object())
            continue;
        const auto& j = obj[id];
        HotkeyBinding& b = kb.bindings[i];
        b.isMouse     = j.value("isMouse", b.isMouse);
        b.key         = static_cast<ImGuiKey>(j.value("key", int(b.key)));
        b.mouseButton = static_cast<ImGuiMouseButton>(std::clamp(j.value("mouse", int(b.mouseButton)), 0, 4));
        b.ctrl        = j.value("ctrl", b.ctrl);
        b.shift       = j.value("shift", b.shift);
        b.alt         = j.value("alt", b.alt);
    }
}

nlohmann::json serializeKeybindsToJson(const KeybindState& kb)
{
    nlohmann::json obj = nlohmann::json::object();
    for (int i = 0; i < int(HotkeyAction::COUNT); i++)
    {
        const HotkeyBinding& b = kb.bindings[i];
        obj[kHotkeyMetas[i].id] = {
            { "isMouse", b.isMouse },
            { "key",     int(b.key) },
            { "mouse",   int(b.mouseButton) },
            { "ctrl",    b.ctrl },
            { "shift",   b.shift },
            { "alt",     b.alt }
        };
    }
    return obj;
}

#pragma endregion

#pragma region Live Keyboard & Mouse Visualizer

static bool isModifierKey(ImGuiKey key)
{
    return key == ImGuiKey_LeftCtrl || key == ImGuiKey_RightCtrl ||
           key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift ||
           key == ImGuiKey_LeftAlt || key == ImGuiKey_RightAlt ||
           key == ImGuiKey_LeftSuper || key == ImGuiKey_RightSuper ||
           key == ImGuiMod_Ctrl || key == ImGuiMod_Shift ||
           key == ImGuiMod_Alt || key == ImGuiMod_Super;
}

// Explicit whitelist prevents ImGui virtual aliases (ModCtrl / ReservedForMod*) from ever being captured
static bool isBindableKeyboardKey(ImGuiKey key)
{
    if (key >= ImGuiKey_A && key <= ImGuiKey_Z)                 return true;
    if (key >= ImGuiKey_0 && key <= ImGuiKey_9)                 return true;
    if (key >= ImGuiKey_F1 && key <= ImGuiKey_F12)              return true;
    if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_KeypadEqual) return true;

    switch (key)
    {
    case ImGuiKey_Tab:          case ImGuiKey_LeftArrow:   case ImGuiKey_RightArrow:
    case ImGuiKey_UpArrow:      case ImGuiKey_DownArrow:   case ImGuiKey_PageUp:
    case ImGuiKey_PageDown:     case ImGuiKey_Home:        case ImGuiKey_End:
    case ImGuiKey_Insert:       case ImGuiKey_Delete:      case ImGuiKey_Backspace:
    case ImGuiKey_Space:        case ImGuiKey_Enter:       case ImGuiKey_Escape:
    case ImGuiKey_Apostrophe:   case ImGuiKey_Comma:       case ImGuiKey_Minus:
    case ImGuiKey_Period:       case ImGuiKey_Slash:       case ImGuiKey_Semicolon:
    case ImGuiKey_Equal:        case ImGuiKey_LeftBracket: case ImGuiKey_Backslash:
    case ImGuiKey_RightBracket: case ImGuiKey_GraveAccent: case ImGuiKey_CapsLock:
    case ImGuiKey_ScrollLock:   case ImGuiKey_NumLock:     case ImGuiKey_PrintScreen:
    case ImGuiKey_Pause:        case ImGuiKey_Menu:
        return true;
    default:
        return false;
    }
}

static bool isSameKeyFamily(ImGuiKey boundKey, ImGuiKey visualKey)
{
    if (boundKey == visualKey)
        return true;
    if (boundKey == ImGuiKey_Enter && visualKey == ImGuiKey_KeypadEnter)
        return true;
    return false;
}

// Inspects every action mapped to a physical key (or mouse button) for color coding + tooltip
static void analyzeTriggerUsage(const KeybindState& kb, bool isMouse, ImGuiKey key, ImGuiMouseButton mouseBtn,
    int& outCount, bool& outHasConflict, std::string& outTooltip)
{
    outCount       = 0;
    outHasConflict = false;
    outTooltip.clear();

    for (int i = 0; i < int(HotkeyAction::COUNT); i++)
    {
        const HotkeyBinding& b = kb.bindings[i];
        bool sameTrigger = (b.isMouse == isMouse) &&
                           (isMouse ? (b.mouseButton == mouseBtn) : isSameKeyFamily(b.key, key));
        if (!sameTrigger)
            continue;

        outCount++;
        if (!findHotkeyConflicts(kb, HotkeyAction(i)).empty())
            outHasConflict = true;

        if (!outTooltip.empty())
            outTooltip += "\n";
        outTooltip += std::string(kHotkeyMetas[i].label) + "  (" + formatHotkeyBinding(b) + ")";
    }
}

static void drawVisualDeviceMap(EditorState& state)
{
    const CuteeColors& colors = state.theme.colors;
    float dpi = ImGui::GetStyle().FontScaleDpi;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    KeybindState& kb = state.keybinds;

    // Color Legend
    auto legendChip = [&](ImVec4 col, const char* text) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float sz = 11.0f * dpi;
        dl->AddRectFilled(ImVec2(p.x, p.y + 3.0f * dpi), ImVec2(p.x + sz, p.y + 3.0f * dpi + sz), vec4ToU32(col), 2.5f * dpi);
        ImGui::Dummy(ImVec2(sz + 4.0f * dpi, sz + 6.0f * dpi));
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::TextDisabled("%s", text);
        ImGui::SameLine(0.0f, 14.0f * dpi);
    };
    legendChip(colors.frameBg,        translateText(state, "controls.free", "Free"));
    legendChip(colors.toggleActiveBg, translateText(state, "controls.used", "Bound"));
    legendChip(colors.statusWarning,  translateText(state, "controls.conflict", "Conflict (!)"));
    ImGui::NewLine();

    // Auto-scale key unit cleanly so full ANSI + Nav + Numpad + Mouse fits inside Settings!
    float availW  = std::max(460.0f * dpi, ImGui::GetContentRegionAvail().x - 8.0f * dpi);
    float gap     = 2.5f * dpi;
    float mouseW  = 70.0f * dpi;
    float totalU  = 23.6f; // Main (15u) + Nav (3u) + Numpad (4u) + gaps
    float unit    = std::clamp((availW - mouseW - 36.0f * dpi - gap * 24.0f) / totalU, 15.0f * dpi, 24.0f * dpi);
    float keyH    = std::max(17.0f * dpi, unit * 0.92f);
    ImVec2 origin = ImGui::GetCursorScreenPos();
    float maxY    = origin.y;

    int nextVisualId = 0;

    auto drawKeyCap = [&](float gx, float gy, float wUnits, float hUnits, const char* label, ImGuiKey key) {
        float x = origin.x + gx * (unit + gap);
        float y = origin.y + gy * (keyH + gap);
        float w = wUnits * unit + (wUnits - 1.0f) * gap;
        float h = hUnits * keyH + (hUnits - 1.0f) * gap;
        ImVec2 p0(x, y), p1(x + w, y + h);
        maxY = std::max(maxY, p1.y);

        int count = 0;
        bool conflict = false;
        std::string tip;
        analyzeTriggerUsage(kb, false, key, ImGuiMouseButton_Left, count, conflict, tip);

        ImVec4 fill = conflict ? colors.statusWarning : (count > 0 ? colors.toggleActiveBg : colors.frameBg);
        ImGui::SetCursorScreenPos(p0);
        ImGui::PushID(nextVisualId++);
        bool clicked = ImGui::InvisibleButton("##VKey", ImVec2(w, h));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        if (clicked && kb.capturingAction != -1 && isBindableKeyboardKey(key))
        {
            ImGuiIO& io = ImGui::GetIO();
            kb.bindings[kb.capturingAction] = { false, key, ImGuiMouseButton_Left, io.KeyCtrl, io.KeyShift, io.KeyAlt };
            kb.capturingAction = -1;
            saveAppSettings(state);
        }

        dl->AddRectFilled(p0, p1, vec4ToU32(fill), 3.0f * dpi);
        dl->AddRect(p0, p1, vec4ToU32(hovered ? colors.accent : withAlpha(colors.border, 0.7f)), 3.0f * dpi, 0, hovered ? 1.5f : 1.0f);

        float fs = std::clamp(unit * 0.44f, 7.5f * dpi, 10.5f * dpi);
        ImVec2 ts = state.uiFont ? state.uiFont->CalcTextSizeA(fs, FLT_MAX, 0.0f, label) : ImVec2(10.0f, fs);
        ImU32 txtCol = conflict ? hexToU32(0x101420) : (count > 0 ? hexToU32(0xFFFFFF) : vec4ToU32(colors.textPrimary));
        dl->AddText(state.uiFont, fs, ImVec2(p0.x + (w - ts.x) * 0.5f, p0.y + (h - ts.y) * 0.5f), txtCol, label);

        if (hovered && ImGui::BeginTooltip())
        {
            ImGui::TextColored(colors.accent, "%s", label);
            if (tip.empty())
                ImGui::TextDisabled("%s", isModifierKey(key)
                    ? "Modifier key (hold with another key while rebinding)"
                    : translateText(state, "controls.key_free_tip", "Free — click while rebinding to assign!"));
            else
                ImGui::TextUnformatted(tip.c_str());
            ImGui::EndTooltip();
        }
    };

    // --- Main Block (15.0 units wide) ---
    // Row 0: Esc + F1..F12
    drawKeyCap(0, 0, 1, 1, "Esc", ImGuiKey_Escape);
    for (int f = 0; f < 4; f++) { char b[6]; std::snprintf(b, sizeof(b), "F%d", f + 1);  drawKeyCap(2.0f + f, 0, 1, 1, b, ImGuiKey(ImGuiKey_F1 + f)); }
    for (int f = 4; f < 8; f++) { char b[6]; std::snprintf(b, sizeof(b), "F%d", f + 1);  drawKeyCap(2.5f + f, 0, 1, 1, b, ImGuiKey(ImGuiKey_F1 + f)); }
    for (int f = 8; f < 12; f++){ char b[6]; std::snprintf(b, sizeof(b), "F%d", f + 1);  drawKeyCap(3.0f + f, 0, 1, 1, b, ImGuiKey(ImGuiKey_F1 + f)); }

    // Row 1: ` 1..0 - = Bksp
    drawKeyCap(0, 1.25f, 1, 1, "`", ImGuiKey_GraveAccent);
    for (int i = 0; i < 9; i++) { char b[4]; std::snprintf(b, sizeof(b), "%d", i + 1); drawKeyCap(1.0f + i, 1.25f, 1, 1, b, ImGuiKey(ImGuiKey_1 + i)); }
    drawKeyCap(10, 1.25f, 1, 1, "0", ImGuiKey_0);
    drawKeyCap(11, 1.25f, 1, 1, "-", ImGuiKey_Minus);
    drawKeyCap(12, 1.25f, 1, 1, "=", ImGuiKey_Equal);
    drawKeyCap(13, 1.25f, 2, 1, "Bksp", ImGuiKey_Backspace);

    // Row 2: Tab Q..P [ ] \
    drawKeyCap(0, 2.25f, 1.5f, 1, "Tab", ImGuiKey_Tab);
    const char* r2[10] = { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P" };
    ImGuiKey k2[10]    = { ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R, ImGuiKey_T, ImGuiKey_Y, ImGuiKey_U, ImGuiKey_I, ImGuiKey_O, ImGuiKey_P };
    for (int i = 0; i < 10; i++) drawKeyCap(1.5f + i, 2.25f, 1, 1, r2[i], k2[i]);
    drawKeyCap(11.5f, 2.25f, 1, 1, "[", ImGuiKey_LeftBracket);
    drawKeyCap(12.5f, 2.25f, 1, 1, "]", ImGuiKey_RightBracket);
    drawKeyCap(13.5f, 2.25f, 1.5f, 1, "\\", ImGuiKey_Backslash);

    // Row 3: Caps A..L ; ' Enter
    drawKeyCap(0, 3.25f, 1.75f, 1, "Caps", ImGuiKey_CapsLock);
    const char* r3[9] = { "A", "S", "D", "F", "G", "H", "J", "K", "L" };
    ImGuiKey k3[9]    = { ImGuiKey_A, ImGuiKey_S, ImGuiKey_D, ImGuiKey_F, ImGuiKey_G, ImGuiKey_H, ImGuiKey_J, ImGuiKey_K, ImGuiKey_L };
    for (int i = 0; i < 9; i++) drawKeyCap(1.75f + i, 3.25f, 1, 1, r3[i], k3[i]);
    drawKeyCap(10.75f, 3.25f, 1, 1, ";", ImGuiKey_Semicolon);
    drawKeyCap(11.75f, 3.25f, 1, 1, "'", ImGuiKey_Apostrophe);
    drawKeyCap(12.75f, 3.25f, 2.25f, 1, "Enter", ImGuiKey_Enter);

    // Row 4: LShift Z..M , . / RShift
    drawKeyCap(0, 4.25f, 2.25f, 1, "LShift", ImGuiKey_LeftShift);
    const char* r4[7] = { "Z", "X", "C", "V", "B", "N", "M" };
    ImGuiKey k4[7]    = { ImGuiKey_Z, ImGuiKey_X, ImGuiKey_C, ImGuiKey_V, ImGuiKey_B, ImGuiKey_N, ImGuiKey_M };
    for (int i = 0; i < 7; i++) drawKeyCap(2.25f + i, 4.25f, 1, 1, r4[i], k4[i]);
    drawKeyCap(9.25f, 4.25f, 1, 1, ",", ImGuiKey_Comma);
    drawKeyCap(10.25f, 4.25f, 1, 1, ".", ImGuiKey_Period);
    drawKeyCap(11.25f, 4.25f, 1, 1, "/", ImGuiKey_Slash);
    drawKeyCap(12.25f, 4.25f, 2.75f, 1, "RShift", ImGuiKey_RightShift);

    // Row 5: LCtrl LAlt Space RAlt RCtrl
    drawKeyCap(0, 5.25f, 1.5f, 1, "LCtrl", ImGuiKey_LeftCtrl);
    drawKeyCap(1.5f, 5.25f, 1.4f, 1, "LAlt", ImGuiKey_LeftAlt);
    drawKeyCap(2.9f, 5.25f, 8.2f, 1, "Space", ImGuiKey_Space);
    drawKeyCap(11.1f, 5.25f, 1.4f, 1, "RAlt", ImGuiKey_RightAlt);
    drawKeyCap(12.5f, 5.25f, 2.5f, 1, "RCtrl", ImGuiKey_RightCtrl);

    // --- Navigation Cluster (starts at x = 15.4) ---
    drawKeyCap(15.4f, 0, 1, 1, "Prt", ImGuiKey_PrintScreen);
    drawKeyCap(16.4f, 0, 1, 1, "Scr", ImGuiKey_ScrollLock);
    drawKeyCap(17.4f, 0, 1, 1, "Pau", ImGuiKey_Pause);

    drawKeyCap(15.4f, 1.25f, 1, 1, "Ins", ImGuiKey_Insert);
    drawKeyCap(16.4f, 1.25f, 1, 1, "Hom", ImGuiKey_Home);
    drawKeyCap(17.4f, 1.25f, 1, 1, "PgU", ImGuiKey_PageUp);

    drawKeyCap(15.4f, 2.25f, 1, 1, "Del", ImGuiKey_Delete);
    drawKeyCap(16.4f, 2.25f, 1, 1, "End", ImGuiKey_End);
    drawKeyCap(17.4f, 2.25f, 1, 1, "PgD", ImGuiKey_PageDown);

    drawKeyCap(16.4f, 4.25f, 1, 1, "^", ImGuiKey_UpArrow);
    drawKeyCap(15.4f, 5.25f, 1, 1, "<", ImGuiKey_LeftArrow);
    drawKeyCap(16.4f, 5.25f, 1, 1, "v", ImGuiKey_DownArrow);
    drawKeyCap(17.4f, 5.25f, 1, 1, ">", ImGuiKey_RightArrow);

    // --- Full Numpad (starts at x = 18.8) ---
    drawKeyCap(18.8f, 1.25f, 1, 1, "Num", ImGuiKey_NumLock);
    drawKeyCap(19.8f, 1.25f, 1, 1, "/", ImGuiKey_KeypadDivide);
    drawKeyCap(20.8f, 1.25f, 1, 1, "*", ImGuiKey_KeypadMultiply);
    drawKeyCap(21.8f, 1.25f, 1, 1, "-", ImGuiKey_KeypadSubtract);

    drawKeyCap(18.8f, 2.25f, 1, 1, "7", ImGuiKey_Keypad7);
    drawKeyCap(19.8f, 2.25f, 1, 1, "8", ImGuiKey_Keypad8);
    drawKeyCap(20.8f, 2.25f, 1, 1, "9", ImGuiKey_Keypad9);
    drawKeyCap(21.8f, 2.25f, 1, 2, "+", ImGuiKey_KeypadAdd);

    drawKeyCap(18.8f, 3.25f, 1, 1, "4", ImGuiKey_Keypad4);
    drawKeyCap(19.8f, 3.25f, 1, 1, "5", ImGuiKey_Keypad5);
    drawKeyCap(20.8f, 3.25f, 1, 1, "6", ImGuiKey_Keypad6);

    drawKeyCap(18.8f, 4.25f, 1, 1, "1", ImGuiKey_Keypad1);
    drawKeyCap(19.8f, 4.25f, 1, 1, "2", ImGuiKey_Keypad2);
    drawKeyCap(20.8f, 4.25f, 1, 1, "3", ImGuiKey_Keypad3);
    drawKeyCap(21.8f, 4.25f, 1, 2, "Ent", ImGuiKey_KeypadEnter);

    drawKeyCap(18.8f, 5.25f, 2, 1, "0", ImGuiKey_Keypad0);
    drawKeyCap(20.8f, 5.25f, 1, 1, ".", ImGuiKey_KeypadDecimal);

    // --- Cute Mouse Silhouette right beside Numpad ---
    float mouseX = origin.x + 23.3f * (unit + gap);
    float mouseY = origin.y + 1.25f * (keyH + gap);
    float mouseH = 5.0f * keyH + 4.0f * gap;
    maxY = std::max(maxY, mouseY + mouseH);

    dl->AddRectFilled(ImVec2(mouseX, mouseY), ImVec2(mouseX + mouseW, mouseY + mouseH), vec4ToU32(withAlpha(colors.windowBg, 0.9f)), 26.0f * dpi);
    dl->AddRect(ImVec2(mouseX, mouseY), ImVec2(mouseX + mouseW, mouseY + mouseH), vec4ToU32(colors.border), 26.0f * dpi, 0, 1.5f);

    auto drawMouseBtn = [&](ImVec2 p0, ImVec2 p1, ImGuiMouseButton btn, const char* label, float round) {
        int count = 0;
        bool conflict = false;
        std::string tip;
        analyzeTriggerUsage(kb, true, ImGuiKey_None, btn, count, conflict, tip);

        ImVec4 fill = conflict ? colors.statusWarning : (count > 0 ? colors.toggleActiveBg : colors.frameBg);
        ImGui::SetCursorScreenPos(p0);
        ImGui::PushID(nextVisualId++);
        bool clicked = ImGui::InvisibleButton("##VMouse", ImVec2(p1.x - p0.x, p1.y - p0.y));
        bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();

        if (clicked && kb.capturingAction != -1)
        {
            ImGuiIO& io = ImGui::GetIO();
            kb.bindings[kb.capturingAction] = { true, ImGuiKey_None, btn, io.KeyCtrl, io.KeyShift, io.KeyAlt };
            kb.capturingAction = -1;
            saveAppSettings(state);
        }

        dl->AddRectFilled(p0, p1, vec4ToU32(fill), round);
        dl->AddRect(p0, p1, vec4ToU32(hovered ? colors.accent : withAlpha(colors.border, 0.7f)), round, 0, hovered ? 1.5f : 1.0f);
        float fs = std::max(7.5f, 9.5f * dpi);
        ImVec2 ts = state.uiFont ? state.uiFont->CalcTextSizeA(fs, FLT_MAX, 0.0f, label) : ImVec2(12.0f, fs);
        ImU32 txtCol = conflict ? hexToU32(0x101420) : (count > 0 ? hexToU32(0xFFFFFF) : vec4ToU32(colors.textPrimary));
        dl->AddText(state.uiFont, fs, ImVec2((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f), txtCol, label);

        if (hovered && ImGui::BeginTooltip())
        {
            ImGui::TextColored(colors.accent, "%s", label);
            if (tip.empty()) ImGui::TextDisabled("%s", translateText(state, "controls.key_free_tip", "Free — click while rebinding to assign!"));
            else ImGui::TextUnformatted(tip.c_str());
            ImGui::EndTooltip();
        }
    };

    float midW     = 14.0f * dpi;
    float sideBtnW = (mouseW - midW - 12.0f * dpi) * 0.5f;
    drawMouseBtn(ImVec2(mouseX + 4.0f * dpi, mouseY + 6.0f * dpi),
                 ImVec2(mouseX + 4.0f * dpi + sideBtnW, mouseY + mouseH * 0.44f), ImGuiMouseButton_Left, "LMB", 10.0f * dpi);
    drawMouseBtn(ImVec2(mouseX + 6.0f * dpi + sideBtnW, mouseY + 12.0f * dpi),
                 ImVec2(mouseX + 6.0f * dpi + sideBtnW + midW, mouseY + mouseH * 0.36f), ImGuiMouseButton_Middle, "M", 6.0f * dpi);
    drawMouseBtn(ImVec2(mouseX + 8.0f * dpi + sideBtnW + midW, mouseY + 6.0f * dpi),
                 ImVec2(mouseX + mouseW - 4.0f * dpi, mouseY + mouseH * 0.44f), ImGuiMouseButton_Right, "RMB", 10.0f * dpi);
    drawMouseBtn(ImVec2(mouseX - 7.0f * dpi, mouseY + mouseH * 0.48f),
                 ImVec2(mouseX + 3.0f * dpi, mouseY + mouseH * 0.66f), 3, "4", 4.0f * dpi);
    drawMouseBtn(ImVec2(mouseX - 7.0f * dpi, mouseY + mouseH * 0.70f),
                 ImVec2(mouseX + 3.0f * dpi, mouseY + mouseH * 0.88f), 4, "5", 4.0f * dpi);

    // Register exact diagram bounding box with ImGui
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(23.3f * (unit + gap) + mouseW + 6.0f * dpi, (maxY - origin.y) + 8.0f * dpi));
}

void drawControlsSettingsTab(EditorState& state)
{
    ensureKeybindsInitialized(state.keybinds);
    const CuteeColors& colors = state.theme.colors;
    float dpi = ImGui::GetStyle().FontScaleDpi;
    static bool skipCaptureFrame = false;

    // Live keyboard/mouse capture handler
    if (state.keybinds.capturingAction != -1)
    {
        if (skipCaptureFrame)
        {
            skipCaptureFrame = false;
        }
        else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            state.keybinds.capturingAction = -1;
        }
        else
        {
            ImGuiIO& io = ImGui::GetIO();
            bool captured = false;
            for (int k = int(ImGuiKey_NamedKey_BEGIN); k < int(ImGuiKey_NamedKey_END); k++)
            {
                ImGuiKey key = ImGuiKey(k);
                if (!isBindableKeyboardKey(key))
                    continue;
                if (ImGui::IsKeyPressed(key, false))
                {
                    state.keybinds.bindings[state.keybinds.capturingAction] = {
                        false, key, ImGuiMouseButton_Left, io.KeyCtrl, io.KeyShift, io.KeyAlt
                    };
                    state.keybinds.capturingAction = -1;
                    saveAppSettings(state);
                    captured = true;
                    break;
                }
            }
            if (!captured)
            {
                // Also let direct mouse clicks inside empty space of the tab bind mouse buttons cleanly
                for (int mb = 0; mb < 5; mb++)
                {
                    if (ImGui::IsMouseClicked(mb) && !ImGui::IsAnyItemHovered())
                    {
                        state.keybinds.bindings[state.keybinds.capturingAction] = {
                            true, ImGuiKey_None, ImGuiMouseButton(mb), io.KeyCtrl, io.KeyShift, io.KeyAlt
                        };
                        state.keybinds.capturingAction = -1;
                        saveAppSettings(state);
                        break;
                    }
                }
            }
        }
    }

    drawVisualDeviceMap(state);
    ImGui::Separator();

    std::string currentCategory;
    for (int i = 0; i < int(HotkeyAction::COUNT); i++)
    {
        const HotkeyMeta& meta = kHotkeyMetas[i];
        if (currentCategory != meta.category)
        {
            currentCategory = meta.category;
            ImGui::Spacing();
            ImGui::TextColored(colors.accent, "%s", currentCategory.c_str());
        }

        ImGui::PushID(i);
        auto conflicts = findHotkeyConflicts(state.keybinds, HotkeyAction(i));
        bool isCapturing = (state.keybinds.capturingAction == i);

        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(meta.label);

        if (!conflicts.empty())
        {
            ImGui::SameLine(0.0f, 6.0f * dpi);
            ImGui::TextColored(colors.statusWarning, "!");
            if (ImGui::IsItemHovered())
            {
                std::string conflictText = "Also used by: ";
                for (std::size_t c = 0; c < conflicts.size(); c++)
                {
                    if (c > 0) conflictText += ", ";
                    conflictText += kHotkeyMetas[int(conflicts[c])].label;
                }
                ImGui::SetTooltip("%s", conflictText.c_str());
            }
        }

        float btnW = 165.0f * dpi;
        ImGui::SameLine(std::max(180.0f * dpi, ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - btnW - 4.0f * dpi));
        std::string btnText = isCapturing ? "Press key / click..." : formatHotkeyBinding(state.keybinds.bindings[i]);
        if (isCapturing)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, colors.toggleActiveBg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colors.toggleActiveHovered);
        }
        else if (!conflicts.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Button, withAlpha(colors.statusWarning, 0.35f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, withAlpha(colors.statusWarning, 0.55f));
        }

        if (ImGui::Button((btnText + "##BindBtn").c_str(), ImVec2(btnW, 0.0f)))
        {
            state.keybinds.capturingAction = isCapturing ? -1 : i;
            skipCaptureFrame = true;
        }
        if (isCapturing || !conflicts.empty())
            ImGui::PopStyleColor(2);

        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::Button(translateText(state, "controls.reset_defaults", "Reset Hotkeys Defaults")))
    {
        resetKeybindsToDefaults(state.keybinds);
        saveAppSettings(state);
    }
}

#pragma endregion