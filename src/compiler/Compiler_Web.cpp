// Compiler_Web.cpp : Cross-platform / WebGL2 stub keeping Windows headers out of non-Windows builds

#include "Compiler.h"

ToolchainStatus checkToolchainStatus(const std::vector<SdkSpec>&)
{
    return { true, true, {} };
}

void startToolchainDownload(SetupDownloadState& download)
{
    download.mode = SetupPlaqueMode::None;
}

void cancelToolchainDownload(SetupDownloadState& download)
{
    download.mode = SetupPlaqueMode::None;
}

bool pollToolchainDownload(SetupDownloadState&)
{
    return false;
}

BuildResult buildAndRunCpp(const BuildConfig& config, SDL_Process*&)
{
    (void)config;
    return {
        false,
        "Web/cross-platform compiler backend coming soon!",
        ""
    };
}

void openFolderInOs(const std::filesystem::path& folderPath)
{
    (void)folderPath;
}

void openGameOutputFolder()
{
}

bool areStarterAssetsPresent(bool, bool)
{
    return true;
}

void startStarterAssetsDownload(SetupDownloadState&, const std::string&, const std::filesystem::path&)
{
}