// Compiler_Windows.cpp : Windows toolchain locator, background SDK downloader, g++ builder & runner

#include "Compiler.h"
#include "CuteeUtils.h"
#include <algorithm>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

static const char* kFallbackW64DevkitUrl =
    "https://github.com/skeeto/w64devkit/releases/download/v2.12.0/w64devkit-x64-2.12.0.7z.exe";

#pragma region RAII, UTF-16 & Subprocess Helpers

struct MutexGuard
{
    SDL_Mutex* mutex = nullptr;
    explicit MutexGuard(SDL_Mutex* targetMutex) : mutex(targetMutex)
    {
        if (mutex)
            SDL_LockMutex(mutex);
    }
    ~MutexGuard()
    {
        if (mutex)
            SDL_UnlockMutex(mutex);
    }
};

static std::wstring utf8ToWide(const std::string& utf8Text)
{
    if (utf8Text.empty())
        return {};
    int neededLength = MultiByteToWideChar(CP_UTF8, 0, utf8Text.c_str(), int(utf8Text.size()), nullptr, 0);
    std::wstring wideText(neededLength, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8Text.c_str(), int(utf8Text.size()), wideText.data(), neededLength);
    return wideText;
}

static std::string wideToUtf8(const std::wstring& wideText)
{
    if (wideText.empty())
        return {};
    int neededLength = WideCharToMultiByte(CP_UTF8, 0, wideText.c_str(), int(wideText.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8Text(neededLength, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wideText.c_str(), int(wideText.size()), utf8Text.data(), neededLength, nullptr, nullptr);
    return utf8Text;
}

static void removePaths(const std::vector<filesystem::path>& paths)
{
    std::error_code errorCode;
    for (const filesystem::path& path : paths)
        filesystem::remove(path, errorCode);
}

static bool runProcessAndWait(const char* const* arguments, const std::string& workingDirectory,
    SDL_Environment* environment, std::string& outLog, int& outExitCode)
{
    SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(arguments));
    if (!workingDirectory.empty())
        SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, workingDirectory.c_str());
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    if (environment)
        SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);

    SDL_Process* process = SDL_CreateProcessWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (!process)
        return false;

    std::size_t outputSize = 0;
    void* rawOutput = SDL_ReadProcess(process, &outputSize, &outExitCode);
    outLog = rawOutput ? std::string(static_cast<const char*>(rawOutput), outputSize) : "";
    if (rawOutput)
        SDL_free(rawOutput);
    SDL_DestroyProcess(process);
    return true;
}

// RAII wrapper around WinHTTP handles so nothing leaks on early returns
struct HttpHandles
{
    HINTERNET session = nullptr;
    HINTERNET connection = nullptr;
    HINTERNET request = nullptr;
    DWORD     httpStatus = 0;
    DWORD     windowsError = 0;

