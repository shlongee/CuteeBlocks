// CodeSync.cpp : Fault-tolerant C++ -> Blocks parser with balanced-delimiter pack template matching
#include "CodeSync.h"
#include "BlockTree.h"
#include "CodeGenerator.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include "Localization.h"
#include "Keybinds.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <sstream>
#include <unordered_map>
#include <vector>

#pragma region Text & Pattern Matching Helpers

static std::string trimWhitespace(const std::string& text)
{
    std::size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start])))
        start++;
    std::size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])))
        end--;
    return text.substr(start, end - start);
}

static std::string unescapeCppString(const std::string& raw)
{
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size(); i++)
    {
        if (raw[i] == '\\' && i + 1 < raw.size())
        {
            char next = raw[++i];
            if (next == 'n')      out.push_back('\n');
            else if (next == 'r') out.push_back('\r');
            else if (next == 't') out.push_back('\t');
            else                  out.push_back(next);
        }
        else
        {
            out.push_back(raw[i]);
        }
    }
    return out;
}

static bool updateQuoteState(const std::string& text, bool inString)
{
    bool escaped = false;
    for (char ch : text)
    {
        if (escaped) { escaped = false; continue; }
        if (ch == '\\') escaped = true;
        else if (ch == '"') inString = !inString;
    }
    return inString;
}

// Matches a single C++ statement against a block template's `{}` pattern while respecting (), {}, [], and ""
static bool matchTemplatePattern(const std::string& line, const std::string& pattern,
    std::vector<std::string>& outArgs)
{
    outArgs.clear();
    std::vector<std::string> parts;
    splitFormatParts(pattern, parts);
    if (parts.empty())
        return false;

    if (parts.size() == 1)
        return trimWhitespace(line) == trimWhitespace(parts[0]);

    if (!line.starts_with(parts[0]))
        return false;

    std::size_t cursor = parts[0].size();
    bool inString = updateQuoteState(parts[0], false);

    for (std::size_t i = 0; i + 1 < parts.size(); i++)
    {
        const std::string& nextStatic = parts[i + 1];
        bool isLast = (i + 2 == parts.size());

        if (isLast && nextStatic.empty())
        {
            std::string captured = line.substr(cursor);
            outArgs.push_back(inString ? unescapeCppString(captured) : trimWhitespace(captured));
            return true;
        }

        if (isLast)
        {
            if (line.size() < cursor + nextStatic.size())
                return false;
            if (!line.ends_with(nextStatic))
                return false;
            std::string captured = line.substr(cursor, line.size() - nextStatic.size() - cursor);
            if (!inString)
            {
                int p = 0, b = 0, s = 0;
                bool str = false, esc = false;
                for (char ch : captured)
                {
                    if (str) { if (esc) esc = false; else if (ch == '\\') esc = true; else if (ch == '"') str = false; continue; }
                    if (ch == '"') str = true;
                    else if (ch == '(') p++; else if (ch == ')') p--;
                    else if (ch == '{') b++; else if (ch == '}') b--;
                    else if (ch == '[') s++; else if (ch == ']') s--;
                    if (p < 0 || b < 0 || s < 0) return false;
                }
                if (str || p != 0 || b != 0 || s != 0)
                    return false;
            }
            outArgs.push_back(inString ? unescapeCppString(captured) : trimWhitespace(captured));
            return true;
        }

        std::size_t matchPos = std::string::npos;
        if (inString)
        {
            bool esc = false;
            for (std::size_t pos = cursor; pos + nextStatic.size() <= line.size(); pos++)
            {
                if (esc) { esc = false; continue; }
                if (line.compare(pos, nextStatic.size(), nextStatic) == 0)
                {
                    matchPos = pos;
                    break;
                }
                if (line[pos] == '\\')
                    esc = true;
            }
        }
        else
        {
            int p = 0, b = 0, s = 0;
            bool str = false, esc = false;
            for (std::size_t pos = cursor; pos + nextStatic.size() <= line.size(); pos++)
            {
                if (!str && p == 0 && b == 0 && s == 0 && line.compare(pos, nextStatic.size(), nextStatic) == 0)
                {
                    matchPos = pos;
                    break;
                }
                char ch = line[pos];
                if (str)
                {
                    if (esc) esc = false;
                    else if (ch == '\\') esc = true;
                    else if (ch == '"') str = false;
                }
                else
                {
                    if (ch == '"') str = true;
                    else if (ch == '(') p++; else if (ch == ')') p--;
                    else if (ch == '{') b++; else if (ch == '}') b--;
                    else if (ch == '[') s++; else if (ch == ']') s--;
                    if (p < 0 || b < 0 || s < 0) return false;
                }
            }
        }

        if (matchPos == std::string::npos)
            return false;

        std::string captured = line.substr(cursor, matchPos - cursor);
        outArgs.push_back(inString ? unescapeCppString(captured) : trimWhitespace(captured));
        cursor   = matchPos + nextStatic.size();
        inString = updateQuoteState(nextStatic, inString);
    }

    return cursor == line.size();
}

static bool hasBalancedBraces(const std::string& source, std::string& outError)
{
    int braces   = 0;
    bool inStr   = false;
    bool inChar  = false;
    bool inLineC = false;
    bool inBlkC  = false;
    bool esc     = false;

    for (std::size_t i = 0; i < source.size(); i++)
    {
        char ch   = source[i];
        char next = (i + 1 < source.size()) ? source[i + 1] : '\0';

        if (inLineC)
        {
            if (ch == '\n') inLineC = false;
            continue;
        }
        if (inBlkC)
        {
            if (ch == '*' && next == '/') { inBlkC = false; i++; }
            continue;
        }
        if (inStr)
        {
            if (esc) esc = false;
            else if (ch == '\\') esc = true;
            else if (ch == '"') inStr = false;
            continue;
        }
        if (inChar)
        {
            if (esc) esc = false;
            else if (ch == '\\') esc = true;
            else if (ch == '\'') inChar = false;
            continue;
        }

        if (ch == '/' && next == '/') { inLineC = true; i++; continue; }
        if (ch == '/' && next == '*') { inBlkC = true; i++; continue; }
        if (ch == '"')  { inStr = true; continue; }
        if (ch == '\'') { inChar = true; continue; }

        if (ch == '{') braces++;
        else if (ch == '}')
        {
            braces--;
            if (braces < 0)
            {
                outError = "Extra '}' brace — waiting for fix...";
                return false;
            }
        }
    }

    if (inStr)      { outError = "Unclosed quote \" — waiting..."; return false; }
    if (braces > 0) { outError = "Waiting for matching '}'..."; return false; }
    return true;
}

static bool isValidIdentStart(unsigned char ch) { return std::isalpha(ch) || ch == '_' || ch >= 0x80; }
static bool isValidIdentChar(unsigned char ch)  { return std::isalnum(ch) || ch == '_' || ch >= 0x80; }

static bool isSimpleIdentifier(const std::string& s)
{
    if (s.empty() || !isValidIdentStart(static_cast<unsigned char>(s[0])))
        return false;
    for (unsigned char ch : s)
        if (!isValidIdentChar(ch)) return false;
    return true;
}

