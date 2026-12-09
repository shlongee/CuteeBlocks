#include <raylib.h>

int main() {
  InitWindow(800, 800, "Meow!");
  SetTargetFPS(60);
  int x = 400;
  while (!WindowShouldClose()) {
    if (IsKeyDown(KEY_RIGHT)) {
      x += 5;
    }
    if (IsKeyDown(KEY_LEFT)) {
      x += -5;
    }
    BeginDrawing();
    ClearBackground(RAYWHITE);
    DrawCircle(x, 225, 45, MAGENTA);
    DrawText("Move!", 20, 20, 24, GRAY);
    EndDrawing();
  }
  CloseWindow();
 return 0;
}
