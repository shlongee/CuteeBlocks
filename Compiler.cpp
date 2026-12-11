#include "Compiler.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#define WIN32_LEAN_AND_MEAN // To reduce build times :>
#define NOMINMAX // To stop <windows.h> from defining min and max as global macros
#include <windows.h>
#include <winhttp.h>

namespace filesystem = std::filesystem;

static const char* kFallbackW64DevkitUrl = "https://github.com/skeeto/w64devkit/releases/download/v2.12.0/w64devkit-x64-2.12.0.7z.exe";
static const char* kFallbackRaylibUrl = "https://github.com/raysan5/raylib/releases/download/6.2/raylib-6.2_win64_mingw-w64.zip";

#pragma region RAII + Subprocess + HTTP

// Automatically locks on creation and unlocks when leaving its { } scope!
struct MutexGuard
{
	SDL_Mutex* mutex;
	explicit MutexGuard(SDL_Mutex* m) : mutex(m) { if (mutex) SDL_LockMutex(mutex); }
	~MutexGuard() { if (mutex) SDL_UnlockMutex(mutex); }
};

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

static std::wstring utf8ToWide(const std::string& string)
{
	if (string.empty())
		return {};
	int needed = MultiByteToWideChar(CP_UTF8, 0, string.c_str(), int(string.size()), nullptr, 0);
	std::wstring out(needed, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, string.c_str(), int(string.size()), out.data(), needed);
	return out;
}

// Run any command-line program, wait for it to finish and capture stdout+stderr + exit code
static bool runProcessAndWait(const char* const* arguments, const std::string& workDir,
							  SDL_Environment* environment, std::string& outLog, int& outExitCode)
{
	SDL_PropertiesID properties = SDL_CreateProperties();
	SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void*)arguments);
	if (!workDir.empty())
		SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, workDir.c_str());
	SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
	SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
	if (environment)
		SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);

	SDL_Process* process = SDL_CreateProcessWithProperties(properties);
	SDL_DestroyProperties(properties);
	if (!process)
		return false;

	size_t outSize = 0;
	void* rawOut = SDL_ReadProcess(process, &outSize, &outExitCode);
	outLog = rawOut ? std::string(static_cast<const char*>(rawOut), outSize) : "";
	if (rawOut)
		SDL_free(rawOut);
	SDL_DestroyProcess(process);
	return true;
}

struct HttpHandles
{
	HINTERNET session = nullptr;
	HINTERNET connect = nullptr;
	HINTERNET request = nullptr;
	DWORD httpStatus = 0;
	DWORD winError = 0;

	~HttpHandles() // RAII cleanup: automatically closes handles even on early return!
	{
		if (request) WinHttpCloseHandle(request);
		if (connect) WinHttpCloseHandle(connect);
		if (session) WinHttpCloseHandle(session);
	}
};

static std::string translateWinHttpError(DWORD error, DWORD httpStatus)
{
	if (httpStatus >= 400)
		return "Server returned HTTP error " + std::to_string(httpStatus) + "... Please try again later! :3";

	switch (error)
	{
	case ERROR_WINHTTP_NAME_NOT_RESOLVED:
	case ERROR_WINHTTP_CANNOT_CONNECT:
	case ERROR_WINHTTP_CONNECTION_ERROR:
		return "Please check your Internet connection and try again :3";
	case ERROR_WINHTTP_TIMEOUT:
		return "Connection timed out... Please check your Internet connection :3";
	case ERROR_WINHTTP_SECURE_FAILURE:
		return "Secure HTTPS connection failed... Check your Windows clock or network :>";
	default:
		return "Download failed (Windows error " + std::to_string(error) + ")... Please check your Internet :3";
	}
}

