#pragma once
#include <windows.h>
#include <GL/glew.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace platform {
// The renderer uses compatibility OpenGL (display lists, matrices and bitmap text).
GLFWwindow* OpenWindow(int width, int height, const char* title, int samples);
void CursorPixels(GLFWwindow* window, double x, double y, int& px, int& py);
int CharacterKey(int key);
bool ShiftDown(GLFWwindow* window);
void UseExecutableDirectory();
}
