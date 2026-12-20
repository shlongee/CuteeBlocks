// CodeGenerator.cpp : Walks top-level declarations & entry Hat blocks across tabs, builds C++ source, and launches builds
// link:HOW_IT_WORKS.md:Generating%20Code%20and%20Compiling

#include "CodeGenerator.h"
#include "BlockTree.h"
#include "Compiler.h"
#include <algorithm>
#include <sstream>
#include <vector>

#pragma region Tree Walking Helpers

struct TopLevelNodeRef
{
    int blockId  = -1;
    int priority = 20;
    int tabOrder = 0;
    float posY   = 0.0f;
};

// Returns IDs of all root "On launch" Hat blocks in one tab sorted top-to-bottom
static std::vector<int> getSortedEntryIdsInTab(const EditorState& state, int tabId)
{
    std::vector<int> entryIds;
    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (block && block->tabId == tabId && block->isEntry && block->prevId == -1 && block->parentId == -1)
            entryIds.push_back(id);
    }

    std::sort(entryIds.begin(), entryIds.end(), [&](int idA, int idB) {
        const Block* a = findBlock(state, idA);
        const Block* b = findBlock(state, idB);
        return (a ? a->rect.y : 0.0f) < (b ? b->rect.y : 0.0f);
    });
    return entryIds;
}

// Collects all root-level top-level declaration nodes across all tabs, sorted by:
// 1. priority (10 = struct/enum types, 20 = globals, 30 = functions)
// 2. tab order, 3. vertical Y position, 4. block ID
static std::vector<TopLevelNodeRef> getSortedTopLevelNodes(const EditorState& state)
{
    std::vector<TopLevelNodeRef> nodes;
    int maxSteps = int(state.blocks.size()) + 1;

    for (int tabOrder = 0; tabOrder < int(state.tabs.size()); tabOrder++)
    {
        int tabId = state.tabs[tabOrder].id;
        for (int id : state.zOrder)
        {
            const Block* root = findBlock(state, id);
            if (!root || root->tabId != tabId || !root->isTopLevel || root->prevId != -1 || root->parentId != -1)
                continue;

            int curId = id;
            for (int step = 0; curId != -1 && step < maxSteps; step++)
            {
                const Block* b = findBlock(state, curId);
                if (!b)
                    break;

                if (b->isTopLevel && b->emitsCode)
                    nodes.push_back({ b->id, b->topLevelPriority, tabOrder, b->rect.y });

                curId = b->nextId;
            }
        }
    }

    std::sort(nodes.begin(), nodes.end(), [](const TopLevelNodeRef& a, const TopLevelNodeRef& b) {
        if (a.priority != b.priority) return a.priority < b.priority;
        if (a.tabOrder != b.tabOrder) return a.tabOrder < b.tabOrder;
        if (std::abs(a.posY - b.posY) > 0.01f) return a.posY < b.posY;
        return a.blockId < b.blockId;
    });

    return nodes;
}


static void pushPrefixedLines(const std::string& pad, const std::string& text, int blockId,
    std::vector<std::string>& outLines, std::vector<int>& outIds)
{
    size_t start = 0;
    while (start <= text.size())
    {
        size_t nl = text.find('\n', start);
        std::string line = (nl == std::string::npos) ? text.substr(start) : text.substr(start, nl - start);
        outLines.push_back(pad + line);
        outIds.push_back(blockId);
        if (nl == std::string::npos)
            break;
        start = nl + 1;
    }
}

// Emits a single top-level declaration (or a full inner chain if followNext == true)
static void collectCodeLinesDepth(const EditorState& state, int startId, int indent, bool followNext,
    std::vector<std::string>& outLines, std::vector<int>& outIds, int depth, int maxDepth)
{
    std::string pad(indent * 2, ' ');
    int loopedId = startId;
    int steps = 0;

    while (loopedId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        const Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        if (!b->emitsCode)
        {
            if (!followNext)
                break;
            loopedId = b->nextId;
            continue;
        }

        std::string emitSrc = b->cppFormat.empty() ? b->label : buildBlockCode(b->cppFormat, b->arguments);
        if (b->kind == BlockKind::Container)
        {
            pushPrefixedLines(pad, emitSrc + b->blockOpen, b->id, outLines, outIds);

            if (b->firstChildId != -1)
                collectCodeLinesDepth(state, b->firstChildId, indent + 1, true, outLines, outIds, depth + 1, maxDepth);

            pushPrefixedLines(pad, b->blockClose, b->id, outLines, outIds);
        }
        else
        {
            pushPrefixedLines(pad, emitSrc, b->id, outLines, outIds);
        }

        if (!followNext)
            break;

        loopedId = b->nextId;
    }
}

