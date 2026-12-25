// Tutorial.cpp : Tab-aware, self-healing 33-step walkthrough with gentle spotlight highlights & auto-folded sidebar focus

#include "Tutorial.h"
#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include "Localization.h"
#include "ProjectIO.h"
#include "Settings.h"
#include "StarterGame.h"
#include <algorithm>
#include <imgui_internal.h>
#include <string>
#include <vector>

#pragma region Graph Detection Helpers

static bool isRectValid(const ImVec4& rect)
{
    return rect.z > rect.x + 2.0f && rect.w > rect.y + 2.0f;
}

static ImVec4 padRect(const ImVec4& rect, float padding)
{
    return ImVec4(rect.x - padding, rect.y - padding, rect.z + padding, rect.w + padding);
}

static std::vector<const Block*> findBlocksByTemplate(const EditorState& state, const std::string& templateId)
{
    std::vector<const Block*> result;
    for (int id : state.zOrder)
    {
        if (const Block* block = findBlock(state, id); block && block->templateId == templateId)
            result.push_back(block);
    }
    return result;
}

static const Block* findFirstBlock(const EditorState& state, const std::string& templateId)
{
    for (int id : state.zOrder)
    {
        if (const Block* block = findBlock(state, id); block && block->templateId == templateId)
            return block;
    }
    return nullptr;
}

static bool isChainContaining(const EditorState& state, int startId, const std::string& targetTemplateId)
{
    int currentId = startId;
    int maxSteps  = int(state.blocks.size()) + 1;
    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, currentId);
        if (!block)
            break;
        if (block->templateId == targetTemplateId)
            return true;
        currentId = block->nextId;
    }
    return false;
}

static bool isInsideContainer(const EditorState& state, const std::string& containerTemplateId,
    const std::string& childTemplateId)
{
    for (const Block* container : findBlocksByTemplate(state, containerTemplateId))
    {
        if (!container->branches.empty() && isChainContaining(state, container->branches[0].firstChildId, childTemplateId))
            return true;
    }
    return false;
}

static bool isBeforeInLaunch(const EditorState& state, const std::string& firstId, const std::string& secondId)
{
    const Block* launch = findFirstBlock(state, "cpp.on_launch");
    if (!launch)
        return false;

    bool seenFirst = false;
    int currentId  = launch->nextId;
    int maxSteps   = int(state.blocks.size()) + 1;
    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, currentId);
        if (!block)
            break;
        if (block->templateId == firstId)
            seenFirst = true;
        else if (block->templateId == secondId)
            return seenFirst;
        currentId = block->nextId;
    }
    return false;
}

static std::vector<const Block*> getVarsBeforeGameWindow(const EditorState& state)
{
    std::vector<const Block*> vars;
    const Block* launch = findFirstBlock(state, "cpp.on_launch");
    if (!launch)
        return vars;

    int currentId = launch->nextId;
    int maxSteps  = int(state.blocks.size()) + 1;
    for (int step = 0; currentId != -1 && step < maxSteps; step++)
    {
        const Block* block = findBlock(state, currentId);
        if (!block)
            break;
        if (block->templateId == "easy_raylib.create_window")
            break;
        if (block->templateId == "cpp.var_typed" && block->slots.size() >= 2 && !block->slots[1].literal.empty())
            vars.push_back(block);
        currentId = block->nextId;
    }
    return vars;
}

static bool slotMatchesName(const EditorState& state, const ArgumentSlot& slot, const std::string& expectedName)
{
    if (expectedName.empty())
        return false;
    if (slot.reporterBlockId != -1)
    {
        const Block* reporter = findBlock(state, slot.reporterBlockId);
        return reporter && reporter->templateId == "builtin.var_get" &&
               !reporter->slots.empty() && reporter->slots[0].literal == expectedName;
    }
    return slot.literal == expectedName;
}

static bool isDrawCircleEdited(const EditorState& state)
{
    const Block* circle = findFirstBlock(state, "raylib.draw_circle");
    if (!circle || circle->slots.size() < 4)
        return false;
    return circle->slots[0].literal != "400" || circle->slots[0].reporterBlockId != -1 ||
           circle->slots[1].literal != "225" || circle->slots[1].reporterBlockId != -1 ||
           circle->slots[2].literal != "40"  || circle->slots[2].reporterBlockId != -1 ||
           circle->slots[3].literal != "MAGENTA" || circle->slots[3].reporterBlockId != -1;
}

static const Block* findIfWithKeyDown(const EditorState& state)
{
    for (const Block* ifBlock : findBlocksByTemplate(state, "cpp.if"))
    {
        if (!ifBlock->slots.empty() && ifBlock->slots[0].reporterBlockId != -1)
        {
            if (const Block* reporter = findBlock(state, ifBlock->slots[0].reporterBlockId);
                reporter && reporter->templateId == "raylib.val_key_down")
            {
                return ifBlock;
            }
        }
    }
    return nullptr;
}

