// LucasualModZ - No Limits (ported from ViceUnbound)
// Removes altitude ceiling for aircraft and map/out-of-bounds limit.
// Controlled by ui::settings.noLimits (toggle in World menu).
#include "LucasualModZ.h"

#include <windows.h>
#include <cstring>

namespace unbound {

namespace {
const unsigned kGame1021 = 1794606036u;

// From ViceUnbound (verified for build 1.0.2.1)
const uint32_t kAirRva = 0x0651C2A0;
const uint32_t kAirTop = kAirRva + 5 * sizeof(float);
const uint32_t kExcessRva = 0x0018F650;
const uint8_t kJe = 0x74, kJmp = 0xEB;
const uint32_t kCeilPtrRva = 0x074FC260, kCeilFlagOff = 0x452, kCeilValueOff = 0x45C;
const float kNoCeiling = 1000000.f;  // 500 km
const uint32_t kTopRva = 0x06161B44;
const uint32_t kTopLoadRva = 0x0037523D;
const uint32_t kBoundsRva = 0x05BB0566;
const uint16_t kTake = 0xCF89, kZero = 0xFF31;

uint8_t* g_image = nullptr;
uint8_t* g_ceil = nullptr;
bool g_ceilWasSet = false;
float g_ceilWas = 0.f;
bool g_patched = false;

template <class T> bool peek(const void* p, T& out) {
    SIZE_T n = 0;
    return ReadProcessMemory(GetCurrentProcess(), p, &out, sizeof(T), &n) && n == sizeof(T);
}

template <class T> void patch(uint32_t rva, const T& want) {
    if (!g_image) return;
    void* at = g_image + rva;
    DWORD old = 0, tmp = 0;
    if (!VirtualProtect(at, sizeof(T), PAGE_EXECUTE_READWRITE, &old)) return;
    std::memcpy(at, &want, sizeof(T));
    VirtualProtect(at, sizeof(T), old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), at, sizeof(T));
}

bool supported() {
    if (!g_image || getGameVersion() != kGame1021) return false;
    // Basic sanity (same checks as ViceUnbound, simplified)
    float top = 0.f;
    if (!peek(g_image + kTopRva, top)) return false;
    return true;
}

void applyPatches() {
    if (!supported() || g_patched) return;
    patch(kExcessRva + 3, kJmp);
    patch(kAirTop, 1.f);
    patch(kTopRva, kNoCeiling);
    patch(kBoundsRva, kZero);
    g_patched = true;
    util::log("no limits: patches applied");
}

void restorePatches() {
    if (!supported() || !g_patched) return;
    patch(kExcessRva + 3, kJe);
    patch(kAirTop, 0.f);
    patch(kTopRva, 5400.f);
    patch(kBoundsRva, kTake);
    g_patched = false;
    util::log("no limits: patches restored");
}

void holdCeiling() {
    if (!g_patched) return;
    uint8_t* at = nullptr;
    uint8_t flags = 0;
    float value = 0.f;
    if (!peek(g_image + kCeilPtrRva, at) || !at || !peek(at + kCeilFlagOff, flags) || !peek(at + kCeilValueOff, value))
        return;
    if (at != g_ceil) {
        g_ceil = at;
        g_ceilWasSet = (flags & 2) && value != kNoCeiling;
        g_ceilWas = g_ceilWasSet ? value : 0.f;
    }
    if (value != kNoCeiling) *reinterpret_cast<float*>(at + kCeilValueOff) = kNoCeiling;
    if (!(flags & 2)) at[kCeilFlagOff] = uint8_t(flags | 2);
}

void tick() {
    if (!g_image) {
        g_image = static_cast<uint8_t*>(getGameBase());
        if (!g_image) return;
    }
    const bool want = ui::settings.noLimits;
    if (want && !g_patched) applyPatches();
    else if (!want && g_patched) restorePatches();
    if (g_patched) holdCeiling();
}

}  // namespace

void init() {
    // nothing yet; tick is called from the main loop
}

void update() {  // call every frame or every few frames from the UI/script fiber
    tick();
}

void shutdown() {
    if (g_patched) restorePatches();
}

}  // namespace unbound
