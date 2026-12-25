// BlockCanvasRenderer.cpp : OpenGL/WebGL2 shader loading, screen clearing, and SDF block draw calls

#include "BlockCanvasRenderer.h"
#include <algorithm>
#include <cstddef>
#include <string>

#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#else
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#endif

#pragma region OpenGL Function Loader (Desktop Only)

// Windows opengl32.dll only exports OpenGL 1.1 symbols, so OpenGL 3.3 functions must be resolved via SDL
#ifndef __EMSCRIPTEN__
namespace
{
    struct GlProcedures
    {
        PFNGLCREATESHADERPROC       CreateShader = nullptr;
        PFNGLSHADERSOURCEPROC       ShaderSource = nullptr;
        PFNGLCOMPILESHADERPROC      CompileShader = nullptr;
        PFNGLGETSHADERIVPROC        GetShaderiv = nullptr;
        PFNGLGETSHADERINFOLOGPROC   GetShaderInfoLog = nullptr;
        PFNGLDELETESHADERPROC       DeleteShader = nullptr;
        PFNGLCREATEPROGRAMPROC      CreateProgram = nullptr;
        PFNGLATTACHSHADERPROC       AttachShader = nullptr;
        PFNGLLINKPROGRAMPROC        LinkProgram = nullptr;
        PFNGLGETPROGRAMIVPROC       GetProgramiv = nullptr;
        PFNGLGETPROGRAMINFOLOGPROC  GetProgramInfoLog = nullptr;
        PFNGLDELETEPROGRAMPROC      DeleteProgram = nullptr;
        PFNGLUSEPROGRAMPROC         UseProgram = nullptr;
        PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation = nullptr;
        PFNGLUNIFORM1IPROC          Uniform1i = nullptr;
        PFNGLUNIFORM1FPROC          Uniform1f = nullptr;
        PFNGLUNIFORM2FPROC          Uniform2f = nullptr;
        PFNGLUNIFORM4FPROC          Uniform4f = nullptr;
        PFNGLUNIFORM2FVPROC         Uniform2fv = nullptr;
        PFNGLUNIFORM4FVPROC         Uniform4fv = nullptr;
        PFNGLGENVERTEXARRAYSPROC    GenVertexArrays = nullptr;
        PFNGLBINDVERTEXARRAYPROC    BindVertexArray = nullptr;
        PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays = nullptr;
        bool                        loaded = false;
    };

    GlProcedures gGlProcedures;

    template <typename ProcedureType>
    static bool loadProcedure(ProcedureType& outFunction, const char* symbolName)
    {
        outFunction = reinterpret_cast<ProcedureType>(SDL_GL_GetProcAddress(symbolName));
        return outFunction != nullptr;
    }

    static bool ensureGlProceduresLoaded()
    {
        if (gGlProcedures.loaded)
            return true;

        gGlProcedures.loaded =
            loadProcedure(gGlProcedures.CreateShader, "glCreateShader") &&
            loadProcedure(gGlProcedures.ShaderSource, "glShaderSource") &&
            loadProcedure(gGlProcedures.CompileShader, "glCompileShader") &&
            loadProcedure(gGlProcedures.GetShaderiv, "glGetShaderiv") &&
            loadProcedure(gGlProcedures.GetShaderInfoLog, "glGetShaderInfoLog") &&
            loadProcedure(gGlProcedures.DeleteShader, "glDeleteShader") &&
            loadProcedure(gGlProcedures.CreateProgram, "glCreateProgram") &&
            loadProcedure(gGlProcedures.AttachShader, "glAttachShader") &&
            loadProcedure(gGlProcedures.LinkProgram, "glLinkProgram") &&
            loadProcedure(gGlProcedures.GetProgramiv, "glGetProgramiv") &&
            loadProcedure(gGlProcedures.GetProgramInfoLog, "glGetProgramInfoLog") &&
            loadProcedure(gGlProcedures.DeleteProgram, "glDeleteProgram") &&
            loadProcedure(gGlProcedures.UseProgram, "glUseProgram") &&
            loadProcedure(gGlProcedures.GetUniformLocation, "glGetUniformLocation") &&
            loadProcedure(gGlProcedures.Uniform1i, "glUniform1i") &&
            loadProcedure(gGlProcedures.Uniform1f, "glUniform1f") &&
            loadProcedure(gGlProcedures.Uniform2f, "glUniform2f") &&
            loadProcedure(gGlProcedures.Uniform4f, "glUniform4f") &&
            loadProcedure(gGlProcedures.Uniform2fv, "glUniform2fv") &&
            loadProcedure(gGlProcedures.Uniform4fv, "glUniform4fv") &&
            loadProcedure(gGlProcedures.GenVertexArrays, "glGenVertexArrays") &&
            loadProcedure(gGlProcedures.BindVertexArray, "glBindVertexArray") &&
            loadProcedure(gGlProcedures.DeleteVertexArrays, "glDeleteVertexArrays");

        return gGlProcedures.loaded;
    }
}
#define GL_CALL(name) gGlProcedures.name
#else
static bool ensureGlProceduresLoaded() { return true; }
#define GL_CALL(name) gl##name
#endif

