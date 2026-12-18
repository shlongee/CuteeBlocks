// Compiler_Windows.cpp : Generic Windows toolchain locator, background SDK downloader, g++ builder & runner

#include "Compiler.h"
#include "CuteeUtils.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#define WIN32_LEAN_AND_MEAN // Reduce build times :>
#define NOMINMAX            // Stop <windows.h> from defining min and max macros
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

namespace filesystem = std::filesystem;

static const char* kFallbackW64DevkitUrl = "https://github.com/skeeto/w64devkit/releases/download/v2.12.0/w64devkit-x64-2.12.0.7z.exe";

#pragma region RAII + Subprocess + HTTP

// Automatically locks a mutex on creation and unlocks it when leaving its { } scope
struct MutexGuard
{
	SDL_Mutex* mutex;
	explicit MutexGuard(SDL_Mutex* m) : mutex(m) { if (mutex) SDL_LockMutex(mutex); }
	~MutexGuard() { if (mutex) SDL_UnlockMutex(mutex); }
};

static std::wstring utf8ToWide(const std::string& string)
{
	if (string.empty())
		return {};
	int needed = MultiByteToWideChar(CP_UTF8, 0, string.c_str(), int(string.size()), nullptr, 0);
	std::wstring out(needed, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, string.c_str(), int(string.size()), out.data(), needed);
	return out;
}

static std::string wideToUtf8(const std::wstring& wideString)
{
	if (wideString.empty())
		return {};
	int needed = WideCharToMultiByte(CP_UTF8, 0, wideString.c_str(), int(wideString.size()), nullptr, 0, nullptr, nullptr);
	std::string out(needed, '\0');
	WideCharToMultiByte(CP_UTF8, 0, wideString.c_str(), int(wideString.size()), out.data(), needed, nullptr, nullptr);
	return out;
}

static void removePaths(const std::vector<filesystem::path>& paths)
{
	std::error_code errorCode;
	for (const filesystem::path& p : paths)
		filesystem::remove(p, errorCode);
}

