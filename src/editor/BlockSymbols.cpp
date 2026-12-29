// BlockSymbols.cpp : Symbol discovery, color swatch lookup, numeric normalization, autocomplete & static bug warnings

#include "BlockSymbols.h"
#include "BlockTree.h"
#include "CuteeUtils.h"
#include "Localization.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>

#pragma region Numeric Formatting & Color Swatches

bool isPlainDecimalNumber(const std::string& rawText)
{
    if (rawText.empty())
        return false;

    std::size_t index = (rawText[0] == '-' || rawText[0] == '+') ? 1 : 0;
    bool hasDigit = false;
    bool hasDot   = false;
    for (; index < rawText.size(); index++)
    {
        unsigned char ch = static_cast<unsigned char>(rawText[index]);
        if (std::isdigit(ch))
            hasDigit = true;
        else if (ch == '.' && !hasDot)
            hasDot = true;
        else if ((ch == 'f' || ch == 'F') && index + 1 == rawText.size() && hasDigit)
            return true;
        else
            return false;
    }
    return hasDigit && hasDot;
}

static bool isValidNumericLiteral(const std::string& rawText)
{
    if (rawText.empty())
        return false;

    std::size_t index = (rawText[0] == '-' || rawText[0] == '+') ? 1 : 0;
    if (index >= rawText.size())
        return false;

    bool hasDigit = false;
    bool hasDot   = false;
    for (; index < rawText.size(); index++)
    {
        unsigned char ch = static_cast<unsigned char>(rawText[index]);
        if (std::isdigit(ch))
            hasDigit = true;
        else if (ch == '.' && !hasDot)
            hasDot = true;
        else if ((ch == 'f' || ch == 'F') && index + 1 == rawText.size() && hasDigit)
            return true;
        else
            return false;
    }
    return hasDigit;
}

bool tryResolvePillColorSwatch(const EditorState& state, const FieldSpec* field,
    const std::string& text, SDL_Color& outSwatch)
{
    if (text.empty())
        return false;

    if (auto iterator = state.interaction.colorVariableSwatches.find(text);
        iterator != state.interaction.colorVariableSwatches.end())
    {
        outSwatch = iterator->second;
        return true;
    }

    if (parseRaylibColorLiteral(text, outSwatch))
        return true;

    if (field)
    {
        for (const DropdownOption& option : field->options)
        {
            if (option.value == text && option.hasSwatch)
            {
                outSwatch = option.swatch;
                return true;
            }
        }
    }
    return false;
}

std::string formatSlotLiteralForDisplay(const EditorState& state, const ArgumentSlot& slot)
{
    if (state.settings.hideFloatSuffix &&
        slot.expectedType == ValueType::Number &&
        slot.literal.size() >= 2 &&
        (slot.literal.back() == 'f' || slot.literal.back() == 'F') &&
        isPlainDecimalNumber(slot.literal))
    {
        return slot.literal.substr(0, slot.literal.size() - 1);
    }
    return slot.literal;
}

void normalizeNumericSlotOnCommit(ArgumentSlot& slot)
{
    if (slot.expectedType != ValueType::Number || !isPlainDecimalNumber(slot.literal))
        return;

    // Expand leading decimals cleanly: ".3" -> "0.3", "-.5" -> "-0.5"
    if (slot.literal[0] == '.')
        slot.literal.insert(slot.literal.begin(), '0');
    else if (slot.literal.size() >= 2 && (slot.literal[0] == '-' || slot.literal[0] == '+') && slot.literal[1] == '.')
        slot.literal.insert(slot.literal.begin() + 1, '0');

    bool endsWithF = (slot.literal.back() == 'f' || slot.literal.back() == 'F');
    if (slot.numericKind == NumericKind::Float && !endsWithF)
        slot.literal.push_back('f');
    else if ((slot.numericKind == NumericKind::Double || slot.numericKind == NumericKind::Int) && endsWithF)
        slot.literal.pop_back();

    slot.shadowLiteral = slot.literal;
}

static NumericKind inferSiblingNumericKind(const EditorState& state, const Block& block, int branchIndex, int slotIndex)
{
    const std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, block.id, branchIndex);
    if (!slots)
        return NumericKind::None;

    for (int index = 0; index < int(slots->size()); index++)
    {
        if (index == slotIndex)
            continue;
        const ArgumentSlot& peer = (*slots)[index];
        if (peer.reporterBlockId != -1)
        {
            if (const Block* reporter = findBlock(state, peer.reporterBlockId))
            {
                if (reporter->returnNumericKind != NumericKind::None)
                    return reporter->returnNumericKind;
            }
        }
        else
        {
            for (const DynamicSymbolItem& symbol : state.interaction.dynamicSymbols)
            {
                if (symbol.name == peer.literal && symbol.numericKind != NumericKind::None)
                    return symbol.numericKind;
            }
        }
    }
    return NumericKind::None;
}

void normalizeSlotOnCommit(EditorState& state, Block& block, int branchIndex, int slotIndex)
{
    std::vector<ArgumentSlot>* slots = getEditableSlotVector(state, block.id, branchIndex);
    if (!slots || slotIndex < 0 || slotIndex >= int(slots->size()))
        return;

    ArgumentSlot& slot = (*slots)[slotIndex];
    if (slot.reporterBlockId != -1)
        return;

    const FieldSpec* field = (branchIndex < 0) ? getBlockFieldSpec(state, block, slotIndex) : nullptr;
    bool keepSpaces = (field && (field->kind == FieldKind::Text || field->kind == FieldKind::Code)) ||
                      (slot.expectedType == ValueType::String);

    if (!keepSpaces)
    {
        while (!slot.literal.empty() && (slot.literal.front() == ' ' || slot.literal.front() == '\t'))
            slot.literal.erase(slot.literal.begin());
        while (!slot.literal.empty() && (slot.literal.back() == ' ' || slot.literal.back() == '\t'))
            slot.literal.pop_back();
    }

    if (state.interaction.dynamicSymbolsDirty)
        rebuildDynamicSymbolsAndWarnings(state);

    NumericKind originalKind = slot.numericKind;
    if (slot.expectedType == ValueType::Number && slot.numericKind == NumericKind::None && isPlainDecimalNumber(slot.literal))
    {
        NumericKind peerKind = inferSiblingNumericKind(state, block, branchIndex, slotIndex);
        if (peerKind == NumericKind::Float || peerKind == NumericKind::Double)
            slot.numericKind = peerKind;
    }

    normalizeNumericSlotOnCommit(slot);
    slot.numericKind   = originalKind; // Keep template's static kind intact
    slot.shadowLiteral = slot.literal;
}

#pragma endregion

#pragma region Type & Identifier Helpers

static void parseSingleParameter(std::string parameterText, std::string& outType, std::string& outName)
{
    outType.clear();
    outName.clear();

    std::size_t equalsPos = parameterText.find('=');
    if (equalsPos != std::string::npos)
        parameterText = parameterText.substr(0, equalsPos);

    while (!parameterText.empty() && std::isspace(static_cast<unsigned char>(parameterText.back())))
        parameterText.pop_back();
    if (parameterText.empty())
        return;

    std::size_t nameEnd   = parameterText.size();
    std::size_t nameStart = nameEnd;
    while (nameStart > 0 && (std::isalnum(static_cast<unsigned char>(parameterText[nameStart - 1])) ||
                             parameterText[nameStart - 1] == '_' ||
                             static_cast<unsigned char>(parameterText[nameStart - 1]) >= 0x80))
    {
        nameStart--;
    }

    if (nameStart == nameEnd)
        return;

    outName = parameterText.substr(nameStart, nameEnd - nameStart);
    outType = parameterText.substr(0, nameStart);
}

