// Kerosene - Clothing Room: room for owning every piece of clothing at once.
// The game keeps every owned piece of clothing, both leads' together, in one pool of 5,700 (CClothingItem in its data/gameconfig).
// What doesn't fit is dropped without a word. The pool is made once, before a save loads: here its size is ours instead of the
// configured one. Its handles count to 131,071 and an entry is 0x58 bytes, so 30,000 of them take 2.7 MB.
#include "kerosene.h"

#ifdef _MSC_VER
#include <windows.h>

#include <atomic>
#include <cstring>

namespace clothingRoom {
namespace {
constexpr int kBuild = 1794606036;
constexpr uint32_t kConfigured = 5700;
constexpr uintptr_t kCall = 0x5D18EE0;  // call "size of a pool from the configuration", its result goes to the pool's constructor
constexpr uintptr_t kPool = 0x7ED55E0;  // the pool: +0 entries, +8 entry size, +0xC how many
constexpr uint8_t kWas[8] = {0xE8, 0x5B, 0x60, 0x3B, 0xFF, 0x31, 0xC9, 0xB2};
std::atomic<bool> g_patched{false};
uint64_t g_was = 0, g_ours = 0;  // the eight bytes at kCall: the game's, ours
template <typename T> bool peek(uintptr_t at, T& v) {
    return at && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &v, sizeof v, nullptr);
}
bool put(uint64_t bytes) {
    auto* at = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(getGameBase()) + kCall);
    DWORD old = 0, tmp = 0;
    if (!VirtualProtect(at, 8, PAGE_EXECUTE_READWRITE, &old)) return false;
    InterlockedExchange64(static_cast<volatile LONG64*>(at), LONG64(bytes));  // 8-aligned: whole or not at all
    VirtualProtect(at, 8, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), at, 8);
    return true;
}
// The layer takes a copy of the game's code while it starts, changes that and writes whole pages of it back: what was patched in
// between is gone (now and then: the pool had its 5700 pieces then). So the patch is looked after until the pool is there;
// a reload before that ends the same way, the copy before this one takes its patch out.
DWORD WINAPI watch(void* self) {
    const uintptr_t at = reinterpret_cast<uintptr_t>(getGameBase()) + kCall;
    const DWORD t0 = GetTickCount();
    while (!size() && GetTickCount() - t0 < 300000) {
        uint64_t now = 0;
        if (peek(at, now) && now == g_was && put(g_ours)) util::log("clothing room: written over %u ms after the start, put in again", GetTickCount() - t0);
        Sleep(5);
    }
    if (const uint32_t n = size()) util::log("clothing room: the pool is made, %u pieces", n);
    FreeLibraryAndExitThread(static_cast<HMODULE>(self), 0);
}
}  // namespace

uint32_t size() {
    uintptr_t pool = 0;
    uint32_t n = 0;
    if (getGameVersion() != kBuild || !peek(reinterpret_cast<uintptr_t>(getGameBase()) + kPool, pool) || !peek(pool + 0xC, n)) return 0;
    return n;
}
void raise() {  // DLL attach: no natives, no game calls
    if (getGameVersion() != kBuild) return;
    const auto image = reinterpret_cast<uintptr_t>(getGameBase());
    if (const uint32_t n = size()) return util::log("clothing room: the pool is there already, %u pieces", n);
    memcpy(&g_was, kWas, 8);
    uint8_t ours[8] = {0xB8, 0, 0, 0, 0, kWas[5], kWas[6], kWas[7]};  // mov eax, kSize
    memcpy(ours + 1, &kSize, 4);
    memcpy(&g_ours, ours, 8);
    uint64_t now = 0;
    if (!peek(image + kCall, now) || (now != g_was && now != g_ours)) return util::log("clothing room: the code isn't as 1.0.2.1 has it, left at %u", kConfigured);
    if (!put(g_ours)) return util::log("clothing room: the code can't be written, left at %u", kConfigured);
    g_patched = true;
    util::log("clothing room: %u pieces instead of %u", kSize, kConfigured);
    HMODULE self = nullptr;  // the thread holds the DLL while it runs
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&raise), &self)) return;
    if (HANDLE h = CreateThread(nullptr, 0, watch, self, 0, nullptr)) CloseHandle(h);
    else FreeLibrary(self);
}
void shutdown() {
    if (g_patched.exchange(false)) put(g_was);
}
}  // namespace clothingRoom
#else
namespace clothingRoom {  // the simulator
void raise() {}
void shutdown() {}
uint32_t size() { return 0; }
}  // namespace clothingRoom
#endif
