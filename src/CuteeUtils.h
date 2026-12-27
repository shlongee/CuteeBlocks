// CuteeUtils.h : Shared color, UTF-8 text, path, and atomic file helpers for CuteeBlocks!
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#pragma region Color Helpers

// Converts 0xRRGGBB hex into normalized floats (0.0 .. 1.0) for ImGui style colors
constexpr ImVec4 hexToVec4(Uint32 rgb, float alpha = 1.0f)
{
    return ImVec4(
        ((rgb >> 16) & 0xFF) / 255.0f,
        ((rgb >> 8) & 0xFF) / 255.0f,
        (rgb & 0xFF) / 255.0f,
        alpha
    );
}

// Converts 0xRRGGBB hex into ImGui's packed 32-bit integer color (handles ABGR byte order automatically)
constexpr ImU32 hexToU32(Uint32 rgb, Uint8 alpha = 0xFF)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}

inline ImU32 vec4ToU32(const ImVec4& color)
{
    return ImGui::ColorConvertFloat4ToU32(color);
}

inline ImVec4 withAlpha(ImVec4 color, float alpha)
{
    color.w = alpha;
    return color;
}

inline std::string vec4ToHexRgba(const ImVec4& color)
{
    int red   = std::clamp(int(color.x * 255.0f + 0.5f), 0, 255);
    int green = std::clamp(int(color.y * 255.0f + 0.5f), 0, 255);
    int blue  = std::clamp(int(color.z * 255.0f + 0.5f), 0, 255);
    int alpha = std::clamp(int(color.w * 255.0f + 0.5f), 0, 255);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X%02X", red, green, blue, alpha);
    return std::string(buffer);
}

// Parses #RGB, #RRGGBB, #RRGGBBAA (or 0x...) into exact 8-bit SDL_Color channels
inline bool parseHexColorBytes(std::string hexText, SDL_Color& outColor)
{
    if (!hexText.empty() && hexText[0] == '#')
        hexText.erase(0, 1);
    else if (hexText.size() >= 2 && hexText[0] == '0' && (hexText[1] == 'x' || hexText[1] == 'X'))
        hexText.erase(0, 2);

    auto hexNibble = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
        if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
        return -1;
    };

    if (hexText.size() == 3)
    {
        int red = hexNibble(hexText[0]), green = hexNibble(hexText[1]), blue = hexNibble(hexText[2]);
        if (red < 0 || green < 0 || blue < 0)
            return false;
        outColor = { Uint8(red * 17), Uint8(green * 17), Uint8(blue * 17), 255 };
        return true;
    }

    if (hexText.size() == 6 || hexText.size() == 8)
    {
        auto byteAt = [&](std::size_t index) -> int {
            int high = hexNibble(hexText[index]);
            int low  = hexNibble(hexText[index + 1]);
            return (high >= 0 && low >= 0) ? (high * 16 + low) : -1;
        };
        int red   = byteAt(0);
        int green = byteAt(2);
        int blue  = byteAt(4);
        int alpha = (hexText.size() == 8) ? byteAt(6) : 255;
        if (red < 0 || green < 0 || blue < 0 || alpha < 0)
            return false;
        outColor = { Uint8(red), Uint8(green), Uint8(blue), Uint8(alpha) };
        return true;
    }

    return false;
}

inline bool parseHexRgba(std::string hexText, ImVec4& outColor)
{
    SDL_Color parsed{};
    if (!parseHexColorBytes(std::move(hexText), parsed))
        return false;
    outColor = ImVec4(parsed.r / 255.0f, parsed.g / 255.0f, parsed.b / 255.0f, parsed.a / 255.0f);
    return true;
}

// Parses a Raylib literal like "Color{ 255, 128, 64, 255 }" or "{255, 128, 64}" into SDL_Color
inline bool parseRaylibColorLiteral(const std::string& literalText, SDL_Color& outColor)
{
    std::size_t openBrace  = literalText.find('{');
    std::size_t closeBrace = literalText.rfind('}');
    if (openBrace == std::string::npos || closeBrace == std::string::npos || closeBrace <= openBrace)
        return false;

    std::string inner = literalText.substr(openBrace + 1, closeBrace - openBrace - 1);
    int channels[4] = { 255, 255, 255, 255 };
    int channelCount = 0;
    std::size_t position = 0;

    while (position < inner.size() && channelCount < 4)
    {
        std::size_t comma = inner.find(',', position);
        std::string part = (comma == std::string::npos) ? inner.substr(position) : inner.substr(position, comma - position);
        try
        {
            channels[channelCount++] = std::clamp(std::stoi(part), 0, 255);
        }
        catch (...)
        {
            return false;
        }
        if (comma == std::string::npos)
            break;
        position = comma + 1;
    }

    if (channelCount < 3)
        return false;

    outColor = { Uint8(channels[0]), Uint8(channels[1]), Uint8(channels[2]), Uint8(channels[3]) };
    return true;
}

