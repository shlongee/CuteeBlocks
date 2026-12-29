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

#pragma region Tree Walking & Shape Helpers

struct TopLevelNodeRef
{
    int   blockId = -1;
    int   priority = 20;
    int   tabOrder = 0;
    float positionY = 0.0f;
};

// Matches BlockCanvasRenderer / block_sdf.frag shapes (0=Block, 1=Capsule, 2=Hexagon, 3=StringBox, 4=ColorBox, 5=Octagon)
static int valueTypeToCodeShape(ValueType valueType)
{
    switch (valueType)
    {
    case ValueType::Bool:       return 2; // Pointed Hexagon < >
    case ValueType::String:     return 3; // Tight rounded rect
    case ValueType::Color:      return 4; // Soft rounded rect
    case ValueType::Vector2:
    case ValueType::Vector3:
    case ValueType::Rect:
    case ValueType::Struct:
    case ValueType::Resource:
    case ValueType::List:       return 5; // Beveled Octagon
    case ValueType::Number:
    case ValueType::Any:
    case ValueType::Comparable:
    default:                    return 1; // Rounded Capsule
    }
}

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

static void pushPrefixedLinesWithBoxes(const std::string& indentText, const std::string& text,
    const std::vector<CodeLineBox>& rawBoxes, const std::vector<CodeSpineBar>& activeSpines,
    int blockId, SDL_Color outerColor, bool flushVertical,
    std::vector<std::string>& outLines, std::vector<int>& outBlockIds,
    std::vector<std::vector<CodeLineBox>>& outLineBoxes,
    std::vector<std::vector<CodeSpineBar>>& outLineSpines)
{
    std::size_t indentCols = countUtf8Codepoints(indentText);
    std::size_t start      = 0;
    std::size_t colCursor  = 0;

    while (start <= text.size())
    {
        std::size_t newlinePos = text.find('\n', start);
        std::string line = (newlinePos == std::string::npos) ? text.substr(start) : text.substr(start, newlinePos - start);
        std::size_t lineCols = countUtf8Codepoints(line);

        std::vector<CodeLineBox> lineBoxes;
        if (lineCols > 0)
        {
            if (rawBoxes.empty())
            {
                lineBoxes.push_back({ indentCols, indentCols + lineCols, outerColor, 0, 0, false, flushVertical });
            }
            else
            {
                for (const CodeLineBox& box : rawBoxes)
                {
                    std::size_t s = std::max(box.startCol, colCursor);
                    std::size_t e = std::min(box.endCol, colCursor + lineCols);
                    if (e > s)
                    {
                        bool isFlush = (box.depth == 0) ? flushVertical : false;
                        lineBoxes.push_back({
                            (s - colCursor) + indentCols,
                            (e - colCursor) + indentCols,
                            box.rawColor,
                            box.depth,
                            box.shape,
                            box.isPill,
                            isFlush
                        });
                    }
                }
            }
        }

        outLines.push_back(indentText + line);
        outBlockIds.push_back(blockId);
        outLineBoxes.push_back(std::move(lineBoxes));
        outLineSpines.push_back(activeSpines);

        if (newlinePos == std::string::npos)
            break;
        start      = newlinePos + 1;
        colCursor += lineCols + 1;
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

static int registerEmbeddedAsset(EditorState& state, const std::string& relativePath)
{
    for (const EmbeddedAssetSpec& existing : state.codeCache.embeddedAssets)
        if (existing.relativePath == relativePath)
            return existing.resourceId;

    int newId = 2001 + int(state.codeCache.embeddedAssets.size());
    state.codeCache.embeddedAssets.push_back({ newId, relativePath });
    return newId;
}

static std::string getFileExtensionLower(const std::string& path)
{
    std::size_t dot = path.rfind('.');
    if (dot == std::string::npos)
        return "";
    std::string ext = path.substr(dot);
    for (char& ch : ext)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return ext;
}

static bool tryEmitEmbeddedLoadCall(EditorState& state, const Block& block,
    std::string& outLine, int boxDepth, std::vector<CodeLineBox>* outBoxes)
{
    if (!block.embedAsset || !isEmbeddableAssetBlock(block) || block.slots.size() < 2)
        return false;
    if (block.slots[1].reporterBlockId != -1 || block.slots[1].literal.empty())
        return false;

    std::string relPath    = block.slots[1].literal;
    std::string ext        = getFileExtensionLower(relPath);
    int resId              = registerEmbeddedAsset(state, relPath);
    std::string varName    = block.slots[0].literal;
    std::string escPath    = escapeCppStringLiteral(relPath);
    const std::string& tid = block.templateId;

    if (tid == "raylib.load_texture")
        outLine = "Texture2D " + varName + " = CuteLoadEmbeddedTexture(" + std::to_string(resId) + ", \"" + ext + "\", \"" + escPath + "\");";
    else if (tid == "raylib.assign_load_texture")
        outLine = varName + " = CuteLoadEmbeddedTexture(" + std::to_string(resId) + ", \"" + ext + "\", \"" + escPath + "\");";
    else if (tid == "raylib.load_sound")
        outLine = "Sound " + varName + " = CuteLoadEmbeddedSound(" + std::to_string(resId) + ", \"" + ext + "\", \"" + escPath + "\");";
    else if (tid == "raylib.assign_load_sound")
        outLine = varName + " = CuteLoadEmbeddedSound(" + std::to_string(resId) + ", \"" + ext + "\", \"" + escPath + "\");";
    else if (tid == "raylib.load_music")
        outLine = "Music " + varName + " = CuteLoadEmbeddedMusic(" + std::to_string(resId) + ", \"" + ext + "\", \"" + escPath + "\");";
    else if (tid == "raylib.assign_load_music")
        outLine = varName + " = CuteLoadEmbeddedMusic(" + std::to_string(resId) + ", \"" + ext + "\", \"" + escPath + "\");";
    else if ((tid == "raylib.load_font_unicode" || tid == "raylib.load_font") && block.slots.size() >= 3)
        outLine = "Font " + varName + " = CuteLoadEmbeddedFontUnicode(" + std::to_string(resId) + ", \"" + ext + "\", " + block.slots[2].literal + ", \"" + escPath + "\");";
    else if (tid == "raylib.assign_load_font_unicode" && block.slots.size() >= 3)
        outLine = varName + " = CuteLoadEmbeddedFontUnicode(" + std::to_string(resId) + ", \"" + ext + "\", " + block.slots[2].literal + ", \"" + escPath + "\");";
    else
        return false;

    if (outBoxes && !outLine.empty())
        outBoxes->push_back({ 0, countUtf8Codepoints(outLine), block.color, boxDepth, 0, false, false });
    return true;
}

static std::string emitReporterExpressionDepth(const EditorState& state, const Block& reporter,
    bool wrapIfBinary, int depth, int maxDepth, int boxDepth, std::vector<CodeLineBox>* outBoxes = nullptr);

static std::string buildCppWithSlotAwareness(
    const EditorState& state,
    const std::string& format,
    const std::vector<ArgumentSlot>& slots,
    const Block* ownerBlock,
    int ownerBranchIndex,
    SDL_Color ownerColor,
    int ownerShape,
    bool wrapNestedBinary,
    bool escapePrintfLabelSlot0,
    int depth,
    int maxDepth,
    int boxDepth,
    std::vector<CodeLineBox>* outBoxes = nullptr)
{
    // Fast exact path for tokenized unified Math & Logic blocks (supports arbitrary inline parens & functions!)
    if (ownerBlock &&
        (ownerBlock->templateId == "cpp.math_expr" || ownerBlock->templateId == "cpp.logic_expr") &&
        ownerBranchIndex < 0)
    {
        bool isLogic = (ownerBlock->templateId == "cpp.logic_expr");
        std::string exprOut;
        std::vector<CodeLineBox> localExprBoxes;
        if (isLogic && ownerBlock->logicNegated)
            exprOut += "!(";

        bool prevNoSpace = true;
        for (std::size_t si = 0; si < slots.size(); si++)
        {
            const ArgumentSlot& s  = slots[si];
            const std::string& tag = s.expectedTypeName;
            bool isClose = (tag == "__MATH_CLOSE__");
            bool isComma = (tag == "__MATH_COMMA__");
            bool isOpen  = (tag == "__MATH_OPEN__" || tag == "__MATH_FN__");
            bool isOp    = (tag == "__MATH_OP__" || tag == "__LOGIC_OP__");

            if (si > 0 && !prevNoSpace && !isClose && !isComma)
                exprOut += " ";

            if (isOpen || isClose || isComma || isOp)
            {
                std::size_t st = countUtf8Codepoints(exprOut);
                exprOut += s.literal;
                if (outBoxes && isOp)
                    localExprBoxes.push_back({ st, countUtf8Codepoints(exprOut), ownerColor, boxDepth + 1, 7, true, false });
            }
            else if (s.reporterBlockId != -1)
            {
                if (const Block* rep = findBlock(state, s.reporterBlockId); rep && depth < maxDepth)
                {
                    std::size_t baseCols = countUtf8Codepoints(exprOut);
                    std::vector<CodeLineBox> inner;
                    exprOut += emitReporterExpressionDepth(state, *rep, true, depth + 1, maxDepth, boxDepth + 1, outBoxes ? &inner : nullptr);
                    if (outBoxes)
                        for (const CodeLineBox& b : inner)
                            localExprBoxes.push_back({ b.startCol + baseCols, b.endCol + baseCols, b.rawColor, b.depth, b.shape, b.isPill, false });
                }
            }
            else
            {
                std::size_t st = countUtf8Codepoints(exprOut);
                exprOut += s.literal;
                if (outBoxes)
                    localExprBoxes.push_back({ st, countUtf8Codepoints(exprOut), ownerColor, boxDepth + 1, isLogic ? valueTypeToCodeShape(s.expectedType) : 1, true, false });
            }
            prevNoSpace = isOpen;
        }

        if (isLogic && ownerBlock->logicNegated)
            exprOut += ")";

        if (outBoxes && !exprOut.empty())
        {
            outBoxes->push_back({ 0, countUtf8Codepoints(exprOut), ownerColor, boxDepth, ownerShape, false, false });
            for (const CodeLineBox& b : localExprBoxes)
                outBoxes->push_back(b);
        }
        return exprOut;
    }

    // Expand `{0}` repeat-slot placeholders (e.g. `{}.erase({0}.begin() + ({}));`)
    std::string expandedFormat = format;
    if (!slots.empty() && expandedFormat.find("{0}") != std::string::npos)
    {
        const std::string& slot0Text = slots[0].literal;
        std::size_t pos = 0;
        while ((pos = expandedFormat.find("{0}", pos)) != std::string::npos)
        {
            expandedFormat.replace(pos, 3, slot0Text);
            pos += slot0Text.size();
        }
    }

    std::vector<std::string> parts;
    splitFormatParts(expandedFormat, parts);

    std::string result;
    std::vector<CodeLineBox> localBoxes;
    std::vector<CodeLineBox>* targetBoxes = outBoxes ? &localBoxes : nullptr;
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
                if (stripClosingQuoteFromNext)
                {
                    result += "(std::string(";
                    std::size_t baseCols = countUtf8Codepoints(result);
                    std::vector<CodeLineBox> innerBoxes;
                    result += emitReporterExpressionDepth(state, *reporter, wrapNestedBinary, depth + 1, maxDepth, boxDepth + 1, targetBoxes ? &innerBoxes : nullptr);
                    if (targetBoxes)
                    {
                        for (const CodeLineBox& b : innerBoxes)
                            targetBoxes->push_back({ b.startCol + baseCols, b.endCol + baseCols, b.rawColor, b.depth, b.shape, b.isPill, false });
                    }
                    result += ").c_str())";
                    parts[index + 1].erase(0, 1);
                }
                else
                {
                    std::size_t baseCols = countUtf8Codepoints(result);
                    std::vector<CodeLineBox> innerBoxes;
                    result += emitReporterExpressionDepth(state, *reporter, wrapNestedBinary, depth + 1, maxDepth, boxDepth + 1, targetBoxes ? &innerBoxes : nullptr);
                    if (targetBoxes)
                    {
                        for (const CodeLineBox& b : innerBoxes)
                            targetBoxes->push_back({ b.startCol + baseCols, b.endCol + baseCols, b.rawColor, b.depth, b.shape, b.isPill, false });
                    }
                }
                continue;
            }
        }

        std::string emittedLiteral;
        if (inStringLiteral)
        {
            std::string safeLiteral = (escapePrintfLabelSlot0 && index == 0)
                ? escapePercentForPrintf(slot.literal)
                : slot.literal;
            emittedLiteral = escapeCppStringLiteral(safeLiteral);
        }
        else
        {
            emittedLiteral = slot.literal;
            if (slot.expectedType == ValueType::Number && slot.numericKind == NumericKind::Float &&
                !emittedLiteral.empty() && emittedLiteral.find('.') != std::string::npos &&
                emittedLiteral.back() != 'f' && emittedLiteral.back() != 'F')
            {
                bool isDecimal = true;
                std::size_t start = (emittedLiteral[0] == '-' || emittedLiteral[0] == '+') ? 1 : 0;
                for (std::size_t charIndex = start; charIndex < emittedLiteral.size(); charIndex++)
                {
                    unsigned char ch = static_cast<unsigned char>(emittedLiteral[charIndex]);
                    if (!std::isdigit(ch) && ch != '.') { isDecimal = false; break; }
                }
                if (isDecimal && emittedLiteral.size() > start)
                    emittedLiteral.push_back('f');
            }
        }

        std::size_t litStart = countUtf8Codepoints(result);
        result += emittedLiteral;
        std::size_t litEnd = countUtf8Codepoints(result);
        if (targetBoxes && litEnd > litStart)
        {
            int pillShape = inStringLiteral ? 3 : valueTypeToCodeShape(slot.expectedType);
            if (!inStringLiteral && ownerBlock)
            {
                bool isCallOrFunc = ownerBlock->isFunction ||
                                    ownerBlock->templateId == "cpp.call_func" ||
                                    ownerBlock->templateId == "cpp.call_assign" ||
                                    ownerBlock->templateId == "cpp.val_call_expr";
                if (isCallOrFunc)
                {
                    pillShape = 6; // Function / Call argument pill
                }
                else if (slot.expectedType != ValueType::Color && ownerBranchIndex < 0)
                {
                    if (const FieldSpec* field = getBlockFieldSpec(state, *ownerBlock, int(index));
                        field && field->kind == FieldKind::Dropdown)
                    {
                        pillShape = 7; // Dropdown / Key / Operator pill (e.g. KEY_D, +=, BLEND_ADDITIVE)
                    }
                }
            }
            targetBoxes->push_back({ litStart, litEnd, ownerColor, boxDepth + 1, pillShape, true, false });
        }
    }

    if (outBoxes)
    {
        std::size_t totalCols = countUtf8Codepoints(result);
        if (totalCols > 0)
            outBoxes->push_back({ 0, totalCols, ownerColor, boxDepth, ownerShape, false, false });
        for (const CodeLineBox& b : localBoxes)
            outBoxes->push_back(b);
    }

    return result;
}

