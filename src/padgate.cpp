// Kerosene - Pad gate: the game doesn't get the pad while the pad works the menu.
//
// ViceHook's VH_BLOCK_PAD_NAV only hides an XInput pad's d-pad, A and B from the game; a pad the layer reads itself
// (VIctory reads a DualSense on its own) went on driving the character while it worked the menu. So, while the menu
// has the pad, the game's own pad update is gated: (game build 1.0.2.1 only)
//   The update writes each button, both triggers and the left stick through three small functions (button at RVA
//   0x439EEB0, value in r8d; trigger at 0x439EEF0, value in xmm2; stick at 0x1FEC90, values in xmm1 / xmm2), from 17
//   calls between RVA 0x7A4339 and 0x7A4671. Each call is pointed at a stub of its own in a page near the game that
//   zeroes the value while the time is before a deadline, then jumps on to the real function. The deadline is pushed
//   3 s ahead every frame the gate is held; let go, it's set to 0 and the calls go back.
// What keeps it from hurting anything:
//   - the build stamp, image size and every call's target are checked first; anything unexpected (another build,
//     another mod's patch) and the gate stays off, said once in the log;
//   - if Kerosene stops (a crash, a hung script), the deadline passes within 3 s and the pad works again, patched or
//     not; the stubs' page is never freed, so a game thread inside one never falls into freed memory;
//   - Unload and a hot reload put every call back.
// The method, the 17 calls and the three functions are from worldsmith by worldsmithh and the worldsmith
// contributors (GPL-3.0-or-later): its controller menu's input gate.
#include "kerosene.h"

#include <cstring>