static std::string cleanTypeName(std::string rawType)
{
    std::size_t constPos = rawType.find("const");
    if (constPos != std::string::npos &&
        (constPos == 0 || !std::isalnum(static_cast<unsigned char>(rawType[constPos - 1]))) &&
        (constPos + 5 >= rawType.size() || !std::isalnum(static_cast<unsigned char>(rawType[constPos + 5]))))
    {
        rawType.erase(constPos, 5);
    }

    std::string cleaned;
    for (char ch : rawType)
    {
        if (ch != '&' && ch != '*' && !std::isspace(static_cast<unsigned char>(ch)))
            cleaned.push_back(ch);
    }
    return cleaned;
}

static bool isOpaqueResourceType(const std::string& typeName)
{
    return typeName == "Texture2D"       || typeName == "Font"     || typeName == "Sound"    ||
           typeName == "Music"           || typeName == "Model"    || typeName == "Camera2D" ||
           typeName == "Camera3D"        || typeName == "Shader"   || typeName == "Image"    ||
           typeName == "RenderTexture2D" || typeName == "Wave"     || typeName == "Mesh"     ||
           typeName == "Material";
}

static void parseTypeFromCppString(const std::string& rawType, ValueType& outType,
    NumericKind& outNumericKind, std::string& outTypeName)
{
    std::string cleaned = cleanTypeName(rawType);
    outTypeName    = cleaned;
    outNumericKind = NumericKind::None;

    if (cleaned == "int" || cleaned == "long" || cleaned == "size_t" || cleaned == "unsigned")
    {
        outType        = ValueType::Number;
        outNumericKind = NumericKind::Int;
    }
    else if (cleaned == "float")
    {
        outType        = ValueType::Number;
        outNumericKind = NumericKind::Float;
    }
    else if (cleaned == "double")
    {
        outType        = ValueType::Number;
        outNumericKind = NumericKind::Double;
    }
    else if (cleaned == "bool")
        outType = ValueType::Bool;
    else if (cleaned == "std::string" || cleaned == "string")
        outType = ValueType::String;
    else if (cleaned == "Color")
        outType = ValueType::Color;
    else if (cleaned == "Vector2")
        outType = ValueType::Vector2;
    else if (cleaned == "Vector3")
        outType = ValueType::Vector3;
    else if (cleaned == "Rectangle")
        outType = ValueType::Rect;
    else if (isOpaqueResourceType(cleaned))
        outType = ValueType::Resource;
    else
        outType = ValueType::Struct;
}

static bool isValidCppIdentifier(const std::string& name)
{
    if (name.empty())
        return false;

    std::size_t index = 0;
    bool isFirstCodepoint = true;
    while (index < name.size())
    {
        unsigned char lead = static_cast<unsigned char>(name[index]);
        if (lead < 0x80)
        {
            bool ok = isFirstCodepoint ? (std::isalpha(lead) || lead == '_') : (std::isalnum(lead) || lead == '_');
            if (!ok)
                return false;
            index += 1;
        }
        else
        {
            // Validate multi-byte UTF-8 sequence and reject common Unicode punctuation (—, «, », •, etc.)
            std::size_t seqLen = 0;
            if ((lead & 0xE0) == 0xC0)      seqLen = 2;
            else if ((lead & 0xF0) == 0xE0) seqLen = 3;
            else if ((lead & 0xF8) == 0xF0) seqLen = 4;
            else return false;

            if (index + seqLen > name.size())
                return false;
            for (std::size_t offset = 1; offset < seqLen; offset++)
            {
                if ((static_cast<unsigned char>(name[index + offset]) & 0xC0) != 0x80)
                    return false;
            }

            std::size_t probe = index;
            unsigned int codepoint = decodeUtf8Codepoint(name, probe);
            bool isPunctuation = (codepoint >= 0x00A0 && codepoint <= 0x00BF) ||
                                 (codepoint >= 0x2000 && codepoint <= 0x206F) ||
                                 codepoint == 0x2116;
            if (isPunctuation)
                return false;
            index += seqLen;
        }
        isFirstCodepoint = false;
    }

    static const char* kCppKeywords[] = {
        "if", "else", "for", "while", "do", "switch", "case", "default", "break", "continue",
        "return", "int", "float", "double", "bool", "char", "void", "struct", "enum", "class",
        "true", "false", "nullptr", "auto", "const", "static", "using", "namespace", "sizeof"
    };
    for (const char* keyword : kCppKeywords)
    {
        if (name == keyword)
            return false;
    }
    return true;
}

static bool slotProducesDecimal(const EditorState& state, const ArgumentSlot& slot,
    const std::unordered_map<std::string, NumericKind>& variableNumericKinds)
{
    if (slot.reporterBlockId != -1)
    {
        if (const Block* reporter = findBlock(state, slot.reporterBlockId))
        {
            if (reporter->returnNumericKind == NumericKind::Float || reporter->returnNumericKind == NumericKind::Double)
                return true;
            if (reporter->templateId == "builtin.var_get" && !reporter->slots.empty())
            {
                auto iterator = variableNumericKinds.find(reporter->slots[0].literal);
                return iterator != variableNumericKinds.end() &&
                       (iterator->second == NumericKind::Float || iterator->second == NumericKind::Double);
            }
        }
        return false;
    }

    if (slot.literal.find('.') != std::string::npos)
        return true;

    auto iterator = variableNumericKinds.find(slot.literal);
    return iterator != variableNumericKinds.end() &&
           (iterator->second == NumericKind::Float || iterator->second == NumericKind::Double);
}

static bool slotProducesWholeNumber(const EditorState& state, const ArgumentSlot& slot,
    const std::unordered_map<std::string, NumericKind>& variableNumericKinds)
{
    if (slot.reporterBlockId != -1)
    {
        if (const Block* reporter = findBlock(state, slot.reporterBlockId))
        {
            if (reporter->returnType == ValueType::Number && reporter->returnNumericKind == NumericKind::Int)
                return true;
            if (reporter->templateId == "builtin.var_get" && !reporter->slots.empty())
            {
                auto iterator = variableNumericKinds.find(reporter->slots[0].literal);
                return iterator != variableNumericKinds.end() && iterator->second == NumericKind::Int;
            }
        }
        return false;
    }

    if (slot.literal.empty())
        return false;

    auto iterator = variableNumericKinds.find(slot.literal);
    if (iterator != variableNumericKinds.end())
        return iterator->second == NumericKind::Int;

    std::size_t start = (slot.literal[0] == '-') ? 1 : 0;
    return start < slot.literal.size() &&
           std::all_of(slot.literal.begin() + start, slot.literal.end(),
                       [](unsigned char ch) { return std::isdigit(ch) != 0; });
}

#pragma endregion

#pragma region Autocomplete & Symbol Gathering

struct CollectedSymbols
{
    std::vector<std::string> assignableScalars;
    std::vector<std::string> enumConstants;
    std::vector<std::string> lists;
    std::vector<std::string> structs;
    std::vector<std::string> colors;
    std::vector<std::string> functions;
    std::vector<std::string> types;
};

static void pushUniqueString(std::vector<std::string>& list, const std::string& value)
{
    if (!value.empty() && std::find(list.begin(), list.end(), value) == list.end())
        list.push_back(value);
}

