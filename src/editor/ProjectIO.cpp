// ProjectIO.cpp : Project .json serialization, SDL3 file dialogs, unsaved guards, and window title updates

#include "ProjectIO.h"
#include "Tutorial.h"
#include "BlockCanvas.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include "Settings.h"
#include "StarterGame.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <vector>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

#pragma region Helpers & Window Title

static filesystem::path getProjectsDefaultDir()
{
    filesystem::path dir = findAppRootDir() / "Projects";
    std::error_code ec;
    filesystem::create_directories(dir, ec);
    return dir;
}

static void resetEditorForProjectSwitch(EditorState& state)
{
    stopEditingArgument(state);

    state.blocks.clear();
    state.zOrder.clear();
    state.nextId = 0;
    state.tabs = { { 0, "Main", 0.0f, 0.0f, 1.0f } };
    state.activeTabId = 0;
    state.nextTabId = 1;
    state.renamingTabId = -1;
    state.tutorial.active = false;

    state.blockUndoStack.clear();
    state.blockRedoStack.clear();
    state.hasDragUndoSnapshot = false;
    state.dragUndoSnapshot = {};
    state.hasPillUndoSnapshot = false;
    state.pillUndoSnapshot = {};
    state.pillEditOriginalValue.clear();

    state.draggedId = -1;
    state.draggedSnapBlockId = -1;
    state.draggedRoots.clear();
    state.hoveredId = -1;
    state.selectedIdLast = -1;
    state.pendingDragId = -1;
    state.pendingDragSingle = false;
    state.pendingDeselectId = -1;
    state.pendingCollapseSelectId = -1;
    state.pendingTemplateIndex = -1;
    state.boxSelectActive = false;
    state.boxSelectBaseIds.clear();
    state.draggingOverDeleteZone = false;
    state.contextBlockId = -1;

    state.buildStatusText.clear();
    state.buildStatusError = false;
    if (state.codeEditorInitialized)
        state.codeEditor.ClearMarkers();
}

void updateWindowTitle(const EditorState& state)
{
    if (!state.mainWindow)
        return;

    std::string projName = state.projectDisplayName;
    if (!state.currentProjectPath.empty())
        projName = toUtf8(fromUtf8(state.currentProjectPath.c_str()).filename());
    else if (projName.empty())
        projName = "Untitled";

    std::string title = "CuteeBlocks! - " + projName + (state.projectDirty ? "*" : "");
    SDL_SetWindowTitle(state.mainWindow, title.c_str());
}

void markProjectDirty(EditorState& state)
{
    if (state.suppressDirtyTracking || state.projectDirty)
        return;

    state.projectDirty = true;
    updateWindowTitle(state);
}

#pragma endregion

#pragma region Project Save & Load (.json)

