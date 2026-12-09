const TERRAIN_NAMES = ["Mar", "Pradera", "Tierra Fertil", "Cordillera", "Yacimiento", "Pantanal", "Costa / Puerto", "Ciudad", "Bastion"];
const ARCH_NAMES = ["Jugador", "Hegemon Expansivo", "Punta de Lanza", "Corsario Oportunista"];
const DECREES = [
  { id: 0, name: "Punta de Lanza", desc: "+30% ataque en nacion pequena y mayor concentracion; -20% suelo ofensivo en imperios." },
  { id: 1, name: "Memoria de Asedio", desc: "Asedio urbano escala al 75% de Veterania y +50% XP por ciudad; -25% regeneracion no urbana." },
  { id: 2, name: "Hegemonia Agraria", desc: "Duplica regeneracion en Tierras Fertiles y baja umbral vulnerable al 8%; -20% flujo global." },
  { id: 3, name: "Bastion de Piedra", desc: "+40% defensa en Cordilleras y Ciudades y mitad de desgaste en Pantanales; -25% presion fronteriza." },
  { id: 4, name: "Corsarios de Flanco", desc: "Mitad de recarga de Incursion y doble Ruptura de Suministro; -25% defensa en costas propias." },
  { id: 5, name: "Logistica de Choque", desc: "Transferencia al 65% y sin friccion en celdas aliadas; guarnicion residual cero en Asalto." },
  { id: 6, name: "Economia de Guerra", desc: "+60% capital en Yacimientos y -15% costo de mejoras; incursiones no convierten tropas." },
  { id: 7, name: "Tierra Arrasada", desc: "Enemigos pierden 20% adicional al conquistarte; tus conquistas pierden 15% de tropa residual." }
];

const SAVE_KEY = "dominio_celular_survival_v1";
const CAMP_KEY = "dominio_celular_campaign_v1";

let appReady = false;
let screenState = "mainMenu";
let prevScreenForGuide = "mainMenu";
let paused = false;
let speed3x = false;
let activeIntervention = 0; // 0=none, 1=incursion, 2=fortify, 3=scorch

// Camara
let camX = 0, camY = 0, camZoom = 10;
let isPanning = false, panStartX = 0, panStartY = 0;
let isDraggingLeft = false, dragStartCell = null, dragCurCell = null;
let hoverCell = null;

// Estado de Survival
let survivalRun = null;
let campaignProgress = JSON.parse(localStorage.getItem(CAMP_KEY) || '{"unlocked":1,"completed":[],"skipped":[]}');
let tutorialStep = 0;

const canvas = document.getElementById("gameCanvas");
const ctx = canvas.getContext("2d");
const miniCanvas = document.getElementById("minimapCanvas");
const miniCtx = miniCanvas.getContext("2d");
const offCanvas = document.createElement("canvas");
const offCtx = offCanvas.getContext("2d");

window.Module = {
  onRuntimeInitialized() {
    appReady = true;
    Module._init_idle_demo();
    fitCamera();
    resizeCanvas();
    refreshCampaignUI();
    refreshSurvivalScreen();
    requestAnimationFrame(mainLoop);
  }
};

function resizeCanvas() {
  canvas.width = window.innerWidth;
  canvas.height = window.innerHeight;
}
window.addEventListener("resize", resizeCanvas);

function fitCamera() {
  if (!appReady) return;
  const w = Module._get_width(), h = Module._get_height();
  camZoom = Math.max(4, Math.min((window.innerWidth - 80) / w, (window.innerHeight - 160) / h));
  camX = (window.innerWidth - w * camZoom) / 2;
  camY = (window.innerHeight - h * camZoom) / 2;
}

function screenToCell(sx, sy) {
  const gx = Math.floor((sx - camX) / camZoom);
  const gy = Math.floor((sy - camY) / camZoom);
  if (gx < 0 || gy < 0 || gx >= Module._get_width() || gy >= Module._get_height()) return null;
  return { x: gx, y: gy };
}

function showScreen(id) {
  ["mainMenu", "campaignScreen", "survivalScreen", "eventScreen", "guideScreen", "pauseModal", "endModal"].forEach(s => {
    document.getElementById(s).classList.toggle("hidden", s !== id);
  });
  screenState = id || "playing";
  const mode = appReady ? Module._get_game_mode() : 0;
  document.getElementById("tacticalHUD").classList.toggle("hidden", id !== null || (mode !== 1 && mode !== 2 && mode !== 4 && mode !== 5));
  document.getElementById("sandboxHUD").classList.toggle("hidden", id !== null || mode !== 3);
  document.getElementById("tutorialBanner").classList.toggle("hidden", id !== null || mode !== 5);
}

// --- Campana ---
const CAMPAIGN_LEVELS = [
  { id: 1, name: "Isla 1 · Llanuras Fertiles", desc: "Abundancia de Tierras Fertiles. Aprende a expandirte y usar el control hibrido." },
  { id: 2, name: "Isla 2 · Paso de las Cordilleras", desc: "Cuellos de botella montanosos. Ideal para Fortificacion de Sector y asedios concentrados." },
  { id: 3, name: "Isla 3 · Archipielago de Flancos", desc: "Multiples arquetipos rivales. Aprovecha la curva inversa y las Incursiones Dirigidas." },
  { id: 4, name: "Isla 4 · Hegemonia Total", desc: "Escenario extremo con gran presion simultanea. Combina Veterania y Tierra Arrasada." }
];

