// EditorUI.h : Top-level IDE layout, sidebars, code pane, status bar, modals & cleanup
#pragma once

#include "Editor.h"

// Polls background dialogs and toolchain downloads every frame, auto-running when ready
void updateSetupPlaque(EditorState& state);

// Renders the complete CuteeBlocks! IDE interface for the current frame
void renderEditorUI(EditorState& state);

// Shuts down GPU shaders, running game processes, mutexes & download threads cleanly
void cleanupEditor(EditorState& state);