#pragma endregion

#pragma region GLSL SDF Shaders

#ifdef __EMSCRIPTEN__
static const char* kGlslVersion  = "#version 300 es";
static const char* kShaderHeader = "#version 300 es\nprecision highp float;\nprecision highp int;\n";
#else
static const char* kGlslVersion  = "#version 330";
static const char* kShaderHeader = "#version 330 core\n";
#endif

extern const unsigned char kBlockSdfVertSource[];
extern const std::size_t   kBlockSdfVertSourceSize;

extern const unsigned char kBlockSdfFragSource[];
extern const std::size_t   kBlockSdfFragSourceSize;

static unsigned int compileShaderStage(unsigned int stage, const unsigned char* bodyBytes, std::size_t bodySize)
{
    std::string bodyText(reinterpret_cast<const char*>(bodyBytes), bodySize);
    unsigned int shader = GL_CALL(CreateShader)(stage);
    const char* sources[2] = { kShaderHeader, bodyText.c_str() };
    GL_CALL(ShaderSource)(shader, 2, sources, nullptr);
    GL_CALL(CompileShader)(shader);

    int compileStatus = 0;
    GL_CALL(GetShaderiv)(shader, GL_COMPILE_STATUS, &compileStatus);
    if (!compileStatus)
    {
        char infoLog[1024]{};
        GL_CALL(GetShaderInfoLog)(shader, sizeof(infoLog), nullptr, infoLog);
        SDL_Log("Block SDF shader compile error: %s", infoLog);
        GL_CALL(DeleteShader)(shader);
        return 0;
    }
    return shader;
}

#pragma endregion

#pragma region BlockCanvasRenderer Methods

const char* BlockCanvasRenderer::getGlslVersion()
{
    return kGlslVersion;
}

void BlockCanvasRenderer::clearScreen(SDL_Window* window, const ImVec4& clearColor)
{
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    SDL_GetWindowSizeInPixels(window, &framebufferWidth, &framebufferHeight);
    glViewport(0, 0, framebufferWidth, framebufferHeight);

    // ImGui leaves GL_SCISSOR_TEST enabled at end of frame; disable it so glClear wipes the full window
    glDisable(GL_SCISSOR_TEST);
    glClearColor(clearColor.x, clearColor.y, clearColor.z, clearColor.w);
    glClear(GL_COLOR_BUFFER_BIT);
}