static bool endsWith(const std::string& text, const std::string& suffix)
{
	return text.size() >= suffix.size() &&
		text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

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

// RAII wrapper around WinHTTP handles so nothing leaks on early returns
struct HttpHandles
{
	HINTERNET session = nullptr;
	HINTERNET connect = nullptr;
	HINTERNET request = nullptr;
	DWORD httpStatus = 0;
	DWORD winError = 0;

	~HttpHandles()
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

#pragma region Generic Toolchain & SDK Locator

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

static filesystem::path getRootDir()
{
	filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
	filesystem::path existing = findDirInParents(exeDir, "Compilers+Libraries");
	if (!existing.empty())
		return existing.parent_path();

	return findAppRootDir();
}

struct LocatedSdk
{
	std::string id;
	filesystem::path includeDir;
	filesystem::path libDir;
};

struct ToolchainPaths
{
	filesystem::path librariesDir; // "Compilers+Libraries"
	filesystem::path gppExe;
	std::vector<LocatedSdk> sdks;
};

static bool isSdkComplete(const LocatedSdk& loc, const SdkSpec& spec)
{
	return !loc.includeDir.empty() && (spec.verifyLib.empty() || !loc.libDir.empty());
}

// Search inside `Compilers+Libraries/` (max 4 folders deep) for g++.exe and every requested SDK
static ToolchainPaths locateToolchain(const std::vector<SdkSpec>& requestedSdks)
{
	ToolchainPaths paths;
	paths.sdks.resize(requestedSdks.size());
	for (size_t i = 0; i < requestedSdks.size(); i++)
		paths.sdks[i].id = requestedSdks[i].id;

	paths.librariesDir = findDirInParents(fromUtf8(SDL_GetBasePath()), "Compilers+Libraries");
	if (paths.librariesDir.empty())
	{
		std::error_code errorCode;
		paths.librariesDir = findDirInParents(filesystem::current_path(errorCode), "Compilers+Libraries");
	}

	if (paths.librariesDir.empty())
		return paths;

	auto allFound = [&]() {
		if (paths.gppExe.empty())
			return false;
		for (size_t i = 0; i < requestedSdks.size(); i++)
		{
			if (!isSdkComplete(paths.sdks[i], requestedSdks[i]))
				return false;
		}
		return true;
		};

	std::error_code errorCode;
	for (auto it = filesystem::recursive_directory_iterator(
		paths.librariesDir, filesystem::directory_options::skip_permission_denied, errorCode);
		it != filesystem::recursive_directory_iterator();
		it.increment(errorCode))
	{
		if (it.depth() > 4)
		{
			it.disable_recursion_pending();
			continue;
		}

		if (!it->is_regular_file(errorCode))
			continue;

		filesystem::path path = it->path();
		std::string name = path.filename().string();
		std::string parentName = path.parent_path().filename().string();

		if (paths.gppExe.empty() && name == "g++.exe" && parentName == "bin")
		{
			std::string grandParent = path.parent_path().parent_path().filename().string();
			if (grandParent.find("mingw32") == std::string::npos)
				paths.gppExe = path;
		}

		for (size_t i = 0; i < requestedSdks.size(); i++)
		{
			const SdkSpec& spec = requestedSdks[i];
			LocatedSdk& loc = paths.sdks[i];

			if (loc.includeDir.empty() && !spec.verifyHeader.empty() && name == spec.verifyHeader)
				loc.includeDir = path.parent_path();
			else if (loc.libDir.empty() && !spec.verifyLib.empty() && name == spec.verifyLib)
				loc.libDir = path.parent_path();
		}

		if (allFound())
			break;
	}

	return paths;
}

ToolchainStatus checkToolchainStatus(const std::vector<SdkSpec>& requiredSdks)
{
	ToolchainPaths toolChain = locateToolchain(requiredSdks);
	ToolchainStatus status;
	status.folderExists = !toolChain.librariesDir.empty();
	status.hasCompiler = !toolChain.gppExe.empty();

	for (size_t i = 0; i < requiredSdks.size(); i++)
	{
		if (!isSdkComplete(toolChain.sdks[i], requiredSdks[i]))
			status.missingSdks.push_back(requiredSdks[i]);
	}
	return status;
}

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
		{
			size_t mainPos = line.find("main.cpp:");
			if (mainPos != std::string::npos)
			{
				size_t lineStart = mainPos + 9;
				size_t colonPos = line.find(':', lineStart);
				std::string lineNumStr = (colonPos != std::string::npos) ? line.substr(lineStart, colonPos - lineStart) : "";
				size_t errPos = line.find("error:", mainPos);
				if (!lineNumStr.empty() && errPos != std::string::npos)
					return "Line " + lineNumStr + ": " + line.substr(errPos);
			}
			return line;
		}
	}

	return firstNonEmpty.empty() ? "Compile failed... Check Output log :c" : firstNonEmpty;
}

#pragma endregion

#pragma region Auto-Download & Extraction

static bool resolveLatestGithubTag(const std::string& repoReleasesLatestUrl, std::string& outTag)
{
	HttpHandles http;
	std::string error;
	if (!openHttpGetRequest(repoReleasesLatestUrl, http, error))
		return false;

	DWORD urlBytes = 0;
	WinHttpQueryOption(http.request, WINHTTP_OPTION_URL, nullptr, &urlBytes);
	if (urlBytes == 0)
		return false;

	std::wstring wideFinal(urlBytes / sizeof(wchar_t), L'\0');
	if (!WinHttpQueryOption(http.request, WINHTTP_OPTION_URL, wideFinal.data(), &urlBytes))
		return false;

	while (!wideFinal.empty() && wideFinal.back() == L'\0')
		wideFinal.pop_back();

	std::string finalUrl = wideToUtf8(wideFinal);
	const std::string marker = "/releases/tag/";
	size_t pos = finalUrl.rfind(marker);
	if (pos == std::string::npos)
		return false;

	outTag = finalUrl.substr(pos + marker.size());
	return !outTag.empty();
}

static std::string buildUrlFromPattern(std::string pattern, const std::string& tag)
{
	std::string ver = (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) ? tag.substr(1) : tag;

	auto replaceAll = [](std::string& str, const std::string& from, const std::string& to) {
		size_t pos = 0;
		while ((pos = str.find(from, pos)) != std::string::npos)
		{
			str.replace(pos, from.size(), to);
			pos += to.size();
		}
		};

	replaceAll(pattern, "{tag}", tag);
	replaceAll(pattern, "{ver}", ver);
	return pattern;
}