bool saveProjectToFile(EditorState& state, const std::string& filePath)
{
    if (filePath.empty())
        return false;

    filesystem::path outPath = fromUtf8(filePath.c_str());
    if (outPath.extension().empty())
        outPath.replace_extension(".json");

    syncActiveTabCamera(state);

    json doc = json::object();
    doc["cuteeProjectVersion"] = 1;
    doc["camera"] = {
        { "x",    state.camX },
        { "y",    state.camY },
        { "zoom", state.zoom }
    };

    doc["activeTabId"] = state.activeTabId;
    json tabsArr = json::array();
    for (const ScriptTab& tab : state.tabs)
    {
        tabsArr.push_back({
            { "id",   tab.id },
            { "name", tab.name },
            { "camX", tab.camX },
            { "camY", tab.camY },
            { "zoom", tab.zoom }
            });
    }
    doc["tabs"] = std::move(tabsArr);

    // Save blocks in zOrder so draw order is preserved identically on load
    json blocksArr = json::array();
    for (int id : state.zOrder)
    {
        const Block* b = findBlock(state, id);
        if (!b)
            continue;

        blocksArr.push_back({
            { "id",           b->id },
            { "tabId",        b->tabId },
            { "templateId",   b->templateId },
            { "x",            b->rect.x },
            { "y",            b->rect.y },
            { "arguments",    b->arguments },
            { "nextId",       b->nextId },
            { "prevId",       b->prevId },
            { "parentId",     b->parentId },
            { "firstChildId", b->firstChildId }
            });
    }
    doc["blocks"] = std::move(blocksArr);

    std::ofstream out(outPath, std::ios::binary);
    if (!out)
    {
        state.buildStatusText = "Failed to save project file :c";
        state.buildStatusError = true;
        state.buildStatusTimestamp = SDL_GetTicks();
        return false;
    }

    out << doc.dump(2) << '\n';
    if (!out)
    {
        state.buildStatusText = "Disk write failed while saving project :c";
        state.buildStatusError = true;
        state.buildStatusTimestamp = SDL_GetTicks();
        return false;
    }

    state.currentProjectPath = toUtf8(outPath);
    state.projectDisplayName = toUtf8(outPath.filename());
    state.lastProjectPath = state.currentProjectPath;
    state.projectDirty = false;

    saveAppSettings(state);
    updateWindowTitle(state);

    state.buildStatusText = "Saved " + state.projectDisplayName + " :D";
    state.buildStatusError = false;
    state.buildStatusTimestamp = SDL_GetTicks();
    return true;
}

