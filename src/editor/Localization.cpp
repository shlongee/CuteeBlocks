// Localization.cpp : Discovers, parses & serves community-translatable languages/*.json files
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

namespace filesystem = std::filesystem;
using json = nlohmann::json;

extern const unsigned char kDefaultLangEnJson[];
extern const std::size_t   kDefaultLangEnJsonSize;

extern const unsigned char kDefaultLangRuJson[];
extern const std::size_t   kDefaultLangRuJsonSize;

static filesystem::path prepareLanguagesDir()
{
    std::error_code ec;
    filesystem::path rootDir = findAppRootDir();
    filesystem::path langDir = rootDir / "languages";

#ifndef __EMSCRIPTEN__
    bool hasAnyJson = false;
    if (filesystem::is_directory(langDir, ec))
    {
        for (const auto& entry : filesystem::directory_iterator(langDir, ec))
        {
            if (entry.is_regular_file(ec) && entry.path().extension() == ".json")
            {
                hasAnyJson = true;
                break;
            }
        }
    }

    if (!hasAnyJson)
    {
        filesystem::create_directories(langDir, ec);
        if (!ec)
        {
            auto writeDefault = [&](const char* filename, const unsigned char* bytes, std::size_t size) {
                std::ofstream out(langDir / filename, std::ios::binary);
                if (out)
                    out.write(reinterpret_cast<const char*>(bytes), std::streamsize(size));
                };
            writeDefault("en.json", kDefaultLangEnJson, kDefaultLangEnJsonSize);
            writeDefault("ru.json", kDefaultLangRuJson, kDefaultLangRuJsonSize);
        }
    }
#endif
    return langDir;
}

static void parseStringMap(const json& doc, const char* key, std::unordered_map<std::string, std::string>& outMap)
{
    if (!doc.contains(key) || !doc[key].is_object())
        return;
    for (auto it = doc[key].begin(); it != doc[key].end(); ++it)
    {
        if (it.value().is_string())
            outMap[it.key()] = it.value().get<std::string>();
    }
}

static bool parseLanguageJson(const std::string& jsonText, const std::string& sourceLabel,
    LanguagePack& outLang, std::string& outError)
{
    try
    {
        json doc = json::parse(jsonText);
        if (!doc.is_object())
        {
            outError = sourceLabel + ": root JSON must be an object";
            return false;
        }

        outLang = LanguagePack{};
        outLang.id = doc.value("id", "");
        outLang.name = doc.value("name", outLang.id);
        outLang.order = doc.value("order", 100);
        if (outLang.id.empty())
        {
            outError = sourceLabel + ": missing 'id'";
            return false;
        }

        if (doc.contains("osLocalePrefixes") && doc["osLocalePrefixes"].is_array())
        {
            for (const json& p : doc["osLocalePrefixes"])
            {
                if (p.is_string())
                    outLang.osLocalePrefixes.push_back(p.get<std::string>());
            }
        }

        parseStringMap(doc, "ui", outLang.ui);
        parseStringMap(doc, "packs", outLang.packs);
        parseStringMap(doc, "categories", outLang.categories);
        parseStringMap(doc, "starter", outLang.starter);

        if (doc.contains("blocks") && doc["blocks"].is_object())
        {
            for (auto it = doc["blocks"].begin(); it != doc["blocks"].end(); ++it)
            {
                if (!it.value().is_object()) continue;
                LocalizedBlockText bt;
                bt.easyFormat = it.value().value("easyFormat", "");
                bt.info = it.value().value("info", "");
                if (it.value().contains("fields") && it.value()["fields"].is_array())
                {
                    for (const json& f : it.value()["fields"])
                        if (f.is_string()) bt.fieldLabels.push_back(f.get<std::string>());
                }
                if (it.value().contains("defaultArguments") && it.value()["defaultArguments"].is_array())
                {
                    for (const json& a : it.value()["defaultArguments"])
                        if (a.is_string()) bt.defaultArguments.push_back(a.get<std::string>());
                }
                outLang.blocks[it.key()] = std::move(bt);
            }
        }

        if (doc.contains("tutorials") && doc["tutorials"].is_object())
        {
            for (auto it = doc["tutorials"].begin(); it != doc["tutorials"].end(); ++it)
            {
                if (!it.value().is_array()) continue;
                std::vector<LocalizedTutorialStep> steps;
                for (const json& s : it.value())
                {
                    if (!s.is_object()) continue;
                    steps.push_back({ s.value("title", ""), s.value("body", "") });
                }
                outLang.tutorials[it.key()] = std::move(steps);
            }
        }

        return true;
    }
    catch (const std::exception& ex)
    {
        outError = sourceLabel + ": " + ex.what();
        return false;
    }
}

