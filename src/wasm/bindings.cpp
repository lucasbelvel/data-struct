#include "../engine/SimulationEngine.hpp"
#include <emscripten.h>

static Engine::SimulationWorld g_world;

extern "C" {

EMSCRIPTEN_KEEPALIVE void init_sandbox(int w, int h) { g_world.loadSandbox(w, h); }
EMSCRIPTEN_KEEPALIVE void init_xor(int a, int b) { g_world.loadXorGate(a != 0, b != 0); }
EMSCRIPTEN_KEEPALIVE void init_blank_map(int w, int h) { g_world.initBlankMap(w, h); }
EMSCRIPTEN_KEEPALIVE void init_campaign_level(int level) { g_world.loadCampaignLevel(level); }
EMSCRIPTEN_KEEPALIVE void init_tutorial() { g_world.loadTutorialLevel(); }
EMSCRIPTEN_KEEPALIVE void init_menu_demo_4bots(uint32_t seed) { g_world.loadMenuDemo4Bots(seed); }
EMSCRIPTEN_KEEPALIVE int get_tutorial_phase() { return g_world.getTutorialPhase(); }
EMSCRIPTEN_KEEPALIVE void set_tutorial_phase(int p) { g_world.setTutorialPhase(p); }
EMSCRIPTEN_KEEPALIVE int poll_tutorial_pause() { return g_world.pollTutorialPause(); }
EMSCRIPTEN_KEEPALIVE void init_survival(uint32_t seed) { g_world.loadSurvival(seed); }
EMSCRIPTEN_KEEPALIVE void next_survival_island() { g_world.nextSurvivalIsland(); }
EMSCRIPTEN_KEEPALIVE int get_survival_island() { return g_world.getSurvivalIsland(); }
EMSCRIPTEN_KEEPALIVE void set_survival_island(int isl) { g_world.setSurvivalIsland(isl); }
EMSCRIPTEN_KEEPALIVE int get_survival_nation_count() { return g_world.getSurvivalNationCount(); }
EMSCRIPTEN_KEEPALIVE uint32_t get_survival_seed() { return g_world.getSurvivalSeed(); }
EMSCRIPTEN_KEEPALIVE int get_action_cooldown(int teamId, int actionIdx) { return g_world.getActionCooldown(teamId, actionIdx); }
EMSCRIPTEN_KEEPALIVE int start_campaign_from_current(int playerTeamId, int applyLimits) { return g_world.startCampaignFromCurrentMap(playerTeamId, applyLimits != 0); }
EMSCRIPTEN_KEEPALIVE int start_survival_from_current(int playerTeamId) { return g_world.startSurvivalFromCurrentMap(playerTeamId); }
EMSCRIPTEN_KEEPALIVE void switch_current_to_sandbox() { g_world.switchCurrentToSandbox(); }
EMSCRIPTEN_KEEPALIVE int get_player_team_id() { return g_world.getPlayerTeamId(); }
EMSCRIPTEN_KEEPALIVE int get_campaign_level() { return g_world.getCampaignLevel(); }
EMSCRIPTEN_KEEPALIVE int get_campaign_status() { return g_world.getCampaignStatus(); }
EMSCRIPTEN_KEEPALIVE void reset_player_upgrades() { g_world.resetPlayerUpgrades(); }
EMSCRIPTEN_KEEPALIVE void apply_campaign_upgrade(int statIdx) { g_world.applyCampaignUpgrade(statIdx); }
EMSCRIPTEN_KEEPALIVE int get_upgrade_level(int statIdx) { return g_world.getUpgradeLevel(statIdx); }
EMSCRIPTEN_KEEPALIVE int get_upgrade_cost(int statIdx) { return g_world.getUpgradeCost(statIdx); }
EMSCRIPTEN_KEEPALIVE int cmd_buy_upgrade(int statIdx) { return g_world.cmdBuyUpgrade(statIdx) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_unit_research_cost(int unitType) { return g_world.getUnitResearchCost(unitType); }
EMSCRIPTEN_KEEPALIVE int get_unit_research_xp_req(int unitType) { return g_world.getUnitResearchXpReq(unitType); }
EMSCRIPTEN_KEEPALIVE int is_unit_researched(int teamId, int unitType) { return g_world.isUnitResearched(teamId, unitType) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE void set_unit_researched(int teamId, int unitType, int val) { g_world.setUnitResearched(teamId, unitType, val != 0); }
EMSCRIPTEN_KEEPALIVE int cmd_research_unit(int teamId, int unitType) { return g_world.cmdResearchUnit(teamId, unitType) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_tank_research_cost() { return g_world.getTankResearchCost(); }
EMSCRIPTEN_KEEPALIVE int get_tank_research_xp_req() { return g_world.getTankResearchXpReq(); }
EMSCRIPTEN_KEEPALIVE int is_tank_researched(int teamId) { return g_world.isTankResearched(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_tank_cooldown(int teamId) { return g_world.getTankCooldown(teamId); }
EMSCRIPTEN_KEEPALIVE int cmd_research_tank(int teamId) { return g_world.cmdResearchTank(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_military_drills_cost() { return g_world.getMilitaryDrillsCost(); }
EMSCRIPTEN_KEEPALIVE int cmd_military_drills(int teamId) { return g_world.cmdMilitaryDrills(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_reinforce_borders_cost() { return g_world.getReinforceBordersCost(); }
EMSCRIPTEN_KEEPALIVE int cmd_reinforce_borders(int teamId) { return g_world.cmdReinforceBorders(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_fortify_line_cost(int x0, int y0, int x1, int y1, int teamId) { return g_world.getFortifyLineCost(x0, y0, x1, y1, teamId); }
EMSCRIPTEN_KEEPALIVE int cmd_build_fortify_line(int x0, int y0, int x1, int y1, int teamId) { return g_world.cmdBuildFortifyLine(x0, y0, x1, y1, teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_rescue_operation_cost() { return g_world.getRescueOperationCost(); }
EMSCRIPTEN_KEEPALIVE int cmd_rescue_operation(int teamId) { return g_world.cmdRescueOperation(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_team_cohesion(int teamId) { return g_world.getTeamCohesion(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_collapse_ticks(int teamId) { return g_world.getTeamCollapseTicks(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_rescue_cooldown(int teamId) { return g_world.getTeamRescueCooldown(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_supply_cap(int teamId) { return g_world.getTeamSupplyCap(teamId); }
EMSCRIPTEN_KEEPALIVE int cmd_queue_hangar_production(int cx, int cy, int unitType) { return g_world.cmdQueueHangarProduction(cx, cy, unitType) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int cmd_set_hangar_target(int slotIdx, int tx, int ty) { return g_world.cmdSetHangarTarget(slotIdx, tx, ty) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int cmd_launch_hangar_all() { return g_world.cmdLaunchHangarAll(); }
EMSCRIPTEN_KEEPALIVE int get_hangar_level() { return g_world.getHangarLevel(); }
EMSCRIPTEN_KEEPALIVE int get_hangar_upgrade_cost() { return g_world.getHangarUpgradeCost(); }
EMSCRIPTEN_KEEPALIVE int cmd_upgrade_hangar() { return g_world.cmdUpgradeHangar() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_hangar_count() { return g_world.getHangarCount(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_hangar_ptr() { return g_world.getHangarPtr(); }
EMSCRIPTEN_KEEPALIVE int cmd_scrap_hangar_unit(int slotIdx) { return g_world.cmdScrapHangarUnit(slotIdx) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int cmd_launch_city_hangar(int cx, int cy) { return g_world.cmdLaunchCityHangar(cx, cy); }
EMSCRIPTEN_KEEPALIVE int get_team_demob_cooldown(int teamId) { return g_world.getTeamDemobCooldown(teamId); }
EMSCRIPTEN_KEEPALIVE int cmd_emergency_demobilize(int teamId) { return g_world.cmdEmergencyDemobilize(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int get_team_req_cooldown(int teamId) { return g_world.getTeamReqCooldown(teamId); }
EMSCRIPTEN_KEEPALIVE int cmd_national_requisition(int teamId) { return g_world.cmdNationalRequisition(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE void restore_session_meta(int modeCode, int campLv, uint32_t seedVal, int savedTick, float treasuryVal, int hangarLv, int postureVal, int autoCityVal) {
    g_world.restoreSessionMeta(modeCode, campLv, seedVal, savedTick, treasuryVal, hangarLv, postureVal, autoCityVal);
}
EMSCRIPTEN_KEEPALIVE void set_player_auto_city(int enabled) { g_world.setPlayerAutoCity(enabled != 0); }
EMSCRIPTEN_KEEPALIVE int get_player_auto_city() { return g_world.getPlayerAutoCity() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE void sandbox_load_campaign(int level) { g_world.sandboxLoadCampaign(level); }
EMSCRIPTEN_KEEPALIVE void sandbox_load_survival(uint32_t seed) { g_world.sandboxLoadSurvival(seed); }
EMSCRIPTEN_KEEPALIVE void sandbox_load_survival_custom(uint32_t seed, int w, int h, int fociCount, float focusScale) {
    g_world.sandboxLoadSurvivalCustom(seed, w, h, fociCount, focusScale);
}

EMSCRIPTEN_KEEPALIVE float get_team_treasury(int teamId) { return g_world.getTeamTreasury(teamId); }
EMSCRIPTEN_KEEPALIVE float get_team_income(int teamId) { return g_world.getTeamIncome(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_productive_cities(int teamId) { return g_world.getTeamProductiveCities(teamId); }

EMSCRIPTEN_KEEPALIVE int cmd_dispatch_directed(int ox, int oy, int tx, int ty, int level) { return g_world.cmdDispatchDirected(ox, oy, tx, ty, level, true); }
EMSCRIPTEN_KEEPALIVE int get_road_line_cost(int x0, int y0, int x1, int y1) { return g_world.getRoadLineCost(x0, y0, x1, y1); }
EMSCRIPTEN_KEEPALIVE int cmd_build_road_line(int x0, int y0, int x1, int y1, int teamId) { return g_world.cmdBuildRoadLine(x0, y0, x1, y1, teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int cmd_start_invasion_to(int ox, int oy, int tx, int ty) { return g_world.cmdStartInvasionTo(ox, oy, tx, ty, true); }
EMSCRIPTEN_KEEPALIVE void cmd_clear_order_queue() { g_world.cmdClearOrderQueue(); }
EMSCRIPTEN_KEEPALIVE void set_team_posture(int teamId, int posture) { g_world.setTeamPosture(teamId, posture); }
EMSCRIPTEN_KEEPALIVE int get_team_posture(int teamId) { return g_world.getTeamPosture(teamId); }
EMSCRIPTEN_KEEPALIVE int get_action_event_count() { return g_world.getActionEventCount(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_action_event_ptr() { return g_world.getActionEventPtr(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_queued_orders_ptr() { return g_world.getQueuedOrdersPtr(); }
EMSCRIPTEN_KEEPALIVE int get_queued_order_count() { return g_world.getQueuedOrderCount(); }
EMSCRIPTEN_KEEPALIVE int get_invasion_cost(int x, int y) { return g_world.getInvasionCost(x, y); }
EMSCRIPTEN_KEEPALIVE int get_dispatch_surplus_pct(int x, int y, int level) { return g_world.getDispatchSurplusPct(x, y, level); }
EMSCRIPTEN_KEEPALIVE float get_team_experience(int teamId) { return g_world.getTeamExperience(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_xp_bonus_pct(int teamId) { return g_world.getTeamXpBonusPct(teamId); }
EMSCRIPTEN_KEEPALIVE float get_cell_attack_mult(int x, int y) { return g_world.getCellAttackMult(x, y); }
EMSCRIPTEN_KEEPALIVE int get_team_invasion_ticks(int teamId) { return g_world.getTeamInvasionTicks(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_invasion_nation(int teamId) { return g_world.getTeamInvasionNation(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_invasion_anchor_x(int teamId) { return g_world.getTeamInvasionAnchorX(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_invasion_anchor_y(int teamId) { return g_world.getTeamInvasionAnchorY(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_invasion_target_x(int teamId) { return g_world.getTeamInvasionTargetX(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_invasion_target_y(int teamId) { return g_world.getTeamInvasionTargetY(teamId); }
EMSCRIPTEN_KEEPALIVE int get_survival_wave() { return g_world.getSurvivalWave(); }
EMSCRIPTEN_KEEPALIVE void compute_city_candidates(int teamId) { g_world.computeCityCandidatesForTeam(teamId); }
EMSCRIPTEN_KEEPALIVE int32_t* get_city_candidates_ptr() { return g_world.getCityCandidatesPtr(); }
EMSCRIPTEN_KEEPALIVE int get_city_candidate_count() { return g_world.getCityCandidateCount(); }
EMSCRIPTEN_KEEPALIVE int cmd_found_city_at(int x, int y, int teamId) { return g_world.cmdFoundCityAt(x, y, teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int cmd_queue_production(int cx, int cy, int unitType, int tx, int ty) { return g_world.cmdQueueProduction(cx, cy, unitType, tx, ty) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int cmd_cancel_production(int cx, int cy) { return g_world.cmdCancelProduction(cx, cy) ? 1 : 0; }

EMSCRIPTEN_KEEPALIVE void set_world_rule(int id, int val) { g_world.setWorldRule(id, val); }
EMSCRIPTEN_KEEPALIVE int get_world_rule(int id) { return g_world.getWorldRule(id); }

EMSCRIPTEN_KEEPALIVE void step_batch(int steps, int recordUndo) { g_world.stepBatch(steps, recordUndo != 0); }
EMSCRIPTEN_KEEPALIVE void begin_edit_transaction() { g_world.beginEditTransaction(); }
EMSCRIPTEN_KEEPALIVE void commit_edit_transaction() { g_world.commitEditTransaction(); }
EMSCRIPTEN_KEEPALIVE int undo_tick() { return g_world.undo() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int redo_tick() { return g_world.redo() ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int jump_to_history_node(int nodeId) { return g_world.jumpToHistoryNode(nodeId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int32_t* get_history_tree_ptr() { return g_world.getHistoryTreePtr(); }
EMSCRIPTEN_KEEPALIVE int get_history_node_count() { return g_world.getHistoryNodeCount(); }

EMSCRIPTEN_KEEPALIVE void dispatch_troops(int x, int y, int dir, float fraction) { g_world.enqueueTroopDispatch(x, y, dir, fraction); }
EMSCRIPTEN_KEEPALIVE void paint_cell_raw(int x, int y, int mode, int teamId, int auxParam) { g_world.paintCellRaw(x, y, mode, teamId, auxParam); }
EMSCRIPTEN_KEEPALIVE void set_cell_exact(int x, int y, int terrain, int teamId, int troopsFP, int growth, int flowDir) { g_world.setCellExact(x, y, terrain, teamId, troopsFP, growth, flowDir); }
EMSCRIPTEN_KEEPALIVE void erase_nation_at(int x, int y) { g_world.eraseNationAt(x, y); }
EMSCRIPTEN_KEEPALIVE void flood_fill(int x, int y, int mode, int teamId, int auxParam) { g_world.floodFill(x, y, mode, teamId, auxParam); }
EMSCRIPTEN_KEEPALIVE void paint_line(int x0, int y0, int x1, int y1, int mode, int teamId, int auxParam) { g_world.paintLine(x0, y0, x1, y1, mode, teamId, auxParam); }
EMSCRIPTEN_KEEPALIVE void paint_rect(int x0, int y0, int x1, int y1, int mode, int teamId, int auxParam, int filled) { g_world.paintRect(x0, y0, x1, y1, mode, teamId, auxParam, filled != 0); }
EMSCRIPTEN_KEEPALIVE void paint_circle(int cx, int cy, int r, int mode, int teamId, int auxParam, int filled) { g_world.paintCircle(cx, cy, r, mode, teamId, auxParam, filled != 0); }

EMSCRIPTEN_KEEPALIVE int create_team() { return g_world.createTeam(); }
EMSCRIPTEN_KEEPALIVE void delete_team(int teamId) { g_world.deleteTeam(teamId); }
EMSCRIPTEN_KEEPALIVE void set_team_color(int teamId, int r, int g, int b) { g_world.setTeamColor(teamId, r, g, b); }
EMSCRIPTEN_KEEPALIVE uint32_t get_team_color_rgba(int teamId) { return g_world.getTeamColorRGBA(teamId); }
EMSCRIPTEN_KEEPALIVE void set_team_config(
    int teamId, int d0, int d1, int d2, int d3, float tau, int emissionPeriod, int maxArea,
    float friction, int multiDir, float regenRate, float maxTroops, int organic, int autoCity,
    float eqPop, float transitMaxW, int transitK, int supplyRad, float surgeThresh,
    int battleDur, float battleLeth, float defMult) {
    g_world.setTeamConfig(teamId, d0, d1, d2, d3, tau, emissionPeriod, maxArea, friction,
                          multiDir != 0, regenRate, maxTroops, organic != 0, autoCity != 0, eqPop,
                          transitMaxW, transitK, supplyRad, surgeThresh, battleDur, battleLeth, defMult);
}
EMSCRIPTEN_KEEPALIVE int get_team_count() { return g_world.getTeamCount(); }
EMSCRIPTEN_KEEPALIVE int is_team_active(int teamId) { return g_world.isTeamActive(teamId) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE float get_team_config_param(int teamId, int idx) { return g_world.getTeamConfigParam(teamId, idx); }
EMSCRIPTEN_KEEPALIVE int get_team_area(int teamId) { return g_world.getTeamArea(teamId); }
EMSCRIPTEN_KEEPALIVE float get_team_troops(int teamId) { return g_world.getTeamTroops(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_nation_count(int teamId) { return g_world.getTeamNationCount(teamId); }
EMSCRIPTEN_KEEPALIVE int get_team_city_count(int teamId) { return g_world.getTeamCityCount(teamId); }

EMSCRIPTEN_KEEPALIVE int get_width() { return g_world.getWidth(); }
EMSCRIPTEN_KEEPALIVE int get_height() { return g_world.getHeight(); }
EMSCRIPTEN_KEEPALIVE int get_tick() { return g_world.getTick(); }
EMSCRIPTEN_KEEPALIVE int get_nation_count() { return g_world.getNationCount(); }
EMSCRIPTEN_KEEPALIVE int get_city_count() { return g_world.getCityCount(); }
EMSCRIPTEN_KEEPALIVE int get_active_cell_count() { return g_world.getActiveCellCount(); }
EMSCRIPTEN_KEEPALIVE uint32_t get_render_version() { return g_world.getRenderVersion(); }

EMSCRIPTEN_KEEPALIVE uint32_t* get_pixel_buffer() { return g_world.getPixelBufferPtr(); }
EMSCRIPTEN_KEEPALIVE uint16_t* get_meta_buffer() { return g_world.getMetaBufferPtr(); }
EMSCRIPTEN_KEEPALIVE float* get_graph_nodes_ptr() { return g_world.getGraphNodesPtr(); }
EMSCRIPTEN_KEEPALIVE int get_graph_node_count() { return g_world.getGraphNodeCount(); }
EMSCRIPTEN_KEEPALIVE float* get_graph_edges_ptr() { return g_world.getGraphEdgesPtr(); }
EMSCRIPTEN_KEEPALIVE int get_graph_edge_count() { return g_world.getGraphEdgeCount(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_units_ptr() { return g_world.getUnitsPtr(); }
EMSCRIPTEN_KEEPALIVE int get_unit_count() { return g_world.getUnitCount(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_prod_ptr() { return g_world.getProdPtr(); }
EMSCRIPTEN_KEEPALIVE int get_prod_count() { return g_world.getProdCount(); }

EMSCRIPTEN_KEEPALIVE int get_cell_nation_size(int x, int y) { return g_world.getCellNationSize(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_nation_id(int x, int y) { return g_world.getCellNationId(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_troops_fp(int x, int y) { return g_world.getCellTroopsFP(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_terrain(int x, int y) { return g_world.getCellTerrain(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_team(int x, int y) { return g_world.getCellTeam(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_growth_factor(int x, int y) { return g_world.getCellGrowthFactor(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_flow_dir(int x, int y) { return g_world.getCellFlowDir(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_city_dist(int x, int y) { return g_world.getCellCityDist(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_entrench(int x, int y) { return g_world.getCellEntrench(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_structure(int x, int y) { return g_world.getCellStructure(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_elevation(int x, int y) { return g_world.getCellElevation(x, y); }
EMSCRIPTEN_KEEPALIVE void set_cell_elevation(int x, int y, int el) { g_world.setCellElevation(x, y, el); }

}
