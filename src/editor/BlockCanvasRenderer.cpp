// BlockCanvasRenderer.cpp : OpenGL shader loading, screen clearing, and SDF block draw calls.
// link:HOW_IT_WORKS.md:Rendering%20and%20OpenGL%20Scissor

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

#pragma region GL Function Loader (Desktop only)

// Windows opengl32.dll only exposes OpenGL 1.1 symbols directly, so modern OpenGL 3.3 functions
// (shaders, VAOs, uniforms) must be looked up at runtime via SDL_GL_GetProcAddress
#ifndef __EMSCRIPTEN__
namespace
{
	struct GlProcs
	{
		PFNGLCREATESHADERPROC       CreateShader = nullptr;
		PFNGLSHADERSOURCEPROC       ShaderSource = nullptr;
		PFNGLCOMPILESHADERPROC      CompileShader = nullptr;
		PFNGLGETSHADERIVPROC        GetShaderiv = nullptr; // iv = integer vector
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
		bool loaded = false;
	};

	GlProcs gGl;

	template <typename T>
	static bool loadProc(T& function, const char* name)
	{
		function = reinterpret_cast<T>(SDL_GL_GetProcAddress(name));
		return function != nullptr;
	}

	static bool ensureGlLoaded()
	{
		if (gGl.loaded)
			return true;

		bool proceduresLoaded =
			loadProc(gGl.CreateShader, "glCreateShader") &&
			loadProc(gGl.ShaderSource, "glShaderSource") &&
			loadProc(gGl.CompileShader, "glCompileShader") &&
			loadProc(gGl.GetShaderiv, "glGetShaderiv") &&
			loadProc(gGl.GetShaderInfoLog, "glGetShaderInfoLog") &&
			loadProc(gGl.DeleteShader, "glDeleteShader") &&
			loadProc(gGl.CreateProgram, "glCreateProgram") &&
			loadProc(gGl.AttachShader, "glAttachShader") &&
			loadProc(gGl.LinkProgram, "glLinkProgram") &&
			loadProc(gGl.GetProgramiv, "glGetProgramiv") &&
			loadProc(gGl.GetProgramInfoLog, "glGetProgramInfoLog") &&
			loadProc(gGl.DeleteProgram, "glDeleteProgram") &&
			loadProc(gGl.UseProgram, "glUseProgram") &&
			loadProc(gGl.GetUniformLocation, "glGetUniformLocation") &&
			loadProc(gGl.Uniform1i, "glUniform1i") &&
			loadProc(gGl.Uniform1f, "glUniform1f") &&
			loadProc(gGl.Uniform2f, "glUniform2f") &&
			loadProc(gGl.Uniform4f, "glUniform4f") &&
			loadProc(gGl.Uniform2fv, "glUniform2fv") &&
			loadProc(gGl.Uniform4fv, "glUniform4fv") &&
			loadProc(gGl.GenVertexArrays, "glGenVertexArrays") &&
			loadProc(gGl.BindVertexArray, "glBindVertexArray") &&
			loadProc(gGl.DeleteVertexArrays, "glDeleteVertexArrays");

		gGl.loaded = proceduresLoaded;
		return proceduresLoaded;
	}
}
#define GL_CALL(name) gGl.name
#else
static bool ensureGlLoaded() { return true; }
#define GL_CALL(name) gl##name
#endif

#pragma endregion

#pragma region GLSL SDF Shaders

#ifdef __EMSCRIPTEN__
static const char* kGlslVersion = "#version 300 es";
static const char* kShaderHeader = "#version 300 es\nprecision highp float;\n";
#else
static const char* kGlslVersion = "#version 330";
static const char* kShaderHeader = "#version 330 core\n";
#endif

extern const unsigned char kBlockSdfVertSource[];
extern const std::size_t kBlockSdfVertSourceSize;

extern const unsigned char kBlockSdfFragSource[];
extern const std::size_t kBlockSdfFragSourceSize;