static bool splitAssignmentStatement(const std::string& line, std::string& outLhs,
    std::string& outOp, std::string& outRhs)
{
    if (line.empty() || line.back() != ';')
        return false;
    std::string body = trimWhitespace(line.substr(0, line.size() - 1));
    int p = 0, b = 0, s = 0;
    bool str = false, esc = false;
    static const char* kOps[] = { "+=", "-=", "*=", "/=", "%=", "=" };

    for (std::size_t i = 0; i < body.size(); i++)
    {
        char ch = body[i];
        if (str) { if (esc) esc = false; else if (ch == '\\') esc = true; else if (ch == '"') str = false; continue; }
        if (ch == '"') { str = true; continue; }
        if (ch == '(') p++; else if (ch == ')') p--;
        else if (ch == '{') b++; else if (ch == '}') b--;
        else if (ch == '[') s++; else if (ch == ']') s--;
        if (p != 0 || b != 0 || s != 0) continue;

        for (const char* op : kOps)
        {
            std::size_t len = std::strlen(op);
            if (body.compare(i, len, op) == 0)
            {
                if (len == 1 && i > 0 && (body[i - 1] == '=' || body[i - 1] == '!' || body[i - 1] == '<' || body[i - 1] == '>'))
                    continue;
                if (len == 1 && i + 1 < body.size() && body[i + 1] == '=')
                    continue;
                outLhs = trimWhitespace(body.substr(0, i));
                outOp  = op;
                outRhs = trimWhitespace(body.substr(i + len));
                return !outLhs.empty() && !outRhs.empty();
            }
        }
    }
    return false;
}

static bool splitVarDeclaration(const std::string& line, std::string& outType,
    std::string& outName, std::string& outInit, bool& outHasInit)
{
    if (line.empty() || line.back() != ';')
        return false;
    std::string body = trimWhitespace(line.substr(0, line.size() - 1));
    outHasInit = false;
    outInit.clear();

    std::size_t eqPos = std::string::npos;
    int p = 0, b = 0, s = 0;
    bool str = false, esc = false;
    for (std::size_t i = 0; i < body.size(); i++)
    {
        char ch = body[i];
        if (str) { if (esc) esc = false; else if (ch == '\\') esc = true; else if (ch == '"') str = false; continue; }
        if (ch == '"') { str = true; continue; }
        if (ch == '(') p++; else if (ch == ')') p--;
        else if (ch == '{') b++; else if (ch == '}') b--;
        else if (ch == '[') s++; else if (ch == ']') s--;
        if (p == 0 && b == 0 && s == 0 && ch == '=')
        {
            eqPos = i;
            break;
        }
    }

    std::string lhs = (eqPos == std::string::npos) ? body : trimWhitespace(body.substr(0, eqPos));
    if (eqPos != std::string::npos)
    {
        outHasInit = true;
        outInit    = trimWhitespace(body.substr(eqPos + 1));
    }

    if (lhs.starts_with("return ") || lhs == "return" || lhs.starts_with("std::cout") || lhs.starts_with("std::cin"))
        return false;

    std::size_t endN = lhs.size();
    std::size_t stN  = endN;
    while (stN > 0 && isValidIdentChar(static_cast<unsigned char>(lhs[stN - 1])))
        stN--;
    if (stN == 0 || stN == endN)
        return false;

    std::string name = lhs.substr(stN, endN - stN);
    std::string type = trimWhitespace(lhs.substr(0, stN));
    if (type.empty() || !isSimpleIdentifier(name))
        return false;
    if (type.find('(') != std::string::npos || type.find('.') != std::string::npos)
        return false;

    outType = type;
    outName = name;
    return true;
}

static void linkIntoChain(EditorState& state, int& headId, int& tailId, int newId, int parentId, int branchIndex)
{
    if (newId == -1)
        return;
    Block* b = findBlock(state, newId);
    if (!b)
        return;
    b->parentId          = parentId;
    b->parentBranchIndex = (parentId == -1) ? -1 : branchIndex;
    if (headId == -1)
    {
        headId = tailId = newId;
        b->prevId = -1;
    }
    else
    {
        if (Block* tail = findBlock(state, tailId))
            tail->nextId = newId;
        b->prevId = tailId;
        tailId    = newId;
    }
}

static int spawnCustomLine(EditorState& state, const std::string& rawLine)
{
    const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.custom");
    if (!tpl)
        return -1;
    int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
    setBlockArguments(state, id, { rawLine });
    return id;
}

static std::vector<std::string> splitSingleLineStatements(const std::string& body)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    int p = 0, b = 0, s = 0;
    bool str = false, esc = false;
    for (std::size_t i = 0; i < body.size(); i++)
    {
        char ch = body[i];
        if (str) { if (esc) esc = false; else if (ch == '\\') esc = true; else if (ch == '"') str = false; continue; }
        if (ch == '"') { str = true; continue; }
        if (ch == '(') p++; else if (ch == ')') p--;
        else if (ch == '{') b++; else if (ch == '}') b--;
        else if (ch == '[') s++; else if (ch == ']') s--;
        if (p == 0 && b == 0 && s == 0 && ch == ';')
        {
            std::string stmt = trimWhitespace(body.substr(start, i - start + 1));
            if (!stmt.empty())
                out.push_back(std::move(stmt));
            start = i + 1;
        }
    }
    std::string tail = trimWhitespace(body.substr(start));
    if (!tail.empty())
        out.push_back(std::move(tail));
    return out;
}

#pragma endregion

#pragma region Template Matcher & Recursive Block Parser

static std::vector<const BlockTemplate*> getSortedMatchableTemplates(const EditorState& state, bool topLevelOnly)
{
    std::vector<const BlockTemplate*> list;
    for (const BlockTemplate& tpl : state.blockTemplates)
    {
        if (tpl.kind != BlockKind::Statement && tpl.kind != BlockKind::Cap)
            continue;
        if (tpl.isTopLevel != topLevelOnly)
            continue;
        if (tpl.id == "cpp.custom" || tpl.id == "cpp.comment" || tpl.id == "cpp.var_typed" ||
            tpl.id == "cpp.global_var" || tpl.id == "cpp.var_of_type" || tpl.id == "cpp.global_struct_var" ||
            tpl.id == "cpp.compound_assign" || tpl.id == "cpp.field_assign" || tpl.id == "cpp.call_func" ||
            tpl.id == "cpp.call_assign" || tpl.id == "cpp.list_create" || tpl.id == "cpp.global_list" ||
            tpl.id == "cpp.ref_var" || tpl.id == "cpp.const_ref_var" || tpl.id == "cpp.ptr_var" ||
            tpl.id == "cpp.ptr_assign_value" || tpl.id == "cpp.struct_field" || tpl.id == "cpp.struct_field_custom" ||
            tpl.id == "cpp.enum_value" || tpl.id == "raylib.global_color" || tpl.id == "raylib.var_color" ||
            tpl.id == "cpp.list_remove_at" || tpl.id == "cpp.list_item_field" || tpl.id == "raylib.set_app_icon")
        {
            continue;
        }
        list.push_back(&tpl);
    }

    std::sort(list.begin(), list.end(), [](const BlockTemplate* a, const BlockTemplate* b) {
        const std::string& fa = a->cppFormat.empty() ? a->codeFormat : a->cppFormat;
        const std::string& fb = b->cppFormat.empty() ? b->codeFormat : b->cppFormat;
        return fa.size() > fb.size();
    });
    return list;
}