namespace padgate {
namespace {
#if defined(_WIN32) && defined(_MSC_VER)
constexpr uint32_t kImageSize = 0x0B06D000u;
constexpr uint64_t kButton = 0x0439EEB0, kTrigger = 0x0439EEF0, kStick = 0x001FEC90;
enum Kind : uint8_t { Button, Trigger, Stick };
const struct { uint64_t site, fn; Kind kind; } kSites[] = {
    {0x007A4339, kButton, Button}, {0x007A4350, kButton, Button}, {0x007A4364, kButton, Button},
    {0x007A4378, kButton, Button}, {0x007A438C, kButton, Button}, {0x007A43A0, kButton, Button},
    {0x007A43B4, kButton, Button}, {0x007A43CB, kButton, Button}, {0x007A43E2, kButton, Button},
    {0x007A43F6, kButton, Button}, {0x007A440A, kButton, Button}, {0x007A4421, kButton, Button},
    {0x007A4438, kButton, Button}, {0x007A444E, kButton, Button}, {0x007A4494, kTrigger, Trigger},
    {0x007A44DD, kTrigger, Trigger}, {0x007A4671, kStick, Stick},
};
constexpr size_t kCount = std::size(kSites);
constexpr uint64_t kClock = 0x7FFE0008;  // KUSER_SHARED_DATA InterruptTime, 100 ns units, readable by any thread
constexpr uint64_t kSecond = 10000000;
constexpr uint64_t kStubSize = 0x40, kFirst = 0x40;  // the deadline is at the page's start, the stubs after it

uint64_t g_base = 0;
uint8_t* g_page = nullptr;  // never freed (see top)
int g_state = 0;            // 0 not checked, 1 usable, -1 not usable
bool g_engaged = false;

bool peek(uint64_t p, void* out, size_t n) {
    __try {
        memcpy(out, reinterpret_cast<const void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint64_t clockNow() { return *reinterpret_cast<const volatile uint64_t*>(kClock); }

// Where the call at `site` goes now; 0 if it isn't a call.
uint64_t callTarget(uint64_t site) {
    uint8_t op = 0;
    int32_t rel = 0;
    if (!peek(site, &op, 1) || op != 0xE8 || !peek(site + 1, &rel, 4)) return 0;
    return site + 5 + uint64_t(int64_t(rel));
}

bool setCall(uint64_t site, uint64_t to) {
    const int64_t rel = int64_t(to) - int64_t(site + 5);
    if (rel < INT32_MIN || rel > INT32_MAX) return false;
    void* at = reinterpret_cast<void*>(site + 1);
    DWORD old = 0;
    if (!VirtualProtect(at, 4, PAGE_EXECUTE_READWRITE, &old)) return false;
    bool ok = true;
    __try {
        *static_cast<volatile int32_t*>(at) = int32_t(rel);  // one 4-byte store: a game thread sees old or new
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    DWORD tmp = 0;
    VirtualProtect(at, 4, old, &tmp);
    FlushInstructionCache(GetCurrentProcess(), at, 4);
    return ok;
}

// A page within +-2 GB of the game's code, so a rel32 call reaches it.
uint8_t* allocNear(uint64_t at) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const uint64_t gran = si.dwAllocationGranularity ? si.dwAllocationGranularity : 0x10000;
    for (uint64_t d = gran; d < 0x7FF00000ull; d += gran)
        for (int up = 0; up < 2; ++up) {
            if (!up && at < d + gran) continue;
            const uint64_t a = (up ? at + d : at - d) & ~(gran - 1);
            MEMORY_BASIC_INFORMATION mi;
            if (!VirtualQuery(reinterpret_cast<void*>(a), &mi, sizeof mi) || mi.State != MEM_FREE) continue;
            if (void* p = VirtualAlloc(reinterpret_cast<void*>(a), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
                return static_cast<uint8_t*>(p);
        }
    return nullptr;
}

uint64_t stubAt(size_t i) { return reinterpret_cast<uint64_t>(g_page) + kFirst + i * kStubSize; }

//   mov rax, [kClock] ; cmp rax, [deadline] ; jae go ; <zero the value> ; go: jmp [rip+0] ; dq the real function
void writeStub(size_t i) {
    uint8_t c[64];
    size_t n = 0;
    auto put = [&](std::initializer_list<uint8_t> b) { for (uint8_t x : b) c[n++] = x; };
    auto put64 = [&](uint64_t v) { memcpy(c + n, &v, 8); n += 8; };
    const uint64_t at = stubAt(i);
    put({0x48, 0xA1});
    put64(kClock);
    put({0x48, 0x3B, 0x05});
    const int32_t disp = int32_t(int64_t(reinterpret_cast<uint64_t>(g_page)) - int64_t(at + n + 4));
    memcpy(c + n, &disp, 4);
    n += 4;
    switch (kSites[i].kind) {
    case Button: put({0x73, 0x03, 0x45, 0x31, 0xC0}); break;                           // xor r8d, r8d
    case Trigger: put({0x73, 0x04, 0xC5, 0xE8, 0x57, 0xD2}); break;                    // vxorps xmm2, xmm2, xmm2
    case Stick: put({0x73, 0x08, 0xC5, 0xF0, 0x57, 0xC9, 0xC5, 0xE8, 0x57, 0xD2}); break;  // xmm1, xmm2
    }
    put({0xFF, 0x25, 0, 0, 0, 0});
    put64(g_base + kSites[i].fn);
    memcpy(reinterpret_cast<void*>(at), c, n);
}

void setDeadline(uint64_t v) { *reinterpret_cast<volatile uint64_t*>(g_page) = v; }

bool check() {
    if (g_state) return g_state > 0;
    g_state = -1;
    g_base = reinterpret_cast<uint64_t>(getGameBase());
    uint32_t pe = 0, stamp = 0, size = 0;
    if (!g_base || !peek(g_base + 0x3C, &pe, 4) || pe < 0x40 || pe > 0x1000 || !peek(g_base + pe + 8, &stamp, 4) ||
        !peek(g_base + pe + 0x18 + 0x38, &size, 4) || stamp != KEROSENE_GAME_BUILD || size != kImageSize) {
        util::log("padgate: off: needs game build 1.0.2.1; the game keeps the pad while the menu is open");
        return false;
    }
    for (const auto& s : kSites)
        if (callTarget(g_base + s.site) != g_base + s.fn) {
            util::log("padgate: off: the game's pad update at RVA %08X isn't as expected (another mod?); the game keeps "
                      "the pad while the menu is open", uint32_t(s.site));
            return false;
        }
    g_state = 1;
    return true;
}
#endif
}  // namespace

void hold() {
#if defined(_WIN32) && defined(_MSC_VER)
    if (g_engaged) {
        setDeadline(clockNow() + 3 * kSecond);
        return;
    }
    if (!check()) return;
    if (!g_page) {
        g_page = allocNear(g_base + kSites[0].site);
        if (!g_page) {
            g_state = -1;
            util::log("padgate: off: no memory near the game's code for the gate");
            return;
        }
        for (size_t i = 0; i < kCount; ++i) writeStub(i);
        FlushInstructionCache(GetCurrentProcess(), g_page, 0x1000);
    }
    setDeadline(clockNow() + 3 * kSecond);
    for (size_t i = 0; i < kCount; ++i)
        if (callTarget(g_base + kSites[i].site) == g_base + kSites[i].fn) setCall(g_base + kSites[i].site, stubAt(i));
    g_engaged = true;
#endif
}

void release() {
#if defined(_WIN32) && defined(_MSC_VER)
    if (!g_engaged) return;
    g_engaged = false;
    setDeadline(0);
    for (size_t i = 0; i < kCount; ++i)
        if (callTarget(g_base + kSites[i].site) == stubAt(i)) setCall(g_base + kSites[i].site, g_base + kSites[i].fn);
#endif
}
}  // namespace padgate