static CollectedSymbols gatherAllSymbols(const EditorState& state)
{
    CollectedSymbols symbols;
    struct StructMember { std::string name; std::string type; };
    std::unordered_map<std::string, std::vector<StructMember>> structMembers;
    std::unordered_map<std::string, std::string> listElementTypes;
    int maxSteps = int(state.blocks.size()) + 1;

    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (!block)
            continue;
        const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, block->templateId);
        if (!blockTemplate)
            continue;

        for (int index = 0; index < int(blockTemplate->fields.size()) && index < int(block->slots.size()); index++)
        {
            if (blockTemplate->fields[index].declaresFunc) pushUniqueString(symbols.functions, block->slots[index].literal);
            if (blockTemplate->fields[index].declaresType) pushUniqueString(symbols.types, block->slots[index].literal);
        }

        if (block->templateId == "cpp.struct" && !block->slots.empty() && !block->slots[0].literal.empty())
        {
            std::vector<StructMember>& members = structMembers[block->slots[0].literal];
            int childId = block->branches.empty() ? -1 : block->branches[0].firstChildId;
            for (int step = 0; childId != -1 && step < maxSteps; step++)
            {
                const Block* child = findBlock(state, childId);
                if (!child)
                    break;

                if ((child->templateId == "cpp.struct_field" || child->templateId == "cpp.struct_field_custom") &&
                    child->slots.size() >= 2 && !child->slots[1].literal.empty())
                {
                    members.push_back({ child->slots[1].literal, cleanTypeName(child->slots[0].literal) });
                }
                else if (const BlockTemplate* childTemplate = findTemplateById(state.blockTemplates, child->templateId))
                {
                    for (int fieldIndex = 0; fieldIndex < int(childTemplate->fields.size()) && fieldIndex < int(child->slots.size()); fieldIndex++)
                    {
                        if (childTemplate->fields[fieldIndex].declaresVar && !child->slots[fieldIndex].literal.empty())
                            members.push_back({ child->slots[fieldIndex].literal, "" });
                    }
                }
                childId = child->nextId;
            }
        }
    }

    pushUniqueString(symbols.types, "int");
    pushUniqueString(symbols.types, "float");
    pushUniqueString(symbols.types, "bool");
    pushUniqueString(symbols.types, "std::string");

    auto classifyAndAddVariable = [&](const std::string& rawType, const std::string& variableName) {
        if (variableName.empty())
            return;

        std::string typeName = cleanTypeName(rawType);
        if (typeName == "Color")
        {
            pushUniqueString(symbols.colors, variableName);
            return;
        }
        if (isOpaqueResourceType(typeName))
            return;

        if (auto iterator = structMembers.find(typeName); iterator != structMembers.end())
        {
            pushUniqueString(symbols.structs, variableName);
            for (const StructMember& member : iterator->second)
            {
                std::string fullName = variableName + "." + member.name;
                if (member.type == "Color")
                    pushUniqueString(symbols.colors, fullName);
                else if (!isOpaqueResourceType(member.type))
                    pushUniqueString(symbols.assignableScalars, fullName);
            }
            return;
        }

        pushUniqueString(symbols.assignableScalars, variableName);
    };

    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (!block)
            continue;

        const Block* parent = (block->parentId != -1) ? findBlock(state, block->parentId) : nullptr;
        if (parent && parent->templateId == "cpp.struct")
            continue;

        if (parent && parent->templateId == "cpp.enum" && block->templateId == "cpp.enum_value")
        {
            if (!parent->slots.empty() && !parent->slots[0].literal.empty() &&
                !block->slots.empty() && !block->slots[0].literal.empty())
            {
                pushUniqueString(symbols.enumConstants, parent->slots[0].literal + "::" + block->slots[0].literal);
            }
            continue;
        }

        if ((block->templateId == "cpp.list_create" || block->templateId == "cpp.global_list") && block->slots.size() >= 2)
        {
            std::string elementType = cleanTypeName(block->slots[0].literal);
            std::string listName    = block->slots[1].literal;
            if (!listName.empty())
            {
                pushUniqueString(symbols.lists, listName);
                if (!elementType.empty())
                    listElementTypes[listName] = elementType;
            }
            continue;
        }

        if (block->templateId == "cpp.list_foreach" || block->templateId == "cpp.for_repeat")
            continue;

        if (block->templateId == "raylib.var_color" || block->templateId == "raylib.global_color")
        {
            if (!block->slots.empty())
                classifyAndAddVariable("Color", block->slots[0].literal);
            continue;
        }

        if (block->templateId == "raylib.load_texture" || block->templateId == "raylib.global_texture" ||
            block->templateId == "raylib.load_font"    || block->templateId == "raylib.load_font_unicode" ||
            block->templateId == "raylib.global_font"  || block->templateId == "raylib.load_sound" ||
            block->templateId == "raylib.global_sound" || block->templateId == "raylib.load_music" ||
            block->templateId == "raylib.global_music" || block->templateId == "raylib.load_model" ||
            block->templateId == "raylib.global_model" || block->templateId == "raylib.camera_2d" ||
            block->templateId == "raylib.camera_3d")
        {
            continue;
        }

        if ((block->templateId == "cpp.var_of_type" || block->templateId == "cpp.global_struct_var" ||
             block->templateId == "cpp.var_typed"   || block->templateId == "cpp.global_var" ||
             block->templateId == "cpp.struct_field_custom") &&
            block->slots.size() >= 2)
        {
            classifyAndAddVariable(block->slots[0].literal, block->slots[1].literal);
            continue;
        }

        const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, block->templateId);
        if (!blockTemplate)
            continue;

        for (int index = 0; index < int(blockTemplate->fields.size()) && index < int(block->slots.size()); index++)
        {
            if (blockTemplate->fields[index].declaresVar && !block->slots[index].literal.empty())
                classifyAndAddVariable("", block->slots[index].literal);
        }
    }

    if (state.textEdit.editingBlockId != -1)
    {
        const Block* current = findBlock(state, state.textEdit.editingBlockId);
        for (int step = 0; current && step < maxSteps; step++)
        {
            if (current->templateId == "cpp.list_reverse_for" && !current->slots.empty())
            {
                pushUniqueString(symbols.assignableScalars, "i");
                if (auto iterator = listElementTypes.find(current->slots[0].literal); iterator != listElementTypes.end())
                    classifyAndAddVariable(iterator->second, current->slots[0].literal + "[i]");
            }
            if (current->templateId == "cpp.list_foreach" && current->slots.size() >= 2)
            {
                auto iterator = listElementTypes.find(current->slots[1].literal);
                classifyAndAddVariable((iterator != listElementTypes.end()) ? iterator->second : "", current->slots[0].literal);
            }
            if (current->templateId == "cpp.for_repeat" && !current->slots.empty())
                pushUniqueString(symbols.assignableScalars, current->slots[0].literal);

            if (current->isFunction)
            {
                std::string parametersText;
                if (current->templateId == "cpp.func_void" && current->slots.size() >= 2)
                    parametersText = current->slots[1].literal;
                else if (current->templateId == "cpp.func_typed" && current->slots.size() >= 3)
                    parametersText = current->slots[2].literal;

                std::size_t start = 0;
                while (start <= parametersText.size())
                {
                    std::size_t comma = parametersText.find(',', start);
                    std::string singleParam = (comma == std::string::npos)
                        ? parametersText.substr(start)
                        : parametersText.substr(start, comma - start);

                    std::string paramType, paramName;
                    parseSingleParameter(singleParam, paramType, paramName);
                    classifyAndAddVariable(paramType, paramName);

                    if (comma == std::string::npos)
                        break;
                    start = comma + 1;
                }
                break;
            }
            current = (current->parentId != -1) ? findBlock(state, current->parentId) : nullptr;
        }
    }

    return symbols;
}

std::vector<std::string> collectDeclaredVariables(const EditorState& state)
{
    CollectedSymbols symbols = gatherAllSymbols(state);
    std::vector<std::string> result = symbols.assignableScalars;
    for (const std::string& constant : symbols.enumConstants)
        result.push_back(constant);
    return result;
}

std::vector<std::string> collectDeclaredFunctions(const EditorState& state)
{
    return gatherAllSymbols(state).functions;
}

