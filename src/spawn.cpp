// Kerosene - entity creation that works when ViceHook's spawn* calls can't.
//
// GTA VI creates entities through async natives that need a token for the *calling script program's*
// create-task type (vicehook/docs/SPAWNING.md). ViceHook finds that program through the game's TLS
// block at gs:[0x58][16]. On VIctory builds where the game's TLS slot is a different one, ViceHook finds no
// program and every spawnVehicle / spawnPed fails with "no ... task type in this script program".
// Seen in game on 2026-12-02: slot 16 had no script context, slot 33 had the context, a program with
// 4 type ranges, and the vehicle / ped / object task types (tokens 32118 / 30611 / 30751).
//
// So Kerosene finds the slot itself: the TLS slot whose block has a script context at +0x1478 whose vtable
// and fn[4] lie in the game image, and whose fn[4] returns a program with type ranges. Everything after
// that is ViceHook's own sequence (spawn.cpp): token lookup, create native, pin the task with the engine's
// strong-handle helper, wait for status 5, read the entity at +0x28, release the pin. Addresses are for
// build 1.0.2.1 (the only build ViceHook supports).
#include "kerosene.h"

#ifdef _WIN32
#include <intrin.h>
#endif

namespace vspawn {
namespace {
constexpr uint32_t kBuild = 1794606036u;
constexpr uint64_t kPinRva = 0x381A110, kUnpinRva = 0x205D410;
constexpr uint64_t kVehicleTask = 0xB160382E3F59FF92ull, kPedTask = 0x50C400F33D4A0D55ull;
constexpr uint64_t kOutfitTask = 0xFB5F29C7C0D2C90Full;
constexpr uint64_t kCreateVehicle = 0xE964952958DEF7B3ull, kCreatePed = 0x84FAC91ED5FE7B56ull;
constexpr int kMaxFrames = 300;
constexpr int kGiveFrames = 90;  // an item give reports back within a few frames

uint64_t g_imgLo = 0, g_imgHi = 0;
int g_slot = -1;
struct OutfitPin {
    uint64_t holder[4] = {};
    int slot = -1;
    uint64_t heap = 0, program = 0;
};
OutfitPin g_pendingOutfit;

bool readable(uint64_t p, size_t n) {
    if (p < 0x10000 || p + n < p) return false;
    MEMORY_BASIC_INFORMATION mi;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000) {
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    }
    return true;
}
uint64_t rd64(uint64_t p) { return readable(p, 8) ? *reinterpret_cast<uint64_t*>(p) : 0; }
uint32_t rd32(uint64_t p) { return readable(p, 4) ? *reinterpret_cast<uint32_t*>(p) : 0; }

bool imageRange() {
    if (g_imgHi) return true;
    uint64_t base = reinterpret_cast<uint64_t>(getGameBase());
    if (!readable(base, 0x400)) return false;
    uint32_t pe = rd32(base + 0x3C);
    uint32_t size = rd32(base + pe + 0x18 + 0x38);  // OptionalHeader.SizeOfImage
    if (!size) return false;
    g_imgLo = base;
    g_imgHi = base + size;
    return true;
}
bool inImage(uint64_t p) { return p >= g_imgLo && p < g_imgHi; }

// The game's TLS block for this OS thread (fibers can move between OS threads at WAIT: call each time).
#ifdef _WIN32
uint64_t blockAt(int slot) { return rd64(__readgsqword(0x58) + uint64_t(slot) * 8); }
#else
uint64_t blockAt(int) { return 0; }  // simulator: no game TLS, so creation falls back to ViceHook's calls
#endif

// The script program the task builder would use, through slot `slot`; 0 if that slot isn't the game's.
uint64_t programVia(int slot) {
    uint64_t blk = blockAt(slot);
    uint64_t ctx = blk ? rd64(blk + 0x1478) : 0;
    uint64_t vt = ctx && readable(ctx, 8) ? rd64(ctx) : 0;
    uint64_t f4 = vt && inImage(vt) ? rd64(vt + 0x20) : 0;
    if (!f4 || !inImage(f4)) return 0;
    uint64_t prog = reinterpret_cast<uint64_t (*)(uint64_t)>(f4)(ctx);
    uint32_t count = prog ? rd32(prog + 0x144) : 0;
    return (count > 0 && count <= 64 && readable(rd64(prog + 0x148), 24)) ? prog : 0;
}

uint64_t currentProgram() {
    if (!imageRange()) return 0;
    if (g_slot >= 0) {
        if (uint64_t p = programVia(g_slot)) return p;
    }
    for (int k = 0; k < 128; ++k) {
        if (uint64_t p = programVia(k)) {
            if (k != g_slot) util::log("spawn: the game's TLS slot is %d (ViceHook assumes 16)", k);
            g_slot = k;
            return p;
        }
    }
    return 0;
}

uint32_t tokenFor(uint64_t prog, uint64_t typeHash) {
    static uint64_t cProg = 0, cHash = 0;
    static uint32_t cTok = 0;
    if (prog == cProg && typeHash == cHash) return cTok;
    uint64_t tab = rd64(prog + 0x148);
    uint32_t count = rd32(prog + 0x144);
    for (uint32_t i = 0; i < count && i < 64; ++i) {
        uint64_t e = tab + i * 24ull;
        if (!readable(e, 24)) break;
        uint64_t recs = rd64(rd64(e) + 0x30);
        uint32_t base = rd32(e + 0x10), end = rd32(e + 0x14);
        if (!recs || end <= base || end - base > 200000) continue;
        for (uint32_t first = base; first < end; first += 1024) {
            uint32_t n = std::min<uint32_t>(1024, end - first);
            uint64_t blk = recs + uint64_t(first - base) * 136;
            if (!readable(blk, size_t(n) * 136)) break;
            for (uint32_t t = 0; t < n; ++t)
                if (*reinterpret_cast<uint64_t*>(blk + uint64_t(t) * 136 + 0x10) == typeHash) {
                    cProg = prog, cHash = typeHash, cTok = first + t;
                    return cTok;
                }
        }
    }
    return 0;
}

// Where a strong handle's object is now (the GC moves objects): heap context [block + 0x1470],
// slots at +0x1610, stride at +0x161C, each slot `object | 1 << 56`.
uint64_t heapAt(int slot) {
    const uint64_t blk = blockAt(slot);
    return blk ? rd64(blk + 0x1470) : 0;
}

uint64_t resolveStrong(uint32_t handle, uint64_t heap) {
    if (!heap) return 0;
    uint64_t slots = rd64(heap + 0x1610);
    uint32_t stride = rd32(heap + 0x161C);
    if (!slots || !stride) return 0;
    return rd64(slots + uint64_t((handle >> 4) & 0xFFFFFF) * stride) & 0x00FFFFFFFFFFFFFFull;
}

bool finish(uint64_t task, Entity* out, const char* what, std::string* why) {
    *out = Entity{};
    if (!readable(task, 0x40)) { *why = "the create native returned no task"; return false; }
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kPinRva)(holder, reinterpret_cast<void*>(task));
    uint32_t handle = uint32_t(holder[0]);
    if (!handle) { *why = "couldn't hold the task (pin gave no handle)"; return false; }
    for (int frame = 0; frame < kMaxFrames; ++frame) {
        uint64_t at = resolveStrong(handle, heapAt(g_slot));
        if (at && readable(at, 0x40)) {
            const uint64_t* q = reinterpret_cast<const uint64_t*>(at);
            if (((q[2] >> 16) & 0xFF) == 5) {
                uint64_t err = q[4], a = q[5], b = q[6];
                reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(holder, nullptr);  // only once done
                if (err) { *why = "the game refused it"; return false; }
                out->a = a;
                out->b = b;
                if (!out->valid()) { *why = "the task finished with no entity"; return false; }
                return true;
            }
        }
        WAIT(0);
    }
    // A running task must not be released (that corrupted the heap in ViceHook's tests): leave it pinned.
    *why = util::fmt("not done after %d frames", kMaxFrames);
    util::log("spawn: %s still running after %d frames (left pinned)", what, kMaxFrames);
    return false;
}