static bool httpGetText(const std::string& url, std::string& outText)
{
	HttpHandles http;
	std::string error;
	if (!openHttpGetRequest(url, http, error))
		return false;

	char buffer[8192]{};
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
		if (url.find(mustContain) != std::string::npos && endsWith(url, mustEndWith))
			return url;

		pos = q2 + 1;
	}
	return {};
}

static bool downloadFileWithProgress(SetupDownloadState* download, int itemIndex, const std::string& url,
	const filesystem::path& outPath, std::string& outError)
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
			break;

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

	if (totalBytes > 0 && downloaded < totalBytes)
	{
		outError = "Download interrupted before finishing... Please check your Internet :3";
		return false;
	}

	return true;
}

static bool downloadGithubReleaseAsset(SetupDownloadState* download, int itemIndex,
	const std::string& redirectAssetUrl,
	const std::string& apiLatestUrl,
	const std::string& mustContain,
	const std::string& mustEndWith,
	const std::string& fallbackUrl,
	const filesystem::path& outPath,
	std::string& outError)
{
	auto isCancelled = [&]() {
		MutexGuard lock(download->mutex);
		return download->cancelRequested;
		};

	if (!redirectAssetUrl.empty() && downloadFileWithProgress(download, itemIndex, redirectAssetUrl, outPath, outError))
		return true;
	if (isCancelled())
		return false;

	std::string apiJson, apiAssetUrl;
	if (!apiLatestUrl.empty() && httpGetText(apiLatestUrl, apiJson))
		apiAssetUrl = findAssetUrlInGitHubJson(apiJson, mustContain, mustEndWith);

	if (!apiAssetUrl.empty() && apiAssetUrl != redirectAssetUrl &&
		downloadFileWithProgress(download, itemIndex, apiAssetUrl, outPath, outError))
		return true;
	if (isCancelled())
		return false;

	if (!fallbackUrl.empty() && fallbackUrl != redirectAssetUrl && fallbackUrl != apiAssetUrl)
		return downloadFileWithProgress(download, itemIndex, fallbackUrl, outPath, outError);

	return false;
}

