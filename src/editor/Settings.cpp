// Settings.cpp : Persistent settings.json (window placement, preferences, themes) and shareable theme .json dialogs

#include "Settings.h"
#include "CuteeTheme.h"
#include "CuteeUtils.h"
#include "Editor.h"
#include "Localization.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

namespace filesystem = std::filesystem;
using json = nlohmann::json;

#pragma region Preset & Color Helpers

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

static ThemePreset stringToPreset(const std::string& presetText)
{
    if (presetText == "cutee_light") return ThemePreset::CuteeLight;
    if (presetText == "custom")      return ThemePreset::Custom;
    return ThemePreset::TwilightDark;
}

static json serializeColorsObject(CuteeColors colorsCopy)
{
    json object = json::object();
    for (const ThemeColorSlot& slot : getThemeColorSlots(colorsCopy))
        object[slot.key] = vec4ToHexRgba(*slot.value);
    return object;
}

static void applyColorsFromJsonObject(const json& object, CuteeColors& targetColors)
{
    if (!object.is_object())
        return;

    for (const ThemeColorSlot& slot : getThemeColorSlots(targetColors))
    {
        if (object.contains(slot.key) && object[slot.key].is_string())
        {
            ImVec4 parsed{};
            if (parseHexRgba(object[slot.key].get<std::string>(), parsed))
                *slot.value = parsed;
        }
    }
}

static bool areColorPalettesEqual(CuteeColors leftCopy, CuteeColors rightCopy)
{
    auto leftSlots  = getThemeColorSlots(leftCopy);
    auto rightSlots = getThemeColorSlots(rightCopy);
    if (leftSlots.size() != rightSlots.size())
        return false;

    constexpr float kEpsilon = 0.002f;
    for (std::size_t index = 0; index < leftSlots.size(); index++)
    {
        const ImVec4& left  = *leftSlots[index].value;
        const ImVec4& right = *rightSlots[index].value;
        if (std::abs(left.x - right.x) > kEpsilon ||
            std::abs(left.y - right.y) > kEpsilon ||
            std::abs(left.z - right.z) > kEpsilon ||
            std::abs(left.w - right.w) > kEpsilon)
        {
            return false;
        }
    }
    return true;
}

static void setStatusMessage(EditorState& state, const std::string& message, bool isError)
{
    state.status.text      = message;
    state.status.isError   = isError;
    state.status.timestamp = SDL_GetTicks();
}

#pragma endregion

#pragma region settings.json Load & Save