// Open an HTTPS/HTTP GET request and wait for the server's response
static bool openHttpGetRequest(const std::string& url, HttpHandles& out, std::string& outError)
{
	std::wstring wUrl = utf8ToWide(url);
	URL_COMPONENTS uc{};
	uc.dwStructSize = sizeof(uc);
	wchar_t host[256]{};
	wchar_t path[2048]{};
	uc.lpszHostName = host;
	uc.dwHostNameLength = 256;
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = 2048;

	if (!WinHttpCrackUrl(wUrl.c_str(), 0, 0, &uc))
	{
		outError = "Invalid download URL :c";
		return false;
	}

	out.session = WinHttpOpen(L"CuteeBlocks/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
							  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!out.session)
	{
		out.winError = GetLastError();
		outError = translateWinHttpError(out.winError, 0);
		return false;
	}

	WinHttpSetTimeouts(out.session, 8000, 10000, 10000, 30000);
	out.connect = WinHttpConnect(out.session, host, uc.nPort, 0);
	DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
	out.request = out.connect
		? WinHttpOpenRequest(out.connect, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags)
		: nullptr;

	if (!out.request ||
		!WinHttpSendRequest(out.request, L"User-Agent: CuteeBlocks/1.0\r\n", -1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
		!WinHttpReceiveResponse(out.request, nullptr))
	{
		out.winError = GetLastError();
		outError = translateWinHttpError(out.winError, 0);
		return false;
	}

	DWORD statusSize = sizeof(out.httpStatus);
	WinHttpQueryHeaders(out.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
						WINHTTP_HEADER_NAME_BY_INDEX, &out.httpStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);

	if (out.httpStatus < 200 || out.httpStatus >= 300)
	{
		outError = translateWinHttpError(0, out.httpStatus);
		return false;
	}

	return true;
}

#pragma endregion

#pragma region Toolchain

// Walks upward from a starting folder (up to 6 parent folders :P) looking for "toolchain\"
static filesystem::path findDirInParents(filesystem::path startDir, const char* targetName)
{
	std::error_code errorCode;
	for (int step = 0; step < 6 && !startDir.empty(); step++)
	{
		filesystem::path candidate = startDir / targetName;
		if (filesystem::exists(candidate, errorCode) && filesystem::is_directory(candidate, errorCode))
			return candidate;

		filesystem::path parent = startDir.parent_path();
		if (parent == startDir)
			break;
		startDir = parent;
	}
	return {};
}

// Find where the root folder is (next to CuteBlocks!.exe, or repo root in Visual Studio)
static filesystem::path getRootDir()
{
	filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
	filesystem::path existing = findDirInParents(exeDir, "Compilers+Libraries");
	if (!existing.empty())
		return existing.parent_path();

	// If running inside Visual Studio's out/build/... folder, find repo root by CMakeLists.txt
	std::error_code errorCode;
	filesystem::path probe = exeDir;
	for (int step = 0; step < 6 && !probe.empty(); step++)
	{
		if (filesystem::exists(probe / "CMakeLists.txt", errorCode))
			return probe;

		filesystem::path parent = probe.parent_path();
		if (parent == probe)
			break;
		probe = parent;
	}

	return !exeDir.empty() ? exeDir : filesystem::current_path(errorCode);
}

struct ToolchainPaths
{
	filesystem::path librariesDir; // "Compilers+Libraried"
	filesystem::path gppExe;
	filesystem::path raylibIncludeDir;
	filesystem::path raylibLibDir; // liblib :D
};

// Searches inside `Compilers+Libraries/` (max 4 folders deep) for g++.exe, raylib.h and libraylib.a
static ToolchainPaths locateToolchain()
{
	ToolchainPaths paths;

	paths.librariesDir = findDirInParents(fromUtf8(SDL_GetBasePath()), "Compilers+Libraries");
	if (paths.librariesDir.empty())
	{
		std::error_code errorCode;
		paths.librariesDir = findDirInParents(filesystem::current_path(errorCode), "Compilers+Libraries");
	}

	if (paths.librariesDir.empty())
		return paths;

	std::error_code errorCode;
	for (auto iterator = filesystem::recursive_directory_iterator(paths.librariesDir, filesystem::directory_options::skip_permission_denied, errorCode); // :o
		iterator != filesystem::recursive_directory_iterator();
		iterator.increment(errorCode))
	{
		if (iterator.depth() > 4)
		{
			iterator.disable_recursion_pending();
			continue;
		}

		if (!iterator->is_regular_file(errorCode))
			continue;

		filesystem::path path = iterator->path();
		std::string name = path.filename().string();
		std::string parentName = path.parent_path().filename().string();

		if (paths.gppExe.empty() && name == "g++.exe" && parentName == "bin")
		{
			// Grab top-level w64devkit/bin/g++.exe (skip internal mingw32 target subfolder)
			std::string grandParent = path.parent_path().parent_path().filename().string();
			if (grandParent.find("mingw32") == std::string::npos)
				paths.gppExe = path;
		}
		else if (paths.raylibIncludeDir.empty() && name == "raylib.h")
			paths.raylibIncludeDir = path.parent_path();
		else if (paths.raylibLibDir.empty() && name == "libraylib.a")
			paths.raylibLibDir = path.parent_path();

		if (!paths.gppExe.empty() && !paths.raylibIncludeDir.empty() && !paths.raylibLibDir.empty())
			break;
	}

	return paths;
}

ToolchainStatus checkToolchainStatus()
{
	ToolchainPaths toolChain = locateToolchain();
	ToolchainStatus status;
	status.folderExists = !toolChain.librariesDir.empty();
	status.hasCompiler = !toolChain.gppExe.empty();
	status.hasRayLib = (!toolChain.raylibIncludeDir.empty() && !toolChain.raylibLibDir.empty());
	return status;
}

// Pull out a concise 1-line summary from multi-line GCC error output
static std::string extractShortError(const std::string& log)
{
	std::istringstream stream(log);
	std::string line, firstNonEmpty;

	while (std::getline(stream, line))
	{
		if (!line.empty() && line.back() == '\r')
			line.pop_back();

		if (firstNonEmpty.empty() && !line.empty())
			firstNonEmpty = line;

		if (line.find("error:") != std::string::npos)
			return line.size() > 95 ? (line.substr(0, 92) + "...") : line;
	}

	if (firstNonEmpty.size() > 95)
		firstNonEmpty = firstNonEmpty.substr(0, 92) + "...";
	return firstNonEmpty.empty() ? "Compile failed... Check VS Output log :c" : firstNonEmpty;
}

#pragma endregion

#pragma region Auto-Download & Extraction

// Download a small text response (Used for GutHub Releases API)
static bool httpGetText(const std::string& url, std::string& outText)
{
	HttpHandles http;
	std::string error;
	if (!openHttpGetRequest(url, http, error))
		return false;

	char buffer[8192];
	DWORD read = 0;
	while (WinHttpReadData(http.request, buffer, sizeof(buffer), &read) && read > 0)
		outText.append(buffer, read);

	return !outText.empty();
}

static std::string findAssetUrlInGitHubJson(const std::string& json, const std::string& mustContain, const std::string& mustEndWith)
{
	size_t pos = 0;
	while (true)
	{
		size_t keyPos = json.find("\"browser_download_url\"", pos);
		if (keyPos == std::string::npos)
			break;

		size_t colonPos = json.find(':', keyPos);
		size_t q1 = (colonPos != std::string::npos) ? json.find('"', colonPos) : std::string::npos;
		size_t q2 = (q1 != std::string::npos) ? json.find('"', q1 + 1) : std::string::npos;
		if (q1 == std::string::npos || q2 == std::string::npos)
			break;

		std::string url = json.substr(q1 + 1, q2 - q1 - 1);
		if (url.find(mustContain) != std::string::npos && 
			url.size() >= mustEndWith.size() && 
			url.compare(url.size() - mustEndWith.size(), mustEndWith.size(), mustEndWith) == 0)
		{
			return url;
		}
		pos = q2 + 1;
	}
	return {};
}

// Download a file via WinHTTP in 64KB chunks while updating `download->items[itemIndex]` live! :D
static bool downloadFileWithProgress(SetupDownloadState* download, int itemIndex,
									 const std::string& url, const filesystem::path& outPath,
									 std::string& outError)
{
	HttpHandles http;
	if (!openHttpGetRequest(url, http, outError))
		return false;

	Uint64 totalBytes = 0;
	wchar_t lenBuf[64]{};
	DWORD lenSize = sizeof(lenBuf);
	if (WinHttpQueryHeaders(http.request, WINHTTP_QUERY_CONTENT_LENGTH,
							WINHTTP_HEADER_NAME_BY_INDEX, lenBuf, &lenSize, WINHTTP_NO_HEADER_INDEX))
	{
		totalBytes = std::wcstoull(lenBuf, nullptr, 10);
	}

	std::ofstream outFile(outPath, std::ios::binary);
	if (!outFile)
	{
		outError = "Cannot create file in Compilers+Libraries! Check permissions or disk space :o";
		return false;
	}

	std::vector<char> buffer(65536);
	Uint64 downloaded = 0;

	while (true)
	{
		{
			MutexGuard lock(download->mutex);
			if (download->cancelRequested)
			{
				outFile.close();
				std::error_code errorCode;
				filesystem::remove(outPath, errorCode);
				outError = "Download cancelled";
				return false;
			}
		}

		DWORD bytesRead = 0;
		if (!WinHttpReadData(http.request, buffer.data(), DWORD(buffer.size()), &bytesRead))
		{
			outError = translateWinHttpError(GetLastError(), 0);
			return false;
		}

		if (bytesRead == 0)
			break; // Finished downloading :D

		outFile.write(buffer.data(), bytesRead);
		if (!outFile)
		{
			outError = "Disk write failed while saving download! Check free disk space :o";
			return false;
		}

		downloaded += bytesRead;

		{
			MutexGuard lock(download->mutex);
			if (itemIndex >= 0 && itemIndex < int(download->items.size()))
			{
				download->items[itemIndex].phase = "Downloading";
				download->items[itemIndex].bytesDone = downloaded;
				download->items[itemIndex].bytesTotal = totalBytes;
				if (totalBytes > 0)
					download->items[itemIndex].progress = std::min(1.0f, float(double(downloaded) / double(totalBytes)));
			}
		}
	}

	outFile.close();

	if (totalBytes > 0 && downloaded < totalBytes	)
	{
		outError = "Download interruped before finishing! Please check your Internet :3";
		return false;
	}

	return true;
}

// Trim optional w64devkit tools (GDB, Vim, CMake, Ninja)
// Reducing size from ~619 MB down to ~177-214 MB while keeping full C++20 + Win32 + DirectX + OpenGL + Raylib!
static void trimUnusedW64DevkitTools(const filesystem::path&)
{
	ToolchainPaths toolChain = locateToolchain();
	if (toolChain.gppExe.empty())
		return;

	filesystem::path devkitRoot = toolChain.gppExe.parent_path().parent_path();
	filesystem::path binDir = devkitRoot / "bin";
	filesystem::path libDir = devkitRoot / "lib";
	filesystem::path incDir = devkitRoot / "include";
	std::error_code errorCode;

	// Remove 32-bit target libs, manual/cmake/nsis docs, and source patches (~135 MB saved)
	filesystem::remove_all(devkitRoot / "lib32", errorCode);
	filesystem::remove_all(devkitRoot / "share", errorCode);
	filesystem::remove_all(devkitRoot / "src", errorCode);
	filesystem::remove_all(devkitRoot / "etc", errorCode);

	// Whitelist only the exact bin/ tools g++.exe + Raylib + icons actually needed (~70 MB saved)
	auto isNeededBin = [](const std::string& name) {
		return name == "g++.exe" || name == "as.exe" || name == "ld.exe" || name == "ar.exe" || 
			   name == "ranlib.exe" || name == "strip.exe" || name == "windres.exe";
		};
	for (const auto& entry : filesystem::directory_iterator(binDir, errorCode))
	{
		if (!isNeededBin(entry.path().filename().string()))
			filesystem::remove(entry.path(), errorCode);
	}

	// Remove Fortran, 32-bit multilib, and legacy C++ headers inside GCC version folders (~46 MB + ~25 MB saved)
	auto trimGccSubdirs = [&](const filesystem::path& gccTargetDir, bool isLibexec) {
		for (const auto& verEntry : filesystem::directory_iterator(gccTargetDir, errorCode))
		{
			if (!verEntry.is_directory(errorCode))
				continue;
			filesystem::path verDir = verEntry.path();
			if (isLibexec)
			{
				filesystem::remove(verDir / "f951.exe", errorCode); // Fortran compiler (38 MB)
				// Remove C compiler, which is not required for C++ with precompiled .a libraries
				filesystem::remove(verDir / "cc1.exe", errorCode); // (37.2 MB)
			}
			else
			{
				filesystem::remove_all(verDir / "32", errorCode);
				filesystem::remove_all(verDir / "finclude", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "x86_64-w64-mingw32" / "32", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "experimental", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "tr1", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "parallel", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "pstl", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "ext" / "pb_ds", errorCode);
				for (const auto& f : filesystem::directory_iterator(verDir, errorCode))
				{
					std::string n = f.path().filename().string();
					if (n.find("gfortran") != std::string::npos || n.find("quadmath") != std::string::npos || n.find("caf_") != std::string::npos)
						filesystem::remove(f.path(), errorCode);
				}
			}
		}
		};
	trimGccSubdirs(libDir / "gcc" / "x86_64-w64-mingw32", false);
	trimGccSubdirs(devkitRoot / "libexec" / "gcc" / "x86_64-w64-mingw32", true);

	// Remove UWP/OneCore, VS2005-2013 CRTs, DirectX 24..46 DLLs, IIS, and driver libs (~83 MB saved)
	auto isBloatLib = [](const std::string& n) {
		return n.rfind("libonecore", 0) == 0 || n.rfind("libwindowscore", 0) == 0
			|| n.rfind("libwindows.", 0) == 0 || n == "libwindowsapp.a" || n == "libnanosrv.a"
			|| n.rfind("libmincore", 0) == 0 || n == "libwsmsvc.a"
			|| n.rfind("libmsvcr80", 0) == 0 || n.rfind("libmsvcr90", 0) == 0
			|| n.rfind("libmsvcr100", 0) == 0 || n.rfind("libmsvcr110", 0) == 0
			|| n.rfind("libmsvcr120", 0) == 0 || n.rfind("libmsvcp", 0) == 0 || n == "libucrtapp.a"
			|| n.rfind("libd3dx9_", 0) == 0 || n.rfind("libd3dx10_", 0) == 0 || n.rfind("libd3dx11_", 0) == 0
			|| (n.rfind("libd3dcompiler_", 0) == 0 && n != "libd3dcompiler_47.a") || n.rfind("libd3dcsx", 0) == 0
			|| n.rfind("libiis", 0) == 0 || n == "libntoskrnl.a" || n == "libbfd.a"
			|| n == "libopcodes.a" || n == "libicu.a" || n == "libfastprox.a";
		};
	for (const auto& entry : filesystem::directory_iterator(libDir, errorCode))
	{
		if (entry.is_regular_file(errorCode) && isBloatLib(entry.path().filename().string()))
			filesystem::remove(entry.path(), errorCode);
	}

	// Remove .idl specs, kernel ddk/, IE mshtml*, and WinRT windows.*.h headers (~46 MB saved)
	filesystem::remove_all(incDir / "ddk", errorCode);
	for (const auto& entry : filesystem::directory_iterator(incDir, errorCode))
	{
		if (!entry.is_regular_file(errorCode))
			continue;
		std::string n = entry.path().filename().string();
		bool isIdl = (n.size() >= 4 && n.compare(n.size() - 4, 4, ".idl") == 0);
		bool isMshtml = (n.rfind("mshtml", 0) == 0 || n.rfind("mshtm", 0) == 0);
		bool isWinRt = (n.rfind("windows.", 0) == 0 && n != "windows.h");
		if (isIdl || isMshtml || isWinRt)
			filesystem::remove(entry.path(), errorCode);
	}
}

static bool extractW64DevkitSfx(const filesystem::path& sfxPath, const filesystem::path& destDir, std::string& outError)
{
	// 7-Zip SFX expects -o"path" (quote after -o, not before -o!), => call CreateProcessW directly!
	std::wstring cmdLine = L"\"" + sfxPath.wstring() + L"\" -y -o\"" + destDir.wstring() + L"\"";
	std::wstring workDir = destDir.wstring();
	
	STARTUPINFOW startupInfo{};
	startupInfo.cb = sizeof(startupInfo);
	startupInfo.dwFlags = STARTF_USESHOWWINDOW;
	startupInfo.wShowWindow = SW_HIDE;

	PROCESS_INFORMATION processInformation{};
	if (!CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, FALSE,
						CREATE_NO_WINDOW, nullptr, workDir.c_str(), &startupInfo, &processInformation))
	{
		outError = "Failed to extract compiler archive (Win32 error " + std::to_string(GetLastError()) + ") :c";
		return false;
	}

	WaitForSingleObject(processInformation.hProcess, INFINITE);
	DWORD exitCode = 1;
	GetExitCodeProcess(processInformation.hProcess, &exitCode);
	CloseHandle(processInformation.hThread);
	CloseHandle(processInformation.hProcess);

	if (exitCode != 0)
	{
		outError = "Compiler extraction failed (exit code " + std::to_string(exitCode) + ")";
		return false;
	}
	return true;
}

