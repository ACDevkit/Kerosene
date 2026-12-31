// Kerosene - simulator test for Skin (skin.cpp): the pages, a layer put on, kept on, taken off and put back, the tone, the
// scar pages, presets and skin.ini. A look's own layers (the hook on the game's layer reader), strengths, wetness and the
// game's limit of pieces only exist in the game itself.
#include "kerosene.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace skin { extern std::map<uint32_t, int> simStrengths; void simReload(); }
namespace metaped { extern bool simOn; extern std::vector<uint32_t> simLook; extern std::vector<uint64_t> simDefs; extern std::set<uint32_t> simNoLoad; extern std::function<bool(const Ped&, std::vector<Component>*)> simLookOf; }
namespace nativeWardrobe { void testBusy(bool on); }
void simOnWear(std::function<void(uint32_t)> fn);  // sim.cpp: called after a piece is put on
uint64_t simModel(const char* name);         // sim.cpp: a model's key
void simPiece(uint32_t item, uint32_t cat);  // sim.cpp: the category a piece goes on in
float simSweatOf(uint64_t ped);
uint64_t simPlayer(uint64_t ped);
float simSweat();                            // sim.cpp: what SET_PED_SWEAT was last given
void simBody(uint64_t model);                // sim.cpp: the player becomes another model
void simCopy(uint64_t copy, bool on);        // sim.cpp: the wardrobe's copy of the player

