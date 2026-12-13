#pragma once

#include <SDL3/SDL.h>
#include <string>	
#include <vector>

#pragma region Data Types

enum class BlockKind
{
	Statement, // For the 1-line code Block, like "int score = 0;" or "BeginDrawing();"
	Container  // For the C-shaped block with the {...} part, like "while (!WindowShouldClose())"
};

// Metadata & compiler requirements loaded from a *.pack.json file (Raylib, C++ Core, DirectX...)
struct BlockPack
{
	std::string id;								// e.g. "raylib", "cpp"
	std::string name;							// e.g. "Raylib"
	std::string version;						// e.g. "6.2"
	std::string description;
	int order = 100;							// Controls pack display order in sidebar
	bool needsRaylib = false;					// True if this pack needs raylib.h / libraylib.a
	bool writeWindowHelper = false;				// True if this pack uses cuteeblocks_window.h
	bool windowedApp = false;					// True to pass -mwindows on Windows (no extra black console!)
	std::vector<std::string> includes;			// e.g. "<raylib.h>", "\"cuteeblocks_window.h\""
	std::vector<std::string> linkFlagsWindows;	// e.g. "-lraylib", "-lopengl32", "-lgdi32", "-lwinmm"
	std::vector<std::string> linkFlagsWeb;		// Future Emscripten linker flags!
};

// Template used for both spawning a new Block on canvas and showing preview in the left sidebar :)
struct BlockTemplate
{
	std::string id;								// Unique string ID, e.g. "raylib.draw_circle"
	std::string packId;							// Owning pack ID, e.g. "raylib"
	std::string category;						// e.g. "Shapes", "Window", "Variables"
	std::string codeFormat;						// e.g. "DrawCircle({}, {}, {}, {});"
	std::vector<std::string> defaultArguments;	// e.g. { "x", "225", "40", "MAGENTA" }
	std::string info;
	std::string docUrl;
	SDL_Color color{};
	BlockKind kind = BlockKind::Statement;
	int order = 100;

	// --- Cached sidebar preview state ---
	std::string previewLabel;
	SDL_FRect sidebarRect{};
};

// Collected headers & compiler flags needed by the Blocks currently sitting on the canvas
struct PackBuildRequirements
{
	std::vector<std::string> includes;
	std::vector<std::string> linkFlagsWindows;
	std::vector<std::string> linkFlagsWeb;
	bool needsRaylib = false;
	bool writeWindowHelper = false;
	bool windowedApp = false;
};

#pragma endregion

#pragma region Public Functions

// Split `format` at every "{}" into static pieces (always returns arguments.size() + 1 strings)
void splitFormatParts(const std::string& format, std::vector<std::string>& outStaticParts);

// Plug `arguments` into `format`'s "{}" placeholders to build the C++ line :>
std::string buildBlockCode(const std::string& format, const std::vector<std::string>& arguments);

// Discover & load all *.json packs from "packs/" (creating built-in default packs if missing!)
// Returns empty string on success, or a short warning if any custom pack file had invalid JSON
std::string loadBlockPacks(std::vector<BlockPack>& outPacks, std::vector<BlockTemplate>& outTemplates);

// Find a BlockPack or BlockTemplate by its string ID (returns nullptr if missing)
const BlockPack* findPackById(const std::vector<BlockPack>& packs, const std::string& packId);
const BlockTemplate* findTemplateById(const std::vector<BlockTemplate>& templates, const std::string& templateId);

// Gather all #include lines & linker flags required by `usedPackIds` (preserving pack order, no duplicates)
PackBuildRequirements gatherPackBuildRequirements(const std::vector<BlockPack>& packs, const std::vector<std::string>& usedPackIds);

#pragma endregion