static bool hasIfWithKeyAndOperator(const EditorState& state, const char* keyA, const char* keyB, const char* op)
{
    for (const Block* ifBlock : findBlocksByTemplate(state, "cpp.if"))
    {
        if (ifBlock->slots.empty() || ifBlock->slots[0].reporterBlockId == -1 || ifBlock->branches.empty())
            continue;
        const Block* reporter = findBlock(state, ifBlock->slots[0].reporterBlockId);
        if (!reporter || reporter->templateId != "raylib.val_key_down" || reporter->slots.empty())
            continue;
        const std::string& key = reporter->slots[0].literal;
        if (key != keyA && key != keyB)
            continue;

        int childId  = ifBlock->branches[0].firstChildId;
        int maxSteps = int(state.blocks.size()) + 1;
        for (int step = 0; childId != -1 && step < maxSteps; step++)
        {
            const Block* child = findBlock(state, childId);
            if (!child)
                break;
            if (child->templateId == "cpp.compound_assign" && child->slots.size() >= 2 &&
                (!op || child->slots[1].literal == op))
            {
                return true;
            }
            childId = child->nextId;
        }
    }
    return false;
}

static const Block* findFirstTextureDraw(const EditorState& state)
{
    if (const Block* flip = findFirstBlock(state, "raylib.draw_texture_flip")) return flip;
    if (const Block* plain = findFirstBlock(state, "raylib.draw_texture"))     return plain;
    return findFirstBlock(state, "raylib.draw_texture_ex");
}

static std::string findLoadedTextureVarName(const EditorState& state)
{
    if (const Block* tex = findFirstBlock(state, "raylib.load_texture"); tex && !tex->slots.empty())
        return tex->slots[0].literal;
    return "sprite";
}

static std::string getTabDisplayName(const EditorState& state, int tabId)
{
    if (const ScriptTab* tab = findTabById(state, tabId))
        return tab->name;
    return translateText(state, "tab.main", "Main");
}

static ImVec4 getBlockScreenRect(const EditorState& state, const Block& block)
{
    float scale = effectiveZoom(state);
    ImVec2 minScreen = worldToScreen(block.rect.x, block.rect.y, state);
    return ImVec4(minScreen.x, minScreen.y, minScreen.x + block.rect.w * scale, minScreen.y + block.rect.h * scale);
}

static ImVec4 getBlockSlotScreenRect(const EditorState& state, const Block& block, int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= int(block.slotLocalRects.size()))
        return getBlockScreenRect(state, block);

    float scale = effectiveZoom(state);
    const SDL_FRect& local = block.slotLocalRects[slotIndex];
    ImVec2 rowOrigin = worldToScreen(block.rect.x, block.rect.y, state);
    return ImVec4(
        rowOrigin.x + local.x * scale,
        rowOrigin.y + local.y * scale,
        rowOrigin.x + (local.x + local.w) * scale,
        rowOrigin.y + (local.y + local.h) * scale
    );
}

static ImVec4 clampRectToCanvas(const EditorState& state, const ImVec4& rect)
{
    const ImVec4& canvas = state.tutorial.canvasRect;
    if (!isRectValid(canvas))
        return rect;
    ImVec4 clipped(
        std::max(rect.x, canvas.x),
        std::max(rect.y, canvas.y),
        std::min(rect.z, canvas.z),
        std::min(rect.w, canvas.w)
    );
    return isRectValid(clipped) ? clipped : canvas;
}

static ImVec4 resolveTemplateHighlightRect(const EditorState& state)
{
    return isRectValid(state.tutorial.highlightTemplateRect)
        ? state.tutorial.highlightTemplateRect
        : state.interaction.templatePaneRect;
}

static void drawSimpleSpotlight(ImDrawList* drawList, const ImVec2& displayPos, const ImVec2& displaySize,
    const ImVec4& hole, ImU32 dimColor, ImU32 accentColor, bool hasHole, float dpiScale)
{
    if (!hasHole || !isRectValid(hole))
    {
        drawList->AddRectFilled(displayPos, ImVec2(displayPos.x + displaySize.x, displayPos.y + displaySize.y), dimColor);
        return;
    }

    float x0 = displayPos.x, y0 = displayPos.y;
    float x1 = x0 + displaySize.x, y1 = y0 + displaySize.y;
    float hx0 = std::clamp(hole.x, x0, x1), hy0 = std::clamp(hole.y, y0, y1);
    float hx1 = std::clamp(hole.z, x0, x1), hy1 = std::clamp(hole.w, y0, y1);

    if (hy0 > y0) drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, hy0), dimColor);
    if (hy1 < y1) drawList->AddRectFilled(ImVec2(x0, hy1), ImVec2(x1, y1), dimColor);
    if (hx0 > x0) drawList->AddRectFilled(ImVec2(x0, hy0), ImVec2(hx0, hy1), dimColor);
    if (hx1 < x1) drawList->AddRectFilled(ImVec2(hx1, hy0), ImVec2(x1, hy1), dimColor);

    drawList->AddRect(ImVec2(hx0, hy0), ImVec2(hx1, hy1), accentColor, 5.0f * dpiScale, 0, 2.5f * dpiScale);
}