function saveCampaignProgress() {
  localStorage.setItem(CAMP_KEY, JSON.stringify(campaignProgress));
}

function refreshCampaignUI() {
  const grid = document.getElementById("campaignGrid");
  grid.innerHTML = "";
  CAMPAIGN_LEVELS.forEach(lv => {
    const done = campaignProgress.completed.includes(lv.id);
    const skipped = campaignProgress.skipped.includes(lv.id);
    const unlocked = lv.id <= campaignProgress.unlocked;
    const card = document.createElement("div");
    card.className = "level-card";
    card.innerHTML = `
      <div class="row"><strong>${lv.name}</strong><span class="badge">${done ? "Completado" : skipped ? "Saltado" : unlocked ? "Disponible" : "Bloqueado"}</span></div>
      <div class="muted small">${lv.desc}</div>
      <div class="row">
        <button class="btn-primary small" ${unlocked ? "" : "disabled"} data-play="${lv.id}">Jugar</button>
        ${(!done && lv.id < 4) ? `<button class="btn-ghost small" data-skip="${lv.id}">Saltar Nivel</button>` : ""}
      </div>
    `;
    card.querySelector("[data-play]").onclick = () => startCampaign(lv.id);
    const skipBtn = card.querySelector("[data-skip]");
    if (skipBtn) skipBtn.onclick = () => {
      if (!campaignProgress.skipped.includes(lv.id)) campaignProgress.skipped.push(lv.id);
      campaignProgress.unlocked = Math.max(campaignProgress.unlocked, lv.id + 1);
      saveCampaignProgress();
      refreshCampaignUI();
    };
    grid.appendChild(card);
  });
}

function startCampaign(level) {
  Module._init_campaign_level(level);
  paused = false;
  activeIntervention = 0;
  document.getElementById("hudModeLabel").textContent = `Campana · Nivel ${level}`;
  document.getElementById("btnReturnSandbox").classList.add("hidden");
  fitCamera();
  showScreen(null);
}

// --- Survival Roguelite + Guardado Ligero ---
function loadSavedSurvival() {
  try { return JSON.parse(localStorage.getItem(SAVE_KEY) || "null"); } catch { return null; }
}

function persistSurvival(midGameSnapshot = false) {
  if (!survivalRun) return;
  const payload = { ...survivalRun, midGame: null };
  if (midGameSnapshot) {
    const len = Module._export_rle();
    const ptr = Module._get_rle_ptr();
    payload.midGame = Array.from(new Int32Array(Module.HEAP32.buffer, ptr, len));
  }
  localStorage.setItem(SAVE_KEY, JSON.stringify(payload));
}

function refreshSurvivalScreen() {
  const saved = loadSavedSurvival();
  const info = document.getElementById("savedRunInfo");
  const btn = document.getElementById("btnContinueSurvival");
  if (!saved) {
    info.textContent = "No hay ninguna travesia guardada actualmente.";
    btn.classList.add("hidden");
  } else {
    const decNames = saved.decrees.filter(d => d >= 0).map(d => DECREES[d].name).join(", ") || "Ninguno";
    info.innerHTML = `Semilla: <strong>#${saved.seed}</strong><br>Isla actual: <strong>${saved.level}</strong><br>Veterania heredada: <strong>${Math.round(saved.vetFP / 1024)}</strong><br>Decretos: ${decNames}<br>Estado: ${saved.midGame ? "Guardado en mitad de isla" : "Entre islas"}`;
    btn.classList.remove("hidden");
  }
}

function launchSurvivalIsland() {
  const r = survivalRun;
  Module._init_survival_island(r.seed, r.level, r.routeVariant, r.challengeMode, r.vetFP, r.bonusCapFP, r.bonusDefLv, r.decrees[0], r.decrees[1], r.decrees[2]);
  r.bonusCapFP = 0; r.bonusDefLv = 0; r.challengeMode = 0; r.routeVariant = 0;
  paused = false;
  activeIntervention = 0;
  document.getElementById("hudModeLabel").textContent = `Survival · Isla ${r.level} · #${r.seed}`;
  document.getElementById("btnReturnSandbox").classList.add("hidden");
  fitCamera();
  showScreen(null);
}

