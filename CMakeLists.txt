cmake_minimum_required(VERSION 3.20)

# macOS-specific defaults (must be set before project() so CMake configures the compiler for arm64)
if(APPLE)
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architecture for macOS" FORCE)
    endif()
endif()

project(DriftWood VERSION 0.1.0 LANGUAGES C CXX)

# Default to Release on single-config generators so validate_seeds runs optimized
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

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

# --- Game executable ---
add_executable(DriftWood
    src/main.cpp
    src/archipelago.hpp
    src/archipelago_render.hpp
    src/boat.hpp
    src/camera.hpp
    src/collision.hpp
    src/pcg32.hpp
    src/wake.hpp
    src/game_state.hpp
    src/save_system.hpp
    src/hud.hpp
    src/feel.hpp
    src/themes.hpp
    src/ui.hpp
    src/boats.hpp
)

target_include_directories(DriftWood PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/vendor/fastnoiselite"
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

# --- Post-build: copy assets/ next to the compiled executable (if present) ---
if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/assets")
    add_custom_command(TARGET DriftWood POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            "$<TARGET_FILE_DIR:DriftWood>/assets"
        COMMENT "Copying assets/ to $<TARGET_FILE_DIR:DriftWood>/assets"
    )
endif()

# --- Headless 10,000-seed validator (no Raylib dependency) ---
add_executable(validate_seeds
    src/validate_seeds.cpp
    src/archipelago.hpp
    src/pcg32.hpp
)

target_include_directories(validate_seeds PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/vendor/fastnoiselite"
)
