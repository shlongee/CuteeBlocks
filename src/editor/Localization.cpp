// Localization.cpp : Discovers, parses, updates & serves community-translatable languages/*.json files

#include "Localization.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <unordered_set>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

extern const unsigned char kDefaultLangEnJson[];
extern const std::size_t   kDefaultLangEnJsonSize;

extern const unsigned char kDefaultLangRuJson[];
extern const std::size_t   kDefaultLangRuJsonSize;

#pragma region Internal Helpers

struct DefaultLanguageBlob
{
    const char*          filename;
    const unsigned char* bytes;
    std::size_t          size;
};

static std::vector<DefaultLanguageBlob> getDefaultLanguageBlobs()
{
    return {
        { "en.json", kDefaultLangEnJson, kDefaultLangEnJsonSize },
        { "ru.json", kDefaultLangRuJson, kDefaultLangRuJsonSize }
    };
}

static std::string normalizeTextForCompare(const std::string& text)
{
    std::string normalized;
    normalized.reserve(text.size());
    for (char ch : text)
    {
        if (ch != '\r')
            normalized.push_back(ch);
    }
    while (!normalized.empty() && (normalized.back() == '\n' || normalized.back() == ' ' || normalized.back() == '\t'))
        normalized.pop_back();
    return normalized;
}

static filesystem::path prepareLanguagesDir()
{
    if (isDiskWritesDeferred())
        return {};

    std::error_code errorCode;
    filesystem::path languagesDir = findAppRootDir() / "languages";

#ifndef __EMSCRIPTEN__
    bool hasAnyJson = false;
    if (filesystem::is_directory(languagesDir, errorCode))
    {
        for (const auto& entry : filesystem::directory_iterator(languagesDir, errorCode))
        {
            if (entry.is_regular_file(errorCode) && entry.path().extension() == ".json")
            {
                hasAnyJson = true;
                break;
            }
        }
    }

    if (!hasAnyJson)
    {
        filesystem::create_directories(languagesDir, errorCode);
        if (!errorCode)
        {
            for (const DefaultLanguageBlob& blob : getDefaultLanguageBlobs())
            {
                std::ofstream output(languagesDir / blob.filename, std::ios::binary);
                if (output)
                    output.write(reinterpret_cast<const char*>(blob.bytes), std::streamsize(blob.size));
            }
        }
    }
#endif
    return languagesDir;
}

static void parseStringMap(const json& document, const char* key, std::unordered_map<std::string, std::string>& outMap)
{
    if (!document.contains(key) || !document[key].is_object())
        return;

    for (auto iterator = document[key].begin(); iterator != document[key].end(); ++iterator)
    {
        if (iterator.value().is_string())
            outMap[iterator.key()] = iterator.value().get<std::string>();
    }
}

static bool parseLanguageJson(const std::string& jsonText, const std::string& sourceLabel,
    LanguagePack& outLanguage, std::string& outError)
{
    try
    {
        json document = json::parse(jsonText);
        if (!document.is_object())
        {
            outError = sourceLabel + ": root JSON must be an object";
            return false;
        }

        outLanguage       = LanguagePack{};
        outLanguage.id    = document.value("id", "");
        outLanguage.name  = document.value("name", outLanguage.id);
        outLanguage.order = document.value("order", 100);
        if (outLanguage.id.empty())
        {
            outError = sourceLabel + ": missing 'id'";
            return false;
        }

        if (document.contains("osLocalePrefixes") && document["osLocalePrefixes"].is_array())
        {
            for (const json& prefix : document["osLocalePrefixes"])
            {
                if (prefix.is_string())
                    outLanguage.osLocalePrefixes.push_back(prefix.get<std::string>());
            }
        }

        parseStringMap(document, "ui", outLanguage.ui);
        parseStringMap(document, "packs", outLanguage.packs);
        parseStringMap(document, "categories", outLanguage.categories);
        parseStringMap(document, "starter", outLanguage.starter);

        if (document.contains("blocks") && document["blocks"].is_object())
        {
            for (auto iterator = document["blocks"].begin(); iterator != document["blocks"].end(); ++iterator)
            {
                if (!iterator.value().is_object())
                    continue;
                LocalizedBlockText blockText;
                blockText.easyFormat = iterator.value().value("easyFormat", "");
                blockText.info       = iterator.value().value("info", "");
                if (iterator.value().contains("fields") && iterator.value()["fields"].is_array())
                {
                    for (const json& fieldLabel : iterator.value()["fields"])
                    {
                        if (fieldLabel.is_string())
                            blockText.fieldLabels.push_back(fieldLabel.get<std::string>());
                    }
                }
                if (iterator.value().contains("defaultArguments") && iterator.value()["defaultArguments"].is_array())
                {
                    for (const json& argument : iterator.value()["defaultArguments"])
                    {
                        if (argument.is_string())
                            blockText.defaultArguments.push_back(argument.get<std::string>());
                    }
                }
                outLanguage.blocks[iterator.key()] = std::move(blockText);
            }
        }

        if (document.contains("tutorials") && document["tutorials"].is_object())
        {
            for (auto iterator = document["tutorials"].begin(); iterator != document["tutorials"].end(); ++iterator)
            {
                if (!iterator.value().is_array())
                    continue;
                std::vector<LocalizedTutorialStep> steps;
                for (const json& stepObject : iterator.value())
                {
                    if (!stepObject.is_object())
                        continue;
                    steps.push_back({ stepObject.value("title", ""), stepObject.value("body", "") });
                }
                outLanguage.tutorials[iterator.key()] = std::move(steps);
            }
        }

        return true;
    }
    catch (const std::exception& error)
    {
        outError = sourceLabel + ": " + error.what();
        return false;
    }
}