// Trim optional w64devkit tools while keeping full C++20 + Win32 + DirectX + OpenGL + precompiled .a support
static void trimUnusedW64DevkitTools()
{
	ToolchainPaths toolChain = locateToolchain({});
	if (toolChain.gppExe.empty())
		return;

	filesystem::path devkitRoot = toolChain.gppExe.parent_path().parent_path();
	filesystem::path binDir = devkitRoot / "bin";
	filesystem::path libDir = devkitRoot / "lib";
	filesystem::path incDir = devkitRoot / "include";
	std::error_code errorCode;

	filesystem::remove_all(devkitRoot / "lib32", errorCode);
	filesystem::remove_all(devkitRoot / "share", errorCode);
	filesystem::remove_all(devkitRoot / "src", errorCode);
	filesystem::remove_all(devkitRoot / "etc", errorCode);

	auto isNeededBin = [](const std::string& name) {
		return name == "g++.exe" || name == "as.exe" || name == "ld.exe" || name == "ar.exe" ||
			name == "ranlib.exe" || name == "strip.exe" || name == "windres.exe";
		};
	std::vector<filesystem::path> toRemove;
	for (const auto& entry : filesystem::directory_iterator(binDir, errorCode))
	{
		if (!isNeededBin(entry.path().filename().string()))
			toRemove.push_back(entry.path());
	}
	removePaths(toRemove);

	auto trimGccSubdirs = [&](const filesystem::path& gccTargetDir, bool isLibexec) {
		for (const auto& verEntry : filesystem::directory_iterator(gccTargetDir, errorCode))
		{
			if (!verEntry.is_directory(errorCode))
				continue;
			filesystem::path verDir = verEntry.path();
			if (isLibexec)
			{
				filesystem::remove(verDir / "f951.exe", errorCode); // Fortran compiler
				filesystem::remove(verDir / "cc1.exe", errorCode);  // C compiler (can be kept if pure .c files are ever compiled)
			}
			else
			{
				filesystem::remove_all(verDir / "32", errorCode);
				filesystem::remove_all(verDir / "finclude", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "x86_64-w64-mingw32" / "32", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "experimental", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "parallel", errorCode);
				filesystem::remove_all(verDir / "include" / "c++" / "ext" / "pb_ds", errorCode);

				std::vector<filesystem::path> gccBloat;
				for (const auto& f : filesystem::directory_iterator(verDir, errorCode))
				{
					std::string n = f.path().filename().string();
					if (n.find("gfortran") != std::string::npos || n.find("quadmath") != std::string::npos || n.find("caf_") != std::string::npos)
						gccBloat.push_back(f.path());
				}
				removePaths(gccBloat);
			}
		}
		};
	trimGccSubdirs(libDir / "gcc" / "x86_64-w64-mingw32", false);
	trimGccSubdirs(devkitRoot / "libexec" / "gcc" / "x86_64-w64-mingw32", true);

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
	toRemove.clear();
	for (const auto& entry : filesystem::directory_iterator(libDir, errorCode))
	{
		if (entry.is_regular_file(errorCode) && isBloatLib(entry.path().filename().string()))
			toRemove.push_back(entry.path());
	}
	removePaths(toRemove);

	filesystem::remove_all(incDir / "ddk", errorCode);
	toRemove.clear();
	for (const auto& entry : filesystem::directory_iterator(incDir, errorCode))
	{
		if (!entry.is_regular_file(errorCode))
			continue;
		std::string n = entry.path().filename().string();
		bool isIdl = endsWith(n, ".idl");
		bool isMshtml = (n.rfind("mshtml", 0) == 0 || n.rfind("mshtm", 0) == 0);
		bool isWinRt = (n.rfind("windows.", 0) == 0 && n != "windows.h");
		if (isIdl || isMshtml || isWinRt)
			toRemove.push_back(entry.path());
	}
	removePaths(toRemove);
}

static bool extractSelfExtracting7z(const filesystem::path& sfxPath, const filesystem::path& destDir,
	const std::string& label, std::string& outError)
{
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
		outError = "Failed to extract " + label + " (Win32 error " + std::to_string(GetLastError()) + ") :c";
		return false;
	}

	WaitForSingleObject(processInformation.hProcess, INFINITE);
	DWORD exitCode = 1;
	GetExitCodeProcess(processInformation.hProcess, &exitCode);
	CloseHandle(processInformation.hThread);
	CloseHandle(processInformation.hProcess);

	if (exitCode != 0)
	{
		outError = label + " extraction failed (exit code " + std::to_string(exitCode) + ")";
		return false;
	}
	return true;
}

static bool extractArchiveWithWindowsTar(const filesystem::path& archivePath, const filesystem::path& destDir,
	const std::string& label, std::string& outError)
{
	wchar_t sysDir[MAX_PATH]{};
	GetSystemDirectoryW(sysDir, MAX_PATH);
	std::string tarStr = toUtf8(filesystem::path(sysDir) / "tar.exe");
	std::string archiveStr = toUtf8(archivePath);
	std::string destStr = toUtf8(destDir);

	const char* arguments[] = { tarStr.c_str(), "-xf", archiveStr.c_str(), "-C", destStr.c_str(), nullptr };
	std::string log;
	int exitCode = -1;
	if (!runProcessAndWait(arguments, destStr, nullptr, log, exitCode) || exitCode != 0)
	{
		SDL_Log("tar.exe failed (%d): %s", exitCode, log.c_str());
		outError = label + " archive extraction failed (exit code " + std::to_string(exitCode) + ")";
		return false;
	}
	return true;
}

