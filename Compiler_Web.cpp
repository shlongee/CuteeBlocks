#include "Compiler.h"

// Cross-platform fallback / future WebAssembly compiler backend :3
// Keeps Windows-only header (<windows.h>, >winhttp.h>) completely out of Web/Linux/macOS/Android builds

ToolchainStatus checkToolchainStatus()
{
	return { true, true, true };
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

BuildResult buildAndRunCpp(const std::string& cppSource, SDL_Process*&)
{
	(void)cppSource;
	return {
		false,
		"Web/cross-platform compiler backend coming soon!",
		""
	};
}