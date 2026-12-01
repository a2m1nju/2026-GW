#include "stdafx.h"
#include "SurvivalWorld.h"
#include "VillageLayout.h"
#include "GlfwRuntime.h"
#include "PrimitiveMeshes.h"
#include <windows.h>
#include <winhttp.h>
#include <mfapi.h>
#include <mfplay.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <future>
#include <sstream>
#include <cstring>
#include <iostream>
#include <map>
#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"mfplay.lib")
#pragma comment(lib,"mfplat.lib")
#pragma comment(lib,"mfuuid.lib")

namespace {
using namespace abyss;
World world;
int width=1440,height=900,frames=0;
double lastTick=0;
float cameraX=9,cameraZ=20,zoom=17,ambientTime=0,monitorTimer=0;
IMFPMediaPlayer* musicPlayer=nullptr;
bool musicCom=false,musicMf=false;
float musicPoll=0;
enum SoundEffect { HarpoonSound, MeleeSound, BoatSound, SearchSound, SoundCount };
struct SoundPlayer { IMFPMediaPlayer* player=nullptr; bool pending=false; };
SoundPlayer soundPlayers[SoundCount];
const wchar_t* soundFiles[SoundCount]={L"Assets\\HarpoonShot.mp3",L"Assets\\MeleeStrike.mp3",L"Assets\\RescueBoat.mp3",L"Assets\\ContainerOpen.mp3"};
const float soundMix[SoundCount]={.55f,.55f,.5f,.275f};
int musicLevel=100,effectsLevel=100;
bool showAudioSettings=false;
int audioSliderDrag=-1,audioSelected=0;
bool persistAudioSettings=true;
std::wstring audioSettingsOverride;
std::wstring saveFileOverride;
float autoSaveTimer=0;
std::string saveNotice;
std::wstring audioSettingsFile(){
    if(!audioSettingsOverride.empty())return audioSettingsOverride;
    wchar_t local[MAX_PATH]={};DWORD size=GetEnvironmentVariableW(L"LOCALAPPDATA",local,MAX_PATH);
    if(size==0||size>=MAX_PATH)return L"";
    std::wstring folder=std::wstring(local)+L"\\Nereid";
    CreateDirectoryW(folder.c_str(),nullptr);
    return folder+L"\\audio.ini";
}
void loadAudioSettings(){
    std::wstring file=audioSettingsFile();if(file.empty())return;
    musicLevel=std::max(0,std::min(100,int(GetPrivateProfileIntW(L"audio",L"music",100,file.c_str()))));
    effectsLevel=std::max(0,std::min(100,int(GetPrivateProfileIntW(L"audio",L"effects",100,file.c_str()))));
}
void saveAudioSettings(){
    if(!persistAudioSettings)return;
    std::wstring file=audioSettingsFile();if(file.empty())return;
    WritePrivateProfileStringW(L"audio",L"music",std::to_wstring(musicLevel).c_str(),file.c_str());
    WritePrivateProfileStringW(L"audio",L"effects",std::to_wstring(effectsLevel).c_str(),file.c_str());
}
std::wstring gameSaveFile(){
    if(!saveFileOverride.empty())return saveFileOverride;
    wchar_t local[MAX_PATH]={};DWORD size=GetEnvironmentVariableW(L"LOCALAPPDATA",local,MAX_PATH);
    if(size==0||size>=MAX_PATH)return L"";
    std::wstring folder=std::wstring(local)+L"\\Nereid";
    CreateDirectoryW(folder.c_str(),nullptr);
    return folder+L"\\save.dat";
}
bool hasGameSave(){std::wstring path=gameSaveFile();DWORD flags=path.empty()?INVALID_FILE_ATTRIBUTES:GetFileAttributesW(path.c_str());return flags!=INVALID_FILE_ATTRIBUTES&&!(flags&FILE_ATTRIBUTE_DIRECTORY);}
bool saveCurrentGame(){
    std::ostringstream out;if(!world.save(out))return false;
    std::string data=std::to_string(zoom)+"\n"+out.str();
    std::wstring path=gameSaveFile();if(path.empty())return false;
    std::wstring temporary=path+L".tmp";
    HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    DWORD written=0;bool okay=WriteFile(file,data.data(),static_cast<DWORD>(data.size()),&written,nullptr)!=0
        &&written==data.size()&&FlushFileBuffers(file)!=0;
    CloseHandle(file);
    if(okay)okay=MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    if(!okay)DeleteFileW(temporary.c_str());else autoSaveTimer=0;
    return okay;
}
bool loadCurrentGame(){
    std::wstring path=gameSaveFile();if(path.empty())return false;
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER length{};bool okay=GetFileSizeEx(file,&length)!=0&&length.QuadPart>0&&length.QuadPart<2*1024*1024;
    std::string data;if(okay){data.resize(static_cast<size_t>(length.QuadPart));DWORD read=0;
        okay=ReadFile(file,&data[0],static_cast<DWORD>(data.size()),&read,nullptr)!=0&&read==data.size();}
    CloseHandle(file);if(!okay)return false;
    std::istringstream in(data);World restored;float savedZoom=17;
    if(!(in>>savedZoom)||!std::isfinite(savedZoom)||savedZoom<9||savedZoom>38)return false;
    std::string firstLine;std::getline(in,firstLine);
    if(!restored.load(in))return false;
    world=std::move(restored);zoom=savedZoom;cameraX=world.player.x;cameraZ=world.player.z;
    autoSaveTimer=0;showAudioSettings=false;
    return true;
}
void clearGameSave(){std::wstring path=gameSaveFile();if(!path.empty())DeleteFileW(path.c_str());}
void applyAudioVolumes(){
    if(musicPlayer)musicPlayer->SetVolume(.0875f*musicLevel/100.f);
    for(int i=0;i<SoundCount;++i)if(soundPlayers[i].player)
        soundPlayers[i].player->SetVolume(soundMix[i]*effectsLevel/100.f);
}
bool audioPath(const wchar_t* file,wchar_t (&path)[MAX_PATH]){
    GetModuleFileNameW(nullptr,path,MAX_PATH);
    wchar_t* slash=wcsrchr(path,L'\\');if(!slash)return false;
    return wcscpy_s(slash+1,MAX_PATH-(slash+1-path),file)==0;
}
void startMusic(){
    wchar_t path[MAX_PATH]={};if(!audioPath(L"Assets\\MainTheme.mp3",path))return;
    HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);musicCom=SUCCEEDED(hr);
    if(FAILED(hr)){std::cerr<<"BGM COM error "<<std::hex<<hr<<std::dec<<"\n";return;}
    hr=MFStartup(MF_VERSION);musicMf=SUCCEEDED(hr);
    if(FAILED(hr)){std::cerr<<"BGM Media Foundation error "<<std::hex<<hr<<std::dec<<"\n";return;}
    if(GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES){
        hr=MFPCreateMediaPlayer(path,TRUE,MFP_OPTION_NONE,nullptr,nullptr,&musicPlayer);
        if(FAILED(hr))std::cerr<<"BGM player error "<<std::hex<<hr<<std::dec<<"\n";
        else applyAudioVolumes();
    }else std::cerr<<"BGM file missing\n";
    for(int i=0;i<SoundCount;++i){
        if(!audioPath(soundFiles[i],path)||GetFileAttributesW(path)==INVALID_FILE_ATTRIBUTES){std::cerr<<"Sound file missing: "<<i<<"\n";continue;}
        hr=MFPCreateMediaPlayer(path,FALSE,MFP_OPTION_NONE,nullptr,nullptr,&soundPlayers[i].player);
        if(FAILED(hr))std::cerr<<"Sound player error "<<i<<" "<<std::hex<<hr<<std::dec<<"\n";
        else applyAudioVolumes();
    }
}
void playSound(SoundEffect effect){soundPlayers[effect].pending=true;}
void stopSound(SoundEffect effect){auto& sound=soundPlayers[effect];sound.pending=false;if(sound.player)sound.player->Stop();}
void updateSounds(){
    for(auto& sound:soundPlayers){
        if(!sound.pending||!sound.player)continue;
        MFP_MEDIAPLAYER_STATE state{};
        if(FAILED(sound.player->GetState(&state))||state==MFP_MEDIAPLAYER_STATE_EMPTY)continue;
        sound.pending=false;
        if(state==MFP_MEDIAPLAYER_STATE_PLAYING)sound.player->Stop();
        PROPVARIANT start{};start.vt=VT_I8;start.hVal.QuadPart=0;
        sound.player->SetPosition(GUID_NULL,&start);
        sound.player->Play();
    }
}
void updateMusic(float dt){
    updateSounds();
    if(!musicPlayer)return;
    musicPoll+=dt;if(musicPoll<1.f)return;musicPoll=0;
    MFP_MEDIAPLAYER_STATE state{};
    if(SUCCEEDED(musicPlayer->GetState(&state))&&state==MFP_MEDIAPLAYER_STATE_STOPPED){
        PROPVARIANT start{};start.vt=VT_I8;start.hVal.QuadPart=0;
        musicPlayer->SetPosition(GUID_NULL,&start);musicPlayer->Play();}
}
void stopMusic(){for(auto& sound:soundPlayers){if(sound.player){sound.player->Shutdown();sound.player->Release();sound.player=nullptr;}sound.pending=false;}
    if(musicPlayer){musicPlayer->Shutdown();musicPlayer->Release();musicPlayer=nullptr;}
    if(musicMf){MFShutdown();musicMf=false;}if(musicCom){CoUninitialize();musicCom=false;}}
bool held[256]={},arrows[4]={},capture=false,showHelp=false;
bool benchmark=false;
std::vector<double> benchmarkTimes;
std::chrono::steady_clock::time_point benchmarkStart;
void benchmarkBegin(){if(benchmark)benchmarkStart=std::chrono::steady_clock::now();}
void benchmarkEnd(){
    if(!benchmark)return;
    glFinish();
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-benchmarkStart).count();
    if(frames>60)benchmarkTimes.push_back(ms);
    if(frames==360){std::sort(benchmarkTimes.begin(),benchmarkTimes.end());double sum=0;for(double t:benchmarkTimes)sum+=t;
        GLint samples=0;glGetIntegerv(GL_SAMPLES,&samples);
        std::cout<<"[BENCHMARK] frames="<<benchmarkTimes.size()<<" mean_ms="<<sum/benchmarkTimes.size()<<" median_ms="<<benchmarkTimes[benchmarkTimes.size()/2]<<" p95_ms="<<benchmarkTimes[benchmarkTimes.size()*95/100]<<" samples="<<samples<<" renderer="<<glGetString(GL_RENDERER)<<"\n";
    }
}
int mouseX=0,mouseY=0;
bool mouseKnown=false;
bool equipmentPanel=false;int gearScroll=0,gearSelected=Pipe;
int draggedGear=-1,draggedSlot=-1;bool captureDrag=false;
GLFWwindow* gameWindow=nullptr;
void refreshAim();
GLuint stone=0,titleTexture=0;
int titleWidth=0,titleHeight=0;
GLuint groundLists[3]={};
HFONT koreanFonts[2]={};
std::map<unsigned int,GLuint> glyphs;
// Cache Windows Unicode glyphs, including Hangul, in the current GL context.
void drawUnicode(const std::string& utf8,int style=0) {
    int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),static_cast<int>(utf8.size()),nullptr,0);
    if(count<=0)return;
    std::wstring wide(count,L' ');
    MultiByteToWideChar(CP_UTF8,0,utf8.data(),static_cast<int>(utf8.size()),&wide[0],count);
    int index=style;
    if(!koreanFonts[index])koreanFonts[index]=CreateFontW(index==1?-20:-16,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Malgun Gothic");
    HDC dc=wglGetCurrentDC();HGDIOBJ old=SelectObject(dc,koreanFonts[index]);
    for(wchar_t ch:wide){unsigned int key=(index<<16)|static_cast<unsigned short>(ch);auto it=glyphs.find(key);
        if(it==glyphs.end()){GLuint id=glGenLists(1);if(!wglUseFontBitmapsW(dc,ch,1,id)){glDeleteLists(id,1);continue;}it=glyphs.emplace(key,id).first;}
        glCallList(it->second);
    }
    SelectObject(dc,old);
}
void releaseGraphics() {
    primitives::Release();if(stone)glDeleteTextures(1,&stone);stone=0;
    if(titleTexture)glDeleteTextures(1,&titleTexture);titleTexture=0;
    for(auto& list:groundLists){if(list)glDeleteLists(list,1);list=0;}
    for(const auto& glyph:glyphs)glDeleteLists(glyph.second,1);glyphs.clear();
    for(auto& font:koreanFonts){if(font)DeleteObject(font);font=nullptr;}
}
std::future<void> monitorJob;
const float PI=3.14159265f;
struct Color {float r,g,b;};
void color(Color c,float a=1){glColor4f(c.r,c.g,c.b,a);}
void box(float x,float y,float z,float w,float h,float d,Color c) {
    color(c);glBegin(GL_QUADS);
    glNormal3f(0,1,0);glTexCoord2f(0,0);glVertex3f(x,y+h,z);glTexCoord2f(w,0);glVertex3f(x+w,y+h,z);glTexCoord2f(w,d);glVertex3f(x+w,y+h,z+d);glTexCoord2f(0,d);glVertex3f(x,y+h,z+d);
    glNormal3f(0,-1,0);glVertex3f(x,y,z+d);glVertex3f(x+w,y,z+d);glVertex3f(x+w,y,z);glVertex3f(x,y,z);
    glNormal3f(0,0,1);glTexCoord2f(0,0);glVertex3f(x,y,z+d);glTexCoord2f(w,0);glVertex3f(x+w,y,z+d);glTexCoord2f(w,h);glVertex3f(x+w,y+h,z+d);glTexCoord2f(0,h);glVertex3f(x,y+h,z+d);
    glNormal3f(0,0,-1);glVertex3f(x+w,y,z);glVertex3f(x,y,z);glVertex3f(x,y+h,z);glVertex3f(x+w,y+h,z);
    glNormal3f(1,0,0);glTexCoord2f(0,0);glVertex3f(x+w,y,z+d);glTexCoord2f(d,0);glVertex3f(x+w,y,z);glTexCoord2f(d,h);glVertex3f(x+w,y+h,z);glTexCoord2f(0,h);glVertex3f(x+w,y+h,z+d);
    glNormal3f(-1,0,0);glVertex3f(x,y,z);glVertex3f(x,y,z+d);glVertex3f(x,y+h,z+d);glVertex3f(x,y+h,z);
    glEnd();
}
void ellipsoid(float x,float y,float z,float sx,float sy,float sz,Color c) {
    glDisable(GL_TEXTURE_2D);color(c);glPushMatrix();glTranslatef(x,y,z);glScalef(sx,sy,sz);primitives::Sphere();glPopMatrix();glEnable(GL_TEXTURE_2D);
}
void rod(float x,float y,float z,float xx,float yy,float zz,float radius,Color c) {
    float dx=xx-x,dy=yy-y,dz=zz-z,len=std::sqrt(dx*dx+dy*dy+dz*dz);if(len<.001f)return;
    glDisable(GL_TEXTURE_2D);color(c);glPushMatrix();glTranslatef(x,y,z);
    glRotatef(std::acos(std::max(-1.f,std::min(1.f,dz/len)))*180/PI,-dy,dx,0);
    primitives::Cylinder(radius,len);glPopMatrix();glEnable(GL_TEXTURE_2D);
}
void glow(float x,float y,float z,float radius,Color c,float strength=.025f) {
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glDepthMask(GL_FALSE);glEnable(GL_BLEND);
    // Fade vertex alpha continuously so the light has no concentric hard edges.
    glShadeModel(GL_SMOOTH);glBegin(GL_TRIANGLE_FAN);
    color(c,strength);glVertex3f(x,y,z);
    for(int k=0;k<=48;++k){float a=k*2*PI/48;color(c,0.f);
        glVertex3f(x+std::cos(a)*radius,y,z+std::sin(a)*radius);}
    glEnd();
    glDepthMask(GL_TRUE);glEnable(GL_LIGHTING);glEnable(GL_TEXTURE_2D);
}
void rescueBoat() {
    // A pointed working boat: low hull, open foredeck and a raised aft wheelhouse.
    glDisable(GL_TEXTURE_2D);
    glBegin(GL_QUADS);
    color({.17f,.31f,.35f});glNormal3f(0,0,-1);
    glVertex3f(-3.7f,.68f,-1.45f);glVertex3f(2.5f,.68f,-1.45f);glVertex3f(2.2f,-.3f,-.9f);glVertex3f(-3.25f,-.3f,-.9f);
    glNormal3f(0,0,1);
    glVertex3f(2.5f,.68f,1.45f);glVertex3f(-3.7f,.68f,1.45f);glVertex3f(-3.25f,-.3f,.9f);glVertex3f(2.2f,-.3f,.9f);
    color({.2f,.37f,.4f});glNormal3f(-1,0,0);
    glVertex3f(-3.7f,.68f,1.45f);glVertex3f(-3.7f,.68f,-1.45f);glVertex3f(-3.25f,-.3f,-.9f);glVertex3f(-3.25f,-.3f,.9f);
    glEnd();
    glBegin(GL_TRIANGLES);color({.23f,.42f,.43f});
    glVertex3f(2.5f,.68f,-1.45f);glVertex3f(4.35f,.55f,0);glVertex3f(2.2f,-.3f,-.9f);
    glVertex3f(4.35f,.55f,0);glVertex3f(2.35f,-.3f,0);glVertex3f(2.2f,-.3f,-.9f);
    glVertex3f(4.35f,.55f,0);glVertex3f(2.5f,.68f,1.45f);glVertex3f(2.2f,-.3f,.9f);
    glVertex3f(2.35f,-.3f,0);glVertex3f(4.35f,.55f,0);glVertex3f(2.2f,-.3f,.9f);
    glEnd();
    glBegin(GL_POLYGON);color({.42f,.49f,.46f});glNormal3f(0,1,0);
    glVertex3f(-3.65f,.69f,-1.35f);glVertex3f(2.45f,.69f,-1.35f);glVertex3f(4.25f,.56f,0);
    glVertex3f(2.45f,.69f,1.35f);glVertex3f(-3.65f,.69f,1.35f);glEnd();
    glEnable(GL_TEXTURE_2D);
    box(-2.7f,.7f,-1.08f,2.5f,1.55f,2.16f,{.38f,.48f,.47f});
    box(-2.95f,2.22f,-1.25f,3.f,.25f,2.5f,{.29f,.39f,.4f});
    box(-2.7f,1.25f,1.09f,.73f,.7f,.035f,{.25f,.58f,.64f});
    box(-1.86f,1.25f,1.09f,.73f,.7f,.035f,{.25f,.58f,.64f});
    box(-2.7f,1.25f,-1.125f,.73f,.7f,.035f,{.25f,.58f,.64f});
    box(-1.86f,1.25f,-1.125f,.73f,.7f,.035f,{.25f,.58f,.64f});
    box(-.16f,1.25f,-.75f,.035f,.7f,1.5f,{.27f,.58f,.62f});
    for(int side=-1;side<=1;side+=2){float z=side*1.37f;
        rod(-3.35f,.85f,z,2.55f,.85f,z,.055f,{.67f,.72f,.68f});
        for(float x=-3.2f;x<3.f;x+=1.45f)rod(x,.85f,z,x,1.42f,z,.045f,{.61f,.67f,.64f});
        rod(.05f,1.42f,z,2.5f,1.42f,z,.043f,{.65f,.72f,.67f});
        // Life rings hang outside the gunwale.
        for(int ring=0;ring<2;++ring){float cx=-2.65f+ring*3.85f,cz=side*1.49f;
            for(int j=0;j<10;++j){float a=j*2*PI/10,b=(j+1)*2*PI/10;
                rod(cx+std::cos(a)*.29f,.65f+std::sin(a)*.29f,cz,cx+std::cos(b)*.29f,.65f+std::sin(b)*.29f,cz,.055f,j%3?Color{.85f,.84f,.72f}:Color{.8f,.35f,.22f});}}}
    rod(2.55f,.85f,-1.35f,4.1f,.72f,0,.05f,{.65f,.72f,.67f});
    rod(2.55f,.85f,1.35f,4.1f,.72f,0,.05f,{.65f,.72f,.67f});
    rod(-1.5f,2.48f,0,-1.5f,3.35f,0,.045f,{.65f,.72f,.67f});
    ellipsoid(-1.5f,3.45f,0,.23f,.22f,.23f,{.48f,.95f,.82f});
}
void label(float x,float y,float z,const char* text,Color c) {
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);color(c);glRasterPos3f(x,y,z);
    drawUnicode(text);
    glEnable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}