bool BlockCanvasRenderer::init()
{
    if (!ensureGlProceduresLoaded())
    {
        SDL_Log("Failed to load OpenGL 3.3 procedures for BlockCanvasRenderer :c");
        return false;
    }

    unsigned int vertexShader   = compileShaderStage(GL_VERTEX_SHADER, kBlockSdfVertSource, kBlockSdfVertSourceSize);
    unsigned int fragmentShader = compileShaderStage(GL_FRAGMENT_SHADER, kBlockSdfFragSource, kBlockSdfFragSourceSize);
    if (!vertexShader || !fragmentShader)
    {
        if (vertexShader)   GL_CALL(DeleteShader)(vertexShader);
        if (fragmentShader) GL_CALL(DeleteShader)(fragmentShader);
        return false;
    }

    shaderProgram = GL_CALL(CreateProgram)();
    GL_CALL(AttachShader)(shaderProgram, vertexShader);
    GL_CALL(AttachShader)(shaderProgram, fragmentShader);
    GL_CALL(LinkProgram)(shaderProgram);

    GL_CALL(DeleteShader)(vertexShader);
    GL_CALL(DeleteShader)(fragmentShader);

    int linkStatus = 0;
    GL_CALL(GetProgramiv)(shaderProgram, GL_LINK_STATUS, &linkStatus);
    if (!linkStatus)
    {
        char infoLog[1024]{};
        GL_CALL(GetProgramInfoLog)(shaderProgram, sizeof(infoLog), nullptr, infoLog);
        SDL_Log("Block SDF shader link error: %s", infoLog);
        GL_CALL(DeleteProgram)(shaderProgram);
        shaderProgram = 0;
        return false;
    }

    GL_CALL(GenVertexArrays)(1, &emptyVertexArray);

    uniformQuadRect         = GL_CALL(GetUniformLocation)(shaderProgram, "uQuadRect");
    uniformDisplayPos       = GL_CALL(GetUniformLocation)(shaderProgram, "uDisplayPos");
    uniformDisplaySize      = GL_CALL(GetUniformLocation)(shaderProgram, "uDisplaySize");
    uniformBodyRect         = GL_CALL(GetUniformLocation)(shaderProgram, "uBodyRect");
    uniformHeaderRect       = GL_CALL(GetUniformLocation)(shaderProgram, "uHeaderRect");
    uniformSpineRect        = GL_CALL(GetUniformLocation)(shaderProgram, "uSpineRect");
    uniformFooterRect       = GL_CALL(GetUniformLocation)(shaderProgram, "uFooterRect");
    uniformBranchBars       = GL_CALL(GetUniformLocation)(shaderProgram, "uBranchBars");
    uniformBranchMouths     = GL_CALL(GetUniformLocation)(shaderProgram, "uBranchMouths");
    uniformBranchCount      = GL_CALL(GetUniformLocation)(shaderProgram, "uBranchCount");
    uniformBranchInlineMask = GL_CALL(GetUniformLocation)(shaderProgram, "uBranchInlineMask");
    uniformColor            = GL_CALL(GetUniformLocation)(shaderProgram, "uColor");
    uniformAccentColor      = GL_CALL(GetUniformLocation)(shaderProgram, "uAccentColor");
    uniformBlockKind        = GL_CALL(GetUniformLocation)(shaderProgram, "uBlockKind");
    uniformValueShape       = GL_CALL(GetUniformLocation)(shaderProgram, "uValueShape");
    uniformConnectionFlags  = GL_CALL(GetUniformLocation)(shaderProgram, "uConnectionFlags");
    uniformSideNotchY       = GL_CALL(GetUniformLocation)(shaderProgram, "uSideNotchY");
    uniformZoom             = GL_CALL(GetUniformLocation)(shaderProgram, "uZoom");
    uniformSelected         = GL_CALL(GetUniformLocation)(shaderProgram, "uSelected");
    uniformHovered          = GL_CALL(GetUniformLocation)(shaderProgram, "uHovered");
    uniformIsSnapBar        = GL_CALL(GetUniformLocation)(shaderProgram, "uIsSnapBar");

    return true;
}

void BlockCanvasRenderer::shutdown()
{
#ifndef __EMSCRIPTEN__
    if (!gGlProcedures.loaded)
        return;
#endif

    if (emptyVertexArray)
    {
        GL_CALL(DeleteVertexArrays)(1, &emptyVertexArray);
        emptyVertexArray = 0;
    }
    if (shaderProgram)
    {
        GL_CALL(DeleteProgram)(shaderProgram);
        shaderProgram = 0;
    }
}