void loadAppSettings(EditorState& state)
{
    // Initialize clean defaults first so partial or missing files behave predictably
    state.textEdit.mouseInputsEnabled = true;
    state.textEdit.maxTextUndoSteps   = 50;
    state.history.maxBlockUndoSteps   = 100;
    state.sidebar.templateScale       = 1.0f;
    state.codePane.fontSize           = 18.0f;
    state.codePane.bgStyle            = TextEditor::CodeBgStyle{};

    state.settings.showCanvasGrid     = true;
    state.settings.tutorialCompleted  = false;
    state.settings.hideFloatSuffix    = false;
    state.settings.editorMode         = EditorMode::Real;
    state.settings.languageId         = "en";
    state.settings.firstLaunchDone    = false;
    state.settings.lastProjectPath.clear();
    state.settings.ignoredUpdateFiles.clear();

    resetKeybindsToDefaults(state.keybinds);

    state.window.hasSavedPlacement = false;
    state.window.savedX            = 0;
    state.window.savedY            = 0;
    state.window.savedWidth        = 1280;
    state.window.savedHeight       = 720;
    state.window.savedMaximized    = true;
    state.window.borderlessWindow  = false;

    state.settings.hasSavedWindow = false;
    state.settings.windowPosition = {};
    state.settings.windowSize     = {};
    state.settings.activeTab      = 0;
    state.settings.generalScrollY = 0.0f;
    state.settings.colorsScrollY  = 0.0f;

    setThemePreset(state, ThemePreset::TwilightDark);
    state.activeSavedThemePath.clear();
    state.activeSavedThemeModified = false;

    // Mark settings initialized before touching disk so shutdown saving is safe even if no file existed yet
    state.settings.loaded = true;

    filesystem::path settingsPath = findAppRootDir() / "settings.json";
    std::error_code errorCode;
    if (!filesystem::exists(settingsPath, errorCode))
    {
        refreshSavedThemesList(state);
        return;
    }

    std::ifstream input(settingsPath, std::ios::binary);
    if (!input)
    {
        refreshSavedThemesList(state);
        return;
    }

    try
    {
        std::ostringstream buffer;
        buffer << input.rdbuf();
        json document = json::parse(buffer.str());
        if (!document.is_object())
        {
            refreshSavedThemesList(state);
            return;
        }

        state.textEdit.mouseInputsEnabled = document.value("mouseInputsEnabled", state.textEdit.mouseInputsEnabled);
        state.history.maxBlockUndoSteps   = std::clamp(document.value("maxBlockUndoSteps", state.history.maxBlockUndoSteps), 10, 500);
        state.textEdit.maxTextUndoSteps   = std::clamp(document.value("maxTextUndoSteps", state.textEdit.maxTextUndoSteps), 10, 200);
        state.settings.showCanvasGrid     = document.value("showCanvasGrid", state.settings.showCanvasGrid);
        state.settings.editorMode         = (document.value("editorMode", std::string("real")) == "easy")
                                              ? EditorMode::Easy
                                              : EditorMode::Real;
        state.sidebar.templateScale       = std::clamp(document.value("templateScale", state.sidebar.templateScale), 0.6f, 2.0f);
        state.codePane.fontSize           = std::clamp(document.value("codeFontSize", state.codePane.fontSize), 10.0f, 36.0f);
        state.settings.tutorialCompleted  = document.value("tutorialCompleted", state.settings.tutorialCompleted);
        state.settings.lastProjectPath    = document.value("lastProjectPath", std::string(""));
        state.settings.languageId         = document.value("languageId", state.settings.languageId);
        state.settings.firstLaunchDone    = document.value("firstLaunchDone", state.settings.firstLaunchDone);
        state.window.borderlessWindow     = document.value("borderlessWindow", state.window.borderlessWindow);
        state.settings.hideFloatSuffix    = document.value("hideFloatSuffix", state.settings.hideFloatSuffix);

        if (document.contains("ignoredUpdateFiles") && document["ignoredUpdateFiles"].is_array())
        {
            for (const json& item : document["ignoredUpdateFiles"])
            {
                if (item.is_string())
                    state.settings.ignoredUpdateFiles.push_back(item.get<std::string>());
            }
        }

        loadKeybindsFromJson(state.keybinds, document);

        if (document.contains("codeBgStyle") && document["codeBgStyle"].is_object())
        {
            const json& bg = document["codeBgStyle"];
            auto& s = state.codePane.bgStyle;
            s.lineSpacing      = std::clamp(bg.value("lineSpacing", s.lineSpacing), 1.0f, 2.5f);
            s.stepY            = std::clamp(bg.value("stepY", s.stepY), 0.5f, 10.0f);
            s.blockPadX        = std::clamp(bg.value("blockPadX", s.blockPadX), 0.0f, 16.0f);
            s.innerPadX        = std::clamp(bg.value("innerPadX", s.innerPadX), 0.0f, 12.0f);
            s.pillPadX         = std::clamp(bg.value("pillPadX", s.pillPadX), 0.0f, 12.0f);
            s.spineWidthGlyphs = std::clamp(bg.value("spineWidthGlyphs", s.spineWidthGlyphs), 0.5f, 4.0f);
            s.blockRounding    = std::clamp(bg.value("blockRounding", s.blockRounding), 0.0f, 12.0f);
            s.stringRounding   = std::clamp(bg.value("stringRounding", s.stringRounding), 0.0f, 12.0f);
            s.colorRounding    = std::clamp(bg.value("colorRounding", s.colorRounding), 0.0f, 12.0f);
            s.borderThickness  = std::clamp(bg.value("borderThickness", s.borderThickness), 0.0f, 4.0f);
            s.hexTipMax        = std::clamp(bg.value("hexTipMax", s.hexTipMax), 1.0f, 14.0f);
            s.octagonCutMax    = std::clamp(bg.value("octagonCutMax", s.octagonCutMax), 1.0f, 12.0f);
            if (bg.contains("shapeInsetY") && bg["shapeInsetY"].is_array())
            {
                for (int i = 0; i < 8 && i < int(bg["shapeInsetY"].size()); i++)
                    if (bg["shapeInsetY"][i].is_number())
                        s.shapeInsetY[i] = std::clamp(bg["shapeInsetY"][i].get<float>(), -6.0f, 12.0f);
            }
            if (bg.contains("shapePadX") && bg["shapePadX"].is_array())
            {
                for (int i = 0; i < 8 && i < int(bg["shapePadX"].size()); i++)
                    if (bg["shapePadX"][i].is_number())
                        s.shapePadX[i] = std::clamp(bg["shapePadX"][i].get<float>(), -6.0f, 12.0f);
            }
        }

        if (document.contains("windowW") && document.contains("windowH"))
        {
            state.window.savedX            = document.value("windowX", 0);
            state.window.savedY            = document.value("windowY", 0);
            state.window.savedWidth        = std::max(640, document.value("windowW", 1280));
            state.window.savedHeight       = std::max(420, document.value("windowH", 720));
            state.window.savedMaximized    = document.value("windowMaximized", true);
            state.window.hasSavedPlacement = true;
        }

        if (document.contains("settingsWinW") && document.contains("settingsWinH"))
        {
            state.settings.windowPosition.x = document.value("settingsWinX", 0.0f);
            state.settings.windowPosition.y = document.value("settingsWinY", 0.0f);
            state.settings.windowSize.x     = std::max(320.0f, document.value("settingsWinW", 580.0f));
            state.settings.windowSize.y     = std::max(260.0f, document.value("settingsWinH", 520.0f));
            state.settings.hasSavedWindow   = true;
        }
        state.settings.activeTab      = std::clamp(document.value("settingsActiveTab", 0), 0, 3);
        state.settings.generalScrollY = std::max(0.0f, document.value("settingsGeneralScrollY", 0.0f));
        state.settings.colorsScrollY  = std::max(0.0f, document.value("settingsColorsScrollY", 0.0f));

        if (document.contains("themePreset") && document["themePreset"].is_string())
        {
            state.theme.preset         = stringToPreset(document["themePreset"].get<std::string>());
            state.activeSavedThemePath = document.value("activeSavedThemePath", std::string(""));
        }

        if (state.theme.preset == ThemePreset::CuteeLight)
            state.theme.baseIsLight = true;
        else if (state.theme.preset == ThemePreset::TwilightDark)
            state.theme.baseIsLight = false;
        else
            state.theme.baseIsLight = document.value("themeBaseIsLight", false);

        state.theme.colors = state.theme.baseIsLight ? makeCuteeLightColors() : makeTwilightDarkColors();

        if (state.theme.preset == ThemePreset::Custom && document.contains("colors"))
            applyColorsFromJsonObject(document["colors"], state.theme.colors);
    }
    catch (const std::exception& error)
    {
        SDL_Log("Failed to parse settings.json: %s", error.what());
    }

    refreshSavedThemesList(state);

    // Flag unsaved theme edits if settings.json colors diverge from the referenced Themes/*.json file
    if (!state.activeSavedThemePath.empty())
    {
        for (const SavedThemeEntry& entry : state.savedThemes)
        {
            if (entry.filePath == state.activeSavedThemePath)
            {
                state.activeSavedThemeModified = !areColorPalettesEqual(state.theme.colors, entry.colors);
                break;
            }
        }
    }
}

