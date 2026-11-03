#include "GlfwRuntime.h"
#include "BitmapText.h"
#include <windows.h>
namespace {GLuint lists=0;int widths[3][256]={};}
bool InitializeBitmapText(){
    lists=glGenLists(768);if(!lists)return false;
    HDC dc=wglGetCurrentDC();const int sizes[]={12,18,24};
    for(int i=0;i<3;++i){
        HFONT font=CreateFontW(-sizes[i],0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,ANSI_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,i==2?L"Times New Roman":L"Arial");
        if(!font){ReleaseBitmapText();return false;}
        HGDIOBJ old=SelectObject(dc,font);
        bool ok=wglUseFontBitmapsA(dc,0,256,lists+i*256)&&GetCharWidth32A(dc,0,255,widths[i]);
        SelectObject(dc,old);DeleteObject(font);if(!ok){ReleaseBitmapText();return false;}
    }return true;
}
void ReleaseBitmapText(){if(lists)glDeleteLists(lists,768);lists=0;}
void DrawBitmapText(BitmapFont font,const std::string& text){glListBase(lists+static_cast<int>(font)*256);glCallLists(static_cast<GLsizei>(text.size()),GL_UNSIGNED_BYTE,text.data());}
int BitmapTextWidth(BitmapFont font,const std::string& text){int width=0;for(unsigned char c:text)width+=widths[static_cast<int>(font)][c];return width;}
