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

// For adding new Blocks!
struct BlockTemplate {
	std::string label;
	std::string info;
	std::string docUrl;
	SDL_Color color;
};

// Bundling editor variables in one state
struct EditorState { 
	std::vector<Block> blocks; 
	std::vector<Block> codeOrder;  
	std::vector<BlockTemplate> palette;
	int nextId = -1;
	int draggedIndex = -1; 
	int hoveredIndex = -1;
	float mousePosX = 0.0f;
	float mousePosY = 0.0f;
	float worldMouseX = 0.0f;
	float worldMouseY = 0.0f;
	float camX = 0.0f;
	float camY = 0.0f;
	float zoom = 1.0f;
	float grabOffsetX = 0.0f;
	float grabOffsetY = 0.0f;
	float lineStep = 18.0f;
	float codeStartY = 84.0f;
	float dividerX = 480.0f;
	SDL_FRect codePane = { dividerX, 0.0f, 800.0f - dividerX, 600.0f };
	SDL_FRect darkBar = { 12.0f, 558.0f, dividerX - 24.0f, 30.0f };
	bool panning = false;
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
		SDL_FRect cameraShiftedRect = { b.rect.x - state.camX, b.rect.y - state.camY, b.rect.w, b.rect.h };

		SDL_SetRenderDrawColor(renderer, b.color.r, b.color.g, b.color.b, b.color.a);
		SDL_RenderFillRect(renderer, &cameraShiftedRect);
		if (b.selected)
		{
			SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
			SDL_RenderRect(renderer, &cameraShiftedRect);
		}
		SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
		SDL_RenderDebugText(renderer, cameraShiftedRect.x + 12.0f, cameraShiftedRect.y + 26.0f, b.label.c_str());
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
// Spawn Blocks function!
// -------------------------------------------------------------------
static void spawnBlock(EditorState& state, const BlockTemplate& tmplt, float x, float y)
{
	float widthAutoFitting = std::max(60.0f, (float)tmplt.label.size() * 8.0f + 24.0f);

	Block block =
	{
		{ x, y, widthAutoFitting, 60.0f },
		tmplt.color,
		tmplt.label,
		tmplt.info,
		tmplt.docUrl,
		state.nextId++
	};

	state.blocks.push_back(block);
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
		SDL_FPoint zoomedClickPos = { clickPos.x / state.zoom + state.camX, clickPos.y / state.zoom + state.camY };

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
			// Panning if SPACE is held (do not interact with Blocks)
			if (SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_SPACE])
			{
				state.panning = true;
			}
			// Interact with Blocks if not holding SPACE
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
							SDL_OpenURL(state.blocks[i].docUrl.c_str());
							break;
						}
						else
						{
							// Pop to front and start dragging
							state.blocks[i].selected = true;
							state.grabOffsetX = zoomedClickPos.x - state.blocks[i].rect.x;
							state.grabOffsetY = zoomedClickPos.y - state.blocks[i].rect.y;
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
	}

	// Left Mouse Button Click UP
	if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT)
	{
		state.panning = false;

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

	// Pan on Middle Mouse Button click
	if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_MIDDLE)
		state.panning = true;
	if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_MIDDLE)
		state.panning = false;

	// Mouse move handle
	if (event.type == SDL_EVENT_MOUSE_MOTION)
	{
		state.mousePosX = event.motion.x;
		state.mousePosY = event.motion.y;
		state.worldMouseX = state.mousePosX / state.zoom + state.camX;
		state.worldMouseY = state.mousePosY / state.zoom + state.camY;

		// Calculate camera-shifted canvas position
		if (state.panning)
		{
			state.camX -= event.motion.xrel / state.zoom;
			state.camY -= event.motion.yrel / state.zoom;
		}

		// Apply camera-shifted drag offset to Blocks positions
		if (state.draggedIndex != -1)
		{
			state.blocks[state.draggedIndex].rect.x = state.worldMouseX - state.grabOffsetX;
			state.blocks[state.draggedIndex].rect.y = state.worldMouseY - state.grabOffsetY;
		}

		// Show description on Hover
		state.hoveredIndex = -1;
		if (state.mousePosX < state.dividerX)
		{
			for (int i = state.blocks.size() - 1; i >= 0; i--)
			{
				SDL_FPoint mousePos = { state.mousePosX / state.zoom + state.camX, state.mousePosY / state.zoom + state.camY };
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
		// Zoom only works in the Blocks zone
		if (event.wheel.mouse_x < state.dividerX) 
		{
			float canvasBeforeZoomX = event.wheel.mouse_x / state.zoom + state.camX;
			float canvasBeforeZoomY = event.wheel.mouse_y / state.zoom + state.camY;
			state.zoom = std::clamp(state.zoom + event.wheel.y * 0.1f, 0.25f, 2.5f);
			// Mouse stays at the same point on the canvas after zoom
			state.camX = canvasBeforeZoomX - event.wheel.mouse_x / state.zoom;
			state.camY = canvasBeforeZoomY - event.wheel.mouse_y / state.zoom;
		}
	}

	if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat)
	{
		int templateNumber = -1;

		switch (event.key.key) {
			case SDLK_1:
				templateNumber = 3;
				break;
			case SDLK_2:
				templateNumber = 4;
				break;
			case SDLK_3:
				templateNumber = 5;
				break;
		}
		if (templateNumber != -1) 
			spawnBlock(state, state.palette[templateNumber], state.worldMouseX, state.worldMouseY);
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

	state.palette = {
		{
			"int meow = 35;",
			"Declares an integer variable named meow :3",
			"https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#integer-types",
			{ 255, 0, 255, 255 }
		},
		{
			"std::cout << meow;",
			"Prints the value of meow variable o3o",
			"https://learn.microsoft.com/en-us/cpp/standard-library/basic-ostream-class#example-2",
			{ 255, 255, 0, 255 }
		},
		{
			"meow += 34;",
			"Increases the meow variable by 34     :)",
			"https://learn.microsoft.com/en-us/cpp/cpp/assignment-operators#assignment-operators-table",
			{ 0, 255, 255, 255 }
		},
		{
			"bool",
			"Variable that can be either True or False",
			"https://learn.microsoft.com/en-us/cpp/cpp/bool-cpp",
			{ 0, 255, 0, 255 }
		},
		{
			"float",
			"Variable that can hold a floating point value",
			"https://learn.microsoft.com/en-us/cpp/cpp/fundamental-types-cpp#floating-point-types",
			{ 0, 0, 255, 255 }
		},
		{
			"return",
			"This statement allows you to specify a return value from function",
			"https://learn.microsoft.com/en-us/cpp/cpp/program-terminationreturn-statement-in-main",
			{ 255, 0, 0, 255 }
		}
	};

	spawnBlock(state, state.palette[0], 100.0f, 100.0f);
	spawnBlock(state, state.palette[1], 300.0f, 100.0f);
	spawnBlock(state, state.palette[2], 150.0f, 300.0f);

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

		SDL_SetRenderDrawColor(renderer, 0, 0, 48, 255);
		SDL_RenderClear(renderer);

		// Block and Description drawing :)
		drawBlocks(renderer, state);

		// Code pane in the right side of the window :>
		drawCodePane(renderer, state);

		std::string text = std::format("Mouse postion: {} {}", state.mousePosX, state.mousePosY);
		SDL_RenderDebugText(renderer, 0, 0, text.c_str() );
		SDL_RenderPresent(renderer);
	}

	SDL_DestroyRenderer(renderer);
	SDL_DestroyWindow(window);
	SDL_Quit();
	return 0;
}