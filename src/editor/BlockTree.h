// BlockTree.h : Block dimensions, tree traversal, snapping, spawning, deleting, and pill layout.
// link:HOW_IT_WORKS.md:How%20Blocks%20Form%20a%20Tree
#pragma once

#include "Editor.h"
#include <imgui.h>
#include <string>
#include <vector>

#pragma region Block Geometry Constants

// Unscaled (zoom = 1.0) world dimensions of blocks on the canvas.
inline constexpr float BLOCK_HEIGHT = 44.0f;
inline constexpr float HAT_HEIGHT = 48.0f;
inline constexpr float BLOCK_CORNER_RADIUS = 6.0f;
inline constexpr float CONTAINER_HEADER_H = 44.0f;
inline constexpr float CONTAINER_SPINE_W = 24.0f;
inline constexpr float CONTAINER_FOOTER_H = 22.0f;
inline constexpr float CONTAINER_MIN_INNER_H = 40.0f;

#pragma endregion

#pragma region Data Types

// Describes the closest valid snap magnet spot while dragging a block
struct SnapTarget
{
    bool valid = false;
    int targetId = -1;
    bool insideContainer = false; // true = snap inside Container's {...}; false = snap directly below
    float previewX = 0.0f;
    float previewY = 0.0f;
    float previewW = 160.0f;
    float bestDist = 999999.0f;
};

#pragma endregion

#pragma region Lookup & Helpers

float getBlockHeaderHeight(BlockKind kind);

// Look up a Block by ID in O(1) time, or return nullptr if not found
Block* findBlock(EditorState& state, int id);
const Block* findBlock(const EditorState& state, int id);

// Returns metadata (number / variable / dropdown / color swatch) for argument `argIndex`, or nullptr
const FieldSpec* getBlockFieldSpec(const EditorState& state, const Block& b, int argIndex);

// Mark generated C++ cache as dirty; clears temporary green status messages while keeping errors visible
void markCodeNeedToUpdate(EditorState& state);

#pragma endregion

#pragma region Tree Queries & Hit Testing

// True if `searchId` is `rootId` itself or anywhere below/inside `rootId` (prevents self-snapping cycles)
bool isInSubtree(const EditorState& state, int rootId, int searchId);

// Walk upward through prevId and parentId to find the top-most root block of a stack
int findRootId(const EditorState& state, int blockId);

// Walk downward through nextId to find the bottom-most block in the same chain
int findLowestInChainId(const EditorState& state, int blockId);

// True if world coordinates touch a Block's solid body (ignores the empty mouth inside Containers)
bool hitTestBlock(const Block& b, ImVec2 worldPos);

// Check blocks front-to-back and return the top-most hit Block ID, or -1
int findTopBlockAt(const EditorState& state, ImVec2 worldPos);

// Find the closest valid snap target for `draggedId`
SnapTarget findSnapTarget(const EditorState& state, int draggedId);

#pragma endregion

#pragma region Pill Layout & Variables

// Measure text widths and compute local pill hitboxes at zoom = 1.0
void measureBlockParts(const EditorState& state, Block& b, ImFont* blockFont);

// Collect unique variable names declared by blocks currently on the canvas.
std::vector<std::string> collectDeclaredVariables(const EditorState& state);

#pragma endregion

#pragma region Block Actions (Spawn, Drag, Snap, Delete)

// Create a new Block from a template at world position (x, y) and return its ID
int spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y);

// Update a Block's argument pills and rebuild its combined C++ label
void setBlockArguments(EditorState& state, int blockId, std::vector<std::string> newArguments);

// Spawn a template block centered at `worldCenter`, select it, and sync Code Pane scroll
void spawnTemplateInCenter(EditorState& state, const BlockTemplate& tmplt, ImVec2 worldCenter);

// Move an entire connected stack to the top of `zOrder` (keeps children in front of Container parents)
void bringStackToFront(EditorState& state, int rootId);

// Recalculate x/y positions and Container heights for all stacks on the canvas
void layoutAllBlocks(EditorState& state);

// Delete all currently selected blocks (keeps inner children if `deleteContainedChildren` is false)
void deleteSelectedBlocks(EditorState& state, bool deleteContainedChildren);

// Delete `rootId` and everything attached below or inside it
void deleteStackById(EditorState& state, int rootId);

// Detach `clickedId` (or extract just 1 block if `singleBlockOnly` is true) and start dragging
void beginDraggingBlock(EditorState& state, int clickedId, ImVec2 worldClickPos, bool singleBlockOnly);

// Snap the currently dragged block/stack into the nearest valid SnapTarget
void snapDraggedBlock(EditorState& state);

#pragma endregion