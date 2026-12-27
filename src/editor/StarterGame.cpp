// StarterGame.cpp : Extracts embedded starter sprites + font and spawns showcase projects (Whiskers & Noodle Jump)

#include "StarterGame.h"
#include "BlockTree.h"
#include "CuteeUtils.h"
#include "Localization.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace filesystem = std::filesystem;

static const char* kStarterAssetsZipUrl =
    "https://github.com/shlongee/CuteeBlocks/releases/download/assets-v1/starter_assets.zip";

extern const unsigned char kStarterKitty0Png[];
extern const std::size_t   kStarterKitty0PngSize;

extern const unsigned char kStarterKitty1Png[];
extern const std::size_t   kStarterKitty1PngSize;

extern const unsigned char kStarterFrog0Png[];
extern const std::size_t   kStarterFrog0PngSize;
extern const unsigned char kStarterFrog1Png[];
extern const std::size_t   kStarterFrog1PngSize;
extern const unsigned char kStarterFrog2Png[];
extern const std::size_t   kStarterFrog2PngSize;
extern const unsigned char kStarterFrog3Png[];
extern const std::size_t   kStarterFrog3PngSize;

extern const unsigned char kNoodleJumpWav[];
extern const std::size_t   kNoodleJumpWavSize;

extern const unsigned char kUiFontTtf[];
extern const std::size_t   kUiFontTtfSize;

#pragma region Asset Extraction

static void writeEmbeddedAssetIfNeeded(const filesystem::path& outputPath, const unsigned char* bytes, std::size_t size)
{
    std::error_code errorCode;
    if (filesystem::exists(outputPath, errorCode) && filesystem::file_size(outputPath, errorCode) == size)
        return;

    std::ofstream output(outputPath, std::ios::binary);
    if (output)
        output.write(reinterpret_cast<const char*>(bytes), std::streamsize(size));
}

void ensureStarterAssetsExtracted()
{
    if (isDiskWritesDeferred())
        return;
    filesystem::path assetsDir = findAppRootDir() / "Your Project" / "assets";
    std::error_code errorCode;
    filesystem::create_directories(assetsDir, errorCode);
    if (errorCode)
        return;

    writeEmbeddedAssetIfNeeded(assetsDir / "kitty_0.png",      kStarterKitty0Png, kStarterKitty0PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "kitty_1.png",      kStarterKitty1Png, kStarterKitty1PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "Rubik-Medium.ttf", kUiFontTtf,        kUiFontTtfSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "Frog_0.png",       kStarterFrog0Png,  kStarterFrog0PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "Frog_1.png",       kStarterFrog1Png,  kStarterFrog1PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "Frog_2.png",       kStarterFrog2Png,  kStarterFrog2PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "Frog_3.png",       kStarterFrog3Png,  kStarterFrog3PngSize);
    writeEmbeddedAssetIfNeeded(assetsDir / "jump.wav",         kNoodleJumpWav,    kNoodleJumpWavSize);
}

#pragma endregion

#pragma region Block Wiring Helpers

static int makeBlock(EditorState& state, const std::string& templateId, float posX, float posY,
    const std::vector<std::string>& customArguments = {})
{
    const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, templateId);
    if (!blockTemplate)
    {
        SDL_Log("StarterGame: could not find block template '%s'", templateId.c_str());
        return -1;
    }

    int blockId = spawnBlock(state, *blockTemplate, posX, posY);
    if (!customArguments.empty())
        setBlockArguments(state, blockId, customArguments);
    return blockId;
}

static void connectBelow(EditorState& state, int aboveId, int belowId, int parentId = -1, int branchIndex = -1)
{
    if (!state.blocks.contains(aboveId) || !state.blocks.contains(belowId))
        return;

    state.blocks[aboveId].nextId            = belowId;
    state.blocks[belowId].prevId            = aboveId;
    state.blocks[belowId].parentId          = parentId;
    state.blocks[belowId].parentBranchIndex = (parentId == -1) ? -1 : branchIndex;
}

static void connectInsideBranch(EditorState& state, int containerId, int branchIndex, const std::vector<int>& childIds)
{
    if (childIds.empty() || !state.blocks.contains(containerId))
        return;

    Block& container = state.blocks[containerId];
    if (branchIndex < 0 || branchIndex >= int(container.branches.size()))
        return;

    container.branches[branchIndex].firstChildId   = childIds[0];
    state.blocks[childIds[0]].parentId             = containerId;
    state.blocks[childIds[0]].parentBranchIndex    = branchIndex;
    state.blocks[childIds[0]].prevId               = -1;

    for (int index = 0; index + 1 < int(childIds.size()); index++)
        connectBelow(state, childIds[index], childIds[index + 1], containerId, branchIndex);
}

static void connectInsideSequence(EditorState& state, int containerId, const std::vector<int>& childIds)
{
    if (state.blocks.contains(containerId) && state.blocks[containerId].branches.empty())
        state.blocks[containerId].branches.resize(1);
    connectInsideBranch(state, containerId, 0, childIds);
}

static void connectSequence(EditorState& state, const std::vector<int>& blockIds, int parentId = -1, int branchIndex = -1)
{
    for (int index = 0; index + 1 < int(blockIds.size()); index++)
        connectBelow(state, blockIds[index], blockIds[index + 1], parentId, branchIndex);
}

static void connectSlot(EditorState& state, int parentId, int slotIndex, int reporterId)
{
    if (!state.blocks.contains(parentId) || !state.blocks.contains(reporterId))
        return;

    Block& parent   = state.blocks[parentId];
    Block& reporter = state.blocks[reporterId];
    if (slotIndex < 0 || slotIndex >= int(parent.slots.size()))
        return;

    parent.slots[slotIndex].reporterBlockId = reporterId;
    reporter.parentId                       = parentId;
    reporter.parentBranchIndex              = -1;
    reporter.parentSlotIndex                = slotIndex;
    reporter.prevId                         = -1;
    reporter.nextId                         = -1;
    parent.partsNeedToUpdate                = true;
}

static void connectBranchSlot(EditorState& state, int parentId, int branchIndex, int slotIndex, int reporterId)
{
    if (!state.blocks.contains(parentId) || !state.blocks.contains(reporterId))
        return;

    Block& parent   = state.blocks[parentId];
    Block& reporter = state.blocks[reporterId];
    if (branchIndex < 0 || branchIndex >= int(parent.branches.size()))
        return;
    if (slotIndex < 0 || slotIndex >= int(parent.branches[branchIndex].slots.size()))
        return;

    parent.branches[branchIndex].slots[slotIndex].reporterBlockId = reporterId;
    reporter.parentId                                             = parentId;
    reporter.parentBranchIndex                                    = branchIndex;
    reporter.parentSlotIndex                                      = slotIndex;
    reporter.prevId                                               = -1;
    reporter.nextId                                               = -1;
    parent.partsNeedToUpdate                                      = true;
}

static void measureAllBlocksNow(EditorState& state)
{
    for (auto& [id, block] : state.blocks)
        measureBlockParts(state, block, state.blockFont);
    layoutAllBlocks(state);
}

static void getStackBounds(const EditorState& state, int rootId, float& outMaxX, float& outMaxY)
{
    outMaxX = 0.0f;
    outMaxY = 0.0f;
    int maxSteps = int(state.blocks.size()) + 1;
    std::vector<int> stack = { rootId };

    for (int step = 0; !stack.empty() && step < maxSteps * 4; step++)
    {
        int id = stack.back();
        stack.pop_back();
        const Block* block = findBlock(state, id);
        if (!block)
            continue;

        outMaxX = std::max(outMaxX, block->rect.x + block->rect.w);
        outMaxY = std::max(outMaxY, block->rect.y + block->rect.h);

        for (const ArgumentSlot& slot : block->slots)
        {
            if (slot.reporterBlockId != -1)
                stack.push_back(slot.reporterBlockId);
        }
        if (block->nextId != -1)
            stack.push_back(block->nextId);
        for (const BlockBranch& branch : block->branches)
        {
            for (const ArgumentSlot& slot : branch.slots)
            {
                if (slot.reporterBlockId != -1)
                    stack.push_back(slot.reporterBlockId);
            }
            if (branch.firstChildId != -1)
                stack.push_back(branch.firstChildId);
        }
    }
}

static void autoPlaceRightOf(EditorState& state, int leftRootId, int rightRootId, float gapX = 120.0f)
{
    measureAllBlocksNow(state);
    float maxX = 0.0f, maxY = 0.0f;
    getStackBounds(state, leftRootId, maxX, maxY);
    if (Block* rightRoot = findBlock(state, rightRootId))
        rightRoot->rect.x = maxX + gapX;
    layoutAllBlocks(state);
}

static void autoPlaceBelow(EditorState& state, int topRootId, int bottomRootId, float gapY = 64.0f)
{
    measureAllBlocksNow(state);
    float maxX = 0.0f, maxY = 0.0f;
    getStackBounds(state, topRootId, maxX, maxY);
    if (Block* bottomRoot = findBlock(state, bottomRootId))
        bottomRoot->rect.y = maxY + gapY;
    layoutAllBlocks(state);
}

static int addExtraBranch(EditorState& state, int containerId, BranchKind kind, const std::string& initialValue, bool isInline)
{
    if (!state.blocks.contains(containerId))
        return -1;

    Block& block = state.blocks[containerId];
    BlockBranch branch;
    branch.kind        = kind;
    branch.isInline    = isInline;
    branch.innerHeight = kContainerMinimumInnerHeight;

    if (kind == BranchKind::ElseIf)
    {
        branch.codeFormat   = "else if ({})";
        branch.easyFormat   = "else if {}";
        branch.cppFormat    = "else if ({})";
        branch.headerHeight = isInline ? kBlockHeight : 34.0f;
        branch.slots        = { { initialValue, initialValue, -1, ValueType::Bool, NumericKind::None, "", true } };
    }
    else if (kind == BranchKind::Else)
    {
        branch.codeFormat   = "else";
        branch.easyFormat   = "otherwise";
        branch.cppFormat    = "else";
        branch.headerHeight = isInline ? kBlockHeight : 34.0f;
    }
    else if (kind == BranchKind::Case)
    {
        branch.codeFormat   = "case {}";
        branch.easyFormat   = "when {}";
        branch.cppFormat    = "case {}";
        branch.blockOpen    = ": {";
        branch.blockClose   = "} break;";
        branch.headerHeight = 34.0f;
        branch.slots        = { { initialValue, initialValue, -1, ValueType::Comparable, NumericKind::Int, "", true } };
    }

    int index = int(block.branches.size());
    block.branches.push_back(std::move(branch));
    return index;
}

static int makeJoinedNumberText(EditorState& state, const std::string& labelWithColon, const std::string& numberExpr, bool useCustomCeil)
{
    int joinId     = makeBlock(state, "cpp.val_join_text", 0, 0, { "\"" + labelWithColon + ": \"", "0" });
    int toStringId = makeBlock(state, "cpp.val_to_string", 0, 0, { numberExpr });
    if (useCustomCeil)
        connectSlot(state, toStringId, 0, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "int(std::ceil(" + numberExpr + "))" }));
    connectSlot(state, joinId, 1, toStringId);
    return joinId;
}

#pragma endregion

#pragma region Starter Showcase Game Builder (Whiskers Goes Fishing)

