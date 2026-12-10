/*
 * Archivo: src/engine/SimulationEngine.hpp
 * Proposito: Motor determinista de alto rendimiento (Sandbox + Campana) en punto fijo entero.
 *            Optimizaciones integradas: mapa de bits activo en cache L1 (uint64_t + ctzll),
 *            espejo SoA para campos calientes, repositorio compacto de intenciones (intentPool),
 *            sellos de 16 bits, cache de defensa regional por tick, tabla invGrowthLUT sin
 *            divisiones, absorcion neutral rapida O(1), bloques 16x16, dormicion por
 *            convergencia en interior profundo y actualizacion visual diferida por lote.
 */

#ifndef SIMULATION_ENGINE_HPP
#define SIMULATION_ENGINE_HPP

#include "../core/LinearADTs.hpp"
#include "../core/HistoryTree.hpp"
#include <cstdint>
#include <cmath>

namespace Engine {

static constexpr int32_t FP_SHIFT = 10;
static constexpr int32_t FP_ONE = 1 << FP_SHIFT;
static constexpr int32_t GROWTH_SHIFT = 6;
static constexpr int32_t GROWTH_BASE = 1 << GROWTH_SHIFT;
static constexpr uint8_t CITY_DISCONNECTED = 255;

static constexpr int CHUNK_SHIFT = 4;
static constexpr int CHUNK_SIZE = 1 << CHUNK_SHIFT;
static constexpr uint8_t BORDER_DEEP = 6;
static constexpr uint8_t SLEEP_STABLE_TICKS = 4;

static constexpr int COST_DISPATCH_LOW  = 5;
static constexpr int COST_DISPATCH_MED  = 12;
static constexpr int COST_DISPATCH_HIGH = 25;
static constexpr int COST_FOUND_CITY    = 60;
static constexpr int MAX_UPGRADE_LEVEL  = 5;

enum Direction : int {
    DIR_UP = 0,
    DIR_LEFT = 1,
    DIR_DOWN = 2,
    DIR_RIGHT = 3
};

static constexpr int DX[4] = { 0, -1, 0, 1 };
static constexpr int DY[4] = { -1, 0, 1, 0 };
static constexpr int DX_R2[8] = { -1,  1, -1,  1,  0, -2,  0,  2 };
static constexpr int DY_R2[8] = { -1, -1,  1,  1, -2,  0,  2,  0 };
static constexpr int DX2[12] = {  0, -1,  0,  1,   -1,  1, -1,  1,   0, -2,  0,  2 };
static constexpr int DY2[12] = { -1,  0,  1,  0,   -1, -1,  1,  1,  -2,  0,  2,  0 };

static constexpr int32_t INV12_LUT[13] = {
    0, 4096, 2048, 1365, 1024, 819, 683, 585, 512, 455, 410, 372, 341
};

inline int oppositeDirection(int dir) { return (dir + 2) % 4; }
inline int absInt(int v) { return v < 0 ? -v : v; }

inline uint32_t packRGBA(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(b) << 16) |
           (static_cast<uint32_t>(g) << 8)  |
           static_cast<uint32_t>(r);
}

enum TerrainType : uint8_t {
    TERRAIN_N = 0,
    TERRAIN_H = 1,
    TERRAIN_T = 2,
    TERRAIN_O = 3,
    TERRAIN_R = 4,
    TERRAIN_F = 5,
    TERRAIN_S = 6,
    TERRAIN_W = 7,
    TERRAIN_C = 8,
    TERRAIN_J = 9
};

enum StructureType : uint8_t {
    STRUCT_NONE = 0,
    STRUCT_AA   = 1
};

enum UnitType : uint8_t {
    UNIT_INFANTRY  = 0,
    UNIT_TANK      = 1,
    UNIT_PLANE     = 2,
    UNIT_ARTILLERY = 5
};

enum GameMode : int {
    MODE_SANDBOX  = 0,
    MODE_CAMPAIGN = 1,
    MODE_SURVIVAL = 2
};

enum CampaignStatus : int {
    CAMP_PLAYING = 0,
    CAMP_VICTORY = 1,
    CAMP_DEFEAT  = 2
};

struct TerrainProps {
    uint8_t isHabitable;
    uint8_t isColonizable;
    uint16_t costFP;
    uint16_t regenMultFP;
    uint16_t defMultFP;
    uint16_t capMultFP;
    uint16_t expandMultFP;
    uint8_t transitDelay;
};

struct WorldRules {
    int cityMinNationArea;
    int cityMinGroupCells;
    int cityExclusionRadius;
    int cityAdminRadius;
    int cityCollapseRadius;
    int cityWarBlockRadius;
    int morphInterval;
    int aaRadius;
    int aaCooldown;
    int planeMaxRange;
    int maxEntrenchTicks;
    TerrainProps terrain[10];

    WorldRules()
        : cityMinNationArea(40), cityMinGroupCells(4), cityExclusionRadius(8),
          cityAdminRadius(6), cityCollapseRadius(4), cityWarBlockRadius(6),
          morphInterval(2), aaRadius(5), aaCooldown(12), planeMaxRange(50),
          maxEntrenchTicks(60) {
        terrain[0] = { 0, 0, 1024,    0, 1024,    0, 1024, 0 };
        terrain[1] = { 1, 1, 1024, 1024, 1024, 1024, 1024, 0 };
        terrain[2] = { 1, 0, 1024,    0, 1024,    0, 1024, 0 };
        terrain[3] = { 1, 1, 1024, 1024, 1024, 1024, 1024, 0 };
        terrain[4] = { 1, 1,  768, 2048, 1024, 1536, 1536, 0 };
        terrain[5] = { 1, 1, 1536, 1024, 2048, 1024, 1024, 0 };
        terrain[6] = { 1, 1, 2048,  512, 1024,  512,  512, 0 };
        terrain[7] = { 1, 0, 1024,    0, 1024,    0, 1024, 0 };
        terrain[8] = { 1, 1, 1024, 1536, 1536, 4096, 1280, 0 };
        terrain[9] = { 1, 0, 1024,    0, 1024,    0, 1024, 2 };
    }
};

struct TeamConfig {
    bool active;
    bool multiDirTransit;
    bool organicExpansion;
    bool autoCityFounding;
    bool isAI;
    int aiArchetype;
    int priorityOrder[4];
    int32_t conquestThresholdFP;
    int32_t emissionPeriod;
    int32_t maxAreaLimit;
    int32_t expansionFrictionFP;
    int32_t troopRegenFP;
    int32_t maxCellTroopsFP;
    int32_t targetEquilibriumFP;
    int32_t transitMaxForceFP;
    int32_t transitHalfSatK;
    int32_t supplyRadius;
    int32_t surgeThresholdFP;
    int32_t battleDuration;
    int32_t battleLethalityFP;
    int32_t defenseMultFP;
    int32_t prodSpeedMultFP;
    uint32_t colorRGBA;

    TeamConfig()
        : active(false), multiDirTransit(false), organicExpansion(true),
          autoCityFounding(true), isAI(false), aiArchetype(0),
          conquestThresholdFP(128), emissionPeriod(0), maxAreaLimit(0),
          expansionFrictionFP(4), troopRegenFP(512), maxCellTroopsFP(12288),
          targetEquilibriumFP(5120), transitMaxForceFP(16384), transitHalfSatK(32),
          supplyRadius(2), surgeThresholdFP(8192), battleDuration(3),
          battleLethalityFP(256), defenseMultFP(1024), prodSpeedMultFP(1024),
          colorRGBA(packRGBA(100, 116, 139)) {
        priorityOrder[0] = DIR_UP;
        priorityOrder[1] = DIR_LEFT;
        priorityOrder[2] = DIR_DOWN;
        priorityOrder[3] = DIR_RIGHT;
    }
};

struct Cell {
    int32_t nationId;
    uint8_t terrain;
    uint8_t growthFactor;
    uint8_t flowAndBattle;
    uint8_t transitTimers;

    union {
        struct {
            int32_t localTroopsFP;
            uint16_t teamId;
            uint16_t expansionAccumFP;
            int16_t emissionCooldown;
            uint8_t flags;
            uint8_t cityCollapseTimer;
            uint8_t disorgTimer;
            uint8_t cityDist;
            uint8_t defenseFactor;
            uint8_t entrenchTicks;
            uint8_t structureType;
            uint8_t structureCooldown;
            uint8_t borderDist;
            uint8_t stableTicks;
            uint8_t beachheadTimer;
            uint8_t elevation;
            uint8_t fortifyTimer;
        } col;
        struct {
            int32_t strengthFP[4];
            uint16_t team[4];
        } tr;
    };

    Cell()
        : nationId(0), terrain(TERRAIN_H), growthFactor(GROWTH_BASE),
          flowAndBattle(DIR_RIGHT), transitTimers(0) {
        clearColonizedData();
    }

    inline bool isColonizableTerrain(const WorldRules& r) const {
        return terrain < 10 && r.terrain[terrain].isColonizable != 0;
    }

    inline bool isHabitableTerrain(const WorldRules& r) const {
        return terrain < 10 && r.terrain[terrain].isHabitable != 0;
    }

    inline uint8_t getFlowDir() const { return flowAndBattle & 3; }
    inline void setFlowDir(uint8_t d) { flowAndBattle = static_cast<uint8_t>((flowAndBattle & 0xFC) | (d & 3)); }

    inline uint8_t getBattleTimer() const { return flowAndBattle >> 2; }
    inline void setBattleTimer(uint8_t t) {
        uint8_t clamped = t > 63 ? 63 : t;
        flowAndBattle = static_cast<uint8_t>((flowAndBattle & 3) | (clamped << 2));
    }

    inline uint8_t getChannelDelay(int d) const { return static_cast<uint8_t>((transitTimers >> (d * 2)) & 3); }
    inline void setChannelDelay(int d, uint8_t v) {
        uint8_t shift = static_cast<uint8_t>(d * 2);
        transitTimers = static_cast<uint8_t>((transitTimers & ~(3u << shift)) | ((v & 3u) << shift));
    }

    inline uint16_t getColonizedTeam(const WorldRules& r) const {
        return isColonizableTerrain(r) ? col.teamId : 0;
    }

    inline int32_t getLocalTroopsFP(const WorldRules& r) const {
        return isColonizableTerrain(r) ? col.localTroopsFP : 0;
    }

    inline void clearColonizedData() {
        nationId = 0;
        col.localTroopsFP = 0;
        col.teamId = 0;
        col.expansionAccumFP = 0;
        col.emissionCooldown = 0;
        col.flags = 0;
        col.cityCollapseTimer = 0;
        col.disorgTimer = 0;
        col.cityDist = CITY_DISCONNECTED;
        col.defenseFactor = GROWTH_BASE;
        col.entrenchTicks = 0;
        col.structureType = STRUCT_NONE;
        col.structureCooldown = 0;
        col.borderDist = BORDER_DEEP;
        col.stableTicks = 0;
        col.beachheadTimer = 0;
        col.elevation = 128;
        col.fortifyTimer = 0;
    }

    inline void clearTransitData() {
        nationId = 0;
        for (int d = 0; d < 4; ++d) {
            tr.strengthFP[d] = 0;
            tr.team[d] = 0;
        }
        setBattleTimer(0);
        transitTimers = 0;
    }

    inline bool hasAnyTransit(const WorldRules& r) const {
        if (isColonizableTerrain(r)) return false;
        return tr.team[0] != 0 || tr.team[1] != 0 || tr.team[2] != 0 || tr.team[3] != 0;
    }

    bool operator==(const Cell& o) const {
        if (terrain != o.terrain || growthFactor != o.growthFactor ||
            flowAndBattle != o.flowAndBattle || transitTimers != o.transitTimers) {
            return false;
        }
        if (terrain == TERRAIN_H || terrain == TERRAIN_O || terrain == TERRAIN_R ||
            terrain == TERRAIN_F || terrain == TERRAIN_S || terrain == TERRAIN_C) {
            return col.localTroopsFP == o.col.localTroopsFP &&
                   col.teamId == o.col.teamId &&
                   col.expansionAccumFP == o.col.expansionAccumFP &&
                   col.emissionCooldown == o.col.emissionCooldown &&
                   col.flags == o.col.flags &&
                   col.cityCollapseTimer == o.col.cityCollapseTimer &&
                   col.disorgTimer == o.col.disorgTimer &&
                   col.cityDist == o.col.cityDist &&
                   col.defenseFactor == o.col.defenseFactor &&
                   col.entrenchTicks == o.col.entrenchTicks &&
                   col.structureType == o.col.structureType &&
                   col.structureCooldown == o.col.structureCooldown &&
                   col.beachheadTimer == o.col.beachheadTimer;
        } else {
            for (int d = 0; d < 4; ++d) {
                if (tr.team[d] != o.tr.team[d] || tr.strengthFP[d] != o.tr.strengthFP[d]) return false;
            }
            return true;
        }
    }
};

static_assert(sizeof(Cell) == 32, "Cell debe ocupar exactamente 32 bytes");

struct MobileUnit {
    uint16_t teamId;
    uint8_t type;
    uint8_t active;
    int x;
    int y;
    int targetX;
    int targetY;
    int32_t troopsFP;
    int dx;
    int dy;
    int sx;
    int sy;
    int err;
    uint8_t moveDelay;
    uint8_t siegeAmmo;
    int pathLen;
    int pathPos;
    int pathCells[256];

    MobileUnit()
        : teamId(0), type(UNIT_INFANTRY), active(0), x(0), y(0),
          targetX(0), targetY(0), troopsFP(0), dx(0), dy(0),
          sx(0), sy(0), err(0), moveDelay(0), siegeAmmo(0),
          pathLen(0), pathPos(0) {}

    void initAirPath(int x0, int y0, int x1, int y1) {
        x = x0; y = y0; targetX = x1; targetY = y1;
        dx = absInt(x1 - x0);
        dy = -absInt(y1 - y0);
        sx = x0 < x1 ? 1 : -1;
        sy = y0 < y1 ? 1 : -1;
        err = dx + dy;
        pathLen = 0;
        pathPos = 0;
    }

    bool stepBresenham() {
        if (x == targetX && y == targetY) return false;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
        return true;
    }
};

struct CityProductionSlot {
    int cellIdx;
    uint16_t teamId;
    uint8_t unitType;
    uint8_t blockedByWar;
    int targetX;
    int targetY;
    int32_t payloadTroopsFP;
    int ticksRemaining;
    int totalTicks;

    CityProductionSlot()
        : cellIdx(-1), teamId(0), unitType(UNIT_TANK), blockedByWar(0),
          targetX(0), targetY(0), payloadTroopsFP(0), ticksRemaining(0), totalTicks(1) {}
};

struct Impulse {
    uint16_t teamId;
    int32_t strengthFP;
    int32_t transferTroopsFP;
    uint8_t moveDir;
    uint8_t fromTransit;

    Impulse() : teamId(0), strengthFP(0), transferTroopsFP(0), moveDir(DIR_UP), fromTransit(0) {}
    Impulse(uint16_t t, int32_t w, uint8_t d, uint8_t ft, int32_t tr = 0)
        : teamId(t), strengthFP(w), transferTroopsFP(tr), moveDir(d), fromTransit(ft) {}
};

struct CellIntentBuffer {
    Impulse list[16];
    int count;
    CellIntentBuffer() : count(0) {}
};

struct TeamForce {
    uint16_t teamId;
    int64_t totalStrengthFP;
    int64_t totalTransferFP;
    uint8_t primaryDir;
    uint8_t fromTransit;

    TeamForce() : teamId(0), totalStrengthFP(0), totalTransferFP(0), primaryDir(DIR_UP), fromTransit(0) {}
    TeamForce(uint16_t t, int64_t w, int64_t tr, uint8_t d, uint8_t ft)
        : teamId(t), totalStrengthFP(w), totalTransferFP(tr), primaryDir(d), fromTransit(ft) {}

    bool operator<(const TeamForce& other) const {
        if (totalStrengthFP != other.totalStrengthFP) return totalStrengthFP < other.totalStrengthFP;
        return teamId > other.teamId;
    }
};

struct PlayerOrder {
    int x;
    int y;
    int dir;
    int32_t fractionFP;
    PlayerOrder() : x(0), y(0), dir(DIR_RIGHT), fractionFP(512) {}
    PlayerOrder(int px, int py, int d, int32_t f) : x(px), y(py), dir(d), fractionFP(f) {}
};

struct OffensiveOrder {
    bool active;
    int dir;
    int targetX;
    int targetY;
    int vecX;
    int vecY;
    int ticksRemaining;
    int anchorIdx;
    int nationId;
    OffensiveOrder()
        : active(false), dir(DIR_RIGHT), targetX(0), targetY(0), vecX(1), vecY(0),
          ticksRemaining(0), anchorIdx(-1), nationId(0) {}
};

struct RearAlert {
    bool active;
    int x;
    int y;
    int reactTick;
    RearAlert() : active(false), x(0), y(0), reactTick(0) {}
};

struct QueuedTacticalOrder {
    uint8_t kind;  // 1 = Envio dirigido, 2 = Invasion Bresenham
    uint8_t param; // Nivel de envio (0..2)
    int ox;
    int oy;
    int tx;
    int ty;
    QueuedTacticalOrder() : kind(0), param(0), ox(0), oy(0), tx(0), ty(0) {}
    QueuedTacticalOrder(uint8_t k, uint8_t p, int x0, int y0, int x1, int y1)
        : kind(k), param(p), ox(x0), oy(y0), tx(x1), ty(y1) {}
};

struct ActionEvent {
    int32_t seq;
    int32_t teamId;
    int32_t kind; // 1=Envio, 2=Invasion, 3=Unidad, 4=Ciudad fundada, 5=Ciudad capturada, 6=Camino, 7=Mejora, 8=Tanque, 9=Colapso, 10=Rescate
    int32_t x;
    int32_t y;
};

struct HangarSlot {
    uint8_t active;
    uint8_t unitType;
    uint16_t teamId;
    int cityIdx;
    int originX;
    int originY;
    int targetX;
    int targetY;
    int32_t payloadTroopsFP;
    HangarSlot() : active(0), unitType(0), teamId(0), cityIdx(-1), originX(0), originY(0), targetX(-1), targetY(-1), payloadTroopsFP(0) {}
};

struct NeighborList {
    int ids[16];
    int count;
    NeighborList() : count(0) {}
    bool contains(int id) const {
        for (int i = 0; i < count; ++i) if (ids[i] == id) return true;
        return false;
    }
    void add(int id) { if (count < 16 && !contains(id)) ids[count++] = id; }
};

class SimulationWorld {
private:
    int width;
    int height;
    int chunkW;
    int chunkH;
    int bitWordCount;
    int currentTick;
    int totalNations;
    int totalCities;
    uint32_t renderVersion;
    bool topologyDirty;
    bool softTopologyDirty;
    bool chunksDirty;

    WorldRules rules;
    int gameMode;
    int campaignLevel;
    int campaignStatus;
    int tutorialPhase;
    int tutorialPauseReq;
    int playerTeamId;
    int playerUpgrades[6];
    uint32_t survivalSeed;
    int survivalWave;
    int survivalIsland;
    int survivalNationCount;
    uint32_t invGrowthLUT[256];

    // Cuadricula principal y espejo SoA para lecturas calientes en L1/L2
    Core::DynamicArray<Cell> currentGrid;
    Core::DynamicArray<Cell> nextGrid;
    Core::DynamicArray<uint8_t> hotTerrain;
    Core::DynamicArray<uint16_t> hotTeam;
    Core::DynamicArray<int32_t> hotTroopsFP;
    Core::DynamicArray<int32_t> hotNationId;

    // Mapa de bits activo en cache L1 (20 KB para 400x400)
    Core::DynamicArray<uint64_t> activeBits;
    Core::DynamicArray<uint64_t> nextActiveBits;
    int activeCellCount;
    int nextActiveCellCount;

    // Repositorio compacto de intenciones (reemplaza intentGrid de 41 MB)
    Core::DynamicArray<int32_t> intentSlot;
    Core::DynamicArray<CellIntentBuffer> intentPool;
    int intentPoolUsed;
    Core::DynamicArray<int> touchedIntents;
    Core::DynamicArray<uint16_t> intentStamp;
    uint16_t curIntentStamp;

    // Cache de defensa regional por tick
    Core::DynamicArray<int64_t> defCacheFP;
    Core::DynamicArray<uint16_t> defCacheStamp;
    uint16_t curDefCacheStamp;

    // Actualizacion visual diferida por lote
    Core::DynamicArray<int> visDirtyList;
    Core::DynamicArray<uint16_t> visDirtyStamp;
    uint16_t curVisDirtyStamp;

    Core::DynamicArray<uint16_t> chunkOccupiedCount;
    Core::DynamicArray<int> borderSeeds;

    Core::DynamicArray<MobileUnit> mobileUnits;
    Core::DynamicArray<CityProductionSlot> cityProductions;
    Core::DynamicArray<int32_t> unitsExportBuf;
    Core::DynamicArray<int32_t> prodExportBuf;
    Core::DynamicArray<int32_t> cityCandBuf;

    Core::DynamicArray<int32_t> netFlowFP;
    Core::DynamicArray<int> flowTouched;
    Core::DynamicArray<uint16_t> flowStamp;
    uint16_t curFlowStamp;

    Core::DynamicArray<int32_t> reservedTroopsFP;
    Core::DynamicArray<uint16_t> reserveStamp;
    uint16_t curReserveStamp;

    Core::CircularQueue<int> reusableQueue;
    Core::CircularQueue<int> subBfsQueue;
    Core::DynamicArray<int> bfsParent;
    Core::DynamicArray<int> bfsRevPath;
    Core::DynamicArray<int> nationCellMembers;
    Core::DynamicArray<int> cityIndices;
    Core::DynamicArray<int> aaIndices;
    Core::DynamicArray<NeighborList> reusableAdj;
    Core::DynamicArray<uint16_t> auxStamp;
    uint16_t curAuxStamp;

    Core::DynamicArray<int> dirtyIndices;
    Core::DynamicArray<uint16_t> dirtyStamp;
    uint16_t curDirtyStamp;

    Core::DynamicArray<int> nationSizes;
    Core::DynamicArray<int64_t> nationTroopsFP;
    Core::DynamicArray<int32_t> nationEmitForceFP;
    Core::DynamicArray<uint16_t> nationTeams;
    Core::DynamicArray<uint8_t> nationHasCity;
    Core::DynamicArray<int> nationCityCounts;
    Core::DynamicArray<int32_t> nationAttackMultFP;
    Core::DynamicArray<int32_t> nationDefenseMultFP;
    Core::DynamicArray<float> nationCentroidX;
    Core::DynamicArray<float> nationCentroidY;

    Core::DynamicArray<TeamConfig> teamConfigs;
    Core::DynamicArray<int> teamAreas;
    Core::DynamicArray<int> teamFertileCells;
    Core::DynamicArray<int64_t> teamTroopsFP;
    Core::DynamicArray<int> teamNationCounts;
    Core::DynamicArray<int> teamCityCounts;
    Core::DynamicArray<int> teamProductiveCities;
    Core::DynamicArray<int64_t> teamTreasuryFP;
    Core::DynamicArray<int32_t> teamIncomeFP;
    Core::DynamicArray<OffensiveOrder> teamOffensives;
    Core::DynamicArray<int32_t> teamExperienceFP;
    Core::DynamicArray<RearAlert> teamRearAlerts;
    Core::DynamicArray<uint8_t> teamPostures; // 0 = Consolidar, 1 = Expandir
    Core::DynamicArray<uint8_t> teamPlaneResearched;
    Core::DynamicArray<uint8_t> teamArtilleryResearched;
    Core::DynamicArray<uint8_t> teamTankResearched;
    Core::DynamicArray<int> teamTankCooldown;
    Core::DynamicArray<int32_t> teamCohesionFP;
    Core::DynamicArray<int> teamCollapseTicks;
    Core::DynamicArray<int> teamBreakthroughTicks;
    Core::DynamicArray<int> teamRescueCooldown;
    Core::DynamicArray<int> teamDemobCooldown;
    Core::DynamicArray<int> teamReqCooldown;
    Core::DynamicArray<int> teamSupplyCap;
    Core::DynamicArray<int> teamActionCooldowns;
    int playerHangarLevel;
    bool playerAutoCity;
    Core::DynamicArray<HangarSlot> cityHangars;
    Core::DynamicArray<int32_t> hangarExportBuf;
    Core::CircularQueue<QueuedTacticalOrder> tacticalOrderQueue;
    Core::DynamicArray<int32_t> queuedOrdersExportBuf;
    ActionEvent actionEventRing[16];
    int32_t actionEventSeq;
    int32_t actionEventCount;
    int32_t actionEventExport[80];

    Core::DynamicArray<uint32_t> pixelBuffer;
    Core::DynamicArray<uint16_t> metaBuffer;
    Core::DynamicArray<float> graphNodesBuf;
    Core::DynamicArray<float> graphEdgesBuf;

    Core::HistoryTree<Cell> historyTree;
    Core::CircularQueue<PlayerOrder> playerOrderQueue;

    inline int index(int x, int y) const { return y * width + x; }
    inline bool inBounds(int x, int y) const { return x >= 0 && x < width && y >= 0 && y < height; }
    inline int chunkIndex(int x, int y) const { return (y >> CHUNK_SHIFT) * chunkW + (x >> CHUNK_SHIFT); }
    inline const TeamConfig& getConfigSafe(uint16_t teamId) const {
        return (teamId < teamConfigs.size()) ? teamConfigs[teamId] : teamConfigs[0];
    }

    static inline void nextStamp16(Core::DynamicArray<uint16_t>& arr, uint16_t& cur) {
        ++cur;
        if (cur == 0) {
            arr.fill(0);
            cur = 1;
        }
    }

    inline void syncHotCell(int idx) {
        const Cell& c = currentGrid[idx];
        hotTerrain[idx] = c.terrain;
        hotTeam[idx] = c.getColonizedTeam(rules);
        hotTroopsFP[idx] = c.getLocalTroopsFP(rules);
        hotNationId[idx] = c.nationId;
    }

    void syncAllHotCells() {
        int total = width * height;
        for (int i = 0; i < total; ++i) syncHotCell(i);
    }

    void rebuildChunkOccupancy() {
        chunkOccupiedCount.fill(0);
        for (int y = 0; y < height; ++y) {
            int rowBase = y * width;
            int cyBase = (y >> CHUNK_SHIFT) * chunkW;
            for (int x = 0; x < width; ++x) {
                if (hotTeam[rowBase + x] != 0) {
                    chunkOccupiedCount[cyBase + (x >> CHUNK_SHIFT)] += 1;
                }
            }
        }
        chunksDirty = false;
    }

    inline void markActiveNext(int idx) {
        int wIdx = idx >> 6;
        uint64_t mask = 1ULL << (idx & 63);
        if ((nextActiveBits[wIdx] & mask) == 0) {
            nextActiveBits[wIdx] |= mask;
            ++nextActiveCellCount;
        }
    }

    inline void wakeActiveCurrent(int idx) {
        if (currentGrid[idx].isColonizableTerrain(rules)) {
            currentGrid[idx].col.stableTicks = 0;
        }
        int wIdx = idx >> 6;
        uint64_t mask = 1ULL << (idx & 63);
        if ((activeBits[wIdx] & mask) == 0) {
            activeBits[wIdx] |= mask;
            ++activeCellCount;
        }
    }

    inline void wakeCellAndRadius2Current(int idx) {
        wakeActiveCurrent(idx);
        int cx = idx % width, cy = idx / width;
        for (int k = 0; k < 12; ++k) {
            int nx = cx + DX2[k], ny = cy + DY2[k];
            if (inBounds(nx, ny)) wakeActiveCurrent(index(nx, ny));
        }
    }

    inline void markCellAndRadius2Active(int idx) {
        if (currentGrid[idx].isColonizableTerrain(rules)) currentGrid[idx].col.stableTicks = 0;
        markActiveNext(idx);
        int cx = idx % width, cy = idx / width;
        for (int k = 0; k < 12; ++k) {
            int nx = cx + DX2[k], ny = cy + DY2[k];
            if (inBounds(nx, ny)) {
                int nIdx = index(nx, ny);
                if (currentGrid[nIdx].isColonizableTerrain(rules)) currentGrid[nIdx].col.stableTicks = 0;
                markActiveNext(nIdx);
            }
        }
    }

    inline void markVisualDirty(int idx) {
        if (visDirtyStamp[idx] != curVisDirtyStamp) {
            visDirtyStamp[idx] = curVisDirtyStamp;
            visDirtyList.pushBack(idx);
        }
    }

    void flushVisualDirty() {
        if (!visDirtyList.isEmpty()) {
            for (int i = 0; i < visDirtyList.size(); ++i) {
                updateCellVisual(visDirtyList[i]);
            }
            visDirtyList.clear();
            nextStamp16(visDirtyStamp, curVisDirtyStamp);
            ++renderVersion;
        }
    }

    inline Cell& ensureDirty(int idx) {
        if (dirtyStamp[idx] != curDirtyStamp) {
            dirtyStamp[idx] = curDirtyStamp;
            nextGrid[idx] = currentGrid[idx];
            dirtyIndices.pushBack(idx);
        }
        return nextGrid[idx];
    }

    inline void addNetFlow(int idx, int32_t deltaFP) {
        if (deltaFP == 0) return;
        if (flowStamp[idx] != curFlowStamp) {
            flowStamp[idx] = curFlowStamp;
            netFlowFP[idx] = 0;
            flowTouched.pushBack(idx);
        }
        netFlowFP[idx] += deltaFP;
    }

    inline int32_t getReserved(int idx) const {
        return (reserveStamp[idx] == curReserveStamp) ? reservedTroopsFP[idx] : 0;
    }

    inline void addReserved(int idx, int32_t amountFP) {
        if (reserveStamp[idx] != curReserveStamp) {
            reserveStamp[idx] = curReserveStamp;
            reservedTroopsFP[idx] = 0;
        }
        reservedTroopsFP[idx] += amountFP;
    }

    inline void addIntent(int nx, int ny, const Impulse& imp) {
        int nIdx = index(nx, ny);
        int slot;
        if (intentStamp[nIdx] != curIntentStamp) {
            intentStamp[nIdx] = curIntentStamp;
            slot = intentPoolUsed++;
            if (slot >= intentPool.size()) {
                intentPool.pushBack(CellIntentBuffer());
            } else {
                intentPool[slot].count = 0;
            }
            intentSlot[nIdx] = slot;
            touchedIntents.pushBack(nIdx);
        } else {
            slot = intentSlot[nIdx];
        }
        CellIntentBuffer& buf = intentPool[slot];
        if (buf.count < 16) buf.list[buf.count++] = imp;
    }

    inline int32_t computeNationEmitForce(uint16_t team, int sizeCount, int64_t troopSumFP) const {
        const TeamConfig& cfg = getConfigSafe(team);
        if (cfg.transitMaxForceFP > 0) {
            int64_t kVal = cfg.transitHalfSatK > 0 ? cfg.transitHalfSatK : 1;
            int64_t e64 = (static_cast<int64_t>(cfg.transitMaxForceFP) * sizeCount) / (sizeCount + kVal);
            if (e64 < FP_ONE) e64 = FP_ONE;
            return e64 > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(e64);
        }
        return troopSumFP > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(troopSumFP);
    }

    void spawnMobileUnit(const MobileUnit& u) {
        for (int i = 0; i < mobileUnits.size(); ++i) {
            if (!mobileUnits[i].active) { mobileUnits[i] = u; return; }
        }
        mobileUnits.pushBack(u);
    }

    static constexpr int ACTION_CD_SLOTS = 5;

    template <typename Fn>
    void forEachLineCell(int x0, int y0, int x1, int y1, Fn fn) const {
        int dx = absInt(x1 - x0), dy = -absInt(y1 - y0);
        int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
        int err = dx + dy, cx = x0, cy = y0;
        while (true) {
            if (!fn(cx, cy)) break;
            if (cx == x1 && cy == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; cx += sx; }
            if (e2 <= dx) { err += dx; cy += sy; }
        }
    }

    void pushTeamCentroidEvent(uint16_t team, int32_t kind) {
        int ux = width >> 1, uy = height >> 1;
        for (int n = 1; n <= totalNations; ++n) {
            if (nationTeams[n] == team) {
                ux = static_cast<int>(nationCentroidX[n]);
                uy = static_cast<int>(nationCentroidY[n]);
                break;
            }
        }
        pushActionEvent(team, kind, ux, uy);
    }

    int computeScaledCooldown(uint16_t team, int actionIdx) const {
        static const int BASE_CD[ACTION_CD_SLOTS] = { 24, 60, 35, 20, 90 }; // 0:dispatch, 1:invade, 2:fortify, 3:road, 4:city
        if (actionIdx < 0 || actionIdx >= ACTION_CD_SLOTS) return 0;
        int base = BASE_CD[actionIdx];
        int cities = (team > 0 && team < teamProductiveCities.size()) ? teamProductiveCities[team] : 0;
        int eff = (base * 1024) / (1024 + 160 * cities);
        int minCd = base >> 2;
        return eff < minCd ? minCd : eff;
    }

    bool isActionReady(uint16_t team, int actionIdx) const {
        if (gameMode == MODE_SANDBOX) return true;
        if (team == 0 || actionIdx < 0 || actionIdx >= ACTION_CD_SLOTS) return false;
        int pos = static_cast<int>(team) * ACTION_CD_SLOTS + actionIdx;
        return pos < teamActionCooldowns.size() && teamActionCooldowns[pos] <= 0;
    }

    void triggerActionCooldown(uint16_t team, int actionIdx) {
        if (gameMode == MODE_SANDBOX) return;
        if (team == 0 || actionIdx < 0 || actionIdx >= ACTION_CD_SLOTS) return;
        int pos = static_cast<int>(team) * ACTION_CD_SLOTS + actionIdx;
        if (pos < teamActionCooldowns.size()) teamActionCooldowns[pos] = computeScaledCooldown(team, actionIdx);
    }

    bool spendTreasury(uint16_t team, int costUnits) {
        if (gameMode == MODE_SANDBOX) return true;
        if (team == 0 || team >= teamTreasuryFP.size()) return false;
        int64_t costFP = static_cast<int64_t>(costUnits) << FP_SHIFT;
        if (teamTreasuryFP[team] < costFP) return false;
        teamTreasuryFP[team] -= costFP;
        return true;
    }

    bool isCityInProduction(int cellIdx) const {
        for (int i = 0; i < cityProductions.size(); ++i) {
            if (cityProductions[i].cellIdx == cellIdx && cityProductions[i].ticksRemaining > 0) return true;
        }
        return false;
    }