static void collectPacksInSubtreeDepth(const EditorState& state, int startId,
    std::vector<std::string>& outUsed, int depth, int maxDepth)
{
    int loopedId = startId;
    int steps = 0;

    while (loopedId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        const Block* b = findBlock(state, loopedId);
        if (!b)
            break;

        if (b->emitsCode && !b->packId.empty() &&
            std::find(outUsed.begin(), outUsed.end(), b->packId) == outUsed.end())
        {
            outUsed.push_back(b->packId);
        }
        if (b->firstChildId != -1)
            collectPacksInSubtreeDepth(state, b->firstChildId, outUsed, depth + 1, maxDepth);

        loopedId = b->nextId;
    }
}

static std::vector<std::string> collectUsedPackIds(const EditorState& state)
{
    std::vector<std::string> used;
    int maxDepth = int(state.blocks.size()) + 1;

    for (const ScriptTab& tab : state.tabs)
    {
        for (int id : state.zOrder)
        {
            const Block* b = findBlock(state, id);
            if (!b || b->tabId != tab.id || b->prevId != -1 || b->parentId != -1)
                continue;

            if (b->isTopLevel || b->isEntry)
                collectPacksInSubtreeDepth(state, id, used, 0, maxDepth);
        }
    }
    return used;
}

#pragma endregion

#pragma region Public Functions

void rebuildCodeCacheIfNeeded(EditorState& state)
{
    if (!state.codeCache.needToUpdate)
        return;

    state.codeCache.displayLines.clear();
    state.codeCache.lineBlockIds.clear();

    auto pushBoilerplate = [&](const std::string& line) {
        state.codeCache.displayLines.push_back(line);
        state.codeCache.lineBlockIds.push_back(-1);
    };

    // 1. Gather #includes dynamically from whichever library packs are used on canvas
    std::vector<std::string> usedPackIds = collectUsedPackIds(state);
    PackBuildRequirements requirements = gatherPackBuildRequirements(state.packs, usedPackIds);

    for (const std::string& inc : requirements.includes)
        pushBoilerplate("#include " + inc);
    if (!requirements.includes.empty())
        pushBoilerplate("");

    // 2. Emit top-level Types (struct/enum), Globals, Function prototypes, and Function bodies above main()
    int maxDepth = int(state.blocks.size()) + 1;
    std::vector<TopLevelNodeRef> topNodes = getSortedTopLevelNodes(state);

    std::vector<int> typeAndGlobalIds;
    std::vector<int> functionIds;
    for (const TopLevelNodeRef& ref : topNodes)
    {
        const Block* b = findBlock(state, ref.blockId);
        if (!b)
            continue;
        if (b->isFunction)
            functionIds.push_back(ref.blockId);
        else
            typeAndGlobalIds.push_back(ref.blockId);
    }

    for (int id : typeAndGlobalIds)
        collectCodeLinesDepth(state, id, 0, false, state.codeCache.displayLines, state.codeCache.lineBlockIds, 0, maxDepth);

    if (!typeAndGlobalIds.empty() && !functionIds.empty())
        pushBoilerplate("");

    // Emit forward declarations so functions can call each other regardless of tab or canvas order
    if (!functionIds.empty())
    {
        for (int funcId : functionIds)
        {
            if (const Block* fb = findBlock(state, funcId))
                pushBoilerplate(fb->label + ";");
        }
        pushBoilerplate("");

        for (int funcId : functionIds)
            collectCodeLinesDepth(state, funcId, 0, false, state.codeCache.displayLines, state.codeCache.lineBlockIds, 0, maxDepth);
    }

    if (!topNodes.empty())
        pushBoilerplate("");

    // 3. Emit int main() from "On launch" Hat stacks across tabs
    pushBoilerplate("int main() {");

    bool showTabComments = (state.tabs.size() > 1);
    for (const ScriptTab& tab : state.tabs)
    {
        std::vector<int> rootIds = getSortedEntryIdsInTab(state, tab.id);
        if (rootIds.empty())
            continue;

        if (showTabComments)
            pushBoilerplate("  // === Tab: " + tab.name + " ===");

        for (int rootId : rootIds)
            collectCodeLinesDepth(state, rootId, 1, true, state.codeCache.displayLines, state.codeCache.lineBlockIds, 0, maxDepth);
    }

    pushBoilerplate("  return 0;");
    pushBoilerplate("}");

    state.codeCache.fullSource.clear();
    for (const std::string& line : state.codeCache.displayLines)
    {
        state.codeCache.fullSource += line;
        state.codeCache.fullSource.push_back('\n');
    }

    if (state.codeEditorInitialized)
    {
        state.codeEditor.SetText(state.codeCache.fullSource);
        state.codeEditor.ClearMarkers();
    }

    state.codeCache.needToUpdate = false;
}

