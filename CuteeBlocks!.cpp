// CuteeBlocks!.cpp : Defines the entry point for the application.
//

#include "CuteeBlocks!.h"
#include <SDL3/SDL.h> // for the easy window creation & shape drawing
#include <algorithm> // for the `std::clamp` and 'std::sort`
#include <vector> // for the `std::vector`
#include <format> // To format strings


// To store the Block parameters in one place
struct Block { 
	SDL_FRect rect; 
	SDL_Color color; 
	std::string label; 
	std::string info;
	std::string docUrl;
	int id; 
	bool selected = false; 
};

// Bundling editor variables in one state
struct EditorState { 
	std::vector<Block> blocks; 
	std::vector<Block> codeOrder;  
	int draggedIndex = -1; 
	int hoveredIndex = -1;
	float mousePosX = 0.0f;
	float mousePosY = 0.0f;
	float zoom = 1.0f;
	float grabOffsetX = 0.0f;
	float grabOffsetY = 0.0f;
	float lineStep = 18.0f;
	float codeStartY = 84.0f;
	float dividerX = 480.0f;
	SDL_FRect codePane = { dividerX, 0.0f, 800.0f - dividerX, 600.0f };
	SDL_FRect darkBar = { 12.0f, 558.0f, dividerX - 24.0f, 30.0f };
};

static bool isHigher(const Block& a, const Block& b)
{
	return a.rect.y < b.rect.y;
}

// ----------------------------------------------------------------
// Code Pane function
// ----------------------------------------------------------------
static void drawCodePane(SDL_Renderer* renderer, EditorState& state)
{
	SDL_SetRenderDrawColor(renderer, 35, 38, 52, 255);
	SDL_RenderFillRect(renderer, &state.codePane);
	SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
	SDL_RenderDebugText(renderer, state.dividerX + 16.0f, 16.0f, "// Generated C++:");
	float lineY = 48.0f;
	SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "#include <iostream>");
	lineY += state.lineStep;
	SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "int main() {");
	lineY += state.lineStep;

	// Draw blocks code lines in order defined by y values of each block
	state.codeOrder = state.blocks;
	std::sort(state.codeOrder.begin(), state.codeOrder.end(), isHigher);
	for (const Block& b : state.codeOrder)
	{
		std::string line = " " + b.label;
		if (b.selected)
		{
			SDL_FRect lineBg = { state.dividerX + 8.0f, lineY - 3.0f, 800.0f - state.dividerX - 16.0f, 14.0f };
			SDL_SetRenderDrawColor(renderer, 70, 78, 115, 255);
			SDL_RenderFillRect(renderer, &lineBg);
			SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
		}
		SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, line.c_str());
		lineY += state.lineStep;
	}
	SDL_RenderDebugText(renderer, state.dividerX + 16.0f, lineY, "}");
}

// -------------------------------------------------------------------
// Block rendering function!
// -------------------------------------------------------------------
static void drawBlocks(SDL_Renderer* renderer, const EditorState& state)
{
	SDL_SetRenderScale(renderer, state.zoom, state.zoom);

	// `Block&` edits the real item, `const Block&` just reads it without copying!
	for (const Block& b : state.blocks) // for each b in blocks
	{
		SDL_SetRenderDrawColor(renderer, b.color.r, b.color.g, b.color.b, b.color.a);
		SDL_RenderFillRect(renderer, &b.rect);
		if (b.selected)
		{
			SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
			SDL_RenderRect(renderer, &b.rect);
		}
		SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
		SDL_RenderDebugText(renderer, b.rect.x + 12.0f, b.rect.y + 26.0f, b.label.c_str());
	}

	SDL_SetRenderScale(renderer, 1.0f, 1.0f);

	// Drawing Description bar on hover
	if (state.hoveredIndex != -1)
	{
		SDL_SetRenderDrawColor(renderer, 35, 38, 52, 255);
		SDL_RenderFillRect(renderer, &state.darkBar);
		SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
		SDL_RenderDebugText(renderer, state.darkBar.x + 6.0f, state.darkBar.y + 13.0f, state.blocks[state.hoveredIndex].info.c_str());
	}
}