std::string loadLanguagePacks(std::vector<LanguagePack>& outLanguages)
{
    outLanguages.clear();
    std::string warning;
    filesystem::path langDir = prepareLanguagesDir();
    std::error_code ec;

    if (filesystem::is_directory(langDir, ec))
    {
        std::vector<filesystem::path> files;
        for (const auto& entry : filesystem::directory_iterator(langDir, ec))
        {
            if (entry.is_regular_file(ec) && entry.path().extension() == ".json")
                files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());

        for (const filesystem::path& fp : files)
        {
            std::ifstream in(fp, std::ios::binary);
            if (!in) continue;
            std::ostringstream ss;
            ss << in.rdbuf();

            LanguagePack lp;
            std::string err;
            if (parseLanguageJson(ss.str(), toUtf8(fp.filename()), lp, err))
                outLanguages.push_back(std::move(lp));
            else if (warning.empty())
                warning = "Language JSON error: " + err;
        }
    }

    if (outLanguages.empty())
    {
        auto loadEmb = [&](const char* lbl, const unsigned char* bytes, std::size_t size) {
            std::string txt(reinterpret_cast<const char*>(bytes), size);
            LanguagePack lp;
            std::string err;
            if (parseLanguageJson(txt, lbl, lp, err))
                outLanguages.push_back(std::move(lp));
            };
        loadEmb("embedded:en", kDefaultLangEnJson, kDefaultLangEnJsonSize);
        loadEmb("embedded:ru", kDefaultLangRuJson, kDefaultLangRuJsonSize);
    }

    std::sort(outLanguages.begin(), outLanguages.end(), [](const LanguagePack& a, const LanguagePack& b) {
        if (a.order != b.order) return a.order < b.order;
        return a.id < b.id;
        });
    return warning;
}

const LanguagePack* findLanguageById(const std::vector<LanguagePack>& languages, const std::string& id)
{
    for (const LanguagePack& lp : languages)
        if (lp.id == id) return &lp;
    return nullptr;
}

std::string detectPreferredLanguageId(const std::vector<LanguagePack>& languages)
{
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    if (locales)
    {
        for (int i = 0; i < count; i++)
        {
            if (!locales[i] || !locales[i]->language) continue;
            std::string sysLang = locales[i]->language;
            for (const LanguagePack& lp : languages)
            {
                for (const std::string& prefix : lp.osLocalePrefixes)
                {
                    if (containsIgnoreCase(sysLang, prefix))
                    {
                        std::string found = lp.id;
                        SDL_free(locales);
                        return found;
                    }
                }
            }
        }
        SDL_free(locales);
    }
    return "en";
}

const char* tr(const EditorState& state, const char* key, const char* fallback)
{
    if (const LanguagePack* lp = findLanguageById(state.languages, state.languageId))
    {
        if (auto it = lp->ui.find(key); it != lp->ui.end())
            return it->second.c_str();
    }
    return fallback;
}

std::string trPackName(const EditorState& state, const std::string& packId, const std::string& fallback)
{
    if (const LanguagePack* lp = findLanguageById(state.languages, state.languageId))
    {
        if (auto it = lp->packs.find(packId); it != lp->packs.end())
            return it->second;
    }
    return fallback;
}

std::string trCategory(const EditorState& state, const std::string& category, const std::string& fallback)
{
    if (const LanguagePack* lp = findLanguageById(state.languages, state.languageId))
    {
        if (auto it = lp->categories.find(category); it != lp->categories.end())
            return it->second;
    }
    return fallback;
}

std::string trStarter(const EditorState& state, const char* key, const char* fallback)
{
    if (const LanguagePack* lp = findLanguageById(state.languages, state.languageId))
    {
        if (auto it = lp->starter.find(key); it != lp->starter.end())
            return it->second;
    }
    return fallback;
}

const LocalizedBlockText* findLocalizedBlock(const EditorState& state, const std::string& templateId)
{
    if (const LanguagePack* lp = findLanguageById(state.languages, state.languageId))
    {
        if (auto it = lp->blocks.find(templateId); it != lp->blocks.end())
            return &it->second;
    }
    return nullptr;
}

const LocalizedTutorialStep* findLocalizedTutorialStep(const EditorState& state, const std::string& tourId, int stepIndex)
{
    if (const LanguagePack* lp = findLanguageById(state.languages, state.languageId))
    {
        if (auto it = lp->tutorials.find(tourId); it != lp->tutorials.end() &&
            stepIndex >= 0 && stepIndex < int(it->second.size()))
        {
            return &it->second[stepIndex];
        }
    }
    return nullptr;
}