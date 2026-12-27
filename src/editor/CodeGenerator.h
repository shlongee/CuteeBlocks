// CodeGenerator.h : Converts canvas blocks (and nested expressions/branches) into C++, maps GCC errors & launches builds
#pragma once

#include "Editor.h"
#include <string>

// Rebuilds `state.codeCache` (displayLines, lineBlockIds, fullSource) only when blocks changed
void rebuildCodeCacheIfNeeded(EditorState& state);

// Returns a clean 1-line C++ preview for a single block (for tooltips and status bar)
std::string getBlockCppPreview(const EditorState& state, const Block& block);

// Returns full (possibly multi-line) C++ text for a single block (for the Details Modal)
std::string getBlockFullCppText(const EditorState& state, const Block& block);

// Parses GCC diagnostics ("main.cpp:<line>:<col>: error: ...") into Code Pane markers
void applyCompilerErrorMarkers(EditorState& state, const std::string& fullLog);

// Applies block-colored background tints (squiggle type 1) to match Generated C++ lines with canvas blocks
void applyCodePaneBlockHighlights(EditorState& state);

// Checks for compiler/libraries, opens the download modal if missing, or compiles and launches Game.exe
void triggerBuildAndRun(EditorState& state);