#pragma endregion

#pragma region Public API

std::string loadLanguagePacks(std::vector<LanguagePack>& outLanguages)
{
    outLanguages.clear();
    std::string warning;
    std::unordered_set<std::string> seenIds;
    filesystem::path languagesDir = prepareLanguagesDir();
    std::error_code errorCode;

    if (filesystem::is_directory(languagesDir, errorCode))
    {
        std::vector<filesystem::path> files;
        for (const auto& entry : filesystem::directory_iterator(languagesDir, errorCode))
        {
            if (entry.is_regular_file(errorCode) && entry.path().extension() == ".json")
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());

        for (const filesystem::path& filePath : files)
        {
            std::ifstream input(filePath, std::ios::binary);
            if (!input)
                continue;
            std::ostringstream buffer;
            buffer << input.rdbuf();

            LanguagePack parsedLanguage;
            std::string parseError;
            if (!parseLanguageJson(buffer.str(), toUtf8(filePath.filename()), parsedLanguage, parseError))
            {
                SDL_Log("Language JSON error: %s", parseError.c_str());
                if (warning.empty())
                    warning = "Language JSON error: " + parseError;
                continue;
            }

            if (!seenIds.insert(parsedLanguage.id).second)
            {
                std::string dupMessage = "Duplicate language id '" + parsedLanguage.id + "' in " + toUtf8(filePath.filename());
                SDL_Log("%s", dupMessage.c_str());
                if (warning.empty())
                    warning = dupMessage;
                continue;
            }

            outLanguages.push_back(std::move(parsedLanguage));
        }
    }

    // Fall back per default language so a syntax error in one file (e.g. ru.json) never hides that language
    for (const DefaultLanguageBlob& blob : getDefaultLanguageBlobs())
    {
        std::string embeddedText(reinterpret_cast<const char*>(blob.bytes), blob.size);
        LanguagePack parsedLanguage;
        std::string parseError;
        if (parseLanguageJson(embeddedText, std::string("embedded:") + blob.filename, parsedLanguage, parseError) &&
            !seenIds.contains(parsedLanguage.id))
        {
            seenIds.insert(parsedLanguage.id);
            outLanguages.push_back(std::move(parsedLanguage));
        }
    }

    std::sort(outLanguages.begin(), outLanguages.end(), [](const LanguagePack& left, const LanguagePack& right) {
        if (left.order != right.order) return left.order < right.order;
        return left.id < right.id;
    });
    return warning;
}

