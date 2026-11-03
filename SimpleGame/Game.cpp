#include "stdafx.h"
#include "Game.h"
#include <GL/glew.h>
#include "GlfwRuntime.h"
#include "BitmapText.h"
#include "PerformanceProfiler.h"
#include "Renderer.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <windows.h>
#include <winhttp.h>
#include <objidl.h>
#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "winhttp.lib")

namespace
{
const int WINDOW_W = 1440, WINDOW_H = 1080;
const float WORLD_W = 800.0f, WORLD_H = 600.0f, PI = 3.14159265f;

enum class GameState { Title, Prologue, Playing, Paused, LogViewer, GameOver, FinalChoice, Ending };
enum class SeaStage { NereidTrench, LuminousSea };
struct DiveLog { float x, y; const char* title; const char* author; const char* body; bool collected; SeaStage stage; };
struct Mimic { float x, y, homeX, homeY, phase; SeaStage stage; bool alive; };

Renderer* renderer = NULL;
GameState state = GameState::Title, stateBeforeOverlay = GameState::Playing;
SeaStage seaStage = SeaStage::NereidTrench;
int endingIndex = 0, prologuePage = 0, selectedLog = 0;
double lastTick = 0;
GLFWwindow* gameWindow = nullptr;
int framebufferW = WINDOW_W, framebufferH = WINDOW_H;
float gameTime = 0.0f, playerX = 82.0f, playerY = 285.0f;
bool playerFacingRight = true, lightOn = true;
float oxygen = 100.0f, power = 100.0f, hull = 100.0f;
float sonarCooldown = 0.0f, sonarPulse = 0.0f, damageFlash = 0.0f, messageTimer = 0.0f;
float attackCooldown = 0.0f, attackFlash = 0.0f;
float monitorSendTimer = 0.0f;
std::string message;
GLuint spriteTexture = 0, backgroundTexture = 0, spriteShader = 0, spriteVBO = 0;
bool spriteReady = false, backgroundReady = false;
ULONG_PTR gdiplusToken = 0;
bool previewSaved = false;
bool luminousSeaVisited = false;

DiveLog logs[] = {
    {245.0f, 205.0f, "DELPHINE / LOG 01", "SEO HARIN",
     "We did not discover the organism. We discovered that every drowned memory was already part of it.", false, SeaStage::NereidTrench},
    {430.0f, 420.0f, "MARE / LOG 02", "SYSTEM MARE",
     "The voices know my checksum. One of them sounds like Harin. Another sounds like you.", false, SeaStage::NereidTrench},
    {545.0f, 235.0f, "FUTURE / LOG 03", "YUJIN",
     "If you can read this, do not silence the signal. Make the sea remember us differently.", false, SeaStage::LuminousSea}};
const int LOG_COUNT = sizeof(logs) / sizeof(logs[0]);
Mimic mimics[] = {
    {335.0f,315.0f,335.0f,315.0f,.3f,SeaStage::NereidTrench,true},
    {535.0f,175.0f,535.0f,175.0f,2.2f,SeaStage::NereidTrench,true},
    {660.0f,430.0f,660.0f,430.0f,4.4f,SeaStage::NereidTrench,true},
    {280.0f,370.0f,280.0f,370.0f,1.2f,SeaStage::LuminousSea,true},
    {480.0f,155.0f,480.0f,155.0f,3.1f,SeaStage::LuminousSea,true},
    {650.0f,410.0f,650.0f,410.0f,5.0f,SeaStage::LuminousSea,true}};
const int MIMIC_COUNT = sizeof(mimics) / sizeof(mimics[0]);

float DistanceSquared(float x1,float y1,float x2,float y2){float dx=x1-x2,dy=y1-y2;return dx*dx+dy*dy;}

std::string ReadTextFile(const char* path)
{
    std::ifstream file(path);
    if(!file.is_open()){std::cout<<"Failed to load shader: "<<path<<"\n";return {};}
    return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}

GLuint CompileShader(GLenum type,const std::string& source,const char* path)
{
    GLuint shader=glCreateShader(type); const char* text=source.c_str(); glShaderSource(shader,1,&text,nullptr); glCompileShader(shader);
    GLint success=0; glGetShaderiv(shader,GL_COMPILE_STATUS,&success);
    if(!success){char log[1024]={};glGetShaderInfoLog(shader,sizeof(log),nullptr,log);std::cout<<"Shader error ("<<path<<"): "<<log<<"\n";}
    return shader;
}

GLuint LoadShaderProgram(const char* vertexPath,const char* fragmentPath)
{
    std::string vs=ReadTextFile(vertexPath),fs=ReadTextFile(fragmentPath); if(vs.empty()||fs.empty())return 0;
    GLuint vertex=CompileShader(GL_VERTEX_SHADER,vs,vertexPath),fragment=CompileShader(GL_FRAGMENT_SHADER,fs,fragmentPath);
    GLuint program=glCreateProgram();glAttachShader(program,vertex);glAttachShader(program,fragment);glLinkProgram(program);glDeleteShader(vertex);glDeleteShader(fragment);return program;
}

bool LoadTexture(const wchar_t* path,GLuint& texture)
{
    Gdiplus::Bitmap image(path);if(image.GetLastStatus()!=Gdiplus::Ok)return false;
    UINT width=image.GetWidth(),height=image.GetHeight();std::vector<unsigned char> pixels(width*height*4);
    for(UINT y=0;y<height;++y)for(UINT x=0;x<width;++x){Gdiplus::Color c;image.GetPixel(x,y,&c);size_t i=(static_cast<size_t>(y)*width+x)*4;pixels[i]=c.GetR();pixels[i+1]=c.GetG();pixels[i+2]=c.GetB();pixels[i+3]=c.GetA();}
    glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);return true;
}

