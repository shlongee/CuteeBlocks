// CodeGenerator.cpp : Walks top-level declarations & entry Hat blocks across tabs, builds C++ source, and launches builds
// link:HOW_IT_WORKS.md:Generating%20Code%20and%20Compiling

#include "CodeGenerator.h"
#include "BlockTree.h"
#include "Compiler.h"
#include <algorithm>
#include <sstream>
#include <vector>
#include <regex>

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

static std::string emitReporterExprDepth(const EditorState& state, const Block& rep,
    bool wrapIfBinary, int depth, int maxDepth);

static std::string buildCppWithSlotAwareness(
    const EditorState& state,
    const std::string& format,
    const std::vector<ArgSlot>& slots,
    bool wrapNestedBinary,
    int depth,
    int maxDepth)
{
    std::vector<std::string> parts;
    splitFormatParts(format, parts);

    std::string result;
    bool inStringLiteral = false;

    auto updateQuoteParity = [&](const std::string& seg) {
        bool escaped = false;
        for (char ch : seg)
        {
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') escaped = true;
            else if (ch == '"') inStringLiteral = !inStringLiteral;
        }
    };

    for (size_t i = 0; i < parts.size(); i++)
    {
        std::string seg = parts[i];
        bool hasSlotAfter = (i < slots.size()) && (i + 1 < parts.size());
        bool stripClosingQuoteFromPrev = false;

        if (hasSlotAfter && slots[i].reporterBlockId != -1)
        {
            bool prevParity = inStringLiteral;
            updateQuoteParity(seg);
            bool exactQuotedPlaceholder = inStringLiteral &&
                !seg.empty() && seg.back() == '"' &&
                !parts[i + 1].empty() && parts[i + 1].front() == '"';
            inStringLiteral = prevParity;

            if (exactQuotedPlaceholder)
            {
                seg.pop_back();
                stripClosingQuoteFromPrev = true;
            }
        }

        result += seg;
        updateQuoteParity(seg);

        if (!hasSlotAfter)
            continue;

        const ArgSlot& slot = slots[i];
        if (slot.reporterBlockId != -1)
        {
            if (const Block* rep = findBlock(state, slot.reporterBlockId); rep && depth < maxDepth)
            {
                std::string expr = emitReporterExprDepth(state, *rep, wrapNestedBinary, depth + 1, maxDepth);
                if (stripClosingQuoteFromPrev)
                {
                    result += "(std::string(" + expr + ").c_str())";
                    parts[i + 1].erase(0, 1); // Consume matching closing quote
                }
                else
                {
                    result += expr;
                }
                continue;
            }
        }

        if (inStringLiteral)
        {
            result += escapeCppStringLiteral(slot.literal);
        }
        else
        {
            std::string lit = slot.literal;
            if (slot.expectedType == ValueType::Number && slot.numericKind == NumericKind::Float &&
                !lit.empty() && lit.find('.') != std::string::npos &&
                lit.back() != 'f' && lit.back() != 'F')
            {
                bool plainDec = true;
                size_t start = (lit[0] == '-' || lit[0] == '+') ? 1 : 0;
                for (size_t k = start; k < lit.size(); k++)
                {
                    unsigned char ch = static_cast<unsigned char>(lit[k]);
                    if (!std::isdigit(ch) && ch != '.') { plainDec = false; break; }
                }
                if (plainDec && lit.size() > start)
                    lit.push_back('f');
            }
            result += lit;
        }
    }

    return result;
}

static std::string emitReporterExprDepth(const EditorState& state, const Block& rep,
    bool wrapIfBinary, int depth, int maxDepth)
{
    const std::string& fmt = rep.cppFormat.empty() ? rep.codeFormat : rep.cppFormat;
    std::string expr = buildCppWithSlotAwareness(state, fmt, rep.slots, true, depth, maxDepth);
    if (wrapIfBinary && rep.needsParentheses)
        return "(" + expr + ")";
    return expr;
}