bool lightOn(int id){return id%3==1||(id%3==2&&std::fmod(ambientTime+id*.37f,2.4f)<1.15f);}
void emergencyLight(float x,float y,float z,int id){
    bool on=lightOn(id);Color hue=on?Color{.95f,.27f,.12f}:Color{.22f,.12f,.09f};
    box(x-.25f,y-.1f,z-.13f,.5f,.22f,.26f,{.17f,.2f,.2f});
    glDisable(GL_LIGHTING);box(x-.18f,y-.06f,z+.135f,.36f,.14f,.025f,hue);glEnable(GL_LIGHTING);
    if(on)glow(x,.04f,z,1.1f,{.75f,.22f,.1f});
}
void lamp(float x,float z,bool warm,int id) {
    Color hue=warm?Color{.95f,.48f,.17f}:Color{.25f,.85f,.8f};
    bool on=lightOn(id);
    rod(x,0,z,x,3.7f,z,.065f,{.15f,.23f,.23f});rod(x,3.7f,z,x+.65f,3.7f,z,.045f,{.22f,.3f,.29f});
    box(x+.35f,3.55f,z-.18f,.65f,.16f,.36f,{.09f,.16f,.17f});
    glDisable(GL_LIGHTING);box(x+.4f,3.53f,z-.14f,.5f,.06f,.28f,on?Color{1.f,.96f,.76f}:Color{.08f,.13f,.13f});glEnable(GL_LIGHTING);
    if(on){glow(x+.65f,.045f,z,3.5f,hue,.12f);glow(x+.65f,.046f,z,1.7f,hue,.12f);}
}
Color gearColor(int g){const Color colors[]={{.7f,.78f,.8f},{.37f,.3f,.2f},{.85f,.32f,.1f},{.15f,.5f,.48f},{.26f,.31f,.42f},{.8f,.38f,.12f},{.17f,.32f,.5f},{.43f,.32f,.2f},{.4f,.48f,.5f},{.88f,.68f,.15f},{.16f,.4f,.6f},{.65f,.46f,.2f},{.64f,.17f,.13f}};return colors[g];}
// Shared geometry for held weapons, ground loot and inventory previews.
void gearModel(int g){
    Color c=gearColor(g);Color steel{.64f,.73f,.73f};int slot=gearInfo(g).slot;
    if(slot<=RangedSlot){
        if(g==Knife){rod(0,0,-.3f,0,0,.1f,.075f,{.12f,.19f,.2f});box(-.06f,-.025f,.1f,.12f,.05f,.48f,steel);box(-.13f,-.05f,.07f,.26f,.1f,.05f,c);}
        if(g==Pipe){rod(0,0,-.35f,0,0,.85f,.07f,c);rod(0,0,.85f,.22f,0,.85f,.08f,steel);}
        if(g==Axe){rod(0,0,-.3f,0,0,.95f,.055f,c);box(-.32f,-.07f,.65f,.46f,.14f,.28f,steel);box(-.34f,-.04f,.67f,.04f,.08f,.24f,{.87f,.9f,.86f});}
        if(g==Speargun||g==HeavySpeargun){box(-.12f,-.09f,-.15f,.24f,.18f,.65f,c);rod(0,0,.35f,0,0,g==Speargun?1.f:1.25f,.04f,steel);box(-.06f,-.27f,-.05f,.12f,.22f,.15f,{.17f,.19f,.19f});
            for(int j=0;j<(g==Speargun?1:2);++j)rod(-.15f+j*.3f,-.03f,-.1f,-.15f+j*.3f,-.03f,.4f,.09f,{.49f,.56f,.3f});}
    }else if(slot==TopSlot){box(-.3f,0,-.18f,.6f,.6f,.36f,c);if(g==WorkJacket){for(int j=0;j<2;++j)box(-.31f,.17f+j*.26f,.19f,.62f,.07f,.025f,{.86f,.84f,.52f});}else{for(int j=0;j<3;++j)box(-.25f,.08f+j*.17f,.19f,.5f,.13f,.07f,{.09f,.17f,.23f});}}
    else if(slot==BottomSlot){for(int j=0;j<2;++j){float xx=-.27f+j*.32f;box(xx,0,-.14f,.22f,.65f,.28f,c);if(g==ReinforcedPants)box(xx,.2f,.15f,.22f,.18f,.07f,{.17f,.23f,.26f});}}
    else if(slot==HatSlot){ellipsoid(0,.1f,0,.32f,.18f,.3f,c);box(-.34f,.02f,-.15f,.68f,.04f,.52f,c);if(g==ScoutHelmet)box(.16f,.13f,.22f,.14f,.1f,.12f,{.3f,.85f,.76f});}
    else {for(int j=0;j<2;++j){float xx=-.24f+j*.35f;box(xx,0,0,.22f,.16f,.32f,c);if(g==CombatGloves)box(xx,.17f,.12f,.22f,.04f,.12f,steel);}}
}
void itemModel(Item item,float x,float y,float z,float scale=1) {
    glPushMatrix();glTranslatef(x,y,z);glScalef(scale,scale,scale);
    switch(item) {
    case Air:
        rod(0,.15f,0,0,.9f,0,.22f,{.23f,.65f,.61f});
        ellipsoid(0,.15f,0,.22f,.12f,.22f,{.25f,.55f,.55f});ellipsoid(0,.9f,0,.22f,.12f,.22f,{.4f,.7f,.67f});
        box(-.23f,.3f,-.23f,.46f,.1f,.46f,{.8f,.85f,.73f});rod(0,1,0,0,1.13f,0,.06f,{.8f,.65f,.3f});rod(-.15f,1.13f,0,.15f,1.13f,0,.04f,{.6f,.65f,.62f});break;
    case Food:
        box(-.3f,.03f,-.2f,.43f,.6f,.3f,{.7f,.55f,.25f});box(-.29f,.26f,.11f,.4f,.18f,.02f,{.8f,.78f,.57f});
        rod(.24f,.05f,.03f,.24f,.4f,.03f,.2f,{.5f,.62f,.35f});rod(.24f,.4f,.03f,.24f,.43f,.03f,.21f,{.7f,.75f,.69f});break;
    case Medicine:
        box(-.37f,.05f,-.22f,.74f,.48f,.44f,{.76f,.79f,.7f});rod(-.17f,.65f,0,.17f,.65f,0,.04f,{.4f,.5f,.47f});rod(-.17f,.51f,0,-.17f,.65f,0,.04f,{.4f,.5f,.47f});rod(.17f,.51f,0,.17f,.65f,0,.04f,{.4f,.5f,.47f});
        box(-.055f,.14f,.23f,.11f,.29f,.02f,{.13f,.57f,.5f});box(-.15f,.23f,.23f,.3f,.1f,.02f,{.13f,.57f,.5f});break;
    case Battery:
        box(-.3f,.03f,-.21f,.6f,.64f,.42f,{.16f,.23f,.28f});box(-.31f,.17f,-.22f,.62f,.2f,.44f,{.86f,.57f,.17f});
        rod(-.15f,.67f,0,-.15f,.79f,0,.06f,{.7f,.73f,.68f});rod(.15f,.67f,0,.15f,.79f,0,.06f,{.7f,.73f,.68f});box(-.15f,.47f,.22f,.3f,.07f,.02f,{.5f,.9f,.8f});break;
    case Scrap:
        box(-.4f,.04f,-.3f,.65f,.09f,.6f,{.45f,.31f,.19f});box(-.22f,.13f,-.17f,.65f,.1f,.38f,{.44f,.5f,.5f});
        rod(-.35f,.24f,.23f,.25f,.24f,-.15f,.065f,{.63f,.58f,.4f});rod(.25f,.24f,-.15f,.35f,.5f,-.15f,.065f,{.63f,.58f,.4f});break;
    case Harpoon:
        for(int i=0;i<3;++i){float xx=-.16f+i*.16f;rod(xx,.08f,-.48f,xx,.18f,.52f,.026f,{.65f,.78f,.79f});
            glDisable(GL_TEXTURE_2D);color({.8f,.85f,.83f});glPushMatrix();glTranslatef(xx,.18f,.52f);primitives::Cone(.075f,.24f);glPopMatrix();glEnable(GL_TEXTURE_2D);}
        box(-.25f,.07f,-.08f,.5f,.13f,.09f,{.45f,.31f,.18f});break;
    default:break;
    }
    glPopMatrix();
}
void drawFurniture(const Furniture& f) {
    const auto& b=f.bounds;float x=b.x,y=.15f,z=b.z,w=b.w,h=b.h,d=b.d;
    Color wood{.35f,.29f,.2f},metal{.31f,.4f,.39f};
    if(f.kind==FurnitureKind::Sofa||f.kind==FurnitureKind::Pew){
        box(x,y,z,w,.35f,d,{.16f,.28f,.28f});box(x,y+.35f,z,w,.65f,.2f,wood);
        for(int j=0;j<2;++j)box(x+.08f+j*w*.5f,y+.35f,z+.25f,w*.5f-.13f,.15f,d-.35f,{.26f,.43f,.4f});
        box(x,y,z,.12f,.7f,d,wood);box(x+w-.12f,y,z,.12f,.7f,d,wood);return;}
    if(f.kind==FurnitureKind::Sink||f.kind==FurnitureKind::Stove){
        box(x,y,z,w,.8f,d,metal);box(x-.03f,y+.8f,z-.03f,w+.06f,.1f,d+.06f,{.65f,.7f,.64f});
        if(f.kind==FurnitureKind::Sink){ellipsoid(x+w*.5f,y+.91f,z+d*.5f,w*.35f,.025f,d*.32f,{.08f,.19f,.21f});rod(x+w*.6f,y+.9f,z+.12f,x+w*.6f,y+1.2f,z+.12f,.03f,wood);rod(x+w*.6f,y+1.2f,z+.12f,x+w*.6f,y+1.2f,z+.38f,.03f,metal);}
        else{for(int j=0;j<4;++j)ellipsoid(x+w*(.28f+(j%2)*.43f),y+.92f,z+d*(.28f+(j/2)*.43f),.19f,.018f,.19f,{.07f,.12f,.13f});box(x+.15f,y+.14f,z+d+.01f,w-.3f,.45f,.025f,{.04f,.11f,.13f});}return;}
    if(f.kind==FurnitureKind::Toilet){box(x+.1f,y,z,w-.2f,.8f,.25f,{.58f,.65f,.6f});ellipsoid(x+w*.5f,y+.3f,z+d*.6f,w*.38f,.3f,d*.38f,{.66f,.72f,.65f});ellipsoid(x+w*.5f,y+.58f,z+d*.6f,w*.28f,.025f,d*.27f,{.06f,.16f,.17f});return;}
    if(f.kind==FurnitureKind::Bath){box(x,y,z,w,.4f,d,{.55f,.65f,.62f});box(x+.1f,y+.41f,z+.12f,w-.2f,.02f,d-.24f,{.05f,.23f,.25f});rod(x+.2f,y+.4f,z+.15f,x+.2f,y+.75f,z+.15f,.04f,metal);return;}
    if(f.kind==FurnitureKind::Console){box(x,y,z,w,.8f,d,metal);box(x,y+.8f,z,w,.7f,.3f,{.12f,.22f,.24f});glDisable(GL_LIGHTING);box(x+.12f,y+.9f,z+.31f,w-.24f,.38f,.03f,{.1f,.56f,.53f});glEnable(GL_LIGHTING);for(int j=0;j<4;++j)box(x+.2f+j*.25f,y+.82f,z+.5f,.13f,.05f,.12f,{.69f,.47f,.19f});return;}
    if(f.kind==FurnitureKind::Tank){rod(x+w*.5f,y,z+d*.5f,x+w*.5f,y+1.8f,z+d*.5f,std::min(w,d)*.42f,{.18f,.45f,.41f});rod(x+w*.5f,y+1.8f,z+d*.5f,x+w*.5f,y+2,z+d*.5f,.2f,metal);box(x,y+.4f,z,w,.12f,d,{.37f,.38f,.28f});return;}
    if(f.kind==FurnitureKind::Workbench){box(x,y,z,w,.9f,d,wood);box(x-.08f,y+.9f,z-.08f,w+.16f,.12f,d+.16f,metal);rod(x+.2f,y+1.1f,z+.3f,x+w-.2f,y+1.1f,z+.6f,.05f,{.65f,.55f,.3f});box(x+.12f,y+1,z+.12f,.4f,.27f,.3f,{.12f,.23f,.24f});return;}
    if(f.kind==FurnitureKind::MedicalBed){box(x,y+.3f,z,w,.15f,d,metal);box(x+.06f,y+.45f,z+.05f,w-.12f,.15f,d-.1f,{.65f,.73f,.66f});rod(x+w+.1f,y,z+.1f,x+w+.1f,y+1.8f,z+.1f,.025f,metal);box(x+w,y+1.4f,z,.22f,.3f,.12f,{.33f,.62f,.59f});for(int j=0;j<4;++j)rod(x+.1f+(j%2)*(w-.2f),y,z+.1f+(j/2)*(d-.2f),x+.1f+(j%2)*(w-.2f),y+.3f,z+.1f+(j/2)*(d-.2f),.04f,metal);return;}
    if(f.kind==FurnitureKind::Rug){box(x,.155f,z,w,.015f,d,{.23f,.35f,.34f});for(int i=0;i<5;++i)box(x+.1f,.173f,z+.2f+i*.5f,w-.2f,.01f,.045f,{.42f,.4f,.28f});return;}
    if(f.kind==FurnitureKind::Bed){box(x,y,z,w,.25f,d,wood);box(x+.06f,y+.25f,z+.05f,w-.12f,.18f,d-.1f,{.58f,.61f,.48f});box(x+.12f,y+.44f,z+.1f,w-.24f,.12f,.36f,{.73f,.72f,.57f});box(x+.05f,y+.44f,z+.65f,w-.1f,.05f,d-.7f,{.2f,.41f,.42f});box(x,y,z,w,.75f,.09f,wood);return;}
    if(f.kind==FurnitureKind::Table||f.kind==FurnitureKind::Chair){float top=f.kind==FurnitureKind::Table?.72f:.4f;
        for(int i=0;i<4;++i)box(x+(i%2)*(w-.08f),y,z+(i/2)*(d-.08f),.08f,top,.08f,wood);
        box(x,y+top,z,w,.08f,d,wood);
        if(f.kind==FurnitureKind::Chair)box(x,y+top,z,w,.45f,.07f,wood);
        else{ellipsoid(x+w*.45f,y+top+.09f,z+d*.5f,.22f,.025f,.2f,{.66f,.7f,.58f});rod(x+w*.8f,y+top+.08f,z+d*.4f,x+w*.8f,y+top+.25f,z+d*.4f,.07f,{.42f,.57f,.52f});}return;}
    Color c=f.kind==FurnitureKind::Fridge?metal:wood;
    box(x,y,z,w,h,.07f,c);box(x,y,z,.08f,h,d,c);box(x+w-.08f,y,z,.08f,h,d,c);box(x,y+h-.07f,z,w,.07f,d,c);box(x,y,z,w,.09f,d,c);
    if(f.kind==FurnitureKind::Shelf){
        for(int level=1;level<=3;++level){float yy=y+level*.43f;box(x,yy,z,w,.05f,d,c);
            for(int j=0;j<4;++j){float xx=x+.2f+j*.36f;box(xx,yy+.05f,z+.12f,.14f,.19f+(j%2)*.1f,.25f,j%2?Color{.3f,.46f,.43f}:Color{.52f,.4f,.25f});}}
    }else if(f.kind==FurnitureKind::Drawers){
        for(int row=0;row<3;++row){float yy=y+.08f+row*.27f,offset=f.searched&&row==1?.33f:0;
            box(x+.06f,yy,z+d-.08f+offset,w-.12f,.24f,.08f,c);rod(x+w*.35f,yy+.12f,z+d+.02f+offset,x+w*.65f,yy+.12f,z+d+.02f+offset,.025f,{.63f,.63f,.46f});
            if(offset>0)box(x+.08f,yy,z+.1f,w-.16f,.03f,d+offset-.2f,{.16f,.2f,.19f});}
    }else{
        int doors=f.kind==FurnitureKind::Wardrobe?2:1;
        for(int side=0;side<doors;++side){float dw=w/doors;
            glPushMatrix();glTranslatef(x+side*dw,y,z+d);if(f.searched)glRotatef(-65,0,1,0);
            box(0,0,0,dw-.025f,h,.08f,c);rod(dw-.14f,h*.45f,.12f,dw-.14f,h*.65f,.12f,.025f,{.67f,.69f,.57f});
            if(f.kind==FurnitureKind::Fridge)box(.03f,h*.7f,.085f,dw-.06f,.025f,.015f,{.12f,.21f,.22f});glPopMatrix();}
        if(f.kind==FurnitureKind::Fridge){for(int j=1;j<4;++j)box(x+.08f,y+j*.4f,z+.1f,w-.16f,.035f,d-.15f,{.55f,.6f,.54f});}
        else{rod(x+.1f,y+h-.35f,z+d*.5f,x+w-.1f,y+h-.35f,z+d*.5f,.025f,metal);for(int j=0;j<3;++j)box(x+.15f+j*.3f,y+.55f,z+.25f,.2f,.95f,.15f,{.18f,.31f,.29f});}
    }
    if(f.searchable())box(x+w-.17f,y+h-.2f,z+d+.1f,.08f,.08f,.015f,f.searched?Color{.17f,.27f,.26f}:Color{.66f,.66f,.42f});
}
void drawBuilding(const Building& b) {
    const float x=b.x,z=b.z,w=b.w,d=b.d,h=b.h;
    bool inside=world.player.x>x-.8f&&world.player.x<x+w+.8f&&world.player.z>z-.8f&&world.player.z<z+d+1;
    const Color skins[]={{.31f,.36f,.33f},{.38f,.46f,.42f},{.35f,.3f,.23f},{.25f,.31f,.32f},{.24f,.39f,.39f},{.35f,.34f,.29f},{.26f,.3f,.27f}};
    Color wall=skins[static_cast<int>(b.type)];
    box(x-.2f,-.02f,z-.2f,w+.4f,.14f,d+.4f,{.32f,.39f,.39f});
    // Tiled interiors remain visible when the player enters a house.
    for(int ix=0;ix<int(w);++ix)for(int iz=0;iz<int(d);++iz)box(x+ix,.12f,z+iz,.97f,.025f,.97f,(ix+iz)%2?Color{.2f,.29f,.29f}:Color{.27f,.34f,.32f});
    if(inside){
        const Color finishes[]={{.24f,.34f,.33f},{.33f,.37f,.29f},{.19f,.32f,.35f},{.36f,.36f,.29f},{.24f,.29f,.3f}};
        for(const auto& room:b.rooms){const auto& r=room.bounds;box(r.x,.16f,r.z,r.w,.015f,r.d,finishes[room.finish]);
            for(float zz=r.z+.5f;zz<r.z+r.d;zz+=1)box(r.x,.18f,zz,r.w,.012f,.025f,{.13f,.24f,.25f});
            label(r.x+r.w*.7f-.45f,2.4f,r.z+r.d*.5f,room.name,{.72f,.83f,.72f});}
        for(const auto& p:b.partitions){box(p.x,.17f,p.z,p.w,.65f,p.d,wall);box(p.x,.82f,p.z,p.w,.05f,p.d,{.43f,.52f,.48f});}
        for(size_t i=0;i<b.rooms.size();++i){const auto& r=b.rooms[i].bounds;
            if(i%2==0)emergencyLight(r.x+r.w-.55f,1.25f,r.z+.55f,int(b.x+b.z)+int(i));
        }
    }
    float outerHeight=inside?.55f:h,mid=x+w*.5f,center=b.doorCenter;
    if(b.entrance==DoorSide::North){box(x,0,z,w*.5f-.9f,outerHeight,.22f,wall);box(mid+.9f,0,z,w*.5f-.9f,outerHeight,.22f,wall);}
    else box(x,0,z,w,outerHeight,.22f,wall);
    if(b.entrance==DoorSide::South){box(x,0,z+d-.22f,w*.5f-.9f,outerHeight,.22f,wall);box(mid+.9f,0,z+d-.22f,w*.5f-.9f,outerHeight,.22f,wall);}
    else box(x,0,z+d-.22f,w,outerHeight,.22f,wall);
    if(b.entrance==DoorSide::West){box(x,0,z,.22f,outerHeight,center-z-.9f,wall);box(x,0,center+.9f,.22f,outerHeight,z+d-center-.9f,wall);}
    else box(x,0,z,.22f,outerHeight,d,wall);
    if(b.entrance==DoorSide::East){box(x+w-.22f,0,z,.22f,outerHeight,center-z-.9f,wall);box(x+w-.22f,0,center+.9f,.22f,outerHeight,z+d-center-.9f,wall);}
    else box(x+w-.22f,0,z,.22f,outerHeight,d,wall);
    // The frame follows the opening in the matching collision wall.
    Color frame{.3f,.21f,.14f};
    if(b.entrance==DoorSide::South||b.entrance==DoorSide::North){float zz=b.entrance==DoorSide::South?z+d-.3f:z-.1f;
        box(center-.98f,0,zz,.12f,2.25f,.4f,frame);box(center+.86f,0,zz,.12f,2.25f,.4f,frame);
        box(center-.98f,2.2f,zz,1.96f,.16f,.4f,frame);}
    else{float xx=b.entrance==DoorSide::East?x+w-.3f:x-.1f;
        box(xx,0,center-.98f,.4f,2.25f,.12f,frame);box(xx,0,center+.86f,.4f,2.25f,.12f,frame);
        box(xx,2.2f,center-.98f,.4f,.16f,1.96f,frame);}
    Vec entry=b.entrance==DoorSide::South?Vec{center,z+d+1.f}:b.entrance==DoorSide::North?Vec{center,z-1.f}:
        b.entrance==DoorSide::West?Vec{x-1.f,center}:Vec{x+w+1.f,center};
    if(!inside){
        emergencyLight(entry.x,2.55f,entry.z,int(x+z));
    }
    for(int j=0;j<3;++j) {
        float wx=x+.65f+j*(w-1.8f)/3;
        if(!inside&&(b.entrance!=DoorSide::South||wx+.85f<center-.98f||wx>center+.98f)){
            box(wx,1.2f,z+d,.85f,1.05f,.04f,{.035f,.11f,.13f});box(wx,1.23f,z+d+.03f,.82f,.06f,.08f,{.35f,.45f,.42f});box(wx+.4f,1.2f,z+d+.04f,.04f,1.05f,.04f,{.32f,.41f,.38f});}
        float wz=z+.8f+j*1.8f;if(b.entrance!=DoorSide::East||wz+1.15f<center-.98f||wz>center+.98f)
            box(x+w,1.1f,wz,.04f,inside?.12f:1.1f,1.15f,{.05f,.18f,.19f});
    }
    if(!inside&&(b.type==BuildingKind::Lab||b.type==BuildingKind::Workshop||b.type==BuildingKind::Utility)){
        // A cracked observation pane, with an empty corner and jagged surviving glass.
        float wx=x+w*.62f,wy=1.25f,wz=z+d+.07f;
        box(wx-.1f,wy-.1f,wz,2.1f,.08f,.09f,{.23f,.31f,.3f});
        box(wx-.1f,wy+1.05f,wz,2.1f,.08f,.09f,{.23f,.31f,.3f});
        box(wx-.1f,wy,wz,.08f,1.1f,.09f,{.23f,.31f,.3f});
        box(wx+1.9f,wy,wz,.08f,1.1f,.09f,{.23f,.31f,.3f});
        box(wx,wy,wz+.015f,1.2f,.95f,.025f,{.08f,.22f,.25f});
        rod(wx+1.15f,wy+.95f,wz+.08f,wx+.55f,wy+.4f,wz+.08f,.018f,{.55f,.7f,.68f});
        rod(wx+.55f,wy+.4f,wz+.08f,wx+.9f,wy+.12f,wz+.08f,.018f,{.55f,.7f,.68f});
        // Ruptured wall pipe and kelp hanging from its lower joint.
        rod(x+w+.3f,2.4f,z+2,x+w+.3f,1.3f,z+2,.11f,{.34f,.24f,.17f});
        rod(x+w+.3f,1.3f,z+2,x+w+.3f,1.3f,z+3.1f,.11f,{.34f,.24f,.17f});
        for(int strand=0;strand<3;++strand)rod(x+w+.3f,1.3f,z+3.f+strand*.1f,x+w+.4f+strand*.12f,.2f+strand*.18f,z+3.2f,.035f,{.1f,.31f,.22f});
    }
    for(const auto& f:world.districts[world.district].furniture)
        if(f.bounds.x>=x&&f.bounds.x<x+w&&f.bounds.z>=z&&f.bounds.z<z+d)drawFurniture(f);
    if(!inside) {
        box(x-.15f,h,z-.15f,w+.3f,.22f,d+.3f,{.15f,.23f,.24f});
        // Raised seams, parapets and rooftop air exchangers.
        for(int i=0;i<int(w)*2;++i)box(x+i*.5f,h+.23f,z,.035f,.035f,d,{.24f,.31f,.3f});
        box(x,h+.2f,z,w,.28f,.16f,{.3f,.36f,.34f});box(x,h+.2f,z,.16f,.28f,d,{.3f,.36f,.34f});
        box(x+1,h+.25f,z+1,1.8f,.65f,1.3f,{.3f,.36f,.35f});
        for(int i=0;i<7;++i)box(x+1.1f+i*.22f,h+.92f,z+1.1f,.09f,.025f,1.1f,{.1f,.17f,.18f});
        rod(x+w-1.2f,h+.2f,z+1.4f,x+w-1.2f,h+1.35f,z+1.4f,.35f,{.32f,.26f,.18f});
        if(b.entrance==DoorSide::South)box(x+.3f,h-.65f,z+d+.08f,w-.6f,.48f,.18f,{.04f,.14f,.16f});
        else if(b.entrance==DoorSide::North)box(center-1.2f,2.5f,z-.2f,2.4f,.42f,.12f,{.04f,.14f,.16f});
        else box(b.entrance==DoorSide::West?x-.2f:x+w+.08f,2.5f,center-1.2f,.12f,.42f,2.4f,{.04f,.14f,.16f});
        if(zoom<28)label(entry.x,h+2.f,entry.z,b.name,{.5f,.83f,.77f});
        // Corroded courses and broken external piping.
        for(int j=0;j<5;++j)box(x+.1f,.3f+j*.55f,z+d+.03f,w*.27f,.025f,.025f,{.18f,.25f,.24f});
        rod(x+w+.17f,0,z+1,x+w+.17f,h-.4f,z+1,.085f,{.38f,.23f,.13f});
        if(b.type==BuildingKind::Home||b.type==BuildingKind::Chapel){
            color(b.type==BuildingKind::Home?Color{.14f,.23f,.25f}:Color{.22f,.25f,.24f});
            glBegin(GL_QUADS);glNormal3f(-.4f,.9f,0);glVertex3f(x-.3f,h+.25f,z-.3f);glVertex3f(x+w*.5f,h+1.7f,z-.3f);glVertex3f(x+w*.5f,h+1.7f,z+d+.3f);glVertex3f(x-.3f,h+.25f,z+d+.3f);
            glNormal3f(.4f,.9f,0);glVertex3f(x+w*.5f,h+1.7f,z-.3f);glVertex3f(x+w+.3f,h+.25f,z-.3f);glVertex3f(x+w+.3f,h+.25f,z+d+.3f);glVertex3f(x+w*.5f,h+1.7f,z+d+.3f);glEnd();
            if(b.type==BuildingKind::Chapel){box(x+w*.5f-.8f,h,z+1,1.6f,3,1.6f,wall);rod(x+w*.5f,h+3,z+1.8f,x+w*.5f,h+4.6f,z+1.8f,.08f,{.42f,.52f,.44f});}}
        if(b.type==BuildingKind::Workshop||b.type==BuildingKind::Utility){for(int j=0;j<3;++j)rod(x+2+j*2,h+.2f,z+2,x+2+j*2,h+2.3f,z+2,.6f,{.37f,.27f,.18f});}
        if(b.type==BuildingKind::Lab){ellipsoid(x+w*.5f,h+.4f,z+d*.5f,2.2f,1.4f,2.2f,{.2f,.46f,.48f});for(int j=0;j<3;++j)box(x+1,h+.3f,z+d-2-j*.7f,3,.08f,.5f,{.09f,.21f,.29f});}
        if(b.type==BuildingKind::Market){if(b.entrance==DoorSide::South||b.entrance==DoorSide::North){float zz=b.entrance==DoorSide::South?z+d:z-1.8f;
                box(center-2.2f,2.7f,zz,4.4f,.15f,1.8f,{.4f,.31f,.18f});for(int j=0;j<4;++j)box(center-2.1f+j,2.86f,zz,.38f,.02f,1.8f,{.5f,.44f,.28f});}
            else{float xx=b.entrance==DoorSide::East?x+w:x-1.8f;box(xx,2.7f,center-2.2f,1.8f,.15f,4.4f,{.4f,.31f,.18f});}}
        if(b.type==BuildingKind::Clinic){glDisable(GL_LIGHTING);
            if(b.entrance==DoorSide::South||b.entrance==DoorSide::North){float zz=b.entrance==DoorSide::South?z+d+.1f:z-.14f;
                box(center-.09f,2,zz,.18f,1,.04f,{.24f,.8f,.66f});box(center-.44f,2.4f,zz,.88f,.18f,.04f,{.24f,.8f,.66f});}
            else{float xx=b.entrance==DoorSide::East?x+w+.1f:x-.14f;box(xx,2,center-.09f,.04f,1,.18f,{.24f,.8f,.66f});box(xx,2.4f,center-.44f,.04f,.18f,.88f,{.24f,.8f,.66f});}
            glEnable(GL_LIGHTING);}
        // Corrosion seams, flood marks, boarded windows, pressure ribs and failing warning lights.
        for(int j=0;j<int(w);j+=2){box(x+j,.55f,z+d+.05f,1.5f,.14f,.025f,{.12f,.26f,.22f});rod(x+j,0,z+d+.12f,x+j,h,z+d+.12f,.045f,{.26f,.3f,.27f});}
        for(int j=0;j<3;++j){float zz=z+1+j*2;rod(x+w+.08f,.9f,zz,x+w+.1f,2.2f,zz+1,.07f,{.36f,.25f,.15f});}
        glow(entry.x,.2f,entry.z,2,{.8f,.34f,.12f});
    }
    for(int j=0;j<4;++j){float xx=x+.7f+j*(w-1.4f)/4;rod(xx,0,z+d+.18f,xx+.2f,.8f+(j%2)*.5f,z+d+.28f,.05f,{.1f,.29f,.22f});ellipsoid(xx,.14f,z+d+.2f,.18f,.12f,.15f,{.27f,.44f,.36f});}
    // Dangling kelp on the back wall and corners.
    for(int j=0;j<6;++j) {
        float xx=x+.2f+j*w/6;
        rod(xx,h,z+.26f,xx+.18f,h-1.2f-(j%3)*.3f,z+.35f,.04f,{.12f,.26f,.19f});
    }
}
void diver(bool preview=false) {
    float phase=(!preview&&world.moving)?std::sin(world.time*(world.sprint?15:9)):0;
    float x=preview?0:world.player.x,z=preview?0:world.player.z;
    glow(x,.04f,z,.7f,{.03f,.09f,.1f});
    Vec heading=(!preview&&world.attackFx>0)?world.attackDirection:(preview?Vec{0,1}:world.facing);
    float progress=(!preview&&world.attackFx>0)?1-world.attackFx/world.attackDuration:1;
    float swing=(!preview&&world.attackFx>0)?std::sin(progress*PI):0;
    bool melee=(!preview&&world.attackFx>0)&&world.attackKind==AttackKind::Melee;
    float boardingHeight=(!preview&&world.mode==Mode::Boarding&&z>27.5f&&z<30.5f&&x<6.f)?(x<-.7f?.69f:.35f):0.f;
    glPushMatrix();glTranslatef(x,boardingHeight,z);glRotatef(std::atan2(heading.x,heading.z)*180/PI,0,1,0);
    float squat=(!preview&&world.crouch)?.22f:0;
    // Clothing replaces covered body surfaces instead of being drawn over them.
    int pants=world.equipped[BottomSlot];
    Color legColor=pants>=0?gearColor(pants):Color{.16f,.23f,.23f};
    for(int j=0;j<2;++j){float side=j?1.f:-1.f,step=(j?-phase:phase)*.15f;
        rod(side*.15f,.7f-squat,0,side*.17f,.14f,step,pants>=0?.125f:.105f,legColor);
        if(pants==ReinforcedPants)box(side*.16f-.11f,.27f-squat*.4f,step*.55f+.1f,.22f,.2f,.1f,{.2f,.27f,.29f});
    }
    box(-.25f,.06f,phase*.15f-.13f,.18f,.14f,.36f,{.07f,.12f,.13f});
    box(.07f,.06f,-phase*.15f-.13f,.18f,.14f,.36f,{.07f,.12f,.13f});
    glPushMatrix();glTranslatef(0,0,melee?swing*.22f:-swing*.1f);
    int top=world.equipped[TopSlot],gloves=world.equipped[GlovesSlot];
    Color sleeve=top>=0?gearColor(top):Color{.37f,.36f,.24f};
    if(top>=0){
        glPushMatrix();glTranslatef(0,.72f-squat,0);gearModel(top);glPopMatrix();
        rod(0,1.28f-squat,0,0,1.41f-squat,0,.13f,{.12f,.2f,.21f});
    }else ellipsoid(0,1.03f-squat,0,.32f,.4f,.24f,{.5f,.43f,.26f});
    if(world.equipped[HatSlot]>=0){glPushMatrix();glTranslatef(0,1.7f-squat,.02f);gearModel(world.equipped[HatSlot]);glPopMatrix();}
    if(world.equipped[GlovesSlot]>=0)box(-.48f,.76f-squat,.12f,.2f,.19f,.25f,gearColor(world.equipped[GlovesSlot]));
    rod(-.16f,.65f-squat,-.28f,-.16f,1.32f-squat,-.28f,.13f,{.33f,.46f,.44f});
    rod(.16f,.65f-squat,-.28f,.16f,1.32f-squat,-.28f,.13f,{.33f,.46f,.44f});
    ellipsoid(0,1.52f-squat,.02f,.28f,.28f,.27f,{.64f,.55f,.33f});
    ellipsoid(0,1.53f-squat,.22f,.21f,.15f,.08f,{.025f,.12f,.15f});
    rod(-.32f,1.22f-squat,0,-.38f,(gloves>=0?.94f:.84f)-squat,gloves>=0?.15f:.2f,.09f,sleeve);
    // A broad shoulder sweep for melee; a braced arm and recoil for the launcher.
    glPushMatrix();glTranslatef(.3f,1.15f-squat,0);
    float sweep=progress<.2f?-65.f*progress/.2f:(progress<.65f?-65.f+150.f*(progress-.2f)/.45f:85.f*(1-progress)/.35f);
    glRotatef(melee?sweep:0,0,1,0);
    float reach=melee?swing*.45f:-swing*.2f;
    rod(0,0,0,.08f,-.16f,(gloves>=0?.29f:.38f)+reach,.10f,sleeve);
    int weapon=world.equipped[(!preview&&world.attackFx>0)&&!melee?RangedSlot:MeleeSlot];
    glPushMatrix();glTranslatef(.08f,-.16f,.45f+reach);if(weapon>=0)gearModel(weapon);glPopMatrix();
    if(gloves>=0)box(-.02f,-.25f,.29f+reach,.2f,.18f,.24f,gearColor(gloves));
    glPopMatrix();
    if(!preview&&world.lamp){glDisable(GL_LIGHTING);ellipsoid(.17f,1.66f-squat,.22f,.07f,.06f,.07f,{.7f,1,.93f});glEnable(GL_LIGHTING);}
    glPopMatrix();glPopMatrix();
    if(!preview&&world.lamp)glow(x+world.facing.x*2,.06f,z+world.facing.z*2,3,{.22f,.65f,.58f});
}
void attackEffects() {
    if(world.attackFx<=0)return;
    float t=1-world.attackFx/world.attackDuration;
    Vec p=world.attackOrigin,d=world.attackDirection;
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glDepthMask(GL_FALSE);
    if(world.attackKind==AttackKind::Melee) {
        float base=std::atan2(d.x,d.z),end=base-MELEE_HALF_ANGLE+2*MELEE_HALF_ANGLE*t;
        glBegin(GL_TRIANGLE_STRIP);
        for(int i=0;i<=20;++i){float a=std::max(base-MELEE_HALF_ANGLE,end-.75f+i*.75f/20);float fade=(i/20.f)*(1-t)*.7f;
            glColor4f(.4f,.95f,.85f,fade);glVertex3f(p.x+std::sin(a)*1.1f,1,p.z+std::cos(a)*1.1f);
            glColor4f(.8f,1,.95f,fade);glVertex3f(p.x+std::sin(a)*MELEE_REACH,1,p.z+std::cos(a)*MELEE_REACH);}
        glEnd();
    }else {
        float travel=std::min(1.f,t*4),tail=std::max(0.f,travel-.18f);
        Vec end=world.attackEnd;
        glLineWidth(3);glColor4f(.6f,1,.93f,1-t);glBegin(GL_LINES);
        glVertex3f(p.x+(end.x-p.x)*tail,1,p.z+(end.z-p.z)*tail);
        glVertex3f(p.x+(end.x-p.x)*travel,1,p.z+(end.z-p.z)*travel);glEnd();glLineWidth(1);
        if(t<.3f){ellipsoid(p.x+d.x*.9f,1,p.z+d.z*.9f,.19f*(1-t),.19f*(1-t),.19f*(1-t),{.7f,1,.9f});glDisable(GL_TEXTURE_2D);}
    }
    if(world.attackHit){Vec hit=world.attackEnd;glColor4f(1,.65f,.24f,1-t);glBegin(GL_LINES);
        for(int i=0;i<8;++i){float a=i*PI/4;glVertex3f(hit.x,1,hit.z);glVertex3f(hit.x+std::cos(a)*t,1+std::sin(a)*t,hit.z+std::sin(a)*t);}glEnd();}
    glDepthMask(GL_TRUE);glEnable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}
