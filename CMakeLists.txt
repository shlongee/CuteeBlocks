# CMakeLists.txt : CMake project for CuteeBlocks!, include source and define project specific logic here.
#
cmake_minimum_required (VERSION 3.24)

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

project ("CuteeBlocks!")

# 1. Link the runtime statically (/MT for Release, /MTd for Debug) so no MSVC DLLs are needed :D
if (MSVC)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# 2. Embed fonts & default pack assets into the executable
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

set(EMBEDDED_ASSETS "")
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets/JetBrainsMono-Regular.ttf" kJetBrainsMonoTtf EmbeddedJetBrainsMono)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets/Nunito-SemiBold.ttf" kNunitoTtf EmbeddedNunito)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets/Fredoka-Medium.ttf" kUiFontTtf EmbeddedUiFont)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/packs/cpp_core.pack.json" kDefaultCppPackJson EmbeddedCppPack)
embed_asset(EMBEDDED_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/packs/raylib.pack.json" kDefaultRaylibPackJson EmbeddedRaylibPack)

# Add cross-platform source files to this project's executable!
add_executable (CuteeBlocks 
	"main.cpp"  
	"Editor.cpp" 
	"Editor.h"
	"Packs.cpp"
	"Packs.h"
	"Compiler.h" 
	"${EMBEDDED_ASSETS}"
)

# Attach platform-specific compiler/toolchain backend (keeps Win32 APIs out of Web/Android builds!)
if (WIN32)
	target_sources(CuteeBlocks PRIVATE "Compiler_Windows.cpp")
else()
	target_sources(CuteeBlocks PRIVATE "Compiler_Web.cpp")
endif()

# Using clean "CuteeBlocks" filename without "!" for the .exe/.wasm so tools & URLs work fine :>
set_target_properties(CuteeBlocks PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
	OUTPUT_NAME "CuteeBlocks"
)

# Hide the console window in Release/RelWithDebInfo; Keep in Debug
if (WIN32)
	set_target_properties(CuteeBlocks PROPERTIES
		WIN32_EXECUTABLE "$<NOT:$<CONFIG:Debug>>"
	)
endif()

include (FetchContent)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_FORCE_STATIC_VCRT ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

set(SDLTTF_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDLTTF_VENDORED ON CACHE BOOL "" FORCE)
set(SDLTTF_HARFBUZZ OFF CACHE BOOL "" FORCE)
set(SDLTTF_PLUTOSVG OFF CACHE BOOL "" FORCE)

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
	SDL3_ttf
	GIT_REPOSITORY https://github.com/libsdl-org/SDL_ttf.git
	GIT_TAG		   release-3.2.2
	GIT_SHALLOW    TRUE
	GIT_PROGRESS   TRUE
	GIT_SUBMODULES "external/freetype"
)

FetchContent_Declare (
	nlohmann_json
	URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_MakeAvailable(SDL3 SDL3_ttf nlohmann_json)

target_link_libraries(CuteeBlocks PRIVATE
	SDL3::SDL3
	SDL3_ttf::SDL3_ttf
	nlohmann_json::nlohmann_json
)

if (MINGW)
	target_link_options(CuteeBlocks PRIVATE -static -static-libgcc -static-libstdc++)
endif()

if (WIN32)
	target_link_libraries(CuteeBlocks PRIVATE winhttp)
endif()