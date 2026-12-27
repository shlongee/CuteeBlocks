// CodeGenerator.cpp : Walks top-level declarations & entry Hat blocks across tabs, builds C++ source & launches builds

#include "CodeGenerator.h"
#include "BlockTree.h"
#include "Compiler.h"
#include "CuteeUtils.h"
#include "Localization.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>
#include <sstream>
#include <vector>

#pragma region Tree Walking Helpers

struct TopLevelNodeRef
{
    int   blockId = -1;
    int   priority = 20;
    int   tabOrder = 0;
    float positionY = 0.0f;
};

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
        const Block* blockA = findBlock(state, idA);
        const Block* blockB = findBlock(state, idB);
        return (blockA ? blockA->rect.y : 0.0f) < (blockB ? blockB->rect.y : 0.0f);
    });
    return entryIds;
}

// Priority order: 10 = struct/enum types, 20 = globals, 30 = functions (then tab order, Y, ID)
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

            int currentId = id;
            for (int step = 0; currentId != -1 && step < maxSteps; step++)
            {
                const Block* block = findBlock(state, currentId);
                if (!block)
                    break;

                if (block->isTopLevel && block->emitsCode)
                    nodes.push_back({ block->id, block->topLevelPriority, tabOrder, block->rect.y });
                currentId = block->nextId;
            }
        }
    }

    std::sort(nodes.begin(), nodes.end(), [](const TopLevelNodeRef& left, const TopLevelNodeRef& right) {
        if (left.priority != right.priority)   return left.priority < right.priority;
        if (left.tabOrder != right.tabOrder)   return left.tabOrder < right.tabOrder;
        if (std::abs(left.positionY - right.positionY) > 0.01f) return left.positionY < right.positionY;
        return left.blockId < right.blockId;
    });
    return nodes;
}

static void pushPrefixedLines(const std::string& indentText, const std::string& text, int blockId,
    std::vector<std::string>& outLines, std::vector<int>& outBlockIds)
{
    std::size_t start = 0;
    while (start <= text.size())
    {
        std::size_t newlinePos = text.find('\n', start);
        std::string line = (newlinePos == std::string::npos) ? text.substr(start) : text.substr(start, newlinePos - start);
        outLines.push_back(indentText + line);
        outBlockIds.push_back(blockId);
        if (newlinePos == std::string::npos)
            break;
        start = newlinePos + 1;
    }
}

static std::string escapePercentForPrintf(const std::string& rawText)
{
    std::string escaped;
    escaped.reserve(rawText.size() + 4);
    for (char ch : rawText)
    {
        if (ch == '%')
            escaped += "%%";
        else
            escaped.push_back(ch);
    }
    return escaped;
}

static std::string emitReporterExpressionDepth(const EditorState& state, const Block& reporter,
    bool wrapIfBinary, int depth, int maxDepth);

