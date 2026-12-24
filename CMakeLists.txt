cmake_minimum_required(VERSION 3.20)

# macOS-specific defaults (must be set before project() so CMake configures the compiler for arm64)
if(APPLE)
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture for macOS" FORCE)
    endif()
endif()

project(DriftWood VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile_commands.json for tooling/editors
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- Vendor: Raylib (static library, no examples) ---
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
add_subdirectory(vendor/raylib)

# --- Executable ---
add_executable(DriftWood
    src/main.cpp
)

target_include_directories(DriftWood PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/vendor/fastnoiselite
)

target_link_libraries(DriftWood PRIVATE raylib)

# --- macOS-specific linker flags ---
if(APPLE)
    target_link_libraries(DriftWood PRIVATE
        "-framework IOKit"
        "-framework Cocoa"
        "-framework OpenGL"
    )
endif()

# --- Post-build: copy assets/ next to the compiled executable ---
add_custom_command(TARGET DriftWood POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:DriftWood>/assets"
    COMMENT "Copying assets/ to $<TARGET_FILE_DIR:DriftWood>/assets"
)