static bool extractZipWithWindowsTar(const filesystem::path& zipPath, const filesystem::path& destDir, std::string& outError)
{
	wchar_t sysDir[MAX_PATH]{};
	GetSystemDirectoryW(sysDir, MAX_PATH);
	std::string tarStr = toUtf8(filesystem::path(sysDir) / "tar.exe");
	std::string zipStr = toUtf8(zipPath);
	std::string destStr = toUtf8(destDir);

	const char* arguments[] = { tarStr.c_str(), "-xf", zipStr.c_str(), "-C", destStr.c_str(), nullptr };
	std::string log;
	int exitCode = -1;
	if (!runProcessAndWait(arguments, destStr, nullptr, log, exitCode) || exitCode != 0)
	{
		SDL_Log("tar.exe failed (%d): %s", exitCode, log.c_str());
		outError = "Raylib zip extraction failed (exit code " + std::to_string(exitCode) + ")";
		return false;
	}
	return true;
}

static int SDLCALL downloadWorkerThread(void* userData)
{
	SetupDownloadState* download = static_cast<SetupDownloadState*>(userData);

	bool needCompiler = false;
	bool needRaylib = false;
	{
		MutexGuard lock(download->mutex);
		needCompiler = download->needCompiler;
		needRaylib = download->needRaylib;
	}

	filesystem::path librariesDir = getRootDir() / "Compilers+Libraries";
	std::error_code errorCode;
	filesystem::create_directories(librariesDir, errorCode);
	if (errorCode)
	{
		MutexGuard lock(download->mutex);
		download->errorMessage = "Could not create 'Compilers+Libraries' folder :c";
		return 1;
	}

	int itemIndex = 0;

	// Download & Extract Compiler (w64devkit)
	if (needCompiler)
	{
		std::string compilerUrl, apiJson;
		if (httpGetText("https://api.github.com/repos/skeeto/w64devkit/releases/latest", apiJson))
			compilerUrl = findAssetUrlInGitHubJson(apiJson, "w64devkit-x64-", ".7z.exe");
		if (compilerUrl.empty())
			compilerUrl = kFallbackW64DevkitUrl;

		filesystem::path tempExe = librariesDir / "_w64devkit_download.7z.exe";
		std::string error;

		if (!downloadFileWithProgress(download, itemIndex, compilerUrl, tempExe, error))
		{
			MutexGuard lock(download->mutex);
			download->errorMessage = error;
			return 1;
		}

		{
			MutexGuard lock(download->mutex);
			download->items[itemIndex].phase = "Extracting...";
			download->items[itemIndex].progress = 1.0f;
		}

		if (!extractW64DevkitSfx(tempExe, librariesDir, error))
		{
			filesystem::remove(tempExe, errorCode);
			MutexGuard lock(download->mutex);
			download->errorMessage = error;
			return 1;
		}
		filesystem::remove(tempExe, errorCode);

		{
			MutexGuard lock(download->mutex);
			download->items[itemIndex].phase = "Trimming unused tools...";
		}
		trimUnusedW64DevkitTools(librariesDir);
		
		{
			MutexGuard lock(download->mutex);
			download->items[itemIndex].phase = "Done! :D";
		}

		itemIndex++;
	}

	// Download & Extract Raylib
	if (needRaylib)
	{
		std::string raylibUrl, apiJson;
		if (httpGetText("https://api.github.com/repos/raysan5/raylib/releases/latest", apiJson))
			raylibUrl = findAssetUrlInGitHubJson(apiJson, "_win64_mingw-w64", ".zip");
		if (raylibUrl.empty())
			raylibUrl = kFallbackRaylibUrl;

		filesystem::path tempZip = librariesDir / "_raylib_download.zip";
		std::string error;

		if (!downloadFileWithProgress(download, itemIndex, raylibUrl, tempZip, error))
		{
			MutexGuard lock(download->mutex);
			download->errorMessage = error;
			return 1;
		}

		{
			MutexGuard lock(download->mutex);
			download->items[itemIndex].phase = "Extracting...";
			download->items[itemIndex].progress = 1.0f;
		}

		if (!extractZipWithWindowsTar(tempZip, librariesDir, error))
		{
			filesystem::remove(tempZip, errorCode);
			MutexGuard lock(download->mutex);
			download->errorMessage = error;
			return 1;
		}
		filesystem::remove(tempZip, errorCode);

		{
			MutexGuard lock(download->mutex);
			download->items[itemIndex].phase = "Done! :D";
		}
	}

	// Verify everything is ready :D
	ToolchainPaths toolChain = locateToolchain();
	SDL_Log("Verified Compilers+Libraries at: %s (g++=%s, inc=%s, lib=%s)",
			toUtf8(toolChain.librariesDir).c_str(), toUtf8(toolChain.gppExe).c_str(),
			toUtf8(toolChain.raylibIncludeDir).c_str(), toUtf8(toolChain.raylibLibDir).c_str());

	MutexGuard lock(download->mutex);
	if (toolChain.gppExe.empty())
		download->errorMessage = "Download completed, but g++.exe was not found in Compilers+Libraries :c";
	else if (toolChain.raylibIncludeDir.empty() || toolChain.raylibLibDir.empty())
		download->errorMessage = "Download completed, but Raylib files were not found in Compilers+Libraries :c";
	else
		download->finishedSuccess = true;

	return 0;
}

