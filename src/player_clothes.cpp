#include "core.h"
#include "engine.h"

namespace playerclothes {
namespace {
using engine::Handle;
using engine::clothing::Kit;
using engine::clothing::RestoreResult;

std::wstring backupPath() { return util::dataDir() + L"clothes_off.ini"; }

std::string pedKey(Handle ped, uint64_t model) {
    return util::fmt("%016llX-%016llX-%016llX", (unsigned long long)ped.a, (unsigned long long)ped.b, (unsigned long long)model);
}

bool readBackup(util::Ini& ini, const std::string& key, std::vector<Kit>& saved) {
    const std::string& session = util::gameSessionId();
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

bool stillPlaying(Handle ped, uint64_t model) {
    return ped == engine::world::player() && engine::entity::exists(ped) && engine::entity::model(ped) == model && !engine::entity::isDead(ped);
}

void removeClothes(Handle ped, uint64_t model, const std::string& key, util::Ini& ini, std::vector<Kit>& saved) {
    std::vector<Kit> worn;
    bool attempted = false;
    for (int pass = 0; pass < 2; ++pass) {
        if (!stillPlaying(ped, model)) return util::notify("The player character changed. Any removed clothes are backed up.");
        if (!engine::clothing::worn(ped, worn)) return util::notify("Couldn't read the current character's clothing");
        if (worn.empty()) break;
        for (const Kit& kit : worn)
            if (std::none_of(saved.begin(), saved.end(), [&](const Kit& original) { return original.id == kit.id; }))
                saved.push_back(kit);
        // Save the exact variants before issuing any removal. The second pass catches pieces reapplied by scripts.
        if (!writeBackup(ini, key, saved)) return util::notify("Couldn't save a clothing backup");
        for (auto kit = worn.rbegin(); kit != worn.rend(); ++kit)
            engine::clothing::remove(ped, kit->id);
        attempted = true;
        jobs::delay(600);
    }
    if (!attempted) return util::notify("There are no removable clothes on this character");
    if (!stillPlaying(ped, model) || !engine::clothing::worn(ped, worn))
        return util::notify("Clothing backup saved. Couldn't confirm the removal.");
    if (worn.empty()) util::notify("Clothes removed. Use Restore Clothes to put them back.");
    else util::notify("%zu clothing kit(s) stayed on. The outfit backup is saved.", worn.size());
}

void restoreClothes(Handle ped, uint64_t model, const std::string& key, util::Ini& ini, std::vector<Kit>& saved) {
    if (saved.empty()) return util::notify("No clothes saved for this character");
    std::vector<Kit> worn;
    if (!engine::clothing::worn(ped, worn)) return util::notify("Couldn't read the current character's clothing");
    for (auto kit = saved.rbegin(); kit != saved.rend() && stillPlaying(ped, model); ++kit) {
        if (std::find(worn.begin(), worn.end(), *kit) != worn.end()) continue;
        std::string why;
        const auto result = engine::clothing::restore(ped, *kit, &why);
        if (result != RestoreResult::Applied) util::log("clothing restore %08X:%08X: %s", kit->id, kit->variant, why.c_str());
        if (result == RestoreResult::Unavailable) break;
    }
    jobs::delay(600);
    if (!stillPlaying(ped, model) || !engine::clothing::worn(ped, worn))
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
    const Handle ped = engine::world::player();
    const uint64_t model = engine::entity::model(ped);
    jobs::post(restore ? "Restoring clothes" : "Removing clothes", [ped, model, restore] {
        if (!model || !stillPlaying(ped, model) || !engine::ped::isHuman(ped))
            return util::notify("No supported player character is available");
        if (!engine::clothing::supported(!restore)) return util::notify("Clothing changes are unavailable in this game build");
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
