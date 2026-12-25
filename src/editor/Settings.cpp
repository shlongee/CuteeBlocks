// Settings.cpp : Persistent settings.json (window placement, preferences, themes) and shareable theme .json dialogs

#include "Settings.h"
#include "CuteeTheme.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

#pragma region Preset Name Helpers

static std::string presetToString(ThemePreset preset)
{
    switch (preset)
    {
    case ThemePreset::CuteeLight:   return "cutee_light";
    case ThemePreset::Custom:       return "custom";
    case ThemePreset::TwilightDark:
    default:                        return "twilight_dark";
    }
}

static ThemePreset stringToPreset(const std::string& s)
{
    if (s == "cutee_light") return ThemePreset::CuteeLight;
    if (s == "custom")      return ThemePreset::Custom;
    return ThemePreset::TwilightDark;
}

static json serializeColorsObject(CuteeColors colorsCopy)
{
    json obj = json::object();
    for (const ThemeColorSlot& slot : getThemeColorSlots(colorsCopy))
        obj[slot.key] = vec4ToHexRgba(*slot.value);
    return obj;
}

static void applyColorsFromJsonObject(const json& obj, CuteeColors& target)
{
    if (!obj.is_object())
        return;

    for (const ThemeColorSlot& slot : getThemeColorSlots(target))
    {
        if (obj.contains(slot.key) && obj[slot.key].is_string())
        {
            ImVec4 parsed{};
            if (parseHexRgba(obj[slot.key].get<std::string>(), parsed))
                *slot.value = parsed;
        }
    }
}

#pragma endregion

#pragma region settings.json Load & Save

void loadAppSettings(EditorState& state)
{
    // Always initialize clean defaults first
    state.mouseInputsEnabled      = true;
    state.maxBlockUndoSteps       = 100;
    state.maxTextUndoSteps        = 50;
    state.showCanvasGrid          = true;
    state.templateScale           = 1.0f;
    state.codeFontSize            = 18.0f;
    state.tutorialCompleted       = false;
    state.hideFloatSuffix         = false;
    state.lastProjectPath.clear();

    state.hasSavedWindowPlacement = false;
    state.savedWindowX            = 0;
    state.savedWindowY            = 0;
    state.savedWindowW            = 1280;
    state.savedWindowH            = 720;
    state.savedWindowMaximized    = true;
    state.editorMode              = EditorMode::Real;

    state.hasSavedSettingsWindow  = false;
    state.settingsWinPos          = {};
    state.settingsWinSize         = {};
    state.settingsActiveTab       = 0;
    state.settingsGeneralScrollY  = 0.0f;
    state.settingsColorsScrollY   = 0.0f;

    state.theme.preset = ThemePreset::TwilightDark;
    state.theme.colors = makeTwilightDarkColors();
    state.languageId = "en";
    state.firstLaunchDone = false;
    state.activeSavedThemePath.clear();
    state.activeSavedThemeModified = false;
    state.borderlessWindow = false;

    filesystem::path settingsPath = findAppRootDir() / "settings.json";
    std::error_code ec;
    if (!filesystem::exists(settingsPath, ec))
        return;

    std::ifstream in(settingsPath, std::ios::binary);
    if (!in)
        return;

    try
    {
        std::ostringstream ss;
        ss << in.rdbuf();
        json doc = json::parse(ss.str());
        if (!doc.is_object())
            return;

        state.mouseInputsEnabled = doc.value("mouseInputsEnabled", state.mouseInputsEnabled);
        state.maxBlockUndoSteps  = std::clamp(doc.value("maxBlockUndoSteps", state.maxBlockUndoSteps), 10, 500);
        state.maxTextUndoSteps   = std::clamp(doc.value("maxTextUndoSteps",  state.maxTextUndoSteps),  10, 200);
        state.showCanvasGrid     = doc.value("showCanvasGrid", state.showCanvasGrid);
        state.editorMode         = (doc.value("editorMode", std::string("real")) == "easy")
                                    ? EditorMode::Easy
                                    : EditorMode::Real;
        state.templateScale      = std::clamp(doc.value("templateScale", state.templateScale), 0.6f, 2.0f);
        state.codeFontSize       = std::clamp(doc.value("codeFontSize",  state.codeFontSize),  10.0f, 36.0f);
        state.tutorialCompleted  = doc.value("tutorialCompleted", state.tutorialCompleted);
        state.lastProjectPath    = doc.value("lastProjectPath", std::string(""));
        state.languageId         = doc.value("languageId", state.languageId);
        state.firstLaunchDone    = doc.value("firstLaunchDone", state.firstLaunchDone);
        state.borderlessWindow   = doc.value("borderlessWindow", state.borderlessWindow);
        state.hideFloatSuffix    = doc.value("hideFloatSuffix", state.hideFloatSuffix);

        if (doc.contains("windowW") && doc.contains("windowH"))
        {
            state.savedWindowX            = doc.value("windowX", 0);
            state.savedWindowY            = doc.value("windowY", 0);
            state.savedWindowW            = std::max(640, doc.value("windowW", 1280));
            state.savedWindowH            = std::max(420, doc.value("windowH", 720));
            state.savedWindowMaximized    = doc.value("windowMaximized", true);
            state.hasSavedWindowPlacement = true;
        }

        if (doc.contains("settingsWinW") && doc.contains("settingsWinH"))
        {
            state.settingsWinPos.x       = doc.value("settingsWinX", 0.0f);
            state.settingsWinPos.y       = doc.value("settingsWinY", 0.0f);
            state.settingsWinSize.x      = std::max(320.0f, doc.value("settingsWinW", 580.0f));
            state.settingsWinSize.y      = std::max(260.0f, doc.value("settingsWinH", 520.0f));
            state.hasSavedSettingsWindow = true;
        }
        state.settingsActiveTab      = std::clamp(doc.value("settingsActiveTab", 0), 0, 1);
        state.settingsGeneralScrollY = std::max(0.0f, doc.value("settingsGeneralScrollY", 0.0f));
        state.settingsColorsScrollY  = std::max(0.0f, doc.value("settingsColorsScrollY",  0.0f));

        if (doc.contains("themePreset") && doc["themePreset"].is_string())
        {
            state.theme.preset = stringToPreset(doc["themePreset"].get<std::string>());
            state.activeSavedThemePath = doc.value("activeSavedThemePath", std::string(""));
        }

        if (state.theme.preset == ThemePreset::CuteeLight)
            state.theme.colors = makeCuteeLightColors();
        else
            state.theme.colors = makeTwilightDarkColors();

        if (state.theme.preset == ThemePreset::Custom && doc.contains("colors"))
            applyColorsFromJsonObject(doc["colors"], state.theme.colors);
    }
    catch (const std::exception& ex)
    {
        SDL_Log("Failed to parse settings.json: %s", ex.what());
    }
    refreshSavedThemesList(state);
}

