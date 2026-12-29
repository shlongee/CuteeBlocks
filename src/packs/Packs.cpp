// Packs.cpp : Loads *.pack.json files (or embedded defaults), validates IDs & builds SDK requirements

#include "Packs.h"
#include "CuteeUtils.h"
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

extern const unsigned char kDefaultCppPackJson[];
extern const std::size_t   kDefaultCppPackJsonSize;

extern const unsigned char kDefaultRaylibPackJson[];
extern const std::size_t   kDefaultRaylibPackJsonSize;

extern const unsigned char kDefaultEasyRaylibPackJson[];
extern const std::size_t   kDefaultEasyRaylibPackJsonSize;

extern const unsigned char kDefaultVfxPackJson[];
extern const std::size_t   kDefaultVfxPackJsonSize;

extern const unsigned char kRuntimeWindowH[];
extern const std::size_t   kRuntimeWindowHSize;

extern const unsigned char kRuntimeVfxH[];
extern const std::size_t   kRuntimeVfxHSize;

#pragma region Text & Path Helpers

struct DefaultPackBlob
{
    const char*          filename;
    const unsigned char* bytes;
    std::size_t          size;
};

static std::vector<DefaultPackBlob> getDefaultPackBlobs()
{
    return {
        { "cpp_core.pack.json",    kDefaultCppPackJson,        kDefaultCppPackJsonSize },
        { "easy_raylib.pack.json", kDefaultEasyRaylibPackJson, kDefaultEasyRaylibPackJsonSize },
        { "raylib.pack.json",      kDefaultRaylibPackJson,     kDefaultRaylibPackJsonSize },
        { "vfx.pack.json",         kDefaultVfxPackJson,        kDefaultVfxPackJsonSize }
    };
}

static bool resolveRuntimeHelperContent(const std::string& filename, std::string& outContent)
{
    // In dev builds next to CMakeLists.txt, read live straight from runtime_headers/
    filesystem::path livePath = findAppRootDir() / "runtime_headers" / fromUtf8(filename.c_str()).filename();
    std::error_code errorCode;
    if (filesystem::is_regular_file(livePath, errorCode))
    {
        std::ifstream input(livePath, std::ios::binary);
        if (input)
        {
            std::ostringstream buffer;
            buffer << input.rdbuf();
            outContent = buffer.str();
            return true;
        }
    }

    if (filename == "cuteeblocks_window.h")
    {
        outContent.assign(reinterpret_cast<const char*>(kRuntimeWindowH), kRuntimeWindowHSize);
        return true;
    }
    if (filename == "cuteeblocks_vfx.h")
    {
        outContent.assign(reinterpret_cast<const char*>(kRuntimeVfxH), kRuntimeVfxHSize);
        return true;
    }
    return false;
}

void splitFormatParts(const std::string& format, std::vector<std::string>& outStaticParts)
{
    outStaticParts.clear();
    std::size_t position = 0;
    while (true)
    {
        std::size_t placeholderPos = format.find("{}", position);
        if (placeholderPos == std::string::npos)
        {
            outStaticParts.push_back(format.substr(position));
            break;
        }
        outStaticParts.push_back(format.substr(position, placeholderPos - position));
        position = placeholderPos + 2;
    }
}

std::string buildBlockCode(const std::string& format, const std::vector<std::string>& arguments)
{
    std::vector<std::string> parts;
    splitFormatParts(format, parts);

    std::string result = parts[0];
    for (int index = 0; index < int(arguments.size()) && (index + 1) < int(parts.size()); index++)
    {
        result += arguments[index];
        result += parts[index + 1];
    }
    return result;
}

std::string escapeCppStringLiteral(const std::string& rawText)
{
    std::string escaped;
    escaped.reserve(rawText.size() + 4);
    for (char ch : rawText)
    {
        switch (ch)
        {
        case '\\': escaped += "\\\\"; break;
        case '"':  escaped += "\\\""; break;
        case '\n': escaped += "\\n";  break;
        case '\r': escaped += "\\r";  break;
        case '\t': escaped += "\\t";  break;
        default:   escaped.push_back(ch); break;
        }
    }
    return escaped;
}

