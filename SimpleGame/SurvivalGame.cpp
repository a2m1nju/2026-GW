#include "stdafx.h"
#include "SurvivalWorld.h"
#include "Dependencies/glew.h"
#include "Dependencies/freeglut.h"
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <future>
#include <sstream>
#include <cstring>
#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"winhttp.lib")

namespace {
using namespace abyss;
World world;
int width=1440,height=900,lastTick=0,frames=0;
float cameraX=9,cameraZ=20,zoom=17,ambientTime=0,monitorTimer=0;
bool held[256]={},arrows[4]={},capture=false,showHelp=false;
int captureDistrict=0;
GLuint stone=0;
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
    glDisable(GL_TEXTURE_2D);color(c);glPushMatrix();glTranslatef(x,y,z);glScalef(sx,sy,sz);glutSolidSphere(1,14,9);glPopMatrix();glEnable(GL_TEXTURE_2D);
}
void rod(float x,float y,float z,float xx,float yy,float zz,float radius,Color c) {
    float dx=xx-x,dy=yy-y,dz=zz-z,len=std::sqrt(dx*dx+dy*dy+dz*dz);if(len<.001f)return;
    glDisable(GL_TEXTURE_2D);color(c);glPushMatrix();glTranslatef(x,y,z);
    glRotatef(std::acos(std::max(-1.f,std::min(1.f,dz/len)))*180/PI,-dy,dx,0);
    glutSolidCylinder(radius,len,8,1);glPopMatrix();glEnable(GL_TEXTURE_2D);
}
void glow(float x,float y,float z,float radius,Color c) {
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glDepthMask(GL_FALSE);glEnable(GL_BLEND);
    // Concentric translucent discs give lamps and bioluminescence a soft falloff on the ground.
    for(int j=4;j>=1;--j){color(c,.025f);glBegin(GL_TRIANGLE_FAN);glVertex3f(x,y,z);for(int k=0;k<=32;++k){float a=k*2*PI/32;glVertex3f(x+std::cos(a)*radius*j/4,y,z+std::sin(a)*radius*j/4);}glEnd();}
    glDepthMask(GL_TRUE);glEnable(GL_LIGHTING);glEnable(GL_TEXTURE_2D);
}
void label(float x,float y,float z,const char* text,Color c) {
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);color(c);glRasterPos3f(x,y,z);
    for(const char* p=text;*p;++p)glutBitmapCharacter(GLUT_BITMAP_HELVETICA_12,*p);
    glEnable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}
