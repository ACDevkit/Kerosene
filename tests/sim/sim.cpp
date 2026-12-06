// Kerosene simulator: runs the real plugin source against a fake GTA VI + ViceHook on Linux.
// Fibers are ucontext coroutines scheduled once per frame like ViceHook's tick; keys arrive through
// the registered keyboard handler; every native call is checked against the NativeDB cell count.
#include <ucontext.h>
#include <cstdlib>
#include <cstdarg>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <functional>
#include <algorithm>
#include "windows.h"
#include "main.h"
#include "native_db.inc"

double g_simTime = 100.0;
static std::string g_root = getenv("KEROSENE_SIM_ROOT") ? getenv("KEROSENE_SIM_ROOT") : "run/";
std::string simPath(const wchar_t* w) {
    std::string s;
    for (; *w; ++w) s += (*w == L'\\') ? '/' : char(*w);
    return s;
}
DWORD GetModuleFileNameW(HMODULE, wchar_t* b, DWORD) {
    std::string p = g_root + "mods/Kerosene.asi";
    for (size_t i = 0; i <= p.size(); ++i) b[i] = wchar_t(i < p.size() ? p[i] : 0);
    return DWORD(p.size());
}

// ------------------------------------------------------------------ checks
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, ...) do { if (cond) { ++g_pass; printf("  PASS  "); } else { ++g_fail; printf("  FAIL  "); } printf(__VA_ARGS__); printf("\n"); } while (0)

