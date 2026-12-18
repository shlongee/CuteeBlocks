// CuteeUtils.h : Shared tiny helpers used across the editor, packs, and compiler.
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

#pragma region Color Helpers

// Convert 0xRRGGBB hex into normalized floats (0.0 .. 1.0) for ImGui style colors.
// `constexpr` means the compiler calculates this at compile time when given constant values.
constexpr ImVec4 hexVec4(Uint32 rgb, float alpha = 1.0f)
{
    return ImVec4(
        ((rgb >> 16) & 0xFF) / 255.0f,
        ((rgb >> 8) & 0xFF) / 255.0f,
        (rgb & 0xFF) / 255.0f,
        alpha
    );
}

// Convert 0xRRGGBB hex into ImGui's packed 32-bit integer color (handles ABGR byte order automatically).
constexpr ImU32 hexU32(Uint32 rgb, Uint8 alpha = 0xFF)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}

#pragma endregion

#pragma region Text & Path Helpers

// Case-insensitive substring check (used by block search and dropdown filtering).
// `inline` lets this function live in a .h file without causing "multiple definition" linker errors.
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

// Convert a C++ filesystem path into a UTF-8 std::string (what SDL3 expects on Windows).
inline std::string toUtf8(const std::filesystem::path& p)
{
    std::u8string u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

// Convert a UTF-8 C string from SDL3 back into a C++ filesystem path.
inline std::filesystem::path fromUtf8(const char* utf8Str)
{
    if (!utf8Str)
        return {};
    std::u8string u8(reinterpret_cast<const char8_t*>(utf8Str));
    return std::filesystem::path(u8);
}

#pragma endregion