void monster(const Creature& c,int index) {
    float x=c.p.x,z=c.p.z;
    if(c.health<=0){ellipsoid(x,.13f,z,.65f,.14f,.4f,{.16f,.19f,.19f});return;}
    int variant=c.variant%4;
    const Color skins[]={{.28f,.43f,.35f},{.48f,.34f,.29f},{.31f,.35f,.53f},{.54f,.52f,.36f}};
    const Color clothes[]={{.62f,.35f,.13f},{.65f,.72f,.65f},{.16f,.25f,.4f},{.3f,.19f,.15f}};
    const Color eyes[]={{.35f,.95f,.8f},{1,.6f,.25f},{.68f,.55f,1},{.8f,.95f,.3f}};
    float t=world.time*5+index;Color skin=skins[variant],cloth=clothes[variant];
    if(c.kind) {
        ellipsoid(x,.5f,z,.6f,.35f,.7f,skin);
        if(variant==0){for(int j=0;j<3;++j)ellipsoid(x,.72f,z-.35f+j*.3f,.48f,.17f,.13f,{.16f,.29f,.22f});}
        if(variant==1){for(int j=0;j<5;++j){float a=j*2*PI/5;rod(x+std::cos(a)*.35f,.65f,z+std::sin(a)*.4f,x+std::cos(a)*.75f,1.05f,z+std::sin(a)*.8f,.09f,{.68f,.51f,.35f});}}
        if(variant==2){for(int j=0;j<4;++j)ellipsoid(x-.3f+(j%2)*.6f,.75f,z-.25f+(j/2)*.5f,.16f,.16f,.16f,{.45f,.65f,.72f});}
        if(variant==3){for(int j=0;j<2;++j){float side=j?1.f:-1.f;rod(x+side*.4f,.5f,z+.3f,x+side*.95f,.35f,z+.85f,.13f,skin);rod(x+side*.95f,.35f,z+.85f,x+side*.6f,.45f,z+1.2f,.09f,{.65f,.59f,.38f});}}
        for(int k=0;k<6;++k){float a=k*PI/3;rod(x,.5f,z,x+std::cos(a),.1f,z+std::sin(a),.055f,{.21f,.33f,.3f});}
    }else {
        ellipsoid(x,.95f,z,.25f,.65f,.23f,skin);ellipsoid(x,1.67f,z+.12f,.24f,.27f,.28f,{.4f,.45f,.4f});
        // Drowned worker, medic, security guard and ragged civilian.
        box(x-.27f,.64f,z-.24f,.54f,.65f,.5f,cloth);
        box(x-.28f,.73f,z+.27f,.56f,.08f,.025f,{.13f,.18f,.17f});
        if(variant==0){ellipsoid(x,1.9f,z+.12f,.29f,.13f,.3f,{.75f,.52f,.15f});box(x-.3f,1.03f,z+.27f,.6f,.1f,.03f,{.78f,.72f,.38f});}
        if(variant==1){box(x+.08f,1.04f,z+.28f,.06f,.2f,.02f,{.65f,.14f,.12f});box(x+.01f,1.11f,z+.28f,.2f,.06f,.02f,{.65f,.14f,.12f});box(x-.28f,.45f,z-.23f,.56f,.22f,.5f,cloth);}
        if(variant==2){box(x-.22f,.87f,z+.28f,.44f,.35f,.09f,{.09f,.16f,.2f});ellipsoid(x,1.89f,z+.12f,.27f,.11f,.29f,cloth);box(x-.17f,1.59f,z+.34f,.34f,.12f,.08f,{.08f,.14f,.17f});}
        if(variant==3){for(int j=0;j<3;++j)box(x-.25f+j*.18f,.48f+(j%2)*.08f,z+.05f,.12f,.22f,.22f,cloth);rod(x-.2f,1.3f,z-.15f,x-.4f,1.85f,z-.12f,.045f,{.13f,.32f,.2f});}
        rod(x-.2f,1.2f,z,x-.6f,.4f+std::sin(t)*.1f,z+.25f,.07f,skin);
        rod(x+.2f,1.2f,z,x+.6f,.4f-std::sin(t)*.1f,z+.25f,.07f,skin);
        rod(x-.12f,.55f,z,x-.25f,.08f,z+std::sin(t)*.15f,.07f,skin);
        rod(x+.12f,.55f,z,x+.25f,.08f,z-std::sin(t)*.15f,.07f,skin);
    }
    glDisable(GL_LIGHTING);ellipsoid(x-.09f,c.kind?.65f:1.7f,z+.36f,.045f,.035f,.04f,eyes[variant]);ellipsoid(x+.09f,c.kind?.65f:1.7f,z+.36f,.045f,.035f,.04f,eyes[variant]);glEnable(GL_LIGHTING);
    if(c.memory>0)label(x,2.2f,z,"!",{1,.4f,.23f});
}
void ground() {
    int area=world.district;
    if(groundLists[area]){glCallList(groundLists[area]);return;}
    groundLists[area]=glGenLists(1);glNewList(groundLists[area],GL_COMPILE_AND_EXECUTE);
    box(0,-.65f,0,WORLD_SIZE,.5f,WORLD_SIZE,{.065f,.14f,.17f});
    for(int x=0;x<WORLD_SIZE;x+=2)for(int z=0;z<WORLD_SIZE;z+=2){
        float grain=((x*37+z*13)%17)*.0018f;
        bool road=onVillageRoad(float(x+1),float(z+1));
        bool park=x>=53&&x<=96&&z>=54&&z<=98;
        bool path=park&&((x>=74&&x<=78)||(z>=76&&z<=80));
        Color surface=road?Color{.105f+grain,.17f+grain,.18f+grain}:path?Color{.33f+grain,.39f+grain,.34f+grain}:park?Color{.11f+grain,.29f+grain,.21f+grain}:Color{.19f+grain,.27f+grain,.26f+grain};
        box(static_cast<float>(x),-.1f,static_cast<float>(z),1.98f,.1f,1.98f,surface);
    }
    for(const auto& road:VILLAGE_ROADS){
        float dx=road.bx-road.ax,dz=road.bz-road.az,len=std::hypot(dx,dz);
        for(float t=4;t<len-1;t+=5){float x=road.ax+dx*t/len,z=road.az+dz*t/len;
            rod(x,.018f,z,x+dx/len*1.4f,.018f,z+dz/len*1.4f,.045f,{.50f,.46f,.30f});}
    }
    for(int i=0;i<850;++i){float x=((i*173)%(WORLD_SIZE*10-20))/10.f+.5f,z=((i*97)%(WORLD_SIZE*10-20))/10.f+.5f;
        if(world.blocked(area,{x,z},.2f)||onVillageRoad(x,z,1))continue;
        box(x,.025f,z,.15f+(i%3)*.1f,.09f,.22f,{.16f,.23f,.22f});
        if(i%4==0)rod(x,.04f,z,x+.7f,.045f,z+.6f,.016f,{.06f,.12f,.13f});
    }
    for(int i=0;i<WORLD_SIZE/3;++i){float v=i*3.f;
        box(v,0,.1f,2.7f,.7f+(i%3)*.4f,.5f,{.17f,.25f,.25f});box(v,0,WORLD_SIZE-.7f,2.7f,.6f,.5f,{.17f,.25f,.25f});
        box(.1f,0,v,.5f,1.1f,2.7f,{.17f,.25f,.25f});box(WORLD_SIZE-.7f,0,v,.5f,1,2.7f,{.17f,.25f,.25f});}
    glEndList();
}
float seaWave(float x,float z) {
    return std::sin(x*.105f+ambientTime*.85f)*std::cos(z*.085f-ambientTime*.66f)
        +.38f*std::sin((x+z)*.21f+ambientTime*1.24f);
}
void outerSea() {
    // A low, animated sea floor surrounds the solid playable island. The village hides the center.
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);
    constexpr float step=8.f;
    for(float z=-160.f;z<WORLD_SIZE+160.f;z+=step){
        glBegin(GL_TRIANGLE_STRIP);
        for(float x=-160.f;x<=WORLD_SIZE+160.f;x+=step)for(int side=0;side<2;++side){
            float zz=z+side*step;
            float wave=seaWave(x,zz);
            float shimmer=.055f*wave+.025f*std::sin(x*.34f-zz*.27f+ambientTime*1.8f);
            glColor3f(.04f+shimmer*.45f,.16f+shimmer,.22f+shimmer*1.35f);
            glVertex3f(x,-.48f+wave*.16f,zz);
        }
        glEnd();
    }
    // Moving, broken highlights make the water readable without a repeating tile pattern.
    glDepthMask(GL_FALSE);glLineWidth(1.5f);glBegin(GL_LINES);
    for(int z=-85;z<WORLD_SIZE+85;z+=4)for(int x=-85;x<WORLD_SIZE+85;x+=4){
        if(x>=-1&&x<=WORLD_SIZE+1&&z>=-1&&z<=WORLD_SIZE+1)continue;
        unsigned int hash=unsigned(x+100)*73856093u^unsigned(z+100)*19349663u;
        hash^=hash>>16;hash*=0x7feb352du;hash^=hash>>15;hash*=0x846ca68bu;hash^=hash>>16;
        if(hash%5u>1u)continue;
        float drift=.55f*std::sin(ambientTime*.9f+float(hash%29u));
        float xx=float(x)+float((hash>>8)%29u)/10.f-1.4f+drift;
        float zz=float(z)+float((hash>>14)%29u)/10.f-1.4f+drift*.4f;
        float pulse=.5f+.5f*std::sin(ambientTime*1.35f+float(hash%37u));
        glColor4f(.17f,.58f,.67f,.12f+.18f*pulse);
        glVertex3f(xx,-.39f+seaWave(xx,zz)*.16f,zz);
        float length=1.f+float((hash>>20)%17u)/10.f;
        glVertex3f(xx+length,-.39f+seaWave(xx+length,zz+.4f*length)*.16f,zz+.4f*length);
    }
    glEnd();glLineWidth(1.f);glDepthMask(GL_TRUE);
    glEnable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}
