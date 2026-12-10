/*
 * Archivo: web/app.js
 * Proposito: Renderizador acelerado via ImageData/OffscreenCanvas, arquitectura de interfaz
 *            separada por modo (Menu, Sandbox, Campana, Survival), paletas de acciones
 *            dedicadas, catalogo de compuertas logicas y arbol N-ario interactivo.
 */

const DIR_LABELS = ["Arriba", "Izquierda", "Abajo", "Derecha"];
const TERRAIN_NAMES = [
    "No habitable (N)",
    "Colonizable (H)",
    "Transito (T)",
    "Objetivo (O)",
    "Fertil / Recurso (R)",
    "Fortificada / Bastion (F)",
    "Pantano (S)",
    "Corriente / Diodo (W)",
    "Ciudad / Metropoli (C)",
    "Selva Pantanosa (J)"
];

const UPGRADE_LABELS = [
    "Defensa Doctrinal (+23%)",
    "Eficiencia Ofensiva (-tau fuerte)",
    "Equilibrio Urbano (+1.5 P_eq)",
    "Tope Logistico (+6 W_max)",
    "Expansion Rapida (-Friccion)",
    "Industria Urbana (+29% Vel.)"
];

const TEAM_CONFIG_FIELDS = [
    { key: "tau", id: "cfgTau", idx: 4, type: "float", dec: 3, def: 0.125 },
    { key: "emissionPeriod", id: "cfgPeriod", idx: 5, type: "int", def: 8 },
    { key: "maxArea", id: "cfgMaxArea", idx: 6, type: "int", def: 0 },
    { key: "friction", id: "cfgFriction", idx: 7, type: "float", dec: 4, def: 0.004 },
    { key: "multiDir", id: "cfgMultiDir", idx: 8, type: "bool", def: false },
    { key: "regenRate", id: "cfgRegen", idx: 9, type: "float", dec: 2, def: 0.5 },
    { key: "maxTroops", id: "cfgMaxTroops", idx: 10, type: "float", dec: 1, def: 12 },
    { key: "organic", id: "cfgOrganic", idx: 11, type: "bool", def: true },
    { key: "autoCity", id: "cfgAutoCity", idx: 12, type: "bool", def: true },
    { key: "eqPop", id: "cfgEqPop", idx: 13, type: "float", dec: 1, def: 5.0 },
    { key: "transitMaxW", id: "cfgTransitMaxW", idx: 14, type: "float", dec: 1, def: 16.0 },
    { key: "transitK", id: "cfgTransitK", idx: 15, type: "int", def: 32 },
    { key: "supplyRad", id: "cfgSupplyRad", idx: 16, type: "int", def: 2 },
    { key: "surgeThresh", id: "cfgSurgeThresh", idx: 17, type: "float", dec: 1, def: 8.0 },
    { key: "battleDur", id: "cfgBattleDur", idx: 18, type: "int", def: 3 },
    { key: "battleLeth", id: "cfgBattleLeth", idx: 19, type: "float", dec: 2, def: 0.25 },
    { key: "defMult", id: "cfgDefMult", idx: 20, type: "float", dec: 2, def: 1.0 }
];

const STORAGE_SCENARIOS_KEY = "ca_territorial_scenarios_v4";
const STORAGE_BLUEPRINTS_KEY = "ca_territorial_blueprints_v4";

const offscreenCanvas = document.createElement("canvas");
const offscreenCtx = offscreenCanvas.getContext("2d");
let offscreenImageData = null;
let lastUploadedVersion = -1;
let lastUploadedW = 0;
let lastUploadedH = 0;

let appGameMode = "menu"; // "menu" | "sandbox" | "campaign" | "survival"
let playingFromSandbox = false;
let sandboxBackupSnap = null;
let sandboxTestTeamId = 1;
let currentSurvivalSeed = 2026;
let isRunning = false;
let animFrameId = null;
let lastFrameTime = 0;
let camZoom = 10;
let camPanX = 20;
let camPanY = 20;

let activeTool = "brush";
let campFastForward = false;
let campAction = "directed";
let campSendLevel = 1;
let pendingCityProd = null;
let dashPhase = 0;
let campOriginCell = null;
let campCityPaused = false;

let isPointerDown = false;
let isPanning = false;
let spacePressed = false;
let spaceDragged = false;
let lastEventSeq = 0;
let lastAffordableMask = 0;
let lastPermUpgMask = 0;
let cityPopupWantHangar = true;
let actionRipples = [];
let actionFeedLog = [];
let lastAnimTs = 0;
const ACTION_EVENT_LABELS = ["", "Envio", "Invasion", "Unidad lista", "Ciudad fundada", "Ciudad tomada", "Camino T", "+Mejora", "Tanque destruido", "COLAPSO (100t)", "Rescate Nacional", "Desmovilizacion", "Requisa Nacional"];
const ACTION_EVENT_COLORS = ["#ffffff", "#38bdf8", "#facc15", "#a78bfa", "#4ade80", "#fb923c", "#fde68a", "#34d399", "#ef4444", "#f43f5e", "#22d3ee", "#fbbf24", "#f97316"];
let selectedHangarSlot = -1;
let activeCityPopup = null;
let panStartScreen = { x: 0, y: 0 };
let panStartCam = { x: 0, y: 0 };
let dragStartCell = null;
let lastBrushCell = null;
let hoverCell = null;

let blueprints = [];
let selectedBlueprintIdx = 0;
let blueprintRotation = 0;
let capturedRegion = null;

let telemetryHistory = [];
const MAX_HISTORY_POINTS = 120;
let timelineNodePositions = [];

const canvas = document.getElementById("simCanvas");
const ctx = canvas.getContext("2d");
const minimapCanvas = document.getElementById("minimapCanvas");
const miniCtx = minimapCanvas.getContext("2d");
const telemetryCanvas = document.getElementById("telemetryCanvas");
const telCtx = telemetryCanvas.getContext("2d");
const timelineCanvas = document.getElementById("timelineCanvas");
const timeCtx = timelineCanvas.getContext("2d");

const lblModeBadge = document.getElementById("lblModeBadge");
const lblTick = document.getElementById("lblTick");
const lblNations = document.getElementById("lblNations");
const lblCities = document.getElementById("lblCities");
const lblTacticalCities = document.getElementById("lblTacticalCities");
const lblActive = document.getElementById("lblActive");
const lblDim = document.getElementById("lblDim");
const lblZoom = document.getElementById("lblZoom");
const lblInspector = document.getElementById("lblInspector");
const lblInspectorKeys = document.getElementById("lblInspectorKeys");
const btnPlay = document.getElementById("btnPlay");
const btnTacticalPause = document.getElementById("btnTacticalPause");

function isTacticalMode() {
    return appGameMode === "campaign" || appGameMode === "survival";
}

function getPlayerTeamId() {
    return Module._get_player_team_id ? (Module._get_player_team_id() || 1) : 1;
}

function rgbaIntToHex(rgba) {
    const r = rgba & 255;
    const g = (rgba >>> 8) & 255;
    const b = (rgba >>> 16) & 255;
    return "#" + [r, g, b].map(v => v.toString(16).padStart(2, "0")).join("");
}

function hexToRgb(hex) {
    const clean = hex.replace("#", "");
    return {
        r: parseInt(clean.slice(0, 2), 16) || 0,
        g: parseInt(clean.slice(2, 4), 16) || 0,
        b: parseInt(clean.slice(4, 6), 16) || 0
    };
}

function getTeamHexColor(teamId) {
    return rgbaIntToHex(Module._get_team_color_rgba(teamId) >>> 0);
}

function setAppMode(mode) {
    appGameMode = mode;
    document.body.dataset.mode = mode;
    closeTacticalDrawers();
    campOriginCell = null;
    pendingCityProd = null;
    campCityPaused = false;
    campFastForward = false;
    document.getElementById("cityPauseBanner").classList.remove("visible");

    if (mode === "sandbox") {
        lblModeBadge.textContent = "Sandbox";
        lblInspectorKeys.textContent = "Rueda: Zoom | Espacio+Arrastrar: Mover | Ctrl+Z/Y: Historial | R: Rotar";
    } else if (mode === "campaign" || mode === "survival") {
        lblInspectorKeys.textContent = "Q/W: Postura | 1-5: Acciones | Espacio: Pausa o Arrastrar | Shift: 18 FPS | Clic der./Esc: Cancelar";
    } else {
        lblModeBadge.textContent = "Menu";
    }
}

function setUpgradePanelOpen(open) {
    const dUpg = document.getElementById("drawerUpgrades");
    const bUpg = document.getElementById("btnToggleUpgrades");
    const dStat = document.getElementById("drawerStats");
    const bStat = document.getElementById("btnToggleStats");
    if (open) {
        if (dStat) dStat.classList.add("hidden");
        if (bStat) bStat.classList.remove("drawer-open");
    }
    if (dUpg) dUpg.classList.toggle("collapsed", !open);
    if (bUpg) bUpg.classList.toggle("drawer-open", open);
}

function closeCityPopup() {
    activeCityPopup = null;
    const pop = document.getElementById("cityPopup");
    if (pop) { pop.classList.add("hidden"); pop.dataset.lastHtml = ""; }
}

function positionCityPopup() {
    const pop = document.getElementById("cityPopup");
    if (!pop || !activeCityPopup) return;
    const sx = camPanX + (activeCityPopup.x + 0.5) * camZoom;
    const sy = camPanY + activeCityPopup.y * camZoom;
    const pw = 268;
    const ph = pop.offsetHeight || 220;
    let left = Math.round(sx - pw / 2);
    let top = Math.round(sy - ph - 12);
    if (left < 10) left = 10;
    if (left + pw > canvas.width - 10) left = Math.max(10, canvas.width - pw - 10);
    if (top < 10) top = Math.round(sy + camZoom + 10);
    if (top + ph > canvas.height - 90) top = Math.max(10, canvas.height - ph - 90);
    pop.style.left = `${left}px`;
    pop.style.top = `${top}px`;
}

function renderCityPopup() {
    const pop = document.getElementById("cityPopup");
    if (!pop || !activeCityPopup || !isTacticalMode()) { if (pop) pop.classList.add("hidden"); return; }
    const pTeam = getPlayerTeamId();
    const { x, y } = activeCityPopup;
    if (Module._get_cell_terrain(x, y) !== 8 || Module._get_cell_team(x, y) !== pTeam) {
        closeCityPopup(); return;
    }
    const treas = Module._get_team_treasury(pTeam);
    const hLvl = Module._get_hangar_level ? Module._get_hangar_level() : 0;
    const planeOk = Module._is_unit_researched ? Module._is_unit_researched(pTeam, 2) === 1 : true;
    const artyOk  = Module._is_unit_researched ? Module._is_unit_researched(pTeam, 5) === 1 : true;
    const tankOk  = Module._is_unit_researched ? Module._is_unit_researched(pTeam, 1) === 1 : false;
    const tankCd  = Module._get_tank_cooldown ? Module._get_tank_cooldown(pTeam) : 0;

    let prodInfo = null;
    const pCnt = Module._get_prod_count();
    if (pCnt > 0) {
        const pArr = new Int32Array(Module.HEAP32.buffer, Module._get_prod_ptr(), pCnt * 7);
        for (let i = 0; i < pCnt; i++) {
            if (pArr[i * 7 + 0] === x && pArr[i * 7 + 1] === y) {
                prodInfo = { type: pArr[i * 7 + 3], rem: pArr[i * 7 + 4], tot: pArr[i * 7 + 5], war: pArr[i * 7 + 6] === 1 };
                break;
            }
        }
    }

    const uNames = ["Inf", "Tanque", "Avion", "Bomba", "B+", "Artilleria", "Ing"];
    const citySlots = [];
    if (Module._get_hangar_count && Module._get_hangar_ptr) {
        const hCnt = Module._get_hangar_count();
        if (hCnt > 0) {
            const hArr = new Int32Array(Module.HEAP32.buffer, Module._get_hangar_ptr(), hCnt * 8);
            for (let i = 0; i < hCnt; i++) {
                if (hArr[i * 8 + 2] === x && hArr[i * 8 + 3] === y) {
                    citySlots.push({ slot: hArr[i * 8 + 0], type: hArr[i * 8 + 1], tx: hArr[i * 8 + 4], ty: hArr[i * 8 + 5] });
                }
            }
        }
    }

    const canStore = hLvl > 0 && citySlots.length < hLvl;
    const wantHangar = canStore && cityPopupWantHangar;
    const unitDefs = [
        { type: 2, name: "Avion de Infiltracion", cost: 55, locked: !planeOk, meta: !planeOk ? "Investigar" : "55 sum." },
        { type: 5, name: "Artilleria de Asedio", cost: 75, locked: !artyOk, meta: !artyOk ? "Investigar" : "75 sum." },
        { type: 1, name: "Tanque de Ruptura", cost: 130, locked: !tankOk || tankCd > 0, meta: !tankOk ? "Investigar" : (tankCd > 0 ? `CD ${tankCd}t` : "130 sum.") }
    ];

    let bodyHtml = `<div class="city-popup-head"><span>Ciudad (${x}, ${y})</span><button id="btnCloseCityPop" style="padding:0.1rem 0.4rem;">X</button></div>`;
    if (prodInfo) {
        bodyHtml += `<div style="display:flex; justify-content:space-between; align-items:center; color:${prodInfo.war ? "#f6b8af" : "#d9b46e"};">
            <span>${prodInfo.war ? "Bloqueada (guerra)" : `Fabricando ${uNames[prodInfo.type] || "U"} (${prodInfo.rem}t)`}</span>
            <button id="btnPopCancelProd" class="danger" style="padding:0.15rem 0.45rem; font-size:0.7rem;">Cancelar</button>
        </div>`;
    } else {
        bodyHtml += `<label style="display:flex; align-items:center; gap:5px; margin:0; cursor:pointer; color:${canStore ? "#e7d6b5" : "#8f7e64"};">
            <input type="checkbox" id="chkPopupHangar" ${wantHangar ? "checked" : ""} ${canStore ? "" : "disabled"} style="width:auto; margin:0;">
            ${hLvl === 0 ? "Hangar (Requiere investigacion)" : `Guardar en Hangar (${citySlots.length}/${hLvl})`}
        </label>`;
        for (const u of unitDefs) {
            const afford = !u.locked && treas >= u.cost;
            const cls = u.locked || !afford ? "unaffordable" : "affordable";
            bodyHtml += `<button class="city-popup-unit ${cls}" data-popunit="${u.type}" ${u.locked ? "disabled" : ""}><span>${u.name}</span><span>${u.meta}</span></button>`;
        }
    }

    if (citySlots.length > 0) {
        let readyLocal = 0;
        bodyHtml += `<div style="border-top:1px solid rgba(216, 191, 146, 0.25); padding-top:0.3rem; display:flex; flex-direction:column; gap:3px;">
            <div style="font-size:0.68rem; color:#c4b396; font-weight:600;">HANGAR LOCAL (${citySlots.length}/${hLvl})</div>`;
        for (const s of citySlots) {
            const hasT = s.tx >= 0 && s.ty >= 0;
            if (hasT) readyLocal++;
            bodyHtml += `<div class="city-hangar-row">
                <span>${uNames[s.type] || "U"}${hasT ? ` ->(${s.tx},${s.ty})` : ""}</span>
                <span style="display:flex; gap:3px;">
                    <button class="pop-aim-btn" data-slot="${s.slot}" style="padding:0.12rem 0.38rem; font-size:0.69rem;">${hasT ? "Cambiar" : "Apuntar"}</button>
                    <button class="pop-scrap-btn danger" data-slot="${s.slot}" style="padding:0.12rem 0.35rem; font-size:0.69rem;" title="Desguazar (+50% suministros)">-50%</button>
                </span>
            </div>`;
        }
        if (readyLocal > 0) {
            bodyHtml += `<button id="btnPopLaunchCity" class="primary" style="padding:0.25rem; font-size:0.72rem;">Lanzar de esta ciudad (${readyLocal})</button>`;
        }
        bodyHtml += `</div>`;
    }
    bodyHtml += `<button id="btnPopUseOrigin" style="padding:0.2rem; font-size:0.69rem; color:#c4b396;">Usar ciudad como origen de orden</button>`;

    if (pop.dataset.lastHtml === bodyHtml && !pop.classList.contains("hidden")) {
        positionCityPopup();
        return;
    }
    pop.dataset.lastHtml = bodyHtml;
    pop.innerHTML = bodyHtml;
    pop.classList.remove("hidden");
    positionCityPopup();

    document.getElementById("chkPopupHangar")?.addEventListener("change", (e) => {
        cityPopupWantHangar = !!e.target.checked;
    });
    document.getElementById("btnCloseCityPop")?.addEventListener("click", closeCityPopup);
    document.getElementById("btnPopCancelProd")?.addEventListener("click", () => {
        Module._cmd_cancel_production(x, y);
        renderAll();
    });
    pop.querySelectorAll("[data-popunit]").forEach(btn => {
        btn.addEventListener("click", () => {
            const uType = Number(btn.dataset.popunit);
            const toH = document.getElementById("chkPopupHangar")?.checked;
            if (toH && Module._cmd_queue_hangar_production) {
                const ok = Module._cmd_queue_hangar_production(x, y, uType) === 1;
                document.getElementById("lblCampActionHint").textContent = ok
                    ? "Unidad en produccion hacia el Hangar de esta ciudad."
                    : "No se pudo iniciar la produccion (revise suministros, cupo o investigacion).";
                if (ok) closeCityPopup();
                renderAll();
            } else {
                pendingCityProd = { cx: x, cy: y, unitType: uType };
                campOriginCell = null;
                closeCityPopup();
                document.getElementById("lblCampActionHint").textContent = `Ciudad (${x}, ${y}) lista. Haga clic en el objetivo en el mapa.`;
                renderAll();
            }
        });
    });
    pop.querySelectorAll(".pop-aim-btn").forEach(btn => {
        btn.addEventListener("click", () => {
            selectedHangarSlot = Number(btn.dataset.slot);
            campOriginCell = null;
            closeCityPopup();
            document.getElementById("lblCampActionHint").textContent = "Haga clic en el mapa para fijar el objetivo del vehiculo en Hangar.";
            renderAll();
        });
    });
    pop.querySelectorAll(".pop-scrap-btn").forEach(btn => {
        btn.addEventListener("click", () => {
            if (Module._cmd_scrap_hangar_unit) Module._cmd_scrap_hangar_unit(Number(btn.dataset.slot));
            renderAll();
        });
    });
    document.getElementById("btnPopLaunchCity")?.addEventListener("click", () => {
        if (Module._cmd_launch_city_hangar) {
            const n = Module._cmd_launch_city_hangar(x, y);
            if (n > 0) {
                document.getElementById("lblCampActionHint").textContent = `Lanzadas ${n} unidad(es) desde Ciudad (${x}, ${y}).`;
                closeCityPopup();
                pollActionEvents(0);
                renderAll();
            }
        }
    });
    document.getElementById("btnPopUseOrigin")?.addEventListener("click", () => {
        campOriginCell = { x, y };
        closeCityPopup();
        document.getElementById("lblCampActionHint").textContent = `Origen fijado en Ciudad (${x}, ${y}). Seleccione el destino.`;
        renderAll();
    });
}

function closeTacticalDrawers() {
    closeCityPopup();
    setUpgradePanelOpen(false);
    const dStat = document.getElementById("drawerStats");
    const bStat = document.getElementById("btnToggleStats");
    if (dStat) dStat.classList.add("hidden");
    if (bStat) bStat.classList.remove("drawer-open");
}

function toggleTacticalDrawer(which) {
    const dUpg = document.getElementById("drawerUpgrades");
    const dStat = document.getElementById("drawerStats");
    const bStat = document.getElementById("btnToggleStats");
    if (which === "upgrades") {
        const isClosed = dUpg && dUpg.classList.contains("collapsed");
        setUpgradePanelOpen(isClosed);
        if (isClosed) refreshTacticalHUD();
        return;
    }
    const wasHidden = dStat.classList.contains("hidden");
    closeTacticalDrawers();
    if (wasHidden) {
        dStat.classList.remove("hidden");
        bStat.classList.add("drawer-open");
        refreshTacticalHUD();
    }
}

function parseAsciiBlueprint(name, rows, builtin = true) {
    const h = rows.length;
    const w = rows[0].length;
    const cells = [];
    for (let y = 0; y < h; y++) {
        for (let x = 0; x < w; x++) {
            const ch = rows[y][x];
            let terrain = 0, teamId = 0, troopsFP = 0, growth = 64, flowDir = 3;
            if (ch === "H") terrain = 1;
            else if (ch === "T") terrain = 2;
            else if (ch === "O") terrain = 3;
            else if (ch === "R") { terrain = 4; growth = 112; }
            else if (ch === "F") terrain = 5;
            else if (ch === "S") terrain = 6;
            else if (ch === "C") { terrain = 8; teamId = 1; troopsFP = 4096; }
            else if (ch === ">") { terrain = 7; flowDir = 3; }
            else if (ch === "<") { terrain = 7; flowDir = 1; }
            else if (ch === "^") { terrain = 7; flowDir = 0; }
            else if (ch === "v") { terrain = 7; flowDir = 2; }
            else if (ch === "A") { terrain = 1; teamId = 1; troopsFP = 1024; }
            else if (ch === "B") { terrain = 1; teamId = 2; troopsFP = 1024; }
            cells.push({ dx: x, dy: y, terrain, teamId, troopsFP, growth, flowDir });
        }
    }
    return { name, width: w, height: h, cells, builtin };
}

function initBlueprints() {
    const defaults = [
        parseAsciiBlueprint("Compuerta XOR (9x9)", [
            "AHHNNNNNN",
            "AHHTTNNNN",
            "AHHNTNNNN",
            "NNNNTNNNN",
            "NNNHTTTON",
            "NNNNTNNNN",
            "BHHNTNNNN",
            "BHHTTNNNN",
            "BHHNNNNNN"
        ]),
        parseAsciiBlueprint("Compuerta OR — Equipo A (9x9)", [
            "AHHNNNNNN",
            "AHHTTNNNN",
            "AHHNTNNNN",
            "NNNNTNNNN",
            "NNNNHTTON",
            "NNNNTNNNN",
            "AHHNTNNNN",
            "AHHTTNNNN",
            "AHHNNNNNN"
        ]),
        parseAsciiBlueprint("Compuerta AND — Equipo A (10x11)", [
            "AHHNNNNNNN",
            "AHHTTNNNNN",
            "AHHNTNNNNN",
            "NNNNTNNNNN",
            "NNNNTBOOON",
            "NNNNTNNNNN",
            "AHHNTNNNNN",
            "AHHTTNNNNN",
            "AHHNNBBBNN",
            "NNNNNBBBNN",
            "NNNNNBBBNN"
        ]),
        parseAsciiBlueprint("Compuerta NOT — Equipo A (9x6)", [
            "AHHHNNNNN",
            "AHHHvNNNN",
            "AHHHvNNNN",
            "NNNNvNNNN",
            "AAAH>>>>O",
            "NNNNNNNNN"
        ]),
        parseAsciiBlueprint("Compuerta NAND — Equipo A (15x11)", [
            "AHHNNNNNNNNNNNN",
            "AHHTTNNNNNNNNNN",
            "AHHNTNNNNNNNNNN",
            "NNNNTNNNNNNNNNN",
            "NNNNTBHHvNNNNNN",
            "NNNNTNNNvNNNNNN",
            "AHHNTNNNvNNNNNN",
            "AHHTTNNNvNNNNNN",
            "AHHNNBBBNNNNNNN",
            "NNNNNBBBAAAH>>O",
            "NNNNNBBBNNNNNNN"
        ]),
        parseAsciiBlueprint("Compuerta NOR — Equipo A (14x11)", [
            "AHHNNNNNNNNNNN",
            "AHHTTNNNNNNNNN",
            "AHHNTNNNNNNNNN",
            "NNNNTNNNNNNNNN",
            "NNNNHHHvNNNNNN",
            "NNNNTNNvNNNNNN",
            "AHHNTNNvNNNNNN",
            "AHHTTNNvNNNNNN",
            "AHHNNNNvNNNNNN",
            "NNNNNNNAAAH>>O",
            "NNNNNNNNNNNNNN"
        ]),
        parseAsciiBlueprint("Reloj Generador con Diodo (6x3)", [
            "AHHNNN",
            "AHHT>>",
            "AHHNNN"
        ]),
        parseAsciiBlueprint("Cruce Ortogonal Lineal (5x5)", [
            "NNTNN",
            "NNTNN",
            "TTTTT",
            "NNTNN",
            "NNTNN"
        ]),
        parseAsciiBlueprint("Metropoli Fortificada (5x5)", [
            "FFFFF",
            "FRRRF",
            "FRCRF",
            "FRRRF",
            "FFFFF"
        ])
    ];

    let custom = [];
    try {
        const raw = localStorage.getItem(STORAGE_BLUEPRINTS_KEY);
        if (raw) custom = JSON.parse(raw);
    } catch (_) {}

    blueprints = [...defaults, ...custom];
    renderBlueprintList();
}

