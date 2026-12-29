// ProjectIO.cpp : Project .json serialization, safe missing-pack placeholders, SDL3 dialogs & unsaved guards

#include "ProjectIO.h"
#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include "Localization.h"
#include "Settings.h"
#include "StarterGame.h"
#include "Tutorial.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <unordered_set>
#include <vector>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

#pragma region Helpers & Window Title

static filesystem::path getProjectsDefaultDir()
{
    filesystem::path projectsDir = findAppRootDir() / "Projects";
    std::error_code errorCode;
    filesystem::create_directories(projectsDir, errorCode);
    return projectsDir;
}

static void setProjectStatus(EditorState& state, const std::string& message, bool isError)
{
    state.status.text      = message;
    state.status.isError   = isError;
    state.status.timestamp = SDL_GetTicks();
}

static json serializeSlot(const ArgumentSlot& slot)
{
    return {
        { "literal",          slot.literal },
        { "shadowLiteral",    slot.shadowLiteral },
        { "reporterBlockId",  slot.reporterBlockId },
        { "expectedType",     int(slot.expectedType) },
        { "numericKind",      int(slot.numericKind) },
        { "expectedTypeName", slot.expectedTypeName },
        { "acceptsReporter",  slot.acceptsReporter }
    };
}

static ArgumentSlot deserializeBranchSlot(const json& jsonSlot, BranchKind branchKind)
{
    ArgumentSlot slot;
    slot.literal         = jsonSlot.value("literal", "");
    slot.shadowLiteral   = jsonSlot.value("shadowLiteral", slot.literal);
    slot.reporterBlockId = jsonSlot.value("reporterBlockId", -1);

    // Infer sensible defaults when opening older project files saved before branch slot types existed
    ValueType defaultType     = ValueType::Any;
    NumericKind defaultNumber = NumericKind::None;
    if (branchKind == BranchKind::ElseIf)
    {
        defaultType = ValueType::Bool;
    }
    else if (branchKind == BranchKind::Case)
    {
        defaultType   = ValueType::Comparable;
        defaultNumber = NumericKind::Int;
    }

    slot.expectedType     = static_cast<ValueType>(std::clamp(jsonSlot.value("expectedType", int(defaultType)), 0, int(ValueType::List)));
    slot.numericKind      = static_cast<NumericKind>(std::clamp(jsonSlot.value("numericKind", int(defaultNumber)), 0, int(NumericKind::Double)));
    slot.expectedTypeName = jsonSlot.value("expectedTypeName", std::string(""));
    slot.acceptsReporter  = jsonSlot.value("acceptsReporter", true);
    return slot;
}

static void resetEditorForProjectSwitch(EditorState& state)
{
    stopEditingArgument(state);

    state.blocks.clear();
    state.zOrder.clear();
    state.nextBlockId   = 0;
    state.tabs          = { { 0, translateText(state, "tab.main", "Main"), 0.0f, 0.0f, 1.0f } };
    state.activeTabId   = 0;
    state.nextTabId     = 1;
    state.renamingTabId = -1;
    state.tutorial.active = false;

    state.modals.missingTemplateIds.clear();
    state.modals.missingPackOpen = false;

    state.history.undoStack.clear();
    state.history.redoStack.clear();
    state.history.hasDragSnapshot = false;
    state.history.dragSnapshot    = {};
    state.history.hasPillSnapshot = false;
    state.history.pillSnapshot    = {};
    state.history.pillEditOriginalValue.clear();

    state.interaction.draggedBlockId               = -1;
    state.interaction.draggedSnapBlockId           = -1;
    state.interaction.draggedRoots.clear();
    state.interaction.hoveredBlockId               = -1;
    state.interaction.lastSelectedBlockId          = -1;
    state.interaction.pendingDragBlockId           = -1;
    state.interaction.pendingDragSingleOnly        = false;
    state.interaction.pendingDeselectBlockId       = -1;
    state.interaction.pendingCollapseSelectBlockId = -1;
    state.interaction.pendingClickSyncBlockId      = -1;
    state.interaction.pendingTemplateIndex         = -1;
    state.interaction.pendingSymbolIndex           = -1;
    state.interaction.boxSelectActive              = false;
    state.interaction.boxSelectBaseIds.clear();
    state.interaction.draggingOverDeleteZone       = false;
    state.interaction.contextBlockId               = -1;
    state.interaction.dynamicSymbolsDirty          = true;
    state.interaction.selectionDirty               = true;

    state.tabBar.contextTabId      = -1;
    state.tabBar.renameJustStarted = false;

    state.status.text.clear();
    state.status.fullLog.clear();
    state.status.isError = false;
    state.status.errorBlockIds.clear();
    if (state.codePane.initialized)
        state.codePane.editor.ClearMarkers();
}