function openContinuityEvent() {
  const r = survivalRun;
  const nextLv = r.level + 1;
  Module._preview_survival_island(r.seed, nextLv, 0);
  const rec = new Int32Array(Module.HEAP32.buffer, Module._get_recon_buffer(), 16);
  const reconEl = document.getElementById("reconDetails");
  const rivals = [];
  for (let i = 0; i < rec[5]; i++) rivals.push(ARCH_NAMES[rec[6 + i]] || "Rival");
  reconEl.innerHTML = `
    <div><strong>Siguiente destino:</strong> Isla ${nextLv}</div>
    <div><strong>Saturacion de biomas extremos:</strong> ${rec[0]}%</div>
    <div><strong>Predominancia:</strong> Fertiles ${rec[1]}% · Cordilleras ${rec[2]}% · Yacimientos ${rec[3]}% · Pantanales ${rec[4]}%</div>
    <div><strong>Naciones rivales (${rec[5]}):</strong> ${rivals.join(", ")}</div>
  `;

  const decList = document.getElementById("activeDecreesList");
  const activeDecs = r.decrees.filter(d => d >= 0);
  document.getElementById("decreeCount").textContent = activeDecs.length;
  decList.innerHTML = activeDecs.length ? activeDecs.map(d => `<span class="decree-tag">${DECREES[d].name}</span>`).join("") : `<span class="muted small">Ninguno activo</span>`;

  const evType = (r.level - 1) % 4;
  const choicesEl = document.getElementById("eventChoices");
  choicesEl.innerHTML = "";
  const curVet = Module._get_nation_vet_fp(1);
  const curCities = Module._get_nation_cities(1);

  const addChoice = (title, desc, fn) => {
    const b = document.createElement("button");
    b.className = "choice-btn";
    b.innerHTML = `<strong>${title}</strong><div class="muted small">${desc}</div>`;
    b.onclick = () => { fn(); r.level = nextLv; persistSurvival(false); launchSurvivalIsland(); };
    choicesEl.appendChild(b);
  };

  if (evType === 0) {
    document.getElementById("eventTitle").textContent = "Evento: Herencia de Campana";
    addChoice("Archivo de Veterania", "Conservas el 50% de tu Veterania acumulada para la siguiente isla.", () => { r.vetFP = Math.floor(curVet / 2); });
    addChoice("Tesoro de Desembarco", `Reinicias Veterania, pero inicias con +${curCities * 45} de Capital Estrategico.`, () => { r.vetFP = 0; r.bonusCapFP = curCities * 45 * 1024; });
    addChoice("Consolidacion de Guarnicion", "Inicias con +1 nivel gratuito en Cohesion Defensiva y conservas 25% de Veterania.", () => { r.vetFP = Math.floor(curVet / 4); r.bonusDefLv = 1; });
  } else if (evType === 1) {
    document.getElementById("eventTitle").textContent = "Evento: Cartografia de Ruta";
    addChoice("Ruta de Abundancia Volatil", "Prioriza Tierras Fertiles y Yacimientos con mas rivales. Otorga +80 de Capital inicial.", () => { r.routeVariant = 1; r.bonusCapFP = 80 * 1024; r.vetFP = Math.floor(curVet / 3); });
    addChoice("Ruta de Fortalezas Naturales", "Prioriza Cordilleras y Pantanales con menos rivales. Adopta un Decreto Doctrinal.", () => {
      r.routeVariant = 2; r.vetFP = Math.floor(curVet / 3);
      const cand = (r.seed + nextLv * 7) % DECREES.length;
      const slot = r.decrees.indexOf(-1);
      if (slot >= 0 && !r.decrees.includes(cand)) r.decrees[slot] = cand;
    });
  } else if (evType === 2) {
    document.getElementById("eventTitle").textContent = "Evento: Decreto Doctrinal";
    for (let k = 0; k < 3; k++) {
      const decIdx = (r.seed + nextLv * 13 + k * 3) % DECREES.length;
      const d = DECREES[decIdx];
      addChoice(`Adoptar: ${d.name}`, d.desc, () => {
        r.vetFP = Math.floor(curVet / 3);
        const slot = r.decrees.indexOf(-1);
        if (slot >= 0) r.decrees[slot] = d.id; else r.decrees[0] = d.id;
      });
    }
  } else {
    document.getElementById("eventTitle").textContent = "Evento: Desafio de Desembarco";
    addChoice("Desembarco Tardio", "Los rivales obtienen 10 segundos de ventaja inicial, pero ganas +1 nivel de Letalidad Ofensiva.", () => { r.challengeMode = 1; r.vetFP = Math.floor(curVet / 2); });
    addChoice("Frontera Cercada", "Desembarcas en el centro geometrico rodeado de rivales; las ciudades otorgan el doble de Veterania.", () => { r.challengeMode = 2; r.vetFP = Math.floor(curVet / 2); });
    addChoice("Desembarco Estandar", "Sin penalizaciones ni bonificaciones extraordinarias.", () => { r.challengeMode = 0; r.vetFP = Math.floor(curVet / 3); });
  }
  persistSurvival(false);
  showScreen("eventScreen");
}

// --- Tutorial Interactivo ---
const TUT_STEPS = [
  "Paso 1/5: Haz clic izquierdo sobre la Pradera frente a tu frontera para situar tu Foco de Presion, o arrastra para trazar un Vector de Empuje.",
  "Paso 2/5: Pulsa W (Concentracion) o E (Asalto) para observar como tu nacion cambia su forma y empuje.",
  "Paso 3/5: Tienes suficiente Capital Estrategico. Pulsa la tecla 1 o 2 (o haz clic en la barra inferior) para comprar tu primera mejora permanente.",
  "Paso 4/5: El rival dejo su costa derecha con baja densidad (punto magenta al acercar o pasar el cursor). Haz clic derecho sobre su costa para lanzar una Incursion Dirigida.",
  "Paso 5/5: Excelente. Ahora combina tus controles y conquista la ciudad rival para completar el tutorial."
];