std::vector<std::string> collectDeclaredTypes(const EditorState& state)
{
    return gatherAllSymbols(state).types;
}

std::vector<std::string> collectSuggestionsForField(const EditorState& state, const FieldSpec& field)
{
    if (field.declaresVar || field.declaresFunc || field.declaresType || field.suggest == "none")
        return {};

    CollectedSymbols symbols = gatherAllSymbols(state);
    if (field.suggest == "funcs")       return symbols.functions;
    if (field.suggest == "types")       return symbols.types;
    if (field.suggest == "lists")       return symbols.lists;
    if (field.suggest == "structs")     return symbols.structs;
    if (field.suggest == "colors")      return symbols.colors;
    if (field.suggest == "assign_vars") return symbols.assignableScalars;

    std::vector<std::string> result = symbols.assignableScalars;
    for (const std::string& constant : symbols.enumConstants)
        result.push_back(constant);
    return result;
}

static void makeBadgeForSymbol(const DynamicSymbolItem& symbol, std::string& outBadge, ImU32& outColor)
{
    if (symbol.kind == BlockKind::Statement)           { outBadge = "fn"; outColor = hexToU32(0x7B4AE2); return; }
    if (symbol.returnType == ValueType::Number)
    {
        if (symbol.numericKind == NumericKind::Float)  { outBadge = "f";  outColor = hexToU32(0x3C9BDA); return; }
        if (symbol.numericKind == NumericKind::Double) { outBadge = "d";  outColor = hexToU32(0x4AA3F0); return; }
        outBadge = "i"; outColor = hexToU32(0x34C175);
        return;
    }
    if (symbol.returnType == ValueType::Bool)     { outBadge = "b";  outColor = hexToU32(0x1B9AAA); return; }
    if (symbol.returnType == ValueType::String)   { outBadge = "s";  outColor = hexToU32(0x2E9E75); return; }
    if (symbol.returnType == ValueType::Color)    { outBadge = "c";  outColor = hexToU32(0xE05A97); return; }
    if (symbol.returnType == ValueType::List)     { outBadge = "[]"; outColor = hexToU32(0xD95F28); return; }
    if (symbol.returnType == ValueType::Resource) { outBadge = "R";  outColor = hexToU32(0x9A32CC); return; }
    outBadge = "{}"; outColor = hexToU32(0x2A82A3);
}

std::vector<TypedSuggestionChip> collectTypedSuggestionsForField(
    const EditorState& state, const FieldSpec& field, const ArgumentSlot* activeSlot)
{
    std::vector<std::string> names = collectSuggestionsForField(state, field);
    if (names.empty())
        return {};

    std::unordered_map<std::string, const DynamicSymbolItem*> symbolLookup;
    for (const DynamicSymbolItem& symbol : state.interaction.dynamicSymbols)
        symbolLookup[symbol.name] = &symbol;

    ValueType wantedType     = activeSlot ? activeSlot->expectedType : field.valueType;
    NumericKind wantedNumber = activeSlot ? activeSlot->numericKind : field.numericKind;

    struct RankedChip { int rank; TypedSuggestionChip chip; };
    std::vector<RankedChip> ranked;
    ranked.reserve(names.size());

    for (const std::string& name : names)
    {
        TypedSuggestionChip chip;
        chip.name       = name;
        chip.badge      = "?";
        chip.badgeColor = hexToU32(0x6B789C);

        int rank = 3;
        if (auto iterator = symbolLookup.find(name); iterator != symbolLookup.end())
        {
            const DynamicSymbolItem& symbol = *iterator->second;
            makeBadgeForSymbol(symbol, chip.badge, chip.badgeColor);
            if (symbol.returnType == wantedType)
                rank = (wantedType == ValueType::Number && wantedNumber != NumericKind::None && symbol.numericKind == wantedNumber) ? 0 : 1;
            else if (wantedType == ValueType::Any || wantedType == ValueType::Comparable)
                rank = 1;
        }
        else if (name.find('.') != std::string::npos || name.find('[') != std::string::npos)
        {
            chip.badge      = ".";
            chip.badgeColor = hexToU32(0x2A82A3);
            rank = 2;
        }
        else if (name.find("::") != std::string::npos)
        {
            chip.badge      = "E";
            chip.badgeColor = hexToU32(0x2C8AA6);
            rank = 2;
        }

        ranked.push_back({ rank, std::move(chip) });
    }

    std::stable_sort(ranked.begin(), ranked.end(), [](const RankedChip& left, const RankedChip& right) {
        return left.rank < right.rank;
    });

    std::vector<TypedSuggestionChip> result;
    result.reserve(ranked.size());
    for (RankedChip& entry : ranked)
        result.push_back(std::move(entry.chip));
    return result;
}

#pragma endregion

#pragma region Scope & Static Warning Builder

static void gatherEnclosingScopeVariables(
    const EditorState& state,
    const Block& startBlock,
    const std::unordered_map<std::string, std::string>& listElementTypes,
    std::unordered_map<std::string, ValueType>& outTypes,
    std::unordered_map<std::string, NumericKind>& outNumericKinds,
    std::unordered_map<std::string, std::string>& outTypeNames,
    std::unordered_set<std::string>& outNames)
{
    int maxSteps = int(state.blocks.size()) + 1;
    const Block* current = &startBlock;
    for (int step = 0; current && step < maxSteps; step++)
    {
        if (current->templateId == "cpp.list_reverse_for")
        {
            outNames.insert("i");
            outTypes["i"]        = ValueType::Number;
            outNumericKinds["i"] = NumericKind::Int;
            outTypeNames["i"]    = "int";
        }
        else if (current->templateId == "cpp.for_repeat" && !current->slots.empty() && !current->slots[0].literal.empty())
        {
            const std::string& loopVar = current->slots[0].literal;
            outNames.insert(loopVar);
            outTypes[loopVar]        = ValueType::Number;
            outNumericKinds[loopVar] = NumericKind::Int;
            outTypeNames[loopVar]    = "int";
        }
        else if (current->templateId == "cpp.list_foreach" && current->slots.size() >= 2 && !current->slots[0].literal.empty())
        {
            const std::string& itemVar  = current->slots[0].literal;
            const std::string& listName = current->slots[1].literal;
            outNames.insert(itemVar);
            if (auto iterator = listElementTypes.find(listName); iterator != listElementTypes.end())
            {
                ValueType valueType = ValueType::Any;
                NumericKind numericKind = NumericKind::None;
                std::string typeName;
                parseTypeFromCppString(iterator->second, valueType, numericKind, typeName);
                outTypes[itemVar]     = valueType;
                outTypeNames[itemVar] = typeName;
                if (numericKind != NumericKind::None)
                    outNumericKinds[itemVar] = numericKind;
            }
            else
            {
                outTypes[itemVar] = ValueType::Any;
            }
        }
        else if (current->isFunction)
        {
            std::string parametersText;
            if (current->templateId == "cpp.func_void" && current->slots.size() >= 2)
                parametersText = current->slots[1].literal;
            else if (current->templateId == "cpp.func_typed" && current->slots.size() >= 3)
                parametersText = current->slots[2].literal;

            std::size_t start = 0;
            while (start <= parametersText.size())
            {
                std::size_t comma = parametersText.find(',', start);
                std::string singleParam = (comma == std::string::npos)
                    ? parametersText.substr(start)
                    : parametersText.substr(start, comma - start);

                std::string paramType, paramName;
                parseSingleParameter(singleParam, paramType, paramName);
                if (!paramName.empty())
                {
                    ValueType valueType = ValueType::Any;
                    NumericKind numericKind = NumericKind::None;
                    std::string typeName;
                    parseTypeFromCppString(paramType, valueType, numericKind, typeName);
                    outNames.insert(paramName);
                    outTypes[paramName]     = valueType;
                    outTypeNames[paramName] = typeName;
                    if (numericKind != NumericKind::None)
                        outNumericKinds[paramName] = numericKind;
                }

                if (comma == std::string::npos)
                    break;
                start = comma + 1;
            }
            break;
        }

        current = (current->parentId != -1) ? findBlock(state, current->parentId) : nullptr;
    }
}