    bool hasEnemyWithinRadius(int cx, int cy, uint16_t myTeam, int radius) const {
        int minX = cx - radius; if (minX < 0) minX = 0;
        int maxX = cx + radius; if (maxX >= width) maxX = width - 1;
        int minY = cy - radius; if (minY < 0) minY = 0;
        int maxY = cy + radius; if (maxY >= height) maxY = height - 1;
        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - cy);
            int rowBase = y * width;
            for (int x = minX; x <= maxX; ++x) {
                if (dy + absInt(x - cx) > radius) continue;
                uint16_t t = hotTeam[rowBase + x];
                if (t != 0 && t != myTeam) return true;
            }
        }
        return false;
    }

    bool computeGroundPath(int sx, int sy, int tx, int ty, MobileUnit& u) {
        u.x = sx; u.y = sy; u.targetX = tx; u.targetY = ty;
        u.pathLen = 0; u.pathPos = 0;
        if (!inBounds(sx, sy) || !inBounds(tx, ty)) return false;

        int sIdx = index(sx, sy);
        int tIdx = index(tx, ty);
        if (sIdx == tIdx) return false;

        nextStamp16(auxStamp, curAuxStamp);
        uint16_t vis = curAuxStamp;
        reusableQueue.clear();
        auxStamp[sIdx] = vis;
        bfsParent[sIdx] = -1;
        reusableQueue.enqueue(sIdx);

        int bestIdx = sIdx;
        int bestDist = absInt(sx - tx) + absInt(sy - ty);
        bool reached = false;

        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue();
            if (curr == tIdx) { bestIdx = tIdx; reached = true; break; }
            int cx = curr % width, cy = curr / width;
            int dToTarget = absInt(cx - tx) + absInt(cy - ty);
            if (dToTarget < bestDist) { bestDist = dToTarget; bestIdx = curr; }

            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (auxStamp[nIdx] == vis) continue;
                if (rules.terrain[hotTerrain[nIdx]].isHabitable == 0) continue;
                // Evitar atravesar territorio enemigo salvo tanques de ruptura
                if (u.type != UNIT_TANK && hotTeam[nIdx] != 0 && hotTeam[nIdx] != u.teamId && nIdx != tIdx) continue;
                auxStamp[nIdx] = vis;
                bfsParent[nIdx] = curr;
                reusableQueue.enqueue(nIdx);
            }
        }

        if (!reached) {
            // Respaldo: linea recta Bresenham deteniendose en la frontera hostil
            int bx = sx, by = sy;
            int dx = absInt(tx - sx), dy = -absInt(ty - sy);
            int stepX = sx < tx ? 1 : -1, stepY = sy < ty ? 1 : -1;
            int err = dx + dy;
            u.pathLen = 0;
            while ((bx != tx || by != ty) && u.pathLen < 256) {
                int e2 = 2 * err;
                if (e2 >= dy) { err += dy; bx += stepX; }
                if (e2 <= dx) { err += dx; by += stepY; }
                if (!inBounds(bx, by)) break;
                int bIdx = index(bx, by);
                if (rules.terrain[hotTerrain[bIdx]].isHabitable == 0) break;
                u.pathCells[u.pathLen++] = bIdx;
                if (u.type != UNIT_TANK && hotTeam[bIdx] != 0 && hotTeam[bIdx] != u.teamId) {
                    u.targetX = bx; u.targetY = by;
                    break;
                }
            }
            u.pathPos = 0;
            return u.pathLen > 0;
        }

        if (bestIdx == sIdx) return false;

        bfsRevPath.clear();
        int cur = bestIdx;
        while (cur != -1 && cur != sIdx) {
            bfsRevPath.pushBack(cur);
            cur = bfsParent[cur];
        }

        int totalSteps = bfsRevPath.size();
        int copyCount = totalSteps > 256 ? 256 : totalSteps;
        for (int i = 0; i < copyCount; ++i) u.pathCells[i] = bfsRevPath[totalSteps - 1 - i];
        u.pathLen = copyCount;
        u.pathPos = 0;
        if (!reached && copyCount > 0) {
            int finalIdx = u.pathCells[copyCount - 1];
            u.targetX = finalIdx % width;
            u.targetY = finalIdx / width;
        }
        return copyCount > 0;
    }

    inline bool isVulnerableRearCell(int idx) const {
        uint16_t t = hotTeam[idx];
        if (t == 0 || hotTerrain[idx] == TERRAIN_F) return false;
        const TeamConfig& cfg = getConfigSafe(t);
        int32_t thresh = (cfg.targetEquilibriumFP * 580) >> FP_SHIFT;
        return hotTroopsFP[idx] < thresh;
    }

    inline int32_t getTeamXpMultFP(uint16_t team) const {
        if (team == 0 || team >= teamExperienceFP.size()) return FP_ONE;
        int64_t xp = teamExperienceFP[team];
        if (xp <= 0) return FP_ONE;
        int64_t bonus = (static_cast<int64_t>(FP_ONE) * xp) / (xp + (24LL << FP_SHIFT));
        return FP_ONE + static_cast<int32_t>(bonus);
    }

    inline void pushActionEvent(uint16_t team, int32_t kind, int x, int y) {
        if (gameMode == MODE_SANDBOX) return;
        int slot = actionEventSeq & 15;
        ++actionEventSeq;
        actionEventRing[slot] = { actionEventSeq, static_cast<int32_t>(team), kind, x, y };
        if (actionEventCount < 16) ++actionEventCount;
    }

    inline void addTeamExperience(uint16_t team, int32_t deltaFP) {
        if (gameMode == MODE_SANDBOX || deltaFP <= 0 || team == 0 || team >= teamExperienceFP.size()) return;
        int64_t nextVal = static_cast<int64_t>(teamExperienceFP[team]) + deltaFP;
        if (nextVal > (500LL << FP_SHIFT)) nextVal = (500LL << FP_SHIFT);
        teamExperienceFP[team] = static_cast<int32_t>(nextVal);
    }

    inline int computeInvasionCostForArea(int nationArea) const {
        int c = 20 + (nationArea / 5);
        return c > 90 ? 90 : c;
    }

    inline int32_t getRequiredDispatchSurplusFP(int level) const {
        if (level <= 0) return FP_ONE * 4;
        if (level == 1) return FP_ONE * 8;
        return FP_ONE * 14;
    }

    int32_t computeLocalSurplusFP(int cx, int cy, uint16_t team, int radius) const {
        if (team == 0 || radius <= 0) return 0;
        if (radius > 6) radius = 6;
        const TeamConfig& cfg = getConfigSafe(team);
        int32_t eqRef = (cfg.targetEquilibriumFP * 768) >> FP_SHIFT;
        int minX = cx - radius; if (minX < 0) minX = 0;
        int maxX = cx + radius; if (maxX >= width) maxX = width - 1;
        int minY = cy - radius; if (minY < 0) minY = 0;
        int maxY = cy + radius; if (maxY >= height) maxY = height - 1;
        int64_t sum = 0;
        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - cy);
            int rBase = y * width;
            for (int x = minX; x <= maxX; ++x) {
                if (dy + absInt(x - cx) > radius) continue;
                int idx = rBase + x;
                if (hotTeam[idx] == team && hotTroopsFP[idx] > eqRef) {
                    sum += static_cast<int64_t>(hotTroopsFP[idx] - eqRef);
                }
            }
        }
        return sum > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(sum);
    }

    void notifyRearAlert(uint16_t victimTeam, int x, int y) {
        if (gameMode == MODE_SANDBOX || victimTeam == 0 || victimTeam >= teamRearAlerts.size()) return;
        if (!teamConfigs[victimTeam].isAI) return;
        if (!teamRearAlerts[victimTeam].active) {
            teamRearAlerts[victimTeam].active = true;
            teamRearAlerts[victimTeam].x = x;
            teamRearAlerts[victimTeam].y = y;
            teamRearAlerts[victimTeam].reactTick = currentTick + 12;
        }
    }

    void applyBeachheadAssault(int cx, int cy, uint16_t teamId, int32_t troopsFP, uint8_t unitType, int prevX, int prevY) {
        bool isTank = (unitType == UNIT_TANK);
        bool isPlane = (unitType == UNIT_PLANE);
        bool tankBonus = isTank && (!inBounds(prevX, prevY) || hotTerrain[index(prevX, prevY)] != TERRAIN_J);
        int32_t baseStrength = isPlane
            ? ((FP_ONE * 14) + (troopsFP * 3))
            : (tankBonus ? ((FP_ONE * 12) + ((troopsFP * 5) >> 1)) : ((FP_ONE * 3) + ((troopsFP * 3) >> 1)));
        int32_t perCellTroops = isPlane ? (troopsFP >> 1) : (troopsFP / (isTank ? 3 : 3));
        if (isPlane && perCellTroops < FP_ONE * 4) perCellTroops = FP_ONE * 4;
        else if (perCellTroops < FP_ONE * 2) perCellTroops = FP_ONE * 2;

        bool isRearBreak = false;
        bool isDenseFront = false;
        int tIdx = index(cx, cy);
        uint16_t enemyTeam = hotTeam[tIdx];
        if (gameMode != MODE_SANDBOX && enemyTeam != 0 && enemyTeam != teamId) {
            if (isVulnerableRearCell(tIdx) || isPlane) {
                isRearBreak = true;
                notifyRearAlert(enemyTeam, cx, cy);
            } else {
                const TeamConfig& eCfg = getConfigSafe(enemyTeam);
                if (hotTerrain[tIdx] == TERRAIN_F || currentGrid[tIdx].col.entrenchTicks >= 20 || hotTroopsFP[tIdx] >= eCfg.targetEquilibriumFP) {
                    isDenseFront = true;
                }
                if (hotTerrain[tIdx] == TERRAIN_C || currentGrid[tIdx].col.cityDist <= 4) {
                    notifyRearAlert(enemyTeam, cx, cy);
                }
            }
        }

        if (isPlane && enemyTeam != 0 && enemyTeam != teamId) {
            addTeamExperience(teamId, FP_ONE * 3);
        } else if (isRearBreak) {
            baseStrength = static_cast<int32_t>((static_cast<int64_t>(baseStrength) * 1434) >> FP_SHIFT);
            addTeamExperience(teamId, (FP_ONE * 5) >> 1);
        } else if (isDenseFront && unitType == UNIT_INFANTRY) {
            baseStrength = static_cast<int32_t>((static_cast<int64_t>(baseStrength) * 666) >> FP_SHIFT);
            perCellTroops = static_cast<int32_t>((static_cast<int64_t>(perCellTroops) * 614) >> FP_SHIFT);
            if (perCellTroops < FP_ONE) perCellTroops = FP_ONE;
        }

        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (!isTank && !isPlane && (absInt(dx) + absInt(dy) > 1)) continue;
                int nx = cx + dx, ny = cy + dy;
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (rules.terrain[hotTerrain[nIdx]].isColonizable != 0) {
                    int32_t str = (dx == 0 && dy == 0) ? baseStrength : ((baseStrength * 4) / 5);
                    addIntent(nx, ny, Impulse(teamId, str, DIR_UP, 1, perCellTroops));
                }
            }
        }

        int shockRad = isPlane ? 4 : (isRearBreak ? 3 : 2);
        uint8_t shockDur = isPlane ? 20 : (isRearBreak ? 14 : (isDenseFront && unitType == UNIT_INFANTRY ? 4 : 10));
        for (int dy = -shockRad; dy <= shockRad; ++dy) {
            for (int dx = -shockRad; dx <= shockRad; ++dx) {
                int dist = absInt(dx) + absInt(dy);
                if (dist > shockRad) continue;
                int nx = cx + dx, ny = cy + dy;
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (hotTeam[nIdx] != 0 && hotTeam[nIdx] != teamId) {
                    Cell& dCell = ensureDirty(nIdx);
                    if (dCell.col.disorgTimer < shockDur) dCell.col.disorgTimer = shockDur;
                    if (isPlane || isRearBreak || !isDenseFront || unitType != UNIT_INFANTRY) dCell.col.entrenchTicks = 0;
                    if (isPlane && dist <= 2) {
                        int32_t rem = (dCell.col.localTroopsFP * 614) >> FP_SHIFT;
                        dCell.col.localTroopsFP = rem < FP_ONE ? FP_ONE : rem;
                    }
                    markActiveNext(nIdx);
                }
            }
        }
    }

    void applyTankTrailStep(MobileUnit& u, int prevX, int prevY) {
        int cIdx = index(u.x, u.y);
        uint8_t terr = hotTerrain[cIdx];
        if (rules.terrain[terr].isColonizable == 0) return;
        bool noJungle = (!inBounds(prevX, prevY) || hotTerrain[index(prevX, prevY)] != TERRAIN_J);
        int32_t trailStrength = (FP_ONE * (noJungle ? 14 : 9)) + (u.troopsFP << 1);
        int32_t trailTroops = FP_ONE * 4;

        if (hotTeam[cIdx] != u.teamId) {
            uint16_t enemyTeam = hotTeam[cIdx];
            if (enemyTeam != 0 && terr == TERRAIN_F && currentGrid[cIdx].col.disorgTimer == 0) {
                // Bastion activo debilita fuertemente al tanque y se consume en el choque
                u.troopsFP -= (FP_ONE * 5);
                u.moveDelay = 3;
                Cell& fCell = ensureDirty(cIdx);
                fCell.terrain = TERRAIN_H;
                fCell.col.fortifyTimer = 0;
                fCell.col.disorgTimer = 14;
                topologyDirty = true;
                if (u.troopsFP >= FP_ONE * 2) {
                    // Si el tanque sobrevive y rompe el bastion, activa Inercia de Ruptura
                    if (u.teamId < teamBreakthroughTicks.size()) teamBreakthroughTicks[u.teamId] = 25;
                    damageTeamCohesion(enemyTeam, FP_ONE * 12, u.x, u.y);
                    addIntent(u.x, u.y, Impulse(u.teamId, trailStrength, DIR_UP, 1, trailTroops));
                }
            } else {
                addIntent(u.x, u.y, Impulse(u.teamId, trailStrength, DIR_UP, 1, trailTroops));
                if (enemyTeam != 0) {
                    int32_t attrit = hotTroopsFP[cIdx] >> 2;
                    if (terr == TERRAIN_F) attrit += FP_ONE * 2;
                    else if (attrit < (FP_ONE >> 1)) attrit = FP_ONE >> 1;
                    u.troopsFP -= attrit;
                }
            }
        }
        for (int d = 0; d < 4; ++d) {
            int nx = u.x + DX[d], ny = u.y + DY[d];
            if (!inBounds(nx, ny)) continue;
            int nIdx = index(nx, ny);
            if (rules.terrain[hotTerrain[nIdx]].isColonizable == 0) continue;
            if (hotTeam[nIdx] != u.teamId) {
                addIntent(nx, ny, Impulse(u.teamId, (trailStrength * 3) >> 2, static_cast<uint8_t>(d), 1, FP_ONE * 3));
                if (hotTeam[nIdx] != 0) {
                    Cell& dCell = ensureDirty(nIdx);
                    if (dCell.col.disorgTimer < 10) dCell.col.disorgTimer = 10;
                    dCell.col.entrenchTicks = 0;
                    markActiveNext(nIdx);
                }
            }
        }
    }

    void safeDisembarkGroundUnit(MobileUnit& u, int prevX, int prevY) {
        int curIdx = index(u.x, u.y);
        if (rules.terrain[hotTerrain[curIdx]].isColonizable != 0) {
            applyBeachheadAssault(u.x, u.y, u.teamId, u.troopsFP, u.type, prevX, prevY);
            u.active = 0;
            return;
        }
        for (int k = 0; k < 12; ++k) {
            int nx = u.x + DX2[k], ny = u.y + DY2[k];
            if (inBounds(nx, ny) && rules.terrain[hotTerrain[index(nx, ny)]].isColonizable != 0) {
                applyBeachheadAssault(nx, ny, u.teamId, u.troopsFP, u.type, prevX, prevY);
                u.active = 0;
                return;
            }
        }
        if (rules.terrain[hotTerrain[curIdx]].isHabitable != 0) {
            Cell& dCell = ensureDirty(curIdx);
            dCell.tr.team[DIR_RIGHT] = u.teamId;
            dCell.tr.strengthFP[DIR_RIGHT] += u.troopsFP;
            markActiveNext(curIdx);
        }
        u.active = 0;
    }

    void updateEconomyRates(bool addToTreasury) {
        int tCount = teamConfigs.size();
        for (int t = 1; t < tCount; ++t) teamProductiveCities[t] = 0;

        for (int ci = 0; ci < cityIndices.size(); ++ci) {
            int cIdx = cityIndices[ci];
            if (hotTerrain[cIdx] != TERRAIN_C || hotTeam[cIdx] == 0) continue;
            uint16_t team = hotTeam[cIdx];
            const TeamConfig& cfg = getConfigSafe(team);
            int32_t maxCap = static_cast<int32_t>((static_cast<int64_t>(cfg.maxCellTroopsFP) * rules.terrain[TERRAIN_C].capMultFP) >> FP_SHIFT);
            int cx = cIdx % width, cy = cIdx / width;
            if (hotTroopsFP[cIdx] >= (maxCap >> 3) && !hasEnemyWithinRadius(cx, cy, team, rules.cityWarBlockRadius)) {
                teamProductiveCities[team] += 1;
            }
        }

        int fortCounts[33];
        for (int k = 0; k < 33; ++k) fortCounts[k] = 0;
        if (gameMode != MODE_SANDBOX) {
            int totalCells = width * height;
            for (int i = 0; i < totalCells; ++i) {
                if (hotTerrain[i] == TERRAIN_F && hotTeam[i] > 0 && hotTeam[i] < 33) {
                    ++fortCounts[hotTeam[i]];
                }
            }
        }
        int totalPlayerUpg = playerHangarLevel;
        for (int u = 0; u < 6; ++u) totalPlayerUpg += playerUpgrades[u];
        int hangarUsed = 0;
        for (int hIdx = 0; hIdx < cityHangars.size(); ++hIdx) {
            if (cityHangars[hIdx].active && cityHangars[hIdx].teamId == static_cast<uint16_t>(playerTeamId)) ++hangarUsed;
        }

        for (int t = 1; t < tCount; ++t) {
            if (!teamConfigs[t].active) { teamIncomeFP[t] = 0; continue; }
            int fertile = teamFertileCells[t];
            int stdCells = teamAreas[t] - fertile - teamCityCounts[t];
            if (stdCells < 0) stdCells = 0;
            int32_t grossInc = stdCells * 16 + fertile * 88 + teamProductiveCities[t] * 640;
            if (gameMode == MODE_CAMPAIGN && t == playerTeamId) {
                grossInc = static_cast<int32_t>((static_cast<int64_t>(grossInc) * 1126) >> FP_SHIFT);
            }
            int32_t upkeep = 0;
            int capUnits = 350 + teamProductiveCities[t] * 150 + ((t == playerTeamId) ? totalPlayerUpg * 120 : 120);
            if (t < teamSupplyCap.size()) teamSupplyCap[t] = capUnits;
            if (gameMode != MODE_SANDBOX) {
                int64_t totalTroops = teamTroopsFP[t] >> FP_SHIFT;
                int64_t freeTroops = 90 + static_cast<int64_t>(teamAreas[t]) * 4 + static_cast<int64_t>(teamProductiveCities[t]) * 140;
                int64_t billable = totalTroops > freeTroops ? (totalTroops - freeTroops) : 0;
                int32_t troopUpkeep = static_cast<int32_t>(billable * 4);
                int32_t fortUpkeep = (t < 33 ? fortCounts[t] : 0) * 18;
                int32_t hangarUpkeep = (t == playerTeamId) ? (hangarUsed * 15) : 0;
                upkeep = troopUpkeep + fortUpkeep + hangarUpkeep;
                if (t < teamPostures.size() && teamPostures[t] == 0) {
                    upkeep = (upkeep * 358) >> FP_SHIFT; // -65% mantenimiento al Consolidar
                }
            }
            int32_t netInc = grossInc - upkeep;
            int64_t capFP = static_cast<int64_t>(capUnits) << FP_SHIFT;
            if (gameMode != MODE_SANDBOX && teamTreasuryFP[t] > capFP) {
                if (teamTreasuryFP[t] > (capFP << 1)) {
                    if (netInc > 0) netInc = (netInc * 154) >> FP_SHIFT;
                    int64_t excess = teamTreasuryFP[t] - (capFP << 1);
                    netInc -= static_cast<int32_t>(excess >> 9);
                } else if (netInc > 0) {
                    netInc >>= 1;
                }
            }
            teamIncomeFP[t] = netInc;
            if (addToTreasury) {
                teamTreasuryFP[t] += netInc;
                if (teamTreasuryFP[t] < 0) teamTreasuryFP[t] = 0;
            }
        }
    }

    int32_t consumeRadialSupply(int cx, int cy, uint16_t team, int radius, int32_t requestedFP, bool immediate = false) {
        if (radius <= 0 || requestedFP <= 0) return requestedFP;
        if (radius > 8) radius = 8;

        int minX = cx - radius; if (minX < 0) minX = 0;
        int maxX = cx + radius; if (maxX >= width) maxX = width - 1;
        int minY = cy - radius; if (minY < 0) minY = 0;
        int maxY = cy + radius; if (maxY >= height) maxY = height - 1;

        int64_t totalAvail = 0;
        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - cy);
            int rowBase = y * width;
            for (int x = minX; x <= maxX; ++x) {
                if (dy + absInt(x - cx) > radius) continue;
                int idx = rowBase + x;
                if (hotTeam[idx] == team) {
                    int32_t avail = hotTroopsFP[idx] - FP_ONE - (immediate ? 0 : getReserved(idx));
                    if (avail > 0) totalAvail += avail;
                }
            }
        }

        if (totalAvail < (FP_ONE >> 1)) return 0;

        int32_t remaining = (requestedFP < totalAvail) ? requestedFP : static_cast<int32_t>(totalAvail);
        int32_t collected = 0;

        for (int y = minY; y <= maxY && remaining > 0; ++y) {
            int dy = absInt(y - cy);
            int rowBase = y * width;
            for (int x = minX; x <= maxX && remaining > 0; ++x) {
                if (dy + absInt(x - cx) > radius) continue;
                int idx = rowBase + x;
                if (hotTeam[idx] == team) {
                    int32_t avail = hotTroopsFP[idx] - FP_ONE - (immediate ? 0 : getReserved(idx));
                    if (avail > 0) {
                        int32_t take = avail < remaining ? avail : remaining;
                        if (immediate) {
                            currentGrid[idx].col.localTroopsFP -= take;
                            hotTroopsFP[idx] = currentGrid[idx].col.localTroopsFP;
                            wakeCellAndRadius2Current(idx);
                            updateCellVisual(idx);
                        } else {
                            addReserved(idx, take);
                            addNetFlow(idx, -take);
                        }
                        remaining -= take;
                        collected += take;
                    }
                }
            }
        }
        return collected;
    }

    inline void computeCellCapacityAndEquilibrium(const Cell& c, const TeamConfig& cfg, int nSize, int cellIdx,
                                                  int32_t& outMaxCap, int32_t& outEqFP) const {
        const TerrainProps& tp = rules.terrain[c.terrain];
        int32_t maxCap = static_cast<int32_t>((static_cast<int64_t>(cfg.maxCellTroopsFP) * tp.capMultFP) >> FP_SHIFT);

        if (cfg.maxAreaLimit > 0 && nSize > (cfg.maxAreaLimit >> 1)) {
            int32_t ratioFP = static_cast<int32_t>((static_cast<int64_t>(nSize) << FP_SHIFT) / cfg.maxAreaLimit);
            if (ratioFP > FP_ONE) ratioFP = FP_ONE;
            int32_t factorFP = FP_ONE - (ratioFP >> 2);
            maxCap = static_cast<int32_t>((static_cast<int64_t>(maxCap) * factorFP) >> FP_SHIFT);
        }
        if (maxCap < FP_ONE) maxCap = FP_ONE;

        int64_t eq64 = (static_cast<int64_t>(cfg.targetEquilibriumFP) * tp.regenMultFP) >> FP_SHIFT;
        eq64 = (eq64 * c.growthFactor) >> GROWTH_SHIFT;
        if (gameMode != MODE_SANDBOX && cfg.organicExpansion && nSize > 24) {
            int32_t massBonus = (nSize - 24) * 24;
            if (massBonus > (FP_ONE * 5)) massBonus = FP_ONE * 5;
            maxCap += massBonus;
            eq64 += (massBonus >> 1);
        }
        if (c.col.cityDist <= rules.cityAdminRadius) eq64 += (FP_ONE * 2);
        if (gameMode != MODE_SANDBOX && nSize > 36 && c.col.borderDist >= 2 &&
            c.col.cityDist > rules.cityAdminRadius && c.terrain != TERRAIN_C) {
            eq64 = (eq64 * 640) >> FP_SHIFT;
        }
        if (c.terrain == TERRAIN_C) {
            eq64 = (static_cast<int64_t>(maxCap) * 3) >> 2;
            if (isCityInProduction(cellIdx)) eq64 = (eq64 * 768) >> FP_SHIFT;
        }
        int32_t eqFP = static_cast<int32_t>(eq64);
        if (eqFP < FP_ONE) eqFP = FP_ONE;
        if (eqFP > maxCap) eqFP = maxCap;

        outMaxCap = maxCap;
        outEqFP = eqFP;
    }

    void assignDefaultTeamColor(uint16_t teamId) {
        static const uint32_t PALETTE[6] = {
            packRGBA(37, 99, 235), packRGBA(220, 38, 38), packRGBA(5, 150, 105),
            packRGBA(124, 58, 237), packRGBA(217, 119, 6), packRGBA(8, 145, 178)
        };
        if (teamId >= 1 && teamId <= 6) teamConfigs[teamId].colorRGBA = PALETTE[teamId - 1];
        else {
            uint32_t h = static_cast<uint32_t>(teamId) * 2654435761u;
            teamConfigs[teamId].colorRGBA = packRGBA(60 + ((h >> 16) % 165), 60 + ((h >> 8) % 165), 60 + (h % 165));
        }
    }

    void ensureTeamExists(uint16_t teamId) {
        while (teamConfigs.size() <= static_cast<int>(teamId)) {
            uint16_t id = static_cast<uint16_t>(teamConfigs.size());
            teamConfigs.pushBack(TeamConfig());
            teamAreas.pushBack(0); teamFertileCells.pushBack(0); teamTroopsFP.pushBack(0);
            teamNationCounts.pushBack(0); teamCityCounts.pushBack(0);
            teamProductiveCities.pushBack(0); teamTreasuryFP.pushBack(0); teamIncomeFP.pushBack(0);
            teamOffensives.pushBack(OffensiveOrder()); teamExperienceFP.pushBack(0); teamRearAlerts.pushBack(RearAlert());
            teamPostures.pushBack(1);
            teamPlaneResearched.pushBack(0);
            teamArtilleryResearched.pushBack(0);
            teamTankResearched.pushBack(0);
            teamTankCooldown.pushBack(0);
            teamCohesionFP.pushBack(FP_ONE * 100);
            teamCollapseTicks.pushBack(0);
            teamBreakthroughTicks.pushBack(0);
            teamRescueCooldown.pushBack(0);
            teamDemobCooldown.pushBack(0);
            teamReqCooldown.pushBack(0);
            teamSupplyCap.pushBack(350);
            for (int ci = 0; ci < ACTION_CD_SLOTS; ++ci) teamActionCooldowns.pushBack(0);
            if (id > 0) assignDefaultTeamColor(id);
        }
        if (teamId > 0) teamConfigs[teamId].active = true;
    }

    inline uint32_t computeNonHabitableColor(int idx, uint8_t el) const {
        int x = idx % width, y = idx / width;
        uint32_t h = static_cast<uint32_t>(x * 374761393 + y * 668265263);
        h = (h ^ (h >> 13)) * 1274126177u;
        int jitter = static_cast<int>((h >> 24) & 15) - 7;

        if (el == 0) {
            auto h2 = [](int ix, int iy) -> int {
                uint32_t v = static_cast<uint32_t>(ix * 374761393 + iy * 668265263) ^ 0x9E3779B9u;
                v = (v ^ (v >> 13)) * 1274126177u;
                return static_cast<int>((v >> 16) & 255);
            };
            int gx = x >> 3, gy = y >> 3;
            int fx = x & 7, fy = y & 7;
            int v00 = h2(gx, gy), v10 = h2(gx + 1, gy);
            int v01 = h2(gx, gy + 1), v11 = h2(gx + 1, gy + 1);
            int top = v00 + (((v10 - v00) * fx) >> 3);
            int bot = v01 + (((v11 - v01) * fx) >> 3);
            int n = top + (((bot - top) * fy) >> 3);
            el = static_cast<uint8_t>(26 + ((n * 62) >> 8));
        }

        int r = 42, g = 58, b = 70;
        if (el < 55) {
            // Mar profundo: azul muerto oscuro
            int t = el;
            r = 32 + (t * 10) / 55;
            g = 46 + (t * 13) / 55;
            b = 58 + (t * 15) / 55;
            jitter /= 2;
        } else if (el < 95) {
            // Mar medio: azul apagado grisaceo
            int t = el - 55;
            r = 44 + (t * 14) / 40;
            g = 61 + (t * 17) / 40;
            b = 74 + (t * 18) / 40;
            jitter /= 2;
        } else if (el < 120) {
            // Costa / plataforma: azul muerto claro
            int t = el - 95;
            r = 62 + (t * 14) / 25;
            g = 82 + (t * 15) / 25;
            b = 95 + (t * 14) / 25;
            jitter /= 2;
        } else if (el < 156) {
            // Terreno arido / estribacion baja: cafe oscuro no saturado
            int t = el - 120;
            r = 84 + (t * 22) / 36;
            g = 74 + (t * 20) / 36;
            b = 64 + (t * 17) / 36;
        } else if (el < 186) {
            // Meseta / ladera media: cafe arenoso apagado
            int t = el - 156;
            r = 108 + (t * 24) / 30;
            g = 96 + (t * 22) / 30;
            b = 83 + (t * 20) / 30;
        } else if (el < 204) {
            // Roca de transicion alpina: piedra cafe-grisacea
            int t = el - 186;
            r = 142 + (t * 32) / 18;
            g = 133 + (t * 32) / 18;
            b = 122 + (t * 32) / 18;
        } else if (el < 226) {
            // Ladera nevada: blanco marfil suave
            int t = el - 204;
            r = 196 + (t * 32) / 22;
            g = 191 + (t * 32) / 22;
            b = 183 + (t * 34) / 22;
            jitter /= 2;
        } else {
            // Cumbre nevada: montana blanca
            int t = el - 226;
            r = 232 + (t * 18) / 30;
            g = 229 + (t * 18) / 30;
            b = 223 + (t * 19) / 30;
            jitter /= 3;
        }

        r += jitter; g += jitter; b += jitter;
        if (r < 0) r = 0; if (r > 255) r = 255;
        if (g < 0) g = 0; if (g > 255) g = 255;
        if (b < 0) b = 0; if (b > 255) b = 255;
        return packRGBA(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
    }

    void assignNonHabitableRelief(uint32_t seed) {
        int total = width * height;
        Core::DynamicArray<uint8_t> distLand(total);
        distLand.resize(total, 255);
        reusableQueue.clear();
        for (int i = 0; i < total; ++i) {
            if (currentGrid[i].terrain != TERRAIN_N) {
                distLand[i] = 0;
                reusableQueue.enqueue(i);
            }
        }
        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue();
            uint8_t nd = distLand[curr] < 250 ? static_cast<uint8_t>(distLand[curr] + 1) : 250;
            int cx = curr % width, cy = curr / width;
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (distLand[nIdx] == 255) {
                    distLand[nIdx] = nd;
                    reusableQueue.enqueue(nIdx);
                }
            }
        }
        auto hash2 = [&](int ix, int iy) -> int {
            uint32_t v = static_cast<uint32_t>(ix * 374761393 + iy * 668265263) ^ seed;
            v = (v ^ (v >> 13)) * 1274126177u;
            return static_cast<int>((v >> 16) & 255);
        };
        auto vNoise = [&](int x, int y, int shift) -> int {
            int gx = x >> shift, gy = y >> shift;
            int mask = (1 << shift) - 1;
            int fx = x & mask, fy = y & mask;
            int v00 = hash2(gx, gy), v10 = hash2(gx + 1, gy);
            int v01 = hash2(gx, gy + 1), v11 = hash2(gx + 1, gy + 1);
            int top = v00 + (((v10 - v00) * fx) >> shift);
            int bot = v01 + (((v11 - v01) * fx) >> shift);
            return top + (((bot - top) * fy) >> shift);
        };
        for (int y = 0; y < height; ++y) {
            int rowBase = y * width;
            for (int x = 0; x < width; ++x) {
                int idx = rowBase + x;
                if (currentGrid[idx].terrain != TERRAIN_N) continue;
                int macro = vNoise(x + 19, y + 37, 4);
                int detail = vNoise(x + 71, y + 13, 2);
                uint8_t dl = distLand[idx];
                int el = 60;
                if (macro < 108) {
                    if (dl <= 1) el = 98 + (detail >> 4);
                    else if (dl == 2) el = 60 + (detail >> 3);
                    else el = 18 + (detail >> 3);
                } else {
                    if (dl <= 1) el = 124 + ((detail * 56) >> 8);
                    else if (dl == 2) el = 162 + ((detail * 66) >> 8);
                    else el = 200 + ((detail * 52) >> 8);
                }
                if (el < 1) el = 1;
                if (el > 255) el = 255;
                currentGrid[idx].col.elevation = static_cast<uint8_t>(el);
            }
        }
    }

    inline void updateCellVisual(int i) {
        const Cell& c = currentGrid[i];
        uint32_t pxColor = packRGBA(38, 53, 66);
        if (c.terrain == TERRAIN_N) {
            pxColor = computeNonHabitableColor(i, c.col.elevation);
        }

        uint16_t displayTeam = 0;
        uint16_t flags = 0;
        int32_t displayVal = 0;
        uint8_t cDist = CITY_DISCONNECTED;

        if (c.isColonizableTerrain(rules)) {
            displayTeam = c.col.teamId;
            displayVal = c.col.localTroopsFP >> FP_SHIFT;
            cDist = c.col.cityDist;
            if (c.col.disorgTimer > 0) flags |= 32;
            if (c.col.structureType == STRUCT_AA) flags |= 256;
            if (c.col.beachheadTimer > 0) flags |= 512;

            if (c.col.teamId > 0) {
                const TeamConfig& cfg = getConfigSafe(c.col.teamId);
                uint32_t baseCol = cfg.colorRGBA;
                if (cfg.surgeThresholdFP > 0 && c.col.localTroopsFP >= cfg.surgeThresholdFP) flags |= 128;
                if (c.col.entrenchTicks >= 30) flags |= 2048;

                bool isDisconnected = (c.nationId > 0 && c.nationId < nationHasCity.size() &&
                                       nationHasCity[c.nationId] == 0 && totalCities > 0);
                if (isDisconnected) flags |= 4096;
                if (gameMode != MODE_SANDBOX && isVulnerableRearCell(i)) flags |= 16384;

                if (c.terrain != TERRAIN_F && c.col.disorgTimer == 0) {
                    int cx = i % width, cy = i / width;
                    for (int d = 0; d < 4; ++d) {
                        int nx = cx + DX[d], ny = cy + DY[d];
                        if (inBounds(nx, ny)) {
                            const Cell& nb = currentGrid[index(nx, ny)];
                            if (nb.terrain == TERRAIN_F && nb.col.teamId == c.col.teamId && nb.col.disorgTimer == 0) {
                                flags |= 8192;
                                break;
                            }
                        }
                    }
                }

                if (c.terrain == TERRAIN_C) {
                    uint8_t r = static_cast<uint8_t>(((baseCol & 255) + 250) >> 1);
                    uint8_t g = static_cast<uint8_t>((((baseCol >> 8) & 255) + 215) >> 1);
                    uint8_t b = static_cast<uint8_t>((((baseCol >> 16) & 255) + 40) >> 1);
                    pxColor = packRGBA(r, g, b);
                } else if (c.col.structureType == STRUCT_AA) {
                    pxColor = packRGBA(56, 189, 248);
                } else {
                    int32_t diffFP = c.col.localTroopsFP - cfg.targetEquilibriumFP;
                    int boost = (diffFP >> 7);
                    if (boost < -45) boost = -45;
                    if (boost > 55) boost = 55;
                    int r = static_cast<int>(baseCol & 255) + boost;
                    int g = static_cast<int>((baseCol >> 8) & 255) + boost;
                    int b = static_cast<int>((baseCol >> 16) & 255) + boost;
                    if (r < 15) r = 15; if (r > 255) r = 255;
                    if (g < 15) g = 15; if (g > 255) g = 255;
                    if (b < 15) b = 15; if (b > 255) b = 255;
                    if (isDisconnected) {
                        int luma = (r * 3 + g * 6 + b) / 10;
                        r = (r * 5 + luma * 5) / 10;
                        g = (g * 5 + luma * 5) / 10;
                        b = (b * 5 + luma * 5) / 10;
                    }
                    if (c.col.beachheadTimer > 0) {
                        r = (r * 3 + 56) >> 2;
                        g = (g * 3 + 225) >> 2;
                        b = (b * 3 + 245) >> 2;
                    }
                    pxColor = packRGBA(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
                }
            } else {
                int delta = (static_cast<int>(c.growthFactor) - 64) / 4;
                int r = 88, g = 136, b = 96; // Pradera natural
                if (c.terrain == TERRAIN_O)      { r = 167; g = 243; b = 208; }
                else if (c.terrain == TERRAIN_R) { r = 46; g = 139; b = 87; }   // Tierra fertil esmeralda
                else if (c.terrain == TERRAIN_F) { r = 120; g = 113; b = 108; } // Meseta fortificada piedra
                else if (c.terrain == TERRAIN_S) { r = 63; g = 82; b = 56; }    // Pantano musgo
                else if (c.terrain == TERRAIN_C) { r = 250; g = 204; b = 21; }  // Ciudad
                r += delta; if (r < 40) r = 40; if (r > 255) r = 255;
                g += delta; if (g < 40) g = 40; if (g > 255) g = 255;
                b += delta; if (b < 40) b = 40; if (b > 255) b = 255;
                pxColor = packRGBA(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
            }
        } else if (c.isHabitableTerrain(rules)) {
            if (c.terrain == TERRAIN_W) pxColor = packRGBA(125, 211, 252);
            else if (c.terrain == TERRAIN_J) pxColor = packRGBA(63, 98, 72);
            else pxColor = packRGBA(253, 230, 138);

            int32_t maxStr = 0, sumStr = 0;
            for (int d = 0; d < 4; ++d) {
                if (c.tr.team[d] != 0) {
                    flags |= static_cast<uint16_t>(1 | (1 << (d + 1)));
                    sumStr += c.tr.strengthFP[d];
                    if (c.tr.strengthFP[d] > maxStr) { maxStr = c.tr.strengthFP[d]; displayTeam = c.tr.team[d]; }
                }
            }
            if (c.getBattleTimer() > 0) { flags |= 64; pxColor = packRGBA(249, 115, 22); displayVal = sumStr >> FP_SHIFT; }
            else if ((flags & 1) != 0) { pxColor = getConfigSafe(displayTeam).colorRGBA; displayVal = sumStr >> FP_SHIFT; }
        }

        pixelBuffer[i] = pxColor;
        int base = i * 4;
        metaBuffer[base + 0] = static_cast<uint16_t>((c.terrain & 15) | ((c.getFlowDir() & 3) << 4) | (static_cast<uint16_t>(cDist) << 8));
        metaBuffer[base + 1] = displayTeam;
        metaBuffer[base + 2] = flags;
        if (displayVal < 0) displayVal = 0;
        if (displayVal > 65535) displayVal = 65535;
        metaBuffer[base + 3] = static_cast<uint16_t>(displayVal);
    }

    void updateAllVisuals() {
        for (int i = 0; i < width * height; ++i) updateCellVisual(i);
        visDirtyList.clear();
        nextStamp16(visDirtyStamp, curVisDirtyStamp);
        ++renderVersion;
    }

    void rebuildExportBuffers() {
        unitsExportBuf.clear();
        for (int i = 0; i < mobileUnits.size(); ++i) {
            const MobileUnit& u = mobileUnits[i];
            if (!u.active) continue;
            unitsExportBuf.pushBack(u.teamId); unitsExportBuf.pushBack(u.type);
            unitsExportBuf.pushBack(u.x); unitsExportBuf.pushBack(u.y);
            unitsExportBuf.pushBack(u.targetX); unitsExportBuf.pushBack(u.targetY);
            unitsExportBuf.pushBack(u.troopsFP >> FP_SHIFT);
        }

        prodExportBuf.clear();
        for (int i = 0; i < cityProductions.size(); ++i) {
            const CityProductionSlot& p = cityProductions[i];
            if (p.ticksRemaining <= 0) continue;
            prodExportBuf.pushBack(p.cellIdx % width); prodExportBuf.pushBack(p.cellIdx / width);
            prodExportBuf.pushBack(p.teamId); prodExportBuf.pushBack(p.unitType);
            prodExportBuf.pushBack(p.ticksRemaining); prodExportBuf.pushBack(p.totalTicks);
            prodExportBuf.pushBack(p.blockedByWar);
        }
        rebuildQueuedOrdersExport();
    }

    void rebuildQueuedOrdersExport() {
        queuedOrdersExportBuf.clear();
        QueuedTacticalOrder items[4];
        int count = 0;
        while (!tacticalOrderQueue.isEmpty() && count < 4) {
            items[count++] = tacticalOrderQueue.dequeue();
        }
        for (int i = 0; i < count; ++i) {
            tacticalOrderQueue.enqueue(items[i]);
            queuedOrdersExportBuf.pushBack(items[i].kind);
            queuedOrdersExportBuf.pushBack(items[i].ox);
            queuedOrdersExportBuf.pushBack(items[i].oy);
            queuedOrdersExportBuf.pushBack(items[i].tx);
            queuedOrdersExportBuf.pushBack(items[i].ty);
            queuedOrdersExportBuf.pushBack(items[i].param);
        }
    }

    void rebuildActiveSet() {
        nextActiveBits.fill(0);
        nextActiveCellCount = 0;

        for (int y = 0; y < height; ++y) {
            int rowBase = y * width;
            for (int x = 0; x < width; ++x) {
                int idx = rowBase + x;
                Cell& c = currentGrid[idx];
                if (!c.isHabitableTerrain(rules)) continue;
                if (!c.isColonizableTerrain(rules)) {
                    if (c.hasAnyTransit(rules) || c.getBattleTimer() > 0) markActiveNext(idx);
                    continue;
                }
                if (c.col.teamId == 0) continue;
                c.col.stableTicks = 0;
                const TeamConfig& cfg = getConfigSafe(c.col.teamId);
                if (cfg.organicExpansion || c.terrain == TERRAIN_C || c.col.emissionCooldown > 0 ||
                    c.col.disorgTimer > 0 || c.col.structureCooldown > 0) {
                    markActiveNext(idx);
                    continue;
                }
                for (int d = 0; d < 4; ++d) {
                    int nx = x + DX[d], ny = y + DY[d];
                    if (!inBounds(nx, ny)) continue;
                    int nIdx = index(nx, ny);
                    if (rules.terrain[hotTerrain[nIdx]].isHabitable != 0 &&
                        (rules.terrain[hotTerrain[nIdx]].isColonizable == 0 || hotTeam[nIdx] != c.col.teamId)) {
                        markActiveNext(idx);
                        break;
                    }
                }
            }
        }
        Core::swapValues(activeBits, nextActiveBits);
        activeCellCount = nextActiveCellCount;
    }

    int collectCityCandidatesInNation(int nationId, uint16_t team, int nSize, int64_t nTroopsFP, Core::DynamicArray<int32_t>* outCoords) {
        if (nSize < rules.cityMinNationArea) return -1;
        int maxGroupAllowed = (nSize / 10) > rules.cityMinGroupCells ? (nSize / 10) : (rules.cityMinGroupCells + 2);

        const TeamConfig& cfg = getConfigSafe(team);
        int32_t avgNationTroopsFP = static_cast<int32_t>(nTroopsFP / nSize);
        if (avgNationTroopsFP < FP_ONE) avgNationTroopsFP = FP_ONE;

        nextStamp16(auxStamp, curAuxStamp);
        uint16_t candMark = curAuxStamp;
        nextStamp16(auxStamp, curAuxStamp);
        uint16_t visitedMark = curAuxStamp;

        for (int m = 0; m < nationCellMembers.size(); ++m) {
            int idx = nationCellMembers[m];
            if (hotTerrain[idx] == TERRAIN_C || hotTroopsFP[idx] < avgNationTroopsFP) continue;

            int cx = idx % width, cy = idx / width;
            bool nearCity = false;
            for (int ci = 0; ci < cityIndices.size(); ++ci) {
                int cIdx = cityIndices[ci];
                if (hotTeam[cIdx] == team) {
                    if (absInt(cx - (cIdx % width)) + absInt(cy - (cIdx / width)) <= rules.cityExclusionRadius) {
                        nearCity = true; break;
                    }
                }
            }
            if (nearCity) continue;

            int64_t nbSum = 0;
            int nbCount = 0;
            for (int k = 0; k < 12; ++k) {
                int nx = cx + DX2[k], ny = cy + DY2[k];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (hotTeam[nIdx] == team) { nbSum += hotTroopsFP[nIdx]; ++nbCount; }
            }
            if (nbCount > 0) {
                int32_t nbAvg = static_cast<int32_t>((nbSum * INV12_LUT[nbCount]) >> 12);
                if (hotTroopsFP[idx] * 1024 >= nbAvg * 1100 || hotTroopsFP[idx] >= cfg.targetEquilibriumFP) {
                    auxStamp[idx] = candMark;
                }
            }
        }

        int firstBestIdx = -1;
        for (int m = 0; m < nationCellMembers.size(); ++m) {
            int startIdx = nationCellMembers[m];
            if (auxStamp[startIdx] != candMark) continue;

            subBfsQueue.clear();
            auxStamp[startIdx] = visitedMark;
            subBfsQueue.enqueue(startIdx);

            int groupCount = 0;
            int64_t sumX = 0, sumY = 0;
            int groupBuf[64];

            while (!subBfsQueue.isEmpty()) {
                int curr = subBfsQueue.dequeue();
                if (groupCount < 64) groupBuf[groupCount] = curr;
                ++groupCount;
                int gx = curr % width, gy = curr / width;
                sumX += gx; sumY += gy;

                for (int d = 0; d < 4; ++d) {
                    int nx = gx + DX[d], ny = gy + DY[d];
                    if (!inBounds(nx, ny)) continue;
                    int nIdx = index(nx, ny);
                    if (auxStamp[nIdx] == candMark) {
                        auxStamp[nIdx] = visitedMark;
                        subBfsQueue.enqueue(nIdx);
                    }
                }
            }

            if (groupCount >= rules.cityMinGroupCells && groupCount <= maxGroupAllowed) {
                int centX = static_cast<int>(sumX / groupCount);
                int centY = static_cast<int>(sumY / groupCount);
                int bestIdx = -1, bestDist = 0x7FFFFFFF;
                int32_t bestTroops = -1;
                int limit = groupCount < 64 ? groupCount : 64;
                for (int g = 0; g < limit; ++g) {
                    int candIdx = groupBuf[g];
                    int32_t tr = hotTroopsFP[candIdx];
                    int dist = absInt((candIdx % width) - centX) + absInt((candIdx / width) - centY);
                    if (tr > bestTroops || (tr == bestTroops && dist < bestDist) ||
                        (tr == bestTroops && dist == bestDist && candIdx < bestIdx)) {
                        bestTroops = tr; bestDist = dist; bestIdx = candIdx;
                    }
                }
                if (bestIdx >= 0) {
                    if (firstBestIdx < 0) firstBestIdx = bestIdx;
                    if (outCoords) {
                        outCoords->pushBack(bestIdx % width);
                        outCoords->pushBack(bestIdx / width);
                    }
                }
            }
        }
        return firstBestIdx;
    }

    void computeTopologyAndTelemetry(bool checkAutoCities = true) {
        if (chunksDirty) {
            syncAllHotCells();
            rebuildChunkOccupancy();
        }

        // 1. Reinicio selectivo solo sobre bloques 16x16 ocupados
        for (int cy = 0; cy < chunkH; ++cy) {
            int y0 = cy << CHUNK_SHIFT;
            int y1 = y0 + CHUNK_SIZE; if (y1 > height) y1 = height;
            int chunkRow = cy * chunkW;
            for (int cx = 0; cx < chunkW; ++cx) {
                if (chunkOccupiedCount[chunkRow + cx] == 0) continue;
                int x0 = cx << CHUNK_SHIFT;
                int x1 = x0 + CHUNK_SIZE; if (x1 > width) x1 = width;
                for (int y = y0; y < y1; ++y) {
                    int rowBase = y * width;
                    for (int x = x0; x < x1; ++x) {
                        int idx = rowBase + x;
                        Cell& cell = currentGrid[idx];
                        cell.nationId = 0;
                        hotNationId[idx] = 0;
                        if (rules.terrain[hotTerrain[idx]].isColonizable != 0) {
                            cell.col.cityDist = CITY_DISCONNECTED;
                            cell.col.borderDist = BORDER_DEEP;
                        }
                    }
                }
            }
        }

        nationSizes.clear(); nationTroopsFP.clear(); nationEmitForceFP.clear();
        nationTeams.clear(); nationHasCity.clear(); nationCityCounts.clear(); nationAttackMultFP.clear(); nationDefenseMultFP.clear();
        nationCentroidX.clear(); nationCentroidY.clear();
        cityIndices.clear(); aaIndices.clear(); borderSeeds.clear();

        nationSizes.pushBack(0); nationTroopsFP.pushBack(0); nationEmitForceFP.pushBack(0);
        nationTeams.pushBack(0); nationHasCity.pushBack(0); nationCityCounts.pushBack(0); nationAttackMultFP.pushBack(FP_ONE); nationDefenseMultFP.pushBack(FP_ONE);
        nationCentroidX.pushBack(0.0f); nationCentroidY.pushBack(0.0f);

        for (int t = 0; t < teamAreas.size(); ++t) {
            teamAreas[t] = 0; teamFertileCells[t] = 0; teamTroopsFP[t] = 0;
            teamNationCounts[t] = 0; teamCityCounts[t] = 0;
        }

        totalNations = 0;
        totalCities = 0;

        // 2. Componentes conexas saltando bloques 16x16 vacios y leyendo arreglos SoA
        for (int cy = 0; cy < chunkH; ++cy) {
            int y0 = cy << CHUNK_SHIFT;
            int y1 = y0 + CHUNK_SIZE; if (y1 > height) y1 = height;
            int chunkRow = cy * chunkW;
            for (int cx = 0; cx < chunkW; ++cx) {
                if (chunkOccupiedCount[chunkRow + cx] == 0) continue;
                int x0 = cx << CHUNK_SHIFT;
                int x1 = x0 + CHUNK_SIZE; if (x1 > width) x1 = width;

                for (int y = y0; y < y1; ++y) {
                    int rowBase = y * width;
                    for (int x = x0; x < x1; ++x) {
                        int startIdx = rowBase + x;
                        if (hotTeam[startIdx] == 0 || hotNationId[startIdx] != 0) continue;

                        ++totalNations;
                        uint16_t team = hotTeam[startIdx];
                        int sizeCount = 0, fertileCount = 0;
                        int64_t troopSumFP = 0, sumX = 0, sumY = 0;
                        uint8_t hasCity = 0;
                        int localCities = 0;

                        nationCellMembers.clear();
                        reusableQueue.clear();
                        currentGrid[startIdx].nationId = totalNations;
                        hotNationId[startIdx] = totalNations;
                        reusableQueue.enqueue(startIdx);

                        while (!reusableQueue.isEmpty()) {
                            int currIdx = reusableQueue.dequeue();
                            Cell& currCell = currentGrid[currIdx];
                            int gx = currIdx % width, gy = currIdx / width;

                            nationCellMembers.pushBack(currIdx);
                            ++sizeCount;
                            uint8_t terr = hotTerrain[currIdx];
                            if (terr == TERRAIN_R) ++fertileCount;
                            troopSumFP += hotTroopsFP[currIdx];
                            sumX += gx; sumY += gy;

                            if (terr == TERRAIN_C) {
                                hasCity = 1;
                                ++localCities;
                                cityIndices.pushBack(currIdx);
                                ++totalCities;
                                if (team < teamCityCounts.size()) teamCityCounts[team] += 1;
                            }
                            if (currCell.col.structureType == STRUCT_AA) aaIndices.pushBack(currIdx);

                            bool isBorder = false;
                            for (int d = 0; d < 4; ++d) {
                                int nx = gx + DX[d], ny = gy + DY[d];
                                if (!inBounds(nx, ny)) continue;
                                int nIdx = index(nx, ny);
                                if (rules.terrain[hotTerrain[nIdx]].isHabitable == 0) continue;
                                if (hotTeam[nIdx] == team) {
                                    if (hotNationId[nIdx] == 0) {
                                        currentGrid[nIdx].nationId = totalNations;
                                        hotNationId[nIdx] = totalNations;
                                        reusableQueue.enqueue(nIdx);
                                    }
                                } else {
                                    isBorder = true;
                                }
                            }
                            if (isBorder) {
                                currCell.col.borderDist = 0;
                                borderSeeds.pushBack(currIdx);
                            }
                        }

                        float centX = (static_cast<float>(sumX) / static_cast<float>(sizeCount)) + 0.5f;
                        float centY = (static_cast<float>(sumY) / static_cast<float>(sizeCount)) + 0.5f;

                        nationSizes.pushBack(sizeCount);
                        nationTroopsFP.pushBack(troopSumFP);
                        nationEmitForceFP.pushBack(computeNationEmitForce(team, sizeCount, troopSumFP));
                        nationTeams.pushBack(team);
                        nationHasCity.pushBack(hasCity);
                        nationCityCounts.pushBack(localCities);
                        int32_t atkMult = FP_ONE;
                        const TeamConfig& tCfg = getConfigSafe(team);
                        if (gameMode != MODE_SANDBOX && tCfg.organicExpansion) {
                            int32_t sizeMult = 666 + (920 * 48) / (sizeCount + 48);
                            int32_t xpMult = getTeamXpMultFP(team);
                            atkMult = static_cast<int32_t>((static_cast<int64_t>(sizeMult) * xpMult) >> FP_SHIFT);
                            if (team < teamBreakthroughTicks.size() && teamBreakthroughTicks[team] > 0) {
                                atkMult = static_cast<int32_t>((static_cast<int64_t>(atkMult) * 1331) >> FP_SHIFT);
                            }
                        }
                        nationAttackMultFP.pushBack(atkMult);
                        nationDefenseMultFP.pushBack(FP_ONE + localCities * 96);
                        nationCentroidX.pushBack(centX);
                        nationCentroidY.pushBack(centY);

                        if (team < teamAreas.size()) {
                            teamAreas[team] += sizeCount;
                            teamFertileCells[team] += fertileCount;
                            teamTroopsFP[team] += troopSumFP;
                            teamNationCounts[team] += 1;
                        }

                        const TeamConfig& cfg = getConfigSafe(team);
                        bool allowAuto = checkAutoCities && cfg.autoCityFounding && cfg.organicExpansion &&
                                         !(gameMode == MODE_CAMPAIGN && team == static_cast<uint16_t>(playerTeamId));
                        if (allowAuto) {
                            int bestCityIdx = collectCityCandidatesInNation(totalNations, team, sizeCount, troopSumFP, nullptr);
                            if (bestCityIdx >= 0 && (gameMode != MODE_CAMPAIGN || spendTreasury(team, COST_FOUND_CITY))) {
                                Cell before = currentGrid[bestCityIdx];
                                currentGrid[bestCityIdx].terrain = TERRAIN_C;
                                currentGrid[bestCityIdx].col.cityCollapseTimer = 0;
                                hotTerrain[bestCityIdx] = TERRAIN_C;
                                if (historyTree.isInTransaction()) historyTree.recordChange(bestCityIdx, before, currentGrid[bestCityIdx]);
                                cityIndices.pushBack(bestCityIdx);
                                nationHasCity[totalNations] = 1;
                                if (team < teamCityCounts.size()) teamCityCounts[team] += 1;
                                ++totalCities;
                                pushActionEvent(team, 4, bestCityIdx % width, bestCityIdx / width);
                                wakeCellAndRadius2Current(bestCityIdx);
                                markVisualDirty(bestCityIdx);
                            }
                        }
                    }
                }
            }
        }

        // 3. BFS multifuente desde ciudades
        reusableQueue.clear();
        for (int ci = 0; ci < cityIndices.size(); ++ci) {
            int cIdx = cityIndices[ci];
            currentGrid[cIdx].col.cityDist = 0;
            reusableQueue.enqueue(cIdx);
        }

        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue();
            uint16_t cTeam = hotTeam[curr];
            uint8_t nextDist = currentGrid[curr].col.cityDist < 254 ? static_cast<uint8_t>(currentGrid[curr].col.cityDist + 1) : 254;
            int gx = curr % width, gy = curr / width;
            for (int d = 0; d < 4; ++d) {
                int nx = gx + DX[d], ny = gy + DY[d];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if ((hotTeam[nIdx] == cTeam || hotTerrain[nIdx] == TERRAIN_T) && currentGrid[nIdx].col.cityDist == CITY_DISCONNECTED) {
                    currentGrid[nIdx].col.cityDist = nextDist;
                    reusableQueue.enqueue(nIdx);
                }
            }
        }

        // 4. BFS multifuente acotado desde fronteras (radio max 5)
        reusableQueue.clear();
        for (int bi = 0; bi < borderSeeds.size(); ++bi) {
            int bIdx = borderSeeds[bi];
            wakeActiveCurrent(bIdx);
            reusableQueue.enqueue(bIdx);
        }

        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue();
            uint16_t cTeam = hotTeam[curr];
            uint8_t nextDist = static_cast<uint8_t>(currentGrid[curr].col.borderDist + 1);
            if (nextDist >= BORDER_DEEP) continue;
            int gx = curr % width, gy = curr / width;
            for (int d = 0; d < 4; ++d) {
                int nx = gx + DX[d], ny = gy + DY[d];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (hotTeam[nIdx] == cTeam && currentGrid[nIdx].col.borderDist > nextDist) {
                    currentGrid[nIdx].col.borderDist = nextDist;
                    if (nextDist < 5) wakeActiveCurrent(nIdx);
                    reusableQueue.enqueue(nIdx);
                }
            }
        }

        // 5. Grafo territorial saltando bloques vacios
        graphNodesBuf.clear();
        for (int n = 1; n <= totalNations; ++n) {
            graphNodesBuf.pushBack(nationCentroidX[n]);
            graphNodesBuf.pushBack(nationCentroidY[n]);
            graphNodesBuf.pushBack(static_cast<float>(nationTeams[n]));
            graphNodesBuf.pushBack(static_cast<float>(nationSizes[n]));
            graphNodesBuf.pushBack(static_cast<float>(nationTroopsFP[n]) / static_cast<float>(FP_ONE));
        }

        graphEdgesBuf.clear();
        reusableAdj.resize(totalNations + 1, NeighborList());
        for (int n = 0; n <= totalNations; ++n) reusableAdj[n].count = 0;

        for (int cy = 0; cy < chunkH; ++cy) {
            int y0 = cy << CHUNK_SHIFT;
            int y1 = y0 + CHUNK_SIZE; if (y1 > height) y1 = height;
            int chunkRow = cy * chunkW;
            for (int cx = 0; cx < chunkW; ++cx) {
                if (chunkOccupiedCount[chunkRow + cx] == 0) continue;
                int x0 = cx << CHUNK_SHIFT;
                int x1 = x0 + CHUNK_SIZE; if (x1 > width) x1 = width;
                for (int y = y0; y < y1; ++y) {
                    int rowBase = y * width;
                    for (int x = x0; x < x1; ++x) {
                        int nA = hotNationId[rowBase + x];
                        if (nA <= 0) continue;
                        if (x + 1 < width) {
                            int nB = hotNationId[rowBase + x + 1];
                            if (nB > 0 && nB != nA) {
                                int lo = nA < nB ? nA : nB, hi = nA < nB ? nB : nA;
                                if (!reusableAdj[lo].contains(hi)) {
                                    reusableAdj[lo].add(hi);
                                    graphEdgesBuf.pushBack(nationCentroidX[lo]); graphEdgesBuf.pushBack(nationCentroidY[lo]);
                                    graphEdgesBuf.pushBack(nationCentroidX[hi]); graphEdgesBuf.pushBack(nationCentroidY[hi]);
                                }
                            }
                        }
                        if (y + 1 < height) {
                            int nB = hotNationId[rowBase + width + x];
                            if (nB > 0 && nB != nA) {
                                int lo = nA < nB ? nA : nB, hi = nA < nB ? nB : nA;
                                if (!reusableAdj[lo].contains(hi)) {
                                    reusableAdj[lo].add(hi);
                                    graphEdgesBuf.pushBack(nationCentroidX[lo]); graphEdgesBuf.pushBack(nationCentroidY[lo]);
                                    graphEdgesBuf.pushBack(nationCentroidX[hi]); graphEdgesBuf.pushBack(nationCentroidY[hi]);
                                }
                            }
                        }
                    }
                }
            }
        }
        for (int t = 1; t < teamOffensives.size(); ++t) {
            if (teamOffensives[t].active && teamOffensives[t].anchorIdx >= 0 && teamOffensives[t].anchorIdx < width * height) {
                int aIdx = teamOffensives[t].anchorIdx;
                if (hotTeam[aIdx] == static_cast<uint16_t>(t) && hotNationId[aIdx] > 0) {
                    teamOffensives[t].nationId = hotNationId[aIdx];
                } else {
                    teamOffensives[t].active = false;
                }
            }
        }
        updateEconomyRates(false);
        for (int cy = 0; cy < chunkH; ++cy) {
            int y0 = cy << CHUNK_SHIFT, y1 = y0 + CHUNK_SIZE; if (y1 > height) y1 = height;
            int chunkRow = cy * chunkW;
            for (int cx = 0; cx < chunkW; ++cx) {
                if (chunkOccupiedCount[chunkRow + cx] == 0) continue;
                int x0 = cx << CHUNK_SHIFT, x1 = x0 + CHUNK_SIZE; if (x1 > width) x1 = width;
                for (int y = y0; y < y1; ++y) {
                    int rowBase = y * width;
                    for (int x = x0; x < x1; ++x) {
                        int idx = rowBase + x;
                        uint16_t tm = hotTeam[idx];
                        if (tm == 0) continue;
                        int nId = hotNationId[idx];
                        bool wasDisc = (metaBuffer[idx * 4 + 2] & 4096) != 0;
                        bool nowDisc = (nId > 0 && nId < nationHasCity.size() && nationHasCity[nId] == 0 && totalCities > 0);
                        bool wasVuln = (metaBuffer[idx * 4 + 2] & 16384) != 0;
                        bool nowVuln = (gameMode != MODE_SANDBOX && isVulnerableRearCell(idx));
                        if (wasDisc != nowDisc || wasVuln != nowVuln) markVisualDirty(idx);
                    }
                }
            }
        }
        topologyDirty = false;
        softTopologyDirty = false;
    }

    // Defensa regional con cache por tick y lecturas SoA
    int64_t computeRegionalDefenseFP(int targetX, int targetY, uint16_t defTeam, int defNationId) {
        int tIdx = index(targetX, targetY);
        if (defCacheStamp[tIdx] == curDefCacheStamp) {
            return defCacheFP[tIdx];
        }

        int64_t regionalSum = 0;
        int rad = rules.cityAdminRadius;
        int minX = targetX - rad; if (minX < 0) minX = 0;
        int maxX = targetX + rad; if (maxX >= width) maxX = width - 1;
        int minY = targetY - rad; if (minY < 0) minY = 0;
        int maxY = targetY + rad; if (maxY >= height) maxY = height - 1;

        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - targetY);
            int rowBase = y * width;
            for (int x = minX; x <= maxX; ++x) {
                int dist = dy + absInt(x - targetX);
                if (dist > rad) continue;
                int idx = rowBase + x;
                if (hotTeam[idx] == defTeam && hotNationId[idx] == defNationId) {
                    int64_t contrib = hotTroopsFP[idx];
                    if (dist <= 1) contrib += (contrib >> 1);
                    regionalSum += contrib;
                }
            }
        }
        const Cell& targetCell = currentGrid[tIdx];
        if (targetCell.col.disorgTimer == 0) {
            if (hotTerrain[tIdx] == TERRAIN_F) {
                regionalSum = (regionalSum * 2304) >> FP_SHIFT; // Bastion: 2.25x defensa regional
            } else {
                for (int d = 0; d < 4; ++d) {
                    int nx = targetX + DX[d], ny = targetY + DY[d];
                    if (inBounds(nx, ny)) {
                        int nIdx = index(nx, ny);
                        if (hotTeam[nIdx] == defTeam && hotTerrain[nIdx] == TERRAIN_F && currentGrid[nIdx].col.disorgTimer == 0) {
                            regionalSum = (regionalSum * 1382) >> FP_SHIFT; // Aura de bastion: +35%
                            break;
                        }
                    }
                }
            }
        }
        if (targetCell.col.cityDist <= rules.cityAdminRadius) {
            regionalSum += (regionalSum >> 2); // Ancla logistica de ciudad: +25% defensa
        }
        if (targetCell.col.beachheadTimer > 0) {
            int64_t bhFloor = static_cast<int64_t>(hotTroopsFP[tIdx]) * 3;
            if (regionalSum < bhFloor) regionalSum = bhFloor;
        }

        if (defNationId > 0 && defNationId < nationDefenseMultFP.size()) regionalSum = (regionalSum * nationDefenseMultFP[defNationId]) >> FP_SHIFT;
        regionalSum = (regionalSum * getConfigSafe(defTeam).defenseMultFP) >> FP_SHIFT;
        if (gameMode != MODE_SANDBOX && defTeam < teamCollapseTicks.size() && teamCollapseTicks[defTeam] > 0) {
            regionalSum = (regionalSum * 614) >> FP_SHIFT; // -40% defensa en Colapso Sistemico
        }
        if (regionalSum <= 0) regionalSum = FP_ONE;

        defCacheStamp[tIdx] = curDefCacheStamp;
        defCacheFP[tIdx] = regionalSum;
        return regionalSum;
    }

    int64_t computeRegionalAttackFP(int srcX, int srcY, uint16_t atkTeam, int atkNationId) const {
        int64_t regionalSum = 0;
        int rad = rules.cityAdminRadius;
        int minX = srcX - rad; if (minX < 0) minX = 0;
        int maxX = srcX + rad; if (maxX >= width) maxX = width - 1;
        int minY = srcY - rad; if (minY < 0) minY = 0;
        int maxY = srcY + rad; if (maxY >= height) maxY = height - 1;

        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - srcY);
            int rowBase = y * width;
            for (int x = minX; x <= maxX; ++x) {
                int dist = dy + absInt(x - srcX);
                if (dist > rad) continue;
                int idx = rowBase + x;
                if (hotTeam[idx] == atkTeam && hotNationId[idx] == atkNationId) {
                    int64_t contrib = hotTroopsFP[idx];
                    if (dist <= 1) contrib += (contrib >> 1);
                    regionalSum += contrib;
                }
            }
        }
        return regionalSum > 0 ? regionalSum : FP_ONE;
    }

    int64_t computeEffectiveDefenseTauFP(int tx, int ty, uint16_t atkTeam, const Cell& target, bool ignoreSurge = false) const {
        const TeamConfig& atkCfg = getConfigSafe(atkTeam);
        const TeamConfig& defCfg = getConfigSafe(target.col.teamId);
        const TerrainProps& ttp = rules.terrain[target.terrain];

        if (target.col.beachheadTimer > 0) {
            return static_cast<int64_t>(atkCfg.conquestThresholdFP) + (FP_ONE >> 1);
        }
        bool targetCutOff = (target.col.disorgTimer > 0) ||
                            (target.nationId > 0 && nationHasCity[target.nationId] == 0 && totalCities > 0);
        if (targetCutOff) return 0;

        int enemySides = 0;
        bool bastionAura = false;
        for (int d = 0; d < 4; ++d) {
            int nx = tx + DX[d], ny = ty + DY[d];
            if (!inBounds(nx, ny)) continue;
            int nIdx = index(nx, ny);
            uint16_t nbTeam = hotTeam[nIdx];
            if (nbTeam != 0) {
                if (nbTeam != target.col.teamId) ++enemySides;
                else if (hotTerrain[nIdx] == TERRAIN_F) bastionAura = true;
            }
        }
        if (enemySides >= 3) return 0;

        int64_t tau = (static_cast<int64_t>(atkCfg.conquestThresholdFP) * ttp.defMultFP) >> FP_SHIFT;
        tau = (tau * target.col.defenseFactor) >> GROWTH_SHIFT;
        tau = (tau * defCfg.defenseMultFP) >> FP_SHIFT;
        if (rules.maxEntrenchTicks > 0 && target.col.entrenchTicks > 0) {
            tau += (tau * target.col.entrenchTicks) / (rules.maxEntrenchTicks * 2);
        }
        if (bastionAura) tau += (tau >> 2);
        if (!ignoreSurge && defCfg.surgeThresholdFP > 0 && target.col.localTroopsFP >= defCfg.surgeThresholdFP) {
            tau += (tau >> 1);
        }
        return tau;
    }

    void damageTeamCohesion(uint16_t team, int32_t lossFP, int evX, int evY) {
        if (gameMode == MODE_SANDBOX || team == 0 || team >= teamCohesionFP.size() || lossFP <= 0) return;
        int32_t nextC = teamCohesionFP[team] - lossFP;
        if (nextC < 0) nextC = 0;
        teamCohesionFP[team] = nextC;
        if (nextC < (FP_ONE * 25) && team < teamCollapseTicks.size() && teamCollapseTicks[team] == 0) {
            teamCollapseTicks[team] = 100;
            int total = width * height;
            for (int i = 0; i < total; ++i) {
                if (hotTeam[i] == team && currentGrid[i].col.borderDist <= 1) {
                    Cell& dCell = ensureDirty(i);
                    dCell.col.entrenchTicks = 0;
                    if (dCell.col.disorgTimer < 25) dCell.col.disorgTimer = 25;
                    markActiveNext(i);
                }
            }
            pushActionEvent(team, 9, evX, evY);
        }
    }

    void triggerProvincialCollapse(int cityX, int cityY, uint16_t fallenTeam) {
        int rad = rules.cityCollapseRadius;
        int minX = cityX - rad; if (minX < 0) minX = 0;
        int maxX = cityX + rad; if (maxX >= width) maxX = width - 1;
        int minY = cityY - rad; if (minY < 0) minY = 0;
        int maxY = cityY + rad; if (maxY >= height) maxY = height - 1;
        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - cityY);
            int rowBase = y * width;
            for (int x = minX; x <= maxX; ++x) {
                if (dy + absInt(x - cityX) > rad) continue;
                int idx = rowBase + x;
                if (hotTeam[idx] == fallenTeam) {
                    Cell& dCell = ensureDirty(idx);
                    dCell.col.localTroopsFP = (dCell.col.localTroopsFP >> 1) < FP_ONE ? FP_ONE : (dCell.col.localTroopsFP >> 1);
                    dCell.col.disorgTimer = 12;
                    dCell.col.entrenchTicks = 0;
                    markCellAndRadius2Active(idx);
                }
            }
        }
    }

    void processCityProductions() {
        for (int i = 0; i < cityProductions.size(); ++i) {
            CityProductionSlot& p = cityProductions[i];
            if (p.ticksRemaining <= 0) continue;
            if (hotTerrain[p.cellIdx] != TERRAIN_C || hotTeam[p.cellIdx] != p.teamId) { p.ticksRemaining = 0; continue; }

            int cx = p.cellIdx % width, cy = p.cellIdx / width;
            if (hasEnemyWithinRadius(cx, cy, p.teamId, rules.cityWarBlockRadius)) { p.blockedByWar = 1; continue; }
            p.blockedByWar = 0;
            --p.ticksRemaining;

            if (p.ticksRemaining <= 0) {
                if (p.targetX < 0) {
                    HangarSlot hs;
                    hs.active = 1; hs.unitType = p.unitType; hs.teamId = p.teamId;
                    hs.cityIdx = p.cellIdx; hs.originX = cx; hs.originY = cy;
                    hs.targetX = -1; hs.targetY = -1; hs.payloadTroopsFP = p.payloadTroopsFP;
                    bool stored = false;
                    for (int hIdx = 0; hIdx < cityHangars.size(); ++hIdx) {
                        if (!cityHangars[hIdx].active) { cityHangars[hIdx] = hs; stored = true; break; }
                    }
                    if (!stored) cityHangars.pushBack(hs);
                    pushActionEvent(p.teamId, 3, cx, cy);
                } else {
                    MobileUnit u;
                    u.teamId = p.teamId; u.type = p.unitType; u.active = 1;
                    u.troopsFP = p.payloadTroopsFP;
                    u.siegeAmmo = (p.unitType == UNIT_ARTILLERY) ? 36 : 0;

                    bool isAir = (p.unitType == UNIT_PLANE);
                    if (isAir) u.initAirPath(cx, cy, p.targetX, p.targetY);
                    else computeGroundPath(cx, cy, p.targetX, p.targetY, u);
                    spawnMobileUnit(u);
                    pushActionEvent(p.teamId, 3, cx, cy);
                }
            }
        }
    }

    bool tryInterceptAirUnit(MobileUnit& u) {
        for (int i = 0; i < aaIndices.size(); ++i) {
            int aIdx = aaIndices[i];
            uint16_t aaTeam = hotTeam[aIdx];
            if (aaTeam == 0 || aaTeam == u.teamId || currentGrid[aIdx].col.structureCooldown > 0) continue;
            if (absInt(u.x - (aIdx % width)) + absInt(u.y - (aIdx / width)) <= rules.aaRadius) {
                ensureDirty(aIdx).col.structureCooldown = static_cast<uint8_t>(rules.aaCooldown);
                markActiveNext(aIdx);
                u.active = 0;
                return true;
            }
        }
        return false;
    }

    void destroyEnemyArtilleryNear(int cx, int cy, uint16_t atkTeam) {
        for (int j = 0; j < mobileUnits.size(); ++j) {
            MobileUnit& mu = mobileUnits[j];
            if (!mu.active || mu.type != UNIT_ARTILLERY || mu.teamId == atkTeam) continue;
            if (absInt(mu.x - cx) + absInt(mu.y - cy) <= 3) {
                mu.active = 0;
                addTeamExperience(atkTeam, FP_ONE * 5);
                pushActionEvent(atkTeam, 1, mu.x, mu.y);
            }
        }
    }

    void processMobileUnits() {
        for (int i = 0; i < mobileUnits.size(); ++i) {
            MobileUnit& u = mobileUnits[i];
            if (!u.active) continue;

            bool isAir = (u.type == UNIT_PLANE);
            if (isAir) {
                for (int step = 0; step < 2 && u.active; ++step) {
                    if (tryInterceptAirUnit(u)) break;
                    if (!u.stepBresenham()) {
                        if (u.type == UNIT_PLANE) {
                            destroyEnemyArtilleryNear(u.x, u.y, u.teamId);
                            if (rules.terrain[hotTerrain[index(u.x, u.y)]].isColonizable != 0) {
                                applyBeachheadAssault(u.x, u.y, u.teamId, u.troopsFP, u.type, -1, -1);
                                pushActionEvent(u.teamId, 1, u.x, u.y);
                            } else {
                                for (int k = 0; k < 12; ++k) {
                                    int nx = u.x + DX2[k], ny = u.y + DY2[k];
                                    if (inBounds(nx, ny) && rules.terrain[hotTerrain[index(nx, ny)]].isColonizable != 0) {
                                        applyBeachheadAssault(nx, ny, u.teamId, u.troopsFP, u.type, -1, -1);
                                        pushActionEvent(u.teamId, 1, nx, ny);
                                        break;
                                    }
                                }
                            }
                        }
                        u.active = 0;
                        break;
                    }
                }
                continue;
            }

            if (u.moveDelay > 0) { --u.moveDelay; continue; }

            if (u.type == UNIT_ARTILLERY) {
                int curAIdx = index(u.x, u.y);
                if (hotTeam[curAIdx] != 0 && hotTeam[curAIdx] != u.teamId) {
                    u.active = 0;
                    continue;
                }
                if (u.siegeAmmo > 0) {
                    // Intercepcion antitanque en zona de bombardeo (r<=4) o proximidad directa (r<=2)
                    bool tankKilled = false;
                    for (int j = 0; j < mobileUnits.size(); ++j) {
                        MobileUnit& mu = mobileUnits[j];
                        if (!mu.active || mu.type != UNIT_TANK || mu.teamId == u.teamId) continue;
                        int dTarget = absInt(mu.x - u.targetX) + absInt(mu.y - u.targetY);
                        int dSelf   = absInt(mu.x - u.x) + absInt(mu.y - u.y);
                        if (dTarget <= 4 || dSelf <= 2) {
                            mu.active = 0;
                            --u.siegeAmmo;
                            addTeamExperience(u.teamId, FP_ONE * 6);
                            pushActionEvent(u.teamId, 8, mu.x, mu.y);
                            tankKilled = true;
                            if (u.siegeAmmo == 0) { u.active = 0; break; }
                        }
                    }
                    if (!u.active) continue;
                    if (tankKilled) { u.moveDelay = 2; continue; }
                }
                if (absInt(u.x - u.targetX) + absInt(u.y - u.targetY) <= 10 && u.siegeAmmo > 0) {
                    bool fired = false;
                    for (int dy = -4; dy <= 4; ++dy) {
                        for (int dx = -4; dx <= 4; ++dx) {
                            int dist = absInt(dx) + absInt(dy);
                            if (dist > 4) continue;
                            int nx = u.targetX + dx, ny = u.targetY + dy;
                            if (!inBounds(nx, ny)) continue;
                            int tIdx = index(nx, ny);
                            if (hotTeam[tIdx] != 0 && hotTeam[tIdx] != u.teamId) {
                                int32_t dmg = (dist <= 2) ? (FP_ONE * 5) : (FP_ONE * 3);
                                Cell& dCell = ensureDirty(tIdx);
                                dCell.col.localTroopsFP = (dCell.col.localTroopsFP > dmg + FP_ONE) ? (dCell.col.localTroopsFP - dmg) : FP_ONE;
                                dCell.col.entrenchTicks = 0;
                                if (dCell.col.disorgTimer < 24) dCell.col.disorgTimer = 24;
                                if (dist <= 1 && dCell.terrain == TERRAIN_F) {
                                    dCell.terrain = TERRAIN_H;
                                    topologyDirty = true;
                                }
                                markCellAndRadius2Active(tIdx);
                                fired = true;
                            }
                        }
                    }
                    if (fired) {
                        if (u.siegeAmmo == 36 || (u.siegeAmmo % 4) == 0) pushActionEvent(u.teamId, 3, u.targetX, u.targetY);
                        --u.siegeAmmo; u.moveDelay = 2;
                        if (u.siegeAmmo == 0) u.active = 0;
                    } else {
                        int tgtIdx = index(u.targetX, u.targetY);
                        bool targetFriendly = inBounds(u.targetX, u.targetY) && hotTeam[tgtIdx] == u.teamId;
                        int drain = targetFriendly ? 4 : 1;
                        u.siegeAmmo = (u.siegeAmmo > drain) ? static_cast<uint8_t>(u.siegeAmmo - drain) : 0;
                        u.moveDelay = targetFriendly ? 2 : 4;
                        if (u.siegeAmmo == 0) u.active = 0;
                    }
                    // Mantener emplazamiento seguro dentro del alcance de tiro
                    continue;
                }
            }

            int prevX = u.x, prevY = u.y;
            if (u.pathPos >= u.pathLen) {
                if (!((u.x != u.targetX || u.y != u.targetY) && computeGroundPath(u.x, u.y, u.targetX, u.targetY, u))) {
                    safeDisembarkGroundUnit(u, prevX, prevY);
                    continue;
                }
            }

            int nextIdx = u.pathCells[u.pathPos];
            uint8_t nextTerr = hotTerrain[nextIdx];
            if (rules.terrain[nextTerr].isHabitable == 0) {
                if (!computeGroundPath(u.x, u.y, u.targetX, u.targetY, u)) safeDisembarkGroundUnit(u, prevX, prevY);
                continue;
            }

            u.x = nextIdx % width;
            u.y = nextIdx / width;
            ++u.pathPos;

            if (nextTerr == TERRAIN_T && u.pathPos < u.pathLen) {
                int nextIdx2 = u.pathCells[u.pathPos];
                if (rules.terrain[hotTerrain[nextIdx2]].isHabitable != 0) {
                    u.x = nextIdx2 % width; u.y = nextIdx2 / width; ++u.pathPos;
                }
            }
            if (u.type == UNIT_TANK) {
                applyTankTrailStep(u, prevX, prevY);
                if (u.troopsFP < FP_ONE * 2) {
                    safeDisembarkGroundUnit(u, prevX, prevY);
                    continue;
                }
            }
            if (u.pathPos >= u.pathLen && u.x == u.targetX && u.y == u.targetY) {
                safeDisembarkGroundUnit(u, prevX, prevY);
            } else {
                if (nextTerr == TERRAIN_J) u.moveDelay = (u.type == UNIT_TANK) ? 3 : 2;
                else if (u.type == UNIT_ARTILLERY) u.moveDelay = 1;
            }
        }
    }

    void processTacticalOrderQueue() {
        if (gameMode == MODE_SANDBOX || tacticalOrderQueue.isEmpty()) return;
        QueuedTacticalOrder items[4];
        int count = 0;
        while (!tacticalOrderQueue.isEmpty() && count < 4) {
            items[count++] = tacticalOrderQueue.dequeue();
        }
        int startIdx = 0;
        if (count > 0) {
            const QueuedTacticalOrder& ord = items[0];
            uint16_t pTeam = static_cast<uint16_t>(playerTeamId);
            if (!inBounds(ord.ox, ord.oy) || hotTeam[index(ord.ox, ord.oy)] != pTeam) {
                startIdx = 1;
            } else {
                int res = 0;
                if (ord.kind == 1) res = cmdDispatchDirectedInternal(ord.ox, ord.oy, ord.tx, ord.ty, ord.param, false);
                else if (ord.kind == 2) res = cmdStartInvasionToInternal(ord.ox, ord.oy, ord.tx, ord.ty, false);
                if (res == 1 || res == 0) startIdx = 1;
            }
        }
        for (int i = startIdx; i < count; ++i) tacticalOrderQueue.enqueue(items[i]);
    }

    void runCampaignAI() {
        if ((gameMode != MODE_CAMPAIGN && gameMode != MODE_SURVIVAL) || campaignStatus != CAMP_PLAYING) return;
        int tCount = teamConfigs.size() - 1;

        // Respuesta determinista acotada ante intrusiones en retaguardia (ventana fija de 12 ticks)
        for (int t = 1; t <= tCount; ++t) {
            if (!teamConfigs[t].active || !teamConfigs[t].isAI || teamAreas[t] <= 0) continue;
            if (t < teamRearAlerts.size() && teamRearAlerts[t].active && currentTick >= teamRearAlerts[t].reactTick) {
                int ax = teamRearAlerts[t].x, ay = teamRearAlerts[t].y;
                teamRearAlerts[t].active = false;
                int bestIdx = -1, bestDist = 0x7FFFFFFF;
                for (int wIdx = 0; wIdx < bitWordCount; ++wIdx) {
                    uint64_t word = activeBits[wIdx];
                    if (word == 0) continue;
                    int baseIdx = wIdx << 6;
                    while (word != 0) {
                        int idx = baseIdx + __builtin_ctzll(word);
                        word &= (word - 1);
                        if (hotTeam[idx] == static_cast<uint16_t>(t) && hotTroopsFP[idx] >= FP_ONE * 3) {
                            int dist = absInt((idx % width) - ax) + absInt((idx / width) - ay);
                            if (dist >= 2 && dist < bestDist) { bestDist = dist; bestIdx = idx; }
                        }
                    }
                }
                if (bestIdx >= 0) {
                    int sx = bestIdx % width, sy = bestIdx / width;
                    if (cmdDispatchDirectedInternal(sx, sy, ax, ay, 0, false) != 1) {
                        cmdStartInvasionToInternal(sx, sy, ax, ay, false);
                    }
                }
            }
        }

        int period = 18 - (campaignLevel * 2);
        if (period < 8) period = 8;
        if ((currentTick % period) != 0) return;

        for (int t = 1; t <= tCount; ++t) {
            if (!teamConfigs[t].active || !teamConfigs[t].isAI || teamAreas[t] <= 0) continue;
            if (t < teamPostures.size()) {
                int64_t avgTr = teamTroopsFP[t] / teamAreas[t];
                uint8_t wantPos = (avgTr < FP_ONE * 2) ? 0 : 1;
                if (teamPostures[t] != wantPos) { teamPostures[t] = wantPos; if (wantPos == 1) rebuildActiveSet(); }
            }

            int targetX = -1, targetY = -1;
            if (playerTeamId > 0) {
                for (int ci = 0; ci < cityIndices.size(); ++ci) {
                    int cIdx = cityIndices[ci];
                    if (hotTeam[cIdx] == static_cast<uint16_t>(playerTeamId)) {
                        targetX = cIdx % width; targetY = cIdx / width; break;
                    }
                }
                if (targetX < 0) {
                    for (int n = 1; n <= totalNations; ++n) {
                        if (nationTeams[n] == static_cast<uint16_t>(playerTeamId)) {
                            targetX = static_cast<int>(nationCentroidX[n]);
                            targetY = static_cast<int>(nationCentroidY[n]);
                            break;
                        }
                    }
                }
            } else {
                int refX = width >> 1, refY = height >> 1;
                for (int n = 1; n <= totalNations; ++n) {
                    if (nationTeams[n] == static_cast<uint16_t>(t)) {
                        refX = static_cast<int>(nationCentroidX[n]);
                        refY = static_cast<int>(nationCentroidY[n]);
                        break;
                    }
                }
                int bestDist = 0x7FFFFFFF;
                for (int ci = 0; ci < cityIndices.size(); ++ci) {
                    int cIdx = cityIndices[ci];
                    uint16_t cTeam = hotTeam[cIdx];
                    if (cTeam != 0 && cTeam != static_cast<uint16_t>(t)) {
                        int cx = cIdx % width, cy = cIdx / width;
                        int dist = absInt(cx - refX) + absInt(cy - refY);
                        if (dist < bestDist) { bestDist = dist; targetX = cx; targetY = cy; }
                    }
                }
                if (targetX < 0) {
                    for (int n = 1; n <= totalNations; ++n) {
                        if (nationTeams[n] != 0 && nationTeams[n] != static_cast<uint16_t>(t)) {
                            int nx = static_cast<int>(nationCentroidX[n]);
                            int ny = static_cast<int>(nationCentroidY[n]);
                            int dist = absInt(nx - refX) + absInt(ny - refY);
                            if (dist < bestDist) { bestDist = dist; targetX = nx; targetY = ny; }
                        }
                    }
                }
            }
            if (targetX < 0) continue;

            int myCityIdx = -1;
            for (int ci = 0; ci < cityIndices.size(); ++ci) {
                int cIdx = cityIndices[ci];
                if (hotTeam[cIdx] == static_cast<uint16_t>(t) && !isCityInProduction(cIdx)) {
                    myCityIdx = cIdx; break;
                }
            }

            // Contrabateria aerea determinista si una artilleria enemiga bombardea su territorio
            if (myCityIdx >= 0 && isUnitResearched(t, UNIT_PLANE) && teamTreasuryFP[t] >= (FP_ONE * 55)) {
                int cx = myCityIdx % width, cy = myCityIdx / width;
                int threatX = -1, threatY = -1;
                for (int mi = 0; mi < mobileUnits.size(); ++mi) {
                    const MobileUnit& mu = mobileUnits[mi];
                    if (!mu.active || mu.type != UNIT_ARTILLERY || mu.teamId == static_cast<uint16_t>(t)) continue;
                    if (absInt(mu.x - cx) + absInt(mu.y - cy) <= rules.planeMaxRange) {
                        int tCell = index(mu.targetX, mu.targetY);
                        if (inBounds(mu.targetX, mu.targetY) && hotTeam[tCell] == static_cast<uint16_t>(t)) {
                            threatX = mu.x; threatY = mu.y; break;
                        }
                    }
                }
                if (threatX >= 0) {
                    cmdQueueProduction(cx, cy, UNIT_PLANE, threatX, threatY);
                    continue;
                }
            }

            if (!isUnitResearched(t, UNIT_PLANE)) cmdResearchUnit(t, UNIT_PLANE);
            if (!isUnitResearched(t, UNIT_ARTILLERY)) cmdResearchUnit(t, UNIT_ARTILLERY);
            if (!isUnitResearched(t, UNIT_TANK)) cmdResearchUnit(t, UNIT_TANK);

            bool canTank  = isUnitResearched(t, UNIT_TANK) && t < teamTankCooldown.size() && teamTankCooldown[t] == 0 && teamTreasuryFP[t] >= (FP_ONE * 130);
            bool canArty  = isUnitResearched(t, UNIT_ARTILLERY) && teamTreasuryFP[t] >= (FP_ONE * 75);
            bool canPlane = isUnitResearched(t, UNIT_PLANE) && teamTreasuryFP[t] >= (FP_ONE * 55);
            if (myCityIdx >= 0 && (canTank || canArty || canPlane)) {
                int cx = myCityIdx % width, cy = myCityIdx / width;
                int dist = absInt(cx - targetX) + absInt(cy - targetY);
                bool planeInRange = canPlane && (dist <= rules.planeMaxRange);
                int chosen = -1;
                if (canTank) chosen = UNIT_TANK;
                else if (teamConfigs[t].aiArchetype == 3 && planeInRange) chosen = UNIT_PLANE;
                else if (teamConfigs[t].aiArchetype == 2 && canArty) chosen = UNIT_ARTILLERY;
                else if (planeInRange && (currentTick % (period * 2) == 0)) chosen = UNIT_PLANE;
                else if (canArty) chosen = UNIT_ARTILLERY;
                else if (planeInRange) chosen = UNIT_PLANE;
                if (chosen >= 0) cmdQueueProduction(cx, cy, chosen, targetX, targetY);
            } else if (teamTreasuryFP[t] >= (FP_ONE * 20) && teamTroopsFP[t] > FP_ONE * 25) {
                bool dispatched = false;
                for (int wIdx = 0; wIdx < bitWordCount && !dispatched; ++wIdx) {
                    uint64_t word = activeBits[wIdx];
                    if (word == 0) continue;
                    int baseIdx = wIdx << 6;
                    while (word != 0) {
                        int idx = baseIdx + __builtin_ctzll(word);
                        word &= (word - 1);
                        if (hotTeam[idx] == static_cast<uint16_t>(t) && hotTroopsFP[idx] >= FP_ONE * 3) {
                            cmdDispatchDirected(idx % width, idx / width, targetX, targetY, 0);
                            dispatched = true;
                            break;
                        }
                    }
                }
            }
        }
    }

    void checkCampaignWinLoss() {
        if ((gameMode != MODE_CAMPAIGN && gameMode != MODE_SURVIVAL) || campaignStatus != CAMP_PLAYING) return;
        if (playerTeamId <= 0) return;
        int playerArea = getTeamArea(playerTeamId);
        if (gameMode == MODE_SURVIVAL) {
            if (playerArea == 0) {
                campaignStatus = CAMP_DEFEAT;
                return;
            }
            if (currentTick == 0) return;
            int total = width * height;
            int totalColonizable = 0;
            uint16_t pTeam = static_cast<uint16_t>(playerTeamId);
            for (int i = 0; i < total; ++i) {
                uint8_t terr = hotTerrain[i];
                if (rules.terrain[terr].isColonizable != 0) {
                    ++totalColonizable;
                    if (hotTeam[i] != pTeam) return;
                } else if (rules.terrain[terr].isHabitable != 0) {
                    const Cell& c = currentGrid[i];
                    for (int d = 0; d < 4; ++d) {
                        if (c.tr.team[d] != 0 && c.tr.team[d] != pTeam) return;
                    }
                }
            }
            if (totalColonizable <= 0) return;
            for (int i = 0; i < mobileUnits.size(); ++i) {
                if (mobileUnits[i].active && mobileUnits[i].teamId != pTeam) return;
            }
            campaignStatus = CAMP_VICTORY;
            return;
        }
        int enemyArea = 0, enemyCities = 0;
        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (t != playerTeamId && teamConfigs[t].active) {
                enemyArea += teamAreas[t];
                enemyCities += teamCityCounts[t];
            }
        }
        if (playerArea == 0) campaignStatus = CAMP_DEFEAT;
        else if (enemyArea == 0 || (enemyCities == 0 && enemyArea <= 8)) campaignStatus = CAMP_VICTORY;
    }

    bool resolveGroupWithHeap(const Impulse* items, int count, TeamForce& outWinner, int64_t& outSecondForceFP) {
        if (count <= 0) return false;
        uint16_t uniqueTeams[16];
        int64_t teamSums[16], teamTransfers[16];
        uint8_t teamDirs[16], teamFromTransit[16];
        int uniqueCount = 0;
        for (int i = 0; i < count; ++i) {
            uint16_t t = items[i].teamId;
            if (t == 0) continue;
            int found = -1;
            for (int u = 0; u < uniqueCount; ++u) if (uniqueTeams[u] == t) { found = u; break; }
            if (found >= 0) {
                teamSums[found] += items[i].strengthFP;
                teamTransfers[found] += items[i].transferTroopsFP;
                if (items[i].fromTransit) teamFromTransit[found] = 1;
            } else if (uniqueCount < 16) {
                uniqueTeams[uniqueCount] = t; teamSums[uniqueCount] = items[i].strengthFP;
                teamTransfers[uniqueCount] = items[i].transferTroopsFP;
                teamDirs[uniqueCount] = items[i].moveDir; teamFromTransit[uniqueCount] = items[i].fromTransit;
                ++uniqueCount;
            }
        }
        if (uniqueCount == 0) return false;
        Core::PriorityQueue<TeamForce> pq;
        for (int u = 0; u < uniqueCount; ++u) pq.push(TeamForce(uniqueTeams[u], teamSums[u], teamTransfers[u], teamDirs[u], teamFromTransit[u]));
        outWinner = pq.pop();
        outSecondForceFP = pq.isEmpty() ? 0 : pq.pop().totalStrengthFP;
        return true;
    }

    void processPlayerAutoCity() {
        if (gameMode == MODE_SANDBOX || campaignStatus != CAMP_PLAYING || !playerAutoCity) return;
        if ((currentTick & 7) != 0) return;
        if (!tacticalOrderQueue.isEmpty()) return;
        uint16_t pTeam = static_cast<uint16_t>(playerTeamId);
        if (!isActionReady(pTeam, 4)) return;
        if (teamTreasuryFP[pTeam] < (FP_ONE * 150)) return;
        computeCityCandidatesForTeam(playerTeamId);
        int candCount = cityCandBuf.size() / 2;
        if (candCount <= 0) return;
        uint32_t h = static_cast<uint32_t>(currentTick) * 2654435761u
                   ^ (survivalSeed * 2246822519u)
                   ^ (static_cast<uint32_t>(totalCities) * 3266489917u)
                   ^ static_cast<uint32_t>(candCount);
        h ^= h >> 15; h *= 0x85ebca6bu; h ^= h >> 13;
        int pick = static_cast<int>(h % static_cast<uint32_t>(candCount));
        cmdFoundCityAt(cityCandBuf[pick * 2], cityCandBuf[pick * 2 + 1], playerTeamId);
    }

    void executeSingleTick(bool recordUndo) {
        if (topologyDirty) computeTopologyAndTelemetry((currentTick & 7) == 0);
        processPlayerAutoCity();
        for (int hIdx = 0; hIdx < cityHangars.size(); ++hIdx) {
            HangarSlot& hs = cityHangars[hIdx];
            if (hs.active && (hs.cityIdx < 0 || hs.cityIdx >= width * height || hotTerrain[hs.cityIdx] != TERRAIN_C || hotTeam[hs.cityIdx] != hs.teamId)) {
                hs.active = 0;
            }
        }

        nextStamp16(dirtyStamp, curDirtyStamp);       dirtyIndices.clear();
        nextStamp16(intentStamp, curIntentStamp);     touchedIntents.clear(); intentPoolUsed = 0;
        nextStamp16(flowStamp, curFlowStamp);         flowTouched.clear();
        nextStamp16(reserveStamp, curReserveStamp);
        nextStamp16(defCacheStamp, curDefCacheStamp);
        nextActiveBits.fill(0);
        nextActiveCellCount = 0;

        updateEconomyRates(true);
        for (int i = 0; i < teamActionCooldowns.size(); ++i) {
            if (teamActionCooldowns[i] > 0) {
                int tOwner = i / ACTION_CD_SLOTS;
                int areaBonus = (tOwner > 0 && tOwner < teamAreas.size())
                    ? (teamAreas[tOwner] >= 110 ? 2 : (teamAreas[tOwner] >= 45 ? 1 : 0)) : 0;
                int nextCd = teamActionCooldowns[i] - (1 + areaBonus);
                teamActionCooldowns[i] = nextCd > 0 ? nextCd : 0;
            }
        }
        for (int i = 0; i < teamTankCooldown.size(); ++i) {
            if (teamTankCooldown[i] > 0) --teamTankCooldown[i];
        }
        for (int t = 1; t < teamCollapseTicks.size(); ++t) {
            if (teamBreakthroughTicks[t] > 0) --teamBreakthroughTicks[t];
            if (teamRescueCooldown[t] > 0) --teamRescueCooldown[t];
            if (t < teamDemobCooldown.size() && teamDemobCooldown[t] > 0) --teamDemobCooldown[t];
            if (t < teamReqCooldown.size() && teamReqCooldown[t] > 0) --teamReqCooldown[t];
            if (teamCollapseTicks[t] > 0) {
                --teamCollapseTicks[t];
                if (teamCollapseTicks[t] == 0 && teamCohesionFP[t] < (FP_ONE * 40)) {
                    teamCohesionFP[t] = FP_ONE * 40;
                }
            } else if (gameMode != MODE_SANDBOX && teamConfigs[t].active && teamAreas[t] > 0) {
                int blockedCities = teamCityCounts[t] - teamProductiveCities[t];
                if (blockedCities > 0) {
                    damageTeamCohesion(static_cast<uint16_t>(t), blockedCities * 180, width >> 1, height >> 1);
                } else if (teamCohesionFP[t] < (FP_ONE * 100)) {
                    teamCohesionFP[t] += 128;
                    if (teamCohesionFP[t] > (FP_ONE * 100)) teamCohesionFP[t] = FP_ONE * 100;
                }
            }
        }
        for (int t = 1; t < teamOffensives.size(); ++t) {
            if (teamOffensives[t].active) {
                if (teamOffensives[t].ticksRemaining > 1) --teamOffensives[t].ticksRemaining;
                else { teamOffensives[t].ticksRemaining = 0; teamOffensives[t].active = false; }
            }
        }
        runTutorialScript();
        if (gameMode == MODE_SURVIVAL && campaignStatus == CAMP_PLAYING && currentTick > 0 && (currentTick % 120) == 0) {
            ++survivalWave;
            uint32_t s = survivalSeed ^ static_cast<uint32_t>(currentTick * 2654435761u);
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            int side = s & 3;
            int wx = (side == 0) ? 4 : (side == 1 ? width - 5 : (4 + (s % (width - 8))));
            int wy = (side == 2) ? 4 : (side == 3 ? height - 5 : (4 + ((s >> 8) % (height - 8))));
            for (int r = 0; r < 24; ++r) {
                int cx = wx + (r * (width / 2 - wx)) / 24;
                int cy = wy + (r * (height / 2 - wy)) / 24;
                if (inBounds(cx, cy) && rules.terrain[hotTerrain[index(cx, cy)]].isColonizable != 0) {
                    uint16_t enemyPool[32];
                    int enemyCnt = 0;
                    for (int t = 1; t < teamConfigs.size() && enemyCnt < 32; ++t) {
                        if (t != playerTeamId && teamConfigs[t].active) {
                            enemyPool[enemyCnt++] = static_cast<uint16_t>(t);
                        }
                    }
                    uint16_t waveTeam = 0;
                    if (enemyCnt > 0) {
                        waveTeam = enemyPool[(survivalWave - 1) % enemyCnt];
                    } else {
                        waveTeam = (playerTeamId == 1) ? 2 : 1;
                        ensureTeamExists(waveTeam);
                        teamConfigs[waveTeam].active = true;
                        teamConfigs[waveTeam].isAI = true;
                        teamConfigs[waveTeam].autoCityFounding = true;
                    }
                    applyBeachheadAssault(cx, cy, waveTeam, FP_ONE * (4 + survivalWave * 2), UNIT_TANK, -1, -1);
                    break;
                }
            }
        }

        bool runMorphNear = (rules.morphInterval > 0) && ((currentTick % rules.morphInterval) == 0);
        bool runMorphDeep = (rules.morphInterval > 0) && ((currentTick % (rules.morphInterval * 2)) == 0);

        processCityProductions();
        processMobileUnits();
        processTacticalOrderQueue();
        runCampaignAI();

        while (!playerOrderQueue.isEmpty()) {
            PlayerOrder po = playerOrderQueue.dequeue();
            if (!inBounds(po.x, po.y)) continue;
            int oIdx = index(po.x, po.y);
            uint16_t oTeam = hotTeam[oIdx];
            int oNation = hotNationId[oIdx];
            if (oTeam == 0 || oNation <= 0) continue;
            int nx = po.x + DX[po.dir], ny = po.y + DY[po.dir];
            if (!inBounds(nx, ny) || rules.terrain[hotTerrain[index(nx, ny)]].isHabitable == 0) continue;
            const TeamConfig& cfg = getConfigSafe(oTeam);
            int64_t req64 = (nationTroopsFP[oNation] * po.fractionFP) >> FP_SHIFT;
            int32_t sentFP = consumeRadialSupply(po.x, po.y, oTeam, cfg.supplyRadius, req64 > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(req64));
            if (sentFP > 0) {
                addIntent(nx, ny, Impulse(oTeam, sentFP, static_cast<uint8_t>(po.dir), 1, sentFP));
                markCellAndRadius2Active(oIdx);
            }
        }

        // 2. Recorrido secuencial por mapa de bits en cache L1 (salta 64 celdas inactivas por ciclo)
        for (int wIdx = 0; wIdx < bitWordCount; ++wIdx) {
            uint64_t word = activeBits[wIdx];
            if (word == 0) continue;
            int baseIdx = wIdx << 6;

            while (word != 0) {
                int idx = baseIdx + __builtin_ctzll(word);
                word &= (word - 1);

                uint8_t terr = hotTerrain[idx];
                const TerrainProps& tp = rules.terrain[terr];
                if (tp.isHabitable == 0) continue;

                const Cell& c = currentGrid[idx];
                int x = idx % width, y = idx / width;

                if (tp.isColonizable == 0) {
                    if (!c.hasAnyTransit(rules)) {
                        if (c.getBattleTimer() > 0) ensureDirty(idx).setBattleTimer(0);
                        continue;
                    }
                    uint8_t bTimer = c.getBattleTimer();
                    if (bTimer > 0) {
                        uint16_t presentTeams[4]; int64_t presentStrength[4]; int distinctCount = 0;
                        for (int d = 0; d < 4; ++d) {
                            uint16_t t = c.tr.team[d]; if (t == 0) continue;
                            int found = -1;
                            for (int u = 0; u < distinctCount; ++u) if (presentTeams[u] == t) { found = u; break; }
                            if (found >= 0) presentStrength[found] += c.tr.strengthFP[d];
                            else { presentTeams[distinctCount] = t; presentStrength[distinctCount] = c.tr.strengthFP[d]; ++distinctCount; }
                        }
                        if (distinctCount >= 2) {
                            Cell& dCell = ensureDirty(idx);
                            for (int d = 0; d < 4; ++d) {
                                uint16_t myT = c.tr.team[d]; if (myT == 0) continue;
                                int64_t totalDmg = 0;
                                for (int u = 0; u < distinctCount; ++u) if (presentTeams[u] != myT) totalDmg += (presentStrength[u] * getConfigSafe(presentTeams[u]).battleLethalityFP) >> FP_SHIFT;
                                int64_t rem = static_cast<int64_t>(c.tr.strengthFP[d]) - totalDmg;
                                if (rem <= 0) { dCell.tr.team[d] = 0; dCell.tr.strengthFP[d] = 0; dCell.setChannelDelay(d, 0); }
                                else dCell.tr.strengthFP[d] = static_cast<int32_t>(rem);
                            }
                            dCell.setBattleTimer(static_cast<uint8_t>(bTimer - 1));
                            markActiveNext(idx);
                            continue;
                        } else ensureDirty(idx).setBattleTimer(0);
                    }

                    for (int d = 0; d < 4; ++d) {
                        if (c.tr.team[d] == 0) continue;
                        uint8_t delay = c.getChannelDelay(d);
                        if (delay > 0) { ensureDirty(idx).setChannelDelay(d, static_cast<uint8_t>(delay - 1)); markActiveNext(idx); continue; }
                        Cell& dCell = ensureDirty(idx);
                        dCell.tr.team[d] = 0; dCell.tr.strengthFP[d] = 0; dCell.setChannelDelay(d, 0);
                        uint16_t tId = c.tr.team[d]; int32_t strFP = c.tr.strengthFP[d];
                        if (terr == TERRAIN_W) {
                            uint8_t outDir = c.getFlowDir();
                            int nx = x + DX[outDir], ny = y + DY[outDir];
                            if (inBounds(nx, ny) && rules.terrain[hotTerrain[index(nx, ny)]].isHabitable != 0) addIntent(nx, ny, Impulse(tId, strFP, outDir, 1, strFP));
                        } else {
                            const TeamConfig& cfg = getConfigSafe(tId);
                            if (cfg.multiDirTransit) {
                                int backDir = oppositeDirection(d);
                                for (int outDir = 0; outDir < 4; ++outDir) {
                                    if (outDir == backDir) continue;
                                    int nx = x + DX[outDir], ny = y + DY[outDir];
                                    if (inBounds(nx, ny) && rules.terrain[hotTerrain[index(nx, ny)]].isHabitable != 0) addIntent(nx, ny, Impulse(tId, strFP, static_cast<uint8_t>(outDir), 1, strFP));
                                }
                            } else {
                                int nx = x + DX[d], ny = y + DY[d];
                                if (inBounds(nx, ny) && rules.terrain[hotTerrain[index(nx, ny)]].isHabitable != 0) addIntent(nx, ny, Impulse(tId, strFP, static_cast<uint8_t>(d), 1, strFP));
                            }
                        }
                    }
                    continue;
                }

                uint16_t myTeam = hotTeam[idx];
                int myNation = hotNationId[idx];
                if (myTeam == 0 || myNation <= 0) continue;

                const TeamConfig& cfg = getConfigSafe(myTeam);
                bool isDeepInterior = (c.col.borderDist >= 5);
                bool stayActive = (!isDeepInterior && cfg.organicExpansion);
                bool generatedEdgeFlow = false;

                int nSize = nationSizes[myNation];
                bool inAdminRadius = (c.col.cityDist <= rules.cityAdminRadius);
                bool disconnectedFromCities = (nationHasCity[myNation] == 0 && totalCities > 0);

                bool invading = (myTeam < teamOffensives.size() && teamOffensives[myTeam].active && teamOffensives[myTeam].nationId == myNation);
                int invOrder[4] = { cfg.priorityOrder[0], cfg.priorityOrder[1], cfg.priorityOrder[2], cfg.priorityOrder[3] };
                int invScore[4] = { 0, 0, 0, 0 };
                int invMaxScore = 0;
                int invAx = x, invAy = y, invVx = 1, invVy = 0;
                if (invading) {
                    stayActive = true;
                    const OffensiveOrder& off = teamOffensives[myTeam];
                    invAx = off.anchorIdx >= 0 ? (off.anchorIdx % width) : x;
                    invAy = off.anchorIdx >= 0 ? (off.anchorIdx / width) : y;
                    invVx = off.vecX; invVy = off.vecY;
                    int ldx = off.targetX - x, ldy = off.targetY - y;
                    if (ldx == 0 && ldy == 0) { ldx = invVx; ldy = invVy; }
                    invScore[DIR_UP]    = -ldy;
                    invScore[DIR_LEFT]  = -ldx;
                    invScore[DIR_DOWN]  =  ldy;
                    invScore[DIR_RIGHT] =  ldx;
                    for (int a = 1; a < 4; ++a) {
                        int key = invOrder[a];
                        int b = a - 1;
                        while (b >= 0 && invScore[invOrder[b]] < invScore[key]) {
                            invOrder[b + 1] = invOrder[b];
                            --b;
                        }
                        invOrder[b + 1] = key;
                    }
                    invMaxScore = invScore[invOrder[0]];
                }

                int32_t maxCap = FP_ONE, effEqFP = FP_ONE;
                computeCellCapacityAndEquilibrium(c, cfg, nSize, idx, maxCap, effEqFP);
                if (invading && c.col.borderDist > 0) {
                    effEqFP = (effEqFP * 665) >> FP_SHIFT; // Movilizacion: reduce 35% equilibrio interior
                    if (effEqFP < FP_ONE) effEqFP = FP_ONE;
                }
                int32_t overloadCap = maxCap << 1;

                int32_t curTroops = hotTroopsFP[idx];
                int32_t nextTroops = curTroops;
                bool isSurging = (cfg.surgeThresholdFP > 0 && curTroops >= cfg.surgeThresholdFP);

                bool consolidating = (gameMode != MODE_SANDBOX && cfg.organicExpansion && !invading &&
                                      myTeam < teamPostures.size() && teamPostures[myTeam] == 0);
                bool entrenchPending = (cfg.organicExpansion && c.col.entrenchTicks < rules.maxEntrenchTicks);
                if (entrenchPending) {
                    int nextEnt = static_cast<int>(c.col.entrenchTicks) + (consolidating ? 2 : 1);
                    if (nextEnt > rules.maxEntrenchTicks) nextEnt = rules.maxEntrenchTicks;
                    ensureDirty(idx).col.entrenchTicks = static_cast<uint8_t>(nextEnt);
                    stayActive = true;
                }
                if (c.col.structureCooldown > 0) {
                    ensureDirty(idx).col.structureCooldown = static_cast<uint8_t>(c.col.structureCooldown - 1);
                    stayActive = true;
                }

                bool doMorph = isDeepInterior ? runMorphDeep : runMorphNear;

                if (c.terrain == TERRAIN_F && c.col.fortifyTimer > 0) {
                    uint8_t nextFt = static_cast<uint8_t>(c.col.fortifyTimer - 1);
                    Cell& fCell = ensureDirty(idx);
                    fCell.col.fortifyTimer = nextFt;
                    if (nextFt == 0) {
                        fCell.terrain = TERRAIN_H;
                        topologyDirty = true;
                    }
                    stayActive = true;
                }
                bool teamCollapsed = (gameMode != MODE_SANDBOX && myTeam < teamCollapseTicks.size() && teamCollapseTicks[myTeam] > 0);
                bool pauseDeficitRegen = consolidating && (myTeam < teamIncomeFP.size() && teamIncomeFP[myTeam] < 0) && (curTroops >= FP_ONE * 2);
                if (cfg.organicExpansion) {
                    if (cfg.troopRegenFP > 0 && !disconnectedFromCities && c.col.disorgTimer == 0 && !teamCollapsed && !pauseDeficitRegen) {
                        int32_t diffToEq = effEqFP - curTroops;
                        if (diffToEq > 0) {
                            if (!(invading && c.col.borderDist > 0)) {
                                int64_t restore = (static_cast<int64_t>(diffToEq) * cfg.troopRegenFP) >> (FP_SHIFT + 4);
                                if (inAdminRadius) restore += (restore >> 1);
                                if (consolidating) restore += (restore >> 2);
                                if (gameMode == MODE_CAMPAIGN && myTeam == static_cast<uint16_t>(playerTeamId)) {
                                    restore = (restore * 1126) >> FP_SHIFT;
                                }
                                if (restore < 8) restore = 8;
                                nextTroops += static_cast<int32_t>(restore);
                            }
                        } else if (gameMode != MODE_SANDBOX && c.col.borderDist >= 2 && !inAdminRadius && diffToEq < -256) {
                            nextTroops -= ((-diffToEq) >> 6);
                        }
                    }
                    if (invading && curTroops > FP_ONE && invMaxScore > 0) {
                        int pushDir = invOrder[0];
                        if (invScore[invOrder[1]] > 0) {
                            int s0 = invScore[invOrder[0]], s1 = invScore[invOrder[1]];
                            int phase = (absInt(x - invAx) * s1 + absInt(y - invAy) * s0 + currentTick * s1) % (s0 + s1);
                            if (phase < s1) pushDir = invOrder[1];
                        }
                        int nx = x + DX[pushDir], ny = y + DY[pushDir];
                        if (inBounds(nx, ny)) {
                            int nIdx = index(nx, ny);
                            if (hotTeam[nIdx] == myTeam) {
                                int32_t push = (curTroops - FP_ONE) >> 2;
                                if (push > 0) { addNetFlow(idx, -push); addNetFlow(nIdx, push); generatedEdgeFlow = true; }
                            }
                        }
                    }
                    if (doMorph) {
                        int64_t ring1Sum = 0, ring2Sum = 0; int ring1Count = 0, ring2Count = 0;
                        for (int d = 0; d < 4; ++d) {
                            int nx = x + DX[d], ny = y + DY[d]; if (!inBounds(nx, ny)) continue;
                            int nIdx = index(nx, ny);
                            if (hotTeam[nIdx] == myTeam) { ring1Sum += hotTroopsFP[nIdx]; ++ring1Count; }
                        }
                        for (int k = 0; k < 8; ++k) {
                            int nx = x + DX_R2[k], ny = y + DY_R2[k]; if (!inBounds(nx, ny)) continue;
                            int nIdx = index(nx, ny);
                            if (hotTeam[nIdx] == myTeam) { ring2Sum += hotTroopsFP[nIdx]; ++ring2Count; }
                        }
                        if (ring1Count > 0 && ring2Count > 0) {
                            int32_t r1 = static_cast<int32_t>((ring1Sum * INV12_LUT[ring1Count]) >> 12);
                            int32_t r2 = static_cast<int32_t>((ring2Sum * INV12_LUT[ring2Count]) >> 12);
                            nextTroops += ((r1 - effEqFP) >> 2) - ((r2 - effEqFP) >> 2);
                        }
                        int edgeDirs[2] = { DIR_RIGHT, DIR_DOWN };
                        for (int e = 0; e < 2; ++e) {
                            int nx = x + DX[edgeDirs[e]], ny = y + DY[edgeDirs[e]]; if (!inBounds(nx, ny)) continue;
                            int nIdx = index(nx, ny);
                            if (hotTeam[nIdx] != myTeam) continue;
                            int32_t nbMaxCap = FP_ONE, nbEqFP = FP_ONE;
                            computeCellCapacityAndEquilibrium(currentGrid[nIdx], cfg, nSize, nIdx, nbMaxCap, nbEqFP);
                            int32_t nbTr = hotTroopsFP[nIdx];
                            int32_t grad = (curTroops - effEqFP) - (nbTr - nbEqFP);
                            int32_t flow = 0;
                            if (grad > 64 && curTroops > FP_ONE) { flow = grad >> 4; int32_t mg = (curTroops - FP_ONE) >> 2; if (flow > mg) flow = mg; }
                            else if (grad < -64 && nbTr > FP_ONE) { flow = -((-grad) >> 4); int32_t mt = (nbTr - FP_ONE) >> 2; if (-flow > mt) flow = -mt; }
                            if (flow != 0) {
                                addNetFlow(idx, -flow);
                                addNetFlow(nIdx, flow);
                                if (absInt(flow) > 16) generatedEdgeFlow = true;
                            }
                        }
                    }
                } else if (cfg.troopRegenFP > 0 && curTroops < maxCap && !disconnectedFromCities) {
                    int64_t delta = (static_cast<int64_t>(cfg.troopRegenFP) * tp.regenMultFP) >> FP_SHIFT;
                    delta = (delta * c.growthFactor) >> GROWTH_SHIFT;
                    if (delta < 1) delta = 1;
                    nextTroops += static_cast<int32_t>(delta);
                    if (nextTroops < maxCap) stayActive = true;
                }

                if (nextTroops < FP_ONE) nextTroops = FP_ONE;
                if (nextTroops > overloadCap) nextTroops = overloadCap;
                int32_t troopDelta = absInt(nextTroops - curTroops);
                if (nextTroops != curTroops) ensureDirty(idx).col.localTroopsFP = nextTroops;

                if (terr == TERRAIN_C) {
                    stayActive = true;
                    if (nextTroops < (maxCap >> 3)) {
                        Cell& dCell = ensureDirty(idx);
                        if (dCell.col.cityCollapseTimer >= 15) { dCell.terrain = TERRAIN_H; dCell.col.cityCollapseTimer = 0; topologyDirty = true; }
                        else dCell.col.cityCollapseTimer += 1;
                    } else if (c.col.cityCollapseTimer > 0) ensureDirty(idx).col.cityCollapseTimer = 0;
                }

                if (c.col.emissionCooldown > 0) { int16_t ncd = static_cast<int16_t>(c.col.emissionCooldown - 1); ensureDirty(idx).col.emissionCooldown = ncd; if (ncd > 0) stayActive = true; }
                if (c.col.disorgTimer > 0) { uint8_t ndis = static_cast<uint8_t>(c.col.disorgTimer - 1); ensureDirty(idx).col.disorgTimer = ndis; if (ndis > 0) stayActive = true; }
                if (c.col.beachheadTimer > 0) { uint8_t nbh = static_cast<uint8_t>(c.col.beachheadTimer - 1); ensureDirty(idx).col.beachheadTimer = nbh; if (nbh > 0) stayActive = true; }

                if (c.col.borderDist == 0) {
                    int64_t baseAtkForce64 = cfg.organicExpansion ? computeRegionalAttackFP(x, y, myTeam, myNation) : nationTroopsFP[myNation];
                    bool atAreaLimit = (cfg.maxAreaLimit > 0 && nSize >= cfg.maxAreaLimit);
                    bool canEmitTransit = (cfg.emissionPeriod < 0) ? ((c.col.flags & 1) == 0 && nSize >= 2)
                                                                   : (cfg.emissionPeriod > 0 && c.col.emissionCooldown == 0);

                    int32_t effFriction = inAdminRadius ? (cfg.expansionFrictionFP >> 1) : cfg.expansionFrictionFP;
                    int64_t denom = static_cast<int64_t>(FP_ONE) + static_cast<int64_t>(effFriction) * nSize;
                    int32_t speedFP = static_cast<int32_t>((static_cast<int64_t>(FP_ONE) * FP_ONE) / (denom > 0 ? denom : 1));
                    speedFP = static_cast<int32_t>((static_cast<int64_t>(speedFP) * tp.expandMultFP) >> FP_SHIFT);
                    if (isSurging) speedFP <<= 1;
                    if (disconnectedFromCities) speedFP >>= 1;

                    // Zona de Control de bastiones enemigos adyacentes
                    bool inEnemyBastionZoC = false;
                    for (int zd = 0; zd < 4; ++zd) {
                        int zx = x + DX[zd], zy = y + DY[zd];
                        if (inBounds(zx, zy)) {
                            int zIdx = index(zx, zy);
                            if (hotTeam[zIdx] != 0 && hotTeam[zIdx] != myTeam && hotTerrain[zIdx] == TERRAIN_F && currentGrid[zIdx].col.disorgTimer == 0) {
                                inEnemyBastionZoC = true; break;
                            }
                        }
                    }
                    if (inEnemyBastionZoC) speedFP >>= 1;
                    if (speedFP < 1) speedFP = 1;

                    int vLen = absInt(invVx) + absInt(invVy);
                    bool hasActionableNeighbor = false;
                    int bestDir = -1; int32_t bestCostFP = 0x7FFFFFFF; bool bestIsTransit = false;
                    int64_t bestAtkForce64 = baseAtkForce64;

                    for (int k = 0; k < 4; ++k) {
                        int d = invOrder[k];
                        int nx = x + DX[d], ny = y + DY[d]; if (!inBounds(nx, ny)) continue;
                        int nIdx = index(nx, ny);
                        uint8_t tTerr = hotTerrain[nIdx];
                        const TerrainProps& ttp = rules.terrain[tTerr];
                        if (ttp.isHabitable == 0) continue;

                        if (ttp.isColonizable == 0) {
                            if (cfg.organicExpansion && tTerr == TERRAIN_T) continue; // Caminos exclusivos para envios explicitos
                            hasActionableNeighbor = true;
                            if (canEmitTransit && (!cfg.organicExpansion || bestDir == -1)) { bestDir = d; bestIsTransit = true; bestCostFP = 0; break; }
                            continue;
                        }
                        uint16_t tTeam = hotTeam[nIdx];
                        if (tTeam == myTeam) continue;
                        if (consolidating && tTeam == 0 && c.col.beachheadTimer == 0) continue;
                        hasActionableNeighbor = true;
                        if (atAreaLimit && tTeam == 0 && !invading) continue;

                        bool dirAligned = invading && invMaxScore > 0 && invScore[d] > 0 && (invScore[d] * 2 >= invMaxScore);
                        int64_t dirAtkForce64 = (myNation > 0 && myNation < nationAttackMultFP.size())
                            ? ((baseAtkForce64 * nationAttackMultFP[myNation]) >> FP_SHIFT) : baseAtkForce64;
                        if (dirAligned) dirAtkForce64 = (dirAtkForce64 * 1485) >> FP_SHIFT;

                        if (tTeam != 0) {
                            // Fronteras quietas en modo organico salvo invasion activa o ruptura cercana
                            if (cfg.organicExpansion && !invading && c.col.beachheadTimer == 0 && currentGrid[nIdx].col.disorgTimer == 0) {
                                continue;
                            }
                            const Cell& target = currentGrid[nIdx];
                            int64_t enemyRegForce = computeRegionalDefenseFP(nx, ny, tTeam, hotNationId[nIdx]);
                            int64_t effTauFP = computeEffectiveDefenseTauFP(nx, ny, myTeam, target);
                            if (dirAtkForce64 * FP_ONE < (FP_ONE + effTauFP) * enemyRegForce) {
                                if (cfg.organicExpansion && curTroops > FP_ONE) {
                                    if (tTerr == TERRAIN_F && target.col.disorgTimer == 0) addNetFlow(idx, -(FP_ONE >> 1));
                                    else if (target.col.entrenchTicks > 30) addNetFlow(idx, -(FP_ONE >> 3));
                                }
                                continue;
                            }
                        }

                        if (!cfg.organicExpansion) { bestDir = d; bestIsTransit = false; bestCostFP = FP_ONE; bestAtkForce64 = dirAtkForce64; break; }
                        else {
                            uint8_t gf = currentGrid[nIdx].growthFactor;
                            int32_t cost = static_cast<int32_t>((static_cast<uint64_t>(ttp.costFP) * invGrowthLUT[gf]) >> 10);
                            int alliedAdj = 0;
                            for (int nd = 0; nd < 4; ++nd) {
                                int nnx = nx + DX[nd], nny = ny + DY[nd];
                                if (inBounds(nnx, nny) && hotTeam[index(nnx, nny)] == myTeam) ++alliedAdj;
                            }
                            if (alliedAdj >= 3) cost = (cost * 512) >> FP_SHIFT;
                            else if (alliedAdj == 2) cost = (cost * 768) >> FP_SHIFT;
                            if (dirAligned) {
                                cost >>= 1;
                                if (vLen > 0) {
                                    int cross = absInt((nx - invAx) * invVy - (ny - invAy) * invVx);
                                    if (cross <= vLen * 3) cost = (cost * 768) >> FP_SHIFT;
                                }
                            }
                            cost += k * 48;
                            if (cost < 128) cost = 128;
                            if (cost < bestCostFP) { bestCostFP = cost; bestDir = d; bestIsTransit = false; bestAtkForce64 = dirAtkForce64; }
                        }
                    }

                    if (hasActionableNeighbor) stayActive = true;

                    if (bestDir != -1) {
                        int nx = x + DX[bestDir], ny = y + DY[bestDir];
                        if (bestIsTransit) {
                            int32_t sentFP = consumeRadialSupply(x, y, myTeam, cfg.supplyRadius, nationEmitForceFP[myNation]);
                            if (sentFP > 0) {
                                addIntent(nx, ny, Impulse(myTeam, sentFP, static_cast<uint8_t>(bestDir), 0, sentFP));
                                Cell& dCell = ensureDirty(idx);
                                if (cfg.emissionPeriod < 0) dCell.col.flags |= 1;
                                else dCell.col.emissionCooldown = static_cast<int16_t>(cfg.emissionPeriod);
                            }
                        } else {
                            bool bestAligned = invading && invMaxScore > 0 && invScore[bestDir] > 0 && (invScore[bestDir] * 2 >= invMaxScore);
                            int32_t effSpeed = bestAligned ? (speedFP << 1) : speedFP;
                            int32_t accum = static_cast<int32_t>(c.col.expansionAccumFP) + effSpeed;
                            if (accum >= bestCostFP) {
                                accum -= bestCostFP; if (accum > 65535) accum = 65535;
                                int32_t surgeTransfer = 0;
                                if ((isSurging && curTroops > effEqFP) || (bestAligned && curTroops > FP_ONE * 2)) {
                                    int32_t avail = curTroops - FP_ONE - getReserved(idx);
                                    int32_t pushAmt = bestAligned ? ((curTroops - FP_ONE) >> 1) : ((curTroops - effEqFP) >> 1);
                                    if (pushAmt > avail) pushAmt = avail;
                                    if (pushAmt > 0) { addReserved(idx, pushAmt); addNetFlow(idx, -pushAmt); surgeTransfer = pushAmt; }
                                }
                                int32_t myForceFP = bestAtkForce64 > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(bestAtkForce64);
                                addIntent(nx, ny, Impulse(myTeam, myForceFP, static_cast<uint8_t>(bestDir), 0, surgeTransfer));
                            }
                            if (accum > 65535) accum = 65535;
                            if (static_cast<uint16_t>(accum) != c.col.expansionAccumFP) ensureDirty(idx).col.expansionAccumFP = static_cast<uint16_t>(accum);
                        }
                    }
                }

                if (isDeepInterior) {
                    if (troopDelta <= 32 && !generatedEdgeFlow && !stayActive) {
                        if (currentGrid[idx].col.stableTicks < SLEEP_STABLE_TICKS) {
                            currentGrid[idx].col.stableTicks += 1;
                            stayActive = true;
                        }
                    } else {
                        currentGrid[idx].col.stableTicks = 0;
                        stayActive = true;
                    }
                }

                if (stayActive) markActiveNext(idx);
            }
        }

        // 2.5 Aplicar flujo neto conservativo
        for (int fi = 0; fi < flowTouched.size(); ++fi) {
            int idx = flowTouched[fi]; int32_t delta = netFlowFP[idx]; if (delta == 0) continue;
            uint16_t team = hotTeam[idx]; if (team == 0) continue;
            const TeamConfig& cfg = getConfigSafe(team);
            int nId = hotNationId[idx];
            int nSize = nId > 0 ? nationSizes[nId] : 1;
            int32_t maxCap = FP_ONE, eqFP = FP_ONE;
            computeCellCapacityAndEquilibrium(currentGrid[idx], cfg, nSize, idx, maxCap, eqFP);
            int32_t overloadCap = maxCap << 1;
            Cell& dCell = ensureDirty(idx);
            int32_t val = dCell.col.localTroopsFP + delta;
            if (val < FP_ONE) val = FP_ONE;
            if (val > overloadCap) val = overloadCap;
            dCell.col.localTroopsFP = val;
            if (absInt(delta) > 16) { dCell.col.stableTicks = 0; markCellAndRadius2Active(idx); }
            else markActiveNext(idx);
        }

        // 3. Resolucion de colisiones desde el repositorio compacto intentPool
        for (int ti = 0; ti < touchedIntents.size(); ++ti) {
            int i = touchedIntents[ti];
            const CellIntentBuffer& buf = intentPool[intentSlot[i]];
            if (buf.count == 0) continue;
            const Cell& targetCurr = currentGrid[i];
            const TerrainProps& ttp = rules.terrain[hotTerrain[i]];

            if (ttp.isColonizable == 0) {
                bool anyMultiDir = false, multipleTeams = false; int32_t maxBattleDur = 0; uint16_t seenTeam = 0;
                Cell& dCell = ensureDirty(i);
                for (int d = 0; d < 4; ++d) {
                    uint16_t et = dCell.tr.team[d];
                    if (et != 0) {
                        if (seenTeam == 0) seenTeam = et; else if (et != seenTeam) multipleTeams = true;
                        const TeamConfig& ec = getConfigSafe(et);
                        if (ec.multiDirTransit) anyMultiDir = true;
                        if (ec.battleDuration > maxBattleDur) maxBattleDur = ec.battleDuration;
                    }
                }
                for (int j = 0; j < buf.count; ++j) {
                    uint16_t it = buf.list[j].teamId; if (it == 0) continue;
                    if (seenTeam == 0) seenTeam = it; else if (it != seenTeam) multipleTeams = true;
                    const TeamConfig& ic = getConfigSafe(it);
                    if (ic.multiDirTransit) anyMultiDir = true;
                    if (ic.battleDuration > maxBattleDur) maxBattleDur = ic.battleDuration;
                }

                if (anyMultiDir) {
                    TeamForce winner; int64_t secondForceFP = 0;
                    if (resolveGroupWithHeap(buf.list, buf.count, winner, secondForceFP)) {
                        int32_t tauFP = getConfigSafe(winner.teamId).conquestThresholdFP;
                        if (winner.totalStrengthFP * FP_ONE >= (FP_ONE + tauFP) * secondForceFP) {
                            dCell.tr.team[winner.primaryDir] = winner.teamId;
                            dCell.tr.strengthFP[winner.primaryDir] = winner.totalStrengthFP > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(winner.totalStrengthFP);
                            dCell.setChannelDelay(winner.primaryDir, ttp.transitDelay);
                        }
                    }
                } else if (multipleTeams && maxBattleDur > 0) {
                    for (int j = 0; j < buf.count; ++j) {
                        uint16_t it = buf.list[j].teamId; int32_t iw = buf.list[j].strengthFP; uint8_t idir = buf.list[j].moveDir;
                        if (dCell.tr.team[idir] == 0 || dCell.tr.team[idir] == it) {
                            dCell.tr.team[idir] = it; int64_t sum = static_cast<int64_t>(dCell.tr.strengthFP[idir]) + iw;
                            dCell.tr.strengthFP[idir] = sum > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(sum);
                            dCell.setChannelDelay(idir, ttp.transitDelay);
                        } else {
                            int freeSlot = -1;
                            for (int sd = 0; sd < 4; ++sd) if (dCell.tr.team[sd] == 0 || dCell.tr.team[sd] == it) { freeSlot = sd; break; }
                            if (freeSlot >= 0) {
                                dCell.tr.team[freeSlot] = it; int64_t sum = static_cast<int64_t>(dCell.tr.strengthFP[freeSlot]) + iw;
                                dCell.tr.strengthFP[freeSlot] = sum > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(sum);
                                dCell.setChannelDelay(freeSlot, ttp.transitDelay);
                            } else if (iw > dCell.tr.strengthFP[idir]) { dCell.tr.team[idir] = it; dCell.tr.strengthFP[idir] = iw - dCell.tr.strengthFP[idir]; }
                            else dCell.tr.strengthFP[idir] -= iw;
                        }
                    }
                    if (dCell.getBattleTimer() == 0) dCell.setBattleTimer(static_cast<uint8_t>(maxBattleDur));
                    markActiveNext(i);
                } else {
                    int axisDirs[2][2] = { { DIR_UP, DIR_DOWN }, { DIR_LEFT, DIR_RIGHT } };
                    for (int axis = 0; axis < 2; ++axis) {
                        Impulse axisBuf[16]; int axisCount = 0; uint16_t firstTeam = 0; bool axisMulti = false;
                        for (int j = 0; j < buf.count; ++j) {
                            int md = buf.list[j].moveDir;
                            if (md == axisDirs[axis][0] || md == axisDirs[axis][1]) {
                                axisBuf[axisCount++] = buf.list[j];
                                if (firstTeam == 0) firstTeam = buf.list[j].teamId; else if (buf.list[j].teamId != firstTeam) axisMulti = true;
                            }
                        }
                        if (axisCount == 0) continue;
                        if (!axisMulti) {
                            for (int j = 0; j < axisCount; ++j) {
                                uint8_t d = axisBuf[j].moveDir; dCell.tr.team[d] = axisBuf[j].teamId;
                                int64_t sum = static_cast<int64_t>(dCell.tr.strengthFP[d]) + axisBuf[j].strengthFP;
                                dCell.tr.strengthFP[d] = sum > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(sum);
                                dCell.setChannelDelay(d, ttp.transitDelay);
                            }
                        } else {
                            TeamForce winner; int64_t secondForceFP = 0;
                            if (resolveGroupWithHeap(axisBuf, axisCount, winner, secondForceFP)) {
                                int32_t tauFP = getConfigSafe(winner.teamId).conquestThresholdFP;
                                if (winner.totalStrengthFP * FP_ONE >= (FP_ONE + tauFP) * secondForceFP) {
                                    dCell.tr.team[winner.primaryDir] = winner.teamId;
                                    dCell.tr.strengthFP[winner.primaryDir] = winner.totalStrengthFP > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(winner.totalStrengthFP);
                                    dCell.setChannelDelay(winner.primaryDir, ttp.transitDelay);
                                }
                            }
                        }
                    }
                    markActiveNext(i);
                }
            } else {
                TeamForce winner; int64_t secondForceFP = 0;
                if (!resolveGroupWithHeap(buf.list, buf.count, winner, secondForceFP)) continue;
                const TeamConfig& winCfg = getConfigSafe(winner.teamId);
                int32_t baseMaxCap = static_cast<int32_t>((static_cast<int64_t>(winCfg.maxCellTroopsFP) * ttp.capMultFP) >> FP_SHIFT);
                if (baseMaxCap < FP_ONE) baseMaxCap = FP_ONE;
                int32_t overloadCap = baseMaxCap << 1;

                uint16_t defTeam = hotTeam[i];
                if (defTeam == 0) {
                    if (winner.totalStrengthFP * FP_ONE >= (FP_ONE + winCfg.conquestThresholdFP) * secondForceFP) {
                        Cell& dCell = ensureDirty(i);
                        dCell.col.teamId = winner.teamId;
                        int64_t arrived = (winner.totalTransferFP > 0) ? winner.totalTransferFP : FP_ONE;
                        if (arrived < FP_ONE) arrived = FP_ONE; if (arrived > overloadCap) arrived = overloadCap;
                        dCell.col.localTroopsFP = static_cast<int32_t>(arrived);
                        dCell.col.expansionAccumFP = 0; dCell.col.emissionCooldown = 0;
                        dCell.col.disorgTimer = 0; dCell.col.entrenchTicks = 0; dCell.col.stableTicks = 0;
                        dCell.col.beachheadTimer = winner.fromTransit ? 14 : 0;
                        dCell.col.flags = (winCfg.emissionPeriod < 0 && winner.fromTransit) ? 1 : 0;
                    }
                } else if (defTeam == winner.teamId) {
                    if (winner.fromTransit && winner.totalTransferFP > 0) {
                        Cell& dCell = ensureDirty(i);
                        int64_t sum = static_cast<int64_t>(dCell.col.localTroopsFP) + winner.totalTransferFP;
                        if (sum > overloadCap) sum = overloadCap;
                        dCell.col.localTroopsFP = static_cast<int32_t>(sum);
                        dCell.col.stableTicks = 0;
                        markCellAndRadius2Active(i);
                    }
                } else {
                    int tx = i % width, ty = i / width;
                    int64_t defRegForce = computeRegionalDefenseFP(tx, ty, defTeam, hotNationId[i]);
                    int64_t effTauFP = computeEffectiveDefenseTauFP(tx, ty, winner.teamId, targetCurr, winner.fromTransit != 0);
                    int64_t effDefCompare = winner.fromTransit ? (static_cast<int64_t>(hotTroopsFP[i]) * 2) : defRegForce;

                    if (winner.totalStrengthFP * FP_ONE >= (FP_ONE + effTauFP) * effDefCompare &&
                        winner.totalStrengthFP * FP_ONE >= (FP_ONE + winCfg.conquestThresholdFP) * secondForceFP) {
                        Cell& dCell = ensureDirty(i);
                        dCell.col.teamId = winner.teamId;
                        int64_t arrived = FP_ONE;
                        if (winner.totalTransferFP > 0) {
                            arrived = winner.totalTransferFP - (hotTroopsFP[i] >> 1);
                            if (arrived < FP_ONE) arrived = FP_ONE; if (arrived > overloadCap) arrived = overloadCap;
                        }
                        dCell.col.localTroopsFP = static_cast<int32_t>(arrived);
                        dCell.col.expansionAccumFP = 0; dCell.col.emissionCooldown = 0;
                        dCell.col.disorgTimer = 0; dCell.col.entrenchTicks = 0; dCell.col.stableTicks = 0;
                        dCell.col.beachheadTimer = winner.fromTransit ? 14 : 0;
                        dCell.col.structureType = STRUCT_NONE; dCell.col.structureCooldown = 0; dCell.col.flags = 0;
                        bool capturedRear = (gameMode != MODE_SANDBOX && isVulnerableRearCell(i));
                        int32_t xpGain = FP_ONE >> 2;
                        if (hotTerrain[i] == TERRAIN_C) {
                            xpGain += FP_ONE * 6;
                            dCell.col.cityCollapseTimer = 0;
                            triggerProvincialCollapse(tx, ty, defTeam);
                            damageTeamCohesion(defTeam, FP_ONE * 28, tx, ty);
                            notifyRearAlert(defTeam, tx, ty);
                            pushActionEvent(winner.teamId, 5, tx, ty);
                        } else if (capturedRear) {
                            xpGain += FP_ONE;
                            damageTeamCohesion(defTeam, FP_ONE * 4, tx, ty);
                            notifyRearAlert(defTeam, tx, ty);
                            for (int k = 0; k < 12; ++k) {
                                int rx = tx + DX2[k], ry = ty + DY2[k];
                                if (inBounds(rx, ry)) {
                                    int rIdx = index(rx, ry);
                                    if (hotTeam[rIdx] == defTeam) {
                                        Cell& rCell = ensureDirty(rIdx);
                                        rCell.col.entrenchTicks = 0;
                                        if (rCell.col.disorgTimer < 10) rCell.col.disorgTimer = 10;
                                        markActiveNext(rIdx);
                                    }
                                }
                            }
                        }
                        damageTeamCohesion(defTeam, FP_ONE >> 1, tx, ty);
                        addTeamExperience(winner.teamId, xpGain);
                        // Supresion en cadena por ruptura sobre vecinos enemigos adyacentes
                        for (int rd = 0; rd < 4; ++rd) {
                            int rx = tx + DX[rd], ry = ty + DY[rd];
                            if (inBounds(rx, ry)) {
                                int rIdx = index(rx, ry);
                                if (hotTeam[rIdx] == defTeam) {
                                    Cell& rCell = ensureDirty(rIdx);
                                    rCell.col.entrenchTicks = 0;
                                    rCell.col.disorgTimer = 8;
                                    markActiveNext(rIdx);
                                }
                            }
                        }
                    } else if (winner.fromTransit && winner.totalTransferFP > 0) {
                        Cell& dCell = ensureDirty(i);
                        int32_t rem = dCell.col.localTroopsFP - static_cast<int32_t>(winner.totalTransferFP >> 1);
                        dCell.col.localTroopsFP = rem < FP_ONE ? FP_ONE : rem;
                        dCell.col.stableTicks = 0;
                        markCellAndRadius2Active(i);
                    }
                }
            }
        }

        // 4. Commit diferencial con ruta rapida O(1) para absorcion neutral y actualizacion visual diferida
        for (int di = 0; di < dirtyIndices.size(); ++di) {
            int idx = dirtyIndices[di];
            const Cell& oldC = currentGrid[idx]; const Cell& newC = nextGrid[idx];
            if (oldC == newC) continue;
            if (recordUndo) historyTree.recordChange(idx, oldC, newC);
            uint16_t oldT = oldC.getColonizedTeam(rules), newT = newC.getColonizedTeam(rules);

            if (oldT == 0 && newT > 0) {
                chunkOccupiedCount[chunkIndex(idx % width, idx / width)] += 1;
            } else if (oldT > 0 && newT == 0) {
                int cIdx = chunkIndex(idx % width, idx / width);
                if (chunkOccupiedCount[cIdx] > 0) chunkOccupiedCount[cIdx] -= 1;
            }

            bool fastAbsorbed = false;
            if (!topologyDirty && oldT == 0 && newT > 0 && oldC.terrain == newC.terrain && newC.terrain != TERRAIN_C) {
                int cx = idx % width, cy = idx / width;
                int adjNation = 0;
                uint8_t minCityDist = CITY_DISCONNECTED;
                bool multipleNations = false;
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + DX[d], ny = cy + DY[d];
                    if (!inBounds(nx, ny)) continue;
                    int nIdx = index(nx, ny);
                    if (hotTeam[nIdx] == newT) {
                        int nId = hotNationId[nIdx];
                        if (nId > 0) {
                            if (adjNation == 0) adjNation = nId;
                            else if (adjNation != nId) { multipleNations = true; break; }
                            uint8_t cd = currentGrid[nIdx].col.cityDist;
                            if (cd < minCityDist) minCityDist = cd;
                        }
                    }
                }
                if (adjNation > 0 && !multipleNations) {
                    currentGrid[idx] = newC;
                    currentGrid[idx].nationId = adjNation;
                    currentGrid[idx].col.borderDist = 0;
                    currentGrid[idx].col.cityDist = (minCityDist < 254) ? static_cast<uint8_t>(minCityDist + 1) : CITY_DISCONNECTED;
                    syncHotCell(idx);
                    nationSizes[adjNation] += 1;
                    nationTroopsFP[adjNation] += newC.col.localTroopsFP;
                    nationEmitForceFP[adjNation] = computeNationEmitForce(newT, nationSizes[adjNation], nationTroopsFP[adjNation]);
                    if (newT < teamAreas.size()) {
                        teamAreas[newT] += 1;
                        teamTroopsFP[newT] += newC.col.localTroopsFP;
                        if (newC.terrain == TERRAIN_R) teamFertileCells[newT] += 1;
                    }
                    softTopologyDirty = true;
                    markCellAndRadius2Active(idx);
                    fastAbsorbed = true;
                }
            }

            if (!fastAbsorbed) {
                if (oldT != newT || oldC.terrain != newC.terrain ||
                    (oldC.isColonizableTerrain(rules) && newC.isColonizableTerrain(rules) && oldC.col.structureType != newC.col.structureType)) {
                    topologyDirty = true;
                    markCellAndRadius2Active(idx);
                } else {
                    if (!topologyDirty && newT > 0 && oldC.nationId > 0 && newC.col.localTroopsFP != oldC.col.localTroopsFP) {
                        int64_t diff = static_cast<int64_t>(newC.col.localTroopsFP) - static_cast<int64_t>(oldC.col.localTroopsFP);
                        nationTroopsFP[oldC.nationId] += diff;
                        if (newT < teamTroopsFP.size()) teamTroopsFP[newT] += diff;
                    }
                    if (newC.hasAnyTransit(rules) || newC.getBattleTimer() > 0) markActiveNext(idx);
                }
                currentGrid[idx] = newC;
                if (newT == 0) currentGrid[idx].nationId = 0;
                syncHotCell(idx);
            }

            markVisualDirty(idx);
            if (oldC.terrain == TERRAIN_F || newC.terrain == TERRAIN_F) {
                int bx = idx % width, by = idx / width;
                for (int d = 0; d < 4; ++d) {
                    int nx = bx + DX[d], ny = by + DY[d];
                    if (inBounds(nx, ny)) markVisualDirty(index(nx, ny));
                }
            }
        }

        Core::swapValues(activeBits, nextActiveBits);
        activeCellCount = nextActiveCellCount;
        ++currentTick;

        if (topologyDirty || (softTopologyDirty && (currentTick & 7) == 0)) {
            computeTopologyAndTelemetry((currentTick & 7) == 0);
        }
        checkCampaignWinLoss();
    }

    void resetDefaultTeams(bool logicMode) {
        teamConfigs.clear(); teamAreas.clear(); teamFertileCells.clear();
        teamTroopsFP.clear(); teamNationCounts.clear(); teamCityCounts.clear();
        teamProductiveCities.clear(); teamTreasuryFP.clear(); teamIncomeFP.clear();
        teamOffensives.clear(); teamExperienceFP.clear(); teamRearAlerts.clear(); teamPostures.clear();
        teamPlaneResearched.clear(); teamArtilleryResearched.clear(); teamTankResearched.clear(); teamTankCooldown.clear();
        teamCohesionFP.clear(); teamCollapseTicks.clear(); teamBreakthroughTicks.clear();
        teamRescueCooldown.clear(); teamDemobCooldown.clear(); teamReqCooldown.clear(); teamSupplyCap.clear(); teamActionCooldowns.clear();
        cityHangars.clear(); hangarExportBuf.clear();

        teamConfigs.pushBack(TeamConfig()); teamAreas.pushBack(0); teamFertileCells.pushBack(0);
        teamTroopsFP.pushBack(0); teamNationCounts.pushBack(0); teamCityCounts.pushBack(0);
        teamProductiveCities.pushBack(0); teamTreasuryFP.pushBack(0); teamIncomeFP.pushBack(0);
        teamOffensives.pushBack(OffensiveOrder()); teamExperienceFP.pushBack(0); teamRearAlerts.pushBack(RearAlert());
        teamPostures.pushBack(1); teamPlaneResearched.pushBack(0); teamArtilleryResearched.pushBack(0); teamTankResearched.pushBack(0); teamTankCooldown.pushBack(0);
        teamCohesionFP.pushBack(FP_ONE * 100); teamCollapseTicks.pushBack(0); teamBreakthroughTicks.pushBack(0);
        teamRescueCooldown.pushBack(0); teamDemobCooldown.pushBack(0); teamReqCooldown.pushBack(0); teamSupplyCap.pushBack(350);
        for (int ci = 0; ci < ACTION_CD_SLOTS; ++ci) teamActionCooldowns.pushBack(0);

        for (uint16_t t = 1; t <= 3; ++t) {
            ensureTeamExists(t);
            TeamConfig& cfg = teamConfigs[t];
            cfg.conquestThresholdFP = 128;
            if (logicMode) {
                cfg.emissionPeriod = -1; cfg.maxAreaLimit = 9; cfg.expansionFrictionFP = 0;
                cfg.multiDirTransit = true; cfg.organicExpansion = false; cfg.autoCityFounding = false;
                cfg.troopRegenFP = 0; cfg.maxCellTroopsFP = FP_ONE; cfg.targetEquilibriumFP = FP_ONE;
                cfg.transitMaxForceFP = 0; cfg.transitHalfSatK = 1; cfg.supplyRadius = 0;
                cfg.surgeThresholdFP = 0; cfg.battleDuration = 0; cfg.battleLethalityFP = 1024;
            } else {
                cfg.emissionPeriod = 8; cfg.maxAreaLimit = 0; cfg.expansionFrictionFP = 4;
                cfg.multiDirTransit = false; cfg.organicExpansion = true; cfg.autoCityFounding = true;
                cfg.troopRegenFP = 512; cfg.maxCellTroopsFP = 12288; cfg.targetEquilibriumFP = 5120;
                cfg.transitMaxForceFP = 16384; cfg.transitHalfSatK = 32; cfg.supplyRadius = 2;
                cfg.surgeThresholdFP = 8192; cfg.battleDuration = 3; cfg.battleLethalityFP = 256;
            }
        }
        if (!logicMode) {
            teamConfigs[2].priorityOrder[0] = DIR_RIGHT; teamConfigs[2].priorityOrder[1] = DIR_DOWN;
            teamConfigs[2].priorityOrder[2] = DIR_LEFT;  teamConfigs[2].priorityOrder[3] = DIR_UP;
        }
    }

    void applyPlayerUpgradesToTeam(uint16_t t) {
        TeamConfig& cfg = teamConfigs[t];
        cfg.defenseMultFP = 1024 + playerUpgrades[0] * 240;
        cfg.conquestThresholdFP = 128 - (playerUpgrades[1] * 20);
        if (cfg.conquestThresholdFP < 24) cfg.conquestThresholdFP = 24;
        cfg.targetEquilibriumFP = 5120 + playerUpgrades[2] * 1536;
        cfg.maxCellTroopsFP = 12288 + playerUpgrades[2] * 3072;
        cfg.transitMaxForceFP = 16384 + playerUpgrades[3] * 6144;
        if (gameMode == MODE_CAMPAIGN) {
            cfg.maxAreaLimit = 0;
            int32_t baseFric = (campaignLevel > 0) ? 140 : 96;
            int32_t stepFric = (campaignLevel > 0) ? 22 : 14;
            int32_t minFric  = (campaignLevel > 0) ? 30 : 20;
            int32_t reduced  = baseFric - playerUpgrades[4] * stepFric;
            cfg.expansionFrictionFP = reduced > minFric ? reduced : minFric;
        } else if (gameMode == MODE_SURVIVAL) {
            cfg.maxAreaLimit = 0;
            int32_t reduced = 128 - playerUpgrades[4] * 20;
            cfg.expansionFrictionFP = reduced > 28 ? reduced : 28;
        } else {
            cfg.expansionFrictionFP = (4 - playerUpgrades[4]) > 1 ? (4 - playerUpgrades[4]) : 1;
        }
        cfg.prodSpeedMultFP = 1024 + playerUpgrades[5] * 300;
    }