function saveCustomBlueprints() {
    localStorage.setItem(STORAGE_BLUEPRINTS_KEY, JSON.stringify(blueprints.filter(bp => !bp.builtin)));
}

function rotateDirClockwise(dir, rot) {
    const cw = [3, 0, 1, 2];
    let d = dir & 3;
    for (let i = 0; i < rot; i++) d = cw[d];
    return d;
}

function getRotatedBlueprintCells(bp, rot) {
    const bw = bp.width;
    const bh = bp.height;
    const outW = (rot % 2 === 0) ? bw : bh;
    const outH = (rot % 2 === 0) ? bh : bw;
    const cells = bp.cells.map(c => {
        let rx = c.dx, ry = c.dy;
        if (rot === 1) { rx = bh - 1 - c.dy; ry = c.dx; }
        else if (rot === 2) { rx = bw - 1 - c.dx; ry = bh - 1 - c.dy; }
        else if (rot === 3) { rx = c.dy; ry = bw - 1 - c.dx; }
        return {
            dx: rx,
            dy: ry,
            terrain: c.terrain,
            teamId: c.teamId,
            troopsFP: c.troopsFP || 1024,
            growth: c.growth || 64,
            flowDir: rotateDirClockwise(c.flowDir || 0, rot)
        };
    });
    return { width: outW, height: outH, cells };
}

function renderBlueprintList() {
    const container = document.getElementById("blueprintList");
    container.innerHTML = "";
    blueprints.forEach((bp, idx) => {
        const div = document.createElement("div");
        div.className = "blueprint-item" + (idx === selectedBlueprintIdx ? " selected" : "");
        const span = document.createElement("span");
        span.textContent = `${bp.name} (${bp.width}x${bp.height})`;
        div.appendChild(span);

        if (!bp.builtin) {
            const delBtn = document.createElement("button");
            delBtn.textContent = "X";
            delBtn.className = "danger";
            delBtn.style.padding = "0.12rem 0.35rem";
            delBtn.onclick = (e) => {
                e.stopPropagation();
                blueprints.splice(idx, 1);
                if (selectedBlueprintIdx >= blueprints.length) selectedBlueprintIdx = 0;
                saveCustomBlueprints();
                renderBlueprintList();
            };
            div.appendChild(delBtn);
        }

        div.onclick = () => {
            selectedBlueprintIdx = idx;
            setActiveTool("stamp");
            renderBlueprintList();
            renderAll();
        };
        container.appendChild(div);
    });
}

function syncOffscreenTextureIfNeeded() {
    const w = Module._get_width();
    const h = Module._get_height();
    const ver = Module._get_render_version() >>> 0;

    if (w <= 0 || h <= 0) return false;

    if (w !== lastUploadedW || h !== lastUploadedH) {
        offscreenCanvas.width = w;
        offscreenCanvas.height = h;
        offscreenImageData = offscreenCtx.createImageData(w, h);
        lastUploadedW = w;
        lastUploadedH = h;
        lastUploadedVersion = -1;
    }

    if (ver !== lastUploadedVersion) {
        const ptr = Module._get_pixel_buffer();
        const bytes = new Uint8ClampedArray(Module.HEAPU8.buffer, ptr, w * h * 4);
        offscreenImageData.data.set(bytes);
        offscreenCtx.putImageData(offscreenImageData, 0, 0);
        lastUploadedVersion = ver;
        return true;
    }
    return false;
}

function resizeCanvas() {
    const stage = canvas.parentElement;
    if (!stage) return;
    canvas.width = stage.clientWidth;
    canvas.height = stage.clientHeight;
    renderAll();
}

function resetCamera() {
    const w = Module._get_width();
    const h = Module._get_height();
    if (w <= 0 || h <= 0) return;
    const padX = appGameMode === "sandbox" ? 116 : 24;
    const padY = isTacticalMode() ? 95 : 24;
    camZoom = Math.max(1, Math.min((canvas.width - padX * 2) / w, (canvas.height - padY * 2) / h));
    camPanX = (canvas.width - w * camZoom) / 2;
    camPanY = (canvas.height - h * camZoom) / 2 - (isTacticalMode() ? 22 : 0);
    lblZoom.textContent = `${Math.round(camZoom * 10)}%`;
}

function screenToCell(sx, sy) {
    return {
        x: Math.floor((sx - camPanX) / camZoom),
        y: Math.floor((sy - camPanY) / camZoom)
    };
}

function computeLinePoints(x0, y0, x1, y1) {
    const pts = [];
    let dx = Math.abs(x1 - x0), dy = -Math.abs(y1 - y0);
    let sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    let err = dx + dy;
    let cx = x0, cy = y0;
    while (true) {
        pts.push({ x: cx, y: cy });
        if (cx === x1 && cy === y1) break;
        const e2 = 2 * err;
        if (e2 >= dy) { err += dy; cx += sx; }
        if (e2 <= dx) { err += dx; cy += sy; }
    }
    return pts;
}

function renderAll() {
    if (!Module._get_width) return;
    const w = Module._get_width();
    const h = Module._get_height();
    if (w <= 0 || h <= 0) return;

    syncOffscreenTextureIfNeeded();

    lblTick.textContent = Module._get_tick();
    if (appGameMode === "sandbox") {
        lblNations.textContent = Module._get_nation_count();
        lblCities.textContent = Module._get_city_count();
        lblActive.textContent = Module._get_active_cell_count();
        lblDim.textContent = `${w}x${h}`;
    }

    ctx.fillStyle = "#140f0b";
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    ctx.imageSmoothingEnabled = false;
    ctx.drawImage(offscreenCanvas, camPanX, camPanY, w * camZoom, h * camZoom);

    if (camZoom >= 5) {
        renderCombatStatusOverlay(w, h);
    }

    const showDetails = (isTacticalMode() ? camZoom >= 12 : document.getElementById("chkShowGrid").checked && camZoom >= 12);
    if (showDetails) {
        renderHighZoomLOD(w, h);
    }

    ctx.strokeStyle = "#7c664c";
    ctx.lineWidth = 1.5;
    ctx.strokeRect(camPanX, camPanY, w * camZoom, h * camZoom);

    const showGraph = isTacticalMode()
        ? document.getElementById("chkCampGraphOverlay").checked
        : document.getElementById("chkGraphOverlay").checked;
    if (showGraph) {
        renderGraphOverlay();
    }

    renderToolOverlay(w, h);
    renderOperationalOverlays();
    renderMobileUnitsAndProduction();
    renderTacticalAimPreview();
    if (isTacticalMode()) {
        refreshTacticalHUD();
    }
    renderMinimap(w, h);
}

function renderCombatStatusOverlay(w, h) {
    const minX = Math.max(0, Math.floor(-camPanX / camZoom));
    const maxX = Math.min(w - 1, Math.ceil((canvas.width - camPanX) / camZoom));
    const minY = Math.max(0, Math.floor(-camPanY / camZoom));
    const maxY = Math.min(h - 1, Math.ceil((canvas.height - camPanY) / camZoom));

    const metaPtr = Module._get_meta_buffer();
    const meta = new Uint16Array(Module.HEAPU16.buffer, metaPtr, w * h * 4);
    const pad = Math.max(1, camZoom * 0.14);
    const corner = Math.max(2, camZoom * 0.24);
    const tactical = isTacticalMode();
    const borderColors = {};
    if (tactical && Module._get_team_posture) {
        const tc = Module._get_team_count();
        for (let t = 1; t <= tc; t++) {
            if (Module._get_team_invasion_ticks && Module._get_team_invasion_ticks(t) > 0) borderColors[t] = "#facc15";
            else borderColors[t] = Module._get_team_posture(t) === 0 ? "#cbd5e1" : "#38bdf8";
        }
    }
    const colTeamAt = (gx, gy) => {
        const b = (gy * w + gx) * 4;
        const tr = meta[b + 0] & 15;
        if (tr === 0 || tr === 2 || tr === 7 || tr === 9) return 0;
        return meta[b + 1];
    };

    for (let y = minY; y <= maxY; y++) {
        const py = camPanY + y * camZoom;
        for (let x = minX; x <= maxX; x++) {
            const base = (y * w + x) * 4;
            const px = camPanX + x * camZoom;
            if (tactical) {
                const own = colTeamAt(x, y);
                if (own > 0) {
                    const bCol = borderColors[own];
                    if (bCol) {
                        const bL = (x === 0 || colTeamAt(x - 1, y) !== own);
                        const bR = (x === w - 1 || colTeamAt(x + 1, y) !== own);
                        const bU = (y === 0 || colTeamAt(x, y - 1) !== own);
                        const bD = (y === h - 1 || colTeamAt(x, y + 1) !== own);
                        if (bL || bR || bU || bD) {
                            ctx.strokeStyle = bCol;
                            ctx.lineWidth = camZoom >= 12 ? 1.8 : 1.2;
                            ctx.beginPath();
                            if (bL) { ctx.moveTo(px, py); ctx.lineTo(px, py + camZoom); }
                            if (bR) { ctx.moveTo(px + camZoom, py); ctx.lineTo(px + camZoom, py + camZoom); }
                            if (bU) { ctx.moveTo(px, py); ctx.lineTo(px + camZoom, py); }
                            if (bD) { ctx.moveTo(px, py + camZoom); ctx.lineTo(px + camZoom, py + camZoom); }
                            ctx.stroke();
                        }
                    }
                }
            }
            const flags = meta[base + 2];
            if ((flags & (32 | 256 | 512 | 2048 | 4096 | 8192 | 16384)) === 0) continue;

            // Desconexion logistica o deficit (bit 12)
            if ((flags & 4096) !== 0 && camZoom >= 9) {
                ctx.strokeStyle = "rgba(148, 163, 184, 0.42)";
                ctx.lineWidth = 1;
                ctx.beginPath();
                ctx.moveTo(px + pad, py + camZoom - pad);
                ctx.lineTo(px + camZoom - pad, py + pad);
                ctx.stroke();
            }

            // Atrincheramiento consolidado >= 30t (bit 11)
            if ((flags & 2048) !== 0 && camZoom >= 8) {
                ctx.strokeStyle = "rgba(226, 232, 240, 0.72)";
                ctx.lineWidth = 1.2;
                ctx.beginPath();
                ctx.moveTo(px + 1, py + corner); ctx.lineTo(px + 1, py + 1); ctx.lineTo(px + corner, py + 1);
                ctx.moveTo(px + camZoom - corner, py + 1); ctx.lineTo(px + camZoom - 1, py + 1); ctx.lineTo(px + camZoom - 1, py + corner);
                ctx.moveTo(px + 1, py + camZoom - corner); ctx.lineTo(px + 1, py + camZoom - 1); ctx.lineTo(px + corner, py + camZoom - 1);
                ctx.moveTo(px + camZoom - corner, py + camZoom - 1); ctx.lineTo(px + camZoom - 1, py + camZoom - 1); ctx.lineTo(px + camZoom - 1, py + camZoom - corner);
                ctx.stroke();
            }

            // Aura de bastion +35% defensa (bit 13)
            if ((flags & 8192) !== 0 && camZoom >= 11) {
                ctx.strokeStyle = "rgba(125, 211, 252, 0.55)";
                ctx.lineWidth = 1;
                ctx.strokeRect(px + 2, py + 2, camZoom - 4, camZoom - 4);
            }

            // Desorganizacion por artilleria o ruptura (bit 5)
            if ((flags & 32) !== 0) {
                ctx.strokeStyle = "rgba(248, 113, 113, 0.92)";
                ctx.lineWidth = camZoom >= 12 ? 1.6 : 1.2;
                ctx.beginPath();
                ctx.moveTo(px + pad, py + pad); ctx.lineTo(px + camZoom - pad, py + camZoom - pad);
                ctx.moveTo(px + camZoom * 0.5, py + pad); ctx.lineTo(px + camZoom - pad, py + camZoom * 0.5);
                ctx.stroke();
            }

            // Cabeza de playa inmune al flanqueo (bit 9)
            if ((flags & 512) !== 0) {
                ctx.strokeStyle = "#22d3ee";
                ctx.lineWidth = camZoom >= 12 ? 2 : 1.3;
                ctx.strokeRect(px + 1, py + 1, camZoom - 2, camZoom - 2);
            }

            // Retaguardia vulnerable con baja densidad de tropas (bit 14)
            if ((flags & 16384) !== 0 && camZoom >= 8) {
                const r = Math.max(1.4, camZoom * 0.14);
                ctx.fillStyle = "rgba(244, 114, 182, 0.72)";
                ctx.beginPath();
                ctx.arc(px + camZoom * 0.5, py + camZoom * 0.5, r, 0, Math.PI * 2);
                ctx.fill();
            }

            // Indicador de bateria antiaerea a zoom intermedio (bit 8)
            if ((flags & 256) !== 0 && camZoom < 12) {
                const mx = px + camZoom * 0.5, my = py + camZoom * 0.5, r = camZoom * 0.36;
                ctx.strokeStyle = "#e0f2fe";
                ctx.lineWidth = 1.2;
                ctx.beginPath();
                ctx.moveTo(mx, my - r); ctx.lineTo(mx + r, my); ctx.lineTo(mx, my + r); ctx.lineTo(mx - r, my);
                ctx.closePath();
                ctx.stroke();
            }
        }
    }
}

function drawArrowVector(x1, y1, x2, y2, strokeStyle, dashed, widthPx) {
    const angle = Math.atan2(y2 - y1, x2 - x1);
    const head = Math.max(8, Math.min(14, Math.hypot(x2 - x1, y2 - y1) * 0.2));
    ctx.save();
    ctx.strokeStyle = strokeStyle;
    ctx.fillStyle = strokeStyle;
    ctx.lineWidth = widthPx;
    if (dashed) ctx.setLineDash([6, 4]);
    ctx.beginPath();
    ctx.moveTo(x1, y1);
    ctx.lineTo(x2, y2);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.beginPath();
    ctx.moveTo(x2, y2);
    ctx.lineTo(x2 - head * Math.cos(angle - 0.45), y2 - head * Math.sin(angle - 0.45));
    ctx.lineTo(x2 - head * Math.cos(angle + 0.45), y2 - head * Math.sin(angle + 0.45));
    ctx.closePath();
    ctx.fill();
    ctx.restore();
}

function drawCursorPill(text, colorBg, colorBorder, colorText) {
    if (!hoverCell) return;
    const hx = camPanX + (hoverCell.x + 0.5) * camZoom;
    const hy = camPanY + (hoverCell.y + 0.5) * camZoom;
    ctx.save();
    ctx.font = "600 11px 'Ancizar Serif', Georgia, serif";
    const tw = ctx.measureText(text).width + 14;
    const th = 22;
    let bx = hx + 14;
    let by = hy - th - 10;
    if (bx + tw > canvas.width - 8) bx = hx - tw - 14;
    if (by < 8) by = hy + 14;
    ctx.fillStyle = colorBg;
    ctx.strokeStyle = colorBorder;
    ctx.lineWidth = 1.2;
    ctx.fillRect(bx, by, tw, th);
    ctx.strokeRect(bx, by, tw, th);
    ctx.fillStyle = colorText;
    ctx.textAlign = "left";
    ctx.textBaseline = "middle";
    ctx.fillText(text, bx + 7, by + th / 2);
    ctx.restore();
}

function renderOperationalOverlays() {
    // 1. Ofensivas activas en linea recta (Bresenham)
    if (Module._get_team_invasion_ticks && Module._get_team_invasion_anchor_x) {
        const teamCount = Module._get_team_count();
        for (let t = 1; t <= teamCount; t++) {
            if (Module._is_team_active(t) !== 1) continue;
            const rem = Module._get_team_invasion_ticks(t);
            if (rem <= 0) continue;
            const ax = Module._get_team_invasion_anchor_x(t);
            const ay = Module._get_team_invasion_anchor_y(t);
            const tx = Module._get_team_invasion_target_x(t);
            const ty = Module._get_team_invasion_target_y(t);
            if (ax < 0 || tx < 0) continue;

            const sx = camPanX + (ax + 0.5) * camZoom;
            const sy = camPanY + (ay + 0.5) * camZoom;
            const ex = camPanX + (tx + 0.5) * camZoom;
            const ey = camPanY + (ty + 0.5) * camZoom;
            drawArrowVector(sx, sy, ex, ey, "rgba(254, 240, 138, 0.92)", false, 2.5);

            const mx = (sx + ex) * 0.5, my = (sy + ey) * 0.5;
            ctx.save();
            ctx.font = "bold 10px monospace";
            const tag = `OFENSIVA ${rem}t`;
            const tw = ctx.measureText(tag).width + 10;
            ctx.fillStyle = "rgba(26, 19, 13, 0.92)";
            ctx.strokeStyle = "#facc15";
            ctx.lineWidth = 1;
            ctx.fillRect(mx - tw / 2, my - 18, tw, 15);
            ctx.strokeRect(mx - tw / 2, my - 18, tw, 15);
            ctx.fillStyle = "#fef08a";
            ctx.textAlign = "center";
            ctx.textBaseline = "middle";
            ctx.fillText(tag, mx, my - 10.5);
            ctx.restore();
        }
    }

    // 1.5 Insignias de postura sobre cada nacion en modos tacticos
    if (isTacticalMode() && Module._get_team_posture) {
        const nCount = Module._get_graph_node_count();
        if (nCount > 0) {
            const nodes = new Float32Array(Module.HEAPF32.buffer, Module._get_graph_nodes_ptr(), nCount * 5);
            const pTeam = getPlayerTeamId();
            for (let i = 0; i < nCount; i++) {
                const cx = camPanX + nodes[i * 5 + 0] * camZoom;
                const cy = camPanY + nodes[i * 5 + 1] * camZoom;
                const teamId = Math.round(nodes[i * 5 + 2]);
                const area = Math.round(nodes[i * 5 + 3]);
                if (area < 4) continue;
                const invTicks = Module._get_team_invasion_ticks ? Module._get_team_invasion_ticks(teamId) : 0;
                const invNat = Module._get_team_invasion_nation ? Module._get_team_invasion_nation(teamId) : 0;
                const isInv = invTicks > 0 && invNat === (i + 1);
                const post = Module._get_team_posture(teamId);
                const stateTxt = isInv ? "INVADIENDO" : (post === 0 ? "CONSOLIDAR" : "EXPANDIR");
                const strokeCol = isInv ? "#facc15" : (post === 0 ? "#cbd5e1" : "#38bdf8");
                const lbl = `${teamId === pTeam ? "TU" : `EQ.${teamId}`} · ${stateTxt}`;
                ctx.save();
                ctx.font = "bold 9px 'Cinzel', Georgia, serif";
                const tw = ctx.measureText(lbl).width + 16;
                ctx.fillStyle = "rgba(24, 18, 12, 0.90)";
                ctx.strokeStyle = strokeCol;
                ctx.lineWidth = 1.25;
                ctx.fillRect(cx - tw / 2, cy - 9, tw, 17);
                ctx.strokeRect(cx - tw / 2, cy - 9, tw, 17);
                ctx.fillStyle = getTeamHexColor(teamId);
                ctx.fillRect(cx - tw / 2 + 3, cy - 5, 6, 9);
                ctx.fillStyle = "#f8fafc";
                ctx.textAlign = "left"; ctx.textBaseline = "middle";
                ctx.fillText(lbl, cx - tw / 2 + 12, cy - 0.5);
                ctx.restore();
            }
        }
    }

    // 1.8 Ondas animadas de feedback de acciones por nacion
    if (isTacticalMode() && actionRipples.length > 0) {
        for (const r of actionRipples) {
            const t = Math.min(1, r.age / r.maxAge);
            const alpha = Math.max(0, 1 - t);
            const px = camPanX + (r.x + 0.5) * camZoom;
            const py = camPanY + (r.y + 0.5) * camZoom;
            const col = ACTION_EVENT_COLORS[r.kind] || "#ffffff";
            ctx.save();
            ctx.globalAlpha = alpha;
            ctx.strokeStyle = col;
            ctx.lineWidth = 2;
            ctx.beginPath();
            ctx.arc(px, py, Math.max(6, camZoom * (0.6 + t * 2.3)), 0, Math.PI * 2);
            ctx.stroke();
            ctx.font = "bold 11px 'Cinzel', Georgia, serif";
            ctx.textAlign = "center"; ctx.textBaseline = "middle";
            ctx.fillStyle = col;
            ctx.fillText(ACTION_EVENT_LABELS[r.kind] || "", px, py - 12 - t * 22);
            ctx.restore();
        }
    }

    // 2. Ordenes programadas en cola (CircularQueue)
    if (isTacticalMode() && Module._get_queued_order_count) {
        const qCount = Module._get_queued_order_count();
        if (qCount > 0) {
            const arr = new Int32Array(Module.HEAP32.buffer, Module._get_queued_orders_ptr(), qCount * 6);
            for (let i = 0; i < qCount; i++) {
                const kind = arr[i * 6 + 0];
                const ox = arr[i * 6 + 1], oy = arr[i * 6 + 2];
                const tx = arr[i * 6 + 3], ty = arr[i * 6 + 4];
                const sx = camPanX + (ox + 0.5) * camZoom;
                const sy = camPanY + (oy + 0.5) * camZoom;
                const ex = camPanX + (tx + 0.5) * camZoom;
                const ey = camPanY + (ty + 0.5) * camZoom;
                const col = kind === 2 ? "rgba(250, 204, 21, 0.85)" : "rgba(56, 189, 248, 0.85)";
                drawArrowVector(sx, sy, ex, ey, col, true, 2);
                ctx.save();
                ctx.fillStyle = "rgba(26, 19, 13, 0.94)";
                ctx.strokeStyle = col;
                ctx.lineWidth = 1.2;
                ctx.beginPath();
                ctx.arc(ex, ey, 9, 0, Math.PI * 2);
                ctx.fill();
                ctx.stroke();
                ctx.fillStyle = "#ffffff";
                ctx.font = "bold 10px monospace";
                ctx.textAlign = "center";
                ctx.textBaseline = "middle";
                ctx.fillText(`#${i + 1}`, ex, ey);
                ctx.restore();
            }
        }
    }
}