void InitializeSprites()
{
    Gdiplus::GdiplusStartupInput input;if(Gdiplus::GdiplusStartup(&gdiplusToken,&input,nullptr)!=Gdiplus::Ok)return;
    bool loaded=LoadTexture(L"Assets/OceanSprites.png",spriteTexture);backgroundReady=LoadTexture(L"Assets/OceanBackground.png",backgroundTexture);
    spriteShader=LoadShaderProgram("./Shaders/Sprite.vs","./Shaders/Sprite.fs");
    const float quad[]={-.5f,-.5f,0,0,.5f,-.5f,1,0,.5f,.5f,1,1,-.5f,-.5f,0,0,.5f,.5f,1,1,-.5f,.5f,0,1};
    glGenBuffers(1,&spriteVBO);glBindBuffer(GL_ARRAY_BUFFER,spriteVBO);glBufferData(GL_ARRAY_BUFFER,sizeof(quad),quad,GL_STATIC_DRAW);spriteReady=loaded&&spriteShader!=0;
}

void Rect(float x,float y,float size,float r,float g,float b,float a=1.0f)
{PerformanceProfiler::Get().RecordDrawCall();renderer->DrawSolidRect(x-WORLD_W*.5f,WORLD_H*.5f-y,0,size,r,g,b,a);}

void WideRect(float x,float y,float width,float height,float r,float g,float b,float a=1.0f)
{int pieces=std::max(1,static_cast<int>(ceilf(width/height)));float w=width/pieces;for(int i=0;i<pieces;++i)Rect(x-width*.5f+w*(i+.5f),y,height,r,g,b,a);}

void DrawText(float x,float y,const std::string& text,BitmapFont font=BitmapFont::Normal,float r=1,float g=1,float b=1)
{glUseProgram(0);glColor3f(r,g,b);glWindowPos2f(x*framebufferW/WORLD_W,framebufferH-y*framebufferH/WORLD_H);DrawBitmapText(font,text);}

void DrawCenteredText(float y,const std::string& text,BitmapFont font=BitmapFont::Normal)
{int px=BitmapTextWidth(font,text);DrawText((WORLD_W-px*WORLD_W/framebufferW)*.5f,y,text,font);}

void DrawWrappedText(float x,float y,const std::string& text,int limit)
{std::istringstream words(text);std::string word,line;while(words>>word){if(!line.empty()&&static_cast<int>(line.size()+word.size()+1)>limit){DrawText(x,y,line);y+=25;line.clear();}if(!line.empty())line+=' ';line+=word;}if(!line.empty())DrawText(x,y,line);}

void DrawSprite(float x,float y,float width,float height,int index,bool flipX=false)
{
    if(!spriteReady)return;glUseProgram(spriteShader);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,spriteTexture);
    glUniform1i(glGetUniformLocation(spriteShader,"u_Sprite"),0);glUniform2f(glGetUniformLocation(spriteShader,"u_Position"),(x-WORLD_W*.5f)*2/WORLD_W,(WORLD_H*.5f-y)*2/WORLD_H);
    glUniform2f(glGetUniformLocation(spriteShader,"u_Size"),width*2/WORLD_W,height*2/WORLD_H);const float start[]={.015f,.290f,.530f,.760f},end[]={.265f,.505f,.720f,.985f};
    glUniform4f(glGetUniformLocation(spriteShader,"u_UVRect"),start[index],1.0f,end[index],0.0f);glUniform1f(glGetUniformLocation(spriteShader,"u_FlipX"),flipX?1.0f:0.0f);
    GLint pos=glGetAttribLocation(spriteShader,"a_Position"),uv=glGetAttribLocation(spriteShader,"a_UV");glBindBuffer(GL_ARRAY_BUFFER,spriteVBO);glEnableVertexAttribArray(pos);glEnableVertexAttribArray(uv);
    glVertexAttribPointer(pos,2,GL_FLOAT,GL_FALSE,sizeof(float)*4,0);glVertexAttribPointer(uv,2,GL_FLOAT,GL_FALSE,sizeof(float)*4,reinterpret_cast<void*>(sizeof(float)*2));
    PerformanceProfiler::Get().RecordDrawCall();glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(pos);glDisableVertexAttribArray(uv);
}

void DrawBackground()
{
    if(!spriteReady||!backgroundReady)return;glUseProgram(spriteShader);glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,backgroundTexture);
    glUniform1i(glGetUniformLocation(spriteShader,"u_Sprite"),0);glUniform2f(glGetUniformLocation(spriteShader,"u_Position"),0,0);glUniform2f(glGetUniformLocation(spriteShader,"u_Size"),2,2);
    glUniform4f(glGetUniformLocation(spriteShader,"u_UVRect"),0,1,1,0);glUniform1f(glGetUniformLocation(spriteShader,"u_FlipX"),0);
    GLint pos=glGetAttribLocation(spriteShader,"a_Position"),uv=glGetAttribLocation(spriteShader,"a_UV");glBindBuffer(GL_ARRAY_BUFFER,spriteVBO);glEnableVertexAttribArray(pos);glEnableVertexAttribArray(uv);
    glVertexAttribPointer(pos,2,GL_FLOAT,GL_FALSE,sizeof(float)*4,0);glVertexAttribPointer(uv,2,GL_FLOAT,GL_FALSE,sizeof(float)*4,reinterpret_cast<void*>(sizeof(float)*2));
    PerformanceProfiler::Get().RecordDrawCall();glDrawArrays(GL_TRIANGLES,0,6);glDisableVertexAttribArray(pos);glDisableVertexAttribArray(uv);
}

