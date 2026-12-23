// StarterGame.cpp : Extracts embedded kitty sprites + font and spawns the 3-tab "Kitty Coin Catcher!" game!
#include "StarterGame.h"
#include "BlockTree.h"
#include "CuteeUtils.h"
#include "Localization.h"
#include <SDL3/SDL.h>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace filesystem = std::filesystem;

extern const unsigned char kStarterKitty0Png[];
extern const std::size_t   kStarterKitty0PngSize;

extern const unsigned char kStarterKitty1Png[];
extern const std::size_t   kStarterKitty1PngSize;

extern const unsigned char kUiFontTtf[];
extern const std::size_t   kUiFontTtfSize;

#pragma region Asset Extraction

static void writeEmbeddedAssetIfNeeded(const filesystem::path& outPath, const unsigned char* bytes, std::size_t size)
{
    std::error_code ec;
    if (filesystem::exists(outPath, ec) && filesystem::file_size(outPath, ec) == size)
        return;

    std::ofstream out(outPath, std::ios::binary);
    if (out)
        out.write(reinterpret_cast<const char*>(bytes), std::streamsize(size));
}

void ensureStarterAssetsExtracted()
{
    filesystem::path assetsDir = findAppRootDir() / "Your Project" / "assets";
    std::error_code ec;
    filesystem::create_directories(assetsDir, ec);
    if (ec)
        return;

    writeEmbeddedAssetIfNeeded(assetsDir / "kitty_0.png", kStarterKitty0Png, kStarterKitty0PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "kitty_1.png", kStarterKitty1Png, kStarterKitty1PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "font.ttf",    kUiFontTtf,        kUiFontTtfSize);
}

#pragma endregion

#pragma region Block Wiring Helpers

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

static void connectBelow(EditorState& state, int aboveId, int belowId, int parentId = -1, int branchIdx = 0)
{
    if (!state.blocks.contains(aboveId) || !state.blocks.contains(belowId))
        return;

    state.blocks[aboveId].nextId = belowId;
    state.blocks[belowId].prevId = aboveId;
    state.blocks[belowId].parentId = parentId;
    state.blocks[belowId].parentBranchIndex = branchIdx;
}

static void connectInsideBranch(EditorState& state, int containerId, int branchIdx, const std::vector<int>& childIds)
{
    if (childIds.empty() || !state.blocks.contains(containerId))
        return;

    Block& container = state.blocks[containerId];
    if (branchIdx < 0 || branchIdx >= int(container.branches.size()))
        return;

    container.branches[branchIdx].firstChildId = childIds[0];
    state.blocks[childIds[0]].parentId = containerId;
    state.blocks[childIds[0]].parentBranchIndex = branchIdx;
    state.blocks[childIds[0]].prevId = -1;

    for (int i = 0; i + 1 < int(childIds.size()); i++)
        connectBelow(state, childIds[i], childIds[i + 1], containerId, branchIdx);
}

static void connectInsideSequence(EditorState& state, int containerId, const std::vector<int>& childIds)
{
    if (state.blocks.contains(containerId) && state.blocks[containerId].branches.empty())
        state.blocks[containerId].branches.resize(1);
    connectInsideBranch(state, containerId, 0, childIds);
}

static void connectSequence(EditorState& state, const std::vector<int>& blockIds, int parentId = -1, int branchIdx = 0)
{
    for (int i = 0; i + 1 < int(blockIds.size()); i++)
        connectBelow(state, blockIds[i], blockIds[i + 1], parentId, branchIdx);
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

static void connectBranchSlot(EditorState& state, int parentId, int branchIdx, int slotIndex, int reporterId)
{
    if (!state.blocks.contains(parentId) || !state.blocks.contains(reporterId))
        return;

    Block& parent = state.blocks[parentId];
    Block& rep    = state.blocks[reporterId];
    if (branchIdx < 0 || branchIdx >= int(parent.branches.size()))
        return;
    if (slotIndex < 0 || slotIndex >= int(parent.branches[branchIdx].slots.size()))
        return;

    parent.branches[branchIdx].slots[slotIndex].reporterBlockId = reporterId;
    rep.parentId = parentId;
    rep.parentBranchIndex = branchIdx;
    rep.parentSlotIndex = slotIndex;
    rep.prevId = -1;
    rep.nextId = -1;
    parent.partsNeedToUpdate = true;
}

static int addExtraBranch(EditorState& state, int containerId, BranchKind kind, const std::string& val, bool isInline)
{
    if (!state.blocks.contains(containerId))
        return -1;

    Block& b = state.blocks[containerId];
    BlockBranch br;
    br.kind = kind;
    br.isInline = isInline;
    br.innerHeight = CONTAINER_MIN_INNER_H;

    if (kind == BranchKind::ElseIf)
    {
        br.codeFormat = "else if ({})";
        br.easyFormat = "else if {}";
        br.cppFormat  = "else if ({})";
        br.headerHeight = isInline ? BLOCK_HEIGHT : 34.0f;
        br.slots = { { val, val, -1, ValueType::Bool, NumericKind::None, "", true } };
    }
    else if (kind == BranchKind::Else)
    {
        br.codeFormat = "else";
        br.easyFormat = "otherwise";
        br.cppFormat  = "else";
        br.headerHeight = isInline ? BLOCK_HEIGHT : 34.0f;
    }
    else if (kind == BranchKind::Case)
    {
        br.codeFormat = "case {}";
        br.easyFormat = "when {}";
        br.cppFormat  = "case {}";
        br.blockOpen  = ": {";
        br.blockClose = "} break;";
        br.headerHeight = 34.0f;
        br.slots = { { val, val, -1, ValueType::Comparable, NumericKind::Int, "", true } };
    }

    int idx = int(b.branches.size());
    b.branches.push_back(std::move(br));
    return idx;
}

static int makeJoinedNumberText(EditorState& state, const std::string& labelWithColon, const std::string& numExpr, bool useCustomCeil)
{
    int joinId = makeBlock(state, "cpp.val_join_text", 0, 0, { "\"" + labelWithColon + ": \"", "0" });
    int toStrId = makeBlock(state, "cpp.val_to_string", 0, 0, { numExpr });
    if (useCustomCeil)
        connectSlot(state, toStrId, 0, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "int(std::ceil(" + numExpr + "))" }));
    connectSlot(state, joinId, 1, toStrId);
    return joinId;
}