static int parseSingleStatement(EditorState& state, const std::string& line,
    const std::vector<const BlockTemplate*>& templates,
    const std::vector<std::string>& knownFuncs,
    bool isTopLevel, bool insideStruct, bool insideEnum)
{
    std::string trimmed = trimWhitespace(line);
    if (trimmed.empty())
        return -1;

    // 1. Comment line -> cpp.comment
    if (trimmed.starts_with("//"))
    {
        if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.comment"))
        {
            std::string body = trimmed.substr(2);
            if (!body.empty() && body[0] == ' ') body.erase(0, 1);
            int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
            setBlockArguments(state, id, { body });
            return id;
        }
    }

    // 2. Inside enum { ... }
    if (insideEnum)
    {
        std::string val = trimmed;
        if (val.ends_with(",")) val.pop_back();
        val = trimWhitespace(val);
        if (isSimpleIdentifier(val))
        {
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.enum_value"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { val });
                return id;
            }
        }
        return spawnCustomLine(state, trimmed);
    }

    // 3. Inside struct { ... }
    if (insideStruct)
    {
        std::string type, name, init;
        bool hasInit = false;
        if (splitVarDeclaration(trimmed, type, name, init, hasInit))
        {
            bool isBuiltin = (type == "int" || type == "float" || type == "double" || type == "bool" || type == "std::string");
            const char* tid = isBuiltin ? "cpp.struct_field" : "cpp.struct_field_custom";
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, tid))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { type, name, hasInit ? init : "{}" });
                return id;
            }
        }
        return spawnCustomLine(state, trimmed);
    }

    // 4. Match exact pack templates (InitWindow, DrawCircle, CuteVfxBloom, PlaySound, std::cout, etc.)
    for (const BlockTemplate* tpl : templates)
    {
        const std::string& pattern = tpl->cppFormat.empty() ? tpl->codeFormat : tpl->cppFormat;
        std::vector<std::string> args;
        if (matchTemplatePattern(trimmed, pattern, args))
        {
            int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
            setBlockArguments(state, id, args);
            return id;
        }
    }

    // 5. Special `{0}` repeated list erase: `list.erase(list.begin() + (idx));`
    if (trimmed.find(".erase(") != std::string::npos)
    {
        std::size_t dotPos = trimmed.find(".erase(");
        std::string listName = trimWhitespace(trimmed.substr(0, dotPos));
        std::string prefix = listName + ".erase(" + listName + ".begin() + (";
        if (trimmed.starts_with(prefix) && trimmed.ends_with("));"))
        {
            std::string idxExpr = trimmed.substr(prefix.size(), trimmed.size() - prefix.size() - 3);
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.list_remove_at"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { listName, idxExpr });
                return id;
            }
        }
    }

    // 6. Control cap blocks
    if (trimmed == "break;" || trimmed == "continue;" || trimmed == "return;")
    {
        const char* tid = (trimmed == "break;") ? "cpp.break" : (trimmed == "continue;" ? "cpp.continue" : "cpp.return_void");
        if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, tid))
            return spawnBlock(state, *tpl, 0.0f, 0.0f);
    }
    if (trimmed.starts_with("return ") && trimmed.ends_with(";"))
    {
        if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.stop_return"))
        {
            int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
            setBlockArguments(state, id, { trimWhitespace(trimmed.substr(7, trimmed.size() - 8)) });
            return id;
        }
    }

    // 7. Variable / List / Color / Ref / Ptr declarations
    std::string varType, varName, varInit;
    bool hasInit = false;
    if (splitVarDeclaration(trimmed, varType, varName, varInit, hasInit))
    {
        if (varType == "Color" && hasInit)
        {
            const char* tid = isTopLevel ? "raylib.global_color" : "raylib.var_color";
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, tid))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { varName, varInit });
                return id;
            }
        }
        if (varType.starts_with("std::vector<") && varType.ends_with(">"))
        {
            std::string elem = trimWhitespace(varType.substr(12, varType.size() - 13));
            const char* tid = isTopLevel ? "cpp.global_list" : "cpp.list_create";
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, tid))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { elem, varName });
                return id;
            }
        }
        if (!isTopLevel && varType.starts_with("const ") && varType.ends_with("&") && hasInit)
        {
            std::string baseT = trimWhitespace(varType.substr(6, varType.size() - 7));
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.const_ref_var"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { baseT, varName, varInit });
                return id;
            }
        }
        if (!isTopLevel && varType.ends_with("&") && hasInit)
        {
            std::string baseT = trimWhitespace(varType.substr(0, varType.size() - 1));
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.ref_var"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { baseT, varName, varInit });
                return id;
            }
        }
        if (!isTopLevel && varType.ends_with("*") && hasInit)
        {
            std::string baseT = trimWhitespace(varType.substr(0, varType.size() - 1));
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.ptr_var"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { baseT, varName, varInit });
                return id;
            }
        }

        if (hasInit)
        {
            bool isBuiltin = (varType == "int" || varType == "float" || varType == "double" || varType == "bool" || varType == "std::string");
            const char* tid = isTopLevel
                ? (isBuiltin ? "cpp.global_var" : "cpp.global_struct_var")
                : (isBuiltin ? "cpp.var_typed"  : "cpp.var_of_type");
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, tid))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { varType, varName, varInit });
                return id;
            }
        }
    }

    // 8. Assignments (`x = y;`, `obj.f += y;`, `*ptr = y;`, `res = Func(a);`, `list[i].f = y;`)
    std::string lhs, op, rhs;
    if (!isTopLevel && splitAssignmentStatement(trimmed, lhs, op, rhs))
    {
        if (lhs.starts_with("*") && isSimpleIdentifier(trimWhitespace(lhs.substr(1))))
        {
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.ptr_assign_value"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { trimWhitespace(lhs.substr(1)), op, rhs });
                return id;
            }
        }
        if (op == "=")
        {
            std::vector<std::string> callArgs;
            if (matchTemplatePattern(rhs, "{}({})", callArgs) && isSimpleIdentifier(callArgs[0]))
            {
                if (std::find(knownFuncs.begin(), knownFuncs.end(), callArgs[0]) != knownFuncs.end())
                {
                    if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.call_assign"))
                    {
                        int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                        setBlockArguments(state, id, { lhs, callArgs[0], callArgs[1] });
                        return id;
                    }
                }
            }
        }
        if (std::size_t brkOpen = lhs.find('['); brkOpen != std::string::npos)
        {
            std::size_t brkClose = lhs.find("].", brkOpen);
            if (brkClose != std::string::npos)
            {
                std::string listName  = trimWhitespace(lhs.substr(0, brkOpen));
                std::string indexExpr = trimWhitespace(lhs.substr(brkOpen + 1, brkClose - brkOpen - 1));
                std::string fieldName = trimWhitespace(lhs.substr(brkClose + 2));
                if (isSimpleIdentifier(listName) && isSimpleIdentifier(fieldName))
                {
                    if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.list_item_field"))
                    {
                        int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                        setBlockArguments(state, id, { listName, indexExpr, fieldName, op, rhs });
                        return id;
                    }
                }
            }
        }
        if (std::size_t dotPos = lhs.find('.'); dotPos != std::string::npos && lhs.find('.', dotPos + 1) == std::string::npos)
        {
            std::string objName = trimWhitespace(lhs.substr(0, dotPos));
            std::string fldName = trimWhitespace(lhs.substr(dotPos + 1));
            if (isSimpleIdentifier(objName) && isSimpleIdentifier(fldName))
            {
                if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.field_assign"))
                {
                    int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                    setBlockArguments(state, id, { objName, fldName, op, rhs });
                    return id;
                }
            }
        }
        if (isSimpleIdentifier(lhs))
        {
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.compound_assign"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { lhs, op, rhs });
                return id;
            }
        }
    }

    // 9. Function call `MyFunc(args);`
    if (!isTopLevel)
    {
        std::vector<std::string> callArgs;
        if (matchTemplatePattern(trimmed, "{}({});", callArgs) && isSimpleIdentifier(callArgs[0]))
        {
            if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.call_func"))
            {
                int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                setBlockArguments(state, id, { callArgs[0], callArgs[1] });
                return id;
            }
        }
    }

    // 10. Lossless fallback: preserve any valid custom C++ line verbatim!
    return spawnCustomLine(state, trimmed);
}

