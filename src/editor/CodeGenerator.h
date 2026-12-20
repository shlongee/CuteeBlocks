// CodeGenerator.h : Converts canvas blocks (and nested expressions/branches) into safe C++, maps GCC errors, and builds.
#pragma once

#include "Editor.h"
#include <string>

// Rebuilds `state.codeCache` (displayLines, lineBlockIds, fullSource) only when blocks changed
void rebuildCodeCacheIfNeeded(EditorState& state);

// Returns a clean 1-line C++ preview for a single block (for tooltips / Easy-to-Real inspection)
std::string getBlockCppPreview(const EditorState& state, const Block& b);

// Returns full (possibly multi-line) C++ text for a single block (for the Details Plaque modal)
std::string getBlockFullCppText(const EditorState& state, const Block& b);

// Parses GCC error lines ("main.cpp:<line>:<col>: error: ...") and adds red/yellow markers in the Code Pane
void applyCompilerErrorMarkers(EditorState& state, const std::string& fullLog);

// Checks for compiler/libraries, opens the download modal if missing, or compiles and launches Game.exe
void triggerBuildAndRun(EditorState& state);