static bool updateQuoteParity(const std::string& text, bool currentlyInString)
{
    bool escaped = false;
    for (char ch : text)
    {
        if (escaped) { escaped = false; continue; }
        if (ch == '\\') escaped = true;
        else if (ch == '"') currentlyInString = !currentlyInString;
    }
    return currentlyInString;
}

std::string buildBlockCodeForCpp(const std::string& format, const std::vector<std::string>& arguments)
{
    std::vector<std::string> parts;
    splitFormatParts(format, parts);

    std::string result = parts[0];
    bool inStringLiteral = updateQuoteParity(parts[0], false);
    for (int index = 0; index < int(arguments.size()) && (index + 1) < int(parts.size()); index++)
    {
        result += inStringLiteral ? escapeCppStringLiteral(arguments[index]) : arguments[index];
        result += parts[index + 1];
        inStringLiteral = updateQuoteParity(parts[index + 1], inStringLiteral);
    }
    return result;
}

bool areValueTypesCompatible(ValueType slotType, const std::string& slotTypeName,
    ValueType reporterType, const std::string& reporterTypeName)
{
    if (slotType == ValueType::Any || reporterType == ValueType::Any)
        return true;
    if (slotType == ValueType::Comparable)
        return reporterType == ValueType::Number || reporterType == ValueType::Bool || reporterType == ValueType::String;
    if (slotType != reporterType)
        return false;
    if ((slotType == ValueType::Struct || slotType == ValueType::Resource || slotType == ValueType::List) &&
        !slotTypeName.empty() && !reporterTypeName.empty())
    {
        return slotTypeName == reporterTypeName;
    }
    return true;
}

const std::string& getTemplateDisplayFormat(const BlockTemplate& blockTemplate, EditorMode mode)
{
    if (mode == EditorMode::Easy && !blockTemplate.easyFormat.empty())
        return blockTemplate.easyFormat;
    return blockTemplate.codeFormat;
}

static void pushUniqueString(std::vector<std::string>& list, const std::string& value)
{
    if (!value.empty() && std::find(list.begin(), list.end(), value) == list.end())
        list.push_back(value);
}

static filesystem::path preparePacksDir()
{
    if (isDiskWritesDeferred())
        return {};

    std::error_code errorCode;
    filesystem::path packsDir = findAppRootDir() / "packs";

#ifndef __EMSCRIPTEN__
    bool hasAnyJson = false;
    if (filesystem::is_directory(packsDir, errorCode))
    {
        for (const auto& entry : filesystem::directory_iterator(packsDir, errorCode))
        {
            if (entry.is_regular_file(errorCode) && entry.path().extension() == ".json")
            {
                hasAnyJson = true;
                break;
            }
        }
    }

    if (!hasAnyJson)
    {
        filesystem::create_directories(packsDir, errorCode);
        if (!errorCode)
        {
            for (const DefaultPackBlob& blob : getDefaultPackBlobs())
            {
                std::ofstream output(packsDir / blob.filename, std::ios::binary);
                if (output)
                    output.write(reinterpret_cast<const char*>(blob.bytes), std::streamsize(blob.size));
            }
        }
    }
#endif

    return packsDir;
}

#pragma endregion

#pragma region JSON Parsing

static SDL_Color parsePackColor(const json& object, const char* key, SDL_Color fallback)
{
    if (!object.contains(key))
        return fallback;

    const json& value = object[key];
    if (value.is_string())
    {
        SDL_Color parsed{};
        return parseHexColorBytes(value.get<std::string>(), parsed) ? parsed : fallback;
    }

    if (!value.is_array())
        return fallback;

    auto clampChannel = [&](std::size_t index, Uint8 defaultValue) -> Uint8 {
        if (index >= value.size() || !value[index].is_number())
            return defaultValue;
        return Uint8(std::clamp(value[index].get<int>(), 0, 255));
    };
    return { clampChannel(0, fallback.r), clampChannel(1, fallback.g), clampChannel(2, fallback.b), clampChannel(3, 255) };
}

static std::vector<std::string> parseStringArray(const json& object, const char* key)
{
    std::vector<std::string> result;
    if (!object.contains(key) || !object[key].is_array())
        return result;
    for (const json& element : object[key])
    {
        if (element.is_string())
            result.push_back(element.get<std::string>());
    }
    return result;
}