bool saveAppSettings(const EditorState& state)
{
    if (!state.settings.loaded || isDiskWritesDeferred())
        return false;

    filesystem::path settingsPath = findAppRootDir() / "settings.json";

    json document = json::object();
    document["mouseInputsEnabled"]   = state.textEdit.mouseInputsEnabled;
    document["maxBlockUndoSteps"]    = state.history.maxBlockUndoSteps;
    document["maxTextUndoSteps"]     = state.textEdit.maxTextUndoSteps;
    document["showCanvasGrid"]       = state.settings.showCanvasGrid;
    document["editorMode"]           = (state.settings.editorMode == EditorMode::Easy) ? "easy" : "real";
    document["templateScale"]        = state.sidebar.templateScale;
    document["codeFontSize"]         = state.codePane.fontSize;
    document["tutorialCompleted"]    = state.settings.tutorialCompleted;
    document["lastProjectPath"]      = state.settings.lastProjectPath;
    document["themePreset"]          = presetToString(state.theme.preset);
    document["themeBaseIsLight"]     = state.theme.baseIsLight;
    document["activeSavedThemePath"] = state.activeSavedThemePath;
    document["languageId"]           = state.settings.languageId;
    document["firstLaunchDone"]      = state.settings.firstLaunchDone;
    document["borderlessWindow"]     = state.window.borderlessWindow;
    document["hideFloatSuffix"]      = state.settings.hideFloatSuffix;

    if (!state.settings.ignoredUpdateFiles.empty())
        document["ignoredUpdateFiles"] = state.settings.ignoredUpdateFiles;

    if (state.keybinds.initialized)
        document["keybinds"] = serializeKeybindsToJson(state.keybinds);

    {
        const auto& s = state.codePane.bgStyle;
        json insets = json::array();
        json pads   = json::array();
        for (int i = 0; i < 8; i++)
        {
            insets.push_back(s.shapeInsetY[i]);
            pads.push_back(s.shapePadX[i]);
        }
        document["codeBgStyle"] = {
            { "lineSpacing",      s.lineSpacing },
            { "stepY",            s.stepY },
            { "blockPadX",        s.blockPadX },
            { "innerPadX",        s.innerPadX },
            { "pillPadX",         s.pillPadX },
            { "spineWidthGlyphs", s.spineWidthGlyphs },
            { "blockRounding",    s.blockRounding },
            { "stringRounding",   s.stringRounding },
            { "colorRounding",    s.colorRounding },
            { "borderThickness",  s.borderThickness },
            { "hexTipMax",        s.hexTipMax },
            { "octagonCutMax",    s.octagonCutMax },
            { "shapeInsetY",      insets },
            { "shapePadX",        pads }
        };
    }

    if (state.window.hasSavedPlacement)
    {
        document["windowX"]         = state.window.savedX;
        document["windowY"]         = state.window.savedY;
        document["windowW"]         = state.window.savedWidth;
        document["windowH"]         = state.window.savedHeight;
        document["windowMaximized"] = state.window.savedMaximized;
    }

    if (state.settings.hasSavedWindow)
    {
        document["settingsWinX"] = state.settings.windowPosition.x;
        document["settingsWinY"] = state.settings.windowPosition.y;
        document["settingsWinW"] = state.settings.windowSize.x;
        document["settingsWinH"] = state.settings.windowSize.y;
    }
    document["settingsActiveTab"]      = state.settings.activeTab;
    document["settingsGeneralScrollY"] = state.settings.generalScrollY;
    document["settingsColorsScrollY"]  = state.settings.colorsScrollY;

    if (state.theme.preset == ThemePreset::Custom)
        document["colors"] = serializeColorsObject(state.theme.colors);

    return writeTextFileAtomic(settingsPath, document.dump(2) + '\n');
}

