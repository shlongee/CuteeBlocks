// CuteeTheme.h : Visual styling, ImGui palette, C++ code syntax colors, and text drawing helpers.
#pragma once

#include "Editor.h"
#include <imgui.h>
#include <string>

// Apply the twilight blue ImGui theme and scale UI metrics for the monitor's DPI
void applyCuteeTheme(float dpiScale);

// Configure C++ syntax highlighting palette and initial text in ImGuiColorTextEdit
void initCodeEditor(EditorState& state);

// Draws bold text cleanly without needing a separate bold .ttf font file :3
void drawBoldText(ImDrawList* drawList, ImFont* font, float fontSize, ImVec2 pos, ImU32 color, const std::string& text);