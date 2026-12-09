# CMakeList.txt : CMake project for CuteeBlocks!, include source and define
# project specific logic here.
#
cmake_minimum_required (VERSION 3.24)

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

project ("CuteeBlocks!")

# 1. Link the runtime statically (/MT for Release, /MTd for Debug)
if (MSVC)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# 2. Embed assets into the executable
set(FONT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/assets/JetBrainsMono-Regular.ttf")
if (NOT EXISTS "${FONT_FILE}")
	message(FATAL_ERROR "Font file not found: ${FONT_FILE}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FONT_FILE}")

file(READ "${FONT_FILE}" FONT_HEX HEX)
string(REGEX REPLACE "(................................)" "\\1\n" FONT_BYTES "${FONT_HEX}")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," FONT_BYTES "${FONT_BYTES}")

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(EMBEDDED_FONT_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/EmbeddedFont.cpp")
file(CONFIGURE OUTPUT "${EMBEDDED_FONT_CPP}" CONTENT [[#include <cstddef>
extern const unsigned char kJetBrainsMonoTtf[] = {
@FONT_BYTES@
};
extern const std::size_t kJetBrainsMonoTtfSize = sizeof(kJetBrainsMonoTtf);
]] @ONLY)

# Add source to this project's executable.
add_executable (CuteeBlocks 
	"main.cpp"  
	"Editor.cpp" 
	"Editor.h"
	"Compiler.cpp"
	"Compiler.h" 
	"${EMBEDDED_FONT_CPP}"
)

set_target_properties(CuteeBlocks PROPERTIES
	CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON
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

FetchContent_MakeAvailable(SDL3 SDL3_ttf)

target_link_libraries(CuteeBlocks PRIVATE
	SDL3::SDL3
	SDL3_ttf::SDL3_ttf
)

if (MINGW)
	target_link_options(CuteeBlocks PRIVATE -static -static-libgcc -static-libstdc++)
endif()