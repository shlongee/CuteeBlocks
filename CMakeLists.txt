# CMakeLists.txt : Tells Visual Studio & CMake how to download libraries and build CuteeBlocks! :3
cmake_minimum_required (VERSION 3.24)

# Enable Hot Reload for Visual Studio (MSVC) debug builds if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

project ("CuteeBlocks!")

# 1. Bundle the C++ runtime straight inside the .exe on Windows (/MT)
#    This means people can run CuteeBlocks.exe without installing extra Microsoft DLLs! :D
if (MSVC)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# 2. Asset Embedder Helper:
#    Reads fonts / default JSON packs / GLSL shaders as raw hex bytes and turns them into tiny .cpp files
#    inside the build folder. That way CuteeBlocks.exe works completely standalone with zero missing asset files!
function(embed_asset TARGET_LIST_VAR ASSET_PATH SYMBOL_NAME OUT_NAME)
	if (NOT EXISTS "${ASSET_PATH}")
		message(FATAL_ERROR "Asset file not found: ${ASSET_PATH}")
	endif()
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ASSET_PATH}")

	file(READ "${ASSET_PATH}" ASSET_HEX HEX)
	string(REGEX REPLACE "(................................)" "\\1\n" ASSET_BYTES "${ASSET_HEX}")
	string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," ASSET_BYTES "${ASSET_BYTES}")

	file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
	set(OUT_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/${OUT_NAME}.cpp")
	file(CONFIGURE OUTPUT "${OUT_CPP}" CONTENT [[#include <cstddef>
extern const unsigned char @SYMBOL_NAME@[] = {
@ASSET_BYTES@
};
extern const std::size_t @SYMBOL_NAME@Size = sizeof(@SYMBOL_NAME@);
]] @ONLY)

	list(APPEND ${TARGET_LIST_VAR} "${OUT_CPP}")
	set(${TARGET_LIST_VAR} "${${TARGET_LIST_VAR}}" PARENT_SCOPE)
endfunction()

# List of assets baked straight into the .exe (if you add a new default pack later, add a line here!)
set(EMBEDDED_ASSETS "")
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets/JetBrainsMono-Regular.ttf" kJetBrainsMonoTtf          EmbeddedJetBrainsMono)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets/Nunito-SemiBold.ttf"       kNunitoTtf                 EmbeddedNunito)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets/Rubik-Medium.ttf"		   kUiFontTtf				  EmbeddedUiFont)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/packs/cpp_core.pack.json"         kDefaultCppPackJson        EmbeddedCppPack)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/packs/raylib.pack.json"           kDefaultRaylibPackJson     EmbeddedRaylibPack)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/packs/easy_raylib.pack.json"	   kDefaultEasyRaylibPackJson EmbeddedEasyRaylibPack)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/runtime_headers/cuteeblocks_window.h" kRuntimeWindowH		  EmbeddedRuntimeWindowH)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/runtime_headers/cuteeblocks_vfx.h"    kRuntimeVfxH			  EmbeddedRuntimeVfxH)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/packs/vfx.pack.json"			   kDefaultVfxPackJson		  EmbeddedVfxPack)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/languages/en.json"				   kDefaultLangEnJson		  EmbeddedLangEn)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/languages/ru.json"				   kDefaultLangRuJson		  EmbeddedLangRu)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/starter_assets/kitty_0.png"	   kStarterKitty0Png		  EmbeddedStarterKitty0)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/starter_assets/kitty_1.png"	   kStarterKitty1Png		  EmbeddedStarterKitty1)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/starter_assets/Frog_0.png"		   kStarterFrog0Png			  EmbeddedStarterFrog0)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/starter_assets/Frog_1.png"		   kStarterFrog1Png			  EmbeddedStarterFrog1)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/starter_assets/Frog_2.png"		   kStarterFrog2Png			  EmbeddedStarterFrog2)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/starter_assets/Frog_3.png"		   kStarterFrog3Png			  EmbeddedStarterFrog3)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/block_sdf.vert"           kBlockSdfVertSource        EmbeddedBlockSdfVert)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/block_sdf.frag"           kBlockSdfFragSource        EmbeddedBlockSdfFrag)

# 3. Auto-download third-party libraries (SDL3, JSON parser, Dear ImGui, C++ Syntax Text Editor) :D
include (FetchContent)

# Build everything as static libraries (baked inside CuteeBlocks.exe, no loose .dll files)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_FORCE_STATIC_VCRT ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)

FetchContent_Declare (
	SDL3 
	GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
	GIT_TAG		   release-3.4.20
	GIT_SHALLOW    TRUE
	GIT_PROGRESS   TRUE
)

