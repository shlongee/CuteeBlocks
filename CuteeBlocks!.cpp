// CuteeBlocks!.cpp : Defines the entry point for the application.
//

#include "CuteeBlocks!.h"
#include <SDL3/SDL.h> // for the easy window creation & shape drawing
#include <algorithm> // for the `std::clamp` and 'std::sort`
#include <vector> // for the `std::vector`
#include <format> // To format strings


// To store the Block parameters in one place
struct Block { SDL_FRect rect; SDL_Color color; std::string label; std::string info; int id; bool selected = false; };

static bool isHigher(const Block& a, const Block& b)
{
	return a.rect.y < b.rect.y;
}

int main()
{
	SDL_Init(SDL_INIT_VIDEO); // Loads needed system driver and SDL functions based on the flag
	SDL_Window* window = SDL_CreateWindow("CuteeBlocks!", 800, 600, 0);
	SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
	SDL_SetRenderVSync(renderer, 1);

	bool running = true;
	SDL_Event event{};
	std::vector<Block> blocks = { 
		{ { 100.0f, 100.0f, 180.0f, 60.0f },{ 195, 120, 146, 255 }, "int meow = 35;", "Declares an integer variable named meow :3", 0},
		{ { 300.0f, 100.0f, 60.0f, 180.0f },{ 164, 182, 221, 255 }, "std::cout << meow;", "Prints the value of meow variable o3o", 1},
		{ { 150.0f, 300.0f, 120.0f, 120.0f },{ 192, 148, 204, 255 }, "meow += 34;", "Increases the meow variable by 34     :)", 2},
	};
	int draggedIndex = -1;
	float grabOffsetX = 0.0f;
	float grabOffsetY = 0.0f;

	float dividerX = 480.0f;
	SDL_FRect codePane = { dividerX, 0.0f, 800.0f - dividerX, 600.0f };
	SDL_FRect darkBar = { 12.0f, 558.0f, dividerX - 24.0f, 30.0f };

	std::vector<Block> codeOrder = blocks;
	float codeStartY = 84.0f;

	float mousePosX = 0.0;
	float mousePosY = 0.0;

	int hoveredIndex = -1;

	// -------------------------------------------------------
	// Main loop (while Window is alive :3)
	// -------------------------------------------------------
	while (running) {
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_EVENT_QUIT)
				running = false;

			// Left Mouse Button Click DOWN
			if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT)
			{
				SDL_FPoint clickPos = { event.button.x, event.button.y };

				for (Block& b : blocks)
					b.selected = false;

				// Select blocks by clicking on the code lines
				if (event.button.x >= dividerX)
				{
					if (event.button.y >= codeStartY)
					{
						int row = (int)(event.button.y - codeStartY) / 16;

						if (row >= 0 && row < codeOrder.size())
							for (Block& b : blocks)
								b.selected = (b.id == codeOrder[row].id);
					}
				}
				else {
					for (int i = blocks.size() - 1; i >= 0; i--)
					{
						if (SDL_PointInRectFloat(&clickPos, &blocks[i].rect))
						{
							blocks[i].selected = true;
							grabOffsetX = event.button.x - blocks[i].rect.x;
							grabOffsetY = event.button.y - blocks[i].rect.y;
							Block movedBlock = blocks[i];
							blocks.erase(blocks.begin() + i);
							blocks.push_back(movedBlock);
							draggedIndex = blocks.size() - 1;
							break;
						}
					}
				}
			}

			// Left Mouse Button Click UP
			if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT)
			{
				if (draggedIndex != -1)
				{
					for (int i = 0; i < blocks.size(); i++)
					{
						if (i == draggedIndex) continue; // don't snap to itself :3
						Block& dragged = blocks[draggedIndex];
						if (std::abs(dragged.rect.x - blocks[i].rect.x) < 40.0f
						 && std::abs(dragged.rect.y - (blocks[i].rect.y + blocks[i].rect.h)) < 25.0f)
						{
							dragged.rect.x = blocks[i].rect.x;
							dragged.rect.y = blocks[i].rect.y + blocks[i].rect.h;
							break;
						}
					}
				}
				draggedIndex = -1;
			}

			// Mouse move handle
			if (event.type == SDL_EVENT_MOUSE_MOTION) 
			{
				mousePosX = event.motion.x;
				mousePosY = event.motion.y;

				// Clamp Block movement to the window's borders
				if (draggedIndex != -1) 
				{
					blocks[draggedIndex].rect.x = std::clamp(mousePosX - grabOffsetX, 0.0f, dividerX - blocks[draggedIndex].rect.w);
					blocks[draggedIndex].rect.y = std::clamp(mousePosY - grabOffsetY, 0.0f, 600.0f - blocks[draggedIndex].rect.h);
				}

				// Show description on Hover
				hoveredIndex = -1;
				if (mousePosX < dividerX)
				{
					for (int i = blocks.size() - 1; i >= 0; i--)
					{
						SDL_FPoint mousePos = { mousePosX, mousePosY };
						if (SDL_PointInRectFloat(&mousePos, &blocks[i].rect))
						{
							hoveredIndex = i;
							break;
						}

					}
				}
			}

		}

		SDL_SetRenderDrawColor(renderer, 162, 208, 192, 255);
		SDL_RenderClear(renderer);

		// Code pane in the right side of the window :>
		SDL_SetRenderDrawColor(renderer, 35, 38, 52, 255);
		SDL_RenderFillRect(renderer, &codePane);
		SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
		SDL_RenderDebugText(renderer, dividerX + 16.0f, 16.0f, "// Generated C++:");
		float lineY = 48.0f;
		SDL_RenderDebugText(renderer, dividerX + 16.0f, lineY, "#include <iostream>");
		lineY += 18.0f;
		SDL_RenderDebugText(renderer, dividerX + 16.0f, lineY, "int main() {");
		lineY += 18.0f;

		// Draw blocks code lines in order defined by y values of each block
		codeOrder = blocks;
		std::sort(codeOrder.begin(), codeOrder.end(), isHigher);
		for (const Block& b : codeOrder)
		{
			std::string line = " " + b.label;
			if (b.selected)
			{
				SDL_FRect lineBg = { dividerX + 8.0f, lineY - 3.0f, 800.0f - dividerX - 16.0f, 14.0f };
				SDL_SetRenderDrawColor(renderer, 70, 78, 115, 255);
				SDL_RenderFillRect(renderer, &lineBg);
				SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
			}
			SDL_RenderDebugText(renderer, dividerX + 16.0f, lineY, line.c_str() );
			lineY += 18.0f;
		}
		SDL_RenderDebugText(renderer, dividerX + 16.0f, lineY, "}");


		// `Block&` edits the real item, `const Block&` just reads it without copying!
		for (const Block& b : blocks) // for each b in blocks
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

		if (hoveredIndex != -1)
		{
			SDL_SetRenderDrawColor(renderer, 35, 38, 52, 255);
			SDL_RenderFillRect(renderer, &darkBar);
			SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
			SDL_RenderDebugText(renderer, darkBar.x + 6.0f, darkBar.y + 13.0f, blocks[hoveredIndex].info.c_str() );
		}

		std::string text = std::format("Mouse postion: {} {}", mousePosX, mousePosY);
		SDL_RenderDebugText(renderer, 0, 0, text.c_str() );
		SDL_RenderPresent(renderer);
	}

	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}