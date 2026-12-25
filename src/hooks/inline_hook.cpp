// Kerosene - a jump in front of a function of the game's whose first instructions ViceHook's hookInstall can't move (AVX
// and BMI ones: its MinHook doesn't know them). They are measured with Zydis, which build.bat already has for Drivetrain &
// Sound; only whole instructions that don't depend on where they are get moved. In a file of its own for Zydis's header
// (build.bat). Script thread.
//
// A hook: the function's first five bytes become E9 rel32 to a slot in a page near the game, never freed (a thread may
// still be in it when Kerosene goes):
//   +0x00 jmp [rip+2]; int3; int3; +0x08 the detour      +0x10 the moved instructions, then jmp [rip], the rest of it
#include <windows.h>
#include <tlhelp32.h>

#include <cstdint>
#include <cstring>
#include <initializer_list>

#include <Zydis.h>

namespace inlinehook {
namespace {
constexpr int kMax = 8;
constexpr size_t kSlot = 64, kJump = 5, kMostMoved = 20;
struct Hook {
    BYTE* at;
    const BYTE* was;  // what was there when the moved instructions were copied
    size_t moved;
};
int g_count = 0;
BYTE* g_page = nullptr;

bool reaches(const BYTE* from, const BYTE* to) {
    const int64_t rel = to - (from + kJump);
    return rel >= INT32_MIN && rel <= INT32_MAX;
}
// A page a rel32 jump reaches from `at` and from anywhere 256 MB around it (the game's image is 185 MB).
BYTE* pageNear(const BYTE* at) {
    constexpr uintptr_t kStep = 0x10000, kReach = 0x70000000;
    const uintptr_t mid = reinterpret_cast<uintptr_t>(at) & ~(kStep - 1);
    for (uintptr_t d = kStep; d < kReach; d += kStep)
        for (const uintptr_t p : {mid + d, mid > d + kStep ? mid - d : 0})
            if (p)
                if (void* m = VirtualAlloc(reinterpret_cast<void*>(p), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
                    return static_cast<BYTE*>(m);
    return nullptr;
}
// How many bytes of whole instructions cover the jump; 0 and why: they can't be moved.
size_t measure(const BYTE* at, const char** why) {
    ZydisDecoder decoder;
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);
    size_t n = 0;
    while (n < kJump) {
        ZydisDecodedInstruction ix;
        if (!ZYAN_SUCCESS(ZydisDecoderDecodeInstruction(&decoder, nullptr, at + n, ZYDIS_MAX_INSTRUCTION_LENGTH, &ix))) {
            *why = "an unknown instruction";
            return 0;
        }
        if ((ix.attributes & ZYDIS_ATTRIB_IS_RELATIVE) || ix.meta.branch_type != ZYDIS_BRANCH_TYPE_NONE ||
            ix.meta.category == ZYDIS_CATEGORY_RET || ix.mnemonic == ZYDIS_MNEMONIC_INT3) {
            *why = "a jump, or an address of its own, in its first bytes";
            return 0;
        }
        n += ix.length;
    }
    return n <= kMostMoved ? n : 0;
}
// Has this thread ended for certain? A wait that fails proves nothing: it may be running.
bool ended(HANDLE t) { return WaitForSingleObject(t, 0) == WAIT_OBJECT_0; }
// Writes eight bytes of code in one store while every other thread is held, and only if each is known to stand outside the
// moved instructions. Nothing in the held part allocates or takes a lock. 1 done, 0 a thread in the way or one that
// couldn't be looked at (nothing written), -1 can't, -2 the function isn't as it was any more: some other mod's now.
int heldWrite(const Hook& h, const BYTE* bytes) {
    static HANDLE threads[1024];
    static bool held[1024];
    int count = 0, result = 1;
    const DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return -1;
    THREADENTRY32 te{};
    te.dwSize = sizeof(te);
    BOOL more = Thread32First(snap, &te);
    for (; more && result == 1; more = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == me) continue;
        if (count == 1024) {
            result = 0;
        } else if (const HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | SYNCHRONIZE, FALSE, te.th32ThreadID)) {
            threads[count++] = t;
        } else if (GetLastError() != ERROR_INVALID_PARAMETER) {  // that one: no such thread any more
            result = 0;
        }
    }
    if (result == 1 && GetLastError() != ERROR_NO_MORE_FILES) result = 0;  // the list broke off
    CloseHandle(snap);
    DWORD old = 0, tmp = 0;
    if (result == 1 && !VirtualProtect(h.at, 8, PAGE_EXECUTE_READWRITE, &old)) result = -1;
    if (result == 1) {
        LONG64 value, was;
        std::memcpy(&value, bytes, 8);
        std::memcpy(&was, h.was, 8);
        for (int i = 0; i < count; ++i) held[i] = SuspendThread(threads[i]) != DWORD(-1);
        for (int i = 0; i < count && result == 1; ++i) {
            CONTEXT c;
            c.ContextFlags = CONTEXT_CONTROL;
            if (!held[i] || !GetThreadContext(threads[i], &c)) {
                if (!ended(threads[i])) result = 0;
            } else if (c.Rip > DWORD64(h.at) && c.Rip < DWORD64(h.at) + h.moved) {
                result = 0;
            }
        }
        if (result == 1 && (std::memcmp(h.at, h.was, h.moved) ||
                            InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(h.at), value, was) != was))
            result = -2;
        for (int i = 0; i < count; ++i)
            if (held[i]) ResumeThread(threads[i]);
        VirtualProtect(h.at, 8, old, &tmp);
        FlushInstructionCache(GetCurrentProcess(), h.at, 8);
    }
    for (int i = 0; i < count; ++i) CloseHandle(threads[i]);
    return result;
}
int write(const Hook& h, const BYTE* bytes) {
    for (int tries = 0; tries < 20; ++tries) {
        const int r = heldWrite(h, bytes);
        if (r) return r;
        Sleep(1);
    }
    return 0;
}
}  // namespace