int CollectedLogCount(){int n=0;for(const DiveLog& log:logs)if(log.collected)++n;return n;}
void ShowMessage(const std::string& text,float seconds=3){message=text;messageTimer=seconds;}

void ResetDive()
{
    seaStage=SeaStage::NereidTrench;luminousSeaVisited=false;playerX=82;playerY=285;playerFacingRight=true;lightOn=true;oxygen=power=hull=100;sonarCooldown=sonarPulse=damageFlash=messageTimer=monitorSendTimer=attackCooldown=attackFlash=0;endingIndex=0;
    for(DiveLog& log:logs)log.collected=false;for(int i=0;i<MIMIC_COUNT;++i){mimics[i].x=mimics[i].homeX;mimics[i].y=mimics[i].homeY;mimics[i].alive=true;}
}
void BeginDive(){ResetDive();state=GameState::Playing;ShowMessage("MARE: Search the Nereid Trench for two core memories.",4);}

void EnterSea(SeaStage destination)
{
    seaStage=destination;sonarPulse=sonarCooldown=damageFlash=0;monitorSendTimer=1.0f;
    if(destination==SeaStage::LuminousSea)
    {
        playerX=145;playerY=300;playerFacingRight=true;
        if(!luminousSeaVisited){oxygen=std::min(100.0f,oxygen+30);power=std::min(100.0f,power+25);luminousSeaVisited=true;}
        ShowMessage("MARE: Luminous Sea reached. Find the final memory.",4);
    }
    else{playerX=610;playerY=300;playerFacingRight=false;ShowMessage("MARE: Returned to the Nereid Trench.",3);}
}

void DrawMeter(float x,float y,const char* label,float value,float r,float g,float b)
{DrawText(x,y,label,BitmapFont::Small);WideRect(x+97,y-4,120,10,.04f,.08f,.13f,.92f);if(value>0){float w=116*std::min(100.0f,value)/100;WideRect(x+39+w*.5f,y-4,w,6,r,g,b,.95f);}}

void DrawSonarRing()
{if(sonarPulse<=0)return;float progress=1-sonarPulse/1.25f,radius=24+progress*235;for(int i=0;i<36;++i){float a=i*PI*2/36;Rect(playerX+cosf(a)*radius,playerY+sinf(a)*radius,4,.38f,.94f,1,.75f*(1-progress));}}

void DrawTrenchDecor()
{
    for(int i=0;i<28;++i){float x=fmodf(i*83.0f+gameTime*(5+i%4),780.0f)+10.0f,y=120.0f+static_cast<float>((i*47)%440);Rect(x,y,static_cast<float>(3+i%3),.35f,.73f,.84f,.35f);}
    WideRect(400,555,800,30,.015f,.035f,.07f);for(int i=0;i<10;++i){float x=95.0f+i*72.0f,h=22.0f+(i%4)*12.0f;WideRect(x,540-h*.5f,18,h,.03f,.14f,.19f,.9f);}
    WideRect(238,245,125,28,.10f,.18f,.22f);WideRect(210,222,40,20,.13f,.25f,.28f);DrawText(190,275,"DELPHINE",BitmapFont::Small,.45f,.72f,.75f);
    for(int i=0;i<5;++i){float h=60.0f+i*15.0f,x=530.0f+i*36.0f;WideRect(x,520-h*.5f,24,h,.025f,.07f,.12f,.95f);Rect(x,505-h,5,.35f,.78f,.95f,.55f);}
    Rect(742,300,70,.05f,.24f,.28f,.85f);Rect(742,300,48,.14f,.62f,.65f,.9f);Rect(742,300,25,.03f,.13f,.22f,.95f);
    DrawText(682,255,"SEA PASSAGE",BitmapFont::Small,.55f,.95f,.88f);
}

void DrawLuminousDecor()
{
    for(int i=0;i<35;++i){float x=fmodf(i*97.0f+gameTime*(2+i%3),780.0f)+10.0f,y=115.0f+static_cast<float>((i*71)%420);Rect(x,y,static_cast<float>(2+i%3),.53f,.94f,.81f,.24f);}
    WideRect(400,552,800,26,.015f,.09f,.10f);
    for(int i=0;i<17;++i)
    {
        float x=28.0f+i*48.0f,h=45.0f+static_cast<float>((i*37)%86);
        WideRect(x,532-h*.5f,8,h,.04f,.23f,.22f,.88f);
        Rect(x-8,520-h,12,.17f,.66f,.52f,.65f);Rect(x+9,498-h*.65f,10,.22f,.75f,.69f,.54f);
    }
    for(int i=0;i<7;++i){float x=135.0f+i*92.0f,y=150.0f+(i%3)*80.0f;Rect(x,y,28,.04f,.22f,.30f,.55f);Rect(x,y,9,.36f,.90f,.85f,.78f);}
    WideRect(357,505,155,28,.10f,.20f,.24f,.9f);WideRect(312,460,22,80,.10f,.20f,.24f,.9f);
    DrawText(297,530,"LOST OBSERVATORY",BitmapFont::Small,.43f,.83f,.82f);
    float glow=.65f+sinf(gameTime*2)*.18f;Rect(742,300,58,.50f,.20f,glow,.95f);Rect(720,258,25,.32f,.70f,1,.85f);Rect(762,248,22,.72f,.42f,1,.85f);Rect(715,340,20,.45f,.90f,.85f,.85f);Rect(765,350,27,.82f,.46f,.92f,.85f);
    Rect(45,300,42,.03f,.24f,.25f,.8f);Rect(45,300,23,.17f,.75f,.67f,.9f);DrawText(22,260,"BACK",BitmapFont::Small,.59f,.95f,.86f);
}

