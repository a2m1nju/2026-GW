#include "GlfwRuntime.h"
#include "PrimitiveMeshes.h"
#include <cmath>

namespace {
GLuint meshes=0;
constexpr float pi=3.14159265358979323846f;
void sphereVertex(float latitude,float longitude){
    float x=std::sin(latitude)*std::cos(longitude),y=std::sin(latitude)*std::sin(longitude),z=std::cos(latitude);
    glNormal3f(x,y,z);glVertex3f(x,y,z);
}
void cap(float z,bool top){
    glNormal3f(0,0,top?1.f:-1.f);glBegin(GL_TRIANGLE_FAN);glVertex3f(0,0,z);
    for(int i=0;i<=8;++i){float a=(top?i:-i)*2*pi/8;glVertex3f(std::cos(a),std::sin(a),z);}glEnd();
}
void roundMesh(bool cone){
    cap(0,false);if(!cone)cap(1,true);
    glBegin(GL_QUAD_STRIP);
    for(int i=0;i<=8;++i){float a=i*2*pi/8,c=std::cos(a),s=std::sin(a),n=cone?std::sqrt(.5f):1.f;
        glNormal3f(c*n,s*n,cone?n:0);glVertex3f(cone?0:c,cone?0:s,1);glVertex3f(c,s,0);}
    glEnd();
}
}
namespace primitives {
bool Initialize(){
    meshes=glGenLists(3);if(!meshes)return false;
    glNewList(meshes,GL_COMPILE);
    for(int j=0;j<9;++j){glBegin(GL_QUAD_STRIP);for(int i=0;i<=14;++i){sphereVertex(j*pi/9,i*2*pi/14);sphereVertex((j+1)*pi/9,i*2*pi/14);}glEnd();}
    glEndList();glNewList(meshes+1,GL_COMPILE);roundMesh(false);glEndList();
    glNewList(meshes+2,GL_COMPILE);roundMesh(true);glEndList();return true;
}
void Release(){if(meshes)glDeleteLists(meshes,3);meshes=0;}
void Sphere(){glCallList(meshes);}
void Cylinder(float radius,float height){glPushMatrix();glScalef(radius,radius,height);glCallList(meshes+1);glPopMatrix();}
void Cone(float radius,float height){glPushMatrix();glScalef(radius,radius,height);glCallList(meshes+2);glPopMatrix();}
}