std::vector<OutdatedLanguageInfo> detectOutdatedDefaultLanguages()
{
    std::vector<OutdatedLanguageInfo> outdated;
#ifndef __EMSCRIPTEN__
    filesystem::path languagesDir = prepareLanguagesDir();
    std::error_code errorCode;
    if (!filesystem::is_directory(languagesDir, errorCode))
        return outdated;

    for (const DefaultLanguageBlob& blob : getDefaultLanguageBlobs())
    {
        filesystem::path filePath = languagesDir / blob.filename;
        if (!filesystem::is_regular_file(filePath, errorCode))
            continue;

        std::ifstream input(filePath, std::ios::binary);
        if (!input)
            continue;
        std::ostringstream buffer;
        buffer << input.rdbuf();

        std::string diskNormalized = normalizeTextForCompare(buffer.str());
        std::string embeddedNormalized = normalizeTextForCompare(std::string(reinterpret_cast<const char*>(blob.bytes), blob.size));
        if (diskNormalized != embeddedNormalized)
            outdated.push_back({ blob.filename, toUtf8(filePath) });
    }
#endif
    return outdated;
}

bool overwriteOutdatedDefaultLanguages(const std::vector<OutdatedLanguageInfo>& outdatedLanguages)
{
    bool allSucceeded = true;
    for (const OutdatedLanguageInfo& info : outdatedLanguages)
    {
        for (const DefaultLanguageBlob& blob : getDefaultLanguageBlobs())
        {
            if (info.filename != blob.filename)
                continue;
            std::string content(reinterpret_cast<const char*>(blob.bytes), blob.size);
            if (!writeTextFileAtomic(fromUtf8(info.fullPath.c_str()), content))
                allSucceeded = false;
            break;
        }
    }
    return allSucceeded;
}

const LanguagePack* findLanguageById(const std::vector<LanguagePack>& languages, const std::string& languageId)
{
    for (const LanguagePack& language : languages)
    {
        if (language.id == languageId)
            return &language;
    }
    return nullptr;
}

std::string detectPreferredLanguageId(const std::vector<LanguagePack>& languages)
{
    int localeCount = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&localeCount);
    if (locales)
    {
        for (int index = 0; index < localeCount; index++)
        {
            if (!locales[index] || !locales[index]->language)
                continue;
            std::string systemLanguage = locales[index]->language;
            for (const LanguagePack& language : languages)
            {
                for (const std::string& prefix : language.osLocalePrefixes)
                {
                    if (startsWithIgnoreCase(systemLanguage, prefix))
                    {
                        std::string matchedId = language.id;
                        SDL_free(locales);
                        return matchedId;
                    }
                }
            }
        }
        SDL_free(locales);
    }
    return "en";
}

const char* translateText(const EditorState& state, const char* key, const char* fallback)
{
    if (const LanguagePack* language = findLanguageById(state.settings.languages, state.settings.languageId))
    {
        if (auto iterator = language->ui.find(key); iterator != language->ui.end())
            return iterator->second.c_str();
    }
    return fallback;
}

std::string translatePackName(const EditorState& state, const std::string& packId, const std::string& fallback)
{
    if (const LanguagePack* language = findLanguageById(state.settings.languages, state.settings.languageId))
    {
        if (auto iterator = language->packs.find(packId); iterator != language->packs.end())
            return iterator->second;
    }
    return fallback;
}

std::string translateCategory(const EditorState& state, const std::string& category, const std::string& fallback)
{
    if (const LanguagePack* language = findLanguageById(state.settings.languages, state.settings.languageId))
    {
        if (auto iterator = language->categories.find(category); iterator != language->categories.end())
            return iterator->second;
    }
    return fallback;
}

std::string translateStarter(const EditorState& state, const char* key, const char* fallback)
{
    if (const LanguagePack* language = findLanguageById(state.settings.languages, state.settings.languageId))
    {
        if (auto iterator = language->starter.find(key); iterator != language->starter.end())
            return iterator->second;
    }
    return fallback;
}

const LocalizedBlockText* findLocalizedBlock(const EditorState& state, const std::string& templateId)
{
    if (const LanguagePack* language = findLanguageById(state.settings.languages, state.settings.languageId))
    {
        if (auto iterator = language->blocks.find(templateId); iterator != language->blocks.end())
            return &iterator->second;
    }
    return nullptr;
}

const LocalizedTutorialStep* findLocalizedTutorialStep(const EditorState& state, const std::string& tourId, int stepIndex)
{
    if (const LanguagePack* language = findLanguageById(state.settings.languages, state.settings.languageId))
    {
        if (auto iterator = language->tutorials.find(tourId);
            iterator != language->tutorials.end() && stepIndex >= 0 && stepIndex < int(iterator->second.size()))
        {
            return &iterator->second[stepIndex];
        }
    }
    return nullptr;
}

#pragma endregion