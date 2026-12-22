// Kerosene - calls into the story script's VM: see story_vm.h. Moved out of native_wardrobe.cpp (Solilord's #206)
// so Make It My Personal Vehicle can use the same calls.
#include "kerosene.h"

#if defined(_WIN32) && defined(_MSC_VER)
#include "story_vm.h"

#include <algorithm>
#include <array>
#include <intrin.h>

namespace storyVm {
namespace {
bool g_uncertain = false;
using ScriptCall = void (*)(void*, FunctionRef*, uint32_t, const uint64_t*, uint64_t*, uint32_t);
}  // namespace

uintptr_t importProgram(uintptr_t root, uint32_t name) {
    if (read<uint32_t>(root + 0x10) == name) return root;
    const auto table = read<uintptr_t>(root + 0x148);
    const auto count = read<uint32_t>(root + 0x144);
    if (!table || count > 512) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto entry = table + 24ull * i;
        if (read<uint32_t>(entry + 8) != name) continue;
        const auto program = read<uintptr_t>(entry);
        if (read<uint32_t>(program + 0x10) == name) return program;
    }
    return 0;
}

Context current() {
    const auto slots = __readgsqword(0x58);
    if (!slots) return {};
    for (unsigned i = 0; i < 128; ++i) {
        const auto block = read<uintptr_t>(slots + i * sizeof(uintptr_t));
        if (!block) continue;
        const auto thread = read<uintptr_t>(block + 0x1478);
        if (!thread) continue;
        const auto root = read<uintptr_t>(thread + 0x20);
        const auto shared = importProgram(root, kShared);
        if (!shared || read<uint32_t>(shared + 0x24) != 0x07AF8090 ||
            read<uint32_t>(shared + 0xF8) != 0x009D2547) continue;
        if (importProgram(root, 0x17CA1D94) && importProgram(root, 0x0E8E47D1)) return {thread, shared, root};
    }
    return {};
}

uintptr_t allocation(uintptr_t ptr) {
    MEMORY_BASIC_INFORMATION region{};
    return ptr && VirtualQuery(reinterpret_cast<const void*>(ptr), &region, sizeof(region))
           ? reinterpret_cast<uintptr_t>(region.AllocationBase) : 0;
}

uintptr_t typeRecord(uintptr_t program, uint32_t index, uint64_t hash) {
    if (!program) return 0;
    const auto table = read<uintptr_t>(program + 0x30);
    if (!table || read<uint32_t>(program + 0x28) <= index) return 0;
    const auto type = table + 0x88ull * index;
    return read<uint64_t>(type + 0x10) == hash && read<uint32_t>(type + 0x1C) == index &&
           read<uintptr_t>(type + 0x50) == program ? type : 0;
}

bool isType(uintptr_t object, uint32_t program, uint32_t index) {
    const auto type = uintptr_t(read<uint64_t>(object) & kObjectTypeMask);
    const auto owner = type ? read<uintptr_t>(type + 0x50) : 0;
    if (!owner || read<uint32_t>(owner + 0x10) != program || read<uint32_t>(owner + 0x28) <= index) return false;
    const auto table = read<uintptr_t>(owner + 0x30);
    return table && type == table + 0x88ull * index;
}

HeapScan findObjects(uintptr_t image, std::initializer_list<uintptr_t> types) {
    const auto oldHeap = allocation(read<uintptr_t>(image + 0xABCE1E8));
    const auto youngHeap = allocation(read<uintptr_t>(image + 0xABCE178));
    std::vector<uint64_t> block(32768);
    HeapScan found;
    size_t budget = 32 * 1024 * 1024;
    for (const auto heap : {oldHeap, youngHeap == oldHeap ? uintptr_t(0) : youngHeap}) {
        if (!heap) continue;
        MEMORY_BASIC_INFORMATION region{};
        auto cursor = heap;
        while (budget && VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof(region)) &&
               reinterpret_cast<uintptr_t>(region.AllocationBase) == heap) {
            const auto end = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
            if (end <= cursor) break;
            if (region.State == MEM_COMMIT && region.Protect == PAGE_READWRITE) {
                while (cursor < end && budget) {
                    const auto amount = (std::min)({end - cursor, budget, block.size() * sizeof(uint64_t)});
                    SIZE_T copied = 0;
                    if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(cursor),
                                          block.data(), amount, &copied)) {
                        for (size_t i = 0; i < copied / sizeof(uint64_t); ++i) {
                            const auto objectType = block[i] & kObjectTypeMask;
                            if (!objectType) continue;
                            for (const auto type : types)
                                if (objectType == type) found.objects.push_back(cursor + i * sizeof(uint64_t));
                        }
                    } else ++found.readFailures;
                    cursor += amount;
                    budget -= amount;
                }
            }
            cursor = end;
        }
    }
    found.complete = budget && !found.readFailures;
    return found;
}

bool supported(uintptr_t image) {
    constexpr std::array<uint8_t, 21> prefix{0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,
                                            0x48,0x83,0xEC,0x30,0x48,0x8B,0x41,0x08,0x48,0x89,0xCE};
    return image && getGameVersion() == kBuild && read<std::array<uint8_t, 21>>(image + kScriptCall) == prefix;
}

bool call(uintptr_t image, Context context, FunctionRef* function, uint32_t count, const uint64_t* arguments,
          uint32_t returns, uint64_t* result, const char* who) {
    if (g_uncertain) return false;
    auto* state = reinterpret_cast<uint8_t*>(context.thread + 0x10);
    volatile uint8_t previous = 0;
    volatile bool saved = false;
    __try {
        previous = *state;
        saved = true;
        *state = 1;
        reinterpret_cast<ScriptCall>(image + kScriptCall)(reinterpret_cast<void*>(context.thread), function, count,
                                                          arguments, result, returns);
        const bool returned = *state == 2;
        *state = previous;
        g_uncertain = !returned;
        return returned;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (saved) *state = previous;
        g_uncertain = true;
        util::log("%s: script VM call faulted", who);
        return false;
    }
}

bool uncertain() { return g_uncertain; }
}  // namespace storyVm
#endif
