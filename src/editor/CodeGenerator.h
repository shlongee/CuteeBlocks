// CodeGenerator.h : Converts canvas blocks into C++ code, maps GCC errors, and triggers compilation.
// link:HOW_IT_WORKS.md:Generating%20Code%20and%20Compiling
#pragma once

#include "Editor.h"
#include <string>

// Rebuilds `state.codeCache` (displayLines, lineBlockIds, fullSource) only when blocks changed
void rebuildCodeCacheIfNeeded(EditorState& state);

// Parses GCC error lines ("main.cpp:<line>:<col>: error: ...") and adds red/yellow markers in the Code Pane
void applyCompilerErrorMarkers(EditorState& state, const std::string& fullLog);

// Checks for compiler/libraries, opens the download modal if missing, or compiles and launches Game.exe
void triggerBuildAndRun(EditorState& state);