static int computeFirstIncompleteStep(const EditorState& state)
{
    if (!state.tutorial.milestoneDone[0]) return 0;

    const Block* launch = findFirstBlock(state, "cpp.on_launch");
    bool hasWindowBlock = findFirstBlock(state, "easy_raylib.create_window") != nullptr;
    bool windowAttached = launch && isChainContaining(state, launch->nextId, "easy_raylib.create_window");
    if (!windowAttached)
    {
        if (!hasWindowBlock && state.sidebar.activePackFilter != "easy_raylib")
            return 1;
        return 2;
    }
    if (!state.tutorial.milestoneDone[3]) return 3;

    bool hasCircle       = findFirstBlock(state, "raylib.draw_circle") != nullptr;
    bool circleInWindow  = isInsideContainer(state, "easy_raylib.create_window", "raylib.draw_circle");
    if (!circleInWindow)
    {
        if (!hasCircle && state.sidebar.activePackFilter != "raylib" &&
            !containsIgnoreCase(state.sidebar.templateSearch, "circle"))
        {
            return 4;
        }
        return 5;
    }
    if (!state.tutorial.milestoneDone[6] && !isDrawCircleEdited(state)) return 6;
    if (!state.tutorial.milestoneDone[7]) return 7;

    auto topVars = getVarsBeforeGameWindow(state);
    if (topVars.empty())
    {
        if (!findFirstBlock(state, "cpp.var_typed") && state.sidebar.activePackFilter != "cpp")
            return 8;
        return 9;
    }
    std::string varX = topVars[0]->slots[1].literal;
    const Block* circle = findFirstBlock(state, "raylib.draw_circle");
    if (!circle || circle->slots.empty() || !slotMatchesName(state, circle->slots[0], varX))
        return 10;

    bool hasAssign = findFirstBlock(state, "cpp.compound_assign") != nullptr;
    bool assignInLoopOrIf = isInsideContainer(state, "easy_raylib.create_window", "cpp.compound_assign") ||
                            isInsideContainer(state, "cpp.if", "cpp.compound_assign");
    if (!assignInLoopOrIf)
        return 11;
    if (!state.tutorial.milestoneDone[12]) return 12;

    bool hasIfInLoopOrFunc = isInsideContainer(state, "easy_raylib.create_window", "cpp.if") ||
                             isInsideContainer(state, "cpp.func_void", "cpp.if");
    if (!hasIfInLoopOrFunc) return 13;
    if (!findIfWithKeyDown(state)) return 14;
    if (hasAssign && !isInsideContainer(state, "cpp.if", "cpp.compound_assign")) return 15;
    if (!state.tutorial.milestoneDone[16] && !hasIfWithKeyAndOperator(state, "KEY_D", "KEY_RIGHT", "+="))
        return 16;
    if (!state.tutorial.milestoneDone[17]) return 17;
    if (!state.tutorial.milestoneDone[18] && int(findBlocksByTemplate(state, "cpp.if").size()) < 2)
        return 18;
    if (int(topVars.size()) < 2 && !state.tutorial.milestoneDone[19])
        return 19;
    if (int(topVars.size()) >= 2 && circle && circle->slots.size() >= 2 &&
        !slotMatchesName(state, circle->slots[1], topVars[1]->slots[1].literal) &&
        !state.tutorial.milestoneDone[20])
    {
        return 20;
    }
    if (!state.tutorial.milestoneDone[21] && int(findBlocksByTemplate(state, "cpp.if").size()) < 4)
        return 21;
    if (!state.tutorial.milestoneDone[22]) return 22;
    if (int(state.tabs.size()) < 2 && !state.tutorial.milestoneDone[23]) return 23;
    if (!findFirstBlock(state, "cpp.func_void") && !state.tutorial.milestoneDone[24]) return 24;
    if (!isInsideContainer(state, "cpp.func_void", "cpp.if") && !state.tutorial.milestoneDone[25]) return 25;
    if (!isInsideContainer(state, "easy_raylib.create_window", "cpp.call_func") && !state.tutorial.milestoneDone[26]) return 26;
    if (!isBeforeInLaunch(state, "raylib.load_texture", "easy_raylib.create_window")) return 27;

    const Block* loadTex = findFirstBlock(state, "raylib.load_texture");
    if (!loadTex || loadTex->slots.size() < 2 || !containsIgnoreCase(loadTex->slots[1].literal, "kitty_0.png"))
        return 28;
    if (!findFirstTextureDraw(state) || !isInsideContainer(state, "easy_raylib.create_window", findFirstTextureDraw(state)->templateId))
        return 29;

    const Block* drawTex = findFirstTextureDraw(state);
    std::string texVar = findLoadedTextureVarName(state);
    std::string varY   = (topVars.size() >= 2) ? topVars[1]->slots[1].literal : "";
    if (!drawTex || drawTex->slots.size() < 3 ||
        !slotMatchesName(state, drawTex->slots[0], texVar) ||
        !slotMatchesName(state, drawTex->slots[1], varX) ||
        (!varY.empty() && !slotMatchesName(state, drawTex->slots[2], varY)))
    {
        return 30;
    }
    if (!state.tutorial.milestoneDone[31]) return 31;
    return 32;
}

