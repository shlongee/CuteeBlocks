#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

#pragma region Data Types

// Configuration of one cute SDL rounded Block (or snap bar) to draw on the GPU :>
struct SdfBlockDrawItem
{
	ImVec4 bodyRect{};   // (x0, y0, x1, y1) in screen pixels
	ImVec4 headerRect{}; // Used for C-shaped Containers
	ImVec4 spineRect{};	 // Used for C-shaped Containers
	ImVec4 footerRect{}; // Used for C-shaped Containers
	ImVec4 color{};	     // RGBA normalized 0.0 .. 1.0

	int blockKind = 0; // 0 = Statement, 1 = Container, 2 = Hat
	float cornerRadius = 10.0f;
	float filletRadius = 5.0f; // Smooth curved inner corners on Containers!
	float zoom = 1.0f;
	bool selected = false;
	bool hovered = false;
	bool dragged = false;
	bool isSnapBar = false;
};

class BlockCanvasRenderer;

// Data passed to ImDrawList::AddCallback for drawing one SDF shape clipped inside ImGui's panel
struct SdfDrawCallbackData
{
	BlockCanvasRenderer* renderer = nullptr;
	SdfBlockDrawItem item{};
	ImVec2 displayPos{};
	ImVec2 displaySize{};
	ImVec2 fbScale{}; // ImDrawData::FramebufferScale
	int fbHeight = 0;
	float timeSeconds = 0.0f;
};

#pragma endregion

#pragma region Renderer Class

// Compiles & manages cross-platform OpenGL 3.3 / WebGl 2 SDF Rounded Block Shader!
class BlockCanvasRenderer
{
public:
	bool init();
	void shutdown();

	void drawItem(const SdfDrawCallbackData& data, const ImVec4& clipRect) const;

	// Static callback compatible with ImDrawList::AddCallback
	static void renderCallback(const ImDrawList* parentList, const ImDrawCmd* cmd);

private:
	unsigned int program = 0;
	unsigned int emptyVao = 0; // In OpenGL it stands for an "Empty Vertex Array Object"

	// Cached uniform locations (no string lookups per frame)
	int uQuadRect = -1;
	int uDisplayPos = -1;
	int uDisplaySize = -1;
	int uBodyRect = -1;
	int uHeaderRect = -1;
	int uSpineRect = -1;
	int uFooterRect = -1;
	int uColor = -1;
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