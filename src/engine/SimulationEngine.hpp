/*
 * Archivo: src/engine/SimulationEngine.hpp
 * Proposito: Motor determinista completo (Sandbox + Campana) en punto fijo entero.
 *            Integra sistema economico (celdas, tierras fertiles y ciudades productivas),
 *            mejora de estadisticas en tiempo real, pathfinding BFS seguro para unidades
 *            terrestres, naciones compactas de crecimiento lento en Campana y Cell de 32 bytes.
 */

#ifndef SIMULATION_ENGINE_HPP
#define SIMULATION_ENGINE_HPP

#include "../core/LinearADTs.hpp"
#include "../core/HistoryTree.hpp"
#include <cstdint>

namespace Engine {

static constexpr int32_t FP_SHIFT = 10;
static constexpr int32_t FP_ONE = 1 << FP_SHIFT;
static constexpr int32_t GROWTH_SHIFT = 6;
static constexpr int32_t GROWTH_BASE = 1 << GROWTH_SHIFT;
static constexpr uint8_t CITY_DISCONNECTED = 255;

// Costos economicos en suministros (escala entera)
static constexpr int COST_DISPATCH_LOW  = 5;
static constexpr int COST_DISPATCH_MED  = 12;
static constexpr int COST_DISPATCH_HIGH = 25;
static constexpr int COST_BUILD_ROAD    = 15;
static constexpr int COST_FORTIFY       = 30;
static constexpr int COST_BUILD_AA      = 45;
static constexpr int COST_FOUND_CITY    = 60;
static constexpr int COST_SCORCH        = 10;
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
    UNIT_BOMB      = 3,
    UNIT_BOMB_PLUS = 4,
    UNIT_ARTILLERY = 5,
    UNIT_ENGINEER  = 6
};

