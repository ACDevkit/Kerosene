// Kerosene - simulator test for Body Shape (bodyshape.cpp): the menu, each character's own settings and bodyshape.ini.
// The game-side part (body controls, size, the pose hook) only runs in the game itself (MSVC build, game 1.0.2.1);
// here bodyshape::simSet makes the menu act as if the game were there.
#include "kerosene.h"
#include "bodyshape.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// A file in the Kerosene folder for the standard library, which (unlike the Win32 shim) takes no '\' on Linux.
static std::filesystem::path dataPath(const char* name) {
    std::string path = util::toUtf8(util::dataDir()) + name;
    for (char& c : path) if (c == '\\') c = '/';
    return path;
}
static std::string readIni() {
    std::ifstream in(dataPath("bodyshape.ini"), std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), {});
}

std::string lastNote();  // sim.cpp: the last notification

void bodyshapeTest(int& pass, int& fail, void (*frames)(int)) {
#define CHECK(cond, ...) do { if (cond) { ++pass; printf("  PASS  "); } else { ++fail; printf("  FAIL  "); } printf(__VA_ARGS__); printf("\n"); } while (0)
    auto row = [](int menu, const char* label) -> int {
        auto& it = ui::get(menu).items;
        for (size_t i = 0; i < it.size(); ++i) if (it[i].label == label) return int(i);
        return -1;
    };
    // Player > Wardrobe > Body Shape
    const int playerRow = row(0, "Player");
    const int player = playerRow >= 0 ? ui::get(0).items[playerRow].target : -1;
    const int home = player >= 0 ? row(player, "Wardrobe") : -1;
    CHECK(home >= 0, "Player links to the Wardrobe");
    if (home < 0) return;
    const int wardrobe = ui::get(player).items[home].target;
    ui::push(wardrobe);
    int link = row(wardrobe, "Body Shape");
    CHECK(link >= 0 && ui::get(wardrobe).items[link].type == ui::Type::Link && ui::get(wardrobe).items[link].badge == ui::Badge::Exp,
          "the Wardrobe has a Body Shape page (EXP)");
    if (link < 0) { ui::pop(); return; }
    const int root = ui::get(wardrobe).items[link].target;

    // Without the game: the page says why and offers nothing to change.
    bodyshape::simSet(false, 1);
    ui::push(root);
    CHECK(row(root, "Not Available") >= 0 && row(root, "Body Fat") < 0, "without game build 1.0.2.1 the page says it isn't available");
    ui::pop();

    auto at = [&](int menu, const char* label) -> ui::Item& { return ui::get(menu).items[size_t(row(menu, label))]; };
    auto near_ = [](float a, float b) { return std::fabs(a - b) < 0.06f; };

    // Before the character's own values are read: no slider that would show or set a wrong value.
    bodyshape::simSet(true, 1);
    bodyshape::simOwn(1, 0.f, {});
    ui::push(root);
    CHECK(row(root, "Own Values") >= 0 && row(root, "Body Fat") < 0 && row(root, "Body Size") < 0 && row(root, "Random Body") < 0 && row(root, "Chest") >= 0,
          "own values not read yet: the page says so instead of showing 0");
    ui::push(ui::get(root).items[size_t(row(root, "Chest"))].target);
    CHECK(ui::get(ui::currentMenu()).items.size() == 1 && row(ui::currentMenu(), "Own Values") == 0, "and so does a body page");
    ui::pop(); ui::pop();

    // Lucia
    bodyshape::simOwn(1, 0.942f, {{"butt_fat", 0.3f}, {"belly_fat", 0.1f}, {"neck_fat-", 0.2f}, {"calf_muscle?", 0.4f}});
    bodyshape::simOwn(0, 1.027f, {{"back_muscle", 0.75f}, {"neck_muscle", 0.6f}, {"biceps", 0.86f}});
    ui::push(root);
    CHECK(ui::get(root).items[row(root, "Character")].value() == "Lucia", "the page names the character played (Lucia)");
    const char* rows[] = {"Body Fat", "Body Muscle", "Body Size", "Stand Straight When Taller", "Chest", "Belly & Waist", "Hips & Butt", "Legs",
                          "Arms & Shoulders", "Back & Neck", "Face Shape", "Clothes Fit", "Bounce", "Random Body", "Reset Body", "Reset Everything"};
    bool all = true;
    for (const char* r : rows) all = all && row(root, r) >= 0;
    CHECK(all, "Body Shape has the whole-body rows, the six body pages, face, fit, bounce and the resets");
    { auto& size = ui::get(root).items[row(root, "Body Size")];
      CHECK(size.fmin == 0.942f && size.fmax == 1.25f && *size.f == 0.942f, "Body Size shows the character's own size and never goes below it (%.3f..%.3f)", size.fmin, size.fmax); }
    { auto& fat = ui::get(root).items[row(root, "Body Fat")];
      CHECK(near_(*fat.f, 20.f / 12), "Body Fat shows the average of her 12 parts (%.2f%%)", *fat.f);
      *fat.f += 50.f; fat.fn(); }
    const int chest = ui::get(root).items[row(root, "Chest")].target;
    ui::push(chest);
    CHECK(row(chest, "Chest Fat") >= 0 && near_(*ui::get(chest).items[row(chest, "Chest Fat")].f, 50.f) && *ui::get(chest).items[row(chest, "Chest Muscle")].f == 0.f,
          "Body Fat moves every fat slider (chest fat 50%%) and leaves the muscle alone");
    CHECK(ui::get(chest).items[row(chest, "Breast Size")].fmin == -100.f && ui::get(chest).items[row(chest, "Chest Muscle")].fmin == -50.f &&
          ui::get(chest).items[row(chest, "Breast Size")].fmax == 150.f,
          "a slider with a less input goes left to -100%%, one without to -50%%");
    { auto& bs = ui::get(chest).items[row(chest, "Breast Size")]; *bs.f = 35.f; bs.fn(); }
    ui::pop();
    ui::push(at(root, "Hips & Butt").target);
    CHECK(near_(*at(ui::currentMenu(), "Butt Fat").f, 80.f) && at(ui::currentMenu(), "Butt Fat").desc.find("30%") != std::string::npos,
          "the others keep their distance: butt fat, 30%% her own, is at 80%%, and the row says what her own is");
    ui::pop();
    { auto& sz = ui::get(root).items[row(root, "Body Size")]; *sz.f = 0.942f * 1.1f; sz.fn(); }

    // Body Values: what the game has, as applyBody writes it
    const int values = at(root, "Body Values").target;
    ui::push(values);
    CHECK(at(values, "Butt Fat").value() == "80%, own 30%, +50%" && at(values, "Neck Fat").value() == "30%, own -20%, +50%" &&
          at(values, "Butt Muscle").value() == "0%, own 0%, +0%", "Body Values: now, own and the difference (%s)", at(values, "Neck Fat").value().c_str());
    CHECK(at(values, "Body Size").value() == "1.036, own 0.942, +0.094" && at(values, "Body Fat").value() == "52%, own 2%, +50%",
          "and for the size and the averages (%s; %s)", at(values, "Body Size").value().c_str(), at(values, "Body Fat").value().c_str());
    at(values, "Export").fn();
    ui::pop();
    { std::string text;
      for (const auto& e : std::filesystem::directory_iterator(dataPath("exports")))
          if (e.path().filename().string().rfind("body_", 0) == 0) { std::ifstream in(e.path(), std::ios::binary); text.assign(std::istreambuf_iterator<char>(in), {}); }
      const size_t from = text.find("calf_muscle ");
      const std::string line = from == std::string::npos ? "" : text.substr(from, text.find('\r', from) - from);
      CHECK(line.find("0.4000") != std::string::npos && line.find('?') != std::string::npos, "Export lists a control whose own value isn't known (%s)", line.c_str()); }

    // A control the game keeps setting back: the slider keeps what was picked and says it isn't held
    { const int hips = at(root, "Hips & Butt").target;
      auto says = [&](int page, const char* label) { return at(page, label).desc.find("The game keeps setting") != std::string::npos; };
      ui::push(hips);
      const bool before = says(hips, "Butt Fat");
      bodyshape::simLetGo("butt_fat");
      const bool one = says(hips, "Butt Fat"), other = says(hips, "Hip Fat"), unset = says(hips, "Butt Muscle");
      ui::pop();
      ui::refresh();
      const bool fat = says(root, "Body Fat"), muscle = says(root, "Body Muscle");
      bodyshape::simLetGo("");
      CHECK(!before && one && !other && !unset && fat && !muscle && !says(root, "Body Fat"), "a control left to the game: its row and its average say so, the others don't");
      auto names = [&](int page, const char* label) { return at(page, label).desc.find("Another mod sets this body") != std::string::npos; };
      bodyshape::simLetGo("butt_fat", true);
      const bool mod = names(root, "Body Fat") && !says(root, "Body Fat");
      bodyshape::simLetGo("butt_fat");
      const bool game = says(root, "Body Fat") && !names(root, "Body Fat");
      bodyshape::simLetGo("");
      CHECK(mod && game, "when another mod holds the body, the row names that and not the game"); }

    const int face = ui::get(root).items[row(root, "Face Shape")].target;
    ui::push(face);
    CHECK(row(face, "Head") >= 0 && row(face, "Eyes") >= 0 && row(face, "Random Face") >= 0 && row(face, "Reset Face") >= 0, "Face Shape lists its sections");
    const int eyes = ui::get(face).items[row(face, "Eyes")].target;
    ui::push(eyes);
    CHECK(row(eyes, "Eye Size") >= 0 && ui::get(eyes).items[row(eyes, "Eye Size")].fmax == 100.f, "the face sliders run -100..100%% of their (capped) range");
    { auto& es = ui::get(eyes).items[row(eyes, "Eye Size")]; *es.f = 40.f; es.fn(); }
    ui::pop(); ui::pop();
    const int fit = ui::get(root).items[row(root, "Clothes Fit")].target;
    ui::push(fit);
    CHECK(ui::get(fit).items[row(fit, "Shoulder Width")].fmin == 0.f && ui::get(fit).items[row(fit, "Clothes at the Chest")].fmin == -6.f,
          "clothes fit: the clothes go in or out, shoulders and arms only longer");
    ui::pop();
    const int bounce = ui::get(root).items[row(root, "Bounce")].target;
    ui::push(bounce);
    CHECK(*ui::get(bounce).items[row(bounce, "Breast Bounce")].f == 0.f && *ui::get(bounce).items[row(bounce, "Bounce Softness")].f == 50.f, "bounce starts off");
    ui::pop();
    frames(150);  // the file is written a moment after the last change

    // Jason has his own settings.
    bodyshape::simSet(true, 0);
    ui::refresh();
    CHECK(ui::get(root).items[row(root, "Character")].value() == "Jason", "switching character: the page names Jason");
    ui::push(chest);
    CHECK(*ui::get(chest).items[row(chest, "Chest Fat")].f == 0.f && *ui::get(chest).items[row(chest, "Breast Size")].f == 0.f, "Jason has his own sliders (nothing of Lucia's)");
    ui::pop();
    const int back = at(root, "Back & Neck").target;
    ui::push(back);
    CHECK(near_(*at(back, "Back Muscle").f, 75.f) && near_(*at(back, "Neck Muscle").f, 60.f), "his back and neck muscle show 75%% and 60%%, not 0");
    ui::pop();

    // Body Muscle up to its end and back: the parts that waited at theirs fall in again
    { ui::Item mus = at(root, "Body Muscle");
      const float start = *mus.f;
      *mus.f = mus.fmax - 10; mus.fn();
      ui::push(back);
      const float top = *at(back, "Back Muscle").f, neck = *at(back, "Neck Muscle").f;
      ui::pop();
      *at(root, "Body Muscle").f = start; at(root, "Body Muscle").fn();
      ui::push(back);
      CHECK(near_(top, 150.f) && neck > 75.f && near_(*at(back, "Back Muscle").f, 75.f) && near_(*at(back, "Neck Muscle").f, 60.f),
            "Body Muscle near its end and back: 75%% and 60%% again (at the top %.0f%% and %.0f%%)", top, neck);
      { auto& bm = at(back, "Back Muscle"); *bm.f = 85.f; bm.fn(); }
      ui::pop();
      CHECK(near_(*at(root, "Body Muscle").f, start + 10.f / 14), "one part 10%% up: the average follows at once (%.2f%% -> %.2f%%)", start, *at(root, "Body Muscle").f); }

    // The game gives him another body (a new Weight Tier): the sliders start from that one, what's set stays.
    { const auto muscle = [&] { return *at(back, "Back Muscle").f; };
      const auto neck = [&] { return *at(back, "Neck Muscle").f; };
      ui::push(back);
      const std::map<std::string, float> heavy = {{"back_muscle", 0.2f}, {"neck_muscle", 0.5f}};
      bodyshape::simBody(0, heavy);
      const float once = neck();
      bodyshape::simBody(0, heavy);
      CHECK(near_(once, 60.f) && near_(neck(), 50.f), "another own body: taken when it holds still (%.0f%%, then %.0f%%)", once, neck());
      CHECK(near_(muscle(), 85.f), "a part with a change of ours keeps it (%.0f%%)", muscle());
      const std::map<std::string, float> was = {{"neck_muscle", 0.6f}};
      bodyshape::simBody(0, was);
      const float moving = neck();
      bodyshape::simBody(0, was);
      CHECK(near_(moving, 50.f) && near_(neck(), 60.f), "and back again, not from one look alone (%.0f%%, then %.0f%%)", moving, neck());
      ui::pop(); }

    // A page built for Jason, and Lucia is played by the time a row is pressed: nothing is changed on either.
    ui::push(back);
    { const ui::Item slider = at(back, "Neck Muscle"), reset = at(back, "Reset This Page");
      *slider.f = 120.f;
      bodyshape::simSet(true, 1);
      slider.fn();
      CHECK(near_(*at(back, "Neck Muscle").f, 0.f), "a slider of Jason's page pressed as Lucia: hers stays");
      bodyshape::simSet(true, 0);
      ui::refresh();
      CHECK(near_(*at(back, "Neck Muscle").f, 60.f), "and his too");
      const ui::Item his = at(back, "Reset This Page");
      bodyshape::simSet(true, 1);
      his.fn();
      bodyshape::simSet(true, 0);
      ui::refresh();
      CHECK(near_(*at(back, "Back Muscle").f, 85.f), "a reset pressed that late resets nobody"); }
    at(back, "Reset This Page").fn();
    ui::pop();
    bodyshape::simSet(true, 1);
    ui::refresh();
    ui::push(chest);
    CHECK(*ui::get(chest).items[row(chest, "Breast Size")].f == 35.f, "and Lucia's are kept");
    ui::pop();

    // bodyshape.ini
    const std::string file = readIni();
    CHECK(file.find("lucia.body.chest_fat=50") != std::string::npos && file.find("lucia.body.breast_size=35") != std::string::npos &&
          file.find("lucia.size=110") != std::string::npos && file.find("lucia.face.eye_s=40") != std::string::npos && file.find("jason.body") == std::string::npos && file.find("lucia.body.butt_fat=50") != std::string::npos,
          "Lucia's settings are written to bodyshape.ini, under her name only");

    // Reset Everything
    ui::get(root).items[row(root, "Reset Everything")].fn();
    ui::push(chest);
    CHECK(*ui::get(chest).items[row(chest, "Chest Fat")].f == 0.f && *ui::get(chest).items[row(chest, "Breast Size")].f == 0.f, "Reset Everything puts every slider back");
    ui::pop();
    CHECK(*ui::get(root).items[row(root, "Body Size")].f == 0.942f, "and the size");
    ui::get(root).items[row(root, "Random Body")].fn();
    { int moved = 0; ui::push(chest); for (auto& it : ui::get(chest).items) if (it.f && *it.f != 0.f) ++moved; ui::pop();
      CHECK(moved >= 3, "Random Body moves the sliders (%d on the chest page)", moved); }
    ui::get(root).items[row(root, "Reset Everything")].fn();

    // Body Presets: each one marks itself and only itself, stays inside the sliders' limits, and leaves face, fit and
    // bounce alone; a slider moved by hand clears the mark; the other character keeps their own body.
    const int presets = ui::get(root).items[row(root, "Body Presets")].target;
    ui::push(face); ui::push(eyes);
    { auto& it = ui::get(eyes).items[row(eyes, "Eye Size")]; *it.f = 40.f; it.fn(); }
    ui::pop(); ui::pop();
    ui::push(fit); { auto& it = ui::get(fit).items[row(fit, "Clothes at the Chest")]; *it.f = 2.f; it.fn(); } ui::pop();
    ui::push(bounce); { auto& it = ui::get(bounce).items[row(bounce, "Breast Bounce")]; *it.f = 30.f; it.fn(); } ui::pop();
    std::vector<std::string> names;
    ui::push(presets);
    for (auto& it : ui::get(presets).items) if (it.fn) names.push_back(it.label);
    ui::pop();
    CHECK(names.size() == 12, "Body Presets lists twelve body types (%d)", int(names.size()));
    auto activeNow = [&] {
        std::string out;
        ui::push(presets);
        for (auto& it : ui::get(presets).items) if (it.value && it.value() == "Active") out += (out.empty() ? "" : "|") + it.label;
        ui::pop();
        return out;
    };
    const int pages[] = {chest, ui::get(root).items[row(root, "Belly & Waist")].target, ui::get(root).items[row(root, "Hips & Butt")].target,
                         ui::get(root).items[row(root, "Legs")].target, ui::get(root).items[row(root, "Arms & Shoulders")].target,
                         ui::get(root).items[row(root, "Back & Neck")].target};
    CHECK(activeNow().empty(), "the character's own body: no preset is marked");
    bool marked = true, limits = true;
    for (const std::string& n : names) {
        ui::push(presets); ui::get(presets).items[row(presets, n.c_str())].fn(); ui::pop();
        marked = marked && activeNow() == n;
        for (int p : pages) {
            ui::push(p);
            for (auto& it : ui::get(p).items) if (it.f) limits = limits && *it.f >= it.fmin && *it.f <= it.fmax;
            ui::pop();
        }
        ui::refresh();
        auto& size = ui::get(root).items[row(root, "Body Size")];
        limits = limits && *size.f >= size.fmin && *size.f <= size.fmax;
    }
    CHECK(marked, "each preset marks itself Active, and nothing else");
    CHECK(limits, "every preset stays inside the sliders' own limits");
    ui::push(face); ui::push(eyes);
    const float eye = *ui::get(eyes).items[row(eyes, "Eye Size")].f;
    ui::pop(); ui::pop();
    ui::push(fit); const float fitNow = *ui::get(fit).items[row(fit, "Clothes at the Chest")].f; ui::pop();
    ui::push(bounce); const float bounceNow = *ui::get(bounce).items[row(bounce, "Breast Bounce")].f; ui::pop();
    CHECK(eye == 40.f && fitNow == 2.f && bounceNow == 30.f, "presets leave face, clothes fit and bounce alone");
    bodyshape::simSet(true, 0);
    ui::refresh();
    CHECK(activeNow().empty(), "switching to Jason: his page marks nothing");
    ui::push(presets); ui::get(presets).items[row(presets, "Slim")].fn(); ui::pop();
    CHECK(activeNow() == "Slim", "Slim on Jason is marked for him");
    bodyshape::simSet(true, 1);
    ui::refresh();
    CHECK(activeNow() == "Strongman", "and Lucia still has hers (%s)", activeNow().c_str());
    ui::push(chest); { auto& cf = ui::get(chest).items[row(chest, "Chest Fat")]; *cf.f += 5.f; cf.fn(); } ui::pop();
    CHECK(activeNow().empty(), "moving a slider by hand clears the mark");
    ui::push(chest); { auto& cf = ui::get(chest).items[row(chest, "Chest Fat")]; *cf.f -= 5.f; cf.fn(); } ui::pop();
    CHECK(activeNow() == "Strongman", "and moving it back marks the preset again");
    // The sliders show the value the body has: her own and what the preset adds.
    const int hipsPage = pages[2];
    ui::push(presets); ui::get(presets).items[row(presets, "Slim")].fn(); ui::pop();
    ui::refresh();
    ui::push(hipsPage);
    CHECK(near_(*at(hipsPage, "Butt Fat").f, -10.f) && near_(*at(hipsPage, "Hip Fat").f, -40.f),
          "after a preset the sliders show the new values: butt fat, 30%% her own, at -10%% (%.0f%%)", *at(hipsPage, "Butt Fat").f);
    ui::pop();
    { auto& fat = at(root, "Body Fat");
      const float was = *fat.f;
      *fat.f += 10.f; fat.fn();
      ui::push(hipsPage);
      const float butt = *at(hipsPage, "Butt Fat").f;
      ui::pop();
      ui::refresh();
      CHECK(near_(butt, 0.f) && near_(*at(root, "Body Fat").f, was + 10.f), "Body Fat goes on from the preset (%.2f%% to %.2f%%)", was, *at(root, "Body Fat").f); }
    ui::push(presets);
    { const ui::Item hers = at(presets, "Pear");
      bodyshape::simSet(true, 0);
      hers.fn();
      const std::string his = activeNow();
      bodyshape::simSet(true, 1);
      ui::refresh();
      CHECK(his == "Slim" && activeNow().empty(), "a preset of Lucia's page pressed as Jason: neither is changed (%s)", his.c_str()); }
    ui::pop();
    bodyshape::simOwn(1, 0.f, {});
    ui::push(presets);
    CHECK(ui::get(presets).items.size() == 1 && row(presets, "Own Values") == 0, "own values not read yet: no presets to pick");
    ui::pop();
    bodyshape::simOwn(1, 0.942f, {{"butt_fat", 0.3f}, {"belly_fat", 0.1f}, {"neck_fat-", 0.2f}});
    for (const int who : {0, 1}) {  // resetAll() would leave what it owes them in bodyshape.ini, for the tests after this
        bodyshape::simSet(true, who);
        ui::refresh();
        at(root, "Reset Everything").fn();
    }
    ui::refresh();
    // Copy & Paste Body: saved from Lucia, put on another ped and on Jason
    auto press = [&](int menu, const char* label) { const ui::Item it = at(menu, label); if (it.fn) it.fn(); ui::refresh(); };
    auto shows = [&](const char* page, const char* label) {  // what a slider shows now
        ui::push(at(root, page).target);
        const float v = *at(ui::currentMenu(), label).f;
        ui::pop();
        return v;
    };
    auto setTo = [&](const char* page, const char* label, float v) {
        ui::push(at(root, page).target);
        ui::Item it = at(ui::currentMenu(), label);
        *it.f = v; it.fn();
        ui::pop();
        ui::refresh();
    };
    auto slots = [] {
        std::string path = util::toUtf8(util::dataDir()) + "bodycopies.ini", out;
        for (char& c : path) if (c == '\\') c = '/';
        if (FILE* f = fopen(path.c_str(), "rb")) { char buf[16000]; size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; out = buf; fclose(f); }
        return out;
    };
    CHECK(at(root, "Changes Are Kept").value() == "Always", "Jason and Lucia: the page says their changes are always kept");
    setTo("Hips & Butt", "Butt Fat", 80.f);
    { auto& sz = at(root, "Body Size"); *sz.f = 1.0f; sz.fn(); }
    const int copy = at(root, "Copy & Paste Body").target;
    ui::push(copy);
    const int saveAs = at(copy, "Save Body As...").target, del = at(copy, "Delete a Saved Body...").target;
    bool ten = row(copy, "Paste Body 11") < 0;
    for (int i = 1; i <= 10; ++i) ten = ten && row(copy, util::fmt("Paste Body %d", i).c_str()) >= 0;
    CHECK(ten && at(copy, "Paste Body 1").value() == "empty", "ten slots, empty at first");
    ui::push(saveAs); press(saveAs, "Slot 3"); ui::pop();
    CHECK(at(copy, "Paste Body 3").value() == "Lucia", "saved: the slot has her name");
    { const std::string f = slots();
      CHECK(f.find("slot.3.size=1\n") != std::string::npos && f.find("slot.3.v.B65F7951=0.8") != std::string::npos && f.find("slot.3.v.EFC4DBFF=0.2") != std::string::npos,
            "bodycopies.ini has the values the game has, changed or not, and the size"); }
    press(copy, "Paste Body 5");
    ui::pop();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 80.f), "an empty slot changes nothing");

    // Another adult ped
    bodyshape::simOwn(2, 1.029f, {{"butt_fat", 0.6f}, {"butt_fat-", 0.1f}, {"belly_fat", 0.4f}, {"back_muscle", 0.2f}});
    bodyshape::simSet(true, 2);
    ui::refresh();
    CHECK(at(root, "Character").value() == "Tourist" && at(root, "Changes Are Kept").value() == "Until you change character" && near_(shows("Hips & Butt", "Butt Fat"), 50.f),
          "another ped: its name, its own values, and that its changes aren't kept");
    setTo("Belly & Waist", "Belly Fat", 100.f);
    ui::push(copy); press(copy, "Paste Body 3"); ui::pop();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 80.f) && near_(shows("Belly & Waist", "Belly Fat"), 10.f) && near_(shows("Back & Neck", "Back Muscle"), 0.f) &&
          near_(shows("Back & Neck", "Neck Fat"), -20.f), "her body on it: every part is hers, what was changed before is gone");
    CHECK(std::fabs(*at(root, "Body Size").f - 1.029f) < 1e-4f, "smaller than its own size: the size stays its own");
    ui::push(at(root, "Hips & Butt").target);
    CHECK(at(ui::currentMenu(), "Butt Fat").desc.find("50%") != std::string::npos && at(ui::currentMenu(), "Butt Fat").desc.find("80%") == std::string::npos,
          "its own is still named as its own, not what was put on");
    ui::pop();
    ui::push(values);
    CHECK(at(values, "Butt Fat").value() == "80%, own 50%, +30%", "Body Values too (%s)", at(values, "Butt Fat").value().c_str());
    ui::pop();
    { const float fat = *at(root, "Body Fat").f;
      setTo("Hips & Butt", "Butt Fat", 90.f);
      CHECK(near_(shows("Back & Neck", "Neck Fat"), -20.f) && near_(*at(root, "Body Fat").f, fat + 10.f / 12), "a slider moved after: only that part changes"); }
    frames(150);
    { const std::string f = readIni();
      CHECK(f.find("other.run=") != std::string::npos && f.find("other.base.B65F7951=0.6") != std::string::npos && f.find("other.paste.EFC4DBFF=0.2") != std::string::npos &&
            f.find("other.paste.B65F7951") == std::string::npos, "its own body and what was put on are written for a reload of Kerosene"); }
    bodyshape::simReload();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 90.f) && near_(shows("Back & Neck", "Neck Fat"), -20.f) && near_(shows("Belly & Waist", "Belly Fat"), 10.f),
          "after a reload it has what was set and put on");
    ui::push(values);
    CHECK(at(values, "Butt Fat").value() == "90%, own 50%, +40%", "and its own is still its own (%s)", at(values, "Butt Fat").value().c_str());
    ui::pop();
    ui::push(at(root, "Hips & Butt").target); press(ui::currentMenu(), "Reset This Page"); ui::pop();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 50.f) && near_(shows("Belly & Waist", "Belly Fat"), 10.f), "Reset This Page: that page's own, the rest stays put on");
    press(root, "Reset Body");
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 50.f) && near_(shows("Belly & Waist", "Belly Fat"), 40.f) && near_(shows("Back & Neck", "Back Muscle"), 20.f) &&
          *at(root, "Body Size").f == 1.029f, "Reset Body: all of its own body back");

    // Someone you aim at
    ui::push(copy);
    bodyshape::simAim("", false, 0.f, {});
    press(copy, "Copy Aimed Ped's Body");
    bodyshape::simAim("Kid", false, 0.8f, {{"butt_fat", 1.f}});
    press(copy, "Copy Aimed Ped's Body");
    ui::pop();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 50.f) && *at(root, "Body Size").f == 1.029f, "nobody aimed at, or not an adult: nothing is copied");
    setTo("Belly & Waist", "Belly Fat", 100.f);
    bodyshape::simAim("Bodybuilder", true, 1.1f, {{"butt_fat", 0.2f}, {"back_muscle", 1.4f}});
    ui::push(copy);
    press(copy, "Copy Aimed Ped's Body");
    ui::push(saveAs); press(saveAs, "Slot 10"); ui::pop();
    ui::pop();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 20.f) && near_(shows("Back & Neck", "Back Muscle"), 140.f) && std::fabs(*at(root, "Body Size").f - 1.1f) < 1e-4f,
          "an adult aimed at: their body and size");
    CHECK(near_(shows("Belly & Waist", "Belly Fat"), 40.f), "a part they don't have goes back to its own, not to what was set before");
    { bodyshape::simAim("Shadow", true, 0.f, {{"butt_fat", 0.2f}, {"back_muscle", 1.4f}});
      const float had = *at(root, "Body Size").f;
      ui::push(copy); press(copy, "Copy Aimed Ped's Body"); ui::pop();
      CHECK(lastNote().find("size isn't known") != std::string::npos && *at(root, "Body Size").f == 1.029f && had > 1.029f,
            "a size that couldn't be read: your own, and it says so (%s)", lastNote().c_str()); }
    CHECK(slots().find("slot.10.v.083E8443=1.4") != std::string::npos && slots().find("slot.10.size=1.1") != std::string::npos,
          "a body saved right after it was put on is that body");

    // A control the game keeps setting itself
    { setTo("Hips & Butt", "Butt Fat", 90.f);
      bodyshape::simLetGo("butt_fat");
      ui::push(copy); ui::push(saveAs); press(saveAs, "Slot 9"); ui::pop(); ui::pop();
      bodyshape::simLetGo("");
      CHECK(slots().find("slot.9.v.B65F7951=0.6\n") != std::string::npos,
            "a control the game keeps for itself is saved as the game has it, not as the slider has it"); }

    // A slots file that can't be read is never written over
    { const std::string kept = slots();
      const std::filesystem::path file = dataPath("bodycopies.ini");
      auto put = [&](const std::string& text) { std::ofstream(file, std::ios::binary | std::ios::trunc) << text; };
      put("\x01\x02 not a list of bodies \x03\n");
      bodyshape::simReload();
      ui::push(copy);
      const bool said = row(copy, "Saved Bodies") >= 0;
      ui::push(saveAs); press(saveAs, "Slot 4"); ui::pop();
      ui::pop();
      CHECK(said && slots().find("not a list") != std::string::npos, "a damaged bodycopies.ini: the page says so and nothing is saved over it");
      put(kept);
      ui::push(copy);
      CHECK(row(copy, "Saved Bodies") < 0 && at(copy, "Paste Body 3").value() == "Lucia" && at(copy, "Paste Body 10").value() != "empty", "readable again: the bodies are back");
      ui::pop(); }

    // Sliders that don't count from the own body: pressed for the ped before
    { ui::push(at(root, "Clothes Fit").target);
      const ui::Item fit = ui::get(ui::currentMenu()).items[0];
      ui::pop();
      const ui::Item stand = at(root, "Stand Straight When Taller");
      bodyshape::simOwn(2, 1.f, {{"butt_fat", 0.45f}});
      *fit.f = 2.f; fit.fn();
      ui::push(at(root, "Clothes Fit").target);
      const bool own = *ui::get(ui::currentMenu()).items[0].f == 0.f;
      ui::pop();
      ui::refresh();
      bodyshape::simOwn(2, 1.f, {{"butt_fat", 0.45f}});
      *stand.b = false; stand.fn();
      ui::refresh();
      CHECK(own && *at(root, "Stand Straight When Taller").b, "clothes fit and standing moved too late don't land on the next ped"); }

    // Pages built for one ped and pressed as another
    ui::push(copy);
    { const ui::Item paste = at(copy, "Paste Body 3"), aim = at(copy, "Copy Aimed Ped's Body");
      ui::push(saveAs);
      const ui::Item save = at(saveAs, "Slot 7");
      ui::pop();
      const std::string was = slots();
      bodyshape::simOwn(2, 1.f, {{"butt_fat", 0.45f}});  // another ped of the same kind
      paste.fn(); ui::refresh();
      ui::pop();
      CHECK(near_(shows("Hips & Butt", "Butt Fat"), 45.f), "a new ped: nothing of the one before, and a paste pressed too late does nothing");
      ui::push(copy);
      bodyshape::simSet(true, 0);
      paste.fn(); aim.fn(); save.fn(); ui::refresh();
      ui::pop();
      CHECK(near_(shows("Back & Neck", "Back Muscle"), 75.f) && slots() == was, "nor paste, copy and save pressed as Jason"); }
    ui::push(copy); press(copy, "Paste Body 3"); ui::pop();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 80.f) && near_(shows("Back & Neck", "Back Muscle"), 0.f) && std::fabs(*at(root, "Body Size").f - 1.027f) < 1e-4f,
          "Lucia's body on Jason: 0%% is put on too, and he isn't made smaller");
    bodyshape::simSet(true, 1);
    ui::refresh();
    CHECK(near_(shows("Hips & Butt", "Butt Fat"), 80.f) && near_(*at(root, "Body Size").f, 1.f), "Lucia has what she had");
    press(root, "Reset Everything");
    bodyshape::simSet(true, 0);
    ui::refresh();
    press(root, "Reset Everything");
    CHECK(near_(shows("Back & Neck", "Back Muscle"), 75.f), "Reset Everything takes a body put on off again");
    ui::push(copy);
    ui::push(del);
    CHECK(row(del, "Delete Body 3") >= 0 && row(del, "Delete Body 5") < 0, "only full slots can be emptied");
    press(del, "Delete Body 3"); press(del, "Delete Body 9"); press(del, "Delete Body 10");
    ui::pop();
    CHECK(at(copy, "Paste Body 3").value() == "empty" && slots().find("slot.") == std::string::npos, "and they are");
    ui::push(saveAs); press(saveAs, "Slot 2"); ui::pop();  // for the next session
    ui::pop();
    // A body put on, and what else sets bodies since 0.15.0
    { constexpr uint32_t kButtFat = 0xB65F7951u, kButtFatLess = 0x1D70BFC2u, kBackMuscle = 0x083E8443u;
      const int presetPage = at(root, "Body Presets").target;
      auto marked = [&] {
          std::string out;
          ui::push(presetPage);
          for (auto& it : ui::get(presetPage).items) if (it.value && it.value() == "Active") out += it.label;
          ui::pop();
          return out;
      };
      auto own = [&](const char* label) { ui::push(values); const std::string v = at(values, label).value(); ui::pop(); return v; };
      auto held = [](uint32_t id) { return bodyshape::holdsControl(Ped{}, id); };
      bodyshape::simSet(true, 1);
      ui::refresh();
      press(root, "Reset Everything");
      // The game gives her another body (Weight Tier) while one is put on: that part's own value is kept, the rest is hers
      ui::push(copy);
      bodyshape::simAim("Tourist", true, 1.f, {{"butt_fat", 0.8f}, {"butt_fat-", 0.1f}, {"back_muscle", 0.f}, {"belly_fat", 0.6f}, {"calf_fat", 0.f}});
      press(copy, "Copy Aimed Ped's Body");
      ui::pop();
      CHECK(held(kButtFat) && held(kButtFatLess), "a body put on is the player's: an addon's change of those parts waits");
      const std::map<std::string, float> game = {{"butt_fat", 0.8f}, {"belly_fat", 0.6f}, {"thigh_fat", 0.35f}, {"calf_fat", 0.3f}};
      bodyshape::simBody(1, game); bodyshape::simBody(1, game);
      ui::refresh();
      CHECK(own("Butt Fat") == "70%, own 30%, +40%" && own("Belly Fat") == "60%, own 10%, +50%", "what was put on isn't taken for her own (%s; %s)", own("Butt Fat").c_str(), own("Belly Fat").c_str());
      CHECK(own("Thigh Fat") == "35%, own 35%, +0%", "a part it doesn't have is followed (%s)", own("Thigh Fat").c_str());
      CHECK(near_(shows("Legs", "Calf Fat"), 0.f), "a part put on that was like her own stays as it was put on");
      press(root, "Reset Body");
      ui::push(copy); ui::push(saveAs); press(saveAs, "Slot 6"); ui::pop(); press(copy, "Paste Body 6"); ui::pop();
      CHECK(!held(kButtFat), "her own body put on her is no change");
      ui::push(copy); ui::push(del); press(del, "Delete Body 6"); ui::pop(); ui::pop();
      CHECK(near_(shows("Hips & Butt", "Butt Fat"), 30.f) && near_(shows("Belly & Waist", "Belly Fat"), 10.f) && !held(kButtFat), "Reset Body: her own, and an addon may set it again");

      // Another ped: presets count from its own body and take a body put on off
      bodyshape::simOwn(2, 1.029f, {{"butt_fat", 0.6f}, {"butt_fat-", 0.1f}, {"back_muscle", 0.2f}});
      bodyshape::simSet(true, 2);
      ui::refresh();
      CHECK(!held(kButtFat), "another ped, nothing set: nothing is held");
      ui::push(presetPage); press(presetPage, "Slim"); ui::pop();
      CHECK(marked() == "Slim" && near_(shows("Hips & Butt", "Butt Fat"), 10.f) && near_(shows("Back & Neck", "Back Muscle"), 10.f), "a preset on another ped counts from its own body");
      ui::push(copy); press(copy, "Copy Aimed Ped's Body"); ui::pop();
      CHECK(marked().empty() && near_(shows("Hips & Butt", "Butt Fat"), 70.f) && near_(shows("Back & Neck", "Back Muscle"), 0.f), "a body put on after it: no preset is marked");
      CHECK(held(kBackMuscle), "and a part at 0%% is held too");
      ui::push(presetPage); press(presetPage, "Slim"); ui::pop();
      frames(150);
      CHECK(marked() == "Slim" && near_(shows("Hips & Butt", "Butt Fat"), 10.f) && readIni().find("other.paste.") == std::string::npos, "a preset after a body put on: nothing of that body stays");
      ui::push(presetPage);
      { const ui::Item late = at(presetPage, "Strongman");
        bodyshape::simOwn(2, 1.f, {{"butt_fat", 0.45f}});
        late.fn(); }
      ui::pop();
      ui::refresh();
      CHECK(marked().empty() && near_(shows("Hips & Butt", "Butt Fat"), 45.f), "a preset pressed too late doesn't land on the next ped");

      // The same value from other inputs (more and less both up): the slider is at its own, and it's still a change
      press(root, "Reset Body");
      bodyshape::simAim("Twin", true, 1.f, {{"butt_fat", 0.65f}, {"butt_fat-", 0.2f}});
      ui::push(copy); press(copy, "Copy Aimed Ped's Body"); ui::pop();
      CHECK(near_(shows("Hips & Butt", "Butt Fat"), 45.f) && held(kButtFat) && held(kButtFatLess), "a body put on with the same value and other inputs is held too");
      bodyshape::resetAll();
      frames(2);
      CHECK(readIni().find("other.back.butt_fat=1") != std::string::npos, "and a reset puts its own back");
      bodyshape::simOwn(2, 1.f, {{"butt_fat", 0.45f}});
      ui::refresh();
      bodyshape::simAim("Tourist", true, 1.f, {{"butt_fat", 0.8f}, {"butt_fat-", 0.1f}, {"back_muscle", 0.f}, {"belly_fat", 0.6f}});

      // Reset Kerosene as that ped: what was put on is still owed, also after a reload, and held until it's off
      ui::push(copy); press(copy, "Copy Aimed Ped's Body"); ui::pop();
      frames(150);
      bodyshape::resetAll();
      frames(2);
      CHECK(readIni().find("other.back.butt_fat=1") != std::string::npos && readIni().find("other.paste.") == std::string::npos && held(kButtFat), "a reset owes the ped its own body, and holds it until then");
      bodyshape::simOwn(2, 1.f, {{"butt_fat", 0.45f}});
      bodyshape::simSet(true, 1);
      ui::refresh(); }
    frames(150);
    bodyshape::simSet(false, 1);
    ui::pop(); ui::pop();