bool saveAppSettings(const EditorState& state)
{
    filesystem::path settingsPath = findAppRootDir() / "settings.json";

    json doc = json::object();
    doc["mouseInputsEnabled"]   = state.mouseInputsEnabled;
    doc["maxBlockUndoSteps"]    = state.maxBlockUndoSteps;
    doc["maxTextUndoSteps"]     = state.maxTextUndoSteps;
    doc["showCanvasGrid"]       = state.showCanvasGrid;
    doc["editorMode"]           = (state.editorMode == EditorMode::Easy) ? "easy" : "real";
    doc["templateScale"]        = state.templateScale;
    doc["codeFontSize"]         = state.codeFontSize;
    doc["tutorialCompleted"]    = state.tutorialCompleted;
    doc["lastProjectPath"]      = state.lastProjectPath;
    doc["themePreset"]          = presetToString(state.theme.preset);
    doc["activeSavedThemePath"] = state.activeSavedThemePath;
    doc["languageId"]           = state.languageId;
    doc["firstLaunchDone"]      = state.firstLaunchDone;
    doc["borderlessWindow"]     = state.borderlessWindow;
    doc["hideFloatSuffix"]      = state.hideFloatSuffix;

    if (state.hasSavedWindowPlacement)
    {
        doc["windowX"]         = state.savedWindowX;
        doc["windowY"]         = state.savedWindowY;
        doc["windowW"]         = state.savedWindowW;
        doc["windowH"]         = state.savedWindowH;
        doc["windowMaximized"] = state.savedWindowMaximized;
    }

    if (state.hasSavedSettingsWindow)
    {
        doc["settingsWinX"] = state.settingsWinPos.x;
        doc["settingsWinY"] = state.settingsWinPos.y;
        doc["settingsWinW"] = state.settingsWinSize.x;
        doc["settingsWinH"] = state.settingsWinSize.y;
    }
    doc["settingsActiveTab"]      = state.settingsActiveTab;
    doc["settingsGeneralScrollY"] = state.settingsGeneralScrollY;
    doc["settingsColorsScrollY"]  = state.settingsColorsScrollY;

    if (state.theme.preset == ThemePreset::Custom)
        doc["colors"] = serializeColorsObject(state.theme.colors);

    std::ofstream out(settingsPath, std::ios::binary);
    if (!out)
        return false;

    out << doc.dump(2) << '\n';
    return bool(out);
}