#pragma endregion

#pragma region Public Lifecycle & Step Rendering

void startInteractiveTutorial(EditorState& state)
{
    ensureStarterAssetsExtracted(); // Guarantees Your Project/assets/kitty_0.png is ready on disk
    createNewBlankProject(state);

    state.tutorial.active              = true;
    state.tutorial.step                = 0;
    state.tutorial.lastPositionedStep  = -1;
    state.tutorial.stepRunBaseline     = state.tutorial.runCount;
    state.tutorial.highlightTabId      = -1;
    state.tutorial.highlightTabRect    = {};
    state.tutorial.highlightTemplateId.clear();
    state.tutorial.previousHighlightTemplateId.clear();
    state.tutorial.highlightTemplateRect = {};
    for (bool& done : state.tutorial.milestoneDone)
        done = false;
}

void stopInteractiveTutorial(EditorState& state, bool markCompleted)
{
    state.tutorial.active         = false;
    state.tutorial.highlightTabId = -1;
    state.tutorial.highlightTemplateId.clear();
    state.tutorial.previousHighlightTemplateId.clear();
    state.tutorial.highlightTemplateRect = {};
    if (markCompleted && !state.settings.tutorialCompleted)
    {
        state.settings.tutorialCompleted = true;
        saveAppSettings(state);
    }
}