static int SDLCALL downloadWorkerThread(void* userData)
{
	SetupDownloadState* download = static_cast<SetupDownloadState*>(userData);

	bool needCompiler = false;
	std::vector<SdkSpec> missingSdks;
	{
		MutexGuard lock(download->mutex);
		needCompiler = download->needCompiler;
		missingSdks = download->missingSdks;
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

	// 1. Download & Extract Compiler (w64devkit)
	if (needCompiler)
	{
		std::string tag, redirectAssetUrl;
		if (resolveLatestGithubTag("https://github.com/skeeto/w64devkit/releases/latest", tag))
			redirectAssetUrl = buildUrlFromPattern("https://github.com/skeeto/w64devkit/releases/download/{tag}/w64devkit-x64-{ver}.7z.exe", tag);

		filesystem::path tempExe = librariesDir / "_w64devkit_download.7z.exe";
		std::string error;

		if (!downloadGithubReleaseAsset(
			download, itemIndex, redirectAssetUrl,
			"https://api.github.com/repos/skeeto/w64devkit/releases/latest",
			"w64devkit-x64-", ".7z.exe", kFallbackW64DevkitUrl, tempExe, error))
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

		if (!extractSelfExtracting7z(tempExe, librariesDir, "Compiler", error))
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
		trimUnusedW64DevkitTools();

		{
			MutexGuard lock(download->mutex);
			download->items[itemIndex].phase = "Done! :D";
		}

		itemIndex++;
	}

	// 2. Download & Extract every missing pack SDK generically
	for (const SdkSpec& sdk : missingSdks)
	{
		std::string redirectAssetUrl;
		std::string apiLatestUrl;
		if (!sdk.githubRepo.empty())
		{
			std::string releasesUrl = "https://github.com/" + sdk.githubRepo + "/releases/latest";
			apiLatestUrl = "https://api.github.com/repos/" + sdk.githubRepo + "/releases/latest";

			std::string tag;
			if (!sdk.urlPattern.empty() && resolveLatestGithubTag(releasesUrl, tag))
				redirectAssetUrl = buildUrlFromPattern(sdk.urlPattern, tag);
		}

		std::string ext = sdk.assetExt.empty() ? ".zip" : sdk.assetExt;
		filesystem::path tempArchive = librariesDir / ("_sdk_" + sdk.id + ext);
		std::string error;

		if (!downloadGithubReleaseAsset(
			download, itemIndex, redirectAssetUrl, apiLatestUrl,
			sdk.assetContains, ext, sdk.fallbackUrl, tempArchive, error))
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

		bool extracted = endsWith(ext, ".exe")
			? extractSelfExtracting7z(tempArchive, librariesDir, sdk.displayName, error)
			: extractArchiveWithWindowsTar(tempArchive, librariesDir, sdk.displayName, error);

		filesystem::remove(tempArchive, errorCode);
		if (!extracted)
		{
			MutexGuard lock(download->mutex);
			download->errorMessage = error;
			return 1;
		}

		{
			MutexGuard lock(download->mutex);
			download->items[itemIndex].phase = "Done! :D";
		}

		itemIndex++;
	}

	// 3. Verify g++ and every downloaded SDK landed cleanly inside Compilers+Libraries
	ToolchainPaths toolChain = locateToolchain(missingSdks);

	MutexGuard lock(download->mutex);
	if (needCompiler && toolChain.gppExe.empty())
	{
		download->errorMessage = "Download completed, but g++.exe was not found in Compilers+Libraries :c";
		return 1;
	}

	for (size_t i = 0; i < missingSdks.size(); i++)
	{
		if (!isSdkComplete(toolChain.sdks[i], missingSdks[i]))
		{
			download->errorMessage = "Download completed, but " + missingSdks[i].displayName + " files were not found in Compilers+Libraries :c";
			return 1;
		}
	}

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
		for (const SdkSpec& sdk : download.missingSdks)
			download.items.push_back({ sdk.displayName, "Starting...", 0.0f, 0, 0 });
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

#pragma region Build, Launch & Game Folder

BuildResult buildAndRunCpp(const BuildConfig& config, SDL_Process*& runningGameProcess)
{
	ToolchainPaths toolchain = locateToolchain(config.requiredSdks);
	if (toolchain.librariesDir.empty())
		return { false, "Missing 'Compilers+Libraries/' folder! :o", "" };
	if (toolchain.gppExe.empty())
		return { false, "Couldn't find g++.exe inside 'Compilers+Libraries' :c", "" };

	for (size_t i = 0; i < config.requiredSdks.size(); i++)
	{
		if (!isSdkComplete(toolchain.sdks[i], config.requiredSdks[i]))
			return { false, "Couldn't find " + config.requiredSdks[i].displayName + " inside 'Compilers+Libraries' :c", "" };
	}

	// If a previous Game.exe is still running, close it so g++ can overwrite the .exe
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

	filesystem::path projectDir = toolchain.librariesDir.parent_path() / "Your Project";
	std::error_code errorCode;
	filesystem::create_directories(projectDir, errorCode);

	filesystem::path mainCppPath = projectDir / "main.cpp";
	filesystem::path gameExePath = projectDir / "Game.exe";

	// Write any helper headers/files requested by active packs (restricted cleanly inside Your Project/)
	for (const HelperFileSpec& hf : config.helperFiles)
	{
		filesystem::path safeName = fromUtf8(hf.filename.c_str()).filename();
		if (safeName.empty())
			continue;

		std::ofstream helperFile(projectDir / safeName, std::ios::binary);
		if (!helperFile)
			return { false, "Failed to write Your Project/" + toUtf8(safeName) + " :c", "" };
		helperFile << hf.content;
	}

	{
		std::ofstream outFile(mainCppPath, std::ios::binary);
		if (!outFile)
			return { false, "Failed to write Your Project/main.cpp :c", "" };
		outFile << config.cppSource;
	}

	std::string gppStr = toUtf8(toolchain.gppExe);
	std::string mainCppStr = toUtf8(mainCppPath);
	std::string gameExeStr = toUtf8(gameExePath);
	std::string projectDirStr = toUtf8(projectDir);

	// Keep flag strings alive in ownedSdkFlags so pointers inside compileArgs stay valid
	std::vector<std::string> ownedSdkFlags;
	auto pushUniqueFlag = [&](const std::string& flag) {
		if (std::find(ownedSdkFlags.begin(), ownedSdkFlags.end(), flag) == ownedSdkFlags.end())
			ownedSdkFlags.push_back(flag);
		};

	for (const LocatedSdk& loc : toolchain.sdks)
	{
		if (!loc.includeDir.empty())
			pushUniqueFlag("-I" + toUtf8(loc.includeDir));
		if (!loc.libDir.empty())
			pushUniqueFlag("-L" + toUtf8(loc.libDir));
	}

	std::vector<const char*> compileArgs;
	compileArgs.push_back(gppStr.c_str());
	compileArgs.push_back(mainCppStr.c_str());
	compileArgs.push_back("-std=c++20");
	compileArgs.push_back("-O2");

	for (const std::string& flag : ownedSdkFlags)
		compileArgs.push_back(flag.c_str());

	for (const std::string& flag : config.linkFlags)
		compileArgs.push_back(flag.c_str());

	compileArgs.push_back("-static");
	if (config.windowedApp)
		compileArgs.push_back("-mwindows");
	compileArgs.push_back("-o");
	compileArgs.push_back(gameExeStr.c_str());
	compileArgs.push_back(nullptr);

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
	bool started = runProcessAndWait(compileArgs.data(), projectDirStr, environment, compileLog, exitCode);
	if (environment)
		SDL_DestroyEnvironment(environment);

	if (!started)
		return { false, std::string("Failed to start g++: ") + SDL_GetError(), "" };

	if (exitCode != 0)
	{
		SDL_Log("CuteeBlocks! compile failed (exit %d):\n%s", exitCode, compileLog.c_str());
		return { false, extractShortError(compileLog), compileLog };
	}

	// Launch Game.exe asynchronously so both windows run side-by-side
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
		return { false, std::string("Compiled successfully!... but failed to launch Game.exe: ") + SDL_GetError(), compileLog };

	return { true, "Compiled and launched Game.exe! :D", compileLog };
}

void openGameOutputFolder()
{
	ToolchainPaths tc = locateToolchain({});
	filesystem::path baseDir = !tc.librariesDir.empty() ? tc.librariesDir.parent_path() : getRootDir();
	filesystem::path projectDir = baseDir / "Your Project";

	std::error_code errorCode;
	filesystem::create_directories(projectDir, errorCode);

	ShellExecuteW(nullptr, L"open", projectDir.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

#pragma endregion