function updateTutorialProgress() {
  if (Module._get_game_mode() !== 5) return;
  document.getElementById("tutorialText").textContent = TUT_STEPS[tutorialStep] || TUT_STEPS[4];
}

// --- Bucle Principal y Renderizado ---
let lastTime = 0, accum = 0;
function mainLoop(ts) {
  if (!lastTime) lastTime = ts;
  const dt = Math.min(0.1, (ts - lastTime) / 1000);
  lastTime = ts;

  const mode = Module._get_game_mode();
  const isPlaying = (screenState === "playing" && !paused && mode !== 3) || (screenState === "mainMenu" && mode === 0);
  if (isPlaying) {
    const hz = (mode === 0) ? 10 : (speed3x ? 30 : 10);
    accum += dt;
    const stepDt = 1 / hz;
    let steps = 0;
    while (accum >= stepDt && steps < 4) {
      accum -= stepDt;
      steps++;
    }
    if (steps > 0) {
      Module._step_batch(steps);
      if (mode !== 0 && Module._get_game_status() !== 0) handleEndGame(Module._get_game_status());
    }
  }

  renderWorld();
  if (screenState === "playing" && mode !== 3) updateHUD();
  requestAnimationFrame(mainLoop);
}

function renderWorld() {
  const w = Module._get_width(), h = Module._get_height();
  if (offCanvas.width !== w || offCanvas.height !== h) {
    offCanvas.width = w; offCanvas.height = h;
  }
  const pxPtr = Module._get_pixel_buffer();
  const imgData = new ImageData(new Uint8ClampedArray(Module.HEAPU8.buffer, pxPtr, w * h * 4), w, h);
  offCtx.putImageData(imgData, 0, 0);

  ctx.fillStyle = "#0b1119";
  ctx.fillRect(0, 0, canvas.width, canvas.height);
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(offCanvas, camX, camY, w * camZoom, h * camZoom);

  // Overlays de estado tactico (LOD segun zoom)
  const meta = new Uint32Array(Module.HEAPU32.buffer, Module._get_meta_buffer(), w * h);
  const pops = new Int32Array(Module.HEAP32.buffer, Module._get_pop_buffer(), w * h);

  if (camZoom >= 5) {
    for (let y = 0; y < h; y++) {
      for (let x = 0; x < w; x++) {
        const m = meta[y * w + x];
        const sx = camX + x * camZoom, sy = camY + y * camZoom;
        if (sx + camZoom < 0 || sy + camZoom < 0 || sx > canvas.width || sy > canvas.height) continue;

        const ter = m & 0x0F;
        if (ter === 7) { // Ciudad
          ctx.strokeStyle = "#f5df96";
          ctx.lineWidth = 1.5;
          ctx.strokeRect(sx + 1, sy + 1, camZoom - 2, camZoom - 2);
        }
        if (m & (1 << 4)) { // Cabeza de playa
          ctx.strokeStyle = "#3ce8ff";
          ctx.lineWidth = 2;
          ctx.strokeRect(sx + 1, sy + 1, camZoom - 2, camZoom - 2);
        }
        if (m & (1 << 5)) { // Ruptura de suministro
          ctx.fillStyle = "rgba(235, 64, 52, 0.35)";
          ctx.fillRect(sx, sy, camZoom, camZoom);
        }
        if ((m & (1 << 6)) && ((m >> 12) > 1)) { // Retaguardia rival vulnerable
          ctx.fillStyle = "#ff4fd8";
          ctx.fillRect(sx + camZoom * 0.4, sy + camZoom * 0.4, Math.max(2, camZoom * 0.2), Math.max(2, camZoom * 0.2));
        }
        if (camZoom >= 22 && (m >> 12) > 0) {
          ctx.fillStyle = "rgba(255,255,255,0.85)";
          ctx.font = "10px monospace";
          ctx.fillText(String(pops[y * w + x]), sx + 2, sy + 11);
        }
      }
    }
  }

  // Marcador de Foco o Vector del jugador
  if (Module._get_game_mode() !== 0 && Module._get_game_mode() !== 3) {
    const cm = Module._get_nation_control_mode(1);
    if (cm === 0) {
      const fx = Module._get_nation_focus_x(1), fy = Module._get_nation_focus_y(1);
      if (fx >= 0) {
        ctx.strokeStyle = "#ffffff";
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.arc(camX + (fx + 0.5) * camZoom, camY + (fy + 0.5) * camZoom, Math.max(6, camZoom * 0.7), 0, Math.PI * 2);
        ctx.stroke();
      }
    } else {
      const vx = Module._get_nation_vec_x(1), vy = Module._get_nation_vec_y(1);
      const len = Math.hypot(vx, vy);
      if (len > 0) {
        const cx = canvas.width - 74, cy = 86;
        ctx.strokeStyle = "#349beb";
        ctx.lineWidth = 3;
        ctx.beginPath();
        ctx.moveTo(cx, cy);
        ctx.lineTo(cx + (vx / len) * 26, cy + (vy / len) * 26);
        ctx.stroke();
      }
    }

    // Cola de intervenciones
    const qCnt = Module._get_queue_count();
    if (qCnt > 0) {
      const qp = new Int32Array(Module.HEAP32.buffer, Module._get_queue_ptr(), qCnt * 3);
      for (let i = 0; i < qCnt; i++) {
        const qx = camX + (qp[i * 3 + 1] + 0.5) * camZoom;
        const qy = camY + (qp[i * 3 + 2] + 0.5) * camZoom;
        ctx.strokeStyle = "#f2c94c";
        ctx.setLineDash([4, 3]);
        ctx.beginPath(); ctx.arc(qx, qy, 8, 0, Math.PI * 2); ctx.stroke();
        ctx.setLineDash([]);
      }
    }
  }

  // Flecha de arrastre hibrido en tiempo real
  if (isDraggingLeft && dragStartCell && dragCurCell) {
    const x0 = camX + (dragStartCell.x + 0.5) * camZoom, y0 = camY + (dragStartCell.y + 0.5) * camZoom;
    const x1 = camX + (dragCurCell.x + 0.5) * camZoom, y1 = camY + (dragCurCell.y + 0.5) * camZoom;
    if (Math.hypot(x1 - x0, y1 - y0) >= 8) {
      ctx.strokeStyle = "#6cc4ff";
      ctx.lineWidth = 2.5;
      ctx.beginPath(); ctx.moveTo(x0, y0); ctx.lineTo(x1, y1); ctx.stroke();
    }
  }

  // Minimapa
  if (!document.getElementById("tacticalHUD").classList.contains("hidden")) {
    miniCtx.imageSmoothingEnabled = false;
    miniCtx.drawImage(offCanvas, 0, 0, miniCanvas.width, miniCanvas.height);
  }
}

