// BlockCanvasRenderer.h : GPU OpenGL/WebGL2 SDF renderer for puzzle blocks, typed reporter pills & E-shape containers
#pragma once

#include <SDL3/SDL.h>
#include <imgui.h>

#pragma region Data Types

inline constexpr int kMaxSdfBranches = 16;

// Uniform payload for drawing one SDF block shape (or snap indicator bar) on the GPU
struct SdfBlockDrawItem
{
    ImVec4 bodyRect{};
    ImVec4 headerRect{};
    ImVec4 spineRect{};
    ImVec4 footerRect{};
    ImVec4 branchBars[kMaxSdfBranches]{};
    ImVec2 branchMouths[kMaxSdfBranches]{};
    int    branchCount = 1;
    int    branchInlineMask = 0;

    ImVec4 color{};
    ImVec4 accentColor{ 0.0f, 1.0f, 1.0f, 1.0f };

    int   blockKind = 0;   // 0 = Statement, 1 = Container, 2 = Hat, 3 = Cap, 4 = Reporter
    int   valueShape = 0;  // 0 = Capsule, 1 = Hexagon, 2 = String, 3 = Color, 4 = Octagon, 5 = Tag
    float zoom = 1.0f;
    bool  selected = false;
    bool  hovered = false;
    bool  isSnapBar = false;
    bool  isVerticalSnapBar = false;

    int   connectionFlags = 0; // bit0=rightTab, bit1=leftSocket, bit2=hideTopSocket, bit3=hideBottomTab
    float sideNotchY = 0.0f;
};

class BlockCanvasRenderer;

struct SdfDrawCallbackData
{
    BlockCanvasRenderer* renderer = nullptr;
    SdfBlockDrawItem     item{};
    ImVec2               displayPosition{};
    ImVec2               displaySize{};
    ImVec2               framebufferScale{};
    int                  framebufferHeight = 0;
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
    static void renderCallback(const ImDrawList* parentList, const ImDrawCmd* command);

private:
    unsigned int shaderProgram = 0;
    unsigned int emptyVertexArray = 0;

    int uniformQuadRect = -1;
    int uniformDisplayPos = -1;
    int uniformDisplaySize = -1;
    int uniformBodyRect = -1;
    int uniformHeaderRect = -1;
    int uniformSpineRect = -1;
    int uniformFooterRect = -1;
    int uniformBranchBars = -1;
    int uniformBranchMouths = -1;
    int uniformBranchCount = -1;
    int uniformBranchInlineMask = -1;
    int uniformColor = -1;
    int uniformAccentColor = -1;
    int uniformBlockKind = -1;
    int uniformValueShape = -1;
    int uniformConnectionFlags = -1;
    int uniformSideNotchY = -1;
    int uniformZoom = -1;
    int uniformSelected = -1;
    int uniformHovered = -1;
    int uniformIsSnapBar = -1;
};

#pragma endregion