bool ready(std::string* why) {
    if (getGameVersion() != kBuild) { *why = "only build 1.0.2.1 is known"; return false; }
    if (!imageRange()) { *why = "game image not found"; return false; }
    return true;
}

uint32_t outfitToken(std::string* why) {
    if (!ready(why)) return 0;
    if (g_pendingOutfit.heap) { *why = "an earlier outfit request is still running"; return 0; }
    uint64_t lastProgram = 0;
    // The active script can change between frames. Use the token from the program that runs the request.
    for (int attempt = 0; attempt < 100; ++attempt) {
        const uint64_t program = currentProgram();
        if (program != lastProgram && heapAt(g_slot)) {
            lastProgram = program;
            if (const uint32_t token = tokenFor(program, kOutfitTask)) return token;
        }
        WAIT(50);
    }
    *why = "no active script program had the outfit task type";
    return 0;
}

bool finishOutfit(OutfitPin& pin, Entity* item) {
    // The handle is meaningful only in the script context that requested it.
    if (heapAt(pin.slot) != pin.heap || programVia(pin.slot) != pin.program) return false;
    const uint64_t at = resolveStrong(uint32_t(pin.holder[0]), pin.heap);
    if (!readable(at, 0x38)) return false;
    const auto* q = reinterpret_cast<const uint64_t*>(at);
    if (((q[2] >> 16) & 0xFF) != 5) return false;
    if (!q[4] && uint32_t(q[5])) *item = Entity{q[5], q[6]};
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(pin.holder, nullptr);
    pin = OutfitPin{};
    return true;
}