inline bool parseRaylibColorFloats(const std::string& literalText, float outRgba[4])
{
    SDL_Color parsed{};
    if (!parseRaylibColorLiteral(literalText, parsed))
        return false;
    outRgba[0] = parsed.r / 255.0f;
    outRgba[1] = parsed.g / 255.0f;
    outRgba[2] = parsed.b / 255.0f;
    outRgba[3] = parsed.a / 255.0f;
    return true;
}

inline std::string formatRaylibColorLiteral(const float rgba[4])
{
    int red   = std::clamp(int(rgba[0] * 255.0f + 0.5f), 0, 255);
    int green = std::clamp(int(rgba[1] * 255.0f + 0.5f), 0, 255);
    int blue  = std::clamp(int(rgba[2] * 255.0f + 0.5f), 0, 255);
    int alpha = std::clamp(int(rgba[3] * 255.0f + 0.5f), 0, 255);
    return "Color{ " + std::to_string(red) + ", " + std::to_string(green) + ", " +
           std::to_string(blue) + ", " + std::to_string(alpha) + " }";
}

#pragma endregion

#pragma region UTF-8 Text Helpers

// Encodes one Unicode code point into UTF-8 bytes
inline void appendUtf8Codepoint(std::string& output, unsigned int codepoint)
{
    if (codepoint <= 0x7F)
    {
        output.push_back(char(codepoint));
    }
    else if (codepoint <= 0x7FF)
    {
        output.push_back(char(0xC0 | ((codepoint >> 6) & 0x1F)));
        output.push_back(char(0x80 | (codepoint & 0x3F)));
    }
    else if (codepoint <= 0xFFFF)
    {
        output.push_back(char(0xE0 | ((codepoint >> 12) & 0x0F)));
        output.push_back(char(0x80 | ((codepoint >> 6) & 0x3F)));
        output.push_back(char(0x80 | (codepoint & 0x3F)));
    }
    else if (codepoint <= 0x10FFFF)
    {
        output.push_back(char(0xF0 | ((codepoint >> 18) & 0x07)));
        output.push_back(char(0x80 | ((codepoint >> 12) & 0x3F)));
        output.push_back(char(0x80 | ((codepoint >> 6) & 0x3F)));
        output.push_back(char(0x80 | (codepoint & 0x3F)));
    }
}

// Decodes one UTF-8 code point starting at `ioIndex` and advances `ioIndex` safely
inline unsigned int decodeUtf8Codepoint(const std::string& text, std::size_t& ioIndex)
{
    if (ioIndex >= text.size())
        return 0;

    unsigned char lead = static_cast<unsigned char>(text[ioIndex]);
    if (lead < 0x80)
    {
        ioIndex += 1;
        return lead;
    }
    if ((lead & 0xE0) == 0xC0 && ioIndex + 1 < text.size())
    {
        unsigned int cp = ((lead & 0x1Fu) << 6) |
                          (static_cast<unsigned char>(text[ioIndex + 1]) & 0x3Fu);
        ioIndex += 2;
        return cp;
    }
    if ((lead & 0xF0) == 0xE0 && ioIndex + 2 < text.size())
    {
        unsigned int cp = ((lead & 0x0Fu) << 12) |
                          ((static_cast<unsigned char>(text[ioIndex + 1]) & 0x3Fu) << 6) |
                          (static_cast<unsigned char>(text[ioIndex + 2]) & 0x3Fu);
        ioIndex += 3;
        return cp;
    }
    if ((lead & 0xF8) == 0xF0 && ioIndex + 3 < text.size())
    {
        unsigned int cp = ((lead & 0x07u) << 18) |
                          ((static_cast<unsigned char>(text[ioIndex + 1]) & 0x3Fu) << 12) |
                          ((static_cast<unsigned char>(text[ioIndex + 2]) & 0x3Fu) << 6) |
                          (static_cast<unsigned char>(text[ioIndex + 3]) & 0x3Fu);
        ioIndex += 4;
        return cp;
    }

    ioIndex += 1;
    return lead;
}

