// EditorUI.h : Top-level IDE layout, sidebars, code pane, status bar, modals, and cleanup
#pragma once

#include "Editor.h"

// Poll background dialogs and toolchain downloads every frame, auto-running when ready
void updateSetupPlaque(EditorState& state);

// Render the entire CuteeBlocks! IDE interface for the current frame
void renderEditorUI(EditorState& state);

// Shut down GPU shaders, running game processes, mutexes, and download threads cleanly
void cleanupEditor(EditorState& state);