function updateHUD() {
  const cap = Math.floor(Module._get_nation_capital_fp(1) / 1024);
  const inc = (Module._get_nation_income_fp(1) / 1024).toFixed(1);
  const vetPts = Module._get_nation_vet_fp(1) / 1024;
  const vetPct = Math.round((100 * vetPts) / (120 + vetPts));
  const effOff = (Module._get_nation_eff_off(1) / 1024).toFixed(2);

  document.getElementById("hudCapital").textContent = cap;
  document.getElementById("hudIncome").textContent = `+${inc}/s`;
  document.getElementById("hudVet").textContent = `+${vetPct}%`;
  document.getElementById("hudOffMult").textContent = `${effOff}x`;

  const pos = Module._get_nation_posture(1);
  document.querySelectorAll(".btn-posture").forEach(b => b.classList.toggle("active", Number(b.dataset.pos) === pos));

  for (let i = 0; i < 3; i++) {
    const cd = Module._get_nation_cd(1, i);
    document.getElementById(`cd${i}`).textContent = cd > 0 ? `${(cd / 10).toFixed(1)}s` : "";
  }
  const qCnt = Module._get_queue_count();
  document.getElementById("hudQueueCount").textContent = qCnt > 0 ? `(Cola: ${qCnt}/2 · Esc)` : "";

  for (let s = 0; s < 4; s++) {
    const lv = Module._get_nation_upgrade(1, s);
    const cost = 100 + 80 * lv;
    document.getElementById(`lv${s}`).textContent = lv;
    document.getElementById(`uc${s}`).textContent = lv >= 5 ? "MAX" : cost;
    const btn = document.querySelector(`.btn-upg[data-upg="${s}"]`);
    btn.classList.toggle("affordable", lv < 5 && cap >= cost);
  }

  // Barra de dominio territorial
  const domBar = document.getElementById("dominanceBar");
  let totalCells = 0;
  const parts = [];
  for (let n = 1; n < 10; n++) {
    const c = Module._get_nation_cells(n);
    if (c > 0) {
      totalCells += c;
      const col = Module._get_nation_color(n);
      parts.push({ c, css: `rgb(${col & 255},${(col >> 8) & 255},${(col >> 16) & 255})` });
    }
  }
  domBar.innerHTML = parts.map(p => `<div style="width:${(p.c * 100) / (totalCells || 1)}%;background:${p.css}"></div>`).join("");

  // Tabla Tab si esta abierta
  if (!document.getElementById("tabOverlay").classList.contains("hidden")) {
    const tb = document.getElementById("tabTableBody");
    let rows = "";
    for (let n = 1; n < 10; n++) {
      if (!Module._get_nation_active(n)) continue;
      rows += `<tr><td>Nacion ${n}</td><td>${ARCH_NAMES[Module._get_nation_archetype(n)]}</td><td>${Module._get_nation_cells(n)}</td><td>${Module._get_nation_cities(n)}</td><td>${(Module._get_nation_eff_off(n) / 1024).toFixed(2)}x</td></tr>`;
    }
    tb.innerHTML = rows;
  }
}