static FieldKind parseFieldKind(const std::string& text)
{
    if (text == "number")   return FieldKind::Number;
    if (text == "variable") return FieldKind::Variable;
    if (text == "dropdown") return FieldKind::Dropdown;
    if (text == "code")     return FieldKind::Code;
    return FieldKind::Text;
}

static ValueType parseValueType(const std::string& text, ValueType fallback = ValueType::Any)
{
    if (text == "number")     return ValueType::Number;
    if (text == "bool")       return ValueType::Bool;
    if (text == "string")     return ValueType::String;
    if (text == "color")      return ValueType::Color;
    if (text == "vec2")       return ValueType::Vector2;
    if (text == "vec3")       return ValueType::Vector3;
    if (text == "rect")       return ValueType::Rect;
    if (text == "struct")     return ValueType::Struct;
    if (text == "resource")   return ValueType::Resource;
    if (text == "list")       return ValueType::List;
    if (text == "comparable") return ValueType::Comparable;
    if (text == "any")        return ValueType::Any;
    return fallback;
}

static NumericKind parseNumericKind(const std::string& text, NumericKind fallback = NumericKind::None)
{
    if (text == "int")    return NumericKind::Int;
    if (text == "float")  return NumericKind::Float;
    if (text == "double") return NumericKind::Double;
    return fallback;
}

static std::vector<DropdownOption> parseOptionsArray(const json& arrayJson)
{
    std::vector<DropdownOption> options;
    if (!arrayJson.is_array())
        return options;

    for (const json& entry : arrayJson)
    {
        DropdownOption option;
        if (entry.is_string())
        {
            option.label = entry.get<std::string>();
            option.value = option.label;
        }
        else if (entry.is_object())
        {
            option.value = entry.value("value", "");
            option.label = entry.value("label", option.value);
            if (entry.contains("swatch"))
            {
                option.swatch    = parsePackColor(entry, "swatch", { 255, 255, 255, 255 });
                option.hasSwatch = true;
            }
        }
        if (!option.value.empty())
            options.push_back(std::move(option));
    }
    return options;
}

using PresetMap = std::unordered_map<std::string, std::vector<DropdownOption>>;

static PresetMap parsePresetsMap(const json& document)
{
    PresetMap presets;
    if (!document.contains("presets") || !document["presets"].is_object())
        return presets;
    for (auto iterator = document["presets"].begin(); iterator != document["presets"].end(); ++iterator)
        presets[iterator.key()] = parseOptionsArray(iterator.value());
    return presets;
}

static std::vector<SdkSpec> parseRequiredSdks(const json& document)
{
    std::vector<SdkSpec> sdks;
    if (!document.contains("requiredSdks") || !document["requiredSdks"].is_array())
        return sdks;

    for (const json& item : document["requiredSdks"])
    {
        if (!item.is_object())
            continue;
        SdkSpec sdk;
        sdk.id            = item.value("id", "");
        sdk.displayName   = item.value("displayName", sdk.id);
        sdk.verifyHeader  = item.value("verifyHeader", "");
        sdk.verifyLib     = item.value("verifyLib", "");
        sdk.githubRepo    = item.value("githubRepo", "");
        sdk.urlPattern    = item.value("urlPattern", "");
        sdk.assetContains = item.value("assetContains", "");
        sdk.assetExt      = item.value("assetExt", ".zip");
        sdk.fallbackUrl   = item.value("fallbackUrl", "");
        if (!sdk.id.empty() && !sdk.verifyHeader.empty())
            sdks.push_back(std::move(sdk));
    }
    return sdks;
}

static std::vector<HelperFileSpec> parseHelperFiles(const json& document)
{
    std::vector<HelperFileSpec> helpers;
    if (!document.contains("helperFiles") || !document["helperFiles"].is_array())
        return helpers;

    for (const json& item : document["helperFiles"])
    {
        HelperFileSpec helper;
        if (item.is_string())
        {
            helper.filename = item.get<std::string>();
            if (resolveRuntimeHelperContent(helper.filename, helper.content))
                helpers.push_back(std::move(helper));
            continue;
        }
        if (!item.is_object())
            continue;

        helper.filename = item.value("filename", "");
        if (helper.filename.empty())
            continue;

        if (item.contains("content") && item["content"].is_string())
        {
            helper.content = item["content"].get<std::string>();
        }
        else if (item.contains("lines") && item["lines"].is_array())
        {
            for (const json& line : item["lines"])
            {
                if (line.is_string())
                {
                    helper.content += line.get<std::string>();
                    helper.content.push_back('\n');
                }
            }
        }
        else if (!resolveRuntimeHelperContent(helper.filename, helper.content))
        {
            continue;
        }

        helpers.push_back(std::move(helper));
    }
    return helpers;
}