void DrawLogs()
{for(int i=0;i<LOG_COUNT;++i){const DiveLog& log=logs[i];if(log.collected||log.stage!=seaStage)continue;bool shown=sonarPulse>0||DistanceSquared(playerX,playerY,log.x,log.y)<95*95;if(!shown)continue;float p=10+sinf(gameTime*4+i)*3;Rect(log.x,log.y,p,.58f,.92f,1,.95f);DrawText(log.x-32,log.y-20,"SIGNAL",BitmapFont::Small,.55f,.9f,1);}}

void DrawMimics(){for(int i=0;i<MIMIC_COUNT;++i)if(mimics[i].stage==seaStage&&mimics[i].alive){DrawSprite(mimics[i].x,mimics[i].y,72,78,3,mimics[i].x>playerX);if(!spriteReady)Rect(mimics[i].x,mimics[i].y,30,.25f,.1f,.38f,.9f);}}

void DrawHud()
{
    WideRect(140,56,255,78,.015f,.035f,.07f,.78f);DrawMeter(24,38,"OXYGEN",oxygen,.25f,.82f,1);DrawMeter(24,58,"POWER",power,.72f,.62f,1);DrawMeter(24,78,"HULL",hull,1,.35f,.38f);
    DrawText(620,15,seaStage==SeaStage::NereidTrench?"SEA 1/2  NEREID TRENCH":"SEA 2/2  LUMINOUS SEA",BitmapFont::Small,.55f,.95f,.88f);
    std::ostringstream d;d<<"DEPTH "<<(seaStage==SeaStage::NereidTrench?900:6000)+static_cast<int>((playerX-45)/710*(seaStage==SeaStage::NereidTrench?4800:5000))<<" m";DrawText(620,36,d.str());std::ostringstream p;p<<"CORE LOGS "<<CollectedLogCount()<<"/"<<LOG_COUNT;DrawText(620,58,p.str(),BitmapFont::Small);
    DrawText(620,77,sonarCooldown<=0?"SONAR READY [Q]":"SONAR RECHARGING",BitmapFont::Small);DrawText(24,580,"MOVE WASD/ARROWS  BOOST SHIFT+MOVE  ATTACK E  LIGHT F  SONAR Q  INTERACT SPACE  LOGS TAB",BitmapFont::Small,.65f,.82f,.88f);
    if(messageTimer>0){WideRect(400,515,650,42,.015f,.03f,.07f,.84f);DrawCenteredText(520,message);}
}

void DrawPlaying()
{
    DrawBackground();if(seaStage==SeaStage::NereidTrench){WideRect(400,300,800,600,0,.025f,.08f,.62f);DrawTrenchDecor();}
    else{WideRect(400,300,800,600,.015f,.11f,.13f,.70f);DrawLuminousDecor();}DrawLogs();DrawMimics();
    if(lightOn){float dir=playerFacingRight?1.0f:-1.0f;for(int i=1;i<=5;++i)Rect(playerX+dir*(38+i*19),playerY,static_cast<float>(30+i*10),.62f,.88f,1,.08f);}
    DrawSprite(playerX,playerY,118,120,0,playerFacingRight);if(!spriteReady)Rect(playerX,playerY,38,.92f,.72f,.18f);
    if(attackFlash>0){float dir=playerFacingRight?1.0f:-1.0f;WideRect(playerX+dir*88,playerY,118,8,.22f,.92f,1,.90f);Rect(playerX+dir*148,playerY,18,.72f,1,1,.95f);}
    DrawSonarRing();DrawHud();if(damageFlash>0)WideRect(400,300,800,600,.55f,.02f,.04f,.15f);
}

void DrawTitle()
{DrawBackground();WideRect(400,300,800,600,0,.018f,.055f,.80f);DrawCenteredText(180,"DEPTH 11,000",BitmapFont::Title);DrawCenteredText(218,"TWO SEAS / THREE CORE MEMORIES");DrawCenteredText(315,"Every 47 seconds, the trench calls your name.");DrawCenteredText(405,"PRESS ENTER TO DIVE");DrawCenteredText(440,"ESC TO QUIT",BitmapFont::Small);}

void DrawPrologue()
{
    WideRect(400,300,800,600,.005f,.015f,.035f);DrawCenteredText(120,prologuePage==0?"THE SIGNAL":"THE MISSION",BitmapFont::Title);
    if(prologuePage==0){DrawWrappedText(130,215,"A signal rises from the Nereid Trench every 47 seconds. After the noise is removed, one voice remains.",72);DrawCenteredText(330,"Yujin, I am still below.",BitmapFont::Title);DrawCenteredText(375,"It belongs to Seo Harin, your mother, missing for fifteen years.");}
    else{DrawWrappedText(130,215,"Pilot the ORPHEUS to the trench floor. Recover the Delphine logs and locate the signal source. MARE will guide you.",72);DrawWrappedText(130,310,"A sealed device sleeps inside your vessel. Command calls it insurance. The sea may call it something else.",72);}
    DrawCenteredText(505,"PRESS ENTER");
}