void boundaryCurrent() {
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glDepthMask(GL_FALSE);
    for(int band=0;band<3;++band){
        glLineWidth(band==0?2.6f:1.4f);
        for(int edge=0;edge<4;++edge){
            glBegin(GL_LINE_STRIP);
            for(int n=0;n<=WORLD_SIZE;n+=2){
                float t=float(n),drift=.24f*std::sin(t*.22f+ambientTime*(1.2f+band*.24f));
                float offset=.65f+band*1.12f+drift;
                float pulse=.5f+.5f*std::sin(t*.14f-ambientTime*1.5f+band);
                glColor4f(.12f+.12f*pulse,.44f+.18f*pulse,.53f+.16f*pulse,.25f-band*.055f);
                if(edge==0)glVertex3f(t,-.25f,-offset);
                else if(edge==1)glVertex3f(t,-.25f,WORLD_SIZE+offset);
                else if(edge==2)glVertex3f(-offset,-.25f,t);
                else glVertex3f(WORLD_SIZE+offset,-.25f,t);
            }
            glEnd();
        }
    }
    glLineWidth(1.f);glDepthMask(GL_TRUE);glEnable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}
void decor() {
    int lampId=0;for(const auto& road:VILLAGE_ROADS){float dx=road.bx-road.ax,dz=road.bz-road.az,len=std::hypot(dx,dz);
        for(float t=12;t<len;t+=24)lamp(road.ax+dx*t/len-dz/len*4,road.az+dz*t/len+dx/len*4,t<20,lampId++);}
    for(int i=0;i<240;++i){float x=2.f+float((i*37)%(WORLD_SIZE-4)),z=2.f+float((i*53)%(WORLD_SIZE-4));
        if(world.blocked(world.district,{x,z},.5f)||onVillageRoad(x,z,1))continue;
        for(int j=0;j<4;++j){float h=.5f+(i%4)*.25f;rod(x+j*.15f,0,z,x+j*.15f+std::sin(ambientTime+i)*.15f,h,z+.12f,.045f,{.08f,.27f,.2f});}
        if(i%4==0){ellipsoid(x,.25f,z,.35f,.22f,.4f,{.26f,.43f,.36f});glow(x,.05f,z,1,{.16f,.6f,.53f});}
    }
    // The open sea beyond the perimeter stays clear of buildings.
    for(int i=0;i<8;++i){float x=12+i*8.f;rod(x,0,51.7f,x,4.5f,51.7f,.08f,{.17f,.24f,.24f});
        for(int k=0;k<8;++k)rod(x+k,4.5f-std::sin(k*PI/8)*.7f,51.7f,x+k+1,4.5f-std::sin((k+1)*PI/8)*.7f,51.7f,.015f,{.08f,.14f,.15f});}
    // Service pipes at the rear of the colony, with rusted collars and broken sections.
    for(int i=0;i<16;++i)rod(4+i*8.f,.65f,153.5f,10+i*8.f,.65f,153.5f,.2f,{.36f,.25f,.14f});
    auto& d=world.districts[world.district];
    if(world.decoyTime>0){Vec p=world.decoyPos;float pulse=.6f+.4f*std::sin(ambientTime*12.f);
        box(p.x-.22f,.05f,p.z-.18f,.44f,.2f,.36f,{.19f,.25f,.27f});
        ellipsoid(p.x,.35f,p.z,.12f,.12f,.12f,{.9f*pulse,.48f*pulse,.13f});
        glow(p.x,.045f,p.z,1.3f,{.8f,.43f,.12f},.07f*pulse);
        if(distance(p,world.player)<8.f)label(p.x-.5f,.8f,p.z,"소음 유인",{.95f,.7f,.38f});}
    for(const auto& p:d.props){
        if(p.kind==4){box(p.x,0,p.z,p.w,p.h,p.d,{.32f,.27f,.17f});for(int j=0;j<3;++j)box(p.x, .2f+j*.3f,p.z+p.d+.01f,p.w,.06f,.02f,{.17f,.22f,.21f});}
        if(p.kind==5){box(p.x,.25f,p.z,p.w,.65f,p.d,{.26f,.3f,.28f});box(p.x+.4f,.9f,p.z+.1f,1.5f,.7f,p.d-.2f,{.17f,.27f,.28f});box(p.x+.45f,1.15f,p.z+p.d+.01f,1.3f,.35f,.02f,{.025f,.09f,.12f});for(int j=0;j<4;++j)ellipsoid(p.x+.5f+(j%2)*(p.w-1),.3f,p.z+(j/2)*p.d,.32f,.32f,.15f,{.04f,.08f,.09f});}
        if(p.kind==6){rod(p.x+p.w*.5f,0,p.z+p.d*.5f,p.x+p.w*.5f,p.h,p.z+p.d*.5f,p.w*.5f,{.28f,.38f,.34f});rod(p.x+p.w*.5f,p.h,p.z+p.d*.5f,p.x+p.w*.5f,p.h+.5f,p.z+p.d*.5f,.12f,{.4f,.28f,.16f});}
        if(p.kind==7){for(float a=0;a<std::max(p.w,p.d);a+=.4f){float xx=p.x+(p.w>p.d?a:0),zz=p.z+(p.d>p.w?a:0);rod(xx,0,zz,xx,p.h,zz,.023f,{.27f,.34f,.31f});}rod(p.x,p.h*.7f,p.z,p.x+p.w,p.h*.7f,p.z+p.d,.035f,{.27f,.34f,.31f});}
        if(p.kind==8){ // Rusted vehicle with cabin, windows and four wheels.
            box(p.x,.28f,p.z,p.w,.65f,p.d,{.26f,.36f,.36f});
            box(p.x+p.w*.22f,.92f,p.z+.12f,p.w*.54f,.48f,p.d-.24f,{.15f,.25f,.27f});
            box(p.x+p.w*.28f,1.12f,p.z+p.d-.11f,p.w*.42f,.22f,.03f,{.38f,.56f,.57f});
            for(int side=0;side<2;++side)for(int end=0;end<2;++end)
                ellipsoid(p.x+(end?.76f:p.w-.76f),.28f,p.z+(side?-.03f:p.d+.03f),.32f,.33f,.13f,{.055f,.07f,.075f});
        }
        if(p.kind==9){ // Trunk and layered coral-like canopy.
            rod(p.x+p.w*.5f,0,p.z+p.d*.5f,p.x+p.w*.5f,p.h,p.z+p.d*.5f,.18f,{.27f,.20f,.14f});
            ellipsoid(p.x+p.w*.5f,p.h,p.z+p.d*.5f,1.15f,.8f,1.05f,{.13f,.35f,.26f});
            ellipsoid(p.x+p.w*.5f-.55f,p.h-.25f,p.z+p.d*.5f+.35f,.72f,.65f,.75f,{.19f,.43f,.31f});
        }
        if(p.kind==10){box(p.x,.48f,p.z,p.w,.12f,p.d,{.30f,.24f,.17f});box(p.x,.75f,p.z,p.w,.45f,.12f,{.29f,.24f,.17f});for(int end=0;end<2;++end)box(p.x+(end?p.w-.2f:.05f),0,p.z+.1f,.14f,.52f,.14f,{.18f,.25f,.24f});}
        if(p.kind==11){ellipsoid(p.x+p.w*.5f,.27f,p.z+p.d*.5f,1.2f,.2f,1.2f,{.25f,.48f,.43f});rod(p.x+p.w*.5f,.25f,p.z+p.d*.5f,p.x+p.w*.5f,1.2f,p.z+p.d*.5f,.06f,{.45f,.65f,.61f});}
        if(p.kind==12){ // Tipped service cart with loose tools.
            box(p.x,.18f,p.z,p.w,.22f,p.d,{.29f,.35f,.32f});
            box(p.x+.15f,.4f,p.z+.1f,p.w-.3f,.32f,p.d-.2f,{.35f,.27f,.18f});
            rod(p.x-.2f,.25f,p.z+.1f,p.x+.2f,1.15f,p.z+.1f,.055f,{.38f,.42f,.37f});
            for(int end=0;end<2;++end)ellipsoid(p.x+(end?.2f:p.w-.2f),.15f,p.z+p.d+.08f,.18f,.19f,.1f,{.08f,.1f,.1f});
            rod(p.x+.4f,.75f,p.z+.35f,p.x+1.25f,.75f,p.z+.65f,.035f,{.58f,.55f,.39f});}
        if(p.kind==13){ // A detached pressure pipe with sea growth.
            rod(p.x,.38f,p.z+p.d*.5f,p.x+p.w,.38f,p.z+p.d*.5f,.22f,{.36f,.27f,.17f});
            for(int j=0;j<3;++j){float xx=p.x+.25f+j*.45f;rod(xx,.3f,p.z+p.d*.5f,xx+.12f,.8f+j*.1f,p.z+p.d*.5f,.04f,{.11f,.33f,.23f});
                ellipsoid(xx,.25f,p.z+p.d*.5f+.14f,.19f,.12f,.18f,{.28f,.48f,.38f});}}
    }
    for(const auto& drop:d.drops)if(!drop.taken){glPushMatrix();glTranslatef(drop.p.x,.28f,drop.p.z);gearModel(drop.gear);glPopMatrix();glow(drop.p.x,.05f,drop.p.z,.65f,{.65f,.52f,.2f});if(distance(drop.p,world.player)<3)label(drop.p.x,1.1f,drop.p.z,gearInfo(drop.gear).name,{.9f,.78f,.45f});}
    for(const auto& c:d.caches)if(!c.taken){itemModel(c.item,c.p.x,.05f,c.p.z);if(distance(c.p,world.player)<3)label(c.p.x-.3f,1.35f,c.p.z,itemInfo(c.item).name,{.7f,.86f,.66f});}
    int nearby=world.nearbyFurniture();if(nearby>=0){const auto& f=d.furniture[nearby];label(f.bounds.x,f.bounds.h+.45f,f.bounds.z+f.bounds.d,f.searched?"조사 완료":f.name(),{.7f,.86f,.66f});}
    for(const auto& relay:world.districts){Vec r=relay.relay;box(r.x-.6f,0,r.z-.45f,1.2f,1.9f,.9f,{.19f,.26f,.25f});box(r.x-.45f,1,r.z+.46f,.9f,.6f,.025f,relay.repaired?Color{.2f,.8f,.6f}:Color{.65f,.32f,.13f});rod(r.x,1.9f,r.z,r.x,5,r.z,.055f,{.4f,.47f,.43f});rod(r.x-1,4,r.z,r.x+1,4,r.z,.04f,{.35f,.44f,.43f});label(r.x-.7f,2.3f,r.z,relay.repaired?"중계기 가동 중":"신호 중계기",{.7f,.8f,.68f});}
    if(world.district==0){box(4,0,18,3.3f,1.9f,1.7f,{.23f,.36f,.36f});box(4.3f,.6f,19.73f,1.6f,.9f,.05f,{.13f,.6f,.56f});rod(6.6f,0,19,6.6f,2.5f,19,.22f,{.52f,.56f,.45f});label(4,2.3f,19,"오르페우스 / 대피소",{.6f,.93f,.8f});glow(6,.05f,21,2.6f,{.16f,.63f,.56f});
        if(world.mode==Mode::Boarding){
            box(.7f,.1f,27.5f,5.3f,.25f,3.f,{.35f,.43f,.39f});
            box(-2.2f,.31f,28.55f,3.5f,.12f,.9f,{.42f,.52f,.48f});
            glPushMatrix();glTranslatef(-4.3f,0,29.f);glScalef(.82f,.82f,.82f);
            rescueBoat();
            glPopMatrix();
            rod(1.1f,.3f,29.f,1.1f,3.2f,29.f,.07f,{.61f,.75f,.68f});
            ellipsoid(1.1f,3.3f,29.f,.28f,.28f,.28f,{.54f,1.f,.8f});
            glow(RESCUE_DOCK.x,.37f,RESCUE_DOCK.z,1.5f,{.23f,.92f,.77f});
            label(RESCUE_DOCK.x-1.f,2.3f,RESCUE_DOCK.z,"오르페우스 / 발판에서 E",{.7f,1.f,.85f});
        }}
}
void water() {
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glDepthMask(GL_FALSE);
    // Volumetric-looking shafts and drifting marine snow stay anchored to the world.
    glBlendFunc(GL_SRC_ALPHA,GL_ONE);
    for(int i=0;i<6;++i){float x=4.f+i*7;glBegin(GL_QUADS);glColor4f(.12f,.4f,.5f,.015f);glVertex3f(x,0,4);glVertex3f(x+2,0,5);glColor4f(.2f,.5f,.6f,.065f);glVertex3f(x-4,15,5);glVertex3f(x-6,15,4);glEnd();}
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glPointSize(2);
    glBegin(GL_POINTS);for(int i=0;i<240;++i){float x=std::fmod(i*7.37f+ambientTime*.12f,static_cast<float>(WORLD_SIZE)),z=std::fmod(i*3.79f,static_cast<float>(WORLD_SIZE)),y=std::fmod(i*.37f+ambientTime*.15f,8.f);glColor4f(.43f,.72f,.73f,.25f);glVertex3f(x,y,z);}glEnd();
    glDepthMask(GL_TRUE);glEnable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}