void startToolchainDownload(SetupDownloadState& download)
{
	if (!download.mutex)
		download.mutex = SDL_CreateMutex();

	if (download.workerThread)
	{
		SDL_WaitThread(download.workerThread, nullptr);
		download.workerThread = nullptr;
	}

	{
		MutexGuard lock(download.mutex);
		download.mode = SetupPlaqueMode::Downloading;
		download.cancelRequested = false;
		download.finishedSuccess = false;
		download.errorMessage.clear();
		download.items.clear();
		if (download.needCompiler)
			download.items.push_back({ "Compiler (w64devkit)", "Starting...", 0.0f, 0, 0 });
		if (download.needRaylib)
			download.items.push_back({ "Raylib", "Starting...", 0.0f, 0, 0 });
	}

	download.workerThread = SDL_CreateThread(downloadWorkerThread, "ToolchainDownload", &download);
}

void cancelToolchainDownload(SetupDownloadState& download)
{
	{
		MutexGuard lock(download.mutex);
		download.cancelRequested = true;
	}

	if (download.workerThread)
	{
		SDL_WaitThread(download.workerThread, nullptr);
		download.workerThread = nullptr;
	}

	if (download.mutex)
	{
		MutexGuard lock(download.mutex);
		download.mode = SetupPlaqueMode::None;
		download.items.clear();
		download.errorMessage.clear();
		download.finishedSuccess = false;
	}
	else
	{
		download.mode = SetupPlaqueMode::None;
	}
}