void DrawOverlayPanel(const char* title){DrawPlaying();WideRect(400,300,650,430,.008f,.02f,.05f,.96f);DrawCenteredText(130,title,BitmapFont::Title);}
void DrawPause(){DrawOverlayPanel("DIVE PAUSED");DrawCenteredText(270,"ESC - RESUME");DrawCenteredText(310,"R - RESTART DIVE");DrawCenteredText(350,"T - RETURN TO TITLE");}

void DrawLogViewer()
{
    DrawOverlayPanel("RECOVERED MEMORY LOGS");if(CollectedLogCount()==0)DrawCenteredText(280,"No logs recovered.");
    else{while(!logs[selectedLog].collected)selectedLog=(selectedLog+1)%LOG_COUNT;DrawCenteredText(190,logs[selectedLog].title);DrawCenteredText(225,logs[selectedLog].author,BitmapFont::Small);DrawWrappedText(145,285,logs[selectedLog].body,66);DrawCenteredText(440,"LEFT / RIGHT - CHANGE LOG",BitmapFont::Small);}DrawCenteredText(475,"TAB OR ESC - CLOSE",BitmapFont::Small);
}

void DrawGameOver(){WideRect(400,300,800,600,.02f,.005f,.015f);DrawCenteredText(220,"ORPHEUS LOST",BitmapFont::Title);DrawCenteredText(285,oxygen<=0?"Oxygen depleted.":"Hull integrity failed.");DrawCenteredText(375,"R - RETRY DIVE");DrawCenteredText(410,"T - RETURN TO TITLE",BitmapFont::Small);}

void DrawFinalChoice()
{
    WideRect(400,300,800,600,.015f,.005f,.035f);DrawCenteredText(92,"THE HEART OF THE TRENCH",BitmapFont::Title);DrawWrappedText(120,150,"HARIN: The sea learned our fear and anger. The device in ORPHEUS can erase it, but every memory held here will vanish too.",76);
    DrawText(145,300,"1  SILENCE THE SEA");DrawText(145,345,"2  LET THE SEA JUDGE");if(CollectedLogCount()==LOG_COUNT)DrawText(145,390,"3  BECOME THE MEMORY",BitmapFont::Normal,.55f,1,.88f);else DrawText(145,390,"3  LOCKED - ALL CORE LOGS REQUIRED",BitmapFont::Normal,.45f,.45f,.48f);DrawCenteredText(500,"Choose with 1, 2, or 3.",BitmapFont::Small);
}

void DrawEnding()
{
    const float colors[][3]={{.005f,.015f,.025f},{.01f,.12f,.16f},{.08f,.04f,.14f}};WideRect(400,300,800,600,colors[endingIndex-1][0],colors[endingIndex-1][1],colors[endingIndex-1][2]);
    if(endingIndex==1){DrawCenteredText(125,"ENDING: THE SILENT SEA",BitmapFont::Title);DrawWrappedText(130,235,"The coral burns. Humanity survives, but the ocean loses the memory it needed to heal. Years later, an empty tank repeats one voice every 47 seconds.",72);DrawCenteredText(380,"Yujin, I am still below.",BitmapFont::Title);}
    else if(endingIndex==2){DrawCenteredText(125,"ENDING: THE BLUE JUDGEMENT",BitmapFont::Title);DrawWrappedText(130,235,"The device sleeps. The sea crosses every wall and washes the old world away. Centuries later, children hear Yujin's story inside a glowing reef.",72);}
    else{DrawCenteredText(125,"ENDING: THE ONE WHO REMEMBERS",BitmapFont::Title);DrawWrappedText(130,220,"Yujin joins the coral and separates fear from memory. For 47 seconds, every human feels the pain of the sea. Neither side can return unchanged.",72);DrawCenteredText(380,"What is down there? Everything we forgot.",BitmapFont::Title);}DrawCenteredText(500,"ENTER - RETURN TO TITLE");
}