void updateWindowTitle(const EditorState& state)
{
    if (!state.window.mainWindow)
        return;

    std::string projectName = state.project.displayName;
    if (!state.project.currentPath.empty())
        projectName = toUtf8(fromUtf8(state.project.currentPath.c_str()).filename());
    else if (projectName.empty())
        projectName = translateText(state, "project.untitled", "Untitled");

    std::string title = "CuteeBlocks! - " + projectName + (state.project.dirty ? "*" : "");
    SDL_SetWindowTitle(state.window.mainWindow, title.c_str());
}

void markProjectDirty(EditorState& state)
{
    if (state.project.suppressDirtyTracking || state.project.dirty)
        return;

    state.project.dirty = true;
    updateWindowTitle(state);
}

#pragma endregion

#pragma region Project Save & Load (.json)

bool saveProjectToFile(EditorState& state, const std::string& filePath)
{
    if (filePath.empty())
        return false;

    filesystem::path outputPath = fromUtf8(filePath.c_str());
    if (outputPath.extension().empty())
        outputPath.replace_extension(".json");

    syncActiveTabCamera(state);

    json document = json::object();
    document["cuteeProjectVersion"] = 2;
    document["camera"] = {
        { "x",    state.camera.x },
        { "y",    state.camera.y },
        { "zoom", state.camera.zoom }
    };

    document["activeTabId"] = state.activeTabId;
    json tabsArray = json::array();
    for (const ScriptTab& tab : state.tabs)
    {
        tabsArray.push_back({
            { "id",   tab.id },
            { "name", tab.name },
            { "camX", tab.cameraX },
            { "camY", tab.cameraY },
            { "zoom", tab.zoom }
        });
    }
    document["tabs"] = std::move(tabsArray);

    auto serializeBlock = [&](const Block& block) -> json {
        json slotsArray = json::array();
        for (const ArgumentSlot& slot : block.slots)
            slotsArray.push_back(serializeSlot(slot));

        json branchesArray = json::array();
        for (const BlockBranch& branch : block.branches)
        {
            json branchSlots = json::array();
            for (const ArgumentSlot& slot : branch.slots)
                branchSlots.push_back(serializeSlot(slot));

            branchesArray.push_back({
                { "kind",         int(branch.kind) },
                { "codeFormat",   branch.codeFormat },
                { "easyFormat",   branch.easyFormat },
                { "cppFormat",    branch.cppFormat },
                { "blockOpen",    branch.blockOpen },
                { "blockClose",   branch.blockClose },
                { "firstChildId", branch.firstChildId },
                { "isInline",     branch.isInline },
                { "mathWrappedParens",  block.mathWrappedParens },
                { "mathFuncWrapper",    block.mathFuncWrapper },
                { "logicNegated",       block.logicNegated },
                { "logicWrappedParens", block.logicWrappedParens },
                { "logicIsComparison",  block.logicIsComparison },
                { "embedAsset",         block.embedAsset },
                { "slots",        std::move(branchSlots) }
            });
        }

        return {
            { "id",                block.id },
            { "tabId",             block.tabId },
            { "templateId",        block.templateId },
            { "kind",              int(block.kind) },
            { "returnType",        int(block.returnType) },
            { "returnNumericKind", int(block.returnNumericKind) },
            { "returnTypeName",    block.returnTypeName },
            { "viewMode",          int(block.viewMode) },
            { "x",                 block.rect.x },
            { "y",                 block.rect.y },
            { "slots",             std::move(slotsArray) },
            { "branches",          std::move(branchesArray) },
            { "nextId",            block.nextId },
            { "prevId",            block.prevId },
            { "parentId",          block.parentId },
            { "parentBranchIndex", block.parentBranchIndex },
            { "parentSlotIndex",   block.parentSlotIndex }
        };
    };

    json blocksArray = json::array();
    std::unordered_set<int> savedIds;
    for (int id : state.zOrder)
    {
        if (const Block* block = findBlock(state, id))
        {
            blocksArray.push_back(serializeBlock(*block));
            savedIds.insert(id);
        }
    }
    // Defensive fallback in case any block exists in `state.blocks` outside `zOrder`
    for (const auto& [id, block] : state.blocks)
    {
        if (!savedIds.contains(id))
            blocksArray.push_back(serializeBlock(block));
    }
    document["blocks"] = std::move(blocksArray);

    if (!writeTextFileAtomic(outputPath, document.dump(2) + '\n'))
    {
        setProjectStatus(state, translateText(state, "project.save_failed", "Failed to save project file :c"), true);
        return false;
    }

    state.project.currentPath      = toUtf8(outputPath);
    state.project.displayName      = toUtf8(outputPath.filename());
    state.settings.lastProjectPath = state.project.currentPath;
    state.project.dirty            = false;

    saveAppSettings(state);
    updateWindowTitle(state);

    setProjectStatus(
        state,
        std::string(translateText(state, "project.saved_prefix", "Saved ")) + state.project.displayName + " :D",
        false
    );
    return true;
}