void applyCompilerErrorMarkers(EditorState& state, const std::string& fullLog)
{
    if (!state.codeEditorInitialized)
        return;

    state.codeEditor.ClearMarkers();

    std::istringstream stream(fullLog);
    std::string line;
    while (std::getline(stream, line))
    {
        size_t pos = line.find("main.cpp:");
        if (pos == std::string::npos)
            continue;

        size_t lineStart = pos + 9;
        size_t colonAfterLine = line.find(':', lineStart);
        if (colonAfterLine == std::string::npos)
            continue;

        int lineNum = 0;
        try { lineNum = std::stoi(line.substr(lineStart, colonAfterLine - lineStart)); }
        catch (...) { continue; }

        if (lineNum <= 0)
            continue;

        bool isError = (line.find("error:") != std::string::npos || line.find("fatal error:") != std::string::npos);
        bool isWarn  = (line.find("warning:") != std::string::npos);
        if (!isError && !isWarn)
            continue;

        // TextEditor::AddMarker uses 0-based line indices while GCC outputs 1-based line numbers
        int markerLine = lineNum - 1;
        ImU32 badgeCol = isError ? vec4ToU32(withAlpha(state.theme.colors.statusError, 0.55f))   : vec4ToU32(withAlpha(state.theme.colors.statusWarning, 0.45f));
        ImU32 lineBg   = isError ? vec4ToU32(withAlpha(state.theme.colors.statusError, 0.35f))   : vec4ToU32(withAlpha(state.theme.colors.statusWarning, 0.20f));

        size_t msgPos = line.find(isError ? "error:" : "warning:");
        std::string msg = (msgPos != std::string::npos) ? line.substr(msgPos) : line;
        state.codeEditor.AddMarker(markerLine, badgeCol, lineBg, msg, msg);
    }
}

void triggerBuildAndRun(EditorState& state)
{
    std::vector<std::string> usedPackIds = collectUsedPackIds(state);
    PackBuildRequirements requirements = gatherPackBuildRequirements(state.packs, usedPackIds);

    ToolchainStatus status = checkToolchainStatus(requirements.requiredSdks);
    bool missingCompiler = !status.hasCompiler;
    bool missingAnySdk   = !status.missingSdks.empty();

    if (missingCompiler || missingAnySdk)
    {
        if (!state.setupDownload.mutex)
            state.setupDownload.mutex = SDL_CreateMutex();

        SDL_LockMutex(state.setupDownload.mutex);
        state.setupDownload.needCompiler    = missingCompiler;
        state.setupDownload.missingSdks     = status.missingSdks;
        state.setupDownload.folderExists    = status.folderExists;
        state.setupDownload.errorMessage.clear();
        state.setupDownload.finishedSuccess = false;
        state.setupDownload.mode            = SetupPlaqueMode::ConfirmDownload;
        SDL_UnlockMutex(state.setupDownload.mutex);
        return;
    }

    rebuildCodeCacheIfNeeded(state);

    BuildConfig config;
    config.cppSource    = state.codeCache.fullSource;
    config.linkFlags    = requirements.linkFlagsWindows;
    config.requiredSdks = requirements.requiredSdks;
    config.helperFiles  = requirements.helperFiles;
    config.windowedApp  = requirements.windowedApp;

    BuildResult result = buildAndRunCpp(config, state.runningGameProcess);
    state.buildStatusText      = result.statusText;
    state.buildStatusError     = !result.success;
    state.buildStatusTimestamp = SDL_GetTicks();

    if (result.success)
        state.codeEditor.ClearMarkers();
    else
        applyCompilerErrorMarkers(state, result.fullLog);
}

#pragma endregion