#pragma endregion

#pragma region Starter Showcase Game Builder

void spawnStarterBlocks(EditorState& state)
{
    ensureStarterAssetsExtracted();

    std::string winTitle = trStarter(state, "window_title", "Whiskers' Ocean :3");
    std::string tabMainName = trStarter(state, "tab_main", "Main");
    std::string tabPlayerName = trStarter(state, "tab_player", "Whiskers");
    std::string tabWorldName = trStarter(state, "tab_world", "Ocean & Fish");
    std::string menuTitle = trStarter(state, "menu_title", "WHISKERS' OCEAN");
    std::string menuHint = trStarter(state, "menu_hint", "Press ENTER or SPACE to dive in!");
    std::string hudScore = trStarter(state, "hud_score", "Fish");
    std::string hudTime = trStarter(state, "time_label", "Time");
    std::string hudMove = trStarter(state, "hud_move", "WASD — swim  |  R — restart");
    std::string overTitle = trStarter(state, "gameover_title", "Splash! Time's Up!");
    std::string overHint = trStarter(state, "gameover_hint", "Press R to swim again!");

    std::string sState = trStarter(state, "struct_state", "GameState");
    std::string sBubble = trStarter(state, "struct_bubble", "Bubble");
    std::string sFish = trStarter(state, "struct_fish", "Fish");
    std::string sKitty = trStarter(state, "struct_player", "Kitty");
    std::string vState = trStarter(state, "var_state", "gameState");
    std::string vKitty = trStarter(state, "var_player", "whiskers");
    std::string vBubbles = trStarter(state, "var_bubbles", "bubbles");
    std::string vFishes = trStarter(state, "var_fishes", "fishes");
    std::string vScore = trStarter(state, "var_score", "score");
    std::string vTimer = trStarter(state, "var_timer", "timeLeft");
    std::string vDt = trStarter(state, "var_dt", "dt");
    std::string vTex0 = trStarter(state, "var_tex0", "whiskers0");
    std::string vTex1 = trStarter(state, "var_tex1", "whiskers1");
    std::string vFont = "uiFont";

    std::string fUpdateKitty = trStarter(state, "func_update_player", "UpdateWhiskers");
    std::string fSpawnBubble = trStarter(state, "func_spawn_bubble", "SpawnBubble");
    std::string fSpawnFish = trStarter(state, "func_spawn_fish", "SpawnFish");
    std::string fUpdateOcean = trStarter(state, "func_update_ocean", "UpdateOcean");
    std::string fDrawOcean = trStarter(state, "func_draw_ocean", "DrawOcean");

    // Named Color Palette (change any color in 1 click!)
    std::string cWaterTop = trStarter(state, "col_water_top", "waterTop");
    std::string cWaterBot = trStarter(state, "col_water_bot", "waterDeep");
    std::string cSunRay = trStarter(state, "col_sunray", "sunRay");
    std::string cSand = trStarter(state, "col_sand", "sandColor");
    std::string cSandDark = trStarter(state, "col_sand_dark", "sandShade");
    std::string cKelp = trStarter(state, "col_kelp", "kelpColor");
    std::string cCoral = trStarter(state, "col_coral", "coralColor");
    std::string cBubble = trStarter(state, "col_bubble", "bubbleColor");
    std::string cFishA = trStarter(state, "col_fish_a", "fishCoral");
    std::string cFishB = trStarter(state, "col_fish_b", "fishGold");
    std::string cFishC = trStarter(state, "col_fish_c", "fishPink");
    std::string cFishEye = trStarter(state, "col_fish_eye", "fishEye");
    std::string cAura = trStarter(state, "col_aura", "kittyGlow");
    std::string cCard = trStarter(state, "col_card", "cardBg");
    std::string cTxtTitle = trStarter(state, "col_txt_title", "titleColor");
    std::string cTxtLight = trStarter(state, "col_txt_light", "textLight");
    std::string cTxtGold = trStarter(state, "col_txt_gold", "textGold");
    std::string cTxtAqua = trStarter(state, "col_txt_aqua", "textAqua");

    std::string stMenu = sState + "::STATE_MENU";
    std::string stPlay = sState + "::STATE_PLAY";
    std::string stOver = sState + "::STATE_OVER";

    state.tabs = {
        { 0, tabMainName,   0.0f, 0.0f, 0.85f },
        { 1, tabPlayerName, 0.0f, 0.0f, 0.92f },
        { 2, tabWorldName,  0.0f, 0.0f, 0.82f }
    };
    state.nextTabId = 3;

    // =========================================================================
    // TAB 1: Main (Tidy Game Loop + Single Connected Data/Color Stack)
    // =========================================================================
    state.activeTabId = 0;
    float xMain = 40.0f, yMain = 30.0f;
    float xTop = 780.0f;

    int eState = makeBlock(state, "cpp.enum", xTop, 30.0f, { sState });
    connectInsideSequence(state, eState, {
        makeBlock(state, "cpp.enum_value", xTop, 0,{ "STATE_MENU" }),
        makeBlock(state, "cpp.enum_value", xTop, 0,{ "STATE_PLAY" }),
        makeBlock(state, "cpp.enum_value", xTop, 0,{ "STATE_OVER" })
        });

    int stBubble = makeBlock(state, "cpp.struct", xTop, 0, { sBubble });
    connectInsideSequence(state, stBubble, {
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "x", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "y", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "r", "5" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "speed", "40" })
        });

    int stFish = makeBlock(state, "cpp.struct", xTop, 0, { sFish });
    connectInsideSequence(state, stFish, {
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "x", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "y", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "vx", "90" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "phase", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "int",   "kind", "0" })
        });

    int stKitty = makeBlock(state, "cpp.struct", xTop, 0, { sKitty });
    connectInsideSequence(state, stKitty, {
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "x", "400" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "y", "225" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "speed", "265" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "anim", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "int",   "frame", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "bool",  "moving", "false" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "bool",  "facingRight", "true" })
        });

    std::vector<int> topStack = {
        eState, stBubble, stFish, stKitty,
        makeBlock(state, "raylib.global_color", xTop, 0,{ cWaterTop, "Color{ 28, 178, 212, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cWaterBot, "Color{ 10, 52, 108, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cSunRay,   "Color{ 205, 250, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cSand,     "Color{ 238, 206, 148, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cSandDark, "Color{ 212, 176, 118, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cKelp,     "Color{ 44, 178, 128, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cCoral,    "Color{ 255, 130, 152, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cBubble,   "Color{ 215, 248, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishA,    "Color{ 255, 130, 92, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishB,    "Color{ 255, 216, 92, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishC,    "Color{ 255, 142, 205, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishEye,  "Color{ 18, 28, 56, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cAura,     "Color{ 170, 245, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cCard,     "Color{ 8, 34, 72, 195 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtTitle, "Color{ 255, 232, 140, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtLight, "Color{ 232, 248, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtGold,  "Color{ 255, 224, 118, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtAqua,  "Color{ 140, 245, 240, 255 }" }),
        makeBlock(state, "cpp.global_var",        xTop, 0,{ "int", vState, stMenu }),
        makeBlock(state, "cpp.global_struct_var", xTop, 0,{ sKitty, vKitty, "{}" }),
        makeBlock(state, "cpp.global_list",       xTop, 0,{ sBubble, vBubbles }),
        makeBlock(state, "cpp.global_list",       xTop, 0,{ sFish, vFishes }),
        makeBlock(state, "cpp.global_var",        xTop, 0,{ "int", vScore, "0" }),
        makeBlock(state, "cpp.global_var",        xTop, 0,{ "float", vTimer, "30.0f" })
    };
    connectSequence(state, topStack);

    // Clean, ultra-readable On launch stack
    int bLaunch = makeBlock(state, "cpp.on_launch", xMain, yMain);
    int bInit = makeBlock(state, "raylib.init_window", 0, 0, { "800", "450", winTitle });
    int bFps = makeBlock(state, "raylib.set_target_fps", 0, 0, { "60" });
    int bFont = makeBlock(state, "raylib.load_font_unicode", 0, 0, { vFont, "assets/font.ttf", "46" });
    int bTex0 = makeBlock(state, "raylib.load_texture", 0, 0, { vTex0, "assets/kitty_0.png" });
    int bTex1 = makeBlock(state, "raylib.load_texture", 0, 0, { vTex1, "assets/kitty_1.png" });

    int bBloom    = makeBlock(state, "vfx.bloom",        0, 0, { "0.68f", "0.42f", "1.8f" });
    int bFlare    = makeBlock(state, "vfx.lens_flare",   0, 0, { "0.28f", "4" });
    int bColAdj   = makeBlock(state, "vfx.color_adjust", 0, 0, { "0.06f", "1.06f", "1.14f", "-0.04f" });
    int bTonemap  = makeBlock(state, "vfx.tonemap",      0, 0, { "1" });
    int bVignette = makeBlock(state, "vfx.vignette",     0, 0, { "0.32f", "0.62f", cCard });
    int bGrain    = makeBlock(state, "vfx.film_grain",   0, 0, { "0.14f" });

    int bPopBub = makeBlock(state, "cpp.repeat", 0, 0, { "22" });
    connectInsideSequence(state, bPopBub, { makeBlock(state, "cpp.call_func", 0, 0,{ fSpawnBubble, "" }) });

    int bPopFish = makeBlock(state, "cpp.repeat", 0, 0, { "7" });
    connectInsideSequence(state, bPopFish, { makeBlock(state, "cpp.call_func", 0, 0,{ fSpawnFish, "" }) });

    int bWhile = makeBlock(state, "raylib.while_open", 0, 0);

    int bDt = makeBlock(state, "cpp.var_typed", 0, 0, { "float", vDt, "0" });
    connectSlot(state, bDt, 2, makeBlock(state, "raylib.val_frame_time", 0, 0));

    int bCallOceanUpd = makeBlock(state, "cpp.call_func", 0, 0, { fUpdateOcean, vDt });

    auto makeResetSequence = [&]() -> std::vector<int> {
        int rLoop = makeBlock(state, "cpp.repeat", 0, 0, { "7" });
        connectInsideSequence(state, rLoop, { makeBlock(state, "cpp.call_func", 0, 0,{ fSpawnFish, "" }) });
        return {
            makeBlock(state, "cpp.compound_assign", 0, 0,{ vState, "=", stPlay }),
            makeBlock(state, "cpp.compound_assign", 0, 0,{ vScore, "=", "0" }),
            makeBlock(state, "cpp.compound_assign", 0, 0,{ vTimer, "=", "30.0f" }),
            makeBlock(state, "cpp.list_clear", 0, 0,{ vFishes }),
            rLoop
        };
        };

    int bSwitch = makeBlock(state, "cpp.switch", 0, 0, { vState });
    state.blocks[bSwitch].branches[0].slots[0].literal = stMenu;
    state.blocks[bSwitch].branches[0].slots[0].shadowLiteral = stMenu;
    int brPlay = addExtraBranch(state, bSwitch, BranchKind::Case, stPlay, false);
    int brOver = addExtraBranch(state, bSwitch, BranchKind::Case, stOver, false);

    // MENU
    int bMenuStart = makeBlock(state, "cpp.if", 0, 0);
    int bMenuOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bMenuOr, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_ENTER" }));
    connectSlot(state, bMenuOr, 2, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_SPACE" }));
    connectSlot(state, bMenuStart, 0, bMenuOr);
    connectInsideBranch(state, bMenuStart, 0, makeResetSequence());
    connectInsideBranch(state, bSwitch, 0, { bMenuStart });

    // PLAY
    int bCallKitty = makeBlock(state, "cpp.call_func", 0, 0, { fUpdateKitty, vDt });
    int bDecTime = makeBlock(state, "cpp.compound_assign", 0, 0, { vTimer, "-=", vDt });

    int bIfRestart = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfRestart, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_R" }));
    connectInsideBranch(state, bIfRestart, 0, makeResetSequence());

    int bIfTimeUp = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bIfTimeUp].branches[0].isInline = true;
    connectSlot(state, bIfTimeUp, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vTimer, "<=", "0.0f" }));
    connectInsideBranch(state, bIfTimeUp, 0, { makeBlock(state, "cpp.compound_assign", 0, 0,{ vState, "=", stOver }) });

    int bRevFish = makeBlock(state, "cpp.list_reverse_for", 0, 0, { vFishes });
    int bIfCatch = makeBlock(state, "cpp.if", 0, 0);
    int bCol = makeBlock(state, "raylib.val_col_circles", 0, 0, { "{0, 0}", "38", "{0, 0}", "20" });
    connectSlot(state, bCol, 0, makeBlock(state, "raylib.val_vec2", 0, 0, { vKitty + ".x", vKitty + ".y" }));
    connectSlot(state, bCol, 2, makeBlock(state, "raylib.val_vec2", 0, 0, { vFishes + "[i].x", vFishes + "[i].y" }));
    connectSlot(state, bIfCatch, 0, bCol);
    connectInsideBranch(state, bIfCatch, 0, {
         makeBlock(state, "vfx.spawn_particles", 0, 0, { vFishes + "[i].x", vFishes + "[i].y", "18", cFishB, "150.0f", "0.55f" }),
         makeBlock(state, "vfx.screen_shake", 0, 0, { "4.2f" }),
         makeBlock(state, "cpp.compound_assign", 0, 0, { vScore, "+=", "1" }),
         makeBlock(state, "cpp.list_remove_at", 0, 0, { vFishes, vFishes, "i" }),
         makeBlock(state, "cpp.call_func", 0, 0, { fSpawnFish, "" })
     });
    connectInsideSequence(state, bRevFish, { bIfCatch });
    connectInsideBranch(state, bSwitch, brPlay, { bCallKitty, bDecTime, bIfRestart, bIfTimeUp, bRevFish });

    // OVER
    int bOverRestart = makeBlock(state, "cpp.if", 0, 0);
    int bOverOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bOverOr, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_R" }));
    connectSlot(state, bOverOr, 2, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_ENTER" }));
    connectSlot(state, bOverRestart, 0, bOverOr);
    connectInsideBranch(state, bOverRestart, 0, makeResetSequence());
    connectInsideBranch(state, bSwitch, brOver, { bOverRestart });

    // Rendering Frame (clean, short, super readable!)
    int bClear = makeBlock(state, "raylib.clear_background", 0, 0, { cWaterBot });
    int bCallDrawOcean = makeBlock(state, "cpp.call_func", 0, 0, { fDrawOcean, "" });

    int bKittyAura = makeBlock(state, "raylib.draw_circle", 0, 0, { vKitty + ".x", vKitty + ".y", "42", cAura });
    connectSlot(state, bKittyAura, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { cAura, "0.20f" }));

    int bIfAnim = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bIfAnim].branches[0].isInline = true;
    int brAnimElse = addExtraBranch(state, bIfAnim, BranchKind::Else, "", true);
    connectSlot(state, bIfAnim, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vKitty + ".frame", "==", "1" }));
    int bDrawF1 = makeBlock(state, "raylib.draw_texture_flip", 0, 0, { vTex1, vKitty + ".x", vKitty + ".y", "3.0f", "false", "WHITE" });
    connectSlot(state, bDrawF1, 4, makeBlock(state, "cpp.val_not", 0, 0, { vKitty + ".facingRight" }));
    int bDrawF0 = makeBlock(state, "raylib.draw_texture_flip", 0, 0, { vTex0, vKitty + ".x", vKitty + ".y", "3.0f", "false", "WHITE" });
    connectSlot(state, bDrawF0, 4, makeBlock(state, "cpp.val_not", 0, 0, { vKitty + ".facingRight" }));
    connectInsideBranch(state, bIfAnim, 0, { bDrawF1 });
    connectInsideBranch(state, bIfAnim, brAnimElse, { bDrawF0 });

    // Perfectly Centered UI Cards via CuteDrawTextCentered!
    int bUiIf = makeBlock(state, "cpp.if", 0, 0);
    int brUiPlay = addExtraBranch(state, bUiIf, BranchKind::ElseIf, "true", false);
    int brUiOver = addExtraBranch(state, bUiIf, BranchKind::Else, "", false);

    connectSlot(state, bUiIf, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vState, "==", stMenu }));
    int bMenuCard = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "150", "112", "500", "158", "0.24f", "14", cCard });
    int bMenuTxt = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, menuTitle, "400", "142", "42", "1.5f", cTxtTitle });
    int bMenuSub = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, menuHint,  "400", "208", "24", "1.0f", cTxtLight });
    connectInsideBranch(state, bUiIf, 0, { bMenuCard, bMenuTxt, bMenuSub });

    connectBranchSlot(state, bUiIf, brUiPlay, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vState, "==", stPlay }));
    int bHudCard = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "14", "14", "184", "74", "0.28f", "12", cCard });
    int bScoreDraw = makeBlock(state, "raylib.draw_text_ex", 0, 0, { vFont, "Fish", "28", "23", "26", "1.0f", cTxtGold });
    connectSlot(state, bScoreDraw, 1, makeJoinedNumberText(state, hudScore, vScore, false));
    int bTimeDraw = makeBlock(state, "raylib.draw_text_ex", 0, 0, { vFont, "Time", "28", "54", "22", "1.0f", cTxtAqua });
    connectSlot(state, bTimeDraw, 1, makeJoinedNumberText(state, hudTime, vTimer, true));
    int bMoveDraw = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, hudMove, "400", "416", "20", "1.0f", cTxtLight });
    connectInsideBranch(state, bUiIf, brUiPlay, { bHudCard, bScoreDraw, bTimeDraw, bMoveDraw });

    int bOverCard = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "165", "105", "470", "186", "0.24f", "14", cCard });
    int bOverT = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, overTitle, "400", "130", "38", "1.0f", cTxtTitle });
    int bOverS = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, "Fish", "400", "186", "30", "1.0f", cTxtGold });
    connectSlot(state, bOverS, 1, makeJoinedNumberText(state, hudScore, vScore, false));
    int bOverH = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, overHint,  "400", "238", "22", "1.0f", cTxtLight });
    connectInsideBranch(state, bUiIf, brUiOver, { bOverCard, bOverT, bOverS, bOverH });

    int bDrawFps = makeBlock(state, "raylib.draw_fps", 0, 0, { "715", "16" });
    int bVScreen = makeBlock(state, "raylib.virtual_screen", 0, 0, { "800", "450" });
    int bDrawPart = makeBlock(state, "vfx.draw_particles", 0, 0);
     connectInsideSequence(state, bVScreen, {
         bClear, bCallDrawOcean, bKittyAura, bIfAnim, bDrawPart, bUiIf, bDrawFps
     });

    int bUpdPart = makeBlock(state, "vfx.update_particles", 0, 0, { vDt });
    connectInsideSequence(state, bWhile, { bDt, bCallOceanUpd, bUpdPart, bSwitch, bVScreen });

    int bUnTex0 = makeBlock(state, "raylib.unload_texture", 0, 0, { vTex0 });
    int bUnTex1 = makeBlock(state, "raylib.unload_texture", 0, 0, { vTex1 });
    int bUnFont = makeBlock(state, "raylib.unload_font", 0, 0, { vFont });
    int bClose = makeBlock(state, "raylib.close_window", 0, 0);

    connectSequence(state, {
         bLaunch, bInit, bFps, bFont, bTex0, bTex1,
         bBloom, bFlare, bColAdj, bTonemap, bVignette, bGrain,
         bPopBub, bPopFish, bWhile, bUnTex0, bUnTex1, bUnFont, bClose
     });

    bringStackToFront(state, eState);
    bringStackToFront(state, bLaunch);

    // =========================================================================
    // TAB 2: Whiskers / Хвостик (Swimming controls + flip + 2-frame paddling!)
    // =========================================================================
    state.activeTabId = 1;
    int fUpd = makeBlock(state, "cpp.func_void", 48.0f, 36.0f, { fUpdateKitty, "float " + vDt });
    int mReset = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "moving", "=", "false" });

    auto makeMoveBranch = [&](const char* k1, const char* k2, const char* field, const char* op, int setFacing) {
        int bIf = makeBlock(state, "cpp.if", 0, 0);
        int bOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
        connectSlot(state, bOr, 0, makeBlock(state, "raylib.val_key_down", 0, 0, { k1 }));
        connectSlot(state, bOr, 2, makeBlock(state, "raylib.val_key_down", 0, 0, { k2 }));
        connectSlot(state, bIf, 0, bOr);

        int bMove = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, field, op, "0" });
        connectSlot(state, bMove, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { vKitty + ".speed", "*", vDt }));
        std::vector<int> body = { bMove, makeBlock(state, "cpp.field_assign", 0, 0,{ vKitty, "moving", "=", "true" }) };
        if (setFacing != 0)
            body.push_back(makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "facingRight", "=", setFacing > 0 ? "true" : "false" }));
        connectInsideBranch(state, bIf, 0, body);
        return bIf;
        };

    int bMoveR = makeMoveBranch("KEY_D", "KEY_RIGHT", "x", "+=", 1);
    int bMoveL = makeMoveBranch("KEY_A", "KEY_LEFT", "x", "-=", -1);
    int bMoveU = makeMoveBranch("KEY_W", "KEY_UP", "y", "-=", 0);
    int bMoveD = makeMoveBranch("KEY_S", "KEY_DOWN", "y", "+=", 0);

    int bClampX = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "x", "=", "0" });
    connectSlot(state, bClampX, 3, makeBlock(state, "cpp.val_clamp", 0, 0, { vKitty + ".x", "48", "752" }));
    int bClampY = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "y", "=", "0" });
    connectSlot(state, bClampY, 3, makeBlock(state, "cpp.val_clamp", 0, 0, { vKitty + ".y", "52", "372" }));

    int bAnimIf = makeBlock(state, "cpp.if", 0, 0, { vKitty + ".moving" });
    int brAnimIdle = addExtraBranch(state, bAnimIf, BranchKind::Else, "", true);
    int bAnimAdd = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "anim", "+=", vDt });
    int bAnimFlip = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bAnimFlip, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vKitty + ".anim", ">=", "0.16f" }));
    int bFrameSub = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "frame", "=", "0" });
    connectSlot(state, bFrameSub, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "1", "-", vKitty + ".frame" }));
    connectInsideBranch(state, bAnimFlip, 0, {
        makeBlock(state, "cpp.field_assign", 0, 0,{ vKitty, "anim", "=", "0.0f" }),
        bFrameSub
        });
    connectInsideBranch(state, bAnimIf, 0, { bAnimAdd, bAnimFlip });
    connectInsideBranch(state, bAnimIf, brAnimIdle, { makeBlock(state, "cpp.field_assign", 0, 0,{ vKitty, "frame", "=", "0" }) });

    connectInsideSequence(state, fUpd, { mReset, bMoveR, bMoveL, bMoveU, bMoveD, bClampX, bClampY, bAnimIf });
    bringStackToFront(state, fUpd);

    // =========================================================================
    // TAB 3: Ocean & Fish / Океан и рыбки (Cleanly separated Spawn/Update/Draw!)
    // =========================================================================
    state.activeTabId = 2;

    // 1. SpawnBubble()
    int fnBub = makeBlock(state, "cpp.func_void", 40.0f, 30.0f, { fSpawnBubble, "" });
    int bNewB = makeBlock(state, "cpp.var_of_type", 0, 0, { sBubble, "b", "{}" });
    int bBx = makeBlock(state, "cpp.field_assign", 0, 0, { "b", "x", "=", "0" });
    connectSlot(state, bBx, 3, makeBlock(state, "raylib.val_random", 0, 0, { "20", "780" }));
    int bBy = makeBlock(state, "cpp.field_assign", 0, 0, { "b", "y", "=", "0" });
    connectSlot(state, bBy, 3, makeBlock(state, "raylib.val_random", 0, 0, { "20", "410" }));
    int bBr = makeBlock(state, "cpp.field_assign", 0, 0, { "b", "r", "=", "0" });
    connectSlot(state, bBr, 3, makeBlock(state, "raylib.val_random", 0, 0, { "3", "9" }));
    int bBspd = makeBlock(state, "cpp.field_assign", 0, 0, { "b", "speed", "=", "0" });
    connectSlot(state, bBspd, 3, makeBlock(state, "raylib.val_random", 0, 0, { "22", "58" }));
    connectInsideSequence(state, fnBub, { bNewB, bBx, bBy, bBr, bBspd, makeBlock(state, "cpp.list_add", 0, 0,{ vBubbles, "b" }) });

    // 2. SpawnFish()
    int fnFish = makeBlock(state, "cpp.func_void", 40.0f, 330.0f, { fSpawnFish, "" });
    int bNewF = makeBlock(state, "cpp.var_of_type", 0, 0, { sFish, "f", "{}" });
    int bFx = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "x", "=", "0" });
    connectSlot(state, bFx, 3, makeBlock(state, "raylib.val_random", 0, 0, { "60", "740" }));
    int bFy = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "y", "=", "0" });
    connectSlot(state, bFy, 3, makeBlock(state, "raylib.val_random", 0, 0, { "80", "350" }));
    int bFvx = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "vx", "=", "0" });
    connectSlot(state, bFvx, 3, makeBlock(state, "raylib.val_random", 0, 0, { "68", "128" }));
    int bFlipDir = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bFlipDir].branches[0].isInline = true;
    int bRandDir = makeBlock(state, "cpp.val_compare_eq", 0, 0, { "0", "==", "0" });
    connectSlot(state, bRandDir, 0, makeBlock(state, "raylib.val_random", 0, 0, { "0", "1" }));
    connectSlot(state, bFlipDir, 0, bRandDir);
    connectInsideBranch(state, bFlipDir, 0, { makeBlock(state, "cpp.field_assign", 0, 0,{ "f", "vx", "*=", "-1" }) });
    int bFph = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "phase", "=", "0" });
    connectSlot(state, bFph, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "6" }));
    int bFkind = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "kind", "=", "0" });
    connectSlot(state, bFkind, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "2" }));
    connectInsideSequence(state, fnFish, { bNewF, bFx, bFy, bFvx, bFlipDir, bFph, bFkind, makeBlock(state, "cpp.list_add", 0, 0,{ vFishes, "f" }) });

    // 3. UpdateOcean(float dt)
    int fnUpdO = makeBlock(state, "cpp.func_void", 40.0f, 740.0f, { fUpdateOcean, "float " + vDt });
    int bLoopBub = makeBlock(state, "cpp.list_foreach", 0, 0, { "b", vBubbles });
    int bBubRise = makeBlock(state, "cpp.field_assign", 0, 0, { "b", "y", "-=", "0" });
    connectSlot(state, bBubRise, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "b.speed", "*", vDt }));
    int bBubWrap = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bBubWrap, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "b.y", "<", "-10" }));
    int bBubResetX = makeBlock(state, "cpp.field_assign", 0, 0, { "b", "x", "=", "0" });
    connectSlot(state, bBubResetX, 3, makeBlock(state, "raylib.val_random", 0, 0, { "20", "780" }));
    connectInsideBranch(state, bBubWrap, 0, { makeBlock(state, "cpp.field_assign", 0, 0,{ "b", "y", "=", "415" }), bBubResetX });
    connectInsideSequence(state, bLoopBub, { bBubRise, bBubWrap });

    int bLoopFish = makeBlock(state, "cpp.list_foreach", 0, 0, { "f", vFishes });
    int bFMove = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "x", "+=", "0" });
    connectSlot(state, bFMove, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "f.vx", "*", vDt }));
    int bFPhase = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "phase", "+=", "0" });
    connectSlot(state, bFPhase, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "3.2f", "*", vDt }));
    int bFBob = makeBlock(state, "cpp.field_assign", 0, 0, { "f", "y", "+=", "0" });
    int bBobMul = makeBlock(state, "cpp.val_math_op", 0, 0, { "0", "*", vDt });
    connectSlot(state, bBobMul, 0, makeBlock(state, "cpp.val_math_op", 0, 0, { "18.0f", "*", "std::sin(f.phase)" }));
    connectSlot(state, bFBob, 3, bBobMul);
    int bFBounce = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bFBounce].branches[0].isInline = true;
    int bOrWall = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bOrWall, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "f.x", "<", "34" }));
    connectSlot(state, bOrWall, 2, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "f.x", ">", "766" }));
    connectSlot(state, bFBounce, 0, bOrWall);
    connectInsideBranch(state, bFBounce, 0, { makeBlock(state, "cpp.field_assign", 0, 0,{ "f", "vx", "*=", "-1" }) });
    connectInsideSequence(state, bLoopFish, { bFMove, bFPhase, bFBob, bFBounce });
    connectInsideSequence(state, fnUpdO, { bLoopBub, bLoopFish });

    connectSequence(state, { fnBub, fnFish, fnUpdO });

    // 4. DrawOcean() — right column of Tab 3 (sunbeams, sand, coral, seaweed, bubbles & adorable fish!)
    int fnDrawO = makeBlock(state, "cpp.func_void", 680.0f, 30.0f, { fDrawOcean, "" });
    int bGrad = makeBlock(state, "raylib.draw_rectangle_grad_v", 0, 0, { "0", "0", "800", "450", cWaterTop, cWaterBot });

    // Sunbeams (CCW winding!)
    int bRay1 = makeBlock(state, "raylib.draw_triangle", 0, 0, { "110", "0", "40", "450", "210", "450", cSunRay });
    connectSlot(state, bRay1, 6, makeBlock(state, "raylib.val_color_fade", 0, 0, { cSunRay, "0.09f" }));
    int bRay2 = makeBlock(state, "raylib.draw_triangle", 0, 0, { "330", "0", "260", "450", "455", "450", cSunRay });
    connectSlot(state, bRay2, 6, makeBlock(state, "raylib.val_color_fade", 0, 0, { cSunRay, "0.08f" }));
    int bRay3 = makeBlock(state, "raylib.draw_triangle", 0, 0, { "575", "0", "510", "450", "700", "450", cSunRay });
    connectSlot(state, bRay3, 6, makeBlock(state, "raylib.val_color_fade", 0, 0, { cSunRay, "0.07f" }));

    // Soft swaying kelp & cute coral on sandy seabed
    int bKelp1 = makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "95", "402", "95 + std::sin(GetTime() * 1.8) * 14", "312", "10.0f", cKelp });
    int bKelp2 = makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "122", "408", "122 + std::sin(GetTime() * 2.3 + 1) * 12", "336", "8.0f", cKelp });
    int bKelp3 = makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "688", "405", "688 + std::sin(GetTime() * 2.0 + 2) * 14", "306", "10.0f", cKelp });
    int bCoral1 = makeBlock(state, "raylib.draw_circle", 0, 0, { "645", "396", "18", cCoral });
    int bCoral2 = makeBlock(state, "raylib.draw_circle", 0, 0, { "666", "400", "13", cCoral });
    int bCoral3 = makeBlock(state, "raylib.draw_circle", 0, 0, { "162", "400", "14", cCoral });

    int bSandHill = makeBlock(state, "raylib.draw_ellipse", 0, 0, { "220", "415", "290", "38", cSandDark });
    int bSandHill2 = makeBlock(state, "raylib.draw_ellipse", 0, 0, { "600", "416", "280", "36", cSandDark });
    int bSandBase = makeBlock(state, "raylib.draw_rectangle", 0, 0, { "0", "396", "800", "54", cSand });

    // Bubbles
    int bDrawBub = makeBlock(state, "cpp.list_foreach", 0, 0, { "b", vBubbles });
    int bBubFill = makeBlock(state, "raylib.draw_circle", 0, 0, { "b.x", "b.y", "b.r", cBubble });
    connectSlot(state, bBubFill, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { cBubble, "0.22f" }));
    int bBubRim = makeBlock(state, "raylib.draw_circle_lines", 0, 0, { "b.x", "b.y", "b.r", cBubble });
    connectSlot(state, bBubRim, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { cBubble, "0.60f" }));
    connectInsideSequence(state, bDrawBub, { bBubFill, bBubRim });

    // Colorful swimming fishies (body oval + CCW tail triangle + cute eye!)
    int bDrawFish = makeBlock(state, "cpp.list_foreach", 0, 0, { "f", vFishes });
    int bFCol = makeBlock(state, "raylib.var_color", 0, 0, { "fc", cFishA });
    int bPickCol = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPickCol].branches[0].isInline = true;
    int brGold = addExtraBranch(state, bPickCol, BranchKind::ElseIf, "true", true);
    int brPink = addExtraBranch(state, bPickCol, BranchKind::Else, "", true);
    connectSlot(state, bPickCol, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "f.kind", "==", "0" }));
    connectBranchSlot(state, bPickCol, brGold, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "f.kind", "==", "1" }));
    connectInsideBranch(state, bPickCol, 0, { makeBlock(state, "cpp.compound_assign", 0, 0,{ "fc", "=", cFishA }) });
    connectInsideBranch(state, bPickCol, brGold, { makeBlock(state, "cpp.compound_assign", 0, 0,{ "fc", "=", cFishB }) });
    connectInsideBranch(state, bPickCol, brPink, { makeBlock(state, "cpp.compound_assign", 0, 0,{ "fc", "=", cFishC }) });

    int bDirIf = makeBlock(state, "cpp.if", 0, 0);
    int brLeft = addExtraBranch(state, bDirIf, BranchKind::Else, "", false);
    connectSlot(state, bDirIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "f.vx", ">=", "0" }));
    connectInsideBranch(state, bDirIf, 0, {
        makeBlock(state, "raylib.draw_triangle", 0, 0,{ "f.x - 13", "f.y", "f.x - 27", "f.y - 10", "f.x - 27", "f.y + 10", "fc" }),
        makeBlock(state, "raylib.draw_ellipse",  0, 0,{ "f.x", "f.y", "17", "10", "fc" }),
        makeBlock(state, "raylib.draw_circle",   0, 0,{ "f.x + 8", "f.y - 2", "2.6f", cFishEye })
        });
    connectInsideBranch(state, bDirIf, brLeft, {
        makeBlock(state, "raylib.draw_triangle", 0, 0,{ "f.x + 13", "f.y", "f.x + 27", "f.y + 10", "f.x + 27", "f.y - 10", "fc" }),
        makeBlock(state, "raylib.draw_ellipse",  0, 0,{ "f.x", "f.y", "17", "10", "fc" }),
        makeBlock(state, "raylib.draw_circle",   0, 0,{ "f.x - 8", "f.y - 2", "2.6f", cFishEye })
        });
    connectInsideSequence(state, bDrawFish, { bFCol, bPickCol, bDirIf });

    connectInsideSequence(state, fnDrawO, {
        bGrad, bRay1, bRay2, bRay3, bKelp1, bKelp2, bKelp3, bCoral1, bCoral2, bCoral3,
        bSandHill, bSandHill2, bSandBase, bDrawBub, bDrawFish
        });

    bringStackToFront(state, fnBub);
    bringStackToFront(state, fnDrawO);

    state.activeTabId = 0;
    state.camX = state.tabs[0].camX;
    state.camY = state.tabs[0].camY;
    state.zoom = state.tabs[0].zoom;
    layoutAllBlocks(state);
}

#pragma endregion