void rect(float x,float y,float w,float h,Color c,float alpha=1) {color(c,alpha);glBegin(GL_QUADS);glVertex2f(x,y);glVertex2f(x+w,y);glVertex2f(x+w,y+h);glVertex2f(x,y+h);glEnd();}
void text(float x,float y,const std::string& s,Color c={.78f,.86f,.84f},bool large=false) {color(c);glRasterPos2f(x,y);drawUnicode(s,large);}
void itemPreview(Item item,int x,int y,int size,int gear=-1) {
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glViewport(x,height-y-size,size,size);glEnable(GL_SCISSOR_TEST);glScissor(x,height-y-size,size,size);
    glDepthMask(GL_TRUE);glClear(GL_DEPTH_BUFFER_BIT);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);glEnable(GL_LIGHT0);glEnable(GL_NORMALIZE);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();glOrtho(-.85,.85,-.65,1.05,-10,10);
    glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();glRotatef(24,1,0,0);glRotatef(-32,0,1,0);
    GLfloat light[]={-3,5,5,0};glLightfv(GL_LIGHT0,GL_POSITION,light);
    glBindTexture(GL_TEXTURE_2D,stone);if(gear>=0)gearModel(gear);else itemModel(item,0,-.1f,0);
    glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glPopAttrib();
}
struct EquipmentRect {float x,y,w,h;bool contains(int mx,int my)const{return mx>=x&&mx<x+w&&my>=y&&my<y+h;}};
void equipmentLayout(float& x,float& y,float& w,float& h,int& rows){w=std::min(1100.f,width-24.f);h=std::min(700.f,height-24.f);x=(width-w)*.5f;y=(height-h)*.5f;rows=std::max(3,int((h-150)/48));}
EquipmentRect equipmentSlotRect(int slot){float x,y,w,h;int rows;equipmentLayout(x,y,w,h,rows);float split=w*.39f,rw=w-split;
    if(slot<=RangedSlot)return {x+split+8+slot*rw*.5f,y+h-182,rw*.5f-16,60};
    int rank=slot==HatSlot?0:slot==TopSlot?1:slot==GlovesSlot?2:3;float step=(h-274)/4;
    return {x+split+rw*.52f,y+76+rank*step,rw*.48f-12,step-6};
}
int slotAt(int mx,int my){for(int i=0;i<SlotCount;++i)if(equipmentSlotRect(i).contains(mx,my))return i;return -1;}
EquipmentRect equipmentListRect(){float x,y,w,h;int rows;equipmentLayout(x,y,w,h,rows);return {x+12,y+72,w*.39f-20,rows*48.f};}
void characterPreview(int x,int y,int w,int h){
    glPushAttrib(GL_ALL_ATTRIB_BITS);glViewport(x,height-y-h,w,h);glEnable(GL_SCISSOR_TEST);glScissor(x,height-y-h,w,h);
    glDepthMask(GL_TRUE);glClear(GL_DEPTH_BUFFER_BIT);glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);glEnable(GL_LIGHT0);glEnable(GL_NORMALIZE);
    glMatrixMode(GL_PROJECTION);glPushMatrix();glLoadIdentity();float half=1.15f*w/h;glOrtho(-half,half,-.15,2.15,-10,10);
    glMatrixMode(GL_MODELVIEW);glPushMatrix();glLoadIdentity();glRotatef(-12,0,1,0);GLfloat light[]={-3,5,5,0};glLightfv(GL_LIGHT0,GL_POSITION,light);glBindTexture(GL_TEXTURE_2D,stone);diver(true);
    glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();glMatrixMode(GL_MODELVIEW);glPopAttrib();
}
void equipmentInventory(){
    float x,y,w,h;int rows;equipmentLayout(x,y,w,h,rows);float split=w*.39f,rw=w-split;
    gearScroll=std::max(0,std::min(GearCount-rows,gearScroll));
    rect(x,y,w,h,{.025f,.075f,.09f},.99f);text(x+20,y+30,"장비 가방 / G 물자 / Tab 닫기",{.75f,.9f,.83f});
    text(x+20,y+56,"장비를 부위 상자로 드래그 / 가방으로 드래그 또는 우클릭: 해제",{.62f,.76f,.7f});
    for(int row=0;row<rows&&gearScroll+row<GearCount;++row){int g=gearScroll+row;float yy=y+72+row*48;
        bool hover=mouseKnown&&mouseX>=x+12&&mouseX<x+split-8&&mouseY>=yy&&mouseY<yy+46;
        if(hover&&draggedGear<0)gearSelected=g;
        rect(x+12,yy,split-20,46,hover?Color{.09f,.24f,.25f}:Color{.035f,.11f,.13f});
        itemPreview(Air,int(x+18),int(yy+2),42,g);
        text(x+66,yy+20,gearInfo(g).name,world.gearBag[g]?Color{.85f,.88f,.8f}:Color{.4f,.49f,.48f});
        text(x+66,yy+39,std::string(slotName(gearInfo(g).slot))+" / "+std::to_string(world.gearBag[g])+"개"+(world.equipped[gearInfo(g).slot]==g?" / 장착":""),{.63f,.72f,.62f});
    }
    text(x+20,y+h-79,"휠: 목록 이동  "+std::to_string(gearScroll+1)+" ~ "+std::to_string(std::min(int(GearCount),gearScroll+rows))+" / "+std::to_string(GearCount),{.64f,.77f,.68f});
    characterPreview(int(x+split+10),int(y+76),int(rw*.49f-16),int(h-274));
    for(int slot=0;slot<SlotCount;++slot){auto r=equipmentSlotRect(slot);int g=world.equipped[slot];bool match=draggedGear>=0&&gearInfo(draggedGear).slot==slot;bool over=r.contains(mouseX,mouseY);
        rect(r.x,r.y,r.w,r.h,match?Color{.13f,.43f,.35f}:draggedGear>=0&&over?Color{.42f,.12f,.12f}:Color{.065f,.18f,.2f});
        text(r.x+7,r.y+17,slotName(slot),{.69f,.85f,.76f});
        if(g>=0){int size=int(std::min(34.f,r.h-18));itemPreview(Air,int(r.x+4),int(r.y+19),size,g);text(r.x+size+10,r.y+r.h-8,gearInfo(g).name);}
        else text(r.x+7,r.y+r.h-8,match?"여기에 놓아 착용":"비어 있음",{.55f,.7f,.67f});
    }
    text(x+split+14,y+h-104,"근접 "+std::to_string(world.damage(false))+" / 원거리 "+std::to_string(world.equipped[RangedSlot]<0?0:world.damage(true)));
    text(x+split+14,y+h-80,"피해 감소 "+std::to_string(world.defense())+"% / 공격 +"+std::to_string(world.attackBonus()),{.7f,.85f,.64f});
    const auto& info=gearInfo(gearSelected);float yy=y+h-66;
    rect(x+12,yy,w-24,56,{.015f,.055f,.07f});text(x+22,yy+22,std::string(info.name)+" / "+info.description);
    text(x+22,yy+45,"공격력 "+std::to_string(info.damage)+" / 피해 감소 +"+std::to_string(info.defense)+"% / 공격력 +"+std::to_string(info.bonus),{.88f,.78f,.48f});
    if(draggedGear>=0){float gx=std::min(float(width-210),mouseX+14.f),gy=std::min(float(height-64),mouseY+14.f);rect(gx,gy,202,56,{.03f,.15f,.17f},.96f);itemPreview(Air,int(gx+3),int(gy+4),48,draggedGear);text(gx+55,gy+33,gearInfo(draggedGear).name,{.88f,.86f,.6f});}
}
void equipmentPointer(int button,int state,int mx,int my){
    int slot=slotAt(mx,my);
    if(button==GLFW_MOUSE_BUTTON_RIGHT&&state==GLFW_PRESS){draggedGear=draggedSlot=-1;if(slot>=0)world.unequip(slot);return;}
    if(button!=GLFW_MOUSE_BUTTON_LEFT)return;
    if(state==GLFW_PRESS){draggedGear=draggedSlot=-1;auto list=equipmentListRect();
        if(list.contains(mx,my)){int gear=gearScroll+int((my-list.y)/48);if(gear<GearCount){gearSelected=gear;if(world.gearBag[gear]>0)draggedGear=gear;}return;}
        if(slot>=0&&world.equipped[slot]>=0){draggedSlot=slot;draggedGear=gearSelected=world.equipped[slot];}return;
    }
    if(state==GLFW_RELEASE){if(draggedGear>=0){if(slot>=0&&gearInfo(draggedGear).slot==slot)world.equip(draggedGear);
        else if(draggedSlot>=0&&equipmentListRect().contains(mx,my))world.unequip(draggedSlot);}
        draggedGear=draggedSlot=-1;
    }
}
void inventory() {
    if(equipmentPanel){equipmentInventory();return;}
    float x=width*.5f-310,y=height*.5f-230;
    rect(x,y,620,460,{.025f,.075f,.09f},.98f);text(x+25,y+38,"탐사 가방",{.75f,.9f,.83f},true);
    text(x+25,y+62,"항목에 마우스를 올리면 기능과 사용법을 확인할 수 있습니다.",{.48f,.7f,.67f});
    int hovered=-1;
    for(int i=0;i<ItemCount;++i){float row=y+80+i*49;
        bool over=mouseKnown&&mouseX>=x+18&&mouseX<x+602&&mouseY>=row&&mouseY<row+46;
        if(over)hovered=i;
        rect(x+18,row,584,46,over?Color{.08f,.21f,.23f}:Color{.035f,.1f,.12f});
        itemPreview(static_cast<Item>(i),static_cast<int>(x+27),static_cast<int>(row+2),42);
        text(x+87,row+29,itemInfo(static_cast<Item>(i)).name,{.8f,.87f,.8f},true);
        text(x+330,row+29,i<4?std::to_string(i+1)+" 키로 사용":"재료 / 탄약",{.49f,.68f,.65f});
        text(x+525,row+29,std::to_string(world.bag[i])+"개",world.bag[i]>0?Color{.82f,.77f,.47f}:Color{.4f,.49f,.48f});
    }
    text(x+25,y+407,"G 장비 가방 / 1~4 사용 / Tab 닫기 / 일시 정지 중");
    text(x+25,y+435,"실내 물자는 선반·서랍장·옷장·냉장고를 E로 조사하세요.",{.49f,.68f,.65f});
    if(hovered>=0){const auto& info=itemInfo(static_cast<Item>(hovered));
        float tx=std::max(8.f,std::min(width-448.f,mouseX+18.f));float ty=std::max(8.f,std::min(height-142.f,mouseY+20.f));
        rect(tx,ty,440,132,{.015f,.045f,.06f},.99f);rect(tx,ty,3,132,{.35f,.77f,.66f});
        text(tx+18,ty+29,info.name,{.76f,.92f,.8f},true);
        text(tx+18,ty+58,info.description);text(tx+18,ty+85,info.usage,{.63f,.8f,.73f});
        text(tx+18,ty+113,world.bag[hovered]>0?"보유: "+std::to_string(world.bag[hovered])+"개":"보유한 물자가 없습니다.",{.82f,.73f,.44f});
    }
}
void meter(float x,float y,const char* name,float value,Color c) {
    text(x,y,name);text(x+142,y,std::to_string(static_cast<int>(value)),c);rect(x,y+8,165,4,{.12f,.22f,.24f});rect(x,y+8,165*value/100,4,c);
}
int titleMenuChoice(float x,float y) {
    if(x<72||x>322)return 0;
    for(int option=1;option<=4;++option){float top=height-235.f+(option-1)*52.f;
        if(y>=top&&y<top+44)return option;}
    return 0;
}
float audioPanelX(){return width*.5f-260.f;}
float audioPanelY(){return height*.5f-165.f;}
float audioBarY(int row){return audioPanelY()+(row==0?112.f:190.f);}
void audioSettingsPanel(){
    float x=audioPanelX(),y=audioPanelY();
    rect(0,0,float(width),float(height),{.005f,.018f,.028f},.78f);
    rect(x,y,520,330,{.015f,.06f,.075f},.99f);rect(x,y,520,4,{.36f,.83f,.74f});
    text(x+38,y+43,"소리 설정",{.83f,.98f,.9f},true);
    const char* labels[2]={"배경음악","효과음"};
    for(int row=0;row<2;++row){int level=row==0?musicLevel:effectsLevel;float bar=audioBarY(row);
        text(x+50,bar-19,labels[row],{.76f,.9f,.84f},true);
        text(x+411,bar-19,std::to_string(level)+"%",{.88f,.83f,.53f},true);
        rect(x+50,bar,415,9,{.1f,.24f,.26f});
        rect(x+50,bar,415*level/100.f,9,{.36f,.82f,.73f});
        rect(x+50+415*level/100.f-6,bar-6,12,21,{.86f,.94f,.8f});
    }
    text(x+50,y+238,"마우스로 조절하거나 방향키로 5%씩 변경",{.51f,.71f,.69f});
    rect(x+335,y+266,140,43,{.09f,.26f,.27f});
    text(x+373,y+294,"돌아가기",{.85f,.95f,.87f},true);
}
void setAudioLevel(int row,float pointerX){
    int level=std::max(0,std::min(100,int(std::lround((pointerX-audioPanelX()-50.f)*100.f/415.f))));
    if(row==0)musicLevel=level;else effectsLevel=level;
    audioSelected=row;applyAudioVolumes();
}
void audioSettingsPointer(int button,int state,int x,int y){
    if(button!=GLFW_MOUSE_BUTTON_LEFT)return;
    if(state==GLFW_RELEASE){if(audioSliderDrag>=0)saveAudioSettings();audioSliderDrag=-1;return;}
    float left=audioPanelX(),top=audioPanelY();
    if(x>=left+335&&x<left+475&&y>=top+266&&y<top+309){showAudioSettings=false;return;}
    for(int row=0;row<2;++row)if(x>=left+35&&x<left+480&&y>=audioBarY(row)-15&&y<audioBarY(row)+28){
        audioSliderDrag=row;setAudioLevel(row,float(x));return;
    }
}
void mapPanel(bool large) {
    float panel=large?440.f:150.f,s=panel/WORLD_SIZE,mx=large?width*.5f-panel*.5f:width-panel-29.f,my=large?height*.5f-panel*.5f:120.f;
    rect(mx-12,my-30,WORLD_SIZE*s+24,WORLD_SIZE*s+55,{.025f,.075f,.09f},.95f);text(mx,my-12,large?"마을 전체 지도 / M 닫기":"마을 지도 / M",{.51f,.76f,.72f});
    rect(mx+53*s,my+54*s,44*s,44*s,{.12f,.37f,.25f});
    rect(mx+74*s,my+54*s,4*s,44*s,{.43f,.48f,.39f});
    rect(mx+53*s,my+76*s,44*s,4*s,{.43f,.48f,.39f});
    glLineWidth(large?7.f:3.f);glBegin(GL_LINES);glColor3f(.35f,.42f,.39f);
    for(const auto& road:VILLAGE_ROADS){glVertex2f(mx+road.ax*s,my+road.az*s);glVertex2f(mx+road.bx*s,my+road.bz*s);}
    glEnd();glLineWidth(1.f);
    for(const auto& b:world.districts[world.district].buildings)rect(mx+b.x*s,my+b.z*s,b.w*s,b.d*s,{.23f,.36f,.36f});
    const auto& d=world.districts[world.district];for(const auto& c:d.caches)if(!c.taken)rect(mx+c.p.x*s-1,my+c.p.z*s-1,3,3,{.7f,.65f,.38f});
    for(const auto& relay:world.districts)rect(mx+relay.relay.x*s-3,my+relay.relay.z*s-3,6,6,relay.repaired?Color{.3f,.9f,.65f}:Color{.9f,.45f,.18f});
    if(world.mode==Mode::Boarding){float dockX=mx+RESCUE_DOCK.x*s;rect(dockX-5,my+RESCUE_DOCK.z*s-5,10,10,{.35f,1.f,.8f});if(large)text(dockX+12,my+RESCUE_DOCK.z*s,"구조선 선착장",{.55f,1.f,.82f});}
    for(const auto& p:d.props)if(p.kind==8||p.kind==9)rect(mx+p.x*s,my+p.z*s,std::max(2.f,p.w*s),std::max(2.f,p.d*s),p.kind==9?Color{.32f,.72f,.42f}:Color{.64f,.61f,.45f});
    rect(mx+world.player.x*s-3,my+world.player.z*s-3,6,6,{.6f,1,.92f});
    if(large){text(mx-5,my+WORLD_SIZE*s+50,"청록: 현재 위치 / 노랑: 물자 / 주황: 중계기");text(mx-5,my+WORLD_SIZE*s+75,"도로를 따라 주거지 · 공원 · 시설 구역을 탐험하세요");}
}
void hud() {
    glDisable(GL_FOG);glDisable(GL_LIGHTING);glDisable(GL_DEPTH_TEST);glDisable(GL_TEXTURE_2D);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,width,height,0,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
    if(world.mode==Mode::Title&&titleTexture){
        float imageAspect=float(titleWidth)/titleHeight,screenAspect=float(width)/height;
        float u0=0,u1=1,v0=0,v1=1;
        if(imageAspect>screenAspect){float span=screenAspect/imageAspect;u0=0;u1=span;}
        else{float span=imageAspect/screenAspect;v0=(1-span)*.5f;v1=1-v0;}
        glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,titleTexture);color({1,1,1});glBegin(GL_QUADS);
        glTexCoord2f(u0,v1);glVertex2f(0,0);glTexCoord2f(u1,v1);glVertex2f(float(width),0);
        glTexCoord2f(u1,v0);glVertex2f(float(width),float(height));glTexCoord2f(u0,v0);glVertex2f(0,float(height));glEnd();glDisable(GL_TEXTURE_2D);
        text(82,height*(height<650?.44f:.53f),"수면 아래 1,100미터. 잊힌 마을에서 살아남으세요.",{.72f,.85f,.83f});
        text(82,height*(height<650?.5f:.58f),"중계기를 복구하고 구조 신호를 보내세요.",{.65f,.8f,.78f});
        int hovered=mouseKnown?titleMenuChoice(float(mouseX),float(mouseY)):0;
        for(int option=1;option<=4;++option){float y=height-235.f+(option-1)*52.f;bool active=hovered==option;
            rect(72,y,250,44,active?Color{.11f,.32f,.31f}:Color{.015f,.09f,.12f},.88f);
            rect(72,y,4,44,active?Color{.91f,.79f,.42f}:Color{.35f,.78f,.7f});
            const char* label=option==1?"START":option==2?"CONTINUE":option==3?"SOUND":"EXIT";
            text(93,y+29,std::string(active?"> ":"")+label,option==2&&!hasGameSave()?Color{.42f,.54f,.53f}:active?Color{1.f,.94f,.72f}:Color{.84f,.95f,.9f},true);
        }
        if(hasGameSave()){
            text(340,height-235.f+29,"새 탐사는 기존 저장을 덮어씁니다.",{.67f,.76f,.66f});
            text(340,height-235.f+81,"저장된 탐사에서 이어하기",{.56f,.83f,.75f});
        }
        if(!saveNotice.empty())text(82,height-12.f,saveNotice,{.86f,.73f,.53f});
        if(showAudioSettings)audioSettingsPanel();
        return;
    }
    if(world.mode==Mode::Extraction){
        float t=world.extractionTime;
        rect(0,0,static_cast<float>(width),86,{.01f,.04f,.055f},.88f);
        text(40,38,"오르페우스 / 구조 완료",{.76f,.94f,.88f},true);
        text(40,65,t<3?"격납문이 열리고 구조선에 탑승합니다.":t<7?"침수된 네레이드가 멀어집니다.":"마지막 불빛이 심해 속으로 사라집니다.",{.58f,.8f,.78f});
        rect(0,height-80.f,static_cast<float>(width),80,{.01f,.035f,.05f},.88f);
        text(40,height-35.f,"세 중계기의 신호를 따라 구조선이 도착했습니다.",{.7f,.87f,.8f});
        float fade=std::max(0.f,(t-9.f)/2.f);if(fade>0)rect(0,0,static_cast<float>(width),static_cast<float>(height),{.005f,.02f,.03f},std::min(1.f,fade));
        return;
    }
    rect(0,0,static_cast<float>(width),88,{.018f,.048f,.061f},.95f);rect(24,22,3,41,{.3f,.8f,.73f});
    text(42,37,"네 레 이 드",{.72f,.91f,.86f},true);text(42,60,"버려진 심해 마을",{.4f,.63f,.63f});
    text(265,35,world.districts[world.district].name,{.8f,.86f,.76f},true);text(265,59,world.districts[world.district].subtitle,{.41f,.61f,.63f});
    text(width-240.f,35,world.mode==Mode::Raid?"구조선 도착까지":world.mode==Mode::Boarding?"구조선 도착": "중계기  "+std::to_string(world.repairedCount())+" / 3",{.76f,.75f,.5f});text(width-240.f,59,world.mode==Mode::Raid?std::to_string(std::max(0,30-static_cast<int>(world.raidTime)))+"초 / 마을의 괴물들이 추적 중":world.mode==Mode::Boarding?"서쪽 선착장 발판에서 E":"수리 완료 후 대피소로 복귀");
    rect(20,109,200,232,{.02f,.06f,.075f},.92f);
    meter(36,134,"잠수복 내구도",world.health,{.8f,.48f,.35f});meter(36,174,"산소",world.oxygen,{.35f,.77f,.79f});meter(36,214,"포만도",world.hunger,{.69f,.69f,.43f});meter(36,254,"기력",world.stamina,{.51f,.74f,.58f});meter(36,294,"배터리",world.battery,{.63f,.73f,.78f});
    text(36,326,world.crouch?"웅크리기 / 조용함":(world.sprint?"달리기 / 소음 큼":"걷기"),{.64f,.75f,.66f});
    if(world.cooldown>0){text(36,365,world.attackKind==AttackKind::Melee?"근접 공격 / 회복 중":"작살 발사 / 재장전 중",{.7f,.95f,.8f});rect(36,376,165,4,{.12f,.22f,.24f});rect(36,376,165*(1-world.cooldown/(world.attackKind==AttackKind::Melee?.6f:.8f)),4,{.4f,.85f,.72f});}
    else text(36,365,"공격 준비 완료",{.5f,.73f,.68f});
    mapPanel(false);
    rect(20,height-96.f,width-40.f,76,{.018f,.052f,.065f},.94f);
    text(36,height-70.f,"WASD 이동   Shift 달리기   C 웅크리기   F 소음 유인 [배터리 25]   E 상호작용   Space 근접 공격   마우스 왼쪽 작살   F5 저장",{.68f,.79f,.76f});
    text(36,height-43.f,"1 산소 ["+std::to_string(world.bag[Air])+"]    2 식량 ["+std::to_string(world.bag[Food])+"]    3 치료제 ["+std::to_string(world.bag[Medicine])+"]    4 배터리 ["+std::to_string(world.bag[Battery])+"]    7 레이드    8/9 속도    0 무적    Tab 가방    M 지도    H 도움말    Esc 일시 정지");
    std::string prompt=world.prompt();
    if(!prompt.empty()){rect(width*.5f-230,height-152.f,460,34,{.035f,.13f,.14f},.95f);text(width*.5f-212,height-130.f,prompt,{.68f,.96f,.81f},true);}
    if(world.messageTime>0){rect(240,100,width-480.f,33,{.03f,.10f,.12f},.92f);text(255,121,world.message,{.74f,.82f,.7f});}
    if(world.invincible)text(36,406,"무적 모드 켜짐 [0]",{.5f,1.f,.85f});
    else if(world.health<25||world.oxygen<20)text(36,406,"위험! 물자를 사용하거나 복귀하세요",{1,.45f,.3f});
    text(36,430,"이동 속도 "+std::to_string(static_cast<int>(world.speedMultiplier()*100))+"%  [8 감소 / 9 증가]",{.55f,.8f,.76f});
    if(world.hurt>0)rect(0,0,static_cast<float>(width),static_cast<float>(height),{.6f,.1f,.05f},world.hurt*.4f);
    if(world.mode==Mode::Map)mapPanel(true);
    if(world.mode==Mode::Inventory)inventory();
    if(showHelp){rect(0,0,static_cast<float>(width),static_cast<float>(height),{.005f,.025f,.04f},.76f);
        bool roomy=width>=850;float w=std::min(780.f,width-30.f),h=std::min(530.f,height-30.f);
        float x=(width-w)*.5f,y=(height-h)*.5f,row=roomy?31.f:25.f,cursor=y+(roomy?86.f:69.f);
        rect(x,y,w,h,{.018f,.065f,.08f},.99f);rect(x,y,w,4,{.34f,.85f,.74f});
        text(x+27,y+(roomy?42.f:34.f),"심해 마을 생존 안내",{.82f,1.f,.92f},true);
        rect(x+24,y+(roomy?57.f:46.f),w-48,1,{.2f,.4f,.4f});
        auto section=[&](const char* heading,const char* first,const char* second,const char* third){
            rect(x+27,cursor-16,3,19,{.35f,.85f,.73f});text(x+40,cursor,heading,{.53f,.96f,.79f},true);cursor+=row;
            for(const char* line:{first,second,third}){text(x+40,cursor,line,{.85f,.91f,.89f},roomy);cursor+=row;}
            cursor+=roomy?10.f:5.f;
        };
        section("탐색과 이동","WASD 이동  ·  Shift 달리기  ·  C 웅크리기  ·  F 소음 유인",
            "E 상호작용: 가구 조사, 물자 줍기, 중계기 수리","대피소에서 산소와 배터리를 보충할 수 있습니다.");
        section("전투와 물자","마우스 조준  ·  왼쪽 클릭 작살  ·  Space 근접 공격",
            "Tab 가방과 장비  ·  1~4 물자 사용","0 무적  ·  7 레이드 시작  ·  8/9 이동 속도");
        section("탈출 목표","고철 3개씩 사용해 중계기 3곳을 복구하세요.",
            "대피소에서 E로 구조 요청 후 30초를 버티세요.","서쪽 선착장 발판에서 E를 눌러 출항하세요.");
        text(x+27,y+h-21,"H 또는 Esc: 도움말 닫기",{.55f,.77f,.74f});}
    if(!showHelp&&(world.mode==Mode::Title||world.mode==Mode::Paused||world.mode==Mode::Dead||world.mode==Mode::Won)) {
        rect(0,0,static_cast<float>(width),static_cast<float>(height),{.005f,.025f,.04f},.58f);float x=width*.5f-310,y=height*.5f-150;
        rect(x,y,620,300,{.02f,.065f,.08f},.97f);rect(x,y,620,3,{.29f,.75f,.69f});
        const char* title=world.mode==Mode::Title?"네레이드 / 버려진 심해 마을":world.mode==Mode::Paused?"탐사 일시 정지":world.mode==Mode::Dead?"신호 두절":"심연을 넘어 전해진 신호";
        text(x+35,y+55,title,{.78f,.91f,.83f},true);
        text(x+35,y+101,world.mode==Mode::Won?"세 중계기가 응답합니다. 오르페우스가 구조 신호를 수신했습니다.":world.mode==Mode::Dead?"잠수복이 기능을 잃었습니다. 심해 마을에 또 하나의 흔적이 남습니다.":"수면 아래 1,100미터. 버려진 정착촌에서 살아남으세요.");
        text(x+35,y+133,world.mode==Mode::Won?"괴물들의 추격을 피해 선착장에서 구조선에 탑승했습니다.":"집을 수색하고 괴물을 피하며 잠수복을 지키세요.");
        text(x+35,y+165,world.mode==Mode::Won?"네레이드는 다시 어둠 속으로 가라앉습니다.":"신호 중계기 3곳을 수리하고 대피소로 돌아오세요.");
        text(x+35,y+(world.mode==Mode::Paused?205.f:225.f),world.mode==Mode::Paused?"Esc 계속하기    H 도움말    T 시작 화면    F5 저장":world.mode==Mode::Title?"아무 키나 눌러 탐사 시작":"Enter 새 탐사    T 시작 화면",{.56f,.86f,.73f});
        if(world.mode==Mode::Paused){
            rect(x+35,y+218,174,39,{.09f,.26f,.27f});text(x+51,y+244,"소리 설정 [S]",{.85f,.95f,.87f},true);
            rect(x+222,y+218,160,39,{.09f,.26f,.27f});text(x+253,y+244,"게임 저장",{.85f,.95f,.87f},true);
        }
        text(x+35,y+284,world.mode==Mode::Paused&&!saveNotice.empty()?saveNotice:"쿼터뷰 생존 탐사 / 하나로 이어진 마을",{.37f,.6f,.61f});
    }
    if(showAudioSettings)audioSettingsPanel();
}
void screenshot() {
    const int stride=(width*3+3)&~3;std::vector<unsigned char> pixels(stride*height);glPixelStorei(GL_PACK_ALIGNMENT,4);glReadPixels(0,0,width,height,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
    unsigned char header[54]={'B','M'};int size=54+stride*height,offset=54,dib=40;short planes=1,bits=24;
    memcpy(header+2,&size,4);memcpy(header+10,&offset,4);memcpy(header+14,&dib,4);memcpy(header+18,&width,4);memcpy(header+22,&height,4);memcpy(header+26,&planes,2);memcpy(header+28,&bits,2);
    std::ofstream f("survival_preview.bmp",std::ios::binary);f.write(reinterpret_cast<char*>(header),54);f.write(reinterpret_cast<char*>(pixels.data()),pixels.size());
}
void rescueScene() {
    float t=world.extractionTime;
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_FOG);
    // The ship crosses the flooded edge while the abandoned village recedes behind it.
    glDisable(GL_LIGHTING);color({.025f,.11f,.15f});glBegin(GL_QUADS);
    glVertex3f(-90,-.3f,-90);glVertex3f(90,-.3f,-90);glVertex3f(90,-.3f,90);glVertex3f(-90,-.3f,90);glEnd();glEnable(GL_LIGHTING);
    for(int i=0;i<5;++i){float x=-19+i*8.f-t*.25f;box(x,0,-17,5,3.5f+i%2*1.7f,4,{.075f,.15f,.17f});box(x-.5f,0,-13,6,.65f,1,{.12f,.21f,.22f});}
    float travel=std::max(0.f,t-2.f)*2.4f;
    glPushMatrix();glTranslatef(-8.f+travel,std::sin(t*2.f)*.09f,1.f);
    rescueBoat();
    // The diver is visible on deck after boarding.
    box(1.1f,.7f,-.08f,.5f,.7f,.52f,{.74f,.59f,.25f});
    ellipsoid(1.35f,1.6f,.18f,.35f,.38f,.35f,{.82f,.73f,.38f});
    glPopMatrix();
    glDisable(GL_LIGHTING);glDepthMask(GL_FALSE);glBegin(GL_LINES);
    for(int i=0;i<65;++i){float x=-38.f+float((i*31)%78),z=-20.f+float((i*17)%43);float shift=std::sin(ambientTime*1.6f+i)*.5f;
        glColor4f(.22f,.67f,.72f,.25f);glVertex3f(x+shift,-.25f,z);glVertex3f(x+1.7f+shift,-.25f,z+.3f);}
    glEnd();glDepthMask(GL_TRUE);glEnable(GL_LIGHTING);glEnable(GL_TEXTURE_2D);
}
void render() {
    benchmarkBegin();
    if(captureDrag){draggedGear=gearSelected=WorkJacket;auto r=equipmentSlotRect(TopSlot);mouseKnown=true;mouseX=int(r.x+r.w/2);mouseY=int(r.y+r.h/2);}
    glClearColor(.025f,.075f,.10f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glUseProgram(0);
    glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);glEnable(GL_LIGHT0);glEnable(GL_COLOR_MATERIAL);glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);glEnable(GL_NORMALIZE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();float aspect=static_cast<float>(width)/height;glOrtho(-zoom*aspect,zoom*aspect,-zoom,zoom,-100,100);
    glMatrixMode(GL_MODELVIEW);glLoadIdentity();glRotatef(35.264f,1,0,0);glRotatef(-45,0,1,0);glTranslatef(-cameraX,-.7f,-cameraZ);
    GLfloat pos[]={-10,30,15,0},diffuse[]={.37f,.49f,.53f,1},ambient[]={.26f,.33f,.36f,1};
    glLightfv(GL_LIGHT0,GL_POSITION,pos);glLightfv(GL_LIGHT0,GL_DIFFUSE,diffuse);glLightModelfv(GL_LIGHT_MODEL_AMBIENT,ambient);
    glEnable(GL_FOG);GLfloat fog[]={.025f,.075f,.10f,1};glFogfv(GL_FOG_COLOR,fog);glFogi(GL_FOG_MODE,GL_EXP2);glFogf(GL_FOG_DENSITY,.012f);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,stone);
    if(world.mode==Mode::Extraction){
        glMatrixMode(GL_PROJECTION);glLoadIdentity();float aspect=static_cast<float>(width)/height;glOrtho(-17.f*aspect,17.f*aspect,-17,17,-100,100);
        glMatrixMode(GL_MODELVIEW);glLoadIdentity();glRotatef(35.264f,1,0,0);glRotatef(-45,0,1,0);glTranslatef(0,-.7f,0);
        rescueScene();
    } else {
        outerSea();ground();boundaryCurrent();for(const auto& b:world.districts[world.district].buildings)drawBuilding(b);decor();
        for(size_t i=0;i<world.districts[world.district].creatures.size();++i)monster(world.districts[world.district].creatures[i],static_cast<int>(i));
        diver();attackEffects();water();
    }
    hud();
    if(capture&&++frames>=(benchmark?360:3)){screenshot();glfwSetWindowShouldClose(gameWindow,GLFW_TRUE);}
    glfwSwapBuffers(gameWindow);
    benchmarkEnd();
}
void postMonitor(std::string body) {
    HINTERNET session=WinHttpOpen(L"NereidSurvival/1.0",WINHTTP_ACCESS_TYPE_NO_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);if(!session)return;
    WinHttpSetTimeouts(session,100,100,100,100);HINTERNET connection=WinHttpConnect(session,L"127.0.0.1",8765,0);
    if(connection){HINTERNET req=WinHttpOpenRequest(connection,L"POST",L"/api/messages",nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,0);if(req){const wchar_t* headers=L"Content-Type: application/json\r\n";if(WinHttpSendRequest(req,headers,static_cast<DWORD>(wcslen(headers)),const_cast<char*>(body.data()),static_cast<DWORD>(body.size()),static_cast<DWORD>(body.size()),0))WinHttpReceiveResponse(req,nullptr);WinHttpCloseHandle(req);}WinHttpCloseHandle(connection);}WinHttpCloseHandle(session);
}
void finishEnding(){if(world.mode==Mode::Won){clearGameSave();world.mode=Mode::Title;stopSound(BoatSound);}}
void idle() {
    double now=glfwGetTime();float dt=static_cast<float>(std::min(.05,now-lastTick));lastTick=now;if(benchmark)dt=0;ambientTime+=dt;
    updateMusic(dt);
    if(!capture&&!showHelp){Vec v{static_cast<float>((held['d']||arrows[3])-(held['a']||arrows[2])),static_cast<float>((held['s']||arrows[1])-(held['w']||arrows[0]))};
        bool focused=glfwGetWindowAttrib(gameWindow,GLFW_FOCUSED)!=0;
        if(focused){world.viewCenter={cameraX,cameraZ};world.viewZoom=zoom;world.viewAspect=float(width)/height;world.update(dt,v,platform::ShiftDown(gameWindow));}else {std::fill(held,held+256,false);std::fill(arrows,arrows+4,false);if(world.mode==Mode::Playing||world.mode==Mode::Raid||world.mode==Mode::Boarding){world.pausedFrom=world.mode;world.mode=Mode::Paused;}}
    }
    finishEnding();
    if(world.mode==Mode::Playing||world.mode==Mode::Raid||world.mode==Mode::Boarding){
        autoSaveTimer+=dt;if(autoSaveTimer>=30.f)saveCurrentGame();
    }
    float targetX=world.player.x,targetZ=world.player.z;
    if(capture){targetX=cameraX;targetZ=cameraZ;}
    cameraX+=(targetX-cameraX)*std::min(1.f,dt*6);cameraZ+=(targetZ-cameraZ)*std::min(1.f,dt*6);
    // Resolve the cached cursor after both player and camera movement, even when the mouse is still.
    if(!capture)refreshAim();
    monitorTimer+=dt;if(!capture&&monitorTimer>=1){monitorTimer=0;if(!monitorJob.valid()||monitorJob.wait_for(std::chrono::seconds(0))==std::future_status::ready)monitorJob=std::async(std::launch::async,postMonitor,world.snapshot());}

}
void startFromTitle() {
    world.reset();world.mode=Mode::Playing;cameraX=world.player.x;cameraZ=world.player.z;
    std::fill(held,held+256,false);std::fill(arrows,arrows+4,false);
    showHelp=showAudioSettings=false;audioSliderDrag=-1;draggedGear=draggedSlot=-1;
    saveNotice.clear();autoSaveTimer=0;saveCurrentGame();
}
void continueFromTitle(){
    if(loadCurrentGame()){showHelp=false;mouseKnown=false;draggedGear=draggedSlot=-1;saveNotice.clear();}
    else saveNotice="저장된 탐사를 불러올 수 없습니다.";
}
void saveWithNotice(){saveNotice=saveCurrentGame()?"탐사 저장 완료":"탐사를 저장할 수 없습니다.";}
void key(unsigned char k,int,int) {
    if(k=='\t'||k=='g'||k=='G'||k==27||k=='m'||k=='M')draggedGear=draggedSlot=-1;
    if(k>='A'&&k<='Z')k+=32;held[k]=true;
    if(showAudioSettings){if(k==27||k=='s'){showAudioSettings=false;audioSliderDrag=-1;}return;}
    if(world.mode==Mode::Title){if(k=='s')showAudioSettings=true;else if(k=='c')continueFromTitle();else startFromTitle();return;}
    if(world.mode==Mode::Won){finishEnding();return;}
    if(world.mode==Mode::Dead){if(k==13){world.reset();world.mode=Mode::Playing;}if(k=='t')world.mode=Mode::Title;return;}
    if(world.mode==Mode::Extraction)return;
    if(k=='h'){if(world.mode==Mode::Playing||world.mode==Mode::Paused)showHelp=!showHelp;return;}
    if(showHelp){if(k==27)showHelp=false;return;}
    if(k=='0'){world.toggleInvincible();return;}
    if(k=='7'&&world.mode==Mode::Playing){world.startShelterRaid(true);cameraX=world.player.x;cameraZ=world.player.z;return;}
    if((k=='8'||k=='9')&&(world.mode==Mode::Playing||world.mode==Mode::Raid||world.mode==Mode::Boarding)){world.adjustSpeed(k=='9'?1:-1);return;}
    if(k==27){if(world.mode==Mode::Paused)world.mode=world.pausedFrom;else if(world.mode==Mode::Playing||world.mode==Mode::Raid||world.mode==Mode::Boarding){world.pausedFrom=world.mode;world.mode=Mode::Paused;saveCurrentGame();}std::fill(held,held+256,false);return;}
    if(world.mode==Mode::Paused){if(k=='s')showAudioSettings=true;else if(k=='t'){saveCurrentGame();world.mode=Mode::Title;}return;}
    if(k=='\t'){if(world.mode==Mode::Raid||world.mode==Mode::Boarding)return;world.mode=world.mode==Mode::Inventory?Mode::Playing:Mode::Inventory;return;}
    if(k=='g'&&world.mode==Mode::Inventory){equipmentPanel=!equipmentPanel;return;}
    if(k=='m'){if(world.mode==Mode::Raid)return;if(world.mode==Mode::Map)world.mode=world.pausedFrom;else if(world.mode==Mode::Playing||world.mode==Mode::Boarding){world.pausedFrom=world.mode;world.mode=Mode::Map;}return;}
    if(k>='1'&&k<='4')world.consume(static_cast<Item>(k-'1'));
    if(world.mode!=Mode::Playing&&world.mode!=Mode::Raid&&world.mode!=Mode::Boarding)return;
    if(k=='c')world.crouch=!world.crouch;
    if(k=='f')world.deployDecoy();
    if(k=='e'){
        Mode previous=world.mode;
        int furniture=world.nearbyFurniture();
        bool unopened=furniture>=0&&!world.districts[world.district].furniture[furniture].searched;
        world.interact();
        if(previous==Mode::Boarding&&world.mode==Mode::Extraction)playSound(BoatSound);
        if(unopened&&world.districts[world.district].furniture[furniture].searched)playSound(SearchSound);
    }
    if(k==' '){refreshAim();float before=world.cooldown;world.attack(false);if(world.cooldown>before)playSound(MeleeSound);}
}
void keyUp(unsigned char k,int,int){if(k>='A'&&k<='Z')k+=32;held[k]=false;}
void special(int k,int,int){
    if(showAudioSettings){
        if(k==GLFW_KEY_UP||k==GLFW_KEY_DOWN)audioSelected=k==GLFW_KEY_UP?0:1;
        if(k==GLFW_KEY_LEFT||k==GLFW_KEY_RIGHT){int& level=audioSelected==0?musicLevel:effectsLevel;
            level=std::max(0,std::min(100,level+(k==GLFW_KEY_RIGHT?5:-5)));applyAudioVolumes();saveAudioSettings();}
        return;
    }
    if(world.mode==Mode::Title){startFromTitle();return;}
    if(k==GLFW_KEY_UP)arrows[0]=true;if(k==GLFW_KEY_DOWN)arrows[1]=true;if(k==GLFW_KEY_LEFT)arrows[2]=true;if(k==GLFW_KEY_RIGHT)arrows[3]=true;
}
void specialUp(int k,int,int){if(k==GLFW_KEY_UP)arrows[0]=false;if(k==GLFW_KEY_DOWN)arrows[1]=false;if(k==GLFW_KEY_LEFT)arrows[2]=false;if(k==GLFW_KEY_RIGHT)arrows[3]=false;}
void refreshAim() {
    if(!mouseKnown||(world.mode!=Mode::Playing&&world.mode!=Mode::Raid&&world.mode!=Mode::Boarding)||showHelp)return;
    float sx=(mouseX-width*.5f)*2*zoom/height,sy=(height*.5f-mouseY)*2*zoom/height;
    // Invert orthographic ground projection, including the camera's height offset.
    float sum=-(sy+.7f*.8164966f)/.4082483f,diff=sx/.7071068f;
    world.aimAt({cameraX+(sum+diff)*.5f,cameraZ+(sum-diff)*.5f});
}
void aim(int x,int y){if(capture)return;mouseX=x;mouseY=y;mouseKnown=true;if(showAudioSettings&&audioSliderDrag>=0)setAudioLevel(audioSliderDrag,float(x));}
void mouse(int button,int state,int x,int y){aim(x,y);
    if(showAudioSettings){audioSettingsPointer(button,state,x,y);return;}
    if(world.mode==Mode::Title){if(button==GLFW_MOUSE_BUTTON_LEFT&&state==GLFW_PRESS){int choice=titleMenuChoice(float(x),float(y));
        if(choice==1)startFromTitle();else if(choice==2)continueFromTitle();else if(choice==3)showAudioSettings=true;else if(choice==4&&gameWindow)glfwSetWindowShouldClose(gameWindow,GLFW_TRUE);}return;}
    if(world.mode==Mode::Paused){float left=width*.5f-310.f,top=height*.5f-150.f;
        if(button==GLFW_MOUSE_BUTTON_LEFT&&state==GLFW_PRESS&&x>=left+35&&x<left+209&&y>=top+218&&y<top+257)showAudioSettings=true;
        if(button==GLFW_MOUSE_BUTTON_LEFT&&state==GLFW_PRESS&&x>=left+222&&x<left+382&&y>=top+218&&y<top+257)saveWithNotice();
        return;}
    if(world.mode==Mode::Inventory&&equipmentPanel){equipmentPointer(button,state,x,y);return;}
    refreshAim();if(button==GLFW_MOUSE_BUTTON_LEFT&&state==GLFW_PRESS&&!showHelp){float before=world.cooldown;world.attack(true);if(world.cooldown>before)playSound(HarpoonSound);}}