bool loadProjectFromFile(EditorState& state, const std::string& filePath)
{
    filesystem::path inPath = fromUtf8(filePath.c_str());
    std::ifstream in(inPath, std::ios::binary);
    if (!in)
    {
        state.buildStatusText = "Could not open project file :c";
        state.buildStatusError = true;
        state.buildStatusTimestamp = SDL_GetTicks();
        return false;
    }

    try
    {
        std::ostringstream ss;
        ss << in.rdbuf();
        json doc = json::parse(ss.str());
        if (!doc.is_object() || !doc.contains("blocks") || !doc["blocks"].is_array())
        {
            state.buildStatusText = "Invalid CuteeBlocks project JSON :c";
            state.buildStatusError = true;
            state.buildStatusTimestamp = SDL_GetTicks();
            return false;
        }

        state.suppressDirtyTracking = true;
        resetEditorForProjectSwitch(state);

        if (doc.contains("tabs") && doc["tabs"].is_array() && !doc["tabs"].empty())
        {
            state.tabs.clear();
            int maxTabId = -1;
            for (const json& tItem : doc["tabs"])
            {
                if (!tItem.is_object())
                    continue;
                int tId = tItem.value("id", -1);
                if (tId < 0 || findTabById(state, tId))
                    continue;

                ScriptTab tab;
                tab.id = tId;
                tab.name = tItem.value("name", std::string("Script"));
                tab.camX = tItem.value("camX", 0.0f);
                tab.camY = tItem.value("camY", 0.0f);
                tab.zoom = std::clamp(tItem.value("zoom", 1.0f), 0.35f, 2.5f);
                state.tabs.push_back(std::move(tab));
                maxTabId = std::max(maxTabId, tId);
            }
            if (state.tabs.empty())
                state.tabs = { { 0, "Main", 0.0f, 0.0f, 1.0f } };

            state.nextTabId = std::max(1, maxTabId + 1);
            int savedActiveTab = doc.value("activeTabId", state.tabs[0].id);
            const ScriptTab* activeTab = findTabById(state, savedActiveTab);
            if (!activeTab)
                activeTab = &state.tabs[0];

            state.activeTabId = activeTab->id;
            state.camX = activeTab->camX;
            state.camY = activeTab->camY;
            state.zoom = activeTab->zoom;
        }
        else if (doc.contains("camera") && doc["camera"].is_object())
        {
            const json& cam = doc["camera"];
            state.camX = cam.value("x", 0.0f);
            state.camY = cam.value("y", 0.0f);
            state.zoom = std::clamp(cam.value("zoom", 1.0f), 0.35f, 2.5f);
            state.tabs[0].camX = state.camX;
            state.tabs[0].camY = state.camY;
            state.tabs[0].zoom = state.zoom;
        }
        else
        {
            state.camX = 0.0f;
            state.camY = 0.0f;
            state.zoom = 1.0f;
        }

        if (doc.contains("camera") && doc["camera"].is_object())
        {
            const json& cam = doc["camera"];
            state.camX = cam.value("x", 0.0f);
            state.camY = cam.value("y", 0.0f);
            state.zoom = std::clamp(cam.value("zoom", 1.0f), 0.35f, 2.5f);
        }
        else
        {
            state.camX = 0.0f;
            state.camY = 0.0f;
            state.zoom = 1.0f;
        }

        int maxBlockId = -1;
        int missingTemplates = 0;

        for (const json& item : doc["blocks"])
        {
            if (!item.is_object())
                continue;

            int savedId = item.value("id", -1);
            std::string templateId = item.value("templateId", std::string(""));
            if (savedId < 0 || templateId.empty() || state.blocks.contains(savedId))
                continue;

            const BlockTemplate* tmplt = findTemplateById(state.blockTemplates, templateId);
            if (!tmplt)
            {
                missingTemplates++;
                SDL_Log("Project load skipped unknown template '%s'", templateId.c_str());
                continue;
            }

            float x = item.value("x", 0.0f);
            float y = item.value("y", 0.0f);

            Block& b = state.blocks[savedId];
            b.id = savedId;
            int savedTabId = item.value("tabId", state.tabs[0].id);
            b.tabId = findTabById(state, savedTabId) ? savedTabId : state.tabs[0].id;
            b.templateId 	   = tmplt->id;
            b.packId 		   = tmplt->packId;
            b.color 		   = tmplt->color;
            b.codeFormat 	   = tmplt->codeFormat;
            b.cppFormat        = tmplt->cppFormat;
            b.info 			   = tmplt->info;
            b.docUrl 		   = tmplt->docUrl;
            b.kind 			   = tmplt->kind;
            b.isEntry          = tmplt->isEntry;
            b.isTopLevel       = tmplt->isTopLevel;
            b.isFunction       = tmplt->isFunction;
            b.topLevelPriority = tmplt->topLevelPriority;
            b.emitsCode        = tmplt->emitsCode;
            b.blockOpen        = tmplt->blockOpen;
            b.blockClose       = tmplt->blockClose;

            b.arguments = tmplt->defaultArguments;
            if (item.contains("arguments") && item["arguments"].is_array())
            {
                const json& savedArgs = item["arguments"];
                for (int i = 0; i < int(b.arguments.size()) && i < int(savedArgs.size()); i++)
                {
                    if (savedArgs[i].is_string())
                        b.arguments[i] = savedArgs[i].get<std::string>();
                }
            }

            b.label = buildBlockCode(b.codeFormat, b.arguments);
            b.partsNeedToUpdate = true;
            b.rect = {
                x,
                y,
                std::max(72.0f, float(b.label.size()) * 8.0f + 28.0f),
                (tmplt->kind == BlockKind::Container) ? (CONTAINER_HEADER_H + CONTAINER_MIN_INNER_H + CONTAINER_FOOTER_H) : getBlockHeaderHeight(tmplt->kind)
            };

            b.nextId = item.value("nextId", -1);
            b.prevId = item.value("prevId", -1);
            b.parentId = item.value("parentId", -1);
            b.firstChildId = item.value("firstChildId", -1);

            state.zOrder.push_back(savedId);
            maxBlockId = std::max(maxBlockId, savedId);
        }

        state.nextId = maxBlockId + 1;

        // Clean any links pointing to missing blocks so the tree always stays valid
        for (auto& [id, b] : state.blocks)
        {
            if (b.nextId != -1 && !state.blocks.contains(b.nextId))       b.nextId = -1;
            if (b.prevId != -1 && !state.blocks.contains(b.prevId))       b.prevId = -1;
            if (b.parentId != -1 && !state.blocks.contains(b.parentId))     b.parentId = -1;
            if (b.firstChildId != -1 && !state.blocks.contains(b.firstChildId)) b.firstChildId = -1;
        }

        layoutAllBlocks(state);
        markCodeNeedToUpdate(state);
        rebuildCodeCacheIfNeeded(state);

        state.currentProjectPath = toUtf8(inPath);
        state.projectDisplayName = toUtf8(inPath.filename());
        state.lastProjectPath = state.currentProjectPath;
        state.projectDirty = false;
        state.welcomeModalOpen = false;
        state.suppressDirtyTracking = false;

        saveAppSettings(state);
        updateWindowTitle(state);

        if (missingTemplates > 0)
        {
            state.buildStatusText = "Loaded with " + std::to_string(missingTemplates) + " missing block template(s) :o";
            state.buildStatusError = true;
        }
        else
        {
            state.buildStatusText = "Opened " + state.projectDisplayName + " :D";
            state.buildStatusError = false;
        }
        state.buildStatusTimestamp = SDL_GetTicks();
        return true;
    }
    catch (const std::exception& ex)
    {
        state.suppressDirtyTracking = false;
        state.buildStatusText = std::string("Project JSON error: ") + ex.what();
        state.buildStatusError = true;
        state.buildStatusTimestamp = SDL_GetTicks();
        return false;
    }
}