void drawInteractiveTutorial(EditorState& state)
{
    if (!state.tutorial.active)
        return;

    constexpr int kTotalSteps = 33;
    bool notDragging = (state.interaction.draggedBlockId == -1);
    bool notEditing  = (state.textEdit.editingBlockId == -1);

    // Record completed Run checks immediately when a build succeeds
    if (state.tutorial.runCount > state.tutorial.stepRunBaseline)
    {
        int activeStep = state.tutorial.step;
        if (activeStep == 3 || activeStep == 7 || activeStep == 12 ||
            activeStep == 17 || activeStep == 22 || activeStep == 31)
        {
            state.tutorial.milestoneDone[activeStep] = true;
        }
        state.tutorial.stepRunBaseline = state.tutorial.runCount;
    }

    // Re-evaluate live state whenever the user is not mid-drag or mid-edit (self-heals wrong pack/order/tab!)
    if (notDragging && notEditing)
    {
        int previousStep    = state.tutorial.step;
        state.tutorial.step = std::clamp(computeFirstIncompleteStep(state), 0, kTotalSteps - 1);
        if (state.tutorial.step != previousStep)
            state.tutorial.stepRunBaseline = state.tutorial.runCount;
    }

    int step = std::clamp(state.tutorial.step, 0, kTotalSteps - 1);

    enum class CardCorner { Center, BottomRight, BottomLeft };
    CardCorner corner = CardCorner::BottomRight;
    bool hasHole      = true;
    ImVec4 hole{};
    state.tutorial.highlightTabId = -1;
    state.tutorial.highlightTemplateId.clear();

    const char* titleText = "";
    std::string bodyText;

    auto focusBlockOrItsTab = [&](const Block* block, int slotIndex, const char* key, const char* fallback,
                                  const std::vector<std::string>& args = {})
    {
        if (!block)
        {
            hole     = state.tutorial.canvasRect;
            bodyText = args.empty() ? translateText(state, key, fallback)
                                    : buildBlockCode(translateText(state, key, fallback), args);
            return;
        }
        if (block->tabId != state.activeTabId)
        {
            state.tutorial.highlightTabId = block->tabId;
            hole = isRectValid(state.tutorial.highlightTabRect)
                ? padRect(state.tutorial.highlightTabRect, 3.0f)
                : state.tutorial.scriptTabBarRect;
            bodyText = buildBlockCode(
                translateText(state, "tut.switch_tab", "Switch back to the '{}' tab in the highlighted bar."),
                { getTabDisplayName(state, block->tabId) }
            );
            return;
        }
        hole = (slotIndex >= 0)
            ? clampRectToCanvas(state, padRect(getBlockSlotScreenRect(state, *block, slotIndex), 5.0f))
            : clampRectToCanvas(state, padRect(getBlockScreenRect(state, *block), 6.0f));
        bodyText = args.empty() ? translateText(state, key, fallback)
                                : buildBlockCode(translateText(state, key, fallback), args);
    };

    auto focusPackOrTemplateCard = [&](const char* requiredPack, const char* templateId,
                                       const char* packKey, const char* packFallback,
                                       const char* dragKey, const char* dragFallback)
    {
        if (state.sidebar.activePackFilter != requiredPack)
        {
            hole     = state.tutorial.packFilterRect;
            bodyText = translateText(state, packKey, packFallback);
        }
        else
        {
            state.tutorial.highlightTemplateId = templateId;
            hole     = resolveTemplateHighlightRect(state);
            bodyText = translateText(state, dragKey, dragFallback);
        }
    };

    auto topVars        = getVarsBeforeGameWindow(state);
    std::string varX    = !topVars.empty() ? topVars[0]->slots[1].literal : "x";
    std::string varY    = (topVars.size() >= 2) ? topVars[1]->slots[1].literal : "y";
    const Block* launch = findFirstBlock(state, "cpp.on_launch");
    const Block* winBlk = findFirstBlock(state, "easy_raylib.create_window");
    const Block* circle = findFirstBlock(state, "raylib.draw_circle");

    switch (step)
    {
    case 0:
        hasHole   = false;
        corner    = CardCorner::Center;
        titleText = translateText(state, "tut.s0.title", "Interactive Guide");
        bodyText  = translateText(state, "tut.s0.body",
            "In this guide, you will build a playable C++ game step by step.\n"
            "You will open a window, add WASD movement, organize code into tabs and functions, and draw a cat sprite.\n"
            "Every step checks your blocks automatically.");
        break;
    case 1:
        hole      = state.tutorial.packFilterRect;
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s1.title", "1. Select Easy Raylib");
        bodyText  = translateText(state, "tut.s1.body",
            "Click 'Easy Raylib' in the highlighted bar.\n"
            "This pack provides a simple block that creates a game window.");
        break;
    case 2:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s2.title", "2. Add GameWindow");
        if (!winBlk)
            focusPackOrTemplateCard("easy_raylib", "easy_raylib.create_window",
                "tut.s1.body", "Click 'Easy Raylib' in the highlighted bar.",
                "tut.s2.drag", "Drag the highlighted GameWindow block onto the Canvas.");
        else
            focusBlockOrItsTab(launch, -1, "tut.s2.snap",
                "Snap GameWindow directly under the highlighted 'On launch' block.");
        break;
    case 3:
        hole      = state.tutorial.runButtonRect;
        corner    = CardCorner::BottomLeft;
        titleText = translateText(state, "tut.s3.title", "3. Run Your Window");
        bodyText  = translateText(state, "tut.s3.body",
            "Click Run (or press F5) to build and open the window.\n"
            "If asked to install the compiler or Raylib, click Download once.\n"
            "Close the game window when ready.");
        break;
    case 4:
        hole      = state.tutorial.packFilterRect;
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s4.title", "4. Select Raylib");
        bodyText  = translateText(state, "tut.s4.body",
            "Click 'Raylib' in the highlighted bar to view drawing blocks.");
        break;
    case 5:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s5.title", "5. Draw a Circle");
        if (!circle)
            focusPackOrTemplateCard("raylib", "raylib.draw_circle",
                "tut.s4.body", "Click 'Raylib' in the highlighted bar.",
                "tut.s5.drag", "Drag the highlighted DrawCircle block onto the Canvas.");
        else
            focusBlockOrItsTab(winBlk, -1, "tut.s5.place",
                "Drop DrawCircle inside the mouth of GameWindow.\n"
                "Blocks inside GameWindow run on every frame.");
        break;
    case 6:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s6.title", "6. Edit a Value");
        focusBlockOrItsTab(circle, 3, "tut.s6.body",
            "Click the highlighted color (or any number inside DrawCircle) and change it.\n"
            "Numbers open a keypad.\n"
            "Colors open presets and a color picker.");
        break;
    case 7:
        hole      = state.tutorial.runButtonRect;
        corner    = CardCorner::BottomLeft;
        titleText = translateText(state, "tut.s7.title", "7. Check Your Change");
        bodyText  = translateText(state, "tut.s7.body",
            "Click Run (F5) to verify your updated circle appears.");
        break;
    case 8:
        hole      = state.tutorial.packFilterRect;
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s8.title", "8. Select C++ Core");
        bodyText  = translateText(state, "tut.s8.body",
            "Click 'C++ Core' in the highlighted bar to show variable and logic blocks.");
        break;
    case 9:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s9.title", "9. Create Variable X");
        if (!findFirstBlock(state, "cpp.var_typed"))
            focusPackOrTemplateCard("cpp", "cpp.var_typed",
                "tut.s8.body", "Click 'C++ Core' in the highlighted bar.",
                "tut.s9.drag", "Drag the highlighted variable block (float x = 400;) onto the Canvas.");
        else
            focusBlockOrItsTab(launch, -1, "tut.s9.place",
                "Snap the variable block between 'On launch' and 'GameWindow'.\n"
                "Placing it above the loop ensures it is created only once.");
        break;
    case 10:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s10.title", "10. Connect X to DrawCircle");
        focusBlockOrItsTab(circle, 0, "tut.s10.body",
            "Click DrawCircle's first value (X position).\n"
            "Replace it with '{}' so the circle uses your variable.", { varX });
        break;
    case 11:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s11.title", "11. Update X Every Frame");
        if (!findFirstBlock(state, "cpp.compound_assign"))
            focusPackOrTemplateCard("cpp", "cpp.compound_assign",
                "tut.s8.body", "Click 'C++ Core' in the highlighted bar.",
                "tut.s11.drag", "Drag the highlighted update block (x += 5;) onto the Canvas.");
        else
            focusBlockOrItsTab(winBlk, -1, "tut.s11.place",
                "Drop the update block inside GameWindow, below DrawCircle.");
        break;
    case 12:
        hole      = state.tutorial.runButtonRect;
        corner    = CardCorner::BottomLeft;
        titleText = translateText(state, "tut.s12.title", "12. Test Movement");
        bodyText  = translateText(state, "tut.s12.body",
            "Click Run (F5).\n"
            "The circle now moves right on every frame.");
        break;
    case 13:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s13.title", "13. Add an 'if' Block");
        if (!findFirstBlock(state, "cpp.if"))
            focusPackOrTemplateCard("cpp", "cpp.if",
                "tut.s8.body", "Click 'C++ Core' in the highlighted bar.",
                "tut.s13.drag", "Drag the highlighted 'if' block onto the Canvas.");
        else
            focusBlockOrItsTab(winBlk, -1, "tut.s13.place",
                "Drop the 'if' block inside GameWindow.");
        break;
    case 14:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s14.title", "14. Add Keyboard Input");
        if (!findFirstBlock(state, "raylib.val_key_down"))
            focusPackOrTemplateCard("raylib", "raylib.val_key_down",
                "tut.s4.body", "Click 'Raylib' in the highlighted bar.",
                "tut.s14.drag", "Drag the highlighted IsKeyDown block onto the Canvas.");
        else
            focusBlockOrItsTab(findFirstBlock(state, "cpp.if"), 0, "tut.s14.place",
                "Drop IsKeyDown into the hexagonal condition slot of the 'if' block.");
        break;
    case 15:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s15.title", "15. Move Update Inside 'if'");
        focusBlockOrItsTab(findFirstBlock(state, "cpp.compound_assign"), -1, "tut.s15.body",
            "Move the highlighted update block inside the 'if' block.\n"
            "To lift one block from the middle of a stack:\n"
            "- Double-click and drag it, or\n"
            "- Right-click it and choose 'Pull Out (1 Block)'.");
        break;
    case 16:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s16.title", "16. Pick Key D (Right)");
        if (const Block* ifKey = findIfWithKeyDown(state); ifKey && ifKey->slots[0].reporterBlockId != -1)
            focusBlockOrItsTab(findBlock(state, ifKey->slots[0].reporterBlockId), 0, "tut.s16.body",
                "Click the key dropdown inside IsKeyDown.\n"
                "Choose KEY_D (or KEY_RIGHT) so the circle moves right when pressed.");
        else
            focusBlockOrItsTab(findFirstBlock(state, "cpp.if"), 0, "tut.s16.body",
                "Choose KEY_D inside IsKeyDown.");
        break;
    case 17:
        hole      = state.tutorial.runButtonRect;
        corner    = CardCorner::BottomLeft;
        titleText = translateText(state, "tut.s17.title", "17. Test Pressing D");
        bodyText  = translateText(state, "tut.s17.body",
            "Click Run (F5).\n"
            "Hold D to move the circle right.");
        break;
    case 18:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s18.title", "18. Duplicate for Left (A)");
        focusBlockOrItsTab(findFirstBlock(state, "cpp.if"), -1, "tut.s18.body",
            "Right-click the 'if' block and choose 'Duplicate Stack' (or press Ctrl+Shift+D).\n"
            "Place the copy under the first 'if' block.\n"
            "Change its key to KEY_A and change '+=' to '-='.");
        break;
    case 19:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s19.title", "19. Create Variable Y");
        if (int(findBlocksByTemplate(state, "cpp.var_typed").size()) < 2)
            focusPackOrTemplateCard("cpp", "cpp.var_typed",
                "tut.s8.body", "Click 'C++ Core' in the highlighted bar.",
                "tut.s19.drag", "Drag a second variable block onto the Canvas.\nRename it to 'y' and set its value to 225.");
        else
            focusBlockOrItsTab(launch, -1, "tut.s19.place",
                "Snap the 'y' variable between 'On launch' and 'GameWindow'.\nMake sure its name is 'y' and value is 225.");
        break;
    case 20:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s20.title", "20. Connect Y to DrawCircle");
        focusBlockOrItsTab(circle, 1, "tut.s20.body",
            "Click DrawCircle's second value (Y position).\n"
            "Replace it with '{}'.", { varY });
        break;
    case 21:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s21.title", "21. Add Up (W) and Down (S)");
        focusBlockOrItsTab(findFirstBlock(state, "cpp.if"), -1, "tut.s21.body",
            "Duplicate your 'if' block two more times.\n"
            "For Up: choose KEY_W and update '{}' with '-='.\n"
            "For Down: choose KEY_S and update '{}' with '+='.", { varY, varY });
        break;
    case 22:
        hole      = state.tutorial.runButtonRect;
        corner    = CardCorner::BottomLeft;
        titleText = translateText(state, "tut.s22.title", "22. Test Full WASD");
        bodyText  = translateText(state, "tut.s22.body",
            "Click Run (F5).\n"
            "Hold W, A, S, or D to move in all four directions.");
        break;
    case 23:
        hole      = state.tutorial.scriptTabBarRect;
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s23.title", "23. Add a Script Tab");
        bodyText  = translateText(state, "tut.s23.body",
            "Click '+' in the highlighted bar to create a second tab.\n"
            "Double-click the new tab name and rename it to 'Player'.");
        break;
    case 24:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s24.title", "24. Create a Function");
        focusPackOrTemplateCard("cpp", "cpp.func_void",
            "tut.s8.body", "Click 'C++ Core' in the highlighted bar.",
            "tut.s24.body", "Drag 'void UpdatePlayer()' onto the Canvas.\nSet its parameter slot to 'float& x, float& y'.\nThe '&' lets the function modify the real x and y variables.");
        break;
    case 25:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s25.title", "25. Move Movement Into Function");
        focusBlockOrItsTab(findFirstBlock(state, "cpp.func_void"), -1, "tut.s25.body",
            "Drag your 'if' blocks inside UpdatePlayer.\n"
            "Tip: hold a dragged block over another tab for a moment to carry it across tabs.");
        break;
    case 26:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s26.title", "26. Call UpdatePlayer");
        if (!findFirstBlock(state, "cpp.call_func"))
            focusPackOrTemplateCard("cpp", "cpp.call_func",
                "tut.s8.body", "Click 'C++ Core' in the highlighted bar.",
                "tut.s26.drag", "Drag the highlighted function call block onto the Canvas.\nSet its argument to 'x, y'.");
        else
            focusBlockOrItsTab(winBlk, -1, "tut.s26.place",
                "Snap UpdatePlayer(x, y); inside GameWindow.");
        break;
    case 27:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s27.title", "27. Load a Sprite Image");
        if (!findFirstBlock(state, "raylib.load_texture"))
            focusPackOrTemplateCard("raylib", "raylib.load_texture",
                "tut.s4.body", "Click 'Raylib' in the highlighted bar.",
                "tut.s27.drag", "Drag the highlighted LoadTexture block onto the Canvas.");
        else
            focusBlockOrItsTab(launch, -1, "tut.s27.place",
                "Snap LoadTexture above GameWindow (after 'On launch').\n"
                "Images should always be loaded once before the loop starts.");
        break;
    case 28:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s28.title", "28. Set the Sprite File Path");
        focusBlockOrItsTab(findFirstBlock(state, "raylib.load_texture"), 1, "tut.s28.body",
            "Click the highlighted file path value.\n"
            "Type 'assets/kitty_0.png' (this sample image is already prepared for you).");
        break;
    case 29:
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s29.title", "29. Add Sprite Drawing Block");
        if (!findFirstTextureDraw(state))
            focusPackOrTemplateCard("raylib", "raylib.draw_texture_flip",
                "tut.s4.body", "Click 'Raylib' in the highlighted bar.",
                "tut.s29.drag", "Drag the highlighted sprite drawing block onto the Canvas.");
        else
            focusBlockOrItsTab(winBlk, -1, "tut.s29.place",
                "Drop the sprite drawing block inside GameWindow.");
        break;
    case 30:
    {
        corner    = CardCorner::BottomRight;
        titleText = translateText(state, "tut.s30.title", "30. Connect Sprite, X, and Y");
        const Block* drawTex = findFirstTextureDraw(state);
        std::string texVar   = findLoadedTextureVarName(state);
        if (drawTex && drawTex->slots.size() >= 3)
        {
            if (!slotMatchesName(state, drawTex->slots[0], texVar))
                focusBlockOrItsTab(drawTex, 0, "tut.s30.tex",
                    "Click the first value and set it to your sprite name '{}'.", { texVar });
            else if (!slotMatchesName(state, drawTex->slots[1], varX))
                focusBlockOrItsTab(drawTex, 1, "tut.s30.x",
                    "Click the X value and set it to '{}'.", { varX });
            else
                focusBlockOrItsTab(drawTex, 2, "tut.s30.y",
                    "Click the Y value and set it to '{}'.", { varY });
        }
        else
        {
            focusBlockOrItsTab(winBlk, -1, "tut.s29.place", "Drop the sprite drawing block inside GameWindow.");
        }
        break;
    }
    case 31:
        hole      = state.tutorial.runButtonRect;
        corner    = CardCorner::BottomLeft;
        titleText = translateText(state, "tut.s31.title", "31. Run Your Finished Game");
        bodyText  = translateText(state, "tut.s31.body",
            "Click Run (F5) to compile and play your cat sprite game.");
        break;
    case 32:
        hasHole   = false;
        corner    = CardCorner::Center;
        titleText = translateText(state, "tut.s32.title", "Tutorial Complete");
        bodyText  = translateText(state, "tut.s32.body",
            "You have learned the full CuteeBlocks workflow.\n"
            "You can now create windows, edit values, pull blocks out of stacks, duplicate logic, organize tabs, write functions, and draw sprites.\n\n"
            "Open 'File -> Examples' to explore full projects with sound and shaders.\n"
            "Save anytime with Ctrl+S.");
        break;
    }

    const CuteeColors& themeColors = state.theme.colors;
    const ImGuiViewport* viewport  = ImGui::GetMainViewport();
    float dpiScale                 = ImGui::GetStyle().FontScaleDpi;
    bool popupMenuOpen             = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);

    // 1. Gentle click-through spotlight (much softer opacity so the IDE stays readable)
    ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(viewport->WorkSize, ImGuiCond_Always);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags spotlightFlags =
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    if (ImGui::Begin("##TutorialSpotlightLayer", nullptr, spotlightFlags))
    {
        if (!popupMenuOpen)
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

        ImU32 dimColor = vec4ToU32(withAlpha(themeColors.modalDimBg, std::min(0.26f, themeColors.modalDimBg.w)));
        drawSimpleSpotlight(ImGui::GetWindowDrawList(), viewport->WorkPos, viewport->WorkSize,
                            hole, dimColor, vec4ToU32(themeColors.accent), hasHole, dpiScale);
    }
    ImGui::End();

    // 2. Concise draggable instruction card
    float cardWidth = 420.0f * dpiScale;
    if (state.tutorial.lastPositionedStep != step)
    {
        state.tutorial.lastPositionedStep = step;
        float marginX = 20.0f * dpiScale;
        float marginY = 48.0f * dpiScale;
        ImVec2 pos, pivot;
        if (corner == CardCorner::Center)
        {
            pos   = viewport->GetCenter();
            pivot = ImVec2(0.5f, 0.5f);
        }
        else if (corner == CardCorner::BottomRight)
        {
            pos   = ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - marginX, viewport->WorkPos.y + viewport->WorkSize.y - marginY);
            pivot = ImVec2(1.0f, 1.0f);
        }
        else
        {
            pos   = ImVec2(viewport->WorkPos.x + marginX, viewport->WorkPos.y + viewport->WorkSize.y - marginY);
            pivot = ImVec2(0.0f, 1.0f);
        }
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
    }
    ImGui::SetNextWindowSize(ImVec2(cardWidth, 0.0f));

    ImGui::PushStyleColor(ImGuiCol_WindowBg, themeColors.popupBg);
    ImGui::PushStyleColor(ImGuiCol_Border, themeColors.accent);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * dpiScale, 14.0f * dpiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * dpiScale, 8.0f * dpiScale));

    ImGuiWindowFlags cardFlags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse |
                                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                                 ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

    if (ImGui::Begin("##CuteeTutorialCard", nullptr, cardFlags))
    {
        if (!popupMenuOpen)
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());

        std::string progressText = std::to_string(step + 1) + " / " + std::to_string(kTotalSteps);
        ImGui::TextColored(themeColors.accent, "%s", titleText);
        float counterW = ImGui::CalcTextSize(progressText.c_str()).x;
        ImGui::SameLine(ImGui::GetWindowWidth() - counterW - 16.0f * dpiScale);
        ImGui::TextDisabled("%s", progressText.c_str());

        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, themeColors.accent);
        ImGui::ProgressBar(float(step + 1) / float(kTotalSteps), ImVec2(-1.0f, 3.5f * dpiScale), "");
        ImGui::PopStyleColor();

        ImGui::TextWrapped("%s", bodyText.c_str());
        ImGui::Separator();

        if (step > 0)
        {
            if (ImGui::Button(translateText(state, "tutorial.back", "Back")))
            {
                state.tutorial.milestoneDone[step - 1] = false;
                state.tutorial.stepRunBaseline         = state.tutorial.runCount;
            }
            ImGui::SameLine();
        }
        if (ImGui::Button(translateText(state, "tutorial.skip", "Close")))
            stopInteractiveTutorial(state, true);

        const char* nextLabel = (step == 0)
            ? translateText(state, "tutorial.start", "Start")
            : ((step == kTotalSteps - 1)
                ? translateText(state, "tutorial.finish", "Done")
                : translateText(state, "tutorial.next", "Next"));
        float nextWidth = std::max(72.0f * dpiScale, ImGui::CalcTextSize(nextLabel).x + 22.0f * dpiScale);
        ImGui::SameLine(ImGui::GetWindowWidth() - nextWidth - 16.0f * dpiScale);

        ImGui::PushStyleColor(ImGuiCol_Button, themeColors.okButton);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, themeColors.okButtonHovered);
        if (ImGui::Button(nextLabel, ImVec2(nextWidth, 0.0f)))
        {
            if (step == kTotalSteps - 1)
            {
                stopInteractiveTutorial(state, true);
            }
            else
            {
                state.tutorial.milestoneDone[step] = true;
                state.tutorial.stepRunBaseline     = state.tutorial.runCount;
            }
        }
        ImGui::PopStyleColor(2);
    }
    ImGui::End();

    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
}

#pragma endregion