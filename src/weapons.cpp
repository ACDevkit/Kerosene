// Kerosene - Weapons.
//
// What GTA VI 1.0.2.1 offers, and what is used here (each checked in game unless marked EXP):
//  * Names: the game's own English weapon text table (data.rpf, 8756a159d58e61f7) is keyed by the weapon
//    hash itself, so every weapon has its real name ("Klose K17", "Kozlov KZ-59", ...). The table also holds
//    manufacturers, calibers and descriptions; IS_WEAPON_VALID keeps only real weapons (checked in game:
//    true for 0x5875B5DC Klose K17, false for 0x06A216BD "Fairview Firearms").
//  * Categories: GET_WEAPONTYPE_GROUP returns joaat("GROUP_<name>") (checked: Klose K17 -> GROUP_PISTOL).
//  * Giving: weapons are inventory items; VI_GIVE_ITEM_TO_PED_ASYNC adds them (vspawn::giveItem). The game's
//    weapon collections (_GIVE_WEAPON_COLLECTION_TO_PED, cheat loadouts) don't touch a story character's inventory.
//  * Ammo: GET_PED_AMMO_TYPE_FROM_WEAPON / GET_MAX_AMMO / SET_PED_AMMO_BY_TYPE; no reload with
//    SET_PED_INFINITE_AMMO_CLIP.
//  * Impact effects: IS_PED_SHOOTING, then a synchronous line probe from the camera along its aim
//    (START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE + GET_SHAPE_TEST_RESULT, checked in game: status 2,
//    hit flag, end point, entity) and ADD_EXPLOSION / START_SCRIPT_FIRE / teleport / delete / push at the hit.
#include "kerosene.h"

#include "weapons_default.inc"