static std::string buildCppWithSlotAwareness(
    const EditorState& state,
    const std::string& format,
    const std::vector<ArgumentSlot>& slots,
    bool wrapNestedBinary,
    bool escapePrintfLabelSlot0,
    int depth,
    int maxDepth)
{
    std::vector<std::string> parts;
    splitFormatParts(format, parts);

    std::string result;
    bool inStringLiteral = false;

    auto updateQuoteParity = [&](const std::string& segment) {
        bool escaped = false;
        for (char ch : segment)
        {
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') escaped = true;
            else if (ch == '"') inStringLiteral = !inStringLiteral;
        }
    };

    for (std::size_t index = 0; index < parts.size(); index++)
    {
        std::string segment = parts[index];
        bool hasSlotAfter = (index < slots.size()) && (index + 1 < parts.size());
        bool stripClosingQuoteFromNext = false;

        // If a std::string Reporter plugs directly into a quoted `"{}"` placeholder, drop the quotes cleanly
        if (hasSlotAfter && slots[index].reporterBlockId != -1)
        {
            bool previousParity = inStringLiteral;
            updateQuoteParity(segment);
            bool exactQuotedPlaceholder = inStringLiteral &&
                !segment.empty() && segment.back() == '"' &&
                !parts[index + 1].empty() && parts[index + 1].front() == '"';
            inStringLiteral = previousParity;

            if (exactQuotedPlaceholder)
            {
                segment.pop_back();
                stripClosingQuoteFromNext = true;
            }
        }

        result += segment;
        updateQuoteParity(segment);

        if (!hasSlotAfter)
            continue;

        const ArgumentSlot& slot = slots[index];
        if (slot.reporterBlockId != -1)
        {
            if (const Block* reporter = findBlock(state, slot.reporterBlockId); reporter && depth < maxDepth)
            {
                std::string expression = emitReporterExpressionDepth(state, *reporter, wrapNestedBinary, depth + 1, maxDepth);
                if (stripClosingQuoteFromNext)
                {
                    result += "(std::string(" + expression + ").c_str())";
                    parts[index + 1].erase(0, 1);
                }
                else
                {
                    result += expression;
                }
                continue;
            }
        }

        if (inStringLiteral)
        {
            std::string safeLiteral = (escapePrintfLabelSlot0 && index == 0)
                ? escapePercentForPrintf(slot.literal)
                : slot.literal;
            result += escapeCppStringLiteral(safeLiteral);
        }
        else
        {
            std::string literal = slot.literal;
            if (slot.expectedType == ValueType::Number && slot.numericKind == NumericKind::Float &&
                !literal.empty() && literal.find('.') != std::string::npos &&
                literal.back() != 'f' && literal.back() != 'F')
            {
                bool isDecimal = true;
                std::size_t start = (literal[0] == '-' || literal[0] == '+') ? 1 : 0;
                for (std::size_t charIndex = start; charIndex < literal.size(); charIndex++)
                {
                    unsigned char ch = static_cast<unsigned char>(literal[charIndex]);
                    if (!std::isdigit(ch) && ch != '.') { isDecimal = false; break; }
                }
                if (isDecimal && literal.size() > start)
                    literal.push_back('f');
            }
            result += literal;
        }
    }

    return result;
}

static bool usesPrintfLabelSlot0(const Block& block)
{
    return block.templateId == "raylib.draw_text_number" ||
           block.templateId == "raylib.draw_text_float";
}

static std::string emitReporterExpressionDepth(const EditorState& state, const Block& reporter,
    bool wrapIfBinary, int depth, int maxDepth)
{
    const std::string& format = reporter.cppFormat.empty() ? reporter.codeFormat : reporter.cppFormat;
    std::string expression = buildCppWithSlotAwareness(state, format, reporter.slots, true, false, depth, maxDepth);
    return (wrapIfBinary && reporter.needsParentheses) ? ("(" + expression + ")") : expression;
}

static std::string buildBlockCppHeader(const EditorState& state, const Block& block, int maxDepth)
{
    const std::string& format = block.cppFormat.empty() ? block.codeFormat : block.cppFormat;
    return buildCppWithSlotAwareness(state, format, block.slots, false, usesPrintfLabelSlot0(block), 0, maxDepth);
}

