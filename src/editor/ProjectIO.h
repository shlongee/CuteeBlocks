// ProjectIO.h : Saving/loading .json block projects, native SDL3 file pickers, window title, and unsaved prompts
#pragma once

#include <string>

struct EditorState;

// Actions that check for unsaved changes first before replacing or closing the current project
enum class PendingUnsavedAction
{
    None,
    NewProject,
    OpenProject,
    LoadStarter,
    LoadNoodleJump,
    StartTutorial,
    QuitApp
};

// Updates OS window title bar: "CuteeBlocks! - MyGame.json*"
void updateWindowTitle(const EditorState& state);

// Marks current project dirty (with *) unless suppressed during initial load/spawn
void markProjectDirty(EditorState& state);

// Direct file save / load
bool saveProjectToFile(EditorState& state, const std::string& filePath);
bool loadProjectFromFile(EditorState& state, const std::string& filePath);

// Starts a blank canvas with 1 "On launch" Hat block, or loads the Catch the Coin! starter game
void createNewBlankProject(EditorState& state);
void loadStarterMiniGameProject(EditorState& state);
void loadNoodleJumpExampleProject(EditorState& state);

// Runs an action right away if clean, or opens the "Save changes?" modal if unsaved changes exist
void requestProjectAction(EditorState& state, PendingUnsavedAction action);
void executeUnsavedActionNow(EditorState& state, PendingUnsavedAction action);

// Opens native SDL3 Open/Save dialogs (Save writes straight to currentProjectPath if !saveAs && path exists)
void openProjectOpenDialog(EditorState& state);
void openProjectSaveDialog(EditorState& state, bool saveAs, PendingUnsavedAction afterSaveAction = PendingUnsavedAction::None);

// Polls finished Open/Save project dialogs safely on the main UI thread
void pollProjectDialogs(EditorState& state);