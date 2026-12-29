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
    std::cout << "11 real loader checks, " << fail << " failed\n";
    return fail ? 1 : 0;
}