static bool usesPrintfLabelSlot0(const Block& block)
{
    return block.templateId == "raylib.draw_text_number" ||
           block.templateId == "raylib.draw_text_float";
}

static std::string emitReporterExpressionDepth(const EditorState& state, const Block& reporter,
    bool wrapIfBinary, int depth, int maxDepth, int boxDepth, std::vector<CodeLineBox>* outBoxes)
{
    const std::string& format = reporter.cppFormat.empty() ? reporter.codeFormat : reporter.cppFormat;
    int shape = valueTypeToCodeShape(reporter.returnType);

    if (!(wrapIfBinary && reporter.needsParentheses))
        return buildCppWithSlotAwareness(state, format, reporter.slots, &reporter, -1, reporter.color, shape, true, false, depth, maxDepth, boxDepth, outBoxes);

    std::string wrapped = "(";
    std::vector<CodeLineBox> innerBoxes;
    wrapped += buildCppWithSlotAwareness(state, format, reporter.slots, &reporter, -1, reporter.color, shape, true, false, depth, maxDepth, boxDepth, outBoxes ? &innerBoxes : nullptr);
    wrapped += ")";

    if (outBoxes)
    {
        std::size_t totalCols = countUtf8Codepoints(wrapped);
        outBoxes->push_back({ 0, totalCols, reporter.color, boxDepth, shape, false, false });
        for (const CodeLineBox& b : innerBoxes)
        {
            if (b.depth == boxDepth && !b.isPill)
                continue;
            outBoxes->push_back({ b.startCol + 1, b.endCol + 1, b.rawColor, b.depth, b.shape, b.isPill, false });
        }
    }
    return wrapped;
}

