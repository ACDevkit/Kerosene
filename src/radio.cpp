// Radio Volume Control for GTA VI 1.0.2.1
// Volume sliders are an int32 array at RVA 0x9F15E94 (6 entries).
// Media slider is at index 1 → 0x9F15E98
#include "LucasualModZ.h"

#include <windows.h>

namespace radio {

namespace {
constexpr uint32_t kSlidersRva = 0x9F15E94;
constexpr int kMediaIndex = 1;
constexpr uint32_t kVolumeRva = kSlidersRva + kMediaIndex * sizeof(int32_t);
int g_lastApplied = -1;
}

void apply(int volume) {
    void* base = getGameBase();
    if (!base) return;
    int32_t* addr = reinterpret_cast<int32_t*>(static_cast<uint8_t*>(base) + kVolumeRva);
    DWORD old = 0;
    if (!VirtualProtect(addr, sizeof(int32_t), PAGE_EXECUTE_READWRITE, &old)) return;
    *addr = volume;
    DWORD tmp = 0;
    VirtualProtect(addr, sizeof(int32_t), old, &tmp);
    g_lastApplied = volume;
}

void update() {
    int want = ui::settings.radioOn ? ui::settings.radioVolume : 0;
    if (want < 0) want = 0;
    if (want > 10) want = 10;
    if (want != g_lastApplied) apply(want);
}

}  // namespace radio