void createNewBlankProject(EditorState& state)
{
    state.suppressDirtyTracking = true;
    resetEditorForProjectSwitch(state);

    state.camX = 0.0f;
    state.camY = 0.0f;
    state.zoom = 1.0f;

    if (const BlockTemplate* launchTmplt = findTemplateById(state.blockTemplates, "cpp.on_launch"))
        spawnBlock(state, *launchTmplt, 48.0f, 36.0f);

    layoutAllBlocks(state);
    markCodeNeedToUpdate(state);
    rebuildCodeCacheIfNeeded(state);

    state.currentProjectPath.clear();
    state.projectDisplayName = "Untitled";
    state.projectDirty = false;
    state.welcomeModalOpen = false;
    state.suppressDirtyTracking = false;
    updateWindowTitle(state);
}

void loadStarterMiniGameProject(EditorState& state)
{
    state.suppressDirtyTracking = true;
    resetEditorForProjectSwitch(state);

    state.camX = 0.0f;
    state.camY = 0.0f;
    state.zoom = 1.0f;

    spawnStarterBlocks(state);
    markCodeNeedToUpdate(state);
    rebuildCodeCacheIfNeeded(state);

    state.currentProjectPath.clear();
    state.projectDisplayName = "Starter Mini-Game";
    state.projectDirty = false;
    state.welcomeModalOpen = false;
    state.suppressDirtyTracking = false;
    updateWindowTitle(state);
}

#pragma endregion

#pragma region Unsaved Changes Flow & Native Dialogs

void executeUnsavedActionNow(EditorState& state, PendingUnsavedAction action)
{
    switch (action)
    {
    case PendingUnsavedAction::NewProject:
        createNewBlankProject(state);
        break;
    case PendingUnsavedAction::OpenProject:
        openProjectOpenDialog(state);
        break;
    case PendingUnsavedAction::LoadStarter:
        loadStarterMiniGameProject(state);
        break;
    case PendingUnsavedAction::StartTutorial:
        startInteractiveTutorial(state);
        break;
    case PendingUnsavedAction::QuitApp:
        state.quitConfirmed = true;
        break;
    case PendingUnsavedAction::None:
    default:
        break;
    }
}

void requestProjectAction(EditorState& state, PendingUnsavedAction action)
{
    if (action == PendingUnsavedAction::None)
        return;

    if (!state.projectDirty)
    {
        executeUnsavedActionNow(state, action);
        return;
    }

    state.pendingConfirmAction = action;
    state.unsavedModalOpen = true;
}

static const SDL_DialogFileFilter kProjectFileFilters[] = {
    { "CuteeBlocks Project (*.json)", "json" },
    { "All Files (*.*)", "*" }
};

