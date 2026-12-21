// BlockCanvas.h : Canvas camera math, block rendering on the canvas, pill editing, and mouse/keyboard input
// link:HOW_IT_WORKS.md:Dragging%20and%20Snapping
#pragma once

#include "Editor.h"
#include <imgui.h>

// Combines canvas zoom with OS DPI scaling so blocks and InputText pills match 1:1 on any monitor
float effectiveZoom(const EditorState& state);

// Coordinate conversions between screen pixels (mouse/window) and infinite canvas world space
ImVec2 screenToWorld(ImVec2 screenPos, const EditorState& state);
ImVec2 worldToScreen(float worldX, float worldY, const EditorState& state);

// Start or cancel inline editing of a block's "{}" argument pill
void startEditingArgument(EditorState& state, int blockId, int argumentIndex, ImVec2 pillMin, ImVec2 pillMax, int branchIndex = -1);
void stopEditingArgument(EditorState& state);

// Switches tabs if needed, selects `blockId`, and centers/frames the canvas camera on it
void focusCanvasOnBlock(EditorState& state, int blockId);

// Renders the "Canvas" window: dot grid, SDF blocks, snap bar, inline pill InputText, and dragged stack
void drawBlockCanvasWindow(EditorState& state);

// Shared typed shape helper (used by both Canvas pills and Sidebar dynamic variable chips)
void drawTypedPillShape(ImDrawList* drawList, ImVec2 pillMin, ImVec2 pillMax,
    ValueType vt, float ez, ImU32 fillCol, ImU32 borderCol, float borderThick);