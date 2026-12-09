#ifndef SIMULATION_ENGINE_HPP
#define SIMULATION_ENGINE_HPP

#include "../core/LinearADTs.hpp"
#include "../core/HistoryTree.hpp"
#include <cstdint>
#include <cstring>

namespace Engine {

static constexpr int32_t FP_ONE = 1024;
static constexpr int32_t P_MAX = 10240;         // 10.00 unidades base
static constexpr int32_t R_MIN = 512;           // 0.50 guarnicion residual
static constexpr int32_t TAU_MAX = 512;         // 50% transferencia maxima por ciclo
static constexpr int32_t P_UMBRAL = 1536;       // 15% umbral de retaguardia vulnerable
static constexpr int32_t EMPTY_AREA = 36;       // Inicio de vaciado interior
static constexpr int32_t INNER_FLOOR = 2048;    // 20% suelo de equilibrio interior
static constexpr int32_t MAX_ENTRENCH = 300;    // 30s a 10 Hz
static constexpr int32_t CAMP_BONUS = 1126;     // +10% ventaja en Campana
static constexpr int MAX_NATIONS = 10;          // 0 = neutral, 1 = jugador, 2..9 = IA

enum Terrain : uint8_t {
    T_SEA = 0,
    T_PLAINS = 1,
    T_FERTILE = 2,
    T_MOUNTAIN = 3,
    T_DEPOSIT = 4,
    T_SWAMP = 5,
    T_COAST = 6,
    T_CITY = 7,
    T_BASTION = 8
};

enum Posture : uint8_t {
    POS_EXPANSION = 0,
    POS_CONCENTRATION = 1,
    POS_ASSAULT = 2
};

enum Archetype : uint8_t {
    ARCH_PLAYER = 0,
    ARCH_HEGEMON = 1,
    ARCH_SPEARHEAD = 2,
    ARCH_CORSAIR = 3
};

enum Decree : int8_t {
    DEC_NONE = -1,
    DEC_SPEARHEAD = 0,      // Punta de Lanza
    DEC_SIEGE_MEM = 1,      // Memoria de Asedio
    DEC_AGRARIAN = 2,       // Hegemonia Agraria
    DEC_STONE_BASTION = 3,  // Bastion de Piedra
    DEC_FLANK_CORSAIR = 4,  // Corsarios de Flanco
    DEC_SHOCK_LOG = 5,      // Logistica de Choque
    DEC_WAR_ECON = 6,       // Economia de Guerra
    DEC_SCORCHED = 7        // Tierra Arrasada Doctrinal
};

inline int32_t fpMul(int32_t a, int32_t b) {
    return static_cast<int32_t>((static_cast<int64_t>(a) * static_cast<int64_t>(b)) >> 10);
}

inline int32_t fpDiv(int32_t a, int32_t b) {
    if (b == 0) return 0;
    return static_cast<int32_t>((static_cast<int64_t>(a) << 10) / static_cast<int64_t>(b));
}

inline int32_t clampI32(int32_t v, int32_t lo, int32_t hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int32_t absI32(int32_t v) { return v < 0 ? -v : v; }

struct SplitMix64 {
    uint64_t state;
    explicit SplitMix64(uint64_t seed = 1) : state(seed) {}
    uint64_t next() {
        uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }
    int32_t nextFP() { return static_cast<int32_t>(next() & 1023ULL); }
    int32_t nextRange(int32_t lo, int32_t hi) {
        if (hi <= lo) return lo;
        return lo + static_cast<int32_t>(next() % static_cast<uint64_t>(hi - lo + 1));
    }
};

// Transformacion determinista a distribucion en forma de U en punto fijo
inline int32_t uExtFP(int32_t u) {
    u = clampI32(u, 0, FP_ONE);
    if (u < 512) {
        int32_t t = u << 1;
        return fpMul(fpMul(t, t), t) >> 1;
    } else {
        int32_t t = (FP_ONE - u) << 1;
        return FP_ONE - (fpMul(fpMul(t, t), t) >> 1);
    }
}

struct Cell {
    uint8_t terrain;
    uint8_t owner;
    uint8_t elevation;
    uint8_t flags;      // bit0: disconnected, bit1: vulnerable, bit2: bastion_aura
    int32_t pop;
    uint16_t entrench;
    uint16_t beachhead;
    uint16_t rupture;
    uint16_t scorched;

    Cell()
        : terrain(T_SEA), owner(0), elevation(0), flags(0),
          pop(0), entrench(0), beachhead(0), rupture(0), scorched(0) {}

    bool operator==(const Cell& o) const {
        return terrain == o.terrain && owner == o.owner && elevation == o.elevation &&
               flags == o.flags && pop == o.pop && entrench == o.entrench &&
               beachhead == o.beachhead && rupture == o.rupture && scorched == o.scorched;
    }
};
static_assert(sizeof(Cell) == 16, "Cell debe empaquetarse en 16 bytes");

struct QueuedOrder {
    int32_t type;   // 1 = Incursion, 2 = Fortify, 3 = Scorched
    int32_t x;
    int32_t y;
    QueuedOrder() : type(0), x(0), y(0) {}
    QueuedOrder(int32_t t, int32_t cx, int32_t cy) : type(t), x(cx), y(cy) {}
};

struct NationState {
    bool active;
    uint8_t archetype;
    uint8_t posture;
    uint8_t controlMode; // 0 = Punto (Foco), 1 = Vector de Empuje
    int32_t focusX;
    int32_t focusY;
    int32_t vecE, vecW, vecS, vecN; // Pesos cardinales en punto fijo
    bool focusDirty;

    int32_t capital;        // Capital Estrategico en FP
    int32_t capitalIncome;  // Ingreso por segundo en FP
    int32_t veterancy;      // Experiencia permanente en FP
    int32_t upgrades[4];    // 0: Flujo, 1: Letalidad, 2: Cohesion, 3: Terreno

    int32_t cdIncursion;
    int32_t cdFortify;
    int32_t cdScorch;

    int32_t cellCount;
    int32_t cityCount;
    int32_t totalPop;
    int32_t effOffense;
    int32_t capitalX;
    int32_t capitalY;

    // Retardo doctrinal de IA ante incursiones
    int32_t alertTimer;
    int32_t alertX;
    int32_t alertY;

    uint32_t colorRGBA;
    int8_t decrees[3];

    void reset(uint32_t col, uint8_t arch) {
        active = false;
        archetype = arch;
        posture = POS_EXPANSION;
        controlMode = 0;
        focusX = -1;
        focusY = -1;
        vecE = vecW = vecS = vecN = 0;
        focusDirty = true;
        capital = 60 * FP_ONE;
        capitalIncome = 0;
        veterancy = 0;
        for (int i = 0; i < 4; ++i) upgrades[i] = 0;
        cdIncursion = cdFortify = cdScorch = 0;
        cellCount = cityCount = totalPop = 0;
        effOffense = FP_ONE;
        capitalX = capitalY = -1;
        alertTimer = 0;
        alertX = alertY = -1;
        colorRGBA = col;
        decrees[0] = decrees[1] = decrees[2] = DEC_NONE;
    }
};

class SimulationWorld {
private:
    int width, height;
    int tick;
    int gameMode;       // 0=Menu/Idle, 1=Campaign, 2=Survival, 3=SandboxEdit, 4=SandboxPlay, 5=Tutorial
    int campaignLevel;
    int gameStatus;     // 0=Jugando, 1=Victoria, 2=Derrota
    uint32_t activeSeed;
    int survivalLevel;
    int doubleVetChallenge;

    Core::DynamicArray<Cell> grid;
    Core::DynamicArray<Cell> sandboxBackup;
    int sandboxBackupW, sandboxBackupH;

    // Arreglos paralelos de simulacion (doble bufer)
    Core::DynamicArray<int32_t> incoming;     // [idx * MAX_NATIONS + n]
    Core::DynamicArray<int32_t> remainPop;
    Core::DynamicArray<int16_t> potFields;    // [n * w * h + idx]
    Core::DynamicArray<int32_t> bfsDist;
    Core::DynamicArray<uint8_t> visited;

    // Particionamiento espacial 16x16 con activeBits
    int blocksX, blocksY;
    Core::DynamicArray<uint8_t> blockActive;
    Core::DynamicArray<uint8_t> nextBlockActive;

    // Buferes de salida hacia JS/Canvas
    Core::DynamicArray<uint32_t> pixelBuffer;
    Core::DynamicArray<uint32_t> metaBuffer;
    Core::DynamicArray<int32_t> popBuffer;
    Core::DynamicArray<int32_t> queuedOrdersExport;
    Core::DynamicArray<int32_t> reconExport;
    Core::DynamicArray<int32_t> rleExport;

    NationState nations[MAX_NATIONS];
    Core::CircularQueue<QueuedOrder> playerQueue;
    Core::CircularQueue<int> bfsQueue;
    Core::HistoryTree<Cell> history;

    static constexpr uint32_t PALETTE[MAX_NATIONS] = {
        0xFF333333, // 0 neutral
        0xFFEB9B34, // 1 jugador (azul cobalto en ABGR: R=52, G=155, B=235)
        0xFF4B4BE0, // 2 rojo carmesi
        0xFF52B84A, // 3 verde esmeralda
        0xFF30B8E8, // 4 ambar dorado
        0xFFD65CA3, // 5 violeta
        0xFFB8A62E, // 6 turquesa
        0xFF3878E8, // 7 naranja
        0xFF8C78E0, // 8 coral
        0xFF88CC70  // 9 menta
    };

    inline int idx(int x, int y) const { return y * width + x; }
    inline bool inBounds(int x, int y) const { return x >= 0 && x < width && y >= 0 && y < height; }

    bool hasDecree(int n, int8_t dec) const {
        for (int i = 0; i < 3; ++i) if (nations[n].decrees[i] == dec) return true;
        return false;
    }

    int32_t getTerrainFriction(uint8_t t) const {
        switch (t) {
            case T_FERTILE:  return 1024;
            case T_PLAINS:   return 768;
            case T_COAST:    return 768;
            case T_DEPOSIT:  return 768;
            case T_CITY:     return 896;
            case T_BASTION:  return 640;
            case T_SWAMP:    return 384;
            case T_MOUNTAIN: return 256;
            default:         return 0;
        }
    }

    int32_t getTerrainDef(uint8_t t, int n) const {
        int32_t base = 1024;
        switch (t) {
            case T_FERTILE:  base = 896; break;
            case T_DEPOSIT:  base = 768; break;
            case T_MOUNTAIN: base = 1536; break;
            case T_CITY:     base = 1408; break;
            case T_BASTION:  base = 1792; break;
            case T_COAST:    base = 960; break;
            default:         base = 1024; break;
        }
        if (n > 0) {
            if ((t == T_MOUNTAIN || t == T_CITY) && hasDecree(n, DEC_STONE_BASTION)) base += 410;
            if (t == T_COAST && hasDecree(n, DEC_FLANK_CORSAIR)) base -= 256;
        }
        return clampI32(base, 256, 3072);
    }

    int32_t getTerrainCap(uint8_t t) const {
        switch (t) {
            case T_CITY:    return P_MAX * 3;
            case T_FERTILE: return (P_MAX * 3) >> 1;
            case T_SWAMP:   return P_MAX >> 1;
            case T_BASTION: return (P_MAX * 5) >> 2;
            default:        return P_MAX;
        }
    }

    int32_t getTerrainRegen(uint8_t t, int n) const {
        int32_t r = 24;
        switch (t) {
            case T_FERTILE:  r = 58; break;
            case T_CITY:     r = 72; break;
            case T_SWAMP:    r = 10; break;
            case T_MOUNTAIN: r = 16; break;
            default:         r = 24; break;
        }
        if (n > 0) {
            int32_t terBonus = FP_ONE + nations[n].upgrades[3] * 180;
            if (t == T_FERTILE) {
                r = fpMul(r, terBonus);
                if (hasDecree(n, DEC_AGRARIAN)) r <<= 1;
            }
            if (t != T_CITY && hasDecree(n, DEC_SIEGE_MEM)) r = (r * 3) >> 2;
            if (gameMode == 1 && n == 1) r = fpMul(r, CAMP_BONUS);
        }
        return r;
    }

    void wakeCellBlock(int x, int y) {
        int bx = x >> 4, by = y >> 4;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int nbx = bx + dx, nby = by + dy;
                if (nbx >= 0 && nbx < blocksX && nby >= 0 && nby < blocksY) {
                    nextBlockActive[nby * blocksX + nbx] = 1;
                }
            }
        }
    }