// ------------------------------------------------------------------ murmur (same as plugin)
static uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
static uint64_t fmix64(uint64_t k) { k ^= k >> 33; k *= 0xff51afd7ed558ccdULL; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ULL; k ^= k >> 33; return k; }
static uint64_t mkey(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    const uint8_t* d = (const uint8_t*)s.data(); size_t len = s.size(), nb = len / 16; uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ULL, c2 = 0x4cf5ad432745937fULL;
    for (size_t i = 0; i < nb; ++i) { uint64_t k1, k2; memcpy(&k1, d + i * 16, 8); memcpy(&k2, d + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5; }
    const uint8_t* t = d + nb * 16; uint64_t k1 = 0, k2 = 0;
    for (int i = int(len & 15) - 1; i >= 8; --i) k2 ^= uint64_t(t[i]) << ((i - 8) * 8);
    if ((len & 15) > 8) { k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; }
    for (int i = std::min(int(len & 15), 8) - 1; i >= 0; --i) k1 ^= uint64_t(t[i]) << (i * 8);
    if ((len & 15) > 0) { k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; }
    h1 ^= len; h2 ^= len; h1 += h2; h2 += h1; h1 = fmix64(h1); h2 = fmix64(h2); h1 += h2; return h1;
}
static uint32_t joaat(const char* s) { uint32_t h = 0; for (; *s; ++s) { char c = *s; if (c >= 'A' && c <= 'Z') c += 32; h += uint8_t(c); h += h << 10; h ^= h >> 6; } h += h << 3; h ^= h >> 11; h += h << 15; return h; }

// ------------------------------------------------------------------ fake world
struct Ent { int kind = 0; uint64_t model = 0; float x = 0, y = 0, z = 0, h = 0; bool frozen = false, visible = true, deleted = false, mission = false, collision = true; uint32_t pop = 0; };
static std::map<uint64_t, Ent> W;
static uint64_t g_nextId = 0x3000;
static const uint64_t PLAYER = 0x1000, PLAYER_KEY = 0x6B13B6B43F959856ull;
static std::set<uint64_t> g_vehKeys, g_pedOk, g_boats;
static uint64_t newEnt(int kind, uint64_t model, float x, float y, float z, float h) { uint64_t id = g_nextId++; Ent e; e.kind = kind; e.model = model; e.x = x; e.y = y; e.z = z; e.h = h; W[id] = e; return id; }
static bool alive(uint64_t a) { auto it = W.find(a); return it != W.end() && !it->second.deleted; }
static uint64_t g_playerVeh = 0;
static uint64_t g_playerPed = 0x1000;  // CHANGE_PLAYER_PED moves this
static Ent& playerPos() { return alive(g_playerVeh) ? W[g_playerVeh] : W[0x1000]; }  // a seated player moves with the car

// camera
static float g_camYaw = 30.f, g_camPitch = -8.f;  // gameplay cam, degrees
static std::map<int, uint32_t> g_cams; static int g_nextCam = 3, g_activeCam = -1; static bool g_renderScript = false;
static float g_camPos[3] = {0, 0, 0};
static int g_groundCalls = 0;

// logs
struct Call { std::string name; std::vector<uint64_t> cells; double t; };
static std::vector<Call> g_calls;
static std::map<std::string, std::pair<int, int>> g_argMismatch;  // name -> (pushed, expected)
static std::map<uint64_t, const NDB*> g_ndb;
static std::vector<std::string> g_notes, g_logs;
static float g_timeScale = 1.f; static int g_timeScaleCalls = 0;

static int countCalls(const std::string& n, double since = 0) { int c = 0; for (auto& k : g_calls) if (k.name == n && k.t >= since) ++c; return c; }
static const Call* lastCall(const std::string& n) { for (auto it = g_calls.rbegin(); it != g_calls.rend(); ++it) if (it->name == n) return &*it; return nullptr; }

// ------------------------------------------------------------------ fibers
struct Script { void (*main)(); ucontext_t ctx; std::vector<char> stack; double wakeAt = 0; bool started = false; };
static std::vector<Script*> g_scripts; static ucontext_t g_mainCtx; static Script* g_cur = nullptr;
static void trampoline() { g_cur->main(); }
static std::vector<KeyboardHandler> g_handlers;

// ------------------------------------------------------------------ draw recording
static FILE* g_drawOut = nullptr; static int g_drawCount = 0; static std::vector<std::string> g_texPaths;

extern "C" {
void scriptRegister(HMODULE, void (*main)()) { auto* s = new Script; s->main = main; s->stack.resize(1 << 20); g_scripts.push_back(s); }
void scriptUnregister(HMODULE) {}
void scriptWait(DWORD ms) { Script* s = g_cur; s->wakeAt = g_simTime + ms / 1000.0; swapcontext(&s->ctx, &g_mainCtx); }
static uint64_t g_nid; static std::vector<uint64_t> g_cells; static uint64_t g_ret[16];
void nativeInit(uint64_t id) { g_nid = id; g_cells.clear(); }
void nativePush64(uint64_t c) { g_cells.push_back(c); }
BOOL nativeExists(uint64_t id) { return g_ndb.count(id) ? TRUE : FALSE; }
void keyboardHandlerRegister(KeyboardHandler h) { g_handlers.push_back(h); }
void keyboardHandlerUnregister(KeyboardHandler) {}
static uint32_t g_block = 0;
void blockGameInput(uint32_t w) { g_block |= w; }
void drawRect(float x, float y, float w, float h, uint32_t c) { ++g_drawCount; if (g_drawOut) fprintf(g_drawOut, "R %f %f %f %f %08x\n", x, y, w, h, c); }
void drawText(const char* s, float x, float y, float sz, uint32_t c, int a) { ++g_drawCount; if (g_drawOut) fprintf(g_drawOut, "T %f %f %f %08x %d %s\n", x, y, sz, c, a, s); }
int createTexture(const char* p) { std::string s(p); for (char& ch : s) if (ch == 0x5C) ch = 0x2F; FILE* f = fopen(s.c_str(), "rb"); if (!f) return -1; fclose(f); g_texPaths.push_back(s); return int(g_texPaths.size() - 1); }
void drawImage(int t, float x, float y, float w, float h, float o) { ++g_drawCount; if (g_drawOut) fprintf(g_drawOut, "I %s %f %f %f %f %f\n", g_texPaths[size_t(t)].c_str(), x, y, w, h, o); }
void showNotification(const char* s) { g_notes.push_back(s); printf("    [notify] %s\n", s); }
BOOL spawnObject(uint64_t, Vector3, Object*) { return FALSE; }
BOOL spawnVehicle(uint64_t key, Vector3 p, float h, Vehicle* out) {
    scriptWait(0); scriptWait(0);
    if (!g_vehKeys.count(key)) return FALSE;
    out->a = newEnt(1, key, p.x, p.y, p.z, h); out->b = 0xBEEF;
    g_calls.push_back({"<spawnVehicle>", {key}, g_simTime});
    return TRUE;
}
BOOL spawnPed(uint64_t key, Vector3 p, float h, Ped* out) {
    scriptWait(0);
    if (!g_pedOk.count(key)) return FALSE;
    out->a = newEnt(0, key, p.x, p.y, p.z, h); out->b = 0xBEEF;
    g_calls.push_back({"<spawnPed>", {key}, g_simTime});
    return TRUE;
}
uint32_t getGameVersion() { return 1794606036u; }
uint32_t getHookVersion() { return 0x000300; }
void logLine(const char* s) { g_logs.push_back(s); }
void* getGameBase() { return nullptr; }

// ------------------------------------------------------------------ native dispatcher
static float fcell(uint64_t c, int hi = 0) { float f; uint32_t u = uint32_t(hi ? c >> 32 : c); memcpy(&f, &u, 4); return f; }
static uint64_t pack2(float a, float b) { uint32_t ua, ub; memcpy(&ua, &a, 4); memcpy(&ub, &b, 4); return uint64_t(ua) | (uint64_t(ub) << 32); }
static void retVec(float x, float y, float z) { g_ret[0] = pack2(x, y); g_ret[1] = pack2(z, 0); }
static void retEnt(uint64_t a) { g_ret[0] = a; g_ret[1] = a ? 0xBEEF : 0; }
static void writeFloat(uint64_t ptr, float v) { memcpy((void*)ptr, &v, 4); }

uint64_t* nativeCall() {
    memset(g_ret, 0, sizeof(g_ret));
    auto it = g_ndb.find(g_nid);
    std::string n = it == g_ndb.end() ? "<unknown>" : it->second->name;
    if (it != g_ndb.end() && int(g_cells.size()) != it->second->args && !g_argMismatch.count(n)) g_argMismatch[n] = {int(g_cells.size()), it->second->args};
    g_calls.push_back({n, g_cells, g_simTime});
    auto& c = g_cells;
    auto E = [&](size_t i) { return c.size() > i ? c[i] : 0; };
    auto ent = [&](size_t i) -> Ent* { auto f = W.find(E(i)); return f == W.end() ? nullptr : &f->second; };
    if (n == "PLAYER_PED_ID") retEnt(g_playerPed);
    else if (n == "_0x0AB768C90340657C") { if (alive(E(1)) && W[E(1)].kind == 0) { g_playerPed = E(1); g_ret[0] = 1; } }
    else if (n == "GET_PLAYER_INDEX") g_ret[0] = 0;
    else if (n == "GET_VEHICLE_PED_IS_USING") retEnt(E(0) == PLAYER && alive(g_playerVeh) ? g_playerVeh : 0);
    else if (n == "DOES_ENTITY_EXIST") g_ret[0] = alive(E(0));
    else if (n == "IS_ENTITY_A_PED") g_ret[0] = alive(E(0)) && W[E(0)].kind == 0;
    else if (n == "IS_ENTITY_A_VEHICLE") g_ret[0] = alive(E(0)) && W[E(0)].kind == 1;
    else if (n == "IS_PED_A_PLAYER") g_ret[0] = E(0) == PLAYER;
    else if (n == "GET_ENTITY_COORDS") { Ent* e = ent(0); if (E(0) == PLAYER && alive(g_playerVeh)) e = &W[g_playerVeh]; if (e) retVec(e->x, e->y, e->z); }
    else if (n == "GET_ENTITY_HEADING") { Ent* e = ent(0); if (e) { float h = e->h; memcpy(&g_ret[0], &h, 4); } }
    else if (n == "GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS") { Ent* e = ent(0); if (e) { float ox = fcell(c[2]), oy = fcell(c[2], 1), oz = fcell(c[3]);
        float s = std::sin(e->h), co = std::cos(e->h); retVec(e->x + ox * co - oy * s, e->y + ox * s + oy * co, e->z + oz); } }
    else if (n == "SET_ENTITY_COORDS") { Ent* e = ent(0); if (e) { e->x = fcell(c[2]); e->y = fcell(c[2], 1); e->z = fcell(c[3]); } }
    else if (n == "SET_ENTITY_HEADING") { Ent* e = ent(0); if (e) e->h = fcell(c[2]); }
    else if (n == "GET_ENTITY_MODEL") { Ent* e = ent(0); g_ret[0] = e ? e->model : 0; }
    else if (n == "IS_MODEL_A_VEHICLE") g_ret[0] = g_vehKeys.count(E(0));
    else if (n == "IS_MODEL_A_PED") g_ret[0] = g_pedOk.count(E(0));
    else if (n == "IS_THIS_MODEL_A_BOAT") g_ret[0] = g_boats.count(E(0));
    else if (n == "IS_MODEL_VALID") g_ret[0] = g_vehKeys.count(E(0)) || g_pedOk.count(E(0));
    else if (n == "HAS_MODEL_LOADED") g_ret[0] = countCalls("REQUEST_MODEL") > 0;
    else if (n == "SET_PLAYER_MODEL") { if (g_pedOk.count(E(1))) W[PLAYER].model = E(1); }
    else if (n == "SET_PED_INTO_VEHICLE") { if (E(0) == PLAYER) g_playerVeh = E(2); }
    else if (n == "SET_ENTITY_AS_MISSION_ENTITY") { Ent* e = ent(0); if (e) e->mission = true; }
    else if (n == "IS_ENTITY_A_MISSION_ENTITY") g_ret[0] = 1;  // as in game: GTA VI says yes for ambient peds too
    else if (n == "GET_ENTITY_POPULATION_TYPE") { Ent* e = ent(0); g_ret[0] = e && e->pop ? e->pop : 5; }  // 5: random ambient
    else if (n == "DELETE_PED" || n == "DELETE_VEHICLE" || n == "DELETE_ENTITY") {
        uint64_t* ref = (uint64_t*)E(0); if (ref && alive(ref[0]) && ref[0] != PLAYER) { W[ref[0]].deleted = true; ref[0] = ref[1] = 0; } }
    else if (n == "FREEZE_ENTITY_POSITION") { Ent* e = ent(0); if (e) e->frozen = E(2) != 0; }
    else if (n == "SET_ENTITY_VISIBLE") { Ent* e = ent(0); if (e) e->visible = E(2) != 0; }
    else if (n == "SET_ENTITY_COLLISION") { Ent* e = ent(0); if (e) e->collision = E(2) != 0; }
    else if (n == "GET_PED_NEARBY_PEDS" || n == "GET_PED_NEARBY_VEHICLES") {
        // As in game: a pointer to the game's managed array goes into the first cell; references from qword 5.
        static uint64_t arr[2][5 + 2 * 64];
        int kind = n == "GET_PED_NEARBY_PEDS" ? 0 : 1;
        uint64_t* a = arr[kind]; memset(a, 0, sizeof(arr[kind])); int k = 0;
        for (auto& [id, e] : W) if (e.kind == kind && id != g_playerPed && id != g_playerVeh && !e.deleted && k < 64) { a[5 + k * 2] = id; a[6 + k * 2] = 0xBEEF; ++k; }
        a[0] = 0x7FFB10294750ull; a[2] = uint64_t(k);
        ((uint64_t*)E(n == "GET_PED_NEARBY_PEDS" ? 2 : 2))[0] = (uint64_t)a; }
    else if (n == "GET_SCREEN_COORD_FROM_WORLD_COORD") { writeFloat(E(2), 0.52f); writeFloat(E(3), 0.41f); g_ret[0] = 1; }
    else if (n == "GET_ENTITY_PLAYER_IS_FREE_AIMING_AT") { uint64_t* o = (uint64_t*)E(1); for (auto& [id, e] : W) if (e.kind == 0 && id != PLAYER && !e.deleted) { o[0] = id; o[1] = 0xBEEF; g_ret[0] = 1; break; } }
    else if (n == "GET_GAMEPLAY_CAM_ROT") retVec(g_camPitch, 0, g_camYaw);
    else if (n == "GET_GAMEPLAY_CAM_COORD") { Ent& p = W[PLAYER]; float k = 0.0174533f; float fx = -std::sin(g_camYaw * k) * std::cos(g_camPitch * k), fy = std::cos(g_camYaw * k) * std::cos(g_camPitch * k), fz = std::sin(g_camPitch * k);
        retVec(p.x + 0.4f * 0 - fx * 4.f, p.y - fy * 4.f, p.z + 0.4f - fz * 4.f); }
    else if (n == "IS_GAMEPLAY_CAM_RENDERING") g_ret[0] = !g_renderScript;
    else if (n == "CREATE_CAMERA") { int h = g_nextCam++; g_cams[h] = uint32_t(E(0)); g_ret[0] = uint64_t(h); }
    else if (n == "SET_CAM_ACTIVE") { if (E(1)) g_activeCam = int(E(0)); }
    else if (n == "SET_CAM_COORD") { g_camPos[0] = fcell(c[1]); g_camPos[1] = fcell(c[1], 1); g_camPos[2] = fcell(c[2]); }
    else if (n == "RENDER_SCRIPT_CAMS") g_renderScript = E(0) && g_activeCam >= 0 && g_cams[g_activeCam] == joaat("DEFAULT_SCRIPTED_FLY_CAMERA");
    else if (n == "IS_CAM_RENDERING") g_ret[0] = g_renderScript && int(E(0)) == g_activeCam;
    else if (n == "DESTROY_CAM") { if (int(E(0)) == g_activeCam) { g_activeCam = -1; } g_cams.erase(int(E(0))); }
    else if (n == "GET_FINAL_RENDERED_CAM_COORD") { if (g_renderScript) retVec(g_camPos[0], g_camPos[1], g_camPos[2]); else retVec(0, 0, 0); }
    else if (n == "GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD") { if (++g_groundCalls >= 3) { writeFloat(E(2), 12.f); g_ret[0] = 1; } }
    else if (n == "IS_WAYPOINT_ACTIVE") g_ret[0] = 1;
    else if (n == "_GET_WAYPOINT_COORDS") retVec(500, 600, 0);
    else if (n == "SET_TIME_SCALE") { g_timeScale = fcell(E(0)); ++g_timeScaleCalls; }
    else if (n == "GET_ENTITY_MAX_HEALTH" || n == "GET_ENTITY_HEALTH") g_ret[0] = 200;
    else if (n == "_CREATE_PERSISTENT_CHARACTER") retEnt(0x9000 + (E(0) & 0xFF));
    else if (n == "_IS_PERSISTENT_CHARACTER_VALID") g_ret[0] = E(0) == 0x9000 + (joaat("player_jason") & 0xFF);
    else if (n == "_FORCE_SPAWN_PERSCHAR") { if (!alive(0x8888)) { Ent e; e.kind = 0; e.model = mkey("cs_jason_test"); W[0x8888] = e; g_pedOk.insert(e.model); } }
    else if (n == "_GET_PERSCHAR_PED_INDEX") retEnt(alive(0x8888) ? 0x8888 : 0);
    else if (n == "GET_CLOCK_HOURS") g_ret[0] = 9;
    return g_ret;
}
}  // extern "C"

// ------------------------------------------------------------------ the plugin's entry (main.cpp)
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID);