bool loadProjectFromFile(EditorState& state, const std::string& filePath)
{
    filesystem::path inputPath = fromUtf8(filePath.c_str());
    std::ifstream input(inputPath, std::ios::binary);
    if (!input)
    {
        setProjectStatus(state, translateText(state, "project.open_failed", "Could not open project file :c"), true);
        return false;
    }

    try
    {
        std::ostringstream buffer;
        buffer << input.rdbuf();
        json document = json::parse(buffer.str());
        if (!document.is_object() || !document.contains("blocks") || !document["blocks"].is_array())
        {
            setProjectStatus(state, translateText(state, "project.invalid_json", "Invalid CuteeBlocks project JSON :c"), true);
            return false;
        }

        state.project.suppressDirtyTracking = true;
        resetEditorForProjectSwitch(state);

        if (document.contains("tabs") && document["tabs"].is_array() && !document["tabs"].empty())
        {
            state.tabs.clear();
            int maxTabId = -1;
            for (const json& tabJson : document["tabs"])
            {
                if (!tabJson.is_object())
                    continue;
                int tabId = tabJson.value("id", -1);
                if (tabId < 0 || findTabById(state, tabId))
                    continue;

                ScriptTab tab;
                tab.id      = tabId;
                tab.name    = tabJson.value("name", std::string(translateText(state, "tab.default_prefix", "Script")));
                tab.cameraX = tabJson.value("camX", 0.0f);
                tab.cameraY = tabJson.value("camY", 0.0f);
                tab.zoom    = std::clamp(tabJson.value("zoom", 1.0f), 0.15f, 2.5f);
                state.tabs.push_back(std::move(tab));
                maxTabId = std::max(maxTabId, tabId);
            }
            if (state.tabs.empty())
                state.tabs = { { 0, translateText(state, "tab.main", "Main"), 0.0f, 0.0f, 1.0f } };

            state.nextTabId = std::max(1, maxTabId + 1);
            int savedActiveTab = document.value("activeTabId", state.tabs[0].id);
            const ScriptTab* activeTab = findTabById(state, savedActiveTab);
            if (!activeTab)
                activeTab = &state.tabs[0];

            state.activeTabId    = activeTab->id;
            state.camera.x       = activeTab->cameraX;
            state.camera.y       = activeTab->cameraY;
            state.camera.zoom    = activeTab->zoom;
        }
        else if (document.contains("camera") && document["camera"].is_object())
        {
            const json& cameraJson = document["camera"];
            state.camera.x       = cameraJson.value("x", 0.0f);
            state.camera.y       = cameraJson.value("y", 0.0f);
            state.camera.zoom    = std::clamp(cameraJson.value("zoom", 1.0f), 0.15f, 2.5f);
            state.tabs[0].cameraX = state.camera.x;
            state.tabs[0].cameraY = state.camera.y;
            state.tabs[0].zoom    = state.camera.zoom;
        }
        else
        {
            state.camera.x    = 0.0f;
            state.camera.y    = 0.0f;
            state.camera.zoom = 1.0f;
        }

        int maxBlockId = -1;
        int missingTemplateCount = 0;

        for (const json& item : document["blocks"])
        {
            if (!item.is_object())
                continue;

            int savedId = item.value("id", -1);
            std::string templateId = item.value("templateId", std::string(""));
            if (savedId < 0 || templateId.empty() || state.blocks.contains(savedId))
                continue;

            const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, templateId);
            float posX = item.value("x", 0.0f);
            float posY = item.value("y", 0.0f);

            Block& block = state.blocks[savedId];
            block.id = savedId;
            int savedTabId = item.value("tabId", state.tabs[0].id);
            block.tabId = findTabById(state, savedTabId) ? savedTabId : state.tabs[0].id;
            block.templateId = templateId;

            if (!blockTemplate)
            {
                // Non-crashing placeholder preserves slots, branches, kind, and links for safe round-trip saving
                missingTemplateCount++;
                if (std::find(state.modals.missingTemplateIds.begin(), state.modals.missingTemplateIds.end(), templateId) ==
                    state.modals.missingTemplateIds.end())
                {
                    state.modals.missingTemplateIds.push_back(templateId);
                }

                block.packId      = "missing";
                block.color       = { 0x9E, 0x2A, 0x3B, 0xFF };
                block.codeFormat  = "[Missing: " + templateId + "]";
                block.info        = "Missing block template '" + templateId + "' — install the matching pack to restore it!";
                block.warningText = block.info;
                block.emitsCode   = false;

                if (item.contains("kind"))
                {
                    block.kind = static_cast<BlockKind>(std::clamp(item.value("kind", int(BlockKind::Statement)), 0, int(BlockKind::Reporter)));
                }
                else
                {
                    bool hasBranches = item.contains("branches") && item["branches"].is_array() && !item["branches"].empty();
                    block.kind = hasBranches ? BlockKind::Container : BlockKind::Statement;
                }

                if (item.contains("returnType"))
                    block.returnType = static_cast<ValueType>(std::clamp(item.value("returnType", int(ValueType::Any)), 0, int(ValueType::List)));
                if (item.contains("returnNumericKind"))
                    block.returnNumericKind = static_cast<NumericKind>(std::clamp(item.value("returnNumericKind", int(NumericKind::None)), 0, int(NumericKind::Double)));
                if (item.contains("returnTypeName"))
                    block.returnTypeName = item.value("returnTypeName", std::string(""));

                if (item.contains("slots") && item["slots"].is_array())
                {
                    for (const json& jsonSlot : item["slots"])
                    {
                        if (!jsonSlot.is_object())
                            continue;
                        block.slots.push_back(deserializeBranchSlot(jsonSlot, BranchKind::Main));
                    }
                }
            }
            else
            {
                block.packId            = blockTemplate->packId;
                block.color             = blockTemplate->color;
                block.codeFormat        = blockTemplate->codeFormat;
                block.easyFormat        = blockTemplate->easyFormat;
                block.cppFormat         = blockTemplate->cppFormat;
                block.cppHeaderLines    = blockTemplate->cppHeaderLines;
                block.cppFooterLines    = blockTemplate->cppFooterLines;
                block.returnType        = blockTemplate->returnType;
                block.returnNumericKind = blockTemplate->returnNumericKind;
                block.returnTypeName    = blockTemplate->returnTypeName;
                block.needsParentheses  = blockTemplate->needsParentheses;
                block.mutatorKind       = blockTemplate->mutatorKind;
                block.info              = blockTemplate->info;
                block.docUrl            = blockTemplate->docUrl;
                block.kind              = blockTemplate->kind;
                block.isEntry           = blockTemplate->isEntry;
                block.isTopLevel        = blockTemplate->isTopLevel;
                block.isFunction        = blockTemplate->isFunction;
                block.topLevelPriority  = blockTemplate->topLevelPriority;
                block.emitsCode         = blockTemplate->emitsCode;
                block.blockOpen         = blockTemplate->blockOpen;
                block.blockClose        = blockTemplate->blockClose;

                if (item.contains("returnType"))
                    block.returnType = static_cast<ValueType>(std::clamp(item.value("returnType", int(blockTemplate->returnType)), 0, int(ValueType::List)));
                if (item.contains("returnNumericKind"))
                    block.returnNumericKind = static_cast<NumericKind>(std::clamp(item.value("returnNumericKind", int(blockTemplate->returnNumericKind)), 0, int(NumericKind::Double)));
                if (item.contains("returnTypeName"))
                    block.returnTypeName = item.value("returnTypeName", blockTemplate->returnTypeName);

                block.slots.resize(blockTemplate->defaultArguments.size());
                for (std::size_t index = 0; index < blockTemplate->defaultArguments.size(); index++)
                {
                    ArgumentSlot& slot = block.slots[index];
                    slot.literal       = blockTemplate->defaultArguments[index];
                    slot.shadowLiteral = slot.literal;
                    if (index < blockTemplate->fields.size())
                    {
                        slot.expectedType     = blockTemplate->fields[index].valueType;
                        slot.numericKind      = blockTemplate->fields[index].numericKind;
                        slot.expectedTypeName = blockTemplate->fields[index].typeName;
                        slot.acceptsReporter  = blockTemplate->fields[index].acceptsReporter;
                    }
                }

                if (item.contains("slots") && item["slots"].is_array())
                {
                    const json& savedSlots = item["slots"];
                    for (int index = 0; index < int(block.slots.size()) && index < int(savedSlots.size()); index++)
                    {
                        if (!savedSlots[index].is_object())
                            continue;
                        block.slots[index].literal         = savedSlots[index].value("literal", block.slots[index].literal);
                        block.slots[index].shadowLiteral   = savedSlots[index].value("shadowLiteral", block.slots[index].literal);
                        block.slots[index].reporterBlockId = savedSlots[index].value("reporterBlockId", -1);
                    }
                }
                else if (item.contains("arguments") && item["arguments"].is_array())
                {
                    const json& savedArgs = item["arguments"];
                    for (int index = 0; index < int(block.slots.size()) && index < int(savedArgs.size()); index++)
                    {
                        if (savedArgs[index].is_string())
                        {
                            block.slots[index].literal       = savedArgs[index].get<std::string>();
                            block.slots[index].shadowLiteral = block.slots[index].literal;
                        }
                    }
                }
            }

            // Migrate legacy whole-block Inline (saved integer 2) cleanly to per-branch inline
            int rawViewMode = item.value("viewMode", 0);
            bool migrateLegacyInline = (rawViewMode == 2);
            block.viewMode = (rawViewMode == 1) ? ContainerViewMode::Folded : ContainerViewMode::Expanded;

            block.mathWrappedParens  = item.value("mathWrappedParens", false);
            block.mathFuncWrapper    = item.value("mathFuncWrapper", std::string(""));
            block.logicNegated       = item.value("logicNegated", false);
            block.logicWrappedParens = item.value("logicWrappedParens", false);
            block.logicIsComparison  = item.value("logicIsComparison", true);
            block.embedAsset         = item.value("embedAsset", false);

            if (block.kind == BlockKind::Container)
            {
                if (item.contains("branches") && item["branches"].is_array() && !item["branches"].empty())
                {
                    for (const json& jsonBranch : item["branches"])
                    {
                        if (!jsonBranch.is_object())
                            continue;
                        BlockBranch branch;
                        branch.kind         = static_cast<BranchKind>(std::clamp(jsonBranch.value("kind", 0), 0, 4));
                        branch.codeFormat   = jsonBranch.value("codeFormat", "");
                        branch.easyFormat   = jsonBranch.value("easyFormat", "");
                        branch.cppFormat    = jsonBranch.value("cppFormat", "");
                        branch.blockOpen    = jsonBranch.value("blockOpen", std::string(" {"));
                        branch.blockClose   = jsonBranch.value("blockClose", std::string("}"));
                        branch.firstChildId = jsonBranch.value("firstChildId", -1);
                        branch.isInline     = jsonBranch.value("isInline", false);
                        branch.headerHeight = branch.isInline ? kBlockHeight : 34.0f;

                        if (jsonBranch.contains("slots") && jsonBranch["slots"].is_array())
                        {
                            for (const json& jsonSlot : jsonBranch["slots"])
                            {
                                if (!jsonSlot.is_object())
                                    continue;
                                branch.slots.push_back(deserializeBranchSlot(jsonSlot, branch.kind));
                            }
                        }
                        block.branches.push_back(std::move(branch));
                    }
                }
                if (block.branches.empty() && block.mutatorKind != "switch")
                {
                    BlockBranch mainBranch;
                    mainBranch.kind         = BranchKind::Main;
                    mainBranch.firstChildId = item.value("firstChildId", -1);
                    block.branches.push_back(std::move(mainBranch));
                }
            }

            if (migrateLegacyInline && !block.branches.empty())
                block.branches[0].isInline = true;

            block.headerHeight      = getBlockHeaderHeight(block.kind);
            block.label             = buildBlockCode(getBlockDisplayFormat(state, block), collectSlotTexts(state, block.slots));
            block.partsNeedToUpdate = true;
            block.rect = {
                posX,
                posY,
                std::max(72.0f, float(block.label.size()) * 8.0f + 28.0f),
                (block.kind == BlockKind::Container)
                    ? (block.headerHeight + kContainerMinimumInnerHeight + kContainerFooterHeight)
                    : block.headerHeight
            };

            block.nextId            = item.value("nextId", -1);
            block.prevId            = item.value("prevId", -1);
            block.parentId          = item.value("parentId", -1);
            block.parentBranchIndex = item.value("parentBranchIndex", -1);
            block.parentSlotIndex   = item.value("parentSlotIndex", -1);

            state.zOrder.push_back(savedId);
            maxBlockId = std::max(maxBlockId, savedId);
        }

        state.nextBlockId = maxBlockId + 1;

        // Validate links, branch bounds, and reporter back-pointers
        for (auto& [id, block] : state.blocks)
        {
            if (block.nextId   == id || (block.nextId != -1 && !state.blocks.contains(block.nextId)))       block.nextId = -1;
            if (block.prevId   == id || (block.prevId != -1 && !state.blocks.contains(block.prevId)))       block.prevId = -1;
            if (block.parentId == id || (block.parentId != -1 && !state.blocks.contains(block.parentId))) block.parentId = -1;

            if (block.parentId != -1)
            {
                const Block* parent = findBlock(state, block.parentId);
                bool validBranch = (block.parentSlotIndex >= 0 && block.parentBranchIndex == -1) ||
                                   (parent && block.parentBranchIndex >= 0 && block.parentBranchIndex < int(parent->branches.size()));
                if (!validBranch)
                    block.parentBranchIndex = (block.parentSlotIndex >= 0) ? -1 : 0;
            }
            else
            {
                block.parentBranchIndex = -1;
                block.parentSlotIndex   = -1;
            }

            auto validateSlotList = [&](std::vector<ArgumentSlot>& slots, int branchIndex) {
                for (int slotIndex = 0; slotIndex < int(slots.size()); slotIndex++)
                {
                    ArgumentSlot& slot = slots[slotIndex];
                    if (slot.reporterBlockId == -1)
                        continue;

                    Block* reporter = findBlock(state, slot.reporterBlockId);
                    if (!reporter || reporter->id == id)
                    {
                        slot.reporterBlockId = -1;
                        slot.literal         = slot.shadowLiteral;
                        continue;
                    }

                    // Ensure nested reporter back-pointers stay consistent with the owning slot
                    reporter->parentId          = id;
                    reporter->parentBranchIndex = branchIndex;
                    reporter->parentSlotIndex   = slotIndex;
                    reporter->prevId            = -1;
                    reporter->nextId            = -1;
                }
            };

            validateSlotList(block.slots, -1);
            for (int branchIndex = 0; branchIndex < int(block.branches.size()); branchIndex++)
            {
                BlockBranch& branch = block.branches[branchIndex];
                if (branch.firstChildId == id || (branch.firstChildId != -1 && !state.blocks.contains(branch.firstChildId)))
                    branch.firstChildId = -1;
                validateSlotList(branch.slots, branchIndex);
            }
        }

        layoutAllBlocks(state);
        markCodeNeedToUpdate(state);
        rebuildCodeCacheIfNeeded(state);

        state.project.currentPath           = toUtf8(inputPath);
        state.project.displayName           = toUtf8(inputPath.filename());
        state.settings.lastProjectPath      = state.project.currentPath;
        state.project.dirty                 = false;
        state.modals.welcomeOpen            = false;
        state.project.suppressDirtyTracking = false;

        saveAppSettings(state);
        updateWindowTitle(state);

        if (missingTemplateCount > 0)
        {
            setProjectStatus(
                state,
                "Loaded with " + std::to_string(missingTemplateCount) + " missing block template(s) — saved safely as placeholders!",
                true
            );
            state.modals.missingPackOpen = true;
        }
        else
        {
            setProjectStatus(
                state,
                std::string(translateText(state, "project.opened_prefix", "Opened ")) + state.project.displayName + " :D",
                false
            );
        }
        return true;
    }
    catch (const std::exception& error)
    {
        state.project.suppressDirtyTracking = false;
        setProjectStatus(state, std::string("Project JSON error: ") + error.what(), true);
        return false;
    }
}

