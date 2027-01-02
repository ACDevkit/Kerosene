// KERO Radio. Only the built-in station uses this optional native transport.
// Kerosene owns the playlist and programme. The game mixes the native stereo feed.
#pragma once
#include "kerosene.h"
#ifdef KERO_NATIVE_RADIO
#include "kero_track.h"
#include "kero_backend.h"
#include "kero_air.h"
#include "vhx.h"
extern "C" int kr_probe(uint64_t base);
extern "C" uint32_t kr_current();
extern "C" uint32_t kr_selected(uint64_t station);
extern "C" int kr_set_gain(float mixerDb);
extern "C" int kr_configure_labels(int (*set)(uint32_t, const char*), void (*clear)(uint32_t));
extern "C" int kr_start(uint64_t base, uint32_t hash, const char* dataPath);
extern "C" int kr_tune(uint32_t hash, uint64_t a, uint64_t b, void (*turnOn)(uint64_t, uint64_t));
extern "C" void kr_stop();
extern "C" void kr_shutdown();
extern "C" int kr_report(char* out, size_t cap);
namespace native_station {
inline bool active = false;
inline bool started = false;
inline native_track::State state;
inline void drain() {
    char msg[512];
    for (int i = 0; i < 12 && kr_report(msg, sizeof(msg)); ++i)
        util::log("kero radio: %s", msg);
}
inline bool selected() {
    // Decide once per plugin generation, before publishing any station. A
    // failed preflight falls back to the original registration/transport;
    // never register legacy and native copies of KERO in the same generation.
    static const bool usable = [] {
        const bool rightBuild = getGameVersion() == KEROSENE_GAME_BUILD;
        const bool radio = vhx::ready(vhx::Feature::Radio);
        const bool text = vhx::viseBridge() || vhx::ready(vhx::Feature::TextLabels);
        const bool playerAudio = rightBuild && radio && songs::can();
        const bool power = rightBuild && nativeExists(0x31B01D2DA84EFE7Bull);
        const auto path = kero_backend::choose(true, rightBuild, radio, playerAudio, text, power, [] {
            return kr_probe(reinterpret_cast<uint64_t>(getGameBase())) != 0;
        });
        drain();
        if (path == kero_backend::Path::Standard)
            util::log("kero radio: native capabilities unavailable; using standard radio (build=%d radio=%d player audio=%d text=%d power=%d)",
                int(rightBuild), int(radio), int(playerAudio), int(text), int(power));
        else util::log("kero radio: native backend supported (%s text provider)", vhx::viseBridge() ? "VISE" : "ViceHook SDK");
        return path == kero_backend::Path::Native;
    }();
    return usable;
}
inline bool set_gain(float mixerDb) { return active && kr_set_gain(mixerDb) != 0; }
inline uint32_t current(uint32_t reported) {
    if (reported || !started) return reported;
    return kero_backend::current(reported, started, songs::radioIsOn(), kr_current);
}
// The addon API reports the car's selection, even with its radio off.
inline uint32_t current_for_car(uint32_t reported) {
    if (reported || !started || !game::vehicle().valid()) return reported;
    const uint64_t station = songs::radioSelection();
    return station ? kr_selected(station) : 0;
}
// Only the registered native KERO station takes this path. The game's
// hash-based script native needs an original radio record, which ours lacks.
inline bool tune(uint32_t hash, bool powerOn) {
    if (!selected() || !active || getGameVersion() != KEROSENE_GAME_BUILD) return false;
    const Vehicle vehicle = game::vehicle();
    if (!vehicle.valid() || (powerOn && !nativeExists(0x31B01D2DA84EFE7Bull))) return false;
    const bool ok = kr_tune(hash, vehicle.a, vehicle.b, powerOn ? +[](uint64_t a, uint64_t b) {
        _UNNAMED::VI_TURN_ON_ENTITY_RADIO(Vehicle{a, b}, TRUE);
    } : nullptr) != 0;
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
    // Real ViceHook and compatible clients can supply their own text labels.
    // Keep VISE's tested direct provider when its bridge is detected.
    if (!started && !(vhx::viseBridge() ? kr_configure_labels(nullptr, nullptr) :
        kr_configure_labels([](uint32_t label, const char* words) -> int {
            return vhx::calls().textLabelSet(label, words) != FALSE;
        }, [](uint32_t label) { vhx::calls().textLabelClear(label); }))) {
        util::log("kero radio: native text provider unavailable");
        return false;
    }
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
        state.tick(now, [] {
            return nativeExists(0x397CA033246E825Aull)
                ? static_cast<uint32_t>(LOCALIZATION::GET_CURRENT_LANGUAGE()) : 0u;
        });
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
inline bool tune(uint32_t, bool) { return false; }
inline uint32_t current(uint32_t reported) { return reported; }
inline uint32_t current_for_car(uint32_t reported) { return reported; }
inline void stop() {}
inline void prepareUnload() noexcept {}
inline void update(double) {}
} // namespace native_station
#endif