static void collectCodeLinesDepth(const EditorState& state, int startId, int indentLevel, bool followNext,
    std::vector<std::string>& outLines, std::vector<int>& outBlockIds, int depth, int maxDepth)
{
    std::string indentText(indentLevel * 2, ' ');
    int currentId = startId;
    int steps = 0;

    while (currentId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        const Block* block = findBlock(state, currentId);
        if (!block)
            break;

        if (!block->emitsCode)
        {
            if (!followNext)
                break;
            currentId = block->nextId;
            continue;
        }

        if (block->kind == BlockKind::Container)
        {
            if (block->mutatorKind == "switch")
            {
                const std::string& format = block->cppFormat.empty() ? block->codeFormat : block->cppFormat;
                std::string header = buildCppWithSlotAwareness(state, format, block->slots, false, false, depth, maxDepth);
                pushPrefixedLines(indentText, header + " {", block->id, outLines, outBlockIds);
                for (const BlockBranch& branch : block->branches)
                {
                    const std::string& branchFormat = branch.cppFormat.empty() ? branch.codeFormat : branch.cppFormat;
                    std::string branchHeader = buildCppWithSlotAwareness(state, branchFormat, branch.slots, false, false, depth, maxDepth);
                    pushPrefixedLines(indentText + "  ", branchHeader + branch.blockOpen, block->id, outLines, outBlockIds);
                    if (branch.firstChildId != -1)
                        collectCodeLinesDepth(state, branch.firstChildId, indentLevel + 2, true, outLines, outBlockIds, depth + 1, maxDepth);
                    pushPrefixedLines(indentText + "  ", branch.blockClose, block->id, outLines, outBlockIds);
                }
                pushPrefixedLines(indentText, "}", block->id, outLines, outBlockIds);
            }
            else if (!block->cppHeaderLines.empty())
            {
                for (const std::string& headerLine : block->cppHeaderLines)
                {
                    pushPrefixedLines(
                        indentText,
                        buildCppWithSlotAwareness(state, headerLine, block->slots, false, false, depth, maxDepth),
                        block->id, outLines, outBlockIds
                    );
                }
                if (!block->branches.empty() && block->branches[0].firstChildId != -1)
                    collectCodeLinesDepth(state, block->branches[0].firstChildId, indentLevel + 1, true, outLines, outBlockIds, depth + 1, maxDepth);
                for (const std::string& footerLine : block->cppFooterLines)
                    pushPrefixedLines(indentText, footerLine, block->id, outLines, outBlockIds);
            }
            else
            {
                for (std::size_t branchIndex = 0; branchIndex < block->branches.size(); branchIndex++)
                {
                    const BlockBranch& branch = block->branches[branchIndex];
                    const std::string& format = (branchIndex == 0)
                        ? (block->cppFormat.empty() ? block->codeFormat : block->cppFormat)
                        : (branch.cppFormat.empty() ? branch.codeFormat : branch.cppFormat);
                    const std::vector<ArgumentSlot>& slots = (branchIndex == 0) ? block->slots : branch.slots;
                    const std::string& openText  = (branchIndex == 0) ? block->blockOpen  : branch.blockOpen;
                    const std::string& closeText = (branchIndex == 0) ? block->blockClose : branch.blockClose;

                    std::string header = buildCppWithSlotAwareness(state, format, slots, false, false, depth, maxDepth);
                    if (branch.isInline)
                    {
                        if (branch.firstChildId != -1)
                        {
                            if (const Block* child = findBlock(state, branch.firstChildId))
                            {
                                std::string childCode = buildBlockCppHeader(state, *child, maxDepth);
                                // Wrap inline // comments in braces so a following `else` is never commented out
                                if (childCode.starts_with("//"))
                                {
                                    pushPrefixedLines(indentText, header + openText, block->id, outLines, outBlockIds);
                                    pushPrefixedLines(indentText + "  ", childCode, child->id, outLines, outBlockIds);
                                    pushPrefixedLines(indentText, closeText, block->id, outLines, outBlockIds);
                                }
                                else
                                {
                                    pushPrefixedLines(indentText, header + " " + childCode, block->id, outLines, outBlockIds);
                                }
                            }
                        }
                        else
                        {
                            pushPrefixedLines(indentText, header + " { }", block->id, outLines, outBlockIds);
                        }
                    }
                    else
                    {
                        pushPrefixedLines(indentText, header + openText, block->id, outLines, outBlockIds);
                        if (branch.firstChildId != -1)
                            collectCodeLinesDepth(state, branch.firstChildId, indentLevel + 1, true, outLines, outBlockIds, depth + 1, maxDepth);
                        pushPrefixedLines(indentText, closeText, block->id, outLines, outBlockIds);
                    }
                }
            }
        }
        else
        {
            pushPrefixedLines(indentText, buildBlockCppHeader(state, *block, maxDepth), block->id, outLines, outBlockIds);
        }

        if (!followNext)
            break;
        currentId = block->nextId;
    }
}

static void collectPacksInSubtreeDepth(const EditorState& state, int startId,
    std::vector<std::string>& outUsedPackIds, int depth, int maxDepth)
{
    int currentId = startId;
    int steps = 0;

    while (currentId != -1 && steps++ < maxDepth && depth < maxDepth)
    {
        const Block* block = findBlock(state, currentId);
        if (!block)
            break;

        if (block->emitsCode && !block->packId.empty() &&
            std::find(outUsedPackIds.begin(), outUsedPackIds.end(), block->packId) == outUsedPackIds.end())
        {
            outUsedPackIds.push_back(block->packId);
        }

        for (const ArgumentSlot& slot : block->slots)
        {
            if (slot.reporterBlockId != -1)
                collectPacksInSubtreeDepth(state, slot.reporterBlockId, outUsedPackIds, depth + 1, maxDepth);
        }

        for (const BlockBranch& branch : block->branches)
        {
            for (const ArgumentSlot& slot : branch.slots)
            {
                if (slot.reporterBlockId != -1)
                    collectPacksInSubtreeDepth(state, slot.reporterBlockId, outUsedPackIds, depth + 1, maxDepth);
            }
            if (branch.firstChildId != -1)
                collectPacksInSubtreeDepth(state, branch.firstChildId, outUsedPackIds, depth + 1, maxDepth);
        }

        currentId = block->nextId;
    }
}

