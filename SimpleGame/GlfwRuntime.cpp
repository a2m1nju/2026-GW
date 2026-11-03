#include "GlfwRuntime.h"
#include <windows.h>
#include <iostream>
#include <string>

namespace platform {
GLFWwindow* OpenWindow(int width, int height, const char* title, int samples) {
    glfwSetErrorCallback([](int code, const char* text){std::cerr<<"GLFW "<<code<<": "<<text<<'\n';});
    if(!glfwInit())return nullptr;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_SAMPLES, samples);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    GLFWwindow* window=glfwCreateWindow(width,height,title,nullptr,nullptr);
    if(!window){glfwTerminate();return nullptr;}
    glfwMakeContextCurrent(window);
    if(glewInit()!=GLEW_OK){std::cerr<<"OpenGL loader initialization failed\n";glfwDestroyWindow(window);glfwTerminate();return nullptr;}
    // Match the previous uncapped loop; no implicit refresh-rate FPS limit.
    glfwSwapInterval(0);
    return window;
}
void CursorPixels(GLFWwindow* window,double x,double y,int& px,int& py) {
    int w,h,fw,fh;glfwGetWindowSize(window,&w,&h);glfwGetFramebufferSize(window,&fw,&fh);
    px=w>0?static_cast<int>(x*fw/w):0;py=h>0?static_cast<int>(y*fh/h):0;
}
int CharacterKey(int key) {
    if(key>=GLFW_KEY_A&&key<=GLFW_KEY_Z)return 'a'+key-GLFW_KEY_A;
    if(key>=GLFW_KEY_0&&key<=GLFW_KEY_9)return '0'+key-GLFW_KEY_0;
    switch(key){case GLFW_KEY_SPACE:return ' ';case GLFW_KEY_ENTER:case GLFW_KEY_KP_ENTER:return 13;
    case GLFW_KEY_ESCAPE:return 27;case GLFW_KEY_TAB:return '\t';default:return -1;}
}
bool ShiftDown(GLFWwindow* window){return glfwGetKey(window,GLFW_KEY_LEFT_SHIFT)==GLFW_PRESS||glfwGetKey(window,GLFW_KEY_RIGHT_SHIFT)==GLFW_PRESS;}
void UseExecutableDirectory() {
    wchar_t path[32768];DWORD size=GetModuleFileNameW(nullptr,path,32768);
    if(size&&size<32768){std::wstring folder(path,size);auto slash=folder.find_last_of(L"\\/");
        if(slash!=std::wstring::npos)SetCurrentDirectoryW(folder.substr(0,slash).c_str());}
}
}
