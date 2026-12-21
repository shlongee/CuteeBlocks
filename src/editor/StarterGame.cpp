// StarterGame.cpp : Spawns the built-in "Catch the Coin!" starter mini-game using real typed Reporter blocks!
#include "StarterGame.h"
#include "BlockTree.h"
#include <SDL3/SDL.h>
#include <string>
#include <vector>

#pragma region Helpers

static int makeBlock(
    EditorState& state,
    const std::string& templateId,
    float x,
    float y,
    const std::vector<std::string>& customArgs = {})
{
    const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, templateId);
    if (!tmplt)
    {
        SDL_Log("StarterGame oopsie: couldn't find block template '%s' :c", templateId.c_str());
        return -1;
    }

    int id = spawnBlock(state, *tmplt, x, y);
    if (!customArgs.empty())
        setBlockArguments(state, id, customArgs);
    return id;
}

static void connectBelow(EditorState& state, int aboveId, int belowId, int parentId = -1)
{
    if (!state.blocks.contains(aboveId) || !state.blocks.contains(belowId))
        return;

    state.blocks[aboveId].nextId = belowId;
    state.blocks[belowId].prevId = aboveId;
    state.blocks[belowId].parentId = parentId;
    state.blocks[belowId].parentBranchIndex = 0;
}

static void connectInside(EditorState& state, int containerId, int childId)
{
    if (!state.blocks.contains(containerId) || !state.blocks.contains(childId))
        return;

    if (state.blocks[containerId].branches.empty())
        state.blocks[containerId].branches.resize(1);

    state.blocks[containerId].branches[0].firstChildId = childId;
    state.blocks[childId].parentId = containerId;
    state.blocks[childId].parentBranchIndex = 0;
    state.blocks[childId].prevId = -1;
}

static void connectSlot(EditorState& state, int parentId, int slotIndex, int reporterId)
{
    if (!state.blocks.contains(parentId) || !state.blocks.contains(reporterId))
        return;

    Block& parent = state.blocks[parentId];
    Block& rep    = state.blocks[reporterId];
    if (slotIndex < 0 || slotIndex >= int(parent.slots.size()))
        return;

    parent.slots[slotIndex].reporterBlockId = reporterId;
    rep.parentId = parentId;
    rep.parentBranchIndex = -1;
    rep.parentSlotIndex = slotIndex;
    rep.prevId = -1;
    rep.nextId = -1;
    parent.partsNeedToUpdate = true;
}

static void connectSequence(EditorState& state, const std::vector<int>& blockIds, int parentId = -1)
{
    for (int i = 0; i + 1 < int(blockIds.size()); i++)
        connectBelow(state, blockIds[i], blockIds[i + 1], parentId);
}

static void connectInsideSequence(EditorState& state, int containerId, const std::vector<int>& childIds)
{
    if (childIds.empty())
        return;
    connectInside(state, containerId, childIds[0]);
    connectSequence(state, childIds, containerId);
}

#pragma endregion

#pragma region Starter Mini-Game Builder

