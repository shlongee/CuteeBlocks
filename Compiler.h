#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>

struct BuildResult
{
	bool success = false;
	std::string statusText; // Short 1-line message for the bottom status bar
	std::string fullLog; // Full compiler output (goes to VS Output window)
};

struct ToolchainStatus
{
	bool folderExists = false;
	bool hasCompiler = false;
	bool hasRayLib = false;
};

enum class SetupPlaqueMode
{
	None,
	ConfirmDownload,
	Downloading,
	Error
};

struct DownloadItemProgress
{
	std::string name; // "Compiler (w64devkit)" or "Raylib"
	std::string phase; // "Waiting...", "Downloading", "Extracting...", "Done!"
	float progress = 0.0f; // 0.0f .. 1.0f
	Uint64 bytesDone = 0;
	Uint64 bytesTotal = 0;
};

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

// Check whether "Compilers+Libraries" exists and has both g++.exe and Raylib
ToolchainStatus checkToolchainStatus();

// Start background thread to download & extract missing compiler/Raylib into "Compilers+Libraries"
void startToolchainDownload(SetupDownloadState& download);

// Signal background thread to stop (Waits if needed)
void cancelToolchainDownload(SetupDownloadState& download);

// Poll thread progress; returns true when download finishes successfully
bool pollToolchainDownload(SetupDownloadState& download);

// Saves 'cppSource' to "Your Project/main.cpp", compiles it, and launches "Your Project/Game.exe"
BuildResult buildAndRunCpp(const std::string& cppSource, SDL_Process*& runningGameProcess);