static std::string translateWarning(const EditorState& state, const char* key, const char* fallback,
    const std::vector<std::string>& arguments = {})
{
    const char* format = translateText(state, key, fallback);
    return arguments.empty() ? std::string(format) : buildBlockCode(format, arguments);
}

static void validateSlotVector(const EditorState& state, Block& block,
    const std::vector<ArgumentSlot>& slots,
    const std::unordered_map<std::string, ValueType>& scopedTypes,
    const std::unordered_set<std::string>& scopedNames)
{
    for (const ArgumentSlot& slot : slots)
    {
        if (!block.warningText.empty())
            return;

        if (slot.reporterBlockId != -1)
        {
            if (const Block* reporter = findBlock(state, slot.reporterBlockId))
            {
                if (!areValueTypesCompatible(slot.expectedType, slot.expectedTypeName,
                    reporter->returnType, reporter->returnTypeName))
                {
                    block.warningText = translateWarning(
                        state, "warn.type_mismatch",
                        "Type mismatch: '{}' doesn't match the expected slot type!",
                        { reporter->label }
                    );
                }
            }
            continue;
        }

        if (slot.expectedType == ValueType::Bool && slot.acceptsReporter)
        {
            if (slot.literal != "true" && slot.literal != "false" && isValidNumericLiteral(slot.literal))
            {
                block.warningText = translateWarning(
                    state, "warn.bool_number",
                    "Heads up: assigning a number to bool converts 0 to false and anything else to true. Prefer true or false!"
                );
            }
            continue;
        }

        if (slot.expectedType != ValueType::Number || !slot.acceptsReporter)
            continue;

        const std::string& value = slot.literal;
        if (value.empty())
        {
            block.warningText = translateWarning(state, "warn.empty_number", "Empty number value!");
            continue;
        }
        if (isValidNumericLiteral(value))
            continue;

        // Allow compound C++ expressions without false-positive numeric warnings
        if (value.find('(') != std::string::npos || value.find('.') != std::string::npos ||
            value.find(':') != std::string::npos || value.find('+') != std::string::npos ||
            value.find('-') != std::string::npos || value.find('*') != std::string::npos ||
            value.find('/') != std::string::npos || value.find('[') != std::string::npos)
        {
            continue;
        }

        if (auto iterator = scopedTypes.find(value); iterator != scopedTypes.end())
        {
            if (iterator->second != ValueType::Number && iterator->second != ValueType::Bool && iterator->second != ValueType::Any)
            {
                block.warningText = translateWarning(state, "warn.not_a_number", "'{}' is not a number!", { value });
            }
        }
        else if (!scopedNames.contains(value))
        {
            block.warningText = translateWarning(state, "warn.invalid_number", "Invalid number '{}'!", { value });
        }
    }
}