void createNewBlankProject(EditorState& state)
{
    state.project.suppressDirtyTracking = true;
    resetEditorForProjectSwitch(state);

    state.camera.x    = 0.0f;
    state.camera.y    = 0.0f;
    state.camera.zoom = 1.0f;

    if (const BlockTemplate* launchTemplate = findTemplateById(state.blockTemplates, "cpp.on_launch"))
        spawnBlock(state, *launchTemplate, 48.0f, 36.0f);

    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
    rebuildCodeCacheIfNeeded(state);

    state.project.currentPath.clear();
    state.project.displayName           = translateText(state, "project.untitled", "Untitled");
    state.project.dirty                 = false;
    state.modals.welcomeOpen            = false;
    state.project.suppressDirtyTracking = false;
    updateWindowTitle(state);
}

void loadStarterMiniGameProject(EditorState& state)
{
    state.project.suppressDirtyTracking = true;
    resetEditorForProjectSwitch(state);

    state.camera.x    = 0.0f;
    state.camera.y    = 0.0f;
    state.camera.zoom = 1.0f;

    spawnStarterBlocks(state);
    markCodeNeedToUpdate(state);
    rebuildCodeCacheIfNeeded(state);

    state.project.currentPath.clear();
    state.project.displayName           = translateText(state, "project.starter_name", "Starter Game");
    state.project.dirty                 = false;
    state.modals.welcomeOpen            = false;
    state.project.suppressDirtyTracking = false;
    updateWindowTitle(state);
}