static int findMatchingBraceLine(const std::vector<std::string>& lines, int openLineIdx)
{
    int depth    = 0;
    bool started = false;
    bool inStr   = false;
    bool inChar  = false;
    bool inBlkC  = false;
    bool esc     = false;

    for (int i = openLineIdx; i < int(lines.size()); i++)
    {
        const std::string& line = lines[i];
        bool inLineC = false;
        for (std::size_t c = 0; c < line.size(); c++)
        {
            char ch   = line[c];
            char next = (c + 1 < line.size()) ? line[c + 1] : '\0';
            if (inLineC) break;
            if (inBlkC) { if (ch == '*' && next == '/') { inBlkC = false; c++; } continue; }
            if (inStr)  { if (esc) esc = false; else if (ch == '\\') esc = true; else if (ch == '"') inStr = false; continue; }
            if (inChar) { if (esc) esc = false; else if (ch == '\\') esc = true; else if (ch == '\'') inChar = false; continue; }
            if (ch == '/' && next == '/') { inLineC = true; continue; }
            if (ch == '/' && next == '*') { inBlkC = true; c++; continue; }
            if (ch == '"')  { inStr = true; continue; }
            if (ch == '\'') { inChar = true; continue; }
            if (ch == '{') { depth++; started = true; }
            else if (ch == '}')
            {
                depth--;
                if (started && depth == 0)
                    return i;
            }
        }
    }
    return -1;
}

static int findMatchingEndCall(const std::vector<std::string>& lines, int startIdx,
    const std::string& beginPrefix, const std::string& endExact)
{
    int depth = 0;
    for (int i = startIdx; i < int(lines.size()); i++)
    {
        std::string t = trimWhitespace(lines[i]);
        if (t.starts_with(beginPrefix))
            depth++;
        else if (t == endExact)
        {
            depth--;
            if (depth == 0)
                return i;
        }
    }
    return -1;
}

static int parseInlineBracedBody(EditorState& state, const std::string& innerText,
    int parentId, int branchIndex,
    const std::vector<const BlockTemplate*>& stmtTemplates,
    const std::vector<std::string>& knownFuncs)
{
    int headId = -1;
    int tailId = -1;
    for (const std::string& stmt : splitSingleLineStatements(innerText))
    {
        int childId = parseSingleStatement(state, stmt, stmtTemplates, knownFuncs, false, false, false);
        linkIntoChain(state, headId, tailId, childId, parentId, branchIndex);
    }
    return headId;
}

