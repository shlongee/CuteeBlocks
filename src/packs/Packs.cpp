#include "Packs.h"
#include "CuteeUtils.h"
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <unordered_map>
#include <sstream>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

// Built-in embedded default JSON packs (compiled straight into CuteeBlocks so standalone .exe never breaks :D)
extern const unsigned char kDefaultCppPackJson[];
extern const std::size_t kDefaultCppPackJsonSize;

extern const unsigned char kDefaultRaylibPackJson[];
extern const std::size_t kDefaultRaylibPackJsonSize;

extern const unsigned char kDefaultEasyRaylibPackJson[];
extern const std::size_t kDefaultEasyRaylibPackJsonSize;

extern const unsigned char kDefaultVfxPackJson[];
extern const std::size_t   kDefaultVfxPackJsonSize;

extern const unsigned char kRuntimeWindowH[];
extern const std::size_t   kRuntimeWindowHSize;

extern const unsigned char kRuntimeVfxH[];
extern const std::size_t   kRuntimeVfxHSize;

static bool resolveRuntimeHelperContent(const std::string& filename, std::string& outContent)
{
	// In dev builds next to CMakeLists.txt, read live straight from runtime_headers/!
	filesystem::path livePath = findAppRootDir() / "runtime_headers" / fromUtf8(filename.c_str()).filename();
	std::error_code ec;
	if (filesystem::is_regular_file(livePath, ec))
	{
		std::ifstream in(livePath, std::ios::binary);
		if (in)
		{
			std::ostringstream ss;
			ss << in.rdbuf();
			outContent = ss.str();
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

#pragma region Text & Path Helpers

void splitFormatParts(const std::string& format, std::vector<std::string>& outStaticParts)
{
	outStaticParts.clear();
	size_t pos = 0;
	while (true)
	{
		size_t found = format.find("{}", pos);
		if (found == std::string::npos)
		{
			outStaticParts.push_back(format.substr(pos));
			break;
		}
		outStaticParts.push_back(format.substr(pos, found - pos));
		pos = found + 2;
	}
}

std::string buildBlockCode(const std::string& format, const std::vector<std::string>& arguments)
{
	std::vector<std::string> parts;
	splitFormatParts(format, parts);

	std::string result = parts[0];
	for (int i = 0; i < int(arguments.size()) && (i + 1) < int(parts.size()); i++)
	{
		result += arguments[i];
		result += parts[i + 1];
	}
	return result;
}

std::string escapeCppStringLiteral(const std::string& raw)
{
	std::string out;
	out.reserve(raw.size() + 4);
	for (char ch : raw)
	{
		switch (ch)
		{
		case '\\': out += "\\\\"; break;
		case '"':  out += "\\\""; break;
		case '\n': out += "\\n";  break;
		case '\r': out += "\\r";  break;
		case '\t': out += "\\t";  break;
		default:   out.push_back(ch); break;
		}
	}
	return out;
}

static bool countUnescapedQuotesParity(const std::string& text, bool currentlyInString)
{
	bool escaped = false;
	for (char ch : text)
	{
		if (escaped)
		{
			escaped = false;
			continue;
		}
		if (ch == '\\')
			escaped = true;
		else if (ch == '"')
			currentlyInString = !currentlyInString;
	}
	return currentlyInString;
}

std::string buildBlockCodeForCpp(const std::string& format, const std::vector<std::string>& arguments)
{
	std::vector<std::string> parts;
	splitFormatParts(format, parts);

	std::string result = parts[0];
	bool inStringLiteral = countUnescapedQuotesParity(parts[0], false);

	for (int i = 0; i < int(arguments.size()) && (i + 1) < int(parts.size()); i++)
	{
		result += inStringLiteral ? escapeCppStringLiteral(arguments[i]) : arguments[i];
		result += parts[i + 1];
		inStringLiteral = countUnescapedQuotesParity(parts[i + 1], inStringLiteral);
	}
	return result;
}

bool areValueTypesCompatible(ValueType slotType, const std::string& slotTypeName,
	ValueType reporterType, const std::string& reporterTypeName)
{
	if (slotType == ValueType::Any || reporterType == ValueType::Any)
		return true;

	if (slotType == ValueType::Comparable)
	{
		return reporterType == ValueType::Number ||
			reporterType == ValueType::Bool ||
			reporterType == ValueType::String;
	}

	if (slotType != reporterType)
		return false;

	if ((slotType == ValueType::Struct || slotType == ValueType::Resource || slotType == ValueType::List) &&
		!slotTypeName.empty() && !reporterTypeName.empty())
	{
		return slotTypeName == reporterTypeName;
	}
	return true;
}

const std::string& getTemplateDisplayFormat(const BlockTemplate& tmplt, EditorMode mode)
{
	if (mode == EditorMode::Easy && !tmplt.easyFormat.empty())
		return tmplt.easyFormat;
	return tmplt.codeFormat;
}

static void pushUnique(std::vector<std::string>& list, const std::string& value)
{
	if (!value.empty() && std::find(list.begin(), list.end(), value) == list.end())
		list.push_back(value);
}

// Find where packs/ lives:
// In dev builds (CMakeLists.txt + packs/ in parent folders), load straight from repo packs/
// Otherwise use exeDir/packs/ (creating it from embedded default if missing)
static filesystem::path preparePacksDir()
{
	std::error_code errorCode;
	filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
	if (exeDir.empty())
		exeDir = filesystem::current_path(errorCode);

	// Check if running inside Visual Studio's out/build/... foldere next to the repo
	filesystem::path probe = exeDir;
	for (int step = 0; step < 6 && !probe.empty(); step++)
	{
		if (filesystem::exists(probe / "CMakeLists.txt", errorCode) &&
			filesystem::is_directory(probe / "packs", errorCode))
		{
			return probe / "packs";
		}
		filesystem::path parent = probe.parent_path();
		if (parent == probe)
			break;
		probe = parent;
	}

	filesystem::path localPacks = exeDir / "packs";

#ifndef __EMSCRIPTEN__
	// Check if local packs/ already has at least one .json file
	bool hasAnyJson = false;
	if (filesystem::is_directory(localPacks, errorCode))
	{
		for (const auto& entry : filesystem::directory_iterator(localPacks, errorCode))
		{
			if (entry.is_regular_file(errorCode) && entry.path().extension() == ".json")
			{
				hasAnyJson = true;
				break;
			}
		}
	}

	// Standalone .exe with no packs/ yet? -> Auto-create it from built-in JSON packs!
	if (!hasAnyJson)
	{
		filesystem::create_directories(localPacks, errorCode);
		if (!errorCode)
		{
			auto writeDefault = [&](const char* filename, const unsigned char* bytes, std::size_t size) {
				std::ofstream out(localPacks / filename, std::ios::binary);
				if (out)
					out.write(reinterpret_cast<const char*>(bytes), std::streamsize(size));
				};
			writeDefault("cpp_core.pack.json", kDefaultCppPackJson, kDefaultCppPackJsonSize);
			writeDefault("raylib.pack.json", kDefaultRaylibPackJson, kDefaultRaylibPackJsonSize);
			writeDefault("easy_raylib.pack.json", kDefaultEasyRaylibPackJson, kDefaultEasyRaylibPackJsonSize);
			writeDefault("vfx.pack.json", kDefaultVfxPackJson, kDefaultVfxPackJsonSize);
		}
	}
#endif

	return localPacks;
}

#pragma endregion

#pragma region JSON Parsing

static SDL_Color parseColor(const json& obj, const char* key, SDL_Color fallback)
{
	if (!obj.contains(key))
		return fallback;

	const json& val = obj[key];
	if (val.is_string())
	{
		std::string hex = val.get<std::string>();
		if (!hex.empty() && hex[0] == '#')
			hex.erase(0, 1);
		else if (hex.size() >= 2 && hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X'))
			hex.erase(0, 2);

		auto hexNibble = [](char ch) -> int {
			if (ch >= '0' && ch <= '9') return ch - '0';
			if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
			if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
			return -1;
			};

		if (hex.size() == 3)
		{
			int r = hexNibble(hex[0]), g = hexNibble(hex[1]), b = hexNibble(hex[2]);
			if (r >= 0 && g >= 0 && b >= 0)
				return { Uint8(r * 17), Uint8(g * 17), Uint8(b * 17), 255 };
		}
		else if (hex.size() == 6 || hex.size() == 8)
		{
			auto byteAt = [&](size_t idx) -> int {
				int hi = hexNibble(hex[idx]), lo = hexNibble(hex[idx + 1]);
				return (hi >= 0 && lo >= 0) ? (hi * 16 + lo) : -1;
				};
			int r = byteAt(0), g = byteAt(2), b = byteAt(4);
			int a = (hex.size() == 8) ? byteAt(6) : 255;
			if (r >= 0 && g >= 0 && b >= 0 && a >= 0)
				return { Uint8(r), Uint8(g), Uint8(b), Uint8(a) };
		}
		return fallback;
	}

	if (!val.is_array())
		return fallback;

	auto clampChannel = [&](size_t idx, Uint8 def) -> Uint8 {
		if (idx >= val.size() || !val[idx].is_number())
			return def;
		return Uint8(std::clamp(val[idx].get<int>(), 0, 255));
		};
	return { clampChannel(0, fallback.r), clampChannel(1, fallback.g), clampChannel(2, fallback.b), clampChannel(3, 255) };
}

static std::vector<std::string> parseStringArray(const json& obj, const char* key)
{
	std::vector<std::string> result;
	if (!obj.contains(key) || !obj[key].is_array())
		return result;

	for (const json& element : obj[key])
	{
		if (element.is_string())
			result.push_back(element.get<std::string>());
	}
	return result;
}

static FieldKind parseFieldKind(const std::string& kindStr)
{
	if (kindStr == "number")   return FieldKind::Number;
	if (kindStr == "variable") return FieldKind::Variable;
	if (kindStr == "dropdown") return FieldKind::Dropdown;
	if (kindStr == "code")     return FieldKind::Code;
	return FieldKind::Text;
}

static ValueType parseValueType(const std::string& str, ValueType fallback = ValueType::Any)
{
	if (str == "number")     return ValueType::Number;
	if (str == "bool")       return ValueType::Bool;
	if (str == "string")     return ValueType::String;
	if (str == "color")      return ValueType::Color;
	if (str == "vec2")       return ValueType::Vector2;
	if (str == "vec3")       return ValueType::Vector3;
	if (str == "rect")       return ValueType::Rect;
	if (str == "struct")     return ValueType::Struct;
	if (str == "resource")   return ValueType::Resource;
	if (str == "list")       return ValueType::List;
	if (str == "comparable") return ValueType::Comparable;
	if (str == "any")        return ValueType::Any;
	return fallback;
}

static NumericKind parseNumericKind(const std::string& str, NumericKind fallback = NumericKind::None)
{
	if (str == "int")    return NumericKind::Int;
	if (str == "float")  return NumericKind::Float;
	if (str == "double") return NumericKind::Double;
	return fallback;
}

static std::vector<DropdownOption> parseOptionsArray(const json& arr)
{
	std::vector<DropdownOption> opts;
	if (!arr.is_array())
		return opts;

	for (const json& entry : arr)
	{
		DropdownOption opt;
		if (entry.is_string())
		{
			opt.label = entry.get<std::string>();
			opt.value = opt.label;
		}
		else if (entry.is_object())
		{
			opt.value = entry.value("value", "");
			opt.label = entry.value("label", opt.value);
			if (entry.contains("swatch"))
			{
				opt.swatch = parseColor(entry, "swatch", { 255, 255, 255, 255 });
				opt.hasSwatch = true;
			}
		}
		if (!opt.value.empty())
			opts.push_back(std::move(opt));
	}
	return opts;
}

using PresetMap = std::unordered_map<std::string, std::vector<DropdownOption>>;

static PresetMap parsePresetsMap(const json& doc)
{
	PresetMap presets;
	if (!doc.contains("presets") || !doc["presets"].is_object())
		return presets;

	for (auto it = doc["presets"].begin(); it != doc["presets"].end(); ++it)
		presets[it.key()] = parseOptionsArray(it.value());
	return presets;
}

static std::vector<SdkSpec> parseRequiredSdks(const json& doc)
{
	std::vector<SdkSpec> sdks;
	if (!doc.contains("requiredSdks") || !doc["requiredSdks"].is_array())
		return sdks;

	for (const json& item : doc["requiredSdks"])
	{
		if (!item.is_object())
			continue;

		SdkSpec sdk;
		sdk.id = item.value("id", "");
		sdk.displayName = item.value("displayName", sdk.id);
		sdk.verifyHeader = item.value("verifyHeader", "");
		sdk.verifyLib = item.value("verifyLib", "");
		sdk.githubRepo = item.value("githubRepo", "");
		sdk.urlPattern = item.value("urlPattern", "");
		sdk.assetContains = item.value("assetContains", "");
		sdk.assetExt = item.value("assetExt", ".zip");
		sdk.fallbackUrl = item.value("fallbackUrl", "");

		if (!sdk.id.empty() && !sdk.verifyHeader.empty())
			sdks.push_back(std::move(sdk));
	}
	return sdks;
}

static std::vector<HelperFileSpec> parseHelperFiles(const json& doc)
{
    std::vector<HelperFileSpec> helpers;
    if (!doc.contains("helperFiles") || !doc["helperFiles"].is_array())
        return helpers;

    for (const json& item : doc["helperFiles"])
    {
        HelperFileSpec hf;
        if (item.is_string())
        {
            hf.filename = item.get<std::string>();
            if (resolveRuntimeHelperContent(hf.filename, hf.content))
                helpers.push_back(std::move(hf));
            continue;
        }
        if (!item.is_object())
            continue;

        hf.filename = item.value("filename", "");
        if (hf.filename.empty())
            continue;

        if (item.contains("content") && item["content"].is_string())
            hf.content = item["content"].get<std::string>();
        else if (item.contains("lines") && item["lines"].is_array())
        {
            for (const json& line : item["lines"])
                if (line.is_string()) { hf.content += line.get<std::string>(); hf.content.push_back('\n'); }
        }
        else if (!resolveRuntimeHelperContent(hf.filename, hf.content))
        {
            continue;
        }

        helpers.push_back(std::move(hf));
    }
    return helpers;
}

static bool parsePackFromJsonText(const std::string& jsonText, const std::string& sourceLabel,
	BlockPack& outPack, std::vector<BlockTemplate>& outTemplates,
	std::string& outError)
{
	try
	{
		json document = json::parse(jsonText);
		if (!document.is_object())
		{
			outError = sourceLabel + ": root JSON must be an object";
			return false;
		}

		outPack = BlockPack{};
		outPack.id = document.value("packId", "");
		outPack.name = document.value("name", outPack.id);
		outPack.version = document.value("version", "1.0");
		outPack.description = document.value("description", "");
		outPack.order = document.value("order", 100);
		outPack.windowedApp = document.value("windowedApp", false);
		outPack.requiredSdks = parseRequiredSdks(document);
		outPack.helperFiles = parseHelperFiles(document);
		outPack.includes = parseStringArray(document, "includes");
		outPack.linkFlagsWindows = parseStringArray(document, "linkFlagsWindows");
		outPack.linkFlagsWeb = parseStringArray(document, "linkFlagsWeb");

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

				BlockTemplate tmplt;
				tmplt.id = item.value("id", "");
				tmplt.packId = item.value("packId", outPack.id);
				tmplt.category = item.value("category", "General");
				tmplt.codeFormat = item.value("codeFormat", "");
				tmplt.easyFormat = item.value("easyFormat", "");
				tmplt.cppFormat = item.value("cppFormat", "");
				tmplt.cppHeaderLines = parseStringArray(item, "cppHeaderLines");
				tmplt.cppFooterLines = parseStringArray(item, "cppFooterLines");
				tmplt.defaultArguments = parseStringArray(item, "defaultArguments");
				tmplt.info = item.value("info", "");
				tmplt.docUrl = item.value("docUrl", "");
				tmplt.color = parseColor(item, "color", { 0x00, 0x20, 0x60, 0xFF });
				tmplt.order = item.value("order", 100);
				tmplt.returnType = parseValueType(item.value("returnType", "any"));
				tmplt.returnNumericKind = parseNumericKind(item.value("returnNumericKind", ""));
				tmplt.returnTypeName = item.value("returnTypeName", "");
				tmplt.needsParentheses = item.value("needsParentheses", false);
				tmplt.mutatorKind = item.value("mutatorKind", std::string("none"));
				tmplt.easyHidden = item.value("easyHidden", false);

				if (item.contains("fields") && item["fields"].is_array())
				{
					for (const json& f : item["fields"])
					{
						if (!f.is_object())
							continue;

						FieldSpec spec;
						spec.kind = parseFieldKind(f.value("kind", "text"));
						spec.label = f.value("label", "Value");
						spec.preset = f.value("preset", "");
						spec.declaresVar = f.value("declaresVar", false);
						spec.declaresFunc = f.value("declaresFunc", false);
						spec.declaresType = f.value("declaresType", false);

						std::string defaultSuggest = "vars";
						if (spec.declaresVar || spec.declaresFunc || spec.declaresType)
							defaultSuggest = "none";
						else if (spec.preset == "raylib.colors")
							defaultSuggest = "colors";
						else if (spec.kind == FieldKind::Text)
							defaultSuggest = "none";

						spec.suggest = f.value("suggest", defaultSuggest);

						ValueType inferredType = ValueType::Any;
						if (spec.kind == FieldKind::Number)           inferredType = ValueType::Number;
						else if (spec.kind == FieldKind::Text)        inferredType = ValueType::String;
						else if (spec.preset == "raylib.colors")      inferredType = ValueType::Color;
						else if (spec.suggest == "lists")             inferredType = ValueType::List;
						else if (spec.suggest == "structs")           inferredType = ValueType::Struct;

						spec.valueType = parseValueType(f.value("valueType", ""), inferredType);
						spec.numericKind = parseNumericKind(f.value("numericKind", ""));
						spec.typeName = f.value("typeName", "");

						bool defaultAcceptsRep = !(spec.declaresVar || spec.declaresFunc || spec.declaresType) &&
							(spec.kind != FieldKind::Dropdown || spec.preset == "raylib.colors");
						spec.acceptsReporter = f.value("acceptsReporter", defaultAcceptsRep);

						if (f.contains("options"))
							spec.options = parseOptionsArray(f["options"]);
						else if (!spec.preset.empty())
						{
							auto itPreset = presets.find(spec.preset);
							if (itPreset != presets.end())
								spec.options = itPreset->second;
						}
						tmplt.fields.push_back(std::move(spec));
					}
				}
				while (tmplt.fields.size() < tmplt.defaultArguments.size())
				{
					FieldSpec fallback;
					fallback.kind = FieldKind::Text;
					fallback.label = "Value";
					fallback.suggest = "none";
					fallback.valueType = ValueType::String;
					tmplt.fields.push_back(std::move(fallback));
				}

				tmplt.isEntry = item.value("isEntry", false);
				tmplt.isTopLevel = item.value("isTopLevel", false);
				tmplt.isFunction = item.value("isFunction", false);
				tmplt.topLevelPriority = item.value("topLevelPriority", 20);
				tmplt.emitsCode = item.value("emitsCode", true);
				tmplt.blockOpen = item.value("blockOpen", std::string(" {"));
				tmplt.blockClose = item.value("blockClose", std::string("}"));

				std::string kindStr = item.value("kind", "statement");
				if (kindStr == "hat")            tmplt.kind = BlockKind::Hat;
				else if (kindStr == "container") tmplt.kind = BlockKind::Container;
				else if (kindStr == "cap")       tmplt.kind = BlockKind::Cap;
				else if (kindStr == "reporter")  tmplt.kind = BlockKind::Reporter;
				else                             tmplt.kind = BlockKind::Statement;

				if (tmplt.id.empty() || tmplt.codeFormat.empty())
					continue;

				tmplt.previewLabel = buildBlockCode(tmplt.codeFormat, tmplt.defaultArguments);
				outTemplates.push_back(std::move(tmplt));
			}
		}

		return true;
	}
	catch (const json::exception& exception)
	{
		outError = sourceLabel + ": " + exception.what();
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
	filesystem::path packsDir = preparePacksDir();
	std::error_code errorCode;

	if (filesystem::is_directory(packsDir, errorCode))
	{
		// Collect and sort filenames so loading order is clean and deterministic :3
		std::vector<filesystem::path> jsonFiles;
		for (const auto& entry : filesystem::directory_iterator(packsDir, errorCode))
		{
			if (entry.is_regular_file(errorCode) && entry.path().extension() == ".json")
				jsonFiles.push_back(entry.path());
		}
		std::sort(jsonFiles.begin(), jsonFiles.end());

		for (const filesystem::path& filePath : jsonFiles)
		{
			std::ifstream in(filePath, std::ios::binary);
			if (!in)
				continue;

			std::ostringstream buffer;
			buffer << in.rdbuf();

			BlockPack pack;
			std::vector<BlockTemplate> parsedTemplates;
			std::string parseError;

			if (parsePackFromJsonText(buffer.str(), toUtf8(filePath.filename()), pack, parsedTemplates, parseError))
			{
				outPacks.push_back(std::move(pack));
				outTemplates.insert(outTemplates.end(),
					std::make_move_iterator(parsedTemplates.begin()),
					std::make_move_iterator(parsedTemplates.end()));
			}
			else
			{
				SDL_Log("Failed to load block pack %s", parseError.c_str());
				if (warning.empty())
					warning = "Pack JSON error: " + parseError;
			}
		}
	}

	// Fallback to buil-in embedded JSON if nothing loaded from disk (or on Web before VFS setup)
	if (outPacks.empty())
	{
		auto loadEmbedded = [&](const char* label, const unsigned char* bytes, std::size_t size) {
			std::string jsonText(reinterpret_cast<const char*>(bytes), size);
			BlockPack pack;
			std::vector<BlockTemplate> parsedTemplates;
			std::string error;
			if (parsePackFromJsonText(jsonText, label, pack, parsedTemplates, error))
			{
				outPacks.push_back(std::move(pack));
				outTemplates.insert(outTemplates.end(),
					std::make_move_iterator(parsedTemplates.begin()),
					std::make_move_iterator(parsedTemplates.end()));
			}
			else
			{
				SDL_Log("Embedded pack failed (%s): %s", label, error.c_str());
			}
			};

		loadEmbedded("embedded:cpp_core", kDefaultCppPackJson, kDefaultCppPackJsonSize);
		loadEmbedded("embedded:raylib", kDefaultRaylibPackJson, kDefaultRaylibPackJsonSize);
		loadEmbedded("embedded:easy_raylib", kDefaultEasyRaylibPackJson, kDefaultEasyRaylibPackJsonSize);
		loadEmbedded("embedded:vfx", kDefaultVfxPackJson, kDefaultVfxPackJsonSize);
	}

	if (!findTemplateById(outTemplates, "builtin.var_get"))
	{
		BlockTemplate varGet;
		varGet.id = "builtin.var_get";
		varGet.packId = "cpp";
		varGet.category = "Variables";
		varGet.codeFormat = "{}";
		varGet.defaultArguments = { "x" };
		FieldSpec vf;
		vf.kind = FieldKind::Variable;
		vf.label = "Variable";
		vf.suggest = "vars";
		vf.acceptsReporter = false;
		varGet.fields.push_back(std::move(vf));
		varGet.info = "Reads the value of a variable (drag into any compatible socket!)";
		varGet.color = { 0xBF, 0x3F, 0x90, 0xFF };
		varGet.kind = BlockKind::Reporter;
		varGet.returnType = ValueType::Number;
		varGet.order = 999;
		varGet.previewLabel = "x";
		outTemplates.push_back(std::move(varGet));
	}

	// Sort packs by (order, id)
	std::sort(outPacks.begin(), outPacks.end(), [](const BlockPack& a, const BlockPack& b) {
		if (a.order != b.order) return a.order < b.order;
		return a.id < b.id;
		});

	// Sort templates by (pack.order, template.order, template.id)
	std::sort(outTemplates.begin(), outTemplates.end(), [&](const BlockTemplate& a, const BlockTemplate& b) {
		const BlockPack* packA = findPackById(outPacks, a.packId);
		const BlockPack* packB = findPackById(outPacks, b.packId);
		int packOrderA = packA ? packA->order : 100;
		int packOrderB = packB ? packB->order : 100;
		if (packOrderA != packOrderB) return packOrderA < packOrderB;
		if (a.order != b.order) return a.order < b.order;
		return a.id < b.id;
		});

	return warning;
}

const BlockPack* findPackById(const std::vector<BlockPack>& packs, const std::string& packId)
{
	for (const BlockPack& pack : packs)
		if (pack.id == packId)
			return &pack;
	return nullptr;
}

const BlockTemplate* findTemplateById(const std::vector<BlockTemplate>& templates, const std::string& templateId)
{
	for (const BlockTemplate& tmplt : templates)
		if (tmplt.id == templateId)
			return &tmplt;
	return nullptr;
}

PackBuildRequirements gatherPackBuildRequirements(const std::vector<BlockPack>& packs,
	const std::vector<std::string>& usedPackIds)
{
	PackBuildRequirements requirements;

	// Iterate `packs` (already sorted cleanly) so #includes and link flags stay in predictable order :D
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

		for (const HelperFileSpec& hf : pack.helperFiles)
		{
			bool alreadyAdded = std::any_of(requirements.helperFiles.begin(), requirements.helperFiles.end(),
				[&](const HelperFileSpec& existing) { return existing.filename == hf.filename; });
			if (!alreadyAdded)
				requirements.helperFiles.push_back(hf);
		}

		for (const std::string& inc : pack.includes)
			pushUnique(requirements.includes, inc);
		for (const std::string& flag : pack.linkFlagsWindows)
			pushUnique(requirements.linkFlagsWindows, flag);
		for (const std::string& flag : pack.linkFlagsWeb)
			pushUnique(requirements.linkFlagsWeb, flag);
	}

	return requirements;
}

static std::string normalizeLineEndings(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (char ch : s)
        if (ch != '\r') out.push_back(ch);
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ' || out.back() == '\t'))
        out.pop_back();
    return out;
}

struct DefaultPackBlob { const char* filename; const unsigned char* bytes; std::size_t size; };
static std::vector<DefaultPackBlob> getDefaultPackBlobs()
{
    return {
        { "cpp_core.pack.json",    kDefaultCppPackJson,        kDefaultCppPackJsonSize },
        { "easy_raylib.pack.json", kDefaultEasyRaylibPackJson, kDefaultEasyRaylibPackJsonSize },
        { "raylib.pack.json",      kDefaultRaylibPackJson,     kDefaultRaylibPackJsonSize },
        { "vfx.pack.json",         kDefaultVfxPackJson,        kDefaultVfxPackJsonSize }
    };
}

std::vector<OutdatedPackInfo> detectOutdatedDefaultPacks()
{
    std::vector<OutdatedPackInfo> outdated;
#ifndef __EMSCRIPTEN__
    filesystem::path packsDir = preparePacksDir();
    std::error_code ec;
    if (!filesystem::is_directory(packsDir, ec))
        return outdated;

    for (const DefaultPackBlob& blob : getDefaultPackBlobs())
    {
        filesystem::path fp = packsDir / blob.filename;
        if (!filesystem::is_regular_file(fp, ec))
            continue;

        std::ifstream in(fp, std::ios::binary);
        if (!in) continue;
        std::ostringstream ss;
        ss << in.rdbuf();

        std::string diskNorm = normalizeLineEndings(ss.str());
        std::string embNorm  = normalizeLineEndings(std::string(reinterpret_cast<const char*>(blob.bytes), blob.size));
        if (diskNorm != embNorm)
            outdated.push_back({ blob.filename, toUtf8(fp) });
    }
#endif
    return outdated;
}

bool overwriteOutdatedDefaultPacks(const std::vector<OutdatedPackInfo>& outdated)
{
    bool allOk = true;
    for (const OutdatedPackInfo& info : outdated)
    {
        for (const DefaultPackBlob& blob : getDefaultPackBlobs())
        {
            if (info.filename != blob.filename)
                continue;
            std::ofstream out(fromUtf8(info.fullPath.c_str()), std::ios::binary);
            if (!out) { allOk = false; break; }
            out.write(reinterpret_cast<const char*>(blob.bytes), std::streamsize(blob.size));
            if (!out) allOk = false;
            break;
        }
    }
    return allOk;
}

#pragma endregion