#pragma once
#include <string>
#include <vector>

namespace vehicleRoutes {
// Favorites include the links followed from the root. Bindings can have just a page title and row.
inline void migrate(std::string& page, std::string& key, std::vector<std::string>* chain = nullptr) {
    const bool mods = page == "vehicle_mods" || page == "Vehicle Modifications";
    const bool nitro = mods && (key == "Nitrous" || key == "Unlimited Nitrous" || key == "Refill Nitrous");
    if (mods) {
        for (const char* raw : {"Next Preset", "Previous Preset", "Remove Tracker"})
            if (key == i18n::tr(raw)) key = raw;
        page = nitro ? "vehicle_performance" : "vehicle_shop";
    } else if (page == "vehicle_options" || page == "Vehicle") {
        if (key == "Vehicle Modifications") key = "Mod Shop";
        if (key == "Wheels & Tires" || key == "Mod Shop Anywhere") {
            page = "vehicle_shop";
            if (chain && chain->size() == 1 && chain->front() == "Vehicle") chain->push_back("Mod Shop");
        }
    }
    if (!chain || chain->size() < 2 || chain->front() != "Vehicle") return;
    if ((*chain)[1] == "Vehicle Modifications") (*chain)[1] = nitro ? "Performance" : "Mod Shop";
    if ((*chain)[1] == "Wheels & Tires") chain->insert(chain->begin() + 1, "Mod Shop");
}
}
