#include "raylib.h"

int main() {
    ChangeDirectory(GetApplicationDirectory());

    InitWindow(960, 540, "DriftWood");
    SetTargetFPS(60);

    while (!WindowShouldClose()) {
        BeginDrawing();
        ClearBackground(BLACK);
        EndDrawing();
    }

    CloseWindow();
    return 0;
}

