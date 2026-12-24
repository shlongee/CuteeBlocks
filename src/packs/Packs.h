// Packs.h : Data types and loader for JSON block packs, value types, SDK dependencies, and helper headers
#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

#pragma region Data Types

enum class BlockKind
{
	Hat,       // Top entry cap (like "On launch") -- rounded top, NO top socket
	Statement, // 1-line command block, e.g. "BeginDrawing();"
	Container, // Expandable C-shaped / E-shaped block with 1+ branches
	Cap,       // Terminal statement (return, break, continue) -- NO bottom tab
	Reporter   // Movable typed value/expression pill snapped into ArgSlots
};

// Semantic C++ value category used for shape rendering & drag-and-drop socket type safety
enum class ValueType
{
	Any,        // Accepts any expression (e.g. console output, custom code)
	Comparable, // Adapts to match peer type in ==, !=, <, <=, >, >=
	Number,     // Whole or decimal numbers (int, float, double)
	Bool,       // true / false condition
	String,     // std::string / text literal
	Color,      // Raylib Color
	Vector2,    // 2D vector {x, y}
	Vector3,    // 3D vector {x, y, z}
	Rect,       // Rectangle {x, y, w, h}
	Struct,     // Custom struct object
	Resource,   // Opaque handles (Texture2D, Font, Sound, Music, Model, Camera2D/3D)
	List        // std::vector<T>
};

enum class NumericKind
{
	None,
	Int,
	Float,
	Double
};

enum class EditorMode
{
	Easy,
	Real
};

// Tells the editor what kind of pill shape and floating mouse helper an argument slot "{}" uses
enum class FieldKind
{
	Text,     // String literal / text -> Floating Keyboard
	Number,   // Numeric / math value -> Floating Calculator Keypad (+ quick Variable chips)
	Variable, // Variable identifier -> Variable Quick-Picker + Floating Keyboard
	Dropdown, // Predefined options (keys, colors, operators...) -> Mouse Dropdown Picker
	Code      // Custom 1-line C++ expression/statement -> Floating Keyboard
};

struct DropdownOption
{
	std::string label;     // Shown inside the dropdown menu, e.g. "+   Add" or "MAGENTA"
	std::string value;     // Actual C++ text inserted into the pill, e.g. "+" or "MAGENTA"
	SDL_Color swatch{};    // Optional preview color swatch
	bool hasSwatch = false;
};

struct FieldSpec
{
	FieldKind kind = FieldKind::Text;
	std::string label;                   // Friendly title in popup, e.g. "Radius", "Operator", "Color"
	std::string preset;                  // Optional shared preset name, e.g. "raylib.colors"
	std::string suggest;                 // Quick-pick chip source: "vars", "assign_vars", "lists", "structs", "colors", "funcs", "types", "none"
	ValueType valueType = ValueType::Any;
	NumericKind numericKind = NumericKind::None;
	std::string typeName;                // Exact C++ type name for Struct / Resource checks, e.g. "Texture2D"
	bool acceptsReporter = true;         // False for declaration names & operator dropdowns
	bool declaresVar = false;            // True if this slot declares a new variable name
	bool declaresFunc = false;           // True if this slot declares a custom function name
	bool declaresType = false;           // True if this slot declares a struct/enum type name
	std::vector<DropdownOption> options; // Direct or resolved dropdown options
};

struct SdkSpec
{
	std::string id;
	std::string displayName;
	std::string verifyHeader;
	std::string verifyLib;
	std::string githubRepo;
	std::string urlPattern;
	std::string assetContains;
	std::string assetExt;
	std::string fallbackUrl;
};

struct HelperFileSpec
{
	std::string filename;
	std::string content;
};

struct BlockPack
{
	std::string id;
	std::string name;
	std::string version;
	std::string description;
	int order = 100;
	bool windowedApp = false;
	std::vector<SdkSpec> requiredSdks;
	std::vector<HelperFileSpec> helperFiles;
	std::vector<std::string> includes;
	std::vector<std::string> linkFlagsWindows;
	std::vector<std::string> linkFlagsWeb;
};

struct BlockTemplate
{
	std::string id;
	std::string packId;
	std::string category;
	std::string codeFormat;
	std::string easyFormat;                  // Optional beginner-friendly display text (falls back to codeFormat)
	std::string cppFormat;                   // Optional C++ emit template (uses codeFormat when empty)
	std::vector<std::string> cppHeaderLines; // Optional structured multi-line C++ header (replaces hardcoded \n)
	std::vector<std::string> cppFooterLines; // Optional structured multi-line C++ footer
	std::vector<std::string> defaultArguments;
	std::vector<FieldSpec> fields;
	std::string info;
	std::string docUrl;
	SDL_Color color{};
	BlockKind kind = BlockKind::Statement;
	ValueType returnType = ValueType::Any;   // Reporter return type
	NumericKind returnNumericKind = NumericKind::None;
	std::string returnTypeName;
	bool needsParentheses = false;           // True for infix math/logic reporters so nesting stays precedence-safe
	std::string mutatorKind = "none";        // "none", "if", "switch", "loop"
	bool easyHidden = false;                 // Hide advanced template in Easy Mode sidebar
	bool isEntry = false;
	bool isTopLevel = false;
	bool isFunction = false;
	int topLevelPriority = 20;
	bool emitsCode = true;
	std::string blockOpen = " {";
	std::string blockClose = "}";
	int order = 100;

	std::string previewLabel;
	SDL_FRect sidebarRect{};
};

struct PackBuildRequirements
{
	std::vector<std::string> includes;
	std::vector<std::string> linkFlagsWindows;
	std::vector<std::string> linkFlagsWeb;
	std::vector<SdkSpec> requiredSdks;
	std::vector<HelperFileSpec> helperFiles;
	bool windowedApp = false;
};

#pragma endregion

#pragma region Public Functions

void splitFormatParts(const std::string& format, std::vector<std::string>& outStaticParts);

// Display helper (does not alter text)
std::string buildBlockCode(const std::string& format, const std::vector<std::string>& arguments);

// C++ emit helper: automatically escapes strings inside "..." string literal slots
std::string escapeCppStringLiteral(const std::string& raw);
std::string buildBlockCodeForCpp(const std::string& format, const std::vector<std::string>& arguments);

// Returns true if a Reporter of `reporterType` can safely snap into a slot expecting `slotType`
bool areValueTypesCompatible(ValueType slotType, const std::string& slotTypeName,
	ValueType reporterType, const std::string& reporterTypeName);

// Returns easyFormat in Easy mode (when available), otherwise codeFormat
const std::string& getTemplateDisplayFormat(const BlockTemplate& tmplt, EditorMode mode);

std::string loadBlockPacks(std::vector<BlockPack>& outPacks, std::vector<BlockTemplate>& outTemplates);

struct OutdatedPackInfo
{
	std::string filename; // e.g. "raylib.pack.json"
	std::string fullPath;
};
std::vector<OutdatedPackInfo> detectOutdatedDefaultPacks();
bool overwriteOutdatedDefaultPacks(const std::vector<OutdatedPackInfo>& outdated);

const BlockPack* findPackById(const std::vector<BlockPack>& packs, const std::string& packId);
const BlockTemplate* findTemplateById(const std::vector<BlockTemplate>& templates, const std::string& templateId);

PackBuildRequirements gatherPackBuildRequirements(const std::vector<BlockPack>& packs, const std::vector<std::string>& usedPackIds);

#pragma endregion