#pragma once
#include "drivetrain.h"
#include "drivetrain_tuning_logic.h"
#include "drivetrain_boost.h"
#include "drivetrain_probe.h"
namespace util { struct Ini; }
namespace drive {
namespace tuning {
struct Pages {int burble, instruments, timer, results, turbo, fuel, engine;};
Pages createPages();
void buildMenu(const Pages&,int automaticId,int manualId,util::Ini&);
void writeDefaults(util::Ini&);
void resetAutomatic();
bool readRatios();
}
struct Car {
    tuning::Ratios ratios;
    uintptr_t box = 0, engine = 0, control = 0;
    uint32_t ecs = 0;
    int first = 1, reverse = 0, count = 0;
    bool cvt = false;
    int stockLo = 0, stockHi = 0;
    float stockFinal = 1.f;
    uint64_t plate = 0;
    float factor = 1.f;
    bool touched = false, changedRatio = false, factorChanged = false, open = false, neutral = false;
};
bool inspectCar(const Vehicle&, Car&, Input&, const char*& why);
boost::Sample turboSignal(const Car&);
void sampleDashboard(uint32_t, probe::Packet&, Ms&, bool&);
probe::Direct engineProbe(const Car&);
bool apply(Car&, const Command&, float multiplier);
void release(Car&);
void soundTick(uint32_t seated, bool fullTurbo = false);
const char* turboState();
void effects(const Car&, float throttle, float smoke, float pitch = -1.f);
bool sound(const Car&, bool, tuning::Note note = {});
const char* soundState();
bool emitterReady();
void shutdownSound();
} // namespace drive