function renderHighZoomLOD(w, h) {
    const minX = Math.max(0, Math.floor(-camPanX / camZoom));
    const maxX = Math.min(w - 1, Math.ceil((canvas.width - camPanX) / camZoom));
    const minY = Math.max(0, Math.floor(-camPanY / camZoom));
    const maxY = Math.min(h - 1, Math.ceil((canvas.height - camPanY) / camZoom));

    const metaPtr = Module._get_meta_buffer();
    const meta = new Uint16Array(Module.HEAPU16.buffer, metaPtr, w * h * 4);

    ctx.lineWidth = 1;
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";

    for (let y = minY; y <= maxY; y++) {
        const py = camPanY + y * camZoom;
        for (let x = minX; x <= maxX; x++) {
            const px = camPanX + x * camZoom;
            const base = (y * w + x) * 4;
            const rawT = meta[base + 0];
            const terrain = rawT & 15;
            const flowDir = (rawT >>> 4) & 3;
            const team = meta[base + 1];
            const flags = meta[base + 2];
            const val = meta[base + 3];

            if (camZoom >= 14) {
                ctx.strokeStyle = "rgba(15, 23, 42, 0.22)";
                ctx.strokeRect(px, py, camZoom, camZoom);
            }

            if (terrain === 8) {
                if (team > 0) {
                    ctx.fillStyle = getTeamHexColor(team);
                    ctx.fillRect(px, py, camZoom, camZoom);
                    ctx.fillStyle = "#facc15";
                    const pad = camZoom * 0.22;
                    ctx.fillRect(px + pad, py + pad, camZoom - pad * 2, camZoom - pad * 2);
                }
                ctx.strokeStyle = "#ffffff";
                ctx.lineWidth = 1.5;
                ctx.strokeRect(px + 1, py + 1, camZoom - 2, camZoom - 2);
                ctx.lineWidth = 1;
            } else if (terrain === 9) {
                ctx.strokeStyle = "rgba(163, 230, 53, 0.38)";
                ctx.beginPath();
                ctx.moveTo(px, py + camZoom); ctx.lineTo(px + camZoom, py);
                ctx.moveTo(px, py); ctx.lineTo(px + camZoom, py + camZoom);
                ctx.stroke();
            } else if (terrain === 2) {
                ctx.strokeStyle = "rgba(180, 83, 9, 0.35)";
                ctx.beginPath();
                ctx.moveTo(px, py + camZoom);
                ctx.lineTo(px + camZoom, py);
                ctx.stroke();
            } else if (terrain === 7) {
                const arrows = ["^", "<", "v", ">"];
                ctx.fillStyle = team > 0 ? "#ffffff" : "#0369a1";
                ctx.font = `bold ${Math.floor(camZoom * 0.5)}px monospace`;
                ctx.fillText(arrows[flowDir], px + camZoom / 2, py + camZoom / 2);
            } else if (terrain === 3) {
                ctx.strokeStyle = "#059669";
                ctx.lineWidth = 2;
                ctx.strokeRect(px + 1, py + 1, camZoom - 2, camZoom - 2);
                ctx.lineWidth = 1;
                if (team === 0 && camZoom >= 20) {
                    ctx.fillStyle = "#065f46";
                    ctx.font = `bold ${Math.floor(camZoom * 0.45)}px sans-serif`;
                    ctx.fillText("O", px + camZoom / 2, py + camZoom / 2);
                }
            } else if (terrain === 5) {
                ctx.strokeStyle = "rgba(248, 250, 252, 0.55)";
                ctx.strokeRect(px + 2, py + 2, camZoom - 4, camZoom - 4);
            }

            if ((flags & 64) !== 0) {
                ctx.strokeStyle = "#fef08a";
                ctx.lineWidth = 2;
                ctx.beginPath();
                ctx.moveTo(px + 3, py + 3); ctx.lineTo(px + camZoom - 3, py + camZoom - 3);
                ctx.moveTo(px + camZoom - 3, py + 3); ctx.lineTo(px + 3, py + camZoom - 3);
                ctx.stroke();
                ctx.lineWidth = 1;
            }
            if ((flags & 256) !== 0) {
                ctx.fillStyle = "#0f172a";
                ctx.font = `bold ${Math.max(8, Math.floor(camZoom * 0.4))}px monospace`;
                ctx.fillText("AA", px + camZoom / 2, py + camZoom / 2);
            }
            if ((flags & 128) !== 0) {
                ctx.strokeStyle = "rgba(250, 204, 21, 0.75)";
                ctx.strokeRect(px + 1.5, py + 1.5, camZoom - 3, camZoom - 3);
            }

            if ((flags & 1) !== 0) {
                ctx.strokeStyle = "#ffffff";
                ctx.strokeRect(px + 2, py + 2, camZoom - 4, camZoom - 4);
                ctx.fillStyle = "#ffffff";
                const dot = Math.max(2, camZoom * 0.12);
                if (flags & 2) ctx.fillRect(px + camZoom / 2 - dot / 2, py + 2, dot, dot);
                if (flags & 4) ctx.fillRect(px + 2, py + camZoom / 2 - dot / 2, dot, dot);
                if (flags & 8) ctx.fillRect(px + camZoom / 2 - dot / 2, py + camZoom - dot - 2, dot, dot);
                if (flags & 16) ctx.fillRect(px + camZoom - dot - 2, py + camZoom / 2 - dot / 2, dot, dot);
            }

            if (camZoom >= 24 && team > 0 && val > 0 && terrain !== 7) {
                ctx.fillStyle = terrain === 8 ? "#0f172a" : "#ffffff";
                ctx.font = `bold ${Math.floor(camZoom * 0.34)}px monospace`;
                ctx.fillText(String(val), px + camZoom / 2, py + camZoom / 2);
            }
        }
    }
}

function renderMinimap(w, h) {
    const mw = minimapCanvas.width;
    const mh = minimapCanvas.height;
    miniCtx.imageSmoothingEnabled = false;
    miniCtx.fillStyle = "#17110c";
    miniCtx.fillRect(0, 0, mw, mh);
    miniCtx.drawImage(offscreenCanvas, 0, 0, mw, mh);

    const sx = mw / w;
    const sy = mh / h;
    const vx = (-camPanX / camZoom) * sx;
    const vy = (-camPanY / camZoom) * sy;
    const vw = (canvas.width / camZoom) * sx;
    const vh = (canvas.height / camZoom) * sy;
    miniCtx.strokeStyle = "#d9b46e";
    miniCtx.lineWidth = 1.5;
    miniCtx.strokeRect(vx, vy, vw, vh);
}

function renderGraphOverlay() {
    const nodeCount = Module._get_graph_node_count();
    const edgeCount = Module._get_graph_edge_count();
    const nodesPtr = Module._get_graph_nodes_ptr();
    const edgesPtr = Module._get_graph_edges_ptr();

    if (edgeCount > 0) {
        const edges = new Float32Array(Module.HEAPF32.buffer, edgesPtr, edgeCount * 4);
        ctx.strokeStyle = "rgba(250, 204, 21, 0.85)";
        ctx.lineWidth = 2;
        ctx.beginPath();
        for (let i = 0; i < edgeCount; i++) {
            ctx.moveTo(camPanX + edges[i * 4 + 0] * camZoom, camPanY + edges[i * 4 + 1] * camZoom);
            ctx.lineTo(camPanX + edges[i * 4 + 2] * camZoom, camPanY + edges[i * 4 + 3] * camZoom);
        }
        ctx.stroke();
    }

    if (nodeCount > 0) {
        const nodes = new Float32Array(Module.HEAPF32.buffer, nodesPtr, nodeCount * 5);
        for (let i = 0; i < nodeCount; i++) {
            const cx = camPanX + nodes[i * 5 + 0] * camZoom;
            const cy = camPanY + nodes[i * 5 + 1] * camZoom;
            const teamId = Math.round(nodes[i * 5 + 2]);
            const area = Math.round(nodes[i * 5 + 3]);
            const r = Math.max(5, Math.min(18, Math.sqrt(area) * 1.5));

            ctx.fillStyle = getTeamHexColor(teamId);
            ctx.strokeStyle = "#f8fafc";
            ctx.lineWidth = 1.5;
            ctx.beginPath();
            ctx.arc(cx, cy, r, 0, Math.PI * 2);
            ctx.fill();
            ctx.stroke();

            ctx.fillStyle = "#ffffff";
            ctx.font = "bold 10px monospace";
            ctx.textAlign = "center";
            ctx.textBaseline = "middle";
            ctx.fillText(String(area), cx, cy);
        }
    }
}

function renderToolOverlay(w, h) {
    const showCityRad = isTacticalMode() || document.getElementById("chkCityRadius").checked;
    if (hoverCell && hoverCell.x >= 0 && hoverCell.x < w && hoverCell.y >= 0 && hoverCell.y < h) {
        const hTerr = Module._get_cell_terrain(hoverCell.x, hoverCell.y);
        const hTeam = Module._get_cell_team(hoverCell.x, hoverCell.y);
        const hStruct = Module._get_cell_structure ? Module._get_cell_structure(hoverCell.x, hoverCell.y) : 0;

        if (showCityRad && hTerr === 8) {
            const rad = Module._get_world_rule ? Module._get_world_rule(1) : 6;
            ctx.save();
            ctx.fillStyle = "rgba(250, 204, 21, 0.14)";
            for (let dy = -rad; dy <= rad; dy++) {
                for (let dx = -rad; dx <= rad; dx++) {
                    if (Math.abs(dx) + Math.abs(dy) <= rad) {
                        const gx = hoverCell.x + dx, gy = hoverCell.y + dy;
                        if (gx >= 0 && gx < w && gy >= 0 && gy < h) {
                            ctx.fillRect(camPanX + gx * camZoom, camPanY + gy * camZoom, camZoom, camZoom);
                        }
                    }
                }
            }
            ctx.restore();
        }

        if (hTerr === 5 && hTeam > 0) {
            const dirs = [[0, -1], [-1, 0], [0, 1], [1, 0]];
            ctx.save();
            for (const [dx, dy] of dirs) {
                const gx = hoverCell.x + dx, gy = hoverCell.y + dy;
                if (gx < 0 || gx >= w || gy < 0 || gy >= h) continue;
                const nTeam = Module._get_cell_team(gx, gy);
                const rx = camPanX + gx * camZoom, ry = camPanY + gy * camZoom;
                if (nTeam === hTeam) {
                    ctx.fillStyle = "rgba(56, 189, 248, 0.28)";
                    ctx.strokeStyle = "rgba(125, 211, 252, 0.85)";
                } else if (nTeam > 0) {
                    ctx.fillStyle = "rgba(249, 115, 22, 0.34)";
                    ctx.strokeStyle = "rgba(251, 146, 60, 0.9)";
                } else {
                    ctx.fillStyle = "rgba(148, 163, 184, 0.16)";
                    ctx.strokeStyle = "rgba(148, 163, 184, 0.55)";
                }
                ctx.lineWidth = 1.5;
                ctx.fillRect(rx, ry, camZoom, camZoom);
                ctx.strokeRect(rx + 0.5, ry + 0.5, camZoom - 1, camZoom - 1);
            }
            ctx.restore();
        }

        if (hStruct === 1) {
            const aaRad = Module._get_world_rule ? Module._get_world_rule(3) : 5;
            ctx.save();
            ctx.fillStyle = "rgba(56, 189, 248, 0.14)";
            for (let dy = -aaRad; dy <= aaRad; dy++) {
                for (let dx = -aaRad; dx <= aaRad; dx++) {
                    if (Math.abs(dx) + Math.abs(dy) <= aaRad) {
                        const gx = hoverCell.x + dx, gy = hoverCell.y + dy;
                        if (gx >= 0 && gx < w && gy >= 0 && gy < h) {
                            ctx.fillRect(camPanX + gx * camZoom, camPanY + gy * camZoom, camZoom, camZoom);
                        }
                    }
                }
            }
            const cx = camPanX + (hoverCell.x + 0.5) * camZoom;
            const cy = camPanY + (hoverCell.y + 0.5) * camZoom;
            ctx.strokeStyle = "rgba(56, 189, 248, 0.8)";
            ctx.lineWidth = 1.5;
            ctx.setLineDash([5, 3]);
            ctx.beginPath();
            ctx.moveTo(cx, cy - (aaRad + 0.5) * camZoom);
            ctx.lineTo(cx + (aaRad + 0.5) * camZoom, cy);
            ctx.lineTo(cx, cy + (aaRad + 0.5) * camZoom);
            ctx.lineTo(cx - (aaRad + 0.5) * camZoom, cy);
            ctx.closePath();
            ctx.stroke();
            ctx.restore();
        }
    }

    if (appGameMode !== "sandbox") return;

    if (activeTool === "stamp" && hoverCell && blueprints[selectedBlueprintIdx]) {
        const rotBp = getRotatedBlueprintCells(blueprints[selectedBlueprintIdx], blueprintRotation);
        ctx.save();
        ctx.globalAlpha = 0.65;
        for (const c of rotBp.cells) {
            const gx = hoverCell.x + c.dx;
            const gy = hoverCell.y + c.dy;
            if (gx < 0 || gx >= w || gy < 0 || gy >= h) continue;
            const px = camPanX + gx * camZoom;
            const py = camPanY + gy * camZoom;
            if (c.terrain === 8) ctx.fillStyle = "#facc15";
            else if (c.teamId > 0) ctx.fillStyle = getTeamHexColor(c.teamId);
            else if (c.terrain === 0) ctx.fillStyle = "#182234";
            else if (c.terrain === 1) ctx.fillStyle = "#e2e8f0";
            else if (c.terrain === 2) ctx.fillStyle = "#fde68a";
            else if (c.terrain === 3) ctx.fillStyle = "#34d399";
            else if (c.terrain === 4) ctx.fillStyle = "#86efac";
            else if (c.terrain === 5) ctx.fillStyle = "#94a3b8";
            else if (c.terrain === 6) ctx.fillStyle = "#a3b18a";
            else ctx.fillStyle = "#7dd3fc";
            ctx.fillRect(px, py, camZoom, camZoom);
        }
        ctx.globalAlpha = 1.0;
        ctx.strokeStyle = "#38bdf8";
        ctx.lineWidth = 2;
        ctx.setLineDash([5, 3]);
        ctx.strokeRect(
            camPanX + hoverCell.x * camZoom,
            camPanY + hoverCell.y * camZoom,
            rotBp.width * camZoom,
            rotBp.height * camZoom
        );
        ctx.restore();
    }

    if (isPointerDown && dragStartCell && hoverCell) {
        const filled = document.getElementById("chkShapeFilled").checked;
        ctx.save();
        ctx.fillStyle = "rgba(56, 189, 248, 0.35)";
        ctx.strokeStyle = "#38bdf8";
        ctx.lineWidth = 2;

        if (activeTool === "line") {
            for (const p of computeLinePoints(dragStartCell.x, dragStartCell.y, hoverCell.x, hoverCell.y)) {
                ctx.fillRect(camPanX + p.x * camZoom, camPanY + p.y * camZoom, camZoom, camZoom);
            }
        } else if (activeTool === "rect" || activeTool === "capture") {
            const minX = Math.min(dragStartCell.x, hoverCell.x);
            const maxX = Math.max(dragStartCell.x, hoverCell.x);
            const minY = Math.min(dragStartCell.y, hoverCell.y);
            const maxY = Math.max(dragStartCell.y, hoverCell.y);
            const rx = camPanX + minX * camZoom;
            const ry = camPanY + minY * camZoom;
            const rw = (maxX - minX + 1) * camZoom;
            const rh = (maxY - minY + 1) * camZoom;
            if (filled || activeTool === "capture") ctx.fillRect(rx, ry, rw, rh);
            ctx.strokeRect(rx, ry, rw, rh);
        } else if (activeTool === "circle") {
            const r = Math.round(Math.hypot(hoverCell.x - dragStartCell.x, hoverCell.y - dragStartCell.y));
            const r2 = r * r;
            const ir2 = r > 0 ? (r - 1) * (r - 1) : 0;
            for (let dy = -r; dy <= r; dy++) {
                for (let dx = -r; dx <= r; dx++) {
                    const d2 = dx * dx + dy * dy;
                    if (d2 <= r2 && (filled || r === 0 || d2 >= ir2)) {
                        const gx = dragStartCell.x + dx;
                        const gy = dragStartCell.y + dy;
                        if (gx >= 0 && gx < w && gy >= 0 && gy < h) {
                            ctx.fillRect(camPanX + gx * camZoom, camPanY + gy * camZoom, camZoom, camZoom);
                        }
                    }
                }
            }
        }
        ctx.restore();
    }
}