bool pollToolchainDownload(SetupDownloadState& download)
{
	if (!download.mutex || download.mode != SetupPlaqueMode::Downloading)
		return false;

	bool doneSuccess = false, hasError = false, wasCanceled = false;

	{
		MutexGuard lock(download.mutex);
		doneSuccess = download.finishedSuccess;
		hasError = !download.errorMessage.empty();
		wasCanceled = download.cancelRequested;
	}

	if (doneSuccess || hasError || wasCanceled)
	{
		if (download.workerThread)
		{
			SDL_WaitThread(download.workerThread, nullptr);
			download.workerThread = nullptr;
		}

		MutexGuard lock(download.mutex);
		if (doneSuccess)
		{
			download.mode = SetupPlaqueMode::None;
			download.finishedSuccess = false;
		}
		else if (wasCanceled)
		{
			download.mode = SetupPlaqueMode::None;
			download.cancelRequested = false;
		}
		else if (hasError)
		{
			download.mode = SetupPlaqueMode::Error;
		}

		return doneSuccess;
	}

	return false;
}

#pragma endregion

#pragma region Build & Launch

BuildResult buildAndRunCpp(const std::string& cppSource, SDL_Process*& runningGameProcess)
{
	// Find compiler & precompiled Raylib inside toolchain/
	ToolchainPaths toolchain = locateToolchain();
	if (toolchain.librariesDir.empty())
		return { false, "Missing 'Compilers+Libraries/' folder! :o", "" };
	if (toolchain.gppExe.empty())
		return { false, "Couldn't find g++.exe inside 'Compilers+Libraries' :c", "" };
	if (toolchain.raylibIncludeDir.empty() || toolchain.raylibLibDir.empty())
		return { false, "Couldn't find raylib.h or libraylib.a inside 'Compilers+Libraries' :c", "" };

	// If a previous game.exe is still running, close it, so Windows lets overwrite it :3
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

	// Create "Your Project/" and write main.cpp
	filesystem::path projectDir = toolchain.librariesDir.parent_path() / "Your Project";
	std::error_code errorCode;
	filesystem::create_directories(projectDir, errorCode);

	filesystem::path mainCppPath = projectDir / "main.cpp";
	filesystem::path gameExePath = projectDir / "Game.exe";

	// These funny braces are actuallu important for g++ to work properly :D
	{
		std::ofstream outFile(mainCppPath, std::ios::binary);
		if (!outFile)
			return { false, "Failed to write Your Project/main.cpp :c", "" };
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
		"-mwindows",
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

	std::string compileLog;
	int exitCode = -1;
	bool started = runProcessAndWait(compileArgs, projectDirStr, environment, compileLog, exitCode);
	if (environment)
		SDL_DestroyEnvironment(environment);

	if (!started)
		return { false, std::string("Failed to start g++: ") + SDL_GetError(), "" };

	if (exitCode != 0)
	{
		SDL_Log("CuteeBlocks! compile failed (exit %d):\n%s", exitCode, compileLog.c_str());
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
		return { false, std::string("Compiled succesfully!... but.. failed to launch Game.exe: ") + SDL_GetError(), compileLog };

	return { true, "Compiled and launched Game.exe! :D", compileLog };
}

#pragma endregion