bool equipOutfitTask(const Ped& ped, Any task, bool playerClothing, std::string* why) {
    if (!readable(task, 0x40)) { *why = "the outfit request returned no task"; return false; }
    OutfitPin pin;
    pin.slot = g_slot;
    pin.heap = heapAt(pin.slot);
    pin.program = programVia(pin.slot);
    if (!pin.heap || !pin.program) { *why = "outfit script context is unavailable"; return false; }
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kPinRva)(pin.holder, reinterpret_cast<void*>(task));
    if (!uint32_t(pin.holder[0])) { *why = "couldn't hold the outfit task"; return false; }
    Entity item;
    for (int frame = 0; frame < kMaxFrames && !finishOutfit(pin, &item); ++frame) WAIT(0);
    if (pin.heap) {
        // Keep one running task pinned until its owning context can report completion.
        g_pendingOutfit = pin;
        *why = "the outfit request timed out";
        return false;
    }
    if (!item.valid()) { *why = "the game returned no outfit item"; return false; }
    const bool canEquip = game::exists(ped) && (!playerClothing || game::me() == ped);
    const bool applied = canEquip && vh::invoke<bool>(0x33E80177B03DA5B6ull, ped, item, playerClothing);
    vh::invoke<void>(0x73D9CF64D8561193ull, item);
    if (!applied) *why = "the game did not apply the outfit";
    return applied;
}
}  // namespace

void reapOutfit() {
    if (!g_pendingOutfit.heap) return;
    Entity item;
    if (finishOutfit(g_pendingOutfit, &item) && item.valid()) vh::invoke<void>(0x73D9CF64D8561193ull, item);
}

bool vehicle(uint64_t key, Vector3 pos, float heading, Vehicle* out, std::string* why) {
    std::string w;
    if (!why) why = &w;
    if (!ready(why)) return false;
    uint64_t prog = currentProgram();
    if (!prog) { *why = "no script program found on any TLS slot"; return false; }
    uint32_t token = tokenFor(prog, kVehicleTask);
    if (!token) { *why = "this script program has no vehicle task type"; return false; }
    // ViceHook's block (spawn.cpp): model +0x00, -1 at +0x1C, position +0x20, heading +0x30, flags 0x10100 +0x38,
    // -1.0f at +0x54, then the cancel token (0) and the type token.
    uint64_t cells[14] = {key, 0, 0, 0xFFFFFFFF00000000ull};
    memcpy(&cells[4], &pos, 12);
    memcpy(&cells[6], &heading, 4);
    cells[7] = 0x10100;
    cells[10] = 0xBF80000000000000ull;
    cells[13] = token;
    nativeInit(kCreateVehicle);
    for (uint64_t c : cells) nativePush64(c);
    uint64_t task = nativeCall()[0];
    return finish(task, out, "vehicle", why);
}