// Counts visible Unicode code points rather than raw UTF-8 bytes (important for Cyrillic length checks)
inline std::size_t countUtf8Codepoints(const std::string& text)
{
    std::size_t count = 0;
    std::size_t index = 0;
    while (index < text.size())
    {
        decodeUtf8Codepoint(text, index);
        count++;
    }
    return count;
}

// Case-folds ASCII, Latin-1 uppercase, and Cyrillic (А-Я, Ё, Є, І, Ї, Ґ) so search works in English & Russian
inline std::string toLowerUtf8(const std::string& text)
{
    std::string result;
    result.reserve(text.size());

    std::size_t index = 0;
    while (index < text.size())
    {
        unsigned int cp = decodeUtf8Codepoint(text, index);
        if (cp >= 'A' && cp <= 'Z')
            cp += ('a' - 'A');
        else if (cp >= 0x00C0 && cp <= 0x00DE && cp != 0x00D7)
            cp += 0x20;
        else if (cp >= 0x0410 && cp <= 0x042F)
            cp += 0x20;
        else if (cp == 0x0401) // Cyrillic Ё -> ё
            cp = 0x0451;
        else if (cp == 0x0404 || cp == 0x0406 || cp == 0x0407) // Є, І, Ї
            cp += 0x50;
        else if (cp == 0x0490) // Ґ -> ґ
            cp = 0x0491;

        appendUtf8Codepoint(result, cp);
    }
    return result;
}

inline bool containsIgnoreCase(const std::string& text, const std::string& query)
{
    if (query.empty())
        return true;
    return toLowerUtf8(text).find(toLowerUtf8(query)) != std::string::npos;
}

inline bool startsWithIgnoreCase(const std::string& text, const std::string& prefix)
{
    if (prefix.empty())
        return true;
    return toLowerUtf8(text).starts_with(toLowerUtf8(prefix));
}

#pragma endregion

#pragma region Path & File Helpers

// Converts a C++ filesystem path into a UTF-8 std::string (what SDL3 expects on Windows)
inline std::string toUtf8(const std::filesystem::path& path)
{
    std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// Converts a UTF-8 C string from SDL3 back into a C++ filesystem path
inline std::filesystem::path fromUtf8(const char* utf8Text)
{
    if (!utf8Text)
        return {};
    std::u8string u8(reinterpret_cast<const char8_t*>(utf8Text));
    return std::filesystem::path(u8);
}

// Walks up to `maxLevels` parent folders looking for a subdirectory named `targetName`
inline std::filesystem::path findDirectoryInParents(std::filesystem::path startDir, const char* targetName, int maxLevels = 6)
{
    std::error_code errorCode;
    for (int step = 0; step < maxLevels && !startDir.empty(); step++)
    {
        std::filesystem::path candidate = startDir / targetName;
        if (std::filesystem::exists(candidate, errorCode) && std::filesystem::is_directory(candidate, errorCode))
            return candidate;

        std::filesystem::path parent = startDir.parent_path();
        if (parent == startDir)
            break;
        startDir = parent;
    }
    return {};
}

inline std::filesystem::path& appRootOverrideStorage()
{
    static std::filesystem::path overridePath;
    return overridePath;
}

inline bool& deferDiskWritesStorage()
{
    static bool deferred = false;
    return deferred;
}

inline bool isDiskWritesDeferred()
{
    return deferDiskWritesStorage();
}

inline void setDeferDiskWrites(bool deferred)
{
    deferDiskWritesStorage() = deferred;
}

inline void setAppRootDirOverride(const std::filesystem::path& path)
{
    appRootOverrideStorage() = path;
}

inline bool isDevRepoLaunch()
{
    std::error_code errorCode;
    std::filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
    std::filesystem::path probe  = !exeDir.empty() ? exeDir : std::filesystem::current_path(errorCode);
    for (int step = 0; step < 6 && !probe.empty(); step++)
    {
        if (std::filesystem::exists(probe / "CMakeLists.txt", errorCode))
            return true;
        std::filesystem::path parent = probe.parent_path();
        if (parent == probe)
            break;
        probe = parent;
    }
    return false;
}

inline std::filesystem::path getDefaultOsDataDir()
{
    if (char* prefPath = SDL_GetPrefPath("com.cuteeblocks", "CuteeBlocks"))
    {
        std::filesystem::path result = fromUtf8(prefPath);
        SDL_free(prefPath);
        return result;
    }
    return fromUtf8(SDL_GetBasePath());
}

inline bool isRunningFromClutteredFolder()
{
    std::error_code errorCode;
    std::filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
    if (exeDir.empty())
        return false;
    auto sameDir = [&](const char* folderRaw) {
        if (!folderRaw || !folderRaw[0])
            return false;
        std::filesystem::path folder = fromUtf8(folderRaw);
        return std::filesystem::equivalent(exeDir, folder, errorCode) && !errorCode;
    };
    return sameDir(SDL_GetUserFolder(SDL_FOLDER_DESKTOP)) ||
           sameDir(SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS));
}

