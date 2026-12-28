#pragma once
#include <array>
#include <cstdint>
#include <string>
#include "catalog_display.h"

namespace cards {
enum Section { StandardVehicle, Standout, Special, StandardGun, UniqueGun, Other, PresetWarning };
enum Field { Name, Description, Subject, Back, Class, Maker, Caliber, Fire };
struct Details {
    uint32_t id, labels[8];
    uint8_t fittings;
    uint16_t stats[5]; // game shop order, then default mag
};
struct PackEntry { uint32_t id; int deck, subject; };
struct Theme { uint32_t label; int first, count; };
struct BaseVehicle { const char* model; uint32_t label, make, description, category, era; };
struct SpecialRow { const char *model,*setup; uint32_t label; };
struct StandoutRow {
    const char *model, *setup;
    uint64_t baseKey;
    uint32_t preset;
    uint64_t texture;
    uint32_t label, description;
    int theme;
    bool uncertain;
};
#include "catalog_routes.inc"
bool ready();
void selectLanguage(const std::string& code);
std::string text(uint32_t key);
std::string caption(Section id);
std::string field(uint32_t id, Field f);
std::string itemName(uint32_t id, const std::string& original);
std::string description(uint32_t id);
std::string standoutName(const StandoutRow& v);
std::string themeName(const Theme& v);
std::string vehicleName(const std::string& model, const std::string& setup, const std::string& original);
const StandoutRow* standout(uint64_t model, const std::string& setup);
std::string packName(int index);
const PackEntry* pack(uint32_t id);
std::string subject(uint32_t id);
Data vehicle(const std::string& model, const std::string& category, const std::string& setup, const StandoutRow* v);
Data weapon(uint32_t id, uint32_t base, const std::string& category);
Data collectible(uint32_t id);
std::string cardLabel(uint32_t id);
std::string goodName(uint32_t id,const std::string& fallback);
std::string goodInfo(uint32_t id);
std::string animalTitle(uint64_t id);
Data animal(uint64_t id);
uint64_t kitPicture(const std::string& model,const std::string& setup);
} // namespace cards
namespace items {
void refreshLabels();
cards::Data itemDetails(uint32_t id);
} // namespace items