static bool parsePackFromJsonText(const std::string& jsonText, const std::string& sourceLabel,
    BlockPack& outPack, std::vector<BlockTemplate>& outTemplates, std::string& outError)
{
    try
    {
        json document = json::parse(jsonText);
        if (!document.is_object())
        {
            outError = sourceLabel + ": root JSON must be an object";
            return false;
        }

        outPack                  = BlockPack{};
        outPack.id               = document.value("packId", "");
        outPack.name             = document.value("name", outPack.id);
        outPack.version          = document.value("version", "1.0");
        outPack.description      = document.value("description", "");
        outPack.order            = document.value("order", 100);
        outPack.windowedApp      = document.value("windowedApp", false);
        outPack.requiredSdks     = parseRequiredSdks(document);
        outPack.helperFiles      = parseHelperFiles(document);
        outPack.includes         = parseStringArray(document, "includes");
        outPack.linkFlagsWindows = parseStringArray(document, "linkFlagsWindows");
        outPack.linkFlagsWeb     = parseStringArray(document, "linkFlagsWeb");

        if (outPack.id.empty())
        {
            outError = sourceLabel + ": missing 'packId'";
            return false;
        }

        PresetMap presets = parsePresetsMap(document);

        if (document.contains("blocks") && document["blocks"].is_array())
        {
            for (const json& item : document["blocks"])
            {
                if (!item.is_object())
                    continue;

                BlockTemplate blockTemplate;
                blockTemplate.id                = item.value("id", "");
                blockTemplate.packId            = item.value("packId", outPack.id);
                blockTemplate.category          = item.value("category", "General");
                blockTemplate.codeFormat        = item.value("codeFormat", "");
                blockTemplate.easyFormat        = item.value("easyFormat", "");
                blockTemplate.cppFormat         = item.value("cppFormat", "");
                blockTemplate.cppHeaderLines    = parseStringArray(item, "cppHeaderLines");
                blockTemplate.cppFooterLines    = parseStringArray(item, "cppFooterLines");
                blockTemplate.defaultArguments  = parseStringArray(item, "defaultArguments");
                blockTemplate.info              = item.value("info", "");
                blockTemplate.docUrl            = item.value("docUrl", "");
                blockTemplate.color             = parsePackColor(item, "color", { 0x00, 0x20, 0x60, 0xFF });
                blockTemplate.order             = item.value("order", 100);
                blockTemplate.returnType        = parseValueType(item.value("returnType", "any"));
                blockTemplate.returnNumericKind = parseNumericKind(item.value("returnNumericKind", ""));
                blockTemplate.returnTypeName    = item.value("returnTypeName", "");
                blockTemplate.needsParentheses  = item.value("needsParentheses", false);
                blockTemplate.mutatorKind       = item.value("mutatorKind", std::string("none"));
                blockTemplate.easyHidden        = item.value("easyHidden", false);
                blockTemplate.paletteHidden     = item.value("paletteHidden", false);

                if (item.contains("fields") && item["fields"].is_array())
                {
                    for (const json& fieldJson : item["fields"])
                    {
                        if (!fieldJson.is_object())
                            continue;

                        FieldSpec fieldSpec;
                        fieldSpec.kind         = parseFieldKind(fieldJson.value("kind", "text"));
                        fieldSpec.label        = fieldJson.value("label", "Value");
                        fieldSpec.preset       = fieldJson.value("preset", "");
                        fieldSpec.declaresVar  = fieldJson.value("declaresVar", false);
                        fieldSpec.declaresFunc = fieldJson.value("declaresFunc", false);
                        fieldSpec.declaresType = fieldJson.value("declaresType", false);

                        std::string defaultSuggest = "vars";
                        if (fieldSpec.declaresVar || fieldSpec.declaresFunc || fieldSpec.declaresType)
                            defaultSuggest = "none";
                        else if (fieldSpec.preset == "raylib.colors")
                            defaultSuggest = "colors";
                        else if (fieldSpec.kind == FieldKind::Text)
                            defaultSuggest = "none";
                        fieldSpec.suggest = fieldJson.value("suggest", defaultSuggest);

                        ValueType inferredType = ValueType::Any;
                        if (fieldSpec.kind == FieldKind::Number)      inferredType = ValueType::Number;
                        else if (fieldSpec.kind == FieldKind::Text)   inferredType = ValueType::String;
                        else if (fieldSpec.preset == "raylib.colors") inferredType = ValueType::Color;
                        else if (fieldSpec.suggest == "lists")        inferredType = ValueType::List;
                        else if (fieldSpec.suggest == "structs")      inferredType = ValueType::Struct;

                        fieldSpec.valueType   = parseValueType(fieldJson.value("valueType", ""), inferredType);
                        fieldSpec.numericKind = parseNumericKind(fieldJson.value("numericKind", ""));
                        fieldSpec.typeName    = fieldJson.value("typeName", "");

                        bool defaultAcceptsReporter = !(fieldSpec.declaresVar || fieldSpec.declaresFunc || fieldSpec.declaresType) &&
                                                      (fieldSpec.kind != FieldKind::Dropdown || fieldSpec.preset == "raylib.colors");
                        fieldSpec.acceptsReporter = fieldJson.value("acceptsReporter", defaultAcceptsReporter);

                        if (fieldJson.contains("options"))
                            fieldSpec.options = parseOptionsArray(fieldJson["options"]);
                        else if (!fieldSpec.preset.empty())
                        {
                            if (auto presetIt = presets.find(fieldSpec.preset); presetIt != presets.end())
                                fieldSpec.options = presetIt->second;
                        }
                        blockTemplate.fields.push_back(std::move(fieldSpec));
                    }
                }

                while (blockTemplate.fields.size() < blockTemplate.defaultArguments.size())
                {
                    FieldSpec fallback;
                    fallback.kind      = FieldKind::Text;
                    fallback.label     = "Value";
                    fallback.suggest   = "none";
                    fallback.valueType = ValueType::String;
                    blockTemplate.fields.push_back(std::move(fallback));
                }

                blockTemplate.isEntry          = item.value("isEntry", false);
                blockTemplate.isTopLevel       = item.value("isTopLevel", false);
                blockTemplate.isFunction       = item.value("isFunction", false);
                blockTemplate.topLevelPriority = item.value("topLevelPriority", 20);
                blockTemplate.emitsCode        = item.value("emitsCode", true);
                blockTemplate.blockOpen        = item.value("blockOpen", std::string(" {"));
                blockTemplate.blockClose       = item.value("blockClose", std::string("}"));

                std::string kindText = item.value("kind", "statement");
                if (kindText == "hat")            blockTemplate.kind = BlockKind::Hat;
                else if (kindText == "container") blockTemplate.kind = BlockKind::Container;
                else if (kindText == "cap")       blockTemplate.kind = BlockKind::Cap;
                else if (kindText == "reporter")  blockTemplate.kind = BlockKind::Reporter;
                else                              blockTemplate.kind = BlockKind::Statement;

                if (blockTemplate.id.empty() || blockTemplate.codeFormat.empty())
                    continue;

                blockTemplate.previewLabel = buildBlockCode(blockTemplate.codeFormat, blockTemplate.defaultArguments);
                outTemplates.push_back(std::move(blockTemplate));
            }
        }
        return true;
    }
    catch (const json::exception& error)
    {
        outError = sourceLabel + ": " + error.what();
        return false;
    }
}

