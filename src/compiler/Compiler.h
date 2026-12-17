#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

#pragma region Data Types

// Dynamic build configuration gathered from whichever JSON Packs are used on the canvas! :D
struct BuildConfig
{
	std::string cppSource;
	std::vector<std::string> linkFlags;
	bool needsRaylib = false;
	bool writeWindowHelper = false;
	bool windowedApp = false;
};

// Result returned after compiling & launching the generated C++ project :>
struct BuildResult
{
	bool success = false;
	std::string statusText; // Short 1-line message for the bottom status bar
	std::string fullLog; // Full compiler output (goes to VS Output window / comsole)
};

// Tells the UI what exists inside "Compilers+Libraries/" right now 
struct ToolchainStatus
{
	bool folderExists = false;
	bool hasCompiler = false;
	bool hasRayLib = false;
};

// Defines current Plaque shown by the "missing-tools" popup
enum class SetupPlaqueMode
{
	None,
	ConfirmDownload,
	Downloading,
	Error
};

// Beautiful live download/extraction progress for a single item (e.g. w64devkit or Raylib)
struct DownloadItemProgress
{
	std::string name;	   // "Compiler (w64devkit)" or "Raylib"
	std::string phase;	   // "Starting...", "Downloading", "Extracting...", "Done! :D"
	float progress = 0.0f; // 0.0f .. 1.0f
	Uint64 bytesDone = 0;
	Uint64 bytesTotal = 0;
};

// State shared between the UI thread and the background download thread
struct SetupDownloadState
{
	SDL_Mutex* mutex = nullptr;
	SDL_Thread* workerThread = nullptr;

	SetupPlaqueMode mode = SetupPlaqueMode::None;
	bool needCompiler = false;
	bool needRaylib = false;
	bool folderExists = false;
	bool cancelRequested = false;
	bool finishedSuccess = false;
	std::string errorMessage;

	std::vector<DownloadItemProgress> items;
};

#pragma endregion

#pragma region Public Functions

// Check whether "Compilers+Libraries" exists and has both a C++ compiler and Raylib
ToolchainStatus checkToolchainStatus();

// Start background thread to download & extract missing compiler/Raylib into "Compilers+Libraries"
void startToolchainDownload(SetupDownloadState& download);

// Signal background thread to stop (Waits for it to finish cleanly if needed)
void cancelToolchainDownload(SetupDownloadState& download);

// Poll thread progress every frame; returns true when download finishes successfully
bool pollToolchainDownload(SetupDownloadState& download);

// Save 'config.cppSource' to "Your Project/main.cpp", compile with pack flags, and launch "Your Project/Game.exe"
BuildResult buildAndRunCpp(const BuildConfig& config, SDL_Process*& runningGameProcess);

#pragma endregion