namespace weapons {
namespace {
struct Weapon {
    uint32_t hash;
    std::string name;
    uint32_t group;
};
std::vector<Weapon> g_all;
bool g_validated = false;
int g_catMenu = -1, g_cat = 0;

struct Group { uint32_t hash; const char* name; };
const Group kGroups[] = {
    {0, "Pistols"}, {0, "Revolvers"}, {0, "SMGs"}, {0, "Assault Rifles"}, {0, "Rifles"}, {0, "Machine Guns"},
    {0, "Shotguns"}, {0, "Sniper Rifles"}, {0, "Heavy & Launchers"}, {0, "Throwables"}, {0, "Melee"}, {0, "Tools & Other"},
};
const char* const kGroupNames[][2] = {
    {"GROUP_PISTOL", "Pistols"}, {"GROUP_REVOLVER", "Revolvers"}, {"GROUP_SMG", "SMGs"}, {"GROUP_RIFLE", "Assault Rifles"},
    {"GROUP_REPEATER", "Rifles"}, {"GROUP_MG", "Machine Guns"}, {"GROUP_SHOTGUN", "Shotguns"}, {"GROUP_SNIPER", "Sniper Rifles"},
    {"GROUP_HEAVY", "Heavy & Launchers"}, {"GROUP_THROWN", "Throwables"}, {"GROUP_MELEE", "Melee"},
};
std::vector<std::string> g_catNames;  // in display order, only the ones with weapons

// Options
bool g_infAmmo = false, g_noReload = false, g_oneHit = false;
int g_impact = 0;  // 0 none, 1 explosive, 2 incendiary, 3 teleport, 4 delete, 5 push
const std::vector<std::string> kImpactNames = {"Off", "Explosive", "Incendiary", "Teleport Gun", "Delete Gun", "Force Gun"};
int g_explosionType = 0;
float g_explosionSize = 1.0f;
bool g_explosionSound = true;
double g_nextImpact = 0, g_nextAmmo = 0;

std::string groupName(uint32_t g) {
    for (const auto& n : kGroupNames)
        if (util::joaat(n[0]) == g) return n[1];
    return "Tools & Other";
}

void validate() {
    if (g_validated) return;
    g_validated = true;
    g_all.clear();
    std::vector<uint32_t> seen;
    for (const auto& w : kWeaponTable) {
        if (std::find(seen.begin(), seen.end(), w.hash) != seen.end()) continue;
        seen.push_back(w.hash);
        if (w.hash == 0x5595784Fu) continue;  // Unarmed
        if (!WEAPON::IS_WEAPON_VALID(w.hash)) continue;
        g_all.push_back({w.hash, w.name, WEAPON::GET_WEAPONTYPE_GROUP(w.hash)});
    }
    // Same display name twice (Golf Club x5, Wrench x3...): number them so each stays reachable.
    std::vector<std::string> base;
    for (const Weapon& w : g_all) base.push_back(w.name);
    for (size_t i = 0; i < g_all.size(); ++i) {
        int n = 0;
        for (size_t j = 0; j < i; ++j) n += base[j] == base[i];
        if (n) g_all[i].name += util::fmt(" #%d", n + 1);
    }
    std::sort(g_all.begin(), g_all.end(), [](const Weapon& a, const Weapon& b) { return a.name < b.name; });
    g_catNames.clear();
    for (const Group& gr : kGroups)
        for (const Weapon& w : g_all)
            if (groupName(w.group) == gr.name) { g_catNames.push_back(gr.name); break; }
    util::log("weapons: %zu of %zu table entries are weapons in this build", g_all.size(), seen.size());
}

const Weapon* find(uint32_t h) {
    for (const Weapon& w : g_all)
        if (w.hash == h) return &w;
    return nullptr;
}

void fillAmmo(const Ped& p, uint32_t w) {
    uint32_t ammo = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(p, w);
    if (!ammo) return;
    int mx = 0;
    vh::invoke<uint64_t>(0x85DF36CC23E9EDD3ull, p, &mx, w);  // GET_MAX_AMMO(ped, int*, weapon)
    if (mx <= 0) mx = 9999;
    WEAPON::SET_PED_AMMO_BY_TYPE(p, ammo, mx, 0);
}

uint32_t currentWeapon(const Ped& p) {
    alignas(16) uint64_t out[2] = {};
    vh::invoke<uint64_t>(0x465FE2ABC5781BB4ull, p, out, 0, FALSE);  // GET_CURRENT_PED_WEAPON(ped, Hash*, int, bool)
    return uint32_t(out[0]);
}

// Weapons are inventory items: VI_GIVE_ITEM_TO_PED_ASYNC adds one (checked in game 2026-12-02: Klose K17 joined
// Jason's inventory, HAS_PED_GOT_WEAPON true, SET_CURRENT_PED_WEAPON put it in his hand). The weapon-only async give
// and _GIVE_WEAPON_COLLECTION_TO_PED leave a story character's persistent inventory unchanged.
bool give(const Ped& p, uint32_t w, bool equip) {
    if (WEAPON::HAS_PED_GOT_WEAPON(p, w, 0, FALSE)) {
        fillAmmo(p, w);
        if (equip) WEAPON::SET_CURRENT_PED_WEAPON(p, w, TRUE, 0, FALSE, FALSE, 0);
        return true;
    }
    std::string why;
    bool ok = vspawn::giveItem(p, w, 1, &why);
    if (!ok) util::log("give weapon %08X: %s", w, why.c_str());
    for (int i = 0; i < 20 && !WEAPON::HAS_PED_GOT_WEAPON(p, w, 0, FALSE); ++i) WAIT(50);
    const bool has = WEAPON::HAS_PED_GOT_WEAPON(p, w, 0, FALSE) != FALSE;
    if (has) fillAmmo(p, w);
    if (has && equip) WEAPON::SET_CURRENT_PED_WEAPON(p, w, TRUE, 0, FALSE, FALSE, 0);
    return has;
}

void giveAll() {
    jobs::post("Giving every weapon", [] {
        Ped p = game::me();
        int n = 0;
        for (const Weapon& w : g_all) n += give(p, w.hash, false) ? 1 : 0;
        util::notify("Gave %d weapons", n);
    });
}

void refillAll() {
    Ped p = game::me();
    for (const Weapon& w : g_all) fillAmmo(p, w.hash);
    WEAPON::_REFILL_AMMO_IN_CURRENT_PED_WEAPON(p);
}

// Camera ray: where the player's shot lands (the gameplay camera's line, as the crosshair is).
bool aimHit(Vector3* at, Entity* hitEnt) {
    Vector3 from = CAM::GET_GAMEPLAY_CAM_COORD();
    Vector3 d = game::rotToDir(CAM::GET_GAMEPLAY_CAM_ROT(2));
    Vector3 to = game::vec(from.x + d.x * 1000.f, from.y + d.y * 1000.f, from.z + d.z * 1000.f);
    int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(from, to, -1, game::me(), 7);
    alignas(16) uint64_t hit[2] = {}, end[2] = {}, normal[2] = {}, ent[2] = {};
    uint32_t st = vh::invoke<uint32_t>(0xAEF704E212175383ull, h, hit, end, normal, ent, FALSE);
    if (st != 2 || !(hit[0] & 0xFF)) return false;
    memcpy(at, end, sizeof(Vector3));
    if (hitEnt) { hitEnt->a = ent[0]; hitEnt->b = ent[1]; }
    return true;
}

void onShotImpl();
void onShot() { onShotImpl(); }
void onShotImpl() {
    Vector3 at;
    Entity e;
    if (!aimHit(&at, &e)) return;
    Ped me = game::me();
    if (g_oneHit && e.valid() && ENTITY::IS_ENTITY_A_PED(e) && e != me)
        ENTITY::SET_ENTITY_HEALTH(e, 0, me, FALSE, FALSE);
    // Explosive / incendiary rounds never go off right next to you (a shot into a wall at arm's length).
    const Vector3 mc = game::coords(me);
    const float dx = at.x - mc.x, dy = at.y - mc.y, dz = at.z - mc.z;
    const bool tooClose = dx * dx + dy * dy + dz * dz < 3.0f * 3.0f * std::max(1.0f, g_explosionSize);
    if ((g_impact == 1 || g_impact == 2) && tooClose) return;
    switch (g_impact) {
    case 1: FIRE::ADD_EXPLOSION(at, g_explosionType, g_explosionSize, g_explosionSound ? TRUE : FALSE, FALSE, 1.0f); break;
    case 2: FIRE::START_SCRIPT_FIRE(at, 25.f, Any(0), 1.0f, 0); break;
    case 3:
        bookmarks::rememberSpot();
        game::teleport(game::mover(), game::vec(at.x, at.y, at.z + 1.0f));
        break;
    case 4:
        if (e.valid() && e != me && e != game::vehicle()) {
            Entity del = e;
            game::deleteEntity(del);
        }
        break;
    case 5:
        if (e.valid() && e != me) {
            Vector3 from = CAM::GET_GAMEPLAY_CAM_COORD();
            float dx = at.x - from.x, dy = at.y - from.y, dz = at.z - from.z, l = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (l > 0.01f) {
                const float f = 60.f / l;
                ENTITY::APPLY_FORCE_TO_ENTITY(e, 1, game::vec(dx * f, dy * f, dz * f + 10.f), game::vec(0, 0, 0), 0, FALSE, TRUE,
                                              TRUE, FALSE, TRUE);
            }
        }
        break;
    default: break;
    }
}

}  // namespace

void testImpact(int mode) {
    int keep = g_impact;
    g_impact = mode;
    Vector3 at{};
    Entity e;
    bool ok = aimHit(&at, &e);
    util::log("lab: aim %s at %.1f %.1f %.1f ent %s", ok ? "hit" : "miss", at.x, at.y, at.z, e.valid() ? "yes" : "no");
    onShot();
    g_impact = keep;
}

std::string inventory(const Ped& p) {
    validate();
    std::string out;
    int n = 0;
    for (const Weapon& w : g_all)
        if (WEAPON::HAS_PED_GOT_WEAPON(p, w.hash, 0, FALSE)) { out += w.name + ", "; ++n; }
    return util::fmt("%d: ", n) + out;
}

int buildMenu() {
    int id = ui::create("Weapons", "weapons");
    int giveM = ui::create("Give Weapons", "give_weapons");
    g_catMenu = ui::create("Category", "weapon_category");
    int ammo = ui::create("Ammo", "ammo");
    int gun = ui::create("Bullets & Gun Modes", "gun_modes");

    ui::get(id)
        .link("Give Weapons", giveM, "Every weapon in the game by category, with its real name.")
        .link("Ammo", ammo, "Refill, infinite ammo, no reload.")
        .link("Bullets & Gun Modes", gun, "Explosive and incendiary rounds, teleport / delete / force guns, one-hit kills.")
        .action("Give All Weapons", "Gives you every weapon the game has, with full ammo.", [] { validate(); giveAll(); })
        .action("Drop Current Weapon", "Drops the weapon in your hands.", [] {
            WEAPON::MAKE_PED_DROP_WEAPON(game::me(), TRUE, 0, FALSE, FALSE);
        })
        .info("Current Weapon", "What you're holding.", [] {
            uint32_t w = currentWeapon(game::me());
            validate();
            const Weapon* k = find(w);
            return k ? k->name : (w == 0x5595784Fu ? std::string("Unarmed") : util::fmt("0x%08X", w));
        });

    ui::get(giveM).rebuild = [](ui::Menu& m) {
        validate();
        m.action("Give All Weapons", "Every weapon below, with full ammo.", [] { giveAll(); });
        for (size_t c = 0; c < g_catNames.size(); ++c) {
            int n = 0;
            for (const Weapon& w : g_all) n += groupName(w.group) == g_catNames[c];
            int ci = int(c);
            m.link(g_catNames[c], g_catMenu, util::fmt("%d weapons.", n), [ci] { g_cat = ci; }).val([n] { return util::fmt("%d", n); });
        }
        m.info("Weapons Found", "Names from the game's own text table; only hashes the game accepts as weapons are listed.",
               [] { return util::fmt("%zu", g_all.size()); });
    };
    ui::get(g_catMenu).rebuild = [](ui::Menu& m) {
        validate();
        if (g_cat < 0 || g_cat >= int(g_catNames.size())) return;
        m.title = g_catNames[size_t(g_cat)];
        const std::string cat = m.title;
        m.action("Give All " + cat, "Every weapon in this category.", [cat] {
            jobs::post("Giving weapons", [cat] {
                int n = 0;
                for (const Weapon& w : g_all)
                    if (groupName(w.group) == cat) n += give(game::me(), w.hash, false) ? 1 : 0;
                util::notify("Gave %d %s", n, cat.c_str());
            });
        });
        for (const Weapon& w : g_all) {
            if (groupName(w.group) != cat) continue;
            const uint32_t h = w.hash;
            const std::string nm = w.name;
            m.action(nm, util::fmt("Give and equip the %s (0x%08X) with full ammo.", nm.c_str(), h), [h, nm] {
                jobs::post(("Giving " + nm).c_str(), [h, nm] {
                    give(game::me(), h, true);
                    util::notify("%s", nm.c_str());
                });
            });
        }
    };

    ui::get(ammo)
        .action("Refill All Ammo", "Max ammo for every weapon.", [] { validate(); refillAll(); util::notify("Ammo refilled"); })
        .toggle("Infinite Ammo", &g_infAmmo, "Keeps the weapon in your hands full.")
        .toggle("No Reload", &g_noReload, "Bottomless magazine.", [] {
            if (!g_noReload) WEAPON::SET_PED_INFINITE_AMMO_CLIP(game::me(), FALSE);
        })
        .action("Remove All Ammo", "Empties every weapon.", [] { WEAPON::_REMOVE_ALL_PED_AMMO(game::me()); });

    ui::get(gun)
        .list("Impact Effect", &g_impact, kImpactNames, "What happens where your shots land.")
        .integer("Explosion Type", &g_explosionType, 0, 80, 1, "%d", "The game's explosion type for Explosive rounds.")
        .real("Explosion Size", &g_explosionSize, 0.1f, 10.f, 0.1f, "%.1fx", "Explosion scale.")
        .toggle("Explosion Sound", &g_explosionSound, "Audible explosions.")
        .toggle("One-Hit Kills", &g_oneHit, "Any ped you shoot dies at once.");
    return id;
}

void tick(double now) {
    Ped p = game::me();
    if (!p.valid()) return;
    if (!g_validated && models::validationDone()) validate();  // once, after the model checks
    if (g_noReload) WEAPON::SET_PED_INFINITE_AMMO_CLIP(p, TRUE);
    if (g_infAmmo && now >= g_nextAmmo) {
        g_nextAmmo = now + 0.25;
        uint32_t w = currentWeapon(p);
        if (w && w != 0x5595784Fu) fillAmmo(p, w);
    }
    if ((g_impact || g_oneHit) && now >= g_nextImpact && PED::IS_PED_SHOOTING(p)) {
        g_nextImpact = now + 0.08;
        onShot();
    }
}

}  // namespace weapons
