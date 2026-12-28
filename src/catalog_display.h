#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace cards {
struct Data {
    enum Kind { None, Vehicle, Weapon, Card, Animal, Good } kind = None;
    std::string title, line, maker, description, edition, role;
    std::vector<std::string> tags, specs;
    std::vector<std::pair<std::string,std::string>> metrics;
    int road = 0, offroad = 0;
    std::string ratingScope; // Required whenever a preset borrows model ratings.
    uint8_t fittings = 0;
};
}  // namespace cards