void SavePrototypePreview()
{
    if(previewSaved||gameTime<1.0f)return;
    std::vector<unsigned char> pixels(WINDOW_W*WINDOW_H*3);
    glReadPixels(0,0,WINDOW_W,WINDOW_H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
    std::ofstream preview("prototype_world.bmp",std::ios::binary);
    if(!preview.is_open())return;
    const unsigned int pixelBytes=WINDOW_W*WINDOW_H*3,fileSize=54+pixelBytes;
    unsigned char header[54]={'B','M',0,0,0,0,0,0,0,0,54,0,0,0,40,0,0,0,0,0,0,0,0,0,0,0,1,0,24,0};
    memcpy(header+2,&fileSize,4);memcpy(header+18,&WINDOW_W,4);memcpy(header+22,&WINDOW_H,4);memcpy(header+34,&pixelBytes,4);
    preview.write(reinterpret_cast<const char*>(header),sizeof(header));
    for(unsigned int i=0;i<pixelBytes;i+=3){preview.put(pixels[i+2]);preview.put(pixels[i+1]);preview.put(pixels[i]);}
    previewSaved=true;
}

void UpdatePlaying(float elapsed)
{
    oxygen=std::max(0.0f,oxygen-elapsed*.62f);if(lightOn&&power>0)power=std::max(0.0f,power-elapsed*.55f);if(power<=0)lightOn=false;
    sonarCooldown=std::max(0.0f,sonarCooldown-elapsed);sonarPulse=std::max(0.0f,sonarPulse-elapsed);damageFlash=std::max(0.0f,damageFlash-elapsed);messageTimer=std::max(0.0f,messageTimer-elapsed);attackCooldown=std::max(0.0f,attackCooldown-elapsed);attackFlash=std::max(0.0f,attackFlash-elapsed);
    for(int i=0;i<MIMIC_COUNT;++i){Mimic& m=mimics[i];if(m.stage!=seaStage||!m.alive)continue;float dx=playerX-m.x,dy=playerY-m.y,d=std::max(1.0f,sqrtf(dx*dx+dy*dy));bool alerted=d<(lightOn?175:105)||sonarPulse>.8f;
        if(alerted){m.x+=dx/d*42*elapsed;m.y+=dy/d*42*elapsed;}else{m.x=m.homeX+cosf(gameTime*.65f+m.phase)*42;m.y=m.homeY+sinf(gameTime*.9f+m.phase)*24;}
        if(d<42&&damageFlash<=0){hull=std::max(0.0f,hull-12);oxygen=std::max(0.0f,oxygen-4);damageFlash=.45f;ShowMessage("MARE: Hull impact. Reduce light and noise.",2.5f);m.x-=dx/d*85;m.y-=dy/d*85;}}
    if(oxygen<=0||hull<=0)state=GameState::GameOver;
}

const char* MonitorStatus()
{
    if(state==GameState::GameOver||oxygen<25||hull<25)return "critical";
    if(oxygen<50||hull<50||power<20)return "warning";
    return "healthy";
}

std::string MonitorSnapshotJson()
{
    const char* activeId=seaStage==SeaStage::NereidTrench?"nereid-trench":"luminous-sea";
    const char* gameState="title";
    switch(state)
    {
    case GameState::Prologue:gameState="prologue";break;
    case GameState::Playing:gameState="playing";break;
    case GameState::Paused:gameState="paused";break;
    case GameState::LogViewer:gameState="log-viewer";break;
    case GameState::GameOver:gameState="game-over";break;
    case GameState::FinalChoice:gameState="final-choice";break;
    case GameState::Ending:gameState="ending";break;
    default:break;
    }
    std::ostringstream out;
    out<<"{\"type\":\"world_snapshot\",\"world\":{\"id\":\"depth-11000\",\"name\":\"Depth 11,000\",\"status\":\""<<MonitorStatus()
       <<"\",\"active_stage_id\":\""<<activeId<<"\",\"game_state\":\""<<gameState<<"\",\"player\":{\"oxygen\":"<<static_cast<int>(oxygen)
       <<",\"power\":"<<static_cast<int>(power)<<",\"hull\":"<<static_cast<int>(hull)
       <<",\"collected_logs\":"<<CollectedLogCount()<<"},\"stages\":[";
    for(int stageIndex=0;stageIndex<2;++stageIndex)
    {
        SeaStage stage=stageIndex==0?SeaStage::NereidTrench:SeaStage::LuminousSea;
        if(stageIndex>0)out<<",";
        out<<"{\"id\":\""<<(stageIndex==0?"nereid-trench":"luminous-sea")<<"\",\"name\":\""
           <<(stageIndex==0?"Nereid Trench":"Luminous Sea")<<"\",\"description\":\""
           <<(stageIndex==0?"Stage 1 / Delphine wreck":"Stage 2 / Memory coral")<<"\",\"status\":\""
           <<(stage==seaStage?MonitorStatus():"idle")<<"\",\"npcs\":[],\"mobs\":[";
        bool first=true;
        for(int i=0;i<MIMIC_COUNT;++i)if(mimics[i].stage==stage)
        {
            if(!first)out<<",";first=false;
            out<<"{\"id\":\"mimic-"<<i+1<<"\",\"name\":\"Mimic Jellyfish\",\"status\":\""<<(mimics[i].alive?"roaming":"neutralized")<<"\"}";
        }
        out<<"]}";
    }
    out<<"],\"villages\":[]}}";
    return out.str();
}

void SendMonitorSnapshot()
{
    const std::string body=MonitorSnapshotJson();
    HINTERNET session=WinHttpOpen(L"Depth11000/1.0",WINHTTP_ACCESS_TYPE_NO_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);
    if(!session)return;
    WinHttpSetTimeouts(session,100,100,100,100);
    HINTERNET connection=WinHttpConnect(session,L"127.0.0.1",8765,0);
    if(connection)
    {
        HINTERNET request=WinHttpOpenRequest(connection,L"POST",L"/api/messages",NULL,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,0);
        if(request)
        {
            const wchar_t* headers=L"Content-Type: application/json; charset=utf-8\r\n";
            if(WinHttpSendRequest(request,headers,static_cast<DWORD>(wcslen(headers)),const_cast<char*>(body.data()),static_cast<DWORD>(body.size()),static_cast<DWORD>(body.size()),0))WinHttpReceiveResponse(request,NULL);
            WinHttpCloseHandle(request);
        }
        WinHttpCloseHandle(connection);
    }
    WinHttpCloseHandle(session);
}

void Update(float elapsed)
{
    gameTime+=elapsed;if(state==GameState::Playing)UpdatePlaying(elapsed);
    monitorSendTimer+=elapsed;
    if(monitorSendTimer>=1.0f){monitorSendTimer=0;SendMonitorSnapshot();}
}

void MovePlayer(float dx,float dy)
{if(state!=GameState::Playing)return;float d=15;if(platform::ShiftDown(gameWindow)&&power>=3){d=42;power=std::max(0.0f,power-3);}playerX=std::max(45.0f,std::min(755.0f,playerX+dx*d));playerY=std::max(115.0f,std::min(535.0f,playerY+dy*d));if(dx!=0)playerFacingRight=dx>0;}

void Attack()
{
    if(state!=GameState::Playing)return;
    if(attackCooldown>0){ShowMessage("MARE: Pulse emitter is recharging.",1.2f);return;}
    if(power<8){ShowMessage("MARE: Insufficient power for pulse attack.",2);return;}
    power-=8;attackCooldown=.65f;attackFlash=.16f;
    int target=-1;float nearest=999999.0f;float direction=playerFacingRight?1.0f:-1.0f;
    for(int i=0;i<MIMIC_COUNT;++i)
    {
        Mimic& m=mimics[i];if(m.stage!=seaStage||!m.alive)continue;
        float forward=(m.x-playerX)*direction,vertical=fabsf(m.y-playerY);
        if(forward>=0&&forward<=175&&vertical<=60){float distance=DistanceSquared(playerX,playerY,m.x,m.y);if(distance<nearest){nearest=distance;target=i;}}
    }
    if(target>=0){mimics[target].alive=false;ShowMessage("MARE: Mimic jellyfish neutralized.",2);}
    else ShowMessage("MARE: Pulse missed. Face a nearby target.",1.5f);
}

void UseSonar()
{
    if(state!=GameState::Playing)return;if(sonarCooldown>0){ShowMessage("MARE: Sonar is recharging.",1.5f);return;}if(power<15){ShowMessage("MARE: Insufficient power for sonar.",2);return;}
    power-=15;sonarCooldown=5;sonarPulse=1.25f;int nearest=-1;float nearestD=999999;
    for(int i=0;i<LOG_COUNT;++i)if(!logs[i].collected&&logs[i].stage==seaStage){float d=DistanceSquared(playerX,playerY,logs[i].x,logs[i].y);if(d<nearestD){nearest=i;nearestD=d;}}
    if(nearest>=0)ShowMessage(logs[nearest].x>playerX?"MARE: Memory signal detected to the east.":"MARE: Memory signal detected to the west.",2.5f);
    else ShowMessage(seaStage==SeaStage::NereidTrench?"MARE: Passage to the next sea is at the east edge.":"MARE: Primary signal detected at the sea heart.",2.5f);
}

void Interact()
{
    if(state!=GameState::Playing)return;for(int i=0;i<LOG_COUNT;++i)if(!logs[i].collected&&logs[i].stage==seaStage&&DistanceSquared(playerX,playerY,logs[i].x,logs[i].y)<58*58){logs[i].collected=true;selectedLog=i;std::ostringstream s;s<<"CORE MEMORY RECOVERED "<<CollectedLogCount()<<"/"<<LOG_COUNT<<" - PRESS TAB TO READ";ShowMessage(s.str(),4);power=std::min(100.0f,power+12);oxygen=std::min(100.0f,oxygen+8);return;}
    if(seaStage==SeaStage::LuminousSea&&DistanceSquared(playerX,playerY,45,300)<56*56){EnterSea(SeaStage::NereidTrench);return;}
    if(DistanceSquared(playerX,playerY,742,300)<72*72)
    {
        if(seaStage==SeaStage::NereidTrench){if(!logs[0].collected||!logs[1].collected)ShowMessage("MARE: Recover both trench memories before crossing.",3.5f);else EnterSea(SeaStage::LuminousSea);}
        else if(CollectedLogCount()<2)ShowMessage("HARIN: Find the memories we left behind.",3.5f);
        else state=GameState::FinalChoice;
        return;
    }
    ShowMessage("MARE: Nothing to recover here.",1.5f);
}
}