function handleEndGame(status) {
  const mode = Module._get_game_mode();
  if (mode === 2 && status === 1) { openContinuityEvent(); return; }

  const title = document.getElementById("endTitle");
  const desc = document.getElementById("endDesc");
  const actions = document.getElementById("endActions");
  actions.innerHTML = "";
  const addBtn = (lbl, cls, fn) => {
    const b = document.createElement("button"); b.className = cls; b.textContent = lbl; b.onclick = fn; actions.appendChild(b);
  };

  if (status === 1) {
    title.textContent = "Victoria Territorial";
    desc.textContent = "Has consolidado el dominio completo de la isla.";
    if (mode === 1) {
      const lv = Number(document.getElementById("hudModeLabel").textContent.match(/\d+/)?.[0] || 1);
      if (!campaignProgress.completed.includes(lv)) campaignProgress.completed.push(lv);
      campaignProgress.unlocked = Math.max(campaignProgress.unlocked, Math.min(4, lv + 1));
      saveCampaignProgress(); refreshCampaignUI();
      if (lv < 4) addBtn("Siguiente Nivel", "btn-primary", () => startCampaign(lv + 1));
    }
    if (mode === 4) addBtn("Volver al Editor Sandbox", "btn-primary", () => { Module._sandbox_return_editor(); showScreen(null); });
  } else {
    title.textContent = "Derrota";
    desc.textContent = "Tu nacion ha perdido todo su territorio.";
    if (mode === 1) {
      const lv = Number(document.getElementById("hudModeLabel").textContent.match(/\d+/)?.[0] || 1);
      addBtn("Reintentar Nivel", "btn-primary", () => startCampaign(lv));
      if (lv < 4) addBtn("Saltar Nivel", "btn-secondary", () => {
        campaignProgress.unlocked = Math.max(campaignProgress.unlocked, lv + 1);
        saveCampaignProgress(); startCampaign(lv + 1);
      });
    } else if (mode === 2) {
      localStorage.removeItem(SAVE_KEY);
      desc.textContent = `Travesia finalizada en la Isla ${survivalRun.level} (Semilla #${survivalRun.seed}).`;
      addBtn("Reintentar misma semilla", "btn-primary", () => {
        survivalRun = { seed: survivalRun.seed, level: 1, vetFP: 0, bonusCapFP: 0, bonusDefLv: 0, routeVariant: 0, challengeMode: 0, decrees: [-1, -1, -1] };
        launchSurvivalIsland();
      });
    } else if (mode === 4) {
      addBtn("Volver al Editor Sandbox", "btn-primary", () => { Module._sandbox_return_editor(); showScreen(null); });
    }
  }
  addBtn("Volver al Menu Principal", "btn-ghost", () => { Module._init_idle_demo(); fitCamera(); showScreen("mainMenu"); });
  showScreen("endModal");
}

// --- Eventos de Raton y Teclado ---
canvas.addEventListener("contextmenu", e => e.preventDefault());
canvas.addEventListener("wheel", e => {
  if (screenState !== "playing") return;
  const factor = e.deltaY < 0 ? 1.15 : 0.87;
  const newZoom = Math.max(3, Math.min(36, camZoom * factor));
  camX = e.clientX - (e.clientX - camX) * (newZoom / camZoom);
  camY = e.clientY - (e.clientY - camY) * (newZoom / camZoom);
  camZoom = newZoom;
});

canvas.addEventListener("mousedown", e => {
  if (screenState !== "playing") return;
  if (e.button === 1) { isPanning = true; panStartX = e.clientX - camX; panStartY = e.clientY - camY; return; }
  const cell = screenToCell(e.clientX, e.clientY);
  if (!cell) return;
  const mode = Module._get_game_mode();

  if (mode === 3) {
    if (e.button === 0) {
      isDraggingLeft = true;
      Module._sandbox_begin_edit();
      paintSandboxAt(cell);
    }
    return;
  }

  if (e.button === 2) {
    Module._cmd_intervention(1, cell.x, cell.y);
    if (mode === 5 && tutorialStep === 3) { tutorialStep = 4; updateTutorialProgress(); }
    return;
  }

  if (e.button === 0) {
    if (activeIntervention > 0) {
      Module._cmd_intervention(activeIntervention, cell.x, cell.y);
      if (mode === 5 && activeIntervention === 1 && tutorialStep === 3) { tutorialStep = 4; updateTutorialProgress(); }
      activeIntervention = 0;
      document.querySelectorAll(".btn-action").forEach(b => b.classList.remove("active"));
      return;
    }
    isDraggingLeft = true;
    dragStartCell = cell;
    dragCurCell = cell;
  }
});

canvas.addEventListener("mousemove", e => {
  if (isPanning) { camX = e.clientX - panStartX; camY = e.clientY - panStartY; return; }
  const cell = screenToCell(e.clientX, e.clientY);
  hoverCell = cell;
  const pill = document.getElementById("cursorPill");
  if (screenState !== "playing" || !cell) { pill.classList.add("hidden"); return; }

  const mode = Module._get_game_mode();
  if (isDraggingLeft && mode === 3) paintSandboxAt(cell);
  else if (isDraggingLeft) dragCurCell = cell;

  const ter = Module._get_cell_terrain(cell.x, cell.y);
  const own = Module._get_cell_owner(cell.x, cell.y);
  const pop = (Module._get_cell_pop_fp(cell.x, cell.y) / 1024).toFixed(1);
  const flg = Module._get_cell_flags(cell.x, cell.y);
  let txt = `${TERRAIN_NAMES[ter]}`;
  if (own > 0) txt += ` · Nacion ${own} (${pop})`;
  if (own > 1 && (flg & 2)) txt += " · RETAGUARDIA VULNERABLE (+XP)";
  pill.textContent = txt;
  pill.style.left = `${e.clientX + 14}px`;
  pill.style.top = `${e.clientY + 14}px`;
  pill.classList.remove("hidden");
});