static int parseStatementSequence(EditorState& state, const std::vector<std::string>& lines,
    int startIdx, int endIdx, int parentId, int branchIndex,
    const std::vector<const BlockTemplate*>& stmtTemplates,
    const std::vector<std::string>& knownFuncs,
    bool insideStruct, bool insideEnum)
{
    int headId = -1;
    int tailId = -1;

    for (int i = startIdx; i < endIdx; )
    {
        std::string t = trimWhitespace(lines[i]);
        if (t.empty() || t == "{" || t == "}" || t == "};" || t == "return 0;")
        {
            i++;
            continue;
        }

        if (t.starts_with("// === Tab:") && t.ends_with("==="))
        {
            i++;
            continue;
        }

        // 1. Easy Raylib GameWindow wrapper
        std::vector<std::string> args;
        if (!insideStruct && !insideEnum && matchTemplatePattern(t, "CuteStartEasyWindow({}, {}, \"{}\", {});", args))
        {
            if (i + 1 < endIdx && trimWhitespace(lines[i + 1]).starts_with("while (!WindowShouldClose())"))
            {
                int closeWhile = findMatchingBraceLine(lines, i + 1);
                if (closeWhile != -1 && closeWhile <= endIdx)
                {
                    if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "easy_raylib.create_window"))
                    {
                        int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
                        setBlockArguments(state, id, args);
                        int bodyStart = i + 2;
                        if (bodyStart < closeWhile && trimWhitespace(lines[bodyStart]) == "CuteBeginEasyFrame();")
                            bodyStart++;
                        int bodyEnd = closeWhile;
                        if (bodyEnd > bodyStart && trimWhitespace(lines[bodyEnd - 1]) == "CuteEndVirtualScreen();")
                            bodyEnd--;
                        int childHead = parseStatementSequence(state, lines, bodyStart, bodyEnd, id, 0, stmtTemplates, knownFuncs, false, false);
                        if (Block* b = findBlock(state, id))
                        {
                            if (b->branches.empty()) b->branches.resize(1);
                            b->branches[0].firstChildId = childHead;
                        }
                        linkIntoChain(state, headId, tailId, id, parentId, branchIndex);
                        i = closeWhile + 1;
                        if (i < endIdx && trimWhitespace(lines[i]) == "CloseWindow();")
                            i++;
                        continue;
                    }
                }
            }
        }

        // 2. VirtualScreen / GlowLayer / BlendMode paired containers
        auto tryPairedContainer = [&](const char* beginPat, const char* beginPrefix, const char* endExact, const char* tid) -> bool {
            std::vector<std::string> cArgs;
            if (!matchTemplatePattern(t, beginPat, cArgs))
                return false;
            int endLine = findMatchingEndCall(lines, i, beginPrefix, endExact);
            if (endLine == -1 || endLine >= endIdx)
                return false;
            const BlockTemplate* tpl = findTemplateById(state.blockTemplates, tid);
            if (!tpl)
                return false;
            int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
            setBlockArguments(state, id, cArgs);
            int childHead = parseStatementSequence(state, lines, i + 1, endLine, id, 0, stmtTemplates, knownFuncs, false, false);
            if (Block* b = findBlock(state, id))
            {
                if (b->branches.empty()) b->branches.resize(1);
                b->branches[0].firstChildId = childHead;
            }
            linkIntoChain(state, headId, tailId, id, parentId, branchIndex);
            i = endLine + 1;
            return true;
        };

        if (!insideStruct && !insideEnum)
        {
            if (tryPairedContainer("CuteBeginVirtualScreen({}, {});", "CuteBeginVirtualScreen(", "CuteEndVirtualScreen();", "raylib.virtual_screen"))
                continue;
            if (tryPairedContainer("CuteBeginGlowLayer({});", "CuteBeginGlowLayer(", "CuteEndGlowLayer();", "vfx.glow_layer"))
                continue;
            if (tryPairedContainer("BeginBlendMode({});", "BeginBlendMode(", "EndBlendMode();", "vfx.blend_mode"))
                continue;
        }

        // 3. `if (...) { ... } else if (...) { ... } else { ... }` (supports K&R, Allman, single-line `{ stmt; }`, and inline!)
        if (!insideStruct && !insideEnum && t.starts_with("if ("))
        {
            std::size_t closeP = std::string::npos;
            int pDepth = 0;
            bool inStr = false, esc = false;
            for (std::size_t c = 3; c < t.size(); c++)
            {
                char ch = t[c];
                if (inStr) { if (esc) esc = false; else if (ch == '\\') esc = true; else if (ch == '"') inStr = false; continue; }
                if (ch == '"') inStr = true;
                else if (ch == '(') pDepth++;
                else if (ch == ')') { pDepth--; if (pDepth == 0) { closeP = c; break; } }
            }
            if (closeP != std::string::npos)
            {
                std::string cond = trimWhitespace(t.substr(4, closeP - 4));
                std::string rest = trimWhitespace(t.substr(closeP + 1));
                if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.if"))
                {
                    int ifId = spawnBlock(state, *tpl, 0.0f, 0.0f);
                    setBlockArguments(state, ifId, { cond });

                    auto parseBranchBody = [&](int brIdx, std::string& ioRest) {
                        if (ioRest.empty() && i + 1 < endIdx && trimWhitespace(lines[i + 1]) == "{")
                        {
                            i++;
                            ioRest = "{";
                        }

                        if (ioRest == "{")
                        {
                            int closeL = findMatchingBraceLine(lines, i);
                            if (closeL != -1 && closeL < endIdx)
                            {
                                int childHead = parseStatementSequence(state, lines, i + 1, closeL, ifId, brIdx, stmtTemplates, knownFuncs, false, false);
                                if (Block* ifB = findBlock(state, ifId))
                                {
                                    if (int(ifB->branches.size()) <= brIdx) ifB->branches.resize(brIdx + 1);
                                    ifB->branches[brIdx].firstChildId = childHead;
                                }
                                i = closeL + 1;
                                return;
                            }
                            i++;
                        }
                        else if (ioRest.starts_with("{") && ioRest.ends_with("}"))
                        {
                            std::string innerText = trimWhitespace(ioRest.substr(1, ioRest.size() - 2));
                            int childHead = parseInlineBracedBody(state, innerText, ifId, brIdx, stmtTemplates, knownFuncs);
                            if (Block* ifB = findBlock(state, ifId))
                            {
                                if (int(ifB->branches.size()) <= brIdx) ifB->branches.resize(brIdx + 1);
                                ifB->branches[brIdx].firstChildId = childHead;
                            }
                            i++;
                        }
                        else if (!ioRest.empty())
                        {
                            int inlineChild = parseSingleStatement(state, ioRest, stmtTemplates, knownFuncs, false, false, false);
                            if (Block* ifB = findBlock(state, ifId))
                            {
                                if (int(ifB->branches.size()) <= brIdx) ifB->branches.resize(brIdx + 1);
                                ifB->branches[brIdx].isInline     = true;
                                ifB->branches[brIdx].firstChildId = inlineChild;
                                if (Block* ch = findBlock(state, inlineChild))
                                {
                                    ch->parentId          = ifId;
                                    ch->parentBranchIndex = brIdx;
                                }
                            }
                            i++;
                        }
                        else
                        {
                            i++;
                        }
                    };

                    parseBranchBody(0, rest);

                    // Parse chained `else if` / `else` branches
                    while (i < endIdx)
                    {
                        std::string nt = trimWhitespace(lines[i]);
                        if (nt.starts_with("else if ("))
                        {
                            std::size_t cp = std::string::npos;
                            int pd = 0;
                            bool s2 = false, e2 = false;
                            for (std::size_t c = 8; c < nt.size(); c++)
                            {
                                char ch = nt[c];
                                if (s2) { if (e2) e2 = false; else if (ch == '\\') e2 = true; else if (ch == '"') s2 = false; continue; }
                                if (ch == '"') s2 = true;
                                else if (ch == '(') pd++;
                                else if (ch == ')') { pd--; if (pd == 0) { cp = c; break; } }
                            }
                            if (cp == std::string::npos) break;
                            std::string eCond = trimWhitespace(nt.substr(9, cp - 9));
                            std::string eRest = trimWhitespace(nt.substr(cp + 1));

                            BlockBranch br;
                            br.kind         = BranchKind::ElseIf;
                            br.codeFormat   = "else if ({})";
                            br.easyFormat   = "else if {}";
                            br.cppFormat    = "else if ({})";
                            br.headerHeight = 34.0f;
                            br.slots        = { { eCond, eCond, -1, ValueType::Bool, NumericKind::None, "", true } };

                            int brIdx = -1;
                            if (Block* ifB = findBlock(state, ifId))
                            {
                                brIdx = int(ifB->branches.size());
                                ifB->branches.push_back(std::move(br));
                            }
                            parseBranchBody(brIdx, eRest);
                            continue;
                        }
                        if (nt == "else" || nt == "else {" || nt.starts_with("else "))
                        {
                            std::string eRest = (nt == "else") ? "" : ((nt == "else {") ? "{" : trimWhitespace(nt.substr(5)));
                            BlockBranch br;
                            br.kind         = BranchKind::Else;
                            br.codeFormat   = "else";
                            br.easyFormat   = "otherwise";
                            br.cppFormat    = "else";
                            br.headerHeight = 34.0f;

                            int brIdx = -1;
                            if (Block* ifB = findBlock(state, ifId))
                            {
                                brIdx = int(ifB->branches.size());
                                ifB->branches.push_back(std::move(br));
                            }
                            parseBranchBody(brIdx, eRest);
                            continue;
                        }
                        break;
                    }

                    linkIntoChain(state, headId, tailId, ifId, parentId, branchIndex);
                    continue;
                }
            }
        }

        // 4. `switch (expr) { case X: { ... } break; default: { ... } break; }`
        if (!insideStruct && !insideEnum && matchTemplatePattern(t, "switch ({}) {", args))
        {
            int closeSw = findMatchingBraceLine(lines, i);
            if (closeSw != -1 && closeSw < endIdx)
            {
                if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.switch"))
                {
                    int swId = spawnBlock(state, *tpl, 0.0f, 0.0f);
                    setBlockArguments(state, swId, args);
                    if (Block* swB = findBlock(state, swId))
                        swB->branches.clear();

                    int j = i + 1;
                    while (j < closeSw)
                    {
                        std::string ct = trimWhitespace(lines[j]);
                        std::vector<std::string> cArgs;
                        if (matchTemplatePattern(ct, "case {}: {", cArgs))
                        {
                            int cl = findMatchingBraceLine(lines, j);
                            if (cl == -1 || cl > closeSw) break;
                            BlockBranch br;
                            br.kind         = BranchKind::Case;
                            br.codeFormat   = "case {}";
                            br.easyFormat   = "when {}";
                            br.cppFormat    = "case {}";
                            br.blockOpen    = ": {";
                            br.blockClose   = "} break;";
                            br.headerHeight = 34.0f;
                            br.slots        = { { cArgs[0], cArgs[0], -1, ValueType::Comparable, NumericKind::Int, "", true } };
                            int brIdx = -1;
                            if (Block* swB = findBlock(state, swId))
                            {
                                brIdx = int(swB->branches.size());
                                swB->branches.push_back(std::move(br));
                            }
                            int ch = parseStatementSequence(state, lines, j + 1, cl, swId, brIdx, stmtTemplates, knownFuncs, false, false);
                            if (Block* swB = findBlock(state, swId); swB && brIdx >= 0 && brIdx < int(swB->branches.size()))
                                swB->branches[brIdx].firstChildId = ch;
                            j = cl + 1;
                            continue;
                        }
                        if (ct == "default: {")
                        {
                            int cl = findMatchingBraceLine(lines, j);
                            if (cl == -1 || cl > closeSw) break;
                            BlockBranch br;
                            br.kind         = BranchKind::Default;
                            br.codeFormat   = "default";
                            br.easyFormat   = "otherwise";
                            br.cppFormat    = "default";
                            br.blockOpen    = ": {";
                            br.blockClose   = "} break;";
                            br.headerHeight = 34.0f;
                            int brIdx = -1;
                            if (Block* swB = findBlock(state, swId))
                            {
                                brIdx = int(swB->branches.size());
                                swB->branches.push_back(std::move(br));
                            }
                            int ch = parseStatementSequence(state, lines, j + 1, cl, swId, brIdx, stmtTemplates, knownFuncs, false, false);
                            if (Block* swB = findBlock(state, swId); swB && brIdx >= 0 && brIdx < int(swB->branches.size()))
                                swB->branches[brIdx].firstChildId = ch;
                            j = cl + 1;
                            continue;
                        }
                        j++;
                    }
                    linkIntoChain(state, headId, tailId, swId, parentId, branchIndex);
                    i = closeSw + 1;
                    continue;
                }
            }
        }

        // 5. Loop containers (`while`, `repeat`, `foreach`, `reverse_for`, `for_repeat`)
        auto tryBraceLoop = [&](const char* pat, const char* tid) -> bool {
            std::vector<std::string> lArgs;
            if (!matchTemplatePattern(t, pat, lArgs))
                return false;
            int cl = findMatchingBraceLine(lines, i);
            if (cl == -1 || cl >= endIdx)
                return false;
            const BlockTemplate* tpl = findTemplateById(state.blockTemplates, tid);
            if (!tpl)
                return false;
            int id = spawnBlock(state, *tpl, 0.0f, 0.0f);
            setBlockArguments(state, id, lArgs);
            int ch = parseStatementSequence(state, lines, i + 1, cl, id, 0, stmtTemplates, knownFuncs, false, false);
            if (Block* b = findBlock(state, id))
            {
                if (b->branches.empty()) b->branches.resize(1);
                b->branches[0].firstChildId = ch;
            }
            linkIntoChain(state, headId, tailId, id, parentId, branchIndex);
            i = cl + 1;
            return true;
        };

        if (!insideStruct && !insideEnum)
        {
            if (tryBraceLoop("while (!WindowShouldClose()) {", "raylib.while_open")) continue;
            if (tryBraceLoop("while ({}) {", "cpp.while")) continue;
            if (tryBraceLoop("for (int _rep = 0; _rep < ({}); _rep++) {", "cpp.repeat")) continue;
            if (tryBraceLoop("for (auto& {} : {}) {", "cpp.list_foreach")) continue;
            if (tryBraceLoop("for (int i = int({}.size()) - 1; i >= 0; i--) {", "cpp.list_reverse_for")) continue;
            if (tryBraceLoop("for (int {} = {}; {} < {}; {}++) {", "cpp.for_repeat")) continue;
        }

        // 6. Regular single-line statement / declaration / custom fallback
        int stmtId = parseSingleStatement(state, t, stmtTemplates, knownFuncs, false, insideStruct, insideEnum);
        linkIntoChain(state, headId, tailId, stmtId, parentId, branchIndex);
        i++;
    }

    return headId;
}

