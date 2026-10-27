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
    // Interior shelves / counters are also solid.
    d.walls.push_back({x+.6f,z+.6f,w-1.2f,.6f,1.1f,1});
    d.walls.push_back({x+.7f,z+depth*.5f,1.4f,1, .8f,2});
}
}
float distance(Vec a, Vec b) { return std::hypot(a.x-b.x,a.z-b.z); }
void World::say(const std::string& s) { message=s; messageTime=4; }
void World::reset() {
    *this = World{};
    bag = {{2,2,1,1,2,8}};
    const char* names[]={"01 / THE DROWNED QUARTER","02 / SALT MARKET","03 / THE OLD WORKS"};
    const char* subtitles[]={"NEREID COLONY / 1,100 M","ABANDONED COMMERCE / 1,240 M","PRESSURE PLANT / 1,480 M"};
    for(int i=0;i<3;++i) {
        auto& d=districts[i]; d.name=names[i]; d.subtitle=subtitles[i]; d.relay={34,30};
        building(d,9,8,7,8,3.3f,"HABITAT 07",i);
        building(d,22,7,9,9,4.1f,i==1?"SALT / SUPPLIES":"MEDICAL",i);
        building(d,10,27,7,8,3.1f,"RESIDENTIAL",i);
        building(d,23,27,7,7,3.7f,i==2?"CONTROL":"TRANSIT",i);
        building(d,33,7,6,8,4.7f,"ARCHIVE",i);
        // Supplies in interiors encourage entering through doors instead of collecting from the street.
        d.caches={{{12.5f,13},Air,1},{{26.5f,13},Medicine,1},{{13.5f,31},Food,2},
                  {{26,31},Scrap,3},{{35.5f,12},Harpoon,6},{{18.5f,23},Scrap,2},
                  {{31.5f,18},Battery,1},{{8,23},Air,1},{{36,33},Food,1}};
        for(int j=0;j<5+i*2;++j) {
            Vec p{19.f+static_cast<float>((j*7)%19),18.f+static_cast<float>((j*5)%7)};
            d.creatures.push_back({p,p,p,75.f+20*(j%2),0,0,j%2});
        }
    }
    say("Find supplies. Repair each relay with 3 scrap, then return to the shelter.");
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
const char* World::prompt() const {
    if(district==0&&distance(player,SHELTER)<2)return repairedCount()==3?"E / SEND RESCUE SIGNAL":"E / SHELTER: REFILL OXYGEN + BATTERY";
    if(district>0&&distance(player,WEST)<2)return "E / RETURN TO PREVIOUS DISTRICT";
    if(district<2&&distance(player,EAST)<2)return "E / TRAVEL TO NEXT DISTRICT";
    const auto& d=districts[district];
    if(distance(player,d.relay)<2)return d.repaired?"RELAY ONLINE":"E / REPAIR RELAY [3 SCRAP]";
    for(const auto& c:d.caches)if(!c.taken&&distance(player,c.p)<1.7f&&visible(player,c.p))return "E / SEARCH SUPPLIES";
    return "";
}
void World::interact() {
    if(mode!=Mode::Playing)return;
    if(district==0&&distance(player,SHELTER)<2) {
        if(repairedCount()==3){mode=Mode::Won;return;}
        oxygen=battery=100;say("Shelter compressor online. Oxygen and battery replenished.");return;
    }
    if(district<2&&distance(player,EAST)<2){++district;player={3,21};say("Pressure lock crossed. Supplies and creatures retain their state.");return;}
    if(district>0&&distance(player,WEST)<2){--district;player={39,21};say("Returned to the previous district.");return;}
    auto& d=districts[district];
    if(distance(player,d.relay)<2) {
        if(d.repaired){say("This relay is already online.");return;}
        if(bag[Scrap]<3){say("Repair requires 3 scrap. Search homes and cargo crates.");return;}
        bag[Scrap]-=3;d.repaired=true;say("Relay restored. Repair all 3 and signal rescue from the shelter.");return;
    }
    const char* names[]={"oxygen cylinder","ration","medical kit","battery","scrap","harpoons"};
    for(auto& c:d.caches)if(!c.taken&&distance(player,c.p)<1.7f&&visible(player,c.p)) {
        bag[c.item]+=c.count;c.taken=true;noise=2;say(std::string("Recovered ")+std::to_string(c.count)+" x "+names[c.item]);return;
    }
    say("Nothing within reach. Approach a crate, relay or pressure lock.");
}
void World::consume(Item item) {
    if(mode!=Mode::Playing&&mode!=Mode::Inventory)return;
    float* value=nullptr;
    if(item==Air)value=&oxygen; if(item==Food)value=&hunger;
    if(item==Medicine)value=&health; if(item==Battery)value=&battery;
    if(!value||bag[item]<=0){say("No supplies of that type.");return;}
    if(*value>=100){say("Already full. Supply preserved.");return;}
    --bag[item];*value=clamp(*value+(item==Medicine?45.f:60.f));say("Supply used.");
}
void World::attack(bool ranged) {
    if(mode!=Mode::Playing||cooldown>0)return;
    if(ranged&&bag[Harpoon]<=0){say("No harpoons. Use Space for a melee strike.");return;}
    if(!ranged&&stamina<18){say("Too exhausted to strike. Recover stamina.");return;}
    if(ranged)--bag[Harpoon];else stamina-=18;
    cooldown=ranged?.8f:.6f;attackFx=.18f;noise=ranged?4.f:1.5f;
    Creature* hit=nullptr;float nearest=ranged?10.f:1.8f;
    for(auto& c:districts[district].creatures) {
        float d=distance(player,c.p);float dot=((c.p.x-player.x)*facing.x+(c.p.z-player.z)*facing.z)/std::max(.01f,d);
        if(c.health>0&&d<nearest&&dot>(ranged?.94f:.25f)&&visible(player,c.p)){hit=&c;nearest=d;}
    }
    if(hit){hit->health-=ranged?85.f:40.f;hit->memory=5;hit->target=player;if(hit->health<=0){++kills;say("Threat neutralized.");}}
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
        facing=direction;float speed=crouch?1.6f:(sprint?4.5f:2.8f);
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
        for(size_t j=0;j<districts[i].creatures.size();++j){if(j)s<<",";const auto& c=districts[i].creatures[j];s<<"{\"id\":\"creature-"<<i<<"-"<<j<<"\",\"name\":\""<<(c.kind?"Abyssal crawler":"Drowned stalker")<<"\",\"status\":\""<<(c.health<=0?"neutralized":(c.memory>0?"hunting":"roaming"))<<"\"}";}s<<"]}";}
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
    w.player={1.6f,21};w.interact();check(w.district==0&&w.districts[0].caches[7].taken,"return preserves loot");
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
        check(ok,(std::string("all supplies and exits reachable / district ")+std::to_string(area+1)).c_str());
    }
    return failures?1:0;
}
}