void wheel(int,int dir,int,int){if(showAudioSettings)return;if(world.mode==Mode::Inventory&&equipmentPanel){gearScroll-=dir;float x,y,w,h;int rows;equipmentLayout(x,y,w,h,rows);gearScroll=std::max(0,std::min(GearCount-rows,gearScroll));return;}zoom=std::max(9.f,std::min(38.f,zoom-dir));}
void reshape(int w,int h){draggedGear=draggedSlot=-1;width=std::max(1,w);height=std::max(1,h);glViewport(0,0,w,h);}
void makeTexture() {
    unsigned char pixels[64*64*3];unsigned int seed=42;
    for(int i=0;i<64*64;++i){seed=seed*1664525u+1013904223u;unsigned char v=static_cast<unsigned char>(220+(seed>>24)%36);pixels[i*3]=pixels[i*3+1]=pixels[i*3+2]=v;}
    glGenTextures(1,&stone);glBindTexture(GL_TEXTURE_2D,stone);glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,64,64,0,GL_RGB,GL_UNSIGNED_BYTE,pixels);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    HBITMAP bitmap=static_cast<HBITMAP>(LoadImageW(nullptr,L"Assets\\NereidTitle.bmp",IMAGE_BITMAP,0,0,LR_LOADFROMFILE|LR_CREATEDIBSECTION));
    if(bitmap){BITMAP data{};GetObject(bitmap,sizeof(data),&data);
        if(data.bmBits&&data.bmBitsPixel==24){titleWidth=data.bmWidth;titleHeight=data.bmHeight;
            glGenTextures(1,&titleTexture);glBindTexture(GL_TEXTURE_2D,titleTexture);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,titleWidth,titleHeight,0,GL_BGR,GL_UNSIGNED_BYTE,data.bmBits);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);}
        DeleteObject(bitmap);}
}
}
int RunSurvivalGame(int argc,char** argv) {
    if(argc>1&&std::string(argv[1])=="--smoke-test")return abyss::RunTests();
    if(argc>1&&std::string(argv[1])=="--music-test"){
        platform::UseExecutableDirectory();startMusic();MFP_MEDIAPLAYER_STATE state{};
        bool playing=false;for(int attempt=0;attempt<30&&musicPlayer&&!playing;++attempt){
            MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
            playing=SUCCEEDED(musicPlayer->GetState(&state))&&state==MFP_MEDIAPLAYER_STATE_PLAYING;
            if(!playing)Sleep(100);
        }
        stopMusic();std::cout<<(playing?"PASS":"FAIL")<<" main BGM opens and plays\n";return playing?0:1;
    }
    if(argc>1&&std::string(argv[1])=="--audio-test"){
        platform::UseExecutableDirectory();startMusic();int failures=0;
        const char* names[SoundCount]={"harpoon","melee","rescue boat","container opening"};
        for(int i=0;i<SoundCount;++i){
            playSound(static_cast<SoundEffect>(i));bool playing=false;
            for(int attempt=0;attempt<60&&soundPlayers[i].player&&!playing;++attempt){
                MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
                updateSounds();MFP_MEDIAPLAYER_STATE state{};
                playing=SUCCEEDED(soundPlayers[i].player->GetState(&state))&&state==MFP_MEDIAPLAYER_STATE_PLAYING;
                if(!playing)Sleep(20);
            }
            std::cout<<(playing?"PASS ":"FAIL ")<<names[i]<<" sound opens and plays\n";
            if(!playing)++failures;
        }
        stopMusic();return failures?1:0;
    }
    if(argc>1&&std::string(argv[1])=="--equipment-ui-test"){
        int failures=0;auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<"\n";if(!ok)++failures;};
        for(int smallWindow=0;smallWindow<2;++smallWindow){width=smallWindow?640:1440;height=smallWindow?480:900;world.reset();world.mode=Mode::Playing;equipmentPanel=false;gearScroll=0;key('\t',0,0);key('g',0,0);
            check(world.mode==Mode::Inventory&&equipmentPanel,"Tab and G open equipment panel");
            world.gearBag[Axe]=1;world.gearBag[CombatGloves]=1;float x,y,w,h;int rows;equipmentLayout(x,y,w,h,rows);
            auto pressItem=[&](int gear){gearScroll=std::max(0,std::min(int(GearCount)-rows,gear));auto list=equipmentListRect();mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,int(list.x+30),int(list.y+(gear-gearScroll)*48+20));};
            auto releaseSlot=[&](int slot){auto r=equipmentSlotRect(slot);mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,int(r.x+r.w/2),int(r.y+r.h/2));};
            pressItem(Axe);check(world.equipped[MeleeSlot]==Pipe,"drag start does not equip prematurely");releaseSlot(MeleeSlot);
            check(world.equipped[MeleeSlot]==Axe&&world.bag[Harpoon]==8,"drop equips weapon without firing");
            pressItem(CombatGloves);releaseSlot(HatSlot);check(world.equipped[GlovesSlot]==-1&&world.equipped[HatSlot]==-1,"wrong clothing slot rejects drop");
            pressItem(CombatGloves);mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,0,0);check(world.equipped[GlovesSlot]==-1&&draggedGear==-1,"outside drop cancels without losing item");
            pressItem(CombatGloves);releaseSlot(GlovesSlot);check(world.equipped[GlovesSlot]==CombatGloves,"matching clothing slot equips");
            auto glove=equipmentSlotRect(GlovesSlot);mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,int(glove.x+10),int(glove.y+10));auto list=equipmentListRect();mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,int(list.x+20),int(list.y+20));
            check(world.equipped[GlovesSlot]==-1&&world.gearBag[CombatGloves]==1,"dragging worn gear into bag unequips without losing item");
            pressItem(CombatGloves);releaseSlot(GlovesSlot);mouse(GLFW_MOUSE_BUTTON_RIGHT,GLFW_PRESS,int(glove.x+10),int(glove.y+10));
            check(world.equipped[GlovesSlot]==-1,"right click removes clothing");
            pressItem(WorkJacket);releaseSlot(TopSlot);check(world.equipped[TopSlot]==-1,"unowned gear cannot start a drag");
            world.gearBag[WorkJacket]=world.gearBag[ArmorVest]=1;pressItem(WorkJacket);releaseSlot(TopSlot);pressItem(ArmorVest);releaseSlot(TopSlot);
            check(world.equipped[TopSlot]==ArmorVest&&world.gearBag[WorkJacket]==1,"replacement preserves old garment in bag");
            pressItem(CombatGloves);key('g',0,0);key('g',0,0);releaseSlot(GlovesSlot);check(world.equipped[GlovesSlot]==-1&&draggedGear==-1,"changing inventory tab cancels drag");
            float beforeZoom=zoom;for(int i=0;i<30;++i)wheel(0,-1,0,0);check(gearScroll==int(GearCount)-rows&&zoom==beforeZoom,"scroll reaches last row without zoom");
            key('g',0,0);check(!equipmentPanel&&world.mode==Mode::Inventory,"G returns to supply inventory");
        }return failures?1:0;
    }
    std::string option=argc>1?argv[1]:"";
    if(option=="--platform-test")persistAudioSettings=false;
    else loadAudioSettings();
    benchmark=option=="--benchmark";if(benchmark)option="--capture-gameplay";
    bool equipmentCapture=option=="--capture-equipment"||option=="--capture-equipment-drag"||option=="--capture-equipment-small"||option=="--capture-equipment-armor"||option=="--capture-equipment-bare";
    if(option=="--capture-equipment-small"||option=="--capture-help-small"){width=640;height=480;}
    bool tooltipCapture=option.size()==19&&option.compare(0,18,"--capture-tooltip-")==0&&option[18]>='0'&&option[18]<='5';
    capture=option=="--capture-gameplay"||option=="--capture-map"||option=="--capture-ocean"||option=="--capture-side-door"||option=="--capture-house-door"||option=="--capture-utility"||option=="--capture-stage-two"||option=="--capture-interior"||option=="--capture-melee"||option=="--capture-harpoon"||option=="--capture-help"||option=="--capture-help-small"||option=="--capture-inventory"||option=="--capture-title"||option=="--capture-audio-settings"||option=="--capture-search"||option=="--capture-extraction"||option=="--capture-boarding"||equipmentCapture||option=="--capture-equipped"||option=="--capture-monsters"||option=="--capture-clinic"||option=="--capture-lab"||tooltipCapture;
    world.reset();if(capture){world.mode=Mode::Playing;world.player={43,23};cameraX=43;cameraZ=35;zoom=36;}
    if(option=="--capture-map")world.mode=Mode::Map;
    if(option=="--capture-ocean"){world.player={26,153};cameraX=26;cameraZ=155;zoom=27;}
    if(option=="--capture-side-door")for(const auto& b:world.districts[0].buildings)if(b.entrance==DoorSide::East){
        world.player={b.x+b.w+1.5f,b.doorCenter};cameraX=b.x+b.w*.5f;cameraZ=b.z+b.d*.5f;zoom=13;break;}
    if(option=="--capture-house-door"){const auto& b=world.districts[0].buildings[4];
        world.player=b.entrance==DoorSide::East?Vec{b.x+b.w+1.5f,b.doorCenter}:Vec{b.doorCenter,b.z+b.d+1.5f};
        cameraX=b.x+b.w*.5f;cameraZ=b.z+b.d*.5f;zoom=13;}
    if(option=="--capture-utility"){const auto& b=world.districts[0].buildings[10];
        world.player={b.x+b.w*.5f,b.z+b.d*.65f};cameraX=b.x+b.w*.5f;cameraZ=b.z+b.d*.5f;zoom=9;}
    if(option=="--capture-interior"||option=="--capture-search"){world.player={15,13};cameraX=15;cameraZ=10;zoom=10;
        if(option=="--capture-search"){world.player=world.districts[0].furniture[0].access;world.interact();}}
    if(option=="--capture-clinic"||option=="--capture-lab"){const auto& b=world.districts[0].buildings[option=="--capture-clinic"?1:5];world.player={b.x+b.w*.5f,b.z+b.d*.7f};cameraX=b.x+b.w*.5f;cameraZ=b.z+b.d*.5f;zoom=11;}
    if(option=="--capture-melee"||option=="--capture-harpoon"){
        world.player={37,20};cameraX=37;cameraZ=20;world.facing={1,0};world.attack(option=="--capture-harpoon");world.attackFx=world.attackDuration*.55f;zoom=11;
    }
    if(equipmentCapture||option=="--capture-equipped"){world.gearBag.fill(1);world.equipped={{Axe,HeavySpeargun,WorkJacket,ReinforcedPants,ScoutHelmet,CombatGloves}};world.player={37,20};cameraX=37;cameraZ=20;zoom=7;world.districts[0].creatures.clear();if(equipmentCapture){world.mode=Mode::Inventory;equipmentPanel=true;}}
    if(option=="--capture-equipment-armor")world.equipped={{Pipe,Speargun,ArmorVest,WorkPants,HardHat,WorkGloves}};
    if(option=="--capture-equipment-bare")world.equipped={{Pipe,Speargun,-1,-1,-1,-1}};
    captureDrag=option=="--capture-equipment-drag";
    if(option=="--capture-monsters"){
        auto& creatures=world.districts[0].creatures;creatures.clear();
        for(int kind=0;kind<2;++kind)for(int v=0;v<4;++v){Vec p{37.f+v*2.f,18.5f+kind*2.5f};creatures.push_back({p,p,p,75,0,0,kind,v});}
        world.player={40,23};cameraX=40;cameraZ=20;zoom=7;
    }
    if(option=="--capture-help"||option=="--capture-help-small"){showHelp=true;world.mode=Mode::Paused;}
    if(option=="--capture-inventory")world.mode=Mode::Inventory;
    if(tooltipCapture){world.mode=Mode::Inventory;mouseKnown=true;mouseX=width/2-190;mouseY=height/2-230+80+(option[18]-'0')*49+20;}
    if(option=="--capture-title"||option=="--capture-audio-settings"){world.mode=Mode::Title;showAudioSettings=option=="--capture-audio-settings";}
    if(option=="--capture-extraction"){world.mode=Mode::Extraction;world.extractionTime=4;}
    if(option=="--capture-boarding"){world.mode=Mode::Boarding;world.player=RESCUE_DOCK;cameraX=1;cameraZ=29;zoom=10;}
    platform::UseExecutableDirectory();
    gameWindow=platform::OpenWindow(width,height,"네레이드 - 버려진 심해 마을",4);
    if(!gameWindow)return 1;
    glfwSetWindowSizeLimits(gameWindow,640,480,GLFW_DONT_CARE,GLFW_DONT_CARE);
    glfwSetWindowPos(gameWindow,80,50);
    glEnable(GL_MULTISAMPLE);makeTexture();
    if(!primitives::Initialize()){releaseGraphics();glfwDestroyWindow(gameWindow);glfwTerminate();return 1;}
    if(!capture&&option!="--platform-test")startMusic();
    glfwSetFramebufferSizeCallback(gameWindow,[](GLFWwindow*,int w,int h){if(w>0&&h>0)reshape(w,h);});
    glfwSetKeyCallback(gameWindow,[](GLFWwindow*,int k,int,int action,int){
        if(action==GLFW_REPEAT)return;
        if(k==GLFW_KEY_F5){if(action==GLFW_PRESS&&(world.mode==Mode::Playing||world.mode==Mode::Raid||world.mode==Mode::Boarding||world.mode==Mode::Paused||world.mode==Mode::Inventory||world.mode==Mode::Map))saveWithNotice();return;}
        int c=platform::CharacterKey(k);
        if(c>=0){if(action==GLFW_PRESS)key(static_cast<unsigned char>(c),0,0);else keyUp(static_cast<unsigned char>(c),0,0);}
        else if(k>=GLFW_KEY_RIGHT&&k<=GLFW_KEY_UP){if(action==GLFW_PRESS)special(k,0,0);else specialUp(k,0,0);}
    });
    glfwSetWindowFocusCallback(gameWindow,[](GLFWwindow*,int focused){if(!focused){
        std::fill(held,held+256,false);std::fill(arrows,arrows+4,false);draggedGear=draggedSlot=-1;
        if(!capture&&(world.mode==Mode::Playing||world.mode==Mode::Raid||world.mode==Mode::Boarding)){
            world.pausedFrom=world.mode;world.mode=Mode::Paused;saveCurrentGame();}
    }});
    glfwSetCursorPosCallback(gameWindow,[](GLFWwindow* w,double x,double y){int px,py;platform::CursorPixels(w,x,y,px,py);aim(px,py);});
    glfwSetMouseButtonCallback(gameWindow,[](GLFWwindow* w,int button,int action,int){double x,y;int px,py;glfwGetCursorPos(w,&x,&y);platform::CursorPixels(w,x,y,px,py);mouse(button,action,px,py);});
    glfwSetScrollCallback(gameWindow,[](GLFWwindow*,double,double y){if(y!=0)wheel(0,y>0?1:-1,0,0);});
    int fw,fh;glfwGetFramebufferSize(gameWindow,&fw,&fh);reshape(fw,fh);
    if(option=="--platform-test"){
        wchar_t testFolder[MAX_PATH]={},testFile[MAX_PATH]={};
        if(!GetTempPathW(MAX_PATH,testFolder)||!GetTempFileNameW(testFolder,L"NRS",0,testFile))return 1;
        saveFileOverride=testFile;DeleteFileW(testFile);
        int failures=0;auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<"\n";if(!ok)++failures;};
        auto onKey=glfwSetKeyCallback(gameWindow,nullptr);glfwSetKeyCallback(gameWindow,onKey);
        auto onFocus=glfwSetWindowFocusCallback(gameWindow,nullptr);glfwSetWindowFocusCallback(gameWindow,onFocus);
        world.mode=Mode::Playing;
        onKey(gameWindow,GLFW_KEY_W,0,GLFW_PRESS,0);check(held['w'],"GLFW movement press");
        onKey(gameWindow,GLFW_KEY_W,0,GLFW_RELEASE,0);check(!held['w'],"GLFW movement release");
        onKey(gameWindow,GLFW_KEY_0,0,GLFW_PRESS,0);check(world.invincible,"GLFW 0 enables invincibility");
        onKey(gameWindow,GLFW_KEY_0,0,GLFW_RELEASE,0);onKey(gameWindow,GLFW_KEY_0,0,GLFW_PRESS,0);
        check(!world.invincible,"GLFW 0 disables invincibility");
        onKey(gameWindow,GLFW_KEY_TAB,0,GLFW_PRESS,0);check(world.mode==Mode::Inventory,"GLFW Tab mapping");
        onKey(gameWindow,GLFW_KEY_TAB,0,GLFW_REPEAT,0);check(world.mode==Mode::Inventory,"repeat does not toggle UI");
        onKey(gameWindow,GLFW_KEY_TAB,0,GLFW_RELEASE,0);onKey(gameWindow,GLFW_KEY_TAB,0,GLFW_PRESS,0);
        onKey(gameWindow,GLFW_KEY_UP,0,GLFW_PRESS,0);check(arrows[0],"GLFW arrow mapping");
        onFocus(gameWindow,GLFW_FALSE);check(!arrows[0]&&!held['w']&&world.mode==Mode::Paused,"focus loss clears input and pauses");
        int ww,wh,px,py;glfwGetWindowSize(gameWindow,&ww,&wh);platform::CursorPixels(gameWindow,ww*.5,wh*.5,px,py);
        check(px==fw/2&&py==fh/2,"cursor maps to framebuffer pixels");
        while(glGetError()!=GL_NO_ERROR){} // Discard loader extension-probe errors.
        render();check(glGetError()==GL_NO_ERROR,"compatibility renderer and cached geometry");
        world.mode=Mode::Playing;world.player=world.districts[0].furniture[0].access;
        onKey(gameWindow,GLFW_KEY_E,0,GLFW_PRESS,0);
        check(world.districts[0].furniture[0].searched&&soundPlayers[SearchSound].pending,"E opens a container and requests its sound");
        soundPlayers[SearchSound].pending=false;onKey(gameWindow,GLFW_KEY_E,0,GLFW_PRESS,0);
        check(!soundPlayers[SearchSound].pending,"already searched furniture stays silent");
        world.mode=Mode::Boarding;world.player=RESCUE_DOCK;
        onKey(gameWindow,GLFW_KEY_E,0,GLFW_PRESS,0);
        check(world.mode==Mode::Extraction,"GLFW E departs from the rescue pier");
        world.extractionTime=10.99f;world.update(.05f,{0,0},false);finishEnding();
        check(world.mode==Mode::Title&&titleTexture!=0,"completed departure opens the illustrated title immediately");
        world.mode=Mode::Won;onKey(gameWindow,GLFW_KEY_ENTER,0,GLFW_PRESS,0);
        check(world.mode==Mode::Title,"finished ending input returns to title");
        world.mode=Mode::Title;mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,100,int(height-235+2*52+20));
        check(showAudioSettings&&world.mode==Mode::Title,"title SOUND opens audio settings without starting");
        mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,int(audioPanelX()+50+415*.35f),int(audioBarY(0)));
        mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_RELEASE,int(audioPanelX()+50+415*.35f),int(audioBarY(0)));
        check(musicLevel==35&&showAudioSettings,"music slider changes its level");
        special(GLFW_KEY_DOWN,0,0);special(GLFW_KEY_LEFT,0,0);
        check(effectsLevel==95&&musicLevel==35,"arrow keys change the selected effects level");
        mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,int(audioPanelX()+380),int(audioPanelY()+285));
        check(!showAudioSettings&&world.mode==Mode::Title,"audio settings back returns to title");
        wchar_t temporaryFolder[MAX_PATH]={},temporaryFile[MAX_PATH]={};
        if(GetTempPathW(MAX_PATH,temporaryFolder)&&GetTempFileNameW(temporaryFolder,L"NRA",0,temporaryFile)){
            audioSettingsOverride=temporaryFile;persistAudioSettings=true;saveAudioSettings();
            musicLevel=effectsLevel=100;loadAudioSettings();
            check(musicLevel==35&&effectsLevel==95,"music and effects levels persist independently");
            DeleteFileW(temporaryFile);audioSettingsOverride.clear();persistAudioSettings=false;
        }else check(false,"audio settings temporary file available");
        world.mode=Mode::Title;mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,100,int(height-235+20));
        check(world.mode==Mode::Playing,"title START click begins exploration");
        check(hasGameSave(),"new exploration creates a continue save");
        world.player={54,58};world.bag[Scrap]=7;world.districts[1].repaired=true;
        onKey(gameWindow,GLFW_KEY_F5,0,GLFW_PRESS,0);
        check(saveNotice=="탐사 저장 완료","F5 saves current exploration");
        world.mode=Mode::Title;mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,100,int(height-235+52+20));
        check(world.mode==Mode::Playing&&world.player.x==54&&world.bag[Scrap]==7&&world.districts[1].repaired,"title CONTINUE restores saved progress");
        world.mode=Mode::Won;finishEnding();
        check(world.mode==Mode::Title&&!hasGameSave(),"completed ending clears its continue save");
        world.mode=Mode::Playing;saveCurrentGame();
        HANDLE damagedSave=CreateFileW(testFile,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(damagedSave!=INVALID_HANDLE_VALUE){DWORD bytes=0;WriteFile(damagedSave,"broken",6,&bytes,nullptr);CloseHandle(damagedSave);}
        world.mode=Mode::Title;continueFromTitle();
        check(world.mode==Mode::Title&&saveNotice=="저장된 탐사를 불러올 수 없습니다.","corrupt save stays on title without crashing");
        world.mode=Mode::Playing;saveCurrentGame();
        world.mode=Mode::Paused;mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,int(width*.5f-310+70),int(height*.5f-150+235));
        check(showAudioSettings&&world.mode==Mode::Paused,"pause menu opens audio settings");
        key(27,0,0);check(!showAudioSettings&&world.mode==Mode::Paused,"Escape closes audio settings before unpausing");
        world.mode=Mode::Title;mouse(GLFW_MOUSE_BUTTON_LEFT,GLFW_PRESS,100,int(height-235+3*52+20));
        check(glfwWindowShouldClose(gameWindow)==GLFW_TRUE,"title EXIT click closes the game");
        DeleteFileW(testFile);saveFileOverride.clear();
        stopMusic();releaseGraphics();glfwDestroyWindow(gameWindow);gameWindow=nullptr;glfwTerminate();return failures?1:0;
    }
    lastTick=glfwGetTime();
    while(!glfwWindowShouldClose(gameWindow)){
        glfwPollEvents();if(glfwWindowShouldClose(gameWindow))break;
        if(glfwGetWindowAttrib(gameWindow,GLFW_ICONIFIED)){glfwWaitEventsTimeout(.1);lastTick=glfwGetTime();continue;}
        idle();render();
        if(!capture)glfwWaitEventsTimeout(.001);
    }
    saveCurrentGame();stopMusic();releaseGraphics();glfwDestroyWindow(gameWindow);gameWindow=nullptr;glfwTerminate();return 0;
}
