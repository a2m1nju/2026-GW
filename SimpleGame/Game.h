#pragma once

// Legacy prototype entry point and input handlers. Window lifecycle uses GLFW.
int RunGame(int argc, char** argv);

void RenderScene();
void Idle();
void MouseInput(int button, int state, int x, int y);
void KeyInput(unsigned char key, int x, int y);
void SpecialKeyInput(int key, int x, int y);
