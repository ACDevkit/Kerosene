// Prints the whole menu tree, from the main menu through every link (KEROSENE_SIM_DUMP=1): pages, rows, their kind,
// EXP / N/A / NEW, and where links lead. For reviewing the menu's layout.
#include <cstdlib>
#include "kerosene.h"

#include <cstdio>
#include <functional>
#include <set>

void menuDump() {
    if (const char* mode = getenv("KEROSENE_SIM_DUMP"); mode && std::string(mode) == "streamdeck") {
        // No actions are run. Some contextual rows only exist in the live game.
        for (int id = 0; id < ui::menuCount(); ++id) ui::rebuildMenu(id);
        for (int id = 0; id < ui::menuCount(); ++id) {
            if (ui::get(id).needsLinkContext) continue;
            const auto& page = ui::get(id);
            for (const auto& item : page.items) {
                if (!ui::runnable(item) || item.key.empty()) continue;
                const std::string cells[] = {ui::pageName(id), page.title, item.key, item.label};
                if (std::any_of(std::begin(cells), std::end(cells), [](const auto& cell) {
                    return cell.find_first_of("\t\r\n") != std::string::npos;
                })) continue;
                printf("DECK\t%s\t%s\t%s\t%s", cells[0].c_str(), cells[1].c_str(), cells[2].c_str(), cells[3].c_str());
                if (item.type == ui::Type::Link && item.target >= 0 && item.target < ui::menuCount() && !item.fn && !ui::get(item.target).needsLinkContext)
                    printf("\t%s\t%s", ui::pageName(item.target).c_str(), ui::get(item.target).title.c_str());
                putchar('\n');
                const auto spec = ui::presetSpec(page, item);
                if (!spec.empty()) {
                    printf("DECKPRESET\t%s\t%s\t%s", cells[0].c_str(), cells[1].c_str(), cells[2].c_str());
                    for (const auto& part : spec) printf("\t%s", part.c_str());
                    putchar('\n');
                }
            }
        }
        return;
    }
    std::set<int> seen;
    const char* types[] = {"action", "toggle", "int", "real", "list", "link", "info"};
    std::function<void(int, int)> walk = [&](int id, int depth) {
        if (seen.count(id) || depth > 8) return;
        seen.insert(id);
        ui::rebuildMenu(id);
        const size_t n = ui::get(id).items.size();
        for (size_t i = 0; i < n && i < 60; ++i) {
            const ui::Item it = ui::get(id).items[i];
            const int t = int(it.type);
            std::string to;
            if (it.type == ui::Type::Link && it.target >= 0) to = " -> " + ui::get(it.target).title;
            printf("%*s- %s [%s%s%s]%s\n", depth * 2, "", it.label.c_str(), t >= 0 && t < 7 ? types[t] : "?",
                   it.badge == ui::Badge::Exp ? ",EXP" : it.badge == ui::Badge::NA ? ",N/A" : "", it.newIn ? ",NEW" : "", to.c_str());
            if (const char* d = getenv("KEROSENE_SIM_DUMP"); d && std::string(d) == "desc" && !it.desc.empty())
                printf("DESC\t%s\t%s\t%s\n", ui::get(id).title.c_str(), it.label.c_str(), it.desc.c_str());
            if (it.type == ui::Type::Link && it.target >= 0) {
                if (seen.count(it.target)) printf("%*s  (already listed)\n", depth * 2 + 2, "");
                else walk(it.target, depth + 1);
            }
        }
        if (n > 60) printf("%*s  ... %zu rows in all\n", depth * 2, "", n);
    };
    printf("MAIN MENU\n");
    walk(0, 0);
    printf("pages reached: %zu of %d\n", seen.size(), ui::menuCount());
    for (int i = 0; i < ui::menuCount(); ++i)
        if (!seen.count(i)) printf("  unreached: %s (%zu rows)\n", ui::get(i).title.c_str(), ui::get(i).items.size());
    // Remember Options keys of every row reached (KEROSENE_SIM_DUMP=keys): a reorganization must keep them.
    if (const char* d = getenv("KEROSENE_SIM_DUMP"); d && std::string(d) == "keys")
        remember::eachKey([](const std::string& k) { printf("KEY %s\n", k.c_str()); });
}