static std::string buildBlockCppHeader(const EditorState& state, const Block& block, int maxDepth,
    int boxDepth = 0, std::vector<CodeLineBox>* outBoxes = nullptr)
{
    const std::string& format = block.cppFormat.empty() ? block.codeFormat : block.cppFormat;
    int shape = (block.kind == BlockKind::Reporter) ? valueTypeToCodeShape(block.returnType) : 0;
    return buildCppWithSlotAwareness(state, format, block.slots, &block, -1, block.color, shape, false, usesPrintfLabelSlot0(block), 0, maxDepth, boxDepth, outBoxes);
}

static void collectCodeLinesDepth(EditorState& state, int startId, int indentLevel, bool followNext,
    std::vector<CodeSpineBar>& activeSpines,
    std::vector<std::string>& outLines, std::vector<int>& outBlockIds,
    std::vector<std::vector<CodeLineBox>>& outLineBoxes,
    std::vector<std::vector<CodeSpineBar>>& outLineSpines, int depth, int maxDepth)
{
    std::string indentText(indentLevel * 2, ' ');
    std::size_t thisCol = std::size_t(indentLevel * 2);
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
                std::vector<CodeLineBox> boxes;
                std::string header = buildCppWithSlotAwareness(state, format, block->slots, block, -1, block->color, 0, false, false, depth, maxDepth, 0, &boxes);
                header += " {";
                if (!boxes.empty())
                    boxes[0].endCol = countUtf8Codepoints(header);
                pushPrefixedLinesWithBoxes(indentText, header, boxes, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);

                activeSpines.push_back({ thisCol, block->color });
                for (const BlockBranch& branch : block->branches)
                {
                    const std::string& branchFormat = branch.cppFormat.empty() ? branch.codeFormat : branch.cppFormat;
                    std::vector<CodeLineBox> brBoxes;
                    std::string branchHeader = buildCppWithSlotAwareness(state, branchFormat, branch.slots, block, 0, block->color, 0, false, false, depth, maxDepth, 0, &brBoxes);
                    branchHeader += branch.blockOpen;
                    if (!brBoxes.empty())
                        brBoxes[0].endCol = countUtf8Codepoints(branchHeader);
                    pushPrefixedLinesWithBoxes(indentText + "  ", branchHeader, brBoxes, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);

                    activeSpines.push_back({ thisCol + 2, block->color });
                    if (branch.firstChildId != -1)
                        collectCodeLinesDepth(state, branch.firstChildId, indentLevel + 2, true, activeSpines, outLines, outBlockIds, outLineBoxes, outLineSpines, depth + 1, maxDepth);
                    activeSpines.pop_back();

                    pushPrefixedLinesWithBoxes(indentText + "  ", branch.blockClose, {}, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);
                }
                activeSpines.pop_back();

                pushPrefixedLinesWithBoxes(indentText, "}", {}, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);
            }
            else if (!block->cppHeaderLines.empty())
            {
                for (std::size_t hIdx = 0; hIdx < block->cppHeaderLines.size(); hIdx++)
                {
                    std::vector<CodeLineBox> boxes;
                    std::string line = buildCppWithSlotAwareness(state, block->cppHeaderLines[hIdx], block->slots, block, -1, block->color, 0, false, false, depth, maxDepth, 0, &boxes);
                    pushPrefixedLinesWithBoxes(indentText, line, boxes, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);
                }

                activeSpines.push_back({ thisCol, block->color });
                if (!block->branches.empty() && block->branches[0].firstChildId != -1)
                    collectCodeLinesDepth(state, block->branches[0].firstChildId, indentLevel + 1, true, activeSpines, outLines, outBlockIds, outLineBoxes, outLineSpines, depth + 1, maxDepth);
                activeSpines.pop_back();

                for (const std::string& footerLine : block->cppFooterLines)
                    pushPrefixedLinesWithBoxes(indentText, footerLine, {}, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);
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

                    std::vector<CodeLineBox> boxes;
                    std::string header = buildCppWithSlotAwareness(state, format, slots, block, (branchIndex == 0) ? -1 : int(branchIndex), block->color, 0, false, false, depth, maxDepth, 0, &boxes);
                    if (branch.isInline)
                    {
                        if (branch.firstChildId != -1)
                        {
                            if (const Block* child = findBlock(state, branch.firstChildId))
                            {
                                std::vector<CodeLineBox> childBoxes;
                                std::string childCode;
                                if (!tryEmitEmbeddedLoadCall(state, *child, childCode, 1, &childBoxes))
                                    childCode = buildBlockCppHeader(state, *child, maxDepth, 1, &childBoxes);

                                if (childCode.starts_with("//"))
                                {
                                    header += openText;
                                    if (!boxes.empty())
                                        boxes[0].endCol = countUtf8Codepoints(header);
                                    pushPrefixedLinesWithBoxes(indentText, header, boxes, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);
                                    activeSpines.push_back({ thisCol, block->color });
                                    pushPrefixedLinesWithBoxes(indentText + "  ", childCode, childBoxes, activeSpines, child->id, child->color, false, outLines, outBlockIds, outLineBoxes, outLineSpines);
                                    activeSpines.pop_back();
                                    pushPrefixedLinesWithBoxes(indentText, closeText, {}, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);
                                }
                                else
                                {
                                    header += " ";
                                    std::size_t baseCols = countUtf8Codepoints(header);
                                    header += childCode;
                                    if (!boxes.empty())
                                        boxes[0].endCol = countUtf8Codepoints(header);
                                    for (const CodeLineBox& cb : childBoxes)
                                        boxes.push_back({ cb.startCol + baseCols, cb.endCol + baseCols, cb.rawColor, cb.depth, cb.shape, cb.isPill, false });
                                    pushPrefixedLinesWithBoxes(indentText, header, boxes, activeSpines, block->id, block->color, false, outLines, outBlockIds, outLineBoxes, outLineSpines);
                                }
                            }
                        }
                        else
                        {
                            header += " { }";
                            if (!boxes.empty())
                                boxes[0].endCol = countUtf8Codepoints(header);
                            pushPrefixedLinesWithBoxes(indentText, header, boxes, activeSpines, block->id, block->color, false, outLines, outBlockIds, outLineBoxes, outLineSpines);
                        }
                    }
                    else
                    {
                        header += openText;
                        if (!boxes.empty())
                            boxes[0].endCol = countUtf8Codepoints(header);
                        pushPrefixedLinesWithBoxes(indentText, header, boxes, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);

                        activeSpines.push_back({ thisCol, block->color });
                        if (branch.firstChildId != -1)
                            collectCodeLinesDepth(state, branch.firstChildId, indentLevel + 1, true, activeSpines, outLines, outBlockIds, outLineBoxes, outLineSpines, depth + 1, maxDepth);
                        activeSpines.pop_back();

                        pushPrefixedLinesWithBoxes(indentText, closeText, {}, activeSpines, block->id, block->color, true, outLines, outBlockIds, outLineBoxes, outLineSpines);
                    }
                }
            }
        }
        else
        {
            std::vector<CodeLineBox> boxes;
            std::string line;
            if (!tryEmitEmbeddedLoadCall(state, *block, line, 0, &boxes))
                line = buildBlockCppHeader(state, *block, maxDepth, 0, &boxes);
            pushPrefixedLinesWithBoxes(indentText, line, boxes, activeSpines, block->id, block->color, false, outLines, outBlockIds, outLineBoxes, outLineSpines);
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
        return emitReporterExpressionDepth(state, block, false, 0, maxDepth, 0);

    if (!block.cppHeaderLines.empty())
    {
        std::string fullText;
        for (const std::string& headerLine : block.cppHeaderLines)
        {
            if (!fullText.empty())
                fullText.push_back('\n');
            fullText += buildCppWithSlotAwareness(state, headerLine, block.slots, &block, -1, block.color, 0, false, false, 0, maxDepth, 0);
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

void applyCodePaneBlockHighlights(EditorState& state)
{
    if (!state.codePane.initialized)
        return;

    state.codePane.editor.ClearLineTextColors();
    state.codePane.editor.ClearLineBgBoxes();
    state.codePane.editor.ClearLineSpineBars();

    ImU32 whiteText = vec4ToU32(state.theme.colors.blockText);
    ImU32 pillBg    = vec4ToU32(state.theme.colors.pillBg);

    std::size_t lineCount = std::min(state.codeCache.displayLines.size(), state.codeCache.lineBoxes.size());
    for (std::size_t lineIndex = 0; lineIndex < lineCount; lineIndex++)
    {
        if (lineIndex < state.codeCache.lineSpines.size())
        {
            for (const CodeSpineBar& spine : state.codeCache.lineSpines[lineIndex])
            {
                state.codePane.editor.AddLineSpineBar(
                    lineIndex,
                    spine.col,
                    IM_COL32(spine.rawColor.r, spine.rawColor.g, spine.rawColor.b, 255)
                );
            }
        }

        const std::vector<CodeLineBox>& boxes = state.codeCache.lineBoxes[lineIndex];
        if (boxes.empty())
            continue;

        std::vector<CodeLineBox> sorted = boxes;
        std::stable_sort(sorted.begin(), sorted.end(), [](const CodeLineBox& left, const CodeLineBox& right) {
            if (left.depth != right.depth)
                return left.depth < right.depth;
            return int(left.isPill) < int(right.isPill);
        });

        for (const CodeLineBox& box : sorted)
        {
            ImU32 boxColor = box.isPill
                ? pillBg
                : IM_COL32(box.rawColor.r, box.rawColor.g, box.rawColor.b, 255);
            state.codePane.editor.AddLineBgBox(lineIndex, box.startCol, box.endCol, boxColor, box.depth, box.shape, box.isPill, box.flushVertical);
        }

        state.codePane.editor.SetLineTextColor(lineIndex, whiteText);
    }
}

void rebuildCodeCacheIfNeeded(EditorState& state)
{
    if (!state.codeCache.needToUpdate)
        return;

    state.codeCache.displayLines.clear();
    state.codeCache.lineBlockIds.clear();
    state.codeCache.lineBoxes.clear();
    state.codeCache.lineSpines.clear();
    state.codeCache.embeddedAssets.clear();

    auto pushBoilerplate = [&](const std::string& line) {
        state.codeCache.displayLines.push_back(line);
        state.codeCache.lineBlockIds.push_back(-1);
        state.codeCache.lineBoxes.push_back({});
        state.codeCache.lineSpines.push_back({});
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

    std::vector<CodeSpineBar> activeSpines;
    for (int id : typeAndGlobalIds)
        collectCodeLinesDepth(state, id, 0, false, activeSpines, state.codeCache.displayLines, state.codeCache.lineBlockIds, state.codeCache.lineBoxes, state.codeCache.lineSpines, 0, maxDepth);

    if (!typeAndGlobalIds.empty() && !functionIds.empty())
        pushBoilerplate("");

    if (!functionIds.empty())
    {
        for (int functionId : functionIds)
        {
            if (const Block* functionBlock = findBlock(state, functionId))
            {
                std::vector<CodeLineBox> protoBoxes;
                std::string proto = buildBlockCppHeader(state, *functionBlock, maxDepth, 0, &protoBoxes);
                proto += ";";
                if (!protoBoxes.empty())
                    protoBoxes[0].endCol = countUtf8Codepoints(proto);
                pushPrefixedLinesWithBoxes("", proto, protoBoxes, {}, functionBlock->id, functionBlock->color, false,
                                           state.codeCache.displayLines, state.codeCache.lineBlockIds, state.codeCache.lineBoxes, state.codeCache.lineSpines);
            }
        }
        pushBoilerplate("");

        for (int functionId : functionIds)
            collectCodeLinesDepth(state, functionId, 0, false, activeSpines, state.codeCache.displayLines, state.codeCache.lineBlockIds, state.codeCache.lineBoxes, state.codeCache.lineSpines, 0, maxDepth);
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
            collectCodeLinesDepth(state, rootId, 1, true, activeSpines, state.codeCache.displayLines, state.codeCache.lineBlockIds, state.codeCache.lineBoxes, state.codeCache.lineSpines, 0, maxDepth);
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
            applyCodePaneBlockHighlights(state);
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

        state.codePane.editor.AddMarker(zeroBasedLine, markerColor, 0, message, "");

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
        state.setupDownload.minimized       = false;
        state.setupDownload.mode            = SetupPlaqueMode::ConfirmDownload;
        SDL_UnlockMutex(state.setupDownload.mutex);
        return;
    }

    rebuildCodeCacheIfNeeded(state);

    BuildConfig config;
    config.cppSource      = state.codeCache.fullSource;
    config.embeddedAssets = state.codeCache.embeddedAssets;
#ifdef __EMSCRIPTEN__
    config.linkFlags      = requirements.linkFlagsWeb;
#else
    config.linkFlags      = requirements.linkFlagsWindows;
#endif
    config.requiredSdks   = requirements.requiredSdks;
    config.helperFiles    = requirements.helperFiles;
    config.windowedApp    = requirements.windowedApp;

    for (int id : state.zOrder)
    {
        if (const Block* b = findBlock(state, id); b && b->templateId == "raylib.set_app_icon" && !b->slots.empty())
        {
            config.appIconPath = b->slots[0].literal;
            break;
        }
    }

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