void loadNoodleJumpExampleProject(EditorState& state)
{
    state.project.suppressDirtyTracking = true;
    resetEditorForProjectSwitch(state);

    state.camera.x    = 0.0f;
    state.camera.y    = 0.0f;
    state.camera.zoom = 1.0f;

    spawnNoodleJumpBlocks(state);
    markCodeNeedToUpdate(state);
    rebuildCodeCacheIfNeeded(state);

    state.project.currentPath.clear();
    state.project.displayName           = "Noodle Jump";
    state.project.dirty                 = false;
    state.modals.welcomeOpen            = false;
    state.project.suppressDirtyTracking = false;
    updateWindowTitle(state);
}

#pragma endregion

#pragma region Unsaved Changes Flow & Native Dialogs

void executeUnsavedActionNow(EditorState& state, PendingUnsavedAction action)
{
    switch (action)
    {
    case PendingUnsavedAction::NewProject:     createNewBlankProject(state);        break;
    case PendingUnsavedAction::OpenProject:    openProjectOpenDialog(state);        break;
    case PendingUnsavedAction::LoadStarter:    loadStarterMiniGameProject(state);   break;
    case PendingUnsavedAction::LoadNoodleJump: loadNoodleJumpExampleProject(state); break;
    case PendingUnsavedAction::StartTutorial:  startInteractiveTutorial(state);     break;
    case PendingUnsavedAction::QuitApp:        state.project.quitConfirmed = true;  break;
    case PendingUnsavedAction::None:
    default:
        break;
    }
}

