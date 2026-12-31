// The real Windows loader must retain each test DLL until its admitted work
// finishes, then unload it, even when a cached callback address is invoked.
#include <windows.h>
#include <iostream>
#include <thread>
#include <chrono>
using namespace std::chrono_literals;
template<class T> T proc(HMODULE module, const char* name) {
    return reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(module, name)));
}
template<class F> bool waitFor(F pred) {
    for (int i = 0; i < 300; ++i) { if (pred()) return true; Sleep(10); }
    return false;
}
int original(uint64_t n) { return int(n + 10); }
// The host (not the ASI) owns a title array. Stock deck cleanup rejects an
// embedded/foreign pointer just like the actual game's allocator.
struct TitleSlot { uint32_t capacity, count; uint64_t data; };
uint64_t gameTitle = 0;
uint64_t gameAlloc(uint32_t alignment, uint64_t bytes) {
    if (alignment != 4 || bytes != 8 || gameTitle) return 0;
    gameTitle = reinterpret_cast<uint64_t>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size_t(bytes)));
    return gameTitle;
}
void gameFree(uint64_t address) {
    if (address && address == gameTitle && HeapFree(GetProcessHeap(), 0, reinterpret_cast<void*>(address)))
        gameTitle = 0;
}
int gameClear(uint64_t deck) {
    auto& slot = *reinterpret_cast<TitleSlot*>(deck + 0xb8);
    // The process-owned clear guard outlives the DLL. It must own the
    // per-station access word while calling the game's allocator cleanup.
    if (*reinterpret_cast<uint32_t*>(deck - 0x318) != 1) return -3;
    if (!slot.data || slot.data != gameTitle) return -1;
    gameFree(slot.data);
    if (gameTitle) return -2;
    slot = {};
    return 0;
}

int main() {
    int fail = 0;
    auto check = [&](bool ok, const char* message) {
        if (!ok) { ++fail; std::cerr << "FAIL " << message << '\n'; }
    };
    using Stop = void (*)();
    using Entry = int (*)(uint64_t);
    using RustStart = Entry (*)(uint64_t, uint64_t, uint64_t);
    using AirStart = void (*)(volatile LONG*, volatile LONG*, volatile LONG*);
    volatile LONG entered = 0, release = 0, destroyed = 0;
    const wchar_t* callbackName = L"native_callback_lifetime_dll.dll";
    HMODULE callback = LoadLibraryW(callbackName);
    if (!callback) { std::cerr << "Could not load callback fixture: " << GetLastError() << '\n'; return 1; }
    auto begin = proc<RustStart>(callback, "test_start"); auto stop = proc<Stop>(callback, "test_stop");
    if (!begin || !stop) return 1;
    auto entry = begin(reinterpret_cast<uint64_t>(&original), reinterpret_cast<uint64_t>(&entered), reinterpret_cast<uint64_t>(&release));
    if (!entry) return 1;
    int result = 0;
    std::thread admitted([&] { result = entry(3); });
    bool active = waitFor([&] { return InterlockedCompareExchange(&entered, 0, 0) != 0; });
    check(active, "callback admitted");
    stop(); FreeLibrary(callback);
    check(GetModuleHandleW(callbackName) != nullptr, "callback DLL retained while active");
    if (active) check(entry(3) == 13, "stale gate calls original during unload");
    InterlockedExchange(&release, 1); admitted.join();
    check(result == 23, "admitted callback returns normally");
    bool gone = waitFor([&] { return GetModuleHandleW(callbackName) == nullptr; });
    check(gone, "callback DLL released after active work");
    check(entry(7) == 17, "cached gate is callable after actual DLL unload");
    // In a fresh DLL instance, build a station and actually unload that
    // module while the game still owns its deck. Later the game calls clear.
    callback = LoadLibraryW(callbackName);
    if (!callback) return 1;
    using TitleStart = Entry (*)(uint64_t, uint64_t, uint64_t, uint64_t);
    auto titleStart = proc<TitleStart>(callback, "test_title_start");
    stop = proc<Stop>(callback, "test_stop");
    if (!titleStart || !stop) return 1;
    auto station = reinterpret_cast<uint64_t>(VirtualAlloc(nullptr, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!station) return 1;
    auto deck = station + 0xb00;
    auto lateClear = titleStart(station, reinterpret_cast<uint64_t>(&gameAlloc),
        reinterpret_cast<uint64_t>(&gameFree), reinterpret_cast<uint64_t>(&gameClear));
    if (!lateClear) return 1;
    auto& slot = *reinterpret_cast<TitleSlot*>(deck + 0xb8);
    check(slot.data == gameTitle && gameTitle != 0 && slot.data != station + 0x940, "title uses host allocator, not ASI's station block");
    stop(); FreeLibrary(callback);
    check(waitFor([&] { return GetModuleHandleW(callbackName) == nullptr; }), "title owner DLL actually unloads");
    check(lateClear(deck) == 0 && !gameTitle && !slot.data && !*reinterpret_cast<uint32_t*>(deck - 0x318),
        "late stock clear releases title and its access word after actual ASI unload");
    VirtualFree(reinterpret_cast<void*>(station), 0, MEM_RELEASE);
    entered = release = 0;
    const wchar_t* airName = L"native_air_lifetime_dll.dll";
    HMODULE air = LoadLibraryW(airName);
    if (!air) { std::cerr << "Could not load air fixture: " << GetLastError() << '\n'; return 1; }
    auto airStart = proc<AirStart>(air, "test_start"); auto airStop = proc<Stop>(air, "test_stop");
    if (!airStart || !airStop) return 1;
    airStart(&entered, &release, &destroyed);
    check(waitFor([&] { return InterlockedCompareExchange(&entered, 0, 0) != 0; }), "decoder entered blocked open");
    auto t = std::chrono::steady_clock::now(); airStop();
    check(std::chrono::steady_clock::now() - t < 100ms, "worker shutdown does not wait");
    FreeLibrary(air);
    check(GetModuleHandleW(airName) != nullptr, "air DLL retained while decoder blocked");
    InterlockedExchange(&release, 1);
    check(waitFor([&] { return GetModuleHandleW(airName) == nullptr; }), "air DLL releases after decoder exits");
    check(InterlockedCompareExchange(&destroyed, 0, 0) != 0, "decoder destroyed before module unload");
    std::cout << "14 real loader checks, " << fail << " failed\n";
    return fail ? 1 : 0;
}