#pragma endregion

#pragma region Public API

std::string loadBlockPacks(std::vector<BlockPack>& outPacks, std::vector<BlockTemplate>& outTemplates)
{
    outPacks.clear();
    outTemplates.clear();

    std::string warning;
    std::unordered_set<std::string> seenPackIds;
    std::unordered_set<std::string> seenTemplateIds;
    filesystem::path packsDir = preparePacksDir();
    std::error_code errorCode;

    auto registerParsedPack = [&](BlockPack pack, std::vector<BlockTemplate> parsedTemplates, const std::string& sourceLabel) {
        if (!seenPackIds.insert(pack.id).second)
        {
            std::string message = "Duplicate packId '" + pack.id + "' in " + sourceLabel;
            SDL_Log("%s", message.c_str());
            if (warning.empty())
                warning = message;
            return;
        }

        outPacks.push_back(std::move(pack));
        for (BlockTemplate& blockTemplate : parsedTemplates)
        {
            if (!seenTemplateIds.insert(blockTemplate.id).second)
            {
                std::string message = "Duplicate template id '" + blockTemplate.id + "' in " + sourceLabel;
                SDL_Log("%s", message.c_str());
                if (warning.empty())
                    warning = message;
                continue;
            }
            outTemplates.push_back(std::move(blockTemplate));
        }
    };

    if (filesystem::is_directory(packsDir, errorCode))
    {
        std::vector<filesystem::path> jsonFiles;
        for (const auto& entry : filesystem::directory_iterator(packsDir, errorCode))
        {
            if (entry.is_regular_file(errorCode) && entry.path().extension() == ".json")
                jsonFiles.push_back(entry.path());
        }
        std::sort(jsonFiles.begin(), jsonFiles.end());

        for (const filesystem::path& filePath : jsonFiles)
        {
            std::ifstream input(filePath, std::ios::binary);
            if (!input)
                continue;
            std::ostringstream buffer;
            buffer << input.rdbuf();

            BlockPack pack;
            std::vector<BlockTemplate> parsedTemplates;
            std::string parseError;
            std::string label = toUtf8(filePath.filename());

            if (parsePackFromJsonText(buffer.str(), label, pack, parsedTemplates, parseError))
            {
                registerParsedPack(std::move(pack), std::move(parsedTemplates), label);
            }
            else
            {
                SDL_Log("Failed to load block pack %s", parseError.c_str());
                if (warning.empty())
                    warning = "Pack JSON error: " + parseError;
            }
        }
    }

    if (outPacks.empty())
    {
        for (const DefaultPackBlob& blob : getDefaultPackBlobs())
        {
            std::string jsonText(reinterpret_cast<const char*>(blob.bytes), blob.size);
            BlockPack pack;
            std::vector<BlockTemplate> parsedTemplates;
            std::string parseError;
            std::string label = std::string("embedded:") + blob.filename;
            if (parsePackFromJsonText(jsonText, label, pack, parsedTemplates, parseError))
                registerParsedPack(std::move(pack), std::move(parsedTemplates), label);
            else
                SDL_Log("Embedded pack failed (%s): %s", label.c_str(), parseError.c_str());
        }
    }

    if (!findTemplateById(outTemplates, "builtin.var_get"))
    {
        BlockTemplate varGet;
        varGet.id               = "builtin.var_get";
        varGet.packId           = "cpp";
        varGet.category         = "Variables";
        varGet.codeFormat       = "{}";
        varGet.defaultArguments = { "x" };
        FieldSpec field;
        field.kind            = FieldKind::Variable;
        field.label           = "Variable";
        field.suggest         = "vars";
        field.acceptsReporter = false;
        varGet.fields.push_back(std::move(field));
        varGet.info         = "Reads the value of a variable (drag into any compatible socket!)";
        varGet.color        = { 0xBF, 0x3F, 0x90, 0xFF };
        varGet.kind         = BlockKind::Reporter;
        varGet.returnType   = ValueType::Number;
        varGet.order        = 999;
        varGet.previewLabel = "x";
        outTemplates.push_back(std::move(varGet));
    }

    std::sort(outPacks.begin(), outPacks.end(), [](const BlockPack& left, const BlockPack& right) {
        if (left.order != right.order) return left.order < right.order;
        return left.id < right.id;
    });

    std::sort(outTemplates.begin(), outTemplates.end(), [&](const BlockTemplate& left, const BlockTemplate& right) {
        const BlockPack* packLeft  = findPackById(outPacks, left.packId);
        const BlockPack* packRight = findPackById(outPacks, right.packId);
        int orderLeft  = packLeft ? packLeft->order : 100;
        int orderRight = packRight ? packRight->order : 100;
        if (orderLeft != orderRight)   return orderLeft < orderRight;
        if (left.order != right.order) return left.order < right.order;
        return left.id < right.id;
    });

    return warning;
}