public:
    SimulationWorld()
        : width(0), height(0), chunkW(0), chunkH(0), bitWordCount(0),
          currentTick(0), totalNations(0), totalCities(0),
          renderVersion(1), topologyDirty(true), softTopologyDirty(false), chunksDirty(true),
          gameMode(MODE_SANDBOX), campaignLevel(1), campaignStatus(CAMP_PLAYING), tutorialPhase(0), tutorialPauseReq(0), playerTeamId(1), survivalSeed(1337), survivalWave(0),
          activeCellCount(0), nextActiveCellCount(0), intentPoolUsed(0),
          curIntentStamp(1), curDefCacheStamp(1), curVisDirtyStamp(1),
          curFlowStamp(1), curReserveStamp(1), reusableQueue(256), subBfsQueue(64),
          curAuxStamp(1), curDirtyStamp(1), tacticalOrderQueue(8),
          actionEventSeq(0), actionEventCount(0), playerOrderQueue(64) {
        for (int i = 0; i < 6; ++i) playerUpgrades[i] = 0;
        playerHangarLevel = 0; playerAutoCity = false;
        survivalSeed = 1337u; survivalWave = 0; survivalIsland = 1; survivalNationCount = 2;
        invGrowthLUT[0] = static_cast<uint32_t>(GROWTH_BASE << 10);
        for (int g = 1; g < 256; ++g) invGrowthLUT[g] = static_cast<uint32_t>((GROWTH_BASE << 10) / g);
        resetDefaultTeams(false);
    }

    void initGrid(int w, int h, bool logicMode) {
        if (w < 1) w = 1; if (h < 1) h = 1;
        width = w; height = h;
        chunkW = (width + CHUNK_SIZE - 1) >> CHUNK_SHIFT;
        chunkH = (height + CHUNK_SIZE - 1) >> CHUNK_SHIFT;
        int total = width * height;
        bitWordCount = (total + 63) >> 6;
        currentTick = 0; totalNations = 0; totalCities = 0;
        topologyDirty = true; softTopologyDirty = false; chunksDirty = true;
        resetDefaultTeams(logicMode);

        currentGrid.resize(total, Cell());
        nextGrid.resize(total, Cell());
        hotTerrain.resize(total, TERRAIN_H);
        hotTeam.resize(total, 0);
        hotTroopsFP.resize(total, 0);
        hotNationId.resize(total, 0);

        activeBits.resize(bitWordCount, 0);     activeBits.fill(0);     activeCellCount = 0;
        nextActiveBits.resize(bitWordCount, 0); nextActiveBits.fill(0); nextActiveCellCount = 0;

        intentSlot.resize(total, 0);
        intentStamp.resize(total, 0);    intentStamp.fill(0);    curIntentStamp = 1; intentPoolUsed = 0;
        defCacheFP.resize(total, 0);
        defCacheStamp.resize(total, 0);  defCacheStamp.fill(0);  curDefCacheStamp = 1;
        visDirtyStamp.resize(total, 0);  visDirtyStamp.fill(0);  curVisDirtyStamp = 1; visDirtyList.clear();

        chunkOccupiedCount.resize(chunkW * chunkH, 0); chunkOccupiedCount.fill(0);
        bfsParent.resize(total, -1);
        mobileUnits.clear();
        cityProductions.clear();
        netFlowFP.resize(total, 0);
        flowStamp.resize(total, 0);      flowStamp.fill(0);      curFlowStamp = 1;
        reservedTroopsFP.resize(total, 0);
        reserveStamp.resize(total, 0);   reserveStamp.fill(0);   curReserveStamp = 1;
        auxStamp.resize(total, 0);       auxStamp.fill(0);       curAuxStamp = 1;
        dirtyStamp.resize(total, 0);     dirtyStamp.fill(0);     curDirtyStamp = 1;
        pixelBuffer.resize(total, 0);
        metaBuffer.resize(total * 4, 0);
        tacticalOrderQueue.clear();
        queuedOrdersExportBuf.clear();
        actionEventCount = 0;
        playerOrderQueue.clear();
        historyTree.reset(total, 0);
    }

    void initBlankMap(int w, int h) {
        gameMode = MODE_SANDBOX;
        rules.cityMinNationArea = 40; rules.cityMinGroupCells = 4;
        initGrid(w, h, false);
        for (int i = 0; i < width * height; ++i) {
            currentGrid[i] = Cell(); currentGrid[i].terrain = TERRAIN_N; currentGrid[i].clearTransitData();
        }
        chunksDirty = true;
        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    void loadSandbox(int w, int h) {
        gameMode = MODE_SANDBOX;
        tutorialPhase = 0;
        tutorialPauseReq = 0;
        rules.cityMinNationArea = 40; rules.cityMinGroupCells = 4;
        initGrid(w, h, false);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                Cell& c = currentGrid[index(x, y)];
                c = Cell();
                c.growthFactor = static_cast<uint8_t>(48 + (((x * 7 + y * 13) ^ (x * 3 - y * 5)) & 31));
                if (x >= width / 2 - 2 && x <= width / 2 + 2) {
                    if (y >= 10 && y <= 14) { c.terrain = TERRAIN_T; c.clearTransitData(); }
                    else if (y >= height - 15 && y <= height - 11) { c.terrain = TERRAIN_J; c.clearTransitData(); }
                    else { c.terrain = TERRAIN_N; c.clearTransitData(); }
                } else {
                    int dF1 = (x - 16) * (x - 16) + (y - 16) * (y - 16);
                    int dF2 = (x - (width - 17)) * (x - (width - 17)) + (y - 16) * (y - 16);
                    int dF3 = (x - 18) * (x - 18) + (y - (height - 17)) * (y - (height - 17));
                    int dFort = (x - (3 * width) / 4) * (x - (3 * width) / 4) + (y - height / 2) * (y - height / 2);
                    if (dF1 <= 9 || dF2 <= 9 || dF3 <= 9) { c.terrain = TERRAIN_R; c.growthFactor = 112; }
                    else if (dFort <= 20) c.terrain = TERRAIN_F;
                }
            }
        }
        for (int dy = 0; dy < 3; ++dy) {
            for (int dx = 0; dx < 4; ++dx) {
                int i1 = index(6 + dx, 11 + dy);
                currentGrid[i1].terrain = TERRAIN_H; currentGrid[i1].col.teamId = 1; currentGrid[i1].col.localTroopsFP = FP_ONE * 2;
                int i2 = index(width - 10 + dx, 11 + dy);
                currentGrid[i2].terrain = TERRAIN_H; currentGrid[i2].col.teamId = 2; currentGrid[i2].col.localTroopsFP = FP_ONE * 2;
                int i3 = index(8 + dx, height - 14 + dy);
                currentGrid[i3].terrain = TERRAIN_H; currentGrid[i3].col.teamId = 3; currentGrid[i3].col.localTroopsFP = FP_ONE * 2;
            }
        }
        assignNonHabitableRelief(4049u);
        chunksDirty = true;
        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    void loadCampaignLevel(int level) {
        if (level < 1) level = 1; if (level > 4) level = 4;
        gameMode = MODE_CAMPAIGN;
        campaignLevel = level;
        campaignStatus = CAMP_PLAYING;
        tutorialPhase = 0;
        tutorialPauseReq = 0;
        playerTeamId = 1;

        rules.cityMinNationArea = 16;
        rules.cityMinGroupCells = 3;

        int w = (level == 1) ? 68 : (level == 2 ? 78 : (level == 3 ? 88 : 96));
        int h = (level == 1) ? 46 : (level == 2 ? 54 : (level == 3 ? 60 : 66));
        initGrid(w, h, false);

        for (uint16_t t = 1; t <= 3; ++t) {
            teamConfigs[t].maxAreaLimit = 0;
            teamConfigs[t].expansionFrictionFP = 140;
            teamConfigs[t].troopRegenFP = 384;
            teamTreasuryFP[t] = (t == 1) ? (FP_ONE * 65) : (FP_ONE * 55);
        }

        teamConfigs[1].isAI = false; teamConfigs[1].autoCityFounding = false;
        applyPlayerUpgradesToTeam(1);
        teamPostures[1] = 0;

        teamConfigs[2].isAI = true; teamConfigs[2].aiArchetype = level;
        teamConfigs[2].defenseMultFP = 960 + level * 110;
        teamConfigs[2].targetEquilibriumFP = 4608 + level * 512;

        teamConfigs[3].active = (level >= 3); teamConfigs[3].isAI = (level >= 3); teamConfigs[3].aiArchetype = 3;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                Cell& c = currentGrid[index(x, y)];
                c = Cell();
                c.growthFactor = static_cast<uint8_t>(52 + (((x * 5 + y * 11) ^ (x * 3)) & 23));

                bool inHollow = false;
                if (level == 1 && x >= w / 2 - 2 && x <= w / 2 + 2 && (y < 14 || y > h - 15)) inHollow = true;
                if (level == 2 && x >= w / 2 - 3 && x <= w / 2 + 3 && !(y >= h / 2 - 3 && y <= h / 2 + 3)) inHollow = true;
                if (level >= 3 && ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) <= 49)) inHollow = true;

                if (inHollow) { c.terrain = TERRAIN_N; c.clearTransitData(); }
                else if (level >= 2 && x >= w / 2 - 3 && x <= w / 2 + 3 && y >= h / 2 - 3 && y <= h / 2 + 3) { c.terrain = TERRAIN_J; c.clearTransitData(); }
                else if ((x - 18) * (x - 18) + (y - h / 2) * (y - h / 2) <= 9 ||
                         (x - (w - 19)) * (x - (w - 19)) + (y - h / 2) * (y - h / 2) <= 9 ||
                         (x - w / 2) * (x - w / 2) + (y - (h - 10)) * (y - (h - 10)) <= 6) {
                    c.terrain = TERRAIN_R; c.growthFactor = 112;
                }
            }
        }

        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int idx = index(9 + dx, h / 2 + dy);
                currentGrid[idx].terrain = (dx == 0 && dy == 0) ? TERRAIN_C : TERRAIN_H;
                currentGrid[idx].clearColonizedData();
                currentGrid[idx].col.teamId = 1;
                currentGrid[idx].col.localTroopsFP = (dx == 0 && dy == 0) ? FP_ONE * 6 : FP_ONE * 3;
            }
        }

        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int idx = index(w - 10 + dx, h / 2 + dy);
                currentGrid[idx].terrain = (dx == 0 && dy == 0) ? TERRAIN_C : (absInt(dx) == 2 && level >= 2 ? TERRAIN_F : TERRAIN_H);
                currentGrid[idx].col.teamId = 2;
                currentGrid[idx].col.localTroopsFP = (dx == 0 && dy == 0) ? FP_ONE * 6 : FP_ONE * 3;
                if (level >= 3 && dx == -1 && dy == 0) currentGrid[idx].col.structureType = STRUCT_AA;
            }
        }

        if (level >= 3) {
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    int idx = index(w / 2 + dx, 8 + dy);
                    currentGrid[idx].terrain = (dx == 0 && dy == 0) ? TERRAIN_C : TERRAIN_H;
                    currentGrid[idx].col.teamId = 3;
                    currentGrid[idx].col.localTroopsFP = FP_ONE * 4;
                }
            }
        }

        assignNonHabitableRelief(1000u + static_cast<uint32_t>(level) * 777u);
        chunksDirty = true;
        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    int startCampaignFromCurrentMap(int chosenPlayerTeam, bool applyCampaignLimits) {
        chunksDirty = true;
        topologyDirty = true;
        computeTopologyAndTelemetry(false);

        if (chosenPlayerTeam <= 0 || chosenPlayerTeam >= teamConfigs.size() ||
            !teamConfigs[chosenPlayerTeam].active || teamAreas[chosenPlayerTeam] <= 0) {
            return 0;
        }

        int enemyTeams = 0;
        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (t != chosenPlayerTeam && teamConfigs[t].active && teamAreas[t] > 0) ++enemyTeams;
        }
        if (enemyTeams == 0) return -1;

        gameMode = MODE_CAMPAIGN;
        campaignLevel = 0;
        campaignStatus = CAMP_PLAYING;
        playerTeamId = chosenPlayerTeam;
        currentTick = 0;
        mobileUnits.clear();
        cityProductions.clear();
        playerOrderQueue.clear();
        tacticalOrderQueue.clear();
        queuedOrdersExportBuf.clear();
        actionEventCount = 0;
        resetPlayerUpgrades();
        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (t < teamOffensives.size()) teamOffensives[t] = OffensiveOrder();
            if (t < teamExperienceFP.size()) teamExperienceFP[t] = 0;
            if (t < teamRearAlerts.size()) teamRearAlerts[t] = RearAlert();
            if (t < teamPostures.size()) teamPostures[t] = (t == playerTeamId) ? 0 : 1;
            if (t < teamPlaneResearched.size()) teamPlaneResearched[t] = 0;
            if (t < teamArtilleryResearched.size()) teamArtilleryResearched[t] = 0;
            if (t < teamTankResearched.size()) teamTankResearched[t] = 0;
            if (t < teamTankCooldown.size()) teamTankCooldown[t] = 0;
            if (t < teamCohesionFP.size()) teamCohesionFP[t] = FP_ONE * 100;
            if (t < teamCollapseTicks.size()) teamCollapseTicks[t] = 0;
            if (t < teamBreakthroughTicks.size()) teamBreakthroughTicks[t] = 0;
            if (t < teamRescueCooldown.size()) teamRescueCooldown[t] = 0;
            if (t < teamDemobCooldown.size()) teamDemobCooldown[t] = 0;
            if (t < teamReqCooldown.size()) teamReqCooldown[t] = 0;
        }
        cityHangars.clear(); hangarExportBuf.clear();
        for (int ci = 0; ci < teamActionCooldowns.size(); ++ci) teamActionCooldowns[ci] = 0;

        rules.cityMinNationArea = 16;
        rules.cityMinGroupCells = 3;

        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (!teamConfigs[t].active || teamAreas[t] <= 0) continue;

            teamTreasuryFP[t] = (t == playerTeamId) ? (FP_ONE * 150) : (FP_ONE * 110);
            if (applyCampaignLimits) {
                if (teamConfigs[t].maxAreaLimit == 0) teamConfigs[t].maxAreaLimit = 36;
                if (teamConfigs[t].expansionFrictionFP < 48) teamConfigs[t].expansionFrictionFP = 96;
                teamConfigs[t].troopRegenFP = 384;
            }

            if (t == playerTeamId) {
                teamConfigs[t].isAI = false;
                teamConfigs[t].autoCityFounding = false;
            } else {
                teamConfigs[t].isAI = true;
                teamConfigs[t].aiArchetype = ((t - 1) % 3) + 1;
                teamConfigs[t].autoCityFounding = true;
            }

            if (teamCityCounts[t] == 0) {
                int bestNation = -1, bestSize = -1;
                for (int n = 1; n <= totalNations; ++n) {
                    if (nationTeams[n] == static_cast<uint16_t>(t) && nationSizes[n] > bestSize) {
                        bestSize = nationSizes[n]; bestNation = n;
                    }
                }
                if (bestNation > 0) {
                    int cx = static_cast<int>(nationCentroidX[bestNation]);
                    int cy = static_cast<int>(nationCentroidY[bestNation]);
                    int bestIdx = -1, bestDist = 0x7FFFFFFF;
                    int total = width * height;
                    for (int i = 0; i < total; ++i) {
                        if (hotNationId[i] == bestNation) {
                            int dist = absInt((i % width) - cx) + absInt((i / width) - cy);
                            if (dist < bestDist) { bestDist = dist; bestIdx = i; }
                        }
                    }
                    if (bestIdx >= 0) {
                        currentGrid[bestIdx].terrain = TERRAIN_C;
                        currentGrid[bestIdx].col.cityCollapseTimer = 0;
                        if (currentGrid[bestIdx].col.localTroopsFP < FP_ONE * 6) {
                            currentGrid[bestIdx].col.localTroopsFP = FP_ONE * 6;
                        }
                    }
                }
            }
        }

        applyPlayerUpgradesToTeam(static_cast<uint16_t>(playerTeamId));
        chunksDirty = true;
        topologyDirty = true;
        computeTopologyAndTelemetry(false);
        rebuildActiveSet();
        rebuildExportBuffers();
        updateAllVisuals();
        return 1;
    }

    int startSurvivalFromCurrentMap(int chosenPlayerTeam) {
        chunksDirty = true;
        topologyDirty = true;
        computeTopologyAndTelemetry(false);

        if (chosenPlayerTeam <= 0 || chosenPlayerTeam >= teamConfigs.size() ||
            !teamConfigs[chosenPlayerTeam].active || teamAreas[chosenPlayerTeam] <= 0) {
            return 0;
        }

        gameMode = MODE_SURVIVAL;
        campaignLevel = 0;
        campaignStatus = CAMP_PLAYING;
        tutorialPhase = 0;
        tutorialPauseReq = 0;
        playerTeamId = chosenPlayerTeam;
        currentTick = 0;
        survivalWave = 0;
        survivalIsland = 1;
        mobileUnits.clear();
        cityProductions.clear();
        playerOrderQueue.clear();
        tacticalOrderQueue.clear();
        queuedOrdersExportBuf.clear();
        actionEventCount = 0;
        resetPlayerUpgrades();
        playerAutoCity = false;
        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (t < teamOffensives.size()) teamOffensives[t] = OffensiveOrder();
            if (t < teamExperienceFP.size()) teamExperienceFP[t] = 0;
            if (t < teamRearAlerts.size()) teamRearAlerts[t] = RearAlert();
            if (t < teamPostures.size()) teamPostures[t] = (t == playerTeamId) ? 0 : 1;
            if (t < teamPlaneResearched.size()) teamPlaneResearched[t] = 0;
            if (t < teamArtilleryResearched.size()) teamArtilleryResearched[t] = 0;
            if (t < teamTankResearched.size()) teamTankResearched[t] = 0;
            if (t < teamTankCooldown.size()) teamTankCooldown[t] = 0;
            if (t < teamCohesionFP.size()) teamCohesionFP[t] = FP_ONE * 100;
            if (t < teamCollapseTicks.size()) teamCollapseTicks[t] = 0;
            if (t < teamBreakthroughTicks.size()) teamBreakthroughTicks[t] = 0;
            if (t < teamRescueCooldown.size()) teamRescueCooldown[t] = 0;
            if (t < teamDemobCooldown.size()) teamDemobCooldown[t] = 0;
            if (t < teamReqCooldown.size()) teamReqCooldown[t] = 0;
        }
        cityHangars.clear(); hangarExportBuf.clear();
        for (int ci = 0; ci < teamActionCooldowns.size(); ++ci) teamActionCooldowns[ci] = 0;

        rules.cityMinNationArea = 16;
        rules.cityMinGroupCells = 3;

        int activeWithArea = 0;
        int enemyActive = 0;
        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (!teamConfigs[t].active || teamAreas[t] <= 0) {
                teamConfigs[t].active = false;
                continue;
            }
            ++activeWithArea;
            teamConfigs[t].maxAreaLimit = 0;
            teamConfigs[t].expansionFrictionFP = 128;
            teamConfigs[t].troopRegenFP = 384;
            teamTreasuryFP[t] = (t == playerTeamId) ? (FP_ONE * 70) : (FP_ONE * 60);

            if (t == playerTeamId) {
                teamConfigs[t].isAI = false;
                teamConfigs[t].autoCityFounding = false;
            } else {
                ++enemyActive;
                teamConfigs[t].isAI = true;
                teamConfigs[t].aiArchetype = ((t - 1) % 3) + 1;
                teamConfigs[t].autoCityFounding = true;
            }

            if (teamCityCounts[t] == 0) {
                int bestNation = -1, bestSize = -1;
                for (int n = 1; n <= totalNations; ++n) {
                    if (nationTeams[n] == static_cast<uint16_t>(t) && nationSizes[n] > bestSize) {
                        bestSize = nationSizes[n]; bestNation = n;
                    }
                }
                if (bestNation > 0) {
                    int cx = static_cast<int>(nationCentroidX[bestNation]);
                    int cy = static_cast<int>(nationCentroidY[bestNation]);
                    int bestIdx = -1, bestDist = 0x7FFFFFFF;
                    int total = width * height;
                    for (int i = 0; i < total; ++i) {
                        if (hotNationId[i] == bestNation) {
                            int dist = absInt((i % width) - cx) + absInt((i / width) - cy);
                            if (dist < bestDist) { bestDist = dist; bestIdx = i; }
                        }
                    }
                    if (bestIdx >= 0) {
                        currentGrid[bestIdx].terrain = TERRAIN_C;
                        currentGrid[bestIdx].col.cityCollapseTimer = 0;
                        if (currentGrid[bestIdx].col.localTroopsFP < FP_ONE * 6) {
                            currentGrid[bestIdx].col.localTroopsFP = FP_ONE * 6;
                        }
                    }
                }
            }
        }

        if (enemyActive == 0) {
            uint16_t waveEnemy = (playerTeamId == 1) ? 2 : 1;
            ensureTeamExists(waveEnemy);
            teamConfigs[waveEnemy].active = true;
            teamConfigs[waveEnemy].isAI = true;
            teamConfigs[waveEnemy].autoCityFounding = true;
            teamConfigs[waveEnemy].maxAreaLimit = 0;
            teamConfigs[waveEnemy].expansionFrictionFP = 128;
            teamConfigs[waveEnemy].troopRegenFP = 384;
            teamTreasuryFP[waveEnemy] = FP_ONE * 60;
            ++activeWithArea;
        }

        survivalNationCount = activeWithArea < 2 ? 2 : activeWithArea;
        applyPlayerUpgradesToTeam(static_cast<uint16_t>(playerTeamId));
        chunksDirty = true;
        topologyDirty = true;
        computeTopologyAndTelemetry(false);
        rebuildActiveSet();
        rebuildExportBuffers();
        updateAllVisuals();
        return 1;
    }

    void loadSurvivalIsland(uint32_t seed, int islandNum, bool preservePlayerProgress,
                            int customW = 0, int customH = 0, int customFoci = -1, float customFocusScale = 1.0f) {
        bool savedPlaneRes = preservePlayerProgress && isUnitResearched(1, UNIT_PLANE);
        bool savedArtyRes  = preservePlayerProgress && isUnitResearched(1, UNIT_ARTILLERY);
        bool savedTankRes  = preservePlayerProgress && isUnitResearched(1, UNIT_TANK);
        int savedHangarLv  = preservePlayerProgress ? playerHangarLevel : 0;
        bool savedAutoCity = preservePlayerProgress ? playerAutoCity : false;

        gameMode = MODE_SURVIVAL;
        campaignLevel = 0;
        campaignStatus = CAMP_PLAYING;
        tutorialPhase = 0;
        tutorialPauseReq = 0;
        playerTeamId = 1;
        survivalIsland = islandNum < 1 ? 1 : islandNum;
        survivalSeed = seed == 0 ? 1337u : seed;
        survivalWave = 0;

        rules.cityMinNationArea = 16;
        rules.cityMinGroupCells = 3;

        uint32_t rng = survivalSeed;
        auto xorshift = [&]() -> uint32_t {
            rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
            return rng;
        };

        int mapDim = 64 + (survivalIsland - 1) * 8;
        if (mapDim > 112) mapDim = 112;
        int w = (customW >= 24 && customW <= 400) ? customW : mapDim;
        int h = (customH >= 24 && customH <= 400) ? customH : mapDim;
        int minDim = w < h ? w : h;

        if (survivalIsland <= 2) {
            survivalNationCount = 2;
        } else {
            int maxN = survivalIsland >= 5 ? 5 : survivalIsland;
            double mu = 2.0 + 0.40 * static_cast<double>(survivalIsland - 2);
            if (mu > 3.70) mu = 3.70;
            const double sigma = 0.85;
            double weights[6] = { 0, 0, 0, 0, 0, 0 };
            double totalW = 0.0;
            for (int n = 2; n <= maxN; ++n) {
                double diff = static_cast<double>(n) - mu;
                weights[n] = std::exp(-(diff * diff) / (2.0 * sigma * sigma));
                totalW += weights[n];
            }
            double roll = (static_cast<double>(xorshift()) / 4294967296.0) * totalW;
            double acc = 0.0;
            survivalNationCount = maxN;
            for (int n = 2; n <= maxN; ++n) {
                acc += weights[n];
                if (roll <= acc) { survivalNationCount = n; break; }
            }
        }

        initGrid(w, h, false);
        ensureTeamExists(static_cast<uint16_t>(survivalNationCount));

        if (!preservePlayerProgress) {
            resetPlayerUpgrades();
            playerAutoCity = false;
        } else {
            playerHangarLevel = savedHangarLv;
            playerAutoCity = savedAutoCity;
            setUnitResearched(1, UNIT_PLANE, savedPlaneRes);
            setUnitResearched(1, UNIT_ARTILLERY, savedArtyRes);
            setUnitResearched(1, UNIT_TANK, savedTankRes);
        }

        teamConfigs[1].colorRGBA = packRGBA(37, 99, 235);
        static const uint32_t ENEMY_PALETTE[8] = {
            packRGBA(220, 38, 38),
            packRGBA(16, 185, 129),
            packRGBA(234, 88, 12),
            packRGBA(147, 51, 234),
            packRGBA(219, 39, 119),
            packRGBA(202, 138, 4),
            packRGBA(101, 163, 13),
            packRGBA(244, 63, 94)
        };
        int palOrder[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
        for (int i = 7; i > 0; --i) {
            int j = static_cast<int>(xorshift() % static_cast<uint32_t>(i + 1));
            int tmp = palOrder[i]; palOrder[i] = palOrder[j]; palOrder[j] = tmp;
        }

        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (t <= survivalNationCount) {
                teamConfigs[t].active = true;
                teamConfigs[t].maxAreaLimit = 0;
                teamConfigs[t].expansionFrictionFP = 128;
                teamConfigs[t].troopRegenFP = 384;
                teamTreasuryFP[t] = (t == 1) ? (FP_ONE * 70) : (FP_ONE * 60);
                if (t == 1) {
                    teamConfigs[1].isAI = false;
                    teamConfigs[1].autoCityFounding = false;
                    applyPlayerUpgradesToTeam(1);
                    teamPostures[1] = 0;
                } else {
                    teamConfigs[t].colorRGBA = ENEMY_PALETTE[palOrder[(t - 2) % 8]];
                    teamConfigs[t].isAI = true;
                    teamConfigs[t].autoCityFounding = true;
                    teamConfigs[t].aiArchetype = ((t - 2) % 3) + 1;
                    teamConfigs[t].defenseMultFP = 1024;
                    teamConfigs[t].targetEquilibriumFP = 5120;
                    teamConfigs[t].maxCellTroopsFP = 12288;
                    teamPostures[t] = 1;
                    setUnitResearched(t, UNIT_PLANE, false);
                    setUnitResearched(t, UNIT_ARTILLERY, false);
                    setUnitResearched(t, UNIT_TANK, false);
                }
            } else {
                teamConfigs[t].active = false;
            }
        }

        auto hash2 = [&](int ix, int iy) -> int {
            uint32_t v = static_cast<uint32_t>(ix * 374761393 + iy * 668265263) ^ survivalSeed;
            v = (v ^ (v >> 13)) * 1274126177u;
            return static_cast<int>((v >> 16) & 255);
        };
        auto valueNoise = [&](int x, int y, int shift) -> int {
            int gx = x >> shift, gy = y >> shift;
            int mask = (1 << shift) - 1;
            int fx = x & mask, fy = y & mask;
            int v00 = hash2(gx, gy), v10 = hash2(gx + 1, gy);
            int v01 = hash2(gx, gy + 1), v11 = hash2(gx + 1, gy + 1);
            int top = v00 + (((v10 - v00) * fx) >> shift);
            int bot = v01 + (((v11 - v01) * fx) >> shift);
            return top + (((bot - top) * fy) >> shift);
        };

        bool sandboxArchipelago = (customFoci >= 0);
        int numFoci = sandboxArchipelago ? (customFoci > 16 ? 16 : customFoci) : (1 + static_cast<int>(xorshift() % 4));
        float fScale = customFocusScale;
        if (fScale < 0.25f) fScale = 0.25f;
        if (fScale > 3.0f) fScale = 3.0f;

        int fx[16], fy[16], fr[16];
        int baseRef = 11;
        if (sandboxArchipelago) {
            if (numFoci <= 1) baseRef = 18;
            else if (numFoci == 2) baseRef = 13;
            else if (numFoci == 3) baseRef = 11;
            else if (numFoci == 4) baseRef = 9;
            else if (numFoci <= 8) baseRef = 8;
            else baseRef = 6;
        } else {
            baseRef = (numFoci <= 1) ? 20 : (numFoci == 2 ? 15 : (numFoci == 3 ? 13 : 11));
        }
        int baseR = (baseRef * minDim) / 64;
        if (baseR < 4) baseR = 4;
        int scaledR = static_cast<int>(static_cast<float>(baseR) * fScale + 0.5f);
        if (scaledR < 3) scaledR = 3;

        if (numFoci > 0) {
            if (sandboxArchipelago) {
                int marginX = (scaledR * 2) / 3 + 3;
                int marginY = (scaledR * 2) / 3 + 3;
                if (marginX > w / 5) marginX = w / 5;
                if (marginY > h / 5) marginY = h / 5;
                if (marginX < 5) marginX = 5;
                if (marginY < 5) marginY = 5;
                int spanX = w - 2 * marginX; if (spanX < 1) spanX = 1;
                int spanY = h - 2 * marginY; if (spanY < 1) spanY = 1;

                if (numFoci == 1) {
                    fx[0] = w / 2 + static_cast<int>(xorshift() % 9) - 4;
                    fy[0] = h / 2 + static_cast<int>(xorshift() % 9) - 4;
                    fr[0] = scaledR;
                } else {
                    fx[0] = marginX + static_cast<int>(xorshift() % static_cast<uint32_t>(spanX));
                    fy[0] = marginY + static_cast<int>(xorshift() % static_cast<uint32_t>(spanY));
                    fr[0] = scaledR;
                    for (int f = 1; f < numFoci; ++f) {
                        int bestX = fx[0], bestY = fy[0];
                        int64_t bestMinD2 = -1;
                        for (int c = 0; c < 32; ++c) {
                            int cx = marginX + static_cast<int>(xorshift() % static_cast<uint32_t>(spanX));
                            int cy = marginY + static_cast<int>(xorshift() % static_cast<uint32_t>(spanY));
                            int64_t minD2 = 0x7FFFFFFFFFFFFFFFLL;
                            for (int j = 0; j < f; ++j) {
                                int64_t ddx = cx - fx[j], ddy = cy - fy[j];
                                int64_t d2 = ddx * ddx + ddy * ddy;
                                if (d2 < minD2) minD2 = d2;
                            }
                            if (minD2 > bestMinD2) {
                                bestMinD2 = minD2;
                                bestX = cx;
                                bestY = cy;
                            }
                        }
                        fx[f] = bestX;
                        fy[f] = bestY;
                        fr[f] = scaledR;
                    }
                }
            } else {
                int marginX = w / 6; if (marginX < 4) marginX = 4;
                int marginY = h / 6; if (marginY < 4) marginY = 4;
                fx[0] = w / 2 + static_cast<int>(xorshift() % 9) - 4;
                fy[0] = h / 2 + static_cast<int>(xorshift() % 9) - 4;
                if (fx[0] < marginX) fx[0] = marginX; if (fx[0] > w - marginX - 1) fx[0] = w - marginX - 1;
                if (fy[0] < marginY) fy[0] = marginY; if (fy[0] > h - marginY - 1) fy[0] = h - marginY - 1;
                fr[0] = scaledR;
                int jitterRange = (baseR / 3) + 3;
                for (int f = 1; f < numFoci; ++f) {
                    int parent = static_cast<int>(xorshift() % f);
                    int ang = static_cast<int>(xorshift() & 7);
                    static const int ADX[8] = { 10, 7, 0, -7, -10, -7, 0, 7 };
                    static const int ADY[8] = { 0, 7, 10, 7, 0, -7, -10, -7 };
                    int dist = baseR + static_cast<int>(xorshift() % static_cast<uint32_t>(jitterRange)) - (jitterRange / 2);
                    fx[f] = fx[parent] + (ADX[ang] * dist) / 10;
                    fy[f] = fy[parent] + (ADY[ang] * dist) / 10;
                    if (fx[f] < marginX) fx[f] = marginX; if (fx[f] > w - marginX - 1) fx[f] = w - marginX - 1;
                    if (fy[f] < marginY) fy[f] = marginY; if (fy[f] > h - marginY - 1) fy[f] = h - marginY - 1;
                    fr[f] = scaledR;
                }
            }
        }

        int total = w * h;
        Core::DynamicArray<uint8_t> landMask(total);
        landMask.resize(total, 0);
        int infR = (scaledR * 145) / 100;
        if (infR < 4) infR = 4;
        int64_t infR2 = static_cast<int64_t>(infR) * infR;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int wx = x + ((valueNoise(x + 17, y + 31, 3) - 128) >> 4);
                int wy = y + ((valueNoise(x + 53, y + 11, 3) - 128) >> 4);
                int nBase = (valueNoise(wx, wy, 3) * 3 + valueNoise(wx, wy, 2)) >> 2;
                int pot = 0;
                if (numFoci == 0) {
                    int dx = x - w / 2, dy = y - h / 2;
                    float normR = (static_cast<float>(minDim) / 64.0f) * fScale;
                    if (normR < 0.25f) normR = 0.25f;
                    int edgeFall = static_cast<int>(static_cast<float>(dx * dx + dy * dy) / (5.0f * normR * normR));
                    pot = nBase - edgeFall + 40;
                } else if (sandboxArchipelago) {
                    int maxPot = 0, secondPot = 0;
                    for (int f = 0; f < numFoci; ++f) {
                        int dx = wx - fx[f], dy = wy - fy[f];
                        int64_t d2 = static_cast<int64_t>(dx) * dx + static_cast<int64_t>(dy) * dy;
                        if (d2 < infR2) {
                            int64_t rem = infR2 - d2;
                            int64_t ratio = (rem << 10) / infR2;
                            int fPot = static_cast<int>((ratio * ratio * 245) >> 20);
                            if (fPot > maxPot) { secondPot = maxPot; maxPot = fPot; }
                            else if (fPot > secondPot) { secondPot = fPot; }
                        }
                    }
                    int potSum = maxPot + (secondPot >> 2);
                    if (potSum > 255) potSum = 255;
                    pot = (potSum * 3 + nBase) >> 2;
                } else {
                    int64_t potSum = 0;
                    for (int f = 0; f < numFoci; ++f) {
                        int dx = wx - fx[f], dy = wy - fy[f];
                        int64_t d2 = static_cast<int64_t>(dx) * dx + static_cast<int64_t>(dy) * dy + 12;
                        potSum += (static_cast<int64_t>(fr[f]) * fr[f] * 110) / d2;
                    }
                    if (potSum > 400) potSum = 400;
                    pot = static_cast<int>((potSum * 3 + nBase) >> 2);
                }
                int idx = index(x, y);
                bool inMargin = (x < 3 || x >= w - 3 || y < 3 || y >= h - 3);
                landMask[idx] = (!inMargin && pot >= 115) ? 1 : 0;
                currentGrid[idx] = Cell();
                currentGrid[idx].col.elevation = static_cast<uint8_t>(pot > 255 ? 255 : (pot < 0 ? 0 : pot));
            }
        }

        // Suavizado celular (2 iteraciones)
        Core::DynamicArray<uint8_t> tmpMask(total);
        tmpMask.resize(total, 0);
        for (int it = 0; it < 2; ++it) {
            for (int y = 1; y < h - 1; ++y) {
                for (int x = 1; x < w - 1; ++x) {
                    int cnt = 0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) cnt += landMask[index(x + dx, y + dy)];
                    tmpMask[index(x, y)] = (cnt >= 5) ? 1 : 0;
                }
            }
            for (int y = 1; y < h - 1; ++y)
                for (int x = 1; x < w - 1; ++x) landMask[index(x, y)] = tmpMask[index(x, y)];
        }

        // Cordilleras interiores no habitables (terrenos cafes y montanas blancas) sin aislar tierra colonizable
        Core::DynamicArray<uint8_t> mountainMask(total);
        mountainMask.resize(total, 0);
        for (int y = 2; y < h - 2; ++y) {
            for (int x = 2; x < w - 2; ++x) {
                int idx = index(x, y);
                if (landMask[idx] == 0) continue;
                int ridge = valueNoise(x + 211, y + 137, 2);
                if (currentGrid[idx].col.elevation >= 165 && ridge >= 198) {
                    mountainMask[idx] = (ridge >= 224) ? 2 : 1;
                    landMask[idx] = 0;
                }
            }
        }

        // En Survival regular conservar la isla principal; en Sandbox conservar todas las islas validas (>=12 celdas)
        Core::DynamicArray<int> compId(total);
        compId.resize(total, 0);
        Core::DynamicArray<int> compSizes(32);
        compSizes.pushBack(0);
        int curComp = 0, bestComp = 0, bestCompSize = 0;
        for (int i = 0; i < total; ++i) {
            if (landMask[i] == 0 || compId[i] != 0) continue;
            ++curComp;
            int sz = 0;
            reusableQueue.clear();
            compId[i] = curComp;
            reusableQueue.enqueue(i);
            while (!reusableQueue.isEmpty()) {
                int curr = reusableQueue.dequeue();
                ++sz;
                int cx = curr % width, cy = curr / width;
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + DX[d], ny = cy + DY[d];
                    if (!inBounds(nx, ny)) continue;
                    int nIdx = index(nx, ny);
                    if (landMask[nIdx] != 0 && compId[nIdx] == 0) {
                        compId[nIdx] = curComp;
                        reusableQueue.enqueue(nIdx);
                    }
                }
            }
            compSizes.pushBack(sz);
            if (sz > bestCompSize) { bestCompSize = sz; bestComp = curComp; }
        }
        if (bestComp > 0) {
            for (int i = 0; i < total; ++i) {
                if (landMask[i] == 0) continue;
                int cid = compId[i];
                bool keep = sandboxArchipelago ? (compSizes[cid] >= 12 || cid == bestComp) : (cid == bestComp);
                if (!keep) {
                    landMask[i] = 0;
                    bool touchMtn = false;
                    int cx = i % width, cy = i / width;
                    for (int d = 0; d < 4; ++d) {
                        int nx = cx + DX[d], ny = cy + DY[d];
                        if (inBounds(nx, ny) && mountainMask[index(nx, ny)] > 0) { touchMtn = true; break; }
                    }
                    if (touchMtn) mountainMask[i] = 1;
                }
            }
        }

        // Respaldo minimo si un escalar muy pequeno dejo la isla sin tierra suficiente
        if (bestCompSize < 25) {
            int cx = w / 2, cy = h / 2;
            for (int dy = -4; dy <= 4; ++dy) {
                for (int dx = -4; dx <= 4; ++dx) {
                    if (dx * dx + dy * dy <= 18 && inBounds(cx + dx, cy + dy)) {
                        int idx = index(cx + dx, cy + dy);
                        landMask[idx] = 1;
                        mountainMask[idx] = 0;
                    }
                }
            }
        }

        // Distancia maritima a la costa para graduar azules muertos en el oceano
        Core::DynamicArray<uint8_t> seaDist(total);
        seaDist.resize(total, 255);
        reusableQueue.clear();
        for (int i = 0; i < total; ++i) {
            if (landMask[i] != 0 || mountainMask[i] != 0) {
                seaDist[i] = 0;
                reusableQueue.enqueue(i);
            }
        }
        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue();
            uint8_t nd = seaDist[curr] < 12 ? static_cast<uint8_t>(seaDist[curr] + 1) : 12;
            int cx = curr % width, cy = curr / width;
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (seaDist[nIdx] == 255) {
                    seaDist[nIdx] = nd;
                    if (nd < 6) reusableQueue.enqueue(nIdx);
                }
            }
        }

        Core::DynamicArray<int> landCells(total / 2 + 16);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int idx = index(x, y);
                Cell& c = currentGrid[idx];
                uint8_t el = c.col.elevation;
                if (mountainMask[idx] > 0) {
                    int det = valueNoise(x + 61, y + 89, 2);
                    c.terrain = TERRAIN_N;
                    c.clearTransitData();
                    c.col.elevation = (mountainMask[idx] == 2)
                        ? static_cast<uint8_t>(208 + ((det * 44) >> 8))
                        : static_cast<uint8_t>(128 + ((det * 66) >> 8));
                } else if (landMask[idx] == 0) {
                    int det = valueNoise(x + 29, y + 73, 2);
                    c.terrain = TERRAIN_N;
                    c.clearTransitData();
                    uint8_t sd = seaDist[idx];
                    if (sd <= 1) c.col.elevation = static_cast<uint8_t>(98 + (det >> 4));
                    else if (sd == 2) c.col.elevation = static_cast<uint8_t>(62 + (det >> 3));
                    else c.col.elevation = static_cast<uint8_t>(18 + (det >> 3));
                } else {
                    int hum = valueNoise(x + 97, y + 41, 2);
                    c.growthFactor = static_cast<uint8_t>(48 + (hum >> 2));
                    if (el >= 195) c.terrain = TERRAIN_F;
                    else if (hum >= 185) { c.terrain = TERRAIN_R; c.growthFactor = 112; }
                    else if (hum <= 60) c.terrain = TERRAIN_S;
                    else c.terrain = TERRAIN_H;
                    landCells.pushBack(idx);
                }
            }
        }

        // Ubicar capitales de las N naciones maximizando la separacion entre ellas
        int spawnIdx[6];
        int spawned = 0;
        if (!landCells.isEmpty()) {
            spawnIdx[0] = landCells[static_cast<int>(xorshift() % static_cast<uint32_t>(landCells.size()))];
            spawned = 1;
            for (int k = 1; k < survivalNationCount; ++k) {
                int bestCell = landCells[0];
                int bestMinDist = -1;
                for (int ci = 0; ci < landCells.size(); ++ci) {
                    int cand = landCells[ci];
                    int cx = cand % width, cy = cand / width;
                    int minDist = 0x7FFFFFFF;
                    for (int s = 0; s < spawned; ++s) {
                        int sx = spawnIdx[s] % width, sy = spawnIdx[s] / width;
                        int d = absInt(cx - sx) + absInt(cy - sy);
                        if (d < minDist) minDist = d;
                    }
                    if (minDist > bestMinDist) { bestMinDist = minDist; bestCell = cand; }
                }
                spawnIdx[spawned++] = bestCell;
            }
        }

        for (int k = 0; k < spawned; ++k) {
            uint16_t t = static_cast<uint16_t>(k + 1);
            int px = spawnIdx[k] % width, py = spawnIdx[k] / width;
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    int nx = px + dx, ny = py + dy;
                    if (!inBounds(nx, ny)) continue;
                    int idx = index(nx, ny);
                    if (dx != 0 || dy != 0) {
                        if (landMask[idx] == 0) continue;
                    }
                    currentGrid[idx].terrain = (dx == 0 && dy == 0) ? TERRAIN_C : TERRAIN_H;
                    currentGrid[idx].clearColonizedData();
                    currentGrid[idx].col.teamId = t;
                    currentGrid[idx].col.localTroopsFP = (dx == 0 && dy == 0) ? (FP_ONE * 6) : (FP_ONE * 3);
                }
            }
        }

        chunksDirty = true;
        computeTopologyAndTelemetry(false); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    void loadSurvival(uint32_t seed) {
        loadSurvivalIsland(seed, 1, false);
    }

    void nextSurvivalIsland() {
        uint32_t nextSeed = survivalSeed ^ static_cast<uint32_t>((survivalIsland + 1) * 2654435761u);
        nextSeed ^= nextSeed << 13; nextSeed ^= nextSeed >> 17; nextSeed ^= nextSeed << 5;
        if (nextSeed == 0) nextSeed = 2026u + static_cast<uint32_t>(survivalIsland);
        loadSurvivalIsland(nextSeed, survivalIsland + 1, true);
    }

    void loadXorGate(bool enableA, bool enableB) {
        gameMode = MODE_SANDBOX;
        initGrid(9, 9, true);
        const char* layout[9] = {
            "AHHNNNNNN", "AHHTTNNNN", "AHHNTNNNN", "NNNNTNNNN", "NNNHTTTON",
            "NNNNTNNNN", "BHHNTNNNN", "BHHTTNNNN", "BHHNNNNNN"
        };
        for (int y = 0; y < 9; ++y) {
            for (int x = 0; x < 9; ++x) {
                char ch = layout[y][x]; Cell& c = currentGrid[index(x, y)]; c = Cell();
                if (ch == 'N')      { c.terrain = TERRAIN_N; c.clearTransitData(); }
                else if (ch == 'T') { c.terrain = TERRAIN_T; c.clearTransitData(); }
                else if (ch == 'H') c.terrain = TERRAIN_H;
                else if (ch == 'O') c.terrain = TERRAIN_O;
                else if (ch == 'A') { c.terrain = TERRAIN_H; c.col.teamId = enableA ? 1 : 0; c.col.localTroopsFP = enableA ? FP_ONE : 0; }
                else if (ch == 'B') { c.terrain = TERRAIN_H; c.col.teamId = enableB ? 2 : 0; c.col.localTroopsFP = enableB ? FP_ONE : 0; }
            }
        }
        chunksDirty = true;
        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    int cmdDispatchDirectedInternal(int ox, int oy, int tx, int ty, int level, bool allowQueue) {
        if (!inBounds(ox, oy) || !inBounds(tx, ty)) return 0;
        if (ox == tx && oy == ty) return 0;
        int oIdx = index(ox, oy);
        uint16_t team = hotTeam[oIdx];
        int nId = hotNationId[oIdx];
        if (team == 0 || nId <= 0) return 0;
        const TeamConfig& cfg = getConfigSafe(team);

        MobileUnit u;
        u.teamId = team; u.type = UNIT_INFANTRY; u.active = 1;
        if (!computeGroundPath(ox, oy, tx, ty, u)) return 0;

        int supplyCost = (level == 0) ? COST_DISPATCH_LOW : (level == 1 ? COST_DISPATCH_MED : COST_DISPATCH_HIGH);
        bool cdOk = isActionReady(team, 0);
        bool allowOverpay = allowQueue;
        int effCost = cdOk ? supplyCost : (supplyCost * 2);
        bool canPayNow = (gameMode == MODE_SANDBOX) ||
                         (cdOk ? (teamTreasuryFP[team] >= (static_cast<int64_t>(supplyCost) << FP_SHIFT))
                               : (allowOverpay && teamTreasuryFP[team] >= (static_cast<int64_t>(effCost) << FP_SHIFT)));
        bool surplusOk = (gameMode == MODE_SANDBOX) || (computeLocalSurplusFP(ox, oy, team, cfg.supplyRadius + 1) >= getRequiredDispatchSurplusFP(level));

        if (!canPayNow || !surplusOk) {
            if (allowQueue && gameMode != MODE_SANDBOX && team == static_cast<uint16_t>(playerTeamId) && tacticalOrderQueue.size() < 3) {
                tacticalOrderQueue.enqueue(QueuedTacticalOrder(1, static_cast<uint8_t>(level < 0 ? 0 : (level > 2 ? 2 : level)), ox, oy, tx, ty));
                rebuildQueuedOrdersExport();
                return 2;
            }
            return -1;
        }

        int32_t pctFP = (level == 0) ? 154 : (level == 1 ? 358 : 614);
        int64_t req64 = (nationTroopsFP[nId] * pctFP) >> FP_SHIFT;
        int32_t areaScale = nationSizes[nId] > 20 ? ((nationSizes[nId] - 20) * (level + 1) * 48) : 0;
        req64 += areaScale;
        int64_t maxForce64 = cfg.transitMaxForceFP + (static_cast<int64_t>(nationSizes[nId]) << (FP_SHIFT - 3));
        if (cfg.transitMaxForceFP > 0 && req64 > maxForce64) req64 = maxForce64;
        int32_t sentFP = consumeRadialSupply(ox, oy, team, cfg.supplyRadius + 2, static_cast<int32_t>(req64), true);
        if (sentFP <= 0) return -1;

        spendTreasury(team, effCost);
        if (cdOk) triggerActionCooldown(team, 0);
        u.troopsFP = sentFP;
        spawnMobileUnit(u);
        pushActionEvent(team, 1, tx, ty);
        rebuildExportBuffers();
        return 1;
    }

    int cmdDispatchDirected(int ox, int oy, int tx, int ty, int level, bool allowQueue = false) {
        int r = cmdDispatchDirectedInternal(ox, oy, tx, ty, level, allowQueue);
        return r < 0 ? 0 : r;
    }

    int getRoadLineCost(int x0, int y0, int x1, int y1) const {
        if (!inBounds(x0, y0) || !inBounds(x1, y1)) return 0;
        int countN = 0;
        forEachLineCell(x0, y0, x1, y1, [&](int cx, int cy) {
            if (inBounds(cx, cy) && hotTerrain[index(cx, cy)] == TERRAIN_N) ++countN;
            return true;
        });
        return countN * 10;
    }

    bool cmdBuildRoadLine(int x0, int y0, int x1, int y1, int teamId) {
        if (!inBounds(x0, y0) || !inBounds(x1, y1)) return false;
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        if (!isActionReady(uTeam, 3)) return false;
        int cost = getRoadLineCost(x0, y0, x1, y1);
        if (cost <= 0 || !spendTreasury(uTeam, cost)) return false;
        triggerActionCooldown(uTeam, 3);
        forEachLineCell(x0, y0, x1, y1, [&](int cx, int cy) {
            if (inBounds(cx, cy)) {
                int cIdx = index(cx, cy);
                if (hotTerrain[cIdx] == TERRAIN_N) {
                    currentGrid[cIdx].terrain = TERRAIN_T;
                    currentGrid[cIdx].clearTransitData();
                    syncHotCell(cIdx);
                    updateCellVisual(cIdx);
                }
            }
            return true;
        });
        pushActionEvent(uTeam, 6, (x0 + x1) >> 1, (y0 + y1) >> 1);
        topologyDirty = true; computeTopologyAndTelemetry(false); rebuildActiveSet(); ++renderVersion;
        return true;
    }

    int cmdStartInvasionToInternal(int ox, int oy, int tx, int ty, bool allowQueue) {
        if (!inBounds(ox, oy) || !inBounds(tx, ty)) return 0;
        if (ox == tx && oy == ty) return 0;
        int idx = index(ox, oy);
        uint16_t team = hotTeam[idx];
        int nId = hotNationId[idx];
        if (team == 0 || nId <= 0 || team >= teamOffensives.size()) return 0;

        int dynCost = computeInvasionCostForArea(nationSizes[nId]);
        bool cdOk = isActionReady(team, 1);
        bool allowOverpay = allowQueue;
        int effCost = cdOk ? dynCost : (dynCost * 2);
        bool canPayNow = (gameMode == MODE_SANDBOX) ||
                         (cdOk ? (teamTreasuryFP[team] >= (static_cast<int64_t>(dynCost) << FP_SHIFT))
                               : (allowOverpay && teamTreasuryFP[team] >= (static_cast<int64_t>(effCost) << FP_SHIFT)));
        if (!canPayNow) {
            if (allowQueue && gameMode != MODE_SANDBOX && team == static_cast<uint16_t>(playerTeamId) && tacticalOrderQueue.size() < 3) {
                tacticalOrderQueue.enqueue(QueuedTacticalOrder(2, 0, ox, oy, tx, ty));
                rebuildQueuedOrdersExport();
                return 2;
            }
            return -1;
        }

        spendTreasury(team, effCost);
        int vx = tx - ox, vy = ty - oy;
        int primaryDir = (absInt(vx) >= absInt(vy)) ? (vx >= 0 ? DIR_RIGHT : DIR_LEFT) : (vy >= 0 ? DIR_DOWN : DIR_UP);
        teamOffensives[team].active = true;
        teamOffensives[team].dir = primaryDir;
        teamOffensives[team].targetX = tx;
        teamOffensives[team].targetY = ty;
        teamOffensives[team].vecX = vx;
        teamOffensives[team].vecY = vy;
        teamOffensives[team].ticksRemaining = 35;
        teamOffensives[team].nationId = nId;
        teamOffensives[team].anchorIdx = idx;
        if (cdOk) triggerActionCooldown(team, 1);
        pushActionEvent(team, 2, tx, ty);
        rebuildActiveSet();
        return 1;
    }

    int cmdStartInvasionTo(int ox, int oy, int tx, int ty, bool allowQueue = false) {
        int r = cmdStartInvasionToInternal(ox, oy, tx, ty, allowQueue);
        return r < 0 ? 0 : r;
    }

    void cmdClearOrderQueue() {
        tacticalOrderQueue.clear();
        rebuildQueuedOrdersExport();
    }

    void setTeamPosture(int teamId, int posture) {
        if (teamId <= 0 || teamId >= teamPostures.size()) return;
        uint8_t p = (posture <= 0) ? 0 : 1;
        if (teamPostures[teamId] != p) {
            teamPostures[teamId] = p;
            rebuildActiveSet();
            ++renderVersion;
        }
    }

    int getTeamPosture(int teamId) const {
        return (teamId > 0 && teamId < teamPostures.size()) ? static_cast<int>(teamPostures[teamId]) : 1;
    }

    int getActionEventCount() {
        int cnt = actionEventCount;
        for (int i = 0; i < cnt; ++i) {
            int slot = (actionEventSeq - cnt + i) & 15;
            actionEventExport[i * 5 + 0] = actionEventRing[slot].seq;
            actionEventExport[i * 5 + 1] = actionEventRing[slot].teamId;
            actionEventExport[i * 5 + 2] = actionEventRing[slot].kind;
            actionEventExport[i * 5 + 3] = actionEventRing[slot].x;
            actionEventExport[i * 5 + 4] = actionEventRing[slot].y;
        }
        return cnt;
    }
    int32_t* getActionEventPtr() { return actionEventExport; }

    int getActionCooldown(int teamId, int actionIdx) const {
        if (teamId <= 0 || actionIdx < 0 || actionIdx >= ACTION_CD_SLOTS) return 0;
        int pos = teamId * ACTION_CD_SLOTS + actionIdx;
        return pos < teamActionCooldowns.size() ? teamActionCooldowns[pos] : 0;
    }

    int getInvasionCost(int x, int y) const {
        if (!inBounds(x, y)) return 0;
        int nId = hotNationId[index(x, y)];
        if (nId <= 0 || nId >= nationSizes.size()) return 0;
        return computeInvasionCostForArea(nationSizes[nId]);
    }

    int getDispatchSurplusPct(int x, int y, int level) const {
        if (!inBounds(x, y)) return 0;
        uint16_t team = hotTeam[index(x, y)];
        if (team == 0) return 0;
        const TeamConfig& cfg = getConfigSafe(team);
        int32_t req = getRequiredDispatchSurplusFP(level);
        if (req <= 0) return 100;
        int32_t avail = computeLocalSurplusFP(x, y, team, cfg.supplyRadius + 1);
        int pct = static_cast<int>((static_cast<int64_t>(avail) * 100) / req);
        return pct > 100 ? 100 : (pct < 0 ? 0 : pct);
    }

    float getTeamExperience(int teamId) const {
        return (teamId > 0 && teamId < teamExperienceFP.size()) ? static_cast<float>(teamExperienceFP[teamId]) / FP_ONE : 0.0f;
    }

    int getTeamXpBonusPct(int teamId) const {
        if (teamId <= 0 || teamId >= teamExperienceFP.size()) return 0;
        int32_t m = getTeamXpMultFP(static_cast<uint16_t>(teamId));
        return ((m - FP_ONE) * 100) >> FP_SHIFT;
    }

    float getCellAttackMult(int x, int y) const {
        if (!inBounds(x, y)) return 1.0f;
        int nId = hotNationId[index(x, y)];
        if (nId <= 0 || nId >= nationAttackMultFP.size()) return 1.0f;
        return static_cast<float>(nationAttackMultFP[nId]) / FP_ONE;
    }

    int getSurvivalWave() const { return survivalWave; }
    int getSurvivalIsland() const { return survivalIsland; }
    void setSurvivalIsland(int isl) { survivalIsland = isl < 1 ? 1 : isl; }
    int getSurvivalNationCount() const { return survivalNationCount; }
    uint32_t getSurvivalSeed() const { return survivalSeed; }

    int getTeamInvasionTicks(int teamId) const {
        if (teamId <= 0 || teamId >= teamOffensives.size() || !teamOffensives[teamId].active) return 0;
        return teamOffensives[teamId].ticksRemaining;
    }
    int getTeamInvasionNation(int teamId) const {
        if (teamId <= 0 || teamId >= teamOffensives.size() || !teamOffensives[teamId].active) return 0;
        return teamOffensives[teamId].nationId;
    }
    int getTeamInvasionAnchorX(int teamId) const {
        if (teamId <= 0 || teamId >= teamOffensives.size() || !teamOffensives[teamId].active || teamOffensives[teamId].anchorIdx < 0) return -1;
        return teamOffensives[teamId].anchorIdx % width;
    }
    int getTeamInvasionAnchorY(int teamId) const {
        if (teamId <= 0 || teamId >= teamOffensives.size() || !teamOffensives[teamId].active || teamOffensives[teamId].anchorIdx < 0) return -1;
        return teamOffensives[teamId].anchorIdx / width;
    }
    int getTeamInvasionTargetX(int teamId) const {
        if (teamId <= 0 || teamId >= teamOffensives.size() || !teamOffensives[teamId].active) return -1;
        return teamOffensives[teamId].targetX;
    }
    int getTeamInvasionTargetY(int teamId) const {
        if (teamId <= 0 || teamId >= teamOffensives.size() || !teamOffensives[teamId].active) return -1;
        return teamOffensives[teamId].targetY;
    }
    int32_t* getQueuedOrdersPtr() { return queuedOrdersExportBuf.rawData(); }
    int getQueuedOrderCount() const { return queuedOrdersExportBuf.size() / 6; }

    void computeCityCandidatesForTeam(int teamId) {
        cityCandBuf.clear();
        if (topologyDirty || softTopologyDirty) computeTopologyAndTelemetry(false);
        for (int n = 1; n <= totalNations; ++n) {
            if (nationTeams[n] != static_cast<uint16_t>(teamId)) continue;
            nationCellMembers.clear();
            for (int cy = 0; cy < chunkH; ++cy) {
                int y0 = cy << CHUNK_SHIFT;
                int y1 = y0 + CHUNK_SIZE; if (y1 > height) y1 = height;
                int chunkRow = cy * chunkW;
                for (int cx = 0; cx < chunkW; ++cx) {
                    if (chunkOccupiedCount[chunkRow + cx] == 0) continue;
                    int x0 = cx << CHUNK_SHIFT;
                    int x1 = x0 + CHUNK_SIZE; if (x1 > width) x1 = width;
                    for (int y = y0; y < y1; ++y) {
                        int rowBase = y * width;
                        for (int x = x0; x < x1; ++x) {
                            if (hotNationId[rowBase + x] == n) nationCellMembers.pushBack(rowBase + x);
                        }
                    }
                }
            }
            collectCityCandidatesInNation(n, static_cast<uint16_t>(teamId), nationSizes[n], nationTroopsFP[n], &cityCandBuf);
        }
    }

    bool cmdFoundCityAt(int x, int y, int teamId) {
        if (!inBounds(x, y)) return false;
        computeCityCandidatesForTeam(teamId);
        bool valid = false;
        for (int i = 0; i < cityCandBuf.size(); i += 2) if (cityCandBuf[i] == x && cityCandBuf[i + 1] == y) { valid = true; break; }
        if (!valid) return false;
        if (!isActionReady(static_cast<uint16_t>(teamId), 4)) return false;
        if (!spendTreasury(static_cast<uint16_t>(teamId), COST_FOUND_CITY)) return false;
        triggerActionCooldown(static_cast<uint16_t>(teamId), 4);

        int idx = index(x, y);
        currentGrid[idx].terrain = TERRAIN_C; currentGrid[idx].col.cityCollapseTimer = 0;
        syncHotCell(idx);
        pushActionEvent(static_cast<uint16_t>(teamId), 4, x, y);
        topologyDirty = true; computeTopologyAndTelemetry(false); rebuildActiveSet(); updateCellVisual(idx); ++renderVersion;
        return true;
    }

    bool cmdQueueProduction(int cx, int cy, int unitType, int tx, int ty) {
        bool toHangar = (tx < 0 && ty < 0);
        if (!inBounds(cx, cy) || (!toHangar && !inBounds(tx, ty))) return false;
        int cIdx = index(cx, cy);
        uint16_t cTeam = hotTeam[cIdx];
        if (hotTerrain[cIdx] != TERRAIN_C || cTeam == 0 || isCityInProduction(cIdx)) return false;
        if (toHangar) {
            int maxPerCity = (gameMode == MODE_SANDBOX) ? 3 : playerHangarLevel;
            if (maxPerCity <= 0) return false;
            int used = 0;
            for (int h = 0; h < cityHangars.size(); ++h) {
                if (cityHangars[h].active && cityHangars[h].cityIdx == cIdx && cityHangars[h].teamId == cTeam) ++used;
            }
            for (int i = 0; i < cityProductions.size(); ++i) {
                if (cityProductions[i].ticksRemaining > 0 && cityProductions[i].cellIdx == cIdx && cityProductions[i].targetX < 0 && cityProductions[i].teamId == cTeam) ++used;
            }
            if (used >= maxPerCity) return false;
        }

        if (gameMode != MODE_SANDBOX) {
            if ((unitType == UNIT_PLANE || unitType == UNIT_ARTILLERY || unitType == UNIT_TANK) && !isUnitResearched(cTeam, unitType)) {
                return false;
            }
            if (unitType == UNIT_TANK && cTeam < teamTankCooldown.size() && teamTankCooldown[cTeam] > 0) return false;
        }

        bool isAir = (unitType == UNIT_PLANE);
        if (!toHangar && isAir && (absInt(cx - tx) + absInt(cy - ty) > rules.planeMaxRange)) return false;

        int baseTicks = 20, econCost = 50;
        int32_t troopCost = FP_ONE * 4;
        if (unitType == UNIT_TANK)           { baseTicks = 32; econCost = 130; troopCost = FP_ONE * 6; }
        else if (unitType == UNIT_PLANE)     { baseTicks = 22; econCost = 55;  troopCost = FP_ONE * 5; }
        else if (unitType == UNIT_ARTILLERY) { baseTicks = 28; econCost = 75;  troopCost = FP_ONE * 5; }

        if (gameMode != MODE_SANDBOX && teamTreasuryFP[cTeam] < (static_cast<int64_t>(econCost) << FP_SHIFT)) return false;
        if (consumeRadialSupply(cx, cy, cTeam, 4, troopCost, true) < (troopCost >> 1)) return false;
        spendTreasury(cTeam, econCost);
        if (unitType == UNIT_TANK && gameMode != MODE_SANDBOX && cTeam < teamTankCooldown.size()) {
            teamTankCooldown[cTeam] = 110;
        }

        const TeamConfig& cfg = getConfigSafe(cTeam);
        int effTicks = static_cast<int>((static_cast<int64_t>(baseTicks) << FP_SHIFT) / (cfg.prodSpeedMultFP > 256 ? cfg.prodSpeedMultFP : 256));
        if (effTicks < 6) effTicks = 6;

        CityProductionSlot slot;
        slot.cellIdx = cIdx; slot.teamId = cTeam; slot.unitType = static_cast<uint8_t>(unitType);
        slot.targetX = tx; slot.targetY = ty;
        slot.payloadTroopsFP = (unitType == UNIT_TANK) ? (FP_ONE * 14) : ((unitType == UNIT_PLANE) ? (FP_ONE * 9) : troopCost);
        slot.ticksRemaining = effTicks; slot.totalTicks = effTicks;
        slot.blockedByWar = hasEnemyWithinRadius(cx, cy, cTeam, rules.cityWarBlockRadius) ? 1 : 0;

        bool placed = false;
        for (int i = 0; i < cityProductions.size(); ++i) {
            if (cityProductions[i].ticksRemaining <= 0) { cityProductions[i] = slot; placed = true; break; }
        }
        if (!placed) cityProductions.pushBack(slot);
        rebuildExportBuffers();
        return true;
    }

    bool cmdCancelProduction(int cx, int cy) {
        if (!inBounds(cx, cy)) return false;
        int cIdx = index(cx, cy);
        for (int i = 0; i < cityProductions.size(); ++i) {
            if (cityProductions[i].cellIdx == cIdx && cityProductions[i].ticksRemaining > 0) {
                cityProductions[i].ticksRemaining = 0; rebuildExportBuffers(); return true;
            }
        }
        return false;
    }

    int getUnitResearchCost(int unitType) const {
        if (unitType == UNIT_PLANE) return 90;
        if (unitType == UNIT_ARTILLERY) return 135;
        if (unitType == UNIT_TANK) return 180;
        return 0;
    }
    int getUnitResearchXpReq(int unitType) const {
        if (unitType == UNIT_PLANE) return 3;
        if (unitType == UNIT_ARTILLERY) return 6;
        if (unitType == UNIT_TANK) return 10;
        return 0;
    }
    bool isUnitResearched(int teamId, int unitType) const {
        if (gameMode == MODE_SANDBOX) return true;
        if (teamId <= 0) return false;
        if (unitType == UNIT_PLANE) return teamId < teamPlaneResearched.size() && teamPlaneResearched[teamId] != 0;
        if (unitType == UNIT_ARTILLERY) return teamId < teamArtilleryResearched.size() && teamArtilleryResearched[teamId] != 0;
        if (unitType == UNIT_TANK) return teamId < teamTankResearched.size() && teamTankResearched[teamId] != 0;
        return true;
    }
    void setUnitResearched(int teamId, int unitType, bool val) {
        if (teamId <= 0) return;
        uint8_t v = val ? 1 : 0;
        if (unitType == UNIT_PLANE && teamId < teamPlaneResearched.size()) teamPlaneResearched[teamId] = v;
        else if (unitType == UNIT_ARTILLERY && teamId < teamArtilleryResearched.size()) teamArtilleryResearched[teamId] = v;
        else if (unitType == UNIT_TANK && teamId < teamTankResearched.size()) teamTankResearched[teamId] = v;
    }
    bool cmdResearchUnit(int teamId, int unitType) {
        if (teamId <= 0) return false;
        if (unitType != UNIT_PLANE && unitType != UNIT_ARTILLERY && unitType != UNIT_TANK) return false;
        if (isUnitResearched(teamId, unitType)) return false;
        if (gameMode != MODE_SANDBOX) {
            int xpReq = getUnitResearchXpReq(unitType);
            int cost = getUnitResearchCost(unitType);
            if (teamId >= teamExperienceFP.size() || teamExperienceFP[teamId] < (xpReq << FP_SHIFT)) return false;
            if (!spendTreasury(static_cast<uint16_t>(teamId), cost)) return false;
        }
        setUnitResearched(teamId, unitType, true);
        pushTeamCentroidEvent(static_cast<uint16_t>(teamId), 7);
        return true;
    }

    int getTankResearchCost() const { return getUnitResearchCost(UNIT_TANK); }
    int getTankResearchXpReq() const { return getUnitResearchXpReq(UNIT_TANK); }
    bool isTankResearched(int teamId) const { return isUnitResearched(teamId, UNIT_TANK); }
    int getTankCooldown(int teamId) const {
        return (teamId > 0 && teamId < teamTankCooldown.size()) ? teamTankCooldown[teamId] : 0;
    }
    bool cmdResearchTank(int teamId) { return cmdResearchUnit(teamId, UNIT_TANK); }

    int getMilitaryDrillsCost() const { return 220; }
    bool cmdMilitaryDrills(int teamId) {
        if (teamId <= 0 || teamId >= teamTreasuryFP.size()) return false;
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        if (gameMode != MODE_SANDBOX && !spendTreasury(uTeam, getMilitaryDrillsCost())) return false;
        addTeamExperience(uTeam, FP_ONE * 4);
        pushTeamCentroidEvent(uTeam, 7);
        return true;
    }

    int getFortifyLineCost(int x0, int y0, int x1, int y1, int teamId) const {
        if (!inBounds(x0, y0) || !inBounds(x1, y1)) return 0;
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        int cnt = 0;
        forEachLineCell(x0, y0, x1, y1, [&](int cx, int cy) {
            if (inBounds(cx, cy)) {
                int idx = index(cx, cy);
                if (hotTeam[idx] == uTeam && hotTerrain[idx] == TERRAIN_H && currentGrid[idx].col.disorgTimer == 0) ++cnt;
            }
            return cnt < 7;
        });
        return cnt * 25;
    }

    bool cmdBuildFortifyLine(int x0, int y0, int x1, int y1, int teamId) {
        if (!inBounds(x0, y0) || !inBounds(x1, y1)) return false;
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        if (!isActionReady(uTeam, 2)) return false;
        int cost = getFortifyLineCost(x0, y0, x1, y1, teamId);
        if (cost <= 0 || !spendTreasury(uTeam, cost)) return false;
        triggerActionCooldown(uTeam, 2);
        int placed = 0;
        forEachLineCell(x0, y0, x1, y1, [&](int cx, int cy) {
            if (inBounds(cx, cy)) {
                int idx = index(cx, cy);
                if (hotTeam[idx] == uTeam && hotTerrain[idx] == TERRAIN_H && currentGrid[idx].col.disorgTimer == 0) {
                    currentGrid[idx].terrain = TERRAIN_F;
                    currentGrid[idx].col.fortifyTimer = 120;
                    syncHotCell(idx);
                    wakeCellAndRadius2Current(idx);
                    updateCellVisual(idx);
                    ++placed;
                }
            }
            return placed < 7;
        });
        pushActionEvent(uTeam, 2, (x0 + x1) >> 1, (y0 + y1) >> 1);
        topologyDirty = true; computeTopologyAndTelemetry(false); rebuildActiveSet(); ++renderVersion;
        return placed > 0;
    }

    int getRescueOperationCost() const { return 380; }
    bool cmdRescueOperation(int teamId) {
        if (teamId <= 0 || teamId >= teamCohesionFP.size()) return false;
        if (teamRescueCooldown[teamId] > 0) return false;
        if (teamCollapseTicks[teamId] == 0 && teamCohesionFP[teamId] >= (FP_ONE * 50)) return false;
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        if (gameMode != MODE_SANDBOX && !spendTreasury(uTeam, getRescueOperationCost())) return false;
        teamCollapseTicks[teamId] = 0;
        teamCohesionFP[teamId] += (FP_ONE * 45);
        if (teamCohesionFP[teamId] > (FP_ONE * 100)) teamCohesionFP[teamId] = FP_ONE * 100;
        teamRescueCooldown[teamId] = 160;
        int ux = width >> 1, uy = height >> 1;
        for (int ci = 0; ci < cityIndices.size(); ++ci) {
            int cIdx = cityIndices[ci];
            if (hotTeam[cIdx] != uTeam) continue;
            ux = cIdx % width; uy = cIdx / width;
            for (int dy = -4; dy <= 4; ++dy) {
                for (int dx = -4; dx <= 4; ++dx) {
                    if (absInt(dx) + absInt(dy) > 4) continue;
                    int nx = ux + dx, ny = uy + dy;
                    if (inBounds(nx, ny)) {
                        int nIdx = index(nx, ny);
                        if (hotTeam[nIdx] == uTeam) {
                            currentGrid[nIdx].col.disorgTimer = 0;
                            wakeActiveCurrent(nIdx);
                            updateCellVisual(nIdx);
                        }
                    }
                }
            }
        }
        pushActionEvent(uTeam, 10, ux, uy);
        rebuildActiveSet(); ++renderVersion;
        return true;
    }

    int getHangarLevel() const { return playerHangarLevel; }
    int getHangarUpgradeCost() const {
        if (playerHangarLevel == 0) return 120;
        if (playerHangarLevel == 1) return 260;
        if (playerHangarLevel == 2) return 450;
        return 0;
    }
    bool cmdUpgradeHangar() {
        if (playerHangarLevel >= 3) return false;
        int cost = getHangarUpgradeCost();
        if (gameMode != MODE_SANDBOX && !spendTreasury(static_cast<uint16_t>(playerTeamId), cost)) return false;
        ++playerHangarLevel;
        pushTeamCentroidEvent(static_cast<uint16_t>(playerTeamId), 7);
        return true;
    }

    bool cmdQueueHangarProduction(int cx, int cy, int unitType) {
        return cmdQueueProduction(cx, cy, unitType, -1, -1);
    }

    bool cmdSetHangarTarget(int slotIdx, int tx, int ty) {
        if (slotIdx < 0 || slotIdx >= cityHangars.size() || !cityHangars[slotIdx].active || !inBounds(tx, ty)) return false;
        const HangarSlot& hs = cityHangars[slotIdx];
        bool isAir = (hs.unitType == UNIT_PLANE);
        if (isAir && (absInt(hs.originX - tx) + absInt(hs.originY - ty) > rules.planeMaxRange)) return false;
        cityHangars[slotIdx].targetX = tx;
        cityHangars[slotIdx].targetY = ty;
        return true;
    }

    bool cmdScrapHangarUnit(int slotIdx) {
        if (slotIdx < 0 || slotIdx >= cityHangars.size() || !cityHangars[slotIdx].active) return false;
        HangarSlot& hs = cityHangars[slotIdx];
        int refund = (hs.unitType == UNIT_TANK) ? 65 : (hs.unitType == UNIT_ARTILLERY ? 38 : (hs.unitType == UNIT_PLANE ? 28 : 25));
        if (hs.teamId > 0 && hs.teamId < teamTreasuryFP.size()) {
            teamTreasuryFP[hs.teamId] += (static_cast<int64_t>(refund) << FP_SHIFT);
        }
        hs = HangarSlot();
        updateEconomyRates(false);
        return true;
    }

    int launchHangarFiltered(int filterX, int filterY) {
        int launched = 0;
        for (int h = 0; h < cityHangars.size(); ++h) {
            HangarSlot& hs = cityHangars[h];
            if (!hs.active || hs.teamId != static_cast<uint16_t>(playerTeamId) || hs.targetX < 0 || hs.targetY < 0) continue;
            if (filterX >= 0 && (hs.originX != filterX || hs.originY != filterY)) continue;
            MobileUnit u;
            u.teamId = hs.teamId; u.type = hs.unitType; u.active = 1;
            u.troopsFP = hs.payloadTroopsFP;
            u.siegeAmmo = (hs.unitType == UNIT_ARTILLERY) ? 36 : 0;
            bool isAir = (hs.unitType == UNIT_PLANE);
            if (isAir) u.initAirPath(hs.originX, hs.originY, hs.targetX, hs.targetY);
            else computeGroundPath(hs.originX, hs.originY, hs.targetX, hs.targetY, u);
            spawnMobileUnit(u);
            pushActionEvent(u.teamId, 3, hs.originX, hs.originY);
            hs = HangarSlot();
            ++launched;
        }
        if (launched > 0) { updateEconomyRates(false); rebuildExportBuffers(); }
        return launched;
    }
    int cmdLaunchHangarAll() { return launchHangarFiltered(-1, -1); }
    int cmdLaunchCityHangar(int cx, int cy) { return launchHangarFiltered(cx, cy); }

    int getHangarCount() {
        hangarExportBuf.clear();
        int cnt = 0;
        for (int h = 0; h < cityHangars.size(); ++h) {
            const HangarSlot& hs = cityHangars[h];
            if (!hs.active || hs.teamId != static_cast<uint16_t>(playerTeamId)) continue;
            hangarExportBuf.pushBack(h);
            hangarExportBuf.pushBack(hs.unitType);
            hangarExportBuf.pushBack(hs.originX);
            hangarExportBuf.pushBack(hs.originY);
            hangarExportBuf.pushBack(hs.targetX);
            hangarExportBuf.pushBack(hs.targetY);
            hangarExportBuf.pushBack(hs.payloadTroopsFP >> FP_SHIFT);
            hangarExportBuf.pushBack(hs.cityIdx);
            ++cnt;
        }
        return cnt;
    }
    int32_t* getHangarPtr() { return hangarExportBuf.rawData(); }

    int getTeamDemobCooldown(int teamId) const {
        return (teamId > 0 && teamId < teamDemobCooldown.size()) ? teamDemobCooldown[teamId] : 0;
    }
    int getTeamReqCooldown(int teamId) const {
        return (teamId > 0 && teamId < teamReqCooldown.size()) ? teamReqCooldown[teamId] : 0;
    }
    bool cmdEmergencyDemobilize(int teamId) {
        if (teamId <= 0 || teamId >= teamTreasuryFP.size()) return false;
        if (teamId < teamDemobCooldown.size() && teamDemobCooldown[teamId] > 0) return false;
        if (topologyDirty || softTopologyDirty) computeTopologyAndTelemetry(false);
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        int total = width * height;
        int64_t totalCutFP = 0;
        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 0; i < total; ++i) {
                if (hotTeam[i] != uTeam) continue;
                if (pass == 0 && currentGrid[i].col.borderDist == 0) continue;
                int32_t floorTr = (hotTerrain[i] == TERRAIN_C || pass == 1) ? (FP_ONE * 2) : FP_ONE;
                int32_t cur = currentGrid[i].col.localTroopsFP;
                if (cur > floorTr) {
                    int32_t ratio = (pass == 0) ? 614 : 358;
                    int32_t cut = static_cast<int32_t>((static_cast<int64_t>(cur - floorTr) * ratio) >> FP_SHIFT);
                    if (cut > 0) {
                        currentGrid[i].col.localTroopsFP = cur - cut;
                        hotTroopsFP[i] = currentGrid[i].col.localTroopsFP;
                        totalCutFP += cut;
                        wakeActiveCurrent(i);
                        updateCellVisual(i);
                    }
                }
            }
            if (totalCutFP > 0) break;
        }
        if (totalCutFP <= 0) return false;
        int64_t gainFP = (totalCutFP * 3) >> 1;
        if (gainFP < (FP_ONE * 45)) gainFP = FP_ONE * 45;
        if (gainFP > (FP_ONE * 260)) gainFP = FP_ONE * 260;
        teamTreasuryFP[uTeam] += gainFP;
        if (teamId < teamDemobCooldown.size()) teamDemobCooldown[teamId] = 80;
        computeTopologyAndTelemetry(false);
        pushTeamCentroidEvent(uTeam, 11);
        rebuildActiveSet(); ++renderVersion;
        return true;
    }

    bool cmdNationalRequisition(int teamId) {
        if (teamId <= 0 || teamId >= teamCohesionFP.size()) return false;
        if (teamId < teamReqCooldown.size() && teamReqCooldown[teamId] > 0) return false;
        if (teamCollapseTicks[teamId] > 0 || teamCohesionFP[teamId] < (FP_ONE * 40)) return false;
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        damageTeamCohesion(uTeam, FP_ONE * 15, width >> 1, height >> 1);
        teamTreasuryFP[uTeam] += (FP_ONE * 160);
        if (teamId < teamReqCooldown.size()) teamReqCooldown[teamId] = 60;
        pushTeamCentroidEvent(uTeam, 12);
        return true;
    }

    void restoreSessionMeta(int modeCode, int campLv, uint32_t seedVal, int savedTick, float treasuryVal, int hangarLv, int postureVal, int autoCityVal) {
        gameMode = modeCode;
        campaignLevel = campLv;
        survivalSeed = seedVal == 0 ? 2026u : seedVal;
        campaignStatus = CAMP_PLAYING;
        currentTick = savedTick > 0 ? savedTick : 0;
        playerHangarLevel = hangarLv < 0 ? 0 : (hangarLv > 3 ? 3 : hangarLv);
        playerAutoCity = (autoCityVal != 0);
        if (playerTeamId > 0 && playerTeamId < teamTreasuryFP.size()) {
            teamTreasuryFP[playerTeamId] = static_cast<int64_t>(treasuryVal * static_cast<float>(FP_ONE));
        }
        if (playerTeamId > 0 && playerTeamId < teamPostures.size()) {
            teamPostures[playerTeamId] = (postureVal <= 0) ? 0 : 1;
        }
        if (playerTeamId > 0 && playerTeamId < teamConfigs.size()) {
            applyPlayerUpgradesToTeam(static_cast<uint16_t>(playerTeamId));
        }
        rebuildActiveSet();
        updateAllVisuals();
    }

    void setPlayerAutoCity(bool enabled) { playerAutoCity = enabled; }
    bool getPlayerAutoCity() const { return playerAutoCity; }

    int getTeamCohesion(int teamId) const {
        return (teamId > 0 && teamId < teamCohesionFP.size()) ? (teamCohesionFP[teamId] >> FP_SHIFT) : 100;
    }
    int getTeamCollapseTicks(int teamId) const {
        return (teamId > 0 && teamId < teamCollapseTicks.size()) ? teamCollapseTicks[teamId] : 0;
    }
    int getTeamRescueCooldown(int teamId) const {
        return (teamId > 0 && teamId < teamRescueCooldown.size()) ? teamRescueCooldown[teamId] : 0;
    }
    int getTeamSupplyCap(int teamId) const {
        return (teamId > 0 && teamId < teamSupplyCap.size()) ? teamSupplyCap[teamId] : 350;
    }

    int getReinforceBordersCost() const { return 260; }
    bool cmdReinforceBorders(int teamId) {
        if (teamId <= 0 || teamId >= teamTreasuryFP.size()) return false;
        if (topologyDirty || softTopologyDirty) computeTopologyAndTelemetry(false);
        uint16_t uTeam = static_cast<uint16_t>(teamId);
        if (gameMode != MODE_SANDBOX && !spendTreasury(uTeam, getReinforceBordersCost())) return false;
        const TeamConfig& cfg = getConfigSafe(uTeam);
        int total = width * height;
        for (int i = 0; i < total; ++i) {
            if (hotTeam[i] == uTeam && currentGrid[i].col.borderDist == 0) {
                int nId = hotNationId[i];
                int nSize = (nId > 0 && nId < nationSizes.size()) ? nationSizes[nId] : 1;
                int32_t maxCap = FP_ONE, effEq = FP_ONE;
                computeCellCapacityAndEquilibrium(currentGrid[i], cfg, nSize, i, maxCap, effEq);
                Cell& c = currentGrid[i];
                int32_t nextTr = c.col.localTroopsFP + (FP_ONE * 3);
                c.col.localTroopsFP = nextTr > maxCap ? maxCap : nextTr;
                c.col.entrenchTicks = static_cast<uint8_t>(rules.maxEntrenchTicks);
                c.col.disorgTimer = 0;
                c.col.stableTicks = 0;
                hotTroopsFP[i] = c.col.localTroopsFP;
                wakeActiveCurrent(i);
                updateCellVisual(i);
            }
        }
        computeTopologyAndTelemetry(false);
        pushTeamCentroidEvent(uTeam, 2);
        rebuildActiveSet(); ++renderVersion;
        return true;
    }

    void sandboxLoadCampaign(int level) {
        loadCampaignLevel(level);
        gameMode = MODE_SANDBOX;
        campaignStatus = CAMP_PLAYING;
        for (int t = 1; t < teamConfigs.size(); ++t) {
            teamConfigs[t].isAI = false;
            if (t < teamPostures.size()) teamPostures[t] = 1;
        }
        rebuildActiveSet();
        updateAllVisuals();
        ++renderVersion;
    }

    void sandboxLoadSurvivalCustom(uint32_t seed, int customW, int customH, int fociCount, float focusScale) {
        loadSurvivalIsland(seed, 1, false, customW, customH, fociCount, focusScale);
        gameMode = MODE_SANDBOX;
        campaignStatus = CAMP_PLAYING;
        for (int t = 1; t < teamConfigs.size(); ++t) {
            teamConfigs[t].isAI = false;
            if (t < teamPostures.size()) teamPostures[t] = 1;
        }
        rebuildActiveSet();
        updateAllVisuals();
        ++renderVersion;
    }

    void sandboxLoadSurvival(uint32_t seed) {
        sandboxLoadSurvivalCustom(seed, 64, 64, -1, 1.0f);
    }

    void switchCurrentToSandbox() {
        gameMode = MODE_SANDBOX;
        campaignStatus = CAMP_PLAYING;
        tutorialPhase = 0;
        tutorialPauseReq = 0;
        tacticalOrderQueue.clear();
        queuedOrdersExportBuf.clear();
        for (int t = 1; t < teamConfigs.size(); ++t) {
            teamConfigs[t].isAI = false;
            if (t < teamPostures.size()) teamPostures[t] = 1;
        }
        historyTree.reset(width * height, currentTick);
        chunksDirty = true;
        topologyDirty = true;
        computeTopologyAndTelemetry(false);
        rebuildActiveSet();
        rebuildExportBuffers();
        updateAllVisuals();
        ++renderVersion;
    }

    int getUpgradeCost(int statIdx) const {
        if (statIdx < 0 || statIdx >= 6) return 9999;
        int lvl = playerUpgrades[statIdx];
        if (lvl >= MAX_UPGRADE_LEVEL) return 0;
        return 160 + lvl * 220 + lvl * lvl * 50;
    }

    bool cmdBuyUpgrade(int statIdx) {
        if (statIdx < 0 || statIdx >= 6 || playerUpgrades[statIdx] >= MAX_UPGRADE_LEVEL) return false;
        int cost = getUpgradeCost(statIdx);
        if (!spendTreasury(static_cast<uint16_t>(playerTeamId), cost)) return false;
        playerUpgrades[statIdx] += 1;
        applyPlayerUpgradesToTeam(static_cast<uint16_t>(playerTeamId));
        pushTeamCentroidEvent(static_cast<uint16_t>(playerTeamId), 7);
        rebuildActiveSet();
        return true;
    }

    void resetPlayerUpgrades() {
        for (int i = 0; i < 6; ++i) playerUpgrades[i] = 0;
        playerHangarLevel = 0;
    }

    void applyCampaignUpgrade(int statIdx) {
        if (statIdx >= 0 && statIdx < 6 && playerUpgrades[statIdx] < MAX_UPGRADE_LEVEL) playerUpgrades[statIdx] += 1;
    }

    int getUpgradeLevel(int statIdx) const {
        return (statIdx >= 0 && statIdx < 6) ? playerUpgrades[statIdx] : 0;
    }

    void setWorldRule(int ruleId, int value) {
        switch (ruleId) {
            case 0: rules.cityMinNationArea = value < 10 ? 10 : value; break;
            case 1: rules.cityAdminRadius = value < 1 ? 1 : (value > 15 ? 15 : value); break;
            case 2: rules.cityWarBlockRadius = value < 1 ? 1 : (value > 15 ? 15 : value); break;
            case 3: rules.aaRadius = value < 1 ? 1 : (value > 15 ? 15 : value); break;
            case 4: rules.planeMaxRange = value < 5 ? 5 : (value > 120 ? 120 : value); break;
            case 5: rules.maxEntrenchTicks = value < 0 ? 0 : (value > 200 ? 200 : value); break;
            case 6: rules.terrain[TERRAIN_J].transitDelay = static_cast<uint8_t>(value < 0 ? 0 : (value > 3 ? 3 : value)); break;
            case 7: rules.terrain[TERRAIN_R].expandMultFP = static_cast<uint16_t>(value < 256 ? 256 : value); break;
            default: break;
        }
    }

    int getWorldRule(int ruleId) const {
        switch (ruleId) {
            case 0: return rules.cityMinNationArea;
            case 1: return rules.cityAdminRadius;
            case 2: return rules.cityWarBlockRadius;
            case 3: return rules.aaRadius;
            case 4: return rules.planeMaxRange;
            case 5: return rules.maxEntrenchTicks;
            case 6: return rules.terrain[TERRAIN_J].transitDelay;
            case 7: return rules.terrain[TERRAIN_R].expandMultFP;
            default: return 0;
        }
    }

    void stepBatch(int steps, bool recordUndo) {
        if (steps < 1) return;
        bool rec = recordUndo && (gameMode == MODE_SANDBOX);
        if (rec) historyTree.beginTransaction(1);
        for (int s = 0; s < steps; ++s) executeSingleTick(rec);
        if (rec) historyTree.commitTransaction(currentTick);
        rebuildExportBuffers();
        flushVisualDirty();
    }

    void beginEditTransaction() { historyTree.beginTransaction(2); }
    void commitEditTransaction() { historyTree.commitTransaction(currentTick); chunksDirty = true; topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); }
    bool undo() { if (!historyTree.undo(currentGrid, currentTick)) return false; chunksDirty = true; topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); return true; }
    bool redo() { if (!historyTree.redo(currentGrid, currentTick)) return false; chunksDirty = true; topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); return true; }
    bool jumpToHistoryNode(int nodeId) { if (!historyTree.jumpToNode(nodeId, currentGrid, currentTick)) return false; chunksDirty = true; topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); return true; }

    void paintCellRaw(int x, int y, int mode, int teamId, int auxParam) {
        if (!inBounds(x, y)) return;
        int idx = index(x, y); Cell before = currentGrid[idx]; Cell& c = currentGrid[idx];
        if (mode == 10) c.growthFactor = static_cast<uint8_t>(auxParam < 16 ? 16 : (auxParam > 255 ? 255 : auxParam));
        else if (mode == 11) { c.terrain = TERRAIN_C; c.clearColonizedData(); if (teamId > 0) { ensureTeamExists(static_cast<uint16_t>(teamId)); c.col.teamId = static_cast<uint16_t>(teamId); c.col.localTroopsFP = getConfigSafe(static_cast<uint16_t>(teamId)).targetEquilibriumFP; } }
        else if (mode == 12) { c.terrain = TERRAIN_J; c.clearTransitData(); }
        else if (mode == 13) { if (c.isColonizableTerrain(rules) && c.col.teamId > 0) c.col.structureType = STRUCT_AA; }
        else {
            if (mode == 0)      { c.terrain = TERRAIN_N; c.clearTransitData(); }
            else if (mode == 1) { c.terrain = TERRAIN_H; c.clearColonizedData(); }
            else if (mode == 2) { c.terrain = TERRAIN_T; c.clearTransitData(); }
            else if (mode == 3) { ensureTeamExists(static_cast<uint16_t>(teamId)); if (!c.isColonizableTerrain(rules)) c.terrain = TERRAIN_H; c.clearColonizedData(); c.col.teamId = static_cast<uint16_t>(teamId); c.col.localTroopsFP = FP_ONE; }
            else if (mode == 4) { c.terrain = TERRAIN_O; c.clearColonizedData(); }
            else if (mode == 5) { if (c.isColonizableTerrain(rules)) c.clearColonizedData(); else c.clearTransitData(); }
            else if (mode == 6) { c.terrain = TERRAIN_R; c.clearColonizedData(); }
            else if (mode == 7) { c.terrain = TERRAIN_F; c.clearColonizedData(); }
            else if (mode == 8) { c.terrain = TERRAIN_S; c.clearColonizedData(); }
            else if (mode == 9) { c.terrain = TERRAIN_W; c.clearTransitData(); c.setFlowDir(static_cast<uint8_t>(auxParam & 3)); }
        }
        syncHotCell(idx);
        chunksDirty = true;
        if (historyTree.isInTransaction()) historyTree.recordChange(idx, before, c);
        updateCellVisual(idx); ++renderVersion;
    }

    void setCellExact(int x, int y, int terrainCode, int teamId, int troopsFP, int growthFactor, int flowDir) {
        if (!inBounds(x, y)) return;
        int idx = index(x, y); Cell before = currentGrid[idx]; Cell& c = currentGrid[idx]; c = Cell();
        c.terrain = static_cast<uint8_t>(terrainCode <= 9 ? terrainCode : TERRAIN_H);
        c.growthFactor = static_cast<uint8_t>(growthFactor < 16 ? 16 : (growthFactor > 255 ? 255 : growthFactor));
        c.setFlowDir(static_cast<uint8_t>(flowDir & 3));
        if (!c.isColonizableTerrain(rules)) c.clearTransitData();
        else if (teamId > 0) { ensureTeamExists(static_cast<uint16_t>(teamId)); c.col.teamId = static_cast<uint16_t>(teamId); c.col.localTroopsFP = troopsFP > 0 ? troopsFP : FP_ONE; }
        syncHotCell(idx);
        chunksDirty = true;
        if (historyTree.isInTransaction()) historyTree.recordChange(idx, before, c);
        updateCellVisual(idx); ++renderVersion;
    }

    void eraseNationAt(int x, int y) {
        if (!inBounds(x, y)) return;
        int startIdx = index(x, y); uint16_t targetTeam = hotTeam[startIdx]; if (targetTeam == 0) return;
        reusableQueue.clear(); Cell before = currentGrid[startIdx]; currentGrid[startIdx].clearColonizedData(); syncHotCell(startIdx);
        if (historyTree.isInTransaction()) historyTree.recordChange(startIdx, before, currentGrid[startIdx]);
        reusableQueue.enqueue(startIdx);
        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue(); int cx = curr % width, cy = curr / width;
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d]; if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (hotTeam[nIdx] == targetTeam) {
                    Cell nbBefore = currentGrid[nIdx]; currentGrid[nIdx].clearColonizedData(); syncHotCell(nIdx);
                    if (historyTree.isInTransaction()) historyTree.recordChange(nIdx, nbBefore, currentGrid[nIdx]);
                    reusableQueue.enqueue(nIdx);
                }
            }
        }
        chunksDirty = true;
    }

    void floodFill(int startX, int startY, int mode, int teamId, int auxParam) {
        if (!inBounds(startX, startY)) return;
        int startIdx = index(startX, startY); uint8_t refTerrain = hotTerrain[startIdx]; uint16_t refTeam = hotTeam[startIdx];
        nextStamp16(auxStamp, curAuxStamp); uint16_t visMark = curAuxStamp;
        reusableQueue.clear(); auxStamp[startIdx] = visMark; reusableQueue.enqueue(startIdx);
        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue(); int cx = curr % width, cy = curr / width;
            paintCellRaw(cx, cy, mode, teamId, auxParam);
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d]; if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny); if (auxStamp[nIdx] == visMark) continue;
                if (hotTerrain[nIdx] == refTerrain && hotTeam[nIdx] == refTeam) { auxStamp[nIdx] = visMark; reusableQueue.enqueue(nIdx); }
            }
        }
    }

    void paintLine(int x0, int y0, int x1, int y1, int mode, int teamId, int auxParam) {
        forEachLineCell(x0, y0, x1, y1, [&](int cx, int cy) { paintCellRaw(cx, cy, mode, teamId, auxParam); return true; });
    }

    void paintRect(int x0, int y0, int x1, int y1, int mode, int teamId, int auxParam, bool filled) {
        int minX = x0 < x1 ? x0 : x1, maxX = x0 > x1 ? x0 : x1, minY = y0 < y1 ? y0 : y1, maxY = y0 > y1 ? y0 : y1;
        for (int y = minY; y <= maxY; ++y) for (int x = minX; x <= maxX; ++x) if (filled || x == minX || x == maxX || y == minY || y == maxY) paintCellRaw(x, y, mode, teamId, auxParam);
    }

    void paintCircle(int cx, int cy, int radius, int mode, int teamId, int auxParam, bool filled) {
        if (radius < 0) radius = 0; int r2 = radius * radius, ir2 = radius > 0 ? (radius - 1) * (radius - 1) : 0;
        for (int dy = -radius; dy <= radius; ++dy) for (int dx = -radius; dx <= radius; ++dx) { int d2 = dx * dx + dy * dy; if (d2 <= r2 && (filled || radius == 0 || d2 >= ir2)) paintCellRaw(cx + dx, cy + dy, mode, teamId, auxParam); }
    }

    void enqueueTroopDispatch(int x, int y, int dir, float fraction) {
        if (dir < 0 || dir > 3) return;
        int32_t fFP = static_cast<int32_t>(fraction * static_cast<float>(FP_ONE));
        if (fFP < 64) fFP = 64; if (fFP > FP_ONE) fFP = FP_ONE;
        playerOrderQueue.enqueue(PlayerOrder(x, y, dir, fFP));
    }

    int createTeam() { int id = teamConfigs.size(); ensureTeamExists(static_cast<uint16_t>(id)); return id; }

    void deleteTeam(int teamId) {
        if (teamId <= 0 || teamId >= teamConfigs.size()) return;
        historyTree.beginTransaction(2); teamConfigs[teamId].active = false;
        for (int i = 0; i < width * height; ++i) {
            Cell before = currentGrid[i]; bool changed = false;
            if (hotTeam[i] == static_cast<uint16_t>(teamId)) { currentGrid[i].clearColonizedData(); changed = true; }
            else if (rules.terrain[hotTerrain[i]].isColonizable == 0) { for (int d = 0; d < 4; ++d) if (currentGrid[i].tr.team[d] == static_cast<uint16_t>(teamId)) { currentGrid[i].tr.team[d] = 0; currentGrid[i].tr.strengthFP[d] = 0; changed = true; } }
            if (changed) historyTree.recordChange(i, before, currentGrid[i]);
        }
        commitEditTransaction();
    }

    void setTeamColor(int teamId, int r, int g, int b) {
        if (teamId <= 0) return; ensureTeamExists(static_cast<uint16_t>(teamId));
        teamConfigs[teamId].colorRGBA = packRGBA(static_cast<uint8_t>(r & 255), static_cast<uint8_t>(g & 255), static_cast<uint8_t>(b & 255));
        updateAllVisuals();
    }

    void setTeamConfig(int teamId, int d0, int d1, int d2, int d3, float tau, int emissionPeriod, int maxArea,
                       float friction, bool multiDir, float regenRate, float maxTroops, bool organic, bool autoCity,
                       float eqPop, float transitMaxW, int transitK, int supplyRad, float surgeThresh,
                       int battleDur, float battleLeth, float defMult) {
        if (teamId <= 0) return; ensureTeamExists(static_cast<uint16_t>(teamId));
        TeamConfig& cfg = teamConfigs[teamId]; cfg.active = true;
        cfg.priorityOrder[0] = d0 & 3; cfg.priorityOrder[1] = d1 & 3; cfg.priorityOrder[2] = d2 & 3; cfg.priorityOrder[3] = d3 & 3;
        cfg.conquestThresholdFP = tau < 0.0f ? 0 : static_cast<int32_t>(tau * FP_ONE + 0.5f);
        cfg.emissionPeriod = emissionPeriod; cfg.maxAreaLimit = maxArea < 0 ? 0 : maxArea;
        cfg.expansionFrictionFP = friction < 0.0f ? 0 : static_cast<int32_t>(friction * FP_ONE + 0.5f);
        cfg.multiDirTransit = multiDir; cfg.troopRegenFP = regenRate < 0.0f ? 0 : static_cast<int32_t>(regenRate * FP_ONE + 0.5f);
        cfg.maxCellTroopsFP = maxTroops < 1.0f ? FP_ONE : static_cast<int32_t>(maxTroops * FP_ONE + 0.5f);
        cfg.organicExpansion = organic; cfg.autoCityFounding = autoCity;
        int32_t eq = eqPop < 1.0f ? FP_ONE : static_cast<int32_t>(eqPop * FP_ONE + 0.5f);
        cfg.targetEquilibriumFP = eq > cfg.maxCellTroopsFP ? cfg.maxCellTroopsFP : eq;
        cfg.transitMaxForceFP = transitMaxW <= 0.0f ? 0 : static_cast<int32_t>(transitMaxW * FP_ONE + 0.5f);
        cfg.transitHalfSatK = transitK < 1 ? 1 : transitK;
        cfg.supplyRadius = supplyRad < 0 ? 0 : (supplyRad > 5 ? 5 : supplyRad);
        cfg.surgeThresholdFP = surgeThresh <= 0.0f ? 0 : static_cast<int32_t>(surgeThresh * FP_ONE + 0.5f);
        cfg.battleDuration = battleDur < 0 ? 0 : (battleDur > 30 ? 30 : battleDur);
        cfg.battleLethalityFP = battleLeth < 0.0f ? 0 : static_cast<int32_t>(battleLeth * FP_ONE + 0.5f);
        cfg.defenseMultFP = defMult < 0.25f ? 256 : static_cast<int32_t>(defMult * FP_ONE + 0.5f);
        topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals();
    }

    float getTeamConfigParam(int teamId, int paramIdx) const {
        if (teamId <= 0 || teamId >= teamConfigs.size()) return 0.0f;
        const TeamConfig& cfg = teamConfigs[teamId];
        switch (paramIdx) {
            case 0: return static_cast<float>(cfg.priorityOrder[0]);
            case 1: return static_cast<float>(cfg.priorityOrder[1]);
            case 2: return static_cast<float>(cfg.priorityOrder[2]);
            case 3: return static_cast<float>(cfg.priorityOrder[3]);
            case 4: return static_cast<float>(cfg.conquestThresholdFP) / FP_ONE;
            case 5: return static_cast<float>(cfg.emissionPeriod);
            case 6: return static_cast<float>(cfg.maxAreaLimit);
            case 7: return static_cast<float>(cfg.expansionFrictionFP) / FP_ONE;
            case 8: return cfg.multiDirTransit ? 1.0f : 0.0f;
            case 9: return static_cast<float>(cfg.troopRegenFP) / FP_ONE;
            case 10: return static_cast<float>(cfg.maxCellTroopsFP) / FP_ONE;
            case 11: return cfg.organicExpansion ? 1.0f : 0.0f;
            case 12: return cfg.autoCityFounding ? 1.0f : 0.0f;
            case 13: return static_cast<float>(cfg.targetEquilibriumFP) / FP_ONE;
            case 14: return static_cast<float>(cfg.transitMaxForceFP) / FP_ONE;
            case 15: return static_cast<float>(cfg.transitHalfSatK);
            case 16: return static_cast<float>(cfg.supplyRadius);
            case 17: return static_cast<float>(cfg.surgeThresholdFP) / FP_ONE;
            case 18: return static_cast<float>(cfg.battleDuration);
            case 19: return static_cast<float>(cfg.battleLethalityFP) / FP_ONE;
            case 20: return static_cast<float>(cfg.defenseMultFP) / FP_ONE;
            default: return 0.0f;
        }
    }

    uint32_t getTeamColorRGBA(int teamId) const { return (teamId > 0 && teamId < teamConfigs.size()) ? teamConfigs[teamId].colorRGBA : packRGBA(100, 116, 139); }

    int getWidth() const { return width; }
    int getHeight() const { return height; }
    int getTick() const { return currentTick; }
    int getNationCount() const { return totalNations; }
    int getCityCount() const { return totalCities; }
    int getActiveCellCount() const { return activeCellCount; }
    uint32_t getRenderVersion() const { return renderVersion; }
    int getTeamCount() const { return teamConfigs.size() - 1; }
    bool isTeamActive(int teamId) const { return teamId > 0 && teamId < teamConfigs.size() && teamConfigs[teamId].active; }
    void spawnTutorialEnemyUnit(uint8_t uType, int sx, int sy, int tx, int ty) {
        MobileUnit u;
        u.teamId = 2; u.type = uType; u.active = 1;
        u.troopsFP = (uType == UNIT_TANK) ? (FP_ONE * 14) : (FP_ONE * 6);
        u.siegeAmmo = (uType == UNIT_ARTILLERY) ? 36 : 0;
        computeGroundPath(sx, sy, tx, ty, u);
        spawnMobileUnit(u);
        pushActionEvent(2, 3, sx, sy);
    }

    void enterTutorialPhase(int nextPhase) {
        tutorialPhase = nextPhase;
        if (nextPhase == 3) {
            teamTreasuryFP[1] += (FP_ONE * 140);
            spawnTutorialEnemyUnit(UNIT_TANK, 44, 17, 15, 17);
            tutorialPauseReq = 3;
        } else if (nextPhase == 4) {
            setUnitResearched(1, UNIT_PLANE, true);
            teamTreasuryFP[1] += (FP_ONE * 120);
            spawnTutorialEnemyUnit(UNIT_ARTILLERY, 36, 17, 22, 17);
            tutorialPauseReq = 4;
        } else if (nextPhase == 5) {
            if (teamExperienceFP[1] < (FP_ONE * 12)) teamExperienceFP[1] = FP_ONE * 12;
            teamTreasuryFP[1] += (FP_ONE * 520);
            tutorialPauseReq = 5;
        }
    }

    void runTutorialScript() {
        if (tutorialPhase <= 0 || campaignStatus != CAMP_PLAYING) return;
        if (tutorialPhase == 1) {
            if (teamFertileCells[1] >= 1 && currentTick >= 8) {
                enterTutorialPhase(2);
            }
        } else if (tutorialPhase == 2) {
            bool bridgeBuilt = false;
            for (int y = 0; y < height && !bridgeBuilt; ++y) {
                if (hotTerrain[index(24, y)] == TERRAIN_T || hotTerrain[index(25, y)] == TERRAIN_T) bridgeBuilt = true;
            }
            bool crossed = false;
            for (int i = 0; i < mobileUnits.size(); ++i) {
                if (mobileUnits[i].active && mobileUnits[i].teamId == 1 && mobileUnits[i].x >= 24) { crossed = true; break; }
            }
            if (bridgeBuilt || crossed) {
                enterTutorialPhase(3);
            }
        } else if (tutorialPhase == 3) {
            bool tankAlive = false;
            for (int i = 0; i < mobileUnits.size(); ++i) {
                if (mobileUnits[i].active && mobileUnits[i].teamId == 2 && mobileUnits[i].type == UNIT_TANK) { tankAlive = true; break; }
            }
            if (!tankAlive) {
                enterTutorialPhase(4);
            }
        } else if (tutorialPhase == 4) {
            bool artAlive = false;
            for (int i = 0; i < mobileUnits.size(); ++i) {
                if (mobileUnits[i].active && mobileUnits[i].teamId == 2 && mobileUnits[i].type == UNIT_ARTILLERY) { artAlive = true; break; }
            }
            if (!artAlive) {
                enterTutorialPhase(5);
            }
        }
    }

    void loadMenuDemo4Bots(uint32_t seed) {
        gameMode = MODE_CAMPAIGN;
        campaignLevel = 0;
        campaignStatus = CAMP_PLAYING;
        tutorialPhase = 0;
        tutorialPauseReq = 0;
        playerTeamId = 0;
        playerAutoCity = false;
        rules.cityMinNationArea = 18;
        rules.cityMinGroupCells = 3;

        int w = 72, h = 44;
        initGrid(w, h, false);
        resetPlayerUpgrades();

        ensureTeamExists(static_cast<uint16_t>(4));

        uint32_t rng = seed ? seed : 2463534242u;
        auto nextRand = [&]() -> uint32_t {
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            return rng;
        };

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                Cell& c = currentGrid[index(x, y)];
                c = Cell();
                c.growthFactor = 68;
            }
        }

        // Barreras naturales aleatorias (TERRAIN_N)
        int numBarriers = 8 + static_cast<int>(nextRand() % 7);
        for (int b = 0; b < numBarriers; ++b) {
            int bx = 6 + static_cast<int>(nextRand() % (w - 12));
            int by = 5 + static_cast<int>(nextRand() % (h - 10));
            int rx = 2 + static_cast<int>(nextRand() % 4);
            int ry = 2 + static_cast<int>(nextRand() % 4);
            for (int dy = -ry; dy <= ry; ++dy) {
                for (int dx = -rx; dx <= rx; ++dx) {
                    if (dx * dx * ry * ry + dy * dy * rx * rx <= rx * rx * ry * ry) {
                        int nx = bx + dx, ny = by + dy;
                        if (inBounds(nx, ny)) {
                            Cell& c = currentGrid[index(nx, ny)];
                            c.terrain = TERRAIN_N;
                            c.clearTransitData();
                        }
                    }
                }
            }
        }

        // Zonas fertiles aleatorias (TERRAIN_R)
        int numFertile = 10 + static_cast<int>(nextRand() % 7);
        for (int f = 0; f < numFertile; ++f) {
            int fx = 5 + static_cast<int>(nextRand() % (w - 10));
            int fy = 4 + static_cast<int>(nextRand() % (h - 8));
            int rad = 2 + static_cast<int>(nextRand() % 3);
            for (int dy = -rad; dy <= rad; ++dy) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    if (dx * dx + dy * dy <= rad * rad) {
                        int nx = fx + dx, ny = fy + dy;
                        if (inBounds(nx, ny) && currentGrid[index(nx, ny)].terrain == TERRAIN_H) {
                            currentGrid[index(nx, ny)].terrain = TERRAIN_R;
                            currentGrid[index(nx, ny)].growthFactor = 112;
                        }
                    }
                }
            }
        }

        // Barajar cuadrantes para los 4 bots
        int qx[4] = { 14, w - 15, 14, w - 15 };
        int qy[4] = { 11, 11, h - 12, h - 12 };
        int order[4] = { 0, 1, 2, 3 };
        for (int i = 3; i > 0; --i) {
            int j = static_cast<int>(nextRand() % static_cast<uint32_t>(i + 1));
            int tmp = order[i]; order[i] = order[j]; order[j] = tmp;
        }

        // 4 perfiles diferenciados de bot: Expansivo, Defensivo, Industrial Blindado, Oportunista
        const int frictions[4] = { 85, 135, 115, 95 };
        const int regens[4]    = { 440, 390, 410, 460 };
        const int defenses[4]  = { 950, 1280, 1050, 1020 };
        const int treas[4]     = { 160, 180, 260, 200 };

        for (int k = 0; k < 4; ++k) {
            uint16_t t = static_cast<uint16_t>(k + 1);
            teamConfigs[t].active = true;
            teamConfigs[t].isAI = true;
            teamConfigs[t].autoCityFounding = true;
            teamConfigs[t].organicExpansion = true;
            teamConfigs[t].maxAreaLimit = 0;
            teamConfigs[t].expansionFrictionFP = frictions[k];
            teamConfigs[t].troopRegenFP = regens[k];
            teamConfigs[t].defenseMultFP = defenses[k];
            if (t < teamTreasuryFP.size()) teamTreasuryFP[t] = FP_ONE * treas[k];
            if (t < teamPostures.size()) teamPostures[t] = 1;
            if (t < teamPlaneResearched.size()) teamPlaneResearched[t] = 1;
            if (t < teamArtilleryResearched.size()) teamArtilleryResearched[t] = 1;
            if (t < teamTankResearched.size()) teamTankResearched[t] = (k == 2) ? 1 : 0;

            int q = order[k];
            int cx = qx[q] + static_cast<int>(nextRand() % 7) - 3;
            int cy = qy[q] + static_cast<int>(nextRand() % 5) - 2;
            if (cx < 6) cx = 6; if (cx > w - 7) cx = w - 7;
            if (cy < 6) cy = 6; if (cy > h - 7) cy = h - 7;

            // Despejar zona habitable alrededor de la capital
            for (int dy = -5; dy <= 5; ++dy) {
                for (int dx = -5; dx <= 5; ++dx) {
                    if (dx * dx + dy * dy <= 28 && inBounds(cx + dx, cy + dy)) {
                        int idx = index(cx + dx, cy + dy);
                        if (currentGrid[idx].terrain == TERRAIN_N) {
                            currentGrid[idx].terrain = TERRAIN_H;
                            currentGrid[idx].growthFactor = 72;
                        }
                    }
                }
            }

            // Sembrar territorio inicial 5x5 con capital central
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    int idx = index(cx + dx, cy + dy);
                    Cell& c = currentGrid[idx];
                    bool isCorner = (absInt(dx) == 2 && absInt(dy) == 2);
                    if (dx == 0 && dy == 0) {
                        c.terrain = TERRAIN_C;
                    } else if (k == 1 && isCorner) {
                        c.terrain = TERRAIN_F;
                        c.col.fortifyTimer = 180;
                    } else {
                        c.terrain = TERRAIN_H;
                    }
                    c.col.teamId = t;
                    c.col.localTroopsFP = (dx == 0 && dy == 0) ? (FP_ONE * 7) : (FP_ONE * 4);
                }
            }
        }

        assignNonHabitableRelief(seed ? seed : 2463534242u);
        chunksDirty = true;
        computeTopologyAndTelemetry(false);
        rebuildActiveSet();
        rebuildExportBuffers();
        updateAllVisuals();
    }

    void loadTutorialLevel() {
        gameMode = MODE_CAMPAIGN;
        campaignLevel = 0;
        campaignStatus = CAMP_PLAYING;
        tutorialPhase = 1;
        tutorialPauseReq = 0;
        playerTeamId = 1;
        rules.cityMinNationArea = 16;
        rules.cityMinGroupCells = 3;

        int w = 56, h = 34;
        initGrid(w, h, false);
        resetPlayerUpgrades();

        for (uint16_t t = 1; t <= 2; ++t) {
            teamConfigs[t].maxAreaLimit = 0;
            teamConfigs[t].expansionFrictionFP = 120;
            teamConfigs[t].troopRegenFP = 384;
        }
        teamTreasuryFP[1] = FP_ONE * 160;
        teamTreasuryFP[2] = FP_ONE * 80;
        teamConfigs[1].isAI = false; teamConfigs[1].autoCityFounding = false;
        applyPlayerUpgradesToTeam(1);
        teamPostures[1] = 0;
        teamConfigs[2].isAI = false; teamConfigs[2].autoCityFounding = false;
        teamPostures[2] = 0;
        teamConfigs[3].active = false;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                Cell& c = currentGrid[index(x, y)];
                c = Cell();
                c.growthFactor = 64;
                if (x == 24 || x == 25) {
                    c.terrain = TERRAIN_N; c.clearTransitData();
                } else if ((x - 15) * (x - 15) + (y - 17) * (y - 17) <= 6) {
                    c.terrain = TERRAIN_R; c.growthFactor = 112;
                }
            }
        }

        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int idx = index(9 + dx, 17 + dy);
                currentGrid[idx].terrain = (dx == 0 && dy == 0) ? TERRAIN_C : TERRAIN_H;
                currentGrid[idx].col.teamId = 1;
                currentGrid[idx].col.localTroopsFP = (dx == 0 && dy == 0) ? FP_ONE * 6 : FP_ONE * 4;
            }
        }
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int idx = index(29 + dx, 17 + dy);
                currentGrid[idx].terrain = TERRAIN_H;
                currentGrid[idx].col.teamId = 2;
                currentGrid[idx].col.localTroopsFP = FP_ONE * 2;
            }
        }
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int idx = index(46 + dx, 17 + dy);
                currentGrid[idx].terrain = (dx == 0 && dy == 0) ? TERRAIN_C : (dx == -2 ? TERRAIN_F : TERRAIN_H);
                currentGrid[idx].col.teamId = 2;
                currentGrid[idx].col.localTroopsFP = (dx == 0 && dy == 0) ? FP_ONE * 6 : FP_ONE * 3;
            }
        }

        assignNonHabitableRelief(5555u);
        chunksDirty = true;
        computeTopologyAndTelemetry(false); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    int getTutorialPhase() const { return tutorialPhase; }
    void setTutorialPhase(int p) {
        if (p >= 1 && p <= 5) enterTutorialPhase(p);
    }
    int pollTutorialPause() {
        int r = tutorialPauseReq;
        tutorialPauseReq = 0;
        return r;
    }

    int getCampaignLevel() const { return campaignLevel; }
    int getCampaignStatus() const { return campaignStatus; }
    int getPlayerTeamId() const { return playerTeamId; }
    int getTeamArea(int teamId) const { return (teamId > 0 && teamId < teamAreas.size()) ? teamAreas[teamId] : 0; }
    float getTeamTroops(int teamId) const { return (teamId > 0 && teamId < teamTroopsFP.size()) ? static_cast<float>(teamTroopsFP[teamId]) / FP_ONE : 0.0f; }
    int getTeamNationCount(int teamId) const { return (teamId > 0 && teamId < teamNationCounts.size()) ? teamNationCounts[teamId] : 0; }
    int getTeamCityCount(int teamId) const { return (teamId > 0 && teamId < teamCityCounts.size()) ? teamCityCounts[teamId] : 0; }
    int getTeamProductiveCities(int teamId) const { return (teamId > 0 && teamId < teamProductiveCities.size()) ? teamProductiveCities[teamId] : 0; }
    float getTeamTreasury(int teamId) const { return (teamId > 0 && teamId < teamTreasuryFP.size()) ? static_cast<float>(teamTreasuryFP[teamId]) / FP_ONE : 0.0f; }
    float getTeamIncome(int teamId) const { return (teamId > 0 && teamId < teamIncomeFP.size()) ? static_cast<float>(teamIncomeFP[teamId]) / FP_ONE : 0.0f; }

    uint32_t* getPixelBufferPtr() { return pixelBuffer.rawData(); }
    uint16_t* getMetaBufferPtr() { return metaBuffer.rawData(); }
    float* getGraphNodesPtr() { return graphNodesBuf.rawData(); }
    int getGraphNodeCount() const { return graphNodesBuf.size() / 5; }
    float* getGraphEdgesPtr() { return graphEdgesBuf.rawData(); }
    int getGraphEdgeCount() const { return graphEdgesBuf.size() / 4; }
    int32_t* getHistoryTreePtr() { return historyTree.getExportBufferPtr(); }
    int getHistoryNodeCount() const { return historyTree.getNodeCount(); }
    int32_t* getUnitsPtr() { return unitsExportBuf.rawData(); }
    int getUnitCount() const { return unitsExportBuf.size() / 7; }
    int32_t* getProdPtr() { return prodExportBuf.rawData(); }
    int getProdCount() const { return prodExportBuf.size() / 7; }
    int32_t* getCityCandidatesPtr() { return cityCandBuf.rawData(); }
    int getCityCandidateCount() const { return cityCandBuf.size() / 2; }

    int getCellNationSize(int x, int y) const { if (!inBounds(x, y)) return 0; int nId = hotNationId[index(x, y)]; return (nId > 0 && nId < nationSizes.size()) ? nationSizes[nId] : 0; }
    int getCellNationId(int x, int y) const { return inBounds(x, y) ? hotNationId[index(x, y)] : 0; }
    int getCellTroopsFP(int x, int y) const { return inBounds(x, y) ? hotTroopsFP[index(x, y)] : 0; }
    int getCellTerrain(int x, int y) const { return inBounds(x, y) ? hotTerrain[index(x, y)] : 0; }
    int getCellTeam(int x, int y) const { return inBounds(x, y) ? static_cast<int>(hotTeam[index(x, y)]) : 0; }
    int getCellGrowthFactor(int x, int y) const { return inBounds(x, y) ? currentGrid[index(x, y)].growthFactor : GROWTH_BASE; }
    int getCellFlowDir(int x, int y) const { return inBounds(x, y) ? currentGrid[index(x, y)].getFlowDir() : 0; }
    int getCellCityDist(int x, int y) const { if (!inBounds(x, y)) return CITY_DISCONNECTED; int idx = index(x, y); return rules.terrain[hotTerrain[idx]].isColonizable != 0 ? currentGrid[idx].col.cityDist : CITY_DISCONNECTED; }
    int getCellEntrench(int x, int y) const { if (!inBounds(x, y)) return 0; int idx = index(x, y); return rules.terrain[hotTerrain[idx]].isColonizable != 0 ? currentGrid[idx].col.entrenchTicks : 0; }
    int getCellStructure(int x, int y) const { if (!inBounds(x, y)) return 0; int idx = index(x, y); return rules.terrain[hotTerrain[idx]].isColonizable != 0 ? currentGrid[idx].col.structureType : 0; }
    int getCellElevation(int x, int y) const { return inBounds(x, y) ? static_cast<int>(currentGrid[index(x, y)].col.elevation) : 0; }
    void setCellElevation(int x, int y, int el) {
        if (!inBounds(x, y)) return;
        int idx = index(x, y);
        currentGrid[idx].col.elevation = static_cast<uint8_t>(el < 0 ? 0 : (el > 255 ? 255 : el));
        updateCellVisual(idx);
        ++renderVersion;
    }
};

} // namespace Engine

#endif // SIMULATION_ENGINE_HPP
