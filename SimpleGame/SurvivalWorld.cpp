#include "stdafx.h"
#include "SurvivalWorld.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>
#include <queue>

namespace abyss
{
namespace {
const float SIZE = 42;
const Vec SHELTER{6,21}, WEST{1.6f,21}, EAST{40.4f,21};
float clamp(float v) { return std::max(0.f, std::min(100.f, v)); }
void building(District& d, float x, float z, float w, float depth, float h, const char* name, int style) {
    d.buildings.push_back({x,z,w,depth,h,name,style});
    // All houses have a 1.8 m opening in the south wall. Geometry and collision share these walls.
    d.walls.push_back({x,z,w,.22f,h,0});
    d.walls.push_back({x,z,.22f,depth,h,0});
    d.walls.push_back({x+w-.22f,z,.22f,depth,h,0});
    d.walls.push_back({x,z+depth-.22f,w*.5f-.9f,.22f,h,0});
    d.walls.push_back({x+w*.5f+.9f,z+depth-.22f,w*.5f-.9f,.22f,h,0});
}
void furnish(District& d,int house,int area) {
    const auto& b=d.buildings[house];float x=b.x,z=b.z,w=b.w,depth=b.d;
    auto add=[&](FurnitureKind kind,Box bounds,Vec access,std::vector<Loot> loot) {
        d.furniture.push_back({bounds,kind,access,house,loot,false});
        if(kind!=FurnitureKind::Rug)d.walls.push_back(bounds);
    };
    // Furnishings share their dimensions with collision. Access points are on the room side.
    add(FurnitureKind::Shelf,{x+.5f,z+.5f,1.8f,.7f,1.9f,1},{x+1.5f,z+2},
        house==0?std::vector<Loot>{{Air,1}}:(house==3?std::vector<Loot>{{Scrap,3},{Battery,1}}:std::vector<Loot>{}));
    add(FurnitureKind::Fridge,{x+w-1.5f,z+.5f,1,.9f,1.8f,1},{x+w-1,z+2},
        house==0||house==2?std::vector<Loot>{{Food,house==2?2:1}}:std::vector<Loot>{});
    add(FurnitureKind::Wardrobe,{x+.5f,z+2.6f,1.3f,.85f,2.1f,1},{x+1,z+4},
        house==4?std::vector<Loot>{{Harpoon,6}}:(house==2&&area==1?std::vector<Loot>{{Air,1}}:std::vector<Loot>{}));
    add(FurnitureKind::Drawers,{x+w-1.5f,z+2.6f,1,.8f,.95f,1},{x+w-1,z+4},
        house==1?std::vector<Loot>{{Medicine,1}}:(house==2?std::vector<Loot>{{Scrap,1}}:std::vector<Loot>{}));
    add(FurnitureKind::Bed,{x+.5f,z+depth-2.2f,1.5f,1.6f,.6f,2},{},{});
    add(FurnitureKind::Table,{x+w-2.6f,z+depth-2.4f,1.5f,.9f,.8f,2},{},{});
    add(FurnitureKind::Chair,{x+w-1.8f,z+depth-1.2f,.5f,.5f,.9f,2},{},{});
    add(FurnitureKind::Rug,{x+2,z+2.3f,w-4,2.8f,.02f,2},{},{});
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
bool Furniture::searchable() const {return kind==FurnitureKind::Shelf||kind==FurnitureKind::Drawers||kind==FurnitureKind::Wardrobe||kind==FurnitureKind::Fridge;}
const char* Furniture::name() const {
    switch(kind){case FurnitureKind::Shelf:return "선반";case FurnitureKind::Drawers:return "서랍장";case FurnitureKind::Wardrobe:return "옷장";case FurnitureKind::Fridge:return "냉장고";default:return "가구";}
}
float distance(Vec a, Vec b) { return std::hypot(a.x-b.x,a.z-b.z); }
void World::say(const std::string& s) { message=s; messageTime=4; }
void World::reset() {
    *this = World{};
    bag = {{2,2,1,1,2,8}};
    const char* names[]={"01 / 침수 거주구","02 / 소금 시장","03 / 옛 산업시설"};
    const char* subtitles[]={"네레이드 정착촌 / 수심 1,100m","버려진 상업구 / 수심 1,240m","압력 발전소 / 수심 1,480m"};
    for(int i=0;i<3;++i) {
        auto& d=districts[i]; d.name=names[i]; d.subtitle=subtitles[i]; d.relay={34,30};
        building(d,9,8,7,8,3.3f,"제7 거주동",i);
        building(d,22,7,9,9,4.1f,i==1?"소금 상점":"의료소",i);
        building(d,10,27,7,8,3.1f,"주택",i);
        building(d,23,27,7,7,3.7f,i==2?"제어실":"환승역",i);
        building(d,33,7,6,8,4.7f,"기록 보관소",i);
        for(int house=0;house<static_cast<int>(d.buildings.size());++house)furnish(d,house,i);
        // Only outdoor salvage is loose; indoor items live in furniture, including empty containers.
        d.caches={{{18.5f,23},Scrap,2},{{31.5f,18},Battery,1},{{8,23},Air,1},{{36,33},Food,1}};
        for(int j=0;j<5+i*2;++j) {
            Vec p{19.f+static_cast<float>((j*7)%19),18.f+static_cast<float>((j*5)%7)};
            d.creatures.push_back({p,p,p,75.f+20*(j%2),0,0,j%2});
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
int World::repairedCount() const {int n=0;for(const auto& d:districts)if(d.repaired)++n;return n;}
int World::nearbyFurniture() const {
    int found=-1;float nearest=1.65f;const auto& all=districts[district].furniture;
    for(size_t i=0;i<all.size();++i){const auto& f=all[i];float dist=distance(player,f.access);
        if(f.searchable()&&dist<nearest&&visible(player,f.access)){found=static_cast<int>(i);nearest=dist;}}
    return found;
}
std::string World::prompt() const {
    if(district==0&&distance(player,SHELTER)<2)return repairedCount()==3?"E / 구조 신호 보내기":"E / 대피소: 산소·배터리 보충";
    if(district>0&&distance(player,WEST)<2)return "E / 이전 구역으로 이동";
    if(district<2&&distance(player,EAST)<2)return "E / 다음 구역으로 이동";
    const auto& d=districts[district];
    if(distance(player,d.relay)<2)return d.repaired?"중계기 가동 중":"E / 중계기 수리 [고철 3개]";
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
    if(district<2&&distance(player,EAST)<2){++district;player={3,21};say("압력 통로를 건넜습니다. 물자와 괴물의 상태는 유지됩니다.");return;}
    if(district>0&&distance(player,WEST)<2){--district;player={39,21};say("이전 구역으로 돌아왔습니다.");return;}
    auto& d=districts[district];
    if(distance(player,d.relay)<2) {
        if(d.repaired){say("이미 가동 중인 중계기입니다.");return;}
        if(bag[Scrap]<3){say("고철 3개가 필요합니다. 실내 수납 가구와 거리의 잔해를 조사하세요.");return;}
        bag[Scrap]-=3;d.repaired=true;say("중계기 복구 완료. 3곳을 모두 수리하고 대피소에서 구조를 요청하세요.");return;
    }
    int nearby=nearbyFurniture();
    if(nearby>=0){auto& f=d.furniture[nearby];
        if(f.searched){say(std::string(f.name())+": 이미 조사한 곳입니다.");return;}
        f.searched=true;noise=2;
        if(f.contents.empty()){say(std::string(f.name())+": 쓸 만한 물자가 없습니다.");return;}
        std::string result=std::string(f.name())+"에서 발견: ";
        for(const auto& loot:f.contents){bag[loot.item]+=loot.count;result+=std::string(itemInfo(loot.item).name)+" "+std::to_string(loot.count)+"개  ";}
        f.contents.clear();say(result);return;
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
    if(ranged&&bag[Harpoon]<=0){say("작살이 없습니다. 스페이스 키로 근접 공격하세요.");return;}
    if(!ranged&&stamina<18){say("공격할 기력이 부족합니다. 잠시 쉬세요.");return;}
    if(ranged)--bag[Harpoon];else stamina-=18;
    cooldown=ranged?.8f:.6f;attackDuration=ranged?.5f:.45f;attackFx=attackDuration;noise=ranged?4.f:1.5f;
    attackKind=ranged?AttackKind::Harpoon:AttackKind::Melee;
    attackOrigin=player;attackDirection=facing;attackHit=false;
    Creature* hit=nullptr;float nearest=ranged?10.f:1.8f;
    for(auto& c:districts[district].creatures) {
        float d=distance(player,c.p);float dot=((c.p.x-player.x)*facing.x+(c.p.z-player.z)*facing.z)/std::max(.01f,d);
        if(c.health>0&&d<nearest&&dot>(ranged?.94f:.25f)&&visible(player,c.p)){hit=&c;nearest=d;}
    }
    // Capture the actual strike/shot endpoint once; effects do not follow later movement or aim.
    attackEnd=attackOrigin;
    for(float step=.1f;step<=nearest;step+=.1f){Vec p{player.x+facing.x*step,player.z+facing.z*step};if(blocked(district,p,.02f))break;attackEnd=p;}
    if(hit){attackHit=true;attackEnd=hit->p;hit->health-=ranged?85.f:40.f;hit->memory=5;hit->target=player;if(hit->health<=0){++kills;say("괴물을 처치했습니다.");}}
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
    stamina=clamp(stamina+dt*(sprint?-17.f:11.f));
    oxygen=clamp(oxygen-dt*(sprint?.55f:.20f));hunger=clamp(hunger-dt*.075f);
    if(lamp){battery=clamp(battery-dt*.13f);if(battery<=0)lamp=false;}
    if(oxygen<=0)health=clamp(health-dt*9);if(hunger<=0)health=clamp(health-dt*2);
    bool safe=district==0&&distance(player,SHELTER)<2.6f;
    for(auto& c:districts[district].creatures) {
        if(c.health<=0)continue;
        c.bite=std::max(0.f,c.bite-dt);float d=distance(c.p,player);
        float hearing=sprint?11.f:(crouch?2.2f:5.f);if(noise>0)hearing=14.f;
        float sight=lamp?10.f:4.f;
        bool detected=!safe&&((d<sight&&visible(c.p,player))||(d<hearing&&(moving||noise>0)));
        if(detected){c.memory=5;c.target=player;}else c.memory=std::max(0.f,c.memory-dt);
        Vec goal=c.memory>0?c.target:Vec{c.home.x+std::sin(time*.24f+c.home.z)*2,c.home.z+std::cos(time*.21f+c.home.x)*2};
        float step=dt*(c.memory>0?(c.kind==0?2.2f:1.65f):.65f);
        float gd=distance(c.p,goal);
        if(gd>.15f) {
            Vec v{(goal.x-c.p.x)/gd*step,(goal.z-c.p.z)/gd*step};Vec before=c.p;move(c.p,v,.3f);
            // Local wall following avoids freezing against corners while chasing a sound.
            if(distance(before,c.p)<step*.2f)move(c.p,{-v.z,v.x},.3f);
        }
        if(!safe&&d<1.1f&&c.bite<=0&&visible(c.p,player)){health=clamp(health-(c.kind==0?9.f:15.f));c.bite=1.3f;hurt=.3f;}
    }
    if(health<=0)mode=Mode::Dead;
}
std::string World::snapshot() const {
    std::ostringstream s;
    s<<"{\"type\":\"world_snapshot\",\"world\":{\"id\":\"nereid-survival\",\"name\":\"Nereid / Drowned Colony\",\"status\":\""<<(health<25?"critical":"healthy")
     <<"\",\"active_stage_id\":\"district-"<<district<<"\",\"game_state\":\""<<(mode==Mode::Playing?"playing":"paused")<<"\",\"player\":{\"oxygen\":"<<int(oxygen)<<",\"power\":"<<int(battery)<<",\"hull\":"<<int(health)<<",\"collected_logs\":"<<repairedCount()<<"},\"stages\":[";
    for(int i=0;i<3;++i){if(i)s<<",";s<<"{\"id\":\"district-"<<i<<"\",\"name\":\""<<districts[i].name<<"\",\"status\":\""<<(i==district?"healthy":"idle")<<"\",\"npcs\":[],\"mobs\":[";
        for(size_t j=0;j<districts[i].creatures.size();++j){if(j)s<<",";const auto& c=districts[i].creatures[j];s<<"{\"id\":\"creature-"<<i<<"-"<<j<<"\",\"name\":\""<<(c.kind?"심해 기어다니는 자":"침수 추적자")<<"\",\"status\":\""<<(c.health<=0?"neutralized":(c.memory>0?"hunting":"roaming"))<<"\"}";}s<<"]}";}
    s<<"],\"villages\":[{\"id\":\"nereid\",\"name\":\"Abandoned Nereid Colony\",\"status\":\"warning\",\"npcs\":[]}]}}";return s.str();
}
int RunTests() {
    int failures=0;
    auto check=[&](bool ok,const char* name){std::cout<<(ok?"PASS ":"FAIL ")<<name<<"\n";if(!ok)++failures;};
    World w;w.reset();w.mode=Mode::Playing;
    check(w.districts.size()==3&&w.bag[Air]==2,"initial survival state");
    check(w.blocked(0,{9,10})&&!w.blocked(0,{12.5f,16}),"solid wall and open doorway");
    check(!w.visible({8,10},{11,10}),"walls block sight and attacks");
    w.player={8,23};w.interact();int air=w.bag[Air];w.interact();check(air==3&&w.bag[Air]==3,"loot cannot duplicate");
    w.oxygen=40;w.consume(Air);check(w.oxygen==100&&w.bag[Air]==2,"consumable and clamp");
    w.consume(Air);check(w.bag[Air]==2,"full resource preserves item");
    w.player={34,30};w.bag[Scrap]=2;w.interact();check(!w.districts[0].repaired,"repair cost enforced");
    w.bag[Scrap]=9;w.interact();check(w.districts[0].repaired&&w.bag[Scrap]==6,"relay repair");
    w.player={40.4f,21};w.interact();check(w.district==1&&!w.blocked(1,w.player),"forward district travel");
    w.player={1.6f,21};w.interact();check(w.district==0&&w.districts[0].caches[2].taken,"return preserves loot");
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
    w.oxygen=0;w.health=.1f;w.update(.05f,{0,0},false);check(w.mode==Mode::Dead,"oxygen depletion causes death");
    w.reset();w.mode=Mode::Playing;for(auto& d:w.districts)d.repaired=true;w.interact();check(w.mode==Mode::Won,"three relays unlock rescue");
    check(w.snapshot().find("district-2")!=std::string::npos,"monitor exposes all districts");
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
    w.player=w.districts[0].furniture[0].access;w.interact();
    check(w.bag[Air]==3&&w.districts[0].furniture[0].searched&&w.districts[0].furniture[0].contents.empty(),"shelf transfers its supplies once");
    w.interact();check(w.bag[Air]==3,"searched furniture cannot duplicate loot");
    w.player=w.districts[0].furniture[2].access;auto beforeEmpty=w.bag;w.interact();
    check(w.bag==beforeEmpty&&w.districts[0].furniture[2].searched,"empty wardrobe is searchable without rewards");
    w.player={40.4f,21};w.interact();w.player={1.6f,21};w.interact();
    check(w.district==0&&w.districts[0].furniture[0].searched&&w.districts[0].furniture[2].searched,"furniture search state survives district travel");
    w.player={8,10};check(w.nearbyFurniture()==-1,"cannot search furniture through exterior wall");
    w.player=w.districts[0].furniture[1].access;w.interact();check(w.bag[Food]==3,"fridge yields food");
    w.player=w.districts[0].furniture[11].access;w.interact();check(w.bag[Medicine]==2,"medical drawers yield medicine");
    w.player=w.districts[0].furniture[24].access;int scrapBefore=w.bag[Scrap],batteryBefore=w.bag[Battery];w.interact();
    check(w.bag[Scrap]==scrapBefore+3&&w.bag[Battery]==batteryBefore+1,"container transfers multiple item types");
    w.reset();check(!w.districts[0].furniture[0].searched&&w.districts[0].furniture[0].contents.size()==1,"new game restores furniture contents");
    // Flood-fill the actual collision map: every supply, relay and exit must be reachable on foot.
    for(int area=0;area<3;++area) {
        bool visited[84][84]={};std::queue<std::pair<int,int>> queue;
        queue.push({12,42});visited[12][42]=true;
        while(!queue.empty()) {
            auto p=queue.front();queue.pop();const int dx[]={1,-1,0,0},dz[]={0,0,1,-1};
            for(int k=0;k<4;++k){int x=p.first+dx[k],z=p.second+dz[k];
                if(x<0||z<0||x>=84||z>=84||visited[x][z]||w.blocked(area,{x*.5f,z*.5f}))continue;
                visited[x][z]=true;queue.push({x,z});}
        }
        auto reachable=[&](Vec p){int x=static_cast<int>(p.x*2),z=static_cast<int>(p.z*2);return visited[x][z];};
        bool ok=reachable(w.districts[area].relay)&&reachable({1.5f,21})&&reachable({40.5f,21});
        for(const auto& c:w.districts[area].caches)ok=ok&&reachable(c.p);
        int scrap=0,empty=0;
        for(const auto& f:w.districts[area].furniture)if(f.searchable()){
            if(!reachable(f.access))std::cout<<"Unreachable furniture: district="<<area<<" house="<<f.building<<" kind="<<static_cast<int>(f.kind)<<" access="<<f.access.x<<","<<f.access.z<<"\n";
            ok=ok&&reachable(f.access);if(f.contents.empty())++empty;
            for(const auto& loot:f.contents)if(loot.item==Scrap)scrap+=loot.count;
        }
        check(ok,(std::string("all supplies and exits reachable / district ")+std::to_string(area+1)).c_str());
        check(scrap>=3&&empty>0,(std::string("repair loot and empty containers / district ")+std::to_string(area+1)).c_str());
    }
    return failures?1:0;
}
}
