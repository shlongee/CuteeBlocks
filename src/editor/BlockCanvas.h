// BlockCanvas.h : Canvas camera math, SDF block rendering, pill editing, tab bar & mouse/keyboard input
#pragma once

#include "Editor.h"
#include <imgui.h>

// Combines canvas zoom with OS DPI scaling so blocks and readout pills match 1:1 on any monitor
float effectiveZoom(const EditorState& state);

// Coordinate conversions between screen pixels and infinite canvas world space
ImVec2 screenToWorld(ImVec2 screenPosition, const EditorState& state);
ImVec2 worldToScreen(float worldX, float worldY, const EditorState& state);

// Start or commit inline editing of a block's "{}" argument pill (-1 = main header, 0..N-1 = branch)
void startEditingArgument(EditorState& state, int blockId, int argumentIndex,
    ImVec2 pillMin, ImVec2 pillMax, int branchIndex = -1);
void stopEditingArgument(EditorState& state, bool clearActiveId = true);

// Unfolds any folded ancestor containers, switches tabs if needed, selects `blockId`, and centers camera on it
void focusCanvasOnBlock(EditorState& state, int blockId);

bool canNavigateCameraBack(const EditorState& state);
bool canNavigateCameraForward(const EditorState& state);
void pushCameraNavSnapshot(EditorState& state);
void navigateCameraBack(EditorState& state);
void navigateCameraForward(EditorState& state);

// Renders the "Canvas" window: script tab bar, dot grid, SDF blocks, snap bar, inline pill & dragged stacks
void drawBlockCanvasWindow(EditorState& state);

// Shared typed pill shape helper (used by Canvas pills and Sidebar dynamic symbol chips)
void drawTypedPillShape(ImDrawList* drawList, ImVec2 pillMin, ImVec2 pillMax,
    ValueType valueType, float effectiveScale, ImU32 fillColor, ImU32 borderColor, float borderThickness);