const BlockPack* findPackById(const std::vector<BlockPack>& packs, const std::string& packId)
{
    for (const BlockPack& pack : packs)
    {
        if (pack.id == packId)
            return &pack;
    }
    return nullptr;
}

const BlockTemplate* findTemplateById(const std::vector<BlockTemplate>& templates, const std::string& templateId)
{
    for (const BlockTemplate& blockTemplate : templates)
    {
        if (blockTemplate.id == templateId)
            return &blockTemplate;
    }
    return nullptr;
}

PackBuildRequirements gatherPackBuildRequirements(const std::vector<BlockPack>& packs,
    const std::vector<std::string>& usedPackIds)
{
    PackBuildRequirements requirements;
    for (const BlockPack& pack : packs)
    {
        if (std::find(usedPackIds.begin(), usedPackIds.end(), pack.id) == usedPackIds.end())
            continue;

        requirements.windowedApp = requirements.windowedApp || pack.windowedApp;

        for (const SdkSpec& sdk : pack.requiredSdks)
        {
            bool alreadyAdded = std::any_of(requirements.requiredSdks.begin(), requirements.requiredSdks.end(),
                [&](const SdkSpec& existing) { return existing.id == sdk.id; });
            if (!alreadyAdded)
                requirements.requiredSdks.push_back(sdk);
        }

        for (const HelperFileSpec& helper : pack.helperFiles)
        {
            bool alreadyAdded = std::any_of(requirements.helperFiles.begin(), requirements.helperFiles.end(),
                [&](const HelperFileSpec& existing) { return existing.filename == helper.filename; });
            if (!alreadyAdded)
                requirements.helperFiles.push_back(helper);
        }

        for (const std::string& includeHeader : pack.includes)
            pushUniqueString(requirements.includes, includeHeader);
        for (const std::string& flag : pack.linkFlagsWindows)
            pushUniqueString(requirements.linkFlagsWindows, flag);
        for (const std::string& flag : pack.linkFlagsWeb)
            pushUniqueString(requirements.linkFlagsWeb, flag);
    }
    return requirements;
}

