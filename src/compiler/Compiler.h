// Compiler.h : Cross-platform compiler/SDK status, auto-downloader, build runner & OS folder launcher
#pragma once

#include "Packs.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <string>
#include <vector>

#pragma region Data Types

struct EmbeddedAssetSpec
{
    int         resourceId = 0; // >= 2001
    std::string relativePath;   // Relative to "Your Project/"
};

// Dynamic build configuration gathered from whichever JSON packs are used on the canvas
struct BuildConfig
{
    std::string                    cppSource;
    std::vector<std::string>       linkFlags;
    std::vector<SdkSpec>           requiredSdks;
    std::vector<HelperFileSpec>    helperFiles;
    bool                           windowedApp = false;
    std::string                    appIconPath;
    std::vector<EmbeddedAssetSpec> embeddedAssets;
};

// Result returned after compiling & launching the generated C++ project
struct BuildResult
{
    bool        success = false;
    std::string statusText; // Short 1-line summary for the bottom status bar
    std::string fullLog;    // Full compiler output for the Details Modal and error markers
};

// Reports whether g++ and all required pack SDKs exist inside "Compilers+Libraries/"
struct ToolchainStatus
{
    bool                 folderExists = false;
    bool                 hasCompiler = false;
    std::vector<SdkSpec> missingSdks;
};

// Current screen shown by the "Missing tools" modal
enum class SetupPlaqueMode
{
    None,
    ConfirmDownload,
    Downloading,
    Error
};

// Live download/extraction progress for one item (e.g. w64devkit or Raylib)
struct DownloadItemProgress
{
    std::string name;
    std::string phase;
    float       progress = 0.0f; // 0.0f .. 1.0f
    Uint64      bytesDone = 0;
    Uint64      bytesTotal = 0;
};

// Shared state between the UI thread and the background download worker thread
struct SetupDownloadState
{
    SDL_Mutex*                        mutex = nullptr;
    SDL_Thread*                       workerThread = nullptr;
    SetupPlaqueMode                   mode = SetupPlaqueMode::None;
    bool                              minimized = false;
    bool                              isAssetDownload = false;
    std::string                       assetZipUrl;
    std::filesystem::path             assetDestDir;
    bool                              needCompiler = false;
    std::vector<SdkSpec>              missingSdks;
    bool                              folderExists = false;
    bool                              cancelRequested = false;
    bool                              finishedSuccess = false;
    std::string                       errorMessage;
    std::vector<DownloadItemProgress> items;
};

#pragma endregion

#pragma region Public Functions

ToolchainStatus checkToolchainStatus(const std::vector<SdkSpec>& requiredSdks);
void            startToolchainDownload(SetupDownloadState& download);
void            cancelToolchainDownload(SetupDownloadState& download);
bool            pollToolchainDownload(SetupDownloadState& download);

BuildResult buildAndRunCpp(const BuildConfig& config, SDL_Process*& runningGameProcess);

// Ensures a folder exists and opens it in the OS file explorer (safe with spaces & Unicode paths)
void openFolderInOs(const std::filesystem::path& folderPath);
void openGameOutputFolder();

bool areStarterAssetsPresent(bool checkWhiskers, bool checkNoodle);
void startStarterAssetsDownload(SetupDownloadState& download, const std::string& zipUrl, const std::filesystem::path& destAssetsDir);

#pragma endregion