// Kerosene - simulator test for Body Shape (bodyshape.cpp): the menu, each character's own settings and bodyshape.ini.
// The game-side part (body controls, size, the pose hook) only runs in the game itself (MSVC build, game 1.0.2.1);
// here bodyshape::simSet makes the menu act as if the game were there.
#include "kerosene.h"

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
    *ui::get(eyes).items[row(eyes, "Eye Size")].f = 40.f;
    ui::pop(); ui::pop();
    ui::push(fit); *ui::get(fit).items[row(fit, "Clothes at the Chest")].f = 2.f; ui::pop();
    ui::push(bounce); *ui::get(bounce).items[row(bounce, "Breast Bounce")].f = 30.f; ui::pop();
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
#undef CHECK
}