    void wakeAllBlocks() {
        blockActive.fill(1);
        nextBlockActive.fill(1);
    }

    void resizeWorld(int w, int h) {
        width = clampI32(w, 24, 160);
        height = clampI32(h, 24, 160);
        int total = width * height;
        grid.resize(total, Cell());
        incoming.resize(total * MAX_NATIONS, 0);
        remainPop.resize(total, 0);
        potFields.resize(total * MAX_NATIONS, 30000);
        bfsDist.resize(total, -1);
        visited.resize(total, 0);

        blocksX = (width + 15) >> 4;
        blocksY = (height + 15) >> 4;
        blockActive.resize(blocksX * blocksY, 1);
        nextBlockActive.resize(blocksX * blocksY, 1);

        pixelBuffer.resize(total, 0xFF1A222E);
        metaBuffer.resize(total, 0);
        popBuffer.resize(total, 0);
        queuedOrdersExport.resize(16, 0);
        reconExport.resize(24, 0);

        for (int n = 0; n < MAX_NATIONS; ++n) {
            nations[n].reset(PALETTE[n], n == 1 ? ARCH_PLAYER : ARCH_HEGEMON);
        }
        playerQueue.clear();
        tick = 0;
        gameStatus = 0;
        history.reset(total, 0);
    }

    void recomputePotentialField(int n) {
        int total = width * height;
        int16_t* pf = potFields.rawData() + n * total;
        for (int i = 0; i < total; ++i) pf[i] = 30000;
        if (!inBounds(nations[n].focusX, nations[n].focusY)) {
            nations[n].focusDirty = false;
            return;
        }
        bfsQueue.clear();
        int start = idx(nations[n].focusX, nations[n].focusY);
        pf[start] = 0;
        bfsQueue.enqueue(start);

        const int dx[4] = {1, -1, 0, 0};
        const int dy[4] = {0, 0, 1, -1};
        while (!bfsQueue.isEmpty()) {
            int cur = bfsQueue.dequeue();
            int cx = cur % width;
            int cy = cur / width;
            int16_t nd = static_cast<int16_t>(pf[cur] + 1);
            for (int d = 0; d < 4; ++d) {
                int nx = cx + dx[d], ny = cy + dy[d];
                if (!inBounds(nx, ny)) continue;
                int ni = idx(nx, ny);
                if (grid[ni].terrain == T_SEA) continue;
                if (grid[ni].scorched > 0) continue;
                if (pf[ni] > nd) {
                    pf[ni] = nd;
                    bfsQueue.enqueue(ni);
                }
            }
        }
        nations[n].focusDirty = false;
    }