    ~HttpHandles()
    {
        if (request)    WinHttpCloseHandle(request);
        if (connection) WinHttpCloseHandle(connection);
        if (session)    WinHttpCloseHandle(session);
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

static bool openHttpGetRequest(const std::string& url, HttpHandles& outHandles, std::string& outError)
{
    std::wstring wideUrl = utf8ToWide(url);
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    wchar_t hostBuffer[256]{};
    wchar_t pathBuffer[2048]{};
    components.lpszHostName     = hostBuffer;
    components.dwHostNameLength = 256;
    components.lpszUrlPath      = pathBuffer;
    components.dwUrlPathLength  = 2048;

    if (!WinHttpCrackUrl(wideUrl.c_str(), 0, 0, &components))
    {
        outError = "Invalid download URL :c";
        return false;
    }

    outHandles.session = WinHttpOpen(L"CuteeBlocks/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!outHandles.session)
    {
        outHandles.windowsError = GetLastError();
        outError = translateWinHttpError(outHandles.windowsError, 0);
        return false;
    }

    WinHttpSetTimeouts(outHandles.session, 8000, 10000, 10000, 30000);
    outHandles.connection = WinHttpConnect(outHandles.session, hostBuffer, components.nPort, 0);
    DWORD requestFlags = (components.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    outHandles.request = outHandles.connection
        ? WinHttpOpenRequest(outHandles.connection, L"GET", pathBuffer, nullptr,
                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, requestFlags)
        : nullptr;

    if (!outHandles.request ||
        !WinHttpSendRequest(outHandles.request, L"User-Agent: CuteeBlocks/1.0\r\n", -1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(outHandles.request, nullptr))
    {
        outHandles.windowsError = GetLastError();
        outError = translateWinHttpError(outHandles.windowsError, 0);
        return false;
    }

    DWORD statusSize = sizeof(outHandles.httpStatus);
    WinHttpQueryHeaders(outHandles.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &outHandles.httpStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);

    if (outHandles.httpStatus < 200 || outHandles.httpStatus >= 300)
    {
        outError = translateWinHttpError(0, outHandles.httpStatus);
        return false;
    }

    return true;
}

#pragma endregion

#pragma region Generic Toolchain & SDK Locator

static filesystem::path getToolchainRootDir()
{
    filesystem::path existing = findDirectoryInParents(fromUtf8(SDL_GetBasePath()), "Compilers+Libraries");
    return !existing.empty() ? existing.parent_path() : findAppRootDir();
}

struct LocatedSdk
{
    std::string      id;
    filesystem::path includeDir;
    filesystem::path libDir;
};

struct ToolchainPaths
{
    filesystem::path        librariesDir;
    filesystem::path        gppExecutable;
    std::vector<LocatedSdk> sdks;
};

static bool isSdkComplete(const LocatedSdk& located, const SdkSpec& spec)
{
    return !located.includeDir.empty() && (spec.verifyLib.empty() || !located.libDir.empty());
}

static ToolchainPaths locateToolchain(const std::vector<SdkSpec>& requestedSdks)
{
    ToolchainPaths paths;
    paths.sdks.resize(requestedSdks.size());
    for (std::size_t index = 0; index < requestedSdks.size(); index++)
        paths.sdks[index].id = requestedSdks[index].id;

    paths.librariesDir = findDirectoryInParents(fromUtf8(SDL_GetBasePath()), "Compilers+Libraries");
    if (paths.librariesDir.empty())
    {
        std::error_code errorCode;
        paths.librariesDir = findDirectoryInParents(filesystem::current_path(errorCode), "Compilers+Libraries");
    }
    if (paths.librariesDir.empty())
        return paths;

    auto allFound = [&]() {
        if (paths.gppExecutable.empty())
            return false;
        for (std::size_t index = 0; index < requestedSdks.size(); index++)
        {
            if (!isSdkComplete(paths.sdks[index], requestedSdks[index]))
                return false;
        }
        return true;
    };

    std::error_code errorCode;
    for (auto iterator = filesystem::recursive_directory_iterator(
             paths.librariesDir, filesystem::directory_options::skip_permission_denied, errorCode);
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

        filesystem::path entryPath = iterator->path();
        std::string filename       = toUtf8(entryPath.filename());
        std::string parentName     = toUtf8(entryPath.parent_path().filename());

        if (paths.gppExecutable.empty() && filename == "g++.exe" && parentName == "bin")
        {
            std::string grandParentName = toUtf8(entryPath.parent_path().parent_path().filename());
            if (grandParentName.find("mingw32") == std::string::npos)
                paths.gppExecutable = entryPath;
        }

        for (std::size_t index = 0; index < requestedSdks.size(); index++)
        {
            const SdkSpec& spec = requestedSdks[index];
            LocatedSdk& located = paths.sdks[index];
            if (located.includeDir.empty() && !spec.verifyHeader.empty() && filename == spec.verifyHeader)
                located.includeDir = entryPath.parent_path();
            else if (located.libDir.empty() && !spec.verifyLib.empty() && filename == spec.verifyLib)
                located.libDir = entryPath.parent_path();
        }

        if (allFound())
            break;
    }

    return paths;
}

ToolchainStatus checkToolchainStatus(const std::vector<SdkSpec>& requiredSdks)
{
    ToolchainPaths toolchain = locateToolchain(requiredSdks);
    ToolchainStatus status;
    status.folderExists = !toolchain.librariesDir.empty();
    status.hasCompiler  = !toolchain.gppExecutable.empty();

    for (std::size_t index = 0; index < requiredSdks.size(); index++)
    {
        if (!isSdkComplete(toolchain.sdks[index], requiredSdks[index]))
            status.missingSdks.push_back(requiredSdks[index]);
    }
    return status;
}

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
            std::size_t mainPos = line.find("main.cpp:");
            if (mainPos != std::string::npos)
            {
                std::size_t lineStart  = mainPos + 9;
                std::size_t colonPos   = line.find(':', lineStart);
                std::string lineNumber = (colonPos != std::string::npos) ? line.substr(lineStart, colonPos - lineStart) : "";
                std::size_t errorPos   = line.find("error:", mainPos);
                if (!lineNumber.empty() && errorPos != std::string::npos)
                    return "Line " + lineNumber + ": " + line.substr(errorPos);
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

    DWORD urlByteCount = 0;
    WinHttpQueryOption(http.request, WINHTTP_OPTION_URL, nullptr, &urlByteCount);
    if (urlByteCount == 0)
        return false;

    std::wstring wideFinalUrl(urlByteCount / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryOption(http.request, WINHTTP_OPTION_URL, wideFinalUrl.data(), &urlByteCount))
        return false;

    while (!wideFinalUrl.empty() && wideFinalUrl.back() == L'\0')
        wideFinalUrl.pop_back();

    std::string finalUrl = wideToUtf8(wideFinalUrl);
    const std::string marker = "/releases/tag/";
    std::size_t markerPos = finalUrl.rfind(marker);
    if (markerPos == std::string::npos)
        return false;

    std::string tag = finalUrl.substr(markerPos + marker.size());
    std::size_t trimPos = tag.find_first_of("/?#");
    if (trimPos != std::string::npos)
        tag.resize(trimPos);

    outTag = std::move(tag);
    return !outTag.empty();
}

static std::string buildUrlFromPattern(std::string pattern, const std::string& tag)
{
    std::string version = (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) ? tag.substr(1) : tag;

    auto replaceAll = [](std::string& text, const std::string& from, const std::string& to) {
        std::size_t position = 0;
        while ((position = text.find(from, position)) != std::string::npos)
        {
            text.replace(position, from.size(), to);
            position += to.size();
        }
    };

    replaceAll(pattern, "{tag}", tag);
    replaceAll(pattern, "{ver}", version);
    return pattern;
}

static bool httpGetText(const std::string& url, std::string& outText)
{
    HttpHandles http;
    std::string error;
    if (!openHttpGetRequest(url, http, error))
        return false;

    char buffer[8192]{};
    DWORD bytesRead = 0;
    while (WinHttpReadData(http.request, buffer, sizeof(buffer), &bytesRead) && bytesRead > 0)
        outText.append(buffer, bytesRead);

    return !outText.empty();
}

static std::string findAssetUrlInGitHubJson(const std::string& jsonText,
    const std::string& mustContain, const std::string& mustEndWith)
{
    try
    {
        json document = json::parse(jsonText);
        if (!document.is_object() || !document.contains("assets") || !document["assets"].is_array())
            return {};

        for (const json& asset : document["assets"])
        {
            if (!asset.is_object() || !asset.contains("browser_download_url") || !asset["browser_download_url"].is_string())
                continue;
            std::string url = asset["browser_download_url"].get<std::string>();
            if (url.find(mustContain) != std::string::npos && url.ends_with(mustEndWith))
                return url;
        }
    }
    catch (const std::exception& error)
    {
        SDL_Log("Failed to parse GitHub release JSON: %s", error.what());
    }
    return {};
}

static bool downloadFileWithProgress(SetupDownloadState* download, int itemIndex, const std::string& url,
    const filesystem::path& outputPath, std::string& outError)
{
    HttpHandles http;
    if (!openHttpGetRequest(url, http, outError))
        return false;

    Uint64 totalBytes = 0;
    wchar_t lengthBuffer[64]{};
    DWORD lengthBufferSize = sizeof(lengthBuffer);
    if (WinHttpQueryHeaders(http.request, WINHTTP_QUERY_CONTENT_LENGTH,
                            WINHTTP_HEADER_NAME_BY_INDEX, lengthBuffer, &lengthBufferSize, WINHTTP_NO_HEADER_INDEX))
    {
        totalBytes = std::wcstoull(lengthBuffer, nullptr, 10);
    }

    std::ofstream outputFile(outputPath, std::ios::binary);
    if (!outputFile)
    {
        outError = "Cannot create file in Compilers+Libraries! Check permissions or disk space :o";
        return false;
    }

    auto removePartialFile = [&]() {
        if (outputFile.is_open())
            outputFile.close();
        std::error_code removeError;
        filesystem::remove(outputPath, removeError);
    };

    std::vector<char> buffer(65536);
    Uint64 downloadedBytes = 0;

    while (true)
    {
        {
            MutexGuard lock(download->mutex);
            if (download->cancelRequested)
            {
                removePartialFile();
                outError = "Download cancelled";
                return false;
            }
        }

        DWORD bytesRead = 0;
        if (!WinHttpReadData(http.request, buffer.data(), DWORD(buffer.size()), &bytesRead))
        {
            removePartialFile();
            outError = translateWinHttpError(GetLastError(), 0);
            return false;
        }
        if (bytesRead == 0)
            break;

        outputFile.write(buffer.data(), bytesRead);
        if (!outputFile)
        {
            removePartialFile();
            outError = "Disk write failed while saving download! Check free disk space :o";
            return false;
        }

        downloadedBytes += bytesRead;
        {
            MutexGuard lock(download->mutex);
            if (itemIndex >= 0 && itemIndex < int(download->items.size()))
            {
                download->items[itemIndex].phase      = "Downloading";
                download->items[itemIndex].bytesDone  = downloadedBytes;
                download->items[itemIndex].bytesTotal = totalBytes;
                if (totalBytes > 0)
                    download->items[itemIndex].progress = std::min(1.0f, float(double(downloadedBytes) / double(totalBytes)));
            }
        }
    }

    outputFile.close();
    if (totalBytes > 0 && downloadedBytes < totalBytes)
    {
        removePartialFile();
        outError = "Download interrupted before finishing... Please check your Internet :3";
        return false;
    }
    return true;
}

static bool downloadGithubReleaseAsset(SetupDownloadState* download, int itemIndex,
    const std::string& redirectAssetUrl, const std::string& apiLatestUrl,
    const std::string& mustContain, const std::string& mustEndWith,
    const std::string& fallbackUrl, const filesystem::path& outputPath, std::string& outError)
{
    auto isCancelled = [&]() {
        MutexGuard lock(download->mutex);
        return download->cancelRequested;
    };

    if (!redirectAssetUrl.empty() && downloadFileWithProgress(download, itemIndex, redirectAssetUrl, outputPath, outError))
        return true;
    if (isCancelled())
        return false;

    std::string apiJson;
    std::string apiAssetUrl;
    if (!apiLatestUrl.empty() && httpGetText(apiLatestUrl, apiJson))
        apiAssetUrl = findAssetUrlInGitHubJson(apiJson, mustContain, mustEndWith);

    if (!apiAssetUrl.empty() && apiAssetUrl != redirectAssetUrl &&
        downloadFileWithProgress(download, itemIndex, apiAssetUrl, outputPath, outError))
        return true;
    if (isCancelled())
        return false;

    if (!fallbackUrl.empty() && fallbackUrl != redirectAssetUrl && fallbackUrl != apiAssetUrl)
        return downloadFileWithProgress(download, itemIndex, fallbackUrl, outputPath, outError);

    return false;
}

// Trims optional w64devkit tools while preserving full C++20, Win32, DirectX, OpenGL & static .a linking
static void trimUnusedW64DevkitTools()
{
    ToolchainPaths toolchain = locateToolchain({});
    if (toolchain.gppExecutable.empty())
        return;

    filesystem::path devkitRoot = toolchain.gppExecutable.parent_path().parent_path();
    filesystem::path binDir     = devkitRoot / "bin";
    filesystem::path libDir     = devkitRoot / "lib";
    filesystem::path includeDir = devkitRoot / "include";
    std::error_code errorCode;

    filesystem::remove_all(devkitRoot / "lib32", errorCode);
    filesystem::remove_all(devkitRoot / "share", errorCode);
    filesystem::remove_all(devkitRoot / "src", errorCode);
    filesystem::remove_all(devkitRoot / "etc", errorCode);

    auto isNeededBinary = [](const std::string& name) {
        return name == "g++.exe" || name == "as.exe" || name == "ld.exe" || name == "ar.exe" ||
               name == "ranlib.exe" || name == "strip.exe" || name == "windres.exe";
    };

    std::vector<filesystem::path> toRemove;
    if (filesystem::is_directory(binDir, errorCode))
    {
        for (const auto& entry : filesystem::directory_iterator(binDir, errorCode))
        {
            if (!isNeededBinary(toUtf8(entry.path().filename())))
                toRemove.push_back(entry.path());
        }
        removePaths(toRemove);
    }

    auto trimGccSubdirs = [&](const filesystem::path& gccTargetDir, bool isLibexec) {
        if (!filesystem::is_directory(gccTargetDir, errorCode))
            return;

        for (const auto& versionEntry : filesystem::directory_iterator(gccTargetDir, errorCode))
        {
            if (!versionEntry.is_directory(errorCode))
                continue;
            filesystem::path versionDir = versionEntry.path();
            if (isLibexec)
            {
                filesystem::remove(versionDir / "f951.exe", errorCode); // Fortran compiler
                filesystem::remove(versionDir / "cc1.exe", errorCode);  // C compiler (only C++ is built)
            }
            else
            {
                filesystem::remove_all(versionDir / "32", errorCode);
                filesystem::remove_all(versionDir / "finclude", errorCode);
                filesystem::remove_all(versionDir / "include" / "c++" / "x86_64-w64-mingw32" / "32", errorCode);
                filesystem::remove_all(versionDir / "include" / "c++" / "experimental", errorCode);
                filesystem::remove_all(versionDir / "include" / "c++" / "parallel", errorCode);
                filesystem::remove_all(versionDir / "include" / "c++" / "ext" / "pb_ds", errorCode);

                std::vector<filesystem::path> gccBloat;
                for (const auto& entry : filesystem::directory_iterator(versionDir, errorCode))
                {
                    std::string name = toUtf8(entry.path().filename());
                    if (name.find("gfortran") != std::string::npos ||
                        name.find("quadmath") != std::string::npos ||
                        name.find("caf_") != std::string::npos)
                    {
                        gccBloat.push_back(entry.path());
                    }
                }
                removePaths(gccBloat);
            }
        }
    };

    trimGccSubdirs(libDir / "gcc" / "x86_64-w64-mingw32", false);
    trimGccSubdirs(devkitRoot / "libexec" / "gcc" / "x86_64-w64-mingw32", true);

    auto isUnusedLibrary = [](const std::string& name) {
        return name.starts_with("libonecore") || name.starts_with("libwindowscore") ||
               name.starts_with("libwindows.") || name == "libwindowsapp.a" || name == "libnanosrv.a" ||
               name.starts_with("libmincore") || name == "libwsmsvc.a" ||
               name.starts_with("libmsvcr80") || name.starts_with("libmsvcr90") ||
               name.starts_with("libmsvcr100") || name.starts_with("libmsvcr110") ||
               name.starts_with("libmsvcr120") || name.starts_with("libmsvcp") || name == "libucrtapp.a" ||
               name.starts_with("libd3dx9_") || name.starts_with("libd3dx10_") || name.starts_with("libd3dx11_") ||
               (name.starts_with("libd3dcompiler_") && name != "libd3dcompiler_47.a") || name.starts_with("libd3dcsx") ||
               name.starts_with("libiis") || name == "libntoskrnl.a" || name == "libbfd.a" ||
               name == "libopcodes.a" || name == "libicu.a" || name == "libfastprox.a";
    };

    if (filesystem::is_directory(libDir, errorCode))
    {
        toRemove.clear();
        for (const auto& entry : filesystem::directory_iterator(libDir, errorCode))
        {
            if (entry.is_regular_file(errorCode) && isUnusedLibrary(toUtf8(entry.path().filename())))
                toRemove.push_back(entry.path());
        }
        removePaths(toRemove);
    }

    if (filesystem::is_directory(includeDir, errorCode))
    {
        filesystem::remove_all(includeDir / "ddk", errorCode);
        toRemove.clear();
        for (const auto& entry : filesystem::directory_iterator(includeDir, errorCode))
        {
            if (!entry.is_regular_file(errorCode))
                continue;
            std::string name = toUtf8(entry.path().filename());
            bool isIdl    = name.ends_with(".idl");
            bool isMshtml = name.starts_with("mshtml") || name.starts_with("mshtm");
            bool isWinRt  = name.starts_with("windows.") && name != "windows.h";
            if (isIdl || isMshtml || isWinRt)
                toRemove.push_back(entry.path());
        }
        removePaths(toRemove);
    }
}

static bool extractSelfExtracting7z(const filesystem::path& sfxPath, const filesystem::path& destinationDir,
    const std::string& label, std::string& outError)
{
    std::wstring commandLine = L"\"" + sfxPath.wstring() + L"\" -y -o\"" + destinationDir.wstring() + L"\"";
    std::wstring workDir     = destinationDir.wstring();

    STARTUPINFOW startupInfo{};
    startupInfo.cb          = sizeof(startupInfo);
    startupInfo.dwFlags     = STARTF_USESHOWWINDOW;
    startupInfo.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION processInfo{};
    if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, workDir.c_str(), &startupInfo, &processInfo))
    {
        outError = "Failed to extract " + label + " (Win32 error " + std::to_string(GetLastError()) + ") :c";
        return false;
    }

    WaitForSingleObject(processInfo.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(processInfo.hProcess, &exitCode);
    CloseHandle(processInfo.hThread);
    CloseHandle(processInfo.hProcess);

    if (exitCode != 0)
    {
        outError = label + " extraction failed (exit code " + std::to_string(exitCode) + ")";
        return false;
    }
    return true;
}

static bool extractArchiveWithWindowsTar(const filesystem::path& archivePath, const filesystem::path& destinationDir,
    const std::string& label, std::string& outError)
{
    wchar_t systemDir[MAX_PATH]{};
    GetSystemDirectoryW(systemDir, MAX_PATH);
    std::string tarPath     = toUtf8(filesystem::path(systemDir) / "tar.exe");
    std::string archiveText = toUtf8(archivePath);
    std::string destText    = toUtf8(destinationDir);

    const char* arguments[] = { tarPath.c_str(), "-xf", archiveText.c_str(), "-C", destText.c_str(), nullptr };
    std::string log;
    int exitCode = -1;
    if (!runProcessAndWait(arguments, destText, nullptr, log, exitCode) || exitCode != 0)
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
        missingSdks  = download->missingSdks;
    }

    filesystem::path librariesDir = getToolchainRootDir() / "Compilers+Libraries";
    std::error_code errorCode;
    filesystem::create_directories(librariesDir, errorCode);
    if (errorCode)
    {
        MutexGuard lock(download->mutex);
        download->errorMessage = "Could not create 'Compilers+Libraries' folder :c";
        return 1;
    }

    int itemIndex = 0;

    if (needCompiler)
    {
        std::string tag;
        std::string redirectUrl;
        if (resolveLatestGithubTag("https://github.com/skeeto/w64devkit/releases/latest", tag))
            redirectUrl = buildUrlFromPattern("https://github.com/skeeto/w64devkit/releases/download/{tag}/w64devkit-x64-{ver}.7z.exe", tag);

        filesystem::path tempExe = librariesDir / "_w64devkit_download.7z.exe";
        std::string error;
        if (!downloadGithubReleaseAsset(
                download, itemIndex, redirectUrl,
                "https://api.github.com/repos/skeeto/w64devkit/releases/latest",
                "w64devkit-x64-", ".7z.exe", kFallbackW64DevkitUrl, tempExe, error))
        {
            MutexGuard lock(download->mutex);
            download->errorMessage = error;
            return 1;
        }

        {
            MutexGuard lock(download->mutex);
            download->items[itemIndex].phase    = "Extracting...";
            download->items[itemIndex].progress = 1.0f;
        }

        bool extracted = extractSelfExtracting7z(tempExe, librariesDir, "Compiler", error);
        filesystem::remove(tempExe, errorCode);
        if (!extracted)
        {
            MutexGuard lock(download->mutex);
            download->errorMessage = error;
            return 1;
        }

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

    for (const SdkSpec& sdk : missingSdks)
    {
        std::string redirectUrl;
        std::string apiLatestUrl;
        if (!sdk.githubRepo.empty())
        {
            std::string releasesUrl = "https://github.com/" + sdk.githubRepo + "/releases/latest";
            apiLatestUrl = "https://api.github.com/repos/" + sdk.githubRepo + "/releases/latest";
            std::string tag;
            if (!sdk.urlPattern.empty() && resolveLatestGithubTag(releasesUrl, tag))
                redirectUrl = buildUrlFromPattern(sdk.urlPattern, tag);
        }

        std::string extension = sdk.assetExt.empty() ? ".zip" : sdk.assetExt;
        filesystem::path tempArchive = librariesDir / ("_sdk_" + sdk.id + extension);
        std::string error;

        if (!downloadGithubReleaseAsset(
                download, itemIndex, redirectUrl, apiLatestUrl,
                sdk.assetContains, extension, sdk.fallbackUrl, tempArchive, error))
        {
            MutexGuard lock(download->mutex);
            download->errorMessage = error;
            return 1;
        }

        {
            MutexGuard lock(download->mutex);
            download->items[itemIndex].phase    = "Extracting...";
            download->items[itemIndex].progress = 1.0f;
        }

        bool extracted = extension.ends_with(".exe")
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

    ToolchainPaths toolchain = locateToolchain(missingSdks);
    MutexGuard lock(download->mutex);
    if (needCompiler && toolchain.gppExecutable.empty())
    {
        download->errorMessage = "Download completed, but g++.exe was not found in Compilers+Libraries :c";
        return 1;
    }

    for (std::size_t index = 0; index < missingSdks.size(); index++)
    {
        if (!isSdkComplete(toolchain.sdks[index], missingSdks[index]))
        {
            download->errorMessage = "Download completed, but " + missingSdks[index].displayName + " files were not found in Compilers+Libraries :c";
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

    // Re-check disk status so Retry skips tools that already extracted cleanly
    std::vector<SdkSpec> requestedSdks;
    {
        MutexGuard lock(download.mutex);
        requestedSdks = download.missingSdks;
    }
    ToolchainStatus currentStatus = checkToolchainStatus(requestedSdks);

    {
        MutexGuard lock(download.mutex);
        download.needCompiler    = !currentStatus.hasCompiler;
        download.missingSdks     = currentStatus.missingSdks;
        download.folderExists    = currentStatus.folderExists;
        download.cancelRequested = false;
        download.finishedSuccess = false;
        download.errorMessage.clear();
        download.items.clear();

        if (!download.needCompiler && download.missingSdks.empty())
        {
            download.mode = SetupPlaqueMode::None;
            return;
        }

        download.mode = SetupPlaqueMode::Downloading;
        download.isAssetDownload = false;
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
        download.mode            = SetupPlaqueMode::None;
        download.isAssetDownload = false;
        download.minimized       = false;
        download.finishedSuccess = false;
        download.items.clear();
        download.errorMessage.clear();
    }
    else
    {
        download.mode      = SetupPlaqueMode::None;
        download.minimized = false;
    }
}

bool pollToolchainDownload(SetupDownloadState& download)
{
    if (!download.mutex || download.mode != SetupPlaqueMode::Downloading)
        return false;

    bool finishedSuccess = false;
    bool hasError        = false;
    bool wasCancelled    = false;

    {
        MutexGuard lock(download.mutex);
        finishedSuccess = download.finishedSuccess;
        hasError        = !download.errorMessage.empty();
        wasCancelled    = download.cancelRequested;
    }

    if (finishedSuccess || hasError || wasCancelled)
    {
        if (download.workerThread)
        {
            SDL_WaitThread(download.workerThread, nullptr);
            download.workerThread = nullptr;
        }

        MutexGuard lock(download.mutex);
        if (finishedSuccess)
        {
            download.mode            = SetupPlaqueMode::None;
            download.minimized       = false;
            download.finishedSuccess = false;
        }
        else if (wasCancelled)
        {
            download.mode            = SetupPlaqueMode::None;
            download.minimized       = false;
            download.cancelRequested = false;
        }
        else if (hasError)
        {
            // Automatically restore a minimized download plaque so the error and Retry button are immediately visible
            download.mode      = SetupPlaqueMode::Error;
            download.minimized = false;
        }
        return finishedSuccess;
    }
    return false;
}

bool areStarterAssetsPresent(bool checkWhiskers, bool checkNoodle)
{
    filesystem::path assetsDir = findAppRootDir() / "Your Project" / "assets";
    std::error_code errorCode;
    auto hasFile = [&](const char* name) {
        return filesystem::is_regular_file(assetsDir / name, errorCode);
    };

    if (checkWhiskers)
    {
        if (!hasFile("Whiskers_bgMusic.mp3") || !hasFile("catch_1.wav") ||
            !hasFile("catch_2.wav") || !hasFile("catch_3.wav"))
        {
            return false;
        }
    }
    if (checkNoodle)
    {
        if (!hasFile("NoodleJump_bgMusic.mp3") || !hasFile("bouncy_jump.wav") ||
            !hasFile("Micro5-Regular.ttf"))
        {
            return false;
        }
    }
    return true;
}

static int SDLCALL assetDownloadWorkerThread(void* userData)
{
    SetupDownloadState* download = static_cast<SetupDownloadState*>(userData);
    std::string url;
    filesystem::path destDir;
    {
        MutexGuard lock(download->mutex);
        url     = download->assetZipUrl;
        destDir = download->assetDestDir;
    }

    std::error_code errorCode;
    filesystem::create_directories(destDir, errorCode);
    if (errorCode)
    {
        MutexGuard lock(download->mutex);
        download->errorMessage = "Could not create 'Your Project/assets' folder :c";
        return 1;
    }

    filesystem::path tempZip = destDir / "_starter_assets.zip";
    std::string error;
    if (!downloadFileWithProgress(download, 0, url, tempZip, error))
    {
        MutexGuard lock(download->mutex);
        download->errorMessage = error;
        return 1;
    }

    {
        MutexGuard lock(download->mutex);
        download->items[0].phase    = "Extracting...";
        download->items[0].progress = 1.0f;
    }

    bool extracted = extractArchiveWithWindowsTar(tempZip, destDir, "Starter Assets", error);
    filesystem::remove(tempZip, errorCode);
    if (!extracted)
    {
        MutexGuard lock(download->mutex);
        download->errorMessage = error;
        return 1;
    }

    MutexGuard lock(download->mutex);
    download->items[0].phase = "Done! :D";
    download->finishedSuccess = true;
    return 0;
}

void startStarterAssetsDownload(SetupDownloadState& download, const std::string& zipUrl, const filesystem::path& destAssetsDir)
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
        download.mode            = SetupPlaqueMode::Downloading;
        download.minimized       = false;
        download.isAssetDownload = true;
        download.assetZipUrl     = zipUrl;
        download.assetDestDir    = destAssetsDir;
        download.cancelRequested = false;
        download.finishedSuccess = false;
        download.errorMessage.clear();
        download.items.clear();
        download.items.push_back({ "Example Assets (audio & font)", "Starting...", 0.0f, 0, 0 });
    }

    download.workerThread = SDL_CreateThread(assetDownloadWorkerThread, "StarterAssetsDownload", &download);
}

#pragma endregion

#pragma region Build, Launch & Folder Helpers

BuildResult buildAndRunCpp(const BuildConfig& config, SDL_Process*& runningGameProcess)
{
    ToolchainPaths toolchain = locateToolchain(config.requiredSdks);
    if (toolchain.librariesDir.empty())
        return { false, "Missing 'Compilers+Libraries/' folder! :o", "" };
    if (toolchain.gppExecutable.empty())
        return { false, "Couldn't find g++.exe inside 'Compilers+Libraries' :c", "" };

    for (std::size_t index = 0; index < config.requiredSdks.size(); index++)
    {
        if (!isSdkComplete(toolchain.sdks[index], config.requiredSdks[index]))
            return { false, "Couldn't find " + config.requiredSdks[index].displayName + " inside 'Compilers+Libraries' :c", "" };
    }

    // Close previous Game.exe instance so g++ can overwrite the binary cleanly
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

    filesystem::path projectDir  = toolchain.librariesDir.parent_path() / "Your Project";
    std::error_code errorCode;
    filesystem::create_directories(projectDir, errorCode);

    filesystem::path mainCppPath = projectDir / "main.cpp";
    filesystem::path gameExePath = projectDir / "Game.exe";

    for (const HelperFileSpec& helper : config.helperFiles)
    {
        filesystem::path safeName = fromUtf8(helper.filename.c_str()).filename();
        if (safeName.empty())
            continue;
        std::ofstream helperFile(projectDir / safeName, std::ios::binary);
        if (!helperFile)
            return { false, "Failed to write Your Project/" + toUtf8(safeName) + " :c", "" };
        helperFile << helper.content;
    }

    {
        std::ofstream outputFile(mainCppPath, std::ios::binary);
        if (!outputFile)
            return { false, "Failed to write Your Project/main.cpp :c", "" };
        outputFile << config.cppSource;
    }

    std::string gppText        = toUtf8(toolchain.gppExecutable);
    std::string mainCppText    = toUtf8(mainCppPath);
    std::string gameExeText    = toUtf8(gameExePath);
    std::string projectDirText = toUtf8(projectDir);

    // Combine optional Game.exe icon + embedded RCDATA assets into 1 cached windres.exe .res file
    std::vector<std::string> extraCompileFiles;
    std::vector<std::string> extraCompileFlags;
    bool hasValidIcon   = false;
    bool hasValidEmbeds = false;
    std::string rcContent;
    std::string cacheKey;

    if (!config.appIconPath.empty())
    {
        filesystem::path iconFile = projectDir / fromUtf8(config.appIconPath.c_str());
        std::string ext = toUtf8(iconFile.extension());
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (filesystem::is_regular_file(iconFile, errorCode) && ext == ".ico")
        {
            std::string safePath = toUtf8(iconFile);
            for (char& ch : safePath) if (ch == '\\') ch = '/';
            rcContent += "IDI_ICON1 ICON \"" + safePath + "\"\n";
            auto fSize = filesystem::file_size(iconFile, errorCode);
            auto fTime = filesystem::last_write_time(iconFile, errorCode).time_since_epoch().count();
            cacheKey  += "ICON:" + safePath + ":" + std::to_string(fSize) + ":" + std::to_string(fTime) + "\n";
            hasValidIcon = true;
        }
        else if (filesystem::is_regular_file(iconFile, errorCode))
        {
            SDL_Log("SetAppIcon expects a .ico file for Game.exe (got '%s').", toUtf8(iconFile).c_str());
        }
    }

    for (const EmbeddedAssetSpec& asset : config.embeddedAssets)
    {
        filesystem::path assetFile = projectDir / fromUtf8(asset.relativePath.c_str());
        if (!filesystem::is_regular_file(assetFile, errorCode))
            continue;
        std::string safePath = toUtf8(assetFile);
        for (char& ch : safePath) if (ch == '\\') ch = '/';
        rcContent += std::to_string(asset.resourceId) + " RCDATA \"" + safePath + "\"\n";
        auto fSize = filesystem::file_size(assetFile, errorCode);
        auto fTime = filesystem::last_write_time(assetFile, errorCode).time_since_epoch().count();
        cacheKey  += std::to_string(asset.resourceId) + ":" + safePath + ":" + std::to_string(fSize) + ":" + std::to_string(fTime) + "\n";
        hasValidEmbeds = true;
    }

    if (hasValidIcon || hasValidEmbeds)
    {
        filesystem::path windresExe = toolchain.gppExecutable.parent_path() / "windres.exe";
        if (filesystem::is_regular_file(windresExe, errorCode))
        {
            filesystem::path cacheDir = projectDir / ".cutee_cache";
            filesystem::create_directories(cacheDir, errorCode);
            filesystem::path rcPath   = cacheDir / "resources.rc";
            filesystem::path resPath  = cacheDir / "resources.res";
            filesystem::path keyPath  = cacheDir / "resources.key";

            std::string prevKey;
            if (std::ifstream in(keyPath, std::ios::binary); in)
            {
                std::ostringstream ss;
                ss << in.rdbuf();
                prevKey = ss.str();
            }

            bool needWindres = (prevKey != cacheKey) || !filesystem::is_regular_file(resPath, errorCode);
            if (needWindres)
            {
                writeTextFileAtomic(rcPath, rcContent);
                std::string windresText = toUtf8(windresExe);
                std::string rcText      = toUtf8(rcPath);
                std::string resText     = toUtf8(resPath);
                const char* rcArgs[]    = { windresText.c_str(), rcText.c_str(), "-O", "coff", "-o", resText.c_str(), nullptr };
                std::string rcLog;
                int rcExit = -1;
                if (runProcessAndWait(rcArgs, projectDirText, nullptr, rcLog, rcExit) && rcExit == 0)
                {
                    writeTextFileAtomic(keyPath, cacheKey);
                    extraCompileFiles.push_back(resText);
                }
                else
                {
                    SDL_Log("windres.exe resource compile warning (%d): %s", rcExit, rcLog.c_str());
                }
            }
            else
            {
                extraCompileFiles.push_back(toUtf8(resPath));
            }
        }
    }

    if (hasValidEmbeds)
    {
        filesystem::path bridgeCpp = projectDir / ".cutee_cache" / "embedded_bridge.cpp";
        static const char* kBridgeSource =
            "#define WIN32_LEAN_AND_MEAN\n"
            "#include <windows.h>\n"
            "bool CuteGetEmbeddedAsset(int resourceId, const unsigned char*& outData, int& outSize) {\n"
            "    HRSRC resInfo = FindResourceW(nullptr, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10));\n"
            "    if (!resInfo) { outData = nullptr; outSize = 0; return false; }\n"
            "    HGLOBAL handle = LoadResource(nullptr, resInfo);\n"
            "    if (!handle) { outData = nullptr; outSize = 0; return false; }\n"
            "    outData = static_cast<const unsigned char*>(LockResource(handle));\n"
            "    outSize = static_cast<int>(SizeofResource(nullptr, resInfo));\n"
            "    return outData != nullptr && outSize > 0;\n"
            "}\n";
        writeTextFileAtomic(bridgeCpp, kBridgeSource);
        extraCompileFiles.push_back(toUtf8(bridgeCpp));
        extraCompileFlags.push_back("-DCUTEE_HAS_EMBEDDED_ASSETS");
    }

    std::vector<std::string> ownedSdkFlags;
    auto pushUniqueFlag = [&](const std::string& flag) {
        if (std::find(ownedSdkFlags.begin(), ownedSdkFlags.end(), flag) == ownedSdkFlags.end())
            ownedSdkFlags.push_back(flag);
    };

    for (const LocatedSdk& located : toolchain.sdks)
    {
        if (!located.includeDir.empty())
            pushUniqueFlag("-I" + toUtf8(located.includeDir));
        if (!located.libDir.empty())
            pushUniqueFlag("-L" + toUtf8(located.libDir));
    }

    std::vector<const char*> compileArgs;
    compileArgs.push_back(gppText.c_str());
    compileArgs.push_back(mainCppText.c_str());
    for (const std::string& f : extraCompileFiles)
        compileArgs.push_back(f.c_str());
    compileArgs.push_back("-std=c++20");
    compileArgs.push_back("-O2");
    compileArgs.push_back("-finput-charset=UTF-8");
    compileArgs.push_back("-fexec-charset=UTF-8");
    for (const std::string& flag : extraCompileFlags)
        compileArgs.push_back(flag.c_str());

    for (const std::string& flag : ownedSdkFlags)
        compileArgs.push_back(flag.c_str());
    for (const std::string& flag : config.linkFlags)
        compileArgs.push_back(flag.c_str());

    compileArgs.push_back("-static");
    if (config.windowedApp)
        compileArgs.push_back("-mwindows");
    compileArgs.push_back("-o");
    compileArgs.push_back(gameExeText.c_str());
    compileArgs.push_back(nullptr);

    SDL_Environment* environment = SDL_CreateEnvironment(true);
    if (environment)
    {
        std::string binDirText = toUtf8(toolchain.gppExecutable.parent_path());
        const char* oldPath    = SDL_GetEnvironmentVariable(environment, "PATH");
        std::string newPath    = oldPath ? (binDirText + ";" + oldPath) : binDirText;
        SDL_SetEnvironmentVariable(environment, "PATH", newPath.c_str(), true);
    }

    std::string compileLog;
    int exitCode = -1;
    bool started = runProcessAndWait(compileArgs.data(), projectDirText, environment, compileLog, exitCode);
    if (environment)
        SDL_DestroyEnvironment(environment);

    if (!started)
        return { false, std::string("Failed to start g++: ") + SDL_GetError(), "" };

    if (exitCode != 0)
    {
        SDL_Log("CuteeBlocks! compile failed (exit %d):\n%s", exitCode, compileLog.c_str());
        return { false, extractShortError(compileLog), compileLog };
    }

    const char* runArgs[] = { gameExeText.c_str(), nullptr };
    SDL_PropertiesID runProperties = SDL_CreateProperties();
    SDL_SetPointerProperty(runProperties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(runArgs));
    SDL_SetStringProperty(runProperties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, projectDirText.c_str());
    SDL_SetNumberProperty(runProperties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(runProperties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(runProperties, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);

    runningGameProcess = SDL_CreateProcessWithProperties(runProperties);
    SDL_DestroyProperties(runProperties);

    if (!runningGameProcess)
        return { false, std::string("Compiled successfully!... but failed to launch Game.exe: ") + SDL_GetError(), compileLog };

    return { true, "Compiled and launched Game.exe! :D", compileLog };
}

void openFolderInOs(const filesystem::path& folderPath)
{
    std::error_code errorCode;
    filesystem::create_directories(folderPath, errorCode);
    ShellExecuteW(nullptr, L"open", folderPath.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void openGameOutputFolder()
{
    ToolchainPaths toolchain = locateToolchain({});
    filesystem::path baseDir = !toolchain.librariesDir.empty() ? toolchain.librariesDir.parent_path() : getToolchainRootDir();
    openFolderInOs(baseDir / "Your Project");
}

#pragma endregion