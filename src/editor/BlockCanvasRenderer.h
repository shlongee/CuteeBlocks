// BlockCanvasRenderer.h : GPU OpenGL/WebGL2 SDF renderer for puzzle blocks, typed reporter pills & E-shape containers
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

#pragma region Data Types

inline constexpr int kMaxSdfBranches = 16;

// Uniform data for drawing one SDF shape (or snap bar) on the GPU
struct SdfBlockDrawItem
{
	ImVec4 bodyRect{};
	ImVec4 headerRect{};
	ImVec4 spineRect{};
	ImVec4 footerRect{};
	ImVec4 branchBars[kMaxSdfBranches]{};
	ImVec2 branchMouths[kMaxSdfBranches]{};
	int branchCount = 1;
	int branchInlineMask = 0;

	ImVec4 color{};
	ImVec4 accentColor{ 0.0f, 1.0f, 1.0f, 1.0f };

	int blockKind = 0;   // 0 = Statement, 1 = Container, 2 = Hat, 3 = Cap, 4 = Reporter
	int valueShape = 0;  // 0 = Capsule (Number), 1 = Hex (Bool), 2 = String, 3 = Color, 4 = Octagon (Vec/Struct), 5 = Tag (Resource/List)
	float cornerRadius = 10.0f;
	float filletRadius = 5.0f;
	float zoom = 1.0f;
	bool selected = false;
	bool hovered = false;
	bool dragged = false;
	bool isSnapBar = false;

	int connFlags = 0;          // bit0=rightTab, bit1=leftSocket, bit2=hideTopSocket, bit3=hideBottomTab
	float sideNotchY = 0.0f;
	bool isVerticalSnapBar = false;
};

class BlockCanvasRenderer;

struct SdfDrawCallbackData
{
	BlockCanvasRenderer* renderer = nullptr;
	SdfBlockDrawItem item{};
	ImVec2 displayPos{};
	ImVec2 displaySize{};
	ImVec2 fbScale{};
	int fbHeight = 0;
	float timeSeconds = 0.0f;
};

#pragma endregion

#pragma region Renderer Class

class BlockCanvasRenderer
{
public:
	bool init();
	void shutdown();

	static const char* getGlslVersion();
	static void clearScreen(SDL_Window* window, const ImVec4& clearColor);

	void drawItem(const SdfDrawCallbackData& data, const ImVec4& clipRect) const;
	static void renderCallback(const ImDrawList* parentList, const ImDrawCmd* cmd);

private:
	unsigned int program = 0;
	unsigned int emptyVao = 0;

	int uQuadRect = -1;
	int uDisplayPos = -1;
	int uDisplaySize = -1;
	int uBodyRect = -1;
	int uHeaderRect = -1;
	int uSpineRect = -1;
	int uFooterRect = -1;
	int uBranchBars = -1;
	int uBranchMouths = -1;
	int uBranchCount = -1;
	int uBranchInlineMask = -1;
	int uColor = -1;
	int uAccentColor = -1;
	int uBlockKind = -1;
	int uValueShape = -1;
	int uRadius = -1;
	int uFillet = -1;
	int uZoom = -1;
	int uSelected = -1;
	int uHovered = -1;
	int uDragged = -1;
	int uIsSnapBar = -1;
	int uTime = -1;
	int uConnFlags = -1;
	int uSideNotchY = -1;
};

#pragma endregion