bool ped(uint64_t key, Vector3 pos, float heading, Ped* out, std::string* why) {
    std::string w;
    if (!why) why = &w;
    if (!ready(why)) return false;
    uint64_t prog = currentProgram();
    if (!prog) { *why = "no script program found on any TLS slot"; return false; }
    uint32_t token = tokenFor(prog, kPedTask);
    if (!token) { *why = "this script program has no ped task type"; return false; }
    // The game's own calls: model, position, heading, true, false, true, (unread), per-call u64 (0 works),
    // -15793149, true, two cells {0, managed object} (0, 0 work), type token.
    uint64_t cells[14] = {key, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, token};
    memcpy(&cells[1], &pos, 16);
    memcpy(&cells[3], &heading, 4);
    nativeInit(kCreatePed);
    for (uint64_t c : cells) nativePush64(c);
    uint64_t task = nativeCall()[0];
    return finish(task, out, "ped", why);
}

bool applyOutfit(const Ped& ped, uint32_t outfit, std::string* why) {
    const uint32_t token = outfitToken(why);
    if (!token) return false;
    if (!game::exists(ped)) { *why = "the spawned ped is gone"; return false; }

    // Request the outfit for the new ped, wait for its inventory reference, then equip and release it.
    const Any task = PLAYER::_0x0D705C30D6E46F42(ped, outfit, 0, token);
    return equipOutfitTask(ped, task, false, why);
}

engine::clothing::RestoreResult restorePlayerClothing(const Ped& ped, uint32_t kit, uint32_t variant, std::string* why) {
    using Result = engine::clothing::RestoreResult;
    const uint32_t token = outfitToken(why);
    if (!token) return Result::Unavailable;
    if (game::me() != ped || !game::exists(ped)) {
        *why = "the player character changed";
        return Result::Unavailable;
    }
    const Any task = PLAYER::_0xAAB1DA038E5C18C0(ped, kit, variant, 0, token);
    return equipOutfitTask(ped, task, true, why) ? Result::Applied : Result::Failed;
}

// Give an inventory item (weapons are items for the story characters, whose inventory is persistent):
// VI_GIVE_ITEM_TO_PED_ASYNC (ped, 48-byte item block, cancel token, type token) -> task. The block is the one the
// scripts fill (ScriptHook VI's notes): +0x10 item hash, +0x18 count | -1 << 32, +0x24 reason "DEFAULT", +0x28 1.
bool giveItemRaw(const Ped& p, uint32_t item, uint64_t c3, uint64_t c4, uint64_t c5, std::string* why);
bool giveItem(const Ped& p, uint32_t item, int count, std::string* why) {
    return giveItemRaw(p, item, uint64_t(uint32_t(count)) | (0xFFFFFFFFull << 32), 0xE4DF46D5ull << 32, 1, why);
}
bool giveItemRaw(const Ped& p, uint32_t item, uint64_t c3, uint64_t c4, uint64_t c5, std::string* why) {
    std::string w;
    if (!why) why = &w;
    if (!ready(why)) return false;
    uint64_t prog = currentProgram();
    if (!prog) { *why = "no script program found on any TLS slot"; return false; }
    uint32_t token = tokenFor(prog, kVehicleTask);
    if (!token) { *why = "no task type for the report"; return false; }
    uint64_t b[6] = {0, 0, item, c3, c4, c5};
    nativeInit(0xF6B90B9A3B4F8493ull);
    nativePush64(p.a);
    nativePush64(p.b);
    for (uint64_t c : b) nativePush64(c);
    nativePush64(0);
    nativePush64(token);
    uint64_t task = nativeCall()[0];
    if (!readable(task, 0x40)) { *why = "no task came back"; return false; }
    uint64_t holder[4] = {};
    reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kPinRva)(holder, reinterpret_cast<void*>(task));
    if (!uint32_t(holder[0])) return true;
    for (int frame = 0; frame < kGiveFrames; ++frame) {
        uint64_t at = resolveStrong(uint32_t(holder[0]), heapAt(g_slot));
        uint32_t st = at && readable(at, 0x40) ? uint32_t((reinterpret_cast<const uint64_t*>(at)[2] >> 16) & 0xFF) : 0;
        if (frame < 2) util::log("give item %08X: frame %d status %u", item, frame, st);
        if (st >= 5) {
            reinterpret_cast<void (*)(void*, void*)>(g_imgLo + kUnpinRva)(holder, nullptr);
            if (st != 5) *why = util::fmt("status %u", st);
            return st == 5;
        }
        WAIT(0);
    }
    *why = "still running";
    return true;
}

int slot() { return g_slot; }

}  // namespace vspawn
