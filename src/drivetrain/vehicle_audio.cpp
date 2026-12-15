// For the VIper vehicle research, build constraints and credits, see docs/DRIVETRAIN.md.
// Drivetrain & Sound, in-car exhaust. The normal engine event owns position,
// camera mix and effects. In N only the audio snapshot receives the free
// revs. Nothing is written to a sound bank or model.
#include "kerosene.h"
#include "version.h"
#include "drivetrain_car.h"
#if defined(_WIN32) && defined(_MSC_VER)
#include <atomic>
#include <cstring>
#include <safetyhook.hpp>
namespace drive {
namespace {
using Addr = uintptr_t;
Addr base = 0;
// Build 1.0.2.1: final normalized engine speed in the vehicle audio
// snapshot. Check the vehicle ID read, engine speed read and RPM store.
constexpr uint32_t rpmSite = 0x83ea47;
bool rpmLayout() {
    __try {
        return !memcmp((void*)(base + 0x83e8ff), "\x8b\xa8\x9c\x00\x00\x00", 6) &&
               !memcmp((void*)(base + 0x83ea0b), "\xc5\xfa\x10\x44\x11\x34\x48\x8d\x04\x11", 10) &&
               !memcmp((void*)(base + rpmSite - 4),
                       "\xc5\xf0\x55\xca\xc5\xfa\x11\x0e\xc5\xfa\x10\x4c\x11\x78\xc5\xfa\x11\x4e\x04", 19);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
constexpr uint32_t mixSite = 0x500604c;
constexpr uint64_t engineSound = 0x001fffff001232b2ull;
constexpr uint64_t exhaustPair = 0x001fffff0012340dull;
std::atomic<DWORD> wanted{0};
std::atomic<uint32_t> turboOwner{0};
std::atomic<Addr> turboEngine{0};
std::atomic<bool> turboReady{false};
std::atomic<bool> turboSeen{false};
bool attemptedTurbo = false;  // script thread
bool stagingTurbo = false;
std::atomic<bool> selected{false}, running{false}, ready{false}, stopping{false}, fault{false};
std::atomic<uint64_t> heartbeat{0};
std::atomic<unsigned> users{0};

// Synchronise the in-car throttle sound and the existing exhaust particle effect
// with free revs. Match the car before touching the local effect sample.
std::atomic<Addr> controller{0};
std::atomic<uint32_t> vehicle{0};
std::atomic<float> revInput{-1.f}, visual{-1.f};
std::atomic<bool> hasEffects{false};
bool fresh() {
    const auto t = heartbeat.load();
    return t && GetTickCount64() - t <= 250;
}
// Match the audio engine back to the same physical car used to select the
// gearbox. The mixer itself resolves this owner before reading car telemetry.
Addr vehicleEngine(uint32_t id) {
    if (!id || id != turboOwner.load() || !fresh() || stopping) return 0;
    __try {
        const Addr entity = reinterpret_cast<Addr (*)(uint32_t)>(base + 0x506c3d0)(id);
        if (!entity) return 0;
        const Addr module = reinterpret_cast<Addr (*)(Addr)>(base + 0x7a0c50)(entity);
        if (!module) return 0;
        const Addr engine = *reinterpret_cast<const Addr*>(module + 0x68);
        if (!engine) return 0;
        const Addr source = *reinterpret_cast<const Addr*>(engine + 0x10);
        if (!source) return 0;
        const Addr owner = *reinterpret_cast<const Addr*>(source + 0x40);
        if (!owner || owner != entity) return 0;
        const Addr physical = reinterpret_cast<Addr (*)(Addr)>(base + 0x4da3240)(owner);
        if (!physical || *reinterpret_cast<const uint32_t*>(physical + 0x9c) != id) return 0;
        return engine;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
// The game already checked the turbo is fitted and selected its active branch.
// At this site RAX is the resolved engine audio instance, RSI its turbo module.
// Change only the two local inputs before the native curve and smoothing.
// The physical engine, the base engine voice and the sound banks are untouched.
constexpr uint32_t turboSite = 0xa9f4a5;
bool turboLayout() {
    __try {
        return !memcmp((void*)(base + 0x4da3240), "\xe9\x0b\x00\x00\x00", 5) &&
               !memcmp((void*)(base + 0x84081f), "\x4c\x8b\x70\x40", 4) &&
               !memcmp((void*)(base + 0x84087d), "\x4c\x89\xf1\xe8\xbb\x29\x56\x04\x8b\x88\x9c\x00\x00\x00", 14) &&
               !memcmp((void*)(base + 0xa9f457), "\x48\x8b\x40\x68\x83\x78\x18\x03", 8) &&
               !memcmp((void*)(base + 0xa9f46f), "\xc5\x7a\x10\x90\x14\x02\x00\x00", 8) &&
               !memcmp((void*)(base + 0xa9f490), "\x83\xb8\x2c\x02\x00\x00\x01\x0f\x85\x0b\x01\x00\x00", 13) &&
               !memcmp((void*)(base + turboSite - 8), "\xc5\xfa\x10\x88\x40\x02\x00\x00\x48\x8d\x8e\xa0\x00\x00\x00"
                       "\xe8\xbf\x0a\x30\x04\xc5\xaa\x59\xc8", 24);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void spoolTurbo(SafetyHookContext& v) {
    const Addr engine = turboEngine.load(std::memory_order_acquire);
    if (!engine || v.rax != engine || !v.rsi || stopping || !fresh()) return;
    const auto id = turboOwner.load();
    if (!id || vehicle.load() != id) return;
    __try {
        const Addr module = *reinterpret_cast<const Addr*>(engine + 0x10);
        if (!module || *reinterpret_cast<const Addr*>(module + 0x40) != *reinterpret_cast<const Addr*>(v.rsi + 0x40)) return;
        if (turboEngine.load() != engine || id != turboOwner.load()) return;
        v.xmm1.f32[0] = 1.f;
        v.xmm10.f32[0] = 1.f;
        turboSeen = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        turboEngine = 0;
    }
}
// Publish the owner and both audio values together. EBP is the entity ID
// used by this snapshot to resolve the transmission, controls and engine.
std::atomic<uint64_t> neutralVoice{0};
uint64_t voiceFor(uint32_t id, float throttle, float pitch) {
    if (!id || !(pitch >= 0.f && pitch <= 1.f && throttle >= 0.f && throttle <= 1.f)) return 0;
    return (uint64_t(id) << 32) | (uint64_t(throttle * 65535.f + .5f) << 16) | uint64_t(pitch * 65535.f + .5f);
}
uint64_t voiceAt(const SafetyHookContext& v) {
    const auto sample = neutralVoice.load(std::memory_order_relaxed);
    if (!sample || uint32_t(sample >> 32) != uint32_t(v.rbp) || stopping || !fresh()) return 0;
    return sample;
}
void rpmLayer(SafetyHookContext& v) {
    if (const auto sample = voiceAt(v)) v.xmm1.f32[0] = float(sample & 0xffffu) / 65535.f;
}
void revLayer(SafetyHookContext& v) {
    if (const auto sample = voiceAt(v)) {
        v.xmm0.f32[0] = float((sample >> 16) & 0xffffu) / 65535.f;
        return;
    }
    if (!v.rbx || v.rbx != controller.load() || !fresh()) return;
    const auto throttle = revInput.load();
    if (throttle >= 0) v.xmm0.f32[0] = std::max(throttle, v.xmm0.f32[0]);
}
void exhaustLayer(SafetyHookContext& v, uint32_t id) {
    if (!id || id != vehicle.load() || !fresh()) return;
    const auto smoke = visual.load();
    if (smoke >= 0) v.xmm0.f32[0] = smoke;
}
void exhaustFront(SafetyHookContext& v) {
    exhaustLayer(v, uint32_t(v.rbp));
}
void exhaustRear(SafetyHookContext& v) {
    exhaustLayer(v, uint32_t(v.rbx));
}
struct Layer {
    unsigned at;
    const char* bytes;
    void (*sample)(SafetyHookContext&);
};
constexpr Layer layers[] = {
    {0x83e959, "\xe8\x02\x44\x68\x04\x48\x89\xd9\xc5\xfa\x11\x46\x08", revLayer},
    {0x83e966, "\xe8\xf5\x43\x68\x04\x48\x89\xd9\xc5\xfa\x11\x46\x0c", revLayer},
    {0x3966c6, "\xe8\x95\xc6\xb2\x04\xc4\xe2\x79\x18\x0d\x3c\x08\xc3", exhaustFront},
    {0x3967ff, "\xe8\x5c\xc5\xb2\x04\xc4\xe2\x79\x18\x0d\x03\x07\xc3", exhaustFront},
    {0x396b18, "\xe8\x43\xc2\xb2\x04\xc4\xe2\x79\x18\x0d\xea\x03\xc3", exhaustRear},
    {0x396baf, "\xe8\xac\xc1\xb2\x04\xc4\xe2\x79\x18\x0d\x53\x03\xc3", exhaustRear},
};
bool fxLayout() {
    __try {
        for (auto& layer : layers)
            if (memcmp((void*)(base + layer.at), layer.bytes, 13)) return false;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The mixer constructs this layer synchronously. Stock audio, other threads,
// child events, and every other emitter keep their original selection.
void chooseExhaust(SafetyHookContext& voice) {
    if (voice.rcx != engineSound) return;
    DWORD owner = wanted.load(std::memory_order_relaxed);
    if (owner && owner == GetCurrentThreadId() && wanted.compare_exchange_strong(owner, 0)) {
        voice.rcx = exhaustPair;
        selected.store(true);
    }
}
bool layoutOk() {
    __try {
        return !memcmp((void*)(base + mixSite), "\xe8\x9f\x01\x00\x00\x48\x85\xc0", 8) &&
               !memcmp((void*)(base + 0x50061f0), "\x41\x56\x56\x57\x53\x48\x83\xec\x28", 9) &&
               !memcmp((void*)(base + 0x506c3d0), "\xe9\x4b\x6d\xd6\xff", 5) &&
               !memcmp((void*)(base + 0x7a0c50), "\x48\x83\xec\x28\x48\x85\xc9\x75", 8) &&
               !memcmp((void*)(base + 0x8407b0), "\x41\x57\x41\x56\x41\x54\x56\x57", 8) &&
               !memcmp((void*)(base + 0x4e66270), "\x48\x83\xec\x38\x48\x8d\x54\x24", 8) &&
               !memcmp((void*)(base + 0x52b3070), "\x56\x57\x48\x83\xec\x28\xc5\xfa", 8) &&
               !memcmp((void*)(base + 0x4de1380), "\xe9\x0b\x00\x00\x00", 5) &&
               !memcmp((void*)(base + 0x3e1f30), "\x8b\x41\x44\x48\x85\xc0\x74\x17", 8);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Keep this plugin alive only while the event listener exists. Never call
// ViceHook natives, wait for a worker or install/remove a listener in DllMain.
// On Insert the old owner stops receiving frames and the new one takes over.
void lifetime() {
    if (!layoutOk()) return;
    auto listener = safetyhook::create_mid(base + mixSite, chooseExhaust);
    if (!listener) {
        fault = true;
        return;
    }
    SafetyHookMid fx[std::size(layers)];
    if (fxLayout()) {
        bool ok = true;
        for (size_t i = 0; i < std::size(layers); ++i) {
            fx[i] = safetyhook::create_mid(base + layers[i].at + 5, layers[i].sample);
            if (!fx[i]) {
                ok = false;
                break;
            }
        }
        if (!ok)
            for (auto& f : fx)
                f.reset();
        hasEffects = ok;
    }
    SafetyHookMid turbo;
    if (turboLayout()) turbo = safetyhook::create_mid(base + turboSite, spoolTurbo);
    turboReady = bool(turbo);
    SafetyHookMid rpm;
    if (rpmLayout()) rpm = safetyhook::create_mid(base + rpmSite, rpmLayer);
    ready = true;
    for (;;) {
        Sleep(30);
        const auto now = GetTickCount64(), last = heartbeat.load();
        if (stopping || instance::otherCopyOwns() || !last || (now > last && now - last > 5000)) break;
    }
    ready = false;
    turboReady = false;
    turboEngine = 0;
    turbo.reset();
    rpm.reset();
    while (users.load() != 0)
        Sleep(1);
    wanted = 0;
    hasEffects = false;
    for (auto& f : fx)
        f.reset();
    listener.reset();
}
DWORD WINAPI soundWorker(void* module) {
    try {
        lifetime();
    } catch (...) {
        fault = true;
    }
    ready = false;
    running = false;
    FreeLibraryAndExitThread(static_cast<HMODULE>(module), 0);
    return 0;
}
bool bankOK() {
    using Resolve = uint32_t (*)(uint32_t);
    auto hash = reinterpret_cast<Resolve>(base + 0x4e66270);
    static constexpr uint32_t bank[][2] = {
        {0x1232b2, 0xe66a44b1}, {0x12340d, 0xa022719d}, {0x12340e, 0x68239bdc}, {0x1233ee, 0x9e09d182}, {0x1233ef, 0x0586f713},
        {0x1233f0, 0x97200d00}, {0x1233f1, 0x3a72d7cc}, {0x1233f2, 0xc3b7a7b2}, {0x1233f3, 0xde1a5fc5}, {0x1233f4, 0xea93f8b8},
        {0x1233f5, 0xffac2304}, {0x1233f6, 0xf1ee8789}, {0x1233f7, 0xe41d6bef}, {0x1233f8, 0xd5d6cf62}, {0x12340f, 0x722ab85f},
        {0x1233e4, 0xce57ae4b}, {0x1233e5, 0x3f62f670}, {0x1233e6, 0xcd759297}, {0x1233e7, 0xa4ddc164}, {0x1233e8, 0xbb2aedfe},
        {0x1233e9, 0x01ecfb85}, {0x1233ea, 0x962e2405}, {0x1233eb, 0x4d76129a}, {0x1233ec, 0x63b53f18}, {0x1233ed, 0xaad94d5f}};
    for (auto& row : bank)
        if (hash(row[0]) != row[1]) return false;
    return true;
}
void param(unsigned char* p, uint32_t name, float value) {
    uint32_t bits;
    memcpy(&bits, &value, 4);
    reinterpret_cast<void (*)(void*, uint32_t, uint32_t)>(base + 0x3e1f30)(p, name, bits);
}
bool request(uint32_t id, bool exhaustOnly) {
    __try {
        const Addr entity = reinterpret_cast<Addr (*)(uint32_t)>(base + 0x506c3d0)(id);
        if (!entity) return false;
        const Addr audio = reinterpret_cast<Addr (*)(Addr)>(base + 0x7a0c50)(entity);
        if (!audio) return false;
        const Addr engine = *reinterpret_cast<Addr*>(audio + 0x68);
        if (!engine || !bankOK()) return false;
        alignas(16) unsigned char init[0x3b0] = {};
        reinterpret_cast<Addr (*)(void*)>(base + 0x52b3070)(init);
        bool result = false;
        __try {
            // Leave the engine’s own event level and camera mix untouched.
            if (exhaustOnly) {
                param(init, 0xb8f9d92f, .25f);
                param(init, 0xefcd993d, 1.f);
                param(init, 0xe326fbea, .01f);
                param(init, 0x37b8b90d, 1.f);
                param(init, 0xdb13ffbf, 0.f);
                param(init, 0xda8f8d9b, 1.f);
                param(init, 0x7c46ecec, 0.f);
                param(init, 0x742323d9, 1.f);
                param(init, 0xbb304615, .1f);
            }
            const unsigned active = *reinterpret_cast<volatile unsigned*>(engine + 0x1f4);
            selected = false;
            wanted = exhaustOnly ? GetCurrentThreadId() : 0;
            *reinterpret_cast<unsigned*>(engine + 0x210) = *reinterpret_cast<unsigned*>(base + 0xabbef40) - 64;
            reinterpret_cast<void (*)(Addr, uint32_t, void*)>(base + 0x8407b0)(engine, 0x5f6b9093, init);
            result = (!exhaustOnly || selected.load()) && *reinterpret_cast<volatile unsigned*>(engine + 0x1f4) > active;
        } __finally {
            wanted = 0;
            reinterpret_cast<void (*)(void*)>(base + 0x4de1380)(init + 0x37a);
        }
        return result;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        wanted = 0;
        fault = true;
        return false;
    }
}
} // namespace
bool emitterReady() {
    return ready && !fault;
}
const char* soundState() {
    return fault     ? "Stopped after a fault"
           : ready   ? (hasEffects ? "Vehicle emitter ready" : "Emitter only - no extra FX")
           : running ? "Connecting"
                     : "Standby";
}
void effects(const Car& a, float throttle, float smoke, float pitch) {
    neutralVoice.store(voiceFor(a.ecs, throttle, pitch));
    if (controller.load() != a.control || vehicle.load() != a.ecs) {
        controller = 0;
        vehicle = 0;
    }
    revInput = throttle;
    visual = smoke;
    controller = a.control;
    vehicle = a.ecs;
}
const char* turboState() {
    if (!settings.launchTurbo) return "Off";
    if (!turboOwner.load()) return "No vehicle";
    if (!turboReady) return ready ? "Unavailable" : "Connecting";
    if (!attemptedTurbo) return "Ready";
    if (stagingTurbo && !turboEngine.load()) return "Waiting for engine";
    if (!turboSeen.load()) return stagingTurbo ? "Waiting for turbo" : "No active turbo";
    return stagingTurbo ? "Spooling" : "Last launch active";
}
void soundTick(uint32_t seated, bool fullTurbo) {
    if (fault || stopping) seated = 0;
    if (!fullTurbo || seated != turboOwner.load()) turboEngine = 0;
    if (seated != turboOwner.load() || (fullTurbo && !stagingTurbo)) {
        turboSeen = false;
        attemptedTurbo = false;
    }
    turboOwner = seated;
    stagingTurbo = seated && fullTurbo;
    if (!seated) {
        heartbeat = 0;
        return;
    }
    auto now = GetTickCount64();
    heartbeat = now;
    if (stagingTurbo) {
        attemptedTurbo = true;
        turboEngine = ready && turboReady ? vehicleEngine(seated) : 0;
    }
    static uint64_t retry = 0;
    if (running || now < retry || getGameVersion() != KEROSENE_GAME_BUILD) return;
    retry = now + 1200;
    base = Addr(getGameBase());
    if (!base || !layoutOk()) return;
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&soundWorker), &module)) return;
    running = true;
    if (HANDLE h = CreateThread(nullptr, 0, soundWorker, module, 0, nullptr))
        CloseHandle(h);
    else {
        running = false;
        FreeLibrary(module);
        fault = true;
    }
}
bool sound(const Car& a, bool clean) {
    if (!ready || !a.ecs || fault || stopping) return false;
    ++users;
    const bool ok = ready && request(a.ecs, clean);
    --users;
    return ok;
}
void shutdownSound() {
    stopping = true;
    turboEngine = 0;
    turboOwner = 0;
    neutralVoice = 0;
    heartbeat = 0;
}
} // namespace drive
#endif