void RenderScene()
{
    PerformanceProfiler::Get().BeginFrame();glClearColor(.005f,.015f,.04f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    switch(state){case GameState::Title:DrawTitle();break;case GameState::Prologue:DrawPrologue();break;case GameState::Playing:DrawPlaying();break;case GameState::Paused:DrawPause();break;case GameState::LogViewer:DrawLogViewer();break;case GameState::GameOver:DrawGameOver();break;case GameState::FinalChoice:DrawFinalChoice();break;case GameState::Ending:DrawEnding();break;}
    SavePrototypePreview();glfwSwapBuffers(gameWindow);PerformanceProfiler::Get().EndFrame();
}

void Idle(){double now=glfwGetTime();Update(static_cast<float>(std::min(.05,now-lastTick)));lastTick=now;}
void MouseInput(int,int,int,int){}

void KeyInput(unsigned char key,int,int)
{
    if(state==GameState::Title){if(key==13){prologuePage=0;state=GameState::Prologue;}else if(key==27)glfwSetWindowShouldClose(gameWindow,GLFW_TRUE);return;}
    if(state==GameState::Prologue){if(key==13){if(prologuePage==0)prologuePage=1;else BeginDive();}else if(key==27)state=GameState::Title;return;}
    if(state==GameState::Ending){if(key==13||key==27)state=GameState::Title;return;}
    if(state==GameState::FinalChoice){if(key=='1'||key=='2'||(key=='3'&&CollectedLogCount()==LOG_COUNT)){endingIndex=key-'0';state=GameState::Ending;}else if(key==27)state=GameState::Playing;return;}
    if(state==GameState::GameOver){if(key=='r'||key=='R')BeginDive();else if(key=='t'||key=='T'||key==27)state=GameState::Title;return;}
    if(state==GameState::Paused){if(key==27)state=GameState::Playing;else if(key=='r'||key=='R')BeginDive();else if(key=='t'||key=='T')state=GameState::Title;return;}
    if(state==GameState::LogViewer){if(key==27||key=='\t')state=stateBeforeOverlay;return;}
    if(key=='w'||key=='W')MovePlayer(0,-1);if(key=='s'||key=='S')MovePlayer(0,1);if(key=='a'||key=='A')MovePlayer(-1,0);if(key=='d'||key=='D')MovePlayer(1,0);
    if(key=='f'||key=='F'){if(power>0)lightOn=!lightOn;}if(key=='q'||key=='Q')UseSonar();if(key=='e'||key=='E')Attack();if(key==' ')Interact();if(key=='\t'){stateBeforeOverlay=state;state=GameState::LogViewer;}if(key==27)state=GameState::Paused;
}

void SpecialKeyInput(int key,int x,int y)
{
    if(state==GameState::LogViewer&&CollectedLogCount()>0){int dir=key==GLFW_KEY_LEFT?-1:(key==GLFW_KEY_RIGHT?1:0);if(dir!=0)do{selectedLog=(selectedLog+dir+LOG_COUNT)%LOG_COUNT;}while(!logs[selectedLog].collected);return;}
    if(key==GLFW_KEY_UP)KeyInput('w',x,y);if(key==GLFW_KEY_DOWN)KeyInput('s',x,y);if(key==GLFW_KEY_LEFT)KeyInput('a',x,y);if(key==GLFW_KEY_RIGHT)KeyInput('d',x,y);
}

int RunGame(int argc,char** argv)
{
    if(argc>1&&std::string(argv[1])=="--smoke-test")
    {
        ResetDive();
        bool resetOk=oxygen==100.0f&&power==100.0f&&hull==100.0f&&CollectedLogCount()==0&&seaStage==SeaStage::NereidTrench;
        state=GameState::Playing;playerX=742;playerY=300;Interact();
        bool gateLocked=seaStage==SeaStage::NereidTrench;
        logs[0].collected=logs[1].collected=true;Interact();
        bool stageTwoReached=seaStage==SeaStage::LuminousSea;
        bool monitorStage=MonitorSnapshotJson().find("\"active_stage_id\":\"luminous-sea\"")!=std::string::npos;
        playerX=logs[2].x;playerY=logs[2].y;Interact();
        bool endingUnlocked=CollectedLogCount()==LOG_COUNT;
        playerX=742;playerY=300;Interact();
        bool finalChoiceReached=state==GameState::FinalChoice;
        std::cout<<"[SMOKE] reset="<<(resetOk?"PASS":"FAIL")<<"\n";
        std::cout<<"[SMOKE] stage_gate="<<(gateLocked?"PASS":"FAIL")<<"\n";
        std::cout<<"[SMOKE] stage_two="<<(stageTwoReached?"PASS":"FAIL")<<"\n";
        std::cout<<"[SMOKE] monitor_stage="<<(monitorStage?"PASS":"FAIL")<<"\n";
        std::cout<<"[SMOKE] core_logs="<<(endingUnlocked?"PASS":"FAIL")<<"\n";
        std::cout<<"[SMOKE] final_choice="<<(finalChoiceReached?"PASS":"FAIL")<<"\n";
        std::cout<<"[SMOKE] endings="<<(endingUnlocked?"3":"2")<<"\n";
        return resetOk&&gateLocked&&stageTwoReached&&monitorStage&&endingUnlocked&&finalChoiceReached?0:1;
    }
    bool captureStageTwo=argc>1&&std::string(argv[1])=="--capture-stage-two";
    bool captureGameplay=captureStageTwo||(argc>1&&std::string(argv[1])=="--capture-gameplay");
    platform::UseExecutableDirectory();
    gameWindow=platform::OpenWindow(WINDOW_W,WINDOW_H,"Depth 11,000 - Deep Sea Prototype",0);
    if(!gameWindow)return 1;
    if(!GLEW_VERSION_3_3){std::cerr<<"The prototype shaders require OpenGL 3.3.\n";glfwDestroyWindow(gameWindow);glfwTerminate();return 1;}
    if(!InitializeBitmapText()){glfwDestroyWindow(gameWindow);glfwTerminate();return 1;}
    renderer=new Renderer(static_cast<int>(WORLD_W),static_cast<int>(WORLD_H));glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);InitializeSprites();if(captureGameplay)BeginDive();if(captureStageTwo){logs[0].collected=logs[1].collected=true;EnterSea(SeaStage::LuminousSea);}if(!renderer->IsInitialized())std::cout<<"Renderer could not be initialized.\n";
    glfwSetKeyCallback(gameWindow,[](GLFWwindow*,int k,int,int action,int){
        if(action==GLFW_RELEASE)return;
        int c=platform::CharacterKey(k);if(c>=0)KeyInput(static_cast<unsigned char>(c),0,0);
        else SpecialKeyInput(k,0,0);
    });
    lastTick=glfwGetTime();
    while(!glfwWindowShouldClose(gameWindow)){
        glfwPollEvents();if(glfwWindowShouldClose(gameWindow))break;
        if(glfwGetWindowAttrib(gameWindow,GLFW_ICONIFIED)){glfwWaitEventsTimeout(.1);lastTick=glfwGetTime();continue;}
        glfwGetFramebufferSize(gameWindow,&framebufferW,&framebufferH);glViewport(0,0,framebufferW,framebufferH);
        Idle();RenderScene();
    }
    delete renderer;renderer=nullptr;
    glDeleteTextures(1,&spriteTexture);glDeleteTextures(1,&backgroundTexture);
    glDeleteBuffers(1,&spriteVBO);if(spriteShader)glDeleteProgram(spriteShader);
    ReleaseBitmapText();if(gdiplusToken!=0)Gdiplus::GdiplusShutdown(gdiplusToken);
    glfwDestroyWindow(gameWindow);gameWindow=nullptr;glfwTerminate();return 0;
}