static std::string buildBlockCppHeader(const EditorState& state, const Block& b, int maxDepth)
{
    const std::string& fmt = b.cppFormat.empty() ? b.codeFormat : b.cppFormat;
    return buildCppWithSlotAwareness(state, fmt, b.slots, false, 0, maxDepth);
}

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

        if (b->kind == BlockKind::Container)
        {
            if (b->mutatorKind == "switch")
            {
                const std::string& fmt = b->cppFormat.empty() ? b->codeFormat : b->cppFormat;
                std::string hdr = buildCppWithSlotAwareness(state, fmt, b->slots, false, depth, maxDepth);
                pushPrefixedLines(pad, hdr + " {", b->id, outLines, outIds);
                for (size_t bi = 0; bi < b->branches.size(); bi++)
                {
                    const BlockBranch& br = b->branches[bi];
                    const std::string& brFmt = br.cppFormat.empty() ? br.codeFormat : br.cppFormat;
                    std::string brHdr = buildCppWithSlotAwareness(state, brFmt, br.slots, false, depth, maxDepth);
                    pushPrefixedLines(pad + "  ", brHdr + br.blockOpen, b->id, outLines, outIds);
                    if (br.firstChildId != -1)
                        collectCodeLinesDepth(state, br.firstChildId, indent + 2, true, outLines, outIds, depth + 1, maxDepth);
                    pushPrefixedLines(pad + "  ", br.blockClose, b->id, outLines, outIds);
                }
                pushPrefixedLines(pad, "}", b->id, outLines, outIds);
            }
            else if (!b->cppHeaderLines.empty())
            {
                for (const std::string& hLine : b->cppHeaderLines)
                    pushPrefixedLines(pad, buildCppWithSlotAwareness(state, hLine, b->slots, false, depth, maxDepth), b->id, outLines, outIds);
                if (!b->branches.empty() && b->branches[0].firstChildId != -1)
                    collectCodeLinesDepth(state, b->branches[0].firstChildId, indent + 1, true, outLines, outIds, depth + 1, maxDepth);
                for (const std::string& fLine : b->cppFooterLines)
                    pushPrefixedLines(pad, fLine, b->id, outLines, outIds);
            }
            else
            {
                // Supports normal C-mouth, all-inline, AND mixed inline + braced branches!
                for (size_t bi = 0; bi < b->branches.size(); bi++)
                {
                    const BlockBranch& br = b->branches[bi];
                    const std::string& fmt = (bi == 0)
                        ? (b->cppFormat.empty() ? b->codeFormat : b->cppFormat)
                        : (br.cppFormat.empty() ? br.codeFormat : br.cppFormat);
                    const std::vector<ArgSlot>& slots = (bi == 0) ? b->slots : br.slots;
                    const std::string& openStr  = (bi == 0) ? b->blockOpen  : br.blockOpen;
                    const std::string& closeStr = (bi == 0) ? b->blockClose : br.blockClose;

                    std::string hdr = buildCppWithSlotAwareness(state, fmt, slots, false, depth, maxDepth);
                    if (br.isInline)
                    {
                        if (br.firstChildId != -1)
                        {
                            if (const Block* child = findBlock(state, br.firstChildId))
                                pushPrefixedLines(pad, hdr + " " + buildBlockCppHeader(state, *child, maxDepth), b->id, outLines, outIds);
                        }
                        else
                        {
                            pushPrefixedLines(pad, hdr + " { }", b->id, outLines, outIds);
                        }
                    }
                    else
                    {
                        pushPrefixedLines(pad, hdr + openStr, b->id, outLines, outIds);
                        if (br.firstChildId != -1)
                            collectCodeLinesDepth(state, br.firstChildId, indent + 1, true, outLines, outIds, depth + 1, maxDepth);
                        pushPrefixedLines(pad, closeStr, b->id, outLines, outIds);
                    }
                }
            }
        }
        else
        {
            pushPrefixedLines(pad, buildBlockCppHeader(state, *b, maxDepth), b->id, outLines, outIds);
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

        for (const ArgSlot& slot : b->slots)
        {
            if (slot.reporterBlockId != -1)
                collectPacksInSubtreeDepth(state, slot.reporterBlockId, outUsed, depth + 1, maxDepth);
        }

        for (const BlockBranch& br : b->branches)
        {
            for (const ArgSlot& slot : br.slots)
            {
                if (slot.reporterBlockId != -1)
                    collectPacksInSubtreeDepth(state, slot.reporterBlockId, outUsed, depth + 1, maxDepth);
            }
            if (br.firstChildId != -1)
                collectPacksInSubtreeDepth(state, br.firstChildId, outUsed, depth + 1, maxDepth);
        }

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

std::string getBlockFullCppText(const EditorState& state, const Block& b)
{
    int maxDepth = int(state.blocks.size()) + 1;
    if (!b.emitsCode)
        return "int main() { ... }";

    if (b.kind == BlockKind::Reporter)
        return emitReporterExprDepth(state, b, false, 0, maxDepth);

    if (!b.cppHeaderLines.empty())
    {
        std::string full;
        for (const std::string& hLine : b.cppHeaderLines)
        {
            if (!full.empty()) full.push_back('\n');
            full += buildCppWithSlotAwareness(state, hLine, b.slots, false, 0, maxDepth);
        }
        full += "\n  // ...";
        for (const std::string& fLine : b.cppFooterLines)
        {
            full.push_back('\n');
            full += fLine;
        }
        return full;
    }

    std::string header = buildBlockCppHeader(state, b, maxDepth);
    if (b.kind == BlockKind::Container)
        return header + b.blockOpen + "\n  // ...\n" + b.blockClose;
    return header;
}

std::string getBlockCppPreview(const EditorState& state, const Block& b)
{
    std::string raw = getBlockFullCppText(state, b);
    std::string oneLine;
    oneLine.reserve(raw.size());
    bool prevSpace = false;
    for (char ch : raw)
    {
        if (ch == '\r' || ch == '\n' || ch == '\t' || ch == ' ')
        {
            if (!prevSpace && !oneLine.empty())
                oneLine.push_back(' ');
            prevSpace = true;
        }
        else
        {
            oneLine.push_back(ch);
            prevSpace = false;
        }
    }
    while (!oneLine.empty() && oneLine.back() == ' ')
        oneLine.pop_back();
    return oneLine;
}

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

    std::vector<std::string> usedPackIds = collectUsedPackIds(state);
    PackBuildRequirements requirements = gatherPackBuildRequirements(state.packs, usedPackIds);

    for (const std::string& inc : requirements.includes)
        pushBoilerplate("#include " + inc);
    if (!requirements.includes.empty())
        pushBoilerplate("");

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

    if (!functionIds.empty())
    {
        for (int funcId : functionIds)
        {
            if (const Block* fb = findBlock(state, funcId))
                pushBoilerplate(buildBlockCppHeader(state, *fb, maxDepth) + ";");
        }
        pushBoilerplate("");

        for (int funcId : functionIds)
            collectCodeLinesDepth(state, funcId, 0, false, state.codeCache.displayLines, state.codeCache.lineBlockIds, 0, maxDepth);
    }

    if (!topNodes.empty())
        pushBoilerplate("");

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

    std::string newSource;
    for (const std::string& line : state.codeCache.displayLines)
    {
        newSource += line;
        newSource.push_back('\n');
    }

    if (newSource != state.codeCache.fullSource)
    {
        state.codeCache.fullSource = std::move(newSource);
        state.codeTextJustUpdated = true;
        if (state.codeEditorInitialized)
        {
            state.codeEditor.SetText(state.codeCache.fullSource);
            state.codeEditor.ClearMarkers();
        }
    }

    state.codeCache.needToUpdate = false;
}