void lamp(float x,float z,bool warm) {
    Color hue=warm?Color{.95f,.48f,.17f}:Color{.25f,.85f,.8f};
    rod(x,0,z,x,3.7f,z,.065f,{.15f,.23f,.23f});rod(x,3.7f,z,x+.65f,3.7f,z,.045f,{.22f,.3f,.29f});
    box(x+.35f,3.55f,z-.18f,.65f,.16f,.36f,{.09f,.16f,.17f});
    glDisable(GL_LIGHTING);box(x+.4f,3.53f,z-.14f,.5f,.06f,.28f,hue);glEnable(GL_LIGHTING);
    glow(x+.65f,.045f,z,2.3f,hue);
}
void drawBuilding(const Building& b) {
    const float x=b.x,z=b.z,w=b.w,d=b.d,h=b.h;
    bool inside=world.player.x>x-.8f&&world.player.x<x+w+.8f&&world.player.z>z-.8f&&world.player.z<z+d+1;
    Color wall=b.style==1?Color{.31f,.32f,.28f}:(b.style==2?Color{.23f,.29f,.3f}:Color{.32f,.38f,.36f});
    box(x-.2f,-.02f,z-.2f,w+.4f,.14f,d+.4f,{.32f,.39f,.39f});
    // Tiled interiors remain visible when the player enters a house.
    for(int ix=0;ix<int(w);++ix)for(int iz=0;iz<int(d);++iz)box(x+ix,.12f,z+iz,.97f,.025f,.97f,(ix+iz)%2?Color{.2f,.29f,.29f}:Color{.27f,.34f,.32f});
    box(x,0,z,w,h,.22f,wall);box(x,0,z,.22f,h,d,wall);
    float front=inside?.55f:h;
    box(x+w-.22f,0,z,.22f,front,d,wall);
    box(x,0,z+d-.22f,w*.5f-.9f,front,.22f,wall);
    box(x+w*.5f+.9f,0,z+d-.22f,w*.5f-.9f,front,.22f,wall);
    // Door frame / rusted shutter, always open and collision-aligned.
    box(x+w*.5f-.98f,0,z+d-.3f,.12f,2.25f,.4f,{.3f,.21f,.14f});
    box(x+w*.5f+.86f,0,z+d-.3f,.12f,2.25f,.4f,{.3f,.21f,.14f});
    box(x+w*.5f-.98f,2.2f,z+d-.3f,1.96f,.16f,.4f,{.3f,.21f,.14f});
    for(int j=0;j<3;++j) {
        float wx=x+.65f+j*(w-1.8f)/3;
        if(!inside){box(wx,1.2f,z+d,.85f,1.05f,.04f,{.035f,.11f,.13f});box(wx,1.23f,z+d+.03f,.82f,.06f,.08f,{.35f,.45f,.42f});box(wx+.4f,1.2f,z+d+.04f,.04f,1.05f,.04f,{.32f,.41f,.38f});}
        box(x+w,1.1f,z+.8f+j*1.8f,.04f,inside?.12f:1.1f,1.15f,{.05f,.18f,.19f});
    }
    // Interiors: cabinets, beds, counters, debris.
    box(x+.6f,.15f,z+.6f,w-1.2f,1.05f,.6f,{.19f,.26f,.25f});
    for(int i=0;i<int(w)-2;++i){box(x+.8f+i,1.2f,z+.7f,.35f,.3f,.35f,i%2?Color{.38f,.27f,.16f}:Color{.2f,.4f,.38f});}
    box(x+.7f,.2f,z+d*.5f,1.4f,.6f,1,{.18f,.21f,.19f});box(x+.74f,.8f,z+d*.5f,1.3f,.14f,.9f,{.37f,.42f,.34f});
    if(!inside) {
        box(x-.15f,h,z-.15f,w+.3f,.22f,d+.3f,{.15f,.23f,.24f});
        // Raised seams, parapets and rooftop air exchangers.
        for(int i=0;i<int(w)*2;++i)box(x+i*.5f,h+.23f,z,.035f,.035f,d,{.24f,.31f,.3f});
        box(x,h+.2f,z,w,.28f,.16f,{.3f,.36f,.34f});box(x,h+.2f,z,.16f,.28f,d,{.3f,.36f,.34f});
        box(x+1,h+.25f,z+1,1.8f,.65f,1.3f,{.3f,.36f,.35f});
        for(int i=0;i<7;++i)box(x+1.1f+i*.22f,h+.92f,z+1.1f,.09f,.025f,1.1f,{.1f,.17f,.18f});
        rod(x+w-1.2f,h+.2f,z+1.4f,x+w-1.2f,h+1.35f,z+1.4f,.35f,{.32f,.26f,.18f});
        box(x+.3f,h-.65f,z+d+.08f,w-.6f,.48f,.18f,{.04f,.14f,.16f});
        label(x+.6f,h-.48f,z+d+.3f,b.name,{.5f,.83f,.77f});
        // Corroded courses and broken external piping.
        for(int j=0;j<5;++j)box(x+.1f,.3f+j*.55f,z+d+.03f,w*.27f,.025f,.025f,{.18f,.25f,.24f});
        rod(x+w+.17f,0,z+1,x+w+.17f,h-.4f,z+1,.085f,{.38f,.23f,.13f});
    }
    // Dangling kelp on the back wall and corners.
    for(int j=0;j<6;++j) {
        float xx=x+.2f+j*w/6;
        rod(xx,h,z+.26f,xx+.18f,h-1.2f-(j%3)*.3f,z+.35f,.04f,{.12f,.26f,.19f});
    }
}
void diver() {
    float phase=world.moving?std::sin(world.time*(world.sprint?15:9)):0;
    float x=world.player.x,z=world.player.z;
    glow(x,.04f,z,.7f,{.03f,.09f,.1f});
    glPushMatrix();glTranslatef(x,0,z);glRotatef(std::atan2(world.facing.x,world.facing.z)*180/PI,0,1,0);
    float squat=world.crouch?.22f:0;
    rod(-.15f,.7f-squat,0,-.17f,.14f,phase*.15f,.105f,{.16f,.23f,.23f});
    rod(.15f,.7f-squat,0,.17f,.14f,-phase*.15f,.105f,{.16f,.23f,.23f});
    box(-.25f,.06f,phase*.15f-.13f,.18f,.14f,.36f,{.07f,.12f,.13f});
    box(.07f,.06f,-phase*.15f-.13f,.18f,.14f,.36f,{.07f,.12f,.13f});
    ellipsoid(0,1.03f-squat,0,.32f,.4f,.24f,{.5f,.43f,.26f});
    rod(-.16f,.65f-squat,-.28f,-.16f,1.32f-squat,-.28f,.13f,{.33f,.46f,.44f});
    rod(.16f,.65f-squat,-.28f,.16f,1.32f-squat,-.28f,.13f,{.33f,.46f,.44f});
    ellipsoid(0,1.52f-squat,.02f,.28f,.28f,.27f,{.64f,.55f,.33f});
    ellipsoid(0,1.53f-squat,.22f,.21f,.15f,.08f,{.025f,.12f,.15f});
    rod(-.32f,1.22f-squat,0,-.38f,.84f-squat,.2f,.09f,{.37f,.36f,.24f});
    rod(.32f,1.22f-squat,0,.38f,.96f-squat,.3f,.09f,{.37f,.36f,.24f});
    rod(.37f,1-squat,.18f,.37f,1-squat,world.attackFx>0?1.5f:.95f,.035f,{.55f,.65f,.61f});
    if(world.lamp){glDisable(GL_LIGHTING);ellipsoid(.17f,1.66f-squat,.22f,.07f,.06f,.07f,{.7f,1,.93f});glEnable(GL_LIGHTING);}
    glPopMatrix();
    if(world.lamp)glow(x+world.facing.x*2,.06f,z+world.facing.z*2,3,{.22f,.65f,.58f});
}
void monster(const Creature& c,int index) {
    float x=c.p.x,z=c.p.z;
    if(c.health<=0){ellipsoid(x,.13f,z,.65f,.14f,.4f,{.16f,.19f,.19f});return;}
    float t=world.time*5+index;Color skin=c.kind?Color{.26f,.31f,.3f}:Color{.32f,.39f,.37f};
    if(c.kind) {
        ellipsoid(x,.5f,z,.6f,.35f,.7f,skin);
        for(int k=0;k<6;++k){float a=k*PI/3;rod(x,.5f,z,x+std::cos(a),.1f,z+std::sin(a),.055f,{.21f,.33f,.3f});}
    }else {
        ellipsoid(x,.95f,z,.25f,.65f,.23f,skin);ellipsoid(x,1.67f,z+.12f,.24f,.27f,.28f,{.4f,.45f,.4f});
        rod(x-.2f,1.2f,z,x-.6f,.4f+std::sin(t)*.1f,z+.25f,.07f,skin);
        rod(x+.2f,1.2f,z,x+.6f,.4f-std::sin(t)*.1f,z+.25f,.07f,skin);
        rod(x-.12f,.55f,z,x-.25f,.08f,z+std::sin(t)*.15f,.07f,skin);
        rod(x+.12f,.55f,z,x+.25f,.08f,z-std::sin(t)*.15f,.07f,skin);
    }
    glDisable(GL_LIGHTING);ellipsoid(x-.09f,c.kind?.65f:1.7f,z+.36f,.045f,.035f,.04f,{.35f,.95f,.8f});ellipsoid(x+.09f,c.kind?.65f:1.7f,z+.36f,.045f,.035f,.04f,{.35f,.95f,.8f});glEnable(GL_LIGHTING);
    if(c.memory>0)label(x,2.2f,z,"!",{1,.4f,.23f});
}
void ground() {
    box(-5,-.65f,-5,52,.5f,52,{.09f,.18f,.21f});
    for(int x=0;x<42;++x)for(int z=0;z<42;++z) {
        float grain=static_cast<float>((x*37+z*13)%17)*.0018f;
        bool road=(z>=18&&z<=24)||(x>=18&&x<=21);
        Color c=road?Color{.12f+grain,.20f+grain,.22f+grain}:Color{.23f+grain,.31f+grain,.3f+grain};
        box(static_cast<float>(x),-.1f,static_cast<float>(z),.98f,.1f,.98f,c);
    }
    for(int x=1;x<41;x+=3)box(static_cast<float>(x),.012f,21,1.35f,.012f,.08f,{.5f,.49f,.34f});
    for(int x=0;x<42;++x){box(static_cast<float>(x),0,17.7f,.96f,.13f,.23f,{.39f,.43f,.4f});box(static_cast<float>(x),0,25,.96f,.13f,.23f,{.39f,.43f,.4f});}
    for(int z=18;z<25;++z){box(17,.025f,z+.1f,1.25f,.012f,.4f,{.46f,.5f,.44f});}
    // Scattered brick, metal and silty cracks, deterministic rather than flickering noise.
    for(int i=0;i<150;++i){float x=static_cast<float>((i*173)%410)/10+.5f,z=static_cast<float>((i*97)%410)/10+.5f;if(world.blocked(world.district,{x,z},.2f))continue;
        box(x,.025f,z,.12f+(i%3)*.08f,.06f,.17f,{.18f,.25f,.24f});
        if(i%4==0)rod(x,.04f,z,x+.4f,.045f,z+.6f,.012f,{.07f,.13f,.14f});
    }
    // Edge ruins frame a bounded district; pressure locks are its only connections.
    for(int i=0;i<14;++i){float x=static_cast<float>(i*3);box(x,0,.1f,2.7f,.6f+(i%3)*.4f,.5f,{.17f,.25f,.25f});box(x,0,41.3f,2.7f,.5f,.5f,{.17f,.25f,.25f});}
    for(int i=0;i<14;++i){float z=static_cast<float>(i*3);if(z>=18&&z<=24)continue;box(.1f,0,z,.5f,.8f,2.7f,{.17f,.25f,.25f});box(41.3f,0,z,.5f,.8f,2.7f,{.17f,.25f,.25f});}
}
void decor() {
    for(int i=0;i<9;++i)lamp(4+i*4.1f,i%2?17.f:26.f,i%3==0);
    for(int i=0;i<35;++i){float x=2.f+(i*11)%38,z=2.f+(i*17)%38;if(z>17&&z<26)continue;
        for(int j=0;j<3;++j){float h=.4f+(i%4)*.18f;rod(x+j*.12f,0,z,x+j*.12f+std::sin(ambientTime+i)*.12f,h,z+.12f,.035f,{.1f,.26f,.22f});}
        if(i%4==0){ellipsoid(x,.22f,z,.25f,.19f,.3f,{.22f,.44f,.4f});glow(x,.05f,z,.7f,{.16f,.6f,.53f});}
    }
    // A sunken delivery vehicle and abandoned market / industrial equipment.
    box(30,.25f,23,3.4f,.65f,1.4f,{.29f,.34f,.31f});box(30.4f,.9f,23.1f,1.4f,.7f,1.2f,{.21f,.29f,.29f});box(30.45f,1.15f,24.32f,1.25f,.35f,.04f,{.035f,.12f,.15f});
    for(int i=0;i<4;++i)ellipsoid(30.5f+(i%2)*2.3f,.3f,23+(i/2)*1.4f,.3f,.3f,.14f,{.065f,.11f,.12f});
    if(world.district==1)for(int i=0;i<3;++i){float x=23+i*4.f;box(x,.1f,3,2.7f,.9f,1.5f,{.29f,.22f,.16f});for(int j=0;j<2;++j)rod(x+j*2.5f,0,3,x+j*2.5f,2.3f,3,.045f,{.3f,.31f,.24f});box(x-.2f,2.3f,2.8f,3.1f,.12f,2,{.36f,.3f,.2f});}
    if(world.district==2)for(int i=0;i<4;++i){float x=5+i*1.8f;rod(x,0,4,x,3.7f,4,.68f,{.25f,.32f,.3f});rod(x,3.5f,4,x+1.8f,3.5f,4,.14f,{.4f,.25f,.15f});}
    auto& d=world.districts[world.district];
    for(const auto& c:d.caches){Color hue=c.taken?Color{.14f,.19f,.18f}:Color{.35f,.39f,.28f};box(c.p.x-.4f,0,c.p.z-.3f,.8f,.55f,.6f,hue);box(c.p.x-.43f,.55f,c.p.z-.33f,.86f,.08f,.66f,hue);box(c.p.x-.2f,.2f,c.p.z+.31f,.4f,.17f,.025f,c.taken?Color{.1f,.15f,.15f}:Color{.5f,.78f,.64f});if(!c.taken&&distance(c.p,world.player)<3)label(c.p.x-.3f,1,c.p.z,"SUPPLIES",{.7f,.86f,.66f});}
    Vec r=d.relay;box(r.x-.6f,0,r.z-.45f,1.2f,1.9f,.9f,{.19f,.26f,.25f});box(r.x-.45f,1,r.z+.46f,.9f,.6f,.025f,d.repaired?Color{.2f,.8f,.6f}:Color{.65f,.32f,.13f});rod(r.x,1.9f,r.z,r.x,5,r.z,.055f,{.4f,.47f,.43f});rod(r.x-1,4,r.z,r.x+1,4,r.z,.04f,{.35f,.44f,.43f});label(r.x-.7f,2.3f,r.z,d.repaired?"RELAY ONLINE":"SIGNAL RELAY",{.7f,.8f,.68f});
    if(world.district==0){box(4,0,18,3.3f,1.9f,1.7f,{.23f,.36f,.36f});box(4.3f,.6f,19.73f,1.6f,.9f,.05f,{.13f,.6f,.56f});rod(6.6f,0,19,6.6f,2.5f,19,.22f,{.52f,.56f,.45f});label(4,2.3f,19,"ORPHEUS / SHELTER",{.6f,.93f,.8f});glow(6,.05f,21,2.6f,{.16f,.63f,.56f});}
    for(int side=0;side<2;++side){if((side==0&&world.district==0)||(side==1&&world.district==2))continue;float x=side?40.4f:1.6f;box(x-.25f,0,18.6f,.5f,3.5f,.5f,{.29f,.38f,.37f});box(x-.25f,0,23,.5f,3.5f,.5f,{.29f,.38f,.37f});box(x-.3f,3.2f,18.6f,.6f,.3f,4.9f,{.25f,.37f,.35f});label(x,3.8f,21,side?"NEXT DISTRICT >":"< RETURN",{.4f,.9f,.85f});glow(x,.04f,21,1.8f,{.15f,.64f,.62f});}
}
void water() {
    glDisable(GL_LIGHTING);glDisable(GL_TEXTURE_2D);glDepthMask(GL_FALSE);
    // Volumetric-looking shafts and drifting marine snow stay anchored to the world.
    glBlendFunc(GL_SRC_ALPHA,GL_ONE);
    for(int i=0;i<6;++i){float x=4.f+i*7;glBegin(GL_QUADS);glColor4f(.12f,.4f,.5f,.015f);glVertex3f(x,0,4);glVertex3f(x+2,0,5);glColor4f(.2f,.5f,.6f,.065f);glVertex3f(x-4,15,5);glVertex3f(x-6,15,4);glEnd();}
    glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);glPointSize(2);
    glBegin(GL_POINTS);for(int i=0;i<240;++i){float x=std::fmod(i*7.37f+ambientTime*.12f,42.f),z=std::fmod(i*3.79f,42.f),y=std::fmod(i*.37f+ambientTime*.15f,8.f);glColor4f(.43f,.72f,.73f,.25f);glVertex3f(x,y,z);}glEnd();
    glDepthMask(GL_TRUE);glEnable(GL_TEXTURE_2D);glEnable(GL_LIGHTING);
}
void rect(float x,float y,float w,float h,Color c,float alpha=1) {color(c,alpha);glBegin(GL_QUADS);glVertex2f(x,y);glVertex2f(x+w,y);glVertex2f(x+w,y+h);glVertex2f(x,y+h);glEnd();}
void text(float x,float y,const std::string& s,Color c={.78f,.86f,.84f},void* font=GLUT_BITMAP_HELVETICA_12) {color(c);glRasterPos2f(x,y);for(char ch:s)glutBitmapCharacter(font,ch);}
void meter(float x,float y,const char* name,float value,Color c) {
    text(x,y,name);text(x+142,y,std::to_string(static_cast<int>(value)),c);rect(x,y+8,165,4,{.12f,.22f,.24f});rect(x,y+8,165*value/100,4,c);
}
void mapPanel(bool large) {
    float s=large?8.f:3.0f,mx=large?width*.5f-168:width-155.f,my=large?height*.5f-168:120.f;
    rect(mx-12,my-30,42*s+24,42*s+55,{.025f,.075f,.09f},.95f);text(mx,my-12,large?"DISTRICT PLAN / M TO CLOSE":"DISTRICT / M",{.51f,.76f,.72f});
    for(const auto& b:world.districts[world.district].buildings)rect(mx+b.x*s,my+b.z*s,b.w*s,b.d*s,{.23f,.36f,.36f});
    const auto& d=world.districts[world.district];for(const auto& c:d.caches)if(!c.taken)rect(mx+c.p.x*s-1,my+c.p.z*s-1,3,3,{.7f,.65f,.38f});
    rect(mx+d.relay.x*s-3,my+d.relay.z*s-3,6,6,d.repaired?Color{.3f,.9f,.65f}:Color{.9f,.45f,.18f});
    rect(mx+world.player.x*s-3,my+world.player.z*s-3,6,6,{.6f,1,.92f});
    if(world.district<2)rect(mx+40*s,my+20*s,2*s,2*s,{.3f,.68f,.75f});
    if(world.district>0)rect(mx,my+20*s,2*s,2*s,{.3f,.68f,.75f});
    if(large){text(mx-5,my+42*s+50,"CYAN: YOU / LOCKS    GOLD: SUPPLIES    ORANGE: RELAY");text(mx-5,my+42*s+75,"QUARTER  <-->  SALT MARKET  <-->  OLD WORKS");}
}
void hud() {
    glDisable(GL_FOG);glDisable(GL_LIGHTING);glDisable(GL_DEPTH_TEST);glDisable(GL_TEXTURE_2D);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,width,height,0,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
    rect(0,0,static_cast<float>(width),88,{.018f,.048f,.061f},.95f);rect(24,22,3,41,{.3f,.8f,.73f});
    text(42,37,"N E R E I D",{.72f,.91f,.86f},GLUT_BITMAP_HELVETICA_18);text(42,60,"THE DROWNED COLONY",{.4f,.63f,.63f});
    text(265,35,world.districts[world.district].name,{.8f,.86f,.76f},GLUT_BITMAP_HELVETICA_18);text(265,59,world.districts[world.district].subtitle,{.41f,.61f,.63f});
    text(width-240.f,35,"RELAYS  "+std::to_string(world.repairedCount())+" / 3",{.76f,.75f,.5f});text(width-240.f,59,"RETURN TO SHELTER AFTER REPAIR");
    rect(20,109,200,232,{.02f,.06f,.075f},.92f);
    meter(36,134,"SUIT INTEGRITY",world.health,{.8f,.48f,.35f});meter(36,174,"OXYGEN",world.oxygen,{.35f,.77f,.79f});meter(36,214,"SATIETY",world.hunger,{.69f,.69f,.43f});meter(36,254,"STAMINA",world.stamina,{.51f,.74f,.58f});meter(36,294,"BATTERY",world.battery,{.63f,.73f,.78f});
    text(36,326,world.crouch?"CROUCHED / QUIET":(world.sprint?"SPRINTING / LOUD":"WALKING"),{.64f,.75f,.66f});
    mapPanel(false);
    rect(20,height-96.f,width-40.f,76,{.018f,.052f,.065f},.94f);
    text(36,height-70.f,"WASD  MOVE     SHIFT  RUN     C  CROUCH     F  LIGHT     E  INTERACT     SPACE  MELEE     LMB  HARPOON",{.68f,.79f,.76f});
    text(36,height-43.f,"1  AIR ["+std::to_string(world.bag[Air])+"]    2  FOOD ["+std::to_string(world.bag[Food])+"]    3  MED ["+std::to_string(world.bag[Medicine])+"]    4  BATTERY ["+std::to_string(world.bag[Battery])+"]    TAB  INVENTORY    M  MAP    H  HELP    ESC  PAUSE");
    const char* prompt=world.prompt();
    if(*prompt){rect(width*.5f-230,height-152.f,460,34,{.035f,.13f,.14f},.95f);text(width*.5f-212,height-130.f,prompt,{.68f,.96f,.81f},GLUT_BITMAP_HELVETICA_18);}
    if(world.messageTime>0){rect(240,100,width-480.f,33,{.03f,.10f,.12f},.92f);text(255,121,world.message,{.74f,.82f,.7f});}
    if(world.health<25||world.oxygen<20)text(36,365,"CRITICAL / USE SUPPLIES OR RETURN",{1,.45f,.3f});
    if(world.hurt>0)rect(0,0,static_cast<float>(width),static_cast<float>(height),{.6f,.1f,.05f},world.hurt*.4f);
    if(world.mode==Mode::Map)mapPanel(true);
    if(world.mode==Mode::Inventory){float x=width*.5f-230,y=height*.5f-180;rect(x,y,460,360,{.025f,.075f,.09f},.98f);text(x+30,y+40,"FIELD INVENTORY",{.75f,.9f,.83f},GLUT_BITMAP_HELVETICA_18);
        const char* items[]={"1 / OXYGEN CYLINDER  +60 oxygen","2 / SEALED RATION     +60 satiety","3 / MEDICAL KIT        +45 integrity","4 / BATTERY PACK      +60 battery","SCRAP METAL / 3 PER RELAY","HARPOONS / AIM WITH THE MOUSE"};
        for(int i=0;i<ItemCount;++i){text(x+30,y+84+i*35,items[i]);text(x+390,y+84+i*35,std::to_string(world.bag[i]),{.82f,.77f,.47f});}text(x+30,y+324,"1-4 TO USE / TAB TO CLOSE / SIMULATION PAUSED");}
    if(showHelp){float x=width*.5f-310,y=height*.5f-180;rect(x,y,620,360,{.025f,.075f,.09f},.98f);text(x+30,y+40,"SURVIVING THE COLONY",{.75f,.9f,.83f},GLUT_BITMAP_HELVETICA_18);
        const char* lines[]={"Explore houses through their south-facing doors. Roofs cut away inside.","E searches nearby crates. Gold squares on the map show unsearched supplies.","Turn off your lamp and crouch to avoid detection. Running and weapons make noise.","Aim with the mouse. LMB fires a harpoon; Space strikes in the facing direction.","Repair the orange relay in EACH district with 3 scrap. Routes remain open.","Pressure locks at the east/west edges connect districts. Nothing respawns.","The starting shelter refills oxygen and batteries. Food and medicine are finite.","After all 3 relays are online, return to the shelter and press E for rescue.","H / CLOSE HELP. The simulation is paused while reading."};
        for(int i=0;i<9;++i)text(x+30,y+80+i*28,lines[i]);}
    if(world.mode==Mode::Title||world.mode==Mode::Paused||world.mode==Mode::Dead||world.mode==Mode::Won) {
        rect(0,0,static_cast<float>(width),static_cast<float>(height),{.005f,.025f,.04f},.58f);float x=width*.5f-310,y=height*.5f-150;
        rect(x,y,620,300,{.02f,.065f,.08f},.97f);rect(x,y,620,3,{.29f,.75f,.69f});
        const char* title=world.mode==Mode::Title?"N E R E I D  /  THE DROWNED COLONY":world.mode==Mode::Paused?"EXPEDITION PAUSED":world.mode==Mode::Dead?"SIGNAL LOST":"A SIGNAL THROUGH THE ABYSS";
        text(x+35,y+55,title,{.78f,.91f,.83f},GLUT_BITMAP_HELVETICA_18);
        text(x+35,y+101,world.mode==Mode::Won?"Three relays answer. Orpheus has received your rescue signal.":world.mode==Mode::Dead?"Your suit failed. The colony keeps what it takes.":"A deserted settlement, 1,100 meters below the surface.");
        text(x+35,y+133,"Scavenge homes. Evade the drowned. Keep your suit alive.");
        text(x+35,y+165,"Repair three signal relays and return to the shelter.");
        text(x+35,y+225,world.mode==Mode::Paused?"ESC / RESUME    H / HELP    T / TITLE":world.mode==Mode::Title?"ENTER / BEGIN EXPEDITION    ESC / QUIT":"ENTER / NEW EXPEDITION    T / TITLE",{.56f,.86f,.73f});
        text(x+35,y+264,"ISOMETRIC SURVIVAL   /   THREE CONNECTED DISTRICTS",{.37f,.6f,.61f});
    }
}
void screenshot() {
    const int stride=(width*3+3)&~3;std::vector<unsigned char> pixels(stride*height);glPixelStorei(GL_PACK_ALIGNMENT,4);glReadPixels(0,0,width,height,GL_BGR,GL_UNSIGNED_BYTE,pixels.data());
    unsigned char header[54]={'B','M'};int size=54+stride*height,offset=54,dib=40;short planes=1,bits=24;
    memcpy(header+2,&size,4);memcpy(header+10,&offset,4);memcpy(header+14,&dib,4);memcpy(header+18,&width,4);memcpy(header+22,&height,4);memcpy(header+26,&planes,2);memcpy(header+28,&bits,2);
    std::ofstream f("survival_preview.bmp",std::ios::binary);f.write(reinterpret_cast<char*>(header),54);f.write(reinterpret_cast<char*>(pixels.data()),pixels.size());
}
void render() {
    glClearColor(.025f,.075f,.10f,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glUseProgram(0);
    glEnable(GL_DEPTH_TEST);glEnable(GL_LIGHTING);glEnable(GL_LIGHT0);glEnable(GL_COLOR_MATERIAL);glColorMaterial(GL_FRONT_AND_BACK,GL_AMBIENT_AND_DIFFUSE);glEnable(GL_NORMALIZE);glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION);glLoadIdentity();float aspect=static_cast<float>(width)/height;glOrtho(-zoom*aspect,zoom*aspect,-zoom,zoom,-100,100);
    glMatrixMode(GL_MODELVIEW);glLoadIdentity();glRotatef(35.264f,1,0,0);glRotatef(-45,0,1,0);glTranslatef(-cameraX,-.7f,-cameraZ);
    GLfloat pos[]={-10,30,15,0},diffuse[]={.60f,.78f,.79f,1},ambient[]={.37f,.47f,.48f,1};
    glLightfv(GL_LIGHT0,GL_POSITION,pos);glLightfv(GL_LIGHT0,GL_DIFFUSE,diffuse);glLightModelfv(GL_LIGHT_MODEL_AMBIENT,ambient);
    glEnable(GL_FOG);GLfloat fog[]={.025f,.075f,.10f,1};glFogfv(GL_FOG_COLOR,fog);glFogi(GL_FOG_MODE,GL_EXP2);glFogf(GL_FOG_DENSITY,.012f);
    glEnable(GL_TEXTURE_2D);glBindTexture(GL_TEXTURE_2D,stone);
    ground();for(const auto& b:world.districts[world.district].buildings)drawBuilding(b);decor();
    for(size_t i=0;i<world.districts[world.district].creatures.size();++i)monster(world.districts[world.district].creatures[i],static_cast<int>(i));
    diver();water();hud();
    if(capture&&++frames>=3){screenshot();glutLeaveMainLoop();}
    glutSwapBuffers();
}
void postMonitor(std::string body) {
    HINTERNET session=WinHttpOpen(L"NereidSurvival/1.0",WINHTTP_ACCESS_TYPE_NO_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0);if(!session)return;
    WinHttpSetTimeouts(session,100,100,100,100);HINTERNET connection=WinHttpConnect(session,L"127.0.0.1",8765,0);
    if(connection){HINTERNET req=WinHttpOpenRequest(connection,L"POST",L"/api/messages",nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,0);if(req){const wchar_t* headers=L"Content-Type: application/json\r\n";if(WinHttpSendRequest(req,headers,static_cast<DWORD>(wcslen(headers)),const_cast<char*>(body.data()),static_cast<DWORD>(body.size()),static_cast<DWORD>(body.size()),0))WinHttpReceiveResponse(req,nullptr);WinHttpCloseHandle(req);}WinHttpCloseHandle(connection);}WinHttpCloseHandle(session);
}
void idle() {
    int now=glutGet(GLUT_ELAPSED_TIME);float dt=std::min(.05f,(now-lastTick)*.001f);lastTick=now;ambientTime+=dt;
    if(!capture&&!showHelp){Vec v{static_cast<float>((held['d']||arrows[3])-(held['a']||arrows[2])),static_cast<float>((held['s']||arrows[1])-(held['w']||arrows[0]))};
        bool focused=GetForegroundWindow()==FindWindowA(nullptr,"Nereid - The Drowned Colony");
        if(focused)world.update(dt,v,(GetAsyncKeyState(VK_SHIFT)&0x8000)!=0);else {std::fill(held,held+256,false);std::fill(arrows,arrows+4,false);if(world.mode==Mode::Playing)world.mode=Mode::Paused;}
    }
    float targetX=world.player.x,targetZ=world.player.z;
    if(capture){targetX=18;targetZ=21;}
    cameraX+=(targetX-cameraX)*std::min(1.f,dt*6);cameraZ+=(targetZ-cameraZ)*std::min(1.f,dt*6);
    monitorTimer+=dt;if(!capture&&monitorTimer>=1){monitorTimer=0;if(!monitorJob.valid()||monitorJob.wait_for(std::chrono::seconds(0))==std::future_status::ready)monitorJob=std::async(std::launch::async,postMonitor,world.snapshot());}
    glutPostRedisplay();Sleep(1);
}
void key(unsigned char k,int,int) {
    if(k>='A'&&k<='Z')k+=32;held[k]=true;
    if(world.mode==Mode::Title){if(k==13){world.reset();world.mode=Mode::Playing;cameraX=world.player.x;cameraZ=world.player.z;}if(k==27)glutLeaveMainLoop();return;}
    if(world.mode==Mode::Dead||world.mode==Mode::Won){if(k==13){world.reset();world.mode=Mode::Playing;}if(k=='t')world.mode=Mode::Title;return;}
    if(k=='h'){if(world.mode==Mode::Playing||world.mode==Mode::Paused)showHelp=!showHelp;return;}
    if(showHelp){if(k==27)showHelp=false;return;}
    if(k==27){world.mode=world.mode==Mode::Playing?Mode::Paused:Mode::Playing;std::fill(held,held+256,false);return;}
    if(world.mode==Mode::Paused){if(k=='t')world.mode=Mode::Title;return;}
    if(k=='\t'){world.mode=world.mode==Mode::Inventory?Mode::Playing:Mode::Inventory;return;}
    if(k=='m'){world.mode=world.mode==Mode::Map?Mode::Playing:Mode::Map;return;}
    if(k>='1'&&k<='4')world.consume(static_cast<Item>(k-'1'));
    if(world.mode!=Mode::Playing)return;
    if(k=='c')world.crouch=!world.crouch;
    if(k=='f'&&world.battery>0)world.lamp=!world.lamp;
    if(k=='e')world.interact();if(k==' ')world.attack(false);
}
void keyUp(unsigned char k,int,int){if(k>='A'&&k<='Z')k+=32;held[k]=false;}
void special(int k,int,int){if(k==GLUT_KEY_UP)arrows[0]=true;if(k==GLUT_KEY_DOWN)arrows[1]=true;if(k==GLUT_KEY_LEFT)arrows[2]=true;if(k==GLUT_KEY_RIGHT)arrows[3]=true;}
void specialUp(int k,int,int){if(k==GLUT_KEY_UP)arrows[0]=false;if(k==GLUT_KEY_DOWN)arrows[1]=false;if(k==GLUT_KEY_LEFT)arrows[2]=false;if(k==GLUT_KEY_RIGHT)arrows[3]=false;}
void aim(int x,int y) {
    if(world.mode!=Mode::Playing||showHelp)return;
    float sx=(x-width*.5f)*2*zoom/height,sy=(height*.5f-y)*2*zoom/height;
    // Invert orthographic ground projection, including the camera's height offset.
    float sum=-(sy+.7f*.8164966f)/.4082483f,diff=sx/.7071068f;
    Vec point{cameraX+(sum+diff)*.5f,cameraZ+(sum-diff)*.5f};float d=distance(point,world.player);
    if(d>.1f)world.facing={(point.x-world.player.x)/d,(point.z-world.player.z)/d};
}
void mouse(int button,int state,int x,int y){aim(x,y);if(button==GLUT_LEFT_BUTTON&&state==GLUT_DOWN&&!showHelp)world.attack(true);}
void wheel(int,int dir,int,int){zoom=std::max(9.f,std::min(26.f,zoom-dir));}
void reshape(int w,int h){width=std::max(640,w);height=std::max(480,h);glViewport(0,0,w,h);}
void makeTexture() {
    unsigned char pixels[64*64*3];unsigned int seed=42;
    for(int i=0;i<64*64;++i){seed=seed*1664525u+1013904223u;unsigned char v=static_cast<unsigned char>(220+(seed>>24)%36);pixels[i*3]=pixels[i*3+1]=pixels[i*3+2]=v;}
    glGenTextures(1,&stone);glBindTexture(GL_TEXTURE_2D,stone);glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,64,64,0,GL_RGB,GL_UNSIGNED_BYTE,pixels);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
}
}
int RunSurvivalGame(int argc,char** argv) {
    if(argc>1&&std::string(argv[1])=="--smoke-test")return abyss::RunTests();
    capture=argc>1&&(std::string(argv[1])=="--capture-gameplay"||std::string(argv[1])=="--capture-stage-two"||std::string(argv[1])=="--capture-interior");
    captureDistrict=argc>1&&std::string(argv[1])=="--capture-stage-two"?1:0;
    world.reset();if(capture){world.mode=Mode::Playing;world.district=captureDistrict;world.player={18,21};cameraX=18;cameraZ=21;zoom=19;}
    if(argc>1&&std::string(argv[1])=="--capture-interior"){world.player={12.5f,13};cameraX=12.5f;cameraZ=13;zoom=12;}
    glutInit(&argc,argv);glutInitDisplayMode(GLUT_RGBA|GLUT_DOUBLE|GLUT_DEPTH|GLUT_MULTISAMPLE);glutInitWindowSize(width,height);glutInitWindowPosition(80,50);glutCreateWindow("Nereid - The Drowned Colony");
    glutSetOption(GLUT_ACTION_ON_WINDOW_CLOSE,GLUT_ACTION_GLUTMAINLOOP_RETURNS);glewInit();glEnable(GL_MULTISAMPLE);makeTexture();
    glutIgnoreKeyRepeat(1);glutDisplayFunc(render);glutIdleFunc(idle);glutReshapeFunc(reshape);glutKeyboardFunc(key);glutKeyboardUpFunc(keyUp);glutSpecialFunc(special);glutSpecialUpFunc(specialUp);glutMouseFunc(mouse);glutPassiveMotionFunc(aim);glutMotionFunc(aim);glutMouseWheelFunc(wheel);
    lastTick=glutGet(GLUT_ELAPSED_TIME);glutMainLoop();return 0;
}