void requestProjectAction(EditorState& state, PendingUnsavedAction action)
{
    if (action == PendingUnsavedAction::None)
        return;

    if (!state.project.dirty)
    {
        executeUnsavedActionNow(state, action);
        return;
    }

    state.project.pendingConfirmAction = action;
    state.modals.unsavedOpen           = true;
}

static const SDL_DialogFileFilter kProjectFileFilters[] = {
    { "CuteeBlocks Project (*.json)", "json" },
    { "All Files (*.*)", "*" }
};

static void SDLCALL onProjectOpenDialogDone(void* userData, const char* const* fileList, int)
{
    EditorState* state = static_cast<EditorState*>(userData);
    if (!state || !state->project.dialogMutex)
        return;

    SDL_LockMutex(state->project.dialogMutex);
    if (fileList && fileList[0] && fileList[0][0])
    {
        state->project.pendingDialogAction = ProjectState::PendingDialogAction::Open;
        state->project.pendingDialogPath   = fileList[0];
    }
    else
    {
        state->project.pendingDialogAction = ProjectState::PendingDialogAction::Cancelled;
        state->project.pendingDialogPath.clear();
    }
    SDL_UnlockMutex(state->project.dialogMutex);
}

static void SDLCALL onProjectSaveDialogDone(void* userData, const char* const* fileList, int)
{
    EditorState* state = static_cast<EditorState*>(userData);
    if (!state || !state->project.dialogMutex)
        return;

    SDL_LockMutex(state->project.dialogMutex);
    if (fileList && fileList[0] && fileList[0][0])
    {
        state->project.pendingDialogAction = ProjectState::PendingDialogAction::Save;
        state->project.pendingDialogPath   = fileList[0];
    }
    else
    {
        state->project.pendingDialogAction = ProjectState::PendingDialogAction::Cancelled;
        state->project.pendingDialogPath.clear();
    }
    SDL_UnlockMutex(state->project.dialogMutex);
}

