// ViceHook adapter for the ped's live clothing kits.
#include "kerosene.h"
#include "builds/builds.h"

namespace engine::clothing {
namespace {
constexpr uint64_t kRemoveKit = 0xD91AA37E72B91618ull;

#if defined(_WIN32) && defined(_MSC_VER)
constexpr size_t kMaxKits = 256;

bool executable(uintptr_t addr) {
    MEMORY_BASIC_INFORMATION info{};
    return VirtualQuery(reinterpret_cast<const void*>(addr), &info, sizeof(info)) && info.State == MEM_COMMIT &&
           !(info.Protect & PAGE_GUARD) && (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

// Each chunk contains a small array of entries with pointers to the kit and variant.
bool readKits(uintptr_t base, const builds::PedClothingLayout& layout, const Ped& ped, Kit* kits, size_t* size) {
    using Resolve = uintptr_t (*)(const Entity*);
    using Lookup = uintptr_t (*)(uint64_t, uint64_t);
    alignas(16) const Entity ref = ped;
    *size = 0;
    __try {
        const uintptr_t entity = reinterpret_cast<Resolve>(base + layout.resolvePed)(&ref);
        if (!entity) return false;
        const uint32_t ecs = *reinterpret_cast<const uint32_t*>(entity + layout.ecsHandle);
        const uintptr_t appearance = reinterpret_cast<Lookup>(base + layout.appearance)(ecs, 0);
        if (!appearance) return false;
        const int count = *reinterpret_cast<const int*>(appearance + layout.count);
        if (count < 0 || size_t(count) > kMaxKits) return false;
        const auto* chunks = reinterpret_cast<const uintptr_t*>(appearance + layout.chunks);
        const auto definition = reinterpret_cast<Lookup>(base + layout.kitDefinition);
        for (uint32_t i = 0; i < uint32_t(count); ++i) {
            const uintptr_t chunk = chunks[i / layout.kitsPerChunk];
            if (!chunk) continue;
            const auto offset = (i % layout.kitsPerChunk) * layout.kitStride + layout.kitPointer;
            const auto* entry = *reinterpret_cast<const Kit* const*>(chunk + offset);
            if (!entry) continue;
            const Kit kit = *entry;
            if (!kit.id) continue;
            const uintptr_t item = definition(0, kit.id);
            if (!item) continue;
            const uint32_t type = *reinterpret_cast<const uint32_t*>(item + layout.kitType);
            const uint32_t inventoryItem = *reinterpret_cast<const uint32_t*>(item + layout.inventoryItem);
            if (inventoryItem && type != layout.bodyPartType) kits[(*size)++] = kit;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#endif
}  // namespace

bool supported(bool removing) {
    return build::known() && game::nativeOk(0xAAB1DA038E5C18C0ull) && game::nativeOk(0x33E80177B03DA5B6ull) &&
           game::nativeOk(0x73D9CF64D8561193ull) && (!removing || game::nativeOk(kRemoveKit));
}

bool worn(Handle ped, std::vector<Kit>& kits) {
#if defined(_WIN32) && defined(_MSC_VER)
    const uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    const auto& table = builds::find(build::id(), nullptr);
    const auto& layout = table.clothing;
    if (table.build != build::id() || !base || !layout.resolvePed || !layout.kitsPerChunk ||
        !executable(base + layout.resolvePed) || !executable(base + layout.appearance) ||
        !executable(base + layout.kitDefinition)) return false;
    Kit found[kMaxKits];
    size_t size = 0;
    if (!readKits(base, layout, toEntity(ped), found, &size)) return false;
    kits.assign(found, found + size);
    return true;
#else
    (void)ped;
    (void)kits;
    return false;
#endif
}

void remove(Handle ped, uint32_t kit) { vh::invoke<void>(kRemoveKit, toEntity(ped), kit); }

RestoreResult restore(Handle ped, Kit kit, std::string* why) {
    return vspawn::restorePlayerClothing(toEntity(ped), kit.id, kit.variant, why);
}
}  // namespace engine::clothing
