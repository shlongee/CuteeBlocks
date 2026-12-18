// Compiler.h : Generic compiler/SDK status, auto-downloader, build runner, and output folder launcher
#pragma once

#include "Packs.h"
#include <SDL3/SDL.h>
#include <string>
#include <vector>

#pragma region Data Types

// Dynamic build configuration gathered from whichever JSON packs are used on the canvas
struct BuildConfig
{
	std::string cppSource;
	std::vector<std::string> linkFlags;
	std::vector<SdkSpec> requiredSdks;
	std::vector<HelperFileSpec> helperFiles;
	bool windowedApp = false;
};

// Result returned after compiling & launching the generated C++ project
struct BuildResult
{
	bool success = false;
	std::string statusText; // Short 1-line summary for the bottom status bar
	std::string fullLog;    // Full compiler output (logged to VS Output window)
};

// Tells the UI whether g++ and all required pack SDKs exist inside "Compilers+Libraries/"
struct ToolchainStatus
{
	bool folderExists = false;
	bool hasCompiler = false;
	std::vector<SdkSpec> missingSdks;
};

// Current screen shown by the "missing tools" modal
enum class SetupPlaqueMode
{
	None,
	ConfirmDownload,
	Downloading,
	Error
};

// Live download/extraction progress for a single item (e.g. w64devkit or an SDK)
struct DownloadItemProgress
{
	std::string name;      // e.g. "Compiler (w64devkit)" or "Raylib"
	std::string phase;     // "Starting...", "Downloading", "Extracting...", "Done! :D"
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
	std::vector<SdkSpec> missingSdks;
	bool folderExists = false;
	bool cancelRequested = false;
	bool finishedSuccess = false;
	std::string errorMessage;

	std::vector<DownloadItemProgress> items;
};

#pragma endregion

#pragma region Public Functions

// Check whether "Compilers+Libraries" exists and has g++ plus every SDK in `requiredSdks`
ToolchainStatus checkToolchainStatus(const std::vector<SdkSpec>& requiredSdks);

// Start background thread to download & extract missing compiler/SDKs into "Compilers+Libraries"
void startToolchainDownload(SetupDownloadState& download);

// Signal background thread to stop and wait cleanly for it
void cancelToolchainDownload(SetupDownloadState& download);

// Poll thread progress every frame; returns true when download finishes successfully
bool pollToolchainDownload(SetupDownloadState& download);

// Write helper files + main.cpp into "Your Project/", compile with pack flags, and launch Game.exe
BuildResult buildAndRunCpp(const BuildConfig& config, SDL_Process*& runningGameProcess);

// Ensure "Your Project/" exists and open it in the OS file explorer
void openGameOutputFolder();

#pragma endregion