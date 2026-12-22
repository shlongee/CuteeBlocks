// Settings.h : Loads/saves settings.json, scans Themes/*.json library, and handles safe overwrite/revert/dialogs
#pragma once

#include <string>

struct EditorState;

void loadAppSettings(EditorState& state);
bool saveAppSettings(const EditorState& state);

// Scans Themes/ folder for *.json theme files so they appear in the Settings dropdown
void refreshSavedThemesList(EditorState& state);

// Safely overwrites or reverts the currently active saved theme file
bool saveThemeOverwriteActive(EditorState& state, std::string& outError);
bool revertActiveSavedTheme(EditorState& state, std::string& outError);

bool exportThemeToFile(const EditorState& state, const std::string& filePath, std::string& outError);
bool importThemeFromFile(EditorState& state, const std::string& filePath, std::string& outError);

void openThemeImportDialog(EditorState& state);
void openThemeExportDialog(EditorState& state);
void pollThemeDialogs(EditorState& state);