/*
 * Archivo: web/ui_redesign.js
 * Proposito: Capa de mejoras visuales e interactivas sobre app.js:
 *            - Controles segmentados y tarjetas de unidad sincronizadas.
 *            - Barra de balance territorial y notificacion no intrusiva de Doctrina.
 *            - Renderizado vectorial de tropas (Tanque, Artilleria, Avion, Peloton),
 *              anillos radiales de produccion urbana y trayectorias animadas.
 *            - Leyenda desplegable, arbol colapsable y salto de camara desde eventos.
 */

(function initUiRedesign() {
    let manualDrawerInteraction = false;
    let dashPhase = 0;

    // 1. Controles segmentados de envio dirigido
    const segBtns = document.querySelectorAll("#segDispatchAmt .seg-btn");
    const selSendAmt = document.getElementById("selCampSendAmt");
    segBtns.forEach(btn => {
        btn.addEventListener("click", () => {
            segBtns.forEach(b => b.classList.remove("active"));
            btn.classList.add("active");
            if (selSendAmt) {
                selSendAmt.value = btn.dataset.val;
                selSendAmt.dispatchEvent(new Event("change"));
            }
        });
    });

    // 2. Tarjetas de produccion urbana sincronizadas con selCampUnitType
    const unitCards = document.querySelectorAll("#unitCardsBar .unit-card-btn");
    const selUnitType = document.getElementById("selCampUnitType");
    unitCards.forEach(card => {
        card.addEventListener("click", () => {
            unitCards.forEach(c => c.classList.remove("active"));
            card.classList.add("active");
            if (selUnitType) {
                selUnitType.value = card.dataset.unit;
                selUnitType.dispatchEvent(new Event("change"));
            }
        });
    });

    // 3. Leyenda visual y arbol colapsable
    const legendPop = document.getElementById("legendPopover");
    const btnLegend = document.getElementById("btnToggleLegend");
    const btnCloseLegend = document.getElementById("btnCloseLegend");
    if (btnLegend && legendPop) {
        btnLegend.addEventListener("click", () => {
            const isHidden = legendPop.classList.toggle("hidden");
            btnLegend.classList.toggle("drawer-open", !isHidden);
        });
    }
    if (btnCloseLegend && legendPop) {
        btnCloseLegend.addEventListener("click", () => {
            legendPop.classList.add("hidden");
            if (btnLegend) btnLegend.classList.remove("drawer-open");
        });
    }

    const timelineDock = document.getElementById("timelineDock");
    const btnToggleTimeline = document.getElementById("btnToggleTimeline");
    if (btnToggleTimeline && timelineDock) {
        btnToggleTimeline.addEventListener("click", () => {
            const collapsed = timelineDock.classList.toggle("collapsed");
            btnToggleTimeline.textContent = collapsed ? "Expandir" : "Contraer";
            if (typeof resizeCanvas === "function") setTimeout(resizeCanvas, 200);
        });
    }

    // 4. Evitar auto-apertura intrusiva del panel de Doctrina durante la partida
    ["btnToggleUpgrades", "btnUpgradeHandle", "btnCloseUpgrades"].forEach(id => {
        const el = document.getElementById(id);
        if (el) {
            el.addEventListener("mousedown", () => { manualDrawerInteraction = true; });
            el.addEventListener("click", () => { setTimeout(() => { manualDrawerInteraction = false; }, 50); });
        }
    });

    if (typeof window.setUpgradePanelOpen === "function") {
        const origSetUpgradePanelOpen = window.setUpgradePanelOpen;
        window.setUpgradePanelOpen = function (open) {
            if (open && !manualDrawerInteraction) {
                return; // Se notifica mediante el contador del boton en lugar de tapar el mapa
            }
            origSetUpgradePanelOpen(open);
        };
    }

    // 5. Envolver refreshTacticalHUD para barra de balance, insignia de doctrina y estado de tarjetas
    if (typeof window.refreshTacticalHUD === "function") {
        const origRefreshHUD = window.refreshTacticalHUD;
        window.refreshTacticalHUD = function () {
            origRefreshHUD();
            if (typeof Module === "undefined" || !Module._get_team_count) return;

            const pTeam = typeof getPlayerTeamId === "function" ? getPlayerTeamId() : 1;

            // Actualizar barra de balance territorial
            const bar = document.getElementById("territoryBalanceBar");
            const shareLbl = document.getElementById("lblPlayerShare");
            if (bar) {
                const tc = Module._get_team_count();
                let totalArea = 0;
                const teams = [];
                for (let t = 1; t <= tc; t++) {
                    if (Module._is_team_active(t) === 1) {
                        const a = Module._get_team_area(t);
                        totalArea += a;
                        teams.push({ id: t, area: a });
                    }
                }
                if (totalArea > 0) {
                    bar.innerHTML = teams.map(tm => {
                        const pct = (tm.area / totalArea) * 100;
                        const col = typeof getTeamHexColor === "function" ? getTeamHexColor(tm.id) : "#38bdf8";
                        return `<div class="balance-seg" style="width:${pct.toFixed(1)}%; background:${col};"></div>`;
                    }).join("");
                    const pEntry = teams.find(tm => tm.id === pTeam);
                    if (shareLbl) shareLbl.textContent = `${Math.round(((pEntry ? pEntry.area : 0) / totalArea) * 100)}%`;
                }
            }

            // Sincronizar tarjeta del Tanque
            const cardTank = document.getElementById("cardUnitTank");
            const lblTankSub = document.getElementById("lblCardTankSub");
            if (cardTank && lblTankSub && Module._is_tank_researched) {
                const resDone = Module._is_tank_researched(pTeam) === 1;
                const tankCd = Module._get_tank_cooldown ? Module._get_tank_cooldown(pTeam) : 0;
                cardTank.classList.toggle("locked", !resDone || tankCd > 0);
                if (!resDone) lblTankSub.textContent = "Requiere Investigacion";
                else if (tankCd > 0) lblTankSub.textContent = `Recarga: ${tankCd}t`;
                else lblTankSub.textContent = "130 sum. · 32t · Ruptura";
            }

            // Actualizar contador de mejoras disponibles en el boton Doctrina
            const badge = document.getElementById("badgeUpgradesReady");
            if (badge) {
                const readyCount = document.querySelectorAll("#drawerUpgrades .affordable").length;
                badge.textContent = String(readyCount);
                badge.classList.toggle("visible", readyCount > 0);
            }
        };
    }

    // 6. Renderizado vectorial de unidades moviles y anillos radiales de produccion urbana
    function drawUnitSilhouette(type, cx, cy, angle, r, fillCol) {
        ctx.save();
        ctx.translate(cx, cy);
        ctx.rotate(angle);
        ctx.fillStyle = fillCol;
        ctx.strokeStyle = "#f8fafc";
        ctx.lineWidth = Math.max(1.2, r * 0.18);

        if (type === 1) {
            // Tanque de Ruptura: chasis blindado + torreta y canon
            ctx.fillRect(-r * 0.95, -r * 0.68, r * 1.9, r * 1.36);
            ctx.strokeRect(-r * 0.95, -r * 0.68, r * 1.9, r * 1.36);
            ctx.beginPath();
            ctx.arc(-r * 0.1, 0, r * 0.42, 0, Math.PI * 2);
            ctx.fill();
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(r * 0.25, 0);
            ctx.lineTo(r * 1.35, 0);
            ctx.stroke();
        } else if (type === 2) {
            // Avion de Infiltracion: ala delta estilizada
            ctx.beginPath();
            ctx.moveTo(r * 1.35, 0);
            ctx.lineTo(-r * 0.85, -r * 1.05);
            ctx.lineTo(-r * 0.4, 0);
            ctx.lineTo(-r * 0.85, r * 1.05);
            ctx.closePath();
            ctx.fill();
            ctx.stroke();
        } else if (type === 5) {
            // Artilleria de Asedio: plataforma octogonal + canon largo
            ctx.beginPath();
            ctx.arc(0, 0, r * 0.72, 0, Math.PI * 2);
            ctx.fill();
            ctx.stroke();
            ctx.lineWidth = Math.max(2, r * 0.28);
            ctx.beginPath();
            ctx.moveTo(0, 0);
            ctx.lineTo(r * 1.4, 0);
            ctx.stroke();
        } else if (type === 3 || type === 4) {
            // Bomba / Bomba+: ojiva
            ctx.fillStyle = "#f97316";
            ctx.beginPath();
            ctx.moveTo(r * 1.2, 0);
            ctx.lineTo(-r * 0.6, -r * 0.65);
            ctx.lineTo(-r * 0.9, 0);
            ctx.lineTo(-r * 0.6, r * 0.65);
            ctx.closePath();
            ctx.fill();
            ctx.stroke();
        } else {
            // Peloton dirigido / Ingeniero: galon tactico orientado
            ctx.beginPath();
            ctx.moveTo(r * 1.05, 0);
            ctx.lineTo(-r * 0.7, -r * 0.78);
            ctx.lineTo(-r * 0.25, 0);
            ctx.lineTo(-r * 0.7, r * 0.78);
            ctx.closePath();
            ctx.fill();
            ctx.stroke();
        }
        ctx.restore();
    }

    if (typeof window.renderMobileUnitsAndProduction === "function") {
        window.renderMobileUnitsAndProduction = function () {
            dashPhase = (dashPhase + 0.6) % 24;

            // Anillos radiales de produccion urbana
            const pCount = Module._get_prod_count();
            if (pCount > 0) {
                const arr = new Int32Array(Module.HEAP32.buffer, Module._get_prod_ptr(), pCount * 7);
                for (let i = 0; i < pCount; i++) {
                    const x = arr[i * 7 + 0], y = arr[i * 7 + 1];
                    const rem = arr[i * 7 + 4], tot = arr[i * 7 + 5], blocked = arr[i * 7 + 6];
                    const cx = camPanX + (x + 0.5) * camZoom;
                    const cy = camPanY + (y + 0.5) * camZoom;
                    const rad = Math.max(7, camZoom * 0.78);
                    const prog = tot > 0 ? (tot - rem) / tot : 0;

                    ctx.save();
                    ctx.beginPath();
                    ctx.arc(cx, cy, rad, 0, Math.PI * 2);
                    ctx.strokeStyle = "rgba(15, 23, 42, 0.78)";
                    ctx.lineWidth = 3.5;
                    ctx.stroke();

                    ctx.beginPath();
                    ctx.arc(cx, cy, rad, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * prog);
                    ctx.strokeStyle = blocked ? "#ef4444" : "#38bdf8";
                    ctx.lineWidth = 3;
                    ctx.stroke();
                    ctx.restore();
                }
            }

            // Unidades moviles con siluetas vectoriales
            const uCount = Module._get_unit_count();
            if (uCount > 0) {
                const arr = new Int32Array(Module.HEAP32.buffer, Module._get_units_ptr(), uCount * 7);
                for (let i = 0; i < uCount; i++) {
                    const team = arr[i * 7 + 0], type = arr[i * 7 + 1];
                    const x = arr[i * 7 + 2], y = arr[i * 7 + 3];
                    const tx = arr[i * 7 + 4], ty = arr[i * 7 + 5];
                    const troops = arr[i * 7 + 6];
                    const cx = camPanX + (x + 0.5) * camZoom;
                    const cy = camPanY + (y + 0.5) * camZoom;
                    const tcx = camPanX + (tx + 0.5) * camZoom;
                    const tcy = camPanY + (ty + 0.5) * camZoom;
                    const angle = Math.atan2(tcy - cy, tcx - cx);

                    // Trayectoria animada
                    if (type === 2 || type === 3 || type === 4) {
                        ctx.save();
                        ctx.strokeStyle = "rgba(186, 230, 253, 0.55)";
                        ctx.lineWidth = 1.4;
                        ctx.setLineDash([6, 5]);
                        ctx.lineDashOffset = -dashPhase;
                        ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(tcx, tcy); ctx.stroke();
                        ctx.restore();
                    } else if (type === 5 && (Math.abs(x - tx) + Math.abs(y - ty) <= 10)) {
                        ctx.save();
                        ctx.strokeStyle = "rgba(251, 146, 60, 0.8)";
                        ctx.lineWidth = 1.6;
                        ctx.setLineDash([5, 4]);
                        ctx.lineDashOffset = -dashPhase;
                        ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(tcx, tcy); ctx.stroke();
                        ctx.setLineDash([]);
                        ctx.fillStyle = "rgba(249, 115, 22, 0.14)";
                        ctx.strokeStyle = "rgba(251, 146, 60, 0.65)";
                        ctx.beginPath();
                        ctx.moveTo(tcx, tcy - 4.2 * camZoom); ctx.lineTo(tcx + 4.2 * camZoom, tcy);
                        ctx.lineTo(tcx, tcy + 4.2 * camZoom); ctx.lineTo(tcx - 4.2 * camZoom, tcy);
                        ctx.closePath(); ctx.fill(); ctx.stroke();
                        ctx.restore();
                    }

                    const r = Math.max(5.5, Math.min(14, camZoom * 0.52));
                    const fillCol = typeof getTeamHexColor === "function" ? getTeamHexColor(team) : "#38bdf8";

                    // Halo de contraste para legibilidad inmediata
                    ctx.save();
                    ctx.fillStyle = "rgba(6, 11, 20, 0.55)";
                    ctx.beginPath();
                    ctx.arc(cx, cy, r * 1.25, 0, Math.PI * 2);
                    ctx.fill();
                    ctx.restore();

                    drawUnitSilhouette(type, cx, cy, angle, r, fillCol);

                    if (troops > 0 && camZoom >= 7) {
                        ctx.save();
                        ctx.font = "700 9px ui-monospace, monospace";
                        ctx.textAlign = "center";
                        ctx.fillStyle = "#f8fafc";
                        ctx.strokeStyle = "rgba(6, 11, 20, 0.9)";
                        ctx.lineWidth = 2.5;
                        ctx.strokeText(String(troops), cx, cy + r + 9);
                        ctx.fillText(String(troops), cx, cy + r + 9);
                        ctx.restore();
                    }
                }
            }

            // Celdas candidatas para fundar ciudad
            if (typeof campCityPaused !== "undefined" && campCityPaused) {
                const cCount = Module._get_city_candidate_count();
                if (cCount > 0) {
                    const arr = new Int32Array(Module.HEAP32.buffer, Module._get_city_candidates_ptr(), cCount * 2);
                    ctx.save();
                    ctx.fillStyle = "rgba(16, 185, 129, 0.55)";
                    ctx.strokeStyle = "#fde047";
                    ctx.lineWidth = 2;
                    for (let i = 0; i < cCount; i++) {
                        const px = camPanX + arr[i * 2] * camZoom;
                        const py = camPanY + arr[i * 2 + 1] * camZoom;
                        ctx.fillRect(px, py, camZoom, camZoom);
                        ctx.strokeRect(px, py, camZoom, camZoom);
                    }
                    ctx.restore();
                }
            }

            // Marco de origen seleccionado
            if (typeof isTacticalMode === "function" && isTacticalMode() && typeof campOriginCell !== "undefined" && campOriginCell) {
                ctx.save();
                ctx.strokeStyle = "#38bdf8";
                ctx.lineWidth = 2.2;
                ctx.strokeRect(camPanX + campOriginCell.x * camZoom, camPanY + campOriginCell.y * camZoom, camZoom, camZoom);
                ctx.restore();
            }
        };
    }

    // 7. Salto de camara al hacer clic en un evento del feed tactico
    const feedEl = document.getElementById("actionFeed");
    if (feedEl) {
        feedEl.addEventListener("click", (evt) => {
            const item = evt.target.closest(".feed-item");
            if (!item || typeof Module === "undefined" || !Module._get_action_event_count) return;
            const items = Array.from(feedEl.querySelectorAll(".feed-item"));
            const idx = items.indexOf(item);
            const cnt = Module._get_action_event_count();
            if (idx >= 0 && cnt > 0) {
                const arr = new Int32Array(Module.HEAP32.buffer, Module._get_action_event_ptr(), cnt * 5);
                const revIdx = Math.max(0, cnt - 1 - idx);
                const ex = arr[revIdx * 5 + 3];
                const ey = arr[revIdx * 5 + 4];
                camPanX = canvas.width / 2 - (ex + 0.5) * camZoom;
                camPanY = canvas.height / 2 - (ey + 0.5) * camZoom;
                if (typeof renderAll === "function") renderAll();
            }
        });
    }
})();