// ------------------------------------------------------------------ driving
static std::vector<std::pair<int, bool>> g_pending;  // key events for the next frame
static void frame() {
    g_simTime += 1.0 / 60.0;
    g_block = 0;
    for (auto& [vk, down] : g_pending) for (auto h : g_handlers) h(DWORD(vk), 1, 0, FALSE, FALSE, down ? FALSE : TRUE, down ? FALSE : TRUE);
    g_pending.clear();
    for (Script* s : g_scripts) {
        if (!s->started) { getcontext(&s->ctx); s->ctx.uc_stack.ss_sp = s->stack.data(); s->ctx.uc_stack.ss_size = s->stack.size(); s->ctx.uc_link = &g_mainCtx; makecontext(&s->ctx, trampoline, 0); s->started = true; }
        if (g_simTime >= s->wakeAt) { g_cur = s; swapcontext(&g_mainCtx, &s->ctx); g_cur = nullptr; }
    }
}
static void frames(int n) { for (int i = 0; i < n; ++i) frame(); }
static void tap(int vk) { g_pending.push_back({vk, true}); frame(); g_pending.push_back({vk, false}); frame(); }
static void hold(int vk, double secs) { g_pending.push_back({vk, true}); frames(int(secs * 60)); g_pending.push_back({vk, false}); frame(); }
static void type(const char* s) { for (; *s; ++s) { int vk = (*s >= 'a' && *s <= 'z') ? *s - 32 : *s == ' ' ? VK_SPACE : *s; tap(vk); } }
static void shot(const std::string& name) { g_drawOut = fopen((g_root + name + ".txt").c_str(), "w"); frame(); fclose(g_drawOut); g_drawOut = nullptr; }
static int drawsThisFrame() { g_drawCount = 0; frame(); return g_drawCount; }