    void updateNationStatsAndConnectivity() {
        int total = width * height;
        for (int n = 1; n < MAX_NATIONS; ++n) {
            nations[n].cellCount = 0;
            nations[n].cityCount = 0;
            nations[n].totalPop = 0;
            nations[n].capitalIncome = 0;
        }

        // Reiniciar banderas de desconexion y aura de bastion
        for (int i = 0; i < total; ++i) {
            grid[i].flags &= ~((uint8_t)0x07);
            int o = grid[i].owner;
            if (o > 0 && o < MAX_NATIONS) {
                nations[o].cellCount++;
                nations[o].totalPop += grid[i].pop;
                if (grid[i].terrain == T_CITY) nations[o].cityCount++;

                int32_t inc = 5; // 0.05/s base -> 51 FP/10 ticks ~ 5 FP/tick
                int32_t terBonus = FP_ONE + nations[o].upgrades[3] * 180;
                if (grid[i].terrain == T_CITY) inc = 410;
                else if (grid[i].terrain == T_DEPOSIT) {
                    inc = fpMul(256, terBonus);
                    if (hasDecree(o, DEC_WAR_ECON)) inc = fpMul(inc, 1638);
                } else if (grid[i].terrain == T_COAST) inc = 51;
                nations[o].capitalIncome += inc;
            }
        }

        // Aura de bastion adyacente
        const int dx[4] = {1, -1, 0, 0};
        const int dy[4] = {0, 0, 1, -1};
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int i = idx(x, y);
                if (grid[i].terrain == T_BASTION && grid[i].owner > 0) {
                    uint8_t o = grid[i].owner;
                    for (int d = 0; d < 4; ++d) {
                        int nx = x + dx[d], ny = y + dy[d];
                        if (inBounds(nx, ny) && grid[idx(nx, ny)].owner == o) {
                            grid[idx(nx, ny)].flags |= 0x04;
                        }
                    }
                }
            }
        }

        // Conectividad urbana por BFS (componentes conexas con ciudad)
        visited.fill(0);
        bfsQueue.clear();
        for (int i = 0; i < total; ++i) {
            if (grid[i].owner > 0 && grid[i].terrain == T_CITY) {
                visited[i] = 1;
                bfsQueue.enqueue(i);
            }
        }
        while (!bfsQueue.isEmpty()) {
            int cur = bfsQueue.dequeue();
            uint8_t o = grid[cur].owner;
            int cx = cur % width, cy = cur / width;
            for (int d = 0; d < 4; ++d) {
                int nx = cx + dx[d], ny = cy + dy[d];
                if (!inBounds(nx, ny)) continue;
                int ni = idx(nx, ny);
                if (!visited[ni] && grid[ni].owner == o) {
                    visited[ni] = 1;
                    bfsQueue.enqueue(ni);
                }
            }
        }

        for (int i = 0; i < total; ++i) {
            uint8_t o = grid[i].owner;
            if (o > 0) {
                if (!visited[i]) grid[i].flags |= 0x01; // Desconectado de ciudad
                int32_t umb = hasDecree(o, DEC_AGRARIAN) ? 820 : P_UMBRAL;
                if (grid[i].pop < umb && grid[i].terrain != T_BASTION) {
                    grid[i].flags |= 0x02; // Retaguardia vulnerable
                }
            }
        }

        // Calcular curva inversa de efectividad ofensiva + Veterania
        for (int n = 1; n < MAX_NATIONS; ++n) {
            if (nations[n].cellCount == 0) {
                nations[n].effOffense = FP_ONE;
                continue;
            }
            int32_t mMax = hasDecree(n, DEC_SPEARHEAD) ? 3328 : 2560;
            int32_t mMin = hasDecree(n, DEC_SPEARHEAD) ? 410 : 512;
            int32_t kEsc = 120;
            int32_t mTam = mMin + ((mMax - mMin) * kEsc) / (kEsc + nations[n].cellCount);

            int32_t vetPts = nations[n].veterancy >> 10;
            int32_t bVet = (1024 * vetPts) / (120 + vetPts);
            int32_t uLet = FP_ONE + nations[n].upgrades[1] * 154;
            nations[n].effOffense = fpMul(mTam, uLet + bVet);
        }
    }

    int32_t getCityAttackEff(int n) const {
        int32_t e = nations[n].effOffense;
        int32_t vetPts = nations[n].veterancy >> 10;
        int32_t bVet = (1024 * vetPts) / (120 + vetPts);
        int32_t siegeBonus = hasDecree(n, DEC_SIEGE_MEM) ? ((bVet * 3) >> 2) : (bVet >> 1);
        return e + fpMul(e, siegeBonus);
    }

    void triggerProvincialCollapse(int cx, int cy, uint8_t oldOwner) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                if (dx * dx + dy * dy > 16) continue;
                int nx = cx + dx, ny = cy + dy;
                if (!inBounds(nx, ny)) continue;
                Cell& c = grid[idx(nx, ny)];
                if (c.owner == oldOwner) {
                    c.pop >>= 1;
                    c.entrench = 0;
                    if (c.rupture < 100) c.rupture = 100;
                    wakeCellBlock(nx, ny);
                }
            }
        }
    }

    void triggerSupplyRupture(int cx, int cy, uint8_t victim, int attacker) {
        int dur = hasDecree(attacker, DEC_FLANK_CORSAIR) ? 200 : 100;
        for (int dy = -3; dy <= 3; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                if (dx * dx + dy * dy > 9) continue;
                int nx = cx + dx, ny = cy + dy;
                if (!inBounds(nx, ny)) continue;
                Cell& c = grid[idx(nx, ny)];
                if (c.owner == victim && c.rupture < dur) {
                    c.rupture = static_cast<uint16_t>(dur);
                    wakeCellBlock(nx, ny);
                }
            }
        }
        // Alertar a la IA con retardo doctrinal proporcional al tamano
        if (victim > 1 && nations[victim].active && nations[victim].alertTimer == 0) {
            int delay = clampI32(10 + nations[victim].cellCount / 12, 10, 35);
            nations[victim].alertTimer = delay;
            nations[victim].alertX = cx;
            nations[victim].alertY = cy;
        }
    }

    bool executeIncursion(int n, int tx, int ty) {
        if (!inBounds(tx, ty)) return false;
        if (nations[n].cdIncursion > 0) return false;
        int32_t cost = 45 * FP_ONE;
        if (nations[n].capital < cost) return false;
        Cell& target = grid[idx(tx, ty)];
        if (target.terrain == T_SEA || target.owner == n || target.scorched > 0) return false;

        // Verificar que destino sea costa o adyacente a frontera / retaguardia alcanzable
        bool validTarget = (target.terrain == T_COAST) || (target.owner > 0 && (target.flags & 0x02));
        if (!validTarget) {
            const int dx[4] = {1, -1, 0, 0};
            const int dy[4] = {0, 0, 1, -1};
            for (int d = 0; d < 4; ++d) {
                int nx = tx + dx[d], ny = ty + dy[d];
                if (inBounds(nx, ny) && grid[idx(nx, ny)].owner == n) validTarget = true;
            }
        }
        if (!validTarget) return false;

        // Buscar zona propia sana con excedente
        int bestSrc = -1;
        int bestScore = -1000000;
        int total = width * height;
        for (int i = 0; i < total; ++i) {
            if (grid[i].owner == n && grid[i].pop > 2560) {
                int sx = i % width, sy = i / width;
                int dist = absI32(sx - tx) + absI32(sy - ty);
                int score = (grid[i].pop >> 4) - dist * 8;
                if (score > bestScore) {
                    bestScore = score;
                    bestSrc = i;
                }
            }
        }
        if (bestSrc < 0) return false;

        // Extraer excedente local (25% de celdas propias en radio 2)
        int sx = bestSrc % width, sy = bestSrc / width;
        int32_t raidMass = 0;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int nx = sx + dx, ny = sy + dy;
                if (!inBounds(nx, ny)) continue;
                Cell& sc = grid[idx(nx, ny)];
                if (sc.owner == n && sc.pop > 1536) {
                    int32_t take = (sc.pop - 1024) >> 2;
                    sc.pop -= take;
                    raidMass += take;
                    wakeCellBlock(nx, ny);
                }
            }
        }
        if (raidMass < 1024) return false;

        nations[n].capital -= cost;
        int baseCD = hasDecree(n, DEC_FLANK_CORSAIR) ? 60 : 120;
        int cityRed = (nations[n].cityCount > 1 ? (nations[n].cityCount - 1) * 10 : 0);
        nations[n].cdIncursion = clampI32(baseCD - cityRed, 40, 120);

        uint8_t oldOwner = target.owner;
        bool wasVuln = (oldOwner > 0) && ((target.flags & 0x02) != 0);
        int32_t atkPow = fpMul(raidMass, target.terrain == T_CITY ? getCityAttackEff(n) : nations[n].effOffense);
        int32_t defMult = fpMul(getTerrainDef(target.terrain, oldOwner),
                                oldOwner > 0 ? (FP_ONE + nations[oldOwner].upgrades[2] * 154) : FP_ONE);
        int32_t defPow = fpMul(target.pop, defMult);
        if (wasVuln) defPow >>= 1;

        if (atkPow > defPow) {
            int32_t res = fpDiv(atkPow - defPow, nations[n].effOffense);
            if (wasVuln && !hasDecree(n, DEC_WAR_ECON)) res += 1536;
            target.owner = static_cast<uint8_t>(n);
            target.pop = clampI32(res, 1024, getTerrainCap(target.terrain));
            target.beachhead = 80;
            target.entrench = 0;
            if (oldOwner > 0) {
                int32_t vetGain = wasVuln ? 2560 : 512;
                if (target.terrain == T_CITY) {
                    vetGain += (hasDecree(n, DEC_SIEGE_MEM) ? 23040 : 15360);
                    if (doubleVetChallenge && n == 1) vetGain <<= 1;
                    triggerProvincialCollapse(tx, ty, oldOwner);
                }
                nations[n].veterancy += vetGain;
                if (wasVuln) triggerSupplyRupture(tx, ty, oldOwner, n);
            }
        } else {
            target.pop = fpDiv(defPow - atkPow, defMult);
        }
        wakeCellBlock(tx, ty);
        return true;
    }

    bool executeFortify(int n, int tx, int ty) {
        if (!inBounds(tx, ty)) return false;
        if (nations[n].cdFortify > 0) return false;
        int32_t cost = 65 * FP_ONE;
        if (nations[n].capital < cost) return false;
        Cell& c = grid[idx(tx, ty)];
        if (c.owner != n || c.terrain == T_CITY || c.terrain == T_BASTION || c.terrain == T_MOUNTAIN) return false;

        int converted = 0;
        const int dx[5] = {0, 1, -1, 0, 0};
        const int dy[5] = {0, 0, 0, 1, -1};
        for (int k = 0; k < 5; ++k) {
            int nx = tx + dx[k], ny = ty + dy[k];
            if (!inBounds(nx, ny)) continue;
            Cell& nc = grid[idx(nx, ny)];
            if (nc.owner == n && (nc.terrain == T_PLAINS || nc.terrain == T_FERTILE || nc.terrain == T_COAST)) {
                nc.terrain = T_BASTION;
                nc.entrench = MAX_ENTRENCH;
                wakeCellBlock(nx, ny);
                converted++;
            }
        }
        if (converted == 0) return false;
        nations[n].capital -= cost;
        nations[n].cdFortify = 180;
        return true;
    }

    bool executeScorch(int n, int tx, int ty) {
        if (!inBounds(tx, ty)) return false;
        if (nations[n].cdScorch > 0) return false;
        int32_t cost = 35 * FP_ONE;
        if (nations[n].capital < cost) return false;
        Cell& c = grid[idx(tx, ty)];
        if (c.owner != n || c.terrain == T_CITY) return false;

        nations[n].capital -= cost;
        nations[n].cdScorch = 150;

        const int dx[5] = {0, 1, -1, 0, 0};
        const int dy[5] = {0, 0, 0, 1, -1};
        for (int k = 0; k < 5; ++k) {
            int nx = tx + dx[k], ny = ty + dy[k];
            if (!inBounds(nx, ny)) continue;
            Cell& nc = grid[idx(nx, ny)];
            if (nc.terrain != T_SEA && nc.terrain != T_CITY) {
                nc.scorched = 180;
                nc.owner = 0;
                nc.pop = 0;
                wakeCellBlock(nx, ny);
            }
        }
        for (int ry = -2; ry <= 2; ++ry) {
            for (int rx = -2; rx <= 2; ++rx) {
                int nx = tx + rx, ny = ty + ry;
                if (!inBounds(nx, ny)) continue;
                Cell& nc = grid[idx(nx, ny)];
                if (nc.owner > 0 && nc.owner != n) {
                    nc.rupture = 90;
                    nc.entrench = 0;
                    wakeCellBlock(nx, ny);
                }
            }
        }
        for (int k = 1; k < MAX_NATIONS; ++k) nations[k].focusDirty = true;
        return true;
    }

    void processPlayerQueue() {
        if (playerQueue.isEmpty()) return;
        QueuedOrder front = playerQueue.dequeue();
        bool ok = false;
        if (front.type == 1) ok = executeIncursion(1, front.x, front.y);
        else if (front.type == 2) ok = executeFortify(1, front.x, front.y);
        else if (front.type == 3) ok = executeScorch(1, front.x, front.y);
        if (!ok) {
            // Reencolar al frente preservando orden
            Core::CircularQueue<QueuedOrder> tmp(4);
            tmp.enqueue(front);
            while (!playerQueue.isEmpty()) tmp.enqueue(playerQueue.dequeue());
            while (!tmp.isEmpty()) playerQueue.enqueue(tmp.dequeue());
        }
    }

    void runAITurn(int n) {
        NationState& ai = nations[n];
        if (!ai.active || ai.cellCount == 0) return;

        // 1. Comprar mejoras permanentes segun arquetipo
        int prefOrder[4] = {0, 1, 2, 3};
        if (ai.archetype == ARCH_HEGEMON) { prefOrder[0] = 3; prefOrder[1] = 2; prefOrder[2] = 0; prefOrder[3] = 1; }
        else if (ai.archetype == ARCH_SPEARHEAD) { prefOrder[0] = 1; prefOrder[1] = 0; prefOrder[2] = 2; prefOrder[3] = 3; }
        else { prefOrder[0] = 0; prefOrder[1] = 1; prefOrder[2] = 3; prefOrder[3] = 2; }

        for (int k = 0; k < 4; ++k) {
            int s = prefOrder[k];
            if (ai.upgrades[s] < 5) {
                int32_t cost = (100 + 80 * ai.upgrades[s]) * FP_ONE;
                if (ai.capital >= cost + 50 * FP_ONE) {
                    ai.capital -= cost;
                    ai.upgrades[s]++;
                    break;
                }
            }
        }

        // 2. Respuesta a alerta de retaguardia
        if (ai.alertTimer > 0) {
            ai.alertTimer -= 10;
            if (ai.alertTimer <= 0) {
                ai.alertTimer = 0;
                if (inBounds(ai.alertX, ai.alertY) && grid[idx(ai.alertX, ai.alertY)].owner != n) {
                    ai.posture = POS_CONCENTRATION;
                    ai.controlMode = 0;
                    ai.focusX = ai.alertX;
                    ai.focusY = ai.alertY;
                    ai.focusDirty = true;
                    return;
                }
            }
        }

        // 3. Evaluacion de objetivos por utilidad determinista
        int bestX = -1, bestY = -1;
        int32_t bestU = -100000000;
        bool bestIsCityOrBreach = false;
        int vulnTargetX = -1, vulnTargetY = -1;

        int step = 2; // Muestreo determinista rapido + todas las ciudades
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                Cell& c = grid[idx(x, y)];
                if (c.terrain == T_SEA || c.owner == n || c.scorched > 0) continue;
                bool isCity = (c.terrain == T_CITY);
                if (!isCity && ((x + y) % step != 0)) continue;

                int32_t val = 100;
                if (isCity) val = (ai.archetype == ARCH_SPEARHEAD) ? 1400 : 850;
                else if (c.terrain == T_FERTILE) val = (ai.archetype == ARCH_HEGEMON) ? 700 : 220;
                else if (c.terrain == T_DEPOSIT) val = (ai.archetype == ARCH_HEGEMON) ? 650 : 300;

                int32_t vuln = (c.owner > 0 && (c.flags & 0x02)) ? 900 : ((P_MAX - c.pop) >> 4);
                if (ai.archetype == ARCH_CORSAIR && (c.flags & 0x02)) {
                    vuln += 800;
                    if (vulnTargetX < 0) { vulnTargetX = x; vulnTargetY = y; }
                }
                int32_t dist = absI32(x - ai.capitalX) + absI32(y - ai.capitalY);
                int32_t def = getTerrainDef(c.terrain, c.owner) >> 2;
                int32_t u = val + vuln - dist * 16 - def;

                if (u > bestU) {
                    bestU = u;
                    bestX = x;
                    bestY = y;
                    bestIsCityOrBreach = isCity || ((c.flags & 0x02) != 0);
                }
            }
        }

        if (bestX >= 0) {
            if (ai.archetype == ARCH_HEGEMON && !bestIsCityOrBreach && ai.cellCount < 140) {
                setNationVector(n, ai.capitalX, ai.capitalY, bestX, bestY);
                ai.posture = POS_EXPANSION;
            } else {
                ai.controlMode = 0;
                if (ai.focusX != bestX || ai.focusY != bestY) {
                    ai.focusX = bestX;
                    ai.focusY = bestY;
                    ai.focusDirty = true;
                }
                int32_t avgPop = ai.totalPop / (ai.cellCount > 0 ? ai.cellCount : 1);
                if (ai.archetype == ARCH_HEGEMON && ai.cellCount >= 120) ai.posture = POS_CONCENTRATION;
                else if (avgPop > 4600) ai.posture = POS_ASSAULT;
                else ai.posture = (ai.archetype == ARCH_SPEARHEAD) ? POS_CONCENTRATION : POS_EXPANSION;
            }
        }

        // 4. Uso proactivo de intervenciones
        if (vulnTargetX >= 0 && ai.cdIncursion == 0 && ai.capital >= 55 * FP_ONE) {
            executeIncursion(n, vulnTargetX, vulnTargetY);
        } else if (ai.archetype == ARCH_SPEARHEAD && bestIsCityOrBreach && ai.cdIncursion == 0 && ai.capital >= 55 * FP_ONE) {
            executeIncursion(n, bestX, bestY);
        } else if (ai.archetype == ARCH_HEGEMON && ai.cdFortify == 0 && ai.capital >= 110 * FP_ONE) {
            // Buscar frontera con enemigo para fortificar
            const int dx[4] = {1, -1, 0, 0};
            const int dy[4] = {0, 0, 1, -1};
            for (int i = 0; i < width * height; i += 3) {
                if (grid[i].owner == n && grid[i].terrain == T_PLAINS) {
                    int x = i % width, y = i / width;
                    for (int d = 0; d < 4; ++d) {
                        int nx = x + dx[d], ny = y + dy[d];
                        if (inBounds(nx, ny) && grid[idx(nx, ny)].owner > 0 && grid[idx(nx, ny)].owner != n) {
                            if (executeFortify(n, x, y)) return;
                        }
                    }
                }
            }
        }
    }

    void stepSimulationOnce() {
        tick++;
        int total = width * height;

        // 1. Enfriamientos, ingresos y cola del jugador
        for (int n = 1; n < MAX_NATIONS; ++n) {
            if (!nations[n].active) continue;
            if (nations[n].cdIncursion > 0) nations[n].cdIncursion--;
            if (nations[n].cdFortify > 0) nations[n].cdFortify--;
            if (nations[n].cdScorch > 0) nations[n].cdScorch--;
            int32_t inc = nations[n].capitalIncome / 10;
            if (gameMode == 1 && n == 1) inc = fpMul(inc, CAMP_BONUS);
            nations[n].capital += inc;
            if (nations[n].controlMode == 0 && nations[n].focusDirty) {
                recomputePotentialField(n);
            }
        }
        processPlayerQueue();

        // 2. Turno escalonado de IA
        if (gameMode != 3) {
            for (int n = 2; n < MAX_NATIONS; ++n) {
                if (nations[n].active && (tick % 10 == n % 10)) {
                    runAITurn(n);
                }
            }
        }

        // 3. Limpiar acumuladores de flujo
        std::memset(incoming.rawData(), 0, sizeof(int32_t) * total * MAX_NATIONS);
        nextBlockActive.fill(0);

        const int dx[4] = {1, -1, 0, 0};
        const int dy[4] = {0, 0, 1, -1};

        // 4. Fase de difusion y flujo dirigido (solo bloques activos)
        for (int by = 0; by < blocksY; ++by) {
            for (int bx = 0; bx < blocksX; ++bx) {
                if (!blockActive[by * blocksX + bx]) continue;
                int y0 = by << 4, y1 = (y0 + 16 < height) ? (y0 + 16) : height;
                int x0 = bx << 4, x1 = (x0 + 16 < width) ? (x0 + 16) : width;

                for (int y = y0; y < y1; ++y) {
                    for (int x = x0; x < x1; ++x) {
                        int i = idx(x, y);
                        Cell& c = grid[i];

                        if (c.scorched > 0) {
                            c.scorched--;
                            wakeCellBlock(x, y);
                            remainPop[i] = 0;
                            continue;
                        }
                        if (c.beachhead > 0) { c.beachhead--; wakeCellBlock(x, y); }
                        if (c.rupture > 0) { c.rupture--; wakeCellBlock(x, y); }

                        if (c.owner == 0 || c.terrain == T_SEA) {
                            remainPop[i] = c.pop;
                            continue;
                        }

                        int n = c.owner;
                        // Regeneracion y vaciado interior en naciones grandes
                        int32_t cap = getTerrainCap(c.terrain);
                        int32_t eqTarget = cap;
                        bool isBorder = false;
                        for (int d = 0; d < 4; ++d) {
                            int nx = x + dx[d], ny = y + dy[d];
                            if (inBounds(nx, ny) && grid[idx(nx, ny)].terrain != T_SEA && grid[idx(nx, ny)].owner != n) {
                                isBorder = true;
                                break;
                            }
                        }
                        if (!isBorder && c.terrain != T_CITY && nations[n].cellCount > EMPTY_AREA) {
                            eqTarget = INNER_FLOOR + (cap >> 2);
                        }

                        if (c.rupture == 0 && (c.flags & 0x01) == 0) {
                            int32_t reg = getTerrainRegen(c.terrain, n);
                            if (c.pop < eqTarget) {
                                c.pop += reg;
                                if (c.pop > eqTarget) c.pop = eqTarget;
                            } else if (c.pop > eqTarget && !isBorder) {
                                c.pop -= (reg >> 1);
                            }
                        }

                        if (c.entrench < MAX_ENTRENCH && c.rupture == 0) c.entrench++;

                        // Coeficientes de postura
                        int32_t alpha = 640, beta = 256, gamma = 512;
                        if (nations[n].posture == POS_CONCENTRATION) { alpha = 384; beta = 640; gamma = 384; }
                        else if (nations[n].posture == POS_ASSAULT) { alpha = 192; beta = 896; gamma = 768; }
                        if (hasDecree(n, DEC_SPEARHEAD)) beta += 180;
                        if (hasDecree(n, DEC_STONE_BASTION)) gamma = (gamma * 3) >> 2;
                        if (c.flags & 0x01) gamma >>= 1; // Desconectado avanza lento

                        int32_t uFlujo = FP_ONE + nations[n].upgrades[0] * 128;
                        if (hasDecree(n, DEC_AGRARIAN)) uFlujo = fpMul(uFlujo, 820);

                        int32_t rMin = (hasDecree(n, DEC_SHOCK_LOG) && nations[n].posture == POS_ASSAULT) ? 0 : R_MIN;
                        int32_t tauMax = hasDecree(n, DEC_SHOCK_LOG) ? 665 : TAU_MAX;
                        int32_t budget = c.pop > rMin ? fpMul(c.pop - rMin, tauMax) : 0;

                        if (budget <= 0) {
                            remainPop[i] = c.pop;
                            continue;
                        }

                        int32_t dem[4] = {0, 0, 0, 0};
                        int32_t demTot = 0;
                        const int16_t* pf = potFields.rawData() + n * total;
                        int16_t vCur = pf[i];
                        int32_t vecWeights[4] = {nations[n].vecE, nations[n].vecW, nations[n].vecS, nations[n].vecN};

                        for (int d = 0; d < 4; ++d) {
                            int nx = x + dx[d], ny = y + dy[d];
                            if (!inBounds(nx, ny)) continue;
                            int ni = idx(nx, ny);
                            const Cell& nc = grid[ni];
                            if (nc.terrain == T_SEA || nc.scorched > 0) continue;

                            int32_t dirTerm = 0;
                            if (nations[n].controlMode == 0) {
                                if (pf[ni] < vCur) dirTerm = fpMul(beta, c.pop);
                            } else {
                                if (vecWeights[d] > 0) dirTerm = fpMul(fpMul(beta, c.pop), vecWeights[d]);
                            }

                            int32_t wRaw = 0;
                            if (nc.owner == n) {
                                int32_t diff = c.pop > nc.pop ? (c.pop - nc.pop) : 0;
                                wRaw = fpMul(alpha, diff) + dirTerm;
                            } else {
                                wRaw = fpMul(gamma, c.pop) + dirTerm;
                            }

                            if (wRaw > 0) {
                                int32_t fric = getTerrainFriction(nc.terrain);
                                if (nc.owner == n && hasDecree(n, DEC_SHOCK_LOG)) fric = FP_ONE;
                                // Zona de control de bastion enemigo frena el avance
                                if (nc.owner != n && nc.owner > 0 && nc.terrain == T_BASTION) fric >>= 1;
                                int32_t effSpeed = clampI32(fpMul(fric, uFlujo), 64, FP_ONE);
                                dem[d] = fpMul(wRaw, effSpeed);
                                demTot += dem[d];
                            }
                        }

                        int32_t sentTotal = 0;
                        if (demTot > 0) {
                            for (int d = 0; d < 4; ++d) {
                                if (dem[d] <= 0) continue;
                                int32_t flow = (demTot <= budget) ? dem[d] :
                                    static_cast<int32_t>((static_cast<int64_t>(dem[d]) * budget) / demTot);
                                if (flow > 0) {
                                    int nx = x + dx[d], ny = y + dy[d];
                                    int ni = idx(nx, ny);
                                    // Desgaste en pantanales
                                    int32_t arrival = flow;
                                    if (grid[ni].terrain == T_SWAMP) {
                                        arrival = hasDecree(n, DEC_STONE_BASTION) ? ((flow * 7) >> 3) : ((flow * 3) >> 2);
                                    }
                                    incoming[ni * MAX_NATIONS + n] += arrival;
                                    sentTotal += flow;
                                    wakeCellBlock(nx, ny);
                                }
                            }
                        }
                        remainPop[i] = c.pop - sentTotal;
                        if (sentTotal > 0 || c.pop != eqTarget) wakeCellBlock(x, y);
                    }
                }
            }
        }

        // 5. Fase de resolucion determinista simultanea de combates
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int i = idx(x, y);
                Cell& c = grid[i];
                if (c.terrain == T_SEA || c.scorched > 0) continue;

                int32_t* inc = incoming.rawData() + i * MAX_NATIONS;
                int defId = c.owner;
                int32_t pDef = remainPop[i] + (defId > 0 ? inc[defId] : 0);

                // Comprobar si hay algun atacante
                bool hasHostile = false;
                for (int n = 1; n < MAX_NATIONS; ++n) {
                    if (n != defId && inc[n] > 0) { hasHostile = true; break; }
                }

                if (!hasHostile) {
                    c.pop = clampI32(pDef, 0, getTerrainCap(c.terrain));
                    continue;
                }

                // Calcular poder defensivo efectivo
                int32_t defFactor = getTerrainDef(c.terrain, defId);
                if (defId > 0) {
                    int32_t uDef = FP_ONE + nations[defId].upgrades[2] * 154;
                    int32_t entBonus = FP_ONE + ((c.entrench * 256) / MAX_ENTRENCH);
                    defFactor = fpMul(fpMul(defFactor, uDef), entBonus);
                    if (c.flags & 0x04) defFactor = fpMul(defFactor, 1280); // Aura bastion +25%
                    if (c.flags & 0x01) defFactor >>= 1; // Desconectado
                    if (c.beachhead > 0 && defFactor < 1536) defFactor = 1536;
                }
                bool isRearVuln = (defId > 0) && ((c.flags & 0x02) != 0) && (c.beachhead == 0);
                int32_t sDef = fpMul(pDef, defFactor);
                if (isRearVuln) sDef >>= 1;

                // Margen sobre los dos mayores contendientes (simetria exacta)
                int32_t top1 = (defId > 0) ? sDef : 0;
                int top1Id = (defId > 0) ? defId : 0;
                int32_t top2 = 0;
                bool tieAtTop = false;

                for (int n = 1; n < MAX_NATIONS; ++n) {
                    if (n == defId || inc[n] <= 0) continue;
                    int32_t eff = (c.terrain == T_CITY) ? getCityAttackEff(n) : nations[n].effOffense;
                    int32_t sAtk = fpMul(inc[n], eff);
                    if (sAtk > top1) {
                        top2 = top1;
                        top1 = sAtk;
                        top1Id = n;
                        tieAtTop = false;
                    } else if (sAtk == top1 && sAtk > 0) {
                        top2 = sAtk;
                        tieAtTop = true;
                    } else if (sAtk > top2) {
                        top2 = sAtk;
                    }
                }

                if (tieAtTop || top1 == top2) {
                    if (defId > 0 && sDef == top1) {
                        c.pop = 0;
                    } else {
                        c.owner = 0;
                        c.pop = 0;
                    }
                    c.entrench = 0;
                } else if (top1Id == defId) {
                    int32_t res = fpDiv(top1 - top2, isRearVuln ? (defFactor >> 1) : defFactor);
                    c.pop = clampI32(res, 0, getTerrainCap(c.terrain));
                } else {
                    // Conquista exitosa por top1Id
                    int32_t eff = (c.terrain == T_CITY) ? getCityAttackEff(top1Id) : nations[top1Id].effOffense;
                    int32_t res = fpDiv(top1 - top2, eff);
                    if (defId > 0 && hasDecree(defId, DEC_SCORCHED)) {
                        res = (res * 4) / 5;
                        c.rupture = 40;
                    }
                    if (hasDecree(top1Id, DEC_SCORCHED)) res = (res * 17) / 20;
                    if (isRearVuln && !hasDecree(top1Id, DEC_WAR_ECON)) res += 768;

                    c.owner = static_cast<uint8_t>(top1Id);
                    c.pop = clampI32(res, 128, getTerrainCap(c.terrain));
                    c.entrench = 0;
                    c.beachhead = 0;

                    if (defId > 0) {
                        int32_t vGain = isRearVuln ? 2048 : 256;
                        if (c.terrain == T_CITY) {
                            vGain += (hasDecree(top1Id, DEC_SIEGE_MEM) ? 23040 : 15360);
                            if (doubleVetChallenge && top1Id == 1) vGain <<= 1;
                            triggerProvincialCollapse(x, y, static_cast<uint8_t>(defId));
                        }
                        nations[top1Id].veterancy += vGain;
                        if (isRearVuln) triggerSupplyRupture(x, y, static_cast<uint8_t>(defId), top1Id);
                    }
                }
                wakeCellBlock(x, y);
            }
        }

        // Swap activeBlocks
        for (int b = 0; b < blocksX * blocksY; ++b) blockActive[b] = nextBlockActive[b];

        updateNationStatsAndConnectivity();

        // Verificar victoria / derrota en modos jugables
        if (gameMode == 1 || gameMode == 2 || gameMode == 4 || gameMode == 5) {
            if (nations[1].cellCount == 0) {
                gameStatus = 2;
            } else {
                bool enemyAlive = false;
                for (int n = 2; n < MAX_NATIONS; ++n) {
                    if (nations[n].active && (nations[n].cityCount > 0 || nations[n].cellCount > 8)) {
                        enemyAlive = true;
                        break;
                    }
                }
                if (!enemyAlive) gameStatus = 1;
            }
        }
    }

    int32_t valueNoise2D(int x, int y, uint64_t seed, int scale) const {
        int gx = x / scale, gy = y / scale;
        int fx = ((x % scale) * FP_ONE) / scale;
        int fy = ((y % scale) * FP_ONE) / scale;

        auto hash2 = [&](int ix, int iy) -> int32_t {
            uint64_t h = seed ^ (static_cast<uint64_t>(ix) * 0x9E3779B185EBCA87ULL)
                              ^ (static_cast<uint64_t>(iy) * 0xC2B2AE3D27D4EB4FULL);
            h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
            return static_cast<int32_t>((h >> 24) & 1023ULL);
        };

        int32_t v00 = hash2(gx, gy), v10 = hash2(gx + 1, gy);
        int32_t v01 = hash2(gx, gy + 1), v11 = hash2(gx + 1, gy + 1);
        int32_t i0 = v00 + fpMul(v10 - v00, fx);
        int32_t i1 = v01 + fpMul(v11 - v01, fx);
        return i0 + fpMul(i1 - i0, fy);
    }

    void generateExtremeIsland(uint32_t seed, int levelIdx, int routeVariant, int challengeMode, bool previewOnly) {
        uint64_t mixed = (static_cast<uint64_t>(seed) << 16) ^
                         (static_cast<uint64_t>(levelIdx + 1) * 0x9E3779B97F4A7C15ULL) ^
                         (static_cast<uint64_t>(routeVariant + 1) * 0xBF58476D1CE4E5B9ULL);
        SplitMix64 rng(mixed);

        int w = 64, h = 64;
        if (!previewOnly) resizeWorld(w, h);

        // 1. Perfil extremo por distribucion en U
        int32_t dEsp = 128 + fpMul(uExtFP(rng.nextFP()), 640); // 12.5% a 75%
        int32_t wBio[4]; // 0: Fertile, 1: Mountain, 2: Deposit, 3: Swamp
        int32_t sumW = 0;
        for (int b = 0; b < 4; ++b) {
            int32_t u = uExtFP(rng.nextFP());
            wBio[b] = fpMul(u, u);
            sumW += wBio[b];
        }
        if (routeVariant == 1) { // Abundancia Volatil
            wBio[0] += 700; wBio[2] += 550; wBio[1] >>= 2; wBio[3] >>= 2;
        } else if (routeVariant == 2) { // Fortalezas Naturales
            wBio[1] += 700; wBio[3] += 550; wBio[0] >>= 2; wBio[2] >>= 2;
        }
        sumW = wBio[0] + wBio[1] + wBio[2] + wBio[3];
        if (sumW == 0) { wBio[rng.nextRange(0, 3)] = FP_ONE; sumW = FP_ONE; }

        int numRivals = clampI32(2 + (levelIdx / 2) + (uExtFP(rng.nextFP()) > 512 ? 2 : 0), 2, 6);
        if (routeVariant == 1) numRivals = clampI32(numRivals + 1, 3, 7);
        if (routeVariant == 2) numRivals = clampI32(numRivals - 1, 2, 4);

        uint8_t rivalArch[8];
        for (int r = 0; r < numRivals; ++r) {
            rivalArch[r] = static_cast<uint8_t>(1 + (rng.next() % 3));
        }

        if (previewOnly) {
            reconExport[0] = (dEsp * 100) / FP_ONE;
            for (int b = 0; b < 4; ++b) reconExport[1 + b] = (wBio[b] * 100) / sumW;
            reconExport[5] = numRivals;
            for (int r = 0; r < 8; ++r) reconExport[6 + r] = (r < numRivals) ? rivalArch[r] : 0;
            return;
        }

        // 2. Silueta insular por metabolas + ruido de valor entero
        int numBlobs = rng.nextRange(2, 4);
        int bx[4], by[4], br[4];
        for (int k = 0; k < numBlobs; ++k) {
            bx[k] = rng.nextRange(w / 4, (3 * w) / 4);
            by[k] = rng.nextRange(h / 4, (3 * h) / 4);
            br[k] = rng.nextRange(14, 22);
        }

        uint64_t noiseSeedE = rng.next();
        uint64_t noiseSeedH = rng.next();
        uint64_t noiseSeedD = rng.next();

        Core::DynamicArray<uint8_t> elev(w * h); elev.resize(w * h, 0);
        Core::DynamicArray<uint8_t> hum(w * h); hum.resize(w * h, 0);
        Core::DynamicArray<uint8_t> land(w * h); land.resize(w * h, 0);

        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int32_t field = 0;
                for (int k = 0; k < numBlobs; ++k) {
                    int dx = x - bx[k], dy = y - by[k];
                    int dist2 = dx * dx + dy * dy + 16;
                    field += (br[k] * br[k] * FP_ONE) / dist2;
                }
                int32_t n1 = valueNoise2D(x, y, noiseSeedE, 10);
                int32_t n2 = valueNoise2D(x, y, noiseSeedE ^ 0x55AAULL, 5) >> 1;
                int32_t val = field + (n1 >> 1) + (n2 >> 2);
                // Margen maritimo en bordes
                int edge = x < y ? x : y;
                if (w - 1 - x < edge) edge = w - 1 - x;
                if (h - 1 - y < edge) edge = h - 1 - y;
                if (edge < 4) val -= (4 - edge) * 320;

                int i = idx(x, y);
                elev[i] = static_cast<uint8_t>(clampI32(val >> 3, 0, 255));
                hum[i] = static_cast<uint8_t>(clampI32((valueNoise2D(x, y, noiseSeedH, 12) + (valueNoise2D(x, y, noiseSeedH ^ 0x33, 6) >> 1)) >> 3, 0, 255));
                land[i] = (val > 880) ? 1 : 0;
            }
        }

        // Suavizado celular (2 iteraciones)
        Core::DynamicArray<uint8_t> tmpLand(w * h); tmpLand.resize(w * h, 0);
        for (int it = 0; it < 2; ++it) {
            for (int y = 1; y < h - 1; ++y) {
                for (int x = 1; x < w - 1; ++x) {
                    int cnt = 0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                            if (land[idx(x + dx, y + dy)]) cnt++;
                    tmpLand[idx(x, y)] = (cnt >= 5) ? 1 : 0;
                }
            }
            for (int i = 0; i < w * h; ++i) land[i] = tmpLand[i];
        }

        // Conservar componente conexa de tierra mas grande
        visited.fill(0);
        int bestCompSize = 0;
        Core::DynamicArray<int> bestComp(w * h);
        Core::DynamicArray<int> curComp(w * h);
        const int dx4[4] = {1, -1, 0, 0};
        const int dy4[4] = {0, 0, 1, -1};

        for (int i = 0; i < w * h; ++i) {
            if (!land[i] || visited[i]) continue;
            curComp.clear();
            bfsQueue.clear();
            visited[i] = 1;
            bfsQueue.enqueue(i);
            while (!bfsQueue.isEmpty()) {
                int c = bfsQueue.dequeue();
                curComp.pushBack(c);
                int cx = c % w, cy = c / w;
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + dx4[d], ny = cy + dy4[d];
                    if (inBounds(nx, ny)) {
                        int ni = idx(nx, ny);
                        if (land[ni] && !visited[ni]) { visited[ni] = 1; bfsQueue.enqueue(ni); }
                    }
                }
            }
            if (curComp.size() > bestCompSize) {
                bestCompSize = curComp.size();
                bestComp = curComp;
            }
        }

        for (int i = 0; i < w * h; ++i) {
            grid[i] = Cell();
            grid[i].terrain = T_SEA;
            grid[i].elevation = elev[i];
        }
        for (int k = 0; k < bestComp.size(); ++k) {
            grid[bestComp[k]].terrain = T_PLAINS;
        }

        // Etiquetar costas
        int interiorCount = 0;
        for (int k = 0; k < bestComp.size(); ++k) {
            int i = bestComp[k];
            int cx = i % w, cy = i / w;
            bool adjSea = false;
            for (int d = 0; d < 4; ++d) {
                int nx = cx + dx4[d], ny = cy + dy4[d];
                if (!inBounds(nx, ny) || grid[idx(nx, ny)].terrain == T_SEA) adjSea = true;
            }
            if (adjSea) grid[i].terrain = T_COAST;
            else interiorCount++;
        }

        // 3. Asignacion exacta de biomas por histograma de 256 cubetas
        auto assignByHistogram = [&](uint8_t terrainType, int targetCount, auto scoreFn) {
            if (targetCount <= 0) return;
            int hist[256];
            std::memset(hist, 0, sizeof(hist));
            for (int i = 0; i < w * h; ++i) {
                if (grid[i].terrain == T_PLAINS) hist[scoreFn(i)]++;
            }
            int acc = 0, thresh = 255;
            for (int b = 255; b >= 0; --b) {
                acc += hist[b];
                thresh = b;
                if (acc >= targetCount) break;
            }
            int placed = 0;
            for (int i = 0; i < w * h && placed < targetCount; ++i) {
                if (grid[i].terrain == T_PLAINS && scoreFn(i) > thresh) {
                    grid[i].terrain = terrainType;
                    placed++;
                }
            }
            for (int i = 0; i < w * h && placed < targetCount; ++i) {
                if (grid[i].terrain == T_PLAINS && scoreFn(i) == thresh) {
                    grid[i].terrain = terrainType;
                    placed++;
                }
            }
        };

        int cMtn = static_cast<int>((static_cast<int64_t>(interiorCount) * fpMul(dEsp, wBio[1])) / (FP_ONE * sumW));
        int cSwp = static_cast<int>((static_cast<int64_t>(interiorCount) * fpMul(dEsp, wBio[3])) / (FP_ONE * sumW));
        int cFrt = static_cast<int>((static_cast<int64_t>(interiorCount) * fpMul(dEsp, wBio[0])) / (FP_ONE * sumW));
        int cDep = static_cast<int>((static_cast<int64_t>(interiorCount) * fpMul(dEsp, wBio[2])) / (FP_ONE * sumW));

        assignByHistogram(T_MOUNTAIN, cMtn, [&](int i) -> int { return elev[i]; });
        assignByHistogram(T_SWAMP, cSwp, [&](int i) -> int { return (hum[i] + (255 - elev[i])) >> 1; });
        assignByHistogram(T_FERTILE, cFrt, [&](int i) -> int { return hum[i]; });
        assignByHistogram(T_DEPOSIT, cDep, [&](int i) -> int {
            return clampI32(valueNoise2D(i % w, i / w, noiseSeedD, 3) >> 2, 0, 255);
        });

        // 4. Desembarco de naciones por muestreo de punto mas lejano
        int totalNations = 1 + numRivals;
        Core::DynamicArray<int> capitals(16);

        // Capital del jugador
        int pStart = bestComp[0];
        if (challengeMode == 2) {
            // Frontera Cercada: centro geometrico
            int bestD = 1000000;
            for (int k = 0; k < bestComp.size(); ++k) {
                int i = bestComp[k];
                int d = absI32((i % w) - w / 2) + absI32((i / w) - h / 2);
                if (d < bestD) { bestD = d; pStart = i; }
            }
        } else {
            pStart = bestComp[rng.nextRange(0, bestComp.size() - 1)];
        }
        capitals.pushBack(pStart);

        // Capitales rivales + ciudades neutrales
        int neutralCities = rng.nextRange(4, 8);
        int totalPoints = totalNations + neutralCities;
        for (int p = 1; p < totalPoints; ++p) {
            bfsDist.fill(-1);
            bfsQueue.clear();
            for (int c = 0; c < capitals.size(); ++c) {
                bfsDist[capitals[c]] = 0;
                bfsQueue.enqueue(capitals[c]);
            }
            int farthest = bestComp[0];
            int maxD = -1;
            while (!bfsQueue.isEmpty()) {
                int cur = bfsQueue.dequeue();
                if (bfsDist[cur] > maxD && grid[cur].terrain != T_MOUNTAIN && grid[cur].terrain != T_SWAMP) {
                    maxD = bfsDist[cur];
                    farthest = cur;
                }
                int cx = cur % w, cy = cur / w;
                for (int d = 0; d < 4; ++d) {
                    int nx = cx + dx4[d], ny = cy + dy4[d];
                    if (inBounds(nx, ny)) {
                        int ni = idx(nx, ny);
                        if (grid[ni].terrain != T_SEA && bfsDist[ni] == -1) {
                            bfsDist[ni] = bfsDist[cur] + 1;
                            bfsQueue.enqueue(ni);
                        }
                    }
                }
            }
            capitals.pushBack(farthest);
        }

        // Sembrar naciones y ciudades
        for (int p = 0; p < capitals.size(); ++p) {
            int ci = capitals[p];
            int cx = ci % w, cy = ci / w;
            grid[ci].terrain = T_CITY;
            if (p < totalNations) {
                int nid = p + 1;
                nations[nid].active = true;
                nations[nid].archetype = (nid == 1) ? ARCH_PLAYER : rivalArch[nid - 2];
                nations[nid].capitalX = cx;
                nations[nid].capitalY = cy;
                nations[nid].focusX = w / 2;
                nations[nid].focusY = h / 2;
                nations[nid].focusDirty = true;

                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx = cx + dx, ny = cy + dy;
                        if (inBounds(nx, ny) && grid[idx(nx, ny)].terrain != T_SEA) {
                            grid[idx(nx, ny)].owner = static_cast<uint8_t>(nid);
                            grid[idx(nx, ny)].pop = (dx == 0 && dy == 0) ? 14000 : 5120;
                        }
                    }
                }
            } else {
                grid[ci].owner = 0;
                grid[ci].pop = 2560;
            }
        }

        // 5. Salvaguarda de conectividad (Bresenham contra anillos montanosos)
        for (int p = 1; p < capitals.size(); ++p) {
            int x0 = capitals[p] % w, y0 = capitals[p] / w;
            int x1 = capitals[0] % w, y1 = capitals[0] / w;
            int dx = absI32(x1 - x0), sx = x0 < x1 ? 1 : -1;
            int dy = -absI32(y1 - y0), sy = y0 < y1 ? 1 : -1;
            int err = dx + dy;
            int mtnRun = 0;
            while (true) {
                if (inBounds(x0, y0) && grid[idx(x0, y0)].terrain == T_MOUNTAIN) {
                    mtnRun++;
                    if (mtnRun > 3) grid[idx(x0, y0)].terrain = T_PLAINS;
                } else mtnRun = 0;
                if (x0 == x1 && y0 == y1) break;
                int e2 = 2 * err;
                if (e2 >= dy) { err += dy; x0 += sx; }
                if (e2 <= dx) { err += dx; y0 += sy; }
            }
        }

        wakeAllBlocks();
        updateNationStatsAndConnectivity();

        // Desafio de Desembarco Tardio: rivales avanzan 100 ciclos
        if (challengeMode == 1) {
            for (int t = 0; t < 100; ++t) {
                nations[1].posture = POS_CONCENTRATION;
                stepSimulationOnce();
            }
            nations[1].posture = POS_EXPANSION;
        }
    }