#pragma endregion

#pragma region Public CodeSync API

void setCodePaneEditMode(EditorState& state, bool enableEdit)
{
    if (!state.codePane.initialized || state.codePane.editMode == enableEdit)
        return;

    state.codePane.editMode = enableEdit;
    if (enableEdit)
    {
        state.codePane.editor.SetReadOnlyEnabled(false);
        state.codePane.editor.ClearLineTextColors();
        state.codePane.editor.ClearLineBgBoxes();
        state.codePane.editor.ClearLineSpineBars();
        state.codePane.editor.SetLineSpacing(1.18f);
        state.codePane.lastEditedText = state.codePane.editor.GetText();
        state.codePane.syncPending    = false;
        state.codePane.syncHasError   = false;
        state.codePane.syncStatus     = translateText(state, "code.edit_ready", "Editing C++");
        state.codePane.editor.SetFocus();
    }
    else
    {
        if (state.codePane.syncPending)
        {
            std::string status;
            syncCppSourceToBlocks(state, state.codePane.editor.GetText(), status);
            state.codePane.syncPending = false;
        }
        state.codePane.editor.SetReadOnlyEnabled(true);
        state.codePane.editor.SetCodeBgStyle(state.codePane.bgStyle);
        state.codeCache.needToUpdate = true;
        rebuildCodeCacheIfNeeded(state);
        applyCodePaneBlockHighlights(state);

        // Stop switching back to Blocks from jumping the Canvas camera to line 0
        state.codePane.syncScrollToBlockId = -1;
        state.codePane.lastSyncedLine      = state.codePane.editor.GetMainCursorPosition().line;
        state.codePane.suppressFocusFrames = 3;
    }
}

