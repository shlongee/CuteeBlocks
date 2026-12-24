// StarterGame.h : Extracts embedded starter assets (kitty PNGs + Unicode font) and builds the showcase mini-game!
#pragma once

#include "Editor.h"

// Writes embedded kitty_0.png, kitty_1.png & font.ttf into "Your Project/assets/" if missing or outdated
void ensureStarterAssetsExtracted();

// Builds the localized 3-tab "Kitty Coin Catcher!" showcase game across Main, Player, and Coins & UI tabs
void spawnStarterBlocks(EditorState& state);

// Builds the playable vertical "Noodle Jump" showcasing VFX & spring physics!
void spawnNoodleJumpBlocks(EditorState& state);