void rebuildDynamicSymbolsAndWarnings(EditorState& state)
{
    state.interaction.dynamicSymbols.clear();
    state.interaction.colorVariableSwatches.clear();

    std::unordered_map<std::string, ValueType>   variableTypes;
    std::unordered_map<std::string, NumericKind> variableNumericKinds;
    std::unordered_map<std::string, std::string> variableTypeNames;
    std::unordered_map<std::string, std::string> listElementTypes;
    std::unordered_set<std::string>              knownVariableNames;
    std::unordered_map<std::string, int>         scopeDeclarationCounts;

    for (auto& [id, block] : state.blocks)
        block.warningText.clear();

    auto addUniqueSymbol = [&](DynamicSymbolItem item) {
        for (const DynamicSymbolItem& existing : state.interaction.dynamicSymbols)
        {
            if (existing.name == item.name && existing.templateId == item.templateId)
                return;
        }
        state.interaction.dynamicSymbols.push_back(std::move(item));
    };

    // 1. Collect declared variables, enums, lists, and functions + catch duplicate/invalid declarations
    for (int id : state.zOrder)
    {
        Block* block = findBlock(state, id);
        if (!block)
            continue;

        const Block* parent = (block->parentId != -1) ? findBlock(state, block->parentId) : nullptr;
        if (parent && parent->templateId == "cpp.struct")
            continue;

        if (block->isFunction && !block->slots.empty())
        {
            std::string functionName = (block->templateId == "cpp.func_typed" && block->slots.size() >= 2)
                ? block->slots[1].literal : block->slots[0].literal;
            if (!functionName.empty())
            {
                if (!isValidCppIdentifier(functionName))
                {
                    block->warningText = translateWarning(
                        state, "warn.invalid_func_name",
                        "Invalid C++ function name '{}'!",
                        { functionName }
                    );
                }

                DynamicSymbolItem item;
                item.name         = functionName;
                item.displayLabel = functionName + "()";
                item.templateId   = (block->templateId == "cpp.func_typed") ? "cpp.call_assign" : "cpp.call_func";
                item.kind         = BlockKind::Statement;
                item.color        = block->color;
                item.info         = translateText(state, "symbol.call_func_info", "Calls your custom function") +
                                    std::string(" '") + functionName + "'";
                item.arguments    = (block->templateId == "cpp.func_typed")
                    ? std::vector<std::string>{ "result", functionName, "" }
                    : std::vector<std::string>{ functionName, "" };
                addUniqueSymbol(std::move(item));
            }
            continue;
        }

        if (parent && parent->templateId == "cpp.enum" && block->templateId == "cpp.enum_value")
        {
            if (!parent->slots.empty() && !block->slots.empty() && !block->slots[0].literal.empty())
            {
                std::string fullName = parent->slots[0].literal + "::" + block->slots[0].literal;
                knownVariableNames.insert(fullName);
                variableTypes[fullName]        = ValueType::Number;
                variableNumericKinds[fullName] = NumericKind::Int;
                variableTypeNames[fullName]    = "int";

                DynamicSymbolItem item;
                item.name         = fullName;
                item.displayLabel = fullName;
                item.templateId   = "builtin.var_get";
                item.arguments    = { fullName };
                item.kind         = BlockKind::Reporter;
                item.returnType   = ValueType::Number;
                item.numericKind  = NumericKind::Int;
                item.color        = { 0x2C, 0x8A, 0xA6, 0xFF };
                item.info         = "Enum constant '" + fullName + "'";
                addUniqueSymbol(std::move(item));
            }
            continue;
        }

        std::string variableName;
        ValueType   valueType = ValueType::Number;
        NumericKind numericKind = NumericKind::None;
        std::string typeName;

        if ((block->templateId == "cpp.var_typed" || block->templateId == "cpp.global_var" ||
             block->templateId == "cpp.var_of_type" || block->templateId == "cpp.global_struct_var") &&
            block->slots.size() >= 2)
        {
            variableName = block->slots[1].literal;
            parseTypeFromCppString(block->slots[0].literal, valueType, numericKind, typeName);
        }
        else if ((block->templateId == "cpp.list_create" || block->templateId == "cpp.global_list") && block->slots.size() >= 2)
        {
            variableName = block->slots[1].literal;
            valueType    = ValueType::List;
            typeName     = cleanTypeName(block->slots[0].literal);
            if (!variableName.empty() && !typeName.empty())
                listElementTypes[variableName] = typeName;
        }
        else if ((block->templateId == "raylib.load_texture" || block->templateId == "raylib.global_texture") && !block->slots.empty())
        {
            variableName = block->slots[0].literal; valueType = ValueType::Resource; typeName = "Texture2D";
        }
        else if ((block->templateId == "raylib.load_font" || block->templateId == "raylib.load_font_unicode" ||
                  block->templateId == "raylib.global_font") && !block->slots.empty())
        {
            variableName = block->slots[0].literal; valueType = ValueType::Resource; typeName = "Font";
        }
        else if ((block->templateId == "raylib.load_sound" || block->templateId == "raylib.global_sound") && !block->slots.empty())
        {
            variableName = block->slots[0].literal; valueType = ValueType::Resource; typeName = "Sound";
        }
        else if ((block->templateId == "raylib.load_music" || block->templateId == "raylib.global_music") && !block->slots.empty())
        {
            variableName = block->slots[0].literal; valueType = ValueType::Resource; typeName = "Music";
        }
        else if ((block->templateId == "raylib.load_model" || block->templateId == "raylib.global_model") && !block->slots.empty())
        {
            variableName = block->slots[0].literal; valueType = ValueType::Resource; typeName = "Model";
        }
        else if ((block->templateId == "raylib.var_color" || block->templateId == "raylib.global_color") && !block->slots.empty())
        {
            variableName = block->slots[0].literal;
            valueType    = ValueType::Color;
            typeName     = "Color";
            if (block->slots.size() >= 2)
            {
                const FieldSpec* colorField = getBlockFieldSpec(state, *block, 1);
                SDL_Color swatch{};
                if (tryResolvePillColorSwatch(state, colorField, block->slots[1].literal, swatch))
                    state.interaction.colorVariableSwatches[variableName] = swatch;
            }
        }
        else if (const BlockTemplate* blockTemplate = findTemplateById(state.blockTemplates, block->templateId))
        {
            for (int fieldIndex = 0; fieldIndex < int(blockTemplate->fields.size()) && fieldIndex < int(block->slots.size()); fieldIndex++)
            {
                if (blockTemplate->fields[fieldIndex].declaresVar && !block->slots[fieldIndex].literal.empty())
                {
                    variableName = block->slots[fieldIndex].literal;
                    valueType    = ValueType::Number;
                    numericKind  = NumericKind::Int;
                    typeName     = "int";
                    break;
                }
            }
        }

        if (variableName.empty())
            continue;

        if (!isValidCppIdentifier(variableName))
        {
            block->warningText = translateWarning(
                state, "warn.invalid_var_name",
                "Invalid C++ variable name '{}'!",
                { variableName }
            );
        }

        knownVariableNames.insert(variableName);
        variableTypes[variableName]     = valueType;
        variableTypeNames[variableName] = typeName;
        if (numericKind != NumericKind::None)
            variableNumericKinds[variableName] = numericKind;

        if (block->templateId != "cpp.list_foreach" && block->templateId != "cpp.for_repeat")
        {
            // Globals share one C++ namespace across ALL tabs; locals stay scoped to their stack
            std::string scopeKey = block->isTopLevel
                ? ("global:" + variableName)
                : (std::to_string(block->tabId) + ":" +
                   std::to_string(block->parentId) + ":" +
                   std::to_string(block->parentBranchIndex) + ":" + variableName);
            if (++scopeDeclarationCounts[scopeKey] > 1 && block->warningText.empty())
            {
                block->warningText = translateWarning(
                    state, "warn.duplicate_var",
                    "Duplicate variable '{}' in the same scope!",
                    { variableName }
                );
            }
        }

        DynamicSymbolItem item;
        item.name         = variableName;
        item.displayLabel = variableName;
        item.templateId   = "builtin.var_get";
        item.arguments    = { variableName };
        item.kind         = BlockKind::Reporter;
        item.returnType   = valueType;
        item.numericKind  = numericKind;
        item.typeName     = typeName;
        item.color        = { 0xBF, 0x3F, 0x90, 0xFF };
        item.info         = "Reads variable '" + variableName + "'" + (typeName.empty() ? "" : " (" + typeName + ")");
        addUniqueSymbol(std::move(item));
    }

    // 2. Dynamically lock value-slot types for variable declarations and assignments (preserves exact typeName!)
    for (int id : state.zOrder)
    {
        Block* block = findBlock(state, id);
        if (!block)
            continue;

        auto applySlotType = [&](int slotIndex, ValueType newType, NumericKind newNumericKind, const std::string& newTypeName) {
            if (slotIndex < 0 || slotIndex >= int(block->slots.size()))
                return;
            ArgumentSlot& slot = block->slots[slotIndex];
            if (slot.expectedType != newType || slot.numericKind != newNumericKind || slot.expectedTypeName != newTypeName)
            {
                slot.expectedType     = newType;
                slot.numericKind      = newNumericKind;
                slot.expectedTypeName = newTypeName;
                markBlockAndAncestorsDirty(state, block->id);
            }
        };

        if ((block->templateId == "cpp.var_typed" || block->templateId == "cpp.global_var" ||
             block->templateId == "cpp.var_of_type" || block->templateId == "cpp.global_struct_var") &&
            block->slots.size() >= 3)
        {
            ValueType valueType = ValueType::Any;
            NumericKind numericKind = NumericKind::None;
            std::string typeName;
            parseTypeFromCppString(block->slots[0].literal, valueType, numericKind, typeName);
            applySlotType(2, valueType, numericKind, typeName);
        }
        else if (block->templateId == "cpp.compound_assign" && block->slots.size() >= 3)
        {
            auto scopedTypes     = variableTypes;
            auto scopedNums      = variableNumericKinds;
            auto scopedTypeNames = variableTypeNames;
            auto scopedNames     = knownVariableNames;
            gatherEnclosingScopeVariables(state, *block, listElementTypes, scopedTypes, scopedNums, scopedTypeNames, scopedNames);

            if (auto iterator = scopedTypes.find(block->slots[0].literal); iterator != scopedTypes.end())
            {
                auto numIt  = scopedNums.find(block->slots[0].literal);
                auto nameIt = scopedTypeNames.find(block->slots[0].literal);
                applySlotType(
                    2,
                    iterator->second,
                    (numIt != scopedNums.end()) ? numIt->second : NumericKind::None,
                    (nameIt != scopedTypeNames.end()) ? nameIt->second : std::string("")
                );
            }
        }
    }

    // 3. Static bug hunter: asset loads inside loops, missing assets, duplicate switch cases & struct fields
    auto isLoopBlock = [](const Block& block) {
        return block.templateId == "raylib.while_open" ||
               block.templateId == "easy_raylib.create_window" ||
               block.templateId == "cpp.while" ||
               block.templateId == "cpp.repeat" ||
               block.templateId == "cpp.for_repeat" ||
               block.templateId == "cpp.list_foreach" ||
               block.templateId == "cpp.list_reverse_for";
    };
    auto isInsideLoop = [&](const Block& block) {
        int currentId = block.parentId;
        int maxSteps  = int(state.blocks.size()) + 1;
        for (int step = 0; currentId != -1 && step < maxSteps; step++)
        {
            const Block* parent = findBlock(state, currentId);
            if (!parent)
                break;
            if (isLoopBlock(*parent))
                return true;
            currentId = parent->parentId;
        }
        return false;
    };
    auto isLoadAssetBlock = [](const Block& block) {
        const std::string& id = block.templateId;
        return id == "raylib.load_texture" || id == "raylib.assign_load_texture" ||
               id == "raylib.load_font"    || id == "raylib.load_font_unicode" || id == "raylib.assign_load_font_unicode" ||
               id == "raylib.load_sound"   || id == "raylib.assign_load_sound" ||
               id == "raylib.load_music"   || id == "raylib.assign_load_music" ||
               id == "raylib.load_model"   || id == "raylib.assign_load_model" ||
               id == "raylib.set_app_icon";
    };

    std::unordered_set<std::string> functionsCalledInLoop;
    for (int id : state.zOrder)
    {
        const Block* block = findBlock(state, id);
        if (!block || !isInsideLoop(*block))
            continue;
        if (block->templateId == "cpp.call_func" && !block->slots.empty())
            functionsCalledInLoop.insert(block->slots[0].literal);
        else if (block->templateId == "cpp.call_assign" && block->slots.size() >= 2)
            functionsCalledInLoop.insert(block->slots[1].literal);
    }

    std::filesystem::path projectDir = findAppRootDir() / "Your Project";
    std::error_code fsError;

    for (int id : state.zOrder)
    {
        Block* block = findBlock(state, id);
        if (!block)
            continue;

        if ((block->templateId == "cpp.math_expr" || block->templateId == "cpp.logic_expr") && block->warningText.empty())
        {
            int balance = 0;
            for (const ArgumentSlot& s : block->slots)
            {
                if (s.expectedTypeName == "__MATH_OPEN__" || s.expectedTypeName == "__MATH_FN__")
                    balance++;
                else if (s.expectedTypeName == "__MATH_CLOSE__")
                    balance--;
                if (balance < 0)
                    break;
            }
            if (balance != 0)
                block->warningText = translateWarning(state, "warn.unbalanced_parens", "Unbalanced parentheses!");
        }

        if (isLoadAssetBlock(*block))
        {
            bool badLifetime = isInsideLoop(*block);
            if (!badLifetime)
            {
                int currentId = block->parentId;
                int maxSteps  = int(state.blocks.size()) + 1;
                for (int step = 0; currentId != -1 && step < maxSteps; step++)
                {
                    const Block* parent = findBlock(state, currentId);
                    if (!parent)
                        break;
                    if (parent->isFunction && !parent->slots.empty())
                    {
                        std::string functionName = (parent->templateId == "cpp.func_typed" && parent->slots.size() >= 2)
                            ? parent->slots[1].literal : parent->slots[0].literal;
                        if (functionsCalledInLoop.contains(functionName))
                            badLifetime = true;
                        break;
                    }
                    currentId = parent->parentId;
                }
            }

            if (badLifetime)
            {
                block->warningText = translateWarning(
                    state, "warn.load_in_loop",
                    "Memory leak! Loading assets inside a loop reloads them every frame! Declare globally and load once after InitWindow/InitAudioDevice."
                );
            }
            else if (block->slots.size() >= 2 && block->slots[1].reporterBlockId == -1 && !block->slots[1].literal.empty())
            {
                std::filesystem::path assetPath = projectDir / fromUtf8(block->slots[1].literal.c_str());
                if (!std::filesystem::exists(assetPath, fsError))
                {
                    block->warningText = translateWarning(
                        state, "warn.missing_asset",
                        "Asset file '{}' not found inside 'Your Project/'!",
                        { block->slots[1].literal }
                    );
                }
            }
        }
        else if (block->mutatorKind == "switch" && block->warningText.empty())
        {
            std::unordered_set<std::string> seenCases;
            for (const BlockBranch& branch : block->branches)
            {
                if (branch.kind != BranchKind::Case || branch.slots.empty())
                    continue;
                const std::string& caseValue = branch.slots[0].literal;
                if (!caseValue.empty() && !seenCases.insert(caseValue).second)
                {
                    block->warningText = translateWarning(state, "warn.dup_case", "Duplicate switch case '{}'!", { caseValue });
                    break;
                }
            }
        }
        else if (block->templateId == "cpp.struct" && !block->branches.empty() && block->warningText.empty())
        {
            std::unordered_set<std::string> seenFields;
            int childId  = block->branches[0].firstChildId;
            int maxSteps = int(state.blocks.size()) + 1;
            for (int step = 0; childId != -1 && step < maxSteps; step++)
            {
                Block* child = findBlock(state, childId);
                if (!child)
                    break;
                if ((child->templateId == "cpp.struct_field" || child->templateId == "cpp.struct_field_custom") &&
                    child->slots.size() >= 2)
                {
                    const std::string& fieldName = child->slots[1].literal;
                    if (!fieldName.empty() && !seenFields.insert(fieldName).second)
                        child->warningText = translateWarning(state, "warn.dup_field", "Duplicate struct field '{}'!", { fieldName });
                }
                childId = child->nextId;
            }
        }
    }

    // 4. Scope-aware slot validation (header AND branch slots!), precision truncation, int division & float modulo
    for (int id : state.zOrder)
    {
        Block* block = findBlock(state, id);
        if (!block || !block->warningText.empty())
            continue;

        auto scopedTypes     = variableTypes;
        auto scopedNums      = variableNumericKinds;
        auto scopedTypeNames = variableTypeNames;
        auto scopedNames     = knownVariableNames;
        gatherEnclosingScopeVariables(state, *block, listElementTypes, scopedTypes, scopedNums, scopedTypeNames, scopedNames);

        validateSlotVector(state, *block, block->slots, scopedTypes, scopedNames);
        for (const BlockBranch& branch : block->branches)
        {
            if (!block->warningText.empty())
                break;
            validateSlotVector(state, *block, branch.slots, scopedTypes, scopedNames);
        }
        if (!block->warningText.empty())
            continue;

        if ((block->templateId == "cpp.var_typed" || block->templateId == "cpp.global_var") &&
            block->slots.size() >= 3 && cleanTypeName(block->slots[0].literal) == "int" &&
            slotProducesDecimal(state, block->slots[2], scopedNums))
        {
            block->warningText = translateWarning(
                state, "warn.precision_int_var",
                "Precision warning: decimal value assigned to int '{}'!",
                { block->slots[1].literal }
            );
        }
        else if (block->templateId == "cpp.compound_assign" && block->slots.size() >= 3)
        {
            auto iterator = scopedNums.find(block->slots[0].literal);
            if (iterator != scopedNums.end() && iterator->second == NumericKind::Int &&
                (block->slots[1].literal == "=" || block->slots[1].literal == "+=" || block->slots[1].literal == "-=") &&
                slotProducesDecimal(state, block->slots[2], scopedNums))
            {
                block->warningText = translateWarning(
                    state, "warn.precision_int_assign",
                    "Precision warning: decimal into int '{}'!",
                    { block->slots[0].literal }
                );
            }
        }
        else if (block->kind == BlockKind::Reporter && block->slots.size() >= 3)
        {
            const std::string& op = block->slots[1].literal;
            if (op == "/" &&
                slotProducesWholeNumber(state, block->slots[0], scopedNums) &&
                slotProducesWholeNumber(state, block->slots[2], scopedNums))
            {
                block->warningText = translateWarning(state, "warn.int_division", "Whole-number division drops decimals!");
            }
            else if (op == "%" &&
                     (slotProducesDecimal(state, block->slots[0], scopedNums) ||
                      slotProducesDecimal(state, block->slots[2], scopedNums)))
            {
                block->warningText = translateWarning(state, "warn.float_modulo", "Modulo (%) only works on whole numbers (int)!");
            }
        }
        else if (block->templateId == "builtin.var_get" && !block->slots.empty())
        {
            const std::string& variableName = block->slots[0].literal;
            if (!variableName.empty() && !scopedNames.contains(variableName))
                block->warningText = translateWarning(state, "warn.undeclared_var", "Variable '{}' isn't declared yet.", { variableName });
        }

        // Warn when dereferencing a pointer without an enclosing `ptr != nullptr` guard
        if ((block->templateId == "cpp.ptr_assign_value" ||
             block->templateId == "cpp.val_deref" ||
             block->templateId == "cpp.val_ptr_field") &&
            !block->slots.empty() && !block->slots[0].literal.empty() && block->warningText.empty())
        {
            const std::string& ptrName = block->slots[0].literal;
            bool guarded = false;
            int curId = block->parentId;
            int guardSteps = 0;
            while (curId != -1 && guardSteps++ <= int(state.blocks.size()) + 1)
            {
                const Block* parent = findBlock(state, curId);
                if (!parent)
                    break;
                if (parent->templateId == "cpp.if" && !parent->slots.empty())
                {
                    std::string condText = getSlotPreviewText(state, *parent, 0);
                    if (condText.find(ptrName) != std::string::npos &&
                        (condText.find("nullptr") != std::string::npos ||
                         condText.find("points to something") != std::string::npos))
                    {
                        guarded = true;
                        break;
                    }
                }
                curId = parent->parentId;
            }
            if (!guarded)
            {
                block->warningText = translateWarning(
                    state, "warn.unguarded_ptr",
                    "Safety tip: check `{} != nullptr` inside an `If` before using this pointer so your game never crashes!",
                    { ptrName }
                );
            }
        }
    }

    state.interaction.dynamicSymbolsDirty = false;
}

