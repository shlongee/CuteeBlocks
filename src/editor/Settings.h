// Settings.h : Loads/saves settings.json and handles shareable theme .json import/export dialogs
#pragma once

#include <string>

struct EditorState;

// Load settings.json from the app root folder (falls back to clean defaults if missing)
void loadAppSettings(EditorState& state);

// Write settings.json to the app root folder
bool saveAppSettings(const EditorState& state);

// Export/import standalone shareable theme .json files
bool exportThemeToFile(const EditorState& state, const std::string& filePath, std::string& outError);
bool importThemeFromFile(EditorState& state, const std::string& filePath, std::string& outError);

// Native SDL3 file picker dialogs for sharing/loading custom themes
void openThemeImportDialog(EditorState& state);
void openThemeExportDialog(EditorState& state);

// Polls finished theme file dialogs safely on the main UI thread
void pollThemeDialogs(EditorState& state);