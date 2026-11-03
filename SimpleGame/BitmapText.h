#pragma once
#include <string>
enum class BitmapFont { Small, Normal, Title };
bool InitializeBitmapText();
void ReleaseBitmapText();
void DrawBitmapText(BitmapFont font,const std::string& text);
int BitmapTextWidth(BitmapFont font,const std::string& text);