void openProjectOpenDialog(EditorState& state)
{
    if (!state.project.dialogMutex)
        state.project.dialogMutex = SDL_CreateMutex();

    std::string defaultLocation = toUtf8(getProjectsDefaultDir() / "");
    SDL_ShowOpenFileDialog(onProjectOpenDialogDone, &state, state.window.mainWindow,
                           kProjectFileFilters, 2, defaultLocation.c_str(), false);
}

void openProjectSaveDialog(EditorState& state, bool saveAs, PendingUnsavedAction afterSaveAction)
{
    if (!saveAs && !state.project.currentPath.empty())
    {
        if (saveProjectToFile(state, state.project.currentPath) && afterSaveAction != PendingUnsavedAction::None)
            executeUnsavedActionNow(state, afterSaveAction);
        return;
    }

    if (!state.project.dialogMutex)
        state.project.dialogMutex = SDL_CreateMutex();

    state.project.afterSaveAction = afterSaveAction;

    filesystem::path defaultPath = !state.project.currentPath.empty()
        ? fromUtf8(state.project.currentPath.c_str())
        : (getProjectsDefaultDir() / "my_project.json");
    std::string defaultLocation = toUtf8(defaultPath);

    SDL_ShowSaveFileDialog(onProjectSaveDialogDone, &state, state.window.mainWindow,
                           kProjectFileFilters, 2, defaultLocation.c_str());
}

