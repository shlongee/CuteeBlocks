// StarterGame.cpp : Spawns the built-in "Catch the Coin!" starter mini-game on launch!
// Want to change what blocks appear when CuteeBlocks! opens? This is the ONLY file you need to edit :3

#include "StarterGame.h"
#include "BlockTree.h"
#include <SDL3/SDL.h> // For SDL_Log() warning messages if a JSON template is missing
#include <string>
#include <vector>

#pragma region Tiny Local Helpers (only visible inside this file!)

// Note: Putting `static` before a helper function in a .cpp file means
// "keep this function private to StarterGame.cpp so other files don't collide with it :>"

// Spawns one block from its JSON template ID (like "cpp.var_float") and sets its pill values!
// Returns the new block's ID number, or -1 if that template wasn't found.
static int makeBlock(
    EditorState& state,
    const std::string& templateId,
    float x,
    float y,
    const std::vector<std::string>& customArgs = {})
{
    // Look up the recipe ("BlockTemplate") loaded from packs/*.json
    const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, templateId);
    if (!tmplt)
    {
        // Safety check! If you rename/delete a block in JSON later, you'll see a clear warning instead of a mystery bug :o
        SDL_Log("StarterGame oopsie: couldn't find block template '%s' :c", templateId.c_str());
        return -1;
    }

    int id = spawnBlock(state, *tmplt, x, y);

    // If we gave custom values for the {} pills, apply them explicitly!
    // (Passing them here means changing JSON defaults later won't accidentally break the starter game :D)
    if (!customArgs.empty())
        setBlockArguments(state, id, customArgs);

    return id;
}

// Snaps `belowId` right underneath `aboveId`.
// `parentId` tells the block whether it's sitting inside a Container block's { ... } mouth (-1 = floating free).
static void connectBelow(EditorState& state, int aboveId, int belowId, int parentId = -1)
{
    // `.contains()` is a super clean C++20 check: if either block failed to spawn (-1), just skip safely!
    if (!state.blocks.contains(aboveId) || !state.blocks.contains(belowId))
        return;

    state.blocks[aboveId].nextId = belowId;
    state.blocks[belowId].prevId = aboveId;
    state.blocks[belowId].parentId = parentId;
}

// Snaps `childId` as the VERY FIRST block inside a Container block's { ... } mouth (like `while` or `if`).
static void connectInside(EditorState& state, int containerId, int childId)
{
    if (!state.blocks.contains(containerId) || !state.blocks.contains(childId))
        return;

    if (state.blocks[containerId].branches.empty())
        state.blocks[containerId].branches.resize(1);
    state.blocks[containerId].branches[0].firstChildId = childId;
    state.blocks[childId].parentId = containerId;
    state.blocks[childId].parentBranchIndex = 0;
    state.blocks[childId].prevId = -1; // First inside a container has no block above it!
}

// Connects a whole vertical list of blocks top-to-bottom in one clean call!
static void connectSequence(EditorState& state, const std::vector<int>& blockIds, int parentId = -1)
{
    for (int i = 0; i + 1 < int(blockIds.size()); i++)
        connectBelow(state, blockIds[i], blockIds[i + 1], parentId);
}

// Puts a whole list of blocks INSIDE a Container block ({ ... }) top-to-bottom!
static void connectInsideSequence(EditorState& state, int containerId, const std::vector<int>& childIds)
{
    if (childIds.empty())
        return;

    connectInside(state, containerId, childIds[0]);
    connectSequence(state, childIds, containerId);
}

#pragma endregion

#pragma region Starter Mini-Game Builder