function drawUnitSilhouette(type, cx, cy, angle, r, fillCol) {
    ctx.save();
    ctx.translate(cx, cy);
    ctx.rotate(angle);
    ctx.fillStyle = fillCol;
    ctx.strokeStyle = "#f8fafc";
    ctx.lineWidth = Math.max(1.2, r * 0.18);
    if (type === 1) {
        ctx.fillRect(-r * 0.95, -r * 0.68, r * 1.9, r * 1.36);
        ctx.strokeRect(-r * 0.95, -r * 0.68, r * 1.9, r * 1.36);
        ctx.beginPath(); ctx.arc(-r * 0.1, 0, r * 0.42, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
        ctx.beginPath(); ctx.moveTo(r * 0.25, 0); ctx.lineTo(r * 1.35, 0); ctx.stroke();
    } else if (type === 2) {
        ctx.beginPath();
        ctx.moveTo(r * 1.35, 0); ctx.lineTo(-r * 0.85, -r * 1.05);
        ctx.lineTo(-r * 0.4, 0); ctx.lineTo(-r * 0.85, r * 1.05);
        ctx.closePath(); ctx.fill(); ctx.stroke();
    } else if (type === 5) {
        ctx.beginPath(); ctx.arc(0, 0, r * 0.72, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
        ctx.lineWidth = Math.max(2, r * 0.28);
        ctx.beginPath(); ctx.moveTo(0, 0); ctx.lineTo(r * 1.4, 0); ctx.stroke();
    } else {
        ctx.beginPath();
        ctx.moveTo(r * 1.05, 0); ctx.lineTo(-r * 0.7, -r * 0.78);
        ctx.lineTo(-r * 0.25, 0); ctx.lineTo(-r * 0.7, r * 0.78);
        ctx.closePath(); ctx.fill(); ctx.stroke();
    }
    ctx.restore();
}

function renderMobileUnitsAndProduction() {
    dashPhase = (dashPhase + 0.6) % 24;
    const pCount = Module._get_prod_count();
    if (pCount > 0) {
        const arr = new Int32Array(Module.HEAP32.buffer, Module._get_prod_ptr(), pCount * 7);
        for (let i = 0; i < pCount; i++) {
            const x = arr[i * 7 + 0], y = arr[i * 7 + 1];
            const rem = arr[i * 7 + 4], tot = arr[i * 7 + 5], blocked = arr[i * 7 + 6];
            const cx = camPanX + (x + 0.5) * camZoom, cy = camPanY + (y + 0.5) * camZoom;
            const rad = Math.max(7, camZoom * 0.78);
            const prog = tot > 0 ? (tot - rem) / tot : 0;
            ctx.save();
            ctx.beginPath(); ctx.arc(cx, cy, rad, 0, Math.PI * 2);
            ctx.strokeStyle = "rgba(24, 18, 12, 0.82)"; ctx.lineWidth = 3.5; ctx.stroke();
            ctx.beginPath(); ctx.arc(cx, cy, rad, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * prog);
            ctx.strokeStyle = blocked ? "#ef4444" : "#38bdf8"; ctx.lineWidth = 3; ctx.stroke();
            ctx.restore();
        }
    }
    const uCount = Module._get_unit_count();
    if (uCount > 0) {
        const arr = new Int32Array(Module.HEAP32.buffer, Module._get_units_ptr(), uCount * 7);
        for (let i = 0; i < uCount; i++) {
            const team = arr[i * 7 + 0], type = arr[i * 7 + 1];
            const x = arr[i * 7 + 2], y = arr[i * 7 + 3];
            const tx = arr[i * 7 + 4], ty = arr[i * 7 + 5], troops = arr[i * 7 + 6];
            const cx = camPanX + (x + 0.5) * camZoom, cy = camPanY + (y + 0.5) * camZoom;
            const tcx = camPanX + (tx + 0.5) * camZoom, tcy = camPanY + (ty + 0.5) * camZoom;
            const angle = Math.atan2(tcy - cy, tcx - cx);
            if (type === 2) {
                ctx.save(); ctx.strokeStyle = "rgba(186, 230, 253, 0.55)"; ctx.lineWidth = 1.4;
                ctx.setLineDash([6, 5]); ctx.lineDashOffset = -dashPhase;
                ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(tcx, tcy); ctx.stroke(); ctx.restore();
            } else if (type === 5 && (Math.abs(x - tx) + Math.abs(y - ty) <= 10)) {
                ctx.save(); ctx.strokeStyle = "rgba(251, 146, 60, 0.8)"; ctx.lineWidth = 1.6;
                ctx.setLineDash([5, 4]); ctx.lineDashOffset = -dashPhase;
                ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(tcx, tcy); ctx.stroke();
                ctx.setLineDash([]); ctx.fillStyle = "rgba(249, 115, 22, 0.14)"; ctx.strokeStyle = "rgba(251, 146, 60, 0.65)";
                ctx.beginPath();
                ctx.moveTo(tcx, tcy - 4.2 * camZoom); ctx.lineTo(tcx + 4.2 * camZoom, tcy);
                ctx.lineTo(tcx, tcy + 4.2 * camZoom); ctx.lineTo(tcx - 4.2 * camZoom, tcy);
                ctx.closePath(); ctx.fill(); ctx.stroke(); ctx.restore();
            }
            const r = Math.max(5.5, Math.min(14, camZoom * 0.52));
            ctx.save(); ctx.fillStyle = "rgba(20, 14, 9, 0.62)";
            ctx.beginPath(); ctx.arc(cx, cy, r * 1.25, 0, Math.PI * 2); ctx.fill(); ctx.restore();
            drawUnitSilhouette(type, cx, cy, angle, r, getTeamHexColor(team));
            if (troops > 0 && camZoom >= 7) {
                ctx.save(); ctx.font = "700 9px ui-monospace, monospace"; ctx.textAlign = "center";
                ctx.fillStyle = "#f8fafc"; ctx.strokeStyle = "rgba(20, 14, 9, 0.92)"; ctx.lineWidth = 2.5;
                ctx.strokeText(String(troops), cx, cy + r + 9); ctx.fillText(String(troops), cx, cy + r + 9); ctx.restore();
            }
        }
    }
    if (pendingCityProd) {
        const ok = Module._cmd_queue_production(pendingCityProd.cx, pendingCityProd.cy, pendingCityProd.unitType, cell.x, cell.y);
        hint.textContent = ok
            ? "Produccion iniciada en la ciudad."
            : "No se pudo iniciar (ciudad ocupada, fuera de alcance aereo o falta de suministros/tropas).";
        pendingCityProd = null;
        renderAll();
        return;
    }

    if (campCityPaused) {
        const cCount = Module._get_city_candidate_count();
        if (cCount > 0) {
            const arr = new Int32Array(Module.HEAP32.buffer, Module._get_city_candidates_ptr(), cCount * 2);
            ctx.save(); ctx.fillStyle = "rgba(16, 185, 129, 0.55)"; ctx.strokeStyle = "#fde047"; ctx.lineWidth = 2;
            for (let i = 0; i < cCount; i++) {
                const px = camPanX + arr[i * 2] * camZoom, py = camPanY + arr[i * 2 + 1] * camZoom;
                ctx.fillRect(px, py, camZoom, camZoom); ctx.strokeRect(px, py, camZoom, camZoom);
            }
            ctx.restore();
        }
    }
    if (isTacticalMode() && campOriginCell) {
        ctx.save(); ctx.strokeStyle = "#38bdf8"; ctx.lineWidth = 2.2;
        ctx.strokeRect(camPanX + campOriginCell.x * camZoom, camPanY + campOriginCell.y * camZoom, camZoom, camZoom);
        ctx.restore();
    }
}

function renderTacticalAimPreview() {
    if (!isTacticalMode()) return;
    const w = Module._get_width(), h = Module._get_height();
    const pTeam = getPlayerTeamId();
    const treas = Module._get_team_treasury(pTeam);
    const inGrid = hoverCell && hoverCell.x >= 0 && hoverCell.x < w && hoverCell.y >= 0 && hoverCell.y < h;

    if (pendingCityProd) {
        const ox = camPanX + (pendingCityProd.cx + 0.5) * camZoom;
        const oy = camPanY + (pendingCityProd.cy + 0.5) * camZoom;
        if (pendingCityProd.unitType === 2) {
            const range = Module._get_world_rule(4);
            ctx.save(); ctx.strokeStyle = "rgba(56, 189, 248, 0.7)"; ctx.lineWidth = 1.5; ctx.setLineDash([6, 4]);
            ctx.beginPath();
            ctx.moveTo(ox, oy - range * camZoom); ctx.lineTo(ox + range * camZoom, oy);
            ctx.lineTo(ox, oy + range * camZoom); ctx.lineTo(ox - range * camZoom, oy);
            ctx.closePath(); ctx.stroke(); ctx.restore();
        } else if (pendingCityProd.unitType === 5 && inGrid) {
            const hx = camPanX + (hoverCell.x + 0.5) * camZoom, hy = camPanY + (hoverCell.y + 0.5) * camZoom;
            ctx.save(); ctx.fillStyle = "rgba(249, 115, 22, 0.16)"; ctx.strokeStyle = "rgba(251, 146, 60, 0.85)"; ctx.lineWidth = 1.6;
            ctx.beginPath();
            ctx.moveTo(hx, hy - 4.5 * camZoom); ctx.lineTo(hx + 4.5 * camZoom, hy);
            ctx.lineTo(hx, hy + 4.5 * camZoom); ctx.lineTo(hx - 4.5 * camZoom, hy);
            ctx.closePath(); ctx.fill(); ctx.stroke(); ctx.restore();
        }
        if (inGrid) {
            drawArrowVector(ox, oy, camPanX + (hoverCell.x + 0.5) * camZoom, camPanY + (hoverCell.y + 0.5) * camZoom, "#38bdf8", true, 2);
            drawCursorPill("Fijar objetivo de produccion urbana", "rgba(26, 19, 13, 0.94)", "#38bdf8", "#bae6fd");
        }
        return;
    }

    if (campOriginCell) {
        const ox = camPanX + (campOriginCell.x + 0.5) * camZoom;
        const oy = camPanY + (campOriginCell.y + 0.5) * camZoom;

        if (inGrid) {
            const hx = camPanX + (hoverCell.x + 0.5) * camZoom;
            const hy = camPanY + (hoverCell.y + 0.5) * camZoom;
            if (campAction === "invade") {
                // Previsualizacion del rayo de Bresenham
                const pts = computeLinePoints(campOriginCell.x, campOriginCell.y, hoverCell.x, hoverCell.y);
                ctx.save();
                ctx.fillStyle = "rgba(250, 204, 21, 0.24)";
                for (const p of pts) {
                    ctx.fillRect(camPanX + p.x * camZoom, camPanY + p.y * camZoom, camZoom, camZoom);
                }
                ctx.restore();
                drawArrowVector(ox, oy, hx, hy, "#facc15", true, 2.2);
                const cost = Module._get_invasion_cost ? Module._get_invasion_cost(campOriginCell.x, campOriginCell.y) : 20;
                const cd = Module._get_action_cooldown ? Module._get_action_cooldown(pTeam, 1) : 0;
                const fastReady = cd > 0 && treas >= cost * 2;
                const ready = (treas >= cost && cd === 0) || fastReady;
                drawCursorPill(
                    fastReady ? `Invasion rapida (${cost * 2} sum.)` : (ready ? `Invadir (${cost} sum.)` : `Encolar invasion (${cost} sum.${cd > 0 ? `, CD ${cd}t` : ""})`),
                    "rgba(26, 19, 13, 0.94)",
                    ready ? "#22c55e" : "#f59e0b",
                    ready ? "#86efac" : "#fde68a"
                );
            } else if (campAction === "directed") {
                drawArrowVector(ox, oy, hx, hy, "#38bdf8", true, 2);
                const lvl = campSendLevel;
                const cost = lvl === 0 ? 5 : (lvl === 1 ? 12 : 25);
                const surPct = Module._get_dispatch_surplus_pct ? Module._get_dispatch_surplus_pct(campOriginCell.x, campOriginCell.y, lvl) : 100;
                const cd = Module._get_action_cooldown ? Module._get_action_cooldown(pTeam, 0) : 0;
                const meta = new Uint16Array(Module.HEAPU16.buffer, Module._get_meta_buffer(), w * h * 4);
                const hFlags = meta[(hoverCell.y * w + hoverCell.x) * 4 + 2];
                const hTeam = Module._get_cell_team(hoverCell.x, hoverCell.y);
                const isRear = hTeam > 0 && hTeam !== pTeam && (hFlags & 16384) !== 0;
                const fastReady = cd > 0 && treas >= cost * 2 && surPct >= 100;
                const ready = (treas >= cost && cd === 0 && surPct >= 100) || fastReady;
                const suffix = isRear ? " · Retaguardia vulnerable (+XP)" : "";
                drawCursorPill(
                    (fastReady ? `Envio rapido (${cost * 2} sum.)` : (ready ? `Enviar (${cost} sum.)` : `Encolar (${cost} sum., exc. ${surPct}%)`)) + suffix,
                    "rgba(26, 19, 13, 0.94)",
                    isRear ? "#f472b6" : (ready ? "#22c55e" : "#f59e0b"),
                    isRear ? "#fbcfe8" : (ready ? "#86efac" : "#fde68a")
                );
            } else if (campAction === "fortify") {
                const pts = computeLinePoints(campOriginCell.x, campOriginCell.y, hoverCell.x, hoverCell.y).slice(0, 7);
                let validCnt = 0;
                ctx.save();
                for (const p of pts) {
                    const okCell = Module._get_cell_team(p.x, p.y) === pTeam && Module._get_cell_terrain(p.x, p.y) === 1;
                    if (okCell) validCnt++;
                    ctx.fillStyle = okCell ? "rgba(148, 163, 184, 0.55)" : "rgba(239, 68, 68, 0.2)";
                    ctx.strokeStyle = okCell ? "#e2e8f0" : "rgba(239, 68, 68, 0.45)";
                    ctx.lineWidth = 1.3;
                    ctx.fillRect(camPanX + p.x * camZoom, camPanY + p.y * camZoom, camZoom, camZoom);
                    ctx.strokeRect(camPanX + p.x * camZoom + 0.5, camPanY + p.y * camZoom + 0.5, camZoom - 1, camZoom - 1);
                }
                ctx.restore();
                const cost = Module._get_fortify_line_cost ? Module._get_fortify_line_cost(campOriginCell.x, campOriginCell.y, hoverCell.x, hoverCell.y, pTeam) : validCnt * 25;
                const cd = Module._get_action_cooldown ? Module._get_action_cooldown(pTeam, 2) : 0;
                const ready = cost > 0 && treas >= cost && cd === 0;
                drawCursorPill(
                    cost === 0 ? "Sin celdas H propias en linea" : `Fortificar (${validCnt} bastiones, 120t): ${cost} sum.${cd > 0 ? ` · CD ${cd}t` : ""}`,
                    "rgba(26, 19, 13, 0.94)",
                    ready ? "#22c55e" : "#ef4444",
                    ready ? "#86efac" : "#fca5a5"
                );
            } else if (campAction === "road") {
                const pts = computeLinePoints(campOriginCell.x, campOriginCell.y, hoverCell.x, hoverCell.y);
                let nCount = 0;
                ctx.save();
                for (const p of pts) {
                    const isN = Module._get_cell_terrain(p.x, p.y) === 0;
                    if (isN) nCount++;
                    ctx.fillStyle = isN ? "rgba(253, 230, 138, 0.55)" : "rgba(148, 163, 184, 0.18)";
                    ctx.strokeStyle = isN ? "#facc15" : "rgba(148, 163, 184, 0.35)";
                    ctx.lineWidth = 1.2;
                    ctx.fillRect(camPanX + p.x * camZoom, camPanY + p.y * camZoom, camZoom, camZoom);
                    ctx.strokeRect(camPanX + p.x * camZoom + 0.5, camPanY + p.y * camZoom + 0.5, camZoom - 1, camZoom - 1);
                }
                ctx.restore();
                const cost = Module._get_road_line_cost ? Module._get_road_line_cost(campOriginCell.x, campOriginCell.y, hoverCell.x, hoverCell.y) : nCount * 10;
                const cd = Module._get_action_cooldown ? Module._get_action_cooldown(pTeam, 3) : 0;
                const ready = cost > 0 && treas >= cost && cd === 0;
                drawCursorPill(
                    cost === 0 ? "Sin terreno N en esta linea" : `Camino T: ${cost} sum. (${nCount} celdas${cd > 0 ? `, CD ${cd}t` : ""})`,
                    "rgba(26, 19, 13, 0.94)",
                    ready ? "#22c55e" : "#ef4444",
                    ready ? "#86efac" : "#fca5a5"
                );
            } else {
                drawArrowVector(ox, oy, hx, hy, "#38bdf8", true, 2);
            }
        }
        return;
    }

    // Indicador previo al primer clic para acciones con costo dinamico o requisito previo
    if (!inGrid || campCityPaused) return;
    const hTeam = Module._get_cell_team(hoverCell.x, hoverCell.y);
    if (campAction === "invade" && hTeam === pTeam && Module._get_invasion_cost) {
        const cost = Module._get_invasion_cost(hoverCell.x, hoverCell.y);
        const cd = Module._get_action_cooldown ? Module._get_action_cooldown(pTeam, 1) : 0;
        const fastOk = cd > 0 && treas >= cost * 2;
        const ok = (treas >= cost && cd === 0) || fastOk;
        drawCursorPill(
            fastOk ? `Invasion rapida: ${cost * 2} sum. (Listo)` : (ok ? `Invasion: ${cost} sum. (Listo)` : `Invasion: ${cost} sum. (${cd > 0 ? `CD ${cd}t` : "Faltan sum."} · Encolable)`),
            "rgba(26, 19, 13, 0.94)",
            ok ? "#22c55e" : "#ef4444",
            ok ? "#86efac" : "#fca5a5"
        );
    } else if (campAction === "directed" && hTeam === pTeam && Module._get_dispatch_surplus_pct) {
        const lvl = campSendLevel;
        const cost = lvl === 0 ? 5 : (lvl === 1 ? 12 : 25);
        const surPct = Module._get_dispatch_surplus_pct(hoverCell.x, hoverCell.y, lvl);
        const cd = Module._get_action_cooldown ? Module._get_action_cooldown(pTeam, 0) : 0;
        const fastOk = cd > 0 && treas >= cost * 2 && surPct >= 100;
        const ok = (treas >= cost && cd === 0 && surPct >= 100) || fastOk;
        drawCursorPill(
            fastOk ? `Envio rapido: ${cost * 2} sum. (Listo)` : (ok ? `Excedente: 100% · ${cost} sum. (Listo)` : `Excedente: ${surPct}% · ${cost} sum. (Encolable)`),
            "rgba(26, 19, 13, 0.94)",
            ok ? "#22c55e" : "#f59e0b",
            ok ? "#86efac" : "#fde68a"
        );
    }
}

function renderTimelineTree() {
    const count = Module._get_history_node_count();
    document.getElementById("lblTreeNodes").textContent = `Nodos: ${count}`;
    if (count <= 0) return;

    const ptr = Module._get_history_tree_ptr();
    const raw = new Int32Array(Module.HEAP32.buffer, ptr, count * 5);

    const nodes = [];
    const childrenMap = {};
    for (let i = 0; i < count; i++) {
        const id = raw[i * 5 + 0];
        const parentId = raw[i * 5 + 1];
        const tick = raw[i * 5 + 2];
        const kind = raw[i * 5 + 3];
        const isCurrent = raw[i * 5 + 4] === 1;
        nodes.push({ id, parentId, tick, kind, isCurrent, depth: 0, lane: 0 });
        if (!childrenMap[parentId]) childrenMap[parentId] = [];
        childrenMap[parentId].push(id);
    }

    let nextLane = 0;
    let maxDepth = 0;
    function layoutSubtree(id, depth, lane) {
        const node = nodes[id];
        node.depth = depth;
        node.lane = lane;
        if (depth > maxDepth) maxDepth = depth;
        const kids = childrenMap[id] || [];
        kids.forEach((childId, idx) => {
            const childLane = idx === 0 ? lane : ++nextLane;
            layoutSubtree(childId, depth + 1, childLane);
        });
    }
    layoutSubtree(0, 0, 0);

    const stepX = 36;
    const stepY = 20;
    const padX = 20;
    const padY = 18;
    timelineCanvas.width = Math.max(timelineCanvas.parentElement.clientWidth, (maxDepth + 2) * stepX + padX);
    timelineCanvas.height = Math.max(60, (nextLane + 1) * stepY + padY * 2);

    timeCtx.fillStyle = "#17110c";
    timeCtx.fillRect(0, 0, timelineCanvas.width, timelineCanvas.height);

    timeCtx.strokeStyle = "#7c664c";
    timeCtx.lineWidth = 1.5;
    for (const n of nodes) {
        if (n.parentId < 0) continue;
        const p = nodes[n.parentId];
        const x1 = padX + p.depth * stepX;
        const y1 = padY + p.lane * stepY;
        const x2 = padX + n.depth * stepX;
        const y2 = padY + n.lane * stepY;
        timeCtx.beginPath();
        timeCtx.moveTo(x1, y1);
        timeCtx.bezierCurveTo(x1 + stepX * 0.5, y1, x2 - stepX * 0.5, y2, x2, y2);
        timeCtx.stroke();
    }

    timelineNodePositions = [];
    for (const n of nodes) {
        const x = padX + n.depth * stepX;
        const y = padY + n.lane * stepY;
        const r = n.isCurrent ? 7 : 5;
        timelineNodePositions.push({ id: n.id, x, y, r: 10 });

        let fill = "#64748b";
        if (n.kind === 1) fill = "#3b82f6";
        else if (n.kind === 2) fill = "#f59e0b";
        if (n.isCurrent) fill = "#10b981";

        timeCtx.fillStyle = fill;
        timeCtx.beginPath();
        timeCtx.arc(x, y, r, 0, Math.PI * 2);
        timeCtx.fill();

        if (n.isCurrent) {
            timeCtx.strokeStyle = "#ffffff";
            timeCtx.lineWidth = 2;
            timeCtx.stroke();
            timelineCanvas.parentElement.scrollLeft = Math.max(0, x - timelineCanvas.parentElement.clientWidth + 80);
        }

        timeCtx.fillStyle = "#d6c7ac";
        timeCtx.font = "9px monospace";
        timeCtx.textAlign = "center";
        timeCtx.fillText(`T${n.tick}`, x, y + 14);
    }
}

timelineCanvas.addEventListener("click", (evt) => {
    const rect = timelineCanvas.getBoundingClientRect();
    const mx = evt.clientX - rect.left;
    const my = evt.clientY - rect.top;
    for (const np of timelineNodePositions) {
        if (Math.hypot(mx - np.x, my - np.y) <= np.r) {
            stopSimulation();
            if (Module._jump_to_history_node(np.id) === 1) {
                refreshTeamSelectors();
                recordTelemetryPoint();
                renderTimelineTree();
                renderAll();
            }
            break;
        }
    }
});

function refreshTeamSelectors() {
    const count = Module._get_team_count();
    const selBrush = document.getElementById("selActiveTeamBrush");
    const selCfg = document.getElementById("selConfigTeam");
    const prevBrush = selBrush.value;
    const prevCfg = selCfg.value;

    selBrush.innerHTML = "";
    selCfg.innerHTML = "";
    for (let t = 1; t <= count; t++) {
        if (Module._is_team_active(t) === 1) {
            const o1 = document.createElement("option");
            o1.value = t; o1.textContent = `Equipo ${t}`;
            selBrush.appendChild(o1);
            const o2 = document.createElement("option");
            o2.value = t; o2.textContent = `Equipo ${t}`;
            selCfg.appendChild(o2);
        }
    }
    if (prevBrush && selBrush.querySelector(`option[value="${prevBrush}"]`)) selBrush.value = prevBrush;
    if (prevCfg && selCfg.querySelector(`option[value="${prevCfg}"]`)) selCfg.value = prevCfg;
    loadTeamConfigToUI();
}

function loadTeamConfigToUI() {
    const t = Number(document.getElementById("selConfigTeam").value);
    if (!t) return;
    document.getElementById("inpTeamColor").value = getTeamHexColor(t);
    for (let d = 0; d < 4; d++) document.getElementById(`cfgDir${d}`).value = Math.round(Module._get_team_config_param(t, d));
    for (const f of TEAM_CONFIG_FIELDS) {
        const v = Module._get_team_config_param(t, f.idx);
        const el = document.getElementById(f.id);
        if (!el) continue;
        if (f.type === "bool") el.checked = v >= 0.5;
        else if (f.type === "int") el.value = Math.round(v);
        else el.value = Number(v).toFixed(f.dec);
    }
}

function serializeCurrentWorld() {
    const w = Module._get_width();
    const h = Module._get_height();
    const teamCount = Module._get_team_count();
    const teams = [];

    for (let t = 1; t <= teamCount; t++) {
        if (Module._is_team_active(t) !== 1) continue;
        const entry = { id: t, color: getTeamHexColor(t), order: [0, 1, 2, 3].map(d => Math.round(Module._get_team_config_param(t, d))) };
        for (const f of TEAM_CONFIG_FIELDS) {
            const v = Module._get_team_config_param(t, f.idx);
            entry[f.key] = f.type === "bool" ? v >= 0.5 : (f.type === "int" ? Math.round(v) : v);
        }
        teams.push(entry);
    }

    const rle = [];
    let lastKey = null, runCount = 0, lastTuple = null;
    for (let y = 0; y < h; y++) {
        for (let x = 0; x < w; x++) {
            const terrain = Module._get_cell_terrain(x, y);
            const team = Module._get_cell_team(x, y);
            const troopsFP = Module._get_cell_troops_fp(x, y);
            const growth = Module._get_cell_growth_factor(x, y);
            const flowDir = Module._get_cell_flow_dir(x, y);
            const elev = (terrain === 0 && Module._get_cell_elevation) ? Module._get_cell_elevation(x, y) : 0;
            const key = `${terrain}|${team}|${troopsFP}|${growth}|${flowDir}|${elev}`;
            if (key === lastKey) {
                runCount++;
            } else {
                if (lastTuple) rle.push([runCount, ...lastTuple]);
                lastKey = key;
                lastTuple = [terrain, team, troopsFP, growth, flowDir, elev];
                runCount = 1;
            }
        }
    }
    if (lastTuple) rle.push([runCount, ...lastTuple]);
    return { version: 4, width: w, height: h, teams, rle };
}

function loadSerializedWorld(data) {
    stopSimulation();
    Module._init_blank_map(data.width, data.height);

    if (Array.isArray(data.teams)) {
        for (const tc of data.teams) {
            const rgb = hexToRgb(tc.color || "#3b82f6");
            Module._set_team_color(tc.id, rgb.r, rgb.g, rgb.b);
            const args = TEAM_CONFIG_FIELDS.map(f => {
                const raw = tc[f.key] !== undefined ? tc[f.key] : f.def;
                return f.type === "bool" ? (raw ? 1 : 0) : raw;
            });
            Module._set_team_config(tc.id, tc.order[0], tc.order[1], tc.order[2], tc.order[3], ...args);
        }
    }

    let cellIdx = 0;
    const w = data.width;
    for (const run of data.rle) {
        const count = run[0];
        const terrain = run[1];
        const team = run[2];
        const troopsFP = run[3] || 1024;
        const growth = run.length > 4 ? run[4] : 64;
        const flowDir = run.length > 5 ? run[5] : 3;
        const elev = run.length > 6 ? run[6] : 0;
        for (let i = 0; i < count; i++) {
            const gx = cellIdx % w, gy = Math.floor(cellIdx / w);
            Module._set_cell_exact(gx, gy, terrain, team, troopsFP, growth, flowDir);
            if (terrain === 0 && elev > 0 && Module._set_cell_elevation) {
                Module._set_cell_elevation(gx, gy, elev);
            }
            cellIdx++;
        }
    }

    Module._commit_edit_transaction();
    telemetryHistory = [];
    refreshTeamSelectors();
    resetCamera();
    recordTelemetryPoint();
    renderTimelineTree();
    renderAll();
}

function getSavedScenariosMap() {
    try { return JSON.parse(localStorage.getItem(STORAGE_SCENARIOS_KEY) || "{}"); }
    catch (_) { return {}; }
}

function refreshScenarioDropdown() {
    const sel = document.getElementById("selScenario");
    const prev = sel.value;
    sel.innerHTML = `
        <option value="__sandbox">Sandbox Organico y Ciudades (80x60)</option>
        <option value="__sandbox_large">Prueba de Rendimiento (250x250)</option>
        <option value="__sandbox_xl">Prueba Extrema (400x400)</option>
        <option value="__xor_10">Compuerta XOR (A=1, B=0)</option>
        <option value="__xor_01">Compuerta XOR (A=0, B=1)</option>
        <option value="__xor_11">Compuerta XOR (A=1, B=1)</option>
        <option value="__xor_00">Compuerta XOR (A=0, B=0)</option>
    `;
    const saved = getSavedScenariosMap();
    for (const name of Object.keys(saved)) {
        const opt = document.createElement("option");
        opt.value = "custom:" + name;
        opt.textContent = "[Guardado] " + name;
        sel.appendChild(opt);
    }
    if (prev && sel.querySelector(`option[value="${prev}"]`)) sel.value = prev;
}

function recordTelemetryPoint() {
    if (appGameMode !== "sandbox") return;
    const count = Module._get_team_count();
    const areas = {};
    for (let t = 1; t <= count; t++) {
        if (Module._is_team_active(t) === 1) areas[t] = Module._get_team_area(t);
    }
    telemetryHistory.push({ tick: Module._get_tick(), areas });
    if (telemetryHistory.length > MAX_HISTORY_POINTS) telemetryHistory.shift();
    renderTelemetry();
}

function renderTelemetry() {
    const tbody = document.getElementById("telemetryTableBody");
    tbody.innerHTML = "";
    const count = Module._get_team_count();
    const activeTeams = [];

    for (let t = 1; t <= count; t++) {
        if (Module._is_team_active(t) === 1) {
            activeTeams.push(t);
            const tr = document.createElement("tr");
            tr.innerHTML = `
                <td><span class="swatch" style="background:${getTeamHexColor(t)}"></span>Eq.${t}</td>
                <td>${Module._get_team_nation_count(t)}</td>
                <td>${Module._get_team_city_count(t)}</td>
                <td>${Module._get_team_area(t)}</td>
                <td>${Module._get_team_troops(t).toFixed(1)}</td>
            `;
            tbody.appendChild(tr);
        }
    }

    const cw = telemetryCanvas.width, ch = telemetryCanvas.height;
    telCtx.fillStyle = "#17110c";
    telCtx.fillRect(0, 0, cw, ch);
    if (telemetryHistory.length < 2) return;

    let maxArea = 10;
    for (const pt of telemetryHistory) {
        for (const t of activeTeams) {
            if ((pt.areas[t] || 0) > maxArea) maxArea = pt.areas[t];
        }
    }
    const pad = 8;
    const stepX = (cw - pad * 2) / (telemetryHistory.length - 1);
    for (const t of activeTeams) {
        telCtx.strokeStyle = getTeamHexColor(t);
        telCtx.lineWidth = 2;
        telCtx.beginPath();
        telemetryHistory.forEach((pt, idx) => {
            const x = pad + idx * stepX;
            const y = ch - pad - ((pt.areas[t] || 0) / maxArea) * (ch - pad * 2);
            if (idx === 0) telCtx.moveTo(x, y); else telCtx.lineTo(x, y);
        });
        telCtx.stroke();
    }
}

function pollActionEvents(dt) {
    if (!isTacticalMode() || !Module._get_action_event_count) return;
    const cnt = Module._get_action_event_count();
    if (cnt > 0) {
        const arr = new Int32Array(Module.HEAP32.buffer, Module._get_action_event_ptr(), cnt * 5);
        const pTeam = getPlayerTeamId();
        for (let i = 0; i < cnt; i++) {
            const seq = arr[i * 5 + 0];
            if (seq <= lastEventSeq) continue;
            lastEventSeq = seq;
            const teamId = arr[i * 5 + 1], kind = arr[i * 5 + 2], x = arr[i * 5 + 3], y = arr[i * 5 + 4];
            actionRipples.push({ teamId, kind, x, y, age: 0, maxAge: 1.5 });
            const who = teamId === pTeam ? "Tu nacion" : `Equipo ${teamId}`;
            actionFeedLog.unshift({ text: `${who} · ${ACTION_EVENT_LABELS[kind] || "Accion"}`, color: getTeamHexColor(teamId) });
            if (actionFeedLog.length > 4) actionFeedLog.pop();
            const feedEl = document.getElementById("actionFeed");
            if (feedEl) {
                feedEl.innerHTML = actionFeedLog.map(f => `<div class="feed-item" style="border-left-color:${f.color}">${f.text}</div>`).join("");
            }
        }
    }
    for (let i = actionRipples.length - 1; i >= 0; i--) {
        actionRipples[i].age += dt;
        if (actionRipples[i].age >= actionRipples[i].maxAge) actionRipples.splice(i, 1);
    }
}

function resetActionFeedback() {
    actionRipples = [];
    actionFeedLog = [];
    const feedEl = document.getElementById("actionFeed");
    if (feedEl) feedEl.innerHTML = "";
}

function updatePauseBanner() {
    const pb = document.getElementById("pauseBanner");
    if (pb) pb.classList.toggle("hidden", !isTacticalMode() || isRunning || campCityPaused);
}

function simulationLoop(timestamp) {
    if (!isRunning) return;
    const dt = lastAnimTs ? Math.min(0.1, (timestamp - lastAnimTs) / 1000) : 0.016;
    lastAnimTs = timestamp;
    const fps = isTacticalMode()
        ? (campFastForward ? 18 : 6)
        : Number(document.getElementById("rngFps").value);
    let stepped = false;
    if (timestamp - lastFrameTime >= 1000 / fps) {
        lastFrameTime = timestamp;
        const batch = isTacticalMode() ? 1 : Number(document.getElementById("rngBatch").value);
        const recUndo = isTacticalMode() ? 0 : (document.getElementById("chkTickUndo").checked ? 1 : 0);
        Module._step_batch(batch, recUndo);
        if (appGameMode === "sandbox") {
            recordTelemetryPoint();
            if (recUndo) renderTimelineTree();
        }
        stepped = true;
        if (isTacticalMode()) {
            if (Module._poll_tutorial_pause && Module._poll_tutorial_pause() > 0) {
                stopSimulation();
            }
            checkTacticalEndUI();
        }
    }
    const hadRipples = actionRipples.length > 0;
    pollActionEvents(dt);
    if (stepped || hadRipples || actionRipples.length > 0) renderAll();
    animFrameId = requestAnimationFrame(simulationLoop);
}

function startSimulation() {
    if (isRunning) return;
    isRunning = true;
    btnPlay.textContent = "Pausar";
    if (btnTacticalPause) btnTacticalPause.textContent = "Pausar";
    updatePauseBanner();
    lastFrameTime = performance.now();
    lastAnimTs = lastFrameTime;
    animFrameId = requestAnimationFrame(simulationLoop);
}

function stopSimulation() {
    isRunning = false;
    btnPlay.textContent = "Iniciar";
    if (btnTacticalPause) btnTacticalPause.textContent = "Reanudar";
    updatePauseBanner();
    if (animFrameId !== null) {
        cancelAnimationFrame(animFrameId);
        animFrameId = null;
    }
}

function setActiveTool(tool) {
    activeTool = tool;
    document.querySelectorAll(".tool-btn").forEach(b => b.classList.toggle("active-tool", b.dataset.tool === tool));
    document.getElementById("shapeFillRow").style.display = (tool === "rect" || tool === "circle") ? "flex" : "none";
    document.getElementById("dispatchControls").style.display = (tool === "dispatch") ? "block" : "none";
    canvas.style.cursor = (tool === "pan") ? "grab" : "crosshair";
}

function setTacticalAction(action) {
    campOriginCell = null;
    pendingCityProd = null;
    const hint = document.getElementById("lblCampActionHint");

    if (action === "city") {
        stopSimulation();
        Module._compute_city_candidates(getPlayerTeamId());
        campCityPaused = true;
        document.getElementById("cityPauseBanner").classList.add("visible");
        hint.textContent = "Seleccione una celda candidata verde para fundar una nueva Ciudad (60 suministros).";
        renderAll();
        return;
    }

    if (campCityPaused) {
        campCityPaused = false;
        document.getElementById("cityPauseBanner").classList.remove("visible");
        startSimulation();
    }

    campAction = action;
    document.querySelectorAll(".camp-tool").forEach(b => b.classList.toggle("active-tool", b.dataset.ctool === action));

    const ctxBar = document.getElementById("tacticalContextBar");
    const groups = {
        directed: document.getElementById("ctxDirected"),
        invade: document.getElementById("ctxInvade")
    };
    Object.values(groups).forEach(el => el?.classList.remove("active"));
    if (groups[action]) {
        groups[action].classList.add("active");
        ctxBar.classList.add("visible");
    } else {
        ctxBar.classList.remove("visible");
    }

    const hints = {
        directed: "Envio dirigido: requiere excedente local de tropas. Haga clic sobre cualquier ciudad propia para producir unidades.",
        invade: "Invasion Bresenham: clic en su nacion y luego en el punto destino. Si aun falta costo o CD, se encola.",
        road: "Camino T en linea recta (10 sum./celda N): haga clic en el punto inicial y luego en el punto final.",
        fortify: "Linea Fortificada temporal (120t, max 7 celdas, 25 sum./celda): clic en inicio y fin sobre territorio propio."
    };
    hint.textContent = hints[action] || "Seleccione una accion tactica.";
    renderAll();
}

function getMaterialAuxParam() {
    const mode = Number(document.getElementById("selMaterial").value);
    if (mode === 9) return Number(document.getElementById("selFlowDir").value);
    if (mode === 10) return Number(document.getElementById("rngGrowthBrush").value);
    return 0;
}

function applyBrushPoint(x, y) {
    const mode = Number(document.getElementById("selMaterial").value);
    const teamId = Number(document.getElementById("selActiveTeamBrush").value) || 1;
    Module._paint_cell_raw(x, y, mode, teamId, getMaterialAuxParam());
}

function updateInspectorText(cell) {
    const terrain = Module._get_cell_terrain(cell.x, cell.y);
    const team = Module._get_cell_team(cell.x, cell.y);
    const troops = Module._get_cell_troops_fp(cell.x, cell.y) / 1024;
    const cityDist = Module._get_cell_city_dist(cell.x, cell.y);
    const supplyStr = cityDist === 255 ? "Sin ciudad" : `${cityDist} celdas`;

    if (isTacticalMode()) {
        const w = Module._get_width(), h = Module._get_height();
        const meta = new Uint16Array(Module.HEAPU16.buffer, Module._get_meta_buffer(), w * h * 4);
        const flags = meta[(cell.y * w + cell.x) * 4 + 2];
        const entrench = Module._get_cell_entrench ? Module._get_cell_entrench(cell.x, cell.y) : 0;
        const tags = [];
        if (flags & 512) tags.push("Cabeza de playa");
        if (flags & 32) tags.push("Desorganizada");
        if (flags & 8192) tags.push("Aura Bastion +35%");
        if (flags & 4096) tags.push("Sin ciudad");
        if (flags & 16384) tags.push("Retaguardia vulnerable");
        let extra = "";
        if (team > 0 && Module._get_cell_attack_mult) {
            extra += ` | Atq. nacion: ${Module._get_cell_attack_mult(cell.x, cell.y).toFixed(2)}x`;
        }
        if (campAction === "invade" && team === getPlayerTeamId() && Module._get_invasion_cost) {
            const dynCost = Module._get_invasion_cost(cell.x, cell.y);
            if (dynCost > 0) extra += ` | Costo invasion: ${dynCost} sum.`;
        }
        if (tags.length > 0) extra += ` | [${tags.join(", ")}]`;
        lblInspector.textContent =
            `(${cell.x}, ${cell.y}) | ${TERRAIN_NAMES[terrain]} | Eq: ${team || "-"} | ` +
            `Tropas: ${troops.toFixed(1)} | Atrinch.: ${entrench}t | Dist. Ciudad: ${supplyStr}${extra}`;
    } else {
        const nId = Module._get_cell_nation_id(cell.x, cell.y);
        const nSize = Module._get_cell_nation_size(cell.x, cell.y);
        const gf = Module._get_cell_growth_factor(cell.x, cell.y);
        lblInspector.textContent =
            `(${cell.x}, ${cell.y}) | ${TERRAIN_NAMES[terrain]} | Fertilidad: ${(gf / 64).toFixed(2)}x | ` +
            `Eq: ${team || "-"} | Nacion #${nId} (${nSize}) | Tropas: ${troops.toFixed(1)} | Dist. Ciudad: ${supplyStr}`;
    }
}

function refreshTacticalHUD() {
    if (!isTacticalMode()) return;
    const pTeam = getPlayerTeamId();
    const treas = Module._get_team_treasury(pTeam);
    const inc = Module._get_team_income(pTeam);
    const prodCities = Module._get_team_productive_cities(pTeam);
    const totCities = Module._get_team_city_count(pTeam);

    const elT = document.getElementById("lblTreasury");
    const elI = document.getElementById("lblIncome");
    const supCap = Module._get_team_supply_cap ? Module._get_team_supply_cap(pTeam) : 350;
    if (elT) elT.textContent = `${Math.floor(treas)}/${supCap}`;
    if (elI) elI.textContent = `${inc >= 0 ? "+" : ""}${inc.toFixed(1)}`;
    const sPill = document.getElementById("supplyPill");
    if (sPill) sPill.classList.toggle("deficit", inc < 0 || treas > supCap);
    if (Module._get_team_cohesion && Module._get_team_collapse_ticks) {
        const coh = Module._get_team_cohesion(pTeam);
        const colT = Module._get_team_collapse_ticks(pTeam);
        const elC = document.getElementById("lblCohesion");
        const elCT = document.getElementById("lblCollapseTag");
        if (elC) elC.textContent = `${coh}%`;
        if (elCT) elCT.textContent = colT > 0 ? ` · COLAPSO ${colT}t` : "";
    }
    if (lblTacticalCities) lblTacticalCities.textContent = `${prodCities}/${totCities}`;

    if (Module._get_team_experience && Module._get_team_xp_bonus_pct) {
        const elXP = document.getElementById("lblXP");
        const elXPB = document.getElementById("lblXpBonus");
        if (elXP) elXP.textContent = Module._get_team_experience(pTeam).toFixed(1);
        if (elXPB) elXPB.textContent = `+${Module._get_team_xp_bonus_pct(pTeam)}%`;
    }

    if (Module._get_queued_order_count) {
        const qCount = Module._get_queued_order_count();
        const btnQ = document.getElementById("btnClearQueue");
        const lblQ = document.getElementById("lblQueueCount");
        if (lblQ) lblQ.textContent = String(qCount);
        if (btnQ) btnQ.classList.toggle("has-items", qCount > 0);
    }

    if (appGameMode === "survival") {
        const wEl = document.getElementById("lblWave");
        if (wEl && Module._get_survival_wave) wEl.textContent = String(Module._get_survival_wave());
        const iEl = document.getElementById("lblSurvivalIsland");
        if (iEl && Module._get_survival_island) iEl.textContent = String(Module._get_survival_island());
    }

    const invEl = document.getElementById("lblInvasionStatus");
    if (invEl && Module._get_team_invasion_ticks) {
        const remInv = Module._get_team_invasion_ticks(pTeam);
        invEl.textContent = remInv > 0 ? `Ofensiva activa: ${remInv}t` : "";
    }

    if (Module._get_team_posture) {
        const pos = Module._get_team_posture(pTeam);
        document.querySelectorAll(".posture-btn").forEach(b => {
            b.classList.toggle("active-posture", Number(b.dataset.posture) === pos);
        });
    }

    // Actualizar enfriamientos y disponibilidad de suministros en la paleta tactica
    const sendLvl = campSendLevel;
    const sendCost = sendLvl === 0 ? 5 : (sendLvl === 1 ? 12 : 25);
    const minToolCost = { directed: sendCost, invade: 20, road: 10, city: 60, fortify: 25 };
    document.querySelectorAll(".pal-btn.camp-tool").forEach(btn => {
        const tool = btn.dataset.ctool;
        const cdAttr = btn.dataset.cd;
        const rem = (cdAttr !== undefined && Module._get_action_cooldown) ? Module._get_action_cooldown(pTeam, Number(cdAttr)) : 0;
        const cdSpan = btn.querySelector(".pal-cd");
        if (rem > 0) {
            btn.classList.add("cooling");
            if (cdSpan) cdSpan.textContent = `CD ${rem}t`;
        } else {
            btn.classList.remove("cooling");
            if (cdSpan) cdSpan.textContent = "";
        }
        const reqCost = minToolCost[tool] || 0;
        const canAfford = treas >= reqCost;
        const fastAfford = rem > 0 && (tool === "directed" || tool === "invade") && treas >= reqCost * 2;
        btn.classList.toggle("unaffordable", !canAfford);
        btn.classList.toggle("affordable-ready", (canAfford && rem === 0) || fastAfford);
    });

    const btnAutoC = document.getElementById("btnToggleAutoCity");
    if (btnAutoC && Module._get_player_auto_city) {
        const acOn = Module._get_player_auto_city() === 1;
        btnAutoC.classList.toggle("active-auto", acOn);
        btnAutoC.textContent = acOn ? "Auto-Ciudad: ON" : "Auto-Ciudad: OFF";
    }

    // Evaluar mejoras e investigacion del tanque + auto-despliegue al desbloquear una nueva opcion
    let affordableMask = 0;
    let permUpgMask = 0;
    const curXP = Module._get_team_experience ? Module._get_team_experience(pTeam) : 0;
    if (Module._is_unit_researched && Module._get_unit_research_cost) {
        const tankCd = Module._get_tank_cooldown ? Module._get_tank_cooldown(pTeam) : 0;
        const resDefs = [
            { id: "btnResearchPlane", type: 2, label: "Avion", bit: 11 },
            { id: "btnResearchArtillery", type: 5, label: "Artilleria", bit: 12 },
            { id: "btnResearchTank", type: 1, label: "Tanque", bit: 6 }
        ];
        let allUnlocked = true;
        for (const rd of resDefs) {
            const done = Module._is_unit_researched(pTeam, rd.type) === 1;
            if (!done) allUnlocked = false;
            const cost = Module._get_unit_research_cost(rd.type);
            const xpReq = Module._get_unit_research_xp_req(rd.type);
            const canRes = !done && treas >= cost && curXP >= xpReq;
            if (canRes) affordableMask |= (1 << rd.bit);
            const b = document.getElementById(rd.id);
            if (b) {
                b.classList.toggle("affordable", canRes);
                if (done) {
                    b.textContent = (rd.type === 1 && tankCd > 0)
                        ? `Tanque Desbloqueado (Recarga: ${tankCd}t)`
                        : `${rd.label} Desbloqueado (Listo en Ciudad)`;
                    b.disabled = true;
                } else {
                    b.textContent = `Investigar ${rd.label} — ${cost} sum. · ${xpReq} Exp`;
                    b.disabled = !canRes;
                }
            }
        }
        const cardRes = document.getElementById("tankResearchCard");
        if (cardRes) cardRes.classList.toggle("unlocked", allUnlocked);
    }

    document.querySelectorAll(".buy-upg-btn").forEach(btn => {
        const s = Number(btn.dataset.stat);
        const lvl = Module._get_upgrade_level(s);
        const cost = Module._get_upgrade_cost(s);
        const ok = cost > 0 && treas >= cost;
        if (ok) { affordableMask |= (1 << s); permUpgMask |= (1 << s); }
        btn.classList.toggle("affordable", ok);
        if (cost === 0) {
            btn.textContent = `${UPGRADE_LABELS[s]} — MAX (Nv.5)`;
            btn.disabled = true;
        } else {
            btn.textContent = `${UPGRADE_LABELS[s]} — Nv.${lvl} (${cost} sum.)`;
            btn.disabled = !ok;
        }
    });

    const btnDrills = document.getElementById("btnMilitaryDrills");
    if (btnDrills && Module._get_military_drills_cost) {
        const dCost = Module._get_military_drills_cost();
        const dOk = treas >= dCost;
        if (dOk) affordableMask |= (1 << 7);
        btnDrills.textContent = `Maniobras de Estado Mayor (+4.0 Exp) — ${dCost} sum.`;
        btnDrills.classList.toggle("affordable", dOk);
        btnDrills.disabled = !dOk;
    }
    const btnRescue = document.getElementById("btnRescueOp");
    if (btnRescue && Module._get_rescue_operation_cost) {
        const rCost = Module._get_rescue_operation_cost();
        const rCd = Module._get_team_rescue_cooldown ? Module._get_team_rescue_cooldown(pTeam) : 0;
        const coh = Module._get_team_cohesion ? Module._get_team_cohesion(pTeam) : 100;
        const colT = Module._get_team_collapse_ticks ? Module._get_team_collapse_ticks(pTeam) : 0;
        const rOk = rCd === 0 && treas >= rCost && (colT > 0 || coh < 50);
        if (rOk) affordableMask |= (1 << 9);
        btnRescue.textContent = rCd > 0 ? `Operacion de Rescate (CD ${rCd}t)` : `Operacion de Rescate (+45 Coh.) — ${rCost} sum.`;
        btnRescue.classList.toggle("affordable", rOk);
        btnRescue.disabled = !rOk;
    }
    if (Module._get_hangar_level && Module._get_hangar_upgrade_cost) {
        const hLvl = Module._get_hangar_level();
        const hCost = Module._get_hangar_upgrade_cost();
        const hOk = hCost > 0 && treas >= hCost;
        if (hOk) affordableMask |= (1 << 10);
        const btnH = document.getElementById("btnUpgradeHangar");
        const cardH = document.getElementById("hangarResearchCard");
        if (cardH) cardH.classList.toggle("unlocked", hLvl >= 3);
        if (btnH) {
            btnH.classList.toggle("affordable", hOk);
            btnH.textContent = hCost === 0
                ? "Hangar al Maximo (3 veh./ciudad)"
                : (hLvl === 0 ? `Investigar Hangar (1 veh./ciudad) — ${hCost} sum.` : `Ampliar Hangar (${hLvl} -> ${hLvl + 1}/ciudad) — ${hCost} sum.`);
            btnH.disabled = !hOk;
        }
    }
    const btnDemob = document.getElementById("btnDemobilize");
    if (btnDemob && Module._get_team_demob_cooldown) {
        const dCd = Module._get_team_demob_cooldown(pTeam);
        btnDemob.textContent = dCd > 0 ? `Desmovilizacion de Emergencia (CD ${dCd}t)` : "Desmovilizacion de Emergencia (Gratis -> +Sum.)";
        btnDemob.disabled = dCd > 0;
        btnDemob.classList.toggle("deficit-alert", dCd === 0 && inc < 0);
    }
    const btnReq = document.getElementById("btnRequisition");
    if (btnReq && Module._get_team_req_cooldown && Module._get_team_cohesion) {
        const qCd = Module._get_team_req_cooldown(pTeam);
        const coh = Module._get_team_cohesion(pTeam);
        const colT = Module._get_team_collapse_ticks ? Module._get_team_collapse_ticks(pTeam) : 0;
        const qOk = qCd === 0 && colT === 0 && coh >= 40;
        btnReq.textContent = qCd > 0 ? `Requisa Nacional (CD ${qCd}t)` : "Requisa Nacional (-15% Coh. -> +160 sum.)";
        btnReq.disabled = !qOk;
        btnReq.classList.toggle("deficit-alert", qOk && inc < 0);
    }
    if (Module._get_hangar_count && Module._get_hangar_ptr) {
        const hBar = document.getElementById("hangarBar");
        const hSlots = document.getElementById("hangarSlots");
        const btnLaunch = document.getElementById("btnLaunchHangarAll");
        const hCnt = Module._get_hangar_count();
        const uNames = ["Inf", "Tanque", "Avion", "Bomba", "B+", "Artilleria", "Ing"];
        let readyCount = 0;
        if (hSlots) {
            let htmlSlots = "";
            if (hCnt > 0) {
                const hArr = new Int32Array(Module.HEAP32.buffer, Module._get_hangar_ptr(), hCnt * 8);
                for (let i = 0; i < hCnt; i++) {
                    const slotId = hArr[i * 8 + 0], ut = hArr[i * 8 + 1];
                    const ox = hArr[i * 8 + 2], oy = hArr[i * 8 + 3];
                    const tx = hArr[i * 8 + 4], ty = hArr[i * 8 + 5];
                    const hasT = tx >= 0 && ty >= 0;
                    if (hasT) readyCount++;
                    const selCls = selectedHangarSlot === slotId ? "active-tool" : "";
                    htmlSlots += `<button class="hangar-slot-btn ${selCls}" data-hslot="${slotId}" style="padding:0.2rem 0.45rem; font-size:0.72rem;" title="Ciudad (${ox},${oy})">${uNames[ut] || "U"}${hasT ? ` ->(${tx},${ty})` : " [Apuntar]"}</button>`;
                }
            }
            hSlots.innerHTML = htmlSlots;
            hSlots.querySelectorAll(".hangar-slot-btn").forEach(b => {
                b.onclick = () => {
                    selectedHangarSlot = Number(b.dataset.hslot);
                    campOriginCell = null;
                    closeCityPopup();
                    document.getElementById("lblCampActionHint").textContent = "Haga clic en el mapa para fijar el objetivo de esta unidad del Hangar.";
                    renderAll();
                };
            });
        }
        if (hBar) hBar.classList.toggle("visible", hCnt > 0);
        if (btnLaunch) btnLaunch.disabled = readyCount === 0;
    }
    if (activeCityPopup) renderCityPopup();
    const tutEl = document.getElementById("tutorialBanner");
    if (tutEl && Module._get_tutorial_phase) {
        const tp = Module._get_tutorial_phase();
        tutEl.classList.toggle("visible", tp > 0);
        if (tp > 0) {
            const TUT_TEXTS = [
                "",
                "Fase 1/5 (Posturas): Pulsa W (Expandir) y Espacio para absorber la tierra fertil verde. Luego usa Q (Consolidar) para ahorrar mantenimiento.",
                "Fase 2/5 (Caminos y Envio): Pulsa 3 (Camino T) y traza un puente sobre la franja oscura central para cruzar hacia el puesto enemigo.",
                "Fase 3/5 (Counter al Tanque): Un Tanque enemigo avanza hacia tu flanco. Pulsa 5 (Bastion) y traza una linea de bastiones delante de su ruta; luego pulsa Espacio.",
                "Fase 4/5 (Counter a la Artilleria): Una Artilleria enemiga bombardea tu frente. Haz clic sobre tu Ciudad dorada, fabrica un Avion de Infiltracion y apunta sobre la artilleria.",
                "Fase 5/5 (Hangar y Colapso): Abre el panel derecho para investigar Hangar y Tanque. Guarda unidades en tu ciudad, asigna objetivos sobre la capital enemiga y pulsa Lanzar Todo."
            ];
            const lblT = document.getElementById("lblTutorialText");
            if (lblT) lblT.textContent = TUT_TEXTS[tp] || "";
            const btnN = document.getElementById("btnTutorialNext");
            if (btnN) btnN.style.display = tp < 5 ? "inline-block" : "none";
        }
    }
    const btnReinf = document.getElementById("btnReinforceBorders");
    if (btnReinf && Module._get_reinforce_borders_cost) {
        const rCost = Module._get_reinforce_borders_cost();
        const rOk = treas >= rCost;
        if (rOk) affordableMask |= (1 << 8);
        btnReinf.textContent = `Movilizacion Fronteriza (+3 tropas/frente) — ${rCost} sum.`;
        btnReinf.classList.toggle("affordable", rOk);
        btnReinf.disabled = !rOk;
    }

    const handleBtn = document.getElementById("btnUpgradeHandle");
    if (handleBtn) handleBtn.classList.toggle("has-ready", affordableMask !== 0);
    const badge = document.getElementById("badgeUpgradesReady");
    if (badge) {
        const readyCount = document.querySelectorAll("#drawerUpgrades .affordable").length;
        badge.textContent = String(readyCount);
        badge.classList.toggle("visible", readyCount > 0);
    }
    const bar = document.getElementById("territoryBalanceBar");
    const shareLbl = document.getElementById("lblPlayerShare");
    if (bar) {
        const tc = Module._get_team_count();
        let totalArea = 0;
        const teams = [];
        for (let t = 1; t <= tc; t++) {
            if (Module._is_team_active(t) === 1) {
                const a = Module._get_team_area(t);
                totalArea += a; teams.push({ id: t, area: a });
            }
        }
        if (totalArea > 0) {
            bar.innerHTML = teams.map(tm => `<div class="balance-seg" style="width:${((tm.area / totalArea) * 100).toFixed(1)}%; background:${getTeamHexColor(tm.id)};"></div>`).join("");
            const pEntry = teams.find(tm => tm.id === pTeam);
            if (shareLbl) shareLbl.textContent = `${Math.round(((pEntry ? pEntry.area : 0) / totalArea) * 100)}%`;
        }
    }
    if (permUpgMask !== 0 && !campCityPaused) {
        setUpgradePanelOpen(true);
    } else if (lastPermUpgMask !== 0 && permUpgMask === 0) {
        setUpgradePanelOpen(false);
    }
    lastPermUpgMask = permUpgMask;
    lastAffordableMask = affordableMask;

    // Actualizar panel de Estado solo si esta desplegado
    const dStat = document.getElementById("drawerStats");
    if (dStat && !dStat.classList.contains("hidden")) {
        const tbody = document.getElementById("campStatsBody");
        tbody.innerHTML = "";
        const count = Module._get_team_count();
        for (let t = 1; t <= count; t++) {
            if (Module._is_team_active(t) === 1) {
                const tr = document.createElement("tr");
                tr.innerHTML = `
                    <td><span class="swatch" style="background:${getTeamHexColor(t)}"></span>Eq.${t}</td>
                    <td>${Module._get_team_city_count(t)}(${Module._get_team_productive_cities(t)})</td>
                    <td>${Module._get_team_area(t)}</td>
                    <td>${Module._get_team_troops(t).toFixed(0)}</td>
                    <td>${Math.floor(Module._get_team_treasury(t))}</td>
                `;
                tbody.appendChild(tr);
            }
        }
    }
}

function handleTacticalClick(cell) {
    const pTeam = getPlayerTeamId();
    const hint = document.getElementById("lblCampActionHint");

    if (selectedHangarSlot >= 0 && Module._cmd_set_hangar_target) {
        const ok = Module._cmd_set_hangar_target(selectedHangarSlot, cell.x, cell.y) === 1;
        hint.textContent = ok
            ? `Objetivo (${cell.x}, ${cell.y}) asignado al Hangar. Pulse "Lanzar Todo" para el ataque sincronizado.`
            : "Objetivo fuera de alcance aereo para esta unidad.";
        selectedHangarSlot = -1;
        renderAll();
        return;
    }

    if (campCityPaused) {
        if (Module._cmd_found_city_at(cell.x, cell.y, pTeam) === 1) {
            campCityPaused = false;
            document.getElementById("cityPauseBanner").classList.remove("visible");
            hint.textContent = "Ciudad fundada exitosamente.";
            renderAll();
            startSimulation();
        } else {
            hint.textContent = "Seleccione una de las celdas verdes resaltadas (requiere 60 suministros y enfriamiento listo).";
        }
        return;
    }

    if (!campOriginCell && campAction !== "road" && campAction !== "fortify" &&
        Module._get_cell_terrain(cell.x, cell.y) === 8 && Module._get_cell_team(cell.x, cell.y) === pTeam) {
        activeCityPopup = { x: cell.x, y: cell.y };
        renderCityPopup();
        return;
    }
    if (activeCityPopup) closeCityPopup();
    if (campAction === "directed") {
        if (!campOriginCell) {
            if (Module._get_cell_team(cell.x, cell.y) === pTeam) {
                campOriginCell = cell;
                hint.textContent = `Origen (${cell.x}, ${cell.y}) fijado. Seleccione la celda destino.`;
            } else {
                hint.textContent = "Seleccione primero una celda propia como origen.";
            }
        } else {
            const amt = campSendLevel;
            const res = Module._cmd_dispatch_directed(campOriginCell.x, campOriginCell.y, cell.x, cell.y, amt);
            if (res === 1) hint.textContent = "Peloton dirigido despachado.";
            else if (res === 2) hint.textContent = "Envio encolado: se lanzara automaticamente al completar excedente, suministros y enfriamiento.";
            else hint.textContent = "Envio no valido (ruta bloqueada o cola llena de 3 ordenes).";
            campOriginCell = null;
        }
    } else if (campAction === "road") {
        if (!campOriginCell) {
            campOriginCell = cell;
            hint.textContent = `Inicio del corredor en (${cell.x}, ${cell.y}). Seleccione el extremo final para trazar el camino en linea recta.`;
        } else {
            const ok = Module._cmd_build_road_line(campOriginCell.x, campOriginCell.y, cell.x, cell.y, pTeam) === 1;
            hint.textContent = ok
                ? "Corredor de camino T trazado exitosamente."
                : "No se pudo construir (verifique que haya terreno N, suministros suficientes y enfriamiento listo).";
            campOriginCell = null;
            pollActionEvents(0);
        }
    } else if (campAction === "fortify") {
        if (!campOriginCell) {
            if (Module._get_cell_team(cell.x, cell.y) === pTeam) {
                campOriginCell = cell;
                hint.textContent = `Inicio de linea fortificada en (${cell.x}, ${cell.y}). Seleccione el extremo final (max 7 celdas, 120t).`;
            } else {
                hint.textContent = "Seleccione primero una celda propia para iniciar la linea fortificada.";
            }
        } else {
            const ok = Module._cmd_build_fortify_line(campOriginCell.x, campOriginCell.y, cell.x, cell.y, pTeam) === 1;
            hint.textContent = ok
                ? "Linea fortificada temporal (120t) desplegada."
                : "No se pudo fortificar (verifique celdas H propias sin desorganizar, suministros y enfriamiento).";
            campOriginCell = null;
            pollActionEvents(0);
        }
    } else if (campAction === "invade") {
        if (!campOriginCell) {
            if (Module._get_cell_team(cell.x, cell.y) === pTeam) {
                campOriginCell = cell;
                const dynCost = Module._get_invasion_cost ? Module._get_invasion_cost(cell.x, cell.y) : 20;
                hint.textContent = `Nacion fijada en (${cell.x}, ${cell.y}) · Costo: ${dynCost} sum. Apunte al objetivo para trazar la linea de invasion.`;
            } else {
                hint.textContent = "Seleccione primero una celda propia para fijar la nacion atacante.";
            }
        } else {
            const res = Module._cmd_start_invasion_to(campOriginCell.x, campOriginCell.y, cell.x, cell.y);
            if (res === 1) hint.textContent = `Ofensiva Bresenham lanzada hacia (${cell.x}, ${cell.y}).`;
            else if (res === 2) hint.textContent = "Ofensiva encolada: se iniciara automaticamente al disponer de suministros y enfriamiento.";
            else hint.textContent = "Seleccione un objetivo distinto al origen (o libere espacio en la cola).";
            campOriginCell = null;
        }
    }
    renderAll();
}

function startCampaignLevelUI(level) {
    stopSimulation();
    playingFromSandbox = false;
    setAppMode("campaign");
    lblModeBadge.textContent = `Campana · Nivel ${level}`;
    document.getElementById("lblObjectiveSummary").textContent =
        `Nivel ${level}: captura todas las ciudades enemigas y elimina las fuerzas rivales.`;
    document.getElementById("mainMenuModal").classList.add("hidden");
    document.getElementById("endGameModal").classList.add("hidden");

    Module._init_campaign_level(level);
    lastAffordableMask = 0;
    lastPermUpgMask = 0;
    resetActionFeedback();
    setTacticalAction("directed");
    resizeCanvas();
    resetCamera();
    stopSimulation();
    renderAll();
}

function startSurvivalUI(explicitSeed) {
    stopSimulation();
    playingFromSandbox = false;
    if (typeof window.stopMenuDemo === "function") window.stopMenuDemo();
    const seedEl = document.getElementById("inpSurvivalSeed");
    const rawSeed = (explicitSeed !== undefined && explicitSeed !== null && typeof explicitSeed !== "object")
        ? Number(explicitSeed)
        : (seedEl ? Number(seedEl.value) : 2026);
    currentSurvivalSeed = (rawSeed >>> 0) || 2026;
    if (seedEl) seedEl.value = String(currentSurvivalSeed);

    setAppMode("survival");
    lblModeBadge.textContent = `Survival · Isla 1 · #${currentSurvivalSeed}`;
    document.getElementById("lblObjectiveSummary").textContent =
        `Isla 1 (Semilla #${currentSurvivalSeed}): conquista todas las celdas habitables y elimina a las fuerzas rivales.`;
    ["mainMenuModal", "survivalLobbyModal", "campaignSelectModal", "pauseMenuModal", "endGameModal"].forEach(id => {
        document.getElementById(id)?.classList.add("hidden");
    });

    Module._init_survival(currentSurvivalSeed);
    lastAffordableMask = 0;
    lastPermUpgMask = 0;
    resetActionFeedback();
    setTacticalAction("directed");
    resizeCanvas();
    resetCamera();
    stopSimulation();
    renderAll();
}

function enterSandboxModeUI() {
    stopSimulation();
    playingFromSandbox = false;
    setAppMode("sandbox");
    document.getElementById("mainMenuModal").classList.add("hidden");
    document.getElementById("endGameModal").classList.add("hidden");

    Module._init_sandbox(80, 60);
    telemetryHistory = [];
    refreshTeamSelectors();
    setActiveTool("brush");
    resizeCanvas();
    resetCamera();
    recordTelemetryPoint();
    renderTimelineTree();
    renderAll();
}

function checkTacticalEndUI() {
    if (!isTacticalMode()) return;
    const pTeam = getPlayerTeamId();
    const st = Module._get_campaign_status();
    const modal = document.getElementById("endGameModal");
    const upgChoices = document.getElementById("upgradeChoices");
    const btnRetry = document.getElementById("btnRetryLevel");
    const btnNextIsl = document.getElementById("btnNextSurvivalIsland");
    const survControls = document.getElementById("survivalEndControls");

    if (appGameMode === "survival") {
        if (st === 1) {
            stopSimulation();
            if (playingFromSandbox) {
                document.getElementById("lblEndTitle").textContent = "Mapa de prueba completado!";
                document.getElementById("lblEndDesc").textContent =
                    `Has ocupado todo el mapa de prueba con el Equipo ${pTeam} en ${Module._get_tick()} ticks. Puede volver al editor desde el menu de pausa (Esc).`;
                if (btnNextIsl) btnNextIsl.style.display = "none";
            } else {
                const isl = Module._get_survival_island ? Module._get_survival_island() : 1;
                document.getElementById("lblEndTitle").textContent = "Isla completada!";
                document.getElementById("lblEndDesc").textContent =
                    `Has ocupado toda la isla ${isl} y eliminado las fuerzas enemigas en ${Module._get_tick()} ticks. Tus mejoras permanentes se conservaran en la siguiente isla.`;
                if (btnNextIsl) btnNextIsl.style.display = "block";
            }
            upgChoices.style.display = "none";
            btnRetry.style.display = "none";
            survControls.style.display = "none";
            modal.classList.remove("hidden");
            return;
        }
        const lost = st === 2 || (Module._get_tick() > 0 && Module._get_team_area(pTeam) === 0);
        if (!lost) return;
        stopSimulation();
        const waves = Module._get_survival_wave ? Module._get_survival_wave() : 0;
        const isl = Module._get_survival_island ? Module._get_survival_island() : 1;
        document.getElementById("lblEndTitle").textContent = playingFromSandbox ? "Nacion Eliminada en Prueba" : "Isla Caida";
        document.getElementById("lblEndDesc").textContent = playingFromSandbox
            ? `El Equipo ${pTeam} ha caido tras ${Module._get_tick()} ticks (${waves} oleadas). Puede regresar al editor Sandbox para ajustar el mapa.`
            : `Tu nacion ha caido en la isla ${isl} tras resistir ${waves} oleadas durante ${Module._get_tick()} ticks (semilla #${currentSurvivalSeed}).`;
        document.getElementById("inpSurvivalRestartSeed").value = String(currentSurvivalSeed);
        upgChoices.style.display = "none";
        btnRetry.style.display = "none";
        if (btnNextIsl) btnNextIsl.style.display = "none";
        survControls.style.display = playingFromSandbox ? "none" : "block";
        modal.classList.remove("hidden");
        return;
    }

    if (st === 0) return;
    stopSimulation();
    survControls.style.display = "none";
    if (btnNextIsl) btnNextIsl.style.display = "none";
    modal.classList.remove("hidden");

    if (st === 1) {
        const lvl = Module._get_campaign_level();
        if (lvl >= 1 && lvl <= 4) {
            try {
                const prog = Object.assign({ unlocked: 1, completed: [], skipped: [] }, JSON.parse(localStorage.getItem("ca_campaign_progress_v1") || "{}"));
                if (!prog.completed.includes(lvl)) prog.completed.push(lvl);
                prog.unlocked = Math.max(Number(prog.unlocked) || 1, Math.min(4, lvl + 1));
                localStorage.setItem("ca_campaign_progress_v1", JSON.stringify(prog));
            } catch (_) {}
        }
        document.getElementById("lblEndTitle").textContent = lvl >= 4 ? "Campana Completada" : `Nivel ${lvl} Superado`;
        document.getElementById("lblEndDesc").textContent =
            "Seleccione una mejora permanente para su nacion antes de continuar al siguiente escenario.";
        upgChoices.style.display = "grid";
        btnRetry.style.display = "none";
    } else {
        document.getElementById("lblEndTitle").textContent = "Derrota Tactica";
        document.getElementById("lblEndDesc").textContent =
            "Su nacion ha sido eliminada. Puede reintentar el nivel conservando sus mejoras permanentes.";
        upgChoices.style.display = "none";
        btnRetry.style.display = "block";
    }
}

canvas.addEventListener("mousedown", (evt) => {
    const rect = canvas.getBoundingClientRect();
    const sx = evt.clientX - rect.left;
    const sy = evt.clientY - rect.top;

    if (evt.button === 1 || spacePressed || (appGameMode === "sandbox" && activeTool === "pan")) {
        isPanning = true;
        if (spacePressed) spaceDragged = true;
        panStartScreen = { x: sx, y: sy };
        panStartCam = { x: camPanX, y: camPanY };
        canvas.style.cursor = "grabbing";
        return;
    }
    if (evt.button !== 0) return;

    const cell = screenToCell(sx, sy);
    const w = Module._get_width(), h = Module._get_height();
    if (cell.x < 0 || cell.x >= w || cell.y < 0 || cell.y >= h) return;

    if (isTacticalMode()) {
        handleTacticalClick(cell);
        return;
    }
    if (appGameMode !== "sandbox") return;

    isPointerDown = true;
    dragStartCell = cell;
    hoverCell = cell;

    if (activeTool === "brush") {
        Module._begin_edit_transaction();
        applyBrushPoint(cell.x, cell.y);
        lastBrushCell = cell;
        renderAll();
    } else if (activeTool === "fill") {
        Module._begin_edit_transaction();
        const mode = Number(document.getElementById("selMaterial").value);
        const teamId = Number(document.getElementById("selActiveTeamBrush").value) || 1;
        Module._flood_fill(cell.x, cell.y, mode, teamId, getMaterialAuxParam());
        Module._commit_edit_transaction();
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    } else if (activeTool === "eraseNation") {
        Module._begin_edit_transaction();
        Module._erase_nation_at(cell.x, cell.y);
        Module._commit_edit_transaction();
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    } else if (activeTool === "dispatch") {
        const dir = Number(document.getElementById("selDispatchDir").value);
        const frac = Number(document.getElementById("selDispatchFrac").value);
        Module._dispatch_troops(cell.x, cell.y, dir, frac);
        if (!isRunning) {
            Module._step_batch(1, 1);
            recordTelemetryPoint();
            renderTimelineTree();
        }
        renderAll();
    } else if (activeTool === "stamp" && blueprints[selectedBlueprintIdx]) {
        Module._begin_edit_transaction();
        const rotBp = getRotatedBlueprintCells(blueprints[selectedBlueprintIdx], blueprintRotation);
        for (const c of rotBp.cells) {
            Module._set_cell_exact(cell.x + c.dx, cell.y + c.dy, c.terrain, c.teamId, c.troopsFP, c.growth, c.flowDir);
        }
        Module._commit_edit_transaction();
        refreshTeamSelectors();
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    }
});

canvas.addEventListener("mousemove", (evt) => {
    const rect = canvas.getBoundingClientRect();
    const sx = evt.clientX - rect.left;
    const sy = evt.clientY - rect.top;

    if (isPanning) {
        camPanX = panStartCam.x + (sx - panStartScreen.x);
        camPanY = panStartCam.y + (sy - panStartScreen.y);
        positionCityPopup();
        renderAll();
        return;
    }

    const cell = screenToCell(sx, sy);
    hoverCell = cell;
    const w = Module._get_width(), h = Module._get_height();

    if (cell.x >= 0 && cell.x < w && cell.y >= 0 && cell.y < h) {
        updateInspectorText(cell);
    }

    if (appGameMode === "sandbox" && isPointerDown && activeTool === "brush") {
        if (lastBrushCell && (cell.x !== lastBrushCell.x || cell.y !== lastBrushCell.y)) {
            for (const p of computeLinePoints(lastBrushCell.x, lastBrushCell.y, cell.x, cell.y)) {
                applyBrushPoint(p.x, p.y);
            }
            lastBrushCell = cell;
            renderAll();
        }
    } else if (
        (isTacticalMode() && campOriginCell) ||
        (appGameMode === "sandbox" && (activeTool === "stamp" || isPointerDown)) ||
        hoverCell
    ) {
        renderAll();
    }
});

window.addEventListener("mouseup", () => {
    campFastForward = false;
    if (isPanning) {
        isPanning = false;
        canvas.style.cursor = (appGameMode === "sandbox" && activeTool === "pan") ? "grab" : "crosshair";
        return;
    }
    if (!isPointerDown || appGameMode !== "sandbox") return;

    const mode = Number(document.getElementById("selMaterial").value);
    const teamId = Number(document.getElementById("selActiveTeamBrush").value) || 1;
    const aux = getMaterialAuxParam();
    const filled = document.getElementById("chkShapeFilled").checked ? 1 : 0;

    if (activeTool === "brush") {
        Module._commit_edit_transaction();
        recordTelemetryPoint();
        renderTimelineTree();
    } else if (activeTool === "line" && dragStartCell && hoverCell) {
        Module._begin_edit_transaction();
        Module._paint_line(dragStartCell.x, dragStartCell.y, hoverCell.x, hoverCell.y, mode, teamId, aux);
        Module._commit_edit_transaction();
        recordTelemetryPoint();
        renderTimelineTree();
    } else if (activeTool === "rect" && dragStartCell && hoverCell) {
        Module._begin_edit_transaction();
        Module._paint_rect(dragStartCell.x, dragStartCell.y, hoverCell.x, hoverCell.y, mode, teamId, aux, filled);
        Module._commit_edit_transaction();
        recordTelemetryPoint();
        renderTimelineTree();
    } else if (activeTool === "circle" && dragStartCell && hoverCell) {
        const r = Math.round(Math.hypot(hoverCell.x - dragStartCell.x, hoverCell.y - dragStartCell.y));
        Module._begin_edit_transaction();
        Module._paint_circle(dragStartCell.x, dragStartCell.y, r, mode, teamId, aux, filled);
        Module._commit_edit_transaction();
        recordTelemetryPoint();
        renderTimelineTree();
    } else if (activeTool === "capture" && dragStartCell && hoverCell) {
        const w = Module._get_width(), h = Module._get_height();
        const minX = Math.max(0, Math.min(dragStartCell.x, hoverCell.x));
        const maxX = Math.min(w - 1, Math.max(dragStartCell.x, hoverCell.x));
        const minY = Math.max(0, Math.min(dragStartCell.y, hoverCell.y));
        const maxY = Math.min(h - 1, Math.max(dragStartCell.y, hoverCell.y));
        const cells = [];
        for (let y = minY; y <= maxY; y++) {
            for (let x = minX; x <= maxX; x++) {
                cells.push({
                    dx: x - minX,
                    dy: y - minY,
                    terrain: Module._get_cell_terrain(x, y),
                    teamId: Module._get_cell_team(x, y),
                    troopsFP: Module._get_cell_troops_fp(x, y),
                    growth: Module._get_cell_growth_factor(x, y),
                    flowDir: Module._get_cell_flow_dir(x, y)
                });
            }
        }
        capturedRegion = { width: maxX - minX + 1, height: maxY - minY + 1, cells };
        document.getElementById("lblCaptureStatus").textContent =
            `Region capturada (${capturedRegion.width}x${capturedRegion.height}). Asigne nombre y pulse Guardar.`;
    }

    isPointerDown = false;
    dragStartCell = null;
    lastBrushCell = null;
    renderAll();
});

canvas.addEventListener("wheel", (evt) => {
    evt.preventDefault();
    const rect = canvas.getBoundingClientRect();
    const mx = evt.clientX - rect.left;
    const my = evt.clientY - rect.top;
    const worldX = (mx - camPanX) / camZoom;
    const worldY = (my - camPanY) / camZoom;
    const factor = evt.deltaY < 0 ? 1.16 : 0.86;
    camZoom = Math.max(0.8, Math.min(80, camZoom * factor));
    camPanX = mx - worldX * camZoom;
    camPanY = my - worldY * camZoom;
    lblZoom.textContent = `${Math.round(camZoom * 10)}%`;
    renderAll();
}, { passive: false });

minimapCanvas.addEventListener("mousedown", (evt) => {
    const rect = minimapCanvas.getBoundingClientRect();
    const w = Module._get_width(), h = Module._get_height();
    const wx = ((evt.clientX - rect.left) / minimapCanvas.width) * w;
    const wy = ((evt.clientY - rect.top) / minimapCanvas.height) * h;
    camPanX = canvas.width / 2 - wx * camZoom;
    camPanY = canvas.height / 2 - wy * camZoom;
    renderAll();
});

window.addEventListener("keydown", (evt) => {
    if (evt.target.tagName === "INPUT" || evt.target.tagName === "SELECT") return;

    if (evt.key === "Shift" && isTacticalMode()) {
        campFastForward = true;
        return;
    }

    if (isTacticalMode()) {
        const kl = evt.key.toLowerCase();
        if (kl === "q") { setPlayerPosture(0); return; }
        if (kl === "w") { setPlayerPosture(1); return; }
        if (evt.key >= "1" && evt.key <= "5") {
            const map = ["directed", "invade", "road", "city", "fortify"];
            setTacticalAction(map[Number(evt.key) - 1]);
            return;
        }
    }

    if (appGameMode === "sandbox") {
        if ((evt.ctrlKey || evt.metaKey) && evt.key.toLowerCase() === "z") {
            evt.preventDefault();
            stopSimulation();
            if (Module._undo_tick() === 1) {
                recordTelemetryPoint();
                renderTimelineTree();
                renderAll();
            }
        } else if ((evt.ctrlKey || evt.metaKey) && evt.key.toLowerCase() === "y") {
            evt.preventDefault();
            stopSimulation();
            if (Module._redo_tick() === 1) {
                recordTelemetryPoint();
                renderTimelineTree();
                renderAll();
            }
        } else if (evt.key.toLowerCase() === "r") {
            blueprintRotation = (blueprintRotation + 1) % 4;
            document.getElementById("lblRotation").textContent = `${blueprintRotation * 90}°`;
            renderAll();
        }
    }

    if (evt.code === "Space") {
        evt.preventDefault();
        if (!spacePressed) { spacePressed = true; spaceDragged = false; canvas.style.cursor = "grab"; }
    }
});

window.addEventListener("keyup", (evt) => {
    if (evt.key === "Shift") campFastForward = false;
    if (evt.code === "Space") {
        const didDrag = spaceDragged;
        spacePressed = false;
        spaceDragged = false;
        canvas.style.cursor = (appGameMode === "sandbox" && activeTool === "pan") ? "grab" : "crosshair";
        if (!didDrag && isTacticalMode() && !campCityPaused) {
            if (isRunning) stopSimulation(); else startSimulation();
        }
    }
});

function setPlayerPosture(posture) {
    if (!Module._set_team_posture) return;
    Module._set_team_posture(getPlayerTeamId(), posture);
    document.getElementById("lblCampActionHint").textContent = posture === 0
        ? "Postura: Consolidar — expansion detenida, atrincheramiento y recuperacion acelerados."
        : "Postura: Expandir — crecimiento organico controlado activado.";
    renderAll();
}

function setupUIListeners() {
    document.querySelectorAll(".tab-btn").forEach(btn => {
        btn.addEventListener("click", () => {
            document.querySelectorAll(".tab-btn").forEach(b => b.classList.remove("active"));
            document.querySelectorAll(".tab-content").forEach(c => c.classList.remove("active"));
            btn.classList.add("active");
            document.getElementById(btn.dataset.tab).classList.add("active");
        });
    });

    document.querySelectorAll(".tool-btn").forEach(btn => {
        btn.addEventListener("click", () => setActiveTool(btn.dataset.tool));
    });

    ["cfgDir0", "cfgDir1", "cfgDir2", "cfgDir3"].forEach(id => {
        const el = document.getElementById(id);
        DIR_LABELS.forEach((lbl, idx) => {
            const opt = document.createElement("option");
            opt.value = idx; opt.textContent = lbl;
            el.appendChild(opt);
        });
    });

    document.getElementById("selMaterial").addEventListener("change", (e) => {
        const v = Number(e.target.value);
        document.getElementById("flowDirBox").style.display = v === 9 ? "block" : "none";
        document.getElementById("growthBrushBox").style.display = v === 10 ? "block" : "none";
    });

    document.getElementById("rngGrowthBrush").addEventListener("input", (e) => {
        const v = Number(e.target.value);
        document.getElementById("lblGrowthBrush").textContent = `${(v / 64).toFixed(2)}x (${v})`;
    });

    btnPlay.addEventListener("click", () => (isRunning ? stopSimulation() : startSimulation()));
    btnTacticalPause.addEventListener("click", () => (isRunning ? stopSimulation() : startSimulation()));

    document.getElementById("btnStep").addEventListener("click", () => {
        stopSimulation();
        Module._step_batch(Number(document.getElementById("rngBatch").value), 1);
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    });

    document.getElementById("btnUndo").addEventListener("click", () => {
        stopSimulation();
        if (Module._undo_tick() === 1) {
            recordTelemetryPoint();
            renderTimelineTree();
            renderAll();
        }
    });

    document.getElementById("btnRedo").addEventListener("click", () => {
        stopSimulation();
        if (Module._redo_tick() === 1) {
            recordTelemetryPoint();
            renderTimelineTree();
            renderAll();
        }
    });

    document.getElementById("btnResetView").addEventListener("click", () => {
        resetCamera();
        renderAll();
    });

    document.getElementById("rngFps").addEventListener("input", e => {
        document.getElementById("lblFps").textContent = e.target.value;
    });
    document.getElementById("rngBatch").addEventListener("input", e => {
        document.getElementById("lblBatch").textContent = e.target.value;
    });

    document.getElementById("btnCreateBlank").addEventListener("click", () => {
        stopSimulation();
        const w = Math.max(5, Math.min(500, Number(document.getElementById("inpNewW").value) || 200));
        const h = Math.max(5, Math.min(500, Number(document.getElementById("inpNewH").value) || 200));
        Module._init_blank_map(w, h);
        telemetryHistory = [];
        refreshTeamSelectors();
        resetCamera();
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    });

    document.getElementById("btnLoadScenario").addEventListener("click", () => {
        stopSimulation();
        const val = document.getElementById("selScenario").value;
        if (val === "__sandbox") Module._init_sandbox(80, 60);
        else if (val === "__sandbox_large") Module._init_sandbox(250, 250);
        else if (val === "__sandbox_xl") Module._init_sandbox(400, 400);
        else if (val === "__xor_10") Module._init_xor(1, 0);
        else if (val === "__xor_01") Module._init_xor(0, 1);
        else if (val === "__xor_11") Module._init_xor(1, 1);
        else if (val === "__xor_00") Module._init_xor(0, 0);
        else if (val.startsWith("custom:")) {
            const saved = getSavedScenariosMap();
            if (saved[val.slice(7)]) { loadSerializedWorld(saved[val.slice(7)]); return; }
        }
        telemetryHistory = [];
        refreshTeamSelectors();
        resetCamera();
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    });

    document.getElementById("btnSaveLocal").addEventListener("click", () => {
        const name = document.getElementById("inpSaveName").value.trim();
        if (!name) return;
        const saved = getSavedScenariosMap();
        saved[name] = serializeCurrentWorld();
        localStorage.setItem(STORAGE_SCENARIOS_KEY, JSON.stringify(saved));
        document.getElementById("inpSaveName").value = "";
        refreshScenarioDropdown();
        document.getElementById("selScenario").value = "custom:" + name;
    });

    document.getElementById("btnDeleteScenario").addEventListener("click", () => {
        const val = document.getElementById("selScenario").value;
        if (!val.startsWith("custom:")) return;
        const saved = getSavedScenariosMap();
        delete saved[val.slice(7)];
        localStorage.setItem(STORAGE_SCENARIOS_KEY, JSON.stringify(saved));
        refreshScenarioDropdown();
    });

    document.getElementById("btnExportFile").addEventListener("click", () => {
        const blob = new Blob([JSON.stringify(serializeCurrentWorld(), null, 2)], { type: "application/json" });
        const url = URL.createObjectURL(blob);
        const a = document.createElement("a");
        a.href = url;
        a.download = `escenario_tick_${Module._get_tick()}.caworld.json`;
        a.click();
        URL.revokeObjectURL(url);
    });

    document.getElementById("btnImportFile").addEventListener("click", () => {
        document.getElementById("fileImportInput").click();
    });

    document.getElementById("fileImportInput").addEventListener("change", (evt) => {
        const file = evt.target.files[0];
        if (!file) return;
        const reader = new FileReader();
        reader.onload = (e) => {
            try {
                const parsed = JSON.parse(e.target.result);
                if (parsed && parsed.width && parsed.height && Array.isArray(parsed.rle)) {
                    loadSerializedWorld(parsed);
                }
            } catch (_) {
                alert("Formato de archivo .caworld.json no valido.");
            }
        };
        reader.readAsText(file);
        evt.target.value = "";
    });

    document.getElementById("selConfigTeam").addEventListener("change", loadTeamConfigToUI);

    document.getElementById("btnAddTeam").addEventListener("click", () => {
        const newId = Module._create_team();
        refreshTeamSelectors();
        document.getElementById("selConfigTeam").value = newId;
        document.getElementById("selActiveTeamBrush").value = newId;
        loadTeamConfigToUI();
        renderTelemetry();
    });

    document.getElementById("btnDeleteTeam").addEventListener("click", () => {
        const t = Number(document.getElementById("selConfigTeam").value);
        if (!t) return;
        Module._delete_team(t);
        refreshTeamSelectors();
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    });

    document.getElementById("btnApplyTeamConfig").addEventListener("click", () => {
        const t = Number(document.getElementById("selConfigTeam").value);
        if (!t) return;
        const rgb = hexToRgb(document.getElementById("inpTeamColor").value);
        Module._set_team_color(t, rgb.r, rgb.g, rgb.b);
        const dirs = [0, 1, 2, 3].map(d => Number(document.getElementById(`cfgDir${d}`).value));
        const vals = TEAM_CONFIG_FIELDS.map(f => {
            const el = document.getElementById(f.id);
            return f.type === "bool" ? (el.checked ? 1 : 0) : Number(el.value);
        });
        Module._set_team_config(t, ...dirs, ...vals);
        renderAll();
        renderTelemetry();
    });

    document.getElementById("btnRotateBp").addEventListener("click", () => {
        blueprintRotation = (blueprintRotation + 1) % 4;
        document.getElementById("lblRotation").textContent = `${blueprintRotation * 90}°`;
        renderAll();
    });

    document.getElementById("btnSaveCapturedBp").addEventListener("click", () => {
        const name = document.getElementById("inpBpName").value.trim();
        if (!capturedRegion || !name) return;
        blueprints.push({
            name,
            width: capturedRegion.width,
            height: capturedRegion.height,
            cells: capturedRegion.cells,
            builtin: false
        });
        saveCustomBlueprints();
        selectedBlueprintIdx = blueprints.length - 1;
        document.getElementById("inpBpName").value = "";
        document.getElementById("lblCaptureStatus").textContent = `Plantilla "${name}" guardada.`;
        renderBlueprintList();
        setActiveTool("stamp");
    });

    document.getElementById("chkGraphOverlay").addEventListener("change", renderAll);
    document.getElementById("chkCityRadius").addEventListener("change", renderAll);
    document.getElementById("chkShowGrid").addEventListener("change", renderAll);
    document.getElementById("chkCampGraphOverlay").addEventListener("change", renderAll);

    document.getElementById("btnApplyWorldRules").addEventListener("click", () => {
        Module._set_world_rule(2, Number(document.getElementById("ruleWarBlock").value));
        Module._set_world_rule(3, Number(document.getElementById("ruleAARad").value));
        Module._set_world_rule(4, Number(document.getElementById("rulePlaneRange").value));
        Module._set_world_rule(5, Number(document.getElementById("ruleEntrench").value));
    });

    // Navegacion de modos
    document.getElementById("btnRandomSeed").addEventListener("click", () => {
        const rnd = Math.floor(Math.random() * 899999) + 100000;
        document.getElementById("inpSurvivalSeed").value = String(rnd);
    });
    document.getElementById("btnEndBackMenu").addEventListener("click", () => {
        stopSimulation();
        if (Module._reset_player_upgrades) Module._reset_player_upgrades();
        setAppMode("menu");
        document.getElementById("endGameModal").classList.add("hidden");
        document.getElementById("mainMenuModal").classList.remove("hidden");
    });

    // Controles de cajones tacticos y paleta
    document.getElementById("btnUpgradeHandle")?.addEventListener("click", () => toggleTacticalDrawer("upgrades"));
    document.getElementById("btnToggleStats")?.addEventListener("click", () => toggleTacticalDrawer("stats"));
    document.getElementById("btnCloseUpgrades")?.addEventListener("click", () => setUpgradePanelOpen(false));
    document.querySelectorAll(".res-unit-btn").forEach(btn => {
        btn.addEventListener("click", () => {
            const uType = Number(btn.dataset.unit);
            if (Module._cmd_research_unit && Module._cmd_research_unit(getPlayerTeamId(), uType) === 1) {
                const names = { 1: "Tanque de Ruptura", 2: "Avion de Infiltracion", 5: "Artilleria de Asedio" };
                document.getElementById("lblCampActionHint").textContent = `${names[uType] || "Unidad"} investigado: ya puede fabricarlo desde cualquier ciudad.`;
                pollActionEvents(0);
                refreshTacticalHUD();
                renderAll();
            }
        });
    });
    document.getElementById("btnNextSurvivalIsland")?.addEventListener("click", () => {
        if (!Module._next_survival_island) return;
        stopSimulation();
        document.getElementById("endGameModal")?.classList.add("hidden");
        Module._next_survival_island();
        currentSurvivalSeed = Module._get_survival_seed ? (Module._get_survival_seed() >>> 0) : currentSurvivalSeed;
        const isl = Module._get_survival_island ? Module._get_survival_island() : 1;
        const nats = Module._get_survival_nation_count ? Module._get_survival_nation_count() : 2;
        lblModeBadge.textContent = `Survival · Isla ${isl} · #${currentSurvivalSeed}`;
        document.getElementById("lblObjectiveSummary").textContent =
            `Isla ${isl} (${nats} naciones, semilla #${currentSurvivalSeed}): ocupa todas las celdas habitables y elimina a los rivales.`;
        lastAffordableMask = 0; lastPermUpgMask = 0;
        resetActionFeedback(); setTacticalAction("directed"); resizeCanvas(); resetCamera(); renderAll();
    });
    document.getElementById("btnMilitaryDrills").addEventListener("click", () => {
        if (Module._cmd_military_drills && Module._cmd_military_drills(getPlayerTeamId()) === 1) {
            setUpgradePanelOpen(false);
            document.getElementById("lblCampActionHint").textContent = "Maniobras completadas: +4.0 de Experiencia permanente adquirida.";
            pollActionEvents(0);
            refreshTacticalHUD();
            renderAll();
        }
    });
    document.getElementById("btnRescueOp")?.addEventListener("click", () => {
        if (Module._cmd_rescue_operation && Module._cmd_rescue_operation(getPlayerTeamId()) === 1) {
            setUpgradePanelOpen(false);
            document.getElementById("lblCampActionHint").textContent = "Operacion de Rescate ejecutada: colapso cancelado y +45% de Cohesion.";
            pollActionEvents(0);
            refreshTacticalHUD();
            renderAll();
        }
    });
    document.getElementById("btnUpgradeHangar")?.addEventListener("click", () => {
        if (Module._cmd_upgrade_hangar && Module._cmd_upgrade_hangar() === 1) {
            setUpgradePanelOpen(false);
            document.getElementById("lblCampActionHint").textContent = `Hangar urbano ampliado a nivel ${Module._get_hangar_level()} por ciudad.`;
            pollActionEvents(0);
            refreshTacticalHUD();
            renderAll();
        }
    });
    document.getElementById("btnDemobilize")?.addEventListener("click", () => {
        if (Module._cmd_emergency_demobilize && Module._cmd_emergency_demobilize(getPlayerTeamId()) === 1) {
            setUpgradePanelOpen(false);
            document.getElementById("lblCampActionHint").textContent = "Desmovilizacion ejecutada: tropas interiores licenciadas y suministros recuperados.";
            pollActionEvents(0);
            refreshTacticalHUD();
            renderAll();
        }
    });
    document.getElementById("btnRequisition")?.addEventListener("click", () => {
        if (Module._cmd_national_requisition && Module._cmd_national_requisition(getPlayerTeamId()) === 1) {
            setUpgradePanelOpen(false);
            document.getElementById("lblCampActionHint").textContent = "Requisa Nacional aplicada: +160 suministros a cambio de -15% de Cohesion.";
            pollActionEvents(0);
            refreshTacticalHUD();
            renderAll();
        }
    });
    document.getElementById("btnToggleAutoCity")?.addEventListener("click", () => {
        if (!Module._set_player_auto_city || !Module._get_player_auto_city) return;
        const next = Module._get_player_auto_city() === 1 ? 0 : 1;
        Module._set_player_auto_city(next);
        document.getElementById("lblCampActionHint").textContent = next
            ? "Auto-Ciudad activada: fundara ciudades automaticamente si la cola esta vacia y hay >150 sum."
            : "Auto-Ciudad desactivada.";
        refreshTacticalHUD();
    });
    document.getElementById("btnLaunchHangarAll")?.addEventListener("click", () => {
        if (Module._cmd_launch_hangar_all) {
            const n = Module._cmd_launch_hangar_all();
            if (n > 0) {
                selectedHangarSlot = -1;
                document.getElementById("lblCampActionHint").textContent = `Ataque sincronizado: ${n} unidad(es) lanzadas desde el Hangar.`;
                pollActionEvents(0);
                refreshTacticalHUD();
                renderAll();
            }
        }
    });
    document.getElementById("btnReinforceBorders").addEventListener("click", () => {
        if (Module._cmd_reinforce_borders && Module._cmd_reinforce_borders(getPlayerTeamId()) === 1) {
            setUpgradePanelOpen(false);
            document.getElementById("lblCampActionHint").textContent = "Movilizacion fronteriza ejecutada: frentes reforzados y atrincherados.";
            pollActionEvents(0);
            refreshTacticalHUD();
            renderAll();
        }
    });
    document.getElementById("btnCloseStats").addEventListener("click", closeTacticalDrawers);
    document.getElementById("btnClearQueue").addEventListener("click", () => {
        if (Module._cmd_clear_order_queue) Module._cmd_clear_order_queue();
        document.getElementById("lblCampActionHint").textContent = "Cola de ordenes vaciada.";
        renderAll();
    });
    canvas.addEventListener("contextmenu", (evt) => {
        if (!isTacticalMode()) return;
        evt.preventDefault();
        if (campOriginCell || pendingCityProd) {
            campOriginCell = null;
            pendingCityProd = null;
            document.getElementById("lblCampActionHint").textContent = "Apuntado cancelado.";
        } else if (Module._cmd_clear_order_queue && Module._get_queued_order_count() > 0) {
            Module._cmd_clear_order_queue();
            document.getElementById("lblCampActionHint").textContent = "Cola de ordenes vaciada.";
        }
        renderAll();
    });

    const ffBtn = document.getElementById("btnFastForward");
    ffBtn.addEventListener("mousedown", () => { campFastForward = true; });
    ffBtn.addEventListener("mouseleave", () => { campFastForward = false; });

    document.querySelectorAll(".posture-btn").forEach(btn => {
        btn.addEventListener("click", () => setPlayerPosture(Number(btn.dataset.posture)));
    });

    document.querySelectorAll(".camp-tool").forEach(btn => {
        btn.addEventListener("click", () => setTacticalAction(btn.dataset.ctool));
    });

    document.querySelectorAll("#segDispatchAmt .seg-btn").forEach(btn => {
        btn.addEventListener("click", () => {
            document.querySelectorAll("#segDispatchAmt .seg-btn").forEach(b => b.classList.remove("active"));
            btn.classList.add("active");
            campSendLevel = Number(btn.dataset.val);
            const costs = ["5 sum.", "12 sum.", "25 sum."];
            const el = document.getElementById("lblCostDirected");
            if (el) el.textContent = costs[campSendLevel] || "12 sum.";
            renderAll();
        });
    });
    const legendPop = document.getElementById("legendPopover");
    const btnLegend = document.getElementById("btnToggleLegend");
    btnLegend?.addEventListener("click", () => {
        const isHidden = legendPop.classList.toggle("hidden");
        btnLegend.classList.toggle("drawer-open", !isHidden);
    });
    document.getElementById("btnCloseLegend")?.addEventListener("click", () => {
        legendPop?.classList.add("hidden");
        btnLegend?.classList.remove("drawer-open");
    });
    document.getElementById("btnToggleTimeline")?.addEventListener("click", (e) => {
        const dock = document.getElementById("timelineDock");
        if (!dock) return;
        const collapsed = dock.classList.toggle("collapsed");
        e.currentTarget.textContent = collapsed ? "Expandir" : "Contraer";
        setTimeout(resizeCanvas, 200);
    });
    document.getElementById("actionFeed")?.addEventListener("click", (evt) => {
        const item = evt.target.closest(".feed-item");
        if (!item || !Module._get_action_event_count) return;
        const items = Array.from(evt.currentTarget.querySelectorAll(".feed-item"));
        const idx = items.indexOf(item);
        const cnt = Module._get_action_event_count();
        if (idx >= 0 && cnt > 0) {
            const arr = new Int32Array(Module.HEAP32.buffer, Module._get_action_event_ptr(), cnt * 5);
            const revIdx = Math.max(0, cnt - 1 - idx);
            camPanX = canvas.width / 2 - (arr[revIdx * 5 + 3] + 0.5) * camZoom;
            camPanY = canvas.height / 2 - (arr[revIdx * 5 + 4] + 0.5) * camZoom;
            renderAll();
        }
    });

    document.getElementById("btnCancelCityFound").addEventListener("click", () => {
        campCityPaused = false;
        document.getElementById("cityPauseBanner").classList.remove("visible");
        renderAll();
        startSimulation();
    });

    document.querySelectorAll(".buy-upg-btn").forEach(btn => {
        btn.addEventListener("click", () => {
            const s = Number(btn.dataset.stat);
            if (Module._cmd_buy_upgrade(s) === 1) {
                pollActionEvents(0);
                refreshTacticalHUD();
                renderAll();
            }
        });
    });

    document.querySelectorAll(".upg-btn").forEach(btn => {
        btn.addEventListener("click", () => {
            Module._apply_campaign_upgrade(Number(btn.dataset.stat));
            const nextLvl = Module._get_campaign_level() >= 4 ? 1 : Module._get_campaign_level() + 1;
            startCampaignLevelUI(nextLvl);
        });
    });

    document.getElementById("btnRetryLevel").addEventListener("click", () => {
        startCampaignLevelUI(Module._get_campaign_level());
    });

    document.getElementById("btnRestartSurvival").addEventListener("click", () => {
        const s = Number(document.getElementById("inpSurvivalRestartSeed").value);
        startSurvivalUI(s);
    });

    window.addEventListener("resize", resizeCanvas);
}

Module.onRuntimeInitialized = () => {
    setupUIListeners();
    initBlueprints();
    refreshScenarioDropdown();
    Module._init_sandbox(80, 60);
    refreshTeamSelectors();
    setAppMode("menu");
    resizeCanvas();
    resetCamera();
    recordTelemetryPoint();
    renderTimelineTree();
    renderAll();
};

// === Menu Principal, Campana, Sandbox Interoperable, Autoguardado por Modo y Pausa del Sistema ===
(function setupMenusAutosaveAndPause() {
    const CAMP_PROG_KEY = "ca_campaign_progress_v1";
    const STORE_KEY = "ca_autosave_sessions_v2";
    const LEGACY_KEY = "ca_autosave_session_v1";
    const CAMP_META = [
        { id: 1, name: "Nivel 1 · Valle Inicial", desc: "Escenario introductorio con frente claro para dominar posturas, excedente e invasiones." },
        { id: 2, name: "Nivel 2 · Corredores Fortificados", desc: "Defensas reforzadas ideales para combinar Artilleria de Asedio y Aviones de Infiltracion." },
        { id: 3, name: "Nivel 3 · Guerra Multifrente", desc: "Multiples potencias rivales en disputa; aprovecha la retaguardia vulnerable y el Tanque." },
        { id: 4, name: "Nivel 4 · Hegemonia Total", desc: "Despliegue completo de escala territorial, operaciones de excedente y contrajuego." }
    ];

    let menuDemoTimer = null;
    let lastAutosavedTick = -1;
    let lastAutosavedMode = "";
    let lastSaveClockStr = "Sin guardar aun";

    function readStore() {
        try {
            const raw = localStorage.getItem(STORE_KEY);
            if (raw) {
                const parsed = JSON.parse(raw);
                if (parsed && parsed.sessions) return parsed;
            }
            const oldRaw = localStorage.getItem(LEGACY_KEY);
            if (oldRaw) {
                const old = JSON.parse(oldRaw);
                if (old && old.meta && old.world) {
                    const mode = old.meta.mode || "campaign";
                    const migrated = { lastMode: mode, sessions: { [mode]: old } };
                    localStorage.setItem(STORE_KEY, JSON.stringify(migrated));
                    return migrated;
                }
            }
        } catch {}
        return { lastMode: null, sessions: {} };
    }

    function writeStore(store) {
        try { localStorage.setItem(STORE_KEY, JSON.stringify(store)); } catch {}
    }

    function hideAllMenuModals() {
        ["mainMenuModal", "campaignSelectModal", "survivalLobbyModal", "sandboxPlayModal", "guideModal", "endGameModal", "pauseMenuModal"].forEach(id => {
            document.getElementById(id)?.classList.add("hidden");
        });
    }

    function stopMenuDemo() {
        if (menuDemoTimer) { clearInterval(menuDemoTimer); menuDemoTimer = null; }
    }
    window.stopMenuDemo = stopMenuDemo;

    function startMenuDemo() {
        if (typeof Module === "undefined" || !Module._init_menu_demo_4bots) return;
        stopSimulation();
        const seed = ((Date.now() & 0xffffffff) ^ Math.floor(Math.random() * 0x7fffffff)) >>> 0;
        Module._init_menu_demo_4bots(seed || 1337);
        resizeCanvas();
        resetCamera();
        renderAll();
        stopMenuDemo();
        menuDemoTimer = setInterval(() => {
            const inMenus = ["mainMenuModal", "campaignSelectModal", "survivalLobbyModal"]
                .some(id => { const el = document.getElementById(id); return el && !el.classList.contains("hidden"); });
            if (!inMenus) { stopMenuDemo(); return; }
            Module._step_batch(1, 0);
            renderAll();
        }, 220);
    }

    function saveAutosaveNow() {
        if (typeof Module === "undefined" || !Module._get_width) return false;
        if (playingFromSandbox) return false;
        if (appGameMode !== "campaign" && appGameMode !== "survival" && appGameMode !== "sandbox") return false;
        if (Module._get_tutorial_phase && Module._get_tutorial_phase() > 0) return false;
        if (appGameMode !== "sandbox" && Module._get_campaign_status && Module._get_campaign_status() !== 0) return false;
        try {
            const pTeam = getPlayerTeamId();
            const upgrades = [];
            for (let i = 0; i < 6; i++) upgrades.push(Module._get_upgrade_level ? Module._get_upgrade_level(i) : 0);
            const meta = {
                mode: appGameMode,
                modeCode: appGameMode === "campaign" ? 1 : (appGameMode === "survival" ? 2 : 0),
                campaignLevel: Module._get_campaign_level ? Module._get_campaign_level() : 0,
                survivalSeed: currentSurvivalSeed,
                survivalIsland: Module._get_survival_island ? Module._get_survival_island() : 1,
                researched: [
                    Module._is_unit_researched ? Module._is_unit_researched(pTeam, 2) : 0,
                    Module._is_unit_researched ? Module._is_unit_researched(pTeam, 5) : 0,
                    Module._is_unit_researched ? Module._is_unit_researched(pTeam, 1) : 0
                ],
                tick: Module._get_tick(),
                treasury: Module._get_team_treasury(pTeam),
                hangarLevel: Module._get_hangar_level ? Module._get_hangar_level() : 0,
                posture: Module._get_team_posture ? Module._get_team_posture(pTeam) : 0,
                autoCity: Module._get_player_auto_city ? Module._get_player_auto_city() : 0,
                upgrades,
                badge: lblModeBadge ? lblModeBadge.textContent : appGameMode
            };
            const store = readStore();
            store.sessions[meta.mode] = { meta, world: serializeCurrentWorld(), ts: Date.now() };
            store.lastMode = meta.mode;
            writeStore(store);
            lastAutosavedTick = meta.tick;
            lastAutosavedMode = meta.mode;
            lastSaveClockStr = new Date().toTimeString().slice(0, 8);
            return true;
        } catch { return false; }
    }

    function clearAutosaveForMode(mode) {
        const store = readStore();
        if (mode && store.sessions[mode]) delete store.sessions[mode];
        const remaining = Object.keys(store.sessions);
        if (remaining.length === 0) store.lastMode = null;
        else if (!store.lastMode || !store.sessions[store.lastMode]) {
            remaining.sort((a, b) => (store.sessions[b].ts || 0) - (store.sessions[a].ts || 0));
            store.lastMode = remaining[0];
        }
        writeStore(store);
        refreshContinueButton();
    }

    function formatMetaTag(meta) {
        if (meta.mode === "campaign") return `Campana · Nivel ${meta.campaignLevel || 1} · Tick ${meta.tick}`;
        if (meta.mode === "survival") return `Survival · Semilla #${meta.survivalSeed} · Tick ${meta.tick}`;
        return `Sandbox · Tick ${meta.tick}`;
    }

    function refreshContinueButton() {
        const btn = document.getElementById("btnMenuContinue");
        const lbl = document.getElementById("lblContinueMeta");
        const otherRow = document.getElementById("otherSavesRow");
        if (!btn || !lbl) return;
        const store = readStore();
        const modes = Object.keys(store.sessions || {}).filter(k => store.sessions[k]?.meta && store.sessions[k]?.world);
        if (modes.length === 0) {
            btn.classList.add("hidden");
            if (otherRow) { otherRow.innerHTML = ""; otherRow.classList.add("hidden"); }
            return;
        }
        const primaryMode = (store.lastMode && store.sessions[store.lastMode]) ? store.lastMode : modes[0];
        btn.dataset.resumeMode = primaryMode;
        lbl.textContent = formatMetaTag(store.sessions[primaryMode].meta);
        btn.classList.remove("hidden");
        if (otherRow) {
            const others = modes.filter(m => m !== primaryMode);
            if (others.length === 0) {
                otherRow.innerHTML = ""; otherRow.classList.add("hidden");
            } else {
                otherRow.innerHTML = others.map(m => `<button class="vg-other-save-pill" data-resume-mode="${m}">Retomar ${formatMetaTag(store.sessions[m].meta)}</button>`).join("");
                otherRow.classList.remove("hidden");
                otherRow.querySelectorAll(".vg-other-save-pill").forEach(pill => {
                    pill.addEventListener("click", () => restoreFromMode(pill.dataset.resumeMode));
                });
            }
        }
    }

    function restoreFromMode(mode) {
        playingFromSandbox = false;
        const store = readStore();
        const saved = store.sessions?.[mode];
        if (!saved?.meta || !saved?.world) return false;
        const m = saved.meta;
        stopMenuDemo();
        stopSimulation();
        loadSerializedWorld(saved.world);
        if (m.mode === "campaign" || m.mode === "survival") {
            Module._start_campaign_from_current(1, 0);
            if (Array.isArray(m.upgrades)) {
                for (let i = 0; i < m.upgrades.length; i++) {
                    for (let k = 0; k < m.upgrades[i]; k++) Module._apply_campaign_upgrade(i);
                }
            }
            if (Module._restore_session_meta) {
                Module._restore_session_meta(m.modeCode, m.campaignLevel, m.survivalSeed, m.tick, m.treasury, m.hangarLevel, m.posture, m.autoCity);
            }
            if (m.mode === "survival") {
                currentSurvivalSeed = m.survivalSeed;
                if (Module._set_survival_island) Module._set_survival_island(m.survivalIsland || 1);
            }
            if (Array.isArray(m.researched) && Module._set_unit_researched) {
                Module._set_unit_researched(1, 2, m.researched[0] ? 1 : 0);
                Module._set_unit_researched(1, 5, m.researched[1] ? 1 : 0);
                Module._set_unit_researched(1, 1, m.researched[2] ? 1 : 0);
            }
            setAppMode(m.mode);
            if (lblModeBadge) lblModeBadge.textContent = m.badge || m.mode;
            setTacticalAction("directed");
        } else {
            setAppMode("sandbox");
        }
        store.lastMode = mode;
        writeStore(store);
        lastAutosavedTick = m.tick;
        lastAutosavedMode = mode;
        hideAllMenuModals();
        resizeCanvas();
        resetCamera();
        renderAll();
        return true;
    }

    function updateSystemPauseMetrics() {
        const pTeam = getPlayerTeamId();
        const tk = Module._get_tick();
        const area = Module._get_team_area(pTeam);
        const pct = Math.min(100, Math.round((area * 100) / Math.max(1, Module._get_width() * Module._get_height())));
        const coh = Module._get_team_cohesion ? Module._get_team_cohesion(pTeam) : 100;
        const colT = Module._get_team_collapse_ticks ? Module._get_team_collapse_ticks(pTeam) : 0;
        const treas = Math.floor(Module._get_team_treasury(pTeam));
        const cap = Module._get_team_supply_cap ? Module._get_team_supply_cap(pTeam) : 350;
        const inc = Module._get_team_income(pTeam);

        const setTxt = (id, v) => { const el = document.getElementById(id); if (el) el.textContent = v; };
        setTxt("lblPauseModeTag", lblModeBadge ? lblModeBadge.textContent : appGameMode);
        setTxt("lblPauseTick", `Tick ${tk}`);
        setTxt("lblPauseTerritory", `${pct}% (${area} celdas)`);
        setTxt("lblPauseAutosaveStatus", playingFromSandbox
            ? `Modo de prueba desde Sandbox (Tick ${tk})`
            : `Autoguardado · Ultimo: ${lastSaveClockStr} (Tick ${tk})`);
        const manualSaveBtn = document.getElementById("btnPauseManualSave");
        if (manualSaveBtn) manualSaveBtn.style.display = playingFromSandbox ? "none" : "inline-flex";

        const cohEl = document.getElementById("lblPauseCohesion");
        if (cohEl) {
            cohEl.textContent = colT > 0 ? `${coh}% · COLAPSO (${colT}t)` : `${coh}%`;
            cohEl.className = "sys-metric-val " + (colT > 0 || coh < 35 ? "danger" : (coh < 65 ? "warn" : "good"));
        }
        const supEl = document.getElementById("lblPauseSupply");
        if (supEl) {
            supEl.textContent = `${treas}/${cap} (${inc >= 0 ? "+" : ""}${inc.toFixed(1)}/t)`;
            supEl.className = "sys-metric-val " + (inc < 0 ? "danger" : (treas > cap ? "warn" : "good"));
        }
        const restartBtn = document.getElementById("btnPauseRestart");
        if (restartBtn) restartBtn.style.display = (appGameMode === "campaign" || appGameMode === "survival") ? "flex" : "none";
        document.getElementById("btnPauseBackSandboxOriginal")?.classList.toggle("hidden", !playingFromSandbox);
        document.getElementById("btnPauseLoadCurrentToSandbox")?.classList.toggle("hidden", !playingFromSandbox);
    }

    function openSystemPauseMenu() {
        if (appGameMode === "menu") return;
        stopSimulation();
        stopMenuDemo();
        closeTacticalDrawers();
        saveAutosaveNow();
        document.getElementById("mainMenuModal")?.classList.add("hidden");
        document.getElementById("guideModal")?.classList.add("hidden");
        updateSystemPauseMetrics();
        document.getElementById("pauseMenuModal")?.classList.remove("hidden");
    }

    function downloadCurrentMap() {
        const blob = new Blob([JSON.stringify(serializeCurrentWorld(), null, 2)], { type: "application/json" });
        const a = document.createElement("a");
        a.href = URL.createObjectURL(blob);
        a.download = `mapa_tick_${Module._get_tick()}.caworld.json`;
        a.click();
    }

    function renderCampaignGrid() {
        let prog = { unlocked: 1, completed: [], skipped: [] };
        try {
            const p = JSON.parse(localStorage.getItem(CAMP_PROG_KEY) || "{}");
            prog.unlocked = Number(p.unlocked) || 1;
            prog.completed = Array.isArray(p.completed) ? p.completed : [];
            prog.skipped = Array.isArray(p.skipped) ? p.skipped : [];
        } catch {}
        const grid = document.getElementById("dcCampaignGrid");
        if (!grid) return;
        grid.innerHTML = "";
        CAMP_META.forEach(lv => {
            const done = prog.completed.includes(lv.id);
            const skipped = prog.skipped.includes(lv.id);
            const unlocked = lv.id <= prog.unlocked;
            const card = document.createElement("div");
            card.className = "dc-lv-card";
            card.innerHTML = `
                <div class="dc-lv-row"><strong>${lv.name}</strong><span class="dc-badge">${done ? "Completado" : skipped ? "Saltado" : unlocked ? "Disponible" : "Bloqueado"}</span></div>
                <div class="dc-card-desc">${lv.desc}</div>
                <div class="dc-lv-row">
                    <button class="primary" data-play="${lv.id}" ${unlocked ? "" : "disabled"}>Jugar</button>
                    ${(!done && lv.id < 4) ? `<button data-skip="${lv.id}">Saltar Nivel</button>` : ""}
                </div>
            `;
            card.querySelector("[data-play]").onclick = () => {
                stopMenuDemo(); hideAllMenuModals();
                startCampaignLevelUI(lv.id);
            };
            card.querySelector("[data-skip]")?.addEventListener("click", () => {
                if (!prog.skipped.includes(lv.id)) prog.skipped.push(lv.id);
                prog.unlocked = Math.max(prog.unlocked, lv.id + 1);
                try { localStorage.setItem(CAMP_PROG_KEY, JSON.stringify(prog)); } catch {}
                renderCampaignGrid();
            });
            grid.appendChild(card);
        });
    }

    function startSandboxSurvivalTest(teamId) {
        stopSimulation();
        sandboxBackupSnap = serializeCurrentWorld();
        sandboxTestTeamId = teamId;
        playingFromSandbox = true;
        const ok = Module._start_survival_from_current ? Module._start_survival_from_current(teamId) : 0;
        if (ok !== 1) {
            playingFromSandbox = false;
            return;
        }
        hideAllMenuModals();
        setAppMode("survival");
        lblModeBadge.textContent = `Prueba Survival · Eq.${teamId}`;
        const objEl = document.getElementById("lblObjectiveSummary");
        if (objEl) objEl.textContent = `Prueba desde Sandbox (Equipo ${teamId}): conquista todas las celdas habitables y defiende tu territorio.`;
        lastAffordableMask = 0; lastPermUpgMask = 0;
        resetActionFeedback(); setTacticalAction("directed"); resizeCanvas(); resetCamera(); stopSimulation(); renderAll();
    }

    function openSandboxNationPicker() {
        stopSimulation();
        const listEl = document.getElementById("sandboxNationList");
        const modal = document.getElementById("sandboxPlayModal");
        if (!listEl || !modal) return;
        listEl.innerHTML = "";
        const tc = Module._get_team_count();
        const activeTeams = [];
        for (let t = 1; t <= tc; t++) {
            if (Module._is_team_active(t) === 1 && Module._get_team_area(t) > 0) {
                activeTeams.push(t);
            }
        }
        if (activeTeams.length === 0) {
            listEl.innerHTML = `<div class="dc-lv-card" style="grid-column:1/-1;"><strong>Sin naciones en el tablero</strong><div class="dc-card-desc">Siembre al menos una nacion con territorio antes de probar el mapa en modo Survival.</div></div>`;
        } else {
            activeTeams.forEach(t => {
                const area = Module._get_team_area(t);
                const cities = Module._get_team_city_count(t);
                const troops = Module._get_team_troops(t).toFixed(0);
                const col = getTeamHexColor(t);
                const card = document.createElement("div");
                card.className = "dc-lv-card";
                card.innerHTML = `
                    <div class="dc-lv-row"><strong><span class="swatch" style="background:${col}"></span>Equipo ${t}</strong><span class="dc-badge">${area} celdas</span></div>
                    <div class="dc-card-desc">${cities} ciudades · ${troops} tropas</div>
                    <button class="primary" data-pick-team="${t}">Controlar Equipo ${t}</button>
                `;
                card.querySelector("[data-pick-team]").onclick = () => startSandboxSurvivalTest(t);
                listEl.appendChild(card);
            });
        }
        modal.classList.remove("hidden");
    }

    function returnSandboxOriginal() {
        stopSimulation();
        playingFromSandbox = false;
        hideAllMenuModals();
        setAppMode("sandbox");
        lblModeBadge.textContent = "Sandbox";
        if (sandboxBackupSnap) loadSerializedWorld(sandboxBackupSnap);
    }

    function loadCurrentTestToSandbox() {
        stopSimulation();
        playingFromSandbox = false;
        hideAllMenuModals();
        if (Module._switch_current_to_sandbox) Module._switch_current_to_sandbox();
        setAppMode("sandbox");
        lblModeBadge.textContent = "Sandbox";
        telemetryHistory = [];
        refreshTeamSelectors();
        resizeCanvas();
        recordTelemetryPoint();
        renderTimelineTree();
        renderAll();
    }

    function injectSandboxBridgeUI() {
        const editorTab = document.getElementById("tabEditor");
        if (!editorTab || document.getElementById("sbBridgeBox")) return;
        const box = document.createElement("div");
        box.id = "sbBridgeBox";
        box.className = "sb-bridge-box";
        box.innerHTML = `
            <div class="group-title" style="margin:0;">Prueba en Survival y Mapas</div>
            <button id="btnSbPlayCurrent" class="primary">Probar mapa en Survival</button>
            <div style="display:flex; gap:6px;">
                <select id="selSbCampLv" style="flex:1;">
                    <option value="1">Campana Nivel 1</option><option value="2">Campana Nivel 2</option>
                    <option value="3">Campana Nivel 3</option><option value="4">Campana Nivel 4</option>
                </select>
                <button id="btnSbLoadCamp">Cargar</button>
            </div>
            <div style="display:flex; gap:6px;">
                <button id="btnSbSaveSnap" style="flex:1;">Guardar Mapa</button>
                <button id="btnSbImportSnap" style="flex:1;">Abrir Mapa</button>
            </div>
        `;
        editorTab.prepend(box);

        document.getElementById("btnSbPlayCurrent").onclick = openSandboxNationPicker;
        document.getElementById("btnSbLoadCamp").onclick = () => {
            stopSimulation();
            Module._sandbox_load_campaign(Number(document.getElementById("selSbCampLv").value));
            telemetryHistory = []; refreshTeamSelectors(); resizeCanvas(); resetCamera(); recordTelemetryPoint(); renderTimelineTree(); renderAll();
        };
        document.getElementById("btnSbSaveSnap").onclick = downloadCurrentMap;
        document.getElementById("btnSbImportSnap").onclick = () => {
            const inp = document.createElement("input");
            inp.type = "file"; inp.accept = ".json";
            inp.onchange = async () => {
                if (!inp.files[0]) return;
                try {
                    const data = JSON.parse(await inp.files[0].text());
                    stopSimulation();
                    loadSerializedWorld(data);
                } catch {}
            };
            inp.click();
        };
    }

    function wireUnifiedUI() {
        document.getElementById("btnBackMenu")?.addEventListener("click", openSystemPauseMenu);
        document.getElementById("btnPauseResume")?.addEventListener("click", () => {
            document.getElementById("pauseMenuModal")?.classList.add("hidden");
            renderAll();
        });
        document.getElementById("btnPauseManualSave")?.addEventListener("click", () => {
            if (saveAutosaveNow()) updateSystemPauseMetrics();
        });
        document.getElementById("btnPauseSaveMap")?.addEventListener("click", downloadCurrentMap);
        document.getElementById("btnPauseRestart")?.addEventListener("click", () => {
            document.getElementById("pauseMenuModal")?.classList.add("hidden");
            if (playingFromSandbox && sandboxBackupSnap) {
                loadSerializedWorld(sandboxBackupSnap);
                startSandboxSurvivalTest(sandboxTestTeamId || 1);
            } else if (appGameMode === "survival") {
                startSurvivalUI(currentSurvivalSeed);
            } else if (appGameMode === "campaign") {
                startCampaignLevelUI(Module._get_campaign_level() || 1);
            }
        });
        document.getElementById("btnPauseBackSandboxOriginal")?.addEventListener("click", returnSandboxOriginal);
        document.getElementById("btnPauseLoadCurrentToSandbox")?.addEventListener("click", loadCurrentTestToSandbox);
        document.getElementById("btnPauseToMain")?.addEventListener("click", () => {
            stopSimulation();
            saveAutosaveNow();
            playingFromSandbox = false;
            hideAllMenuModals();
            setAppMode("menu");
            refreshContinueButton();
            document.getElementById("mainMenuModal")?.classList.remove("hidden");
            startMenuDemo();
        });
        document.getElementById("btnCloseSandboxPlayModal")?.addEventListener("click", () => {
            document.getElementById("sandboxPlayModal")?.classList.add("hidden");
        });
        document.getElementById("sandboxPlayModal")?.addEventListener("click", (e) => {
            if (e.target.id === "sandboxPlayModal") document.getElementById("sandboxPlayModal")?.classList.add("hidden");
        });
        document.getElementById("btnSbSurvRandSeed")?.addEventListener("click", () => {
            const rnd = Math.floor(Math.random() * 899999) + 100000;
            const inp = document.getElementById("inpSbSurvSeed");
            if (inp) inp.value = String(rnd);
        });
        document.getElementById("btnSbLoadSurv")?.addEventListener("click", () => {
            stopSimulation();
            const seed = (Number(document.getElementById("inpSbSurvSeed")?.value) >>> 0) || 2026;
            const w = Math.max(24, Math.min(400, Number(document.getElementById("inpSbSurvW")?.value) || 64));
            const h = Math.max(24, Math.min(400, Number(document.getElementById("inpSbSurvH")?.value) || 64));
            const foci = Math.max(0, Math.min(16, Math.round(Number(document.getElementById("inpSbSurvFoci")?.value ?? 3))));
            const scale = Math.max(0.25, Math.min(3.0, Number(document.getElementById("inpSbSurvScale")?.value) || 1.0));
            if (Module._sandbox_load_survival_custom) Module._sandbox_load_survival_custom(seed, w, h, foci, scale);
            else Module._sandbox_load_survival(seed);
            telemetryHistory = [];
            refreshTeamSelectors(); resizeCanvas(); resetCamera(); recordTelemetryPoint(); renderTimelineTree(); renderAll();
        });

        document.getElementById("btnMenuContinue")?.addEventListener("click", (e) => {
            const mode = e.currentTarget.dataset.resumeMode || readStore().lastMode;
            if (mode) restoreFromMode(mode);
        });
        document.getElementById("btnMenuOpenCampaign")?.addEventListener("click", () => {
            renderCampaignGrid(); hideAllMenuModals();
            document.getElementById("campaignSelectModal")?.classList.remove("hidden");
        });
        document.getElementById("btnCloseCampaignModal")?.addEventListener("click", () => {
            hideAllMenuModals(); document.getElementById("mainMenuModal")?.classList.remove("hidden");
        });
        document.getElementById("btnMenuOpenSurvival")?.addEventListener("click", () => {
            hideAllMenuModals(); document.getElementById("survivalLobbyModal")?.classList.remove("hidden");
        });
        document.getElementById("btnCloseSurvivalModal")?.addEventListener("click", () => {
            hideAllMenuModals(); document.getElementById("mainMenuModal")?.classList.remove("hidden");
        });
        document.getElementById("btnStartSurvival")?.addEventListener("click", () => {
            stopMenuDemo(); hideAllMenuModals();
            startSurvivalUI();
        });
        document.getElementById("btnMenuOpenSandbox")?.addEventListener("click", () => {
            stopMenuDemo(); hideAllMenuModals();
            enterSandboxModeUI();
            injectSandboxBridgeUI();
        });
        document.getElementById("btnMenuOpenTutorial")?.addEventListener("click", () => {
            stopMenuDemo(); hideAllMenuModals();
            stopSimulation(); setAppMode("campaign");
            lblModeBadge.textContent = "Tutorial Interactivo";
            const objEl = document.getElementById("lblObjectiveSummary");
            if (objEl) objEl.textContent = "Tutorial Interactivo (Nivel 0): completa las 5 fases y captura la capital enemiga.";
            if (Module._init_tutorial) Module._init_tutorial();
            lastAffordableMask = 0; lastPermUpgMask = 0; resetActionFeedback(); setTacticalAction("directed"); resizeCanvas(); resetCamera(); renderAll();
        });
        document.getElementById("btnTutorialNext")?.addEventListener("click", () => {
            if (Module._get_tutorial_phase && Module._set_tutorial_phase) {
                const cur = Module._get_tutorial_phase();
                if (cur > 0 && cur < 5) { Module._set_tutorial_phase(cur + 1); renderAll(); }
            }
        });

        ["btnMenuOpenGuide", "btnPauseOpenGuide"].forEach(id => {
            document.getElementById(id)?.addEventListener("click", () => {
                document.getElementById("guideModal")?.classList.remove("hidden");
            });
        });
        document.getElementById("btnCloseGuide")?.addEventListener("click", () => {
            document.getElementById("guideModal")?.classList.add("hidden");
        });
        document.getElementById("guideModal")?.addEventListener("click", (e) => {
            if (e.target.id === "guideModal") document.getElementById("guideModal")?.classList.add("hidden");
        });

        document.getElementById("btnSaveMatchMap")?.addEventListener("click", downloadCurrentMap);
        document.getElementById("btnEndBackMenu")?.addEventListener("click", () => {
            if (!playingFromSandbox) clearAutosaveForMode(appGameMode);
            playingFromSandbox = false;
            startMenuDemo();
        });

        const bindHoverDesc = (selector, targetId) => {
            const el = document.getElementById(targetId);
            document.querySelectorAll(selector).forEach(btn => {
                const fn = () => { if (el && btn.dataset.desc) el.textContent = btn.dataset.desc; };
                btn.addEventListener("mouseenter", fn); btn.addEventListener("focus", fn);
            });
        };
        bindHoverDesc("#mainMenuModal .vg-nav-btn", "lblMenuHoverDesc");
        bindHoverDesc(".vg-pause-nav-btn", "lblPauseHoverDesc");

        window.addEventListener("keydown", (evt) => {
            if (evt.key !== "Escape") return;
            const sbModal = document.getElementById("sandboxPlayModal");
            if (sbModal && !sbModal.classList.contains("hidden")) { sbModal.classList.add("hidden"); return; }
            const guide = document.getElementById("guideModal");
            if (guide && !guide.classList.contains("hidden")) { guide.classList.add("hidden"); return; }
            const pm = document.getElementById("pauseMenuModal");
            if (pm && !pm.classList.contains("hidden")) { pm.classList.add("hidden"); renderAll(); return; }
            if (activeCityPopup) { closeCityPopup(); return; }
            if (campCityPaused) {
                campCityPaused = false;
                document.getElementById("cityPauseBanner")?.classList.remove("visible");
                startSimulation(); renderAll(); return;
            }
            if (campOriginCell || pendingCityProd) { campOriginCell = null; pendingCityProd = null; renderAll(); return; }
            if (appGameMode !== "menu") openSystemPauseMenu();
        });

        setInterval(() => {
            if (typeof Module === "undefined" || !Module._get_tick || appGameMode === "menu") return;
            const tk = Module._get_tick();
            if (tk > 0 && (appGameMode !== lastAutosavedMode || tk - lastAutosavedTick >= 25 || lastAutosavedTick < 0)) {
                saveAutosaveNow();
            }
        }, 2500);

        window.addEventListener("beforeunload", () => { if (appGameMode !== "menu") saveAutosaveNow(); });

        injectSandboxBridgeUI();
        refreshContinueButton();
    }

    const prevInit = Module.onRuntimeInitialized;
    Module.onRuntimeInitialized = () => {
        if (typeof prevInit === "function") prevInit();
        wireUnifiedUI();
        startMenuDemo();
    };
})();
