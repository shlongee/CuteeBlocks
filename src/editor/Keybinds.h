// Keybinds.h : Full keyboard & mouse hotkey rebinding, conflict detection & live Keyboard/Mouse visualizer
#pragma once

#include <imgui.h>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

struct EditorState;

#pragma region Types

enum class HotkeyAction
{
    RunBuild,
    SaveProject,
    SaveProjectAs,
    OpenProject,
    NewProject,

    Undo,
    Redo,
    Copy,
    CopyStack,
    Paste,
    Duplicate,
    DuplicateStack,
    SelectAll,
    DeleteSingle,
    DeleteStack,

    PanCamera,
    BoxSelect,
    ContextMenu,
    NavBack,
    NavForward,

    SyncCode,
    COUNT
};

struct HotkeyBinding
{
    bool             isMouse = false;
    ImGuiKey         key = ImGuiKey_None;
    ImGuiMouseButton mouseButton = ImGuiMouseButton_Left;
    bool             ctrl = false;
    bool             shift = false;
    bool             alt = false;

    bool matches(const HotkeyBinding& other) const
    {
        return isMouse == other.isMouse &&
            (isMouse ? mouseButton == other.mouseButton : key == other.key) &&
            ctrl == other.ctrl && shift == other.shift && alt == other.alt;
    }
};

struct KeybindState
{
    HotkeyBinding bindings[int(HotkeyAction::COUNT)]{};
    bool          initialized = false;
    int           capturingAction = -1; // -1 = not listening; >=0 = waiting for key or mouse press
};

#pragma endregion

#pragma region Public Functions

void resetKeybindsToDefaults(KeybindState& kb);
void ensureKeybindsInitialized(KeybindState& kb);

bool isHotkeyPressed(const EditorState& state, HotkeyAction action, bool repeat = false);
bool isHotkeyMouseClicked(const EditorState& state, HotkeyAction action);
bool isHotkeyMouseDown(const EditorState& state, HotkeyAction action);

std::string formatHotkeyBinding(const HotkeyBinding& binding);
std::string getHotkeyLabel(const EditorState& state, HotkeyAction action);
std::vector<HotkeyAction> findHotkeyConflicts(const KeybindState& kb, HotkeyAction action);

void loadKeybindsFromJson(KeybindState& kb, const nlohmann::json& doc);
nlohmann::json serializeKeybindsToJson(const KeybindState& kb);

// Draws the cute color-coded ANSI Keyboard + Mouse visualizer & full rebind list inside Settings -> Controls
void drawControlsSettingsTab(EditorState& state);

#pragma endregion