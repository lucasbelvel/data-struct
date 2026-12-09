#include "../engine/SimulationEngine.hpp"
#include <emscripten.h>

static Engine::SimulationWorld g_world;

extern "C" {

EMSCRIPTEN_KEEPALIVE void init_idle_demo() { g_world.loadIdleDemo(); g_world.renderBuffers(); }
EMSCRIPTEN_KEEPALIVE void init_campaign_level(int level) { g_world.loadCampaignLevel(level); g_world.renderBuffers(); }
EMSCRIPTEN_KEEPALIVE void init_survival_island(uint32_t seed, int levelIdx, int routeVariant, int challengeMode,
                                               int inheritedVetFP, int bonusCapFP, int bonusDefLv,
                                               int d0, int d1, int d2) {
    g_world.loadSurvivalIsland(seed, levelIdx, routeVariant, challengeMode,
                               inheritedVetFP, bonusCapFP, bonusDefLv, d0, d1, d2);
    g_world.renderBuffers();
}
EMSCRIPTEN_KEEPALIVE void preview_survival_island(uint32_t seed, int levelIdx, int routeVariant) {
    g_world.previewSurvivalIsland(seed, levelIdx, routeVariant);
}
EMSCRIPTEN_KEEPALIVE void init_tutorial() { g_world.loadTutorial(); g_world.renderBuffers(); }
EMSCRIPTEN_KEEPALIVE void init_sandbox(int w, int h) { g_world.loadSandbox(w, h); g_world.renderBuffers(); }
EMSCRIPTEN_KEEPALIVE void sandbox_play_map() { g_world.startSandboxPlay(); g_world.renderBuffers(); }
EMSCRIPTEN_KEEPALIVE void sandbox_return_editor() { g_world.returnToSandboxEditor(); g_world.renderBuffers(); }

EMSCRIPTEN_KEEPALIVE void step_batch(int steps) { g_world.stepBatch(steps); }
EMSCRIPTEN_KEEPALIVE void cmd_set_focus(int x, int y) { g_world.setNationFocus(1, x, y); }
EMSCRIPTEN_KEEPALIVE void cmd_set_vector(int x0, int y0, int x1, int y1) { g_world.setNationVector(1, x0, y0, x1, y1); }
EMSCRIPTEN_KEEPALIVE void cmd_set_posture(int posture) { g_world.setNationPosture(1, posture); }
EMSCRIPTEN_KEEPALIVE int cmd_buy_upgrade(int statIdx) { return g_world.cmdBuyUpgrade(statIdx) ? 1 : 0; }
EMSCRIPTEN_KEEPALIVE int cmd_intervention(int type, int x, int y) { return g_world.cmdQueueIntervention(type, x, y); }
EMSCRIPTEN_KEEPALIVE void cmd_clear_queue() { g_world.cmdClearQueue(); }

EMSCRIPTEN_KEEPALIVE void sandbox_begin_edit() { g_world.beginEdit(); }
EMSCRIPTEN_KEEPALIVE void sandbox_commit_edit() { g_world.commitEdit(); }
EMSCRIPTEN_KEEPALIVE void sandbox_paint(int x, int y, int r, int terrain, int owner) {
    g_world.paintSandbox(x, y, r, terrain, owner);
    g_world.renderBuffers();
}
EMSCRIPTEN_KEEPALIVE int sandbox_undo() { int ok = g_world.undoEdit() ? 1 : 0; g_world.renderBuffers(); return ok; }
EMSCRIPTEN_KEEPALIVE int sandbox_redo() { int ok = g_world.redoEdit() ? 1 : 0; g_world.renderBuffers(); return ok; }
EMSCRIPTEN_KEEPALIVE int get_history_count() { return g_world.getHistoryCount(); }

EMSCRIPTEN_KEEPALIVE int export_rle() { return g_world.exportRLE(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_rle_ptr() { return g_world.getRlePtr(); }
EMSCRIPTEN_KEEPALIVE void import_rle(const int32_t* ptr, int len) { g_world.importRLE(ptr, len); }

EMSCRIPTEN_KEEPALIVE int get_width() { return g_world.getWidth(); }
EMSCRIPTEN_KEEPALIVE int get_height() { return g_world.getHeight(); }
EMSCRIPTEN_KEEPALIVE int get_tick() { return g_world.getTick(); }
EMSCRIPTEN_KEEPALIVE int get_game_mode() { return g_world.getGameMode(); }
EMSCRIPTEN_KEEPALIVE int get_game_status() { return g_world.getGameStatus(); }
EMSCRIPTEN_KEEPALIVE uint32_t* get_pixel_buffer() { return g_world.getPixelPtr(); }
EMSCRIPTEN_KEEPALIVE uint32_t* get_meta_buffer() { return g_world.getMetaPtr(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_pop_buffer() { return g_world.getPopPtr(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_recon_buffer() { return g_world.getReconPtr(); }
EMSCRIPTEN_KEEPALIVE int get_queue_count() { return g_world.getQueueExport(); }
EMSCRIPTEN_KEEPALIVE int32_t* get_queue_ptr() { return g_world.getQueuePtr(); }

EMSCRIPTEN_KEEPALIVE int get_nation_active(int n) { return g_world.getNationActive(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_archetype(int n) { return g_world.getNationArchetype(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_posture(int n) { return g_world.getNationPosture(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_control_mode(int n) { return g_world.getNationControlMode(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_focus_x(int n) { return g_world.getNationFocusX(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_focus_y(int n) { return g_world.getNationFocusY(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_vec_x(int n) { return g_world.getNationVecX(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_vec_y(int n) { return g_world.getNationVecY(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_cells(int n) { return g_world.getNationCells(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_cities(int n) { return g_world.getNationCities(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_capital_fp(int n) { return g_world.getNationCapitalFP(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_income_fp(int n) { return g_world.getNationIncomeFP(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_vet_fp(int n) { return g_world.getNationVetFP(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_eff_off(int n) { return g_world.getNationEffOff(n); }
EMSCRIPTEN_KEEPALIVE int get_nation_upgrade(int n, int s) { return g_world.getNationUpgrade(n, s); }
EMSCRIPTEN_KEEPALIVE int get_nation_cd(int n, int idx) { return g_world.getNationCD(n, idx); }
EMSCRIPTEN_KEEPALIVE uint32_t get_nation_color(int n) { return g_world.getNationColor(n); }

EMSCRIPTEN_KEEPALIVE int get_cell_terrain(int x, int y) { return g_world.getCellTerrain(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_owner(int x, int y) { return g_world.getCellOwner(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_pop_fp(int x, int y) { return g_world.getCellPopFP(x, y); }
EMSCRIPTEN_KEEPALIVE int get_cell_flags(int x, int y) { return g_world.getCellFlags(x, y); }

}