void spawnStarterBlocks(EditorState& state)
{
    float startX = 48.0f;
    float startY = 36.0f;

    // 1. Setup + Variables (unified cpp.var_typed!)
    int bOnLaunch = makeBlock(state, "cpp.on_launch", startX, startY);
    int bInit     = makeBlock(state, "raylib.init_window", startX, startY, { "800", "450", "Epic Game :3" });
    int bFps      = makeBlock(state, "raylib.set_target_fps", startX, startY, { "60" });
    int bVarX     = makeBlock(state, "cpp.var_typed", startX, startY, { "float", "x", "400" });
    int bVarY     = makeBlock(state, "cpp.var_typed", startX, startY, { "float", "y", "225" });
    int bCoinX    = makeBlock(state, "cpp.var_typed", startX, startY, { "float", "coinX", "600" });
    int bCoinY    = makeBlock(state, "cpp.var_typed", startX, startY, { "float", "coinY", "225" });
    int bScore    = makeBlock(state, "cpp.var_typed", startX, startY, { "int", "score", "0" });

    // 2. Game Loop Container
    int bWhile = makeBlock(state, "raylib.while_open", startX, startY);

    // 3. WASD Movement using single cpp.if + real IsKeyDown Reporter blocks!
    int bIfR  = makeBlock(state, "cpp.if", startX, startY);
    connectSlot(state, bIfR, 0, makeBlock(state, "raylib.val_key_down", startX, startY, { "KEY_D" }));
    int bAddR = makeBlock(state, "cpp.compound_assign", startX, startY, { "x", "+=", "5" });

    int bIfL  = makeBlock(state, "cpp.if", startX, startY);
    connectSlot(state, bIfL, 0, makeBlock(state, "raylib.val_key_down", startX, startY, { "KEY_A" }));
    int bAddL = makeBlock(state, "cpp.compound_assign", startX, startY, { "x", "+=", "-5" });

    int bIfU  = makeBlock(state, "cpp.if", startX, startY);
    connectSlot(state, bIfU, 0, makeBlock(state, "raylib.val_key_down", startX, startY, { "KEY_W" }));
    int bAddU = makeBlock(state, "cpp.compound_assign", startX, startY, { "y", "+=", "-5" });

    int bIfD  = makeBlock(state, "cpp.if", startX, startY);
    connectSlot(state, bIfD, 0, makeBlock(state, "raylib.val_key_down", startX, startY, { "KEY_S" }));
    int bAddD = makeBlock(state, "cpp.compound_assign", startX, startY, { "y", "+=", "5" });

    // 4. Nested Circle Collision Reporter (CheckCollisionCircles + two Vec2 reporters!)
    int bIfTouch  = makeBlock(state, "cpp.if", startX, startY);
    int bCol      = makeBlock(state, "raylib.val_col_circles", startX, startY, { "{0, 0}", "40", "{0, 0}", "20" });
    connectSlot(state, bCol, 0, makeBlock(state, "raylib.val_vec2", startX, startY, { "x", "y" }));
    connectSlot(state, bCol, 2, makeBlock(state, "raylib.val_vec2", startX, startY, { "coinX", "coinY" }));
    connectSlot(state, bIfTouch, 0, bCol);

    int bAddScore = makeBlock(state, "cpp.compound_assign", startX, startY, { "score", "+=", "1" });
    int bSetCoinX = makeBlock(state, "cpp.compound_assign", startX, startY, { "coinX", "=", "0" });
    connectSlot(state, bSetCoinX, 2, makeBlock(state, "raylib.val_random", startX, startY, { "60", "740" }));
    int bSetCoinY = makeBlock(state, "cpp.compound_assign", startX, startY, { "coinY", "=", "0" });
    connectSlot(state, bSetCoinY, 2, makeBlock(state, "raylib.val_random", startX, startY, { "60", "390" }));

    // 5. Drawing Frame + Cap CloseWindow()
    int bBegin    = makeBlock(state, "raylib.begin_drawing", startX, startY);
    int bClear    = makeBlock(state, "raylib.clear_background", startX, startY, { "RAYWHITE" });
    int bCoin     = makeBlock(state, "raylib.draw_circle", startX, startY, { "coinX", "coinY", "20", "GOLD" });
    int bPlayer   = makeBlock(state, "raylib.draw_circle", startX, startY, { "x", "y", "40", "MAGENTA" });
    int bHint     = makeBlock(state, "raylib.draw_text", startX, startY, { "Use WASD to catch the coin!", "20", "20", "22", "DARKGRAY" });
    int bScoreTxt = makeBlock(state, "raylib.draw_text_number", startX, startY, { "Score", "score", "20", "50", "24", "ORANGE" });
    int bEnd      = makeBlock(state, "raylib.end_drawing", startX, startY);
    int bClose    = makeBlock(state, "raylib.close_window", startX, startY);

    // 6. Wire everything together!
    connectSequence(state, {
        bOnLaunch, bInit, bFps, bVarX, bVarY, bCoinX, bCoinY, bScore, bWhile, bClose
    });
    connectInsideSequence(state, bWhile, {
        bIfR, bIfL, bIfU, bIfD, bIfTouch,
        bBegin, bClear, bCoin, bPlayer, bHint, bScoreTxt, bEnd
    });
    connectInsideSequence(state, bIfR, { bAddR });
    connectInsideSequence(state, bIfL, { bAddL });
    connectInsideSequence(state, bIfU, { bAddU });
    connectInsideSequence(state, bIfD, { bAddD });
    connectInsideSequence(state, bIfTouch, { bAddScore, bSetCoinX, bSetCoinY });

    if (bOnLaunch != -1)
        bringStackToFront(state, bOnLaunch);
    layoutAllBlocks(state);
}

#pragma endregion