void skinTest(int& pass, int& fail, void (*frames)(int)) {
#define CHECK(cond, ...) do { if (cond) { ++pass; printf("  PASS  "); } else { ++fail; printf("  FAIL  "); } printf(__VA_ARGS__); printf("\n"); } while (0)
    auto row = [](int menu, const char* label) -> int {
        auto& it = ui::get(menu).items;
        for (size_t i = 0; i < it.size(); ++i) if (it[i].label == label) return int(i);
        return -1;
    };
    auto target = [&](int menu, const char* label) { const int r = menu < 0 ? -1 : row(menu, label); return r < 0 ? -1 : ui::get(menu).items[size_t(r)].target; };
    auto wears = [](uint32_t item) { return std::count(metaped::simDefs.begin(), metaped::simDefs.end(), uint64_t(item)); };
    auto wear = [](uint32_t item, uint32_t cat) { metaped::simLook.push_back(cat); metaped::simDefs.resize(metaped::simLook.size() - 1); metaped::simDefs.push_back(item); };
    auto drop = [](uint32_t item) {
        for (size_t i = metaped::simDefs.size(); i-- > 0;)
            if (metaped::simDefs[i] == item) metaped::simDefs.erase(metaped::simDefs.begin() + i), metaped::simLook.erase(metaped::simLook.begin() + i);
    };
    auto run = [&](int menu, const char* label) {
        const int r = row(menu, label);
        if (r >= 0) ui::get(menu).items[size_t(r)].fn();
        return r >= 0;
    };
    auto pick = [&](int menu, const char* label, int at) {  // a list row set to an option, as the arrow keys do
        const int r = row(menu, label);
        if (r < 0 || at >= int(ui::get(menu).items[size_t(r)].opts.size())) return false;
        *ui::get(menu).items[size_t(r)].i = at;
        ui::get(menu).items[size_t(r)].fn();
        return true;
    };

    auto slide = [&](int menu, const char* label, int v) {  // a number row set to a value
        const int r = row(menu, label);
        if (r < 0 || !ui::get(menu).items[size_t(r)].i) return false;
        *ui::get(menu).items[size_t(r)].i = v;
        ui::get(menu).items[size_t(r)].fn();
        return true;
    };

    const bool simWas = metaped::simOn;
    const std::vector<uint32_t> lookWas = metaped::simLook;
    const std::vector<uint64_t> defsWas = metaped::simDefs;

    // The data files: every layer the menu offers has a number, or the look's own one couldn't be told from the others.
    std::vector<std::pair<uint32_t, uint32_t>> items;  // category, item
    for (const std::string& l : util::readLines(util::dataDir() + L"skin_items.txt")) {
        const std::vector<std::string> f = util::split(l, '|');
        if (l.empty() || l[0] == '#' || f.size() < 2) continue;
        items.push_back({uint32_t(strtoul(f[0].c_str(), nullptr, 16)), uint32_t(strtoul(f[1].c_str(), nullptr, 16))});
    }
    std::vector<uint32_t> numbered;
    for (const std::string& l : util::readLines(util::dataDir() + L"skin_layer_numbers.txt"))
        if (!l.empty() && l[0] != '#') numbered.push_back(uint32_t(strtoul(l.c_str(), nullptr, 16)));
    std::sort(numbered.begin(), numbered.end());
    size_t bare = 0;
    for (const auto& i : items) {
        simPiece(i.second, i.first);
        if (i.first != 0x2B7F9BC8u && !std::binary_search(numbered.begin(), numbered.end(), i.second)) ++bare;
    }
    CHECK(items.size() > 1000 && bare == 0, "skin_items.txt: %zu layers, %zu without a layer number", items.size(), bare);
    auto first = [&](uint32_t cat, int n = 0) { for (const auto& i : items) if (i.first == cat && n-- == 0) return i.second; return 0u; };

    const uint32_t kTone = 0x2B7F9BC8u, kFreckBody = 0x6B8CCA4Bu, kFreckHead = 0x977963DFu;
    const uint32_t ownFreckle = first(kFreckHead), freckle = first(kFreckBody);
    metaped::simOn = true;
    metaped::simLook.clear(), metaped::simDefs.clear();
    wear(0, util::joaat("heads")), wear(0, util::joaat("basetops")), wear(0, util::joaat("basebottoms")), wear(ownFreckle, kFreckHead);

    const int wardrobe = target(target(0, "Player"), "Wardrobe");
    CHECK(wardrobe >= 0, "Player links to the Wardrobe");
    if (wardrobe < 0) return;
    ui::push(wardrobe);
    const int root = target(wardrobe, "Skin");
    CHECK(root >= 0 && ui::get(wardrobe).items[size_t(row(wardrobe, "Skin"))].badge == ui::Badge::Exp, "the Wardrobe has a Skin page (EXP)");
    if (root < 0) { ui::pop(); return; }
    ui::push(root);
    bool all = true;
    for (const char* r : {"Skin Tone", "Tan", "Pigmentation", "Complexion", "Injuries", "Environment", "Body Paint", "Special",
                          "Wetness & Sweat", "Active Layers", "Presets", "Restore Original"}) all = all && row(root, r) >= 0;
    CHECK(all, "Skin has the tone, the tan, the six groups, wetness, active layers, presets and Restore Original");
    frames(300);

    // A layer goes on once the cursor rests, stays on when the game takes it off, and None keeps it off.
    const int group = target(root, "Pigmentation");
    ui::push(group);
    const int freckles = target(group, "Freckles");
    ui::push(freckles);
    CHECK(pick(freckles, "Upper Body", 1), "Freckles has a list for the upper body");
    CHECK(!wears(freckle), "scrolling past a style doesn't put it on");
    frames(300);
    CHECK(wears(freckle) == 1 && wears(ownFreckle) == 1, "Freckles, upper body, Style 1 goes on; the body's own on the head stays");
    drop(freckle);
    frames(600);
    CHECK(wears(freckle) == 1, "the game takes it off (other clothes): it's put back");
    CHECK(pick(freckles, "Head", 0), "Freckles: None on the head");
    frames(300);
    CHECK(!wears(ownFreckle) && wears(freckle) == 1, "None takes the body's own layer off, the other part stays");
    wear(ownFreckle, kFreckHead);
    frames(600);
    CHECK(!wears(ownFreckle), "the game puts it on again: taken off again");
    CHECK(run(freckles, "Restore Own"), "Freckles: Restore Own");
    frames(400);
    CHECK(wears(ownFreckle) == 1 && !wears(freckle), "Restore Own: the body's own layer is back, the added one is off");

    // A strength changed before the style just picked is on belongs to that style, also while it's going on.
    const uint32_t freckle2 = first(kFreckBody, 1), freckle3 = first(kFreckBody, 2);
    pick(freckles, "Upper Body", 1);
    frames(400);
    pick(freckles, "Upper Body", 2);
    CHECK(slide(freckles, "Upper Body Strength", 60), "Freckles has a strength for the upper body");
    frames(400);
    CHECK(wears(freckle2) == 1 && !wears(freckle), "a strength set right after a style keeps the new style");
    pick(freckles, "Upper Body", 3);
    for (int i = 0; i < 120 && !jobs::busy(); ++i) frames(1);
    CHECK(jobs::busy(), "the style is going on");
    slide(freckles, "Strength, All Parts", 40);
    frames(500);
    CHECK(wears(freckle3) == 1 && !wears(freckle2), "a strength set while the style goes on keeps it too");

    // A strength moved while another job takes the layer off doesn't bring it back.
    run(freckles, "Remove All");
    for (int i = 0; i < 120 && !jobs::busy(); ++i) frames(1);
    slide(freckles, "Strength, All Parts", 70);
    frames(500);
    CHECK(!wears(freckle3), "a strength set during Remove All doesn't bring the layer back");

    // A pick is for the body it was made on.
    const uint64_t body = game::modelOf(game::me());
    pick(freckles, "Upper Body", 1);
    simBody(0xFBF1DAE41545B75Dull);  // Jason
    frames(200);
    CHECK(!wears(freckle), "a pick made just before a change of character isn't put on the new one");
    simBody(body);
    frames(300);
    pick(freckles, "Upper Body", 1);
    simBody(0xFBF1DAE41545B75Dull);
    slide(freckles, "Upper Body Strength", 50);
    frames(200);
    CHECK(!wears(freckle), "nor when its strength is moved after the change");
    simBody(body);
    frames(300);
    run(freckles, "Restore Own");
    frames(400);
    ui::pop(), ui::pop();

    // Sweat: held while it's locked, 0 included, and the game's own again once it's unlocked.
    const int wet = target(root, "Wetness & Sweat");
    ui::push(wet);
    auto lock = [&](bool on) { const int r = row(wet, "Lock Sweat"); *ui::get(wet).items[size_t(r)].b = on; ui::get(wet).items[size_t(r)].fn(); };
    slide(wet, "Sweat", 50), lock(true);
    frames(30);
    CHECK(simSweat() == 0.5f, "Lock Sweat holds the level (%.2f)", simSweat());
    slide(wet, "Sweat", 0);
    frames(400);
    CHECK(simSweat() == 0.0f, "locked at 0 it stays at 0 (%.2f)", simSweat());
    slide(wet, "Sweat", 50);
    frames(10);
    lock(false);
    frames(10);
    CHECK(simSweat() == -1.0f, "unlocked: the game's own sweat works again (%.2f)", simSweat());
    slide(wet, "Sweat", 50), lock(true);
    frames(10);
    const uint64_t was = simPlayer(0x9999);
    frames(10);
    CHECK(simSweatOf(was) == -1.0f && simSweatOf(0x9999) == 0.5f, "locked over a change of character: the one before is let go (%.2f), the new one held (%.2f)", simSweatOf(was), simSweatOf(0x9999));
    simPlayer(was);
    frames(10);
    skin::effectsOff();
    frames(10);
    CHECK(simSweat() == -1.0f, "Turn Everything Off lets go of the sweat (%.2f)", simSweat());
    run(wet, "Clear Sweat");
    frames(5);
    CHECK(simSweat() == 0.0f, "Clear Sweat holds it at 0 for a moment (%.2f)", simSweat());
    simPlayer(0x8899);  // Lucia
    frames(10);
    CHECK(simSweatOf(was) == -1.0f && simSweatOf(0x8899) == -99.0f, "switched in that moment: the one before is let go (%.2f), the new one's sweat isn't touched (%.2f)", simSweatOf(was), simSweatOf(0x8899));
    simPlayer(was);
    frames(10);
    run(wet, "Clear Sweat");
    frames(5);
    skin::simReload();
    frames(30);
    CHECK(simSweat() == -1.0f, "a reload in that moment: the game's own sweat works again (%.2f)", simSweat());
    ui::pop();

    // Scars: burn scars are a page of their own; each scar on the arms is a layer to itself, so they add up.
    const int injuries = target(root, "Injuries");
    ui::push(injuries);
    const int arms = target(injuries, "Scars, Arms"), torso = target(injuries, "Scars, Torso");
    CHECK(target(injuries, "Burn Scars") >= 0 && arms >= 0 && torso >= 0 && target(injuries, "Severe Burns") >= 0, "Injuries has Burn Scars, Scars on the arms and torso, and Severe Burns");
    ui::push(arms);
    const char* scars[] = {"Right Arm 1", "Right Arm 2", "Right Arm 3", "Right Arm 4", "Left Arm 1", "Left Arm 2", "Left Arm 3", "Left Arm 4", "Left Hand"};
    int lists = 0;
    for (const char* s : scars) lists += pick(arms, s, 1) ? 1 : 0;
    frames(1500);
    int on = 0;
    for (uint32_t c : {0x834701CBu, 0x4758F393u, 0xEFDBB318u, 0xA7D9CAF0u, 0x5349DE06u, 0x41983AA3u, 0xD7D99404u, 0xEFFC976Du, 0xB4C0E4BEu}) on += wears(first(c)) == 1 ? 1 : 0;
    CHECK(lists == 9 && on == 9, "Scars, Arms: %d lists, %d scars on together", lists, on);
    CHECK(run(arms, "Remove All"), "Scars, Arms: Remove All");
    frames(400);
    on = 0;
    for (uint32_t c : {0x834701CBu, 0x5349DE06u, 0xB4C0E4BEu}) on += wears(first(c)) ? 1 : 0;
    CHECK(on == 0, "Remove All takes them all off (%d left)", on);
    ui::pop();
    ui::push(torso);
    CHECK(pick(torso, "Right Side", 2) && pick(torso, "Left Side", 3), "Scars, Torso has a list for each side");
    frames(500);
    CHECK(wears(first(0x7900BAE7u, 1)) == 1 && wears(first(0x6BAA89F8u, 2)) == 1, "a scar on each side of the torso");
    ui::pop(), ui::pop();

    // The tone, then a preset of all of it.
    const int tone = target(root, "Skin Tone");
    ui::push(tone);
    CHECK(pick(tone, "Group", 0), "Skin Tone has groups");
    frames(5);
    CHECK(pick(tone, "Tone", 4), "Skin Tone has tones");
    frames(500);
    uint32_t toneOn = 0;
    for (size_t i = 0; i < metaped::simLook.size(); ++i) if (metaped::simLook[i] == kTone) toneOn = uint32_t(metaped::simDefs[i]);
    CHECK(toneOn != 0 && wears(first(0x7900BAE7u, 1)) == 1, "a tone goes on (%08X) and the layers over it are still there", toneOn);
    CHECK(pick(tone, "Group", 1), "Skin Tone has another group");
    frames(5);
    CHECK(*ui::get(tone).items[size_t(row(tone, "Group"))].i == 1, "the group picked after a tone stays");
    // A switch of character right after a tone: the layers over it go on again on the body that got it, once it's played again.
    auto over = [&] {  // 1: the scar went on after the tone, 0: before it, -1: one of them isn't on
        const auto& d = metaped::simDefs;
        const auto& l = metaped::simLook;
        const auto cat = std::find(l.begin(), l.end(), kTone);
        const auto scar = std::find(d.begin(), d.end(), uint64_t(first(0x7900BAE7u, 1)));
        return cat == l.end() || scar == d.end() ? -1 : scar - d.begin() > cat - l.begin() ? 1 : 0;
    };
    CHECK(over() == 1, "the layers went on again over the tone");
    pick(tone, "Tone", 3);
    for (int i = 0; i < 300 && (jobs::busy() || over() != 0); ++i) frames(1);
    CHECK(over() == 0, "another tone goes on, the layers are still under it");
    const uint64_t jason = simPlayer(0x8899);
    frames(300);
    CHECK(over() == 0, "switched meanwhile: nothing is put on again on the new character");
    simPlayer(jason);
    frames(300);
    CHECK(over() == 1, "back on the first one: the layers go on again over the tone");
    for (size_t i = 0; i < metaped::simLook.size(); ++i) if (metaped::simLook[i] == kTone) toneOn = uint32_t(metaped::simDefs[i]);
    ui::pop();
    const int presets = target(root, "Presets");
    ui::push(presets);
    const int save = target(presets, "Save Current As...");
    ui::push(save);
    CHECK(run(save, "Save Current As Preset 1"), "Presets: saved in slot 1");
    frames(10);
    ui::pop(), ui::pop();
    CHECK(run(root, "Restore Original"), "Restore Original");
    frames(600);
    CHECK(wears(ownFreckle) == 1 && !wears(toneOn) && !wears(first(0x7900BAE7u, 1)) && !wears(first(0x6BAA89F8u, 2)),
          "Restore Original: the body's own layer only, the tone and the scars are off");
    ui::push(presets);
    CHECK(run(presets, "Wear Preset 1"), "Presets: Wear Preset 1");
    frames(900);
    CHECK(wears(toneOn) == 1 && wears(first(0x7900BAE7u, 1)) == 1 && wears(first(0x6BAA89F8u, 2)) == 1 && wears(ownFreckle) == 1, "the preset brings the tone and every layer back");

    // A preset of a bare skin takes everything off.
    util::writeFile(util::dataDir() + L"skin_preset_2.txt", "# Kerosene Skin Preset\n");
    ui::refresh();
    frames(5);
    drop(toneOn), drop(first(0x7900BAE7u, 1));  // the game took them off a moment ago: they aren't brought back either
    CHECK(run(presets, "Wear Preset 2"), "Presets: Wear Preset 2, a bare skin");
    frames(900);
    CHECK(!wears(toneOn) && !wears(first(0x7900BAE7u, 1)) && !wears(ownFreckle), "a bare skin takes the tone and every layer off");
    CHECK(run(presets, "Wear Preset 1"), "Presets: Wear Preset 1 again");
    frames(900);
    ui::pop();

    // skin.ini holds the changes and what was there before; Reset Kerosene lets go of the changes.
    auto ini = [](const char* key) {
        util::Ini f;
        f.load(util::dataDir() + L"skin.ini");
        return f.get(key) + f.get(std::string(key == std::string("own") ? "own.0" : "skin.0")) + f.get(std::string(key == std::string("own") ? "own.1" : "skin.1"));
    };
    CHECK(ini("skin").find("7900BAE7") != std::string::npos && ini("own").find("977963DF") != std::string::npos, "skin.ini keeps the changes and the character's own skin");
    // A reload of the plugin: the strengths the game itself had come from skin.ini, not from what Skin left in the game.
    const uint32_t strong = first(kFreckBody, 3);
    skin::simStrengths[strong] = 20;
    ui::push(target(root, "Pigmentation")), ui::push(freckles);
    pick(freckles, "Upper Body", 4), slide(freckles, "Upper Body Strength", 90);
    frames(500);
    CHECK(wears(strong) == 1 && skin::simStrengths[strong] == 90, "a style at 90%% (the game had 20%%, now %d%%)", skin::simStrengths[strong]);
    ui::pop(), ui::pop();
    skin::simReload();
    frames(300);
    CHECK(wears(strong) == 1 && skin::simStrengths[strong] == 90, "after a reload it stays on at 90%%");
    CHECK(run(root, "Restore Original"), "Restore Original after the reload");
    frames(900);
    CHECK(skin::simStrengths[strong] == 20, "the game's own strength is back after a reload (%d%%)", skin::simStrengths[strong]);
    // The same as another ped: what it had before Skin changed it, not what Skin left on it.
    simPlayer(0x9999);
    drop(freckle), wear(strong, kFreckBody);
    ui::push(target(root, "Pigmentation")), ui::push(freckles);
    pick(freckles, "Upper Body", 1);
    frames(500);
    ui::pop(), ui::pop();
    CHECK(wears(freckle) == 1 && !wears(strong), "a ped's own freckles changed");
    skin::simReload();
    frames(300);
    ui::push(target(root, "Pigmentation")), ui::push(freckles);
    CHECK(run(freckles, "Restore Own"), "Restore Own after the reload");
    frames(900);
    CHECK(!wears(freckle) && wears(strong) == 1 && skin::simStrengths[strong] == 20, "a ped gets its own layer back after a reload (at %d%%)", skin::simStrengths[strong]);
    ui::pop(), ui::pop();
    drop(strong);
    // A body without a single layer of its own: that's its own skin too, after a reload as well. Another ped, then Lucia.
    const std::vector<uint32_t> lookThen = metaped::simLook;
    const std::vector<uint64_t> defsThen = metaped::simDefs;
    for (const uint64_t who : {uint64_t(0x9998), uint64_t(0x8899)}) {
        const char* name = who == 0x8899 ? "Lucia" : "another ped";
        simPlayer(who);
        metaped::simLook.clear(), metaped::simDefs.clear();
        wear(0, util::joaat("heads")), wear(0, util::joaat("basetops")), wear(0, util::joaat("basebottoms"));
        frames(300);
        ui::push(target(root, "Pigmentation")), ui::push(freckles);
        pick(freckles, "Upper Body", 1);
        frames(500);
        CHECK(wears(freckle) == 1, "a bare skin gets freckles (%s)", name);
        skin::simReload();
        frames(300);
        run(freckles, "Restore Own");
        frames(900);
        CHECK(!wears(freckle), "Restore Own after a reload: bare again (%s)", name);
        ui::pop(), ui::pop();
    }
    metaped::simLook = lookThen, metaped::simDefs = defsThen;
    simPlayer(was);
    frames(300);
    // A layer the game refuses: the strength it was asked at doesn't stay on the bodies that wear it.
    const uint32_t refused = first(kFreckBody, 4);
    skin::simStrengths[refused] = 30;
    metaped::simNoLoad.insert(refused);
    ui::push(target(root, "Pigmentation")), ui::push(freckles);
    pick(freckles, "Upper Body", 5), slide(freckles, "Upper Body Strength", 80);
    frames(2500);
    CHECK(!wears(refused) && skin::simStrengths[refused] == 30, "a refused layer keeps the game's strength (%d%%)", skin::simStrengths[refused]);
    metaped::simNoLoad.erase(refused);
    // The same on the wardrobe's copy: the game's strength (a new run of it) stays when the layer goes on neither of them.
    pick(freckles, "Upper Body", 5), slide(freckles, "Upper Body Strength", 80);
    frames(600);
    CHECK(wears(refused) == 1 && skin::simStrengths[refused] == 80, "a layer at 80%%, its game value 30%%");
    metaped::simNoLoad.insert(refused);
    drop(refused), skin::simStrengths[refused] = 30;
    const std::vector<uint32_t> copyLook = metaped::simLook;
    const std::vector<uint64_t> copyDefs = metaped::simDefs;
    metaped::simLookOf = [&](const Ped& p, std::vector<metaped::Component>* out) {
        if (p.a != 0x8787) return false;
        out->clear();
        for (size_t i = 0; i < copyLook.size(); ++i) {
            metaped::Component c;
            c.cat = copyLook[i], c.def = i < copyDefs.size() && copyDefs[i] ? copyDefs[i] : copyLook[i];
            out->push_back(c);
        }
        return true;
    };
    simCopy(0x8787, true);
    frames(6000);
    CHECK(!wears(refused) && skin::simStrengths[refused] == 30, "the wardrobe's copy doesn't get it either: the game's strength is back (%d%%)", skin::simStrengths[refused]);
    simCopy(0x8787, false);
    metaped::simLookOf = nullptr;
    metaped::simNoLoad.erase(refused);
    run(freckles, "Restore Own");
    frames(900);
    // The game switches characters while a style goes on: the change is kept for the one it was picked on.
    pick(freckles, "Upper Body", 1);
    for (int i = 0; i < 120 && !jobs::busy(); ++i) frames(1);
    CHECK(jobs::busy(), "a style is going on");
    const uint64_t before = simPlayer(0x8899);  // Jason to Lucia
    frames(400);
    auto has = [&](const char* key) {
        util::Ini f;
        f.load(util::dataDir() + L"skin.ini");
        return f.get(key).find(util::fmt("%08X", freckle)) != std::string::npos;
    };
    CHECK(has("skin.1") && !has("skin.0"), "switched meanwhile: skin.ini has it for Jason, not for Lucia");
    simPlayer(before);
    frames(900);
    // The same during Restore Original: the game's save is written again for the character that got their own skin back.
    auto restored = [](const char* who) {
        int n = 0;
        for (const std::string& l : util::readLines(util::dataDir() + L"keep_changes.log")) n += l.find(std::string(who) + " changed (Skin restored)") != std::string::npos ? 1 : 0;
        return n;
    };
    // Switched before it starts: nothing at all has changed, the lock on the sweat neither.
    auto sweatRow = [&] { ui::push(wet); const bool on = *ui::get(wet).items[size_t(row(wet, "Lock Sweat"))].b; ui::pop(); return on; };
    ui::push(wet), slide(wet, "Sweat", 50), lock(true), ui::pop();
    frames(10);
    run(root, "Restore Original");
    simPlayer(0x8899);
    frames(300);
    simPlayer(before);
    frames(300);
    CHECK(wears(freckle) && sweatRow() && simSweatOf(before) == 0.5f, "switched before Restore Original starts: the layer and the sweat stay as they were (%.2f)", simSweatOf(before));
    const int jasons = restored("Jason"), lucias = restored("Lucia");
    CHECK(wears(freckle) && run(root, "Restore Original"), "Restore Original");
    for (int i = 0; i < 120 && wears(freckle); ++i) frames(1);
    CHECK(!wears(freckle) && jobs::busy(), "a switch while it's at work");
    simPlayer(0x8899);
    frames(400);
    CHECK(restored("Jason") == jasons + 1 && restored("Lucia") == lucias, "the save is written again for Jason (%d), not for Lucia (%d)", restored("Jason") - jasons, restored("Lucia") - lucias);
    CHECK(!sweatRow(), "and the sweat is let go");
    // That write waits for Jason, also when the game itself saves meanwhile, or the switch comes just before it.
    auto logged = [](const char* what) {
        int n = 0;
        for (const std::string& l : util::readLines(util::dataDir() + L"keep_changes.log")) n += l.find(what) != std::string::npos ? 1 : 0;
        return n;
    };
    CHECK(wardrobe::saveWritePending(1), "as Lucia: Jason's look still has to be written");
    wardrobe::writeForSave();
    frames(30);
    CHECK(wardrobe::saveWritePending(1), "a save of the game's as Lucia doesn't drop it");
    const int kept = logged("Jason's look kept for the save"), written = logged("Jason's changes written for the save");
    simPlayer(before);
    wardrobe::writeForSave();  // asked for here, it starts in the next frame
    const bool started = logged("Jason's changes written for the save") == written + 1;
    simPlayer(0x8899);
    frames(300);
    CHECK(started && logged("Jason's look kept for the save") == kept && wardrobe::saveWritePending(1), "switched just before the write starts: it waits");
    simPlayer(before);
    frames(1200);
    CHECK(logged("Jason's look kept for the save") == kept + 1 && !wardrobe::saveWritePending(1), "Jason again: his own skin is in the save");
    ui::pop(), ui::pop();
    ui::push(presets);
    CHECK(run(presets, "Wear Preset 1"), "Wear Preset 1 for the reset");
    frames(900);
    ui::pop();
    // Reset while a pick goes on: the reset's job comes after it, so the pick can't bring a change back.
    ui::push(target(root, "Pigmentation")), ui::push(freckles);
    pick(freckles, "Upper Body", 1);
    for (int i = 0; i < 120 && !jobs::busy(); ++i) frames(1);
    CHECK(jobs::busy() && jobs::post("reset", [] { skin::resetAll(); }), "Reset Kerosene pressed while a style goes on");
    ui::pop(), ui::pop();
    frames(400);
    CHECK(ini("skin").empty(), "Reset Kerosene: no change is held any more");
    drop(toneOn);
    frames(600);
    CHECK(!wears(toneOn), "and nothing is put back on");

    // 0.15.5: 64 pieces are all the game can hold on one ped.
    auto fill = [&](size_t upTo) { for (uint32_t n = 1; metaped::simLook.size() < upTo; ++n) wear(0x51000000u + n, 0x52000000u + n); };
    auto empty = [&] { for (uint32_t n = 1; n < 64; ++n) drop(0x51000000u + n); };
    drop(freckle), drop(freckle2), drop(freckle3);
    frames(300);
    ui::push(target(root, "Pigmentation")), ui::push(freckles);
    fill(64);
    pick(freckles, "Upper Body", 1);
    frames(900);
    CHECK(!wears(freckle) && metaped::simLook.size() == 64, "64 pieces on: a new layer doesn't go on (%zu)", metaped::simLook.size());
    empty();
    frames(300);
    pick(freckles, "Upper Body", 1);
    frames(400);
    CHECK(wears(freckle) == 1, "with room again it does");
    fill(64);
    pick(freckles, "Upper Body", 2);
    frames(900);
    CHECK(wears(freckle2) == 1 && !wears(freckle) && metaped::simLook.size() == 64, "64 pieces on: another style takes the place of the one before (%zu)", metaped::simLook.size());
    metaped::simNoLoad.insert(freckle3);
    pick(freckles, "Upper Body", 3);
    frames(1200);
    CHECK(wears(freckle2) == 1 && !wears(freckle3) && metaped::simLook.size() == 64, "one the game doesn't load leaves the one before on");
    metaped::simNoLoad.erase(freckle3);
    pick(freckles, "Upper Body", 2);
    frames(900);
    simOnWear([&](uint32_t item) { if (item == freckle3) drop(freckle3); });
    pick(freckles, "Upper Body", 3);
    frames(1200);
    simOnWear(nullptr);
    CHECK(wears(freckle2) == 1 && !wears(freckle3) && metaped::simLook.size() == 64, "one the game takes off again: the one before, taken off to make room, is back");
    empty();

    // The game's own shop menu, open where you stand: it dresses the player itself, so Skin waits.
    nativeWardrobe::testBusy(true);
    drop(freckle2);
    frames(900);
    CHECK(!wears(freckle2), "a shop menu of the game's open: nothing is put back on");
    nativeWardrobe::testBusy(false);
    frames(900);
    CHECK(wears(freckle2) == 1, "closed: the layer is back");
    run(freckles, "Restore Own");
    frames(600);
    ui::pop(), ui::pop();

    // 0.15.5 (#494): someone Kerosene leaves alone. Neither the skin nor the sweat, and what was held before is let go.
    ui::push(wet), slide(wet, "Sweat", 50), lock(true), ui::pop();
    frames(10);
    CHECK(simSweat() == 0.5f, "the sweat is held (%.2f)", simSweat());
    const uint64_t grownUp = game::modelOf(game::me());
    simBody(simModel("cs_tomas_kid"));
    frames(60);
    CHECK(metaped::handsOff(game::me()) && simSweat() == -1.0f, "a character left alone: the sweat is let go (%.2f)", simSweat());
    const std::vector<uint64_t> asMade = metaped::simDefs;
    ui::push(target(root, "Pigmentation")), ui::push(freckles);
    pick(freckles, "Upper Body", 1);
    frames(400);
    run(freckles, "Remove All");
    frames(400);
    ui::pop(), ui::pop();
    run(root, "Restore Original");
    frames(400);
    CHECK(metaped::simDefs == asMade, "no layer goes on or off");
    simBody(grownUp);
    frames(300);
    ui::push(wet), lock(false), ui::pop();

    ui::pop(), ui::pop();
    metaped::simOn = simWas, metaped::simLook = lookWas, metaped::simDefs = defsWas;
    frames(30);
#undef CHECK
}
