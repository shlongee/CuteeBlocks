#include "Compiler.h"
#include <filesystem>
#include <fstream>
#include <sstream>

namespace filesystem = std::filesystem;

#pragma region Path & String Helpers

// Converts a filesystem path into UTF-8 (what SDL3 wants on Windows :3)
static std::string toUtf8(const filesystem::path& p)
{
	std::u8string u8 = p.u8string();
	return std::string(u8.begin(), u8.end());
}

// Converts a UTF-8 string from SDL back into a Windows filesystem path
static filesystem::path fromUtf8(const char* utf8Str)
{
	if (!utf8Str)
		return {};
	std::u8string u8(reinterpret_cast<const char8_t*>(utf8Str));
	return filesystem::path(u8);
}

// Walks upward from a starting folder (up to 6 parent folders :P) looking for "toolchain\"
static filesystem::path findToolchainDirInParents(filesystem::path startDir)
{
	std::error_code errorCode;
	for (int step = 0; step < 6 && !startDir.empty(); step++)
	{
		filesystem::path candidate = startDir / "toolchain";
		if (filesystem::exists(candidate, errorCode) && filesystem::is_directory(candidate, errorCode))
			return candidate;

		filesystem::path parent = startDir.parent_path();
		if (parent == startDir)
			break;
		startDir = parent;
	}
	return {};
}

struct ToolchainPaths
{
	filesystem::path toolchainDir;
	filesystem::path gppExe;
	filesystem::path raylibIncludeDir;
	filesystem::path raylibLibDir; // liblib :D
};

// Searches inside `toolchain/` (max 3 folders deep) for g++.exe, raylib.h and libraylib.a
static ToolchainPaths locateToolchain()
{
	ToolchainPaths paths;

	const char* base = SDL_GetBasePath();
	paths.toolchainDir = findToolchainDirInParents(fromUtf8(base));
	if (paths.toolchainDir.empty())
	{
		std::error_code errorCode;
		paths.toolchainDir = findToolchainDirInParents(filesystem::current_path(errorCode));
	}

	if (paths.toolchainDir.empty())
		return paths;

	std::error_code errorCode;
	for (auto it = filesystem::recursive_directory_iterator(paths.toolchainDir, filesystem::directory_options::skip_permission_denied, errorCode); // :o
		it != filesystem::recursive_directory_iterator();
		it.increment(errorCode))
	{
		if (it.depth() > 3)
		{
			it.disable_recursion_pending();
			continue;
		}

		if (!it->is_regular_file(errorCode))
			continue;

		filesystem::path p = it->path();
		std::string name = p.filename().string();
		std::string parentName = p.parent_path().filename().string();

		if (paths.gppExe.empty() && name == "g++.exe" && parentName == "bin")
		{
			// Grab top-level w64devkit/bin/g++.exe (skip internal mingw32 target subfolder)
			std::string grandParent = p.parent_path().parent_path().filename().string();
			if (grandParent.find("mingw32") == std::string::npos)
				paths.gppExe = p;
		}
		else if (paths.raylibIncludeDir.empty() && name == "raylib.h")
			paths.raylibIncludeDir = p.parent_path();
		else if (paths.raylibLibDir.empty() && name == "libraylib.a")
			paths.raylibLibDir = p.parent_path();

		if (!paths.gppExe.empty() && !paths.raylibIncludeDir.empty() && !paths.raylibLibDir.empty())
			break;
	}

	return paths;
}

