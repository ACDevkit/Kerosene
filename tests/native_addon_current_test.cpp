// Native addon radio API regression, using the real addons/undo implementations
// and a stand-in bridge that reports zero for native KERO.
#define KERO_NATIVE_RADIO
#define main undo_addons_main
#include "undo_addons_test.cpp"
#undef main

namespace {
constexpr uint32_t kNativeKero = 0xBE6B6F99;
constexpr uint64_t kNativeBlock = 0x12345678;
alignas(uint64_t) uint8_t testRadio[0x400]{};
uint8_t* playerRadio = testRadio;
uint8_t* manager = testRadio;
int nativeTunes = 0, powerCallbacks = 0;
uint8_t* fakePlayerRadio(uint8_t*) { return playerRadio; }
void setSelection(uint64_t station) { memcpy(testRadio + 0x1c0, &station, sizeof station); }
}

BOOL nativeExists(uint64_t id) { return id == 0x31B01D2DA84EFE7Bull; }
extern "C" int kr_probe(uint64_t) { return 1; }
extern "C" uint32_t kr_current() { return kNativeKero; } // potentially different global listener
extern "C" uint32_t kr_selected(uint64_t station) { return station == kNativeBlock ? kNativeKero : 0; }
extern "C" int kr_set_gain(float) { return 1; }
extern "C" int kr_configure_labels(int (*)(uint32_t, const char*), void (*)(uint32_t)) { return 1; }
extern "C" int kr_start(uint64_t, uint32_t, const char*) { return 0; }
extern "C" int kr_tune(uint32_t hash, uint64_t a, uint64_t b, void (*turnOn)(uint64_t,uint64_t)) {
    if (hash != kNativeKero) return 0;
    ++nativeTunes;
    if (turnOn) {
        ++powerCallbacks;
        turnOn(a, b);
        testRadio[0x3d7] = 1;
    }
    g.wish = 0;
    setSelection(kNativeBlock);
    return 1;
}
extern "C" void kr_stop() {}
extern "C" void kr_shutdown() {}
extern "C" int kr_report(char*, size_t) { return 0; }
extern "C" int kr_song(const char*, const char*) { return 1; }
extern "C" int kr_pump() { return 1; }
namespace kair {
void program(std::vector<std::wstring>, bool) {}
void fast(bool) {}
void listen(bool, float) {}
void stop() {}
void shutdown() noexcept {}
const std::wstring* current(double&, TrackTags*) { return nullptr; }
Status inspect() { return {}; }
}

int main() {
    g_module = GetModuleHandleW(nullptr);
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    g_dir = std::wstring(temp) + L"kerosene_native_addon_" + std::to_wstring(GetCurrentProcessId()) + L"\\Kerosene\\";
    std::filesystem::create_directories(g_dir + L"game\\data\\ttdb\\ui");
    fclose(_wfopen((g_dir + L"game\\data\\ttdb\\ui\\ttdb_ui.ttpf").c_str(), L"wb"));
    pixtex::g_create = [](const uint32_t*, int, int) { return g_nextTexture++; };
    pixtex::g_set = [](int, const uint32_t*, int, int) -> BOOL { return TRUE; };
    pixtex::g_resolved = true;
    both("native addon radio calls");
    const Api* api = M::A;
    void* ctx = M::C;
    native_station::started = true;
    songs::g_manager = &manager;
    songs::g_players = fakePlayerRadio;
    setSelection(kNativeBlock);
    testRadio[0x200] = 1;
    testRadio[0x3d7] = 1;
    check(api->radio_station_now(ctx) == kOwnStation, "reported stock hash wins");
    g.wish = 0; // the bridge does not know the native hash
    check(api->radio_station_now(ctx) == kNativeKero, "native KERO reported while playing");
    testRadio[0x3d7] = 0;
    check(api->radio_station_now(ctx) == kNativeKero, "off radio still reports selected KERO");
    const int tunes = g.tunes;
    check(api->radio_station_tune(ctx, kOwnStation) == KEROSENE_OK && g.wish == kOwnStation && g.tunes == tunes + 1,
          "addon can tune away from native KERO while radio is off");
    check(testRadio[0x3d7] == 0, "addon tune did not power on radio");
    g.wish = 0;
    setSelection(0x87654321);
    check(api->radio_station_now(ctx) == 0, "unowned selected station ignored, even when global listener is KERO");
    setSelection(kNativeBlock);
    playerRadio = nullptr;
    check(api->radio_station_now(ctx) == 0, "no player radio is not native KERO");
    playerRadio = testRadio;
    g.inCar = false;
    const int walking = g.tunes;
    check(api->radio_station_now(ctx) == 0 && api->radio_station_tune(ctx, kOwnStation) == KEROSENE_ERROR && g.tunes == walking,
          "on foot, stale selection cannot pass the addon tune guard");
    g.inCar = true;
    native_station::started = false;
    check(api->radio_station_now(ctx) == 0, "never inspect native selection before backend start");
    // A native KERO station is installed; the API must tune it without
    // powering the car radio, regardless of the previous station.
    g_gameVersion = KEROSENE_GAME_BUILD;
    songs::g_looked = true;
    native_station::started = native_station::active = true;
    undo::g_stations.push_back({kNativeKero,true,"KERO Radio",L"",0,true});
    g.wish = kOwnStation;
    setSelection(0x87654321);
    testRadio[0x3d7] = 0;
    check(api->radio_station_tune(ctx,kNativeKero) == KEROSENE_OK && nativeTunes == 1,
          "addon can select native KERO from a stock station with power off");
    check(powerCallbacks == 0 && testRadio[0x3d7] == 0,"addon native tune preserves radio power");
    // Another addon selects the already-selected native station.
    testRadio[0x3d7] = 0;
    check(P::A->radio_station_tune(P::C,kNativeKero) == KEROSENE_OK && nativeTunes == 2,
          "another addon can select native KERO already selected with power off");
    check(powerCallbacks == 0 && testRadio[0x3d7] == 0,"same-station addon native tune preserves radio power");
    undo::Value play;
    play.u = kNativeKero; play.f[0] = 1;
    check(undo::set(undo::kKerosene,undo::radioTune(),play) && nativeTunes == 3 &&
          powerCallbacks == 1 && testRadio[0x3d7] == 1,"explicit Play powers on radio");
    testRadio[0x3d7] = 0;
    check(api->radio_station_tune(ctx,kOwnStation) == KEROSENE_OK,"addon covers Play with stock station");
    check(api->radio_station_tune(ctx,0) == KEROSENE_OK && nativeTunes == 4 &&
          powerCallbacks == 1 && testRadio[0x3d7] == 0,"undo restoring former Play selection does not power radio on again");
    addons::g_addons.clear();
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(g_dir).parent_path().parent_path(), ec);
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}
