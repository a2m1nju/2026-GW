#pragma once

// Public application interface. GLUT requires free-function callbacks, so the
// callbacks live here while their implementation and all game state stay in
// Game.cpp.
int RunGame(int argc, char** argv);

void RenderScene();
void Idle();
void MouseInput(int button, int state, int x, int y);
void KeyInput(unsigned char key, int x, int y);
void SpecialKeyInput(int key, int x, int y);
