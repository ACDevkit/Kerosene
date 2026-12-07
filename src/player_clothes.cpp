// Player clothing uses the appearance-kit layout documented by worldsmith by worldsmithh.
#include "kerosene.h"

namespace playerclothes {
namespace {
constexpr size_t kMaxKits = 256;
constexpr uint64_t kRemoveKit = 0xD91AA37E72B91618ull;

struct Kit {
    uint32_t id, variant;
    bool operator==(const Kit& other) const { return id == other.id && variant == other.variant; }
};

#if defined(_WIN32) && defined(_MSC_VER)
constexpr uintptr_t kEntityResolve = 0x007BA630;  // also used by the vehicle parts reader
constexpr uintptr_t kPedAppearance = 0x050A16E0;
constexpr uintptr_t kKitDefinition = 0x00065FB0;
constexpr uint32_t kBodyPart = 0xFCEF23E3u;

bool executable(uintptr_t addr) {
    MEMORY_BASIC_INFORMATION info{};
    return VirtualQuery(reinterpret_cast<const void*>(addr), &info, sizeof(info)) && info.State == MEM_COMMIT &&
           !(info.Protect & PAGE_GUARD) && (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

// The appearance component holds a count and inline chunk pointers. Each chunk has three kit slots.
// Read the current ped's appearance, which works for NPCs and story characters with no wardrobe lookup.
bool readKits(uintptr_t base, const Ped& ped, Kit* kits, size_t* size) {
    using Resolve = uintptr_t (*)(const Entity*);
    using Lookup = uintptr_t (*)(uint64_t, uint64_t);
    alignas(16) const Entity ref = ped;
    *size = 0;
    __try {
        const uintptr_t entity = reinterpret_cast<Resolve>(base + kEntityResolve)(&ref);
        if (!entity) return false;
        const uint32_t ecs = *reinterpret_cast<const uint32_t*>(entity + 0x9C);
        const uintptr_t appearance = reinterpret_cast<Lookup>(base + kPedAppearance)(ecs, 0);
        if (!appearance) return false;
        const int count = *reinterpret_cast<const int*>(appearance + 0x160);
        if (count < 0 || size_t(count) > kMaxKits) return false;
        const auto* chunks = reinterpret_cast<const uintptr_t*>(appearance + 0x168);
        const auto definition = reinterpret_cast<Lookup>(base + kKitDefinition);
        for (int i = 0; i < count; ++i) {
            const uintptr_t chunk = chunks[i / 3];
            if (!chunk) continue;
            const auto* entry = *reinterpret_cast<const Kit* const*>(chunk + (i % 3) * 40 + 8);
            if (!entry) continue;
            const Kit kit = *entry;
            if (!kit.id) continue;
            const uintptr_t item = definition(0, kit.id);
            if (!item) continue;
            const uint32_t type = *reinterpret_cast<const uint32_t*>(item + 0x1C);
            const uint32_t inventoryItem = *reinterpret_cast<const uint32_t*>(item + 0x24);
            if (inventoryItem && type != kBodyPart) kits[(*size)++] = kit;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool wornClothes(const Ped& ped, std::vector<Kit>& worn) {
    const uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    if (getGameVersion() != KEROSENE_GAME_BUILD || !base || !executable(base + kEntityResolve) ||
        !executable(base + kPedAppearance) || !executable(base + kKitDefinition)) return false;
    Kit kits[kMaxKits];
    size_t size = 0;
    if (!readKits(base, ped, kits, &size)) return false;
    worn.assign(kits, kits + size);
    return true;
}

std::string sessionId() {
    FILETIME start{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &start, &exit, &kernel, &user)) return {};
    return util::fmt("%08lX%08lX-%lu", start.dwHighDateTime, start.dwLowDateTime, GetCurrentProcessId());
}
#else
bool wornClothes(const Ped&, std::vector<Kit>&) { return false; }
std::string sessionId() { return {}; }
#endif

std::wstring backupPath() { return util::dataDir() + L"clothes_off.ini"; }

std::string pedKey(const Ped& ped, uint64_t model) {
    return util::fmt("%016llX-%016llX-%016llX", (unsigned long long)ped.a, (unsigned long long)ped.b, (unsigned long long)model);
}

bool readBackup(util::Ini& ini, const std::string& key, std::vector<Kit>& saved) {
    static const std::string session = sessionId();
    if (session.empty()) return false;
    ini.load(backupPath());
    if (ini.get("session") != session) {
        ini.kv.clear();
        ini.set("session", session);
    }
    for (const auto& piece : util::split(ini.get(key), ',')) {
        Kit kit{};
        char extra;
        if (sscanf(piece.c_str(), "%8x:%8x%c", &kit.id, &kit.variant, &extra) == 2 && kit.id)
            saved.push_back(kit);
    }
    return true;
}

bool writeBackup(util::Ini& ini, const std::string& key, const std::vector<Kit>& saved) {
    std::string text;
    for (const Kit& kit : saved) {
        if (!text.empty()) text += ',';
        text += util::fmt("%08X:%08X", kit.id, kit.variant);
    }
    ini.set(key, text);
    return ini.save(backupPath(), "# Kerosene clothing backups for the current game session\n");
}

bool stillPlaying(const Ped& ped, uint64_t model) {
    return ped == game::me() && game::exists(ped) && game::modelOf(ped) == model && !PED::IS_PED_DEAD_OR_DYING(ped, TRUE);
}

void removeClothes(const Ped& ped, uint64_t model, const std::string& key, util::Ini& ini, std::vector<Kit>& saved) {
    std::vector<Kit> worn;
    bool attempted = false;
    for (int pass = 0; pass < 2; ++pass) {
        if (!stillPlaying(ped, model)) return util::notify("The player character changed. Any removed clothes are backed up.");
        if (!wornClothes(ped, worn)) return util::notify("Couldn't read the current character's clothing");
        if (worn.empty()) break;
        for (const Kit& kit : worn)
            if (std::none_of(saved.begin(), saved.end(), [&](const Kit& original) { return original.id == kit.id; }))
                saved.push_back(kit);
        // Save the exact variants before issuing any removal. The second pass catches pieces reapplied by scripts.
        if (!writeBackup(ini, key, saved)) return util::notify("Couldn't save a clothing backup");
        for (auto kit = worn.rbegin(); kit != worn.rend(); ++kit)
            vh::invoke<void>(kRemoveKit, ped, kit->id);
        attempted = true;
        WAIT(600);
    }
    if (!attempted) return util::notify("There are no removable clothes on this character");
    if (!stillPlaying(ped, model) || !wornClothes(ped, worn))
        return util::notify("Clothing backup saved. Couldn't confirm the removal.");
    if (worn.empty()) util::notify("Clothes removed. Use Restore Clothes to put them back.");
    else util::notify("%zu clothing kit(s) stayed on. The outfit backup is saved.", worn.size());
}

void restoreClothes(const Ped& ped, uint64_t model, const std::string& key, util::Ini& ini, std::vector<Kit>& saved) {
    if (saved.empty()) return util::notify("No clothes saved for this character");
    std::vector<Kit> worn;
    if (!wornClothes(ped, worn)) return util::notify("Couldn't read the current character's clothing");
    for (auto kit = saved.rbegin(); kit != saved.rend() && stillPlaying(ped, model); ++kit) {
        if (std::find(worn.begin(), worn.end(), *kit) != worn.end()) continue;
        std::string why;
        const auto result = vspawn::restorePlayerClothing(ped, kit->id, kit->variant, &why);
        if (result != vspawn::OutfitResult::Applied) util::log("clothing restore %08X:%08X: %s", kit->id, kit->variant, why.c_str());
        if (result == vspawn::OutfitResult::Unavailable) break;
    }
    WAIT(600);
    if (!stillPlaying(ped, model) || !wornClothes(ped, worn))
        return util::notify("Couldn't confirm the restore. The outfit backup is still saved.");
    const size_t total = saved.size();
    saved.erase(std::remove_if(saved.begin(), saved.end(), [&](const Kit& kit) {
        return std::find(worn.begin(), worn.end(), kit) != worn.end();
    }), saved.end());
    if (!writeBackup(ini, key, saved)) return util::notify("Couldn't update the clothing backup");
    if (saved.empty()) util::notify("Clothes restored");
    else util::notify("Restored %zu of %zu clothing kits. The remaining kits are still saved.", total - saved.size(), total);
}

void changeClothes(bool restore) {
    const Ped ped = game::me();
    const uint64_t model = game::modelOf(ped);
    jobs::post(restore ? "Restoring clothes" : "Removing clothes", [ped, model, restore] {
        if (!model || !stillPlaying(ped, model) || !PED::IS_PED_HUMAN(ped))
            return util::notify("No supported player character is available");
        if (getGameVersion() != KEROSENE_GAME_BUILD || !game::nativeOk(0xAAB1DA038E5C18C0ull) ||
            !game::nativeOk(0x33E80177B03DA5B6ull) || !game::nativeOk(0x73D9CF64D8561193ull) ||
            (!restore && !game::nativeOk(kRemoveKit))) return util::notify("Clothing changes are unavailable in this game build");
        util::Ini ini;
        std::vector<Kit> saved;
        const std::string key = pedKey(ped, model);
        if (!readBackup(ini, key, saved)) return util::notify("Couldn't open a clothing backup for this game session");
        if (restore) restoreClothes(ped, model, key, ini, saved);
        else removeClothes(ped, model, key, ini, saved);
    });
}
}  // namespace

void rows(ui::Menu& menu) {
    menu.action("Take Off All Clothes", "Remove clothing from the character you control and save it for Restore Clothes.", [] { changeClothes(false); }).exp()
        .action("Restore Clothes", "Put back the clothing saved for the character you control.", [] { changeClothes(true); }).exp();
}
}  // namespace playerclothes
