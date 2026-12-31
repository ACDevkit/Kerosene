// KERO Radio. Only the built-in station uses this transport on VISE.
// Kerosene owns the playlist and programme. The game mixes the native stereo feed.
#pragma once
#include "kerosene.h"
#ifdef KERO_NATIVE_RADIO
#include "kero_track.h"
#include "kero_air.h"
#include "vhx.h"
extern "C" int kr_start(uint64_t base, uint32_t hash, const char* dataPath);
extern "C" int kr_tune(uint32_t hash, uint64_t a, uint64_t b, void (*turnOn)(uint64_t, uint64_t));
extern "C" void kr_stop();
extern "C" void kr_shutdown();
extern "C" int kr_report(char* out, size_t cap);
namespace native_station {
inline bool active = false;
inline bool started = false;
inline native_track::State state;
inline bool selected() {
    return vhx::viseBridge();
}
inline void drain() {
    char msg[512];
    for (int i = 0; i < 12 && kr_report(msg, sizeof(msg)); ++i)
        util::log("kero radio: %s", msg);
}
// Only the registered native KERO station takes this path. The game's
// hash-based script native needs an original radio record, which ours lacks.
inline bool tune(uint32_t hash) {
    if (!selected() || !active || getGameVersion() != KEROSENE_GAME_BUILD) return false;
    const Vehicle vehicle = game::vehicle();
    if (!vehicle.valid() || !nativeExists(0x31B01D2DA84EFE7Bull)) return false;
    const bool ok = kr_tune(hash, vehicle.a, vehicle.b, [](uint64_t a, uint64_t b) {
        _UNNAMED::VI_TURN_ON_ENTITY_RADIO(Vehicle{a, b}, TRUE);
    }) != 0;
    drain();
    return ok;
}
// undo::unload may run before our own registered unload callback. Stop
// admission to the decoder first, so stationOff cannot wait for its worker.
inline void prepareUnload() noexcept {
    if (started) kair::shutdown();
}
inline void shutdown() {
    if (!started) return;
    started = active = false;
    kair::shutdown();
    kr_shutdown();
}
inline bool start(uint32_t hash) {
    if (!selected() || !hash || getGameVersion() != KEROSENE_GAME_BUILD) return false;
    if (active) return true;
    static const bool cleanup = util::onPluginUnload(shutdown);
    if (!cleanup) return false;
    const auto base = reinterpret_cast<uint64_t>(getGameBase());
    const std::string folder = util::toUtf8(util::dataDir());
    if (folder.empty() || !kr_start(base, hash, folder.c_str())) {
        drain();
        util::log("kero radio: native station not ready");
        return false;
    }
    started = active = true;
    state = {};
    util::log("kero radio: native wheel, 0x%08X, Kerosene playlist", hash);
    drain();
    return true;
}
inline void stop() {
    if (!active) return;
    active = false;
    state = {};
    kr_stop();
    drain();
}
inline void update(double now) {
    if (!started) return;
    if (active)
        state.tick(now);
    else if (now >= state.refresh) {
        kr_pump(); // take the listing off the wheel once the listener has left
        state.refresh = now + 1.0;
    }
    drain();
}
} // namespace native_station
#else
namespace native_station {
inline bool selected() {
    return false;
}
inline bool start(uint32_t) {
    return false;
}
inline bool tune(uint32_t) { return false; }
inline void stop() {}
inline void prepareUnload() noexcept {}
inline void update(double) {}
} // namespace native_station
#endif
