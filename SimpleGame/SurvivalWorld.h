#pragma once
#include <array>
#include <cstddef>
#include <iosfwd>
#include <random>
#include <string>
#include <vector>

namespace abyss
{
struct Vec { float x, z; };
constexpr Vec RESCUE_DOCK{3.3f,29.f};
struct Box { float x, z, w, d, h; int kind; };
constexpr int WORLD_SIZE=160;
constexpr float MELEE_REACH=2.3f;
constexpr float MELEE_HALF_ANGLE=1.05f;
enum class BuildingKind { Home, Clinic, Market, Workshop, Lab, Chapel, Utility };
enum class DoorSide { South, North, West, East };
struct Room { Box bounds; const char* name; int finish; };
struct Building { float x, z, w, d, h; const char* name; int style; BuildingKind type; DoorSide entrance; float doorCenter; std::vector<Room> rooms; std::vector<Box> partitions; };
enum Item { Air, Food, Medicine, Battery, Scrap, Harpoon, ItemCount };
struct ItemInfo { const char* name; const char* description; const char* usage; };
const ItemInfo& itemInfo(Item item);
enum Gear { Knife, Pipe, Axe, Speargun, HeavySpeargun, WorkJacket, ArmorVest, WorkPants, ReinforcedPants, HardHat, ScoutHelmet, WorkGloves, CombatGloves, GearCount };
enum GearSlot { MeleeSlot, RangedSlot, TopSlot, BottomSlot, HatSlot, GlovesSlot, SlotCount };
struct GearInfo { const char* name; GearSlot slot; int damage, defense, bonus; const char* description; };
const GearInfo& gearInfo(int gear);
const char* slotName(int slot);
struct GearDrop { Vec p; int gear; bool taken=false; };
enum class FurnitureKind { Shelf, Drawers, Wardrobe, Fridge, Bed, Table, Chair, Rug, Sofa, Sink, Toilet, Bath, Stove, Console, Tank, Workbench, MedicalBed, Pew };
struct Loot { Item item; int count; };
struct Furniture {
    Box bounds;
    FurnitureKind kind;
    Vec access;
    int building;
    std::vector<Loot> contents;
    bool searched = false;
    std::vector<int> equipment;
    bool searchable() const;
    const char* name() const;
};
struct Cache { Vec p; Item item; int count; bool taken = false; };
struct Creature {
    Vec p, home, target;
    float health = 75, memory = 0, bite = 0;
    int kind = 0, variant = 0;
    int indoorPursuitBuilding = -1;
    std::vector<Vec> path;
    std::size_t pathIndex = 0;
    Vec pathGoal{};
    float repath = 0;
    float searchTime = 0;
    Vec searchAnchor{};
};
struct District {
    const char* name;
    const char* subtitle;
    std::vector<Building> buildings;
    std::vector<Box> walls;
    std::vector<Box> props;
    std::vector<Cache> caches;
    std::vector<GearDrop> drops;
    std::vector<Furniture> furniture;
    std::vector<Creature> creatures;
    Vec relay;
    bool repaired = false;
};
enum class Mode { Title, Playing, Raid, Boarding, Extraction, Paused, Inventory, Map, Dead, Won };
enum class AttackKind { None, Melee, Harpoon };
struct World {
    std::array<District, 3> districts;
    std::array<int, ItemCount> bag{};
    std::array<int,GearCount> gearBag{};
    std::array<int,SlotCount> equipped{{Pipe,Speargun,-1,-1,-1,-1}};
    void equip(int gear);
    void unequip(int slot);
    int defense() const;
    int attackBonus() const;
    int damage(bool ranged) const;
    Vec player{6, 21}, facing{.7071f, -.7071f};
    Vec attackOrigin{}, attackDirection{}, attackEnd{};
    AttackKind attackKind = AttackKind::None;
    bool mouseAiming = false, attackHit = false;
    float attackDuration = 0;
    float health = 100, oxygen = 100, hunger = 100, stamina = 100, battery = 100;
    float time = 0, cooldown = 0, hurt = 0, noise = 0, attackFx = 0, messageTime = 0;
    Vec decoyPos{};
    float decoyTime = 0;
    Vec viewCenter{6,21};
    float viewZoom = 17, viewAspect = 1.7f;
    float raidTime = 0, extractionTime = 0;
    float alarmFlowTimer = 0;
    std::vector<unsigned char> alarmWalkable;
    std::vector<int> alarmFlow;
    bool lamp = true, crouch = false, sprint = false, moving = false, invincible = false;
    Mode pausedFrom = Mode::Playing;
    int speedStep = 0;
    int district = 0, kills = 0;
    unsigned int worldSeed = 0;
    std::mt19937 dropRng;
    int playerBuilding = -1;
    Mode mode = Mode::Title;
    std::string message;
    void reset(unsigned int seed = 0);
    bool save(std::ostream& out) const;
    bool load(std::istream& in);
    bool blocked(int area, Vec p, float radius = .28f) const;
    bool visible(Vec from, Vec to) const;
    void move(Vec& p, Vec delta, float radius = .28f);
    void update(float dt, Vec screenMove, bool run);
    void interact();
    void startShelterRaid(bool shortcut = false);
    void attack(bool ranged);
    void aimAt(Vec target);
    void consume(Item item);
    void deployDecoy();
    void toggleInvincible();
    void adjustSpeed(int direction);
    float speedMultiplier() const;
    void say(const std::string& text);
    int repairedCount() const;
    std::string prompt() const;
    int nearbyFurniture() const;
    std::string snapshot() const;
};
float distance(Vec a, Vec b);
int RunTests();
}
int RunSurvivalGame(int argc, char** argv);