#undef CHECK
}

// Two sessions on one folder: the character's own values and the change are in bodyshape.ini, so after a restart the
// slider shows the same value, and the way back to their own is still there.
void bodyshapeKeep(int& pass, int& fail, void (*frames)(int), int phase) {
#define CHECK(cond, ...) do { if (cond) { ++pass; printf("  PASS  "); } else { ++fail; printf("  FAIL  "); } printf(__VA_ARGS__); printf("\n"); } while (0)
    int hips = -1, link = -1;
    auto find = [](const char* label) {
        const int page = ui::currentMenu();
        auto& it = ui::get(page).items;
        for (size_t i = 0; i < it.size(); ++i) if (it[i].label == label) return int(i);
        return -1;
    };
    bodyshape::simSet(true, 1);
    if (phase == 1) {
        std::error_code gone;
        std::filesystem::remove(dataPath("bodyshape.ini"), gone);  // the test before wrote it
        bodyshape::simOwn(1, 0.942f, {{"butt_fat", 0.3f}});
    }
    auto openHips = [&] {
        for (const char* p : {"Player", "Wardrobe", "Body Shape", "Hips & Butt"}) {
            link = find(p);
            if (link < 0) break;
            hips = ui::get(ui::currentMenu()).items[size_t(link)].target;
            ui::push(hips);
        }
    };
    if (phase == 1) {  // Jason changed, then Reset Kerosene while Lucia is played: his body is put back when he is played next
        bodyshape::simOwn(0, 1.027f, {});
        bodyshape::simSet(true, 0);
        const int start = ui::currentMenu();
        openHips();
        const int his = find("Butt Fat");
        if (his >= 0) { auto& it = ui::get(hips).items[size_t(his)]; *it.f += 40.f; it.fn(); }
        while (ui::currentMenu() != start && ui::currentMenu() >= 0) ui::pop();
        bodyshape::simSet(true, 1);
        bodyshape::resetAll();
        frames(3);
        const std::string now = readIni();
        CHECK(now.find("jason.back.butt_fat=1") != std::string::npos && now.find("jason.back.hip_fat") == std::string::npos &&
              now.find("jason.body.") == std::string::npos && now.find("lucia.back.") == std::string::npos,
              "Reset Kerosene: what the other character's body still has on is in bodyshape.ini");
    }
    if (phase == 1) {  // her own values anew, and in no file yet: the reset above saved them too
        std::error_code gone;
        std::filesystem::remove(dataPath("bodyshape.ini"), gone);
        bodyshape::simOwn(1, 0.942f, {{"butt_fat", 0.3f}});
    }
    openHips();
    const int row = find("Butt Fat");
    CHECK(link >= 0 && row >= 0, "Hips & Butt has Butt Fat");
    if (link < 0 || row < 0) return;
    if (phase == 1) {
        auto& it = ui::get(hips).items[size_t(row)];
        *it.f += 25.f; it.fn();
        frames(3);
        const std::string now = readIni();
        CHECK(now.find("lucia.base.") != std::string::npos, "own values just read are written at once, even when a slider moves right after");
        frames(150);
        return;
    }
    CHECK(std::fabs(*ui::get(hips).items[size_t(row)].f - 55.f) < 0.06f, "after a restart: 55%% (her own 30%% and the 25%% set)");
    ui::get(hips).items[size_t(find("Reset This Page"))].fn();
    CHECK(std::fabs(*ui::get(hips).items[size_t(row)].f - 30.f) < 0.06f, "and Reset This Page goes back to her own 30%%");
    frames(150);
    const std::string later = readIni();
    CHECK(later.find("lucia.body.") == std::string::npos && later.find("jason.back.butt_fat=1") != std::string::npos,
          "after a restart Jason's body is still to be put back: he wasn't played yet");
    ui::pop();
    ui::push(ui::get(ui::currentMenu()).items[size_t(find("Copy & Paste Body"))].target);
    CHECK(ui::get(ui::currentMenu()).items[size_t(find("Paste Body 2"))].value() == "Jason", "the saved bodies are still there");
    ui::get(ui::currentMenu()).items[size_t(find("Paste Body 2"))].fn();
    ui::pop();
    ui::push(hips);
    CHECK(std::fabs(*ui::get(hips).items[size_t(row)].f) < 0.06f, "and can be put on");
#undef CHECK
}
