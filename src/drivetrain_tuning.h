// Private implementation, included only from drivetrain.cpp.
#pragma once
#include <charconv>
#include <map>
#include <vector>
#include "drivetrain_fuel.h"
#include "drivetrain_cluster.h"
namespace drive::tuning {
namespace {
Tune tune;
boost::Options boostCfg;
fuel::Options fuelCfg;
probe::Instruments inst;
struct Binding {
    std::string name;
    int* number;
    bool* flag;
    int lo, hi;
};
std::vector<Binding> bindings;
struct History {
    Track best{};
    float top = 0;
    bool metric = true;
    int from = 0, to = 0;
};
std::map<std::string, History> records;
struct Session {
    std::string id;
    bool allowed = false;
    const char* status = "Enter a car";
    Sound voice;
    SelectorControl box;
    Meter meter;
    boost::Gauge gauge;
    boost::Fitment turbo;
    fuel::Tank tank;
    probe::Readings instruments;
    bool electric = false, listening = false;
    float relative = probe::missing;
    Input input;
    int pending = 0, sent = 0, accepted = 0, mode = -1;
    unsigned gameClock = 0;
    bool seen = false;
    void quiet() {
        voice = {};
        box = {};
        meter.stop();
        pending = 0;
        seen = false;
    }
};
Session s;
bool active() { return settings.enabled && s.allowed; }
void changeSound() {
    s.voice.cancel();
    s.pending = s.sent = s.accepted = 0;
    save();
}
void stopDashboard() {
    if (!s.listening) return;
    Ms now{};
    bool ready{};
    sampleDashboard(0, s.instruments.packet, now, ready);
    s.listening = false;
}
void leave() {
    stopDashboard();
    if (s.id.empty()) return;
    if (s.allowed && s.meter.top > 0) {
        if (records.size() >= 64) records.clear();
        const Meter& m = s.meter;
        records[s.id] = {m.best, m.top, m.metric, m.from, m.to};
    }
    s = {};
}
void mount(const std::string& id, uint64_t model, bool driver, const Car& car, int gears) {
    s.id = id;
    auto* entry = models::find(models::VEHICLES, model);
    bool electric = entry && (entry->name == "neon" || entry->name == "raiden");
    s.electric = electric;
    s.turbo.factory = entry && boost::factoryTurbo(entry->name);
    s.allowed = driver && !car.telemetryOnly() && !electric && gears > 1;
    s.status = !driver ? "Driver only" : !s.allowed ? "Unsupported drive" : "Ready";
    if (auto it = records.find(id); it != records.end()) {
        auto& m = s.meter;
        const auto& h = it->second;
        m.best = h.best;
        m.top = h.top;
        m.metric = h.metric;
        m.from = h.from;
        m.to = h.to;
    }
}
void previewSound(int kind) {
    if (!settings.enabled) return util::toast("Turn on Drivetrain & Sound > Enabled");
    if (!s.allowed) return util::toast("Sound preview unavailable - %s", s.status);
    if (s.input.speed >= .35f || s.input.gas >= .05f) return util::toast("Stop and release the accelerator");
    if (tune.style != 5 && !emitterReady()) return util::toast("Exhaust unavailable - %s", soundState());
    s.sent = s.accepted = 0;
    s.pending = kind;
}
void run(const Input& in, const Command& cmd, int gear, bool changed, bool priority, bool struggle, Motion motion,
         unsigned game) {
    s.input = in;
    const bool paused = s.seen && (game <= s.gameClock || game - s.gameClock > 220);
    s.seen = true;
    s.gameClock = game;
    const bool suspended = paused || struggle || ui::textInputActive();
    auto& v = s.voice;
    const int pending = s.pending;
    s.pending = 0;
    v.tick(tune, in, cmd, gear, changed, priority, pending == 1, pending == 2, suspended, &settings);
    if (pending && !v.shot && !v.preview) util::toast("Wait for idle in D or N, then try again");
    if (tune.anyHUD() && !suspended)
        s.meter.sample(tune, in, cmd, gear, motion, game, settings.units != 0);
    else
        s.meter.stop();
}
void event(const Car& a) {
    ++s.sent;
    if (sound(a, true, s.voice.note)) ++s.accepted;
}
constexpr float line = .021f;
void sampleInstruments(const Vehicle& v, const Car& car, const Input& in, const Command& command) {
    const bool requested = settings.hud && boostCfg.enabled && !s.electric;
    if (requested && s.turbo.due(in.time)) {
        vmods::Info info{};
        uint32_t item = 0;
        const bool ok = vmods::inspect(v, &info) && info.ecs == car.ecs &&
                        vmods::slot(info, boost::inductionSlot, &item);
        s.turbo.sample(in.time, ok, item);
    }
    const bool boostOn = requested && s.turbo.fitted();
    auto& t = s.instruments;
    const bool needed = settings.hud && (inst.readsVehicle() || (boostOn && boostCfg.model));
    t.select(needed ? car.ecs : 0);
    bool connected = false;
    Ms now = 0;
    if (t.owner && !s.electric && (inst.oil || inst.voltage)) {
        sampleDashboard(t.owner, t.packet, now, connected);
        s.listening = true;
    } else stopDashboard();
    if (t.owner) {
        t.update(engineProbe(car), uint32_t(MISC::GET_GAME_TIMER()), now, connected);
        if (!inst.oil || s.electric) t.oil = probe::missing;
        if (!inst.voltage || s.electric) t.voltage = probe::missing;
    }
    const float rpm = command.rev >= 0 ? command.rev : in.rpm;
    s.relative = in.redline > 0 ? std::clamp(rpm / in.redline, 0.f, 1.f) : probe::missing;
    const float load = command.disengage || command.stall || s.electric ? probe::missing : t.direct.load;
    if (boostOn) s.gauge.update(boostCfg, turboSignal(car), in.time, load);
    else s.gauge = {};
}
cluster::Grid grid() { return cluster::Grid(settings.hudStyle, inst, s.instruments, s.relative); }
void showGauges(bool show) {
    inst.motor = inst.oil = inst.outside = inst.load = inst.voltage = inst.relative = show;
    boostCfg.enabled = fuelCfg.enabled = show;
    if (show) settings.hud = true;
    save();
}
void sampleFuel(const Vehicle& v, Ms now) {
    auto& tank = s.tank;
    if (!settings.hud || !fuelCfg.enabled) {
        tank = {};
    } else if (tank.due(now)) {
        float cap = 0, level = 0;
        const bool ok = vfuel::read(v, &cap, &level);
        tank.update(now, ok, cap, level);
    }
}
bool fuelVisible() {
    return settings.enabled && settings.hud && fuelCfg.enabled && s.tank.valid();
}
float fuelHeight() {
    if (!fuelVisible()) return 0.f;
    return fuelCfg.style == 2 ? line : fuelCfg.style == 3 ? .018f : .033f;
}
uint32_t gaugeColour(int index) {
    const uint32_t colors[] = {ui::accent(), 0x54d9ffff, 0x55efb0ff, 0xffb54eff, 0xff6368ff, 0xf3f6ffff};
    return colors[index];
}
std::string fuelAmounts() {
    const auto& tank = s.tank;
    const char* fmt = tank.capacity < 1000 ? "%.1f / %.1f" : "%.0f / %.0f";
    return util::fmt(fmt, tank.level, tank.capacity);
}
void drawFuel(float x, float y, float w) {
    const auto& g = s.tank;
    const auto& cfg = fuelCfg;
    const bool low = g.low(cfg);
    const bool critical = low && g.fill() <= cfg.warning * .005f;
    const auto warning = critical ? 0xff594affu : 0xffbf4dffu;
    const auto ink = low ? warning : gaugeColour(cfg.color);
    const auto label = low && cfg.flash && (g.sampled / 500) % 2 ? 0xffefd8ffu : ink;
    const float left = x + w * .05f, width = w * .90f;
    if (cfg.style != 3) {
        ui::text(low ? "LOW FUEL" : "FUEL", left, y + .0095f, .0126f, label, 0);
        std::string number = cfg.display == 1 ? fuelAmounts() : util::fmt("%d%%", g.percent());
        if (cfg.display == 2) number = fuelAmounts() + "   " + number;
        ui::text(number, left + width, y + .0095f, cfg.display == 2 ? .0124f : .0146f,
                 low ? ink : 0xf2f6ffffu, 2);
    }
    if (cfg.style == 2) return;
    const float top = y + (cfg.style == 3 ? .004f : .020f);
    ui::text("E", left, top + .003f, .0105f, label, 0);
    ui::text("F", left + width, top + .003f, .0105f, 0xc3cdddff, 2);
    const float start = left + .066f * width, track = .868f * width;
    ui::rect(start, top, track, .006f, 0x364355df);
    if (g.level > 0) ui::rect(start, top, track * g.fill(), .006f, ink);
    const int n = cfg.style == 1 ? 16 : 4;
    for (int i = 1; i < n; ++i)
        ui::rect(start + track * (float(i) / n - .003f), top, track * .006f, .006f, 0x080a11fe);
    if (cfg.warning > 0)
        ui::rect(start + track * (cfg.warning * .01f - .003f), top - .001f, track * .006f, .008f, 0xffc167ff);
}
bool boostVisible() {
    return settings.enabled && settings.hud && boostCfg.enabled && !s.electric && s.turbo.fitted();
}
float boostHeight() {
    if (!boostVisible()) return 0.f;
    return boostCfg.style == 2 ? line : boostCfg.style == 3 ? .018f : .033f;
}
std::string boostText(float value, bool unit) {
    const char* forms[] = {"%.2f", "%.1f", "%.0f", "%.0f"};
    const char* suffixes[] = {" bar", " psi", " kPa", "%"};
    return util::fmt(forms[boostCfg.units], boostCfg.value(value)) + (unit ? suffixes[boostCfg.units] : "");
}
void drawBoost(float x, float y, float w) {
    const auto& g = s.gauge;
    const auto& opt = boostCfg;
    const float left = x + w * .05f, width = w * .90f;
    const auto ink = gaugeColour(opt.color);
    if (opt.style != 3) {
        ui::text("BOOST", left, y + .0095f, .0126f, ink, 0);
        const bool showPeak = opt.hold && opt.peakValue && g.reading;
        ui::text(g.reading ? boostText(g.shown, true) : "--", left + width * (showPeak ? .62f : 1.f), y + .0095f,
                 .0146f, 0xf2f6ffff, 2);
        if (showPeak)
            ui::text("PK " + boostText(g.peak, false), left + width, y + .0095f, .012f, 0xb9c6d9ff, 2);
    }
    if (opt.style == 2) return;
    const float top = y + (opt.style == 3 ? .004f : .020f);
    ui::rect(left, top, width, .006f, 0x364355df);
    if (g.shown > .0001f) ui::rect(left, top, width * g.shown, .006f, ink);
    if (opt.style == 1) {
        for (int i = 1; i < 24; ++i)
            ui::rect(left + width * (i / 24.f - .002f), top, width * .004f, .006f, 0x080a11fe);
    } else {
        for (int i = 1; i < 4; ++i)
            ui::rect(left + width * (i * .25f - .002f), top, width * .004f, .006f, 0x080a11aa);
    }
    if (opt.hold && g.peak > .004f)
        ui::rect(left + width * std::clamp(g.peak - .004f, 0.f, .992f), top - .0015f, width * .008f, .009f, 0xffffffff);
}
float height() {
    const float gauges = boostHeight() + fuelHeight() + grid().height();
    if (!active()) return gauges;
    const auto& t = tune;
    return gauges + line * (t.pedals + t.globe + t.drift + t.prediction + t.timing + 2 * t.quarter + t.brake + t.rolling +
                   t.delta + t.records) +
           (t.graph ? .052f : 0.f);
}
std::string seconds(float x) { return x > 0 ? util::fmt("%.2f s", x) : "--"; }
std::string trap(float sec, float speed) {
    return sec > 0 ? util::fmt("%.2f s  @ %.0f", sec, speed * (settings.units ? 3.6f : 2.236936f)) : "--";
}
void draw(float x, float y, float w) {
    const auto dials = grid();
    dials.draw(x, y, w, inst);
    y += dials.height();
    if (boostVisible()) {
        drawBoost(x, y, w);
        y += boostHeight();
    }
    if (fuelVisible()) {
        drawFuel(x, y, w);
        y += fuelHeight();
    }
    if (!active()) return;
    const auto& t = tune;
    const auto& m = s.meter;
    const auto& b = s.box;
    const auto& p = s.input;
    const auto& r = m.recent;
    const bool km = settings.units != 0;
    const uint32_t white = 0xeef3faff, muted = 0xafbbcdff, green = 0x5de6acff, red = 0xff746bff;
    auto row = [&](const std::string& label, const std::string& value, uint32_t color = 0xeef3faff) {
        ui::text(label, x + .05f * w, y + .010f, .0128f, muted, 0);
        ui::text(value, x + .95f * w, y + .010f, .0136f, color, 2);
        y += line;
    };
    if (t.pedals) {
        auto bar = [&](const char* label, float offset, float value, uint32_t color) {
            ui::text(label, x + w * offset, y + .01f, .0128f, muted, 0);
            float left = x + w * (offset + .13f);
            ui::rect(left, y + .006f, w * .29f, .007f, 0x354151ff);
            if (value > .001f) ui::rect(left, y + .006f, w * .29f * value, .007f, color);
        };
        bar("GAS", .05f, p.gas, green);
        bar("BRK", .53f, p.brake, red);
        y += line;
    }
    if (t.globe) row("G  FWD / LAT", util::fmt("%+.2f / %+.2f", m.gx, m.gy));
    if (t.drift)
        row(m.driftSince ? "SLIDE" : "SLIP", util::fmt("%+.0f deg   %.1f s", m.angle, m.driftTime),
            m.driftSince ? green : white);
    if (t.prediction) {
        auto rpm = [](float v) { return v > 0 ? std::to_string(int(v + .5f)) : std::string("--"); };
        row("RPM - / +", util::fmt("%s / %s", rpm(b.down).c_str(), rpm(b.up).c_str()),
            b.down >= p.redline ? red : white);
    }
    if (t.timing)
        row("SHIFT",
            p.time < b.denied ? "Rejected"
            : b.holdGear      ? util::fmt("M%d  %.1f s", b.holdGear, float(b.holdUntil - p.time) * .001f)
            : b.actualMs >= 0 ? util::fmt("%d ms", b.actualMs)
                              : "--",
            p.time < b.denied ? red : white);
    if (t.quarter) {
        row("1/8 mi", trap(r.eighth, r.eighthSpeed));
        row("1/4 mi", trap(r.quarter, r.trap));
    }
    if (t.brake)
        row(km ? "100-0" : "60-0", m.braking || r.braking
                                       ? util::fmt(km ? "%.1f m" : "%.1f ft",
                                                   (m.braking ? m.brakeDistance : r.braking) * (km ? 1.f : 3.28084f))
                                       : "--");
    if (t.rolling)
        row(util::fmt("%d-%d", t.from, t.to), t.from >= t.to     ? "Check range"
                                              : m.rollingAt >= 0 ? seconds(float(p.time - m.rollingAt) * .001f)
                                                                 : seconds(r.rolling));
    if (t.delta)
        row(km ? "0-100 DELTA" : "0-60 DELTA", m.compare ? util::fmt("%+.2f s", m.delta) : "--",
            m.compare ? (m.delta <= 0 ? green : red) : white);
    if (t.records) row(km ? "BEST 0-100" : "BEST 0-60", seconds(m.best.speed[100]), green);
    if (t.graph) {
        const float bar = .90f * w / 25.f;
        auto& ref = m.best.speed;
        auto& cur = m.run.speed;
        const float scale = .038f / std::max({.1f, cur[100], ref[100], cur[52] * 2.f, cur[24] * 4.f});
        for (int i = 1; i <= 25; ++i) {
            float left = x + .05f * w + (i - 1) * bar;
            float v = std::min(.039f, cur[i * 4] * scale);
            if (v > 0) ui::rect(left, y + .042f - v, bar * .78f, v, ui::accent());
            if (ref[i * 4]) ui::rect(left, y + .042f - std::min(.039f, ref[i * 4] * scale), bar * .83f, .0016f, green);
        }
    }
}
} // namespace
bool readRatios() { return (settings.mode && settings.fast) || tune.guard || tune.paddles || tune.shiftPct || tune.prediction; }
void resetAutomatic() {
    tune.shiftPct = 0;
    tune.paddles = false;
    tune.holdSec = Tune{}.holdSec;
    s.box = {};
}
void writeDefaults(util::Ini& config) {
    for (const auto& b : bindings) config.seti("drive_" + b.name, b.number ? *b.number : int(*b.flag));
}
Pages createPages() {
    // Create every page before taking references into the menu vector.
    // Keep existing identifiers for Stream Deck buttons already in use.
    return {ui::create("Overrun & Burble", "drive_lab_burble"), ui::create("Live Instruments", "drive_lab_hud"),
            ui::create("Performance Tests", "drive_lab_times"), ui::create("Session Results", "drive_lab_results"),
            ui::create("Boost Gauge", "drive_turbo_gauge"), ui::create("Fuel Gauge", "drive_fuel_gauge"),
            ui::create("Engine & Climate", "drive_climate")};
}
void buildMenu(const Pages& ids, int automaticId, int manualId, util::Ini& config) {
    bindings.clear();
    auto menu = [](int id) -> ui::Menu& {
        auto& m = ui::get(id);
        m.remember = false;
        return m;
    };
    auto& soundMenu = menu(ids.burble);
    auto& shifts = menu(automaticId);
    auto& manual = menu(manualId);
    auto& hud = menu(ids.instruments);
    auto& timer = menu(ids.timer);
    auto& best = menu(ids.results);
    auto& turbo = menu(ids.turbo);
    auto& tank = menu(ids.fuel);
    auto& engine = menu(ids.engine);
    auto flag = [](ui::Menu& m, bool& field, const char* key, const char* label, const char* help) {
        bindings.push_back({key, nullptr, &field, 0, 1});
        m.toggle(label, &field, help, save);
    };
    auto num = [](ui::Menu& m, int& field, const char* key, const char* label, int lo, int hi, int step,
                  const char* fmt, const char* help) {
        int* ptr = &field;
        bindings.push_back({key, ptr, nullptr, lo, hi});
        m.integer(label, ptr, lo, hi, step, fmt, std::string(help) + " Select for direct entry.", save);
        m.onEnter([=] {
            ui::textInput(util::fmt("%s (%d - %d)", label, lo, hi), std::to_string(*ptr), [=](const std::string& str) {
                int v = 0;
                auto result = std::from_chars(str.data(), str.data() + str.size(), v);
                if (result.ec != std::errc{} || result.ptr != str.data() + str.size() || v < lo || v > hi)
                    return util::notify("Expected %d to %d", lo, hi);
                *ptr = v;
                save();
            });
        });
    };
    flag(soundMenu, tune.burble, "burble", "Burble on Lift",
         "Hold the accelerator for at least 0.18 s above the thresholds, then "
         "lift completely in gear.");
    bindings.push_back({"style", &tune.style, nullptr, 0, 5});
    soundMenu
        .list("Sound Profile", &tune.style, {"Original", "Intensity", "Damping", "Blended", "Alternate", "Engine Only"},
              "Blended combines intensity and damping. Alternate changes the exhaust mix. Engine Only pulses the "
              "engine sound without extra pops.",
              changeSound)
        .action("Play One", "Stop in D or N and release the accelerator to hear one pulse.", [] { previewSound(1); })
        .action("Play Sequence", "Preview this pattern once at idle. Pull away to cancel.", [] { previewSound(2); });
    bindings.push_back({"minRpm", &tune.minRpm, nullptr, 1000, 9000});
    rpmControl(ids.burble, "Minimum RPM", &tune.minRpm, 1000, 9000, 100, &settings.burblePct, 1, 100,
        "Stay above this RPM as you lift. A low automatic shift point may prevent reaching it.");
    num(soundMenu, tune.minLoad, "minLoad", "Minimum Throttle", 15, 100, 5, "%d%%",
        "How much pedal input arms the next lift.");
    num(soundMenu, tune.intensity, "intensity", "Event Intensity", 5, 100, 5, "%d%%",
        "Applies to Intensity, Blended, Alternate and Engine Only. Very low values can be silent.");
    num(soundMenu, tune.damp, "damp", "Damping", 0, 30, 1, "%d dB",
        "Reduces each pulse in Damping, Blended and Alternate. Some vehicles may ignore it.");
    num(soundMenu, tune.duration, "duration", "Duration", 200, 3500, 50, "%d ms",
        "Maximum sequence length. Throttle, braking and shifts end road "
        "sequences early.");
    num(soundMenu, tune.gap, "gap", "Pulse Interval", 60, 400, 5, "%d ms",
        "Small values give a faster ripple. Actual spacing depends on frame "
        "rate.");
    num(soundMenu, tune.jitter, "jitter", "Interval Variation", 0, 75, 5, "%d%%",
        "Random variation around the pulse interval. Zero gives an even rhythm.");
    num(soundMenu, tune.chance, "chance", "Chance on Lift", 5, 100, 5, "%d%%",
        "Probability per qualifying lift. Parked previews always play.");
    flag(soundMenu, tune.fade, "fade", "Taper Off",
         "Space the pulses farther apart toward the end. Also fade the selected "
         "sound parameters.");
    soundMenu.info(
        "Events Accepted", "Accepted exhaust requests since the last preview. Actual volume varies by car.",
        [] { return tune.style == 5 ? std::string("Engine only") : util::fmt("%d / %d", s.accepted, s.sent); });
    flag(shifts, tune.paddles, "paddles", "Temporary Manual in D",
         "Above 22 km/h, shift temporarily. One quick follow-up tap can wait for engagement. "
         "At low speed, use the selector. A pad tap crossing the threshold is ignored.");
    num(shifts, tune.holdSec, "holdSec", "Return to D", 1, 15, 1, "%d s",
        "Hold the gear after the last tap. Approaching either RPM limit releases "
        "it early.");
    flag(manual, tune.guard, "guard", "Manual Downshift Guard",
         "Reject unsafe downshifts, including first gear from neutral, if predicted RPM is too high "
         "or the ratios are missing.");
    num(shifts, tune.shiftPct, "shiftPct", "Full Throttle Upshift", 0, 100, 5, "%d%%",
        "0 uses regular automatic shifting. In D at high throttle, shift at this percentage of redline. "
        "Only shift up if the next gear stays above idle.");
    shifts.val([] { return rpmPercentText(tune.shiftPct); });
    hud.link("Engine & Climate", ids.engine, "Engine and oil temperatures, outside air, load, voltage and RPM percentage.");
    hud.link("Boost Gauge", ids.turbo, "Use the turbo signal, estimate boost from load or combine both on turbo cars.");
    flag(turbo, boostCfg.enabled, "boost", "Show Boost Gauge",
         "Show boost for factory turbos and installed turbo upgrades. Pressure is an estimate in every mode.");
    auto choices = [&](ui::Menu& page, int& v, const char* key, const char* label, std::vector<std::string> opts, const char* help) {
        bindings.push_back({key, &v, nullptr, 0, int(opts.size()) - 1});
        page.list(label, &v, std::move(opts), help, save);
    };
    const std::vector<std::string> layouts = {"Bar & Value", "Segments & Value", "Value Only", "Bar Only"};
    const std::vector<std::string> colours = {"Menu Accent", "Ice Blue", "Mint", "Amber", "Red", "White"};
    choices(turbo, boostCfg.model, "boostModel", "Boost Source", {"GTA Signal", "Signal + Load", "Load Estimate"},
            "GTA Signal follows the turbo sound. Signal + Load fills gaps using positive engine load. Load Estimate uses "
            "the square of positive load alone. Falls back to the signal if load is unavailable.");
    num(turbo, boostCfg.assist, "boostAssist", "Load Assist", 0, 100, 5, "%d%%",
        "Signal + Load only. Maximum contribution from load at full power. The stronger reading wins.");
    choices(turbo, boostCfg.units, "boostUnits", "Boost Units", {"bar", "psi", "kPa", "%"},
            "Choose a pressure unit or show the calibrated signal as a percentage.");
    choices(turbo, boostCfg.style, "boostStyle", "Gauge Style", layouts,
            "Choose the gauge layout. Bar Only uses the least vertical space.");
    choices(turbo, boostCfg.color, "boostColor", "Gauge Colour", colours,
            "Change the label and bar colour independently of the RPM lights.");
    std::vector<std::string> scales;
    for (int i = 0; i <= 54; ++i) {
        float bar = (30 + 5 * i) * .01f;
        scales.push_back(util::fmt("%.2f bar / %.1f psi", bar, 14.503774f * bar));
    }
    choices(turbo, boostCfg.range, "boostRange", "Full Scale", std::move(scales),
            "Estimated pressure at full signal. Select to enter bar, psi or kPa using your chosen unit. Percent uses bar here.");
    turbo.onEnter([] {
        const int unit = boostCfg.units;
        const float factor = unit == 1 ? 14.503774f : unit == 2 ? 100.f : 1.f;
        ui::textInput(unit == 1 ? "Full scale in psi" : unit == 2 ? "Full scale in kPa" : "Full scale in bar",
                      util::fmt("%.2f", boostCfg.bar() * factor), [=](std::string value) {
            std::replace(value.begin(), value.end(), ',', '.');
            float v = 0;
            auto result = std::from_chars(value.data(), value.data() + value.size(), v);
            const float bar = v / factor;
            if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || !std::isfinite(bar) ||
                bar < .295f || bar > 3.005f)
                return util::notify("Range 0.30-3.00 bar / 4.4-43.5 psi / 30-300 kPa");
            boostCfg.range = std::clamp(int(std::lround((bar - .30f) * 20)), 0, 54);
            save();
        });
    });
    num(turbo, boostCfg.hold, "boostHold", "Peak Hold", 0, 5000, 250, "%d ms",
        "Hold the highest reading for this long. Zero hides both the marker and peak value.");
    flag(turbo, boostCfg.peakValue, "boostPeak", "Peak Value", "Show the peak number beside the live value when Peak Hold is active.");
    num(turbo, boostCfg.rise, "boostRise", "Rise Time", 0, 1500, 25, "%d ms",
        "Extra time to cover 90% of a rise. Zero follows GTA's smoothed sound signal directly.");
    num(turbo, boostCfg.fall, "boostFall", "Release Time", 0, 1500, 25, "%d ms",
        "Extra time to cover 90% of a drop. Zero follows the turbo signal directly.");
    num(turbo, boostCfg.floor, "boostFloor", "Idle Signal", 0, 25, 1, "%d%%",
        "Signal at zero boost. Raise only if this car has a steady turbo signal at idle.");
    num(turbo, boostCfg.full, "boostFull", "Full Boost Signal", 50, 200, 5, "%d%%",
        "Raw signal that fills the scale. Match the reading below at full load. Applies to all cars.");
    turbo.info("Turbo Equipment", "Based on the stock audio profile and the installed induction part. Independent of throttle.", [] {
        if (!settings.enabled || !settings.hud || !boostCfg.enabled) return std::string("Gauge off");
        if (s.id.empty()) return std::string("Enter a car");
        if (s.electric) return std::string("Electric");
        if (s.turbo.part == boost::Part::Supercharger) return std::string("Supercharger");
        if (s.turbo.part == boost::Part::Turbo) return std::string("Turbo upgrade");
        if (s.turbo.factory) return std::string("Factory turbo");
        return std::string(s.turbo.confirmed ? "No turbo detected" : "Slot unavailable");
    }).info("GTA Turbo Signal", "Raw turbo voice level before display calibration. It never uses pedal position.", [] {
        if (!settings.enabled || !settings.hud || !boostCfg.enabled) return std::string("Gauge off");
        if (!s.gauge.source) return std::string("No turbo signal");
        return util::fmt("%.1f%%", s.gauge.raw * 100.f);
    }).action("Reset Peak", "Set the peak marker to the current reading.", [] { s.gauge.resetPeak(); })
      .action("Reset Gauge", "Restore gauge defaults and keep its current on/off state.", [] {
          const bool enabled = boostCfg.enabled;
          boostCfg = {};
          boostCfg.enabled = enabled;
          s.gauge = {};
          save();
      });
    hud.link("Fuel Gauge", ids.fuel, "Show the tank level on the tachometer and set a low fuel warning.");
    flag(tank, fuelCfg.enabled, "fuel", "Show Fuel Gauge",
         "Read the current vehicle's fuel level. Hidden if there is no tank reading.");
    choices(tank, fuelCfg.display, "fuelReadout", "Fuel Readout", {"Percent", "Amount / Capacity", "Both"},
            "The amount and tank capacity use the game's own units.");
    choices(tank, fuelCfg.style, "fuelStyle", "Gauge Style", layouts, "Choose a fuel bar, numbers or both.");
    choices(tank, fuelCfg.color, "fuelColor", "Gauge Colour", colours, "Low fuel overrides this colour.");
    num(tank, fuelCfg.warning, "fuelWarning", "Low Fuel Warning", 0, 50, 5, "%d%%",
        "Amber below this level and red at half the threshold. Zero disables the warning.");
    flag(tank, fuelCfg.flash, "fuelFlash", "Flash Warning", "Pulse the low fuel label once a second.");
    tank.info("Current Tank", "Current amount and capacity from the vehicle. Only reads the tank.", [] {
        if (!settings.enabled || !settings.hud || !fuelCfg.enabled) return std::string("Gauge off");
        return s.tank.valid() ? fuelAmounts() : std::string("No tank reading");
    }).action("Reset Fuel Gauge", "Restore the fuel display defaults and keep its current on/off state.", [] {
        const bool enabled = fuelCfg.enabled;
        fuelCfg = {};
        fuelCfg.enabled = enabled;
        save();
    });
    hud.action("Show All Gauges", "Show all available engine, temperature, fuel and turbo gauges. Keep your preferred units.",
               [] { showGauges(true); })
       .action("Hide All Gauges", "Hide the extra gauges. Keep the tachometer, driving aids and timers.", [] { showGauges(false); });
    flag(engine, inst.motor, "engineTemp", "Engine Temperature", "Live temperature averaged across the vehicle's engines.");
    flag(engine, inst.oil, "oilTemp", "Oil Temperature",
         "Use the in-car display when available. Follow the same temperature formula between dashboard updates.");
    flag(engine, inst.outside, "airTemp", "Outside Temperature", "Air temperature in the game world.");
    flag(engine, inst.load, "engineLoad", "Engine Load", "Signed engine load. Negative values include engine braking and idle.");
    flag(engine, inst.voltage, "voltage", "Voltage", "Vehicle electrical system voltage with the engine running or stopped.");
    flag(engine, inst.relative, "relativeRPM", "RPM Percentage", "Current revs as a percentage of redline.");
    choices(engine, inst.scale, "temperatureUnit", "Temperature Units", {"Celsius", "Fahrenheit"},
            "Applies to all three temperature readings. Warning limits are entered in Celsius.");
    flag(engine, inst.decimal, "tempDecimal", "One Decimal Place", "Show tenths of a degree where available.");
    flag(engine, inst.warnings, "tempWarnings", "Heat Warnings", "Highlight hot readings in red. Display only.");
    num(engine, inst.motorLimit, "engineWarning", "Engine Warning", 60, 180, 1, "%d C", "Engine temperature warning in Celsius.");
    num(engine, inst.oilLimit, "oilWarning", "Oil Warning", 60, 200, 1, "%d C", "Oil temperature warning in Celsius.");
    flag(hud, tune.lamp, "lamp", "Shift Light",
         "Highlight the top edge of the Drivetrain tachometer near the shift "
         "point.");
    num(hud, tune.flashPct, "flashPct", "Light Threshold", 55, 100, 1, "%d%%",
        "Percentage of redline that lights the bar.");
    hud.val([] { return rpmPercentText(tune.flashPct); });
    flag(hud, tune.pedals, "pedals", "Pedal Bars", "Show accelerator and brake input side by side.");
    flag(hud, tune.globe, "globe", "G Forces", "Smoothed horizontal acceleration along and across the car in g.");
    flag(hud, tune.drift, "drift", "Slide Angle & Time",
         "View the angle between heading and travel plus the current or last "
         "slide time.");
    num(hud, tune.angle, "angle", "Slide Threshold", 5, 60, 1, "%d deg",
        "Minimum side angle for the slide timer above 14 km/h.");
    flag(hud, tune.prediction, "prediction", "Next Gear RPM",
         "Estimate RPM one gear down and one up, based on the gear ratios.");
    flag(hud, tune.timing, "timing", "Shift Feedback",
         "Approximate time from a gear request to observed engagement. Also "
         "shows temporary gear holds and rejected taps.");
    flag(timer, tune.quarter, "quarter", "Drag Strip",
         "Show eighth and quarter mile times and trap speeds. Stop briefly to "
         "arm a new run.");
    flag(timer, tune.rolling, "rolling", "Rolling Sprint",
         "Accelerate through both speeds. The thresholds use your tachometer "
         "units.");
    num(timer, tune.from, "from", "Rolling Start", 10, 300, 5, "%d", "Start speed. Set lower than the finish speed.");
    num(timer, tune.to, "to", "Rolling Finish", 20, 400, 5, "%d",
        "Finish speed. Changing either threshold resets this record.");
    flag(timer, tune.brake, "brake", "Braking Distance",
         "Brake from above 100 km/h or 60 mph. The last result stays visible even if holding the brake selects "
         "reverse.");
    flag(timer, tune.delta, "delta", "Live Delta",
         "Compare your standing start against the quickest matching run. Green "
         "means ahead.");
    flag(timer, tune.graph, "graph", "Sprint Graph",
         "Elapsed time versus speed from rest. Green ticks mark your best run. "
         "Lower bars are faster.");
    flag(timer, tune.records, "records", "Best Standing Start",
         "Show the quickest 0-100 km/h or 0-60 mph in this car this session.");
    timer.link("Session Results", ids.results,
               "View best times recorded while instruments were enabled. "
               "Changing units resets the data.");
    best.info("Top Speed", "Highest forward speed.",
              [] {
                  return util::fmt(settings.units ? "%.1f km/h" : "%.1f mph",
                                   s.meter.top * (settings.units ? 3.6f : 2.236936f));
              })
        .info("0-100 / 0-60", "Standing start in km/h or mph.", [] { return seconds(s.meter.best.speed[100]); })
        .info("0-200 / 0-130", "Standing start in km/h or mph.", [] { return seconds(s.meter.best.zeroHigh); })
        .info("100-200 / 60-130", "Second split of a standing run.", [] { return seconds(s.meter.best.split); })
        .info("1/8 Mile", "Time and trap speed.", [] { return trap(s.meter.best.eighth, s.meter.best.eighthSpeed); })
        .info("1/4 Mile", "Time and trap speed.", [] { return trap(s.meter.best.quarter, s.meter.best.trap); })
        .info("Rolling Sprint", "Fastest rolling sprint for the selected range.",
              [] { return seconds(s.meter.best.rolling); })
        .info("Last Stop", "Most recent completed stop, including an immediate change to reverse.",
              [] {
                  auto v = s.meter.recent.braking;
                  return v ? util::fmt(settings.units ? "%.1f m" : "%.1f ft", v * (settings.units ? 1.f : 3.28084f))
                           : std::string("--");
              })
        .info("Best Stop", "Shortest complete braking distance.",
              [] {
                  auto v = s.meter.best.braking;
                  return v ? util::fmt(settings.units ? "%.1f m" : "%.1f ft", v * (settings.units ? 1.f : 3.28084f))
                           : std::string("--");
              })
        .action("Reset This Car", "Clear session measurements for this car only.", [] {
            records.erase(s.id);
            s.meter = {};
        });
    for (auto& b : bindings) {
        const auto key = "drive_" + b.name;
        if (b.number)
            *b.number = std::clamp(config.geti(key, *b.number), b.lo, b.hi);
        else
            *b.flag = config.geti(key, *b.flag ? 1 : 0) == 1;
    }
}
} // namespace drive::tuning