void spawnStarterBlocks(EditorState& state)
{
    ensureStarterAssetsExtracted();

    std::string winTitle      = translateStarter(state, "window_title", "Whiskers Goes Fishing :3");
    std::string tabMainName   = translateStarter(state, "tab_main", "Main");
    std::string tabPlayerName = translateStarter(state, "tab_player", "Whiskers");
    std::string tabWorldName  = translateStarter(state, "tab_world", "Ocean & Fish");
    std::string menuTitle     = translateStarter(state, "menu_title", "Whiskers Goes Fishing :3");
    std::string menuHint      = translateStarter(state, "menu_hint", "Press ENTER or SPACE!");
    std::string hudScore      = translateStarter(state, "hud_score", "Fish");
    std::string hudTime       = translateStarter(state, "time_label", "Time");
    std::string hudMove       = translateStarter(state, "hud_move", "WASD — swim  |  R — restart");
    std::string overTitle     = translateStarter(state, "gameover_title", "Time's Up!");
    std::string overHint      = translateStarter(state, "gameover_hint", "Press R to swim again!");

    std::string sState   = translateStarter(state, "struct_state", "GameState");
    std::string sBubble  = translateStarter(state, "struct_bubble", "Bubble");
    std::string sFish    = translateStarter(state, "struct_fish", "Fish");
    std::string sKitty   = translateStarter(state, "struct_player", "Whiskers");
    std::string vState   = translateStarter(state, "var_state", "gameState");
    std::string vKitty   = translateStarter(state, "var_player", "whiskers");
    std::string vBubbles = translateStarter(state, "var_bubbles", "bubbles");
    std::string vFishes  = translateStarter(state, "var_fishes", "fishes");
    std::string vScore   = translateStarter(state, "var_score", "score");
    std::string vTimer   = translateStarter(state, "var_timer", "timeLeft");
    std::string vDt      = translateStarter(state, "var_dt", "dt");
    std::string vTex0    = translateStarter(state, "var_tex0", "whiskers0");
    std::string vTex1    = translateStarter(state, "var_tex1", "whiskers1");
    std::string vFont    = "uiFont";

    std::string fUpdateKitty = translateStarter(state, "func_update_player", "UpdateWhiskers");
    std::string fSpawnBubble = translateStarter(state, "func_spawn_bubble", "SpawnBubble");
    std::string fSpawnFish   = translateStarter(state, "func_spawn_fish", "SpawnFish");
    std::string fUpdateOcean = translateStarter(state, "func_update_ocean", "UpdateOcean");
    std::string fDrawOcean   = translateStarter(state, "func_draw_ocean", "DrawOcean");

    std::string cWaterTop    = translateStarter(state, "col_water_top", "waterTop");
    std::string cWaterBot    = translateStarter(state, "col_water_bot", "waterDeep");
    std::string cSunRay      = translateStarter(state, "col_sunray", "sunRay");
    std::string cSand        = translateStarter(state, "col_sand", "sandColor");
    std::string cSandDark    = translateStarter(state, "col_sand_dark", "sandShade");
    std::string cKelp        = translateStarter(state, "col_kelp", "kelpColor");
    std::string cCoral       = translateStarter(state, "col_coral", "coralColor");
    std::string cBubble      = translateStarter(state, "col_bubble", "bubbleColor");
    std::string cFishNemo    = translateStarter(state, "col_fish_nemo", "fishNemo");
    std::string cFishGold    = translateStarter(state, "col_fish_gold", "fishGold");
    std::string cFishBlurple = translateStarter(state, "col_fish_discord", "fishBlurple");
    std::string cFishPink    = translateStarter(state, "col_fish_pink", "fishPink");
    std::string cFishEye     = translateStarter(state, "col_fish_eye", "fishEye");
    std::string cCard        = translateStarter(state, "col_card", "cardBg");
    std::string cTxtTitle    = translateStarter(state, "col_txt_title", "titleColor");
    std::string cTxtLight    = translateStarter(state, "col_txt_light", "textLight");
    std::string cTxtGold     = translateStarter(state, "col_txt_gold", "textGold");
    std::string cTxtAqua     = translateStarter(state, "col_txt_aqua", "textAqua");

    bool isRussian = (state.settings.languageId == "ru");
    std::string fRad      = isRussian ? "радиус" : "radius";
    std::string fSpd      = isRussian ? "скорость" : "speed";
    std::string fVx       = isRussian ? "скорость_x" : "vx";
    std::string fPhase    = isRussian ? "фаза" : "phase";
    std::string fKind     = isRussian ? "вид" : "kind";
    std::string fAnim     = isRussian ? "анимация" : "anim";
    std::string fFrame    = isRussian ? "кадр" : "frame";
    std::string fMoving   = isRussian ? "движется" : "moving";
    std::string fFacing   = isRussian ? "повёрнутПраво" : "facingRight";
    std::string vBubItem  = isRussian ? "пузырёк" : "b";
    std::string vFishItem = isRussian ? "рыбка" : "f";
    std::string vFishCol  = isRussian ? "цвет_рыбки" : "fc";

    std::string stMenu = sState + "::STATE_MENU";
    std::string stPlay = sState + "::STATE_PLAY";
    std::string stOver = sState + "::STATE_OVER";

    state.tabs = {
        { 0, tabMainName,   0.0f, 0.0f, 0.80f },
        { 1, tabPlayerName, 0.0f, 0.0f, 0.90f },
        { 2, tabWorldName,  0.0f, 0.0f, 0.80f }
    };
    state.nextTabId = 3;

    // Tab 1: Main
    state.activeTabId = 0;
    float xTop = 860.0f;

    int eState = makeBlock(state, "cpp.enum", xTop, 30.0f, { sState });
    connectInsideSequence(state, eState, {
        makeBlock(state, "cpp.enum_value", xTop, 0, { "STATE_MENU" }),
        makeBlock(state, "cpp.enum_value", xTop, 0, { "STATE_PLAY" }),
        makeBlock(state, "cpp.enum_value", xTop, 0, { "STATE_OVER" })
    });

    int stBubble = makeBlock(state, "cpp.struct", xTop, 0, { sBubble });
    connectInsideSequence(state, stBubble, {
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "x", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "y", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", fRad, "12" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", fSpd, "96" })
    });

    int stFish = makeBlock(state, "cpp.struct", xTop, 0, { sFish });
    connectInsideSequence(state, stFish, {
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "x", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "y", "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", fVx, "216" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", fPhase, "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "int", fKind, "0" })
    });

    int stKitty = makeBlock(state, "cpp.struct", xTop, 0, { sKitty });
    connectInsideSequence(state, stKitty, {
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "x", "960" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", "y", "540" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", fSpd, "636" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "float", fAnim, "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "int", fFrame, "0" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "bool", fMoving, "false" }),
        makeBlock(state, "cpp.struct_field", xTop, 0, { "bool", fFacing, "true" })
    });

    std::vector<int> topStack = {
        eState, stBubble, stFish, stKitty,
        makeBlock(state, "raylib.global_color", xTop, 0, { cWaterTop,    "Color{ 64, 178, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cWaterBot,    "Color{ 8, 26, 98, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cSunRay,      "WHITE" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cSand,        "Color{ 238, 206, 148, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cSandDark,    "Color{ 212, 176, 118, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cKelp,        "Color{ 44, 178, 128, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cCoral,       "Color{ 255, 130, 152, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cBubble,      "WHITE" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cFishNemo,    "Color{ 255, 158, 62, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cFishGold,    "Color{ 255, 232, 82, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cFishBlurple, "Color{ 88, 148, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cFishPink,    "Color{ 255, 132, 206, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cFishEye,     "Color{ 18, 26, 48, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cCard,        "Color{ 8, 34, 72, 195 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cTxtTitle,    "Color{ 255, 234, 145, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cTxtLight,    "Color{ 232, 248, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cTxtGold,     "Color{ 255, 224, 118, 255 }" }),
        makeBlock(state, "raylib.global_color", xTop, 0, { cTxtAqua,     "Color{ 140, 245, 240, 255 }" }),
        makeBlock(state, "cpp.global_var",        xTop, 0, { "int", vState, stMenu }),
        makeBlock(state, "cpp.global_struct_var", xTop, 0, { sKitty, vKitty, "{}" }),
        makeBlock(state, "cpp.global_list",       xTop, 0, { sBubble, vBubbles }),
        makeBlock(state, "cpp.global_list",       xTop, 0, { sFish, vFishes }),
        makeBlock(state, "cpp.global_var",        xTop, 0, { "int", vScore, "0" }),
        makeBlock(state, "cpp.global_var",        xTop, 0, { "float", vTimer, "30.0f" })
    };
    connectSequence(state, topStack);

    int bLaunch = makeBlock(state, "cpp.on_launch", 40.0f, 30.0f);
    int bPopBub = makeBlock(state, "cpp.repeat", 0, 0, { "20" });
    connectInsideSequence(state, bPopBub, { makeBlock(state, "cpp.call_func", 0, 0, { fSpawnBubble, "" }) });
    int bPopFish = makeBlock(state, "cpp.repeat", 0, 0, { "7" });
    connectInsideSequence(state, bPopFish, { makeBlock(state, "cpp.call_func", 0, 0, { fSpawnFish, "" }) });

    int bWhile = makeBlock(state, "raylib.while_open", 0, 0);
    int bDt    = makeBlock(state, "cpp.var_typed", 0, 0, { "float", vDt, "0" });
    connectSlot(state, bDt, 2, makeBlock(state, "raylib.val_frame_time", 0, 0));

    auto makeResetSequence = [&]() -> std::vector<int> {
        int resetLoop = makeBlock(state, "cpp.repeat", 0, 0, { "7" });
        connectInsideSequence(state, resetLoop, { makeBlock(state, "cpp.call_func", 0, 0, { fSpawnFish, "" }) });
        return {
            makeBlock(state, "cpp.compound_assign", 0, 0, { vState, "=", stPlay }),
            makeBlock(state, "cpp.compound_assign", 0, 0, { vScore, "=", "0" }),
            makeBlock(state, "cpp.compound_assign", 0, 0, { vTimer, "=", "30.0f" }),
            makeBlock(state, "cpp.list_clear", 0, 0, { vFishes }),
            makeBlock(state, "vfx.clear_particles", 0, 0),
            resetLoop
        };
    };

    int bSwitch = makeBlock(state, "cpp.switch", 0, 0, { vState });
    state.blocks[bSwitch].branches[0].slots[0].literal       = stMenu;
    state.blocks[bSwitch].branches[0].slots[0].shadowLiteral = stMenu;
    int brPlay = addExtraBranch(state, bSwitch, BranchKind::Case, stPlay, false);
    int brOver = addExtraBranch(state, bSwitch, BranchKind::Case, stOver, false);

    int bMenuStart = makeBlock(state, "cpp.if", 0, 0);
    int bMenuOr    = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bMenuOr, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_ENTER" }));
    connectSlot(state, bMenuOr, 2, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_SPACE" }));
    connectSlot(state, bMenuStart, 0, bMenuOr);
    connectInsideBranch(state, bMenuStart, 0, makeResetSequence());
    connectInsideBranch(state, bSwitch, 0, { bMenuStart });

    int bIfRestart = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfRestart, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_R" }));
    connectInsideBranch(state, bIfRestart, 0, makeResetSequence());

    // Golden celebratory sparkle burst on the exact frame the timer hits 0
    int bIfTimeUp = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfTimeUp, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vTimer, "<=", "0.0f" }));
    connectInsideBranch(state, bIfTimeUp, 0, {
        makeBlock(state, "cpp.compound_assign", 0, 0, { vState, "=", stOver }),
        makeBlock(state, "vfx.emit_particles", 0, 0, { "960.0f", "420.0f", "48", "1.25f" }),
        makeBlock(state, "vfx.emit_particles", 0, 0, { "640.0f", "360.0f", "28", "1.15f" }),
        makeBlock(state, "vfx.emit_particles", 0, 0, { "1280.0f", "360.0f", "28", "1.15f" })
    });

    int bRevFish = makeBlock(state, "cpp.list_reverse_for", 0, 0, { vFishes });
    int bIfCatch = makeBlock(state, "cpp.if", 0, 0);
    int bCollide = makeBlock(state, "raylib.val_col_circles", 0, 0, { "{0, 0}", "100", "{0, 0}", "50" });
    connectSlot(state, bCollide, 0, makeBlock(state, "raylib.val_vec2", 0, 0, { vKitty + ".x", vKitty + ".y" }));
    connectSlot(state, bCollide, 2, makeBlock(state, "raylib.val_vec2", 0, 0, { vFishes + "[i].x", vFishes + "[i].y" }));
    connectSlot(state, bIfCatch, 0, bCollide);

    int bCatchPitch = makeBlock(state, "cpp.var_typed", 0, 0, { "float", "catchPitch", "1.0f" });
    connectSlot(state, bCatchPitch, 2, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "1.0f + float(GetRandomValue(-10, 10)) / 100.0f" }));

    int bCatchRoll = makeBlock(state, "cpp.var_typed", 0, 0, { "int", "catchPick", "1" });
    connectSlot(state, bCatchRoll, 2, makeBlock(state, "raylib.val_random", 0, 0, { "1", "3" }));

    int bPlayCatch = makeBlock(state, "cpp.if", 0, 0);
    int brCatch2   = addExtraBranch(state, bPlayCatch, BranchKind::ElseIf, "true", false);
    int brCatch3   = addExtraBranch(state, bPlayCatch, BranchKind::Else, "", false);
    connectSlot(state, bPlayCatch, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "catchPick", "==", "1" }));
    connectBranchSlot(state, bPlayCatch, brCatch2, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "catchPick", "==", "2" }));
    connectInsideBranch(state, bPlayCatch, 0, {
        makeBlock(state, "raylib.set_sound_pitch", 0, 0, { "catch1", "catchPitch" }),
        makeBlock(state, "raylib.play_sound", 0, 0, { "catch1" })
    });
    connectInsideBranch(state, bPlayCatch, brCatch2, {
        makeBlock(state, "raylib.set_sound_pitch", 0, 0, { "catch2", "catchPitch" }),
        makeBlock(state, "raylib.play_sound", 0, 0, { "catch2" })
    });
    connectInsideBranch(state, bPlayCatch, brCatch3, {
        makeBlock(state, "raylib.set_sound_pitch", 0, 0, { "catch3", "catchPitch" }),
        makeBlock(state, "raylib.play_sound", 0, 0, { "catch3" })
    });

    connectInsideBranch(state, bIfCatch, 0, {
        bCatchPitch, bCatchRoll, bPlayCatch,
        makeBlock(state, "vfx.emit_particles", 0, 0, { vFishes + "[i].x", vFishes + "[i].y", "26", "0.70f" }),
        makeBlock(state, "vfx.screen_shake", 0, 0, { "7.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { vScore, "+=", "1" }),
        makeBlock(state, "cpp.list_remove_at", 0, 0, { vFishes, vFishes, "i" }),
        makeBlock(state, "cpp.call_func", 0, 0, { fSpawnFish, "" })
    });
    connectInsideSequence(state, bRevFish, { bIfCatch });
    connectInsideBranch(state, bSwitch, brPlay, {
        makeBlock(state, "cpp.call_func", 0, 0, { fUpdateKitty, vDt }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { vTimer, "-=", vDt }),
        bIfRestart, bIfTimeUp, bRevFish
    });

    int bOverRestart = makeBlock(state, "cpp.if", 0, 0);
    int bOverOr      = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bOverOr, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_R" }));
    connectSlot(state, bOverOr, 2, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_ENTER" }));
    connectSlot(state, bOverRestart, 0, bOverOr);
    connectInsideBranch(state, bOverRestart, 0, makeResetSequence());
    connectInsideBranch(state, bSwitch, brOver, { bOverRestart });

    int bVScreen = makeBlock(state, "raylib.virtual_screen", 0, 0, { "1920", "1080" });
    int bIfAnim  = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bIfAnim].branches[0].isInline = true;
    int brAnimElse = addExtraBranch(state, bIfAnim, BranchKind::Else, "", true);
    connectSlot(state, bIfAnim, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vKitty + "." + fFrame, "==", "1" }));
    int bDrawF1 = makeBlock(state, "raylib.draw_texture_flip", 0, 0, { vTex1, vKitty + ".x", vKitty + ".y", "7.0f", "false", "WHITE" });
    connectSlot(state, bDrawF1, 4, makeBlock(state, "cpp.val_not", 0, 0, { vKitty + "." + fFacing }));
    int bDrawF0 = makeBlock(state, "raylib.draw_texture_flip", 0, 0, { vTex0, vKitty + ".x", vKitty + ".y", "7.0f", "false", "WHITE" });
    connectSlot(state, bDrawF0, 4, makeBlock(state, "cpp.val_not", 0, 0, { vKitty + "." + fFacing }));
    connectInsideBranch(state, bIfAnim, 0, { bDrawF1 });
    connectInsideBranch(state, bIfAnim, brAnimElse, { bDrawF0 });

    int bGlowPart = makeBlock(state, "vfx.glow_layer", 0, 0, { "0.85f" });
    connectInsideSequence(state, bGlowPart, { makeBlock(state, "vfx.draw_particles", 0, 0) });

    int bUiIf    = makeBlock(state, "cpp.if", 0, 0);
    int brUiPlay = addExtraBranch(state, bUiIf, BranchKind::ElseIf, "true", false);
    int brUiOver = addExtraBranch(state, bUiIf, BranchKind::Else, "", false);

    connectSlot(state, bUiIf, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vState, "==", stMenu }));
    connectInsideBranch(state, bUiIf, 0, {
        makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "360", "270", "1200", "380", "0.25f", "24", cCard }),
        makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, menuTitle, "960", "340", "100", "3.6f", cTxtTitle }),
        makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, menuHint,  "960", "500", "60",  "2.4f", cTxtLight })
    });

    connectBranchSlot(state, bUiIf, brUiPlay, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vState, "==", stPlay }));
    int bScoreDraw = makeBlock(state, "raylib.draw_text_ex", 0, 0, { vFont, "Fish", "67", "55", "62", "2.4f", cTxtGold });
    connectSlot(state, bScoreDraw, 1, makeJoinedNumberText(state, hudScore, vScore, false));
    int bTimeDraw = makeBlock(state, "raylib.draw_text_ex", 0, 0, { vFont, "Time", "67", "130", "53", "2.4f", cTxtAqua });
    connectSlot(state, bTimeDraw, 1, makeJoinedNumberText(state, hudTime, vTimer, true));
    connectInsideBranch(state, bUiIf, brUiPlay, {
        makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "34", "34", "350", "180", "0.25f", "24", cCard }),
        bScoreDraw, bTimeDraw,
        makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, hudMove, "960", "1000", "48", "2.4f", cTxtLight })
    });

    int bOverScore = makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, "Fish", "960", "450", "72", "2.4f", cTxtGold });
    connectSlot(state, bOverScore, 1, makeJoinedNumberText(state, hudScore, vScore, false));
    connectInsideBranch(state, bUiIf, brUiOver, {
        makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "400", "250", "1130", "450", "0.25f", "24", cCard }),
        makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, overTitle, "960", "310", "90", "2.4f", cTxtTitle }),
        bOverScore,
        makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { vFont, overHint,  "960", "570", "53", "2.4f", cTxtLight })
    });

    connectInsideSequence(state, bVScreen, {
        makeBlock(state, "raylib.clear_background", 0, 0, { cWaterBot }),
        makeBlock(state, "cpp.call_func", 0, 0, { fDrawOcean, "" }),
        bIfAnim, bGlowPart, bUiIf,
        makeBlock(state, "raylib.draw_fps", 0, 0, { "1820", "20" })
    });
    connectInsideSequence(state, bWhile, {
        bDt,
        makeBlock(state, "raylib.update_music", 0, 0, { "bgMusic" }),
        makeBlock(state, "cpp.call_func", 0, 0, { fUpdateOcean, vDt }),
        makeBlock(state, "vfx.update_particles", 0, 0, { vDt }),
        bSwitch, bVScreen
    });

    connectSequence(state, {
        bLaunch,
        makeBlock(state, "raylib.init_window", 0, 0, { "1280", "720", winTitle }),
        makeBlock(state, "raylib.set_target_fps", 0, 0, { "60" }),
        makeBlock(state, "raylib.init_audio", 0, 0),
        makeBlock(state, "raylib.load_font_unicode", 0, 0, { vFont, "assets/Rubik-Medium.ttf", "110" }),
        makeBlock(state, "raylib.load_texture", 0, 0, { vTex0, "assets/kitty_0.png" }),
        makeBlock(state, "raylib.load_texture", 0, 0, { vTex1, "assets/kitty_1.png" }),
        makeBlock(state, "raylib.load_music", 0, 0, { "bgMusic", "assets/Whiskers_bgMusic.mp3" }),
        makeBlock(state, "raylib.play_music", 0, 0, { "bgMusic" }),
        makeBlock(state, "raylib.load_sound", 0, 0, { "catch1", "assets/catch_1.wav" }),
        makeBlock(state, "raylib.load_sound", 0, 0, { "catch2", "assets/catch_2.wav" }),
        makeBlock(state, "raylib.load_sound", 0, 0, { "catch3", "assets/catch_3.wav" }),
        makeBlock(state, "vfx.bloom", 0, 0, { "0.65f", "0.42f", "0.70f" }),
        makeBlock(state, "vfx.selective_glow", 0, 0, { "false", "1.0f" }),
        makeBlock(state, "vfx.color_adjust", 0, 0, { "0.0f", "1.08f", "1.26f", "0.0f" }),
        makeBlock(state, "vfx.smh", 0, 0, { "Color{ 185, 215, 255, 255 }", "WHITE", "Color{ 255, 246, 214, 255 }", "0.22f" }),
        makeBlock(state, "vfx.tonemap", 0, 0, { "0" }),
        makeBlock(state, "vfx.vignette", 0, 0, { "0.24f", "0.75f", cWaterBot }),
        makeBlock(state, "vfx.film_grain", 0, 0, { "0.08f" }),
        makeBlock(state, "vfx.part_motion", 0, 0, { "-90.0f", "360.0f", "140.0f", "460.0f", "160.0f", "0.93f" }),
        makeBlock(state, "vfx.part_style", 0, 0, { "18.0f", "2.0f", cTxtGold, "Color{ 255, 200, 64, 0 }", "3", "BLEND_ADDITIVE" }),
        bPopBub, bPopFish, bWhile,
        makeBlock(state, "raylib.unload_sound", 0, 0, { "catch1" }),
        makeBlock(state, "raylib.unload_sound", 0, 0, { "catch2" }),
        makeBlock(state, "raylib.unload_sound", 0, 0, { "catch3" }),
        makeBlock(state, "raylib.unload_music", 0, 0, { "bgMusic" }),
        makeBlock(state, "raylib.unload_texture", 0, 0, { vTex0 }),
        makeBlock(state, "raylib.unload_texture", 0, 0, { vTex1 }),
        makeBlock(state, "raylib.unload_font", 0, 0, { vFont }),
        makeBlock(state, "raylib.close_audio", 0, 0),
        makeBlock(state, "raylib.close_window", 0, 0)
    });

    bringStackToFront(state, eState);
    bringStackToFront(state, bLaunch);

    // Tab 2: Whiskers movement
    state.activeTabId = 1;
    int fnUpdatePlayer = makeBlock(state, "cpp.func_void", 48.0f, 36.0f, { fUpdateKitty, "float " + vDt });

    auto makeMoveBranch = [&](const char* keyA, const char* keyB, const char* field, const char* op, int setFacing) {
        int branchIf = makeBlock(state, "cpp.if", 0, 0);
        int orExpr   = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
        connectSlot(state, orExpr, 0, makeBlock(state, "raylib.val_key_down", 0, 0, { keyA }));
        connectSlot(state, orExpr, 2, makeBlock(state, "raylib.val_key_down", 0, 0, { keyB }));
        connectSlot(state, branchIf, 0, orExpr);

        int moveLine = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, field, op, "0" });
        connectSlot(state, moveLine, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { vKitty + "." + fSpd, "*", vDt }));
        std::vector<int> body = { moveLine, makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fMoving, "=", "true" }) };
        if (setFacing != 0)
            body.push_back(makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fFacing, "=", setFacing > 0 ? "true" : "false" }));
        connectInsideBranch(state, branchIf, 0, body);
        return branchIf;
    };

    int bSink = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "y", "+=", "0" });
    connectSlot(state, bSink, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "100.0f", "*", vDt }));
    int bClampX = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "x", "=", "0" });
    connectSlot(state, bClampX, 3, makeBlock(state, "cpp.val_clamp", 0, 0, { vKitty + ".x", "115", "1805" }));
    int bClampY = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, "y", "=", "0" });
    connectSlot(state, bClampY, 3, makeBlock(state, "cpp.val_clamp", 0, 0, { vKitty + ".y", "0", "900" }));

    int bAnimIf    = makeBlock(state, "cpp.if", 0, 0, { vKitty + "." + fMoving });
    int brAnimIdle = addExtraBranch(state, bAnimIf, BranchKind::Else, "", true);
    int bAnimFlip  = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bAnimFlip, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vKitty + "." + fAnim, ">=", "0.20f" }));
    int bFrameFlip = makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fFrame, "=", "0" });
    connectSlot(state, bFrameFlip, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "1", "-", vKitty + "." + fFrame }));
    connectInsideBranch(state, bAnimFlip, 0, { makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fAnim, "=", "0.0f" }), bFrameFlip });
    connectInsideBranch(state, bAnimIf, 0, { makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fAnim, "+=", vDt }), bAnimFlip });
    connectInsideBranch(state, bAnimIf, brAnimIdle, { makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fFrame, "=", "0" }) });

    connectInsideSequence(state, fnUpdatePlayer, {
        makeBlock(state, "cpp.field_assign", 0, 0, { vKitty, fMoving, "=", "false" }),
        makeMoveBranch("KEY_D", "KEY_RIGHT", "x", "+=", 1),
        makeMoveBranch("KEY_A", "KEY_LEFT", "x", "-=", -1),
        makeMoveBranch("KEY_W", "KEY_UP", "y", "-=", 0),
        makeMoveBranch("KEY_S", "KEY_DOWN", "y", "+=", 0),
        bSink, bClampX, bClampY, bAnimIf
    });
    bringStackToFront(state, fnUpdatePlayer);

    // Tab 3: Ocean & Fish
    state.activeTabId = 2;

    int fnSpawnBub = makeBlock(state, "cpp.func_void", 40.0f, 30.0f, { fSpawnBubble, "" });
    int bBx = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "x", "=", "0" });
    connectSlot(state, bBx, 3, makeBlock(state, "raylib.val_random", 0, 0, { "48", "1872" }));
    int bBy = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "y", "=", "0" });
    connectSlot(state, bBy, 3, makeBlock(state, "raylib.val_random", 0, 0, { "48", "984" }));
    int bBr = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, fRad, "=", "0" });
    connectSlot(state, bBr, 3, makeBlock(state, "raylib.val_random", 0, 0, { "7", "22" }));
    int bBs = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, fSpd, "=", "0" });
    connectSlot(state, bBs, 3, makeBlock(state, "raylib.val_random", 0, 0, { "53", "139" }));
    connectInsideSequence(state, fnSpawnBub, {
        makeBlock(state, "cpp.var_of_type", 0, 0, { sBubble, vBubItem, "{}" }),
        bBx, bBy, bBr, bBs,
        makeBlock(state, "cpp.list_add", 0, 0, { vBubbles, vBubItem })
    });

    int fnSpawnFish = makeBlock(state, "cpp.func_void", 40.0f, 360.0f, { fSpawnFish, "" });
    int bFx         = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, "x", "=", "0" });
    int bEdgeSub    = makeBlock(state, "cpp.val_math_op", 0, 0, { "0", "-", "48" });
    int bEdgeMul    = makeBlock(state, "cpp.val_math_op", 0, 0, { "2016", "*", "0" });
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
    connectInsideBranch(state, bFlipDir, 0, { makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fVx, "*=", "-1" }) });
    int bFph = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fPhase, "=", "0" });
    connectSlot(state, bFph, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "6" }));
    int bFkind = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fKind, "=", "0" });
    connectSlot(state, bFkind, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "3" }));
    connectInsideSequence(state, fnSpawnFish, {
        makeBlock(state, "cpp.var_of_type", 0, 0, { sFish, vFishItem, "{}" }),
        bFx, bFy, bFvx, bFlipDir, bFph, bFkind,
        makeBlock(state, "cpp.list_add", 0, 0, { vFishes, vFishItem })
    });

    int fnUpdateOcean = makeBlock(state, "cpp.func_void", 40.0f, 790.0f, { fUpdateOcean, "float " + vDt });
    int bLoopBub      = makeBlock(state, "cpp.list_foreach", 0, 0, { vBubItem, vBubbles });
    int bBubRise      = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "y", "-=", "0" });
    connectSlot(state, bBubRise, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { vBubItem + "." + fSpd, "*", vDt }));
    int bBubWrap   = makeBlock(state, "cpp.if", 0, 0);
    int bBubResetX = makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "x", "=", "0" });
    connectSlot(state, bBubResetX, 3, makeBlock(state, "raylib.val_random", 0, 0, { "48", "1872" }));
    connectSlot(state, bBubWrap, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vBubItem + ".y", "<", "-24" }));
    connectInsideBranch(state, bBubWrap, 0, { makeBlock(state, "cpp.field_assign", 0, 0, { vBubItem, "y", "=", "996" }), bBubResetX });
    connectInsideSequence(state, bLoopBub, { bBubRise, bBubWrap });

    int bLoopFish = makeBlock(state, "cpp.list_foreach", 0, 0, { vFishItem, vFishes });
    int bFMove    = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, "x", "+=", "0" });
    connectSlot(state, bFMove, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { vFishItem + "." + fVx, "*", vDt }));
    int bFPhase = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fPhase, "+=", "0" });
    connectSlot(state, bFPhase, 3, makeBlock(state, "cpp.val_math_op", 0, 0, { "3.2f", "*", vDt }));
    int bFBob   = makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, "y", "+=", "0" });
    int bBobMul = makeBlock(state, "cpp.val_math_op", 0, 0, { "0", "*", vDt });
    connectSlot(state, bBobMul, 0, makeBlock(state, "cpp.val_math_op", 0, 0, { "43.2f", "*", "std::sin(" + vFishItem + "." + fPhase + ")" }));
    connectSlot(state, bFBob, 3, bBobMul);
    int bFBounce = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bFBounce].branches[0].isInline = true;
    int brBncR = addExtraBranch(state, bFBounce, BranchKind::ElseIf, "true", true);
    connectSlot(state, bFBounce, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vFishItem + ".x", "<", "-72" }));
    connectBranchSlot(state, bFBounce, brBncR, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vFishItem + ".x", ">", "1992" }));
    connectInsideBranch(state, bFBounce, 0, { makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fVx, "*=", "-1" }) });
    connectInsideBranch(state, bFBounce, brBncR, { makeBlock(state, "cpp.field_assign", 0, 0, { vFishItem, fVx, "*=", "-1" }) });
    connectInsideSequence(state, bLoopFish, { bFMove, bFPhase, bFBob, bFBounce });
    connectInsideSequence(state, fnUpdateOcean, { bLoopBub, bLoopFish });
    connectSequence(state, { fnSpawnBub, fnSpawnFish, fnUpdateOcean });

    int fnDrawOcean = makeBlock(state, "cpp.func_void", 740.0f, 30.0f, { fDrawOcean, "" });
    int bSunBlend   = makeBlock(state, "vfx.blend_mode", 0, 0, { "BLEND_ADDITIVE" });
    auto makeSunRay = [&](const char* x0, const char* x1, const char* x2) {
        int ray = makeBlock(state, "raylib.draw_triangle", 0, 0, { x0, "0", x1, "1080", x2, "1080", cSunRay });
        connectSlot(state, ray, 6, makeBlock(state, "raylib.val_color_fade", 0, 0, { cSunRay, "0.10f" }));
        return ray;
    };
    connectInsideSequence(state, bSunBlend, {
        makeSunRay("300", "100", "600"),
        makeSunRay("900", "600", "1200"),
        makeSunRay("1500", "1200", "1800")
    });

    int bDrawBub  = makeBlock(state, "cpp.list_foreach", 0, 0, { vBubItem, vBubbles });
    int bBubFill  = makeBlock(state, "raylib.draw_circle", 0, 0, { vBubItem + ".x", vBubItem + ".y", vBubItem + "." + fRad, cBubble });
    connectSlot(state, bBubFill, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { cBubble, "0.12f" }));
    int bBubRim   = makeBlock(state, "raylib.draw_circle_lines", 0, 0, { vBubItem + ".x", vBubItem + ".y", vBubItem + "." + fRad, cBubble });
    connectSlot(state, bBubRim, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { cBubble, "0.52f" }));
    connectInsideSequence(state, bDrawBub, { bBubFill, bBubRim });

    int bDrawFish = makeBlock(state, "cpp.list_foreach", 0, 0, { vFishItem, vFishes });
    int bPickCol  = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPickCol].branches[0].isInline = true;
    int brGold    = addExtraBranch(state, bPickCol, BranchKind::ElseIf, "true", true);
    int brBlurple = addExtraBranch(state, bPickCol, BranchKind::ElseIf, "true", true);
    int brPink    = addExtraBranch(state, bPickCol, BranchKind::Else, "", true);
    connectSlot(state, bPickCol, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vFishItem + "." + fKind, "==", "0" }));
    connectBranchSlot(state, bPickCol, brGold, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vFishItem + "." + fKind, "==", "1" }));
    connectBranchSlot(state, bPickCol, brBlurple, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { vFishItem + "." + fKind, "==", "2" }));
    connectInsideBranch(state, bPickCol, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { vFishCol, "=", cFishNemo }) });
    connectInsideBranch(state, bPickCol, brGold, { makeBlock(state, "cpp.compound_assign", 0, 0, { vFishCol, "=", cFishGold }) });
    connectInsideBranch(state, bPickCol, brBlurple, { makeBlock(state, "cpp.compound_assign", 0, 0, { vFishCol, "=", cFishBlurple }) });
    connectInsideBranch(state, bPickCol, brPink, { makeBlock(state, "cpp.compound_assign", 0, 0, { vFishCol, "=", cFishPink }) });

    int bDirIf = makeBlock(state, "cpp.if", 0, 0);
    int brLeft = addExtraBranch(state, bDirIf, BranchKind::Else, "", false);
    connectSlot(state, bDirIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { vFishItem + "." + fVx, ">=", "0" }));
    connectInsideBranch(state, bDirIf, 0, {
        makeBlock(state, "raylib.draw_triangle",  0, 0, { vFishItem + ".x - 32", vFishItem + ".y", vFishItem + ".x - 65", vFishItem + ".y - 24", vFishItem + ".x - 65", vFishItem + ".y + 24", vFishCol }),
        makeBlock(state, "raylib.draw_ellipse",   0, 0, { vFishItem + ".x", vFishItem + ".y", "40", "24", vFishCol }),
        makeBlock(state, "raylib.draw_rectangle", 0, 0, { vFishItem + ".x + 15", vFishItem + ".y - 5", "10", "10", cFishEye })
    });
    connectInsideBranch(state, bDirIf, brLeft, {
        makeBlock(state, "raylib.draw_triangle",  0, 0, { vFishItem + ".x + 32", vFishItem + ".y", vFishItem + ".x + 65", vFishItem + ".y + 24", vFishItem + ".x + 65", vFishItem + ".y - 24", vFishCol }),
        makeBlock(state, "raylib.draw_ellipse",   0, 0, { vFishItem + ".x", vFishItem + ".y", "40", "24", vFishCol }),
        makeBlock(state, "raylib.draw_rectangle", 0, 0, { vFishItem + ".x - 25", vFishItem + ".y - 5", "10", "10", cFishEye })
    });
    connectInsideSequence(state, bDrawFish, { makeBlock(state, "raylib.var_color", 0, 0, { vFishCol, "WHITE" }), bPickCol, bDirIf });

    connectInsideSequence(state, fnDrawOcean, {
        makeBlock(state, "raylib.draw_rectangle_grad_v", 0, 0, { "0", "0", "1920", "1080", cWaterTop, cWaterBot }),
        bSunBlend,
        makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "228", "960", "228 + std::sin(GetTime() * 2) * 34", "750", "24.0f", cKelp }),
        makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "300", "980", "300 + std::sin(GetTime() * 2 + 1) * 30", "800", "20.0f", cKelp }),
        makeBlock(state, "raylib.draw_line_bezier", 0, 0, { "1600", "980", "1600 + std::sin(GetTime() * 2 + 2) * 34", "750", "24.0f", cKelp }),
        makeBlock(state, "raylib.draw_circle", 0, 0, { "1550", "950", "45", cCoral }),
        makeBlock(state, "raylib.draw_circle", 0, 0, { "1600", "940", "32", cCoral }),
        makeBlock(state, "raylib.draw_circle", 0, 0, { "400", "930", "34", cCoral }),
        makeBlock(state, "raylib.draw_ellipse", 0, 0, { "530", "1000", "700", "92", cSandDark }),
        makeBlock(state, "raylib.draw_ellipse", 0, 0, { "1440", "1000", "670", "86", cSandDark }),
        makeBlock(state, "raylib.draw_rectangle", 0, 0, { "0", "950", "1920", "130", cSand }),
        bDrawBub, bDrawFish
    });

    bringStackToFront(state, fnSpawnBub);
    bringStackToFront(state, fnDrawOcean);

    state.activeTabId = 0;
    state.camera.x    = state.tabs[0].cameraX;
    state.camera.y    = state.tabs[0].cameraY;
    state.camera.zoom = state.tabs[0].zoom;
    layoutAllBlocks(state);
    autoPlaceRightOf(state, bLaunch, eState, 110.0f);
    autoPlaceRightOf(state, fnSpawnBub, fnDrawOcean, 110.0f);

    if (!areStarterAssetsPresent(true, false))
        startStarterAssetsDownload(state.setupDownload, kStarterAssetsZipUrl, findAppRootDir() / "Your Project" / "assets");
}