// -------------------------------------------------------------------
// Event handle function :p
// -------------------------------------------------------------------
static void handleEvent(const SDL_Event& event, EditorState& state, bool& running)
{
	if (event.type == SDL_EVENT_QUIT)
		running = false;

	// Left Mouse Button Click DOWN
	if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
	{
		SDL_FPoint clickPos = { event.button.x, event.button.y };
		SDL_FPoint zoomedClickPos = { clickPos.x / state.zoom, clickPos.y / state.zoom };

		for (Block& b : state.blocks)
			b.selected = false;

		// If clicked in the Code Pane zone
		if (event.button.x >= state.dividerX)
		{
			// Select Blocks by clicking on the code lines
			if (event.button.y >= state.codeStartY)
			{
				int row = (int)(event.button.y - state.codeStartY) / state.lineStep;

				if (row >= 0 && row < state.codeOrder.size())
					for (Block& b : state.blocks)
						b.selected = (b.id == state.codeOrder[row].id);
			}
		}
		// If clicked in the Blocks zone
		else 
		{
			for (int i = state.blocks.size() - 1; i >= 0; i--)
			{
				// Check if clicked on the Block and do something for this block
				if (SDL_PointInRectFloat(&zoomedClickPos, &state.blocks[i].rect))
				{
					// If clicked while holding ALT
					if (SDL_GetModState() & SDL_KMOD_ALT)
					{
						SDL_OpenURL(state.blocks[i].docUrl.c_str() );
						break;
					}
					else
					{
						// Pop to front and start dragging
						state.blocks[i].selected = true;
						state.grabOffsetX = (event.button.x / state.zoom) - state.blocks[i].rect.x;
						state.grabOffsetY = (event.button.y / state.zoom) - state.blocks[i].rect.y;
						Block movedBlock = state.blocks[i];
						state.blocks.erase(state.blocks.begin() + i);
						state.blocks.push_back(movedBlock);
						state.draggedIndex = state.blocks.size() - 1;
						break;
					}
				}
			}
		}
	}

	// Left Mouse Button Click UP
	if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT)
	{
		if (state.draggedIndex != -1)
		{
			for (int i = 0; i < state.blocks.size(); i++)
			{
				if (i == state.draggedIndex) continue; // don't snap to itself :3
				Block& dragged = state.blocks[state.draggedIndex];
				if (std::abs(dragged.rect.x - state.blocks[i].rect.x) < 40.0f
					&& std::abs(dragged.rect.y - (state.blocks[i].rect.y + state.blocks[i].rect.h)) < 25.0f)
				{
					dragged.rect.x = state.blocks[i].rect.x;
					dragged.rect.y = state.blocks[i].rect.y + state.blocks[i].rect.h;
					break;
				}
			}
		}
		state.draggedIndex = -1;
	}

	// Mouse move handle
	if (event.type == SDL_EVENT_MOUSE_MOTION)
	{
		state.mousePosX = event.motion.x;
		state.mousePosY = event.motion.y;

		// Clamp Block movement to the window's borders
		if (state.draggedIndex != -1)
		{
			state.blocks[state.draggedIndex].rect.x = std::clamp( (state.mousePosX / state.zoom) - state.grabOffsetX, 0.0f, (state.dividerX / state.zoom) - state.blocks[state.draggedIndex].rect.w);
			state.blocks[state.draggedIndex].rect.y = std::clamp( (state.mousePosY / state.zoom) - state.grabOffsetY, 0.0f, (600.0f / state.zoom) - state.blocks[state.draggedIndex].rect.h);
		}

		// Show description on Hover
		state.hoveredIndex = -1;
		if (state.mousePosX < state.dividerX)
		{
			for (int i = state.blocks.size() - 1; i >= 0; i--)
			{
				SDL_FPoint mousePos = { state.mousePosX / state.zoom, state.mousePosY / state.zoom };
				if (SDL_PointInRectFloat(&mousePos, &state.blocks[i].rect))
				{
					state.hoveredIndex = i;
					break;
				}

			}
		}
	}

	// Mouse Wheel handle
	if (event.type == SDL_EVENT_MOUSE_WHEEL)
	{
		state.zoom = std::clamp(state.zoom + event.wheel.y * 0.1f, 0.5f, 2.5f);
	}

}


// ---------------------------------------------------------------
// MAIN function
// ---------------------------------------------------------------
int main()
{
	SDL_Init(SDL_INIT_VIDEO); // Loads needed system driver and SDL functions based on the flag
	SDL_Window* window = SDL_CreateWindow("CuteeBlocks!", 800, 600, 0);
	SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
	SDL_SetRenderVSync(renderer, 1);
	
	EditorState state;

	state.blocks = { 
		{ { 100.0f, 100.0f, 180.0f, 60.0f },{ 195, 120, 146, 255 }, 
		"int meow = 35;", 
		"Declares an integer variable named meow :3",
		"https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#integer-types",
		0},
		{ { 300.0f, 100.0f, 60.0f, 180.0f },{ 164, 182, 221, 255 }, 
		"std::cout << meow;", 
		"Prints the value of meow variable o3o", 
		"https://learn.microsoft.com/en-us/cpp/standard-library/basic-ostream-class#example-2",
		1},
		{ { 150.0f, 300.0f, 120.0f, 120.0f },{ 192, 148, 204, 255 }, 
		"meow += 34;", 
		"Increases the meow variable by 34     :)", 
		"https://learn.microsoft.com/en-us/cpp/cpp/assignment-operators#assignment-operators-table",
		2},
	};

	SDL_Event event{};
	bool running = true;

	// -------------------------------------------------------
	// Main loop (while Window is alive :3)
	// -------------------------------------------------------
	while (running) {
		while (SDL_PollEvent(&event)) 
		{
			handleEvent(event, state, running);
		}

		SDL_SetRenderDrawColor(renderer, 162, 208, 192, 255);
		SDL_RenderClear(renderer);

		// Code pane in the right side of the window :>
		drawCodePane(renderer, state);

		// Block and Description drawing :)
		drawBlocks(renderer, state);

		std::string text = std::format("Mouse postion: {} {}", state.mousePosX, state.mousePosY);
		SDL_RenderDebugText(renderer, 0, 0, text.c_str() );
		SDL_RenderPresent(renderer);
	}

	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}