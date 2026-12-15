// Private implementation, included only from drivetrain.cpp.
#pragma once
#include <charconv>
#include <map>
#include <vector>
namespace drive::tuning {
namespace {
Tune tune;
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
void leave() {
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
    s.allowed = driver && !car.cvt && !electric && gears > 1;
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
    v.tick(tune, in, cmd, gear, changed, priority, pending == 1, pending == 2, suspended);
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
float height() {
    if (!active()) return 0;
    const auto& t = tune;
    return line * (t.pedals + t.globe + t.drift + t.prediction + t.timing + 2 * t.quarter + t.brake + t.rolling +
                   t.delta + t.records) +
           (t.graph ? .052f : 0.f);
}
std::string seconds(float x) { return x > 0 ? util::fmt("%.2f s", x) : "--"; }
std::string trap(float sec, float speed) {
    return sec > 0 ? util::fmt("%.2f s  @ %.0f", sec, speed * (settings.units ? 3.6f : 2.236936f)) : "--";
}
void draw(float x, float y, float w) {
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
bool readRatios() { return tune.guard || tune.paddles || tune.shiftPct || tune.prediction; }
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
            ui::create("Performance Tests", "drive_lab_times"), ui::create("Session Results", "drive_lab_results")};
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
    num(soundMenu, tune.minRpm, "minRpm", "Minimum RPM", 1000, 9000, 100, "%d RPM",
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
         "Above 22 km/h, shift buttons select a gear temporarily. At lower "
         "speeds they still change the selector.");
    num(shifts, tune.holdSec, "holdSec", "Return to D", 1, 15, 1, "%d s",
        "Hold the gear after the last tap. Approaching either RPM limit releases "
        "it early.");
    flag(manual, tune.guard, "guard", "Manual Downshift Guard",
         "Reject a manual downshift if predicted RPM is too high or ratios are "
         "missing.");
    num(shifts, tune.shiftPct, "shiftPct", "Full Throttle Upshift", 0, 100, 5, "%d%%",
        "0 uses regular automatic shifting. In D at high throttle, shift at this percentage of redline. "
        "Only shift up if the next gear stays above idle.");
    flag(hud, tune.lamp, "lamp", "Shift Light",
         "Highlight the top edge of the Drivetrain tachometer near the shift "
         "point.");
    num(hud, tune.flashPct, "flashPct", "Light Threshold", 55, 100, 1, "%d%%",
        "Percentage of redline that lights the bar.");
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