#pragma endregion

#pragma region Noodle Jump Example Builder

void spawnNoodleJumpBlocks(EditorState& state)
{
    ensureStarterAssetsExtracted();

    // 5 tidy tabs so every group fits cleanly on screen without long vertical scrolling
    state.tabs = {
        { 0, translateStarter(state, "tab_main", "Main"), 0.0f, 0.0f, 0.78f },
        { 1, translateStarter(state, "noodle_tab_globals", "Globals & Types"), 0.0f, 0.0f, 0.76f },
        { 2, translateStarter(state, "noodle_tab_frog", "Frog"), 0.0f, 0.0f, 0.76f },
        { 3, translateStarter(state, "noodle_tab_platforms", "Platforms"), 0.0f, 0.0f, 0.76f },
        { 4, translateStarter(state, "noodle_tab_stars", "Stars"), 0.0f, 0.0f, 0.80f }
    };
    state.nextTabId = 5;

    // ── Tab 0: Main (startup, audio, VFX, game loop, rendering, cleanup) ──
    state.activeTabId = 0;

    int bLaunch     = makeBlock(state, "cpp.on_launch", 48.0f, 36.0f);
    int bSpawnStars = makeBlock(state, "cpp.repeat", 0, 0, { "50" });
    connectInsideSequence(state, bSpawnStars, { makeBlock(state, "cpp.call_func", 0, 0, { "SpawnBackgroundStar", "" }) });

    int bWhile = makeBlock(state, "raylib.while_open", 0, 0);
    int bDt    = makeBlock(state, "cpp.var_typed", 0, 0, { "float", "deltaTime", "0" });
    connectSlot(state, bDt, 2, makeBlock(state, "raylib.val_frame_time", 0, 0));

    int bPauseKey = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPauseKey].branches[0].isInline = true;
    connectSlot(state, bPauseKey, 0, makeBlock(state, "raylib.val_key_pressed", 0, 0, { "KEY_P" }));
    int bTog1 = makeBlock(state, "cpp.compound_assign", 0, 0, { "isPaused", "=", "false" });
    connectSlot(state, bTog1, 2, makeBlock(state, "cpp.val_not", 0, 0, { "isPaused" }));
    connectInsideBranch(state, bPauseKey, 0, { bTog1 });

    int bPauseClick = makeBlock(state, "cpp.if", 0, 0);
    int bPAnd       = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "&&", "false" });
    connectSlot(state, bPAnd, 0, makeBlock(state, "raylib.val_mouse_pressed", 0, 0, { "MOUSE_BUTTON_LEFT" }));
    connectSlot(state, bPAnd, 2, makeBlock(state, "raylib.val_col_point_rec", 0, 0, { "GetMouseX()", "GetMouseY()", "386", "32", "52", "52" }));
    connectSlot(state, bPauseClick, 0, bPAnd);
    int bTog2 = makeBlock(state, "cpp.compound_assign", 0, 0, { "isPaused", "=", "false" });
    connectSlot(state, bTog2, 2, makeBlock(state, "cpp.val_not", 0, 0, { "isPaused" }));
    connectInsideBranch(state, bPauseClick, 0, { bTog2 });

    int bIfNotPaused = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfNotPaused, 0, makeBlock(state, "cpp.val_not", 0, 0, { "isPaused" }));
    connectInsideBranch(state, bIfNotPaused, 0, {
        makeBlock(state, "raylib.update_music", 0, 0, { "bgm" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "UpdateFrog", "deltaTime" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "UpdatePlatforms", "deltaTime" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "UpdateStars", "deltaTime" }),
        makeBlock(state, "vfx.update_particles", 0, 0, { "deltaTime" })
    });

    int bVScreen   = makeBlock(state, "raylib.virtual_screen", 0, 0, { "466", "1000" });
    int bGlowWorld = makeBlock(state, "vfx.glow_layer", 0, 0, { "1.0f" });
    connectInsideSequence(state, bGlowWorld, {
        makeBlock(state, "cpp.call_func", 0, 0, { "DrawPlatforms", "" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "DrawFrog", "frogFrame0, frogFrame1, frogFrame2, frogFrame3" }),
        makeBlock(state, "vfx.draw_particles", 0, 0)
    });

    int bGlowHud  = makeBlock(state, "vfx.glow_layer", 0, 0, { "0.85f" });
    int bScoreTxt = makeBlock(state, "raylib.draw_text_ex", 0, 0, { "scoreFont", "0", "42", "24", "86", "2.0f", "scoreColor" });
    connectSlot(state, bScoreTxt, 1, makeBlock(state, "cpp.val_to_string", 0, 0, { "score" }));
    int bIfPausedUi = makeBlock(state, "cpp.if", 0, 0, { "isPaused" });
    connectInsideBranch(state, bIfPausedUi, 0, {
        makeBlock(state, "raylib.draw_text_ex_centered", 0, 0, { "scoreFont", "PAUSED", "233", "450", "128", "2.0f", "GOLD" })
    });
    connectInsideSequence(state, bGlowHud, {
        bScoreTxt,
        makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "396", "40", "11", "36", "0.45f", "6", "scoreColor" }),
        makeBlock(state, "raylib.draw_rectangle_rounded", 0, 0, { "417", "40", "11", "36", "0.45f", "6", "scoreColor" }),
        bIfPausedUi
    });

    connectInsideSequence(state, bVScreen, {
        makeBlock(state, "raylib.clear_background", 0, 0, { "backgroundColor" }),
        makeBlock(state, "cpp.call_func", 0, 0, { "DrawStars", "" }),
        bGlowWorld, bGlowHud
    });
    connectInsideSequence(state, bWhile, { bDt, bPauseKey, bPauseClick, bIfNotPaused, bVScreen });

    connectSequence(state, {
        bLaunch,
        makeBlock(state, "raylib.init_window", 0, 0, { "420", "900", translateStarter(state, "noodle_title", "Noodle Jump") }),
        makeBlock(state, "raylib.set_target_fps", 0, 0, { "60" }),
        makeBlock(state, "raylib.init_audio", 0, 0),
        makeBlock(state, "raylib.load_font_unicode", 0, 0, { "scoreFont", "assets/Micro5-Regular.ttf", "96" }),
        makeBlock(state, "raylib.load_texture", 0, 0, { "frogFrame0", "assets/Frog_0.png" }),
        makeBlock(state, "raylib.load_texture", 0, 0, { "frogFrame1", "assets/Frog_1.png" }),
        makeBlock(state, "raylib.load_texture", 0, 0, { "frogFrame2", "assets/Frog_2.png" }),
        makeBlock(state, "raylib.load_texture", 0, 0, { "frogFrame3", "assets/Frog_3.png" }),
        makeBlock(state, "raylib.load_music", 0, 0, { "bgm", "assets/NoodleJump_bgMusic.mp3" }),
        makeBlock(state, "raylib.play_music", 0, 0, { "bgm" }),
        makeBlock(state, "raylib.set_texture_filter", 0, 0, { "frogFrame0", "TEXTURE_FILTER_POINT" }),
        makeBlock(state, "raylib.set_texture_filter", 0, 0, { "frogFrame1", "TEXTURE_FILTER_POINT" }),
        makeBlock(state, "raylib.set_texture_filter", 0, 0, { "frogFrame2", "TEXTURE_FILTER_POINT" }),
        makeBlock(state, "raylib.set_texture_filter", 0, 0, { "frogFrame3", "TEXTURE_FILTER_POINT" }),
        makeBlock(state, "vfx.bloom", 0, 0, { "0.69f", "1.0f", "0.80f" }),
        makeBlock(state, "vfx.bloom_tint", 0, 0, { "bloomTintColor" }),
        makeBlock(state, "vfx.selective_glow", 0, 0, { "true", "1.15f" }),
        makeBlock(state, "vfx.chromatic", 0, 0, { "0.10f" }),
        makeBlock(state, "vfx.color_adjust", 0, 0, { "0.0f", "1.5f", "1.25f", "0.0f" }),
        makeBlock(state, "vfx.lens_flare", 0, 0, { "0.1f", "0" }),
        makeBlock(state, "vfx.anamorphic_streaks", 0, 0, { "0.69f", "0.25f", "0.25f", "0.0f" }),
        makeBlock(state, "vfx.vignette", 0, 0, { "0.25f", "0.25f", "BLACK" }),
        makeBlock(state, "vfx.vignette_center", 0, 0, { "0.5f", "0.25f" }),
        makeBlock(state, "vfx.part_motion", 0, 0, { "90.0f", "65.0f", "90.0f", "260.0f", "380.0f", "0.94f" }),
        makeBlock(state, "raylib.assign_load_sound", 0, 0, { "jump", "assets/jump.wav" }),
        makeBlock(state, "raylib.assign_load_sound", 0, 0, { "bouncyJump", "assets/bouncy_jump.wav" }),
        makeBlock(state, "raylib.set_sound_volume", 0, 0, { "bouncyJump", "0.5f" }),
        bSpawnStars,
        makeBlock(state, "cpp.call_func", 0, 0, { "ResetGame", "" }),
        bWhile,
        makeBlock(state, "raylib.unload_sound", 0, 0, { "jump" }),
        makeBlock(state, "raylib.unload_sound", 0, 0, { "bouncyJump" }),
        makeBlock(state, "raylib.unload_music", 0, 0, { "bgm" }),
        makeBlock(state, "raylib.unload_texture", 0, 0, { "frogFrame0" }),
        makeBlock(state, "raylib.unload_texture", 0, 0, { "frogFrame1" }),
        makeBlock(state, "raylib.unload_texture", 0, 0, { "frogFrame2" }),
        makeBlock(state, "raylib.unload_texture", 0, 0, { "frogFrame3" }),
        makeBlock(state, "raylib.unload_font", 0, 0, { "scoreFont" }),
        makeBlock(state, "raylib.close_audio", 0, 0),
        makeBlock(state, "raylib.close_window", 0, 0)
    });
    bringStackToFront(state, bLaunch);

    // ── Tab 1: Globals & Types (3 clean columns side by side) ──
    state.activeTabId = 1;

    int enumPlatformType = makeBlock(state, "cpp.enum", 48.0f, 36.0f, { "PlatformType" });
    connectInsideSequence(state, enumPlatformType, {
        makeBlock(state, "cpp.enum_value", 0, 0, { "TYPE_DEFAULT" }),
        makeBlock(state, "cpp.enum_value", 0, 0, { "TYPE_BOUNCY" }),
        makeBlock(state, "cpp.enum_value", 0, 0, { "TYPE_MOVING" })
    });

    int structStar = makeBlock(state, "cpp.struct", 0, 0, { "BackgroundStar" });
    connectInsideSequence(state, structStar, {
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "positionX", "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "positionY", "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "size",      "2" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "speed",     "20" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "int",   "layer",     "0" })
    });

    int structPlatform = makeBlock(state, "cpp.struct", 0, 0, { "Platform" });
    connectInsideSequence(state, structPlatform, {
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "positionX",  "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "positionY",  "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "baseX",      "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "baseY",      "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "width",      "150" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "velocityY",  "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "movePhase",  "0" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "stiffness",  "150" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "damping",    "8" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "mass",       "1" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "friction",   "24" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "float", "bounciness", "1.0f" }),
        makeBlock(state, "cpp.struct_field", 0, 0, { "int",   "type",       "0" })
    });
    connectSequence(state, { enumPlatformType, structStar, structPlatform });

    int globalsCol2 = makeBlock(state, "raylib.global_color", 0, 36.0f, { "backgroundColor", "Color{ 27, 39, 87, 255 }" });
    connectSequence(state, {
        globalsCol2,
        makeBlock(state, "raylib.global_color", 0, 0, { "defaultPlatformColor", "Color{ 0, 176, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", 0, 0, { "bouncyPlatformColor",  "Color{ 0, 255, 79, 255 }" }),
        makeBlock(state, "raylib.global_color", 0, 0, { "movingPlatformColor",  "Color{ 0, 128, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", 0, 0, { "scoreColor",           "Color{ 0, 255, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", 0, 0, { "bloomTintColor",       "Color{ 0, 176, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", 0, 0, { "starDeepColor",        "Color{ 30, 88, 195, 255 }" }),
        makeBlock(state, "raylib.global_color", 0, 0, { "starMidColor",         "Color{ 48, 156, 255, 255 }" }),
        makeBlock(state, "raylib.global_color", 0, 0, { "starCyanColor",        "Color{ 115, 250, 255, 255 }" }),
        makeBlock(state, "cpp.global_list",     0, 0, { "Platform", "platforms" }),
        makeBlock(state, "cpp.global_list",     0, 0, { "BackgroundStar", "stars" }),
        makeBlock(state, "raylib.global_sound", 0, 0, { "jump", "{}" }),
        makeBlock(state, "raylib.global_sound", 0, 0, { "bouncyJump", "{}" })
    });

    int globalsCol3 = makeBlock(state, "cpp.global_var", 0, 36.0f, { "float", "frogX", "0.0f" });
    connectSequence(state, {
        globalsCol3,
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "frogY", "80.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "frogPreviousY", "80.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "frogSpeedX", "0.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "frogSpeedY", "0.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "frogRotation", "0.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "currentFriction", "24.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "baseJumpPower", "960.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "nextJumpPower", "960.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "bool",  "isCrouching", "false" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "crouchTimer", "0.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "int",   "landedPlatformIndex", "-1" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "cameraY", "470.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "previousCameraY", "470.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "float", "highestY", "470.0f" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "int",   "score", "0" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "bool",  "bouncySound", "false" }),
        makeBlock(state, "cpp.global_var", 0, 0, { "bool",  "isPaused", "false" })
    });

    autoPlaceRightOf(state, enumPlatformType, globalsCol2, 96.0f);
    autoPlaceRightOf(state, globalsCol2, globalsCol3, 96.0f);

    // ── Tab 2: Frog (UpdateFrog left, DrawFrog right) ──
    state.activeTabId = 2;
    int fnUpdateFrog = makeBlock(state, "cpp.func_void", 48.0f, 36.0f, { "UpdateFrog", "float deltaTime" });

    int bIfLeft = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bIfLeft].branches[0].isInline = true;
    int bLeftOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bLeftOr, 0, makeBlock(state, "raylib.val_key_down", 0, 0, { "KEY_A" }));
    connectSlot(state, bLeftOr, 2, makeBlock(state, "raylib.val_key_down", 0, 0, { "KEY_LEFT" }));
    connectSlot(state, bIfLeft, 0, bLeftOr);
    connectInsideBranch(state, bIfLeft, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "moveDirection", "-=", "1.0f" }) });

    int bIfRight = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bIfRight].branches[0].isInline = true;
    int bRightOr = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "||", "false" });
    connectSlot(state, bRightOr, 0, makeBlock(state, "raylib.val_key_down", 0, 0, { "KEY_D" }));
    connectSlot(state, bRightOr, 2, makeBlock(state, "raylib.val_key_down", 0, 0, { "KEY_RIGHT" }));
    connectSlot(state, bIfRight, 0, bRightOr);
    connectInsideBranch(state, bIfRight, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "moveDirection", "+=", "1.0f" }) });

    int bIfPointer = makeBlock(state, "cpp.if", 0, 0);
    int bPtrAnd    = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "&&", "false" });
    connectSlot(state, bPtrAnd, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "moveDirection", "==", "0.0f" }));
    connectSlot(state, bPtrAnd, 2, makeBlock(state, "raylib.val_mouse_down", 0, 0, { "MOUSE_BUTTON_LEFT" }));
    connectSlot(state, bIfPointer, 0, bPtrAnd);
    int bPtrSide = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPtrSide].branches[0].isInline = true;
    int brPtrElse = addExtraBranch(state, bPtrSide, BranchKind::Else, "", true);
    int bMxCmp    = makeBlock(state, "cpp.val_compare_ord", 0, 0, { "0", ">", "233" });
    connectSlot(state, bMxCmp, 0, makeBlock(state, "raylib.val_mouse_x", 0, 0));
    connectSlot(state, bPtrSide, 0, bMxCmp);
    connectInsideBranch(state, bPtrSide, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "moveDirection", "=", "1.0f" }) });
    connectInsideBranch(state, bPtrSide, brPtrElse, { makeBlock(state, "cpp.compound_assign", 0, 0, { "moveDirection", "=", "-1.0f" }) });
    connectInsideBranch(state, bIfPointer, 0, { bPtrSide });

    int bCrouchIf = makeBlock(state, "cpp.if", 0, 0, { "isCrouching" });
    int brAir     = addExtraBranch(state, bCrouchIf, BranchKind::Else, "", false);

    int bStickVx = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedX", "=", "0" });
    int bVxLerp  = makeBlock(state, "cpp.val_lerp", 0, 0, { "frogSpeedX", "0.0f", "0" });
    connectSlot(state, bVxLerp, 2, makeBlock(state, "cpp.val_clamp", 0, 0, { "deltaTime * currentFriction", "0.0f", "1.0f" }));
    connectSlot(state, bStickVx, 2, bVxLerp);

    int bResetRot = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogRotation", "=", "0" });
    int bRotLerp  = makeBlock(state, "cpp.val_lerp", 0, 0, { "frogRotation", "0.0f", "0" });
    connectSlot(state, bRotLerp, 2, makeBlock(state, "cpp.val_clamp", 0, 0, { "deltaTime * 18.0f", "0.0f", "1.0f" }));
    connectSlot(state, bResetRot, 2, bRotLerp);

    int bIfLaunch = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfLaunch, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "crouchTimer", ">=", "0.20f" }));

    int bJumpSoundIf = makeBlock(state, "cpp.if", 0, 0, { "bouncySound" });
    int brNormalJump = addExtraBranch(state, bJumpSoundIf, BranchKind::Else, "", false);
    connectInsideBranch(state, bJumpSoundIf, 0, {
        makeBlock(state, "raylib.play_sound", 0, 0, { "bouncyJump" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "bouncySound", "=", "false" })
    });
    int bJumpPitch    = makeBlock(state, "raylib.set_sound_pitch", 0, 0, { "jump", "1.0f" });
    int bPitchDivide  = makeBlock(state, "cpp.val_math_op", 0, 0, { "15", "/", "10.0f" });
    connectSlot(state, bPitchDivide, 0, makeBlock(state, "raylib.val_random", 0, 0, { "15", "25" }));
    connectSlot(state, bJumpPitch, 1, bPitchDivide);
    connectInsideBranch(state, bJumpSoundIf, brNormalJump, {
        bJumpPitch,
        makeBlock(state, "raylib.play_sound", 0, 0, { "jump" })
    });

    int bIfPlatCol = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfPlatCol, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "landedPlatformIndex", ">=", "0" }));
    int bDip = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "landedPlatformIndex", "velocityY", "-=", "0" });
    connectSlot(state, bDip, 4, makeBlock(state, "cpp.val_math_op", 0, 0, { "nextJumpPower", "*", "0.55f" }));

    int bPickPCol = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPickPCol].branches[0].isInline = true;
    int brPMov  = addExtraBranch(state, bPickPCol, BranchKind::ElseIf, "true", true);
    int brPMov2 = addExtraBranch(state, bPickPCol, BranchKind::ElseIf, "true", true);
    connectSlot(state, bPickPCol, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platforms[landedPlatformIndex].type", "==", "0" }));
    connectBranchSlot(state, bPickPCol, brPMov, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platforms[landedPlatformIndex].type", "==", "1" }));
    connectBranchSlot(state, bPickPCol, brPMov2, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platforms[landedPlatformIndex].type", "==", "2" }));
    connectInsideBranch(state, bPickPCol, 0, { makeBlock(state, "vfx.part_style", 0, 0, { "7.0f", "0.5f", "defaultPlatformColor", "Color{ 0, 176, 255, 0 }", "1", "BLEND_ALPHA_PREMULTIPLY" }) });
    connectInsideBranch(state, bPickPCol, brPMov, { makeBlock(state, "vfx.part_style", 0, 0, { "8.0f", "0.5f", "bouncyPlatformColor", "Color{ 0, 255, 79, 0 }", "1", "BLEND_ALPHA_PREMULTIPLY" }) });
    connectInsideBranch(state, bPickPCol, brPMov2, { makeBlock(state, "vfx.part_style", 0, 0, { "7.0f", "0.5f", "movingPlatformColor", "Color{ 0, 128, 255, 0 }", "1", "BLEND_ALPHA_PREMULTIPLY" }) });
    connectInsideBranch(state, bIfPlatCol, 0, {
        bDip, bPickPCol,
        makeBlock(state, "vfx.emit_particles", 0, 0, { "233.0f + platforms[landedPlatformIndex].positionX", "500.0f - (platforms[landedPlatformIndex].positionY - cameraY) + 12.0f", "16", "0.45f" })
    });
    connectInsideBranch(state, bIfLaunch, 0, {
        bJumpSoundIf,
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedY", "=", "nextJumpPower" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "isCrouching", "=", "false" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "crouchTimer", "=", "0.0f" }),
        bIfPlatCol
    });
    connectInsideBranch(state, bCrouchIf, 0, {
        bStickVx, bResetRot,
        makeBlock(state, "cpp.compound_assign", 0, 0, { "crouchTimer", "+=", "deltaTime" }),
        bIfLaunch
    });

    int bAirAccel = makeBlock(state, "cpp.if", 0, 0);
    int bAirCond  = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "&&", "false" });
    connectSlot(state, bAirCond, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "moveDirection", "!=", "0.0f" }));
    connectSlot(state, bAirCond, 2, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "std::abs(frogSpeedX)", "<=", "520.0f" }));
    connectSlot(state, bAirAccel, 0, bAirCond);
    int bAddVx = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedX", "+=", "0" });
    connectSlot(state, bAddVx, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "moveDirection * 1850.0f", "*", "deltaTime" }));
    connectInsideBranch(state, bAirAccel, 0, { bAddVx });

    int bAirDrag  = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedX", "=", "0" });
    int bDragLerp = makeBlock(state, "cpp.val_lerp", 0, 0, { "frogSpeedX", "0.0f", "0" });
    connectSlot(state, bDragLerp, 2, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "1.0f - std::pow(0.985f, deltaTime * 60.0f)" }));
    connectSlot(state, bAirDrag, 2, bDragLerp);

    int bLeanRot = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogRotation", "=", "0" });
    connectSlot(state, bLeanRot, 2, makeBlock(state, "cpp.val_clamp", 0, 0, { "frogSpeedX * 0.07f", "-35.0f", "35.0f" }));
    int bGrav = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedY", "-=", "0" });
    connectSlot(state, bGrav, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "1226.0f", "*", "deltaTime" }));
    int bMoveX = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogX", "+=", "0" });
    connectSlot(state, bMoveX, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "frogSpeedX", "*", "deltaTime" }));
    int bMoveY = makeBlock(state, "cpp.compound_assign", 0, 0, { "frogY", "+=", "0" });
    connectSlot(state, bMoveY, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "frogSpeedY", "*", "deltaTime" }));
    connectInsideBranch(state, bCrouchIf, brAir, { bAirAccel, bAirDrag, bLeanRot, bGrav, bMoveX, bMoveY });

    int bWrapIf = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bWrapIf].branches[0].isInline = true;
    int brWrapL = addExtraBranch(state, bWrapIf, BranchKind::ElseIf, "true", true);
    connectSlot(state, bWrapIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "frogX", ">", "233.0f" }));
    connectBranchSlot(state, bWrapIf, brWrapL, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "frogX", "<", "-233.0f" }));
    connectInsideBranch(state, bWrapIf, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "frogX", "=", "-225.0f" }) });
    connectInsideBranch(state, bWrapIf, brWrapL, { makeBlock(state, "cpp.compound_assign", 0, 0, { "frogX", "=", "225.0f" }) });

    int bHiIf = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bHiIf].branches[0].isInline = true;
    connectSlot(state, bHiIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "frogY", ">", "highestY" }));
    connectInsideBranch(state, bHiIf, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "highestY", "=", "frogY" }) });

    int bCamLerp = makeBlock(state, "cpp.compound_assign", 0, 0, { "cameraY", "=", "0" });
    int bCL      = makeBlock(state, "cpp.val_lerp", 0, 0, { "cameraY", "highestY", "0" });
    connectSlot(state, bCL, 2, makeBlock(state, "cpp.val_clamp", 0, 0, { "deltaTime * 5.0f", "0.0f", "1.0f" }));
    connectSlot(state, bCamLerp, 2, bCL);

    int bNewScore = makeBlock(state, "cpp.var_typed", 0, 0, { "int", "newScore", "0" });
    connectSlot(state, bNewScore, 2, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "int(std::floor(frogY / 100.0f))" }));
    int bScoreIf = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bScoreIf].branches[0].isInline = true;
    connectSlot(state, bScoreIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "newScore", ">", "score" }));
    connectInsideBranch(state, bScoreIf, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "score", "=", "newScore" }) });

    int bFallIf = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bFallIf].branches[0].isInline = true;
    connectSlot(state, bFallIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "frogY", "<", "cameraY - 560.0f" }));
    connectInsideBranch(state, bFallIf, 0, { makeBlock(state, "cpp.call_func", 0, 0, { "ResetGame", "" }) });

    connectInsideSequence(state, fnUpdateFrog, {
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogPreviousY", "=", "frogY" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "previousCameraY", "=", "cameraY" }),
        makeBlock(state, "cpp.var_typed", 0, 0, { "float", "moveDirection", "0.0f" }),
        bIfLeft, bIfRight, bIfPointer, bCrouchIf, bWrapIf, bHiIf, bCamLerp, bNewScore, bScoreIf, bFallIf
    });

    int fnDrawFrog = makeBlock(state, "cpp.func_void", 0, 36.0f, { "DrawFrog", "Texture2D frame0, Texture2D frame1, Texture2D frame2, Texture2D frame3" });
    int bSx = makeBlock(state, "cpp.var_typed", 0, 0, { "float", "screenX", "0" });
    connectSlot(state, bSx, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "233.0f", "+", "frogX" }));
    int bSy    = makeBlock(state, "cpp.var_typed", 0, 0, { "float", "screenY", "0" });
    int bSySub = makeBlock(state, "cpp.val_math_op", 0, 0, { "500.0f", "-", "0" });
    connectSlot(state, bSySub, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "frogY", "-", "cameraY" }));
    connectSlot(state, bSy, 2, bSySub);

    auto makeFrogFrameSwitch = [&](const std::string& xExpr) {
        int animIf = makeBlock(state, "cpp.if", 0, 0);
        state.blocks[animIf].branches[0].isInline = true;
        int brA1 = addExtraBranch(state, animIf, BranchKind::ElseIf, "true", true);
        int brA2 = addExtraBranch(state, animIf, BranchKind::ElseIf, "true", true);
        int brA3 = addExtraBranch(state, animIf, BranchKind::Else, "", true);
        connectSlot(state, animIf, 0, makeBlock(state, "cpp.val_not", 0, 0, { "isCrouching" }));
        connectBranchSlot(state, animIf, brA1, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "crouchTimer", "<", "0.05f" }));
        connectBranchSlot(state, animIf, brA2, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "crouchTimer", "<", "0.10f" }));
        connectInsideBranch(state, animIf, 0,    { makeBlock(state, "raylib.draw_texture_feet_rot", 0, 0, { "frame3", xExpr, "screenY", "4.0f", "frogRotation", "false", "WHITE" }) });
        connectInsideBranch(state, animIf, brA1, { makeBlock(state, "raylib.draw_texture_feet_rot", 0, 0, { "frame0", xExpr, "screenY", "4.0f", "frogRotation", "false", "WHITE" }) });
        connectInsideBranch(state, animIf, brA2, { makeBlock(state, "raylib.draw_texture_feet_rot", 0, 0, { "frame1", xExpr, "screenY", "4.0f", "frogRotation", "false", "WHITE" }) });
        connectInsideBranch(state, animIf, brA3, { makeBlock(state, "raylib.draw_texture_feet_rot", 0, 0, { "frame2", xExpr, "screenY", "4.0f", "frogRotation", "false", "WHITE" }) });
        return animIf;
    };

    int bCloneIf = makeBlock(state, "cpp.if", 0, 0);
    int brCloneL = addExtraBranch(state, bCloneIf, BranchKind::ElseIf, "true", false);
    connectSlot(state, bCloneIf, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "frogX", ">", "200.0f" }));
    connectBranchSlot(state, bCloneIf, brCloneL, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "frogX", "<", "-200.0f" }));
    connectInsideBranch(state, bCloneIf, 0, { makeFrogFrameSwitch("screenX - 466.0f") });
    connectInsideBranch(state, bCloneIf, brCloneL, { makeFrogFrameSwitch("screenX + 466.0f") });
    connectInsideSequence(state, fnDrawFrog, { bSx, bSy, makeFrogFrameSwitch("screenX"), bCloneIf });
    autoPlaceRightOf(state, fnUpdateFrog, fnDrawFrog, 110.0f);

    // ── Tab 3: Platforms (ResetGame top-left, UpdatePlatforms bottom-left, DrawPlatforms top-right) ──
    state.activeTabId = 3;

    int fnReset = makeBlock(state, "cpp.func_void", 48.0f, 36.0f, { "ResetGame", "" });
    connectInsideSequence(state, fnReset, {
        makeBlock(state, "cpp.list_clear", 0, 0, { "platforms" }),
        makeBlock(state, "vfx.clear_particles", 0, 0),
        makeBlock(state, "cpp.list_add", 0, 0, { "platforms", "Platform{    0,  -20,    0,  -20, 560, 0, 0, 1000, 50, 1, 24, 1.0f, 0 }" }),
        makeBlock(state, "cpp.list_add", 0, 0, { "platforms", "Platform{  175,  300,  175,  300, 150, 0, 0,  150,  8, 1, 24, 1.0f, 0 }" }),
        makeBlock(state, "cpp.list_add", 0, 0, { "platforms", "Platform{ -175,  550, -175,  550, 150, 0, 0,  150,  8, 1, 24, 1.0f, 0 }" }),
        makeBlock(state, "cpp.list_add", 0, 0, { "platforms", "Platform{  175,  800,  175,  800, 150, 0, 0,  150,  8, 1, 24, 1.0f, 2 }" }),
        makeBlock(state, "cpp.list_add", 0, 0, { "platforms", "Platform{  200, 1050,  200, 1050, 110, 0, 0,  150,  8, 1, 24, 1.0f, 0 }" }),
        makeBlock(state, "cpp.list_add", 0, 0, { "platforms", "Platform{ -175, 1300, -175, 1300, 180, 0, 0,  150,  8, 1, 20, 1.65f, 1 }" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogX", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogY", "=", "80.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogPreviousY", "=", "80.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedX", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedY", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogRotation", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "isCrouching", "=", "false" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "crouchTimer", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "landedPlatformIndex", "=", "-1" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "cameraY", "=", "470.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "previousCameraY", "=", "470.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "highestY", "=", "470.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "score", "=", "0" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "bouncySound", "=", "false" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "isPaused", "=", "false" })
    });

    int fnUpdatePlats = makeBlock(state, "cpp.func_void", 48.0f, 0.0f, { "UpdatePlatforms", "float deltaTime" });
    int bPlatLoop     = makeBlock(state, "cpp.for_repeat", 0, 0, { "i", "0", "i", "int(platforms.size())", "i" });

    int bSpringA = makeBlock(state, "cpp.var_typed", 0, 0, { "float", "acceleration", "0" });
    connectSlot(state, bSpringA, 2, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "(-platforms[i].stiffness * (platforms[i].positionY - platforms[i].baseY) - platforms[i].damping * platforms[i].velocityY) / platforms[i].mass" }));
    int bVyUpd = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "velocityY", "+=", "0" });
    connectSlot(state, bVyUpd, 4, makeBlock(state, "cpp.val_math_op", 0, 0, { "acceleration", "*", "deltaTime" }));
    int bYUpd = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "positionY", "+=", "0" });
    connectSlot(state, bYUpd, 4, makeBlock(state, "cpp.val_math_op", 0, 0, { "platforms[i].velocityY", "*", "deltaTime" }));

    int bIfMove = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfMove, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platforms[i].type", "==", "2" }));
    int bPhAdd = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "movePhase", "+=", "0" });
    connectSlot(state, bPhAdd, 4, makeBlock(state, "cpp.val_math_op", 0, 0, { "deltaTime", "*", "1.4f" }));
    int bNewPx = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "positionX", "=", "0" });
    connectSlot(state, bNewPx, 4, makeBlock(state, "cpp.val_clamp", 0, 0, { "platforms[i].baseX + std::sin(platforms[i].movePhase) * 145.0f", "-180.0f", "180.0f" }));
    int bRide = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bRide].branches[0].isInline = true;
    int bRideAnd = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "&&", "false" });
    connectSlot(state, bRideAnd, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "isCrouching", "==", "true" }));
    connectSlot(state, bRideAnd, 2, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "landedPlatformIndex", "==", "i" }));
    connectSlot(state, bRide, 0, bRideAnd);
    connectInsideBranch(state, bRide, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "frogX", "+=", "platforms[i].positionX - oldPlatformX" }) });
    connectInsideBranch(state, bIfMove, 0, {
        makeBlock(state, "cpp.var_typed", 0, 0, { "float", "oldPlatformX", "platforms[i].positionX" }),
        bPhAdd, bNewPx, bRide
    });

    int bIfLand = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bIfLand, 0, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "!isCrouching && frogSpeedY <= 10.0f && frogPreviousY >= platforms[i].positionY + 8.0f && frogY <= platforms[i].positionY + 20.0f && std::abs(frogX - platforms[i].positionX) <= platforms[i].width * 0.5f + 24.0f" }));
    int bBouncyFlag = makeBlock(state, "cpp.if", 0, 0);
    connectSlot(state, bBouncyFlag, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platforms[i].type", "==", "1" }));
    connectInsideBranch(state, bBouncyFlag, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "bouncySound", "=", "true" }) });
    int bImp = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "velocityY", "+=", "0" });
    connectSlot(state, bImp, 4, makeBlock(state, "cpp.val_math_op", 0, 0, { "frogSpeedY", "*", "0.4f" }));
    int bSetJump = makeBlock(state, "cpp.compound_assign", 0, 0, { "nextJumpPower", "=", "0" });
    connectSlot(state, bSetJump, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "baseJumpPower", "*", "platforms[i].bounciness" }));
    connectInsideBranch(state, bIfLand, 0, {
        bBouncyFlag,
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogY", "=", "platforms[i].positionY + 11.0f" }),
        bImp,
        makeBlock(state, "cpp.compound_assign", 0, 0, { "frogSpeedY", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "currentFriction", "=", "platforms[i].friction" }),
        bSetJump,
        makeBlock(state, "cpp.compound_assign", 0, 0, { "isCrouching", "=", "true" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "crouchTimer", "=", "0.0f" }),
        makeBlock(state, "cpp.compound_assign", 0, 0, { "landedPlatformIndex", "=", "i" })
    });

    int bIfRecycle = makeBlock(state, "cpp.if", 0, 0);
    int bRecAnd    = makeBlock(state, "cpp.val_logic", 0, 0, { "false", "&&", "false" });
    connectSlot(state, bRecAnd, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "i", ">", "0" }));
    connectSlot(state, bRecAnd, 2, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "platforms[i].positionY", "<", "cameraY - 600.0f" }));
    connectSlot(state, bIfRecycle, 0, bRecAnd);
    int bRx = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "baseX", "=", "0" });
    connectSlot(state, bRx, 4, makeBlock(state, "raylib.val_random", 0, 0, { "-165", "165" }));
    int bRw = makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "width", "=", "0" });
    connectSlot(state, bRw, 4, makeBlock(state, "raylib.val_random", 0, 0, { "105", "195" }));
    int bRoll = makeBlock(state, "cpp.var_typed", 0, 0, { "int", "randomRoll", "0" });
    connectSlot(state, bRoll, 2, makeBlock(state, "raylib.val_random", 0, 0, { "0", "9" }));
    int bTypeIf = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bTypeIf].branches[0].isInline = true;
    int brTM = addExtraBranch(state, bTypeIf, BranchKind::ElseIf, "true", true);
    int brTD = addExtraBranch(state, bTypeIf, BranchKind::Else, "", true);
    connectSlot(state, bTypeIf, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "randomRoll", "==", "0" }));
    connectBranchSlot(state, bTypeIf, brTM, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "randomRoll", "<=", "2" }));
    connectInsideBranch(state, bTypeIf, 0, { makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "type", "=", "1" }) });
    connectInsideBranch(state, bTypeIf, brTM, { makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "type", "=", "2" }) });
    connectInsideBranch(state, bTypeIf, brTD, { makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "type", "=", "0" }) });
    int bBounceIf = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bBounceIf].branches[0].isInline = true;
    int brBDef = addExtraBranch(state, bBounceIf, BranchKind::Else, "", true);
    connectSlot(state, bBounceIf, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platforms[i].type", "==", "1" }));
    connectInsideBranch(state, bBounceIf, 0, { makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "bounciness", "=", "1.65f" }) });
    connectInsideBranch(state, bBounceIf, brBDef, { makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "bounciness", "=", "1.0f" }) });
    connectInsideBranch(state, bIfRecycle, 0, {
        bRx,
        makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "positionX", "=", "platforms[i].baseX" }),
        makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "baseY", "=", "cameraY + 600.0f" }),
        makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "positionY", "=", "platforms[i].baseY" }),
        makeBlock(state, "cpp.list_item_field", 0, 0, { "platforms", "i", "velocityY", "=", "0.0f" }),
        bRw, bRoll, bTypeIf, bBounceIf
    });
    connectInsideSequence(state, bPlatLoop, { bSpringA, bVyUpd, bYUpd, bIfMove, bIfLand, bIfRecycle });
    connectInsideSequence(state, fnUpdatePlats, { bPlatLoop });

    int fnDrawPlats = makeBlock(state, "cpp.func_void", 0, 36.0f, { "DrawPlatforms", "" });
    int bDrawLoop   = makeBlock(state, "cpp.list_foreach", 0, 0, { "platform", "platforms" });
    int bPColIf     = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPColIf].branches[0].isInline = true;
    int brPMovCol = addExtraBranch(state, bPColIf, BranchKind::ElseIf, "true", true);
    connectSlot(state, bPColIf, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platform.type", "==", "1" }));
    connectBranchSlot(state, bPColIf, brPMovCol, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "platform.type", "==", "2" }));
    connectInsideBranch(state, bPColIf, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "platformColor", "=", "bouncyPlatformColor" }) });
    connectInsideBranch(state, bPColIf, brPMovCol, { makeBlock(state, "cpp.compound_assign", 0, 0, { "platformColor", "=", "movingPlatformColor" }) });
    connectInsideSequence(state, bDrawLoop, {
        makeBlock(state, "raylib.var_color", 0, 0, { "platformColor", "defaultPlatformColor" }),
        bPColIf,
        makeBlock(state, "raylib.draw_capsule", 0, 0, { "233.0f + platform.positionX", "500.0f - (platform.positionY - cameraY)", "platform.width", "22.0f", "platformColor" })
    });
    connectInsideSequence(state, fnDrawPlats, { bDrawLoop });

    autoPlaceBelow(state, fnReset, fnUpdatePlats, 64.0f);
    autoPlaceRightOf(state, fnReset, fnDrawPlats, 110.0f);

    // ── Tab 4: Stars (SpawnBackgroundStar top-left, UpdateStars bottom-left, DrawStars right) ──
    state.activeTabId = 4;

    int fnSpawnStar = makeBlock(state, "cpp.func_void", 48.0f, 36.0f, { "SpawnBackgroundStar", "" });
    int bSLayer = makeBlock(state, "cpp.field_assign", 0, 0, { "star", "layer", "=", "0" });
    connectSlot(state, bSLayer, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "2" }));
    int bSX = makeBlock(state, "cpp.field_assign", 0, 0, { "star", "positionX", "=", "0" });
    connectSlot(state, bSX, 3, makeBlock(state, "raylib.val_random", 0, 0, { "8", "458" }));
    int bSY = makeBlock(state, "cpp.field_assign", 0, 0, { "star", "positionY", "=", "0" });
    connectSlot(state, bSY, 3, makeBlock(state, "raylib.val_random", 0, 0, { "0", "1000" }));
    int bSLayerCfg = makeBlock(state, "cpp.if", 0, 0);
    int brSLMid    = addExtraBranch(state, bSLayerCfg, BranchKind::ElseIf, "true", false);
    int brSLTop    = addExtraBranch(state, bSLayerCfg, BranchKind::Else, "", false);
    connectSlot(state, bSLayerCfg, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "star.layer", "==", "0" }));
    connectBranchSlot(state, bSLayerCfg, brSLMid, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "star.layer", "==", "1" }));
    connectInsideBranch(state, bSLayerCfg, 0, {
        makeBlock(state, "cpp.field_assign", 0, 0, { "star", "size", "=", "4.0f" }),
        makeBlock(state, "cpp.field_assign", 0, 0, { "star", "speed", "=", "14.0f" })
    });
    connectInsideBranch(state, bSLayerCfg, brSLMid, {
        makeBlock(state, "cpp.field_assign", 0, 0, { "star", "size", "=", "3.0f" }),
        makeBlock(state, "cpp.field_assign", 0, 0, { "star", "speed", "=", "32.0f" })
    });
    connectInsideBranch(state, bSLayerCfg, brSLTop, {
        makeBlock(state, "cpp.field_assign", 0, 0, { "star", "size", "=", "2.0f" }),
        makeBlock(state, "cpp.field_assign", 0, 0, { "star", "speed", "=", "62.0f" })
    });
    connectInsideSequence(state, fnSpawnStar, {
        makeBlock(state, "cpp.var_of_type", 0, 0, { "BackgroundStar", "star", "{}" }),
        bSLayer, bSX, bSY, bSLayerCfg,
        makeBlock(state, "cpp.list_add", 0, 0, { "stars", "star" })
    });

    int fnUpdateStars = makeBlock(state, "cpp.func_void", 48.0f, 0.0f, { "UpdateStars", "float deltaTime" });
    int bCamMove      = makeBlock(state, "cpp.var_typed", 0, 0, { "float", "cameraDeltaY", "0" });
    connectSlot(state, bCamMove, 2, makeBlock(state, "cpp.val_math_op", 0, 0, { "cameraY", "-", "previousCameraY" }));
    int bStarLoop = makeBlock(state, "cpp.list_foreach", 0, 0, { "star", "stars" });
    int bPF       = makeBlock(state, "cpp.if", 0, 0);
    state.blocks[bPF].branches[0].isInline = true;
    int brPF2 = addExtraBranch(state, bPF, BranchKind::ElseIf, "true", true);
    connectSlot(state, bPF, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "star.layer", "==", "1" }));
    connectBranchSlot(state, bPF, brPF2, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "star.layer", "==", "2" }));
    connectInsideBranch(state, bPF, 0, { makeBlock(state, "cpp.compound_assign", 0, 0, { "parallaxFactor", "=", "0.42f" }) });
    connectInsideBranch(state, bPF, brPF2, { makeBlock(state, "cpp.compound_assign", 0, 0, { "parallaxFactor", "=", "0.78f" }) });
    int bStarFall = makeBlock(state, "cpp.field_assign", 0, 0, { "star", "positionY", "+=", "0" });
    connectSlot(state, bStarFall, 3, makeBlock(state, "cpp.val_custom_expr", 0, 0, { "star.speed * deltaTime + cameraDeltaY * parallaxFactor" }));
    int bStarWrap = makeBlock(state, "cpp.if", 0, 0);
    int bStarRx   = makeBlock(state, "cpp.field_assign", 0, 0, { "star", "positionX", "=", "0" });
    connectSlot(state, bStarRx, 3, makeBlock(state, "raylib.val_random", 0, 0, { "8", "458" }));
    connectSlot(state, bStarWrap, 0, makeBlock(state, "cpp.val_compare_ord", 0, 0, { "star.positionY", ">", "1020.0f" }));
    connectInsideBranch(state, bStarWrap, 0, { makeBlock(state, "cpp.field_assign", 0, 0, { "star", "positionY", "=", "-20.0f" }), bStarRx });
    connectInsideSequence(state, bStarLoop, { makeBlock(state, "cpp.var_typed", 0, 0, { "float", "parallaxFactor", "0.18f" }), bPF, bStarFall, bStarWrap });
    connectInsideSequence(state, fnUpdateStars, {
        bCamMove,
        makeBlock(state, "vfx.shift_particles", 0, 0, { "0.0f", "cameraDeltaY" }),
        bStarLoop
    });

    int fnDrawStars = makeBlock(state, "cpp.func_void", 0, 36.0f, { "DrawStars", "" });
    int bDSLoop     = makeBlock(state, "cpp.list_foreach", 0, 0, { "star", "stars" });
    int bDSIf       = makeBlock(state, "cpp.if", 0, 0);
    int brDSMid     = addExtraBranch(state, bDSIf, BranchKind::ElseIf, "true", false);
    int brDSTop     = addExtraBranch(state, bDSIf, BranchKind::Else, "", false);
    connectSlot(state, bDSIf, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "star.layer", "==", "0" }));
    connectBranchSlot(state, bDSIf, brDSMid, 0, makeBlock(state, "cpp.val_compare_eq", 0, 0, { "star.layer", "==", "1" }));

    auto makeFadedStarCircle = [&](const char* radiusExpr, const char* colorVar, const char* alphaExpr) {
        int circle = makeBlock(state, "raylib.draw_circle", 0, 0, { "star.positionX", "star.positionY", radiusExpr, colorVar });
        connectSlot(state, circle, 3, makeBlock(state, "raylib.val_color_fade", 0, 0, { colorVar, alphaExpr }));
        return circle;
    };
    connectInsideBranch(state, bDSIf, 0, {
        makeFadedStarCircle("star.size * 3.0f", "starDeepColor", "0.14f"),
        makeFadedStarCircle("star.size * 1.8f", "starDeepColor", "0.28f"),
        makeFadedStarCircle("star.size * 0.9f", "starDeepColor", "0.52f")
    });
    connectInsideBranch(state, bDSIf, brDSMid, {
        makeFadedStarCircle("star.size * 2.0f", "starMidColor", "0.22f"),
        makeFadedStarCircle("star.size",        "starMidColor", "0.78f")
    });
    connectInsideBranch(state, bDSIf, brDSTop, {
        makeFadedStarCircle("star.size * 1.4f", "starCyanColor", "0.30f"),
        makeBlock(state, "raylib.draw_circle", 0, 0, { "star.positionX", "star.positionY", "star.size", "starCyanColor" })
    });
    connectInsideSequence(state, bDSLoop, { bDSIf });
    connectInsideSequence(state, fnDrawStars, { bDSLoop });

    autoPlaceBelow(state, fnSpawnStar, fnUpdateStars, 64.0f);
    autoPlaceRightOf(state, fnSpawnStar, fnDrawStars, 110.0f);

    state.activeTabId = 0;
    state.camera.x    = state.tabs[0].cameraX;
    state.camera.y    = state.tabs[0].cameraY;
    state.camera.zoom = state.tabs[0].zoom;
    layoutAllBlocks(state);
    if (!areStarterAssetsPresent(false, true))
        startStarterAssetsDownload(state.setupDownload, kStarterAssetsZipUrl, findAppRootDir() / "Your Project" / "assets");
}

#pragma endregion