FetchContent_Declare (
	nlohmann_json
	URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_Declare (
	imgui
	GIT_REPOSITORY https://github.com/ocornut/imgui.git
	GIT_TAG		   v1.92.9b-docking
	GIT_SHALLOW    TRUE
	GIT_PROGRESS   TRUE
)

FetchContent_Declare (
	imgui_colortextedit
	GIT_REPOSITORY https://github.com/goossens/ImGuiColorTextEdit.git
	GIT_TAG        master
	GIT_SHALLOW    TRUE
	GIT_PROGRESS   TRUE
)

FetchContent_MakeAvailable(SDL3 nlohmann_json imgui imgui_colortextedit)

# Dear ImGui doesn't come with its own CMakeLists.txt, so we list the exact .cpp files we need here
add_library(imgui STATIC
			"${imgui_SOURCE_DIR}/imgui.cpp"
			"${imgui_SOURCE_DIR}/imgui_draw.cpp"
			"${imgui_SOURCE_DIR}/imgui_tables.cpp"
			"${imgui_SOURCE_DIR}/imgui_widgets.cpp"
			"${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
			"${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
			"${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(imgui PUBLIC
			"${imgui_SOURCE_DIR}"
			"${imgui_SOURCE_DIR}/backends"
			"${imgui_SOURCE_DIR}/misc/cpp"
)
target_link_libraries(imgui PUBLIC SDL3::SDL3)
if (EMSCRIPTEN)
		target_compile_definitions(imgui PUBLIC IMGUI_IMPL_OPENGL_ES3)
endif()

# Build ImGuiColorTextEdit (just TextEditor.cpp/.h so we don't pull optional LSP server dependencies!)
add_library(imgui_colortextedit STATIC
			"${imgui_colortextedit_SOURCE_DIR}/TextEditor.cpp"
			"${imgui_colortextedit_SOURCE_DIR}/TextEditor.h"
)
target_include_directories(imgui_colortextedit PUBLIC "${imgui_colortextedit_SOURCE_DIR}")
target_link_libraries(imgui_colortextedit PUBLIC imgui)
set_target_properties(imgui_colortextedit PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)

# 4. CuteeBlocks executable!
#    >>> WHENEVER WE ADD A NEW .cpp OR .h FILE, ADD IT TO THIS LIST BELOW! <<<
add_executable (CuteeBlocks
	"src/main.cpp"
	"src/CuteeUtils.h"
	"src/editor/Editor.h"
	"src/editor/CuteeTheme.cpp"
	"src/editor/CuteeTheme.h"
	"src/editor/Localization.cpp"
	"src/editor/Localization.h"
	"src/editor/Settings.cpp"
	"src/editor/Settings.h"
	"src/editor/ProjectIO.cpp"
	"src/editor/ProjectIO.h"
	"src/editor/BlockTree.cpp"
	"src/editor/BlockTree.h"
	"src/editor/CodeGenerator.cpp"
	"src/editor/CodeGenerator.h"
	"src/editor/BlockCanvas.cpp"
	"src/editor/BlockCanvas.h"
	"src/editor/EditorUI.cpp"
	"src/editor/EditorUI.h"
	"src/editor/StarterGame.cpp"
	"src/editor/StarterGame.h"
	"src/editor/Tutorial.cpp"
	"src/editor/Tutorial.h"
	"src/editor/VirtualInputs.cpp"
	"src/editor/VirtualInputs.h"
	"src/editor/BlockCanvasRenderer.cpp"
	"src/editor/BlockCanvasRenderer.h"
	"src/packs/Packs.cpp"
	"src/packs/Packs.h"
	"src/compiler/Compiler.h"
	"${EMBEDDED_ASSETS}"
)

# Attach platform-specific compiler backend (keeps Win32 APIs out of Web/Android builds!)
if (WIN32)
	target_sources(CuteeBlocks PRIVATE "src/compiler/Compiler_Windows.cpp")
else()
	target_sources(CuteeBlocks PRIVATE "src/compiler/Compiler_Web.cpp")
endif()

# Use clean "CuteeBlocks" filename without "!" for the .exe/.wasm so tools & URLs work fine :>
set_target_properties(CuteeBlocks PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	OUTPUT_NAME "CuteeBlocks"
)

# Hide the extra black console window in Release; keep it visible in Debug for SDL_Log() messages!
if (WIN32)
		set_target_properties(CuteeBlocks PROPERTIES
			WIN32_EXECUTABLE "$<NOT:$<CONFIG:Debug>>"
		)
endif()

target_link_libraries(CuteeBlocks PRIVATE
			SDL3::SDL3
			nlohmann_json::nlohmann_json
			imgui
			imgui_colortextedit
)

# Folders where `#include "..."` automatically searches for header files
target_include_directories(CuteeBlocks PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/compiler"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/packs"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/editor"
)

if (MINGW)
	target_link_options(CuteeBlocks PRIVATE -static -static-libgcc -static-libstdc++)
endif()

if (WIN32)
		target_link_libraries(CuteeBlocks PRIVATE winhttp opengl32)
elseif (EMSCRIPTEN)
		target_link_options(CuteeBlocks PRIVATE -sUSE_WEBGL2=1 -sFULL_ES3=1)
endif()