// The detour in front of the function at `target`; *original calls it as it was. Null, or why not. It stays for good, so the
// detour is never in this DLL. `expected` (`size` bytes, 0: any): what the function has to begin with.
const char* add(void* target, void* detour, void** original, const void* expected, size_t size) {
    BYTE* at = static_cast<BYTE*>(target);
    if (g_count == kMax || (reinterpret_cast<uintptr_t>(at) & 7)) return "no room for it";
    const char* why = "its code can't be moved";
    // From here on it's this copy that counts: nothing is written once the function no longer matches it.
    BYTE was[24];
    static_assert(sizeof(was) >= kMostMoved && sizeof(was) >= kJump - 1 + ZYDIS_MAX_INSTRUCTION_LENGTH, "measure and the move read this much");
    std::memcpy(was, at, sizeof(was));
    if (size > sizeof(was) || std::memcmp(was, expected, size)) return "another mod has changed it";
    const size_t moved = measure(was, &why);
    if (!moved) return why;
    if (!g_page) g_page = pageNear(at);
    BYTE* slot = g_page ? g_page + kSlot * g_count : nullptr;
    if (!slot || !reaches(at, slot)) return "no memory near the game";
    const BYTE toDetour[8] = {0xFF, 0x25, 0x02, 0, 0, 0, 0xCC, 0xCC}, toRest[6] = {0xFF, 0x25, 0, 0, 0, 0};
    const BYTE* rest = at + moved;
    std::memcpy(slot, toDetour, 8);
    std::memcpy(slot + 8, &detour, 8);
    std::memcpy(slot + 16, was, moved);
    std::memcpy(slot + 16 + moved, toRest, 6);
    std::memcpy(slot + 22 + moved, &rest, 8);
    FlushInstructionCache(GetCurrentProcess(), slot, kSlot);
    BYTE want[8];
    std::memcpy(want, was, 8);
    const int32_t rel = int32_t(slot - (at + kJump));
    want[0] = 0xE9;
    std::memcpy(want + 1, &rel, 4);
    *original = slot + 16;  // before the first call can come through
    const int r = write(Hook{at, was, moved}, want);
    if (r <= 0) return r == -2 ? "another mod has changed it" : "the game's code couldn't be changed";
    ++g_count;
    return nullptr;
}

// The detour of a hook like these at `target` (this copy's or another's), or null.
void* detourAt(const void* target) {
    const auto readable = [](const BYTE* p, size_t n) {
        MEMORY_BASIC_INFORMATION m{};
        return VirtualQuery(p, &m, sizeof(m)) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
               p + n <= static_cast<const BYTE*>(m.BaseAddress) + m.RegionSize;
    };
    const BYTE* at = static_cast<const BYTE*>(target);
    if (!readable(at, kJump) || at[0] != 0xE9) return nullptr;
    int32_t rel;
    std::memcpy(&rel, at + 1, 4);
    const BYTE* slot = at + kJump + rel;
    static const BYTE kToDetour[8] = {0xFF, 0x25, 0x02, 0, 0, 0, 0xCC, 0xCC};
    if (!readable(slot, 16) || std::memcmp(slot, kToDetour, 8)) return nullptr;
    void* detour;
    std::memcpy(&detour, slot + 8, 8);
    return detour;
}
}  // namespace inlinehook