static std::vector<std::string> collectUsedPackIds(const EditorState& state)
{
    std::vector<std::string> usedPackIds;
    int maxDepth = int(state.blocks.size()) + 1;

    for (const ScriptTab& tab : state.tabs)
    {
        for (int id : state.zOrder)
        {
            const Block* block = findBlock(state, id);
            if (!block || block->tabId != tab.id || block->prevId != -1 || block->parentId != -1)
                continue;
            if (block->isTopLevel || block->isEntry)
                collectPacksInSubtreeDepth(state, id, usedPackIds, 0, maxDepth);
        }
    }
    return usedPackIds;
}

#pragma endregion

#pragma region Public Functions

std::string getBlockFullCppText(const EditorState& state, const Block& block)
{
    int maxDepth = int(state.blocks.size()) + 1;
    if (!block.emitsCode)
        return "int main() { ... }";

    if (block.kind == BlockKind::Reporter)
        return emitReporterExpressionDepth(state, block, false, 0, maxDepth);

    if (!block.cppHeaderLines.empty())
    {
        std::string fullText;
        for (const std::string& headerLine : block.cppHeaderLines)
        {
            if (!fullText.empty())
                fullText.push_back('\n');
            fullText += buildCppWithSlotAwareness(state, headerLine, block.slots, false, false, 0, maxDepth);
        }
        fullText += "\n  // ...";
        for (const std::string& footerLine : block.cppFooterLines)
        {
            fullText.push_back('\n');
            fullText += footerLine;
        }
        return fullText;
    }

    std::string header = buildBlockCppHeader(state, block, maxDepth);
    if (block.kind == BlockKind::Container)
        return header + block.blockOpen + "\n  // ...\n" + block.blockClose;
    return header;
}