static std::string normalizeLineEndings(const std::string& text)
{
    std::string normalized;
    normalized.reserve(text.size());
    for (char ch : text)
    {
        if (ch != '\r')
            normalized.push_back(ch);
    }
    while (!normalized.empty() && (normalized.back() == '\n' || normalized.back() == ' ' || normalized.back() == '\t'))
        normalized.pop_back();
    return normalized;
}

std::vector<OutdatedPackInfo> detectOutdatedDefaultPacks()
{
    std::vector<OutdatedPackInfo> outdated;
#ifndef __EMSCRIPTEN__
    filesystem::path packsDir = preparePacksDir();
    std::error_code errorCode;
    if (!filesystem::is_directory(packsDir, errorCode))
        return outdated;

    for (const DefaultPackBlob& blob : getDefaultPackBlobs())
    {
        filesystem::path filePath = packsDir / blob.filename;
        if (!filesystem::is_regular_file(filePath, errorCode))
            continue;

        std::ifstream input(filePath, std::ios::binary);
        if (!input)
            continue;
        std::ostringstream buffer;
        buffer << input.rdbuf();

        std::string diskNormalized     = normalizeLineEndings(buffer.str());
        std::string embeddedNormalized = normalizeLineEndings(std::string(reinterpret_cast<const char*>(blob.bytes), blob.size));
        if (diskNormalized != embeddedNormalized)
            outdated.push_back({ blob.filename, toUtf8(filePath) });
    }
#endif
    return outdated;
}

bool overwriteOutdatedDefaultPacks(const std::vector<OutdatedPackInfo>& outdatedPacks)
{
    bool allSucceeded = true;
    for (const OutdatedPackInfo& info : outdatedPacks)
    {
        for (const DefaultPackBlob& blob : getDefaultPackBlobs())
        {
            if (info.filename != blob.filename)
                continue;
            std::string content(reinterpret_cast<const char*>(blob.bytes), blob.size);
            if (!writeTextFileAtomic(fromUtf8(info.fullPath.c_str()), content))
                allSucceeded = false;
            break;
        }
    }
    return allSucceeded;
}

#pragma endregion