// Returns false on a clean standalone launch (no CMakeLists.txt, no saved workspace.path, no local packs/settings.json)
inline bool initAppRootFromPreference()
{
    if (isDevRepoLaunch())
        return true;

    std::error_code errorCode;
    std::filesystem::path prefDir  = getDefaultOsDataDir();
    std::filesystem::path pointer  = prefDir / "workspace.path";
    if (std::filesystem::is_regular_file(pointer, errorCode))
    {
        std::ifstream input(pointer, std::ios::binary);
        std::string line;
        if (input && std::getline(input, line))
        {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
                line.pop_back();
            if (!line.empty())
            {
                setAppRootDirOverride(fromUtf8(line.c_str()));
                return true;
            }
        }
    }

    std::filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
    if (!exeDir.empty() &&
        (std::filesystem::is_directory(exeDir / "packs", errorCode) ||
         std::filesystem::exists(exeDir / "settings.json", errorCode)))
    {
        return true;
    }

    return false;
}


// Writes text via a sibling `.tmp` file then atomically renames it so crashes/full disks never corrupt saves
inline bool writeTextFileAtomic(const std::filesystem::path& targetPath, const std::string& content)
{
    std::filesystem::path tempPath = targetPath;
    tempPath += ".tmp";

    {
        std::ofstream output(tempPath, std::ios::binary | std::ios::trunc);
        if (!output)
            return false;
        output.write(content.data(), std::streamsize(content.size()));
        output.flush();
        if (!output)
        {
            std::error_code removeError;
            std::filesystem::remove(tempPath, removeError);
            return false;
        }
    }

    std::error_code renameError;
    std::filesystem::rename(tempPath, targetPath, renameError);
    if (renameError)
    {
        std::error_code cleanupError;
        std::filesystem::remove(tempPath, cleanupError);
        return false;
    }
    return true;
}

inline bool saveChosenAppRootDir(const std::filesystem::path& chosenDir)
{
    setAppRootDirOverride(chosenDir);
    std::error_code errorCode;
    std::filesystem::create_directories(chosenDir, errorCode);

    std::filesystem::path prefDir = getDefaultOsDataDir();
    std::filesystem::create_directories(prefDir, errorCode);
    return writeTextFileAtomic(prefDir / "workspace.path", toUtf8(chosenDir) + "\n");
}

// Finds the portable app root folder (saved override, repo root in dev builds, or exe folder in standalone builds)
inline std::filesystem::path findAppRootDir()
{
    if (!appRootOverrideStorage().empty())
        return appRootOverrideStorage();

    std::error_code errorCode;
    std::filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
    std::filesystem::path probe = !exeDir.empty() ? exeDir : std::filesystem::current_path(errorCode);

    for (int step = 0; step < 6 && !probe.empty(); step++)
    {
        if (std::filesystem::exists(probe / "CMakeLists.txt", errorCode) ||
            std::filesystem::is_directory(probe / "packs", errorCode) ||
            std::filesystem::is_directory(probe / "Compilers+Libraries", errorCode))
        {
            return probe;
        }
        std::filesystem::path parent = probe.parent_path();
        if (parent == probe)
            break;
        probe = parent;
    }

    return !exeDir.empty() ? exeDir : std::filesystem::current_path(errorCode);
}

#pragma endregion