static unsigned int compileShaderStage(unsigned int stage, const unsigned char* bodyBytes, std::size_t bodySize)
{
	std::string bodyStr(reinterpret_cast<const char*>(bodyBytes), bodySize);
	unsigned int shader = GL_CALL(CreateShader)(stage);
	const char* sources[2] = { kShaderHeader, bodyStr.c_str() };
	GL_CALL(ShaderSource)(shader, 2, sources, nullptr);
	GL_CALL(CompileShader)(shader);

	int ok = 0;
	GL_CALL(GetShaderiv)(shader, GL_COMPILE_STATUS, &ok);
	if (!ok)
	{
		char log[1024]{};
		GL_CALL(GetShaderInfoLog)(shader, sizeof(log), nullptr, log);
		SDL_Log("Block SDF shader compile error: %s", log);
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
	int fbW = 0, fbH = 0;
	SDL_GetWindowSizeInPixels(window, &fbW, &fbH);
	glViewport(0, 0, fbW, fbH);

	// ImGui leaves GL_SCISSOR_TEST enabled at the end of a frame; disable it so glClear wipes the full window
	glDisable(GL_SCISSOR_TEST);
	glClearColor(clearColor.x, clearColor.y, clearColor.z, clearColor.w);
	glClear(GL_COLOR_BUFFER_BIT);
}

bool BlockCanvasRenderer::init()
{
	if (!ensureGlLoaded())
	{
		SDL_Log("Failed to load OpenGL 3.3 procedure for BlockCanvasRenderer :c");
		return false;
	}

	unsigned int vs = compileShaderStage(GL_VERTEX_SHADER, kBlockSdfVertSource, kBlockSdfVertSourceSize);
	unsigned int fs = compileShaderStage(GL_FRAGMENT_SHADER, kBlockSdfFragSource, kBlockSdfFragSourceSize);
	if (!vs || !fs)
	{
		if (vs) GL_CALL(DeleteShader)(vs);
		if (fs) GL_CALL(DeleteShader)(fs);
		return false;
	}

	program = GL_CALL(CreateProgram)();
	GL_CALL(AttachShader)(program, vs);
	GL_CALL(AttachShader)(program, fs);
	GL_CALL(LinkProgram)(program);

	GL_CALL(DeleteShader)(vs);
	GL_CALL(DeleteShader)(fs);

	int linked = 0;
	GL_CALL(GetProgramiv)(program, GL_LINK_STATUS, &linked);
	if (!linked)
	{
		char log[1024]{};
		GL_CALL(GetProgramInfoLog)(program, sizeof(log), nullptr, log);
		SDL_Log("Block SDF shader link error: %s", log);
		GL_CALL(DeleteProgram)(program);
		program = 0;
		return false;
	}

	GL_CALL(GenVertexArrays)(1, &emptyVao);

	uQuadRect 	 = GL_CALL(GetUniformLocation)(program, "uQuadRect");
	uDisplayPos  = GL_CALL(GetUniformLocation)(program, "uDisplayPos");
	uDisplaySize = GL_CALL(GetUniformLocation)(program, "uDisplaySize");
	uBodyRect 	 = GL_CALL(GetUniformLocation)(program, "uBodyRect");
	uHeaderRect  = GL_CALL(GetUniformLocation)(program, "uHeaderRect");
	uSpineRect 	 = GL_CALL(GetUniformLocation)(program, "uSpineRect");
	uFooterRect  = GL_CALL(GetUniformLocation)(program, "uFooterRect");
	uColor 		 = GL_CALL(GetUniformLocation)(program, "uColor");
	uAccentColor = GL_CALL(GetUniformLocation)(program, "uAccentColor");
	uBlockKind 	 = GL_CALL(GetUniformLocation)(program, "uBlockKind");
	uBranchBars   = GL_CALL(GetUniformLocation)(program, "uBranchBars");
	uBranchMouths = GL_CALL(GetUniformLocation)(program, "uBranchMouths");
	uBranchCount  = GL_CALL(GetUniformLocation)(program, "uBranchCount");
	uBranchInlineMask = GL_CALL(GetUniformLocation)(program, "uBranchInlineMask");
	uValueShape   = GL_CALL(GetUniformLocation)(program, "uValueShape");
	uConnFlags    = GL_CALL(GetUniformLocation)(program, "uConnFlags");
	uSideNotchY   = GL_CALL(GetUniformLocation)(program, "uSideNotchY");
	uRadius 	 = GL_CALL(GetUniformLocation)(program, "uRadius");
	uFillet 	 = GL_CALL(GetUniformLocation)(program, "uFillet");
	uZoom 		 = GL_CALL(GetUniformLocation)(program, "uZoom");
	uSelected 	 = GL_CALL(GetUniformLocation)(program, "uSelected");
	uHovered 	 = GL_CALL(GetUniformLocation)(program, "uHovered");
	uDragged 	 = GL_CALL(GetUniformLocation)(program, "uDragged");
	uIsSnapBar 	 = GL_CALL(GetUniformLocation)(program, "uIsSnapBar");
	uTime 		 = GL_CALL(GetUniformLocation)(program, "uTime");

	return true;
}

void BlockCanvasRenderer::shutdown()
{
#ifndef __EMSCRIPTEN__
	if (!gGl.loaded)
		return;
#endif

	if (emptyVao)
	{
		GL_CALL(DeleteVertexArrays)(1, &emptyVao);
		emptyVao = 0;
	}
	if (program)
	{
		GL_CALL(DeleteProgram)(program);
		program = 0;
	}
}

void BlockCanvasRenderer::drawItem(const SdfDrawCallbackData& data, const ImVec4& clipRect) const
{
	if (!program || !emptyVao)
		return;

	// Convert ImGui ClipRect (top-left origin) to OpenGL glScissor (bottom-left pixel origin)
	int clipX0 = int((clipRect.x - data.displayPos.x) * data.fbScale.x);
	int clipY0 = int((clipRect.y - data.displayPos.y) * data.fbScale.y);
	int clipX1 = int((clipRect.z - data.displayPos.x) * data.fbScale.x);
	int clipY1 = int((clipRect.w - data.displayPos.y) * data.fbScale.y);

	int scissorW = std::max(0, clipX1 - clipX0);
	int scissorH = std::max(0, clipY1 - clipY0);
	if (scissorW == 0 || scissorH == 0)
		return;

	glEnable(GL_SCISSOR_TEST);
	glScissor(clipX0, data.fbHeight - clipY1, scissorW, scissorH);

	const SdfBlockDrawItem& it = data.item;
	float pad = (it.isSnapBar ? 14.0f : (it.blockKind == 4 ? 6.0f : 22.0f)) * it.zoom;
	ImVec4 quadRect(it.bodyRect.x - pad, it.bodyRect.y - pad, it.bodyRect.z + pad, it.bodyRect.w + pad);

	GL_CALL(UseProgram)(program);
	GL_CALL(BindVertexArray)(emptyVao);

	GL_CALL(Uniform4f)(uQuadRect, quadRect.x, quadRect.y, quadRect.z, quadRect.w);
	GL_CALL(Uniform2f)(uDisplayPos, data.displayPos.x, data.displayPos.y);
	GL_CALL(Uniform2f)(uDisplaySize, data.displaySize.x, data.displaySize.y);

	GL_CALL(Uniform4f)(uBodyRect, it.bodyRect.x, it.bodyRect.y, it.bodyRect.z, it.bodyRect.w);
	GL_CALL(Uniform4f)(uHeaderRect, it.headerRect.x, it.headerRect.y, it.headerRect.z, it.headerRect.w);
	GL_CALL(Uniform4f)(uSpineRect, it.spineRect.x, it.spineRect.y, it.spineRect.z, it.spineRect.w);
	GL_CALL(Uniform4f)(uFooterRect, it.footerRect.x, it.footerRect.y, it.footerRect.z, it.footerRect.w);

	int count = std::clamp(it.branchCount, 1, kMaxSdfBranches);
	GL_CALL(Uniform1i)(uBranchCount, count);
	GL_CALL(Uniform1i)(uBranchInlineMask, it.branchInlineMask);
	GL_CALL(Uniform4fv)(uBranchBars,   count, &it.branchBars[0].x);
	GL_CALL(Uniform2fv)(uBranchMouths, count, &it.branchMouths[0].x);

	GL_CALL(Uniform4f)(uColor, it.color.x, it.color.y, it.color.z, it.color.w);
	GL_CALL(Uniform4f)(uAccentColor, it.accentColor.x, it.accentColor.y, it.accentColor.z, it.accentColor.w);

	GL_CALL(Uniform1i)(uBlockKind, it.blockKind);
	GL_CALL(Uniform1i)(uValueShape, it.valueShape);
	GL_CALL(Uniform1i)(uConnFlags, it.connFlags);
	GL_CALL(Uniform1f)(uSideNotchY, it.sideNotchY);
	GL_CALL(Uniform1f)(uRadius, it.cornerRadius);
	GL_CALL(Uniform1f)(uFillet, it.filletRadius);
	GL_CALL(Uniform1f)(uZoom, it.zoom);
	GL_CALL(Uniform1f)(uSelected, it.selected ? 1.0f : 0.0f);
	GL_CALL(Uniform1f)(uHovered, it.hovered ? 1.0f : 0.0f);
	GL_CALL(Uniform1f)(uDragged, it.dragged ? 1.0f : 0.0f);
	GL_CALL(Uniform1f)(uIsSnapBar, it.isSnapBar ? (it.isVerticalSnapBar ? 2.0f : 1.0f) : 0.0f);
	GL_CALL(Uniform1f)(uTime, data.timeSeconds);

	glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void BlockCanvasRenderer::renderCallback(const ImDrawList*, const ImDrawCmd* cmd)
{
	const auto* data = static_cast<const SdfDrawCallbackData*>(cmd->UserCallbackData);
	if (data && data->renderer)
		data->renderer->drawItem(*data, cmd->ClipRect);
}

#pragma endregion