// KEROSENE_SIM_DUMP=streamdeck-presets exercises the same UI dispatch used by the Windows bridge.
int deckPresetTest() {
    int passed = 0, failed = 0;
    auto check = [&](bool ok, const char* message) {
        printf("%s %s\n", ok ? "PASS" : "FAIL", message);
        ok ? ++passed : ++failed;
    };
    int id = ui::create("Deck preset fixture");
    auto& menu = ui::get(id);
    int cash = 1, applied = -1, level = 1, calls = 0, profile = 0;
    float height = 3.f, jumped = 0.f;
    bool enabled = false;
    menu.list("Amount", &cash, {"1000", "5000"}, "")
        .action("Pay", "", [&] { applied = cash; }).usingPreset("Amount")
        .integer("Level", &level, 1, 5, 1, "%d", "", [&] { ++calls; })
        .toggle("Enabled", &enabled, "", [&] { ++calls; })
        .real("Height", &height, 1.f, 10.f, .5f, "%.1f", "")
        .action("Jump", "", [&] { jumped = height; }).usingPreset("Height")
        .list("Profile", &profile, {"Normal", "Professional"}, "").onEnter([&] { applied = profile; })
        .action("Unavailable", "", [&] { applied = -2; }).usingPreset("Amount").na();
    auto run = [&](int row, const char* kind, const char* v) { return ui::runPreset(id, row, kind, v); };
    check(run(1,"list","1000") && applied == 0 && cash == 1, "per-key action uses chosen amount and restores trainer selection");
    check(ui::runRow(id,1) && applied == 1, "ordinary key uses trainer amount");
    check(!run(1,"list","removed") && !run(1,"int","1") && applied == 1 && cash == 1, "stale or wrong-kind preset rejected");
    check(run(2,"int","5") && level == 5 && calls == 1, "numeric setting and callback");
    check(!run(2,"int","6") && !run(2,"int","5.0") && level == 5, "invalid integer rejected");
    check(run(3,"toggle","on") && run(3,"toggle","on") && enabled && calls == 2, "force on is idempotent");
    check(run(3,"toggle","off") && !enabled && calls == 3 && !run(3,"toggle","yes"), "force off and invalid toggle");
    check(run(5,"real","7.5") && jumped == 7.5f && height == 3.f, "temporary float preset is restored");
    check(!run(5,"real","7.3") && !run(5,"real","nan") && !run(5,"real","inf"), "off-step and non-finite floats rejected");
    check(run(4,"real","10") && height == 10.f, "direct float setting persists");
    check(run(6,"list","Professional") && profile == 1 && applied == 1, "list with confirmation selects and applies");
    check(!run(7,"list","1000") && applied == 1, "unavailable action keeps both values");
    std::string typed;
    auto prompt = [&] { ui::textInput("test", "", [&](const std::string& v) { typed = v; }); };
    menu.action("Model", "", prompt).withInputPreset()
        .action("Points", "", prompt).withInputPreset(ui::Item::InputPreset::WholeNumber);
    check(run(8,"text"," elegy ") && typed == "elegy" && !ui::textInputActive(), "text preset confirms the ordinary prompt");
    check(run(9,"int","12345") && typed == "12345" && !run(9,"int","-1") && !run(9,"int","2147483648"), "whole-number prompt and bounds");
    check(!run(8,"text",std::string(41,'x').c_str()) && typed == "12345", "oversize input rejected");
    menu.list("Amount", &cash, {"a","b"}, "");
    check(!run(1,"list","1000"), "duplicate selector rejected");
    check(!run(-1,"int","1") && !ui::runPreset(-1,0,"int","1"), "invalid row or page rejected");
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
