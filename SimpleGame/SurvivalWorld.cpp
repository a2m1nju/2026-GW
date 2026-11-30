#include "stdafx.h"
#include "SurvivalWorld.h"
#include "VillageLayout.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>
#include <queue>
#include <stdexcept>

namespace abyss
{
namespace {
const float SIZE = static_cast<float>(WORLD_SIZE);
constexpr float CHASE_BREAK_DISTANCE = 18.f;
const Vec SHELTER{6,21};
float clamp(float v) { return std::max(0.f, std::min(100.f, v)); }
void building(District& d,float x,float z,float w,float depth,float h,const char* name,int style,BuildingKind type) {
    int variant=static_cast<int>(d.buildings.size());
    const int rows=(depth>=14&&(w>=15||depth>=17))?3:2;
    float edges[4]={0,0,0,depth};
    if(rows==2){edges[1]=depth*(.43f+.05f*float(variant%3));edges[2]=depth;}
    else{edges[1]=depth*(.30f+.015f*float(variant%3));edges[2]=depth*(.65f+.015f*float(variant%2));}
    float mid=x+w*.5f,sideCenter=z+(rows==2?edges[1]+(edges[2]-edges[1])*.32f:(edges[1]+edges[2])*.5f);
    const Vec approaches[]={{mid,z+depth+3},{mid,z-3},{x-3,sideCenter},{x+w+3,sideCenter}};
    int bestSide=0;float bestDistance=1e9f;
    // The isometric camera exposes the south and east walls; doors on the far walls are obscured.
    const int visibleSides[]={static_cast<int>(DoorSide::South),static_cast<int>(DoorSide::East)};
    for(int side:visibleSides)for(const auto& road:VILLAGE_ROADS){
        float gap=roadDistanceSquared(approaches[side].x,approaches[side].z,road);
        if(gap<bestDistance){bestDistance=gap;bestSide=side;}}
    DoorSide entrance=static_cast<DoorSide>(bestSide);
    float center=bestSide<2?mid:sideCenter;
    Building b{x,z,w,depth,h,name,style+variant,type,entrance,center,{},{}};
    auto exterior=[&](DoorSide side,Box first,Box second,Box solid){
        if(entrance==side){d.walls.push_back(first);d.walls.push_back(second);}
        else d.walls.push_back(solid);};
    exterior(DoorSide::North,{x,z,w*.5f-.9f,.22f,h,0},{mid+.9f,z,w*.5f-.9f,.22f,h,0},{x,z,w,.22f,h,0});
    exterior(DoorSide::South,{x,z+depth-.22f,w*.5f-.9f,.22f,h,0},{mid+.9f,z+depth-.22f,w*.5f-.9f,.22f,h,0},{x,z+depth-.22f,w,.22f,h,0});
    exterior(DoorSide::West,{x,z,.22f,center-z-.9f,h,0},{x,center+.9f,.22f,z+depth-center-.9f,h,0},{x,z,.22f,depth,h,0});
    exterior(DoorSide::East,{x+w-.22f,z,.22f,center-z-.9f,h,0},{x+w-.22f,center+.9f,.22f,z+depth-center-.9f,h,0},{x+w-.22f,z,.22f,depth,h,0});
    const char* roomNames[7][6]={
        {"침실","주방","거실","욕실","손님방","서재"},{"병실","약품 보관실","접수실","처치실","격리실","검사실"},
        {"식품 매장","냉장 창고","계산대","직원 휴게실","물류실","예비 창고"},{"부품 창고","정비 작업실","장비실","제어실","배전실","조립실"},
        {"표본 연구실","배양실","관측실","기록실","분석실","격리실"},{"추모실","유물 보관실","예배실","관리실","기록 보관실","대기실"},
        {"보관실","설비실","보관실","설비실","관리실","예비 설비실"}};
    float rw=w*.5f-1.25f;
    for(int row=0;row<rows;++row)for(int side=0;side<2;++side){
        int n=row*2+side;float rd=edges[row+1]-edges[row];
        float rx=side?mid+1.05f:x+.25f,rz=z+edges[row]+.25f;
        b.rooms.push_back({{rx,rz,rw,rd-.5f,.02f,0},roomNames[static_cast<int>(type)][n],(static_cast<int>(type)*2+n+variant)%5});
    }
    auto wall=[&](Box v){b.partitions.push_back(v);d.walls.push_back(v);};
    // A continuous central corridor joins all rooms and the entrance. Each room has a 1.8 m doorway.
    for(int side=0;side<2;++side){float xx=side?mid+1:mid-1.2f;
        for(int row=0;row<rows;++row){float rz=z+edges[row],rd=edges[row+1]-edges[row],door=rz+rd*.5f;
            wall({xx,rz,.2f,rd*.5f-.9f,2.5f,3});wall({xx,door+.9f,.2f,rd*.5f-.9f,2.5f,3});}}
    for(int row=1;row<rows;++row){float boundary=z+edges[row];
        wall({x+.22f,boundary,rw,.2f,2.5f,3});wall({mid+1.2f,boundary,rw-.2f,.2f,2.5f,3});}
    d.buildings.push_back(b);
}
void furnish(District& d,int house,int area) {
    const auto& b=d.buildings[house];
    auto add=[&](FurnitureKind kind,float x,float z,float w,float depth,float h,Vec access,std::vector<Loot> loot={}) {
        Box bounds{x,z,w,depth,h,2};d.furniture.push_back({bounds,kind,access,house,loot,false});
        if(kind!=FurnitureKind::Rug)d.walls.push_back(bounds);
    };
    // Storage is attached to the back wall in each room; room centers and doorways stay clear.
    for(size_t n=0;n<b.rooms.size();++n){const auto& r=b.rooms[n].bounds;float x=r.x+.35f,z=r.z+.35f;
        FurnitureKind storage=FurnitureKind::Shelf;std::vector<Loot> loot;
        if(n==0){loot={{Air,1}};if(b.type==BuildingKind::Workshop)loot={{Scrap,3},{Battery,1}};}
        if(n==1){storage=FurnitureKind::Fridge;if(b.type==BuildingKind::Home||b.type==BuildingKind::Market)loot={{Food,2}};
            else if(b.type==BuildingKind::Clinic){storage=FurnitureKind::Drawers;loot={{Medicine,1}};}
            else {storage=FurnitureKind::Shelf;loot={{Scrap,2}};}}
        if(n==2)storage=FurnitureKind::Wardrobe;
        if(n==3){storage=FurnitureKind::Drawers;if(b.type==BuildingKind::Lab)loot={{Battery,1}};if(b.type==BuildingKind::Workshop)loot={{Harpoon,6}};}
        if(n==4){storage=FurnitureKind::Drawers;if(b.type==BuildingKind::Workshop)loot={{Scrap,2}};if(b.type==BuildingKind::Clinic)loot={{Medicine,1}};}
        if(n==5){storage=FurnitureKind::Shelf;if(b.type==BuildingKind::Market)loot={{Food,1}};if(b.type==BuildingKind::Lab)loot={{Battery,1}};}
        add(storage,x,z,1.3f,.7f,storage==FurnitureKind::Drawers?.9f:1.85f,{x+.65f,z+1.5f},loot);
        if(n==2&&house>0)d.furniture.back().equipment.push_back(WorkJacket+(house+area)%8);
        if(n==3&&b.type==BuildingKind::Workshop)d.furniture.back().equipment.push_back((house+area)%5);
        if(b.type==BuildingKind::Utility){add(FurnitureKind::Tank,r.x+r.w-1.2f,r.z+r.d-1.3f,.8f,.8f,1.8f,{});continue;}
        bool compact=b.rooms.size()>4;
        float px=compact&&n%2?r.x+r.w-1.45f:r.x+.35f;
        float pz=compact?r.z+r.d-1.5f:r.z+r.d-2.25f;
        FurnitureKind main=FurnitureKind::Table;
        switch(b.type){
        case BuildingKind::Home:main=n==0?FurnitureKind::Bed:n==1?FurnitureKind::Stove:n==2?(b.style%2?FurnitureKind::Table:FurnitureKind::Sofa):n==3?(b.style%3?FurnitureKind::Bath:FurnitureKind::Sink):n==4?FurnitureKind::Bed:FurnitureKind::Table;break;
        case BuildingKind::Clinic:main=(n==0||n==3||n==4)?FurnitureKind::MedicalBed:n==1?FurnitureKind::Sink:(b.style%2?FurnitureKind::Console:FurnitureKind::Table);break;
        case BuildingKind::Market:main=n==0?(b.style%2?FurnitureKind::Table:FurnitureKind::Shelf):n==1||n==4?FurnitureKind::Tank:n==2?FurnitureKind::Console:FurnitureKind::Table;break;
        case BuildingKind::Workshop:main=n==0?FurnitureKind::Shelf:n==1||n==5?FurnitureKind::Workbench:n==2?(b.style%2?FurnitureKind::Table:FurnitureKind::Tank):FurnitureKind::Console;break;
        case BuildingKind::Lab:main=n==0?FurnitureKind::Workbench:n==1?FurnitureKind::Tank:n==2||n==5?FurnitureKind::Console:n==4?FurnitureKind::Table:(b.style%2?FurnitureKind::MedicalBed:FurnitureKind::Table);break;
        case BuildingKind::Chapel:main=n==2?FurnitureKind::Pew:n==0?FurnitureKind::Console:FurnitureKind::Table;break;
        default:break;}
        // Decorative shelves use the same model but are not additional searchable containers.
        if(main==FurnitureKind::Shelf)main=FurnitureKind::Workbench;
        add(main,px,pz,compact?1.05f:1.6f,compact?1.05f:1.6f,1,{});
        if(compact)continue;
        if(b.type==BuildingKind::Home&&n==3){add(FurnitureKind::Toilet,r.x+r.w-1.15f,pz,.75f,.9f,.9f,{});add(FurnitureKind::Sink,r.x+r.w-1.15f,r.z+.4f,.75f,.7f,.9f,{});}
        else{add(FurnitureKind::Chair,r.x+r.w-1.1f,pz+.8f,.55f,.55f,.85f,{});}
        if((b.type==BuildingKind::Home||b.type==BuildingKind::Clinic)&&n==2)add(FurnitureKind::Rug,r.x+2.1f,r.z+1.7f,std::max(.6f,r.w-2.6f),1.7f,.02f,{});
    }
}
}
const ItemInfo& itemInfo(Item item) {
    static const ItemInfo info[]={
        {"산소통","산소를 60 회복합니다. 고갈 전에 사용하세요.","1 키로 사용 / 산소가 가득 차면 보존"},
        {"밀봉 식량","포만도를 60 회복해 굶주림을 막습니다.","2 키로 사용 / 포만도가 가득 차면 보존"},
        {"치료제","잠수복 내구도를 45 회복합니다.","3 키로 사용 / 내구도가 가득 차면 보존"},
        {"배터리 팩","조명에 필요한 배터리를 60 충전합니다.","4 키로 사용 / 배터리가 가득 차면 보존"},
        {"고철","신호 중계기 수리에 쓰는 재료입니다.","중계기 근처에서 E / 수리당 3개 소모"},
        {"작살","원거리 무기의 탄약입니다. 명중 피해 85.","마우스 왼쪽 클릭 / 발사당 1개 소모"}};
    return info[static_cast<int>(item)];
}
const GearInfo& gearInfo(int gear) {
    static const GearInfo data[]={
        {"잠수 칼",MeleeSlot,28,0,0,"짧은 은색 칼날 / 근접 무기"},
        {"강철 파이프",MeleeSlot,40,0,0,"녹슨 긴 강철봉 / 근접 무기"},
        {"구조 도끼",MeleeSlot,62,0,0,"주황 손잡이와 넓은 도끼날 / 근접 무기"},
        {"작살총",RangedSlot,85,0,0,"청록색 압축식 총 / 작살 1개 소모"},
        {"중형 작살총",RangedSlot,115,0,0,"이중 압력통과 긴 총열 / 작살 1개 소모"},
        {"구조 작업복",TopSlot,0,6,2,"주황 반사띠 상의"},
        {"방호 조끼",TopSlot,0,16,0,"푸른 장갑판 상의"},
        {"작업 바지",BottomSlot,0,4,3,"갈색 작업용 하의"},
        {"보강 바지",BottomSlot,0,10,0,"회색 무릎 보호대 하의"},
        {"안전모",HatSlot,0,7,0,"노란 안전모 / 잠수 헬멧 위에 착용"},
        {"정찰 헬멧",HatSlot,0,3,5,"푸른 조준 장치 헬멧"},
        {"작업 장갑",GlovesSlot,0,3,3,"황갈색 보호 장갑"},
        {"전투 장갑",GlovesSlot,0,5,8,"붉은 손등 보호구"}};
    return data[gear];
}
const char* slotName(int slot){static const char* names[]={"근접 무기","원거리 무기","상의","하의","모자","장갑"};return names[slot];}
int World::defense() const {int sum=0;for(int g:equipped)if(g>=0)sum+=gearInfo(g).defense;return std::min(70,sum);}
int World::attackBonus() const {int sum=0;for(int g:equipped)if(g>=0)sum+=gearInfo(g).bonus;return sum;}
int World::damage(bool ranged) const {int g=equipped[ranged?RangedSlot:MeleeSlot];return (g>=0?gearInfo(g).damage:(ranged?0:18))+attackBonus();}
void World::equip(int gear){if((mode!=Mode::Inventory&&mode!=Mode::Playing)||gear<0||gear>=GearCount||gearBag[gear]<=0)return;equipped[gearInfo(gear).slot]=gear;say(std::string("장착: ")+gearInfo(gear).name);}
void World::unequip(int slot){if((mode!=Mode::Inventory&&mode!=Mode::Playing)||slot<0||slot>=SlotCount)return;equipped[slot]=-1;say("장비를 해제했습니다. 가방에 보관됩니다.");}
bool Furniture::searchable() const {return kind==FurnitureKind::Shelf||kind==FurnitureKind::Drawers||kind==FurnitureKind::Wardrobe||kind==FurnitureKind::Fridge;}
const char* Furniture::name() const {
    switch(kind){case FurnitureKind::Shelf:return "선반";case FurnitureKind::Drawers:return "서랍장";case FurnitureKind::Wardrobe:return "옷장";case FurnitureKind::Fridge:return "냉장고";default:return "가구";}
}
float distance(Vec a, Vec b) { return std::hypot(a.x-b.x,a.z-b.z); }
void World::say(const std::string& s) { message=s; messageTime=4; }
void World::toggleInvincible() {
    invincible=!invincible;
    if(invincible){health=oxygen=hunger=100;say("무적 모드 켜짐 / 0키로 해제");}
    else say("무적 모드 해제");
}
void World::reset() {
    *this = World{};
    bag = {{2,2,1,1,2,8}};gearBag[Pipe]=gearBag[Speargun]=1;
    const char* names[]={"네레이드 / 침수된 마을","북부 주거 중계기","중앙 공원 중계기"};
    const char* subtitles[]={"주거지 · 중앙 공원 · 상업 및 연구 구역","",""};
    for(int i=0;i<3;++i){districts[i].name=names[i];districts[i].subtitle=subtitles[i];}
    districts[0].relay={108,63};districts[1].relay={66,80};districts[2].relay={134,123};
    {
        auto& d=districts[0]; const int i=0;
        building(d,9,3,12,14,3.6f,"거주동 07 / 침수 주택",i,BuildingKind::Home);
        building(d,26,3,12,14,4.4f,"네레이드 의료센터",i,BuildingKind::Clinic);
        building(d,53,6,18,15,3.7f,"배급 상점 / 소금 시장",i,BuildingKind::Market);
        building(d,87,8,17,14,5.1f,"압력 정비소",i,BuildingKind::Workshop);
        building(d,8,44,10,12,3.2f,"거주동 12 / 가족 숙소",i,BuildingKind::Home);
        building(d,31,48,17,16,4.8f,"해양 생물 연구소",i,BuildingKind::Lab);
        building(d,101,40,19,17,5.8f,"동부 기계 공장",i,BuildingKind::Workshop);
        building(d,16,82,10,13,3.3f,"잠수사 공동 숙소",i,BuildingKind::Home);
        building(d,39,91,15,15,4.3f,"격리 진료소",i,BuildingKind::Clinic);
        building(d,111,78,17,16,3.8f,"식료품 보관소",i,BuildingKind::Market);
        building(d,12,120,11,11,2.8f,"급수 펌프동",i,BuildingKind::Utility);
        building(d,59,126,12,12,2.6f,"변전 부속동",i,BuildingKind::Utility);
        building(d,126,131,11,11,2.8f,"정비 창고",i,BuildingKind::Utility);
        building(d,130,13,18,16,4.3f,"북동 주택가",i,BuildingKind::Home);
        building(d,138,54,12,19,4.8f,"침수 창고",i,BuildingKind::Workshop);
        building(d,93,119,17,14,4.6f,"관측소 별관",i,BuildingKind::Lab);
        building(d,17,140,9,11,3.5f,"남서쪽 빈집",i,BuildingKind::Home);
        building(d,120,102,17,17,4.2f,"폐쇄 진료소",i,BuildingKind::Clinic);
        for(int house=0;house<static_cast<int>(d.buildings.size());++house)furnish(d,house,i);
        d.drops={{{12,22},Knife},{{14,22},WorkJacket}};
        // Park furniture and abandoned vehicles form recognizable landmarks; all solid props join collision.
        d.props={{30,25,3.5f,1.5f,1.5f,5},{4,34,1.5f,2,2,6},{4,37,1.5f,2,2,6},
            {48,36,2.8f,1.5f,1.35f,8},{96,28,3.1f,1.5f,1.25f,8},
            {72,96,2.8f,1.5f,1.2f,8},{114,70,3.2f,1.5f,1.3f,8},{37,112,2.8f,1.5f,1.1f,8},
            {58,62,1.1f,1.1f,2.8f,9},{88,60,1.1f,1.1f,3.1f,9},{57,88,1.1f,1.1f,2.9f,9},{90,87,1.1f,1.1f,3.2f,9},
            {63,66,2.1f,.6f,.8f,10},{85,84,2.1f,.6f,.8f,10},{70,86,2.1f,.6f,.8f,10},
            {74,76,2.2f,2.2f,.65f,11},{5,115,.25f,10,1.3f,7}};
        // Sparse sea-grown trees leave streets, doors and mission markers clear.
        auto scatter=[](unsigned int value){value^=value>>16;value*=0x7feb352du;value^=value>>15;value*=0x846ca68bu;return value^(value>>16);};
        for(int n=0;n<150;++n){float x=5.f+float(scatter(unsigned(n)+17u)%148),z=5.f+float(scatter(unsigned(n)+1091u)%148);
            if(onVillageRoad(x,z,5)||x>53&&x<96&&z>53&&z<96)continue;
            bool near=false;for(const auto& b:d.buildings)if(x>b.x-3&&x<b.x+b.w+3&&z>b.z-3&&z<b.z+b.d+5){near=true;break;}
            for(const auto& relay:districts)if(distance({x,z},relay.relay)<4)near=true;
            if(distance({x,z},SHELTER)<5)near=true;
            for(const auto& p:d.props)if(x>p.x-2&&x<p.x+p.w+2&&z>p.z-2&&z<p.z+p.d+2){near=true;break;}
            if(!near)d.props.push_back({x,z,.9f,.9f,2.2f+float(n%5)*.35f,9});}
        const Vec groves[]={{18,111},{132,120},{137,35},{23,75},{77,143}};
        for(int n=0;n<350;++n){int cluster=n%5,k=n/5;
            float x=groves[cluster].x+float(scatter(unsigned(k)+unsigned(cluster)*701u)%45)-22;
            float z=groves[cluster].z+float(scatter(unsigned(k)+unsigned(cluster)*701u+1531u)%45)-22;
            if(x<4||z<4||x>WORLD_SIZE-5||z>WORLD_SIZE-5||onVillageRoad(x,z,4)||x>53&&x<97&&z>54&&z<98)continue;
            bool near=false;for(const auto& b:d.buildings)if(x>b.x-2.5f&&x<b.x+b.w+2.5f&&z>b.z-2.5f&&z<b.z+b.d+4){near=true;break;}
            for(const auto& relay:districts)if(distance({x,z},relay.relay)<4)near=true;
            for(const auto& p:d.props)if(x>p.x-1.4f&&x<p.x+p.w+1.4f&&z>p.z-1.4f&&z<p.z+p.d+1.4f){near=true;break;}
            if(!near)d.props.push_back({x,z,.85f,.85f,2.4f+float(k%6)*.3f,9});}
        for(const auto& prop:d.props)d.walls.push_back(prop);
        // Only outdoor salvage is loose; indoor items live in furniture, including empty containers.
        d.caches={{{18.5f,23},Scrap,2},{{45,34},Battery,1},{{8,23},Air,1},{{54,72},Food,1},
            {{92,31},Scrap,2},{{115,73},Battery,1},{{71,110},Scrap,2},{{126,122},Air,1}};
        for(int j=0;j<36;++j) {
            Vec p{24.f+static_cast<float>((j*17)%128),23.f+static_cast<float>((j*31)%127)};
            if(j<8)p={24.f+static_cast<float>(j*6),19.f+static_cast<float>(j%3)};
            d.creatures.push_back({p,p,p,75.f+20*(j%2),0,0,j%2,(j/2+i)%4});
        }
    }
    say("물자를 모아 각 중계기를 고철 3개로 수리한 뒤 대피소로 돌아오세요.");
}
bool World::blocked(int area, Vec p, float r) const {
    if(p.x<r+.5f||p.z<r+.5f||p.x>SIZE-.5f-r||p.z>SIZE-.5f-r)return true;
    for(const auto& b:districts[area].walls)
        if(p.x>b.x-r&&p.x<b.x+b.w+r&&p.z>b.z-r&&p.z<b.z+b.d+r)return true;
    return false;
}
void World::move(Vec& p, Vec delta, float r) {
    // Axis-separated movement supports sliding along walls and cannot tunnel at the fixed update cap.
    if(!blocked(district,{p.x+delta.x,p.z},r))p.x+=delta.x;
    if(!blocked(district,{p.x,p.z+delta.z},r))p.z+=delta.z;
}
bool World::visible(Vec a, Vec b) const {
    const int n=std::max(1,static_cast<int>(distance(a,b)/.12f));
    for(int i=1;i<n;++i) {float t=static_cast<float>(i)/n; if(blocked(district,{a.x+(b.x-a.x)*t,a.z+(b.z-a.z)*t},.02f))return false;}
    return true;
}
namespace {
int buildingAt(const District& district, Vec p) {
    for(std::size_t i=0;i<district.buildings.size();++i) {
        const auto& b=district.buildings[i];
        if(p.x>b.x+.25f&&p.x<b.x+b.w-.25f&&p.z>b.z+.25f&&p.z<b.z+b.d-.25f)return static_cast<int>(i);
    }
    return -1;
}
bool clearRoute(const World& world, Vec from, Vec to) {
    const int count=std::max(1,static_cast<int>(distance(from,to)/.2f));
    for(int i=1;i<=count;++i) {
        float t=static_cast<float>(i)/count;
        if(world.blocked(world.district,{from.x+(to.x-from.x)*t,from.z+(to.z-from.z)*t},.3f))return false;
    }
    return true;
}
std::vector<Vec> findPath(const World& world, Vec start, Vec goal) {
    constexpr int N=WORLD_SIZE, COUNT=N*N;
    auto point=[N](int id)->Vec{return {static_cast<float>(id%N)+.5f,static_cast<float>(id/N)+.5f};};
    auto nearest=[&](Vec p)->int {
        int x=std::max(0,std::min(N-1,static_cast<int>(p.x))),z=std::max(0,std::min(N-1,static_cast<int>(p.z)));
        int best=-1;float bestDistance=1e9f;
        for(int dz=-3;dz<=3;++dz)for(int dx=-3;dx<=3;++dx){int xx=x+dx,zz=z+dz;
            if(xx<0||xx>=N||zz<0||zz>=N)continue;
            Vec candidate{xx+.5f,zz+.5f};float d=distance(candidate,p);
            if(d<bestDistance&&!world.blocked(world.district,candidate,.3f)){best=zz*N+xx;bestDistance=d;}
        }
        return best;
    };
    int source=nearest(start),destination=nearest(goal);
    if(source<0||destination<0)return {};
    struct Node { float priority; int id; bool operator<(const Node& other) const{return priority>other.priority;} };
    std::priority_queue<Node> open;
    std::vector<float> cost(COUNT,1e9f);
    std::vector<int> parent(COUNT,-1);
    cost[source]=0;open.push({distance(point(source),point(destination)),source});
    const int dx[]={1,-1,0,0,1,1,-1,-1},dz[]={0,0,1,-1,1,-1,1,-1};
    while(!open.empty()) {
        Node node=open.top();open.pop();int id=node.id;
        if(node.priority>cost[id]+distance(point(id),point(destination))+.001f)continue;
        if(id==destination)break;
        int x=id%N,z=id/N;
        for(int k=0;k<8;++k){int xx=x+dx[k],zz=z+dz[k];if(xx<0||xx>=N||zz<0||zz>=N)continue;
            Vec next{xx+.5f,zz+.5f};
            if(world.blocked(world.district,next,.3f))continue;
            if(k>=4&&(world.blocked(world.district,{xx+.5f,z+.5f},.3f)||world.blocked(world.district,{x+.5f,zz+.5f},.3f)))continue;
            float newCost=cost[id]+(k>=4?1.414214f:1.f);int nextId=zz*N+xx;
            if(newCost>=cost[nextId])continue;
            cost[nextId]=newCost;parent[nextId]=id;
            open.push({newCost+distance(next,point(destination)),nextId});
        }
    }
    if(source!=destination&&parent[destination]<0)return {};
    std::vector<Vec> path;
    for(int id=destination;id!=source;id=parent[id])path.push_back(point(id));
    std::reverse(path.begin(),path.end());
    return path;
}
}
int World::repairedCount() const {int n=0;for(const auto& d:districts)if(d.repaired)++n;return n;}
int World::nearbyFurniture() const {
    int found=-1;float nearest=1.65f;const auto& all=districts[district].furniture;
    for(size_t i=0;i<all.size();++i){const auto& f=all[i];float dist=distance(player,f.access);
        if(f.searchable()&&dist<nearest&&visible(player,f.access)){found=static_cast<int>(i);nearest=dist;}}
    return found;
}
std::string World::prompt() const {
    if(district==0&&distance(player,SHELTER)<2)return repairedCount()==3?"E / 구조 신호 보내기":"E / 대피소: 산소·배터리 보충";
    const auto& d=districts[district];
    for(const auto& relay:districts)if(distance(player,relay.relay)<2)return relay.repaired?"중계기 가동 중":"E / 중계기 수리 [고철 3개]";
    for(const auto& drop:d.drops)if(!drop.taken&&distance(player,drop.p)<1.7f&&visible(player,drop.p))return std::string("E / 장비 줍기: ")+gearInfo(drop.gear).name;
    int nearby=nearbyFurniture();
    if(nearby>=0){const auto& f=d.furniture[nearby];return std::string(f.searched?"조사 완료 / ":"E / 조사하기: ")+f.name();}
    for(const auto& c:d.caches)if(!c.taken&&distance(player,c.p)<1.7f&&visible(player,c.p))return std::string("E / 줍기: ")+itemInfo(c.item).name;
    return "";
}
void World::interact() {
    if(mode!=Mode::Playing)return;
    if(district==0&&distance(player,SHELTER)<2) {
        if(repairedCount()==3){mode=Mode::Won;return;}
        oxygen=battery=100;say("대피소 압축기 가동. 산소와 배터리를 보충했습니다.");return;
    }
    auto& d=districts[district];
    for(auto& relay:districts)if(distance(player,relay.relay)<2) {
        if(relay.repaired){say("이미 가동 중인 중계기입니다.");return;}
        if(bag[Scrap]<3){say("고철 3개가 필요합니다. 실내 수납 가구와 거리의 잔해를 조사하세요.");return;}
        bag[Scrap]-=3;relay.repaired=true;say("중계기 복구 완료. 3곳을 모두 수리하고 대피소에서 구조를 요청하세요.");return;
    }
    for(auto& drop:d.drops)if(!drop.taken&&distance(player,drop.p)<1.7f&&visible(player,drop.p)){++gearBag[drop.gear];drop.taken=true;say(std::string("장비 획득: ")+gearInfo(drop.gear).name+" / Tab에서 장착");return;}
    int nearby=nearbyFurniture();
    if(nearby>=0){auto& f=d.furniture[nearby];
        if(f.searched){say(std::string(f.name())+": 이미 조사한 곳입니다.");return;}
        f.searched=true;noise=2;
        if(f.contents.empty()&&f.equipment.empty()){say(std::string(f.name())+": 쓸 만한 물자가 없습니다.");return;}
        std::string result=std::string(f.name())+"에서 발견: ";
        for(const auto& loot:f.contents){bag[loot.item]+=loot.count;result+=std::string(itemInfo(loot.item).name)+" "+std::to_string(loot.count)+"개  ";}
        for(int gear:f.equipment){++gearBag[gear];result+=std::string(gearInfo(gear).name)+" / Tab 장착  ";}
        f.equipment.clear();f.contents.clear();say(result);return;
    }
    for(auto& c:d.caches)if(!c.taken&&distance(player,c.p)<1.7f&&visible(player,c.p)) {
        bag[c.item]+=c.count;c.taken=true;noise=2;say(std::string("획득: ")+itemInfo(c.item).name+" "+std::to_string(c.count)+"개");return;
    }
    say("상호작용할 대상이 없습니다. 수납 가구·물자·중계기에 접근하세요.");
}
void World::consume(Item item) {
    if(mode!=Mode::Playing&&mode!=Mode::Inventory)return;
    float* value=nullptr;
    if(item==Air)value=&oxygen; if(item==Food)value=&hunger;
    if(item==Medicine)value=&health; if(item==Battery)value=&battery;
    if(!value||bag[item]<=0){say("해당 물자가 없습니다.");return;}
    if(*value>=100){say("이미 가득 찼습니다. 물자는 사용하지 않았습니다.");return;}
    --bag[item];*value=clamp(*value+(item==Medicine?45.f:60.f));say("물자를 사용했습니다.");
}
void World::aimAt(Vec target) {
    mouseAiming=true;
    float d=distance(player,target);
    // Keep the last valid direction while the cursor crosses the player's feet.
    if(d>.4f)facing={(target.x-player.x)/d,(target.z-player.z)/d};
}
void World::attack(bool ranged) {
    if(mode!=Mode::Playing||cooldown>0)return;
    if(ranged&&equipped[RangedSlot]<0){say("원거리 무기를 먼저 장착하세요.");return;}
    if(ranged&&bag[Harpoon]<=0){say("작살이 없습니다. 스페이스 키로 근접 공격하세요.");return;}
    if(!ranged&&stamina<18){say("공격할 기력이 부족합니다. 잠시 쉬세요.");return;}
    if(ranged)--bag[Harpoon];else stamina-=18;
    cooldown=ranged?.8f:.6f;attackDuration=ranged?.5f:.45f;attackFx=attackDuration;noise=ranged?4.f:1.5f;
    attackKind=ranged?AttackKind::Harpoon:AttackKind::Melee;
    attackOrigin=player;attackDirection=facing;attackHit=false;
    Creature* hit=nullptr;float nearest=ranged?10.f:MELEE_REACH+.7f;
    for(auto& c:districts[district].creatures) {
        float d=distance(player,c.p);float dot=((c.p.x-player.x)*facing.x+(c.p.z-player.z)*facing.z)/std::max(.01f,d);
        bool inReach=d<10.f&&dot>.94f;
        if(!ranged){
            // Distance from the creature's body to the same sector drawn by the swing effect.
            float forward=(c.p.x-player.x)*facing.x+(c.p.z-player.z)*facing.z;
            float sideways=std::abs((c.p.x-player.x)*facing.z-(c.p.z-player.z)*facing.x);
            float angle=std::atan2(sideways,forward),gap=std::max(0.f,d-MELEE_REACH);
            if(angle>MELEE_HALF_ANGLE){
                float ax=std::cos(MELEE_HALF_ANGLE),az=std::sin(MELEE_HALF_ANGLE);
                float along=std::max(0.f,std::min(MELEE_REACH,forward*ax+sideways*az));
                gap=std::hypot(forward-ax*along,sideways-az*along);
            }
            inReach=forward>=0&&gap<=(c.kind?.62f:.32f);
        }
        if(c.health>0&&d<nearest&&inReach&&visible(player,c.p)){hit=&c;nearest=d;}
    }
    // Capture the actual strike/shot endpoint once; effects do not follow later movement or aim.
    attackEnd=attackOrigin;
    for(float step=.1f;step<=nearest;step+=.1f){Vec p{player.x+facing.x*step,player.z+facing.z*step};if(blocked(district,p,.02f))break;attackEnd=p;}
    if(hit){attackHit=true;attackEnd=hit->p;hit->health-=static_cast<float>(damage(ranged));hit->memory=5;hit->target=player;if(hit->health<=0){++kills;districts[district].drops.push_back({hit->p,(kills-1+district*5)%GearCount});say("괴물 처치 / 떨어진 장비를 E로 주우세요.");}}
}
void World::update(float dt, Vec input, bool run) {
    if(mode!=Mode::Playing)return;
    dt=std::min(.05f,std::max(0.f,dt));time+=dt;
    cooldown=std::max(0.f,cooldown-dt);hurt=std::max(0.f,hurt-dt);noise=std::max(0.f,noise-dt);
    attackFx=std::max(0.f,attackFx-dt);messageTime=std::max(0.f,messageTime-dt);
    const float length=std::hypot(input.x,input.z);moving=length>0;
    sprint=run&&!crouch&&stamina>5&&moving;
    if(moving) {
        input.x/=length;input.z/=length;
        // Screen-relative WASD under the 45-degree isometric camera.
        Vec direction{(input.x+input.z)*.7071068f,(input.z-input.x)*.7071068f};
        if(!mouseAiming)facing=direction;
        float speed=crouch?1.6f:(sprint?4.5f:2.8f);
        move(player,{direction.x*speed*dt,direction.z*speed*dt});
    }
    const int currentBuilding=buildingAt(districts[district],player);
    if(currentBuilding!=playerBuilding) {
        for(auto& c:districts[district].creatures) {
            c.indoorPursuitBuilding=(currentBuilding>=0&&playerBuilding<0&&c.memory>0)?currentBuilding:-1;
            if(c.indoorPursuitBuilding>=0)c.target=player;
        }
        playerBuilding=currentBuilding;
    }
    stamina=clamp(stamina+dt*(sprint?-17.f:11.f));
    if(invincible)oxygen=hunger=100;
    else{oxygen=clamp(oxygen-dt*(sprint?.55f:.20f));hunger=clamp(hunger-dt*.075f);}
    if(lamp){battery=clamp(battery-dt*.13f);if(battery<=0)lamp=false;}
    if(!invincible){if(oxygen<=0)health=clamp(health-dt*9);if(hunger<=0)health=clamp(health-dt*2);}
    bool safe=district==0&&distance(player,SHELTER)<2.6f;
    for(auto& c:districts[district].creatures) {
        if(c.health<=0)continue;
        c.bite=std::max(0.f,c.bite-dt);float d=distance(c.p,player);
        if(d>CHASE_BREAK_DISTANCE&&(c.memory>0||c.searchTime>0)) {
            c.memory=c.searchTime=0;
            c.indoorPursuitBuilding=-1;
            c.path.clear();c.pathIndex=0;c.repath=0;
        }
        float hearing=sprint?11.f:(crouch?2.2f:5.f);if(noise>0)hearing=14.f;
        float sight=lamp?10.f:4.f;
        bool canDetect=currentBuilding<0||c.indoorPursuitBuilding==currentBuilding;
        bool detected=!safe&&canDetect&&((d<sight&&visible(c.p,player))||(d<hearing&&(moving||noise>0)));
        if(detected){c.memory=5;c.target=player;c.searchTime=0;}
        else {
            float previous=c.memory;c.memory=std::max(0.f,c.memory-dt);
            if(previous>0&&c.memory<=0){c.searchTime=4;c.searchAnchor=c.target;c.indoorPursuitBuilding=-1;}
        }
        if(c.memory<=0)c.searchTime=std::max(0.f,c.searchTime-dt);
        Vec goal=c.memory>0?c.target:(c.searchTime>0?
            Vec{c.searchAnchor.x+std::sin(time*2.f+c.home.x)*1.8f,c.searchAnchor.z+std::cos(time*2.f+c.home.z)*1.8f}:
            Vec{c.home.x+std::sin(time*.24f+c.home.z)*2,c.home.z+std::cos(time*.21f+c.home.x)*2});
        float step=dt*(c.memory>0?(c.kind==0?2.2f:1.65f):(c.searchTime>0?1.1f:.65f));
        Vec waypoint=goal;
        if(!clearRoute(*this,c.p,goal)) {
            c.repath-=dt;
            if(c.repath<=0||distance(c.pathGoal,goal)>1.25f||c.pathIndex>=c.path.size()) {
                c.path=findPath(*this,c.p,goal);c.pathIndex=0;c.pathGoal=goal;c.repath=.7f;
            }
            while(c.pathIndex<c.path.size()&&distance(c.p,c.path[c.pathIndex])<.38f)++c.pathIndex;
            if(c.pathIndex<c.path.size())waypoint=c.path[c.pathIndex];
        } else {c.path.clear();c.pathIndex=0;c.repath=0;}
        float gd=distance(c.p,waypoint);
        if(gd>.15f) {
            Vec v{(waypoint.x-c.p.x)/gd*std::min(step,gd),(waypoint.z-c.p.z)/gd*std::min(step,gd)};
            move(c.p,v,.3f);
        }
        if(!safe&&d<1.1f&&c.bite<=0&&visible(c.p,player)){if(!invincible){health=clamp(health-(c.kind==0?9.f:15.f)*(1-defense()/100.f));hurt=.3f;}c.bite=1.3f;}
    }
    if(health<=0&&!invincible)mode=Mode::Dead;
}
std::string World::snapshot() const {
    std::ostringstream s;
    s<<"{\"type\":\"world_snapshot\",\"world\":{\"id\":\"nereid-survival\",\"name\":\"Nereid / Drowned Colony\",\"status\":\""<<(health<25?"critical":"healthy")
     <<"\",\"active_stage_id\":\"nereid-village\",\"game_state\":\""<<(mode==Mode::Playing?"playing":"paused")<<"\",\"player\":{\"oxygen\":"<<int(oxygen)<<",\"power\":"<<int(battery)<<",\"hull\":"<<int(health)<<",\"collected_logs\":"<<repairedCount()<<"},\"stages\":[";
    s<<"{\"id\":\"nereid-village\",\"name\":\""<<districts[0].name<<"\",\"status\":\"healthy\",\"npcs\":[],\"mobs\":[";
    for(size_t j=0;j<districts[0].creatures.size();++j){if(j)s<<",";const auto& c=districts[0].creatures[j];s<<"{\"id\":\"creature-"<<j<<"\",\"name\":\""<<(c.kind?"심해 기어다니는 자":"침수 추적자")<<"\",\"status\":\""<<(c.health<=0?"neutralized":(c.memory>0?"hunting":"roaming"))<<"\"}";}s<<"]}";
    s<<"],\"villages\":[{\"id\":\"nereid\",\"name\":\"Abandoned Nereid Colony\",\"status\":\"warning\",\"npcs\":[]}]}}";return s.str();
}
int RunTests() {
    int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<"\n";if(!ok)++failures;};
    World w;w.reset();w.mode=Mode::Playing;
    check(w.districts.size()==3&&w.bag[Air]==2,"initial survival state");
    check(w.blocked(0,{9,10})&&!w.blocked(0,{15,17}),"solid wall and open doorway");
    check(w.blocked(0,{-1,80})&&w.blocked(0,{WORLD_SIZE+1.f,80}),"outer sea remains impassable");
    check(!w.visible({8,10},{11,10}),"walls block sight and attacks");
    w.player={8,23};w.interact();int air=w.bag[Air];w.interact();check(air==3&&w.bag[Air]==3,"loot cannot duplicate");
    w.oxygen=40;w.consume(Air);check(w.oxygen==100&&w.bag[Air]==2,"consumable and clamp");
    w.consume(Air);check(w.bag[Air]==2,"full resource preserves item");
    w.player=w.districts[0].relay;w.bag[Scrap]=2;w.interact();check(!w.districts[0].repaired,"repair cost enforced");
    w.bag[Scrap]=9;w.interact();check(w.districts[0].repaired&&w.bag[Scrap]==6,"relay repair");
    w.player={WORLD_SIZE-1.6f,21};w.interact();check(w.district==0,"world edge has no district teleport");
    w.player={1.6f,21};w.interact();check(w.district==0&&w.districts[0].caches[2].taken,"loot remains in the continuous world");
    w.player={6,21};w.oxygen=5;w.interact();check(w.oxygen==100&&w.mode==Mode::Playing,"shelter refill and rescue gate");
    w.mode=Mode::Paused;w.update(.05f,{1,0},false);check(w.oxygen==100&&w.player.x==6,"pause freezes simulation");
    w.mode=Mode::Playing;w.player={19,21};w.facing={1,0};w.districts[0].creatures.clear();
    w.districts[0].creatures.push_back({{20,21},{20,21},{20,21},75,0,0,0});
    w.attack(true);check(w.kills==1&&w.bag[Harpoon]==7,"ranged combat and ammunition");
    w.cooldown=0;w.bag[Harpoon]=0;w.attack(true);check(w.bag[Harpoon]==0,"empty ammunition boundary");
    w.reset();w.mode=Mode::Playing;w.player={20,21};w.lamp=false;w.crouch=true;
    w.districts[0].creatures.clear();w.districts[0].creatures.push_back({{26,21},{26,21},{26,21},75,0,0,0});
    w.update(.05f,{0,0},false);check(w.districts[0].creatures[0].memory==0,"unlit stealth avoids detection");
    w.lamp=true;w.update(.05f,{0,0},false);check(w.districts[0].creatures[0].memory>0,"light attracts creatures");
    w.reset();w.mode=Mode::Playing;w.districts[0].creatures={{{15,20},{15,20},{15,20},75,0,0,0}};
    w.player={15,12};w.noise=2;w.update(.05f,{0,0},false);
    check(w.districts[0].creatures[0].memory==0,"indoor noise cannot start a new outdoor pursuit");
    w.reset();w.mode=Mode::Playing;w.districts[0].creatures={{{15,20},{15,20},{15,20},75,0,0,0}};
    w.player={15,18};w.update(.05f,{0,0},false);
    check(w.districts[0].creatures[0].memory>0,"creature detects player before entering house");
    w.player={15,16};w.update(.05f,{0,0},false);
    check(w.playerBuilding==0&&w.districts[0].creatures[0].indoorPursuitBuilding==0&&w.districts[0].creatures[0].target.z==16,"active pursuit follows player across doorway");
    w.player={11,10};w.noise=2;
    for(int frame=0;frame<180;++frame){w.noise=2;w.update(.05f,{0,0},false);}
    check(distance(w.districts[0].creatures[0].p,w.player)<2.f&&!w.blocked(0,w.districts[0].creatures[0].p,.3f),"pursuer routes through doorway and interior partitions");
    w.districts[0].creatures[0].p={15,20};w.districts[0].creatures[0].memory=.05f;w.noise=0;w.lamp=false;w.update(.05f,{0,0},false);
    check(w.districts[0].creatures[0].searchTime>0&&w.districts[0].creatures[0].indoorPursuitBuilding<0,"lost pursuit searches last known position");
    w.noise=2;w.update(.05f,{0,0},false);
    check(w.districts[0].creatures[0].memory==0,"lost pursuer cannot reacquire hidden indoor player");
    w.reset();w.mode=Mode::Playing;w.player={40,21};w.lamp=false;
    w.districts[0].creatures={{{22.5f,21},{22.5f,21},{40,21},75,3,0,0}};
    w.update(.05f,{0,0},false);
    check(w.districts[0].creatures[0].memory>0,"pursuit persists within break distance");
    w.player={42,21};w.update(.05f,{0,0},false);
    check(w.districts[0].creatures[0].memory==0&&w.districts[0].creatures[0].searchTime==0,"pursuit ends beyond 18 meters");
    w.reset();w.mode=Mode::Playing;w.player={11,10};w.playerBuilding=0;w.lamp=false;
    w.districts[0].creatures={{{30,10},{30,10},{11,10},75,3,0,0}};
    w.districts[0].creatures[0].indoorPursuitBuilding=0;
    w.update(.05f,{0,0},false);
    check(w.districts[0].creatures[0].memory==0&&w.districts[0].creatures[0].indoorPursuitBuilding<0,"distance also ends indoor pursuit");
    w.oxygen=0;w.health=.1f;w.update(.05f,{0,0},false);check(w.mode==Mode::Dead,"oxygen depletion causes death");
    w.reset();w.mode=Mode::Playing;w.health=12;w.oxygen=4;w.hunger=3;w.toggleInvincible();
    check(w.invincible&&w.health==100&&w.oxygen==100&&w.hunger==100,"invincibility restores vital resources");
    w.oxygen=w.hunger=0;w.districts[0].creatures={{{20.8f,21},{20.8f,21},{20.8f,21},75,0,0,0}};
    w.player={20,21};w.update(.05f,{0,0},false);
    check(w.mode==Mode::Playing&&w.health==100&&w.oxygen==100&&w.hunger==100&&w.hurt==0,"invincibility blocks creature and survival damage");
    w.toggleInvincible();check(!w.invincible,"invincibility toggles off");
    w.reset();w.mode=Mode::Playing;for(auto& d:w.districts)d.repaired=true;w.interact();check(w.mode==Mode::Won,"three relays unlock rescue");
    check(w.snapshot().find("nereid-village")!=std::string::npos,"monitor exposes one village stage");
    w.reset();w.mode=Mode::Playing;w.districts[0].creatures.clear();
    w.aimAt({30,21});
    for(int frame=0;frame<60;++frame)w.update(1.f/60,{0,1},false);
    check(w.facing.x==1&&w.facing.z==0,"movement never overwrites mouse facing");
    w.aimAt({w.player.x,w.player.z+5});
    check(w.facing.x==0&&w.facing.z==1,"aim changes while stationary");
    w.aimAt(w.player);check(w.facing.z==1,"aim dead zone preserves valid heading");
    w.attack(false);Vec locked=w.attackDirection;Vec origin=w.attackOrigin;
    check(w.attackKind==AttackKind::Melee&&w.attackFx==.45f&&w.stamina==82,"melee animation starts with stamina cost");
    w.aimAt({w.player.x+5,w.player.z});w.update(.05f,{1,0},false);
    check(distance(w.attackDirection,locked)==0&&distance(w.attackOrigin,origin)==0,"attack pose and trail retain original direction");
    float fx=w.attackFx;w.mode=Mode::Paused;w.update(.05f,{0,0},false);
    check(w.attackFx==fx,"pause freezes attack animation");w.mode=Mode::Playing;
    for(int frame=0;frame<20;++frame)w.update(.05f,{0,0},false);
    check(w.attackFx==0&&w.cooldown==0,"attack recovers to idle");
    w.player={8,10};w.facing={1,0};w.attack(true);
    check(w.attackKind==AttackKind::Harpoon&&w.attackFx==.5f&&w.attackEnd.x<9,"harpoon effect stops at wall");
    w.cooldown=0;w.attackFx=0;w.bag[Harpoon]=0;w.attack(true);
    check(w.attackFx==0,"empty weapon does not animate a false shot");
    w.stamina=0;w.attack(false);check(w.attackFx==0,"exhaustion does not animate a false melee attack");
    w.reset();w.mode=Mode::Playing;
    auto storage=[&](FurnitureKind kind,int house)->Furniture& {
        for(auto& f:w.districts[0].furniture)if(f.kind==kind&&f.building==house)return f;
        throw std::runtime_error("Missing test container");
    };
    w.player=w.districts[0].furniture[0].access;w.interact();
    check(w.bag[Air]==3&&w.districts[0].furniture[0].searched&&w.districts[0].furniture[0].contents.empty(),"shelf transfers its supplies once");
    w.interact();check(w.bag[Air]==3,"searched furniture cannot duplicate loot");
    w.player=storage(FurnitureKind::Wardrobe,0).access;auto beforeEmpty=w.bag;w.interact();
    check(w.bag==beforeEmpty&&storage(FurnitureKind::Wardrobe,0).searched,"empty wardrobe is searchable without rewards");
    w.player={WORLD_SIZE-1.6f,21};w.interact();w.player={1.6f,21};w.interact();
    check(w.district==0&&w.districts[0].furniture[0].searched&&storage(FurnitureKind::Wardrobe,0).searched,"furniture search state persists across village");
    w.player={8,10};check(w.nearbyFurniture()==-1,"cannot search furniture through exterior wall");
    w.player=storage(FurnitureKind::Fridge,0).access;w.interact();check(w.bag[Food]==4,"fridge yields food");
    w.player=storage(FurnitureKind::Drawers,1).access;w.interact();check(w.bag[Medicine]==2,"medical drawers yield medicine");
    w.player=storage(FurnitureKind::Shelf,3).access;int scrapBefore=w.bag[Scrap],batteryBefore=w.bag[Battery];w.interact();
    check(w.bag[Scrap]==scrapBefore+3&&w.bag[Battery]==batteryBefore+1,"container transfers multiple item types");
    w.reset();check(!w.districts[0].furniture[0].searched&&w.districts[0].furniture[0].contents.size()==1,"new game restores furniture contents");
    auto meleeProbe=[&](Vec target,int kind=0){
        w.reset();w.mode=Mode::Playing;w.player={20,21};w.facing={1,0};
        auto& mobs=w.districts[0].creatures;mobs.clear();mobs.push_back({target,target,target,75,0,0,kind});
        w.attack(false);return mobs[0].health;
    };
    check(meleeProbe({22.3f,21})==35,"melee reaches visible swing outer edge");
    check(meleeProbe({22.55f,21})==35,"melee hits body overlapping swing edge");
    check(meleeProbe({22.8f,21},1)==35,"melee accounts for wider crawler body");
    check(meleeProbe({23.f,21})==75,"melee misses beyond body and swing reach");
    check(meleeProbe({20+2.3f*std::cos(1.1f),21+2.3f*std::sin(1.1f)})==35,"melee hits body overlapping sector side");
    check(meleeProbe({20,23})==75&&meleeProbe({18.5f,21})==75,"melee excludes sides outside arc and rear");
    w.player={8,10};w.facing={1,0};w.cooldown=0;
    w.districts[0].creatures={{{10,10},{10,10},{10,10},75,0,0,0}};w.attack(false);
    check(w.districts[0].creatures[0].health==75,"expanded melee cannot pass through walls");
    w.reset();bool variations=true;
    {bool seen[2][4]={};for(const auto& c:w.districts[0].creatures)seen[c.kind][c.variant]=true;
        for(int kind=0;kind<2;++kind)for(int v=0;v<4;++v)variations=variations&&seen[kind][v];}
    check(variations,"both creature families spawn all four stable variants");
    w.reset();w.mode=Mode::Inventory;
    w.equip(Axe);check(w.equipped[MeleeSlot]==Pipe,"unowned gear cannot be equipped");
    w.gearBag.fill(1);w.equip(Axe);w.equip(HeavySpeargun);
    check(w.damage(false)==62&&w.damage(true)==115,"weapons have independent damage and slots");
    w.equip(ArmorVest);w.equip(ReinforcedPants);w.equip(ScoutHelmet);w.equip(CombatGloves);
    check(w.defense()==34&&w.attackBonus()==13&&w.damage(false)==75,"clothing bonuses stack across four slots");
    w.equip(WorkJacket);check(w.equipped[TopSlot]==WorkJacket&&w.gearBag[ArmorVest]==1&&w.defense()==24,"slot replacement retains previous gear without stacking");
    w.unequip(HatSlot);check(w.equipped[TopSlot]==WorkJacket&&w.equipped[HatSlot]==-1&&w.attackBonus()==10,"individual clothing slots can be unequipped");
    w.unequip(MeleeSlot);check(w.damage(false)==28,"unequipped melee uses fists plus clothing bonus");
    w.unequip(RangedSlot);w.mode=Mode::Playing;int ammo=w.bag[Harpoon];w.attack(true);
    check(w.bag[Harpoon]==ammo&&w.attackFx==0,"no ranged weapon prevents firing and ammo use");
    w.reset();w.mode=Mode::Playing;w.player={12,22};w.interact();w.interact();
    check(w.gearBag[Knife]==1&&w.districts[0].drops[0].taken,"ground equipment pickup cannot duplicate");
    w.equip(Knife);w.player={WORLD_SIZE-1.6f,21};w.interact();w.player={1.6f,21};w.interact();
    check(w.equipped[MeleeSlot]==Knife&&w.gearBag[Knife]==1&&w.districts[0].drops[0].taken,"equipment and pickup state persist across village");
    w.reset();w.mode=Mode::Playing;auto& locker=storage(FurnitureKind::Wardrobe,1);int foundGear=locker.equipment[0];
    w.player=locker.access;w.interact();w.interact();check(w.gearBag[foundGear]==1&&locker.equipment.empty(),"furniture equipment loot transfers only once");
    w.reset();w.mode=Mode::Playing;w.player={20,21};w.facing={1,0};w.gearBag[Axe]=1;w.equip(Axe);
    w.districts[0].creatures={{{22,21},{22,21},{22,21},100,0,0,0}};w.attack(false);
    check(w.districts[0].creatures[0].health==38,"equipped weapon damage is applied to combat");
    w.cooldown=0;w.attack(false);size_t drops=w.districts[0].drops.size();w.cooldown=0;w.attack(false);
    check(drops==3&&w.districts[0].drops.size()==drops&&w.kills==1,"killing drops one equipment item and corpses cannot duplicate it");
    w.player={22,21};w.interact();check(w.gearBag[Knife]==1,"monster equipment drop can be picked up");
    w.reset();w.mode=Mode::Playing;w.player={20,21};w.gearBag[ArmorVest]=1;w.equip(ArmorVest);
    w.districts[0].creatures={{{20.8f,21},{20.8f,21},{20.8f,21},75,0,0,0}};w.update(.01f,{0,0},false);
    check(std::abs(w.health-(100-9*.84f))<.001f,"clothing defense reduces actual monster damage");
    w.reset();check(w.gearBag[Axe]==0&&w.equipped[TopSlot]==-1&&w.equipped[MeleeSlot]==Pipe,"new game resets gear and restores starter weapons");
    bool sides[4]={},allFourRooms=true,largeHaveMore=true,sawFour=false,sawSix=false,clearEntrances=true;
    const auto& village=w.districts[0];
    for(const auto& b:village.buildings){
        sides[static_cast<int>(b.entrance)]=true;
        allFourRooms=allFourRooms&&b.rooms.size()>=4;
        bool large=b.d>=14&&(b.w>=15||b.d>=17);
        if(large)largeHaveMore=largeHaveMore&&b.rooms.size()>4;
        sawFour=sawFour||b.rooms.size()==4;sawSix=sawSix||b.rooms.size()==6;
        Vec outer{},inner{};
        switch(b.entrance){
        case DoorSide::South:outer={b.doorCenter,b.z+b.d+.65f};inner={b.doorCenter,b.z+b.d-.65f};break;
        case DoorSide::North:outer={b.doorCenter,b.z-.65f};inner={b.doorCenter,b.z+.65f};break;
        case DoorSide::West:outer={b.x-.65f,b.doorCenter};inner={b.x+.65f,b.doorCenter};break;
        case DoorSide::East:outer={b.x+b.w+.65f,b.doorCenter};inner={b.x+b.w-.65f,b.doorCenter};break;}
        bool clear=!w.blocked(0,outer)&&!w.blocked(0,inner);
        if(!clear)std::cout<<"Blocked exterior doorway: "<<b.name<<" side="<<static_cast<int>(b.entrance)
            <<" outer="<<outer.x<<","<<outer.z<<" inner="<<inner.x<<","<<inner.z<<"\n";
        clearEntrances=clearEntrances&&clear;
    }
    check(sides[static_cast<int>(DoorSide::South)]&&sides[static_cast<int>(DoorSide::East)]&&
        !sides[static_cast<int>(DoorSide::North)]&&!sides[static_cast<int>(DoorSide::West)],
        "entrances use only camera-visible south and east walls");
    check(allFourRooms&&largeHaveMore&&sawFour&&sawSix,"small buildings have four rooms and larger buildings have six");
    check(clearEntrances,"every exterior doorway is clear on both sides");
    // Flood-fill the actual collision map: supplies, all relays and rooms must be reachable on foot.
    for(int area=0;area<1;++area) {
        constexpr int GRID=WORLD_SIZE*2;bool visited[GRID][GRID]={};std::queue<std::pair<int,int>> queue;
        queue.push({12,42});visited[12][42]=true;
        while(!queue.empty()) {
            auto p=queue.front();queue.pop();const int dx[]={1,-1,0,0},dz[]={0,0,1,-1};
            for(int k=0;k<4;++k){int x=p.first+dx[k],z=p.second+dz[k];
                if(x<0||z<0||x>=GRID||z>=GRID||visited[x][z]||w.blocked(area,{x*.5f,z*.5f}))continue;
                visited[x][z]=true;queue.push({x,z});}
        }
        auto reachable=[&](Vec p){int x=static_cast<int>(p.x*2),z=static_cast<int>(p.z*2);return visited[x][z];};
        bool ok=reachable({1.5f,21})&&reachable({WORLD_SIZE-1.5f,21});
        for(const auto& relay:w.districts)ok=ok&&reachable(relay.relay);
        for(const auto& c:w.districts[area].caches)ok=ok&&reachable(c.p);
        int scrap=0,empty=0;
        for(const auto& f:w.districts[area].furniture)if(f.searchable()){
            if(!reachable(f.access))std::cout<<"Unreachable furniture: district="<<area<<" house="<<f.building<<" kind="<<static_cast<int>(f.kind)<<" access="<<f.access.x<<","<<f.access.z<<"\n";
            ok=ok&&reachable(f.access);if(f.contents.empty())++empty;
            for(const auto& loot:f.contents)if(loot.item==Scrap)scrap+=loot.count;
        }
        bool rooms=true;
        for(const auto& b:w.districts[area].buildings)for(const auto& r:b.rooms)
            rooms=rooms&&reachable({r.bounds.x+r.bounds.w*.5f,r.bounds.z+r.bounds.d*.5f});
        check(rooms,"every room reachable from shelter");
        check(w.districts[area].buildings.size()==18,"scattered village buildings and annexes");
        check(ok,"all supplies and relays reachable across village");
        check(scrap>=9&&empty>0,"three relay repairs and empty containers");
    }
    return failures?1:0;
}
}