#pragma endregion

#pragma region Shareable Theme Files & Native Dialogs

void refreshSavedThemesList(EditorState& state)
{
    state.savedThemes.clear();
    filesystem::path themesDir = findAppRootDir() / "Themes";
    std::error_code ec;
    if (!filesystem::is_directory(themesDir, ec))
        return;

    std::vector<filesystem::path> files;
    for (const auto& entry : filesystem::directory_iterator(themesDir, ec))
    {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".json")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    for (const filesystem::path& fp : files)
    {
        std::ifstream in(fp, std::ios::binary);
        if (!in) continue;
        try
        {
            std::ostringstream ss;
            ss << in.rdbuf();
            json doc = json::parse(ss.str());
            if (!doc.is_object() || !doc.contains("colors") || !doc["colors"].is_object())
                continue;

            SavedThemeEntry entry;
            entry.name = toUtf8(fp.stem());
            entry.filePath = toUtf8(fp);
            std::string baseStr = doc.value("basePreset", std::string("twilight_dark"));
            entry.basePreset = (baseStr == "cutee_light") ? ThemePreset::CuteeLight : ThemePreset::TwilightDark;
            entry.colors = (entry.basePreset == ThemePreset::CuteeLight) ? makeCuteeLightColors() : makeTwilightDarkColors();
            applyColorsFromJsonObject(doc["colors"], entry.colors);
            state.savedThemes.push_back(std::move(entry));
        }
        catch (...) {}
    }
}

bool saveThemeOverwriteActive(EditorState& state, std::string& outError)
{
    if (state.activeSavedThemePath.empty())
    {
        outError = "No active saved theme selected :c";
        return false;
    }

    if (!exportThemeToFile(state, state.activeSavedThemePath, outError))
        return false;

    state.activeSavedThemeModified = false;
    refreshSavedThemesList(state);
    saveAppSettings(state);
    return true;
}

bool revertActiveSavedTheme(EditorState& state, std::string& outError)
{
    if (state.activeSavedThemePath.empty())
    {
        outError = "No active saved theme selected :c";
        return false;
    }

    if (!importThemeFromFile(state, state.activeSavedThemePath, outError))
        return false;

    state.activeSavedThemeModified = false;
    refreshSavedThemesList(state);
    saveAppSettings(state);
    return true;
}

bool exportThemeToFile(const EditorState& state, const std::string& filePath, std::string& outError)
{
    filesystem::path outPath = fromUtf8(filePath.c_str());
    if (outPath.extension().empty())
        outPath.replace_extension(".json");

    json doc = json::object();
    doc["cuteeThemeVersion"] = 1;
    doc["basePreset"]        = presetToString(state.theme.preset);
    doc["colors"]            = serializeColorsObject(state.theme.colors);

    std::ofstream out(outPath, std::ios::binary);
    if (!out)
    {
        outError = "Could not write theme file :c";
        return false;
    }

    out << doc.dump(2) << '\n';
    return true;
}

bool importThemeFromFile(EditorState& state, const std::string& filePath, std::string& outError)
{
    filesystem::path inPath = fromUtf8(filePath.c_str());
    std::ifstream in(inPath, std::ios::binary);
    if (!in)
    {
        outError = "Could not open theme file :c";
        return false;
    }

    try
    {
        std::ostringstream ss;
        ss << in.rdbuf();
        json doc = json::parse(ss.str());
        if (!doc.is_object() || !doc.contains("colors") || !doc["colors"].is_object())
        {
            outError = "Invalid theme JSON (missing 'colors' object) :c";
            return false;
        }

        std::string baseStr = doc.value("basePreset", std::string("twilight_dark"));
        CuteeColors loaded = (baseStr == "cutee_light") ? makeCuteeLightColors() : makeTwilightDarkColors();
        applyColorsFromJsonObject(doc["colors"], loaded);

        state.theme.preset = ThemePreset::Custom;
        state.theme.colors = loaded;
        return true;
    }
    catch (const std::exception& ex)
    {
        outError = std::string("Theme JSON error: ") + ex.what();
        return false;
    }
}

