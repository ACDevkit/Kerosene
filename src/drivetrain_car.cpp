// For the VIper vehicle research, build constraints and credits, see docs/DRIVETRAIN.md.
// Local build 1.0.2.1: re-resolve through the entity handle at each script update.
// No retained script entities, changes to handling files or shared model data.
#include "kerosene.h"
#include "drivetrain_car.h"
#include "version.h"
#include <cstring>
namespace drive {
#if defined(_WIN32) && defined(_MSC_VER)
namespace {
uintptr_t image = 0;
constexpr float rpmPerRad = 9.549296586f;
using Address = uintptr_t;
template <class T> T& field(Address p, size_t offset) {
    return *reinterpret_cast<T*>(p + offset);
}
Address component(uint32_t rva, uint32_t ecs) {
    return reinterpret_cast<Address (*)(uint32_t)>(image + rva)(ecs);
}
bool valid(Address addr) {
    return addr >= 0x10000 && addr < 0x800000000000ull && !(addr & 7);
}
int layout() {
    if (getGameVersion() != KEROSENE_GAME_BUILD || !getGameBase()) return 0;
    image = Address(getGameBase());
    const unsigned char accessor[] = {0x89, 0xc8, 0x25, 0, 0, 0x3e, 0, 0x3d, 0, 0, 4, 0, 0x75, 0x3a, 0x81, 0xe1};
    const unsigned char channel[] = {0x48, 0x83, 0xec, 0x38, 0x8b, 0x44, 0x24, 0x60,
                                     0x4d, 0x8b, 0x10, 0x4c, 0x8d, 0x44, 0x24, 0x30};
    const unsigned char stock[] = {0xe8, 0x6b, 0x0d, 0, 0};
    __try {
        if (memcmp((void*)(image + 0x5198b80), stock, sizeof stock)) return -1;
        if (memcmp((void*)(image + 0x575280), accessor, 13) || memcmp((void*)(image + 0x5056860), accessor, sizeof accessor) ||
            memcmp((void*)(image + 0x50572a0), accessor, sizeof accessor) ||
            memcmp((void*)(image + 0x4ec2d10), accessor, sizeof accessor) ||
            memcmp((void*)(image + 0x5299a50), channel, sizeof channel))
            return 0;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
int logical(const Car& a, int n) {
    return n == a.reverse ? -1 : n - a.first + 1;
}
int physical(const Car& a, int n) {
    return n < 0 ? a.reverse : a.first + n - 1;
}
bool same(const Car& a) {
    if (!a.box || !a.ecs || !image) return false;
    return component(0x5056860, a.ecs) + 0x10 == a.box && field<int>(a.box, 0xd4) == a.count &&
           field<int>(a.box, 0xe8) == a.first && field<int>(a.box, 0xe4) == a.reverse;
}
bool read(const vmods::Info& obj, Car& a, Input& v) {
    __try {
        if (!obj.vehicle || !obj.ecs || component(0x00575280, obj.ecs)) return false;
        a.ecs = obj.ecs;
        const auto trans = component(0x5056860, a.ecs), eng = component(0x50572a0, a.ecs);
        a.control = component(0x4ec2d10, a.ecs);
        if (!valid(trans) || !valid(eng) || !valid(a.control)) return false;
        a.engine = field<Address>(eng, 0xf0);
        if (!valid(a.engine)) return false;
        auto t = a.box = trans + 0x10;
        a.count = field<int>(t, 0xd4);
        a.first = field<int>(t, 0xe8);
        a.reverse = field<int>(t, 0xe4);
        a.cvt = field<unsigned char>(t, 0xf5) != 0;
        if (a.count < 2 || a.count > 16 || a.first < 1 || a.first >= a.count || a.reverse < -1 || a.reverse >= a.first)
            return false;
        v.top = a.count - a.first;
        v.hasR = a.reverse >= 0;
        int now = field<int>(t, 0xc4), want = field<int>(t, 0xcc);
        if (now < 0 || now >= a.count) return false;
        v.current = logical(a, now);
        v.target = want >= 0 && want < a.count ? logical(a, want) : v.current;
        a.stockLo = field<int>(t, 0xdc);
        a.stockHi = field<int>(t, 0xd8);
        a.stockFinal = field<float>(t, 0x78);
        if (!std::isfinite(a.stockFinal) || a.stockFinal <= .0001f || a.stockFinal > 200) return false;
        auto ratios = field<Address>(t, 0x28);
        if (!valid(ratios)) return false;
        if (tuning::readRatios() && !a.cvt)
            for (int i = 1; i <= v.top; ++i) a.ratios.value[i] = field<float>(ratios, (a.first + i - 1) * 4);
        float first = field<float>(ratios, a.first * 4), last = field<float>(ratios, (a.count - 1) * 4);
        a.factor = first > last && last > 0 && v.top > 1 ? std::pow(last / first, .5f / (v.top - 1)) : .85f;
        v.rpm = field<float>(a.engine, 0x34) * rpmPerRad;
        v.idle = field<float>(a.engine, 0x74) * rpmPerRad;
        v.redline = field<float>(a.engine, 0x70) * rpmPerRad;
        if (!std::isfinite(v.rpm) || v.rpm < 0 || v.rpm > 40000 || !std::isfinite(v.redline) || v.redline < 1000 ||
            v.redline > 25000)
            return false;
        if (!std::isfinite(v.idle) || v.idle < 300 || v.idle >= v.redline * .6f) v.idle = std::min(850.f, v.redline * .4f);
        if (valid(obj.comp)) memcpy(&a.plate, (void*)(obj.comp + 0x508), sizeof a.plate);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void pedal(Address controller, uint64_t action, float value) {
    // A short-lived driver input. Never renew a pedal in a passenger seat or after unload.
    float pair[2] = {value, 0};
    using Write = int64_t (*)(Address, uint64_t, const float*, int, int);
    reinterpret_cast<Write>(image + 0x5299a50)(controller, action, pair, 1, 55);
}
void clutch(Address t, bool engaged) {
    field<float>(t, 0x58) = field<float>(t, 0x60) = engaged ? 1.f : 0.f;
    field<unsigned char>(t, 0x6c) = engaged ? 0 : 1;
}
// Caller has validated the transmission identity. Restore only once when
// entering native drive, then keep reading telemetry without writing anything.
void restoreDrive(Car& a) {
    if (!a.touched) return;
    field<int>(a.box, 0xdc) = a.stockLo;
    field<int>(a.box, 0xd8) = a.stockHi;
    if (a.changedRatio) {
        field<float>(a.box, 0x78) = a.stockFinal;
        const int gear = field<int>(a.box, 0xc4);
        const Address ratios = field<Address>(a.box, 0x28);
        if (gear >= 0 && gear < a.count && valid(ratios)) {
            const float ratio = field<float>(ratios, 4 * gear) * a.stockFinal;
            if (std::isfinite(ratio)) field<float>(a.box, 0x84) = ratio;
        }
    }
    if (a.open) clutch(a.box, true);
    a.touched = a.changedRatio = a.factorChanged = a.open = a.neutral = false;
}
} // namespace
bool inspectCar(const Vehicle& v, Car& a, Input& in, const char*& why) {
    static const int ok = layout();
    if (ok != 1) {
        why = ok < 0 ? "Another gearbox mod is active. Restart without it." : "Unsupported game build or modified controls";
        return false;
    }
    vmods::Info obj;
    if (!vmods::inspect(v, &obj) || !read(obj, a, in)) {
        why = "Waiting for a supported vehicle";
        return false;
    }
    return true;
}
bool apply(Car& a, const Command& o, float multiplier) {
    __try {
        if (!same(a) || a.cvt || component(0x4ec2d10, a.ecs) != a.control ||
            field<Address>(component(0x50572a0, a.ecs), 0xf0) != a.engine)
            return false;
        if (o.neutral) {
            if (!a.neutral) restoreDrive(a);
            // The tachometer and the vehicle mixer share a free-rev signal.
            // Keep it out of the physical engine, even when the car is rolling.
            a.touched = a.open = a.neutral = true;
            clutch(a.box, false);
            pedal(a.control, 0xEA0151DC00000000ull, 0.f);
            if (o.overrideBrake) pedal(a.control, 0x0E83633C00000000ull, o.brake);
            return true;
        }
        a.neutral = false;
        if (o.nativeDrive) {
            restoreDrive(a);
            return true;
        }
        const int lo = physical(a, o.lo), hi = physical(a, o.hi);
        if (lo < 0 || hi < lo || hi >= a.count) return false;
        Address t = a.box;
        int now = field<int>(t, 0xc4), target = field<int>(t, 0xcc);
        int gear = o.force ? physical(a, o.force) : std::clamp(now, lo, hi);
        if (gear < lo || gear > hi) return false;
        const Address ratios = field<Address>(t, 0x28);
        if (!valid(ratios)) return false;
        float drive = a.stockFinal * multiplier;
        const float effective = field<float>(ratios, 4 * gear) * drive;
        if (!std::isfinite(effective) || std::abs(effective) < .0001f || std::abs(effective) > 1000.f) return false;
        a.touched = true;
        field<int>(t, 0xdc) = lo;
        field<int>(t, 0xd8) = hi;
        if (a.changedRatio || multiplier != 1.f) {
            field<float>(t, 0x78) = drive;
            a.changedRatio = multiplier != 1.f;
        }
        // When holding a gear, reject a conflicting target without repeatedly
        // resetting an already engaged clutch and re-applying its ratio.
        const bool pendingOnly = o.ownRange && gear==now && !o.force && (target<lo || target>hi);
        if(pendingOnly){
            field<int>(t,0xcc) = gear;
            field<float>(t,0x70) = 0.f;
        }
        const bool sync = !pendingOnly && (gear != now || o.force != 0 || target < lo || target > hi);
        if (sync) {
            field<int>(t, 0xc4) = gear;
            field<int>(t, 0xcc) = gear;
            field<float>(t, 0x70) = 0.f;
        }
        if (sync || multiplier != 1.f || a.factorChanged) field<float>(t, 0x84) = effective;
        a.factorChanged = multiplier != 1.f;
        if (o.disengage || a.open || sync) clutch(t, !o.disengage);
        a.open = o.disengage;
        if (o.rev >= 0 && o.rev <= 25000) field<float>(a.engine, 0x34) = o.rev / rpmPerRad;
        if (o.overrideGas) pedal(a.control, 0xEA0151DC00000000ull, o.gas);
        if (o.overrideBrake) pedal(a.control, 0x0E83633C00000000ull, o.brake);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void release(Car& a) {
    if (a.touched) {
        __try {
            if (same(a)) restoreDrive(a);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    a = {};
}
#else
bool inspectCar(const Vehicle&, Car&, Input&, const char*& why) {
    why = "Simulation";
    return false;
}
bool apply(Car&, const Command&, float) {
    return false;
}
void release(Car& a) {
    a = {};
}
#endif
#if !defined(_WIN32) || !defined(_MSC_VER) || defined(KEROSENE_NO_VEHICLE_AUDIO)
void effects(const Car&, float, float, float) {
}
bool emitterReady() {
    return false;
}
void soundTick(uint32_t, bool) {
}
const char* turboState() { return soundState(); }
bool sound(const Car&, bool, tuning::Note) {
    return false;
}
const char* soundState() {
#if defined(KEROSENE_NO_VEHICLE_AUDIO)
    return "Vehicle audio unavailable in this build";
#else
    return "Simulation";
#endif
}
void shutdownSound() {
}
#endif
} // namespace drive
