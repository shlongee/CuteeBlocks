// Packs.h : Data types and loader for JSON block packs, generic SDK dependencies, and helper headers
#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

#pragma region Data Types

enum class BlockKind
{
	Hat,       // Top entry cap (like "On launch") -- rounded top, NO top socket
	Statement, // 1-line block, like "int score = 0;" or "BeginDrawing();"
	Container  // C-shaped block with {...}, like "while (!WindowShouldClose())"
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
	std::string suggest;                 // Quick-pick chip source: "vars" (default), "funcs", "types", or "none"
	bool declaresVar = false;            // True if this slot declares a new variable name
	bool declaresFunc = false;           // True if this slot declares a custom function name
	bool declaresType = false;           // True if this slot declares a struct/enum type name
	std::vector<DropdownOption> options; // Direct or resolved dropdown options
};

// Describes an optional external SDK/library that a pack depends on (e.g. Raylib, SDL2, Box2D)
// Packs using built-in compiler/OS headers (C++ stdlib, Win32, DirectX, OpenGL) leave this empty
struct SdkSpec
{
	std::string id;            // Unique ID, e.g. "raylib"
	std::string displayName;   // Friendly name shown in Setup popup, e.g. "Raylib"
	std::string verifyHeader;  // Header filename searched inside Compilers+Libraries/, e.g. "raylib.h"
	std::string verifyLib;     // Static lib filename searched inside Compilers+Libraries/ (empty = header-only)
	std::string githubRepo;    // Optional GitHub "owner/repo" for auto-downloading latest release
	std::string urlPattern;    // Optional direct URL template with {tag} and {ver} placeholders
	std::string assetContains; // Substring matched in GitHub release asset URL
	std::string assetExt;      // Archive extension, e.g. ".zip" or ".7z.exe"
	std::string fallbackUrl;   // Backup direct download URL
};

// Optional C++ header or source file generated into "Your Project/" when a pack is used
struct HelperFileSpec
{
	std::string filename; // e.g. "cuteeblocks_window.h"
	std::string content;
};

// Metadata & build requirements loaded from a *.pack.json file
struct BlockPack
{
	std::string id;
	std::string name;
	std::string version;
	std::string description;
	int order = 100;
	bool windowedApp = false;                   // True to pass -mwindows on Windows (hides extra black console)
	std::vector<SdkSpec> requiredSdks;          // External libraries to locate / auto-download
	std::vector<HelperFileSpec> helperFiles;    // Extra headers/files dropped into "Your Project/"
	std::vector<std::string> includes;          // e.g. "<raylib.h>", "\"cuteeblocks_window.h\""
	std::vector<std::string> linkFlagsWindows;  // e.g. "-lraylib", "-lopengl32", "-ld3d11"
	std::vector<std::string> linkFlagsWeb;
};

// Template used for spawning new blocks on the canvas and showing previews in the left sidebar
struct BlockTemplate
{
	std::string id;
	std::string packId;
	std::string category;
	std::string codeFormat;
	std::string cppFormat; // Optional multi-line C++ emit template (uses codeFormat when empty)
	std::vector<std::string> defaultArguments;
	std::vector<FieldSpec> fields;
	std::string info;
	std::string docUrl;
	SDL_Color color{};
	BlockKind kind = BlockKind::Statement;
	bool isEntry = false;
	bool isTopLevel = false;    // True for declarations emitted above int main() (globals, structs, enums, functions)
	bool isFunction = false;    // True for function definitions (auto-emits forward prototype above bodies)
	int topLevelPriority = 20;  // Emit order above main(): 10 = types (struct/enum), 20 = globals, 30 = functions
	bool emitsCode = true;
	std::string blockOpen = " {";  // Container opening brace/text
	std::string blockClose = "}";  // Container closing brace/text (e.g. "};" for structs, "} break;" for switch cases)
	int order = 100;

	std::string previewLabel;
	SDL_FRect sidebarRect{};
};

// Collected headers, SDKs, helper files, and linker flags needed by the blocks currently on the canvas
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

// Split `format` at every "{}" into static pieces (always returns arguments.size() + 1 strings)
void splitFormatParts(const std::string& format, std::vector<std::string>& outStaticParts);

// Plug `arguments` into `format`'s "{}" placeholders to build the C++ line
std::string buildBlockCode(const std::string& format, const std::vector<std::string>& arguments);

// Discover & load all *.json packs from "packs/" (creating built-in default packs if missing)
std::string loadBlockPacks(std::vector<BlockPack>& outPacks, std::vector<BlockTemplate>& outTemplates);

const BlockPack* findPackById(const std::vector<BlockPack>& packs, const std::string& packId);
const BlockTemplate* findTemplateById(const std::vector<BlockTemplate>& templates, const std::string& templateId);

// Gather all #include lines, SDKs, helper files, and linker flags required by `usedPackIds`
PackBuildRequirements gatherPackBuildRequirements(const std::vector<BlockPack>& packs, const std::vector<std::string>& usedPackIds);

#pragma endregion