static void SDLCALL onProjectOpenDialogDone(void* userdata, const char* const* filelist, int)
{
    EditorState* state = static_cast<EditorState*>(userdata);
    if (!state || !state->projectDialogMutex)
        return;

    SDL_LockMutex(state->projectDialogMutex);
    if (filelist && filelist[0] && filelist[0][0])
    {
        state->pendingProjectAction = EditorState::PendingProjectDialog::Open;
        state->pendingProjectPath = filelist[0];
    }
    else
    {
        state->pendingProjectAction = EditorState::PendingProjectDialog::Cancelled;
        state->pendingProjectPath.clear();
    }
    SDL_UnlockMutex(state->projectDialogMutex);
}

static void SDLCALL onProjectSaveDialogDone(void* userdata, const char* const* filelist, int)
{
    EditorState* state = static_cast<EditorState*>(userdata);
    if (!state || !state->projectDialogMutex)
        return;

    SDL_LockMutex(state->projectDialogMutex);
    if (filelist && filelist[0] && filelist[0][0])
    {
        state->pendingProjectAction = EditorState::PendingProjectDialog::Save;
        state->pendingProjectPath = filelist[0];
    }
    else
    {
        state->pendingProjectAction = EditorState::PendingProjectDialog::Cancelled;
        state->pendingProjectPath.clear();
    }
    SDL_UnlockMutex(state->projectDialogMutex);
}

void openProjectOpenDialog(EditorState& state)
{
    if (!state.projectDialogMutex)
        state.projectDialogMutex = SDL_CreateMutex();

    std::string defLoc = toUtf8(getProjectsDefaultDir() / "");
    SDL_ShowOpenFileDialog(onProjectOpenDialogDone, &state, state.mainWindow,
        kProjectFileFilters, 2, defLoc.c_str(), false);
}

void openProjectSaveDialog(EditorState& state, bool saveAs, PendingUnsavedAction afterSaveAction)
{
    if (!saveAs && !state.currentProjectPath.empty())
    {
        if (saveProjectToFile(state, state.currentProjectPath) && afterSaveAction != PendingUnsavedAction::None)
            executeUnsavedActionNow(state, afterSaveAction);
        return;
    }

    if (!state.projectDialogMutex)
        state.projectDialogMutex = SDL_CreateMutex();

    state.afterSaveAction = afterSaveAction;

    filesystem::path defPath = !state.currentProjectPath.empty()
        ? fromUtf8(state.currentProjectPath.c_str())
        : (getProjectsDefaultDir() / "my_project.json");
    std::string defStr = toUtf8(defPath);

    SDL_ShowSaveFileDialog(onProjectSaveDialogDone, &state, state.mainWindow,
        kProjectFileFilters, 2, defStr.c_str());
}

void pollProjectDialogs(EditorState& state)
{
    if (!state.projectDialogMutex)
        return;

    EditorState::PendingProjectDialog action = EditorState::PendingProjectDialog::None;
    std::string path;

    SDL_LockMutex(state.projectDialogMutex);
    if (state.pendingProjectAction != EditorState::PendingProjectDialog::None)
    {
        action = state.pendingProjectAction;
        path = std::move(state.pendingProjectPath);
        state.pendingProjectAction = EditorState::PendingProjectDialog::None;
        state.pendingProjectPath.clear();
    }
    SDL_UnlockMutex(state.projectDialogMutex);

    if (action == EditorState::PendingProjectDialog::Open)
    {
        loadProjectFromFile(state, path);
    }
    else if (action == EditorState::PendingProjectDialog::Save)
    {
        PendingUnsavedAction nextAction = state.afterSaveAction;
        state.afterSaveAction = PendingUnsavedAction::None;

        if (saveProjectToFile(state, path) && nextAction != PendingUnsavedAction::None)
            executeUnsavedActionNow(state, nextAction);
    }
    else if (action == EditorState::PendingProjectDialog::Cancelled)
    {
        state.afterSaveAction = PendingUnsavedAction::None;
    }
}

#pragma endregion