static bool isIdentByteChar(char ch)
{
    unsigned char u = static_cast<unsigned char>(ch);
    return std::isalnum(u) || u == '_' || u >= 0x80;
}

// Replaces whole-identifier occurrences of `oldName` with `newName` while skipping "..." string literals
static int replaceWholeIdentifierOutsideStrings(std::string& text, const std::string& oldName, const std::string& newName)
{
    if (oldName.empty() || oldName == newName)
        return 0;

    int replacements = 0;
    bool inString    = false;
    bool escaped     = false;
    std::size_t pos  = 0;

    while (pos < text.size())
    {
        char ch = text[pos];
        if (inString)
        {
            if (escaped) escaped = false;
            else if (ch == '\\') escaped = true;
            else if (ch == '"') inString = false;
            pos++;
            continue;
        }
        if (ch == '"')
        {
            inString = true;
            pos++;
            continue;
        }

        if (text.compare(pos, oldName.size(), oldName) == 0)
        {
            bool leftOk  = (pos == 0) || !isIdentByteChar(text[pos - 1]);
            std::size_t endPos = pos + oldName.size();
            bool rightOk = (endPos == text.size()) || !isIdentByteChar(text[endPos]);
            if (leftOk && rightOk)
            {
                text.replace(pos, oldName.size(), newName);
                pos += newName.size();
                replacements++;
                continue;
            }
        }
        pos++;
    }
    return replacements;
}