public:
    SimulationWorld()
        : width(64), height(64), tick(0), gameMode(0), campaignLevel(1),
          gameStatus(0), activeSeed(1337), survivalLevel(1), doubleVetChallenge(0),
          sandboxBackupW(0), sandboxBackupH(0), blocksX(4), blocksY(4),
          playerQueue(8), bfsQueue(1024) {
        loadIdleDemo();
    }

    void loadIdleDemo() {
        gameMode = 0;
        doubleVetChallenge = 0;
        generateExtremeIsland(2026, 2, 0, 0, false);
        nations[1].archetype = ARCH_SPEARHEAD;
    }

    void loadCampaignLevel(int level) {
        gameMode = 1;
        campaignLevel = clampI32(level, 1, 4);
        doubleVetChallenge = 0;
        const uint32_t seeds[4] = {104729, 224737, 350377, 479909};
        const int routes[4] = {1, 2, 0, 0};
        activeSeed = seeds[campaignLevel - 1];
        generateExtremeIsland(activeSeed, campaignLevel, routes[campaignLevel - 1], 0, false);
    }

    void loadSurvivalIsland(uint32_t masterSeed, int levelIdx, int routeVariant, int challengeMode,
                            int inheritedVetFP, int bonusCapFP, int bonusDefLv, int d0, int d1, int d2) {
        gameMode = 2;
        activeSeed = masterSeed;
        survivalLevel = levelIdx;
        doubleVetChallenge = (challengeMode == 2) ? 1 : 0;
        generateExtremeIsland(masterSeed, levelIdx, routeVariant, challengeMode, false);
        nations[1].veterancy = inheritedVetFP;
        nations[1].capital += bonusCapFP;
        nations[1].upgrades[2] = clampI32(bonusDefLv, 0, 5);
        nations[1].decrees[0] = static_cast<int8_t>(d0);
        nations[1].decrees[1] = static_cast<int8_t>(d1);
        nations[1].decrees[2] = static_cast<int8_t>(d2);
        if (challengeMode == 1) nations[1].upgrades[1] = clampI32(nations[1].upgrades[1] + 1, 0, 5);
        updateNationStatsAndConnectivity();
    }

    void previewSurvivalIsland(uint32_t masterSeed, int levelIdx, int routeVariant) {
        generateExtremeIsland(masterSeed, levelIdx, routeVariant, 0, true);
    }

    void loadTutorial() {
        gameMode = 5;
        doubleVetChallenge = 0;
        resizeWorld(48, 36);
        for (int y = 3; y < 33; ++y) {
            for (int x = 3; x < 45; ++x) {
                grid[idx(x, y)].terrain = T_PLAINS;
                grid[idx(x, y)].elevation = 120;
            }
        }
        // Costas y cordillera central con paso abierto
        for (int y = 3; y < 33; ++y) {
            grid[idx(3, y)].terrain = T_COAST;
            grid[idx(44, y)].terrain = T_COAST;
        }
        for (int x = 3; x < 45; ++x) {
            grid[idx(x, 3)].terrain = T_COAST;
            grid[idx(x, 32)].terrain = T_COAST;
        }
        for (int y = 6; y < 30; ++y) {
            if (y < 15 || y > 20) grid[idx(23, y)].terrain = T_MOUNTAIN;
        }
        for (int y = 10; y < 24; ++y)
            for (int x = 10; x < 16; ++x) grid[idx(x, y)].terrain = T_FERTILE;
        grid[idx(18, 17)].terrain = T_DEPOSIT;
        grid[idx(19, 17)].terrain = T_DEPOSIT;

        // Jugador a la izquierda
        nations[1].active = true;
        nations[1].archetype = ARCH_PLAYER;
        nations[1].capitalX = 8; nations[1].capitalY = 18;
        nations[1].focusX = 18; nations[1].focusY = 18;
        nations[1].capital = 120 * FP_ONE;
        grid[idx(8, 18)].terrain = T_CITY;
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                grid[idx(8 + dx, 18 + dy)].owner = 1;
                grid[idx(8 + dx, 18 + dy)].pop = 7000;
            }

        // Rival a la derecha con costa vulnerable
        nations[2].active = true;
        nations[2].archetype = ARCH_HEGEMON;
        nations[2].capitalX = 36; nations[2].capitalY = 18;
        nations[2].focusX = 24; nations[2].focusY = 18;
        grid[idx(36, 18)].terrain = T_CITY;
        for (int y = 10; y < 26; ++y) {
            for (int x = 28; x < 45; ++x) {
                grid[idx(x, y)].owner = 2;
                grid[idx(x, y)].pop = (x > 41) ? 900 : 4200; // Retaguardia costera vulnerable
            }
        }
        wakeAllBlocks();
        updateNationStatsAndConnectivity();
    }

    void loadSandbox(int w, int h) {
        gameMode = 3;
        doubleVetChallenge = 0;
        resizeWorld(w, h);
        for (int y = 4; y < height - 4; ++y)
            for (int x = 4; x < width - 4; ++x) {
                grid[idx(x, y)].terrain = (x == 4 || x == width - 5 || y == 4 || y == height - 5) ? T_COAST : T_PLAINS;
                grid[idx(x, y)].elevation = 110;
            }
        nations[1].active = true; nations[1].capitalX = 10; nations[1].capitalY = height / 2;
        nations[2].active = true; nations[2].archetype = ARCH_SPEARHEAD; nations[2].capitalX = width - 11; nations[2].capitalY = height / 2;
        grid[idx(10, height / 2)].terrain = T_CITY; grid[idx(10, height / 2)].owner = 1; grid[idx(10, height / 2)].pop = 12000;
        grid[idx(width - 11, height / 2)].terrain = T_CITY; grid[idx(width - 11, height / 2)].owner = 2; grid[idx(width - 11, height / 2)].pop = 12000;
        wakeAllBlocks();
        updateNationStatsAndConnectivity();
    }

    void startSandboxPlay() {
        sandboxBackup = grid;
        sandboxBackupW = width;
        sandboxBackupH = height;
        gameMode = 4;
        gameStatus = 0;
        for (int n = 1; n < MAX_NATIONS; ++n) {
            nations[n].capital = 60 * FP_ONE;
            nations[n].veterancy = 0;
            nations[n].cdIncursion = nations[n].cdFortify = nations[n].cdScorch = 0;
            for (int i = 0; i < 4; ++i) nations[n].upgrades[i] = 0;
            nations[n].active = false;
        }
        for (int i = 0; i < width * height; ++i) {
            if (grid[i].owner > 0 && grid[i].owner < MAX_NATIONS) {
                int o = grid[i].owner;
                nations[o].active = true;
                if (grid[i].terrain == T_CITY || nations[o].capitalX < 0) {
                    nations[o].capitalX = i % width;
                    nations[o].capitalY = i / width;
                }
            }
        }
        wakeAllBlocks();
        updateNationStatsAndConnectivity();
    }

    void returnToSandboxEditor() {
        if (sandboxBackupW > 0 && sandboxBackupH > 0) {
            resizeWorld(sandboxBackupW, sandboxBackupH);
            grid = sandboxBackup;
        }
        gameMode = 3;
        gameStatus = 0;
        wakeAllBlocks();
        updateNationStatsAndConnectivity();
    }

    // Controles del jugador
    void setNationFocus(int n, int x, int y) {
        if (n <= 0 || n >= MAX_NATIONS || !inBounds(x, y)) return;
        nations[n].controlMode = 0;
        nations[n].focusX = x;
        nations[n].focusY = y;
        nations[n].focusDirty = true;
        wakeAllBlocks();
    }

    void setNationVector(int n, int x0, int y0, int x1, int y1) {
        if (n <= 0 || n >= MAX_NATIONS) return;
        int32_t dx = x1 - x0;
        int32_t dy = y1 - y0;
        int32_t L = absI32(dx) + absI32(dy);
        if (L == 0) return;
        nations[n].controlMode = 1;
        nations[n].vecE = dx > 0 ? (dx * FP_ONE) / L : 0;
        nations[n].vecW = dx < 0 ? ((-dx) * FP_ONE) / L : 0;
        nations[n].vecS = dy > 0 ? (dy * FP_ONE) / L : 0;
        nations[n].vecN = dy < 0 ? ((-dy) * FP_ONE) / L : 0;
        wakeAllBlocks();
    }

    void setNationPosture(int n, int posture) {
        if (n <= 0 || n >= MAX_NATIONS) return;
        nations[n].posture = static_cast<uint8_t>(clampI32(posture, 0, 2));
        wakeAllBlocks();
    }

    bool cmdBuyUpgrade(int statIdx) {
        if (statIdx < 0 || statIdx >= 4) return false;
        int lv = nations[1].upgrades[statIdx];
        if (lv >= 5) return false;
        int32_t baseCost = 100 + 80 * lv;
        if (hasDecree(1, DEC_WAR_ECON)) baseCost = (baseCost * 85) / 100;
        int32_t cost = baseCost * FP_ONE;
        if (nations[1].capital < cost) return false;
        nations[1].capital -= cost;
        nations[1].upgrades[statIdx]++;
        updateNationStatsAndConnectivity();
        return true;
    }

    int cmdQueueIntervention(int type, int x, int y) {
        if (!inBounds(x, y)) return 0;
        bool ok = false;
        if (type == 1) ok = executeIncursion(1, x, y);
        else if (type == 2) ok = executeFortify(1, x, y);
        else if (type == 3) ok = executeScorch(1, x, y);
        if (ok) return 1;
        if (playerQueue.size() < 2) {
            playerQueue.enqueue(QueuedOrder(type, x, y));
            return 2; // Encolada deterministamente
        }
        return 0;
    }

    void cmdClearQueue() { playerQueue.clear(); }

    // Edicion Sandbox + HistoryTree
    void beginEdit() { history.beginTransaction(2); }
    void commitEdit() { history.commitTransaction(tick); }
    void paintSandbox(int cx, int cy, int radius, int terrain, int owner) {
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > radius * radius) continue;
                int x = cx + dx, y = cy + dy;
                if (!inBounds(x, y)) continue;
                int i = idx(x, y);
                Cell before = grid[i];
                if (terrain >= 0) {
                    grid[i].terrain = static_cast<uint8_t>(terrain);
                    if (terrain == T_SEA) { grid[i].owner = 0; grid[i].pop = 0; }
                }
                if (owner >= 0 && grid[i].terrain != T_SEA) {
                    grid[i].owner = static_cast<uint8_t>(owner);
                    grid[i].pop = (owner > 0) ? (grid[i].terrain == T_CITY ? 12000 : 5120) : 0;
                }
                history.recordChange(i, before, grid[i]);
                wakeCellBlock(x, y);
            }
        }
        updateNationStatsAndConnectivity();
    }
    bool undoEdit() {
        int outT = tick;
        bool ok = history.undo(grid, outT);
        if (ok) { tick = outT; wakeAllBlocks(); updateNationStatsAndConnectivity(); }
        return ok;
    }
    bool redoEdit() {
        int outT = tick;
        bool ok = history.redo(grid, outT);
        if (ok) { tick = outT; wakeAllBlocks(); updateNationStatsAndConnectivity(); }
        return ok;
    }

    void stepBatch(int steps) {
        for (int s = 0; s < steps; ++s) {
            if (gameMode == 0 && gameStatus != 0) loadIdleDemo();
            if (gameMode != 0 && gameMode != 3 && gameStatus != 0) break;
            stepSimulationOnce();
        }
        renderBuffers();
    }

    void renderBuffers() {
        int total = width * height;
        for (int i = 0; i < total; ++i) {
            const Cell& c = grid[i];
            popBuffer[i] = c.pop >> 10;

            uint32_t r = 20, g = 34, b = 52;
            switch (c.terrain) {
                case T_SEA:      r = 18; g = 32; b = 48; break;
                case T_PLAINS:   r = 68; g = 82; b = 68; break;
                case T_FERTILE:  r = 56; g = 110; b = 64; break;
                case T_MOUNTAIN: r = 98; g = 96; b = 104; break;
                case T_DEPOSIT:  r = 122; g = 102; b = 54; break;
                case T_SWAMP:    r = 62; g = 76; b = 56; break;
                case T_COAST:    r = 96; g = 104; b = 84; break;
                case T_CITY:     r = 188; g = 176; b = 136; break;
                case T_BASTION:  r = 130; g = 136; b = 148; break;
            }

            if (c.scorched > 0) {
                r = 46; g = 30; b = 26;
            } else if (c.owner > 0 && c.owner < MAX_NATIONS) {
                uint32_t col = nations[c.owner].colorRGBA;
                uint32_t nr = col & 0xFF;
                uint32_t ng = (col >> 8) & 0xFF;
                uint32_t nb = (col >> 16) & 0xFF;

                // Densidad modula opacidad/luminosidad sobre el terreno
                int32_t cap = getTerrainCap(c.terrain);
                int32_t ratio = clampI32((c.pop * 255) / (cap > 0 ? cap : P_MAX), 55, 245);
                if (c.flags & 0x01) {
                    // Desconectado: desaturar
                    uint32_t avg = (nr + ng + nb) / 3;
                    nr = (nr + avg * 2) / 3;
                    ng = (ng + avg * 2) / 3;
                    nb = (nb + avg * 2) / 3;
                }
                r = (r * (255 - ratio) + nr * ratio) >> 8;
                g = (g * (255 - ratio) + ng * ratio) >> 8;
                b = (b * (255 - ratio) + nb * ratio) >> 8;
            }

            pixelBuffer[i] = 0xFF000000U | (b << 16) | (g << 8) | r;

            // Meta empaquetado para overlays LOD en JS
            uint32_t meta = c.terrain & 0x0F;
            if (c.beachhead > 0) meta |= (1U << 4);
            if (c.rupture > 0) meta |= (1U << 5);
            if (c.flags & 0x02) meta |= (1U << 6); // vulnerable
            if (c.scorched > 0) meta |= (1U << 7);
            if (c.entrench >= 180) meta |= (1U << 8);
            if (c.flags & 0x01) meta |= (1U << 9); // disconnected
            meta |= (static_cast<uint32_t>(c.owner) << 12);
            metaBuffer[i] = meta;
        }
    }

    // Exportacion RLE ligera para guardado en mitad de partida y Sandbox
    int exportRLE() {
        rleExport.clear();
        rleExport.pushBack(width);
        rleExport.pushBack(height);
        rleExport.pushBack(tick);
        int total = width * height;
        int i = 0;
        while (i < total) {
            int32_t packed = (grid[i].terrain & 0xFF) | ((grid[i].owner & 0xFF) << 8) | ((grid[i].pop >> 10) << 16);
            int run = 1;
            while (i + run < total && run < 2048) {
                int32_t nxt = (grid[i + run].terrain & 0xFF) | ((grid[i + run].owner & 0xFF) << 8) | ((grid[i + run].pop >> 10) << 16);
                if (nxt != packed) break;
                run++;
            }
            rleExport.pushBack(run);
            rleExport.pushBack(packed);
            i += run;
        }
        return rleExport.size();
    }

    void importRLE(const int32_t* data, int len) {
        if (len < 5) return;
        int w = data[0], h = data[1], t = data[2];
        resizeWorld(w, h);
        tick = t;
        int total = width * height;
        int pos = 0;
        for (int k = 3; k + 1 < len && pos < total; k += 2) {
            int run = data[k];
            int32_t packed = data[k + 1];
            uint8_t ter = static_cast<uint8_t>(packed & 0xFF);
            uint8_t own = static_cast<uint8_t>((packed >> 8) & 0xFF);
            int32_t pop = (packed >> 16) << 10;
            for (int r = 0; r < run && pos < total; ++r) {
                grid[pos].terrain = ter;
                grid[pos].owner = own;
                grid[pos].pop = pop;
                pos++;
            }
        }
        for (int n = 1; n < MAX_NATIONS; ++n) nations[n].active = false;
        for (int i = 0; i < total; ++i) {
            if (grid[i].owner > 0 && grid[i].owner < MAX_NATIONS) nations[grid[i].owner].active = true;
        }
        wakeAllBlocks();
        updateNationStatsAndConnectivity();
        renderBuffers();
    }

    // Getters para bindings
    int getWidth() const { return width; }
    int getHeight() const { return height; }
    int getTick() const { return tick; }
    int getGameMode() const { return gameMode; }
    int getGameStatus() const { return gameStatus; }
    uint32_t* getPixelPtr() { return pixelBuffer.rawData(); }
    uint32_t* getMetaPtr() { return metaBuffer.rawData(); }
    int32_t* getPopPtr() { return popBuffer.rawData(); }
    int32_t* getReconPtr() { return reconExport.rawData(); }
    int32_t* getRlePtr() { return rleExport.rawData(); }
    int getRleLen() const { return rleExport.size(); }

    int getNationActive(int n) const { return (n >= 0 && n < MAX_NATIONS && nations[n].active) ? 1 : 0; }
    int getNationArchetype(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].archetype : 0; }
    int getNationPosture(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].posture : 0; }
    int getNationControlMode(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].controlMode : 0; }
    int getNationFocusX(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].focusX : -1; }
    int getNationFocusY(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].focusY : -1; }
    int getNationVecX(int n) const { return (n >= 0 && n < MAX_NATIONS) ? (nations[n].vecE - nations[n].vecW) : 0; }
    int getNationVecY(int n) const { return (n >= 0 && n < MAX_NATIONS) ? (nations[n].vecS - nations[n].vecN) : 0; }
    int getNationCells(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].cellCount : 0; }
    int getNationCities(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].cityCount : 0; }
    int getNationCapitalFP(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].capital : 0; }
    int getNationIncomeFP(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].capitalIncome : 0; }
    int getNationVetFP(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].veterancy : 0; }
    int getNationEffOff(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].effOffense : FP_ONE; }
    int getNationUpgrade(int n, int s) const { return (n >= 0 && n < MAX_NATIONS && s >= 0 && s < 4) ? nations[n].upgrades[s] : 0; }
    int getNationCD(int n, int idx) const {
        if (n < 0 || n >= MAX_NATIONS) return 0;
        if (idx == 0) return nations[n].cdIncursion;
        if (idx == 1) return nations[n].cdFortify;
        return nations[n].cdScorch;
    }
    uint32_t getNationColor(int n) const { return (n >= 0 && n < MAX_NATIONS) ? nations[n].colorRGBA : 0xFFFFFFFF; }

    int getQueueExport() {
        queuedOrdersExport.clear();
        Core::CircularQueue<QueuedOrder> tmp(4);
        int cnt = 0;
        while (!playerQueue.isEmpty()) {
            QueuedOrder o = playerQueue.dequeue();
            queuedOrdersExport.pushBack(o.type);
            queuedOrdersExport.pushBack(o.x);
            queuedOrdersExport.pushBack(o.y);
            tmp.enqueue(o);
            cnt++;
        }
        while (!tmp.isEmpty()) playerQueue.enqueue(tmp.dequeue());
        return cnt;
    }
    int32_t* getQueuePtr() { return queuedOrdersExport.rawData(); }

    int getCellTerrain(int x, int y) const { return inBounds(x, y) ? grid[idx(x, y)].terrain : 0; }
    int getCellOwner(int x, int y) const { return inBounds(x, y) ? grid[idx(x, y)].owner : 0; }
    int getCellPopFP(int x, int y) const { return inBounds(x, y) ? grid[idx(x, y)].pop : 0; }
    int getCellFlags(int x, int y) const { return inBounds(x, y) ? grid[idx(x, y)].flags : 0; }
    int getHistoryCount() const { return history.getNodeCount(); }
};

} // namespace Engine

#endif // SIMULATION_ENGINE_HPP