window.addEventListener("mouseup", e => {
  if (e.button === 1) { isPanning = false; return; }
  if (!isDraggingLeft) return;
  isDraggingLeft = false;
  const mode = Module._get_game_mode();
  if (mode === 3) {
    Module._sandbox_commit_edit();
    document.getElementById("sbHistoryCount").textContent = `Nodos: ${Module._get_history_count()}`;
    return;
  }
  if (dragStartCell && dragCurCell) {
    const dist = Math.hypot(dragCurCell.x - dragStartCell.x, dragCurCell.y - dragStartCell.y);
    if (dist >= 2) Module._cmd_set_vector(dragStartCell.x, dragStartCell.y, dragCurCell.x, dragCurCell.y);
    else Module._cmd_set_focus(dragStartCell.x, dragStartCell.y);
    if (mode === 5 && tutorialStep === 0) { tutorialStep = 1; updateTutorialProgress(); }
  }
  dragStartCell = dragCurCell = null;
});

function paintSandboxAt(cell) {
  const r = Number(document.getElementById("sbRadius").value);
  const t = Number(document.getElementById("sbTerrain").value);
  const o = Number(document.getElementById("sbOwner").value);
  Module._sandbox_paint(cell.x, cell.y, r, t, o);
}

window.addEventListener("keydown", e => {
  if (screenState !== "playing") return;
  const mode = Module._get_game_mode();
  if (e.key === "Shift") speed3x = true;
  if (e.key === "Tab") { e.preventDefault(); document.getElementById("tabOverlay").classList.remove("hidden"); }
  if (mode === 3) return;

  const k = e.key.toLowerCase();
  if (k === " ") { e.preventDefault(); paused = !paused; document.getElementById("btnTogglePause").textContent = paused ? "Reanudar" : "Pausar"; }
  else if (k === "q") { Module._cmd_set_posture(0); }
  else if (k === "w") { Module._cmd_set_posture(1); if (mode === 5 && tutorialStep === 1) { tutorialStep = 2; updateTutorialProgress(); } }
  else if (k === "e") { Module._cmd_set_posture(2); if (mode === 5 && tutorialStep === 1) { tutorialStep = 2; updateTutorialProgress(); } }
  else if (k >= "1" && k <= "4") {
    if (Module._cmd_buy_upgrade(Number(k) - 1) && mode === 5 && tutorialStep === 2) { tutorialStep = 3; updateTutorialProgress(); }
  }
  else if (k === "r") toggleIntervention(1);
  else if (k === "f") toggleIntervention(2);
  else if (k === "x") toggleIntervention(3);
  else if (e.key === "Escape") {
    if (activeIntervention > 0) toggleIntervention(0);
    else if (Module._get_queue_count() > 0) Module._cmd_clear_queue();
    else openPauseMenu();
  }
});

window.addEventListener("keyup", e => {
  if (e.key === "Shift") speed3x = false;
  if (e.key === "Tab") document.getElementById("tabOverlay").classList.add("hidden");
});

function toggleIntervention(act) {
  activeIntervention = (activeIntervention === act) ? 0 : act;
  document.querySelectorAll(".btn-action").forEach(b => b.classList.toggle("active", Number(b.dataset.act) === activeIntervention));
}

function openPauseMenu() {
  paused = true;
  document.getElementById("btnSaveAndExit").classList.toggle("hidden", Module._get_game_mode() !== 2);
  showScreen("pauseModal");
}

// --- Enlaces de Botones de Interfaz ---
document.getElementById("btnOpenCampaign").onclick = () => { refreshCampaignUI(); showScreen("campaignScreen"); };
document.getElementById("btnOpenSurvival").onclick = () => { refreshSurvivalScreen(); showScreen("survivalScreen"); };
document.getElementById("btnOpenSandbox").onclick = () => { Module._init_sandbox(64, 48); fitCamera(); showScreen(null); };
document.getElementById("btnOpenGuide").onclick = () => { prevScreenForGuide = "mainMenu"; showScreen("guideScreen"); };
document.getElementById("btnStartTutorial").onclick = () => {
  tutorialStep = 0; Module._init_tutorial(); paused = false;
  document.getElementById("hudModeLabel").textContent = "Tutorial Interactivo";
  document.getElementById("btnReturnSandbox").classList.add("hidden");
  fitCamera(); updateTutorialProgress(); showScreen(null);
};
document.getElementById("btnTutorialSkip").onclick = () => { Module._init_idle_demo(); fitCamera(); showScreen("mainMenu"); };

document.querySelectorAll("[data-back]").forEach(b => b.onclick = () => showScreen(b.dataset.back));
document.getElementById("btnCloseGuide").onclick = () => showScreen(prevScreenForGuide);
document.querySelectorAll(".tab").forEach(t => t.onclick = () => {
  document.querySelectorAll(".tab").forEach(x => x.classList.remove("active"));
  document.querySelectorAll(".tab-content").forEach(x => x.classList.remove("active"));
  t.classList.add("active");
  document.getElementById(t.dataset.tab).classList.add("active");
});