void applyCompilerErrorMarkers(EditorState& state, const std::string& fullLog)
{
    state.errorBlockIds.clear();
    if (!state.codeEditorInitialized)
        return;

    state.codeEditor.ClearMarkers();
    if (fullLog.empty())
        return;

    // Matches: "main.cpp:42:15: error: ..." or "main.cpp:42: warning: ..."
    std::regex errRegex(R"(main\.cpp:(\d+)(?::\d+)?:\s*(error|fatal error|warning):\s*(.+))", std::regex::icase);
    std::istringstream stream(fullLog);
    std::string line;
    int maxLine = int(state.codeCache.displayLines.size());

    while (std::getline(stream, line))
    {
        std::smatch match;
        if (!std::regex_search(line, match, errRegex))
            continue;

        int lineNum = 0;
        try { lineNum = std::stoi(match[1].str()); }
        catch (...) { continue; }

        if (lineNum < 1 || lineNum > maxLine)
            continue;

        std::string kind = match[2].str();
        std::string msg  = match[3].str();
        bool isWarning = (kind == "warning" || kind == "Warning");
        ImU32 markerColor = vec4ToU32(isWarning ? state.theme.colors.statusWarning : state.theme.colors.statusError);
        state.codeEditor.AddMarker(size_t(lineNum - 1), markerColor, markerColor, msg, "");

        if (!isWarning && (lineNum - 1) < int(state.codeCache.lineBlockIds.size()))
        {
            int errBlockId = state.codeCache.lineBlockIds[lineNum - 1];
            if (errBlockId != -1 &&
                std::find(state.errorBlockIds.begin(), state.errorBlockIds.end(), errBlockId) == state.errorBlockIds.end())
            {
                state.errorBlockIds.push_back(errBlockId);
            }
        }
    }
}

