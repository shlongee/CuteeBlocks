# CMakeList.txt : CMake project for CuteeBlocks!, include source and define
# project specific logic here.
#
cmake_minimum_required (VERSION 3.10)

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

project ("CuteeBlocks!")

# Add source to this project's executable.
add_executable (CuteeBlocks "CuteeBlocks!.cpp" "CuteeBlocks!.h" "Editor.cpp" "Editor.h")

if (CMAKE_VERSION VERSION_GREATER 3.12)
  set_property(TARGET CuteeBlocks PROPERTY CXX_STANDARD 20)
endif()

# TODO: Add tests and install targets if needed.
include (FetchContent)
FetchContent_Declare (
	SDL3 
	GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
	GIT_TAG		   release-3.4.20
	GIT_SHALLOW    TRUE
	GIT_PROGRESS   TRUE
)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(SDL3)
target_link_libraries(CuteeBlocks PRIVATE SDL3::SDL3)
