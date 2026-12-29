// CodeSync.h : Safe, fault-tolerant bidirectional C++ -> Blocks parser & live sync engine
#pragma once

#include <string>

struct EditorState;

// Switches between colored read-only "Blocks" view and editable "Edit C++" mode
void setCodePaneEditMode(EditorState& state, bool enableEdit);

// Parses `cppSource` and updates the block graph if balanced & valid (returns false without wiping Canvas on incomplete syntax)
bool syncCppSourceToBlocks(EditorState& state, const std::string& cppSource, std::string& outStatus);

// Polls debounced typing while in Edit C++ mode (call once per frame from renderEditorUI)
void pollCodeSync(EditorState& state);