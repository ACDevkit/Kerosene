// Kerosene - Tattoo Anywhere: "Remove Tattoo". The barber's menu, which sells the parlour's goods here, has a prompt for taking off only on its
// nail and make-up pages, so a tattoo you wear couldn't be taken off again (and the last nail page's text stayed there). The menu's own
// prompt is shown on a tattoo you wear, with our text; its key takes the tattoo off your body and out of your inventory, as the game does with
// one that another replaces. Free, like everything in the Here menus.
// And what a purchase leaves behind: a tattoo that takes another one's place goes on in two steps, and the menu gets the looks of all its
// tiles ready between them, without the new one. The next tile bought then took that one off you again, though it stayed yours. So those
// looks are made again once the new tattoo is on, and one that went off but is still yours goes back on (the game deletes those that
// can't be worn together with the new one).
#include "here_tattoo_views.h"
#include "npcclothes/kit_hook.h"

#if defined(_WIN32) && defined(_MSC_VER)
#include <algorithm>
#include <iterator>
#include <set>
#include <vector>

namespace nativeWardrobe {
namespace {
constexpr uint64_t kPageHash = 0xBAA9445A745EAA01ull;  // the page of tiles
constexpr uint32_t kPromptShown = 0x29B272, kPromptOn = 0x29B1BB, kPromptText = 0x29B342;  // (the page's UI model, on / a text)
constexpr uint32_t kReload = 0x78567D;                 // (what the page shows, quietly): its tiles again, as after a purchase
constexpr uint64_t kTryOnHash = 0xEA6BA1171ED1D9DDull;  // the part that puts what is under the cursor on the copy
constexpr uint32_t kForgetLooks = 0x74E14F;            // (that part, 0): the looks it got ready for the tiles go, the next ones are made of what is on now
constexpr uint32_t kRemoveText = 0x4B52544Fu;          // our text's key
const kitHook::Text kTexts[] = {{kRemoveText, "Remove Tattoo", "Tattoo entfernen"}};
struct Page { uintptr_t at = 0, model = 0; uint32_t item = 0; };  // item: under the cursor
Page pageNow() {
    // the controller's list of pages, the open one, and in it the part that puts what is under the cursor on the copy
    const auto at = read<uintptr_t>(read<uintptr_t>(g_here.ctl + 0x78) + 0x48);
    const auto type = uintptr_t(read<uint64_t>(at) & kObjectTypeMask);
    if (!at || !typeOk(type) || read<uint64_t>(type + 0x10) != kPageHash) return {};
    const auto tryOn = read<uintptr_t>(at + 0x40);
    return {at, read<uintptr_t>(at + 8), tryOn ? read<uint32_t>(tryOn + 0xAC) : 0};
}
bool isTattoo(uint32_t cat) { return !tatPlace(cat).empty() || tatUnnamed(cat) || cat == 0x18C93ACDu; }
bool wears(Ped who, uint32_t item) {
    std::vector<metaped::Worn> w;
    if (!item || !metaped::worn(who, &w)) return false;
    for (const auto& x : w) if (x.item == item) return isTattoo(x.cat);
    return false;
}
bool youWear(uint32_t item) { return wears(game::me(), item); }
bool youOwn(uint32_t item, inv::Found* f) {
    const Ped me = game::me();
    const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(me);
    return inv != 0 && inv != -1 && inv::findMine(me, inv, item, f);
}
// A tattoo under the cursor that is yours: on you, or left in your inventory only (the tile says applied, and the menu sells it no more).
bool yours(uint32_t item, double now) {
    if (youWear(item)) return true;
    inv::Found f;
    return wears(hereShown(now), item) && youOwn(item, &f);
}
bool shown(const Page& p) { return (read<uint32_t>(p.model + 0x10) & 0x10) != 0; }
uintptr_t g_textOn = 0;  // the page's model that has our text
uint32_t g_item = 0;     // the last one looked at, and whether you wear it
bool g_yours = false, g_busy = false, g_noText = false;
double g_look = 0;
void prompt(const Page& p, bool on) {
    if (on && g_textOn != p.model) {
        if (!wardrobe::uiTexts() || !kitHook::addMenuTexts(kTexts, int(std::size(kTexts)))) {
            if (!g_noText) util::log("Tattoo Anywhere: no text for Remove Tattoo");
            g_noText = true;
            return;
        }
        const uint64_t text = vh::invoke<uint64_t>(0x2383CE86E9D52467ull, 0, kRemoveText, 0);  // _CREATE_LOCALIZED_TEXT
        if (!text || !callShared(kPromptText, {p.model, text})) return;
        g_textOn = p.model;
    }
    const bool ok = callShared(kPromptShown, {p.model, on}) && callShared(kPromptOn, {p.model, on});
    util::log("Tattoo Anywhere: Remove Tattoo %s for %08X%s", on ? "shown" : "hidden", p.item, ok ? "" : ": FAILED");
}
bool tilesAgain() {
    const Page p = pageNow();
    const auto tryOn = p.at ? read<uintptr_t>(p.at + 0x40) : 0;
    const auto type = uintptr_t(read<uint64_t>(tryOn) & kObjectTypeMask);
    if (!tryOn || !typeOk(type) || read<uint64_t>(type + 0x10) != kTryOnHash || !callShared(kForgetLooks, {tryOn, 0})) return false;
    const auto goods = p.at ? read<uintptr_t>(p.at + 0x48) : 0;
    return goods && callShared(kReload, {goods, 0});
}
std::set<uint32_t> g_had, g_gone;  // the tattoos you wear; those that went since the last purchase was done
double g_wornNext = 0, g_settled = 0;
bool g_known = false;  // g_had was read since the menu opened
void putBack(const std::set<uint32_t>& gone) {
    const Ped me = game::me();
    for (const uint32_t item : gone) {
        inv::Found f;
        if (youWear(item) || !youOwn(item, &f)) continue;
        metaped::PieceKey k;
        bool on = false;
        if (metaped::pieceKey(me, item, &k)) {
            for (int i = 0; i < 60 && metaped::pieceLoaded(k) == 0; ++i) {
                if (i == 0) metaped::requestPiece(k, nullptr);
                WAIT(0);
            }
            on = metaped::pieceLoaded(k) == 1 && metaped::wearPiece(me, k);
        }
        util::log("Tattoo Anywhere: %08X went off you with a purchase, but is still yours: %s", item, on ? "on again" : "FAILED to put it on again");
    }
}
void afterPurchase(double now) {
    if (now < g_wornNext) return;
    g_wornNext = now + 0.05;
    std::vector<metaped::Worn> w;
    if (!metaped::worn(game::me(), &w) || w.empty()) return;
    std::set<uint32_t> on;
    for (const auto& x : w) if (x.item && isTattoo(x.cat)) on.insert(x.item);
    for (const uint32_t i : g_had) if (!on.count(i)) g_gone.insert(i);
    if (g_known && std::any_of(on.begin(), on.end(), [](uint32_t i) { return !g_had.count(i); })) g_settled = now + 0.25;
    g_had = on;
    g_known = true;
    if (g_settled <= 0 || now < g_settled) return;
    if (!jobs::post("Tattoo Anywhere", [gone = g_gone] {
        putBack(gone);
        if (!tilesAgain()) util::log("Tattoo Anywhere: the tiles stay as they were");
    })) return;  // the queue is full: again with the next look
    g_settled = 0;
    g_look = 0;
    g_gone.clear();
}
void takeOff(uint32_t item) {
    const Ped me = game::me();
    const int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(me);
    inv::Found f;
    const bool owned = youOwn(item, &f);
    std::string why;
    const bool worn = youWear(item), off = metaped::removeItem(me, item, &why);
    if (worn && !off) return util::log("Tattoo Anywhere: %08X didn't come off you: %s. It stays yours", item, why.c_str());
    const int out = owned ? wallet::removeItemAt(me, item, f.guid) : -2;
    if (owned && out != 0) wardrobe::equip(inv, f.guid, false, 0xC2BB4AFAu);  // kept, but not worn
    // the page takes the same item for bought already
    const Page p = pageNow();
    if (p.at && read<uint32_t>(p.at + 0xA4) == item) {
        write64(p.at + 0xA0, read<uint32_t>(p.at + 0xA0));
        write64(p.at + 0xA8, read<uint64_t>(p.at + 0xA8) & ~(8ull << 32));
    }
    inv::Found still;
    for (int i = 0; out == 0 && i < 40 && inv::findMine(me, inv, item, &still); ++i) WAIT(0);
    const bool again = tilesAgain();
    util::log("Tattoo Anywhere: %08X removed: off you %s%s, inventory %d, tiles %s", item, off ? "yes" : "no: ", off ? "" : why.c_str(), out, again ? "again" : "as they were");
}
}  // namespace

void tattooRemoveTick(double now) {
    if (vmUncertain) return;
    afterPurchase(now);
    if (g_busy) return;
    const Page p = pageNow();
    if (!p.model) return;
    if (p.item != g_item || now > g_look) {
        g_item = p.item;
        g_yours = yours(p.item, now);
        g_look = now + 0.25;
    }
    if (shown(p) != g_yours || (g_yours && g_textOn != p.model)) {
        if (g_yours && g_noText) return;
        const bool on = g_yours;
        g_busy = jobs::post("Tattoo Anywhere", [on] {
            const Page q = pageNow();
            if (q.model && q.item == g_item) prompt(q, on);
            g_busy = false;
        });
        return;
    }
    static bool s_held = false;
    util::Pad pad;
    const bool held = ui::keyDown('E') || (util::padState(&pad) && (pad.buttons & 0x8000));  // Y, as the prompt shows
    const bool press = held && !s_held;
    s_held = held;
    if (!press || !g_yours) return;
    g_look = 0;
    g_busy = jobs::post("Tattoo Anywhere", [item = p.item] {
        takeOff(item);
        for (int i = 0; i < 20 && youWear(item); ++i) WAIT(50);
        g_busy = false;
    });
}
void tattooRemoveOff() {
    g_textOn = 0;
    g_item = 0;
    g_yours = g_busy = g_known = false;
    g_had.clear();
    g_gone.clear();
    g_settled = 0;
}
}  // namespace nativeWardrobe
#endif