enum GameMode : int {
    MODE_SANDBOX  = 0,
    MODE_CAMPAIGN = 1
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
          morphInterval(2), aaRadius(5), aaCooldown(12), planeMaxRange(30),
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
            uint8_t pad[6];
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
        for (int i = 0; i < 6; ++i) col.pad[i] = 0;
    }

    inline void clearTransitData() {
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
                   col.structureCooldown == o.col.structureCooldown;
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
    int currentTick;
    int totalNations;
    int totalCities;
    uint32_t renderVersion;
    bool topologyDirty;

    WorldRules rules;
    int gameMode;
    int campaignLevel;
    int campaignStatus;
    int playerTeamId;
    int playerUpgrades[6];

    Core::DynamicArray<Cell> currentGrid;
    Core::DynamicArray<Cell> nextGrid;
    Core::DynamicArray<CellIntentBuffer> intentGrid;

    Core::DynamicArray<MobileUnit> mobileUnits;
    Core::DynamicArray<CityProductionSlot> cityProductions;
    Core::DynamicArray<int32_t> unitsExportBuf;
    Core::DynamicArray<int32_t> prodExportBuf;
    Core::DynamicArray<int32_t> cityCandBuf;

    Core::DynamicArray<int32_t> netFlowFP;
    Core::DynamicArray<int> flowTouched;
    Core::DynamicArray<uint32_t> flowStamp;
    uint32_t curFlowStamp;

    Core::DynamicArray<int32_t> reservedTroopsFP;
    Core::DynamicArray<uint32_t> reserveStamp;
    uint32_t curReserveStamp;

    Core::CircularQueue<int> reusableQueue;
    Core::CircularQueue<int> subBfsQueue;
    Core::DynamicArray<int> bfsParent;
    Core::DynamicArray<int> bfsRevPath;
    Core::DynamicArray<int> nationCellMembers;
    Core::DynamicArray<int> cityIndices;
    Core::DynamicArray<int> aaIndices;
    Core::DynamicArray<NeighborList> reusableAdj;
    Core::DynamicArray<uint32_t> auxStamp;
    uint32_t curAuxStamp;

    Core::DynamicArray<int> activeCells;
    Core::DynamicArray<int> nextActiveCells;
    Core::DynamicArray<uint32_t> activeStamp;
    uint32_t curActiveStamp;

    Core::DynamicArray<int> dirtyIndices;
    Core::DynamicArray<uint32_t> dirtyStamp;
    uint32_t curDirtyStamp;

    Core::DynamicArray<int> touchedIntents;
    Core::DynamicArray<uint32_t> intentStamp;
    uint32_t curIntentStamp;

    Core::DynamicArray<int> nationSizes;
    Core::DynamicArray<int64_t> nationTroopsFP;
    Core::DynamicArray<int32_t> nationEmitForceFP;
    Core::DynamicArray<uint16_t> nationTeams;
    Core::DynamicArray<uint8_t> nationHasCity;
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

    Core::DynamicArray<uint32_t> pixelBuffer;
    Core::DynamicArray<uint16_t> metaBuffer;
    Core::DynamicArray<float> graphNodesBuf;
    Core::DynamicArray<float> graphEdgesBuf;

    Core::HistoryTree<Cell> historyTree;
    Core::CircularQueue<PlayerOrder> playerOrderQueue;

    inline int index(int x, int y) const { return y * width + x; }
    inline bool inBounds(int x, int y) const { return x >= 0 && x < width && y >= 0 && y < height; }
    inline const TeamConfig& getConfigSafe(uint16_t teamId) const {
        return (teamId < teamConfigs.size()) ? teamConfigs[teamId] : teamConfigs[0];
    }

    inline void markActiveNext(int idx) {
        if (activeStamp[idx] != curActiveStamp) {
            activeStamp[idx] = curActiveStamp;
            nextActiveCells.pushBack(idx);
        }
    }

    inline void markCellAndNeighborsActive(int idx) {
        markActiveNext(idx);
        int cx = idx % width, cy = idx / width;
        for (int d = 0; d < 4; ++d) {
            int nx = cx + DX[d], ny = cy + DY[d];
            if (inBounds(nx, ny)) markActiveNext(index(nx, ny));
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
        if (intentStamp[nIdx] != curIntentStamp) {
            intentStamp[nIdx] = curIntentStamp;
            intentGrid[nIdx].count = 0;
            touchedIntents.pushBack(nIdx);
        }
        CellIntentBuffer& buf = intentGrid[nIdx];
        if (buf.count < 16) buf.list[buf.count++] = imp;
    }

    void spawnMobileUnit(const MobileUnit& u) {
        for (int i = 0; i < mobileUnits.size(); ++i) {
            if (!mobileUnits[i].active) {
                mobileUnits[i] = u;
                return;
            }
        }
        mobileUnits.pushBack(u);
    }

    bool spendTreasury(uint16_t team, int costUnits) {
        if (gameMode != MODE_CAMPAIGN) return true;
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
            for (int x = minX; x <= maxX; ++x) {
                if (dy + absInt(x - cx) > radius) continue;
                uint16_t t = currentGrid[index(x, y)].getColonizedTeam(rules);
                if (t != 0 && t != myTeam) return true;
            }
        }
        return false;
    }

    /**
     * Calcula la ruta mas corta determinista por BFS evitando celdas no habitables (TERRAIN_N).
     * Si el destino es inalcanzable, traza la ruta hasta la celda transitable mas cercana al objetivo.
     */
    bool computeGroundPath(int sx, int sy, int tx, int ty, MobileUnit& u) {
        u.x = sx; u.y = sy; u.targetX = tx; u.targetY = ty;
        u.pathLen = 0; u.pathPos = 0;
        if (!inBounds(sx, sy) || !inBounds(tx, ty)) return false;

        int sIdx = index(sx, sy);
        int tIdx = index(tx, ty);
        if (sIdx == tIdx) return false;

        ++curAuxStamp;
        uint32_t vis = curAuxStamp;
        reusableQueue.clear();
        auxStamp[sIdx] = vis;
        bfsParent[sIdx] = -1;
        reusableQueue.enqueue(sIdx);

        int bestIdx = sIdx;
        int bestDist = absInt(sx - tx) + absInt(sy - ty);
        bool reached = false;

        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue();
            if (curr == tIdx) {
                bestIdx = tIdx;
                reached = true;
                break;
            }
            int cx = curr % width, cy = curr / width;
            int dToTarget = absInt(cx - tx) + absInt(cy - ty);
            if (dToTarget < bestDist) {
                bestDist = dToTarget;
                bestIdx = curr;
            }

            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (auxStamp[nIdx] == vis) continue;
                if (!currentGrid[nIdx].isHabitableTerrain(rules)) continue;
                auxStamp[nIdx] = vis;
                bfsParent[nIdx] = curr;
                reusableQueue.enqueue(nIdx);
            }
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
        for (int i = 0; i < copyCount; ++i) {
            u.pathCells[i] = bfsRevPath[totalSteps - 1 - i];
        }
        u.pathLen = copyCount;
        u.pathPos = 0;
        if (!reached && copyCount > 0) {
            int finalIdx = u.pathCells[copyCount - 1];
            u.targetX = finalIdx % width;
            u.targetY = finalIdx / width;
        }
        return copyCount > 0;
    }

    // Desembarco seguro: deposita las tropas en la celda actual o en la celda colonizable mas cercana
    void safeDisembarkGroundUnit(MobileUnit& u, int prevX, int prevY) {
        int32_t effStrength = u.troopsFP;
        if (u.type == UNIT_TANK && inBounds(prevX, prevY) && currentGrid[index(prevX, prevY)].terrain != TERRAIN_J) {
            effStrength = (FP_ONE * 6) + ((u.troopsFP * 5) >> 1);
        }

        int curIdx = index(u.x, u.y);
        if (currentGrid[curIdx].isColonizableTerrain(rules)) {
            addIntent(u.x, u.y, Impulse(u.teamId, effStrength, DIR_UP, 1, u.troopsFP));
            u.active = 0;
            return;
        }

        // Si esta sobre un camino T/J, busca una celda colonizable adyacente (radio 2)
        for (int k = 0; k < 12; ++k) {
            int nx = u.x + DX2[k], ny = u.y + DY2[k];
            if (inBounds(nx, ny) && currentGrid[index(nx, ny)].isColonizableTerrain(rules)) {
                addIntent(nx, ny, Impulse(u.teamId, effStrength, DIR_UP, 1, u.troopsFP));
                u.active = 0;
                return;
            }
        }
        // Si esta en medio de un puente largo, devuelve el saldo a la ciudad/celda del equipo o permanece en transito
        if (currentGrid[curIdx].isHabitableTerrain(rules)) {
            Cell& dCell = ensureDirty(curIdx);
            dCell.tr.team[DIR_RIGHT] = u.teamId;
            dCell.tr.strengthFP[DIR_RIGHT] += u.troopsFP;
            markActiveNext(curIdx);
        }
        u.active = 0;
    }

    // Recalcula ingresos por tick (celdas estandar + fertiles + ciudades productivas) en O(|ciudades| + |equipos|)
    void updateEconomyRates(bool addToTreasury) {
        int tCount = teamConfigs.size();
        for (int t = 1; t < tCount; ++t) {
            teamProductiveCities[t] = 0;
        }

        for (int ci = 0; ci < cityIndices.size(); ++ci) {
            int cIdx = cityIndices[ci];
            const Cell& c = currentGrid[cIdx];
            if (c.terrain != TERRAIN_C || c.col.teamId == 0) continue;
            uint16_t team = c.col.teamId;
            const TeamConfig& cfg = getConfigSafe(team);
            int32_t maxCap = static_cast<int32_t>((static_cast<int64_t>(cfg.maxCellTroopsFP) * rules.terrain[TERRAIN_C].capMultFP) >> FP_SHIFT);
            int cx = cIdx % width, cy = cIdx / width;

            bool healthy = (c.col.localTroopsFP >= (maxCap >> 3));
            bool safe = !hasEnemyWithinRadius(cx, cy, team, rules.cityWarBlockRadius);
            if (healthy && safe) {
                teamProductiveCities[team] += 1;
            }
        }

        for (int t = 1; t < tCount; ++t) {
            if (!teamConfigs[t].active) {
                teamIncomeFP[t] = 0;
                continue;
            }
            int fertile = teamFertileCells[t];
            int stdCells = teamAreas[t] - fertile - teamCityCounts[t];
            if (stdCells < 0) stdCells = 0;

            // 0.05/celda normal (51 FP), 0.25/celda fertil (256 FP), 1.50/ciudad productiva (1536 FP)
            int32_t inc = stdCells * 51 + fertile * 256 + teamProductiveCities[t] * 1536;
            teamIncomeFP[t] = inc;
            if (addToTreasury) {
                teamTreasuryFP[t] += inc;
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
            for (int x = minX; x <= maxX; ++x) {
                if (dy + absInt(x - cx) > radius) continue;
                int idx = index(x, y);
                const Cell& nb = currentGrid[idx];
                if (nb.isColonizableTerrain(rules) && nb.col.teamId == team) {
                    int32_t avail = nb.col.localTroopsFP - FP_ONE - (immediate ? 0 : getReserved(idx));
                    if (avail > 0) totalAvail += avail;
                }
            }
        }

        if (totalAvail < (FP_ONE >> 1)) return 0;

        int32_t remaining = (requestedFP < totalAvail) ? requestedFP : static_cast<int32_t>(totalAvail);
        int32_t collected = 0;

        for (int y = minY; y <= maxY && remaining > 0; ++y) {
            int dy = absInt(y - cy);
            for (int x = minX; x <= maxX && remaining > 0; ++x) {
                if (dy + absInt(x - cx) > radius) continue;
                int idx = index(x, y);
                Cell& nb = currentGrid[idx];
                if (nb.isColonizableTerrain(rules) && nb.col.teamId == team) {
                    int32_t avail = nb.col.localTroopsFP - FP_ONE - (immediate ? 0 : getReserved(idx));
                    if (avail > 0) {
                        int32_t take = avail < remaining ? avail : remaining;
                        if (immediate) {
                            nb.col.localTroopsFP -= take;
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
        if (c.col.cityDist <= rules.cityAdminRadius) eq64 += FP_ONE;
        if (c.terrain == TERRAIN_C) {
            eq64 = (static_cast<int64_t>(maxCap) * 3) >> 2;
            if (isCityInProduction(cellIdx)) {
                eq64 = (eq64 * 768) >> FP_SHIFT;
            }
        }
        int32_t eqFP = static_cast<int32_t>(eq64);
        if (eqFP < FP_ONE) eqFP = FP_ONE;
        if (eqFP > maxCap) eqFP = maxCap;

        outMaxCap = maxCap;
        outEqFP = eqFP;
    }

    void assignDefaultTeamColor(uint16_t teamId) {
        static const uint32_t PALETTE[6] = {
            packRGBA(37, 99, 235),
            packRGBA(220, 38, 38),
            packRGBA(5, 150, 105),
            packRGBA(124, 58, 237),
            packRGBA(217, 119, 6),
            packRGBA(8, 145, 178)
        };
        if (teamId >= 1 && teamId <= 6) {
            teamConfigs[teamId].colorRGBA = PALETTE[teamId - 1];
        } else {
            uint32_t h = static_cast<uint32_t>(teamId) * 2654435761u;
            teamConfigs[teamId].colorRGBA = packRGBA(60 + ((h >> 16) % 165), 60 + ((h >> 8) % 165), 60 + (h % 165));
        }
    }

    void ensureTeamExists(uint16_t teamId) {
        while (teamConfigs.size() <= static_cast<int>(teamId)) {
            uint16_t id = static_cast<uint16_t>(teamConfigs.size());
            teamConfigs.pushBack(TeamConfig());
            teamAreas.pushBack(0);
            teamFertileCells.pushBack(0);
            teamTroopsFP.pushBack(0);
            teamNationCounts.pushBack(0);
            teamCityCounts.pushBack(0);
            teamProductiveCities.pushBack(0);
            teamTreasuryFP.pushBack(0);
            teamIncomeFP.pushBack(0);
            if (id > 0) assignDefaultTeamColor(id);
        }
        if (teamId > 0) teamConfigs[teamId].active = true;
    }

    inline void updateCellVisual(int i) {
        const Cell& c = currentGrid[i];
        uint32_t pxColor = packRGBA(24, 34, 52);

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

            if (c.col.teamId > 0) {
                const TeamConfig& cfg = getConfigSafe(c.col.teamId);
                uint32_t baseCol = cfg.colorRGBA;
                if (cfg.surgeThresholdFP > 0 && c.col.localTroopsFP >= cfg.surgeThresholdFP) flags |= 128;

                if (c.terrain == TERRAIN_C) {
                    // Mezcla del color del equipo con dorado para distinguir el dueno de cada ciudad incluso con zoom lejano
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
                    pxColor = packRGBA(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b));
                }
            } else {
                int delta = (static_cast<int>(c.growthFactor) - 64) / 3;
                int r = 226, g = 232, b = 240;
                if (c.terrain == TERRAIN_O)      { r = 167; g = 243; b = 208; }
                else if (c.terrain == TERRAIN_R) { r = 187; g = 247; b = 208; }
                else if (c.terrain == TERRAIN_F) { r = 148; g = 163; b = 184; }
                else if (c.terrain == TERRAIN_S) { r = 163; g = 177; b = 138; }
                else if (c.terrain == TERRAIN_C) { r = 253; g = 224; b = 71; }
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
                    if (c.tr.strengthFP[d] > maxStr) {
                        maxStr = c.tr.strengthFP[d];
                        displayTeam = c.tr.team[d];
                    }
                }
            }
            if (c.getBattleTimer() > 0) {
                flags |= 64;
                pxColor = packRGBA(249, 115, 22);
                displayVal = sumStr >> FP_SHIFT;
            } else if ((flags & 1) != 0) {
                pxColor = getConfigSafe(displayTeam).colorRGBA;
                displayVal = sumStr >> FP_SHIFT;
            }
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
        ++renderVersion;
    }

    void rebuildExportBuffers() {
        unitsExportBuf.clear();
        for (int i = 0; i < mobileUnits.size(); ++i) {
            const MobileUnit& u = mobileUnits[i];
            if (!u.active) continue;
            unitsExportBuf.pushBack(u.teamId);
            unitsExportBuf.pushBack(u.type);
            unitsExportBuf.pushBack(u.x);
            unitsExportBuf.pushBack(u.y);
            unitsExportBuf.pushBack(u.targetX);
            unitsExportBuf.pushBack(u.targetY);
            unitsExportBuf.pushBack(u.troopsFP >> FP_SHIFT);
        }

        prodExportBuf.clear();
        for (int i = 0; i < cityProductions.size(); ++i) {
            const CityProductionSlot& p = cityProductions[i];
            if (p.ticksRemaining <= 0) continue;
            prodExportBuf.pushBack(p.cellIdx % width);
            prodExportBuf.pushBack(p.cellIdx / width);
            prodExportBuf.pushBack(p.teamId);
            prodExportBuf.pushBack(p.unitType);
            prodExportBuf.pushBack(p.ticksRemaining);
            prodExportBuf.pushBack(p.totalTicks);
            prodExportBuf.pushBack(p.blockedByWar);
        }
    }

    void rebuildActiveSet() {
        ++curActiveStamp;
        nextActiveCells.clear();

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int idx = index(x, y);
                const Cell& c = currentGrid[idx];
                if (!c.isHabitableTerrain(rules)) continue;
                if (!c.isColonizableTerrain(rules)) {
                    if (c.hasAnyTransit(rules) || c.getBattleTimer() > 0) markActiveNext(idx);
                    continue;
                }
                if (c.col.teamId == 0) continue;
                const TeamConfig& cfg = getConfigSafe(c.col.teamId);
                if (cfg.organicExpansion || c.terrain == TERRAIN_C || c.col.emissionCooldown > 0 ||
                    c.col.disorgTimer > 0 || c.col.structureCooldown > 0) {
                    markActiveNext(idx);
                    continue;
                }
                for (int d = 0; d < 4; ++d) {
                    int nx = x + DX[d], ny = y + DY[d];
                    if (!inBounds(nx, ny)) continue;
                    const Cell& nb = currentGrid[index(nx, ny)];
                    if (nb.isHabitableTerrain(rules) && (!nb.isColonizableTerrain(rules) || nb.col.teamId != c.col.teamId)) {
                        markActiveNext(idx);
                        break;
                    }
                }
            }
        }
        Core::swapValues(activeCells, nextActiveCells);
    }

    int collectCityCandidatesInNation(int nationId, uint16_t team, int nSize, int64_t nTroopsFP, Core::DynamicArray<int32_t>* outCoords) {
        if (nSize < rules.cityMinNationArea) return -1;
        int maxGroupAllowed = (nSize / 10) > rules.cityMinGroupCells ? (nSize / 10) : (rules.cityMinGroupCells + 2);

        const TeamConfig& cfg = getConfigSafe(team);
        int32_t avgNationTroopsFP = static_cast<int32_t>(nTroopsFP / nSize);
        if (avgNationTroopsFP < FP_ONE) avgNationTroopsFP = FP_ONE;

        ++curAuxStamp;
        uint32_t candMark = curAuxStamp;
        ++curAuxStamp;
        uint32_t visitedMark = curAuxStamp;

        for (int m = 0; m < nationCellMembers.size(); ++m) {
            int idx = nationCellMembers[m];
            const Cell& c = currentGrid[idx];
            if (c.terrain == TERRAIN_C) continue;
            if (c.col.localTroopsFP < avgNationTroopsFP) continue;

            int cx = idx % width, cy = idx / width;
            bool nearCity = false;
            for (int ci = 0; ci < cityIndices.size(); ++ci) {
                int cIdx = cityIndices[ci];
                if (currentGrid[cIdx].col.teamId == team) {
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
                const Cell& nb = currentGrid[index(nx, ny)];
                if (nb.isColonizableTerrain(rules) && nb.col.teamId == team) {
                    nbSum += nb.col.localTroopsFP;
                    ++nbCount;
                }
            }
            if (nbCount > 0) {
                int32_t nbAvg = static_cast<int32_t>((nbSum * INV12_LUT[nbCount]) >> 12);
                if (c.col.localTroopsFP * 1024 >= nbAvg * 1100 || c.col.localTroopsFP >= cfg.targetEquilibriumFP) {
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
                    int32_t tr = currentGrid[candIdx].col.localTroopsFP;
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

    void computeTopologyAndTelemetry() {
        int totalCells = width * height;
        for (int i = 0; i < totalCells; ++i) {
            currentGrid[i].nationId = 0;
            if (currentGrid[i].isColonizableTerrain(rules)) {
                currentGrid[i].col.cityDist = CITY_DISCONNECTED;
            }
        }

        nationSizes.clear(); nationTroopsFP.clear(); nationEmitForceFP.clear();
        nationTeams.clear(); nationHasCity.clear();
        nationCentroidX.clear(); nationCentroidY.clear();
        cityIndices.clear(); aaIndices.clear();

        nationSizes.pushBack(0); nationTroopsFP.pushBack(0); nationEmitForceFP.pushBack(0);
        nationTeams.pushBack(0); nationHasCity.pushBack(0);
        nationCentroidX.pushBack(0.0f); nationCentroidY.pushBack(0.0f);

        for (int t = 0; t < teamAreas.size(); ++t) {
            teamAreas[t] = 0; teamFertileCells[t] = 0; teamTroopsFP[t] = 0;
            teamNationCounts[t] = 0; teamCityCounts[t] = 0;
        }

        totalNations = 0;
        totalCities = 0;

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int startIdx = index(x, y);
                Cell& startCell = currentGrid[startIdx];

                if (!startCell.isColonizableTerrain(rules) || startCell.col.teamId == 0 || startCell.nationId != 0) continue;

                ++totalNations;
                uint16_t team = startCell.col.teamId;
                int sizeCount = 0, fertileCount = 0;
                int64_t troopSumFP = 0, sumX = 0, sumY = 0;
                uint8_t hasCity = 0;

                nationCellMembers.clear();
                reusableQueue.clear();
                startCell.nationId = totalNations;
                reusableQueue.enqueue(startIdx);

                while (!reusableQueue.isEmpty()) {
                    int currIdx = reusableQueue.dequeue();
                    const Cell& currCell = currentGrid[currIdx];
                    int cx = currIdx % width, cy = currIdx / width;

                    nationCellMembers.pushBack(currIdx);
                    ++sizeCount;
                    if (currCell.terrain == TERRAIN_R) ++fertileCount;
                    troopSumFP += currCell.col.localTroopsFP;
                    sumX += cx; sumY += cy;

                    if (currCell.terrain == TERRAIN_C) {
                        hasCity = 1;
                        cityIndices.pushBack(currIdx);
                        ++totalCities;
                        if (team < teamCityCounts.size()) teamCityCounts[team] += 1;
                    }
                    if (currCell.col.structureType == STRUCT_AA) aaIndices.pushBack(currIdx);

                    for (int d = 0; d < 4; ++d) {
                        int nx = cx + DX[d], ny = cy + DY[d];
                        if (!inBounds(nx, ny)) continue;
                        int nIdx = index(nx, ny);
                        Cell& nb = currentGrid[nIdx];
                        if (nb.isColonizableTerrain(rules) && nb.col.teamId == team && nb.nationId == 0) {
                            nb.nationId = totalNations;
                            reusableQueue.enqueue(nIdx);
                        }
                    }
                }

                float centX = (static_cast<float>(sumX) / static_cast<float>(sizeCount)) + 0.5f;
                float centY = (static_cast<float>(sumY) / static_cast<float>(sizeCount)) + 0.5f;

                const TeamConfig& cfg = getConfigSafe(team);
                int32_t emitFP = 0;
                if (cfg.transitMaxForceFP > 0) {
                    int64_t kVal = cfg.transitHalfSatK > 0 ? cfg.transitHalfSatK : 1;
                    int64_t e64 = (static_cast<int64_t>(cfg.transitMaxForceFP) * sizeCount) / (sizeCount + kVal);
                    if (e64 < FP_ONE) e64 = FP_ONE;
                    emitFP = e64 > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(e64);
                } else {
                    emitFP = troopSumFP > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(troopSumFP);
                }

                nationSizes.pushBack(sizeCount);
                nationTroopsFP.pushBack(troopSumFP);
                nationEmitForceFP.pushBack(emitFP);
                nationTeams.pushBack(team);
                nationHasCity.pushBack(hasCity);
                nationCentroidX.pushBack(centX);
                nationCentroidY.pushBack(centY);

                if (team < teamAreas.size()) {
                    teamAreas[team] += sizeCount;
                    teamFertileCells[team] += fertileCount;
                    teamTroopsFP[team] += troopSumFP;
                    teamNationCounts[team] += 1;
                }

                bool allowAuto = cfg.autoCityFounding && cfg.organicExpansion &&
                                 !(gameMode == MODE_CAMPAIGN && team == static_cast<uint16_t>(playerTeamId));
                if (allowAuto) {
                    int bestCityIdx = collectCityCandidatesInNation(totalNations, team, sizeCount, troopSumFP, nullptr);
                    if (bestCityIdx >= 0 && (gameMode != MODE_CAMPAIGN || spendTreasury(team, COST_FOUND_CITY))) {
                        Cell before = currentGrid[bestCityIdx];
                        currentGrid[bestCityIdx].terrain = TERRAIN_C;
                        currentGrid[bestCityIdx].col.cityCollapseTimer = 0;
                        if (historyTree.isInTransaction()) historyTree.recordChange(bestCityIdx, before, currentGrid[bestCityIdx]);
                        cityIndices.pushBack(bestCityIdx);
                        nationHasCity[totalNations] = 1;
                        if (team < teamCityCounts.size()) teamCityCounts[team] += 1;
                        ++totalCities;
                        updateCellVisual(bestCityIdx);
                    }
                }
            }
        }

        reusableQueue.clear();
        for (int ci = 0; ci < cityIndices.size(); ++ci) {
            int cIdx = cityIndices[ci];
            currentGrid[cIdx].col.cityDist = 0;
            reusableQueue.enqueue(cIdx);
        }

        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue();
            const Cell& c = currentGrid[curr];
            uint8_t nextDist = c.col.cityDist < 254 ? static_cast<uint8_t>(c.col.cityDist + 1) : 254;
            int cx = curr % width, cy = curr / width;
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d];
                if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                Cell& nb = currentGrid[nIdx];
                if (nb.isColonizableTerrain(rules) && nb.col.teamId == c.col.teamId && nb.col.cityDist == CITY_DISCONNECTED) {
                    nb.col.cityDist = nextDist;
                    reusableQueue.enqueue(nIdx);
                }
            }
        }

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

        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int nA = currentGrid[index(x, y)].nationId;
                if (nA <= 0) continue;
                if (x + 1 < width) {
                    int nB = currentGrid[index(x + 1, y)].nationId;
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
                    int nB = currentGrid[index(x, y + 1)].nationId;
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
        updateEconomyRates(false);
        topologyDirty = false;
    }

    int64_t computeRegionalDefenseFP(int targetX, int targetY, uint16_t defTeam, int defNationId) const {
        int64_t regionalSum = 0;
        int rad = rules.cityAdminRadius;
        int minX = targetX - rad; if (minX < 0) minX = 0;
        int maxX = targetX + rad; if (maxX >= width) maxX = width - 1;
        int minY = targetY - rad; if (minY < 0) minY = 0;
        int maxY = targetY + rad; if (maxY >= height) maxY = height - 1;

        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - targetY);
            for (int x = minX; x <= maxX; ++x) {
                int dist = dy + absInt(x - targetX);
                if (dist > rad) continue;
                const Cell& c = currentGrid[index(x, y)];
                if (c.isColonizableTerrain(rules) && c.col.teamId == defTeam && c.nationId == defNationId) {
                    int64_t contrib = c.col.localTroopsFP;
                    if (dist <= 1) contrib += (contrib >> 1);
                    regionalSum += contrib;
                }
            }
        }
        regionalSum = (regionalSum * getConfigSafe(defTeam).defenseMultFP) >> FP_SHIFT;
        return regionalSum > 0 ? regionalSum : FP_ONE;
    }

    int64_t computeEffectiveDefenseTauFP(int tx, int ty, uint16_t atkTeam, const Cell& target, bool ignoreSurge = false) const {
        const TeamConfig& atkCfg = getConfigSafe(atkTeam);
        const TeamConfig& defCfg = getConfigSafe(target.col.teamId);
        const TerrainProps& ttp = rules.terrain[target.terrain];

        bool targetCutOff = (target.col.disorgTimer > 0) ||
                            (target.nationId > 0 && nationHasCity[target.nationId] == 0 && totalCities > 0);
        if (targetCutOff) return 0;

        int enemySides = 0;
        bool bastionAura = false;
        for (int d = 0; d < 4; ++d) {
            int nx = tx + DX[d], ny = ty + DY[d];
            if (!inBounds(nx, ny)) continue;
            const Cell& nb = currentGrid[index(nx, ny)];
            if (nb.isColonizableTerrain(rules)) {
                if (nb.col.teamId != 0 && nb.col.teamId != target.col.teamId) ++enemySides;
                else if (nb.col.teamId == target.col.teamId && nb.terrain == TERRAIN_F) bastionAura = true;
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

    void triggerProvincialCollapse(int cityX, int cityY, uint16_t fallenTeam) {
        int rad = rules.cityCollapseRadius;
        int minX = cityX - rad; if (minX < 0) minX = 0;
        int maxX = cityX + rad; if (maxX >= width) maxX = width - 1;
        int minY = cityY - rad; if (minY < 0) minY = 0;
        int maxY = cityY + rad; if (maxY >= height) maxY = height - 1;
        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - cityY);
            for (int x = minX; x <= maxX; ++x) {
                if (dy + absInt(x - cityX) > rad) continue;
                int idx = index(x, y);
                const Cell& c = currentGrid[idx];
                if (c.isColonizableTerrain(rules) && c.col.teamId == fallenTeam) {
                    Cell& dCell = ensureDirty(idx);
                    dCell.col.localTroopsFP = (dCell.col.localTroopsFP >> 1) < FP_ONE ? FP_ONE : (dCell.col.localTroopsFP >> 1);
                    dCell.col.disorgTimer = 12;
                    dCell.col.entrenchTicks = 0;
                    markActiveNext(idx);
                }
            }
        }
    }

    void applyBombDetonation(int cx, int cy, bool upgraded) {
        int coreRad = 2, outerRad = upgraded ? 4 : 2;
        int minX = cx - outerRad; if (minX < 0) minX = 0;
        int maxX = cx + outerRad; if (maxX >= width) maxX = width - 1;
        int minY = cy - outerRad; if (minY < 0) minY = 0;
        int maxY = cy + outerRad; if (maxY >= height) maxY = height - 1;
        for (int y = minY; y <= maxY; ++y) {
            int dy = absInt(y - cy);
            for (int x = minX; x <= maxX; ++x) {
                int dist = dy + absInt(x - cx);
                if (dist > outerRad) continue;
                int idx = index(x, y);
                Cell& dCell = ensureDirty(idx);
                if (dist <= coreRad) {
                    if (upgraded) { dCell.terrain = TERRAIN_T; dCell.clearTransitData(); }
                    else { dCell.terrain = TERRAIN_H; dCell.clearColonizedData(); dCell.growthFactor = 24; }
                } else if (dCell.isColonizableTerrain(rules)) {
                    dCell.growthFactor = 28; dCell.col.disorgTimer = 15; dCell.col.entrenchTicks = 0;
                    dCell.col.localTroopsFP = (dCell.col.localTroopsFP >> 1) < FP_ONE ? FP_ONE : (dCell.col.localTroopsFP >> 1);
                }
                markCellAndNeighborsActive(idx);
            }
        }
        topologyDirty = true;
    }

    void processCityProductions() {
        for (int i = 0; i < cityProductions.size(); ++i) {
            CityProductionSlot& p = cityProductions[i];
            if (p.ticksRemaining <= 0) continue;
            const Cell& city = currentGrid[p.cellIdx];
            if (city.terrain != TERRAIN_C || city.col.teamId != p.teamId) { p.ticksRemaining = 0; continue; }

            int cx = p.cellIdx % width, cy = p.cellIdx / width;
            if (hasEnemyWithinRadius(cx, cy, p.teamId, rules.cityWarBlockRadius)) {
                p.blockedByWar = 1;
                continue;
            }
            p.blockedByWar = 0;
            --p.ticksRemaining;

            if (p.ticksRemaining <= 0) {
                MobileUnit u;
                u.teamId = p.teamId;
                u.type = p.unitType;
                u.active = 1;
                u.troopsFP = p.payloadTroopsFP;
                u.siegeAmmo = (p.unitType == UNIT_ARTILLERY) ? 10 : 0;

                bool isAir = (p.unitType == UNIT_PLANE || p.unitType == UNIT_BOMB || p.unitType == UNIT_BOMB_PLUS);
                if (isAir) {
                    u.initAirPath(cx, cy, p.targetX, p.targetY);
                } else {
                    computeGroundPath(cx, cy, p.targetX, p.targetY, u);
                }
                spawnMobileUnit(u);
            }
        }
    }

    bool tryInterceptAirUnit(MobileUnit& u) {
        for (int i = 0; i < aaIndices.size(); ++i) {
            int aIdx = aaIndices[i];
            Cell& aa = currentGrid[aIdx];
            if (aa.col.teamId == 0 || aa.col.teamId == u.teamId || aa.col.structureCooldown > 0) continue;
            if (absInt(u.x - (aIdx % width)) + absInt(u.y - (aIdx / width)) <= rules.aaRadius) {
                ensureDirty(aIdx).col.structureCooldown = static_cast<uint8_t>(rules.aaCooldown);
                u.active = 0;
                return true;
            }
        }
        return false;
    }

    void processMobileUnits() {
        for (int i = 0; i < mobileUnits.size(); ++i) {
            MobileUnit& u = mobileUnits[i];
            if (!u.active) continue;

            bool isAir = (u.type == UNIT_PLANE || u.type == UNIT_BOMB || u.type == UNIT_BOMB_PLUS);
            if (isAir) {
                for (int step = 0; step < 2 && u.active; ++step) {
                    if (tryInterceptAirUnit(u)) break;
                    if (!u.stepBresenham()) {
                        if (u.type == UNIT_BOMB) applyBombDetonation(u.x, u.y, false);
                        else if (u.type == UNIT_BOMB_PLUS) applyBombDetonation(u.x, u.y, true);
                        else if (u.type == UNIT_PLANE && currentGrid[index(u.x, u.y)].isColonizableTerrain(rules)) {
                            addIntent(u.x, u.y, Impulse(u.teamId, u.troopsFP, DIR_UP, 1, u.troopsFP));
                        }
                        u.active = 0;
                        break;
                    }
                }
                continue;
            }

            if (u.moveDelay > 0) { --u.moveDelay; continue; }

            if (u.type == UNIT_ENGINEER) {
                int cIdx = index(u.x, u.y);
                Cell& cur = currentGrid[cIdx];
                if (cur.terrain == TERRAIN_J) {
                    Cell& dCell = ensureDirty(cIdx); dCell.terrain = TERRAIN_T; dCell.clearTransitData(); topologyDirty = true;
                } else if (cur.isColonizableTerrain(rules) && cur.growthFactor < GROWTH_BASE) {
                    ensureDirty(cIdx).growthFactor = GROWTH_BASE;
                }
            }

            if (u.type == UNIT_ARTILLERY) {
                if (absInt(u.x - u.targetX) + absInt(u.y - u.targetY) <= 3 && u.siegeAmmo > 0) {
                    int tIdx = index(u.targetX, u.targetY);
                    const Cell& tc = currentGrid[tIdx];
                    if (tc.isColonizableTerrain(rules) && tc.col.teamId != 0 && tc.col.teamId != u.teamId) {
                        Cell& dCell = ensureDirty(tIdx);
                        int32_t dmg = FP_ONE * 2;
                        dCell.col.localTroopsFP = (dCell.col.localTroopsFP > dmg + FP_ONE) ? (dCell.col.localTroopsFP - dmg) : FP_ONE;
                        dCell.col.entrenchTicks = 0; dCell.col.disorgTimer = 6;
                        --u.siegeAmmo; u.moveDelay = 2; markActiveNext(tIdx);
                        if (u.siegeAmmo == 0) u.active = 0;
                        continue;
                    }
                }
            }

            // Desplazamiento terrestre seguro siguiendo la ruta BFS precalculada
            int prevX = u.x, prevY = u.y;
            if (u.pathPos >= u.pathLen) {
                if ((u.x != u.targetX || u.y != u.targetY) && computeGroundPath(u.x, u.y, u.targetX, u.targetY, u)) {
                    // Continuar segundo tramo si la ruta excedia 256 pasos
                } else {
                    safeDisembarkGroundUnit(u, prevX, prevY);
                    continue;
                }
            }

            int nextIdx = u.pathCells[u.pathPos];
            const Cell& nextCell = currentGrid[nextIdx];
            if (!nextCell.isHabitableTerrain(rules)) {
                // Terreno bloqueado mid-transit: intentar recalcular ruta o desembarcar de forma segura
                if (!computeGroundPath(u.x, u.y, u.targetX, u.targetY, u)) {
                    safeDisembarkGroundUnit(u, prevX, prevY);
                }
                continue;
            }

            u.x = nextIdx % width;
            u.y = nextIdx / width;
            ++u.pathPos;

            if (u.pathPos >= u.pathLen && u.x == u.targetX && u.y == u.targetY) {
                safeDisembarkGroundUnit(u, prevX, prevY);
            } else {
                if (nextCell.terrain == TERRAIN_J) u.moveDelay = (u.type == UNIT_TANK) ? 4 : 2;
                else if (u.type == UNIT_ARTILLERY) u.moveDelay = 1;
            }
        }
    }

    void runCampaignAI() {
        if (gameMode != MODE_CAMPAIGN || campaignStatus != CAMP_PLAYING) return;
        int period = 18 - (campaignLevel * 2);
        if (period < 8) period = 8;
        if ((currentTick % period) != 0) return;

        int tCount = teamConfigs.size() - 1;
        for (int t = 1; t <= tCount; ++t) {
            if (!teamConfigs[t].active || !teamConfigs[t].isAI || teamAreas[t] <= 0) continue;

            int targetX = -1, targetY = -1;
            for (int ci = 0; ci < cityIndices.size(); ++ci) {
                int cIdx = cityIndices[ci];
                if (currentGrid[cIdx].col.teamId == static_cast<uint16_t>(playerTeamId)) {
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
            if (targetX < 0) continue;

            int myCityIdx = -1;
            for (int ci = 0; ci < cityIndices.size(); ++ci) {
                int cIdx = cityIndices[ci];
                if (currentGrid[cIdx].col.teamId == static_cast<uint16_t>(t) && !isCityInProduction(cIdx)) {
                    myCityIdx = cIdx; break;
                }
            }

            if (myCityIdx >= 0 && teamTreasuryFP[t] >= (FP_ONE * 70)) {
                int cx = myCityIdx % width, cy = myCityIdx / width;
                int dist = absInt(cx - targetX) + absInt(cy - targetY);
                uint8_t uType = UNIT_TANK;
                if (teamConfigs[t].aiArchetype == 3 && dist <= rules.planeMaxRange) uType = UNIT_PLANE;
                else if (teamConfigs[t].aiArchetype == 2) uType = UNIT_ARTILLERY;
                else if (campaignLevel >= 3 && (currentTick % (period * 3) == 0) && dist <= rules.planeMaxRange) uType = UNIT_BOMB;
                cmdQueueProduction(cx, cy, uType, targetX, targetY);
            } else if (teamTreasuryFP[t] >= (FP_ONE * 20) && teamTroopsFP[t] > FP_ONE * 25) {
                for (int a = 0; a < activeCells.size(); ++a) {
                    int idx = activeCells[a];
                    const Cell& c = currentGrid[idx];
                    if (c.isColonizableTerrain(rules) && c.col.teamId == static_cast<uint16_t>(t) &&
                        c.col.localTroopsFP >= FP_ONE * 3) {
                        cmdDispatchDirected(idx % width, idx / width, targetX, targetY, 0);
                        break;
                    }
                }
            }
        }
    }

    void checkCampaignWinLoss() {
        if (gameMode != MODE_CAMPAIGN || campaignStatus != CAMP_PLAYING) return;
        int playerArea = getTeamArea(playerTeamId);
        int enemyArea = 0, enemyCities = 0;
        for (int t = 1; t < teamConfigs.size(); ++t) {
            if (t != playerTeamId && teamConfigs[t].active) {
                enemyArea += teamAreas[t];
                enemyCities += teamCityCounts[t];
            }
        }
        if (playerArea == 0) {
            campaignStatus = CAMP_DEFEAT;
        } else if (enemyArea == 0 || (enemyCities == 0 && enemyArea <= 8)) {
            campaignStatus = CAMP_VICTORY;
        }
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

    void executeSingleTick(bool recordUndo) {
        if (topologyDirty) computeTopologyAndTelemetry();

        ++curDirtyStamp; dirtyIndices.clear();
        ++curIntentStamp; touchedIntents.clear();
        ++curFlowStamp; flowTouched.clear();
        ++curReserveStamp;
        ++curActiveStamp; nextActiveCells.clear();

        // Actualizar economia e ingresos por tick
        updateEconomyRates(true);

        bool runMorphogenesisThisTick = (rules.morphInterval > 0) && ((currentTick % rules.morphInterval) == 0);

        processCityProductions();
        processMobileUnits();
        runCampaignAI();

        while (!playerOrderQueue.isEmpty()) {
            PlayerOrder po = playerOrderQueue.dequeue();
            if (!inBounds(po.x, po.y)) continue;
            int oIdx = index(po.x, po.y);
            const Cell& origin = currentGrid[oIdx];
            if (!origin.isColonizableTerrain(rules) || origin.col.teamId == 0 || origin.nationId <= 0) continue;
            int nx = po.x + DX[po.dir], ny = po.y + DY[po.dir];
            if (!inBounds(nx, ny) || !currentGrid[index(nx, ny)].isHabitableTerrain(rules)) continue;
            const TeamConfig& cfg = getConfigSafe(origin.col.teamId);
            int64_t req64 = (nationTroopsFP[origin.nationId] * po.fractionFP) >> FP_SHIFT;
            int32_t sentFP = consumeRadialSupply(po.x, po.y, origin.col.teamId, cfg.supplyRadius, req64 > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(req64));
            if (sentFP > 0) {
                addIntent(nx, ny, Impulse(origin.col.teamId, sentFP, static_cast<uint8_t>(po.dir), 1, sentFP));
                markActiveNext(oIdx);
            }
        }

        for (int a = 0; a < activeCells.size(); ++a) {
            int idx = activeCells[a];
            const Cell& c = currentGrid[idx];
            if (!c.isHabitableTerrain(rules)) continue;
            int x = idx % width, y = idx / width;

            if (!c.isColonizableTerrain(rules)) {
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
                    if (c.terrain == TERRAIN_W) {
                        uint8_t outDir = c.getFlowDir();
                        int nx = x + DX[outDir], ny = y + DY[outDir];
                        if (inBounds(nx, ny) && currentGrid[index(nx, ny)].isHabitableTerrain(rules)) addIntent(nx, ny, Impulse(tId, strFP, outDir, 1, strFP));
                    } else {
                        const TeamConfig& cfg = getConfigSafe(tId);
                        if (cfg.multiDirTransit) {
                            int backDir = oppositeDirection(d);
                            for (int outDir = 0; outDir < 4; ++outDir) {
                                if (outDir == backDir) continue;
                                int nx = x + DX[outDir], ny = y + DY[outDir];
                                if (inBounds(nx, ny) && currentGrid[index(nx, ny)].isHabitableTerrain(rules)) addIntent(nx, ny, Impulse(tId, strFP, static_cast<uint8_t>(outDir), 1, strFP));
                            }
                        } else {
                            int nx = x + DX[d], ny = y + DY[d];
                            if (inBounds(nx, ny) && currentGrid[index(nx, ny)].isHabitableTerrain(rules)) addIntent(nx, ny, Impulse(tId, strFP, static_cast<uint8_t>(d), 1, strFP));
                        }
                    }
                }
                continue;
            }

            if (c.col.teamId == 0 || c.nationId <= 0) continue;

            const TeamConfig& cfg = getConfigSafe(c.col.teamId);
            const TerrainProps& tp = rules.terrain[c.terrain];
            bool stayActive = cfg.organicExpansion;
            int nSize = nationSizes[c.nationId];
            bool inAdminRadius = (c.col.cityDist <= rules.cityAdminRadius);
            bool disconnectedFromCities = (nationHasCity[c.nationId] == 0 && totalCities > 0);

            int32_t maxCap = FP_ONE, effEqFP = FP_ONE;
            computeCellCapacityAndEquilibrium(c, cfg, nSize, idx, maxCap, effEqFP);
            int32_t overloadCap = maxCap << 1;

            int32_t curTroops = c.col.localTroopsFP;
            int32_t nextTroops = curTroops;
            bool isSurging = (cfg.surgeThresholdFP > 0 && curTroops >= cfg.surgeThresholdFP);

            if (cfg.organicExpansion && c.col.entrenchTicks < rules.maxEntrenchTicks) ensureDirty(idx).col.entrenchTicks = static_cast<uint8_t>(c.col.entrenchTicks + 1);
            if (c.col.structureCooldown > 0) { ensureDirty(idx).col.structureCooldown = static_cast<uint8_t>(c.col.structureCooldown - 1); stayActive = true; }

            if (cfg.organicExpansion) {
                if (cfg.troopRegenFP > 0 && !disconnectedFromCities) {
                    int32_t diffToEq = effEqFP - curTroops;
                    int64_t restore = (static_cast<int64_t>(diffToEq) * cfg.troopRegenFP) >> (FP_SHIFT + 2);
                    if (restore == 0 && diffToEq > 32) restore = 16;
                    else if (restore == 0 && diffToEq < -32) restore = -16;
                    nextTroops += static_cast<int32_t>(restore);
                }
                if (runMorphogenesisThisTick) {
                    int64_t ring1Sum = 0, ring2Sum = 0; int ring1Count = 0, ring2Count = 0;
                    for (int d = 0; d < 4; ++d) {
                        int nx = x + DX[d], ny = y + DY[d]; if (!inBounds(nx, ny)) continue;
                        const Cell& nb = currentGrid[index(nx, ny)];
                        if (nb.isColonizableTerrain(rules) && nb.col.teamId == c.col.teamId) { ring1Sum += nb.col.localTroopsFP; ++ring1Count; }
                    }
                    for (int k = 0; k < 8; ++k) {
                        int nx = x + DX_R2[k], ny = y + DY_R2[k]; if (!inBounds(nx, ny)) continue;
                        const Cell& nb = currentGrid[index(nx, ny)];
                        if (nb.isColonizableTerrain(rules) && nb.col.teamId == c.col.teamId) { ring2Sum += nb.col.localTroopsFP; ++ring2Count; }
                    }
                    if (ring1Count > 0 && ring2Count > 0) {
                        int32_t r1 = static_cast<int32_t>((ring1Sum * INV12_LUT[ring1Count]) >> 12);
                        int32_t r2 = static_cast<int32_t>((ring2Sum * INV12_LUT[ring2Count]) >> 12);
                        nextTroops += ((r1 - effEqFP) >> 2) - ((r2 - effEqFP) >> 2);
                    }
                    int edgeDirs[2] = { DIR_RIGHT, DIR_DOWN };
                    for (int e = 0; e < 2; ++e) {
                        int nx = x + DX[edgeDirs[e]], ny = y + DY[edgeDirs[e]]; if (!inBounds(nx, ny)) continue;
                        int nIdx = index(nx, ny); const Cell& nb = currentGrid[nIdx];
                        if (!nb.isColonizableTerrain(rules) || nb.col.teamId != c.col.teamId) continue;
                        int32_t nbMaxCap = FP_ONE, nbEqFP = FP_ONE;
                        computeCellCapacityAndEquilibrium(nb, cfg, nSize, nIdx, nbMaxCap, nbEqFP);
                        int32_t grad = (curTroops - effEqFP) - (nb.col.localTroopsFP - nbEqFP);
                        int32_t flow = 0;
                        if (grad > 64 && curTroops > FP_ONE) { flow = grad >> 4; int32_t mg = (curTroops - FP_ONE) >> 2; if (flow > mg) flow = mg; }
                        else if (grad < -64 && nb.col.localTroopsFP > FP_ONE) { flow = -((-grad) >> 4); int32_t mt = (nb.col.localTroopsFP - FP_ONE) >> 2; if (-flow > mt) flow = -mt; }
                        if (flow != 0) { addNetFlow(idx, -flow); addNetFlow(nIdx, flow); }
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
            if (nextTroops != curTroops) ensureDirty(idx).col.localTroopsFP = nextTroops;

            if (c.terrain == TERRAIN_C) {
                stayActive = true;
                if (nextTroops < (maxCap >> 3)) {
                    Cell& dCell = ensureDirty(idx);
                    if (dCell.col.cityCollapseTimer >= 15) { dCell.terrain = TERRAIN_H; dCell.col.cityCollapseTimer = 0; topologyDirty = true; }
                    else dCell.col.cityCollapseTimer += 1;
                } else if (c.col.cityCollapseTimer > 0) ensureDirty(idx).col.cityCollapseTimer = 0;
            }

            if (c.col.emissionCooldown > 0) { int16_t ncd = static_cast<int16_t>(c.col.emissionCooldown - 1); ensureDirty(idx).col.emissionCooldown = ncd; if (ncd > 0) stayActive = true; }
            if (c.col.disorgTimer > 0) { uint8_t ndis = static_cast<uint8_t>(c.col.disorgTimer - 1); ensureDirty(idx).col.disorgTimer = ndis; if (ndis > 0) stayActive = true; }

            int64_t myForce64 = nationTroopsFP[c.nationId];
            int32_t myForceFP = myForce64 > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<int32_t>(myForce64);
            bool atAreaLimit = (cfg.maxAreaLimit > 0 && nSize >= cfg.maxAreaLimit);
            bool canEmitTransit = (cfg.emissionPeriod < 0) ? ((c.col.flags & 1) == 0 && nSize >= 2)
                                                           : (cfg.emissionPeriod > 0 && c.col.emissionCooldown == 0);

            int32_t effFriction = inAdminRadius ? (cfg.expansionFrictionFP >> 1) : cfg.expansionFrictionFP;
            int64_t denom = static_cast<int64_t>(FP_ONE) + static_cast<int64_t>(effFriction) * nSize;
            int32_t speedFP = static_cast<int32_t>((static_cast<int64_t>(FP_ONE) * FP_ONE) / (denom > 0 ? denom : 1));
            speedFP = static_cast<int32_t>((static_cast<int64_t>(speedFP) * tp.expandMultFP) >> FP_SHIFT);
            if (isSurging) speedFP <<= 1;
            if (disconnectedFromCities) speedFP >>= 1;
            if (speedFP < 1) speedFP = 1;

            bool hasActionableNeighbor = false;
            int bestDir = -1; int32_t bestCostFP = 0x7FFFFFFF; bool bestIsTransit = false;

            for (int k = 0; k < 4; ++k) {
                int d = cfg.priorityOrder[k];
                int nx = x + DX[d], ny = y + DY[d]; if (!inBounds(nx, ny)) continue;
                const Cell& target = currentGrid[index(nx, ny)];
                if (!target.isHabitableTerrain(rules)) continue;

                if (!target.isColonizableTerrain(rules)) {
                    hasActionableNeighbor = true;
                    if (canEmitTransit && (!cfg.organicExpansion || bestDir == -1)) { bestDir = d; bestIsTransit = true; bestCostFP = 0; break; }
                    continue;
                }
                if (target.col.teamId == c.col.teamId) continue;
                hasActionableNeighbor = true;
                if (atAreaLimit && target.col.teamId == 0) continue;

                if (target.col.teamId != 0) {
                    int64_t enemyRegForce = computeRegionalDefenseFP(nx, ny, target.col.teamId, target.nationId);
                    int64_t effTauFP = computeEffectiveDefenseTauFP(nx, ny, c.col.teamId, target);
                    if (myForce64 * FP_ONE < (FP_ONE + effTauFP) * enemyRegForce) {
                        if (cfg.organicExpansion && (target.terrain == TERRAIN_F || target.col.entrenchTicks > 30) && curTroops > FP_ONE) addNetFlow(idx, -(FP_ONE >> 4));
                        continue;
                    }
                }

                if (!cfg.organicExpansion) { bestDir = d; bestIsTransit = false; bestCostFP = FP_ONE; break; }
                else {
                    const TerrainProps& ttp = rules.terrain[target.terrain];
                    int32_t gf = target.growthFactor > 0 ? target.growthFactor : 1;
                    int32_t cost = (static_cast<int32_t>(ttp.costFP) * GROWTH_BASE) / gf;
                    int alliedAdj = 0;
                    for (int nd = 0; nd < 4; ++nd) {
                        int nnx = nx + DX[nd], nny = ny + DY[nd];
                        if (inBounds(nnx, nny)) {
                            const Cell& nnb = currentGrid[index(nnx, nny)];
                            if (nnb.isColonizableTerrain(rules) && nnb.col.teamId == c.col.teamId) ++alliedAdj;
                        }
                    }
                    if (alliedAdj >= 3) cost = (cost * 512) >> FP_SHIFT;
                    else if (alliedAdj == 2) cost = (cost * 768) >> FP_SHIFT;
                    cost += k * 48;
                    if (cost < 128) cost = 128;
                    if (cost < bestCostFP) { bestCostFP = cost; bestDir = d; bestIsTransit = false; }
                }
            }

            if (hasActionableNeighbor) stayActive = true;

            if (bestDir != -1) {
                int nx = x + DX[bestDir], ny = y + DY[bestDir];
                if (bestIsTransit) {
                    int32_t sentFP = consumeRadialSupply(x, y, c.col.teamId, cfg.supplyRadius, nationEmitForceFP[c.nationId]);
                    if (sentFP > 0) {
                        addIntent(nx, ny, Impulse(c.col.teamId, sentFP, static_cast<uint8_t>(bestDir), 0, sentFP));
                        Cell& dCell = ensureDirty(idx);
                        if (cfg.emissionPeriod < 0) dCell.col.flags |= 1;
                        else dCell.col.emissionCooldown = static_cast<int16_t>(cfg.emissionPeriod);
                    }
                } else {
                    int32_t accum = static_cast<int32_t>(c.col.expansionAccumFP) + speedFP;
                    if (accum >= bestCostFP) {
                        accum -= bestCostFP; if (accum > 65535) accum = 65535;
                        int32_t surgeTransfer = 0;
                        if (isSurging && curTroops > effEqFP) {
                            int32_t avail = curTroops - FP_ONE - getReserved(idx);
                            int32_t pushAmt = (curTroops - effEqFP) >> 1;
                            if (pushAmt > avail) pushAmt = avail;
                            if (pushAmt > 0) { addReserved(idx, pushAmt); addNetFlow(idx, -pushAmt); surgeTransfer = pushAmt; }
                        }
                        addIntent(nx, ny, Impulse(c.col.teamId, myForceFP, static_cast<uint8_t>(bestDir), 0, surgeTransfer));
                    }
                    if (accum > 65535) accum = 65535;
                    if (static_cast<uint16_t>(accum) != c.col.expansionAccumFP) ensureDirty(idx).col.expansionAccumFP = static_cast<uint16_t>(accum);
                }
            }
            if (stayActive) markActiveNext(idx);
        }

        for (int fi = 0; fi < flowTouched.size(); ++fi) {
            int idx = flowTouched[fi]; int32_t delta = netFlowFP[idx]; if (delta == 0) continue;
            const Cell& c = currentGrid[idx]; if (!c.isColonizableTerrain(rules) || c.col.teamId == 0) continue;
            const TeamConfig& cfg = getConfigSafe(c.col.teamId);
            int nSize = c.nationId > 0 ? nationSizes[c.nationId] : 1;
            int32_t maxCap = FP_ONE, eqFP = FP_ONE;
            computeCellCapacityAndEquilibrium(c, cfg, nSize, idx, maxCap, eqFP);
            int32_t overloadCap = maxCap << 1;
            Cell& dCell = ensureDirty(idx);
            int32_t val = dCell.col.localTroopsFP + delta;
            if (val < FP_ONE) val = FP_ONE;
            if (val > overloadCap) val = overloadCap;
            dCell.col.localTroopsFP = val;
            markActiveNext(idx);
        }

        for (int ti = 0; ti < touchedIntents.size(); ++ti) {
            int i = touchedIntents[ti]; const CellIntentBuffer& buf = intentGrid[i]; if (buf.count == 0) continue;
            const Cell& targetCurr = currentGrid[i]; const TerrainProps& ttp = rules.terrain[targetCurr.terrain];

            if (!targetCurr.isColonizableTerrain(rules)) {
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

                if (targetCurr.col.teamId == 0) {
                    if (winner.totalStrengthFP * FP_ONE >= (FP_ONE + winCfg.conquestThresholdFP) * secondForceFP) {
                        Cell& dCell = ensureDirty(i);
                        dCell.col.teamId = winner.teamId;
                        int64_t arrived = (winner.totalTransferFP > 0) ? winner.totalTransferFP : FP_ONE;
                        if (arrived < FP_ONE) arrived = FP_ONE; if (arrived > overloadCap) arrived = overloadCap;
                        dCell.col.localTroopsFP = static_cast<int32_t>(arrived);
                        dCell.col.expansionAccumFP = 0; dCell.col.emissionCooldown = 0;
                        dCell.col.disorgTimer = 0; dCell.col.entrenchTicks = 0;
                        dCell.col.flags = (winCfg.emissionPeriod < 0 && winner.fromTransit) ? 1 : 0;
                    }
                } else if (targetCurr.col.teamId == winner.teamId) {
                    if (winner.fromTransit && winner.totalTransferFP > 0) {
                        Cell& dCell = ensureDirty(i);
                        int64_t sum = static_cast<int64_t>(dCell.col.localTroopsFP) + winner.totalTransferFP;
                        if (sum > overloadCap) sum = overloadCap;
                        dCell.col.localTroopsFP = static_cast<int32_t>(sum);
                        markActiveNext(i);
                    }
                } else {
                    uint16_t defTeam = targetCurr.col.teamId;
                    int tx = i % width, ty = i / width;
                    int64_t defRegForce = computeRegionalDefenseFP(tx, ty, defTeam, targetCurr.nationId);
                    int64_t effTauFP = computeEffectiveDefenseTauFP(tx, ty, winner.teamId, targetCurr, winner.fromTransit != 0);
                    int64_t effDefCompare = winner.fromTransit ? (targetCurr.col.localTroopsFP * 2) : defRegForce;

                    if (winner.totalStrengthFP * FP_ONE >= (FP_ONE + effTauFP) * effDefCompare &&
                        winner.totalStrengthFP * FP_ONE >= (FP_ONE + winCfg.conquestThresholdFP) * secondForceFP) {
                        Cell& dCell = ensureDirty(i);
                        dCell.col.teamId = winner.teamId;
                        int64_t arrived = FP_ONE;
                        if (winner.totalTransferFP > 0) {
                            arrived = winner.totalTransferFP - (targetCurr.col.localTroopsFP >> 1);
                            if (arrived < FP_ONE) arrived = FP_ONE; if (arrived > overloadCap) arrived = overloadCap;
                        }
                        dCell.col.localTroopsFP = static_cast<int32_t>(arrived);
                        dCell.col.expansionAccumFP = 0; dCell.col.emissionCooldown = 0;
                        dCell.col.disorgTimer = 0; dCell.col.entrenchTicks = 0;
                        dCell.col.structureType = STRUCT_NONE; dCell.col.structureCooldown = 0; dCell.col.flags = 0;
                        if (targetCurr.terrain == TERRAIN_C) { dCell.col.cityCollapseTimer = 0; triggerProvincialCollapse(tx, ty, defTeam); }
                    } else if (winner.fromTransit && winner.totalTransferFP > 0) {
                        Cell& dCell = ensureDirty(i);
                        int32_t rem = dCell.col.localTroopsFP - static_cast<int32_t>(winner.totalTransferFP >> 1);
                        dCell.col.localTroopsFP = rem < FP_ONE ? FP_ONE : rem;
                        markActiveNext(i);
                    }
                }
            }
        }

        for (int di = 0; di < dirtyIndices.size(); ++di) {
            int idx = dirtyIndices[di];
            const Cell& oldC = currentGrid[idx]; const Cell& newC = nextGrid[idx];
            if (oldC == newC) continue;
            if (recordUndo) historyTree.recordChange(idx, oldC, newC);
            uint16_t oldT = oldC.getColonizedTeam(rules), newT = newC.getColonizedTeam(rules);
            if (oldT != newT || oldC.terrain != newC.terrain ||
                (oldC.isColonizableTerrain(rules) && newC.isColonizableTerrain(rules) && oldC.col.structureType != newC.col.structureType)) {
                topologyDirty = true; markCellAndNeighborsActive(idx);
            } else {
                if (!topologyDirty && newT > 0 && oldC.nationId > 0 && newC.col.localTroopsFP != oldC.col.localTroopsFP) {
                    int64_t diff = static_cast<int64_t>(newC.col.localTroopsFP) - static_cast<int64_t>(oldC.col.localTroopsFP);
                    nationTroopsFP[oldC.nationId] += diff;
                    if (newT < teamTroopsFP.size()) teamTroopsFP[newT] += diff;
                }
                if (newC.hasAnyTransit(rules) || newC.getBattleTimer() > 0) markActiveNext(idx);
            }
            currentGrid[idx] = newC;
            updateCellVisual(idx);
        }

        Core::swapValues(activeCells, nextActiveCells);
        ++currentTick;
        if (topologyDirty) computeTopologyAndTelemetry();
        checkCampaignWinLoss();
        rebuildExportBuffers();
        ++renderVersion;
    }

    void resetDefaultTeams(bool logicMode) {
        teamConfigs.clear(); teamAreas.clear(); teamFertileCells.clear();
        teamTroopsFP.clear(); teamNationCounts.clear(); teamCityCounts.clear();
        teamProductiveCities.clear(); teamTreasuryFP.clear(); teamIncomeFP.clear();

        teamConfigs.pushBack(TeamConfig()); teamAreas.pushBack(0); teamFertileCells.pushBack(0);
        teamTroopsFP.pushBack(0); teamNationCounts.pushBack(0); teamCityCounts.pushBack(0);
        teamProductiveCities.pushBack(0); teamTreasuryFP.pushBack(0); teamIncomeFP.pushBack(0);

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
        cfg.defenseMultFP = 1024 + playerUpgrades[0] * 160;
        cfg.conquestThresholdFP = 128 - (playerUpgrades[1] * 14);
        if (cfg.conquestThresholdFP < 32) cfg.conquestThresholdFP = 32;
        cfg.targetEquilibriumFP = 5120 + playerUpgrades[2] * 1024;
        cfg.maxCellTroopsFP = 12288 + playerUpgrades[2] * 2048;
        cfg.transitMaxForceFP = 16384 + playerUpgrades[3] * 4096;
        if (gameMode == MODE_CAMPAIGN) {
            int baseLimit = 28 + campaignLevel * 4;
            cfg.maxAreaLimit = baseLimit + playerUpgrades[4] * 5;
            cfg.expansionFrictionFP = (96 - playerUpgrades[4] * 12) > 24 ? (96 - playerUpgrades[4] * 12) : 24;
        } else {
            cfg.expansionFrictionFP = (4 - playerUpgrades[4]) > 1 ? (4 - playerUpgrades[4]) : 1;
        }
        cfg.prodSpeedMultFP = 1024 + playerUpgrades[5] * 200;
    }

public:
    SimulationWorld()
        : width(0), height(0), currentTick(0), totalNations(0), totalCities(0),
          renderVersion(1), topologyDirty(true),
          gameMode(MODE_SANDBOX), campaignLevel(1), campaignStatus(CAMP_PLAYING), playerTeamId(1),
          curFlowStamp(1), curReserveStamp(1), reusableQueue(256), subBfsQueue(64),
          curAuxStamp(1), curActiveStamp(1), curDirtyStamp(1), curIntentStamp(1),
          playerOrderQueue(64) {
        for (int i = 0; i < 6; ++i) playerUpgrades[i] = 0;
        resetDefaultTeams(false);
    }

    void initGrid(int w, int h, bool logicMode) {
        if (w < 1) w = 1; if (h < 1) h = 1;
        width = w; height = h; currentTick = 0; totalNations = 0; totalCities = 0; topologyDirty = true;
        resetDefaultTeams(logicMode);
        int total = width * height;
        currentGrid.resize(total, Cell());
        nextGrid.resize(total, Cell());
        intentGrid.resize(total, CellIntentBuffer());
        bfsParent.resize(total, -1);
        mobileUnits.clear();
        cityProductions.clear();
        netFlowFP.resize(total, 0);
        flowStamp.resize(total, 0);    flowStamp.fill(0);    curFlowStamp = 1;
        reservedTroopsFP.resize(total, 0);
        reserveStamp.resize(total, 0); reserveStamp.fill(0); curReserveStamp = 1;
        auxStamp.resize(total, 0);     auxStamp.fill(0);     curAuxStamp = 1;
        activeStamp.resize(total, 0);  activeStamp.fill(0);  curActiveStamp = 1;
        dirtyStamp.resize(total, 0);   dirtyStamp.fill(0);   curDirtyStamp = 1;
        intentStamp.resize(total, 0);  intentStamp.fill(0);  curIntentStamp = 1;
        pixelBuffer.resize(total, 0);
        metaBuffer.resize(total * 4, 0);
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
        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    void loadSandbox(int w, int h) {
        gameMode = MODE_SANDBOX;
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
        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    // Niveles de Campana con crecimiento lento, limite de area pequeno y tesoreria inicial
    void loadCampaignLevel(int level) {
        if (level < 1) level = 1; if (level > 4) level = 4;
        gameMode = MODE_CAMPAIGN;
        campaignLevel = level;
        campaignStatus = CAMP_PLAYING;
        playerTeamId = 1;

        rules.cityMinNationArea = 16;
        rules.cityMinGroupCells = 3;

        int w = (level == 1) ? 68 : (level == 2 ? 78 : (level == 3 ? 88 : 96));
        int h = (level == 1) ? 46 : (level == 2 ? 54 : (level == 3 ? 60 : 66));
        initGrid(w, h, false);

        int baseMaxArea = 28 + level * 4;
        for (uint16_t t = 1; t <= 3; ++t) {
            teamConfigs[t].maxAreaLimit = baseMaxArea;
            teamConfigs[t].expansionFrictionFP = 96; // Crecimiento lento y controlado
            teamConfigs[t].troopRegenFP = 384;
            teamTreasuryFP[t] = (t == 1) ? (FP_ONE * 150) : (FP_ONE * 110);
        }

        teamConfigs[1].isAI = false;
        teamConfigs[1].autoCityFounding = false;
        applyPlayerUpgradesToTeam(1);

        teamConfigs[2].isAI = true;
        teamConfigs[2].aiArchetype = level;
        teamConfigs[2].defenseMultFP = 960 + level * 110;
        teamConfigs[2].targetEquilibriumFP = 4608 + level * 512;

        teamConfigs[3].active = (level >= 3);
        teamConfigs[3].isAI = (level >= 3);
        teamConfigs[3].aiArchetype = 3;

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                Cell& c = currentGrid[index(x, y)];
                c = Cell();
                c.growthFactor = static_cast<uint8_t>(52 + (((x * 5 + y * 11) ^ (x * 3)) & 23));

                bool inHollow = false;
                if (level == 1 && x >= w / 2 - 2 && x <= w / 2 + 2 && (y < 14 || y > h - 15)) inHollow = true;
                if (level == 2 && x >= w / 2 - 3 && x <= w / 2 + 3 && !(y >= h / 2 - 3 && y <= h / 2 + 3)) inHollow = true;
                if (level >= 3 && ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) <= 49)) inHollow = true;

                if (inHollow) {
                    c.terrain = TERRAIN_N; c.clearTransitData();
                } else if (level >= 2 && x >= w / 2 - 3 && x <= w / 2 + 3 && y >= h / 2 - 3 && y <= h / 2 + 3) {
                    c.terrain = TERRAIN_J; c.clearTransitData();
                } else if ((x - 18) * (x - 18) + (y - h / 2) * (y - h / 2) <= 9 ||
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

        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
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
        computeTopologyAndTelemetry(); rebuildActiveSet(); rebuildExportBuffers(); updateAllVisuals();
    }

    // =========================================================================
    // Acciones Tacticas con Costo Economico y Pathfinding BFS
    // =========================================================================

    bool cmdDispatchDirected(int ox, int oy, int tx, int ty, int level) {
        if (!inBounds(ox, oy) || !inBounds(tx, ty)) return false;
        const Cell& origin = currentGrid[index(ox, oy)];
        if (!origin.isColonizableTerrain(rules) || origin.col.teamId == 0 || origin.nationId <= 0) return false;
        uint16_t team = origin.col.teamId;
        const TeamConfig& cfg = getConfigSafe(team);

        int supplyCost = (level == 0) ? COST_DISPATCH_LOW : (level == 1 ? COST_DISPATCH_MED : COST_DISPATCH_HIGH);
        if (gameMode == MODE_CAMPAIGN && teamTreasuryFP[team] < (static_cast<int64_t>(supplyCost) << FP_SHIFT)) return false;

        MobileUnit u;
        u.teamId = team;
        u.type = UNIT_INFANTRY;
        u.active = 1;
        if (!computeGroundPath(ox, oy, tx, ty, u)) return false;

        int32_t pctFP = (level == 0) ? 154 : (level == 1 ? 358 : 614);
        int64_t req64 = (nationTroopsFP[origin.nationId] * pctFP) >> FP_SHIFT;
        if (cfg.transitMaxForceFP > 0 && req64 > cfg.transitMaxForceFP) req64 = cfg.transitMaxForceFP;
        int32_t sentFP = consumeRadialSupply(ox, oy, team, cfg.supplyRadius + 2, static_cast<int32_t>(req64), true);
        if (sentFP <= 0) return false;

        spendTreasury(team, supplyCost);
        u.troopsFP = sentFP;
        spawnMobileUnit(u);
        rebuildExportBuffers();
        return true;
    }

    bool cmdBuildRoad(int x, int y, int teamId) {
        if (!inBounds(x, y)) return false;
        int idx = index(x, y);
        if (currentGrid[idx].terrain != TERRAIN_N) return false;
        if (!spendTreasury(static_cast<uint16_t>(teamId), COST_BUILD_ROAD)) return false;
        currentGrid[idx].terrain = TERRAIN_T;
        currentGrid[idx].clearTransitData();
        topologyDirty = true; updateCellVisual(idx); rebuildActiveSet(); ++renderVersion;
        return true;
    }

    bool cmdFortifyCell(int x, int y, int teamId) {
        if (!inBounds(x, y)) return false;
        int idx = index(x, y);
        Cell& c = currentGrid[idx];
        if (c.terrain != TERRAIN_H || c.col.teamId != static_cast<uint16_t>(teamId)) return false;
        if (!spendTreasury(static_cast<uint16_t>(teamId), COST_FORTIFY)) return false;
        c.terrain = TERRAIN_F;
        updateCellVisual(idx); ++renderVersion;
        return true;
    }

    bool cmdBuildAA(int x, int y, int teamId) {
        if (!inBounds(x, y)) return false;
        int idx = index(x, y);
        Cell& c = currentGrid[idx];
        if (!c.isColonizableTerrain(rules) || c.col.teamId != static_cast<uint16_t>(teamId) || c.col.structureType == STRUCT_AA) return false;
        if (!spendTreasury(static_cast<uint16_t>(teamId), COST_BUILD_AA)) return false;
        c.col.structureType = STRUCT_AA; c.col.structureCooldown = 0;
        topologyDirty = true; updateCellVisual(idx); ++renderVersion;
        return true;
    }

    bool cmdScorchedEarth(int x, int y, int teamId) {
        if (!inBounds(x, y)) return false;
        int idx = index(x, y);
        Cell& c = currentGrid[idx];
        if (!c.isColonizableTerrain(rules) || c.col.teamId != static_cast<uint16_t>(teamId)) return false;
        if (!spendTreasury(static_cast<uint16_t>(teamId), COST_SCORCH)) return false;

        c.terrain = TERRAIN_H; c.clearColonizedData(); c.growthFactor = 24;
        updateCellVisual(idx);
        for (int k = 0; k < 12; ++k) {
            int nx = x + DX2[k], ny = y + DY2[k]; if (!inBounds(nx, ny)) continue;
            Cell& nb = currentGrid[index(nx, ny)];
            if (nb.isColonizableTerrain(rules) && nb.col.teamId != 0 && nb.col.teamId != static_cast<uint16_t>(teamId)) {
                nb.col.disorgTimer = 10; nb.col.entrenchTicks = 0; updateCellVisual(index(nx, ny));
            }
        }
        topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); ++renderVersion;
        return true;
    }

    void computeCityCandidatesForTeam(int teamId) {
        cityCandBuf.clear();
        if (topologyDirty) computeTopologyAndTelemetry();
        for (int n = 1; n <= totalNations; ++n) {
            if (nationTeams[n] != static_cast<uint16_t>(teamId)) continue;
            nationCellMembers.clear();
            for (int i = 0; i < width * height; ++i) if (currentGrid[i].nationId == n) nationCellMembers.pushBack(i);
            collectCityCandidatesInNation(n, static_cast<uint16_t>(teamId), nationSizes[n], nationTroopsFP[n], &cityCandBuf);
        }
    }

    bool cmdFoundCityAt(int x, int y, int teamId) {
        if (!inBounds(x, y)) return false;
        computeCityCandidatesForTeam(teamId);
        bool valid = false;
        for (int i = 0; i < cityCandBuf.size(); i += 2) if (cityCandBuf[i] == x && cityCandBuf[i + 1] == y) { valid = true; break; }
        if (!valid) return false;
        if (!spendTreasury(static_cast<uint16_t>(teamId), COST_FOUND_CITY)) return false;

        int idx = index(x, y);
        currentGrid[idx].terrain = TERRAIN_C; currentGrid[idx].col.cityCollapseTimer = 0;
        topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateCellVisual(idx); ++renderVersion;
        return true;
    }

    bool cmdQueueProduction(int cx, int cy, int unitType, int tx, int ty) {
        if (!inBounds(cx, cy) || !inBounds(tx, ty)) return false;
        int cIdx = index(cx, cy);
        const Cell& city = currentGrid[cIdx];
        if (city.terrain != TERRAIN_C || city.col.teamId == 0 || isCityInProduction(cIdx)) return false;

        bool isAir = (unitType == UNIT_PLANE || unitType == UNIT_BOMB || unitType == UNIT_BOMB_PLUS);
        if (isAir && (absInt(cx - tx) + absInt(cy - ty) > rules.planeMaxRange)) return false;

        int baseTicks = 20, econCost = 50;
        int32_t troopCost = FP_ONE * 4;
        if (unitType == UNIT_TANK)           { baseTicks = 24; econCost = 65;  troopCost = FP_ONE * 6; }
        else if (unitType == UNIT_PLANE)     { baseTicks = 22; econCost = 55;  troopCost = FP_ONE * 5; }
        else if (unitType == UNIT_BOMB)      { baseTicks = 34; econCost = 90;  troopCost = FP_ONE * 6; }
        else if (unitType == UNIT_BOMB_PLUS) { baseTicks = 50; econCost = 140; troopCost = FP_ONE * 8; }
        else if (unitType == UNIT_ARTILLERY) { baseTicks = 28; econCost = 75;  troopCost = FP_ONE * 5; }
        else if (unitType == UNIT_ENGINEER)  { baseTicks = 18; econCost = 40;  troopCost = FP_ONE * 3; }

        if (gameMode == MODE_CAMPAIGN && teamTreasuryFP[city.col.teamId] < (static_cast<int64_t>(econCost) << FP_SHIFT)) return false;
        if (consumeRadialSupply(cx, cy, city.col.teamId, 4, troopCost, true) < (troopCost >> 1)) return false;
        spendTreasury(city.col.teamId, econCost);

        const TeamConfig& cfg = getConfigSafe(city.col.teamId);
        int effTicks = static_cast<int>((static_cast<int64_t>(baseTicks) << FP_SHIFT) / (cfg.prodSpeedMultFP > 256 ? cfg.prodSpeedMultFP : 256));
        if (effTicks < 6) effTicks = 6;

        CityProductionSlot slot;
        slot.cellIdx = cIdx; slot.teamId = city.col.teamId; slot.unitType = static_cast<uint8_t>(unitType);
        slot.targetX = tx; slot.targetY = ty; slot.payloadTroopsFP = troopCost;
        slot.ticksRemaining = effTicks; slot.totalTicks = effTicks;
        slot.blockedByWar = hasEnemyWithinRadius(cx, cy, city.col.teamId, rules.cityWarBlockRadius) ? 1 : 0;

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

    int getUpgradeCost(int statIdx) const {
        if (statIdx < 0 || statIdx >= 6) return 9999;
        int lvl = playerUpgrades[statIdx];
        if (lvl >= MAX_UPGRADE_LEVEL) return 0;
        return 100 + lvl * 120;
    }

    bool cmdBuyUpgrade(int statIdx) {
        if (statIdx < 0 || statIdx >= 6 || playerUpgrades[statIdx] >= MAX_UPGRADE_LEVEL) return false;
        int cost = getUpgradeCost(statIdx);
        if (!spendTreasury(static_cast<uint16_t>(playerTeamId), cost)) return false;
        playerUpgrades[statIdx] += 1;
        applyPlayerUpgradesToTeam(static_cast<uint16_t>(playerTeamId));
        return true;
    }

    void applyCampaignUpgrade(int statIdx) {
        if (statIdx >= 0 && statIdx < 6 && playerUpgrades[statIdx] < MAX_UPGRADE_LEVEL) {
            playerUpgrades[statIdx] += 1;
        }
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
        if (recordUndo && gameMode == MODE_SANDBOX) historyTree.beginTransaction(1);
        for (int s = 0; s < steps; ++s) executeSingleTick(recordUndo && gameMode == MODE_SANDBOX);
        if (recordUndo && gameMode == MODE_SANDBOX) historyTree.commitTransaction(currentTick);
    }

    void beginEditTransaction() { historyTree.beginTransaction(2); }
    void commitEditTransaction() { historyTree.commitTransaction(currentTick); topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); }
    bool undo() { if (!historyTree.undo(currentGrid, currentTick)) return false; topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); return true; }
    bool redo() { if (!historyTree.redo(currentGrid, currentTick)) return false; topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); return true; }
    bool jumpToHistoryNode(int nodeId) { if (!historyTree.jumpToNode(nodeId, currentGrid, currentTick)) return false; topologyDirty = true; computeTopologyAndTelemetry(); rebuildActiveSet(); updateAllVisuals(); return true; }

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
        if (historyTree.isInTransaction()) historyTree.recordChange(idx, before, c);
        updateCellVisual(idx); ++renderVersion;
    }

    void eraseNationAt(int x, int y) {
        if (!inBounds(x, y)) return;
        int startIdx = index(x, y); uint16_t targetTeam = currentGrid[startIdx].getColonizedTeam(rules); if (targetTeam == 0) return;
        reusableQueue.clear(); Cell before = currentGrid[startIdx]; currentGrid[startIdx].clearColonizedData();
        if (historyTree.isInTransaction()) historyTree.recordChange(startIdx, before, currentGrid[startIdx]);
        reusableQueue.enqueue(startIdx);
        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue(); int cx = curr % width, cy = curr / width;
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d]; if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny);
                if (currentGrid[nIdx].getColonizedTeam(rules) == targetTeam) {
                    Cell nbBefore = currentGrid[nIdx]; currentGrid[nIdx].clearColonizedData();
                    if (historyTree.isInTransaction()) historyTree.recordChange(nIdx, nbBefore, currentGrid[nIdx]);
                    reusableQueue.enqueue(nIdx);
                }
            }
        }
    }

    void floodFill(int startX, int startY, int mode, int teamId, int auxParam) {
        if (!inBounds(startX, startY)) return;
        int startIdx = index(startX, startY); uint8_t refTerrain = currentGrid[startIdx].terrain; uint16_t refTeam = currentGrid[startIdx].getColonizedTeam(rules);
        ++curAuxStamp; uint32_t visMark = curAuxStamp; reusableQueue.clear(); auxStamp[startIdx] = visMark; reusableQueue.enqueue(startIdx);
        while (!reusableQueue.isEmpty()) {
            int curr = reusableQueue.dequeue(); int cx = curr % width, cy = curr / width;
            paintCellRaw(cx, cy, mode, teamId, auxParam);
            for (int d = 0; d < 4; ++d) {
                int nx = cx + DX[d], ny = cy + DY[d]; if (!inBounds(nx, ny)) continue;
                int nIdx = index(nx, ny); if (auxStamp[nIdx] == visMark) continue;
                const Cell& nb = currentGrid[nIdx];
                if (nb.terrain == refTerrain && nb.getColonizedTeam(rules) == refTeam) { auxStamp[nIdx] = visMark; reusableQueue.enqueue(nIdx); }
            }
        }
    }

    void paintLine(int x0, int y0, int x1, int y1, int mode, int teamId, int auxParam) {
        int dx = absInt(x1 - x0), dy = -absInt(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
        while (true) { paintCellRaw(x0, y0, mode, teamId, auxParam); if (x0 == x1 && y0 == y1) break; int e2 = 2 * err; if (e2 >= dy) { err += dy; x0 += sx; } if (e2 <= dx) { err += dx; y0 += sy; } }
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
            if (currentGrid[i].isColonizableTerrain(rules) && currentGrid[i].col.teamId == static_cast<uint16_t>(teamId)) { currentGrid[i].clearColonizedData(); changed = true; }
            else if (!currentGrid[i].isColonizableTerrain(rules)) { for (int d = 0; d < 4; ++d) if (currentGrid[i].tr.team[d] == static_cast<uint16_t>(teamId)) { currentGrid[i].tr.team[d] = 0; currentGrid[i].tr.strengthFP[d] = 0; changed = true; } }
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
    int getActiveCellCount() const { return activeCells.size(); }
    uint32_t getRenderVersion() const { return renderVersion; }
    int getTeamCount() const { return teamConfigs.size() - 1; }
    bool isTeamActive(int teamId) const { return teamId > 0 && teamId < teamConfigs.size() && teamConfigs[teamId].active; }
    int getCampaignLevel() const { return campaignLevel; }
    int getCampaignStatus() const { return campaignStatus; }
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

    int getCellNationSize(int x, int y) const { if (!inBounds(x, y)) return 0; int nId = currentGrid[index(x, y)].nationId; return (nId > 0 && nId < nationSizes.size()) ? nationSizes[nId] : 0; }
    int getCellNationId(int x, int y) const { return inBounds(x, y) ? currentGrid[index(x, y)].nationId : 0; }
    int getCellTroopsFP(int x, int y) const { return inBounds(x, y) ? currentGrid[index(x, y)].getLocalTroopsFP(rules) : 0; }
    int getCellTerrain(int x, int y) const { return inBounds(x, y) ? currentGrid[index(x, y)].terrain : 0; }
    int getCellTeam(int x, int y) const { return inBounds(x, y) ? static_cast<int>(currentGrid[index(x, y)].getColonizedTeam(rules)) : 0; }
    int getCellGrowthFactor(int x, int y) const { return inBounds(x, y) ? currentGrid[index(x, y)].growthFactor : GROWTH_BASE; }
    int getCellFlowDir(int x, int y) const { return inBounds(x, y) ? currentGrid[index(x, y)].getFlowDir() : 0; }
    int getCellCityDist(int x, int y) const { if (!inBounds(x, y)) return CITY_DISCONNECTED; const Cell& c = currentGrid[index(x, y)]; return c.isColonizableTerrain(rules) ? c.col.cityDist : CITY_DISCONNECTED; }
    int getCellEntrench(int x, int y) const { if (!inBounds(x, y)) return 0; const Cell& c = currentGrid[index(x, y)]; return c.isColonizableTerrain(rules) ? c.col.entrenchTicks : 0; }
    int getCellStructure(int x, int y) const { if (!inBounds(x, y)) return 0; const Cell& c = currentGrid[index(x, y)]; return c.isColonizableTerrain(rules) ? c.col.structureType : 0; }
};

} // namespace Engine

#endif // SIMULATION_ENGINE_HPP