static const SDL_DialogFileFilter kThemeFileFilters[] = {
    { "CuteeBlocks Theme (*.json)", "json" },
    { "All Files (*.*)", "*" }
};

static filesystem::path getThemesDefaultDir()
{
    filesystem::path themesDir = findAppRootDir() / "Themes";
    std::error_code ec;
    filesystem::create_directories(themesDir, ec);
    return themesDir;
}

static void SDLCALL onThemeImportDialogDone(void* userdata, const char* const* filelist, int)
{
    EditorState* state = static_cast<EditorState*>(userdata);
    if (!state || !state->themeDialogMutex || !filelist || !filelist[0] || !filelist[0][0])
        return;

    SDL_LockMutex(state->themeDialogMutex);
    state->pendingThemeAction = EditorState::PendingThemeDialog::Import;
    state->pendingThemePath   = filelist[0];
    SDL_UnlockMutex(state->themeDialogMutex);
}

static void SDLCALL onThemeExportDialogDone(void* userdata, const char* const* filelist, int)
{
    EditorState* state = static_cast<EditorState*>(userdata);
    if (!state || !state->themeDialogMutex || !filelist || !filelist[0] || !filelist[0][0])
        return;

    SDL_LockMutex(state->themeDialogMutex);
    state->pendingThemeAction = EditorState::PendingThemeDialog::Export;
    state->pendingThemePath   = filelist[0];
    SDL_UnlockMutex(state->themeDialogMutex);
}

void openThemeImportDialog(EditorState& state)
{
    if (!state.themeDialogMutex)
        state.themeDialogMutex = SDL_CreateMutex();

    std::string defLoc = toUtf8(getThemesDefaultDir() / "");
    SDL_ShowOpenFileDialog(onThemeImportDialogDone, &state, state.mainWindow,
                           kThemeFileFilters, 2, defLoc.c_str(), false);
}

void openThemeExportDialog(EditorState& state)
{
    if (!state.themeDialogMutex)
        state.themeDialogMutex = SDL_CreateMutex();

    std::string defLoc = toUtf8(getThemesDefaultDir() / "my_theme.json");
    SDL_ShowSaveFileDialog(onThemeExportDialogDone, &state, state.mainWindow,
                           kThemeFileFilters, 2, defLoc.c_str());
}

void pollThemeDialogs(EditorState& state)
{
    if (!state.themeDialogMutex)
        return;

    EditorState::PendingThemeDialog action = EditorState::PendingThemeDialog::None;
    std::string path;

    SDL_LockMutex(state.themeDialogMutex);
    if (state.pendingThemeAction != EditorState::PendingThemeDialog::None)
    {
        action = state.pendingThemeAction;
        path   = std::move(state.pendingThemePath);
        state.pendingThemeAction = EditorState::PendingThemeDialog::None;
        state.pendingThemePath.clear();
    }
    SDL_UnlockMutex(state.themeDialogMutex);

    if (action == EditorState::PendingThemeDialog::Import)
    {
        std::string err;
        if (importThemeFromFile(state, path, err))
        {
            applyCuteeTheme(state);
            saveAppSettings(state);
            state.buildStatusText      = "Loaded custom theme! :D";
            state.buildStatusError     = false;
            state.buildStatusTimestamp = SDL_GetTicks();
            state.activeSavedThemePath = path;
            state.activeSavedThemeModified = false;
            refreshSavedThemesList(state);
        }
        else
        {
            state.buildStatusText      = err;
            state.buildStatusError     = true;
            state.buildStatusTimestamp = SDL_GetTicks();
        }
    }
    else if (action == EditorState::PendingThemeDialog::Export)
    {
        std::string err;
        if (exportThemeToFile(state, path, err))
        {
            state.buildStatusText      = "Exported theme! :D";
            state.buildStatusError     = false;
            state.buildStatusTimestamp = SDL_GetTicks();
            filesystem::path savedPath = fromUtf8(path.c_str());
            if (savedPath.extension().empty())
                savedPath.replace_extension(".json");
            state.activeSavedThemePath = toUtf8(savedPath);
            state.activeSavedThemeModified = false;
            refreshSavedThemesList(state);
            saveAppSettings(state);
        }
        else
        {
            state.buildStatusText      = err;
            state.buildStatusError     = true;
            state.buildStatusTimestamp = SDL_GetTicks();
        }
    }
}

#pragma endregion