std::string getBlockCppPreview(const EditorState& state, const Block& block)
{
    std::string rawText = getBlockFullCppText(state, block);
    std::string oneLine;
    oneLine.reserve(rawText.size());
    bool previousWasSpace = false;

    for (char ch : rawText)
    {
        if (ch == '\r' || ch == '\n' || ch == '\t' || ch == ' ')
        {
            if (!previousWasSpace && !oneLine.empty())
                oneLine.push_back(' ');
            previousWasSpace = true;
        }
        else
        {
            oneLine.push_back(ch);
            previousWasSpace = false;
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

    for (const std::string& includeHeader : requirements.includes)
        pushBoilerplate("#include " + includeHeader);
    if (!requirements.includes.empty())
        pushBoilerplate("");

    int maxDepth = int(state.blocks.size()) + 1;
    std::vector<TopLevelNodeRef> topLevelNodes = getSortedTopLevelNodes(state);

    std::vector<int> typeAndGlobalIds;
    std::vector<int> functionIds;
    for (const TopLevelNodeRef& nodeRef : topLevelNodes)
    {
        const Block* block = findBlock(state, nodeRef.blockId);
        if (!block)
            continue;
        if (block->isFunction)
            functionIds.push_back(nodeRef.blockId);
        else
            typeAndGlobalIds.push_back(nodeRef.blockId);
    }

    for (int id : typeAndGlobalIds)
        collectCodeLinesDepth(state, id, 0, false, state.codeCache.displayLines, state.codeCache.lineBlockIds, 0, maxDepth);

    if (!typeAndGlobalIds.empty() && !functionIds.empty())
        pushBoilerplate("");

    if (!functionIds.empty())
    {
        for (int functionId : functionIds)
        {
            if (const Block* functionBlock = findBlock(state, functionId))
                pushBoilerplate(buildBlockCppHeader(state, *functionBlock, maxDepth) + ";");
        }
        pushBoilerplate("");

        for (int functionId : functionIds)
            collectCodeLinesDepth(state, functionId, 0, false, state.codeCache.displayLines, state.codeCache.lineBlockIds, 0, maxDepth);
    }

    if (!topLevelNodes.empty())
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
        state.codeTextJustUpdated  = true;
        if (state.codePane.initialized)
        {
            state.codePane.editor.SetText(state.codeCache.fullSource);
            state.codePane.editor.ClearMarkers();
            if (state.codePane.initialized)
            {
                state.codePane.editor.SetText(state.codeCache.fullSource);
                state.codePane.editor.ClearMarkers();
                applyCodePaneBlockHighlights(state);
            }
        }
    }

    state.codeCache.needToUpdate = false;
}

void applyCompilerErrorMarkers(EditorState& state, const std::string& fullLog)
{
    state.status.errorBlockIds.clear();
    if (!state.codePane.initialized)
        return;

    state.codePane.editor.ClearMarkers();
    state.codePane.editor.ClearSquiggles();
    applyCodePaneBlockHighlights(state);
    if (fullLog.empty())
        return;

    static const std::regex kErrorRegex(
        R"(main\.cpp:(\d+)(?::\d+)?:\s*(error|fatal error|warning):\s*(.+))",
        std::regex::icase
    );

    std::istringstream stream(fullLog);
    std::string line;
    int maxLine = int(state.codeCache.displayLines.size());

    while (std::getline(stream, line))
    {
        std::smatch match;
        if (!std::regex_search(line, match, kErrorRegex))
            continue;

        int lineNumber = 0;
        try { lineNumber = std::stoi(match[1].str()); }
        catch (...) { continue; }

        if (lineNumber < 1 || lineNumber > maxLine)
            continue;

        std::size_t zeroBasedLine = std::size_t(lineNumber - 1);
        std::string kind          = match[2].str();
        std::string message       = match[3].str();
        bool isWarning            = startsWithIgnoreCase(kind, "warning");
        ImVec4 baseColor          = isWarning ? state.theme.colors.statusWarning : state.theme.colors.statusError;
        ImU32 markerColor         = vec4ToU32(withAlpha(baseColor, 0.50f));
        std::size_t glyphLength   = countUtf8Codepoints(state.codeCache.displayLines[zeroBasedLine]);

        state.codePane.editor.AddMarker(zeroBasedLine, markerColor, 0, message, "");
        if (glyphLength > 0)
        {
            state.codePane.editor.AddSquiggle(
                TextEditor::DocPos(zeroBasedLine, 0),
                TextEditor::DocPos(zeroBasedLine, glyphLength),
                2,
                markerColor,
                message,
                TextEditor::SquiggleStyle::background
            );
        }

        if (!isWarning && zeroBasedLine < state.codeCache.lineBlockIds.size())
        {
            int errorBlockId = state.codeCache.lineBlockIds[zeroBasedLine];
            if (errorBlockId != -1 &&
                std::find(state.status.errorBlockIds.begin(), state.status.errorBlockIds.end(), errorBlockId) ==
                    state.status.errorBlockIds.end())
            {
                state.status.errorBlockIds.push_back(errorBlockId);
            }
        }
    }
}

static ImU32 makeReadableLineColor(const SDL_Color& raw, bool baseIsLight)
{
    ImVec4 col(raw.r / 255.0f, raw.g / 255.0f, raw.b / 255.0f, 1.0f);
    float luma = 0.2126f * col.x + 0.7152f * col.y + 0.0722f * col.z;

    if (!baseIsLight && luma < 0.48f)
    {
        // Gently brighten darker block hues so text stays crisp on dark code backgrounds
        float lift = std::min(0.45f, 0.52f - luma);
        col.x = std::min(1.0f, col.x + (1.0f - col.x) * lift);
        col.y = std::min(1.0f, col.y + (1.0f - col.y) * lift);
        col.z = std::min(1.0f, col.z + (1.0f - col.z) * lift);
    }
    else if (baseIsLight && luma > 0.58f)
    {
        // Gently deepen bright block hues so text stays readable on light backgrounds
        float darken = std::min(0.45f, luma - 0.45f);
        col.x *= (1.0f - darken);
        col.y *= (1.0f - darken);
        col.z *= (1.0f - darken);
    }
    return vec4ToU32(col);
}

void applyCodePaneBlockHighlights(EditorState& state)
{
    if (!state.codePane.initialized)
        return;

    state.codePane.editor.ClearLineTextColors();
    std::size_t lineCount = std::min(state.codeCache.displayLines.size(), state.codeCache.lineBlockIds.size());
    for (std::size_t lineIndex = 0; lineIndex < lineCount; lineIndex++)
    {
        int blockId = state.codeCache.lineBlockIds[lineIndex];
        const Block* block = findBlock(state, blockId);
        if (!block)
            continue;

        state.codePane.editor.SetLineTextColor(lineIndex, makeReadableLineColor(block->color, state.theme.baseIsLight));
    }
}

static std::string translateCommonCompilerError(const EditorState& state, const std::string& rawStatus)
{
    std::string lineNumberText = "?";
    std::size_t linePos = rawStatus.find("Line ");
    if (linePos != std::string::npos)
    {
        std::size_t colonPos = rawStatus.find(':', linePos + 5);
        if (colonPos != std::string::npos)
            lineNumberText = rawStatus.substr(linePos + 5, colonPos - (linePos + 5));
    }

    auto extractQuotedToken = [](const std::string& text) -> std::string {
        std::size_t firstQuote  = text.find('\'');
        std::size_t secondQuote = (firstQuote != std::string::npos) ? text.find('\'', firstQuote + 1) : std::string::npos;
        return (firstQuote != std::string::npos && secondQuote != std::string::npos)
            ? text.substr(firstQuote + 1, secondQuote - firstQuote - 1)
            : "";
    };

    if (rawStatus.find("was not declared in this scope") != std::string::npos)
        return buildBlockCode(translateText(state, "gcc.undeclared", "Line {}: '{}' was not declared"), { lineNumberText, extractQuotedToken(rawStatus) });
    if (rawStatus.find("redeclaration of") != std::string::npos)
        return buildBlockCode(translateText(state, "gcc.redeclared", "Line {}: '{}' is already declared"), { lineNumberText, extractQuotedToken(rawStatus) });
    if (rawStatus.find("expected ';'") != std::string::npos)
        return buildBlockCode(translateText(state, "gcc.expected_semi", "Line {}: Missing ';' or syntax typo!"), { lineNumberText });
    if (rawStatus.find("cannot convert") != std::string::npos)
        return buildBlockCode(translateText(state, "gcc.cannot_convert", "Line {}: Incompatible value types!"), { lineNumberText });
    if (rawStatus.find("no matching function") != std::string::npos)
        return buildBlockCode(translateText(state, "gcc.no_match_fn", "Line {}: Wrong arguments passed to a function!"), { lineNumberText });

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
        state.setupDownload.finishedSuccess = false;
        state.setupDownload.errorMessage.clear();
        state.setupDownload.minimized = false;
        state.setupDownload.mode = SetupPlaqueMode::ConfirmDownload;
        SDL_UnlockMutex(state.setupDownload.mutex);
        return;
    }

    rebuildCodeCacheIfNeeded(state);

    BuildConfig config;
    config.cppSource    = state.codeCache.fullSource;
#ifdef __EMSCRIPTEN__
    config.linkFlags    = requirements.linkFlagsWeb;
#else
    config.linkFlags    = requirements.linkFlagsWindows;
#endif
    config.requiredSdks = requirements.requiredSdks;
    config.helperFiles  = requirements.helperFiles;
    config.windowedApp  = requirements.windowedApp;

    BuildResult result = buildAndRunCpp(config, state.status.runningGameProcess);

    if (result.success)
        state.tutorial.runCount++;

    state.status.text = result.success
        ? result.statusText
        : translateCommonCompilerError(state, result.statusText);
    state.status.isError   = !result.success;
    state.status.fullLog   = result.fullLog;
    state.status.timestamp = SDL_GetTicks();

    if (result.success)
    {
        state.status.errorBlockIds.clear();
        if (state.codePane.initialized)
        {
            state.codePane.editor.ClearMarkers();
            state.codePane.editor.ClearSquiggles();
            applyCodePaneBlockHighlights(state);
        }
    }
    else
    {
        applyCompilerErrorMarkers(state, result.fullLog);
    }
}

#pragma endregion