// Pulls out a concise 1-line summary from multi-line GCC error output
static std::string extractShortError(const std::string& log)
{
	std::istringstream stream(log);
	std::string line;
	std::string firstNonEmpty;

	while (std::getline(stream, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();

		if (firstNonEmpty.empty() && !line.empty())
			firstNonEmpty = line;

		if (line.find("error:") != std::string::npos)
		{
			if (line.size() > 95)
				line = line.substr(0, 92) + "...";
			return line;
		}
	}

	if (firstNonEmpty.size() > 95)
		firstNonEmpty = firstNonEmpty.substr(0, 92) + "...";
	return firstNonEmpty.empty() ? "Compile failed... Check VS Output log :c" : firstNonEmpty;
}

#pragma endregion

#pragma region Build & Launch

BuildResult buildAndRunCpp(const std::string& cppSource, SDL_Process*& runningGameProcess)
{
	// Find compiler & precompiled Raylib inside toolchain/
	ToolchainPaths toolchain = locateToolchain();
	if (toolchain.toolchainDir.empty())
		return { false, "Missing 'toolchain/' folder! Put w64devkit & raylib inside it :o", "" };
	if (toolchain.gppExe.empty())
		return { false, "Couldn't find w64devkit/bin/g++.exe inside toolchain/ :c", "" };
	if (toolchain.raylibIncludeDir.empty() || toolchain.raylibIncludeDir.empty())
		return { false, "Couldn't find raylib.h or libraylib.a inside toolchain/ :c", "" };

	// If a previous game.exe is still running, close it so Windows lets us overwrite it :3
	if (runningGameProcess)
	{
		if (!SDL_WaitProcess(runningGameProcess, false, nullptr))
		{
			SDL_KillProcess(runningGameProcess, true);
			SDL_WaitProcess(runningGameProcess, true, nullptr);
		}
		SDL_DestroyProcess(runningGameProcess);
		runningGameProcess = nullptr;
	}

	// Create generated_project/ and write main.cpp
	filesystem::path projectDir = toolchain.toolchainDir.parent_path() / "generated_project";
	std::error_code errorCode;
	filesystem::create_directories(projectDir, errorCode);

	filesystem::path mainCppPath = projectDir / "main.cpp";
	filesystem::path gameExePath = projectDir / "game.exe";

	// These funny braces are actuallu important for g++ to work properly :D
	{
		std::ofstream outFile(mainCppPath, std::ios::binary);
		if (!outFile)
			return { false, "Failed to write generated_project/main.cpp :c", "" };
		outFile << cppSource;
	}

	// Prepare g++ arguments & put w64devkit/bin at front of PATH
	std::string gppStr = toUtf8(toolchain.gppExe);
	std::string mainCppStr = toUtf8(mainCppPath);
	std::string gameExeStr = toUtf8(gameExePath);
	std::string incFlag = "-I" + toUtf8(toolchain.raylibIncludeDir);
	std::string libFlag = "-L" + toUtf8(toolchain.raylibLibDir);
	std::string projectDirStr = toUtf8(projectDir);

	const char* compileArgs[] = {
		gppStr.c_str(),
		mainCppStr.c_str(),
		incFlag.c_str(),
		libFlag.c_str(),
		"-lraylib",
		"-lopengl32",
		"-lgdi32",
		"-lwinmm",
		"-static",
		"-o",
		gameExeStr.c_str(),
		nullptr
	};

	SDL_Environment* environment = SDL_CreateEnvironment(true);
	if (environment)
	{
		std::string binDirStr = toUtf8(toolchain.gppExe.parent_path());
		const char* oldPath = SDL_GetEnvironmentVariable(environment, "PATH");
		std::string newPath = oldPath ? (binDirStr + ";" + oldPath) : binDirStr;
		SDL_SetEnvironmentVariable(environment, "PATH", newPath.c_str(), true);
	}

	SDL_PropertiesID compileProperties = SDL_CreateProperties();
	SDL_SetPointerProperty(compileProperties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)compileArgs);
	SDL_SetStringProperty(compileProperties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, projectDirStr.c_str());
	SDL_SetNumberProperty(compileProperties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
	SDL_SetBooleanProperty(compileProperties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
	if (environment)
		SDL_SetPointerProperty(compileProperties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);

	// Run g++.exe and capture all compiler output!
	SDL_Process* compileProcess = SDL_CreateProcessWithProperties(compileProperties);
	SDL_DestroyProperties(compileProperties);
	if (environment)
		SDL_DestroyEnvironment(environment);

	if (!compileProcess)
		return { false, std::string("Failed to start g++: ") + SDL_GetError(), "" };

	int exitCode = -1;
	size_t outSize = 0;
	void* rawOut = SDL_ReadProcess(compileProcess, &outSize, &exitCode);
	std::string compileLog = rawOut ? std::string(static_cast<const char*>(rawOut), outSize) : "";
	if (rawOut)
		SDL_free(rawOut);
	SDL_DestroyProcess(compileProcess);

	if (exitCode != 0)
	{
		SDL_Log("CuteeBlocks compile failed (exit %d):\n%s", exitCode, compileLog.c_str());
		return { false, extractShortError(compileLog), compileLog };
	}

	// Compilation succeeded! Launch game.exe asynchronously so both windows run side by side :D
	const char* runArgs[] = { gameExeStr.c_str(), nullptr };
	SDL_PropertiesID runProperties = SDL_CreateProperties();
	SDL_SetPointerProperty(runProperties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)runArgs);
	SDL_SetStringProperty(runProperties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, projectDirStr.c_str());
	SDL_SetNumberProperty(runProperties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
	SDL_SetNumberProperty(runProperties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
	SDL_SetNumberProperty(runProperties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);

	runningGameProcess = SDL_CreateProcessWithProperties(runProperties);
	SDL_DestroyProperties(runProperties);

	if (!runningGameProcess)
		return { false, std::string("Compiled succesfully!... but.. failed to launch game.exe: ") + SDL_GetError(), compileLog };

	return { true, "Built & launched generated_project/game.exe! :D", compileLog };
}

#pragma endregion