void pollProjectDialogs(EditorState& state)
{
    if (!state.project.dialogMutex)
        return;

    ProjectState::PendingDialogAction action = ProjectState::PendingDialogAction::None;
    std::string selectedPath;

    SDL_LockMutex(state.project.dialogMutex);
    if (state.project.pendingDialogAction != ProjectState::PendingDialogAction::None)
    {
        action       = state.project.pendingDialogAction;
        selectedPath = std::move(state.project.pendingDialogPath);
        state.project.pendingDialogAction = ProjectState::PendingDialogAction::None;
        state.project.pendingDialogPath.clear();
    }
    SDL_UnlockMutex(state.project.dialogMutex);

    if (action == ProjectState::PendingDialogAction::Open)
    {
        loadProjectFromFile(state, selectedPath);
    }
    else if (action == ProjectState::PendingDialogAction::Save)
    {
        PendingUnsavedAction nextAction = state.project.afterSaveAction;
        state.project.afterSaveAction   = PendingUnsavedAction::None;

        if (saveProjectToFile(state, selectedPath) && nextAction != PendingUnsavedAction::None)
            executeUnsavedActionNow(state, nextAction);
    }
    else if (action == ProjectState::PendingDialogAction::Cancelled)
    {
        state.project.afterSaveAction = PendingUnsavedAction::None;
    }
}

#pragma endregion