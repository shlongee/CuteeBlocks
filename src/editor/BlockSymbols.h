// BlockSymbols.h : Symbol discovery, color swatch lookup, numeric normalization, autocomplete & static bug warnings
#pragma once

#include "Editor.h"
#include <string>
#include <vector>

// Returns true for decimal literals like "0.5", "-.25", "1.0f"
bool isPlainDecimalNumber(const std::string& rawText);

// Resolves a swatch color from Color{ r, g, b, a }, a preset (MAGENTA), or a declared Color variable
bool tryResolvePillColorSwatch(const EditorState& state, const FieldSpec* field,
    const std::string& text, SDL_Color& outSwatch);

// Formats numeric literals per mode (hides trailing 'f' when hideFloatSuffix is enabled)
std::string formatSlotLiteralForDisplay(const EditorState& state, const ArgumentSlot& slot);

// Normalizes trailing 'f' on commit (adds 'f' for float decimals, strips 'f' for double/int)
void normalizeNumericSlotOnCommit(ArgumentSlot& slot);

// Trims accidental spaces on non-text slots and applies smart float 'f' inference from sibling operands
void normalizeSlotOnCommit(EditorState& state, Block& block, int branchIndex, int slotIndex);

std::vector<std::string>         collectDeclaredVariables(const EditorState& state);
std::vector<std::string>         collectDeclaredFunctions(const EditorState& state);
std::vector<std::string>         collectDeclaredTypes(const EditorState& state);
std::vector<std::string>         collectSuggestionsForField(const EditorState& state, const FieldSpec& field);
std::vector<TypedSuggestionChip> collectTypedSuggestionsForField(const EditorState& state,
    const FieldSpec& field, const ArgumentSlot* activeSlot);

// Rebuilds dynamic "My Variables & Functions" items, color swatches, dynamic slot types, and static warnings
void rebuildDynamicSymbolsAndWarnings(EditorState& state);

// Renames a declared variable, color, list, struct, enum, or function across all tabs as 1 undo step
int renameSymbolEverywhere(EditorState& state, int declBlockId, const std::string& oldName, const std::string& newName);

// Reorders two top-level declaration blocks (works whether chained together or separate)
bool reorderTopLevelDeclaration(EditorState& state, int sourceBlockId, int targetBlockId, bool placeAfter, bool recordUndo = true);