static std::string translateCommonCompilerError(const EditorState& state, const std::string& rawStatus)
{
    std::string lineNum = "?";
    size_t linePos = rawStatus.find("Line ");
    if (linePos != std::string::npos)
    {
        size_t colon = rawStatus.find(':', linePos + 5);
        if (colon != std::string::npos)
            lineNum = rawStatus.substr(linePos + 5, colon - (linePos + 5));
    }

    auto extractQuoted = [](const std::string& s) -> std::string {
        size_t q1 = s.find('\'');
        size_t q2 = (q1 != std::string::npos) ? s.find('\'', q1 + 1) : std::string::npos;
        return (q1 != std::string::npos && q2 != std::string::npos) ? s.substr(q1 + 1, q2 - q1 - 1) : "";
    };

    if (rawStatus.find("was not declared in this scope") != std::string::npos)
        return buildBlockCode(tr(state, "gcc.undeclared", "Line {}: '{}' was not declared"), { lineNum, extractQuoted(rawStatus) });
    if (rawStatus.find("redeclaration of") != std::string::npos)
        return buildBlockCode(tr(state, "gcc.redeclared", "Line {}: '{}' is already declared"), { lineNum, extractQuoted(rawStatus) });
    if (rawStatus.find("expected ';'") != std::string::npos)
        return buildBlockCode(tr(state, "gcc.expected_semi", "Line {}: Missing ';' or syntax typo!"), { lineNum });
    if (rawStatus.find("cannot convert") != std::string::npos)
        return buildBlockCode(tr(state, "gcc.cannot_convert", "Line {}: Incompatible value types!"), { lineNum });
    if (rawStatus.find("no matching function") != std::string::npos)
        return buildBlockCode(tr(state, "gcc.no_match_fn", "Line {}: Wrong arguments passed to a function!"), { lineNum });

    return rawStatus;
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
    state.buildStatusText = result.success
        ? result.statusText
        : translateCommonCompilerError(state, result.statusText);
    state.buildStatusError     = !result.success;
    state.buildStatusFullLog   = result.fullLog;
    state.buildStatusTimestamp = SDL_GetTicks();

    if (result.success)
    {
        state.errorBlockIds.clear();
        state.codeEditor.ClearMarkers();
    }
    else
        applyCompilerErrorMarkers(state, result.fullLog);
}

#pragma endregion