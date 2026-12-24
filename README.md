# DriftWood
A top-down pixel-art boat drifting game through procedurally generated tropical islands, built in C++ with raylib.

run with 
rm -rf build
cmake -S . -B build
cmake --build build -j
./build/DriftWood




Driftwood is a cross-platform, pixel-art boat-drifting game built in C++ with Raylib and FastNoiseLite. Carve through procedurally generated tropical archipelagos, chain high-angle drifts for Driftwood currency, and upgrade your vessel at the dock to conquer increasingly tight and winding channels.

Status: Active Development — Milestone 0 (Repository, Vendoring & Cross-Platform Build) complete.

Features & Architecture

Crisp Pixel-Art Canvas: Renders to a 480 × 270 off-screen RenderTexture2D with point filtering and a look-ahead Camera2D that snaps to whole pixels in world space while applying sub-pixel remainders during upscaling.

Tactile Boat Hydrodynamics: 60Hz fixed-timestep physics loop with render interpolation, boat-local exponential drag, thrust, rudder/jet torque, rechargeable boost, and slip-angle-driven wake/foam particles.

Deterministic Procedural Archipelagos: Uses a standalone PCG32 PRNG and FastNoiseLite carved along a validated channel spine so every seed generates identical tropical maps across macOS, Windows, and Linux.

Progression & Economy: Earn Driftwood by completing stages, grabbing risky outer-apex pickups, and sustaining slip angles along new forward progress. Spend Driftwood at the Upgrade Dock to tune Engine, Keel, Rudder, Hull, and Boost parameters.

Cross-Platform Atomic Persistence: Versioned save files written atomically using platform-native conventions.

Project Structure

driftwood/
├── assets/          # Game assets (copied next to the executable post-build)
├── build/           # Local CMake build output (git-ignored)
├── LICENSES/        # License files for Raylib, FastNoiseLite, and third-party assets
├── src/             # C++ source code
├── vendor/          # Vendored dependencies (Raylib 6.2, FastNoiseLite)
└── CMakeLists.txt   # Cross-platform CMake build configuration

Building Locally

Prerequisites

A C++ compiler (Clang, GCC, or MSVC)

CMake (3.16+ recommended)

Git

Build Steps

Clone the repository:

git clone https://github.com/<your-username>/driftwood.git
cd driftwood

Configure and build with CMake:

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel

(On macOS, the build defaults to arm64 for local development.)

Run the executable: The post-build step automatically copies assets/ next to the compiled binary inside build/. Launch the executable directly from build/ (the application sets its working directory to the executable directory on startup).

Save File Locations

Player progress (PlayerProfile: Driftwood currency, current stage, and upgrade levels) is stored atomically per platform:

macOS: ~/Library/Application Support/Driftwood/

Linux: $XDG_DATA_HOME/driftwood/ (or ~/.local/share/driftwood/)

Windows: %APPDATA%\Driftwood\



Animated shoreline foam, screen shake, debris particles, hairpin minimap/indicator, dynamic .wav/.ogg engine & water-spray audio, and 

GitHub Actions release pipeline for macOS, Windows, and Linux ZIP packages, final controls/media documentation, and v1.0 tag.

Controls

wasd and space. 

Licenses & Attributions

Third-party libraries and assets are vendored or tracked with their respective license files in the LICENSES/ directory:

Raylib 6.2 — zlib/libpng License

FastNoiseLite — MIT License