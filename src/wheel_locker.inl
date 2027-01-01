// Kerosene - Weapons > Wheel Locker. Included in weapons.cpp with the other locker operations.
// The stick chooses a kind, never an inventory index. The game picks the actual empty spot.
// No loadout, removal, ghost cleanup or swap-remove fallback: the wheel must not discard a player's gun.
namespace lockerwheel {
using wheel::Kind;
constexpr Kind kSectors[] = {Kind::Sidearm, Kind::Sidearm, Kind::Blunt, Kind::None, Kind::Long, Kind::Melee, Kind::Long, Kind::Thrown};
const char* const kClock[] = {"12", "1:30", "3", "4:30", "6", "7:30", "9", "10:30"};
const char* const kLabels[] = {"", "Handguns", "Long Guns", "Temporary melee", "Melee", "Throwables"};
enum class Action { View, Draw, Take, Grant, Loan };
struct Pick {
    uint32_t hash = 0;
    Action action = Action::View;
    gunlocker::Record record;
    std::string kit;  // read only, to check what was on the gun before and after
    uint32_t variant = 0;
};
struct Owner {
    Ped ped{};
    MyLocker locker;
    bool personal = false;
    bool same(const Owner& other) const {
        return ped == other.ped && personal == other.personal && locker.who == other.locker.who &&
               locker.inv == other.locker.inv && !memcmp(locker.guid, other.locker.guid, sizeof locker.guid);
    }
};
struct Order { Owner owner; uint32_t hash; };
std::vector<Order> g_pending;  // a late grant must not result in a second one on the next wheel
bool g_enabled = false, g_working = false, g_cancel = false;
wheel::Gesture g_input;
wheel::Draw g_draw;
Owner g_owner;
Pick g_target;
struct Browse {
    Owner owner;
    std::vector<Pick> rows[6];
    int sector = -1, index = -1;
    bool add = false;
} g_page;
uint32_t g_last[8] = {};

bool gun(Kind k) { return k == Kind::Long || k == Kind::Sidearm; }
Kind kind(uint32_t h) { return wheel::classify(h, classOf(h)); }
bool sameRecord(const Pick& a, const Pick& b) {
    return a.hash == b.hash && a.record.slot == b.record.slot &&
           !memcmp(a.record.guid, b.record.guid, sizeof a.record.guid);
}

// Read all children once. A partial read cannot prove something is missing, so never turn it into a grant.
bool stock(const Ped& p, Browse& b) {
    classify();
    Owner& o = b.owner;
    o.ped = p;
    MyLocker& l = o.locker;
    o.personal = myLocker(p, &l);
    if (!o.personal) {
        l = {};
        l.inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(p);
        l.who = game::lead();
        if (!l.inv || l.inv == -1) return false;
    }
    std::map<uint32_t, LockerRecords> records;
    if (o.personal) {
        PartRec root;
        if (!recOf(l.inv, l.guid, &root) || root.item() != kWeaponLocker || root.kids() >= kMostOwned || failsafe::inventoryGone()) return false;
        for (uint32_t i = 0; i < root.kids(); ++i) {
            PartRec item;
            if (!childOf(l.inv, l.guid, i, &item)) return false;
            gunlocker::Record r;
            memcpy(r.guid, item.b, sizeof r.guid);
            if (!r.guid[0] && !r.guid[1]) return false;
            r.slot = item.slot();
            r.parts = item.kids();
            records[item.item()].push_back(r);
        }
    }
    for (size_t i = 0; i < g_all.size(); ++i) {
        const Weapon& w = g_all[i];
        const Kind k = wheel::classify(*w.c, g_class[i]);
        if (k == Kind::None) continue;
        const bool body = carried(p, w.hash);
        const LockerRecords& mine = records[w.hash];
        const bool saved = mine.size() == 1 && mine[0].slot == gunlocker::kTheirs;
        const bool confirmed = g_class[i] == (k == Kind::Long ? 3 : k == Kind::Sidearm ? 2 : 1);
        Pick x;
        x.hash = w.hash;
        if (saved) x.record = mine[0];
        if (body) x.action = mine.size() > 1 ? Action::View : Action::Draw;
        else if (k == Kind::Thrown) continue;  // never change quantities
        else if (saved && confirmed && (gun(k) || k == Kind::Melee)) x.action = Action::Take;
        else if (mine.empty() && !WEAPON::HAS_PED_GOT_WEAPON(p, w.hash, 0, FALSE)) {
            const bool mission = gunlocker::missionInventory(l.inv);
            if ((k == Kind::Blunt && (o.personal || mission)) || (gun(k) && confirmed && mission)) x.action = Action::Loan;
            else if (o.personal && gun(k) && confirmed && !g_addOff) x.action = Action::Grant;
        }
        for (auto it = g_pending.begin(); it != g_pending.end();) {
            if (it->hash != x.hash || !it->owner.same(o)) { ++it; continue; }
            if (body || saved) it = g_pending.erase(it);
            else { x.action = Action::View; ++it; }
        }
        b.rows[int(k)].push_back(x);
    }
    // Left starts with the sniper families. Right starts with guns already available to this character.
    for (auto& rows : b.rows) {
        auto rank = [](const Pick& x) {
            const int sniper = wheel::sniperOrder(x.hash);
            return sniper >= 0 ? 100 - sniper : x.action == Action::Draw || x.action == Action::Take ? 0 : 1;
        };
        std::stable_sort(rows.begin(), rows.end(), [&](const Pick& a, const Pick& c) { return rank(a) < rank(c); });
    }
    return true;
}

bool parts(const Ped& p, Pick& x) {
    if (!x.record.slot || !wmods::customizable(x.hash)) return true;
    wmods::Kit kit;
    if (!wmods::readKit(p, x.hash, &kit)) return false;
    x.kit = wmods::encodeKit(kit);
    const auto* v = findVariant(kit.base);
    if (v && v->base == x.hash) x.variant = kit.base;
    return true;
}

bool playing(const Ped& p) {
    return g_enabled && !ui::hidden() && !ui::isOpen() && !ui::textInputActive() && !noclip::active() &&
           !freecam::active() && !spooner::active() && !teleport::busy() && game::exists(p) && !ENTITY::IS_ENTITY_DEAD(p) &&
           !CAM::IS_SCREEN_FADED_OUT() && !STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS();
}
bool here(const Owner& o) { return playing(o.ped) && stillMine(o.ped, o.locker); }

// Worker only. No inventory request gets retried. If its answer is unknown, keep the receipt until an
// actual record is seen. A mission's own inventory and disposable tools only use a non-replacing give.
bool request(const Owner& o, Pick& x) {
    const bool loan = x.action == Action::Loan;
    const auto& l = o.locker;
    if (has(o.ped, x.hash)) return false;
    g_pending.push_back({o, x.hash});
    if (loan) {
        std::string why;
        const bool ok = vspawn::giveItemRaw(o.ped, x.hash, kGiveCount1, kGiveReason, uint64_t(Fit::Keep), &why);
        util::log("wheel: %08X temporary request: %s", x.hash, ok ? "sent" : why.c_str());
    } else {
        const int result = wallet::addItemTo(o.ped, x.hash, l.guid, gunlocker::kTheirs);
        util::log("wheel: %08X locker request: %d", x.hash, result);
        if (result != 0 && result != 4 && result != -1) { g_pending.pop_back(); return false; }
    }
    const double end = util::now() + 3;
    while (here(o) && util::now() < end) {
        if (loan && carried(o.ped, x.hash)) {
            g_pending.pop_back();
            x.action = Action::Draw;
            return true;
        }
        if (!loan) {
            const auto got = recordsIn(l.inv, l.guid, x.hash);
            if (got.size() == 1 && got.front().slot == gunlocker::kTheirs) {
                g_pending.pop_back();
                x.record = got.front();
                x.action = carried(o.ped, x.hash) ? Action::Draw : Action::Take;
                return true;
            }
        }
        WAIT(0);
    }
    return false;
}

// Match the exact saved record (including its kit) before each transfer. Never guess between two copies.
bool unchanged(const Owner& o, const Pick& x) {
    if (!here(o)) return false;
    if (!x.record.slot) return true;
    const auto records = recordsIn(o.locker.inv, o.locker.guid, x.hash);
    if (records.size() != 1) return false;
    Pick now;
    now.hash = x.hash;
    now.record = records.front();
    return sameRecord(now, x) && parts(o.ped, now) && x.kit == now.kit;
}

bool held(const Ped& p, const Pick& x) {
    uint64_t id[2];
    return currentWeapon(p) == x.hash && (!x.record.slot ||
           (heldGuid(p, id) && !memcmp(id, x.record.guid, sizeof id)));
}

// Only a gun actually selected by the game's wheel can be put away. The sole permanent melee slot
// doesn't have a second candidate, but a temporary tool sharing its carry class isn't interchangeable.
wheel::Room space(const Owner& o, const Pick& x, bool add, bool fresh, Pick& old) {
    const Kind k = kind(x.hash);
    const int cls = classOf(x.hash);
    carry::Limits lim;
    if (!carry::read(o.ped, &lim) || lim.inventory != o.locker.inv) return wheel::Room::Stop;
    const int cap = cls == 3 ? lim.longGuns : cls == 2 ? lim.handguns : lim.third;
    int count = 0;
    for (uint32_t h : carriedAll(o.ped)) {
        if (classOf(h) != cls || kind(h) == Kind::Thrown) continue;
        if (h == x.hash) return wheel::Room::Stop;
        ++count;
        if (add || kind(h) != k || (gun(k) && h != currentWeapon(o.ped))) continue;
        const auto mine = recordsIn(o.locker.inv, o.locker.guid, h);
        if (mine.size() != 1 || mine.front().slot != gunlocker::kTheirs) continue;
        Pick candidate;
        candidate.hash = h;
        candidate.record = mine.front();
        if ((!gun(k) || held(o.ped, candidate)) && parts(o.ped, candidate)) old = candidate;
    }
    const int slots = std::min(cap, gun(k) ? 2 : 1);
    return wheel::room(count, slots, add, fresh, old.hash != 0);
}

bool move(const Owner& o, const Pick& x, bool take) {
    if (!unchanged(o, x) || carried(o.ped, x.hash) == take) return false;
    askLocker(o.ped, o.locker.inv, x.record.guid, take ? gunlocker::Request::kTakeOut : gunlocker::Request::kPutAway);
    const double until = util::now() + 2.6;
    do {
        WAIT(0);
        if (!here(o)) return false;
        if (carried(o.ped, x.hash) == take) return unchanged(o, x);
    } while (util::now() < until);
    return false;
}

bool transfer(const Owner& o, Pick x, bool add) {
    // Allow the stock wheel to finish choosing the weapon that the player pointed to.
    const double settled = util::now() + .18;
    while (util::now() < settled && !g_cancel) WAIT(0);
    Browse live;
    if (g_cancel || !here(o) || !stock(o.ped, live) || !o.same(live.owner)) return false;
    const auto& rows = live.rows[int(kind(x.hash))];
    if (std::none_of(rows.begin(), rows.end(), [&](const Pick& y) { return sameRecord(x, y) && x.action == y.action; }) ||
        !unchanged(o, x)) return false;

    if (x.action == Action::View) return false;
    const bool fresh = x.action == Action::Grant;
    Pick before;
    if (fresh || x.action == Action::Loan) {
        if (fresh && space(o, x, add, true, before) == wheel::Room::Stop) return false;
        if (!request(o, x) || g_cancel || !here(o)) return false;
        if (fresh) {
            // This is the only new persistent gun. A pre-existing one never gets stock parts or a refill.
            wmods::wholeNew(o.ped, x.hash);
            if (g_cancel || !here(o) || !parts(o.ped, x) || !unchanged(o, x)) return false;
        }
    }
    if (x.action == Action::Take) {
        Pick old;
        const auto room = space(o, x, add, fresh, old);
        if (room == wheel::Room::Stop) return false;
        if (room == wheel::Room::Swap) {
            // A grant can take a few frames. Never stow a different weapon that became current while waiting.
            if (fresh && (!sameRecord(before, old) || before.kit != old.kit)) return false;
            if (!move(o, old, false)) return false;
            Pick unused;
            if (g_cancel || !unchanged(o, x) || space(o, x, true, false, unused) != wheel::Room::Free) {
                // No take sent yet. Restore the old one only if its identity and free slot still check out.
                if (unchanged(o, old) && space(o, old, true, false, unused) == wheel::Room::Free) move(o, old, true);
                return false;
            }
        }
        // If the game defers this take, another request could compete for the same slot. Never resend.
        if (!move(o, x, true)) return false;
    }
    if (g_cancel || !unchanged(o, x) || !carried(o.ped, x.hash)) return false;
    if (fresh) fillAmmo(o.ped, x.hash);
    g_bodyAt = -1;
    g_owner = o;
    g_target = x;
    g_draw = {x.hash, currentWeapon(o.ped)};
    return true;
}

// Only the draw is repeated. Do not occupy the worker or submit another inventory transaction if a mission
// temporarily prevents drawing. Reopening the wheel, changing characters or pressing Back cancels immediately.
void draw(double now) {
    const Ped& p = g_owner.ped;
    const uint32_t hand = currentWeapon(p);
    const auto step = g_draw.poll(now, hand, kUnarmed, hand == g_target.hash && held(p, g_target));
    if (step == wheel::Draw::Step::Wait) return;
    if (step == wheel::Draw::Step::Cancel) { g_draw = {}; return; }
    if (!unchanged(g_owner, g_target) || !carried(p, g_target.hash)) {
        g_draw = {};
        util::notify("Wheel selection changed. Check your weapon locker.");
        return;
    }
    if (step == wheel::Draw::Step::Done) {
        util::notify("Equipped %s", shownName(g_target.hash).c_str());
        g_draw = {};
    } else if (step == wheel::Draw::Step::Request) {
        if (g_target.record.slot) {
            alignas(16) uint64_t guid[4] = {g_target.record.guid[0], g_target.record.guid[1], 0, 0};
            vh::invoke<uint64_t>(0xC2A86DC7ED046A01ull, p, guid, TRUE, 0, FALSE, FALSE, 0);  // SET_CURRENT_PED_WEAPON_BY_GUID
        } else WEAPON::SET_CURRENT_PED_WEAPON(p, g_target.hash, TRUE, 0, FALSE, FALSE, 0);
        if (g_draw.tries == 3) util::notify("Waiting to draw. Reopen the wheel or press %s to cancel.", ui::padButtonName(wheel::kBack).c_str());
    }
}

void show(const wheel::Event& ev) {
    auto& page = g_page;
    if (ev.slot != page.sector) {
        page.sector = ev.slot;
        page.index = -1;
        page.add = false;
    }
    const Kind k = ev.slot < 0 ? Kind::None : kSectors[ev.slot];
    if (k == Kind::None) return;
    auto& rows = page.rows[int(k)];
    const int n = int(rows.size());
    if (n && ev.step) {
        if (page.index < 0) {
            const auto it = std::find_if(rows.begin(), rows.end(), [&](const Pick& x) { return x.hash == g_last[ev.slot]; });
            page.index = (it == rows.end() ? 0 : int(it - rows.begin()));
            if (ev.step < 0) page.index = (page.index + n - 1) % n;
        } else page.index = (page.index + ev.step + n) % n;
        page.add = false;
        auto& x = rows[page.index];
        if (!parts(page.owner.ped, x)) x.action = Action::View;
    }
    std::string title = std::string(kClock[ev.slot]) + "  " + i18n::tr(kLabels[int(k)]);
    if (page.index < 0) {
        vpreview::wheelCard(0, false, title, i18n::tr(n ? "Left / Right to browse" : "Nothing carried here"),
                            i18n::tr("No selection"), i18n::tr("Release without choosing to use the regular wheel."));
        return;
    }
    const Pick& x = rows[page.index];
    const bool canAdd = gun(k) && x.action == Action::Take;
    if (canAdd && ev.add) page.add = !page.add;
    title += util::fmt("   %d / %d", page.index + 1, n);
    const CatVariant* v = findVariant(x.variant);
    const auto name = v ? i18n::nameHash("weapon", v->mod, v->name) : shownName(x.hash);
    const char* action = x.action == Action::View ? "Preview only" :
                         x.action == Action::Draw ? "Draw carried weapon" :
                         x.action == Action::Loan ? "Request one temporary weapon" :
                         x.action == Action::Grant ? "Give one new gun and equip" :
                         page.add ? "Add to empty slot only" : "Take out or swap";
    auto help = util::fmt(i18n::tr("Left / Right: browse   Release %s: apply   %s: cancel").c_str(),
                          ui::padButtonName(wheel::kOpen).c_str(), ui::padButtonName(wheel::kBack).c_str());
    if (canAdd) help += "   " + i18n::tr("Down: toggle add");
    if (x.action == Action::View) help = i18n::tr("Left / Right to browse");
    vpreview::wheelCard(x.hash, v || wheel::special(x.hash), title, name, i18n::tr(action), help);
}

void tick(const Ped& p, double now) {
    if (!g_enabled && !g_working && !g_draw.target && !g_page.owner.ped.valid()) {
        g_input = {};
        return;
    }
    util::Pad pad{};
    const bool connected = ui::padReading(&pad);
    const bool open = (pad.buttons & wheel::kOpen) != 0;
    if (!open && !g_page.owner.ped.valid() && !g_working && !g_draw.target) {
        g_input.poll(now, connected, pad.buttons, 0, 0, false);
        return;
    }
    const bool valid = connected && playing(p);
    const bool stop = !valid || open || (pad.buttons & wheel::kCancel) || now - g_input.last > .45;
    if (g_working && stop) g_cancel = true;
    if (g_draw.target) {
        if (stop || jobs::busy() || !here(g_owner)) g_draw = {};
        else draw(now);
    }
    const bool native = valid && open && PAD::IS_CONTROL_PRESSED(0, util::joaat("INPUT_OPEN_WHEEL_MENU"));
    const auto ev = g_input.poll(now, valid && !jobs::busy() && !g_working, pad.buttons, pad.rx, pad.ry, native);
    if (ev.visible) {
        if (!g_page.owner.ped.valid() && !stock(p, g_page)) {
            g_page = {};
            g_input = {};
            util::notify("Couldn't read the weapon locker.");
            return;
        }
        if (!here(g_page.owner)) { g_page = {}; g_input = {}; return; }
        show(ev);
        if (g_page.index >= 0) pads::keepFromGame();
        return;
    }
    if (ev.release && g_page.index >= 0 && here(g_page.owner)) {
        const Owner o = g_page.owner;
        const Pick x = g_page.rows[int(kSectors[g_page.sector])][g_page.index];
        const bool add = g_page.add;
        if (x.action != Action::View) {
            g_last[g_page.sector] = x.hash;
            g_cancel = false;
            g_working = jobs::post("Wheel Locker", [o, x, add] {
                const bool ok = transfer(o, x, add);
                g_working = false;
                util::log("wheel: %08X %s", x.hash, ok ? "carried, checking draw" : "stopped");
                if (!ok && !g_cancel) util::notify("Couldn't confirm the change. Check your weapon locker and free slots.");
            });
        }
    }
    g_page = {};
}
}  // namespace lockerwheel