#pragma endregion

#pragma region Shareable Theme Files & Native Dialogs

void refreshSavedThemesList(EditorState& state)
{
    state.savedThemes.clear();
    filesystem::path themesDir = findAppRootDir() / "Themes";
    std::error_code errorCode;
    if (!filesystem::is_directory(themesDir, errorCode))
        return;

    std::vector<filesystem::path> files;
    for (const auto& entry : filesystem::directory_iterator(themesDir, errorCode))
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

        try
        {
            std::ostringstream buffer;
            buffer << input.rdbuf();
            json document = json::parse(buffer.str());
            if (!document.is_object() || !document.contains("colors") || !document["colors"].is_object())
            {
                SDL_Log("Skipping invalid theme file '%s': missing 'colors' object", toUtf8(filePath).c_str());
                continue;
            }

            SavedThemeEntry entry;
            entry.name        = toUtf8(filePath.stem());
            entry.filePath    = toUtf8(filePath);
            std::string base  = document.value("basePreset", std::string("twilight_dark"));
            entry.baseIsLight = (base == "cutee_light") || document.value("baseIsLight", false);
            entry.basePreset  = entry.baseIsLight ? ThemePreset::CuteeLight : ThemePreset::TwilightDark;
            entry.colors      = entry.baseIsLight ? makeCuteeLightColors() : makeTwilightDarkColors();
            applyColorsFromJsonObject(document["colors"], entry.colors);
            state.savedThemes.push_back(std::move(entry));
        }
        catch (const std::exception& error)
        {
            SDL_Log("Failed to parse theme file '%s': %s", toUtf8(filePath).c_str(), error.what());
        }
    }
}

