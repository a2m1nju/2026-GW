#pragma once
#include <algorithm>
#include <cmath>

namespace abyss {
// A connected network of submerged streets. Shared by terrain, minimap and scenery placement.
struct RoadSegment { float ax, az, bx, bz, width; };
static const RoadSegment VILLAGE_ROADS[] = {
    {5,21,44,25,5}, {44,25,78,31,5}, {78,31,116,29,5}, {116,29,151,43,4},
    {44,25,42,64,4}, {42,64,34,104,4}, {34,104,62,140,4},
    {78,31,76,58,4}, {76,58,77,91,4}, {77,91,110,109,4}, {110,109,149,141,4},
    {42,64,76,70,4}, {76,70,112,70,4}, {112,70,145,85,4},
    {77,91,72,122,4}, {112,70,110,109,4}, {110,109,120,142,4}
};
inline float roadDistanceSquared(float x,float z,const RoadSegment& r) {
    const float dx=r.bx-r.ax,dz=r.bz-r.az;
    const float t=std::max(0.f,std::min(1.f,((x-r.ax)*dx+(z-r.az)*dz)/(dx*dx+dz*dz)));
    const float px=x-r.ax-t*dx,pz=z-r.az-t*dz;
    return px*px+pz*pz;
}
inline bool onVillageRoad(float x,float z,float extra=0) {
    for(const auto& r:VILLAGE_ROADS){const float radius=r.width*.5f+extra;if(roadDistanceSquared(x,z,r)<radius*radius)return true;}
    return false;
}
}
