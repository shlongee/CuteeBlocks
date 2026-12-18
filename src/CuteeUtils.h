// CuteeUtils.h : Shared tiny helpers used across the editor, packs, settings, and compiler
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <string>

#pragma region Color Helpers

// Convert 0xRRGGBB hex into normalized floats (0.0 .. 1.0) for ImGui style colors
constexpr ImVec4 hexVec4(Uint32 rgb, float alpha = 1.0f)
{
    return ImVec4(
        ((rgb >> 16) & 0xFF) / 255.0f,
        ((rgb >> 8) & 0xFF) / 255.0f,
        (rgb & 0xFF) / 255.0f,
        alpha
    );
}

// Convert 0xRRGGBB hex into ImGui's packed 32-bit integer color (handles ABGR byte order automatically)
constexpr ImU32 hexU32(Uint32 rgb, Uint8 alpha = 0xFF)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}

inline ImU32 vec4ToU32(const ImVec4& c)
{
    return ImGui::ColorConvertFloat4ToU32(c);
}

inline ImVec4 withAlpha(ImVec4 c, float alpha)
{
    c.w = alpha;
    return c;
}

inline std::string vec4ToHexRgba(const ImVec4& c)
{
    int r = std::clamp(int(c.x * 255.0f + 0.5f), 0, 255);
    int g = std::clamp(int(c.y * 255.0f + 0.5f), 0, 255);
    int b = std::clamp(int(c.z * 255.0f + 0.5f), 0, 255);
    int a = std::clamp(int(c.w * 255.0f + 0.5f), 0, 255);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X%02X", r, g, b, a);
    return std::string(buf);
}

inline bool parseHexRgba(std::string hex, ImVec4& outColor)
{
    if (!hex.empty() && hex[0] == '#')
        hex.erase(0, 1);
    else if (hex.size() >= 2 && hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X'))
        hex.erase(0, 2);

    auto hexNibble = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
        if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
        return -1;
        };

    if (hex.size() == 3)
    {
        int r = hexNibble(hex[0]), g = hexNibble(hex[1]), b = hexNibble(hex[2]);
        if (r < 0 || g < 0 || b < 0) return false;
        outColor = ImVec4((r * 17) / 255.0f, (g * 17) / 255.0f, (b * 17) / 255.0f, 1.0f);
        return true;
    }

    if (hex.size() == 6 || hex.size() == 8)
    {
        auto byteAt = [&](size_t idx) -> int {
            int hi = hexNibble(hex[idx]), lo = hexNibble(hex[idx + 1]);
            return (hi >= 0 && lo >= 0) ? (hi * 16 + lo) : -1;
            };
        int r = byteAt(0), g = byteAt(2), b = byteAt(4);
        int a = (hex.size() == 8) ? byteAt(6) : 255;
        if (r < 0 || g < 0 || b < 0 || a < 0) return false;
        outColor = ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
        return true;
    }

    return false;
}

#pragma endregion

#pragma region Text & Path Helpers

// Case-insensitive substring check (used by block search and dropdown filtering)
inline bool containsIgnoreCase(const std::string& text, const std::string& query)
{
    if (query.empty())
        return true;

    auto it = std::search(
        text.begin(), text.end(),
        query.begin(), query.end(),
        [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) ==
                std::tolower(static_cast<unsigned char>(b));
        }
    );
    return it != text.end();
}

// Convert a C++ filesystem path into a UTF-8 std::string (what SDL3 expects on Windows)
inline std::string toUtf8(const std::filesystem::path& p)
{
    std::u8string u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

// Convert a UTF-8 C string from SDL3 back into a C++ filesystem path
inline std::filesystem::path fromUtf8(const char* utf8Str)
{
    if (!utf8Str)
        return {};
    std::u8string u8(reinterpret_cast<const char8_t*>(utf8Str));
    return std::filesystem::path(u8);
}

// Finds the portable app root folder (repo root in Visual Studio dev builds, or exe folder in standalone builds)
inline std::filesystem::path findAppRootDir()
{
    std::error_code ec;
    std::filesystem::path exeDir = fromUtf8(SDL_GetBasePath());
    std::filesystem::path probe = !exeDir.empty() ? exeDir : std::filesystem::current_path(ec);

    for (int step = 0; step < 6 && !probe.empty(); step++)
    {
        if (std::filesystem::exists(probe / "CMakeLists.txt", ec) ||
            std::filesystem::is_directory(probe / "packs", ec) ||
            std::filesystem::is_directory(probe / "Compilers+Libraries", ec))
        {
            return probe;
        }
        std::filesystem::path parent = probe.parent_path();
        if (parent == probe)
            break;
        probe = parent;
    }

    return !exeDir.empty() ? exeDir : std::filesystem::current_path(ec);
}

#pragma endregion