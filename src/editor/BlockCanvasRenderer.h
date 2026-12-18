// BlockCanvasRenderer.h : GPU OpenGL/WebGL2 SDF renderer for puzzle blocks + screen clearing.
// Black-box graphics module: you rarely need to open the .cpp unless changing shader uniforms or GL state.
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

#pragma region Data Types

// Uniform data for drawing one SDF rounded block (or snap bar) on the GPU
struct SdfBlockDrawItem
{
	ImVec4 bodyRect{};   // (x0, y0, x1, y1) in screen pixels
	ImVec4 headerRect{}; // Used for C-shaped Containers
	ImVec4 spineRect{};  // Used for C-shaped Containers
	ImVec4 footerRect{}; // Used for C-shaped Containers
	ImVec4 color{};      // RGBA normalized 0.0 .. 1.0
	ImVec4 accentColor{ 0.0f, 1.0f, 1.0f, 1.0f }; // Outline / snap bar color from active theme

	int blockKind = 0; // 0 = Statement, 1 = Container, 2 = Hat
	float cornerRadius = 10.0f;
	float filletRadius = 5.0f;
	float zoom = 1.0f;
	bool selected = false;
	bool hovered = false;
	bool dragged = false;
	bool isSnapBar = false;
};

class BlockCanvasRenderer;

// Payload passed to ImDrawList::AddCallback for drawing one SDF shape clipped inside ImGui's panel
struct SdfDrawCallbackData
{
	BlockCanvasRenderer* renderer = nullptr;
	SdfBlockDrawItem item{};
	ImVec2 displayPos{};
	ImVec2 displaySize{};
	ImVec2 fbScale{}; // ImDrawData::FramebufferScale (handles high-DPI displays)
	int fbHeight = 0;
	float timeSeconds = 0.0f;
};

#pragma endregion

#pragma region Renderer Class

// Compiles & manages the OpenGL 3.3 / WebGL 2 SDF block shader and frame-level GL state.
class BlockCanvasRenderer
{
public:
	bool init();
	void shutdown();

	// Returns the GLSL version string needed by ImGui_ImplOpenGL3_Init ("#version 330" or "#version 300 es")
	static const char* getGlslVersion();

	// Resets viewport + scissor test and clears the entire window background before drawing ImGui
	static void clearScreen(SDL_Window* window, const ImVec4& clearColor);

	void drawItem(const SdfDrawCallbackData& data, const ImVec4& clipRect) const;

	// Static callback registered with ImDrawList::AddCallback
	static void renderCallback(const ImDrawList* parentList, const ImDrawCmd* cmd);

private:
	unsigned int program = 0;
	unsigned int emptyVao = 0; // OpenGL Core Profile requires a VAO bound even for shader-generated quads

	// Cached GLSL uniform locations (avoids string lookups every frame)
	int uQuadRect = -1;
	int uDisplayPos = -1;
	int uDisplaySize = -1;
	int uBodyRect = -1;
	int uHeaderRect = -1;
	int uSpineRect = -1;
	int uFooterRect = -1;
	int uColor = -1;
	int uAccentColor = -1;
	int uBlockKind = -1;
	int uRadius = -1;
	int uFillet = -1;
	int uZoom = -1;
	int uSelected = -1;
	int uHovered = -1;
	int uDragged = -1;
	int uIsSnapBar = -1;
	int uTime = -1;
};

#pragma endregion