void BlockCanvasRenderer::drawItem(const SdfDrawCallbackData& data, const ImVec4& clipRect) const
{
    if (!shaderProgram || !emptyVertexArray)
        return;

    // Convert ImGui top-left clip coordinates into OpenGL bottom-left glScissor coordinates
    int clipX0 = int((clipRect.x - data.displayPosition.x) * data.framebufferScale.x);
    int clipY0 = int((clipRect.y - data.displayPosition.y) * data.framebufferScale.y);
    int clipX1 = int((clipRect.z - data.displayPosition.x) * data.framebufferScale.x);
    int clipY1 = int((clipRect.w - data.displayPosition.y) * data.framebufferScale.y);

    int scissorWidth  = std::max(0, clipX1 - clipX0);
    int scissorHeight = std::max(0, clipY1 - clipY0);
    if (scissorWidth == 0 || scissorHeight == 0)
        return;

    glEnable(GL_SCISSOR_TEST);
    glScissor(clipX0, data.framebufferHeight - clipY1, scissorWidth, scissorHeight);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const SdfBlockDrawItem& item = data.item;
    float padding = (item.isSnapBar ? 14.0f : (item.blockKind == 4 ? 6.0f : 22.0f)) * item.zoom;
    ImVec4 quadRect(item.bodyRect.x - padding, item.bodyRect.y - padding, item.bodyRect.z + padding, item.bodyRect.w + padding);

    GL_CALL(UseProgram)(shaderProgram);
    GL_CALL(BindVertexArray)(emptyVertexArray);

    GL_CALL(Uniform4f)(uniformQuadRect, quadRect.x, quadRect.y, quadRect.z, quadRect.w);
    GL_CALL(Uniform2f)(uniformDisplayPos, data.displayPosition.x, data.displayPosition.y);
    GL_CALL(Uniform2f)(uniformDisplaySize, data.displaySize.x, data.displaySize.y);

    GL_CALL(Uniform4f)(uniformBodyRect, item.bodyRect.x, item.bodyRect.y, item.bodyRect.z, item.bodyRect.w);
    GL_CALL(Uniform4f)(uniformHeaderRect, item.headerRect.x, item.headerRect.y, item.headerRect.z, item.headerRect.w);
    GL_CALL(Uniform4f)(uniformSpineRect, item.spineRect.x, item.spineRect.y, item.spineRect.z, item.spineRect.w);
    GL_CALL(Uniform4f)(uniformFooterRect, item.footerRect.x, item.footerRect.y, item.footerRect.z, item.footerRect.w);

    int clampedBranchCount = std::clamp(item.branchCount, 1, kMaxSdfBranches);
    GL_CALL(Uniform1i)(uniformBranchCount, clampedBranchCount);
    GL_CALL(Uniform1i)(uniformBranchInlineMask, item.branchInlineMask);
    GL_CALL(Uniform4fv)(uniformBranchBars, clampedBranchCount, &item.branchBars[0].x);
    GL_CALL(Uniform2fv)(uniformBranchMouths, clampedBranchCount, &item.branchMouths[0].x);

    GL_CALL(Uniform4f)(uniformColor, item.color.x, item.color.y, item.color.z, item.color.w);
    GL_CALL(Uniform4f)(uniformAccentColor, item.accentColor.x, item.accentColor.y, item.accentColor.z, item.accentColor.w);

    GL_CALL(Uniform1i)(uniformBlockKind, item.blockKind);
    GL_CALL(Uniform1i)(uniformValueShape, item.valueShape);
    GL_CALL(Uniform1i)(uniformConnectionFlags, item.connectionFlags);
    GL_CALL(Uniform1f)(uniformSideNotchY, item.sideNotchY);
    GL_CALL(Uniform1f)(uniformZoom, item.zoom);
    GL_CALL(Uniform1f)(uniformSelected, item.selected ? 1.0f : 0.0f);
    GL_CALL(Uniform1f)(uniformHovered, item.hovered ? 1.0f : 0.0f);
    GL_CALL(Uniform1f)(uniformIsSnapBar, item.isSnapBar ? (item.isVerticalSnapBar ? 2.0f : 1.0f) : 0.0f);

    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void BlockCanvasRenderer::renderCallback(const ImDrawList*, const ImDrawCmd* command)
{
    const auto* data = static_cast<const SdfDrawCallbackData*>(command->UserCallbackData);
    if (data && data->renderer)
        data->renderer->drawItem(*data, command->ClipRect);
}

#pragma endregion