bool saveThemeOverwriteActive(EditorState& state, std::string& outError)
{
    if (state.activeSavedThemePath.empty())
    {
        outError = translateText(state, "settings.theme_no_active", "No active saved theme selected :c");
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
        outError = translateText(state, "settings.theme_no_active", "No active saved theme selected :c");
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
    filesystem::path outputPath = fromUtf8(filePath.c_str());
    if (outputPath.extension().empty())
        outputPath.replace_extension(".json");

    // Always store the underlying light/dark base preset so future new color slots inherit matching defaults
    std::string basePresetName = state.theme.baseIsLight ? "cutee_light" : "twilight_dark";

    json document = json::object();
    document["cuteeThemeVersion"] = 1;
    document["basePreset"]        = basePresetName;
    document["baseIsLight"]       = state.theme.baseIsLight;
    document["colors"]            = serializeColorsObject(state.theme.colors);

    if (!writeTextFileAtomic(outputPath, document.dump(2) + '\n'))
    {
        outError = translateText(state, "settings.theme_write_error", "Could not write theme file :c");
        return false;
    }
    return true;
}

bool importThemeFromFile(EditorState& state, const std::string& filePath, std::string& outError)
{
    filesystem::path inputPath = fromUtf8(filePath.c_str());
    std::ifstream input(inputPath, std::ios::binary);
    if (!input)
    {
        outError = translateText(state, "settings.theme_open_error", "Could not open theme file :c");
        return false;
    }

    try
    {
        std::ostringstream buffer;
        buffer << input.rdbuf();
        json document = json::parse(buffer.str());
        if (!document.is_object() || !document.contains("colors") || !document["colors"].is_object())
        {
            outError = translateText(state, "settings.theme_invalid_json", "Invalid theme JSON (missing 'colors' object) :c");
            return false;
        }

        std::string base = document.value("basePreset", std::string("twilight_dark"));
        bool isLight     = (base == "cutee_light") || document.value("baseIsLight", false);
        CuteeColors loadedColors = isLight ? makeCuteeLightColors() : makeTwilightDarkColors();
        applyColorsFromJsonObject(document["colors"], loadedColors);

        state.theme.preset      = ThemePreset::Custom;
        state.theme.baseIsLight = isLight;
        state.theme.colors      = loadedColors;
        return true;
    }
    catch (const std::exception& error)
    {
        outError = std::string("Theme JSON error: ") + error.what();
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
    std::error_code errorCode;
    filesystem::create_directories(themesDir, errorCode);
    return themesDir;
}

static void SDLCALL onThemeImportDialogDone(void* userData, const char* const* fileList, int)
{
    EditorState* state = static_cast<EditorState*>(userData);
    if (!state || !state->themeDialogMutex || !fileList || !fileList[0] || !fileList[0][0])
        return;

    SDL_LockMutex(state->themeDialogMutex);
    state->pendingThemeDialogAction = EditorState::PendingThemeDialogAction::Import;
    state->pendingThemeDialogPath   = fileList[0];
    SDL_UnlockMutex(state->themeDialogMutex);
}

static void SDLCALL onThemeExportDialogDone(void* userData, const char* const* fileList, int)
{
    EditorState* state = static_cast<EditorState*>(userData);
    if (!state || !state->themeDialogMutex || !fileList || !fileList[0] || !fileList[0][0])
        return;

    SDL_LockMutex(state->themeDialogMutex);
    state->pendingThemeDialogAction = EditorState::PendingThemeDialogAction::Export;
    state->pendingThemeDialogPath   = fileList[0];
    SDL_UnlockMutex(state->themeDialogMutex);
}

void openThemeImportDialog(EditorState& state)
{
    if (!state.themeDialogMutex)
        state.themeDialogMutex = SDL_CreateMutex();

    std::string defaultLocation = toUtf8(getThemesDefaultDir() / "");
    SDL_ShowOpenFileDialog(onThemeImportDialogDone, &state, state.window.mainWindow,
                           kThemeFileFilters, 2, defaultLocation.c_str(), false);
}

void openThemeExportDialog(EditorState& state)
{
    if (!state.themeDialogMutex)
        state.themeDialogMutex = SDL_CreateMutex();

    std::string defaultLocation = toUtf8(getThemesDefaultDir() / "my_theme.json");
    SDL_ShowSaveFileDialog(onThemeExportDialogDone, &state, state.window.mainWindow,
                           kThemeFileFilters, 2, defaultLocation.c_str());
}

void pollThemeDialogs(EditorState& state)
{
    if (!state.themeDialogMutex)
        return;

    EditorState::PendingThemeDialogAction action = EditorState::PendingThemeDialogAction::None;
    std::string selectedPath;

    SDL_LockMutex(state.themeDialogMutex);
    if (state.pendingThemeDialogAction != EditorState::PendingThemeDialogAction::None)
    {
        action       = state.pendingThemeDialogAction;
        selectedPath = std::move(state.pendingThemeDialogPath);
        state.pendingThemeDialogAction = EditorState::PendingThemeDialogAction::None;
        state.pendingThemeDialogPath.clear();
    }
    SDL_UnlockMutex(state.themeDialogMutex);

    if (action == EditorState::PendingThemeDialogAction::Import)
    {
        std::string error;
        if (importThemeFromFile(state, selectedPath, error))
        {
            applyCuteeTheme(state);
            state.activeSavedThemePath     = selectedPath;
            state.activeSavedThemeModified = false;
            refreshSavedThemesList(state);
            saveAppSettings(state);
            setStatusMessage(state, translateText(state, "settings.theme_loaded", "Loaded custom theme! :D"), false);
        }
        else
        {
            setStatusMessage(state, error, true);
        }
    }
    else if (action == EditorState::PendingThemeDialogAction::Export)
    {
        std::string error;
        if (exportThemeToFile(state, selectedPath, error))
        {
            filesystem::path savedPath = fromUtf8(selectedPath.c_str());
            if (savedPath.extension().empty())
                savedPath.replace_extension(".json");
            state.activeSavedThemePath     = toUtf8(savedPath);
            state.activeSavedThemeModified = false;
            refreshSavedThemesList(state);
            saveAppSettings(state);
            setStatusMessage(state, translateText(state, "settings.theme_exported", "Exported theme! :D"), false);
        }
        else
        {
            setStatusMessage(state, error, true);
        }
    }
}

#pragma endregion