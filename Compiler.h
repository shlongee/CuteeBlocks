#pragma once

#include <SDL3/SDL.h>
#include <string>

struct BuildResult
{
	bool success = false;
	std::string statusText; // Short 1-line message for the bottom status bar
	std::string fullLog; // Full compiler output (goes to VS Output window)
};

// Saves 'cppSource' to Compiled_Project/main.cpp, compiles it with w64devkit + Raylib,
// launches Game.exe :D  
// Tracks `runningGameProcess` so old windows close cleanly on rebuild
BuildResult buildAndRunCpp(const std::string& cppSource, SDL_Process*& runningGameProcess);