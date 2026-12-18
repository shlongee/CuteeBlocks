// EditorUI.h : Top-level IDE layout, sidebars, code pane, status bar, download modal, and cleanup
#pragma once

#include "Editor.h"

// Poll the background toolchain download thread every frame and auto-run when ready
void updateSetupPlaque(EditorState& state);

// Render the entire CuteeBlocks! IDE interface for the current frame
void renderEditorUI(EditorState& state);

// Shut down GPU shaders, running game processes, and download threads cleanly
void cleanupEditor(EditorState& state);