document.getElementById("btnRandomSeed").onclick = () => { document.getElementById("inpSeed").value = Math.floor(100000 + Math.random() * 899999); };
document.getElementById("btnNewSurvival").onclick = () => {
  const seed = Math.max(1, parseInt(document.getElementById("inpSeed").value, 10) || 482910);
  survivalRun = { seed, level: 1, vetFP: 0, bonusCapFP: 0, bonusDefLv: 0, routeVariant: 0, challengeMode: 0, decrees: [-1, -1, -1] };
  persistSurvival(false);
  launchSurvivalIsland();
};
document.getElementById("btnContinueSurvival").onclick = () => {
  survivalRun = loadSavedSurvival();
  if (!survivalRun) return;
  launchSurvivalIsland();
  if (survivalRun.midGame && survivalRun.midGame.length > 4) {
    const arr = Int32Array.from(survivalRun.midGame);
    const ptr = Module._get_rle_ptr();
    new Int32Array(Module.HEAP32.buffer, ptr, arr.length).set(arr);
    Module._import_rle(ptr, arr.length);
  }
};
document.getElementById("btnEventSaveExit").onclick = () => { persistSurvival(false); Module._init_idle_demo(); fitCamera(); showScreen("mainMenu"); };

document.getElementById("btnPause").onclick = openPauseMenu;
document.getElementById("btnTogglePause").onclick = () => { paused = !paused; document.getElementById("btnTogglePause").textContent = paused ? "Reanudar" : "Pausar"; };
document.getElementById("btnSpeed").onclick = () => { speed3x = !speed3x; document.getElementById("btnSpeed").textContent = speed3x ? "3x Activo" : "1x (Shift: 3x)"; };
document.getElementById("btnResume").onclick = () => { paused = false; showScreen(null); };
document.getElementById("btnRestartLevel").onclick = () => {
  const mode = Module._get_game_mode();
  if (mode === 1) startCampaign(Number(document.getElementById("hudModeLabel").textContent.match(/\d+/)?.[0] || 1));
  else if (mode === 2) launchSurvivalIsland();
  else if (mode === 5) { tutorialStep = 0; Module._init_tutorial(); updateTutorialProgress(); paused = false; showScreen(null); }
  else { Module._sandbox_play_map(); paused = false; showScreen(null); }
};
document.getElementById("btnPauseGuide").onclick = () => { prevScreenForGuide = "pauseModal"; showScreen("guideScreen"); };
document.getElementById("btnSaveAndExit").onclick = () => { persistSurvival(true); Module._init_idle_demo(); fitCamera(); showScreen("mainMenu"); };
document.getElementById("btnQuitToMenu").onclick = () => { Module._init_idle_demo(); fitCamera(); showScreen("mainMenu"); };

document.querySelectorAll(".btn-posture").forEach(b => b.onclick = () => Module._cmd_set_posture(Number(b.dataset.pos)));
document.querySelectorAll(".btn-action").forEach(b => b.onclick = () => toggleIntervention(Number(b.dataset.act)));
document.querySelectorAll(".btn-upg").forEach(b => b.onclick = () => {
  if (Module._cmd_buy_upgrade(Number(b.dataset.upg)) && Module._get_game_mode() === 5 && tutorialStep === 2) {
    tutorialStep = 3; updateTutorialProgress();
  }
});

// Sandbox
document.getElementById("btnSbMenu").onclick = () => { Module._init_idle_demo(); fitCamera(); showScreen("mainMenu"); };
document.getElementById("btnSbPlay").onclick = () => {
  Module._sandbox_play_map(); paused = false;
  document.getElementById("hudModeLabel").textContent = "Sandbox · Partida";
  document.getElementById("btnReturnSandbox").classList.remove("hidden");
  showScreen(null);
};
document.getElementById("btnReturnSandbox").onclick = () => { Module._sandbox_return_editor(); showScreen(null); };
document.getElementById("btnSbUndo").onclick = () => { Module._sandbox_undo(); };
document.getElementById("btnSbRedo").onclick = () => { Module._sandbox_redo(); };
document.getElementById("sbRadius").oninput = e => { document.getElementById("sbRadiusVal").textContent = e.target.value; };
document.getElementById("btnSbExport").onclick = () => {
  const len = Module._export_rle();
  const arr = Array.from(new Int32Array(Module.HEAP32.buffer, Module._get_rle_ptr(), len));
  const blob = new Blob([JSON.stringify({ rle: arr })], { type: "application/json" });
  const a = document.createElement("a"); a.href = URL.createObjectURL(blob); a.download = "mapa.caworld.json"; a.click();
};
document.getElementById("btnSbImport").onclick = () => {
  const inp = document.createElement("input"); inp.type = "file"; inp.accept = ".json";
  inp.onchange = async () => {
    const data = JSON.parse(await inp.files[0].text());
    if (data.rle) {
      const arr = Int32Array.from(data.rle);
      const ptr = Module._get_rle_ptr();
      new Int32Array(Module.HEAP32.buffer, ptr, arr.length).set(arr);
      Module._import_rle(ptr, arr.length);
    }
  };
  inp.click();
};