// Step-by-step:
// 1. Spawn all the individual blocks (variables, window setup, game loop, WASD movement, coin collision, drawing).
// 2. Snap them into one neat tree so `while` wraps movement + drawing, and each `if` wraps its action.
// 3. Bring the whole stack to the front draw layer and calculate exact pixel sizes/positions (`layoutAllBlocks`).
void spawnStarterBlocks(EditorState& state)
{
    float startX = 48.0f;
    float startY = 36.0f;

    // --- 1. Top Setup Blocks (Window + Player/Coin Variables) ---
    int bOnLaunch = makeBlock(state, "cpp.on_launch", startX, startY);
    int bInit = makeBlock(state, "raylib.init_window", startX, startY, { "800", "450", "Epic Game :3" });
    int bFps = makeBlock(state, "raylib.set_target_fps", startX, startY, { "60" });
    int bVarX = makeBlock(state, "cpp.var_float", startX, startY, { "x", "400" });
    int bVarY = makeBlock(state, "cpp.var_float", startX, startY, { "y", "225" });
    int bCoinX = makeBlock(state, "cpp.var_float", startX, startY, { "coinX", "600" });
    int bCoinY = makeBlock(state, "cpp.var_float", startX, startY, { "coinY", "225" });
    int bScore = makeBlock(state, "cpp.var_int", startX, startY, { "score", "0" });

    // --- 2. Main Game Loop Container ---
    int bWhile = makeBlock(state, "raylib.while_open", startX, startY);

    // --- 3. WASD Movement Blocks ---
    int bIfR = makeBlock(state, "raylib.if_key_down", startX, startY, { "KEY_D" });
    int bAddR = makeBlock(state, "cpp.add_assign", startX, startY, { "x", "5" });

    int bIfL = makeBlock(state, "raylib.if_key_down", startX, startY, { "KEY_A" });
    int bAddL = makeBlock(state, "cpp.add_assign", startX, startY, { "x", "-5" });

    int bIfU = makeBlock(state, "raylib.if_key_down", startX, startY, { "KEY_W" });
    int bAddU = makeBlock(state, "cpp.add_assign", startX, startY, { "y", "-5" });

    int bIfD = makeBlock(state, "raylib.if_key_down", startX, startY, { "KEY_S" });
    int bAddD = makeBlock(state, "cpp.add_assign", startX, startY, { "y", "5" });

    // --- 4. Coin Touch Check + Score + Respawn Coin ---
    // (Tip: `raylib.check_col_circles` also exists now if you ever want separate pill boxes instead of one code pill!)
    int bIfTouch = makeBlock(state, "cpp.if", startX, startY, { "CheckCollisionCircles({x, y}, 40, {coinX, coinY}, 20)" });
    int bAddScore = makeBlock(state, "cpp.add_assign", startX, startY, { "score", "1" });
    int bRandX = makeBlock(state, "raylib.get_random_value", startX, startY, { "coinX", "60", "740" });
    int bRandY = makeBlock(state, "raylib.get_random_value", startX, startY, { "coinY", "60", "390" });

    // --- 5. Drawing Frame + Shutdown ---
    int bBegin = makeBlock(state, "raylib.begin_drawing", startX, startY);
    int bClear = makeBlock(state, "raylib.clear_background", startX, startY, { "RAYWHITE" });
    int bCoin = makeBlock(state, "raylib.draw_circle", startX, startY, { "coinX", "coinY", "20", "GOLD" });
    int bPlayer = makeBlock(state, "raylib.draw_circle", startX, startY, { "x", "y", "40", "MAGENTA" });
    int bHint = makeBlock(state, "raylib.draw_text", startX, startY, { "Use WASD to catch the coin!", "20", "20", "22", "DARKGRAY" });
    int bScoreTxt = makeBlock(state, "raylib.draw_text_number", startX, startY, { "Score", "score", "20", "50", "24", "ORANGE" });
    int bEnd = makeBlock(state, "raylib.end_drawing", startX, startY);
    int bClose = makeBlock(state, "raylib.close_window", startX, startY);

    // --- 6. Wire Everything Together! ---
    // Main outer stack from "On launch" down to "CloseWindow();"
    connectSequence(state, {
        bOnLaunch, bInit, bFps, bVarX, bVarY, bCoinX, bCoinY, bScore, bWhile, bClose
        });

    // Everything sitting INSIDE `while (!WindowShouldClose()) { ... }`
    connectInsideSequence(state, bWhile, {
        bIfR, bIfL, bIfU, bIfD, bIfTouch,
        bBegin, bClear, bCoin, bPlayer, bHint, bScoreTxt, bEnd
        });

    // Everything sitting INSIDE each `if` block
    connectInsideSequence(state, bIfR, { bAddR });
    connectInsideSequence(state, bIfL, { bAddL });
    connectInsideSequence(state, bIfU, { bAddU });
    connectInsideSequence(state, bIfD, { bAddD });
    connectInsideSequence(state, bIfTouch, { bAddScore, bRandX, bRandY });

    // Make sure children render on top of their Container parents, then compute final box positions!
    if (bOnLaunch != -1)
        bringStackToFront(state, bOnLaunch);
    layoutAllBlocks(state);
}

#pragma endregion