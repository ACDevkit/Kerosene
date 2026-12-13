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