// Navigate: select the row whose label starts with `label` in the current menu by scanning recorded text.
static bool selectRow(const std::string& label, int maxSteps = 400) {
    for (int i = 0; i < maxSteps; ++i) {
        std::string tmp = g_root + "_probe.txt";
        g_drawOut = fopen(tmp.c_str(), "w"); frame(); fclose(g_drawOut); g_drawOut = nullptr;
        // the selected row is drawn in pure white (0xFFFFFFFF) at row text size 0.018
        FILE* f = fopen(tmp.c_str(), "r"); char line[2048]; bool found = false;
        while (fgets(line, sizeof line, f)) {
            float x, y, sz; unsigned col; int al; char txt[1024] = {0};
            if (sscanf(line, "T %f %f %f %x %d %1023[^\n]", &x, &y, &sz, &col, &al, txt) == 6 && std::fabs(sz - 0.018f) < 1e-4 && col == 0xFFFFFFFFu && al == 0)
                if (std::string(txt).rfind(label, 0) == 0) found = true;
        }
        fclose(f);
        if (found) return true;
        tap(VK_DOWN);
    }
    return false;
}
static bool open(const std::string& label) { if (!selectRow(label)) return false; tap(VK_RETURN); frames(3); return true; }

int main() {
    for (auto& n : kNDB) g_ndb[n.id] = &n;
    // fake game content
    FILE* vf = fopen("/tmp/veh_names.txt", "r"); char buf[256];
    while (fgets(buf, sizeof buf, vf)) { std::string s(buf); while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); g_vehKeys.insert(mkey(s)); }
    fclose(vf);
    g_boats.insert(mkey("dinghy")); g_boats.insert(mkey("speeder700gt")); g_boats.insert(mkey("contender"));
    FILE* kf = fopen("/tmp/kits.txt", "r");
    while (fgets(buf, sizeof buf, kf)) { std::string s(buf); while (!s.empty() && (s.back() == '\n')) s.pop_back(); uint64_t k = mkey(s); if (k % 3 != 0) g_pedOk.insert(k); }  // ~2/3 accepted
    fclose(kf);
    g_pedOk.insert(PLAYER_KEY);
    Ent pl; pl.model = PLAYER_KEY; pl.x = 100; pl.y = 200; pl.z = 30; pl.h = 0.5f; W[PLAYER] = pl;
    uint64_t someKit = 0; for (uint64_t k : g_pedOk) if (k != PLAYER_KEY) { someKit = k; break; }
    for (int i = 0; i < 5; ++i) newEnt(0, someKit, 105.f + i, 203.f, 30.f, 0.f);
    for (int i = 0; i < 3; ++i) newEnt(1, mkey("banshee"), 110.f + i * 4, 190.f, 30.f, 0.f);

    printf("== boot\n");
    DllMain(nullptr, DLL_PROCESS_ATTACH, nullptr);
    frames(5);
    CHECK(!g_notes.empty() && g_notes[0].find("ready") != std::string::npos, "startup notification: %s", g_notes.empty() ? "-" : g_notes[0].c_str());
    CHECK(g_handlers.size() == 1, "keyboard handler registered");
    CHECK(g_scripts.size() == 2, "two script fibers (UI + worker)");

    printf("== model validation in the background\n");
    frames(120);
    int vchk = 0, pchk = 0; for (auto& k : g_calls) { if (k.name == "IS_MODEL_A_VEHICLE") ++vchk; if (k.name == "IS_MODEL_A_PED") ++pchk; }
    CHECK(vchk >= 327, "every vehicle checked (%d IS_MODEL_A_VEHICLE calls)", vchk);
    CHECK(pchk >= 2319, "every ped checked (%d IS_MODEL_A_PED calls)", pchk);
    { const Call* c = lastCall("IS_MODEL_A_PED"); CHECK(c && c->cells.size() == 1 && (c->cells[0] >> 32) != 0, "model natives get the full 64-bit key (0x%016llX)", c ? (unsigned long long)c->cells[0] : 0ull); }

    printf("== menu open, home\n");
    tap(VK_F7); frames(20);
    shot("01_home");
    CHECK(g_block & VH_BLOCK_KEYBOARD, "game keyboard blocked while the menu is open");
    int before = g_drawCount; (void)before;
    int d = drawsThisFrame();
    CHECK(d > 50 && d < 900, "draw calls per frame with the menu open: %d", d);

    printf("== keys still reach the menu while the game's keyboard is blocked\n");
    CHECK(open("Vehicle Spawner"), "navigated into Vehicle Spawner with arrows (input via ViceHook's handler)");
    shot("02_spawner");
    CHECK(open("Super"), "opened category Super");
    shot("03_super");
    CHECK(selectRow("Cheetah2", 20), "found Cheetah2 in Super");
    tap(VK_RETURN); frames(10);
    { const Call* c = lastCall("<spawnVehicle>"); CHECK(c != nullptr, "spawnVehicle called"); }
    CHECK(g_playerVeh != 0 && alive(g_playerVeh), "player seated in the spawned vehicle (Spawn Inside)");
    uint64_t first = g_playerVeh;
    tap(VK_DOWN); tap(VK_RETURN); frames(10);
    CHECK(first != 0, "first spawn recorded");
    CHECK(g_playerVeh != first && alive(g_playerVeh), "second spawn: player moved to the new vehicle");
    CHECK(!alive(first), "Despawn Previous deleted the first vehicle");
    CHECK(W[first].mission, "deleted vehicle was made a mission entity first");

    printf("== search\n");
    tap(VK_BACK); frames(3);
    CHECK(open("Search All Vehicles"), "opened vehicle search");
    tap(VK_RETURN); type("dom"); tap(VK_RETURN); frames(3);
    shot("04_search");
    CHECK(selectRow("Dominator", 20), "search \"dom\" lists the Dominators");

    printf("== hold-to-scroll never skips a row\n");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Peds"), "opened Peds");
    CHECK(open("Model Changer"), "opened Model Changer");
    CHECK(open("Mission & Other"), "opened the largest ped category");
    shot("05_peds_category");
    hold(VK_DOWN, 3.0);
    shot("06_peds_scrolled");
    {   // the counter "N / M" in the title bar tells where the selection is
        FILE* f = fopen((g_root + "06_peds_scrolled.txt").c_str(), "r"); char l[2048]; int sel = 0, tot = 0;
        while (fgets(l, sizeof l, f)) { float a, b, c; unsigned col; int al; int n1, n2; if (sscanf(l, "T %f %f %f %x %d %d / %d", &a, &b, &c, &col, &al, &n1, &n2) == 7) { sel = n1; tot = n2; } }
        fclose(f);
        // 3 s hold at 60 fps: 1 press + 0.32 s delay + 0.88 s at 75 ms + 1.8 s at 30 ms (one row per fire, max one per frame)
        CHECK(sel >= 60 && sel <= 80 && tot > 300, "held Down 3 s: row %d of %d (expected ~73, no skips, no runaway)", sel, tot);
    }
    tap(VK_RETURN); frames(40);
    CHECK(g_playerPed != PLAYER && alive(g_playerPed), "model changer: you control a new ped (CHANGE_PLAYER_PED)");
    CHECK(!W[PLAYER].visible && W[PLAYER].frozen && !W[PLAYER].deleted, "your story character is hidden and kept, not deleted");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(selectRow("Restore Original Character"), "found Restore Original Character"); tap(VK_RETURN); frames(40);
    CHECK(g_playerPed == PLAYER && W[PLAYER].visible && !W[PLAYER].frozen, "restored: back in your own character");
    tap(VK_DOWN); frames(2); tap(VK_UP); frames(2);  // stay on the Peds page

    printf("== story character spawn (perschar path)\n");
    CHECK(open("Story Characters"), "opened Story Characters");
    tap(VK_RETURN); frames(40);
    CHECK(alive(0x8888), "Jason spawned through the persistent-character natives");

    printf("== NPC inspector\n");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("NPC Inspector"), "opened NPC Inspector");
    frames(70);
    CHECK(selectRow("Next Ped"), "found Next Ped"); tap(VK_RETURN); frames(3);
    shot("07_npc");
    CHECK(selectRow("Give Weapons"), "found Give Weapons"); tap(VK_RETURN); frames(2);
    { const Call* c = lastCall("_GIVE_WEAPON_COLLECTION_TO_PED"); CHECK(c && uint32_t(c->cells[2]) == joaat("LOADOUT_CHEAT_BASIC_WEAPONS") && uint32_t(c->cells[3]) == joaat("loadout"), "weapon set given with the cheat loadout hash"); }
    CHECK(selectRow("Freeze"), "found Freeze"); tap(VK_RETURN); frames(2);
    int frozenPeds = 0; for (auto& [id, e] : W) frozenPeds += e.kind == 0 && e.frozen && id != PLAYER;
    CHECK(frozenPeds == 1, "exactly the selected ped frozen");
    CHECK(selectRow("Clone"), "found Clone"); tap(VK_RETURN); frames(10);
    CHECK(lastCall("<spawnPed>") != nullptr, "clone spawned through spawnPed");
    CHECK(selectRow("Flee From You"), "found Flee"); tap(VK_RETURN); frames(2);
    CHECK(lastCall("TASK_FLEE_PED") != nullptr, "TASK_FLEE_PED issued");
    { const Call* c = lastCall("GET_SCREEN_COORD_FROM_WORLD_COORD"); CHECK(c != nullptr, "marker projected with GET_SCREEN_COORD_FROM_WORLD_COORD"); }

    printf("== world, time\n");
    tap(VK_BACK); frames(3);
    CHECK(open("World"), "opened World");
    CHECK(selectRow("Freeze Traffic & Peds"), "found Freeze Traffic & Peds");
    tap(VK_RETURN); frames(70);  // Freeze Traffic & Peds on
    int frozenAll = 0; for (auto& [id, e] : W) frozenAll += e.frozen && id != PLAYER && !e.deleted;
    CHECK(frozenAll >= 6, "freeze traffic & peds froze %d entities", frozenAll);
    tap(VK_RETURN); frames(3);
    int still = 0; for (auto& [id, e] : W) still += e.frozen && id != PLAYER && !e.deleted;
    CHECK(still == 0, "switching it off unfroze everything (%d still frozen)", still);
    {   // Clear Area (50 m, Everything): ambient peds and vehicles go, story / script entities and you stay
        uint64_t story = newEnt(0, someKit, 104.f, 199.f, 30.f, 0.f); W[story].mission = true; W[story].pop = 7;  // a story mission's ped
        uint64_t far = newEnt(1, mkey("banshee"), 300.f, 200.f, 30.f, 0.f);
        // Everything but the story ped, you, your vehicle and the far car: ambient ones and what Kerosene spawned
        auto ambientOne = [&](uint64_t id, const Ent& e) { return id != PLAYER && id != g_playerVeh && id != far && id != story && !e.deleted; };
        int ambient = 0; for (auto& [id, e] : W) ambient += ambientOne(id, e);
        CHECK(selectRow("Clear Area"), "found Clear Area");
        size_t notes = g_notes.size();
        tap(VK_RETURN); frames(3);
        int left = 0; for (auto& [id, e] : W) left += ambientOne(id, e);
        CHECK(ambient > 0 && left == 0, "Clear Area removed the %d ambient entities within 50 m (%d left)", ambient, left);
        CHECK(alive(story) && alive(PLAYER) && alive(far) && (!g_playerVeh || alive(g_playerVeh)), "kept the story ped, you, your vehicle and the car 200 m away");
        CHECK(g_notes.size() > notes && g_notes.back().find("Cleared 50 m") == 0, "notified: %s", g_notes.size() > notes ? g_notes.back().c_str() : "(none)");
        CHECK(lastCall("CLEAR_AREA") && int32_t(lastCall("CLEAR_AREA")->cells[3]) == 0x0B5C0583, "the game's CLEAR_AREA ran with its flags");
    }
    tap(VK_BACK); frames(3);
    CHECK(open("Time & Weather"), "opened Time & Weather");
    tap(VK_RIGHT); frames(10);  // preset 0.5x
    CHECK(std::fabs(g_timeScale - 0.5f) < 1e-4, "slow motion preset 0.5x applied (%.2f)", g_timeScale);
    int callsBefore = g_timeScaleCalls; frames(10);
    CHECK(g_timeScaleCalls - callsBefore >= 9, "time scale held every frame while slowed");
    tap(VK_LEFT); frames(3); callsBefore = g_timeScaleCalls; frames(30);
    CHECK(std::fabs(g_timeScale - 1.f) < 1e-4 && g_timeScaleCalls == callsBefore, "back to 1.0 once, then left alone");

    printf("== animations and wardrobe\n");
    tap(VK_BACK); frames(3);
    CHECK(open("Animations"), "opened Animations");
    CHECK(open("Dance"), "opened the Dance group");
    CHECK(selectRow("Stop Animation"), "found Stop Animation"); tap(VK_DOWN); tap(VK_DOWN); tap(VK_RETURN); frames(2);
    { const Call* c = lastCall("TASK_START_SCENARIO_IN_PLACE_HASH"); CHECK(c && uint32_t(c->cells[2]) != 0 && int32_t(c->cells[3]) == -1, "a dance scenario started on you (looping)"); }
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Wardrobe"), "opened Wardrobe");
    frames(3);
    CHECK(open("Clothing"), "opened Clothing (categories from the item catalog)");
    shot("12_wardrobe");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Time & Weather"), "back to Time & Weather");

    printf("== freecam: candidate check and fallback chain\n");
    tap(VK_BACK); frames(3);
    CHECK(open("Creator & Freecam"), "opened Creator & Freecam");
    CHECK(selectRow("Detached Freecam"), "found Detached Freecam"); tap(VK_RETURN); frames(60);
    CHECK(g_renderScript, "a script camera renders (first type refused, second accepted)");
    tap(VK_F7); frames(15);
    float x0 = g_camPos[0], y0 = g_camPos[1];
    hold('W', 1.0);
    float moved = std::hypot(g_camPos[0] - x0, g_camPos[1] - y0);
    CHECK(moved > 5.f && moved < 15.f, "W flies the camera ~10 m/s (moved %.1f m in 1 s)", moved);
    CHECK(g_block & VH_BLOCK_KEYBOARD, "keyboard kept from the game while flying");
    CHECK(W[PLAYER].frozen, "character frozen while detached");
    g_camYaw += 40.f; frames(2);
    shot("08_freecam_hud");
    tap(VK_F7); frames(10);
    CHECK(selectRow("Detached Freecam"), "found Detached Freecam"); tap(VK_RETURN); frames(5);
    CHECK(!g_renderScript && !W[PLAYER].frozen, "freecam off: gameplay camera back, character unfrozen");

    printf("== ghost observer hotkey\n");
    tap(VK_F7); frames(10);
    tap(VK_F9); frames(40);
    CHECK(!W[PLAYER].visible && W[PLAYER].frozen && g_renderScript, "F9: invisible + frozen + freecam");
    CHECK(countCalls("SET_EVERYONE_IGNORE_PLAYER") > 0 && countCalls("SET_POLICE_IGNORE_PLAYER") > 0, "F9: everyone and police ignore you");
    tap(VK_F9); frames(10);
    CHECK(W[PLAYER].visible && !W[PLAYER].frozen && !g_renderScript, "F9 again: everything restored");

    printf("== bookmarks with typed names\n");
    tap(VK_F7); frames(10);
    CHECK(open("Saved Locations"), "opened Saved Locations");
    tap(VK_RETURN); frames(2);
    for (int i = 0; i < 8; ++i) tap(VK_BACK);  // clear the default name
    type("beach shot"); tap(VK_RETURN); frames(5);
    shot("09_bookmarks");
    FILE* bf = fopen((g_root + "mods/Kerosene/bookmarks.txt").c_str(), "r"); bool saved = false;
    if (bf) { while (fgets(buf, sizeof buf, bf)) { float x, y, z; if (sscanf(buf, "beach shot|%f|%f|%f", &x, &y, &z) == 3)
        saved = std::fabs(x - playerPos().x) < 0.01f && std::fabs(y - playerPos().y) < 0.01f && std::fabs(z - playerPos().z) < 0.01f; } fclose(bf); }
    CHECK(saved, "bookmark \"beach shot\" written with its coordinates");
    float bx = playerPos().x, by = playerPos().y;
    playerPos().x = 0; playerPos().y = 0;
    CHECK(open("beach shot"), "opened the bookmark");
    tap(VK_RETURN); frames(2);
    CHECK(std::fabs(playerPos().x - bx) < 0.01f && std::fabs(playerPos().y - by) < 0.01f, "teleported back to the bookmark (with the vehicle)");
    tap(VK_BACK); frames(2);
    CHECK(selectRow("Teleport to Waypoint"), "found Teleport to Waypoint"); tap(VK_RETURN); frames(20);
    CHECK(std::fabs(playerPos().x - 500.f) < 0.01f && std::fabs(playerPos().z - 13.f) < 0.01f, "waypoint: dropped onto the ground once it loaded (z %.1f)", playerPos().z);

    printf("== mission fail needs a second press\n");
    tap(VK_BACK); tap(VK_BACK); frames(3);
    CHECK(open("Mission"), "opened Mission");
    int hb = countCalls("SET_ENTITY_HEALTH"); tap(VK_RETURN); frames(2);
    CHECK(countCalls("SET_ENTITY_HEALTH") == hb, "first press only arms it");
    tap(VK_RETURN); frames(2);
    { const Call* c = lastCall("SET_ENTITY_HEALTH"); CHECK(c && c->cells[2] == 0, "second press: health 0 (wasted)"); }

    printf("== clean recording mode\n");
    tap(VK_BACK); frames(3); tap(VK_F7); frames(20);
    tap(VK_F8); frames(2);
    size_t notes = g_notes.size();
    CHECK(drawsThisFrame() == 0, "F8 with the menu closed: nothing drawn");
    tap(VK_F7); frames(20);
    CHECK(drawsThisFrame() > 50, "opening the menu still shows it");
    tap(VK_F7); frames(20); tap(VK_F8); frames(2);
    CHECK(g_notes.size() == notes + 1, "notifications suppressed while clean, back after");

    printf("== settings persisted\n");
    tap(VK_F7); frames(5);
    CHECK(open("Menu Settings"), "opened Menu Settings");
    CHECK(selectRow("Accent Color"), "found Accent Color"); tap(VK_RIGHT); frames(2);
    FILE* sf = fopen((g_root + "mods/Kerosene/settings.ini").c_str(), "r"); bool acc = false;
    if (sf) { while (fgets(buf, sizeof buf, sf)) acc = acc || strncmp(buf, "accent=1", 8) == 0; fclose(sf); }
    CHECK(acc, "settings.ini has accent=1");
    CHECK(open("Diagnostics"), "opened Diagnostics");
    shot("10_diagnostics");

    printf("== native argument counts vs NativeDB\n");
    if (g_argMismatch.empty()) CHECK(true, "every native call pushed the cell count the NativeDB lists");
    for (auto& [n, pe] : g_argMismatch) CHECK(false, "%s pushed %d cells, NativeDB says %d", n.c_str(), pe.first, pe.second);
    std::set<std::string> used; for (auto& k : g_calls) if (k.name[0] != '<') used.insert(k.name);
    printf("  natives exercised: %zu distinct, %zu calls\n", used.size(), g_calls.size());
    FILE* uf = fopen((g_root + "natives_used.txt").c_str(), "w"); for (auto& u : used) { const NDB* nd = nullptr; for (auto& [id, p] : g_ndb) if (u == p->name) nd = p; fprintf(uf, "%s %s\n", u.c_str(), nd ? nd->conf : "?"); } fclose(uf);

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