int renameSymbolEverywhere(EditorState& state, int declBlockId, const std::string& oldName, const std::string& newName)
{
    if (oldName.empty() || newName.empty() || oldName == newName)
        return 0;
    if (!findBlock(state, declBlockId))
        return 0;

    pushCurrentUndoSnapshot(state);

    int totalChanged = 0;
    auto updateSlotVector = [&](Block& block, std::vector<ArgumentSlot>& slots, int branchIndex) {
        for (int slotIndex = 0; slotIndex < int(slots.size()); slotIndex++)
        {
            ArgumentSlot& slot = slots[slotIndex];
            if (slot.reporterBlockId != -1)
                continue;

            const FieldSpec* field = (branchIndex < 0) ? getBlockFieldSpec(state, block, slotIndex) : nullptr;
            // Skip plain text message slots (e.g. window title or DrawText string)
            if (field && field->kind == FieldKind::Text && slot.expectedType == ValueType::String)
                continue;

            if (slot.literal == oldName)
            {
                slot.literal       = newName;
                slot.shadowLiteral = newName;
                totalChanged++;
                markBlockAndAncestorsDirty(state, block.id);
            }
            else if (replaceWholeIdentifierOutsideStrings(slot.literal, oldName, newName) > 0)
            {
                slot.shadowLiteral = slot.literal;
                totalChanged++;
                markBlockAndAncestorsDirty(state, block.id);
            }
        }
    };

    for (auto& [id, block] : state.blocks)
    {
        updateSlotVector(block, block.slots, -1);
        for (int branchIndex = 0; branchIndex < int(block.branches.size()); branchIndex++)
            updateSlotVector(block, block.branches[branchIndex].slots, branchIndex);

        block.label = buildBlockCode(getBlockDisplayFormat(state, block), collectSlotTexts(state, block.slots));
    }

    if (totalChanged > 0)
    {
        state.interaction.dynamicSymbolsDirty = true;
        layoutAllBlocks(state);
        markCodeNeedToUpdate(state);
    }
    return totalChanged;
}

bool reorderTopLevelDeclaration(EditorState& state, int sourceBlockId, int targetBlockId, bool placeAfter, bool recordUndo)
{
    if (sourceBlockId == targetBlockId)
        return false;

    Block* source = findBlock(state, sourceBlockId);
    Block* target = findBlock(state, targetBlockId);
    if (!source || !target || !source->isTopLevel || !target->isTopLevel)
        return false;
    if (source->topLevelPriority != target->topLevelPriority)
        return false;

    if (recordUndo)
        pushCurrentUndoSnapshot(state);

    // Check if source and target live inside the same linked top-level chain
    int sourceRootId = findRootId(state, sourceBlockId);
    int targetRootId = findRootId(state, targetBlockId);
    bool sameChain   = (sourceRootId == targetRootId);

    if (sameChain)
    {
        // Save the TRUE chain head anchor BEFORE splicing so the stack never shifts vertically!
        float anchorX = source->rect.x;
        float anchorY = source->rect.y;
        if (const Block* oldRoot = findBlock(state, sourceRootId))
        {
            anchorX = oldRoot->rect.x;
            anchorY = oldRoot->rect.y;
        }

        // Detach `source` from its current chain neighbors cleanly
        int oldPrev = source->prevId;
        int oldNext = source->nextId;
        if (oldPrev != -1)
        {
            if (Block* prevBlock = findBlock(state, oldPrev))
                prevBlock->nextId = oldNext;
        }
        if (oldNext != -1)
        {
            if (Block* nextBlock = findBlock(state, oldNext))
                nextBlock->prevId = oldPrev;
        }
        source->prevId = -1;
        source->nextId = -1;

        // Splice `source` right before or after `target`
        if (placeAfter)
        {
            int targetNext = target->nextId;
            source->prevId = target->id;
            source->nextId = targetNext;
            target->nextId = source->id;
            if (targetNext != -1)
            {
                if (Block* nextBlock = findBlock(state, targetNext))
                    nextBlock->prevId = source->id;
            }
        }
        else
        {
            int targetPrev = target->prevId;
            source->prevId = targetPrev;
            source->nextId = target->id;
            target->prevId = source->id;
            if (targetPrev != -1)
            {
                if (Block* prevBlock = findBlock(state, targetPrev))
                    prevBlock->nextId = source->id;
            }
        }

        // Restore exact chain head anchor (even if the head block itself changed!)
        int newRootId = findRootId(state, source->id);
        if (Block* newRoot = findBlock(state, newRootId))
        {
            newRoot->rect.x = anchorX;
            newRoot->rect.y = anchorY;
        }
    }
    else
    {
        // Separate unchained roots: shift source root Y directly above or below target root
        if (Block* sourceRoot = findBlock(state, sourceRootId); sourceRoot && findBlock(state, targetRootId))
        {
            const Block* targetRoot = findBlock(state, targetRootId);
            sourceRoot->rect.y = placeAfter ? (targetRoot->rect.y + targetRoot->rect.h + 12.0f)
                                            : (targetRoot->rect.y - 12.0f);
        }
    }

    layoutAllBlocks(state);
    state.interaction.dynamicSymbolsDirty = true;
    markCodeNeedToUpdate(state);
    return true;
}

#pragma endregion