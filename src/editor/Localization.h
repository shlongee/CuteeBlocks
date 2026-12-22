// Localization.h : Community-extensible JSON localization engine (loads languages/*.json + OS auto-detect)
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

struct EditorState;

struct LocalizedBlockText
{
    std::string easyFormat;
    std::string info;
    std::vector<std::string> fieldLabels;
    std::vector<std::string> defaultArguments;
};

struct LocalizedTutorialStep
{
    std::string title;
    std::string body;
};

struct LanguagePack
{
    std::string id;                              // e.g. "en", "ru"
    std::string name;                            // Native display name, e.g. "English", "Русский"
    int order = 100;
    std::vector<std::string> osLocalePrefixes;   // e.g. ["ru"]

    std::unordered_map<std::string, std::string> ui;
    std::unordered_map<std::string, std::string> packs;
    std::unordered_map<std::string, std::string> categories;
    std::unordered_map<std::string, std::string> starter;
    std::unordered_map<std::string, LocalizedBlockText> blocks;
    std::unordered_map<std::string, std::vector<LocalizedTutorialStep>> tutorials;
};

// Loads all *.json language files from languages/ (auto-creating embedded en.json & ru.json if missing)
std::string loadLanguagePacks(std::vector<LanguagePack>& outLanguages);

const LanguagePack* findLanguageById(const std::vector<LanguagePack>& languages, const std::string& id);

// Detects best matching language ID from OS preferences via SDL_GetPreferredLocales()
std::string detectPreferredLanguageId(const std::vector<LanguagePack>& languages);

// Safe lookup helpers (always fall back cleanly if a key is missing in a community translation!)
const char* tr(const EditorState& state, const char* key, const char* fallback);
std::string trPackName(const EditorState& state, const std::string& packId, const std::string& fallback);
std::string trCategory(const EditorState& state, const std::string& category, const std::string& fallback);
std::string trStarter(const EditorState& state, const char* key, const char* fallback);
const LocalizedBlockText* findLocalizedBlock(const EditorState& state, const std::string& templateId);
const LocalizedTutorialStep* findLocalizedTutorialStep(const EditorState& state, const std::string& tourId, int stepIndex);