bool syncCppSourceToBlocks(EditorState& state, const std::string& cppSource, std::string& outStatus)
{
    std::string braceError;
    if (!hasBalancedBraces(cppSource, braceError))
    {
        outStatus = braceError;
        state.codePane.syncStatus   = outStatus;
        state.codePane.syncHasError = true;
        return false;
    }

    std::vector<std::string> lines;
    {
        std::istringstream stream(cppSource);
        std::string line;
        while (std::getline(stream, line))
        {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            lines.push_back(std::move(line));
        }
    }

    // Collect known function names first so `res = Foo();` maps cleanly to cpp.call_assign
    std::vector<std::string> knownFuncs;
    for (int i = 0; i < int(lines.size()); i++)
    {
        std::string t = trimWhitespace(lines[i]);
        std::vector<std::string> fArgs;
        if (matchTemplatePattern(t, "void {}({}) {", fArgs) && isSimpleIdentifier(fArgs[0]))
            knownFuncs.push_back(fArgs[0]);
        else if (matchTemplatePattern(t, "{} {}({}) {", fArgs) && isSimpleIdentifier(fArgs[1]) &&
                 fArgs[0] != "if" && fArgs[0] != "else" && fArgs[0] != "for" && fArgs[0] != "while" && fArgs[0] != "switch")
        {
            knownFuncs.push_back(fArgs[1]);
        }
    }

    // Snapshot tab assignments and (x, y) positions so multi-tab projects (Whiskers, Noodle Jump) stay intact!
    struct PrevDeclMeta { int tabId; float x; float y; };
    std::unordered_map<std::string, PrevDeclMeta> prevFuncMeta;
    std::unordered_map<std::string, PrevDeclMeta> prevTopMeta;
    std::unordered_map<int, ImVec2>               prevLaunchPos;

    for (const auto& [id, b] : state.blocks)
    {
        if (b.isEntry && !prevLaunchPos.contains(b.tabId))
            prevLaunchPos[b.tabId] = ImVec2(b.rect.x, b.rect.y);

        if (b.isFunction && !b.slots.empty())
        {
            std::string name = (b.templateId == "cpp.func_typed" && b.slots.size() >= 2) ? b.slots[1].literal : b.slots[0].literal;
            prevFuncMeta[name] = { b.tabId, b.rect.x, b.rect.y };
        }
        else if (b.isTopLevel)
        {
            std::string name;
            if ((b.templateId == "cpp.struct" || b.templateId == "cpp.enum" || b.templateId == "raylib.global_color") && !b.slots.empty())
                name = b.slots[0].literal;
            else if (b.slots.size() >= 2)
                name = b.slots[1].literal;
            if (!name.empty())
                prevTopMeta[name] = { b.tabId, b.rect.x, b.rect.y };
        }
    }

    std::vector<ScriptTab> preservedTabs = state.tabs;
    int prevActiveTabId = state.activeTabId;

    pushCurrentUndoSnapshot(state);

    bool prevSuppress = state.project.suppressDirtyTracking;
    state.project.suppressDirtyTracking = true;

    state.blocks.clear();
    state.zOrder.clear();
    state.nextBlockId = 0;
    state.tabs        = preservedTabs.empty() ? std::vector<ScriptTab>{ { 0, translateText(state, "tab.main", "Main"), 0.0f, 0.0f, 1.0f } } : preservedTabs;
    state.activeTabId = state.tabs[0].id;

    auto stmtTemplates = getSortedMatchableTemplates(state, false);
    auto topTemplates  = getSortedMatchableTemplates(state, true);

    float defaultGlobalX = 820.0f, defaultGlobalY = 36.0f;
    float defaultFuncX   = 820.0f, defaultFuncY   = 480.0f;
    std::unordered_map<int, std::pair<int, int>> tabGlobalChains; // tabId -> { headId, tailId }

    auto findOrCreateTabByName = [&](const std::string& name) -> int {
        for (const ScriptTab& tab : state.tabs)
            if (tab.name == name) return tab.id;
        int newId = state.nextTabId++;
        state.tabs.push_back({ newId, name, 0.0f, 0.0f, 1.0f });
        return newId;
    };

    auto linkGlobalInTab = [&](int tabId, int blockId) {
        auto& chain = tabGlobalChains[tabId];
        if (chain.first == 0 && chain.second == 0 && !state.blocks.contains(0))
            chain = { -1, -1 };
        // Initialize cleanly if missing
        if (!tabGlobalChains.contains(tabId))
            tabGlobalChains[tabId] = { -1, -1 };
        linkIntoChain(state, tabGlobalChains[tabId].first, tabGlobalChains[tabId].second, blockId, -1, -1);
    };

    auto resolveTopMeta = [&](const std::string& name, int& outTabId, float& outX, float& outY) {
        outTabId = state.tabs[0].id;
        outX     = defaultGlobalX;
        outY     = defaultGlobalY;
        if (auto it = prevTopMeta.find(name); it != prevTopMeta.end() && findTabById(state, it->second.tabId))
        {
            outTabId = it->second.tabId;
            outX     = it->second.x;
            outY     = it->second.y;
        }
    };

    bool sawMain = false;
    for (int i = 0; i < int(lines.size()); )
    {
        std::string t = trimWhitespace(lines[i]);
        if (t.empty() || t.starts_with("#include"))
        {
            i++;
            continue;
        }

        // Skip function forward prototypes like `void UpdatePlayer(float dt);`
        std::vector<std::string> protoArgs;
        if (matchTemplatePattern(t, "void {}({});", protoArgs) &&
            std::find(knownFuncs.begin(), knownFuncs.end(), protoArgs[0]) != knownFuncs.end())
        {
            i++;
            continue;
        }
        if (matchTemplatePattern(t, "{} {}({});", protoArgs) &&
            std::find(knownFuncs.begin(), knownFuncs.end(), protoArgs[1]) != knownFuncs.end())
        {
            i++;
            continue;
        }

        // `enum Name { ... };`
        std::vector<std::string> args;
        if (matchTemplatePattern(t, "enum {} {", args))
        {
            int cl = findMatchingBraceLine(lines, i);
            if (cl != -1)
            {
                if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.enum"))
                {
                    int tabId = 0; float sx = 0.0f, sy = 0.0f;
                    resolveTopMeta(args[0], tabId, sx, sy);
                    state.activeTabId = tabId;
                    int id = spawnBlock(state, *tpl, sx, sy);
                    setBlockArguments(state, id, args);
                    int ch = parseStatementSequence(state, lines, i + 1, cl, id, 0, stmtTemplates, knownFuncs, false, true);
                    if (Block* b = findBlock(state, id))
                    {
                        if (b->branches.empty()) b->branches.resize(1);
                        b->branches[0].firstChildId = ch;
                    }
                    if (!tabGlobalChains.contains(tabId))
                        tabGlobalChains[tabId] = { -1, -1 };
                    linkIntoChain(state, tabGlobalChains[tabId].first, tabGlobalChains[tabId].second, id, -1, -1);
                }
                i = cl + 1;
                continue;
            }
        }

        // `struct Name { ... };`
        if (matchTemplatePattern(t, "struct {} {", args))
        {
            int cl = findMatchingBraceLine(lines, i);
            if (cl != -1)
            {
                if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.struct"))
                {
                    int tabId = 0; float sx = 0.0f, sy = 0.0f;
                    resolveTopMeta(args[0], tabId, sx, sy);
                    state.activeTabId = tabId;
                    int id = spawnBlock(state, *tpl, sx, sy);
                    setBlockArguments(state, id, args);
                    int ch = parseStatementSequence(state, lines, i + 1, cl, id, 0, stmtTemplates, knownFuncs, true, false);
                    if (Block* b = findBlock(state, id))
                    {
                        if (b->branches.empty()) b->branches.resize(1);
                        b->branches[0].firstChildId = ch;
                    }
                    if (!tabGlobalChains.contains(tabId))
                        tabGlobalChains[tabId] = { -1, -1 };
                    linkIntoChain(state, tabGlobalChains[tabId].first, tabGlobalChains[tabId].second, id, -1, -1);
                }
                i = cl + 1;
                continue;
            }
        }

        // `void Name(params) { ... }` or `Type Name(params) { ... }`
        if (matchTemplatePattern(t, "void {}({}) {", args) && isSimpleIdentifier(args[0]))
        {
            int cl = findMatchingBraceLine(lines, i);
            if (cl != -1)
            {
                if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.func_void"))
                {
                    int fnTab = state.tabs[0].id;
                    float sx = defaultFuncX, sy = defaultFuncY;
                    if (auto it = prevFuncMeta.find(args[0]); it != prevFuncMeta.end() && findTabById(state, it->second.tabId))
                    {
                        fnTab = it->second.tabId;
                        sx    = it->second.x;
                        sy    = it->second.y;
                    }
                    else
                    {
                        defaultFuncY += 220.0f;
                    }
                    state.activeTabId = fnTab;
                    int id = spawnBlock(state, *tpl, sx, sy);
                    setBlockArguments(state, id, { args[0], args[1] });
                    int ch = parseStatementSequence(state, lines, i + 1, cl, id, 0, stmtTemplates, knownFuncs, false, false);
                    if (Block* b = findBlock(state, id))
                    {
                        if (b->branches.empty()) b->branches.resize(1);
                        b->branches[0].firstChildId = ch;
                    }
                }
                i = cl + 1;
                continue;
            }
        }
        if (t != "int main() {" && matchTemplatePattern(t, "{} {}({}) {", args) && isSimpleIdentifier(args[1]))
        {
            int cl = findMatchingBraceLine(lines, i);
            if (cl != -1)
            {
                if (const BlockTemplate* tpl = findTemplateById(state.blockTemplates, "cpp.func_typed"))
                {
                    int fnTab = state.tabs[0].id;
                    float sx = defaultFuncX, sy = defaultFuncY;
                    if (auto it = prevFuncMeta.find(args[1]); it != prevFuncMeta.end() && findTabById(state, it->second.tabId))
                    {
                        fnTab = it->second.tabId;
                        sx    = it->second.x;
                        sy    = it->second.y;
                    }
                    else
                    {
                        defaultFuncY += 220.0f;
                    }
                    state.activeTabId = fnTab;
                    int id = spawnBlock(state, *tpl, sx, sy);
                    setBlockArguments(state, id, { args[0], args[1], args[2] });
                    int ch = parseStatementSequence(state, lines, i + 1, cl, id, 0, stmtTemplates, knownFuncs, false, false);
                    if (Block* b = findBlock(state, id))
                    {
                        if (b->branches.empty()) b->branches.resize(1);
                        b->branches[0].firstChildId = ch;
                    }
                }
                i = cl + 1;
                continue;
            }
        }

        // `int main() { ... }` -> spawn `On launch` hat block per tab section
        if (t == "int main() {" || t == "int main(){")
        {
            int cl = findMatchingBraceLine(lines, i);
            if (cl != -1)
            {
                sawMain = true;
                int segStart = i + 1;
                int targetTabId = state.tabs[0].id;
                bool firstSeg = true;

                auto flushSegment = [&](int sFrom, int sTo, int tabId) {
                    if (sTo <= sFrom) return;
                    bool hasAny = false;
                    for (int k = sFrom; k < sTo; k++)
                    {
                        std::string kt = trimWhitespace(lines[k]);
                        if (!kt.empty() && kt != "return 0;") { hasAny = true; break; }
                    }
                    if (!hasAny && !firstSeg) return;

                    state.activeTabId = tabId;
                    float lx = 48.0f, ly = 36.0f;
                    if (auto it = prevLaunchPos.find(tabId); it != prevLaunchPos.end())
                    {
                        lx = it->second.x;
                        ly = it->second.y;
                    }
                    int launchId = -1;
                    if (const BlockTemplate* launchTpl = findTemplateById(state.blockTemplates, "cpp.on_launch"))
                        launchId = spawnBlock(state, *launchTpl, lx, ly);
                    int bodyHead = parseStatementSequence(state, lines, sFrom, sTo, -1, -1, stmtTemplates, knownFuncs, false, false);
                    if (launchId != -1 && bodyHead != -1)
                    {
                        if (Block* l = findBlock(state, launchId)) l->nextId = bodyHead;
                        if (Block* h = findBlock(state, bodyHead)) h->prevId = launchId;
                    }
                    firstSeg = false;
                };

                for (int j = i + 1; j < cl; j++)
                {
                    std::string jt = trimWhitespace(lines[j]);
                    if (jt.starts_with("// === Tab:") && jt.ends_with("==="))
                    {
                        flushSegment(segStart, j, targetTabId);
                        std::string tabName = trimWhitespace(jt.substr(11, jt.size() - 14));
                        targetTabId = findOrCreateTabByName(tabName);
                        segStart    = j + 1;
                    }
                }
                flushSegment(segStart, cl, targetTabId);
                i = cl + 1;
                continue;
            }
        }

        // Top-level global variable / color / list / custom
        int topId = parseSingleStatement(state, t, topTemplates, knownFuncs, true, false, false);
        if (topId != -1)
        {
            std::string topName;
            if (const Block* tb = findBlock(state, topId))
            {
                if (tb->templateId == "raylib.global_color" && !tb->slots.empty())
                    topName = tb->slots[0].literal;
                else if (tb->slots.size() >= 2)
                    topName = tb->slots[1].literal;
            }
            int tabId = 0; float sx = 0.0f, sy = 0.0f;
            resolveTopMeta(topName, tabId, sx, sy);
            if (Block* tb = findBlock(state, topId))
            {
                tb->tabId  = tabId;
                tb->rect.x = sx;
                tb->rect.y = sy;
            }
            if (!tabGlobalChains.contains(tabId))
                tabGlobalChains[tabId] = { -1, -1 };
            linkIntoChain(state, tabGlobalChains[tabId].first, tabGlobalChains[tabId].second, topId, -1, -1);
        }
        i++;
    }

    if (!sawMain)
    {
        state.activeTabId = state.tabs[0].id;
        if (const BlockTemplate* launchTpl = findTemplateById(state.blockTemplates, "cpp.on_launch"))
            spawnBlock(state, *launchTpl, 48.0f, 36.0f);
    }

    state.activeTabId = findTabById(state, prevActiveTabId) ? prevActiveTabId : state.tabs[0].id;
    layoutAllBlocks(state);

    state.interaction.hoveredBlockId      = -1;
    state.interaction.lastSelectedBlockId = -1;
    state.interaction.selectionDirty      = true;
    state.interaction.dynamicSymbolsDirty = true;
    state.codeCache.fullSource            = cppSource;
    state.codeCache.needToUpdate          = false;
    state.project.suppressDirtyTracking   = prevSuppress;
    markProjectDirty(state);

    outStatus = translateText(state, "code.synced", "Synced!");
    state.codePane.syncStatus   = outStatus;
    state.codePane.syncHasError = false;
    state.codePane.syncPending  = false;
    return true;
}

void pollCodeSync(EditorState& state)
{
    if (!state.codePane.initialized || !state.codePane.editMode)
        return;

    std::string currentText = state.codePane.editor.GetText();
    if (currentText != state.codePane.lastEditedText)
    {
        state.codePane.lastEditedText = currentText;
        state.codePane.lastEditTime   = ImGui::GetTime();
        state.codePane.syncPending    = true;
        state.codePane.syncHasError   = false;
        state.codePane.syncStatus     = translateText(state, "code.typing", "Typing...");
    }

    bool manualSync = state.codePane.focused && isHotkeyPressed(state, HotkeyAction::SyncCode, false);

    if (manualSync || (state.codePane.autoSync && state.codePane.syncPending &&
                       (ImGui::GetTime() - state.codePane.lastEditTime >= 0.45)))
    {
        std::string status;
        syncCppSourceToBlocks(state, currentText, status);
    }
}

#pragma endregion