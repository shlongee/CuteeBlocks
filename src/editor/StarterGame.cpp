// StarterGame.cpp : Extracts embedded kitty sprites + font and spawns "Хвостик на рыбалке :3" (1920x1080 HDR VFX!)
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
    writeEmbeddedAssetIfNeeded(assetsDir / "font.ttf", kUiFontTtf, kUiFontTtfSize);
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
    Block& rep = state.blocks[reporterId];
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
    Block& rep = state.blocks[reporterId];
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
        br.cppFormat = "else if ({})";
        br.headerHeight = isInline ? BLOCK_HEIGHT : 34.0f;
        br.slots = { { val, val, -1, ValueType::Bool, NumericKind::None, "", true } };
    }
    else if (kind == BranchKind::Else)
    {
        br.codeFormat = "else";
        br.easyFormat = "otherwise";
        br.cppFormat = "else";
        br.headerHeight = isInline ? BLOCK_HEIGHT : 34.0f;
    }
    else if (kind == BranchKind::Case)
    {
        br.codeFormat = "case {}";
        br.easyFormat = "when {}";
        br.cppFormat = "case {}";
        br.blockOpen = ": {";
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

    std::string winTitle = trStarter(state, "window_title", "Whiskers Goes Fishing :3");
    std::string tabMainName = trStarter(state, "tab_main", "Main");
    std::string tabPlayerName = trStarter(state, "tab_player", "Whiskers");
    std::string tabWorldName = trStarter(state, "tab_world", "Ocean & Fish");
    std::string menuTitle = trStarter(state, "menu_title", "Whiskers Goes Fishing :3");
    std::string menuHint = trStarter(state, "menu_hint", "Press ENTER or SPACE!");
    std::string hudScore = trStarter(state, "hud_score", "Fish");
    std::string hudTime = trStarter(state, "time_label", "Time");
    std::string hudMove = trStarter(state, "hud_move", "WASD — swim  |  R — restart");
    std::string overTitle = trStarter(state, "gameover_title", "Time's Up!");
    std::string overHint = trStarter(state, "gameover_hint", "Press R to swim again!");

    std::string sState = trStarter(state, "struct_state", "GameState");
    std::string sBubble = trStarter(state, "struct_bubble", "Bubble");
    std::string sFish = trStarter(state, "struct_fish", "Fish");
    std::string sKitty = trStarter(state, "struct_player", "Whiskers");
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

    std::string cWaterTop = trStarter(state, "col_water_top", "waterTop");
    std::string cWaterBot = trStarter(state, "col_water_bot", "waterDeep");
    std::string cSunRay = trStarter(state, "col_sunray", "sunRay");
    std::string cSand = trStarter(state, "col_sand", "sandColor");
    std::string cSandDark = trStarter(state, "col_sand_dark", "sandShade");
    std::string cKelp = trStarter(state, "col_kelp", "kelpColor");
    std::string cCoral = trStarter(state, "col_coral", "coralColor");
    std::string cBubble = trStarter(state, "col_bubble", "bubbleColor");
    std::string cFishNemo = trStarter(state, "col_fish_nemo", "fishNemo");
    std::string cFishGold = trStarter(state, "col_fish_gold", "fishGold");
    std::string cFishDiscord = trStarter(state, "col_fish_discord", "fishBlurple");
    std::string cFishPink = trStarter(state, "col_fish_pink", "fishPink");
    std::string cFishEye = trStarter(state, "col_fish_eye", "fishEye");
    std::string cCard = trStarter(state, "col_card", "cardBg");
    std::string cTxtTitle = trStarter(state, "col_txt_title", "titleColor");
    std::string cTxtLight = trStarter(state, "col_txt_light", "textLight");
    std::string cTxtGold = trStarter(state, "col_txt_gold", "textGold");
    std::string cTxtAqua = trStarter(state, "col_txt_aqua", "textAqua");

    // Localized field & local names matching user's Russian edit!
    bool isRu = (state.languageId == "ru");
    std::string fRad = isRu ? "радиус" : "radius";
    std::string fSpd = isRu ? "скорость" : "speed";
    std::string fVx = isRu ? "скорость_x" : "vx";
    std::string fPhase = isRu ? "фаза" : "phase";
    std::string fKind = isRu ? "вид" : "kind";
    std::string fAnim = isRu ? "анимация" : "anim";
    std::string fFrame = isRu ? "кадр" : "frame";
    std::string fMoving = isRu ? "движется" : "moving";
    std::string fFacing = isRu ? "повёрнутПраво" : "facingRight";
    std::string vBubItem = isRu ? "пузырёк" : "b";
    std::string vFishItem = isRu ? "рыбка" : "f";
    std::string vFishCol = isRu ? "цвет_рыбки" : "fc";

    std::string stMenu = sState + "::STATE_MENU";
    std::string stPlay = sState + "::STATE_PLAY";
    std::string stOver = sState + "::STATE_OVER";

    state.tabs = {
        { 0, tabMainName,   0.0f, 0.0f, 0.80f },
        { 1, tabPlayerName, 0.0f, 0.0f, 0.90f },
        { 2, tabWorldName,  0.0f, 0.0f, 0.80f }
    };
    state.nextTabId = 3;

    // =========================================================================
    // TAB 1: Main / Главная
    // =========================================================================
    state.activeTabId = 0;
    float xMain = 40.0f, yMain = 30.0f;
    float xTop = 860.0f;

    int eState = makeBlock(state, "cpp.enum", xTop, 30.0f, { sState });
    connectInsideSequence(state, eState, {
        makeBlock(state, "cpp.enum_value", xTop, 0,{ "STATE_MENU" }),
        makeBlock(state, "cpp.enum_value", xTop, 0,{ "STATE_PLAY" }),
        makeBlock(state, "cpp.enum_value", xTop, 0,{ "STATE_OVER" })
        });

    int stBubble = makeBlock(state, "cpp.struct", xTop, 0, { sBubble });
    connectInsideSequence(state, stBubble, {
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "x",   "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "y",   "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", fRad,  "12" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", fSpd,  "96" })
        });

    int stFish = makeBlock(state, "cpp.struct", xTop, 0, { sFish });
    connectInsideSequence(state, stFish, {
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "x",    "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "y",    "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", fVx,    "216" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", fPhase, "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "int",   fKind,  "0" })
        });

    int stKitty = makeBlock(state, "cpp.struct", xTop, 0, { sKitty });
    connectInsideSequence(state, stKitty, {
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "x",     "960" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", "y",     "540" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", fSpd,    "636" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "float", fAnim,   "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "int",   fFrame,  "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "bool",  fMoving, "false" }),
        makeBlock(state, "cpp.struct_field", xTop, 0,{ "bool",  fFacing, "true" })
        });

    std::vector<int> topStack = {
        eState, stBubble, stFish, stKitty,
        makeBlock(state, "raylib.global_color", xTop, 0,{ cWaterTop,    "Color{ 64, 178, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cWaterBot,    "Color{ 8, 26, 98, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cSunRay,      "WHITE" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cSand,        "Color{ 238, 206, 148, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cSandDark,    "Color{ 212, 176, 118, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cKelp,        "Color{ 44, 178, 128, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cCoral,       "Color{ 255, 130, 152, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cBubble,      "WHITE" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishNemo,    "Color{ 255, 158, 62, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishGold,    "Color{ 255, 232, 82, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishDiscord, "Color{ 88, 148, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishPink,    "Color{ 255, 132, 206, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cFishEye,     "Color{ 18, 26, 48, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cCard,        "Color{ 8, 34, 72, 195 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtTitle,    "Color{ 255, 234, 145, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtLight,    "Color{ 232, 248, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtGold,     "Color{ 255, 224, 118, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0,{ cTxtAqua,     "Color{ 140, 245, 240, 255 }" }),
        makeBlock(state, "cpp.global_var",        xTop, 0,{ "int", vState, stMenu }),
        makeBlock(state, "cpp.global_struct_var", xTop, 0,{ sKitty, vKitty, "{}" }),
        makeBlock(state, "cpp.global_list",       xTop, 0,{ sBubble, vBubbles }),
        makeBlock(state, "cpp.global_list",       xTop, 0,{ sFish, vFishes }),
        makeBlock(state, "cpp.global_var",        xTop, 0,{ "int", vScore, "0" }),
        makeBlock(state, "cpp.global_var",        xTop, 0,{ "float", vTimer, "30.0f" })
    };
    connectSequence(state, topStack);

    // Main On launch stack
    int bLaunch = makeBlock(state, "cpp.on_launch", xMain, yMain);
    int bInit = makeBlock(state, "raylib.init_window", 0, 0, { "1280", "720", winTitle });
    int bFps = makeBlock(state, "raylib.set_target_fps", 0, 0, { "60" });
    int bFont = makeBlock(state, "raylib.load_font_unicode", 0, 0, { vFont, "assets/font.ttf", "110" });
    int bTex0 = makeBlock(state, "raylib.load_texture", 0, 0, { vTex0, "assets/kitty_0.png" });
    int bTex1 = makeBlock(state, "raylib.load_texture", 0, 0, { vTex1, "assets/kitty_1.png" });

    // Balanced HDR VFX (artifact-free Dual-Kawase Bloom + Selective GlowLayer so white UI text stays razor sharp!)
    int bBloom = makeBlock(state, "vfx.bloom", 0, 0, { "0.80f", "0.55f", "0.72f" });
    int bSelGlow = makeBlock(state, "vfx.selective_glow", 0, 0, { "true", "1.35f" });
    int bColAdj = makeBlock(state, "vfx.color_adjust", 0, 0, { "0.0f", "1.05f", "1.12f", "0.0f" });
    int bSmh = makeBlock(state, "vfx.smh", 0, 0, { "Color{ 185, 215, 255, 255 }", "WHITE", "Color{ 255, 246, 214, 255 }", "0.22f" });
    int bTonemap = makeBlock(state, "vfx.tonemap", 0, 0, { "0" }); // Exact crisp 2D colors! (Try 1 = ACES Filmic)
    int bFlare = makeBlock(state, "vfx.lens_flare", 0, 0, { "0.18f", "3" });
    int bVignette = makeBlock(state, "vfx.vignette", 0, 0, { "0.28f", "0.75f", cWaterBot });
    int bGrain = makeBlock(state, "vfx.film_grain", 0, 0, { "0.10f" });
    int bPMotion = makeBlock(state, "vfx.part_motion", 0, 0, { "-90.0f", "360.0f", "140.0f", "460.0f", "160.0f", "0.93f" });
    int bPStyle = makeBlock(state, "vfx.part_style", 0, 0, { "20.0f", "2.0f", cTxtGold, "Color{ 255, 118, 196, 0 }", "3", "BLEND_ADDITIVE" });

    int bPopBub = makeBlock(state, "cpp.repeat", 0, 0, { "20" });
    connectInsideSequence(state, bPopBub, { makeBlock(state, "cpp.call_func", 0, 0,{ fSpawnBubble, "" }) });

    int bPopFish = makeBlock(state, "cpp.repeat", 0, 0, { "7" });
    connectInsideSequence(state, bPopFish, { makeBlock(state, "cpp.call_func", 0, 0,{ fSpawnFish, "" }) });

    int bWhile = makeBlock(state, "raylib.while_open", 0, 0);

    int bDt = makeBlock(state, "cpp.var_typed", 0, 0, { "float", vDt, "0" });
    connectSlot(state, bDt, 2, makeBlock(state, "raylib.val_frame_time", 0, 0));

    int bCallOceanUpd = makeBlock(state, "cpp.call_func", 0, 0, { fUpdateOcean, vDt });
    int bUpdPart = makeBlock(state, "vfx.update_particles", 0, 0, { vDt });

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

    int bMenuStart = makeBlock(state, "cpp.if", 0, 0);
    int bMenuOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bMenuOr, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_ENTER" }));
    connectSlot(state, bMenuOr, 2, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_SPACE" }));
    connectSlot(state, bMenuStart, 0, bMenuOr);
    connectInsideBranch(state, bMenuStart, 0, makeResetSequence());
    connectInsideBranch(state, bSwitch, 0, { bMenuStart });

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
    int bCol = makeBlock(state, "raylib.val_col_circles", 0, 0, { "{0, 0}", "100", "{0, 0}", "50" });
    connectSlot(state, bCol, 0, makeBlock(state, "raylib.val_vec2", 0, 0, { vKitty + ".x", vKitty + ".y" }));
    connectSlot(state, bCol, 2, makeBlock(state, "raylib.val_vec2", 0, 0, { vFishes + "[i].x", vFishes + "[i].y" }));
    connectSlot(state, bIfCatch, 0, bCol);
    connectInsideBranch(state, bIfCatch, 0, {
        makeBlock(state, "vfx.emit_particles", 0, 0,{ vFishes + "[i].x", vFishes + "[i].y", "24", "0.65f" }),
        makeBlock(state, "vfx.screen_shake", 0, 0,{ "10.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0,{ vScore, "+=", "1" }),
        makeBlock(state, "cpp.list_remove_at", 0, 0,{ vFishes, vFishes, "i" }),
        makeBlock(state, "cpp.call_func", 0, 0,{ fSpawnFish, "" })
        });
    connectInsideSequence(state, bRevFish, { bIfCatch });
    connectInsideBranch(state, bSwitch, brPlay, { bCallKitty, bDecTime, bIfRestart, bIfTimeUp, bRevFish });

    int bOverRestart = makeBlock(state, "cpp.if", 0, 0);
    int bOverOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bOverOr, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_R" }));
    connectSlot(state, bOverOr, 2, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_ENTER" }));
    connectSlot(state, bOverRestart, 0, bOverOr);
    connectInsideBranch(state, bOverRestart, 0, makeResetSequence());
    connectInsideBranch(state, bSwitch, brOver, { bOverRestart });

    // Clean 1920x1080 VirtualScreen (NO stray BeginDrawing outside it!)
    int bVScreen = makeBlock(state, "raylib.virtual_screen", 0, 0, { "1920", "1080" });
    int bClear = makeBlock(state, "raylib.clear_background", 0, 0, { cWaterBot });
    int bCallDrawOcean = makeBlock(state, "cpp.call_func", 0, 0, { fDrawOcean, "" });

    int bIfAnim = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bIfAnim].branches[0].isInline = true;
    int brAnimElse = addExtraBranch(state, bIfAnim, BranchKind::Else, "", true);
    connectSlot(state, bIfAnim, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vKitty + "." + fFrame, "==", "1" }));
    int bDrawF1 = makeBlock(state, "raylib.draw_texture_flip", 0, 0, { vTex1, vKitty + ".x", vKitty + ".y", "7.0f", "false", "WHITE" });
    connectSlot(state, bDrawF1, 4, makeBlock(state, "cpp.val_not", 0, 0, { vKitty + "." + fFacing }));
    int bDrawF0 = makeBlock(state, "raylib.draw_texture_flip", 0, 0, { vTex0, vKitty + ".x", vKitty + ".y", "7.0f", "false", "WHITE" });
    connectSlot(state, bDrawF0, 4, makeBlock(state, "cpp.val_not", 0, 0, { vKitty + "." + fFacing }));
    connectInsideBranch(state, bIfAnim, 0, { bDrawF1 });
    connectInsideBranch(state, bIfAnim, brAnimElse, { bDrawF0 });

    // Put particles inside selective GlowLayer so ONLY sparkles emit colored neon bloom!
    int bGlowPart = makeBlock(state, "vfx.glow_layer", 0, 0, { "1.0f" });
    connectInsideSequence(state, bGlowPart, { makeBlock(state, "vfx.draw_particles", 0, 0) });

    // Centered crisp 1920x1080 UI cards
    int bUiIf = makeBlock(state, "cpp.if", 0, 0);
    int brUiPlay = addExtraBranch(state, bUiIf, BranchKind::ElseIf, "true", false);
    int brUiOver = addExtraBranch(state, bUiIf, BranchKind::Else, "", false);

    connectSlot(state, bUiIf, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vState, "==", stMenu }));
    int bMenuCard = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "360", "270", "1200", "380", "0.25f", "24", cCard });
    int bMenuTxt = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, menuTitle, "960", "340", "100", "3.6f", cTxtTitle });
    int bMenuSub = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, menuHint,  "960", "500", "60",  "2.4f", cTxtLight });
    connectInsideBranch(state, bUiIf, 0, { bMenuCard, bMenuTxt, bMenuSub });

    connectBranchSlot(state, bUiIf, brUiPlay, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vState, "==", stPlay }));
    int bHudCard = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "34", "34", "350", "180", "0.25f", "24", cCard });
    int bScoreDraw = makeBlock(state, "raylib.draw_text_ex", 0, 0, { vFont, "Fish", "67", "55", "62", "2.4f", cTxtGold });
    connectSlot(state, bScoreDraw, 1, makeJoinedNumberText(state, hudScore, vScore, false));
    int bTimeDraw = makeBlock(state, "raylib.draw_text_ex", 0, 0, { vFont, "Time", "67", "130", "53", "2.4f", cTxtAqua });
    connectSlot(state, bTimeDraw, 1, makeJoinedNumberText(state, hudTime, vTimer, true));
    int bMoveDraw = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, hudMove, "960", "1000", "48", "2.4f", cTxtLight });
    connectInsideBranch(state, bUiIf, brUiPlay, { bHudCard, bScoreDraw, bTimeDraw, bMoveDraw });

    int bOverCard = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "400", "250", "1130", "450", "0.25f", "24", cCard });
    int bOverT = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, overTitle, "960", "310", "90", "2.4f", cTxtTitle });
    int bOverS = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, "Fish", "960", "450", "72", "2.4f", cTxtGold });
    connectSlot(state, bOverS, 1, makeJoinedNumberText(state, hudScore, vScore, false));
    int bOverH = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, overHint,  "960", "570", "53", "2.4f", cTxtLight });
    connectInsideBranch(state, bUiIf, brUiOver, { bOverCard, bOverT, bOverS, bOverH });

    int bDrawFps = makeBlock(state, "raylib.draw_fps", 0, 0, { "1820", "20" });
    connectInsideSequence(state, bVScreen, { bClear, bCallDrawOcean, bIfAnim, bGlowPart, bUiIf, bDrawFps });
    connectInsideSequence(state, bWhile, { bDt, bCallOceanUpd, bUpdPart, bSwitch, bVScreen });

    int bUnTex0 = makeBlock(state, "raylib.unload_texture", 0, 0, { vTex0 });
    int bUnTex1 = makeBlock(state, "raylib.unload_texture", 0, 0, { vTex1 });
    int bUnFont = makeBlock(state, "raylib.unload_font", 0, 0, { vFont });
    int bClose = makeBlock(state, "raylib.close_window", 0, 0);

    connectSequence(state, {
        bLaunch, bInit, bFps, bFont, bTex0, bTex1,
        bBloom, bSelGlow, bColAdj, bSmh, bTonemap, bFlare, bVignette, bGrain, bPMotion, bPStyle,
        bPopBub, bPopFish, bWhile, bUnTex0, bUnTex1, bUnFont, bClose
        });

    bringStackToFront(state, eState);
    bringStackToFront(state, bLaunch);

    // =========================================================================
    // TAB 2: Whiskers / Хвостик
    // =========================================================================
    state.activeTabId = 1;
    int fUpd = makeBlock(state, "cpp.func_void", 48.0f, 36.0f, { fUpdateKitty, "float " + vDt });
    int mReset = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fMoving, "=", "false" });

    auto makeMoveBranch = [&](const char* k1, const char* k2, const char* field, const char* op, int setFacing) {
        int bIf = makeBlock(state, "cpp.if", 0, 0);
        int bOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
        connectSlot(state, bOr, 0, makeBlock(state, "raylib.val_key_down", 0, 0, { k1 }));
        connectSlot(state, bOr, 2, makeBlock(state, "raylib.val_key_down", 0, 0, { k2 }));
        connectSlot(state, bIf, 0, bOr);

        int bMove = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, field, op, "0" });
        connectSlot(state, bMove, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { vKitty + "." + fSpd, "*", vDt }));
        std::vector<int> body = { bMove, makeBlock(state, "cpp.field_assign", 0, 0,{ vKitty, fMoving, "=", "true" }) };
        if (setFacing != 0)
            body.push_back(makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fFacing, "=", setFacing > 0 ? "true" : "false" }));
        connectInsideBranch(state, bIf, 0, body);
        return bIf;
        };

    int bMoveR = makeMoveBranch("KEY_D", "KEY_RIGHT", "x", "+=", 1);
    int bMoveL = makeMoveBranch("KEY_A", "KEY_LEFT", "x", "-=", -1);
    int bMoveU = makeMoveBranch("KEY_W", "KEY_UP", "y", "-=", 0);
    int bMoveD = makeMoveBranch("KEY_S", "KEY_DOWN", "y", "+=", 0);

    // Gentle underwater sinking drift!
    int bSink = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "y", "+=", "0" });
    connectSlot(state, bSink, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "100.0f", "*", vDt }));

    int bClampX = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "x", "=", "0" });
    connectSlot(state, bClampX, 3, makeBlock(state, "cpp.val_clamp", 0, 0, { vKitty + ".x", "115", "1805" }));
    int bClampY = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "y", "=", "0" });
    connectSlot(state, bClampY, 3, makeBlock(state, "cpp.val_clamp", 0, 0, { vKitty + ".y", "0", "900" }));

    int bAnimIf = makeBlock(state, "cpp.if", 0, 0, { vKitty + "." + fMoving });
    int brAnimIdle = addExtraBranch(state, bAnimIf, BranchKind::Else, "", true);
    int bAnimAdd = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fAnim, "+=", vDt });
    int bAnimFlip = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bAnimFlip, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vKitty + "." + fAnim, ">=", "0.20f" }));
    int bFrameSub = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fFrame, "=", "0" });
    connectSlot(state, bFrameSub, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "1", "-", vKitty + "." + fFrame }));
    connectInsideBranch(state, bAnimFlip, 0, {
        makeBlock(state, "cpp.field_assign", 0, 0,{ vKitty, fAnim, "=", "0.0f" }),
        bFrameSub
        });
    connectInsideBranch(state, bAnimIf, 0, { bAnimAdd, bAnimFlip });
    connectInsideBranch(state, bAnimIf, brAnimIdle, { makeBlock(state, "cpp.field_assign", 0, 0,{ vKitty, fFrame, "=", "0" }) });

    connectInsideSequence(state, fUpd, { mReset, bMoveR, bMoveL, bMoveU, bMoveD, bSink, bClampX, bClampY, bAnimIf });
    bringStackToFront(state, fUpd);

    // =========================================================================
    // TAB 3: Ocean & Fish / Океан и рыбки (1920x1080)
    // =========================================================================
    state.activeTabId = 2;

    int fnBub = makeBlock(state, "cpp.func_void", 40.0f, 30.0f, { fSpawnBubble, "" });
    int bNewB = makeBlock(state, "cpp.var_of_type", 0, 0, { sBubble, vBubItem, "{}" });
    int bBx = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "x", "=", "0" });
    connectSlot(state, bBx, 3, makeBlock(state, "raylib.val_random", 0, 0, { "48", "1872" }));
    int bBy = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "y", "=", "0" });
    connectSlot(state, bBy, 3, makeBlock(state, "raylib.val_random", 0, 0, { "48", "984" }));
    int bBr = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, fRad, "=", "0" });
    connectSlot(state, bBr, 3, makeBlock(state, "raylib.val_random", 0, 0, { "7", "22" }));
    int bBspd = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, fSpd, "=", "0" });
    connectSlot(state, bBspd, 3, makeBlock(state, "raylib.val_random", 0, 0, { "53", "139" }));
    connectInsideSequence(state, fnBub, { bNewB, bBx, bBy, bBr, bBspd, makeBlock(state, "cpp.list_add", 0, 0,{ vBubbles, vBubItem }) });

    int fnFish = makeBlock(state, "cpp.func_void", 40.0f, 360.0f, { fSpawnFish, "" });
    int bNewF = makeBlock(state, "cpp.var_of_type", 0, 0, { sFish, vFishItem, "{}" });
    int bFx = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, "x", "=", "0" });
    int bEdgeSub = makeBlock(state, "cpp.val_math_op", 0, 0, { "0", "-", "48" });
    int bEdgeMul = makeBlock(state, "cpp.val_math_op", 0, 0, { "2016", "*", "0" });
    connectSlot(state, bEdgeMul, 2, makeBlock(state, "raylib.val_random", 0, 0, { "0", "1" }));
    connectSlot(state, bEdgeSub, 0, bEdgeMul);
    connectSlot(state, bFx, 3, bEdgeSub);
    int bFy = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, "y", "=", "0" });
    connectSlot(state, bFy, 3, makeBlock(state, "raylib.val_random", 0, 0, { "60", "840" }));
    int bFvx = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fVx, "=", "0" });
    connectSlot(state, bFvx, 3, makeBlock(state, "raylib.val_random", 0, 0, { "163", "307" }));
    int bFlipDir = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bFlipDir].branches[0].isInline = true;
    int bRandDir = makeBlock(state, "cpp.val_compare_eq", 0, 0, { "0", "==", "0" });
    connectSlot(state, bRandDir, 0, makeBlock(state, "raylib.val_random", 0, 0, { "0", "1" }));
    connectSlot(state, bFlipDir, 0, bRandDir);
    connectInsideBranch(state, bFlipDir, 0, { makeBlock(state, "cpp.field_assign", 0, 0,{ vFishItem, fVx, "*=", "-1" }) });
    int bFph = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fPhase, "=", "0" });
    connectSlot(state, bFph, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "6" }));
    int bFkind = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fKind, "=", "0" });
    connectSlot(state, bFkind, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "3" }));
    connectInsideSequence(state, fnFish, { bNewF, bFx, bFy, bFvx, bFlipDir, bFph, bFkind, makeBlock(state, "cpp.list_add", 0, 0,{ vFishes, vFishItem }) });

    int fnUpdO = makeBlock(state, "cpp.func_void", 40.0f, 790.0f, { fUpdateOcean, "float " + vDt });
    int bLoopBub = makeBlock(state, "cpp.list_foreach", 0, 0, { vBubItem, vBubbles });
    int bBubRise = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "y", "-=", "0" });
    connectSlot(state, bBubRise, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { vBubItem + "." + fSpd, "*", vDt }));
    int bBubWrap = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bBubWrap, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vBubItem + ".y", "<", "-24" }));
    int bBubResetX = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "x", "=", "0" });
    connectSlot(state, bBubResetX, 3, makeBlock(state, "raylib.val_random", 0, 0, { "48", "1872" }));
    connectInsideBranch(state, bBubWrap, 0, { makeBlock(state, "cpp.field_assign", 0, 0,{ vBubItem, "y", "=", "996" }), bBubResetX });
    connectInsideSequence(state, bLoopBub, { bBubRise, bBubWrap });

    int bLoopFish = makeBlock(state, "cpp.list_foreach", 0, 0, { vFishItem, vFishes });
    int bFMove = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, "x", "+=", "0" });
    connectSlot(state, bFMove, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { vFishItem + "." + fVx, "*", vDt }));
    int bFPhase = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fPhase, "+=", "0" });
    connectSlot(state, bFPhase, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "3.2f", "*", vDt }));
    int bFBob = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, "y", "+=", "0" });
    int bBobMul = makeBlock(state, "cpp.val_math_op", 0, 0, { "0", "*", vDt });
    connectSlot(state, bBobMul, 0, makeBlock(state, "cpp.val_math_op", 0, 0, { "43.2f", "*", "std::sin(" + vFishItem + "." + fPhase + ")" }));
    connectSlot(state, bFBob, 3, bBobMul);
    int bFBounce = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bFBounce].branches[0].isInline = true;
    int brBncR = addExtraBranch(state, bFBounce, BranchKind::ElseIf, "true", true);
    connectSlot(state, bFBounce, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vFishItem + ".x", "<", "-72" }));
    connectBranchSlot(state, bFBounce, brBncR, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vFishItem + ".x", ">", "1992" }));
    connectInsideBranch(state, bFBounce, 0, { makeBlock(state, "cpp.field_assign", 0, 0,{ vFishItem, fVx, "*=", "-1" }) });
    connectInsideBranch(state, bFBounce, brBncR, { makeBlock(state, "cpp.field_assign", 0, 0,{ vFishItem, fVx, "*=", "-1" }) });
    connectInsideSequence(state, bLoopFish, { bFMove, bFPhase, bFBob, bFBounce });
    connectInsideSequence(state, fnUpdO, { bLoopBub, bLoopFish });
    connectSequence(state, { fnBub, fnFish, fnUpdO });

    // DrawOcean()
    int fnDrawO = makeBlock(state, "cpp.func_void", 740.0f, 30.0f, { fDrawOcean, "" });
    int bGrad = makeBlock(state, "raylib.draw_rectangle_grad_v", 0, 0, { "0", "0", "1920", "1080", cWaterTop, cWaterBot });

    int bSunBlend = makeBlock(state, "vfx.blend_mode", 0, 0, { "BLEND_ADDITIVE" });
    int bRay1 = makeBlock(state, "raylib.draw_triangle", 0, 0, { "300", "0", "100", "1080", "600", "1080", cSunRay });
    connectSlot(state, bRay1, 6, makeBlock(state, "raylib.val_color_fade", 0, 0, { cSunRay, "0.10f" }));
    int bRay2 = makeBlock(state, "raylib.draw_triangle", 0, 0, { "900", "0", "600", "1080", "1200", "1080", cSunRay });
    connectSlot(state, bRay2, 6, makeBlock(state, "raylib.val_color_fade", 0, 0, { cSunRay, "0.10f" }));
    int bRay3 = makeBlock(state, "raylib.draw_triangle", 0, 0, { "1500", "0", "1200", "1080", "1800", "1080", cSunRay });
    connectSlot(state, bRay3, 6, makeBlock(state, "raylib.val_color_fade", 0, 0, { cSunRay, "0.10f" }));
    connectInsideSequence(state, bSunBlend, { bRay1, bRay2, bRay3 });

    int bKelp1 = makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "228", "960", "228 + std::sin(GetTime() * 2) * 34", "750", "24.0f", cKelp });
    int bKelp2 = makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "300", "980", "300 + std::sin(GetTime() * 2 + 1) * 30", "800", "20.0f", cKelp });
    int bKelp3 = makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "1600", "980", "1600 + std::sin(GetTime() * 2 + 2) * 34", "750", "24.0f", cKelp });
    int bCoral1 = makeBlock(state, "raylib.draw_circle", 0, 0, { "1550", "950", "45", cCoral });
    int bCoral2 = makeBlock(state, "raylib.draw_circle", 0, 0, { "1600", "940", "32", cCoral });
    int bCoral3 = makeBlock(state, "raylib.draw_circle", 0, 0, { "400", "930", "34", cCoral });
    int bSandH1 = makeBlock(state, "raylib.draw_ellipse", 0, 0, { "530", "1000", "700", "92", cSandDark });
    int bSandH2 = makeBlock(state, "raylib.draw_ellipse", 0, 0, { "1440", "1000", "670", "86", cSandDark });
    int bSandB = makeBlock(state, "raylib.draw_rectangle", 0, 0, { "0", "950", "1920", "130", cSand });

    int bDrawBub = makeBlock(state, "cpp.list_foreach", 0, 0, { vBubItem, vBubbles });
    int bBubFill = makeBlock(state, "raylib.draw_circle", 0, 0, { vBubItem + ".x", vBubItem + ".y", vBubItem + "." + fRad, cBubble });
    connectSlot(state, bBubFill, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { cBubble, "0.12f" }));
    int bBubRim = makeBlock(state, "raylib.draw_circle_lines", 0, 0, { vBubItem + ".x", vBubItem + ".y", vBubItem + "." + fRad, cBubble });
    connectSlot(state, bBubRim, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { cBubble, "0.52f" }));
    connectInsideSequence(state, bDrawBub, { bBubFill, bBubRim });

    int bDrawFish = makeBlock(state, "cpp.list_foreach", 0, 0, { vFishItem, vFishes });
    int bFCol = makeBlock(state, "raylib.var_color", 0, 0, { vFishCol, "WHITE" });
    int bPickCol = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPickCol].branches[0].isInline = true;
    int brGold = addExtraBranch(state, bPickCol, BranchKind::ElseIf, "true", true);
    int brDiscord = addExtraBranch(state, bPickCol, BranchKind::ElseIf, "true", true);
    int brPink = addExtraBranch(state, bPickCol, BranchKind::Else, "", true);
    connectSlot(state, bPickCol, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vFishItem + "." + fKind, "==", "0" }));
    connectBranchSlot(state, bPickCol, brGold, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vFishItem + "." + fKind, "==", "1" }));
    connectBranchSlot(state, bPickCol, brDiscord, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vFishItem + "." + fKind, "==", "2" }));
    connectInsideBranch(state, bPickCol, 0, { makeBlock(state, "cpp.compound_assign", 0, 0,{ vFishCol, "=", cFishNemo }) });
    connectInsideBranch(state, bPickCol, brGold, { makeBlock(state, "cpp.compound_assign", 0, 0,{ vFishCol, "=", cFishGold }) });
    connectInsideBranch(state, bPickCol, brDiscord, { makeBlock(state, "cpp.compound_assign", 0, 0,{ vFishCol, "=", cFishDiscord }) });
    connectInsideBranch(state, bPickCol, brPink, { makeBlock(state, "cpp.compound_assign", 0, 0,{ vFishCol, "=", cFishPink }) });

    int bDirIf = makeBlock(state, "cpp.if", 0, 0);
    int brLeft = addExtraBranch(state, bDirIf, BranchKind::Else, "", false);
    connectSlot(state, bDirIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vFishItem + "." + fVx, ">=", "0" }));
    connectInsideBranch(state, bDirIf, 0, {
        makeBlock(state, "raylib.draw_triangle",  0, 0,{ vFishItem + ".x - 32", vFishItem + ".y", vFishItem + ".x - 65", vFishItem + ".y - 24", vFishItem + ".x - 65", vFishItem + ".y + 24", vFishCol }),
        makeBlock(state, "raylib.draw_ellipse",   0, 0,{ vFishItem + ".x", vFishItem + ".y", "40", "24", vFishCol }),
        makeBlock(state, "raylib.draw_rectangle", 0, 0,{ vFishItem + ".x + 15", vFishItem + ".y - 5", "10", "10", cFishEye })
        });
    connectInsideBranch(state, bDirIf, brLeft, {
        makeBlock(state, "raylib.draw_triangle",  0, 0,{ vFishItem + ".x + 32", vFishItem + ".y", vFishItem + ".x + 65", vFishItem + ".y + 24", vFishItem + ".x + 65", vFishItem + ".y - 24", vFishCol }),
        makeBlock(state, "raylib.draw_ellipse",   0, 0,{ vFishItem + ".x", vFishItem + ".y", "40", "24", vFishCol }),
        makeBlock(state, "raylib.draw_rectangle", 0, 0,{ vFishItem + ".x - 25", vFishItem + ".y - 5", "10", "10", cFishEye })
        });
    connectInsideSequence(state, bDrawFish, { bFCol, bPickCol, bDirIf });

    connectInsideSequence(state, fnDrawO, {
        bGrad, bSunBlend, bKelp1, bKelp2, bKelp3, bCoral1, bCoral2, bCoral3,
        bSandH1, bSandH2, bSandB, bDrawBub, bDrawFish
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

#pragma region Noodle Jump Example Builder (Faithful Unity Neon Clone!)

void spawnNoodleJumpBlocks(EditorState& state)
{
    ensureStarterAssetsExtracted();

    state.tabs = {
        { 0, "Main",      0.0f, 0.0f, 0.80f },
        { 1, "Frog",      0.0f, 0.0f, 0.88f },
        { 2, "Platforms", 0.0f, 0.0f, 0.86f }
    };
    state.nextTabId = 3;

    // =========================================================================
    // TAB 1: Main (Types, Exact Unity Colors, Globals, URP VFX & Game Loop)
    // =========================================================================
    state.activeTabId = 0;
    float xMain = 40.0f, yMain = 30.0f, xTop = 820.0f;

    int ePlat = makeBlock(state, "cpp.enum", xTop, 30.0f, { "PlatType" });
    connectInsideSequence(state, ePlat, {
        makeBlock(state, "cpp.enum_value", xTop, 0, { "PLAT_DEFAULT" }),
        makeBlock(state, "cpp.enum_value", xTop, 0, { "PLAT_BOUNCY" }),
        makeBlock(state, "cpp.enum_value", xTop, 0, { "PLAT_MOVING" })
    });

    int stPlat = makeBlock(state, "cpp.struct", xTop, 0, { "Platform" });
    connectInsideSequence(state, stPlat, {
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "x", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "y", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "baseX", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "baseY", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "w", "150" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "vy", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "phase", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "int",   "type", "0" })
    });

    std::vector<int> topStack = {
        ePlat, stPlat,
        // Exact Unity scene colors!
        makeBlock(state, "raylib.global_color", xTop, 0, { "bgColor",      "Color{ 27, 39, 87, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { "colDefault",   "Color{ 0, 176, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { "colBouncy",    "Color{ 0, 255, 79, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { "colMoving",    "Color{ 0, 128, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { "colFrog",      "Color{ 112, 255, 132, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { "colFrogDark",  "Color{ 22, 92, 48, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { "colScore",     "Color{ 0, 255, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { "colBloomTint", "Color{ 0, 176, 255, 255 }" }),
        // Game state (100 px = 1 Unity unit!)
        makeBlock(state, "cpp.global_list", xTop, 0, { "Platform", "platforms" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "frogX", "0.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "frogY", "80.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "frogPrevY", "80.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "frogVx", "0.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "frogVy", "0.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "frogRot", "0.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "bool",  "isCrouching", "false" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "crouchTimer", "0.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "pendingJump", "850.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "int",   "landedPlat", "-1" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "camY", "470.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "float", "highestY", "470.0f" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "int",   "score", "0" }),
        makeBlock(state, "cpp.global_var",  xTop, 0, { "bool",  "paused", "false" })
    };
    connectSequence(state, topStack);

    // Main On launch
    int bLaunch = makeBlock(state, "cpp.on_launch", xMain, yMain);
    int bInit   = makeBlock(state, "raylib.init_window", 0, 0, { "420", "900", "Noodle Jump" });
    int bFps    = makeBlock(state, "raylib.set_target_fps", 0, 0, { "60" });
    int bFont   = makeBlock(state, "raylib.load_font_unicode", 0, 0, { "uiFont", "assets/font.ttf", "96" });

    // Exact Unity URP Global Volume Profile!
    int bBloom    = makeBlock(state, "vfx.bloom",              0, 0, { "0.69f", "1.0f", "0.80f" });
    int bBTint    = makeBlock(state, "vfx.bloom_tint",         0, 0, { "colBloomTint" });
    int bSelGlow  = makeBlock(state, "vfx.selective_glow",     0, 0, { "true", "1.20f" });
    int bChroma   = makeBlock(state, "vfx.chromatic",          0, 0, { "0.10f" });
    int bColAdj   = makeBlock(state, "vfx.color_adjust",       0, 0, { "0.0f", "1.35f", "1.0f", "0.0f" });
    int bSmh      = makeBlock(state, "vfx.smh",                0, 0, { "Color{ 192, 210, 255, 255 }", "Color{ 255, 241, 215, 255 }", "Color{ 255, 242, 212, 255 }", "1.0f" });
    int bTonemap  = makeBlock(state, "vfx.tonemap",            0, 0, { "0" });
    int bFlare    = makeBlock(state, "vfx.lens_flare",         0, 0, { "2.5f", "0" });
    int bStreaks  = makeBlock(state, "vfx.anamorphic_streaks", 0, 0, { "0.25f", "0.25f", "0.25f", "0.25f" });
    int bVig      = makeBlock(state, "vfx.vignette",           0, 0, { "0.25f", "0.25f", "BLACK" });
    int bVigCtr   = makeBlock(state, "vfx.vignette_center",    0, 0, { "0.5f", "0.25f" });
    int bPMotion  = makeBlock(state, "vfx.part_motion",        0, 0, { "90.0f", "65.0f", "90.0f", "260.0f", "380.0f", "0.94f" });

    int bResetCall = makeBlock(state, "cpp.call_func", 0, 0, { "ResetGame", "" });
    int bWhile     = makeBlock(state, "raylib.while_open", 0, 0);

    int bDt = makeBlock(state, "cpp.var_typed", 0, 0, { "float", "dt", "0" });
    connectSlot(state, bDt, 2, makeBlock(state, "raylib.val_frame_time", 0, 0));

    // Pause toggle (P key or top-right pause button!)
    int bPauseKey = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPauseKey].branches[0].isInline = true;
    connectSlot(state, bPauseKey, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_P" }));
    connectInsideBranch(state, bPauseKey, 0, { makeBlock(state, "cpp.custom", 0, 0, { "paused = !paused;" }) });

    int bPauseClick = makeBlock(state, "cpp.if", 0, 0);
    int bPAnd = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "&&", "false" });
    connectSlot(state, bPAnd, 0, makeBlock(state, "raylib.val_mouse_pressed", 0, 0, { "MOUSE_BUTTON_LEFT" }));
    connectSlot(state, bPAnd, 2, makeBlock(state, "raylib.val_col_point_rec", 0, 0, { "GetMouseX()", "GetMouseY()", "386", "32", "52", "52" }));
    connectSlot(state, bPauseClick, 0, bPAnd);
    connectInsideBranch(state, bPauseClick, 0, { makeBlock(state, "cpp.custom", 0, 0, { "paused = !paused;" }) });

    int bIfNotPaused = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfNotPaused, 0, makeBlock(state, "cpp.val_not", 0, 0, { "paused" }));
    connectInsideBranch(state, bIfNotPaused, 0, {
        makeBlock(state, "cpp.call_func", 0, 0, { "UpdateFrog", "dt" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "UpdatePlatforms", "dt" }),
        makeBlock(state, "vfx.update_particles", 0, 0, { "dt" })
    });

    // Vertical Phone VirtualScreen (466 x 1000)
    int bVScreen = makeBlock(state, "raylib.virtual_screen", 0, 0, { "466", "1000" });
    int bClear   = makeBlock(state, "raylib.clear_background", 0, 0, { "bgColor" });

    int bGlowWorld = makeBlock(state, "vfx.glow_layer", 0, 0, { "1.0f" });
    connectInsideSequence(state, bGlowWorld, {
        makeBlock(state, "cpp.call_func", 0, 0, { "DrawPlatforms", "" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "DrawFrog", "" }),
        makeBlock(state, "vfx.draw_particles", 0, 0)
    });

    // Glowing cyan Score + sleek Pause button (top corners!)
    int bGlowHud = makeBlock(state, "vfx.glow_layer", 0, 0, { "0.85f" });
    int bScoreTxt = makeBlock(state, "raylib.draw_text_ex", 0, 0, { "uiFont", "0", "42", "24", "86", "2.0f", "colScore" });
    connectSlot(state, bScoreTxt, 1, makeBlock(state, "cpp.val_to_string", 0, 0, { "score" }));
    int bPauseBar1 = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "396", "40", "11", "36", "0.45f", "6", "colScore" });
    int bPauseBar2 = makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "417", "40", "11", "36", "0.45f", "6", "colScore" });
    connectInsideSequence(state, bGlowHud, { bScoreTxt, bPauseBar1, bPauseBar2 });

    int bIfPausedUi = makeBlock(state, "cpp.if", 0, 0, { "paused" });
    connectInsideBranch(state, bIfPausedUi, 0, {
        makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { "uiFont", "PAUSED", "233", "450", "64", "2.0f", "colScore" })
    });

    connectInsideSequence(state, bVScreen, { bClear, bGlowWorld, bGlowHud, bIfPausedUi });
    connectInsideSequence(state, bWhile, { bDt, bPauseKey, bPauseClick, bIfNotPaused, bVScreen });

    int bUnFont = makeBlock(state, "raylib.unload_font", 0, 0, { "uiFont" });
    int bClose  = makeBlock(state, "raylib.close_window", 0, 0);
    connectSequence(state, {
        bLaunch, bInit, bFps, bFont,
        bBloom, bBTint, bSelGlow, bChroma, bColAdj, bSmh, bTonemap, bFlare, bStreaks, bVig, bVigCtr, bPMotion,
        bResetCall, bWhile, bUnFont, bClose
    });
    bringStackToFront(state, ePlat);
    bringStackToFront(state, bLaunch);

    // =========================================================================
    // TAB 2: Frog (Exact Unity Physics, 0.00/0.05/0.10/0.20 Anim, Wrap Clone!)
    // =========================================================================
    state.activeTabId = 1;
    int fnUpdFrog = makeBlock(state, "cpp.func_void", 40.0f, 30.0f, { "UpdateFrog", "float dt" });
    connectInsideSequence(state, fnUpdFrog, {
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogPrevY", "=", "frogY" }),
        makeBlock(state, "cpp.custom", 0, 0, { "float dir = 0.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) dir -= 1.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) dir += 1.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "if (dir == 0.0f && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) dir = (GetMouseX() > 233) ? 1.0f : -1.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "if (!isCrouching && dir != 0.0f && (std::abs(frogVx) <= 500.0f || dir * frogVx < 0.0f)) frogVx += dir * 1800.0f * dt;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "frogVx = std::lerp(frogVx, 0.0f, 1.0f - std::pow(0.99f, dt * 60.0f));" }),
        makeBlock(state, "cpp.custom", 0, 0, { "frogRot = std::clamp(-frogVx * 0.07f, -35.0f, 35.0f);" }),
        // 0.00 -> 0.05 -> 0.10 -> 0.20 crouch animation then ApplyJumpForce!
        makeBlock(state, "cpp.custom", 0, 0, { "if (isCrouching) {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  crouchTimer += dt;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  if (crouchTimer >= 0.20f) {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    frogVy = pendingJump; isCrouching = false; crouchTimer = 0.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    if (landedPlat >= 0 && landedPlat < int(platforms.size())) {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "      platforms[landedPlat].vy -= pendingJump * 0.65f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "      Color pCol = (platforms[landedPlat].type == 1) ? colBouncy : ((platforms[landedPlat].type == 2) ? colMoving : colDefault);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "      CutePartStyle(7.0f, 0.5f, pCol, Color{pCol.r, pCol.g, pCol.b, 0}, 1, BLEND_ADDITIVE);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "      CuteEmitParticles(233.0f + platforms[landedPlat].x, 500.0f - (platforms[landedPlat].y - camY) + 12.0f, 16, 0.45f);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    }" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  }" }),
        makeBlock(state, "cpp.custom", 0, 0, { "} else {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  frogVy -= 1226.0f * dt;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  frogX += frogVx * dt; frogY += frogVy * dt;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "}" }),
        // Horizontal screen wrap (-233..+233)
        makeBlock(state, "cpp.custom", 0, 0, { "if (frogX > 233.0f) frogX = -233.0f + 8.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "if (frogX < -233.0f) frogX = 233.0f - 8.0f;" }),
        // Smooth camera tracking highestPoint (Lerp speed = 5.0)
        makeBlock(state, "cpp.custom", 0, 0, { "if (frogY > highestY) highestY = frogY;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "camY = (highestY - camY < 1.0f) ? highestY : std::lerp(camY, highestY, std::min(1.0f, dt * 5.0f));" }),
        makeBlock(state, "cpp.custom", 0, 0, { "int newScore = int(std::floor(frogY / 100.0f)); if (newScore > score) score = newScore;" }),
        // Fall below camera -> instant ResetGame()
        makeBlock(state, "cpp.custom", 0, 0, { "if (camY - 560.0f > frogY) ResetGame();" })
    });

    // Helper drawing cute pixel-style Frog at any X (used for main + wrap-around ghost clone!)
    int fnDrawFrogAt = makeBlock(state, "cpp.func_void", 680.0f, 30.0f, { "DrawOneFrog", "float sx, float sy" });
    connectInsideSequence(state, fnDrawFrogAt, {
        makeBlock(state, "cpp.custom", 0, 0, { "float fw = 52.0f, fh = 68.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "if (isCrouching) {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  if (crouchTimer < 0.05f)      { fw = 54.0f; fh = 54.0f; }" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  else if (crouchTimer < 0.10f) { fw = 60.0f; fh = 46.0f; }" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  else                          { fw = 66.0f; fh = 40.0f; }" }),
        makeBlock(state, "cpp.custom", 0, 0, { "}" }),
        // Anchor feet at sy cleanly!
        makeBlock(state, "cpp.custom", 0, 0, { "float cy = sy - fh * 0.5f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "DrawRectanglePro(Rectangle{ sx, cy, fw, fh }, Vector2{ fw * 0.5f, fh * 0.5f }, frogRot, colFrog);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "DrawRectanglePro(Rectangle{ sx - fw * 0.22f, cy - fh * 0.22f, 10.0f, 10.0f }, Vector2{ 5.0f, 5.0f }, frogRot, colFrogDark);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "DrawRectanglePro(Rectangle{ sx + fw * 0.22f, cy - fh * 0.22f, 10.0f, 10.0f }, Vector2{ 5.0f, 5.0f }, frogRot, colFrogDark);" })
    });

    int fnDrawFrog = makeBlock(state, "cpp.func_void", 680.0f, 440.0f, { "DrawFrog", "" });
    connectInsideSequence(state, fnDrawFrog, {
        makeBlock(state, "cpp.custom", 0, 0, { "float sx = 233.0f + frogX, sy = 500.0f - (frogY - camY);" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "DrawOneFrog", "sx, sy" }),
        // Wrap-around ghost clone when touching left/right screen edge!
        makeBlock(state, "cpp.custom", 0, 0, { "if (std::abs(frogX) + 32.0f > 233.0f) DrawOneFrog(sx - ((frogX < 0.0f) ? -466.0f : 466.0f), sy);" })
    });

    bringStackToFront(state, fnUpdFrog);
    bringStackToFront(state, fnDrawFrogAt);
    bringStackToFront(state, fnDrawFrog);

    // =========================================================================
    // TAB 3: Platforms (ResetGame, Spring-Damper Physics & Capsule Rendering!)
    // =========================================================================
    state.activeTabId = 2;
    int fnReset = makeBlock(state, "cpp.func_void", 40.0f, 30.0f, { "ResetGame", "" });
    connectInsideSequence(state, fnReset, {
        makeBlock(state, "cpp.list_clear", 0, 0, { "platforms" }),
        // Exact starting platforms from Unity scene (100 px = 1 Unity unit!)
        makeBlock(state, "cpp.custom", 0, 0, { "platforms.push_back(Platform{    0,    0,    0,    0, 560, 0, 0, 0 });" }),
        makeBlock(state, "cpp.custom", 0, 0, { "platforms.push_back(Platform{  175,  300,  175,  300, 150, 0, 0, 0 });" }),
        makeBlock(state, "cpp.custom", 0, 0, { "platforms.push_back(Platform{ -175,  550, -175,  550, 150, 0, 0, 0 });" }),
        makeBlock(state, "cpp.custom", 0, 0, { "platforms.push_back(Platform{  175,  800,  175,  800, 150, 0, 0, 2 });" }),
        makeBlock(state, "cpp.custom", 0, 0, { "platforms.push_back(Platform{  200, 1050,  200, 1050, 110, 0, 0, 0 });" }),
        makeBlock(state, "cpp.custom", 0, 0, { "platforms.push_back(Platform{ -175, 1300, -175, 1300, 180, 0, 0, 1 });" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogX", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogY", "=", "80.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogPrevY", "=", "80.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogVx", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogVy", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "isCrouching", "=", "false" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "crouchTimer", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "camY", "=", "470.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "highestY", "=", "470.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "score", "=", "0" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "paused", "=", "false" })
    });

    int fnUpdPlats = makeBlock(state, "cpp.func_void", 40.0f, 590.0f, { "UpdatePlatforms", "float dt" });
    connectInsideSequence(state, fnUpdPlats, {
        makeBlock(state, "cpp.custom", 0, 0, { "for (int i = 0; i < int(platforms.size()); i++) {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  Platform& p = platforms[i];" }),
        // Exact spring-damper physics (stiffness = 150, damping = 8, mass = 1)
        makeBlock(state, "cpp.custom", 0, 0, { "  float accel = (-150.0f * (p.y - p.baseY) - 8.0f * p.vy);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  p.vy += accel * dt; p.y += p.vy * dt;" }),
        // Moving oscillation (moveSpeed = 1, moveDistance = 140 px)
        makeBlock(state, "cpp.custom", 0, 0, { "  if (p.type == 2) { p.phase += dt * 1.4f; p.x = std::clamp(p.baseX + std::sin(p.phase) * 145.0f, -180.0f, 180.0f); }" }),
        // One-way landing collision (only when falling!)
        makeBlock(state, "cpp.custom", 0, 0, { "  if (!isCrouching && frogVy <= 10.0f && frogPrevY >= p.y + 8.0f && frogY <= p.y + 18.0f && std::abs(frogX - p.x) <= p.w * 0.5f + 22.0f) {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    frogY = p.y + 10.0f; p.vy += frogVy * 0.4f; frogVy = 0.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    pendingJump = (p.type == 1) ? 1480.0f : 860.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    isCrouching = true; crouchTimer = 0.0f; landedPlat = i;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  }" }),
        // Recycle platforms that scroll below screen (skip bottom ground bar at i == 0!)
        makeBlock(state, "cpp.custom", 0, 0, { "  if (i > 0 && p.y < camY - 600.0f) {" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    p.baseX = (float)GetRandomValue(-170, 170); p.x = p.baseX;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    p.baseY = camY + 600.0f; p.y = p.baseY; p.vy = 0.0f;" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    p.w = (float)GetRandomValue(105, 195);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "    int roll = GetRandomValue(0, 9); p.type = (roll == 0) ? 1 : ((roll <= 2) ? 2 : 0);" }),
        makeBlock(state, "cpp.custom", 0, 0, { "  }" }),
        makeBlock(state, "cpp.custom", 0, 0, { "}" })
    });

    int fnDrawPlats = makeBlock(state, "cpp.func_void", 700.0f, 30.0f, { "DrawPlatforms", "" });
    connectInsideSequence(state, fnDrawPlats, {
        makeBlock(state, "cpp.list_foreach", 0, 0, { "p", "platforms" })
    });
    int loopDrawId = state.blocks[fnDrawPlats].branches[0].firstChildId;
    connectInsideSequence(state, loopDrawId, {
        makeBlock(state, "raylib.var_color", 0, 0, { "pc", "colDefault" }),
        makeBlock(state, "cpp.custom", 0, 0, { "if (p.type == 1) pc = colBouncy; else if (p.type == 2) pc = colMoving;" }),
        makeBlock(state, "raylib.draw_capsule", 0, 0, { "233.0f + p.x", "500.0f - (p.y - camY)", "p.w", "22.0f", "pc" })
    });

    bringStackToFront(state, fnReset);
    bringStackToFront(state, fnUpdPlats);
    bringStackToFront(state, fnDrawPlats);

    state.activeTabId = 0;
    state.camX = state.tabs[0].camX;
    state.camY = state.tabs[0].camY;
    state.zoom = state.tabs[0].zoom;
    layoutAllBlocks(state);
}

#pragma endregion