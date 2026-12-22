// Kerosene - Vehicle spawner and vehicle options.
//
// Spawning goes through ViceHook's spawnVehicle (the game's async creation task, pinned until it
// completes: tried in game 2026-12-01). Model keys are 64-bit, built from model names
// (util::modelKey), and the list only shows models the game accepts (models::validateSome).
//
// Translations (0.10.0): vehicle, version and category names in the selected language, by xuanwoa (github.com/xuanwoa,
// pull request #15).
#include "LucasualModZ.h"

#include <map>

namespace vehicles {
    namespace {
        // ---- spawner state ----
        bool g_spawnInside = true, g_despawnPrev = true, g_showRejected = false;
        int g_place = 0;        // 0 Beside You (Kerosene's own clearance search), 1 On the Road (the game's road nodes, EXP)
        int g_limit = 20;       // Despawn Previous off: the most spawned vehicles kept (the oldest goes first)
        Vehicle g_last;
        std::vector<Vehicle> g_spawned;  // what this spawner made that may still exist, oldest first
        int g_catMenu = -1, g_searchMenu = -1, g_versionsMenu = -1;
        uint64_t g_versionsKey = 0;  // the model the Versions page lists
        int g_cat = 0;
        std::string g_lastName;
        double g_nextPrune = 0;

        // Spawn requests wait here for the worker. One job takes them all, in order; with Despawn Previous on only the
        // newest is kept, so a second click while the first car is still coming makes one car, not two.
        struct Request {
            uint64_t key;
            std::string label;
            std::string setup;                           // vehicles.txt's 4th column (vpresets)
            std::function<void(const Vehicle&)> then;    // run on the new vehicle after its version (Saved Vehicles, 0.11.1)
        };

        // Versions (0.9.2): the preset Kerosene put on each car it made or changed, so capturing it keeps it.
        struct Version { Vehicle v; uint32_t preset; };
        std::vector<Version> g_versions;
        std::map<uint64_t, int> g_presetTurn;  // model key ^ row name -> the next of the row's presets
        std::string g_versionText;           // the Vehicle rows' value
        void rememberPreset(const Vehicle& v, uint32_t preset) {
            g_versions.erase(std::remove_if(g_versions.begin(), g_versions.end(), [&](const Version& x) { return x.v == v || !game::exists(x.v); }),
                g_versions.end());
            if (preset) g_versions.push_back({ v, preset });
        }

        std::vector<Request> g_requests;
        bool g_spawnJob = false;

        // ---- options state ----
        bool g_god = false, g_autoRepair = false;
        Vehicle g_indestructibleVehicle;  // the one this option currently protects; restore it when switching cars / turning off
        int g_power = 0;       // index into kPower
        int g_topSpeed = 0;    // percent added (MODIFY_VEHICLE_TOP_SPEED)
        double g_nextSlow = 0;
        const float kPower[] = { 1.0f, 1.5f, 2.0f, 3.0f, 5.0f, 10.0f, 25.0f, 50.0f };
        const char* const kPowerNames[] = { "x1 (stock)", "x1.5", "x2", "x3", "x5", "x10", "x25", "x50" };
        struct PerformanceOverrides {
            Vehicle vehicle{};
            bool power = false;
            int speed = 0;
            void clear() {
                if ((power || speed) && game::exists(vehicle)) {
                    if (power) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(vehicle, 0.f);
                    if (speed) VEHICLE::MODIFY_VEHICLE_TOP_SPEED(vehicle, 0.f);
                }
                *this = {};
            }
            void update(const Vehicle& v) {
                if (vehicle != v) clear();
                if (!v.valid()) return;
                vehicle = v;
                const bool active = g_power > 0 && g_power < int(std::size(kPower));
                if (active || power)
                    VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, active ? kPower[g_power] - 1.f : 0.f);
                power = active;
                const int requested = std::clamp(g_topSpeed, 0, 100);
                if (speed != requested) {
                    VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, float(requested));
                    speed = requested;
                }
            }
        };
        PerformanceOverrides g_performance;
        float g_grip = 1.0f;   // Grip (0.11.0): 1 = stock
        int g_gripMs = -1;     // the game timer at the last Grip frame (-1: none yet)
        float g_vjumpHeight = 3.0f;  // Vehicle Jump (0.11.0), metres
        bool g_vjumpOn = true;       // Vehicle Jump: on / off (the slider below sets the height)
        bool g_seatbelt = false;
        bool g_race = false;         // Race Mode: the car holds its line, steering softened
        constexpr float kRaceFactor = 0.2f;   // fixed: the lateral slip bled off per 50 ms step, at most (m/s)
        constexpr float kRaceYawKeep = 0.85f; // fixed: the share of the yaw rate kept per 50 ms step (less direct steering)
        constexpr double kRaceStep = 0.05;    // s: the reference step the two numbers above are given for
        double g_raceNext = 0;       // Race Mode: next allowed force frame (50 ms floor)
        double g_raceStamp = 0;      // Race Mode: when the last step ran (0: none yet), so the step is scaled by real time
        Vehicle g_raceLast;          // the vehicle the race timer was last set up for
        bool g_drift = false;        // Drift Mode: amplifies the slide the car already has
        constexpr float kDriftFactor = 0.03f;  // fixed: the extra lateral slip added on top (a light, natural step-out)
        double g_driftNext = 0;      // Drift Mode: next allowed velocity update (100 ms floor)
        Vehicle g_driftLast;         // the vehicle the drift timer was last set up for
        bool g_nitrous = false;
        float g_nitrousStrength = 12.f;
        bool g_nitroUseL3 = true;
        int g_nitroKey = 0;
        bool g_flyBoost = false;
        float g_flyStrength = 30.f;
        double g_nitroLast = 0;
        Vehicle g_lastShopCar;       // the car vshop last read: when it changes, forgetCar() re-reads its mod component

        constexpr uint64_t kGetRotationVelocity = 0x213B91045D09B983ull;  // GET_ENTITY_ROTATION_VELOCITY (world space, rad/s)
        constexpr uint64_t kSetAngularVelocity = 0x8339643499D1222Eull;   // SET_ENTITY_ANGULAR_VELOCITY

        bool shown(const models::Model& m) { return m.state >= 0 || g_showRejected; }

        // Grip (0.11.0, Vehicle > Performance; from Gamen0ut's pull request #71). This build has no per-vehicle grip, downforce or
        // gravity amount (only SET_VEHICLE_GRAVITY on / off and the world's SET_GRAVITY_LEVEL), so Kerosene adds a downforce:
        // each frame the car you drive is on the ground, it's pushed along its own down axis (into the road, on a slope or a
        // banked turn too) by (Grip - 1) x g of extra speed per second, like heavier gravity. It builds with speed (full from
        // 20 m/s, about 72 km/h) as a car's aero does, so a standing car doesn't sink into its suspension.
        // APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS, an impulse relative to the mass (#71: one of 3 on a standing Gauntlet gave it
        // 2.0 m/s at once, 2026-12-10), so the same Grip feels the same on a bike and a truck. Nothing is pushed:
        // - in the air (jumps fall as usual), in water, or tipped past about 70 degrees (upside down its own "down" is up:
        //   it would lift the car off its roof);
        // - while the game's own clock stands (GET_GAME_TIMER; in GTA V it stops in the pause menu): #71 used the wall clock,
        //   so pushes could pile up on a paused car and land all at once; a jump of over 0.25 s (a load) pushes nothing;
        // - unless you're the driver, and not in Noclip or a teleport;
        // - on boats, aircraft and trains / trailers (a plane held to the runway can't take off): roadVehicle().
        constexpr float kGripFull = 20.f;      // m/s: the downforce is full from this speed
        constexpr float kGripMinSpeed = 1.f;   // m/s: slower, nothing (k^2 is under 0.3% there anyway)
        constexpr float kGripUpright = 0.35f;  // GET_ENTITY_UPRIGHT_VALUE below this (about 70 degrees over): nothing
        // A vehicle that drives on the ground: not a boat, an aircraft or a train / trailer (Grip and Vehicle Jump leave those
        // alone). By the game's own categories, and by name for the aircraft filed under Emergency & Military, which #71 and #72
        // let through (the Lazer jet held to the runway or hopping): Cargobob, Crake, Lazer, Police Maverick, Valkyrie; Buzzard
        // and Maverick are also listed as Police & Service. A model not in vehicles.txt counts unless the game says it's a boat.
        bool roadVehicle(uint64_t key) {
            static uint64_t s_key = 0;
            static bool s_ok = false;
            if (key == s_key) return s_ok;
            s_key = key;
            const models::Model* m = models::find(models::VEHICLES, key);
            const std::string c = m ? m->category : std::string(), name = m ? m->name : std::string();
            // Aircraft and a boat in the mixed categories (and two helicopters also listed as Police & Service).
            static const char* const kNotCars[] = { "buzzard", "cargobob", "crake", "lazer", "maverick", "polmav", "valkyrie", "coastguard" };
            bool named = false;
            for (const char* a : kNotCars) named = named || name == a;
            const bool boat = game::modelIsBoat(key) || c == "Boats";
            s_ok = key && !boat && !named && c != "Helicopters" && c != "Planes" && c != "Trailers & Trains";
            util::log("vehicle %s (%s): %s", m ? m->name.c_str() : util::fmt("0x%016llX", (unsigned long long)key).c_str(),
                c.empty() ? "not in the list" : c.c_str(), s_ok ? "a road vehicle" : "a boat, aircraft or trailer: no Grip or Vehicle Jump");
            return s_ok;
        }
        void downforce(const Vehicle& v) {
            // The Performance Grip setting is read here. Race Mode raises it (at least 2x) so the car is pressed onto the
            // road. Drift Mode leaves it alone: the slide there comes from the game's own physics, amplified. The stored
            // setting (g_grip) is not changed: turning Race off brings it back as it was.
            float grip = std::max(1.f, std::min(5.f, g_grip));
            if (g_race) grip = std::max(grip, 2.0f);
            if (grip <= 1.01f) { g_gripMs = -1; return; }
            const int ms = MISC::GET_GAME_TIMER();
            const int step = g_gripMs < 0 ? 0 : ms - g_gripMs;
            g_gripMs = ms;
            if (step <= 0 || step > 250) return;  // paused (the timer stood), or the first frame after a pause / load
            const Ped me = game::me();
            if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != me || noclip::active() || teleport::busy()) return;
            const float k = std::min(1.f, ENTITY::GET_ENTITY_SPEED(v) / kGripFull);
            if (k * kGripFull < kGripMinSpeed) return;
            if (ENTITY::IS_ENTITY_IN_AIR(v) || ENTITY::GET_ENTITY_UPRIGHT_VALUE(v) < kGripUpright || ENTITY::IS_ENTITY_IN_WATER(v)) return;
            if (!roadVehicle(game::modelOf(v))) return;
            const float dt = std::min(0.1f, float(step) / 1000.f);
            const float dv = (grip - 1.f) * 9.81f * k * k * dt;
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(v, 1, game::vec(0.f, 0.f, -dv), FALSE, TRUE, TRUE, FALSE);
        }

        // Vehicle Jump (0.11.0, Vehicle > Vehicle Jump and its hotkey; from Gamen0ut's pull request #72). The vehicle you drive hops
        // straight up, keeping its speed: a kick of sqrt(2 g h) m/s, h the height asked, in world up (a car on a slope still
        // goes up), as an impulse relative to the mass, so the height is the same on a bike and a truck.
        // Changes from #72:
        // - the game doesn't take all of a kick from a car on its springs (#71/#72's own reading: 3 on a standing Gauntlet gave
        //   2.0 m/s), so a 3 m jump would have been about 1.3 m. For a quarter second after the kick Kerosene reads the climb
        //   and adds what's missing from a clean jump (the kick less g t), from the moment the kick shows (a frame late) and at
        //   most half a kick more, so a stuck or blocked car can't be fired off; the log says how high it went;
        // - its own key, with no automatic key (#72's F3 under larp is larp's clean recording key since 0.10.2, and larp has no
        //   F key left): binding it is what switches it on, as for Auto Drive's key, so #72's on/off row is gone;
        // - the driver only (#72 hopped the car you sat in as a passenger), not in Noclip, a teleport or water, and not on the
        //   aircraft filed under Emergency & Military (roadVehicle);
        // - why it didn't jump is said (from the menu, or for the key when it isn't the air or the one-second wait).
        struct VJump {
            bool on = false, rose = false;
            Vehicle v;
            double t0 = 0, next = 0;
            float want = 0, height = 0, z0 = 0, top = 0, added = 0;
            int frames = 0;
        };
        VJump g_vj;
        constexpr float kG = 9.81f;
        constexpr double kVJumpCooldown = 1.0;  // s between two jumps
        constexpr double kVJumpTopUp = 0.25;    // s after the kick: the climb is topped up
        constexpr double kVJumpTrack = 6.0;     // s: the jump is followed at most this long (for the log)
        enum class VJumpNo { Ok, Wait, Air, Other };
        VJumpNo vehicleJump(double now, std::string* why) {
            const Vehicle v = game::vehicle();
            auto no = [&](const char* text) { if (why) *why = i18n::tr(text); return VJumpNo::Other; };
            if (!g_vjumpOn) return no("Vehicle Jump is off (Vehicle > Vehicle Jump)");
            if (!v.valid()) return no("Vehicle Jump: get in a vehicle first");
            if (VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != game::me()) return no("Vehicle Jump: only the driver can jump it");
            if (noclip::active() || teleport::busy()) return no("Vehicle Jump: not in Noclip or during a teleport");
            if (!roadVehicle(game::modelOf(v))) return no("Vehicle Jump: not on boats, aircraft or trailers");
            if (now < g_vj.next) return VJumpNo::Wait;
            if (ENTITY::IS_ENTITY_IN_AIR(v)) return VJumpNo::Air;
            if (ENTITY::IS_ENTITY_IN_WATER(v)) return no("Vehicle Jump: not in water");
            VJump j;
            j.on = true;
            j.v = v;
            j.t0 = now;
            j.next = now + kVJumpCooldown;
            j.height = std::max(1.f, std::min(10.f, g_vjumpHeight));
            j.want = std::sqrt(2.f * kG * j.height);
            j.z0 = game::coords(v).z;
            g_vj = j;
            ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(v, 1, game::vec(0.f, 0.f, j.want), FALSE, FALSE, TRUE, FALSE);
            return VJumpNo::Ok;
        }
        void vjumpEnd(const char* how) {
            VJump& j = g_vj;
            if (!j.on) return;
            j.on = false;
            util::log("vjump: %.1f m asked, rose %.1f m (kick %.2f m/s, %.2f m/s added after it; %s)", j.height, j.top, j.want,
                j.added, how);
        }
        void vjumpTick(double now) {
            VJump& j = g_vj;
            if (!j.on) return;
            if (!game::exists(j.v) || game::vehicle() != j.v) return vjumpEnd("you left the vehicle");
            if (noclip::active() || teleport::busy()) return vjumpEnd("Noclip or a teleport took over");
            const double t = now - j.t0;
            ++j.frames;
            const Vector3 vel = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, j.v, FALSE);  // GET_ENTITY_SPEED_VECTOR, world space
            j.top = std::max(j.top, game::coords(j.v).z - j.z0);
            if (vel.z > 0.2f * j.want) j.rose = true;  // the kick shows
            if (t <= kVJumpTopUp && j.rose) {
                const float missing = (j.want - kG * float(t)) - vel.z;
                const float room = 0.5f * j.want - j.added;
                if (missing > 0.25f && room > 0.f) {
                    const float add = std::min(missing, room);
                    ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(j.v, 1, game::vec(0.f, 0.f, add), FALSE, FALSE, TRUE, FALSE);
                    j.added += add;
                }
            }
            if (t > kVJumpTopUp && (!j.rose || vel.z < 0.f)) return vjumpEnd(j.rose ? "at the top" : "it didn't leave the ground");
            if (t > kVJumpTrack) vjumpEnd("still going up after 6 s");
        }

        std::string modelDesc(const models::Model& m) {
            const char* st = m.state > 0 ? "accepted by the game" : m.state < 0 ? "REJECTED by this game build" : "not checked yet";
            const std::string category = i18n::name("category", m.category, m.category);
            const std::string status = i18n::tr(st);
            return util::fmt("%s  |  model \"%s\", key 0x%016llX, %s.", category.c_str(), m.name.c_str(),
                (unsigned long long)m.key, status.c_str());
        }

        // ---- where a new vehicle goes ----------------------------------------------------------------------------------
        // Issue #8 and the 0.9.1 test after it. Three things made spawned cars fight, fall through the ground or blow up:
        //  * the new car was made 5 m ahead of *you*: sitting in your last car, that's inside its bonnet;
        //  * the old car was meant to go first, but getting you out of it takes the game more than a frame, so it was still
        //    there when the new one was made in its place (the first 0.9.1 test: "above it, then under it, then gone");
        //  * the car you sit in kept rolling while the game made the new one, into the new one's spot.
        // So: every spot is checked against the footprints (the game's model dimensions) of everything still there, right
        // before the vehicle is made; the car you're in is held still meanwhile and only deleted once you're in the new one;
        // the height comes from the model's own size and the ground there; and a vehicle that sinks through the ground in its
        // first half second is put back.
        constexpr uint64_t kGetModelDimensions = 0x2FAB58182347222Aull;
        constexpr float kGap = 1.2f;  // clear space kept between two vehicles' boxes

        struct Footprint { float halfLen = 2.6f, halfWid = 1.15f, bottom = 1.0f; };  // bottom: origin height above the model's lowest point
        struct Box { float x, y, z, heading, halfLen, halfWid; };
        struct Spot { Vector3 pos; float heading = 0.f; float ground = 0.f; bool level = false; };

        // GET_MODEL_DIMENSIONS (corroborated in the NativeDB, not verified): two vectors, read into 32-byte buffers so either
        // vector layout fits. Anything implausible keeps the defaults (a typical car, its origin 1 m above its wheels' base:
        // spawned a little high rather than in the ground). Cached per model.
        Footprint footprint(uint64_t key) {
            static std::vector<std::pair<uint64_t, Footprint>> cache;
            static int reported = 0;
            for (const auto& c : cache)
                if (c.first == key) return c.second;
            Footprint f;
            alignas(16) float mn[8] = {}, mx[8] = {};
            if (key && game::nativeOk(kGetModelDimensions))
                vh::invoke<void>(kGetModelDimensions, key, reinterpret_cast<Any>(mn), reinterpret_cast<Any>(mx));
            const float w = mx[0] - mn[0], l = mx[1] - mn[1], h = mx[2] - mn[2];
            const bool ok = std::isfinite(w) && std::isfinite(l) && std::isfinite(h) && w > 0.3f && w < 15.f && l > 0.5f && l < 40.f &&
                h > 0.3f && h < 25.f && mn[2] < 0.f && mn[2] > -6.f;
            if (ok) {
                f.halfWid = std::max(std::fabs(mn[0]), std::fabs(mx[0]));
                f.halfLen = std::max(std::fabs(mn[1]), std::fabs(mx[1]));
                f.bottom = -mn[2];
            }
            if (reported < 3) {  // enough to see in ViceHook.log whether the game answers
                ++reported;
                util::log("spawn: model 0x%016llX is %.1f x %.1f m, origin %.2f m above its base (%s)", (unsigned long long)key,
                    f.halfLen * 2, f.halfWid * 2, f.bottom, ok ? "the game's dimensions" : "no dimensions from the game: a typical car's");
            }
            if (cache.size() < 256) cache.emplace_back(key, f);
            return f;
        }

        Box boxOf(const Vehicle& v) {
            const Vector3 p = game::coords(v);
            const Footprint f = footprint(game::modelOf(v));
            return Box{ p.x, p.y, p.z, game::heading(v), f.halfLen, f.halfWid };
        }

        // Two boxes on the ground plane (separating axes), `gap` metres apart at least; boxes on another level don't touch.
        bool overlap(const Box& a, const Box& b, float gap) {
            if (std::fabs(a.z - b.z) > 3.5f) return false;
            const float dx = b.x - a.x, dy = b.y - a.y;
            const float reach = std::hypot(a.halfLen, a.halfWid) + std::hypot(b.halfLen, b.halfWid) + gap;
            if (dx * dx + dy * dy > reach * reach) return false;
            const float axes[4][2] = { { -std::sin(a.heading), std::cos(a.heading) },{ std::cos(a.heading), std::sin(a.heading) },
                                      { -std::sin(b.heading), std::cos(b.heading) },{ std::cos(b.heading), std::sin(b.heading) } };
            auto radius = [](const Box& o, const float* u) {
                const float fx = -std::sin(o.heading), fy = std::cos(o.heading);
                return o.halfLen * std::fabs(fx * u[0] + fy * u[1]) + o.halfWid * std::fabs(fy * u[0] - fx * u[1]);
                };
            for (const auto& u : axes)
                if (std::fabs(dx * u[0] + dy * u[1]) > radius(a, u) + radius(b, u) + gap) return false;
            return true;
        }

        bool ours(const Vehicle& v) {
            if (!v.valid()) return false;
            for (const Vehicle& o : g_spawned)
                if (o == v) return true;
            return false;
        }

        void prune() {
            g_spawned.erase(std::remove_if(g_spawned.begin(), g_spawned.end(), [](const Vehicle& v) { return !game::exists(v); }),
                g_spawned.end());
            if (!game::exists(g_last)) g_last = Vehicle{};
        }

        // Everything a new vehicle must keep clear of, as it is right now: the vehicles around you (traffic, parked cars,
        // the one you're in, every one this spawner made that still exists) and you.
        std::vector<Box> obstacles() {
            std::vector<Vehicle> vs = game::nearbyVehicles(60.f, 64);
            Vehicle mine = game::vehicle();
            if (mine.valid()) vs.push_back(mine);
            for (const Vehicle& v : g_spawned) vs.push_back(v);
            std::vector<Box> out;
            for (size_t i = 0; i < vs.size(); ++i) {
                bool dup = false;
                for (size_t j = 0; j < i && !dup; ++j) dup = vs[j] == vs[i];
                if (dup || !game::exists(vs[i])) continue;
                out.push_back(boxOf(vs[i]));
            }
            Ped me = game::me();
            if (!mine.valid() && game::exists(me)) {
                const Vector3 p = game::coords(me);
                out.push_back(Box{ p.x, p.y, p.z, 0.f, 0.6f, 0.6f });
            }
            return out;
        }

        bool clear(const Box& b, const std::vector<Box>& obs) {
            for (const Box& o : obs)
                if (overlap(b, o, kGap)) return false;
            return true;
        }

        // The game's road nodes (EXP: GET_CLOSEST_VEHICLE_NODE_WITH_HEADING is corroborated, not verified). Slots along the
        // nearest roads ahead of you, nose to tail, facing the way the road runs (z: the road). Empty when the game gives
        // nothing sensible.
        constexpr uint64_t kClosestNode = 0x34DBCCABDC3002B3ull;
        std::vector<Spot> roadSlots(const Vector3& from, float heading, const Footprint& fp) {
            std::vector<Spot> out;
            if (!game::nativeOk(kClosestNode)) return out;
            std::vector<Spot> nodes;
            const float fx = -std::sin(heading), fy = std::cos(heading);
            for (float ahead : {8.f, 18.f, 0.f, 30.f}) {
                alignas(16) float pos[8] = {};
                alignas(16) float hdg[4] = {};
                const Vector3 probe = game::vec(from.x + fx * ahead, from.y + fy * ahead, from.z);
                if (!PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(probe, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE))
                    continue;
                float h = hdg[0];
                if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]) || !std::isfinite(h)) continue;
                if (std::fabs(h) > 6.3f) h *= 0.0174533f;  // degrees, as in GTA V
                const float d = std::hypot(pos[0] - from.x, pos[1] - from.y);
                if (d > 40.f || std::fabs(pos[2] - from.z) > 8.f) continue;
                bool dup = false;
                for (const Spot& n : nodes) dup = dup || std::hypot(n.pos.x - pos[0], n.pos.y - pos[1]) < 3.f;
                if (!dup) nodes.push_back(Spot{ game::vec(pos[0], pos[1], pos[2]), h, pos[2], true });
            }
            const float step = fp.halfLen * 2.f + kGap + 0.5f;
            for (const Spot& n : nodes) {
                const float rx = -std::sin(n.heading), ry = std::cos(n.heading);
                for (int k : {0, 1, -1, 2, -2, 3, -3}) {
                    const float x = n.pos.x + rx * step * k, y = n.pos.y + ry * step * k;
                    float gz = n.ground;
                    const bool level = game::groundZ(game::vec(x, y, 0.f), &gz) && std::fabs(gz - n.ground) < 2.f;
                    out.push_back(Spot{ game::vec(x, y, (level ? gz : n.ground) + fp.bottom + 0.35f), n.heading, level ? gz : n.ground, true });
                }
            }
            return out;
        }

        // A clear spot near you for a vehicle of footprint `fp`. Beside You: a row just past your front, then beside you,
        // then further rows ahead and behind, side by side like a car park, all facing your way (`sideFirst`: beside you
        // before ahead of you, for when you're moving). On the Road: the road slots first. Its height: the ground there plus
        // the model's own base height, when that ground is on your level. False when nothing nearby is clear: a crowded spot
        // makes nothing rather than an overlap.
        bool findSpot(const Footprint& fp, bool sideFirst, Spot* out) {
            Ped me = game::me();
            if (!game::exists(me)) return false;
            const Vehicle mine = game::vehicle();
            const Entity ref = mine.valid() ? mine : me;
            const Vector3 rp = game::coords(ref);
            const float rh = game::heading(ref);
            const Footprint rf = mine.valid() ? footprint(game::modelOf(mine)) : Footprint{ 0.5f, 0.5f, 1.0f };
            const std::vector<Box> obs = obstacles();

            // The ground under you: the probe answers the highest surface (a bridge above you counts), so only one that's
            // just under you is believed; else your own height says where it is.
            float baseZ = rp.z - rf.bottom;
            { float gz; if (game::groundZ(rp, &gz) && gz <= rp.z + 0.5f && gz > rp.z - rf.bottom - 3.f) baseZ = gz; }

            if (g_place == 1 && ui::settings.experimental) {
                for (const Spot& s : roadSlots(rp, rh, fp)) {
                    if (clear(Box{ s.pos.x, s.pos.y, s.ground + fp.bottom, s.heading, fp.halfLen, fp.halfWid }, obs)) {
                        *out = s;
                        util::log("spawn: on the road, %.1f m from you", std::hypot(s.pos.x - rp.x, s.pos.y - rp.y));
                        return true;
                    }
                }
                util::log("spawn: no clear road slot nearby (or no road node from the game): placing it beside you");
            }

            const float fx = -std::sin(rh), fy = std::cos(rh), rx = std::cos(rh), ry = std::sin(rh);
            const float ahead = rf.halfLen + kGap + 0.8f + fp.halfLen;  // the first row: just past your front
            const float rowStep = fp.halfLen * 2.f + kGap + 0.8f;
            const float side = fp.halfWid * 2.f + kGap + 0.6f;
            const float beside = rf.halfWid + kGap + 0.6f + fp.halfWid;
            std::vector<std::pair<float, float>> local;  // (right, forward) from you
            if (sideFirst) { local.push_back({ beside, 0.f }); local.push_back({ -beside, 0.f }); }
            for (int row = 0; row < 3; ++row) {
                const float f = ahead + rowStep * row;
                local.push_back({ 0.f, f });
                for (int k = 1; k <= 3; ++k) { local.push_back({ side * k, f }); local.push_back({ -side * k, f }); }
                if (row == 0 && !sideFirst) { local.push_back({ beside, 0.f }); local.push_back({ -beside, 0.f }); }
            }
            for (int k = 0; k <= 2; ++k) {
                const float b = -(rf.halfLen + kGap + 0.8f + fp.halfLen);
                local.push_back({ side * k, b });
                if (k) local.push_back({ -side * k, b });
            }
            // 0 level ground, 1 no ground found there, 2 ground well below you (a drop: it lands); ground well above you
            // (a hillside, a wall, a roof over a tunnel) is never used: that's where a car ends up inside something.
            int bestRank = 3;
            for (const auto& l : local) {
                const float x = rp.x + rx * l.first + fx * l.second, y = rp.y + ry * l.first + fy * l.second;
                float gz = 0.f;
                const bool found = game::groundZ(game::vec(x, y, 0.f), &gz);
                if (found && gz > baseZ + 2.5f) continue;
                const int rank = !found ? 1 : gz > baseZ - 2.5f ? 0 : 2;
                if (rank >= bestRank) continue;
                const float ground = rank == 0 ? gz : baseZ;
                if (!clear(Box{ x, y, ground + fp.bottom, rh, fp.halfLen, fp.halfWid }, obs)) continue;
                *out = Spot{ game::vec(x, y, ground + fp.bottom + 0.35f), rh, ground, rank == 0 };
                bestRank = rank;
                if (rank == 0) break;
            }
            return bestRank < 3;
        }

        // Deletes vehicles this spawner made, never one you sit in (that one is returned, with any that wouldn't go).
        std::vector<Vehicle> removeNow(const std::vector<Vehicle>& which) {
            std::vector<Vehicle> left, tried;
            const Vehicle cur = game::vehicle();
            for (Vehicle v : which) {
                if (!game::exists(v)) continue;
                if (v == cur) { left.push_back(v); continue; }
                Vehicle d = v;
                game::deleteEntity(d);
                tried.push_back(v);
            }
            if (tried.empty()) return left;
            WAIT(0);  // the physics world lets go of the deleted bodies before anything takes their place
            for (Vehicle v : tried) {
                if (!game::exists(v)) continue;
                Vehicle d = v;  // once more, then it stays (and counts as an obstacle)
                if (!game::deleteEntity(d)) left.push_back(v);
            }
            return left;
        }

        // Vehicles just made, watched by tick for their first second.
        struct Watch { Vehicle v; Spot spot; std::string label; double until; };
        std::vector<Watch> g_watch;

        std::string variantId(const std::string& model, const vpresets::Setup& s) {
            if (!s.preset && s.presets.empty()) return {};
            std::string out = model + "|";
            if (s.preset) return out + util::fmt("0x%08X", s.preset);
            for (size_t i = 0; i < s.presets.size(); ++i)
                out += util::fmt(i ? ",0x%08X" : "0x%08X", s.presets[i]);
            return out;
        }

        std::string variantName(const std::string& model, const vpresets::Setup& s, const std::string& fallback) {
            const std::string id = variantId(model, s);
            return id.empty() ? fallback : i18n::name("vehicle_variant", id, fallback);
        }

        // The worker: one request.
        //  Despawn Previous on: every vehicle this spawner made goes, so only one exists. The ones you aren't in go before
        //  the new one is made; the one you're in stays put (held still) until you're in the new one, then goes at once.
        //  Sitting in it, you're always moved into the new one (Spawn Inside or not), as that car is going away.
        //  Off: up to the Spawn Limit (the oldest go first, never the one you're in), each in its own clear spot.
        // Puts the requested version on a new car: a captured car's exact preset (the one of its kit's presets that gives its
        // parts), or the next of a row's presets (Police Lowline: its six). Returns the label to show. Worker fiber.
        std::string applySetup(const Vehicle& v, uint64_t key, const std::string& text, const std::string& label) {
            const vpresets::Setup s = vpresets::decode(text);
            if (s.empty() || !game::exists(v)) return label;
            for (int i = 0; i < 3 && game::exists(v); ++i) WAIT(0);  // its parts are set up in its first frames
            const std::string stableName = s.name.empty() ? label : s.name;
            const std::string shown = s.name.empty() ? label : (label != s.name ? label : s.name);
            uint32_t preset = s.preset;
            if (!preset && !s.items.empty()) preset = vpresets::matchParts(v, s.presets, s.items);
            if (!preset && !s.presets.empty()) {  // the next one each spawn: they differ by department and livery
                int& turn = g_presetTurn[key ^ util::joaat(stableName.c_str())];
                preset = s.presets[size_t(turn % int(s.presets.size()))];
                ++turn;
            }
            if (preset && vpresets::applyKeepingBody(v, preset)) rememberPreset(v, preset);
            util::log("spawn \"%s\": preset 0x%08X, kit now 0x%08X, %zu parts", shown.c_str(), preset, vpresets::kitOf(v), vpresets::items(v).size());
            return shown;
        }

        void spawnNow(uint64_t key, const std::string& label0, const std::string& setup, std::function<void(const Vehicle&)> then) {
            std::string label = label0;
            Ped p = game::me();
            if (!p.valid()) return;
            const bool isVehicle = game::modelIsVehicle(key), valid = game::modelValid(key);
            util::log("spawn \"%s\": key 0x%016llX, IS_MODEL_VALID %d, IS_MODEL_A_VEHICLE %d", label.c_str(),
                (unsigned long long)key, valid, isVehicle);
            if (!valid && !isVehicle) {
                util::notify("\"%s\" isn't a model in this game build (key 0x%016llX)", label.c_str(), (unsigned long long)key);
                return;
            }
            // Stream the model in first, as ViceHook's own spawn test does (spawnlab.cpp): its in-game spawns used
            // models that were already loaded, and the SDK's spawnVehicle doesn't request one itself. Before anything is
            // deleted, so nothing is gone while it loads.
            const bool loaded = game::loadModel(key, 5000);
            util::log("spawn \"%s\": model loaded %d", label.c_str(), loaded);
            prune();
            const Footprint fp = footprint(key);
            const Vehicle cur = game::vehicle();
            const bool inOld = g_despawnPrev && ours(cur);  // the car you sit in is one that has to go
            const bool seat = g_spawnInside || inOld;
            const float speed = cur.valid() ? ENTITY::GET_ENTITY_SPEED(cur) : 0.f;

            // 1. Room first: spawned vehicles you aren't in.
            int removed = 0;
            {
                std::vector<Vehicle> drop;
                if (g_despawnPrev) {
                    drop = g_spawned;
                }
                else if (int(g_spawned.size()) >= g_limit) {  // the oldest ones you aren't sitting in
                    size_t keep = g_spawned.size();
                    for (const Vehicle& v : g_spawned)
                        if (int(keep) >= g_limit && v != cur) { drop.push_back(v); --keep; }
                }
                const std::vector<Vehicle> left = removeNow(drop);
                g_spawned.erase(std::remove_if(g_spawned.begin(), g_spawned.end(), [&](const Vehicle& v) {
                    const bool gone = std::find(drop.begin(), drop.end(), v) != drop.end() && std::find(left.begin(), left.end(), v) == left.end();
                    removed += gone ? 1 : 0;
                    return gone;
                    }), g_spawned.end());
            }

            // 2. The car you're in holds still while the new one is made, so it can't roll into the new one's spot.
            const bool held = cur.valid() && game::exists(cur);
            if (held) ENTITY::FREEZE_ENTITY_POSITION(cur, TRUE);
            auto release = [&] { if (held && game::exists(cur)) ENTITY::FREEZE_ENTITY_POSITION(cur, FALSE); };

            // 3. A spot clear of everything there now (your car included), then the vehicle.
            Spot spot;
            if (!findSpot(fp, cur.valid() && speed > 3.f && !seat, &spot)) {
                release();
                game::releaseModel(key);
                util::notify("No clear spot near you for %s: move somewhere more open", label.c_str());
                return;
            }
            Vehicle v;
            bool ok = game::createVehicle(key, spot.pos, spot.heading, &v);
            if (!ok && !vspawn::lastTimedOut()) {
                util::log("spawn \"%s\": first attempt failed, retrying once", label.c_str());
                WAIT(250);
                game::loadModel(key, 2000);
                ok = game::createVehicle(key, spot.pos, spot.heading, &v);
            }
            game::releaseModel(key);
            if (!ok) {
                release();
                util::notify("Couldn't spawn %s (ViceHook.log has the reason)", label.c_str());
                return;
            }
            g_spawned.push_back(v);
            if (!setup.empty()) label = applySetup(v, key, setup, label);
            // No trackers (0.9.2): many factory presets fit one, and so does every police preset. Taken off over the next
            // frames (vtrackers::tick); a plain spawn may be put on a tracker-free preset, a police / captured version keeps its own.
            if (vtrackers::enabled()) vtrackers::watch(v, !setup.empty(), label);
            // No Key Needed (0.10.1): unlocked and its immobilizer cleared on the UI fiber (vnokey::tick), so it starts without
            // the Key Cloner.
            if (vnokey::enabled()) vnokey::watch(v);
            g_last = v;
            g_lastName = label;

            // 4. Into the new one, then the old one you were in goes (held still until then).
            if (seat) {
                PED::SET_PED_INTO_VEHICLE(game::me(), v, -1);
                for (int i = 0; i < 20 && game::vehicle() != v; ++i) WAIT(0);
            }
            bool oldGone = false;
            if (inOld && game::exists(cur) && game::vehicle() != cur) {
                Vehicle d = cur;
                oldGone = game::deleteEntity(d);
                if (oldGone) g_spawned.erase(std::remove(g_spawned.begin(), g_spawned.end(), cur), g_spawned.end());
                removed += oldGone ? 1 : 0;
            }
            if (!oldGone) release();
            if (seat && game::vehicle() == v && speed > 2.f) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, speed, FALSE);
            util::log("spawn \"%s\": made at (%.1f, %.1f, %.1f) heading %.2f, ground %s %.1f, %d earlier removed%s, %s", label.c_str(),
                spot.pos.x, spot.pos.y, spot.pos.z, spot.heading, spot.level ? "found at" : "assumed at", spot.ground, removed,
                inOld && !oldGone ? " (the one you were in stayed: you're still in it)" : "",
                seat ? (game::vehicle() == v ? "you're in it" : "you didn't get in") : "you stay where you are");
            util::notify("Spawned %s", label.c_str());

            // 4b. The caller's work on the new vehicle (Saved Vehicles: its saved parts).
            if (then && game::exists(v)) then(v);

            // 5. Its first second is watched (vehicles::tick): one that sinks through the ground is put back.
            g_watch.push_back({ v, spot, label, util::now() + 1.0 });
        }

        // label: what to show (the typed text for typed spawns, the pretty name for list entries).
        void spawn(uint64_t key, const std::string& label, const std::string& setup = std::string()) {
            spawnWith(key, label, setup, nullptr);
        }

        void deleteAllSpawned() {
            prune();
            int n = 0;
            for (Vehicle v : g_spawned) {
                if (game::vehicle() == v) TASK::CLEAR_PED_TASKS_IMMEDIATELY(game::me(), FALSE, FALSE);
                if (game::deleteEntity(v)) ++n;
            }
            prune();
            if (!n) util::notify("Nothing to delete");
            else util::notify(n == 1 ? "Deleted %d spawned vehicle" : "Deleted %d spawned vehicles", n);
        }

        // Puts the model of the vehicle you're in, with its exact key and version, in vehicles_captured.txt under "Captured".
        void captureCurrent() {
            Vehicle v = game::vehicle();
            if (!v.valid()) return util::notify("Get in the vehicle you want to add first");
            const uint64_t key = game::modelOf(v);
            const models::Model* known = models::find(models::VEHICLES, key);
            const std::string name = known ? known->name : util::fmt("0x%016llX", (unsigned long long)key);
            // Its version too (0.9.2): a police car is the plain model with a police preset (its police kit, lightbar, sirens,
            // livery), so the key alone gave the plain car back. Its kit's presets and its parts are saved with it, under a
            // name you give it; spawned again, the preset that gives those parts is applied.
            vpresets::Setup s;
            s.preset = presetOf(v);              // a preset Kerosene put on it, if it did
            s.presets = vpresets::possible(v);   // else the one of its kit's presets that gives its parts, found when spawned
            s.items = vpresets::items(v);
            util::log("capture %s: kit 0x%08X, %zu parts, %zu presets, preset 0x%08X", name.c_str(), vpresets::kitOf(v), s.items.size(),
                s.presets.size(), s.preset);
            ui::textInput(i18n::tr("Name it (e.g. Police Lowline):"), models::prettyName(name), [s, key, name](const std::string& typed) {
                vpresets::Setup c = s;
                c.name = util::trim(typed).empty() ? models::prettyName(name) : util::trim(typed);
                const std::string setup = vpresets::encode(c);
                const std::string line = util::fmt("Captured|%s|0x%016llX|%s\n", name.c_str(), (unsigned long long)key, setup.c_str());
                const std::wstring path = util::dataDir() + L"vehicles_captured.txt";  // its own file: an update's vehicles.txt replaces the old one
                FILE* f = _wfopen(path.c_str(), L"ab");
                if (!f) return util::notify(i18n::tr("Couldn't open vehicles_captured.txt to add it").c_str());
                fwrite(line.data(), 1, line.size(), f);
                fclose(f);
                models::load();
                util::log("captured vehicle model %s (0x%016llX): %s", name.c_str(), (unsigned long long)key, setup.c_str());
                util::notify(i18n::tr(c.empty() ? "Added %s under Captured (its version couldn't be read: it spawns as the plain car)"
                    : "Added %s under Captured").c_str(), c.name.c_str());
                ui::refresh();
                });
        }

        void addModelItems(ui::Menu& menu, const std::vector<int>& idx, const std::string& filter) {
            auto& all = models::list(models::VEHICLES);
            std::string f = util::lower(filter);
            std::vector<std::string> seen;
            for (int i : idx) {
                const models::Model& m = all[size_t(i)];
                if (!shown(m)) continue;
                if (!f.empty() && util::lower(m.name).find(f) == std::string::npos &&
                    util::lower(models::prettyName(m.name)).find(f) == std::string::npos)
                    continue;
                const std::string id = util::fmt("%016llX|", (unsigned long long)m.key) + m.setup;
                if (std::find(seen.begin(), seen.end(), id) != seen.end()) continue;
                seen.push_back(id);
                uint64_t key = m.key;
                std::string pretty = i18n::name("vehicle", m.name, models::prettyName(m.name));
                const std::string setup = m.setup;
                if (!setup.empty()) {  // a version: its name ("Police Lowline")
                    const vpresets::Setup s = vpresets::decode(setup);
                    pretty = !s.name.empty() && m.category != "Captured" ? variantName(m.name, s, s.name) : s.name.empty() ? util::fmt("%s (captured version)", pretty.c_str()) : s.name;
                }
                menu.action(pretty, modelDesc(m), [key, pretty, setup] { spawn(key, pretty, setup); });
                if (m.state < 0) menu.na();
            }
        }

        int visibleCount(const models::Category& c) {
            auto& all = models::list(models::VEHICLES);
            int n = 0;
            for (int i : c.items) n += shown(all[size_t(i)]) ? 1 : 0;
            return n;
        }

        void searchPrompt(int menuId) {
            ui::textInput("Search vehicles (part of a name):", ui::get(menuId).filter, [menuId](const std::string& s) {
                ui::get(menuId).filter = s;
                ui::refresh();
                });
        }

        // ---- options helpers ----
        // 0.14.1: Auto Repair only repairs actual damage. These health getters report 0..1
        // (1.0 is full health), not the 0..1000 values written by the setters. A small scrape
        // while stationary is ignored until the vehicle moves or the damage grows.
        bool damaged(Vehicle v) {
            if (!v.valid() || !game::exists(v)) return false;
            const float worst = std::min({ VEHICLE::GET_VEHICLE_ENGINE_HEALTH(v), VEHICLE::GET_VEHICLE_BODY_HEALTH(v),
                                           VEHICLE::GET_VEHICLE_PETROL_TANK_HEALTH(v) });
            for (int t = 0; t < 8; ++t)
                if (VEHICLE::IS_VEHICLE_TYRE_BURST(v, t, FALSE)) return true;
            if (!(worst < 0.999f)) return false;
            return worst < 0.975f || ENTITY::GET_ENTITY_SPEED(v) > 1.f;
        }
        void repair(Vehicle v) {
            VEHICLE::SET_VEHICLE_FIXED(v);
            VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 1000.f);
            VEHICLE::SET_VEHICLE_BODY_HEALTH(v, 1000.f);
            VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(v, 1000.f);
            VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
        }
        void setIndestructible(Vehicle v, bool on) {
            if (!v.valid() || !game::exists(v)) return;
            ENTITY::SET_ENTITY_INVINCIBLE(v, on ? TRUE : FALSE);
            VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, on ? FALSE : TRUE);
            VEHICLE::SET_VEHICLE_CAN_BREAK(v, on ? FALSE : TRUE);
            VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, on ? FALSE : TRUE);
        }
        void restoreIndestructibleVehicle() {
            if (g_indestructibleVehicle.valid() && game::exists(g_indestructibleVehicle))
                setIndestructible(g_indestructibleVehicle, false);
            g_indestructibleVehicle = Vehicle{};
        }
        Vehicle needVehicle() {
            Vehicle v = game::vehicle();
            if (!v.valid()) util::notify("Get in a vehicle first");
            return v;
        }

        // Vehicle Modifications > Next / Previous Preset: the presets of the car's current kit, in turn (a plain Lowline's 4 paint
        // and trim presets; a police Lowline's 6 police liveries).
        void cycleVersion(int dir) {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            if (!vpresets::supported()) return util::notify(i18n::tr("Presets need natives this game build doesn't have").c_str());
            const std::vector<uint32_t> list = vpresets::possible(v);
            const models::Model* m = models::find(models::VEHICLES, game::modelOf(v));
            const std::string name = m ? models::prettyName(m->name) : std::string("This vehicle");
            if (list.empty()) {
                g_versionText.clear();
                return util::notify(i18n::tr("%s: the game lists no presets for it").c_str(), name.c_str());
            }
            const uint32_t cur = presetOf(v);
            int idx = -1;
            for (size_t i = 0; i < list.size(); ++i) if (list[i] == cur) idx = int(i);
            const int n = int(list.size());
            idx = idx < 0 ? (dir > 0 ? 0 : n - 1) : (idx + dir + n) % n;
            const uint32_t p = list[size_t(idx)];
            if (vpresets::bodyless(p)) jobs::post("Applying a preset", [v, p] { vpresets::applyKeepingBody(v, p); });  // waits frames
            else vpresets::apply(v, p);
            rememberPreset(v, p);
            if (vtrackers::enabled() && vtrackers::presetHasTracker(list[size_t(idx)])) vtrackers::watch(v, true, name);  // keep the look, lose the tracker
            g_versionText = util::fmt("%d of %d", idx + 1, n);
            util::log("presets: %s preset 0x%08X (%d of %d)", name.c_str(), list[size_t(idx)], idx + 1, n);
            util::notify(i18n::tr("%s: preset %s").c_str(), name.c_str(), g_versionText.c_str());
        }
    }  // namespace

    // ---- public (used by vehsaved.cpp: Saved Vehicles) ----

    // The preset Kerosene put on this vehicle, 0 if none. Public so the Saved Vehicles code can read it when capturing.
    uint32_t presetOf(const Vehicle& v) {
        for (const Version& x : g_versions) if (x.v == v) return x.preset;
        return 0;
    }

    // Spawn a vehicle and, once it's made and its version applied, run `then` on it (Saved Vehicles: put its saved parts on).
    // Same queue as spawn(); `then` runs on the worker fiber before the vehicle's first second is over, so the saved
    // parts are on before the player can drive it away.
    void spawnWith(uint64_t key, const std::string& label, const std::string& setup,
        std::function<void(const Vehicle&)> then) {
        if (g_despawnPrev) g_requests.clear();  // one at a time: the newest request replaces one still waiting
        if (g_requests.size() >= 8) return util::notify("Still spawning: wait for the vehicles already on their way");
        g_requests.push_back({ key, label, setup, then });
        if (g_spawnJob) return;  // the job that's queued or running takes this one too
        g_spawnJob = jobs::post("Spawning a vehicle", [] {
            while (!g_requests.empty()) {
                const Request r = g_requests.front();
                g_requests.erase(g_requests.begin());
                spawnNow(r.key, r.label, r.setup, r.then);
            }
            g_spawnJob = false;
            });
        if (!g_spawnJob) g_requests.clear();
    }

    std::string placementProbe(const std::string& model) {
        const std::string name = util::trim(model).empty() ? "cheetah2" : util::trim(model);
        const bool hex = name.size() > 2 && name[0] == '0' && (name[1] == 'x' || name[1] == 'X');
        const uint64_t key = hex ? strtoull(name.c_str() + 2, nullptr, 16) : util::modelKey(name);
        const Footprint fp = footprint(key);
        std::string out = util::fmt("vplace %s: %.2f x %.2f m", name.c_str(), fp.halfLen * 2, fp.halfWid * 2);
        const Vector3 at = game::coords(game::mover());
        alignas(16) float pos[8] = {};
        alignas(16) float hdg[4] = {};
        const bool node = game::nativeOk(kClosestNode) &&
            PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(at, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE);
        out += util::fmt("; road node %s (%.1f, %.1f, %.1f) heading %.3f, %.1f m away", node ? "found" : "none", pos[0], pos[1], pos[2], hdg[0],
            std::hypot(pos[0] - at.x, pos[1] - at.y));
        out += util::fmt("; %zu obstacles", obstacles().size());
        Spot s;
        if (findSpot(fp, false, &s))
            out += util::fmt("; spot (%.1f, %.1f, %.1f) heading %.3f, %.1f m from you", s.pos.x, s.pos.y, s.pos.z, s.heading,
                std::hypot(s.pos.x - at.x, s.pos.y - at.y));
        else
            out += "; no clear spot";
        return out;
    }

    float baseHeight(const Entity& v) { return footprint(game::modelOf(v)).bottom; }

    int buildSpawner() {
        int id = ui::create("Vehicle Spawner", "vehicle_spawner");
        g_catMenu = ui::create("Category", "vehicle_category");
        g_searchMenu = ui::create("Search Vehicles", "vehicle_search");

        ui::get(g_catMenu).rebuild = [](ui::Menu& m) {
            auto& cats = models::categories(models::VEHICLES);
            if (g_cat < 0 || g_cat >= int(cats.size())) return;
            m.title = i18n::name("category", cats[size_t(g_cat)].name, cats[size_t(g_cat)].name);
            m.action(util::fmt("Search in %s", i18n::tr(m.title).c_str()), "Filter this category by name.", [] { searchPrompt(ui::currentMenu()); });
            if (!m.filter.empty()) m.action("Clear Search", "Show the whole category again.", [] { ui::get(ui::currentMenu()).filter.clear(); ui::refresh(); });
            addModelItems(m, cats[size_t(g_cat)].items, m.filter);
            };
        ui::get(g_searchMenu).rebuild = [](ui::Menu& m) {
            m.action("Search...", "Type part of a model name, e.g. \"dom\" for every Dominator.", [] { searchPrompt(g_searchMenu); })
                .val([] { return ui::get(g_searchMenu).filter.empty() ? std::string("(type)") : "\"" + ui::get(g_searchMenu).filter + "\""; });
            if (ui::get(g_searchMenu).filter.empty()) return;
            std::vector<int> all(models::list(models::VEHICLES).size());
            for (size_t i = 0; i < all.size(); ++i) all[i] = int(i);
            addModelItems(m, all, m.filter);
            };

        ui::get(id).rebuild = [](ui::Menu& m) {
            m.toggle("Spawn Inside", &g_spawnInside, "Seat you in the driver's seat as soon as it spawns. Off: it appears in the "
                "nearest clear spot in front of you.")
                .toggle("Despawn Previous", &g_despawnPrev, "One spawned vehicle at a time: the one you spawned before is deleted "
                    "before the next one appears. Sitting in it, it's held still while the new one appears beside it, you're "
                    "moved into the new one and the old one goes at once. Off: they stay, each in its own clear spot, up to the "
                    "Spawn Limit.")
                .list("Placement", &g_place, { "Beside You", "On the Road" },
                    "Where a new vehicle goes. Beside You: the nearest clear spot ahead of you, then beside and behind, like a "
                    "car park. On the Road (EXP): lined up on the nearest road, facing the traffic, using the game's own road "
                    "nodes; beside you when there's no clear road spot. Every spot is checked against the vehicles around it.")
                .toggle(i18n::tr("No Trackers"), &vtrackers::enabled(), i18n::tr("Every vehicle you spawn comes without "
                    "a tracker, the factory part most police, military and expensive cars have: it's taken off with "
                    "the game's own remove call and checked again. If it won't come off, a plain spawn gets a "
                    "tracker-free preset (paint and trim can differ); a police version keeps its look. Vehicle "
                    "Modifications > Remove Tracker does it for the car you're in."))
                .saveAs("No Trackers")
                .toggle("No Key Needed", &vnokey::enabled(), "Every vehicle you spawn starts without the Key Cloner, at any point "
                    "in the story: no \"Clone Key\", the engine starts. Lucasual ModZ unlocks it and clears its immobilizer as it "
                    "appears (and again 1 s and 4 s later). Vehicle > Fuel & Keys > Unlock (No Key) does it for the car you're in.")
                .integer("Spawn Limit", &g_limit, 2, 50, 1, "%d", "With Despawn Previous off: the most spawned vehicles kept. "
                    "Spawning one more deletes the oldest (never the one you're in).")
                .action("Delete Last Spawned", "Remove the last vehicle you spawned.", [] {
                if (!game::exists(g_last)) return util::notify("Nothing to delete");
                if (game::vehicle() == g_last) TASK::CLEAR_PED_TASKS_IMMEDIATELY(game::me(), FALSE, FALSE);
                util::notify(game::deleteEntity(g_last) ? "Deleted %s" : "Couldn't delete %s", g_lastName.c_str());
                prune();
                    })
                .val([] { return game::exists(g_last) ? g_lastName : std::string(); })
                .action("Delete All Spawned", "Remove every vehicle this spawner made that's still in the world.", [] { deleteAllSpawned(); })
                .val([] { return g_spawned.empty() ? std::string() : util::fmt("%zu", g_spawned.size()); })
                .link("Search All Vehicles", g_searchMenu, "Find any vehicle by name.")

                .action("Spawn by Model Name...",
                    "Type an internal model name exactly as in the game files (e.g. banshee), or a 64-bit key (0x...) "
                    "from the ViceHook console's GET_ENTITY_MODEL veh.", [] {
                        ui::textInput("Model name or 0x key:", "", [](const std::string& typed) {
                            std::string s = util::trim(typed);
                            if (s.empty()) return;
                            bool hex = s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
                            spawn(hex ? strtoull(s.c_str() + 2, nullptr, 16) : util::modelKey(s), s);  // label: exactly as typed
                            });
                    })
                .action(i18n::tr("Add Current Vehicle to List"), i18n::tr("Sit in any vehicle (a police car, a mission car...) and press this: its exact "
                    "model and its version (a police car's police preset: lightbar, sirens, livery) are saved under Captured "
                    "(vehicles_captured.txt) with a name you give it, so you can "
                    "spawn it the same way any time."), [] { captureCurrent(); });
            auto& cats = models::categories(models::VEHICLES);
            for (size_t c = 0; c < cats.size(); ++c) {
                int n = visibleCount(cats[c]);
                if (n == 0) continue;
                int ci = int(c);
                m.link(i18n::name("category", cats[c].name, cats[c].name), g_catMenu, util::fmt("%d vehicles. Select one to spawn it.", n), [ci] {
                    g_cat = ci;
                    ui::get(g_catMenu).filter.clear();
                    })
                    .val([n] { return util::fmt("%d", n); });
            }
            m.toggle("Show Rejected Models", &g_showRejected, "Also list names the game rejected (for research: they can't spawn).", [] { ui::refresh(); })
                .info("Models Checked", "Vehicles are checked in the background against the running game.",
                    [] { return util::fmt("%d / %zu", models::checked(models::VEHICLES), models::list(models::VEHICLES).size()); });
            };
        return id;
    }

    int buildOptions() {
        // 0.11.0: Vehicle (was Vehicle Options). The two things reached for in a hurry on top, then a page per kind of
        // thing: Auto Drive, what a mod shop changes (Vehicle Modifications: paint, presets, the tracker, nitrous), how it
        // drives (Performance), Vehicle Jump, keeping it in one piece, fuel and keys, the Speedometer. The pages split off
        // keep their rows' remembered values under vehicle_options.
        int id = ui::create("Vehicle", "vehicle_options");
        const int speedo = speedometer::buildMenu();
        const int autoDrive = vautodrive::buildMenu();
        const int perfM = ui::create("Performance Plus +", "vehicle_performance");
        const int jumpM = ui::create("Vehicle Jump", "vehicle_jump");
        const int protM = ui::create("Protection & Repair", "vehicle_protection");
        const int fuelM = ui::create("Fuel & Keys", "vehicle_fuel");
        const int rocketM = ui::create("Nitro/Rocket Fly", "vehicle_nitro_/_rocket_fly");
        const int raceM = ui::create("Race Mode", "vehicle_race");
        const int driftM = ui::create("Drift Mode", "vehicle_drift");
        const int radioM = ui::create("Radio", "vehicle_radio");
        const int shopM = vshop::buildMenu();
        const int savedM = vsaved::buildMenu();
        for (int sub : {perfM, jumpM, protM, fuelM, rocketM, raceM, driftM, radioM}) ui::get(sub).rememberAs = "vehicle_options";
        const int mods = vcustom::buildMenu([rocketM](ui::Menu& m) {
            m
                .action(i18n::tr("Next Preset"), i18n::tr("Puts the next of the game's presets for the car you're in: paint and trim on a plain car (a "
                    "Lowline has 4), department and livery on a police car (a police Lowline has 6). Add Current Vehicle to List "
                    "keeps the one you pick."), [] { cycleVersion(+1); })
                .val([] { return g_versionText; })
                .action(i18n::tr("Previous Preset"), i18n::tr("The one before."), [] { cycleVersion(-1); })
                .action(i18n::tr("Remove Tracker"), i18n::tr("Takes the tracker off the car you're in (any car: one you spawned, stole or own) with the "
                    "game's own remove call, then checks it. Its look stays as it is. Value: what the game says is in the "
                    "tracker slot now (? when this build can't read it)."), [] {
                        Vehicle v = needVehicle();
                        if (v.valid()) vtrackers::watch(v, true, std::string(), true);
                    })
                .val([] {
                static double s_next = 0;
                static Vehicle s_v;
                static std::string s_text;
                const double now = util::now();
                const Vehicle v = game::vehicle();
                if (now >= s_next || v != s_v) { s_next = now + 0.5; s_v = v; s_text = vtrackers::status(v); }
                return s_text;
                    })
                .link("Nitro/Rocket Fly Boost", rocketM, "Nitro, Extra Boost and Rocket Fly Boost.")
                .val([] { return std::string(g_nitrous || g_flyBoost ? "On" : ""); })
                // 0.11.0, from Gamen0ut's #70: the siren parts every police preset shares, put on with the game's add routine.
                .action("Police Siren", "Gives the vehicle you're in a police siren, lights and sound: the horn turns it on and off, "
                    "as in a police car. Works on cars and motorbikes, and its look doesn't change. It stays on that vehicle. The "
                    "first time in a session Lucasual ModZ looks for the game's siren parts (up to a few seconds). Game build 1.0.2.1 "
                    "only.", [] {
                        Vehicle v = needVehicle();
                        if (v.valid()) siren::add(v);
                    })
                .markNew("0.11.0");  // works in game (2026-12-11): no EXP
            });
        std::vector<std::string> powers(std::begin(kPowerNames), std::end(kPowerNames));
        ui::get(id)
            .action("Instant Repair", "Fix engine, body and fuel tank, and wash it.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) { repair(v); util::notify("Vehicle repaired"); }
                })
            .action("Flip Upright", "Puts the vehicle back on its wheels.", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            Vector3 r = ENTITY::GET_ENTITY_ROTATION(v, 2);
            ENTITY::SET_ENTITY_ROTATION(v, game::vec(0, 0, r.z), 2, TRUE);
                })
            .toggle("Seatbelt", &g_seatbelt, "You stay in the seat: no knock-off and no windscreen ejection.")
            .link("Radio", radioM, "Master media volume for the vehicle radio.")
            .link("Auto Drive", autoDrive, "Your vehicle drives itself to the waypoint, a saved location or a named place, or cruises "
                "around: speed, driving style, hotkey.")
            .val([] { return vautodrive::active() ? i18n::tr("Driving") : std::string(); })
            .link("Vehicle Modifications", mods, "What a mod shop changes: custom paint in any colour, the game's presets for the car "
                "(police and taxi versions too), the tracker, a police siren, Rocket Fly.")
            .link("Mod Shop", shopM, "Every slot this vehicle has and every part the game lists for it: performance, body, wheels, "
                "paint, lights, interior, police parts, plates. Full Upgrade, Back to Stock, Random Look.")
            .link("Saved Vehicles", savedM, "The vehicle you're in, 1:1, in a slot, and back any time.")

            .link("Performance Plus +", perfM, "Engine power, top speed, Grip (a downforce), Max Performance, a speed boost and a dead stop.")
            .link("Race Mode", raceM, "Holds the car to its line and softens the steering: the sideways slip is bled off (at most "
                "0.2 m/s per 50 ms) and the yaw rate is damped a little, so the steering is less direct. Forward speed is kept. "
                "The opposite of Drift Mode.")
            .val([] { return std::string(g_race ? "On" : ""); })
            .link("Drift Mode", driftM, "Multiplies the slide the car already has: the game's own lateral slip is amplified a "
                "little, so the car steps out in corners like it does at speed, only a bit more. Fixed strength; speed is untouched.")
            .val([] { return std::string(g_drift ? "On" : ""); })
            .link("Vehicle Jump", jumpM, "The vehicle you drive hops 1-10 m on a key you pick, the same height on a bike or a truck.")
            .val([] {
            if (!g_vjumpOn) return std::string("Off");
            return util::fmt("%.1f m", g_vjumpHeight);
                })
            .link("Protection & Repair", protM, "Indestructible, kept repaired, and fixed tyres.")
            .val([] { return std::string(g_god ? "Indestructible" : ""); })
            .link("Fuel & Keys", fuelM, "Refuel, Infinite Fuel, and starting any car without the Key Cloner.")
            .link("Speedometer", speedo, "Your vehicle's speed on screen: units, position, peak speed and an accuracy check.")
            .val([] { return std::string(speedometer::enabled() ? "On" : "Off"); })
            .action("Delete Current Vehicle", "Removes the vehicle you're in (you're put on foot first).", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            TASK::CLEAR_PED_TASKS_IMMEDIATELY(game::me(), FALSE, FALSE);
            util::notify(game::deleteEntity(v) ? "Vehicle deleted" : "Couldn't delete the vehicle");
                })
            // 0.11.x (AVUR reference, 1.13.0, build 1.0.2.1): marks the vehicle as yours and prepares it for Moses' garage.
            // AVUR's "Make my vehicle ready for Moses" does stolen + tracker off, which is what the garage needs: without the
            // "heat" it refuses the car. Full registration still needs the story unlock and a workshop visit; the gate and the
            // price change are AVUR's own plugin (AVURKeyless.asi) and aren't duplicated here.
            .action("Register to Me", "Marks the vehicle you're in as yours: owned by the player, not stolen, and its tracker removed "
                "(as Moses' garage needs). Full registration needs a workshop visit and the story unlock.", [] {
                    Vehicle v = needVehicle();
                    if (!v.valid()) return;
                    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(v, TRUE, TRUE);
                    VEHICLE::SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER(v, TRUE);
                    VEHICLE::SET_VEHICLE_IS_STOLEN(v, TRUE);           // AVUR: Moses needs the car to be "hot"
                    vtrackers::watch(v, true, std::string(), true);    // AVUR: no tracker, or Moses says "no heat"
                    util::notify("Vehicle marked as yours and its tracker removed (full registration needs workshop)");
                })
            // AVUR's "Make my vehicle ready for Moses" as its own row: stolen + tracker off, nothing else. Use this on a car
            // you already brought to Moses and the garage says has no heat. Don't use it on a car you already registered.
            .action("Prepare for Moses", "Marks the vehicle as stolen and removes its tracker, so Moses' garage accepts it (AVUR's "
                "\"Make my vehicle ready for Moses\"). Use it when the garage says \"The vehicle has no heat\". Don't use it on a "
                "car you already registered.", [] {
                    Vehicle v = needVehicle();
                    if (!v.valid()) return;
                    if (!game::exists(v)) return;
                    VEHICLE::SET_VEHICLE_IS_STOLEN(v, TRUE);
                    vtrackers::watch(v, true, std::string(), true);
                    util::notify("Vehicle is stolen and has no tracker: ready for Moses");
                });
        ui::get(rocketM)
            .toggle("Nitro", &g_nitrous,
                "Fits the game's nitro on the car you're in and keeps the tank full. Hold L3/LS and throttle. Off empties the tank so L3 does nothing.")
            .real("Boost Strength", &g_nitrousStrength, 0.f, 40.f, 2.f, "%.0f", "Extra push on top of the game nitro. 0 is only the game's own nitro.")
            .toggle("Extra Boost", &g_nitroUseL3, "Left stick click (PS5 L3 / Xbox LS), the same button as the game's nitro.")
            .integer("Nitro Keyboard Key", &g_nitroKey, 0, 255, 1, "%d",
                "Extra keyboard key for nitro and Rocket / Fly. 0 uses Shift or X. 16 is Shift, 88 is X.")
            .toggle("Rocket Fly Boost", &g_flyBoost,
                "The old boost: hold L3/LS (or the keyboard key) and the car is shoved forward and up. Does not fit nitro.")
            .real("Rocket Fly Strength", &g_flyStrength, 10.f, 80.f, 5.f, "%.0f", "How hard Rocket / Fly Boost pushes.");
        ui::get(raceM)
            .toggle("Race Mode", &g_race, "Holds the car to its line and softens the steering: the sideways slip is bled off (at "
                "most 0.2 m/s per 50 ms step) and the yaw rate is damped a little, so the steering is less direct. The forward "
                "speed is kept. The opposite of Drift Mode.")
            .info("Race Strength", "Fixed at 0.2 m/s per 50 ms step (scaled to the real step time). Not adjustable.", [] {
            return util::fmt("%.2f", kRaceFactor);
                })
            .info("Steering Damping", "Fixed: 7% of the yaw rate is taken off per 50 ms step, so the car turns in less sharply.", [] {
            return util::fmt("%.0f%%", (1.f - kRaceYawKeep) * 100.f);
                })
            .info("Grip Used", "Race Mode uses at least 2x of the Performance Grip.", [] {
            return util::fmt(i18n::tr("Performance: %.1fx, used: %.1fx").c_str(), g_grip, std::max(g_grip, 2.0f));
                });
        ui::get(driftM)
            .toggle("Drift Mode", &g_drift, "Multiplies the slide the car already has: the game's own lateral slip is amplified "
                "a little, so the car steps out in corners like it does at speed, only a bit more. Speed, grip and "
                "downforce are untouched. The strength is fixed. Works while you drive.")
            .info("Drift Strength", "Fixed at 0.03: a light, natural step-out. Not adjustable.", [] {
            return util::fmt("%.2f", kDriftFactor);
                })
            .info("Grip Used", "Drift Mode leaves the Performance Grip alone. The slide comes from the game's own physics.", [] {
            return util::fmt(i18n::tr("Performance: %.1fx, used: %.1fx").c_str(), g_grip, g_grip);
                });
        ui::get(perfM)
            .list("Engine Power", &g_power, powers, "Engine power multiplier, held every frame while you drive.")
            .integer("Top Speed Boost", &g_topSpeed, 0, 100, 5, "+%d%%",
                "Raises the top speed by this percentage in the vehicle you drive; zero restores stock.")
            .real("Grip", &g_grip, 1.0f, 5.0f, 0.5f, "%.1fx", "Holds the vehicle you drive to the road: a downforce like heavier gravity "
                "that grows with speed (full from about 72 km/h), for more grip in corners and less rolling over. 1x is stock; "
                "3x works well, 5x is a lot. Never in the air, in water or upside down, and not on boats, aircraft or trailers. "
                "Race Mode uses at least 2x, Drift Mode leaves it alone.")
            .markNew("0.11.0")
            .action("Max Performance", "Engine x5, +40% top speed, indestructible, repaired.", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            g_power = 4;
            g_topSpeed = 40;
            g_god = true;
            repair(v);
            g_performance.update(v);
            util::notify("Max performance");
                })
            .action("Speed Boost", "Adds 15 m/s in the direction you're facing.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, ENTITY::GET_ENTITY_SPEED(v) + 15.f, FALSE);
                })
            .action("Stop", "Brings the vehicle to a dead stop.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.f, FALSE);
                });
        ui::get(jumpM)
            .toggle("Vehicle Jump", &g_vjumpOn, "On: the vehicle you drive hops on the Vehicle Jump key, as high as Vehicle "
                "Jump Height says. Off: the key does nothing (the hotkey is kept), and no jump is started from here either.")
            .markNew("0.11.0")
            .action("Jump Now", "Jumps the vehicle you drive once, as the key would. The same checks apply: driver only, "
                "on the ground, not on boats, aircraft or trailers, once a second.", [] {
                    std::string why;
                    if (vehicleJump(util::now(), &why) == VJumpNo::Other) util::notify("%s", why.c_str());
                })
            .markNew("0.11.0")
            .real("Vehicle Jump Height", &g_vjumpHeight, 1.0f, 10.0f, 0.5f, "%.1f m", "How high Vehicle Jump lifts the vehicle, in "
                "metres (3 m clears a car).")
            .markNew("0.11.0")
            .action("Vehicle Jump Key", "The key that makes the vehicle you drive hop. Press this, then the key you want (Esc: "
                "no key; Backspace cancels), or hold one pad button and press another (B alone cancels); also in Settings "
                "> Hotkeys. No key until you pick one; Right clears it.",
                [] { settingsm::rebindHotkey(ui::Hotkey::VehicleJump); })
            .val([] { return settingsm::hotkeyValue(ui::Hotkey::VehicleJump); })
            .right([] { settingsm::clearHotkey(ui::Hotkey::VehicleJump); }, "Clear Hotkey")
            .markNew("0.11.0");
        ui::get(protM)
            .toggle("Indestructible", &g_god, "Your vehicle can't be damaged and its tyres can't burst. Turning it off restores damage and tyre behaviour.", [] {
                if (!g_god) restoreIndestructibleVehicle();
                else {
                    Vehicle v = game::vehicle();
                    if (v.valid()) {
                        restoreIndestructibleVehicle();
                        setIndestructible(v, true);
                        g_indestructibleVehicle = v;
                    }
                }
            })
            .toggle("Auto Repair", &g_autoRepair, "Keep the vehicle you're in fully repaired.")
            .action("Fix Tyres", "Repair every tyre.", [] {
            Vehicle v = needVehicle();
            if (v.valid()) for (int t = 0; t < 8; ++t) VEHICLE::SET_VEHICLE_TYRE_FIXED(v, t);
                });
        ui::get(fuelM)
            .action("Refuel", "Fills the tank of the vehicle you're in. Value: the fuel in it now, as the game counts it.", [] {
            Vehicle v = needVehicle();
            if (!v.valid()) return;
            if (!vfuel::refuel(v)) return util::notify("Refuel needs a native this game build doesn't have");
            util::notify("Refuelled");
                })
            .val([] {
            static double s_next = 0;
            static Vehicle s_v;
            static std::string s_text;
            const double now = util::now();
            const Vehicle v = game::vehicle();
            if (now >= s_next || v != s_v) { s_next = now + 0.5; s_v = v; s_text = vfuel::status(v); }
            return s_text;
                })
            .toggle("Infinite Fuel", &vfuel::infinite(), "The vehicle you're in never runs out of fuel: its tank is kept full "
                "(any vehicle you get into while this is on). Off: it burns fuel again from where it is.")
            .action("Unlock (No Key)", "Lets you start the car you're in without the Key Cloner: unlocks it and clears its "
                "immobilizer, so \"Clone Key\" goes away and the engine starts. Works on any car, at any point in the story.", [] {
                    Vehicle v = needVehicle();
                    if (!v.valid()) return;
                    if (!vnokey::supported()) return util::notify("Unlock needs natives this game build doesn't have");
                    vnokey::unlock(v);
                    util::notify("Unlocked: no key needed");
                });

        ui::get(radioM).rebuild = [](ui::Menu& m) {
            m.toggle("Radio On", &ui::settings.radioOn, "Turns the vehicle radio on or off (volume 0 when off).")
             .integer("Radio Volume", &ui::settings.radioVolume, 0, 10, 1, "%d",
                      "Master Media Volume (0-10).");
        };

        return id;
    }

    bool nitroHeld() {
        if (g_nitroUseL3) {
            util::Pad pad{};
            if (util::padState(&pad) && (pad.buttons & 0x0040)) return true;
            if (ui::keyDown(VK_GAMEPAD_LEFT_THUMBSTICK_BUTTON)) return true;
        }
        if (g_nitroKey > 0 && ui::keyDown(g_nitroKey)) return true;
        if (g_nitroKey == 0 && (ui::keyDown(VK_SHIFT) || ui::keyDown('X'))) return true;
        return false;
    }

    void tick(double now) {
        vtrackers::tick(now);
        vnokey::tick(now);
        vfuel::tick(now);
        vautodrive::tick(now);
        vcustom::tick(now);
        vshop::tick(now);
        // A vehicle that sinks through the ground in its first second is put back where it was made, once.
        for (size_t i = 0; i < g_watch.size();) {
            Watch& w = g_watch[i];
            bool done = now > w.until || !game::exists(w.v);
            if (!done) {
                const Vector3 at = game::coords(w.v);
                if (at.z < w.spot.ground - 3.f) {
                    game::teleport(w.v, w.spot.pos);
                    ENTITY::SET_ENTITY_VELOCITY(w.v, game::vec(0.f, 0.f, 0.f));
                    util::log("spawn \"%s\": it sank to z %.1f (ground %.1f): put back at %.1f", w.label.c_str(), at.z, w.spot.ground, w.spot.pos.z);
                    done = true;
                }
            }
            if (done) g_watch.erase(g_watch.begin() + long(i));
            else ++i;
        }
        if (now >= g_nextPrune && !g_spawnJob) {  // vehicles the game or Clear Area removed (not while a spawn runs)
            g_nextPrune = now + 2.0;
            prune();
        }
        vjumpTick(now);
        if (g_vjumpOn && game::vehicle().valid() && ui::hotkeyPressed(ui::Hotkey::VehicleJump)) {
    std::string why;
        if (vehicleJump(now, &why) == VJumpNo::Other) util::notify("%s", why.c_str());
        }
        Vehicle v = game::vehicle();
        Ped me = game::me();
        // The car you're in changed: the Mod Shop reads its mod component again on the next page.
        if (v != g_lastShopCar) { g_lastShopCar = v; vshop::forgetCar(); }
        if (g_seatbelt && me.valid() && v.valid()) {
            PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me, 1);
            PED::SET_PED_CONFIG_FLAG(me, 32, FALSE);
        }
        if (v.valid() && me.valid()) {
            static Vehicle s_nitroFitted{};
            static bool s_nitroWasOn = false;
            constexpr uint32_t kNitrousBoostBasic = 0x587B20F4u;
            const bool held = nitroHeld();
            const float speed = ENTITY::GET_ENTITY_SPEED(v);
            const bool airborne = ENTITY::IS_ENTITY_IN_AIR(v) != FALSE;
            if (!g_nitrous) {
                // Only touch the vehicle once, when Nitrous was just turned off or we got into a new car: not every
                // frame, which called SET_NITROUS_LEVEL at 60 Hz for nothing and cost frame time.
                if (s_nitroWasOn || s_nitroFitted.valid()) {
                    vh::invoke<void>(0xF8608BD96BB7A1E7ull, v, 0.0f);
                    if (s_nitroFitted.valid()) {
                        nativeInit(0xF8D9720AB9633C40ull);
                        nativePush64(s_nitroFitted.a);
                        nativePush64(s_nitroFitted.b);
                        nativePush64(kNitrousBoostBasic);
                        nativePush64(0);
                        nativeCall();
                        s_nitroFitted = Vehicle{};
                    }
                    s_nitroWasOn = false;
                }
            }
            else {
                s_nitroWasOn = true;
                if (s_nitroFitted != v) {
                    nativeInit(0xF8D9720AB9633C40ull);
                    nativePush64(v.a);
                    nativePush64(v.b);
                    nativePush64(kNitrousBoostBasic);
                    nativePush64(1);
                    nativeCall();
                    s_nitroFitted = v;
                }
                static double s_nextNitroFill = 0;
                if (now >= s_nextNitroFill) {
                    s_nextNitroFill = now + 0.25;
                    vh::invoke<void>(0xF8608BD96BB7A1E7ull, v, 1.0f);
                }
                if (held && speed > 2.f && !airborne && g_nitrousStrength > 0.01f) {
                    VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, speed + g_nitrousStrength * 0.025f, FALSE);
                    ENTITY::APPLY_FORCE_TO_ENTITY(v, 1, game::vec(0.f, g_nitrousStrength * 0.06f, 0.f),
                        game::vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
                    g_nitroLast = now;
                }
            }
            if (g_flyBoost && held && speed > 1.5f) {
                VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, speed + g_flyStrength * 0.05f, FALSE);
                ENTITY::APPLY_FORCE_TO_ENTITY(v, 1, game::vec(0.f, g_flyStrength * 0.12f, g_flyStrength * 0.04f),
                    game::vec(0, 0, 0), 0, TRUE, TRUE, TRUE, FALSE, TRUE);
                g_nitroLast = now;
            }
        }
        g_performance.update(v);  // remove overrides from the vehicle you left; apply current settings to this one
        if (!v.valid()) {
            if (!g_god && g_indestructibleVehicle.valid()) restoreIndestructibleVehicle();
            g_gripMs = -1;
            g_raceLast = Vehicle{}; g_raceNext = 0; g_raceStamp = 0;
            g_driftLast = Vehicle{}; g_driftNext = 0;
            return;
        }
        // Race Mode: hold the car to its line and soften the steering. Two fixed effects, both given per 50 ms step and
        // scaled by the real time since the last step (scale = dt / 0.05, kept between 0.5 and 2), so they are the same
        // whatever the frame rate:
        //  - the lateral slip is bled off, at most kRaceFactor (0.2) m/s a step: min(|vLat|, 0.2 x scale), so a hard
        //    corner bleeds 0.2, a gentle one only what it has;
        //  - the yaw rate is damped: it keeps kRaceYawKeep (0.93) ^ scale of itself, so 7% of the direct steering is
        //    taken out per step and the car turns in less sharply.
        // The forward speed is kept. 20 Hz floor, car ours, on the ground, upright, not in water.
        if (g_race && game::exists(v) && game::vehicle() == v && now >= g_raceNext) {
            if (g_raceLast != v) { g_raceNext = now; g_raceLast = v; g_raceStamp = 0; }
            float scale = 1.f;
            if (g_raceStamp > 0.0) scale = float(std::min(2.0, std::max(0.5, (now - g_raceStamp) / kRaceStep)));
            g_raceStamp = now;
            g_raceNext = now + kRaceStep;
            if (game::nativeOk(0x95BE623A0D24F67Eull) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) == me &&
                !noclip::active() && !teleport::busy() && roadVehicle(game::modelOf(v)) &&
                !ENTITY::IS_ENTITY_IN_AIR(v) && !ENTITY::IS_ENTITY_IN_WATER(v) &&
                ENTITY::GET_ENTITY_UPRIGHT_VALUE(v) >= kGripUpright) {
                const float speed = ENTITY::GET_ENTITY_SPEED(v);
                if (speed > 4.f) {
                    const float h = game::heading(v);
                    const float fwdX = -std::sin(h), fwdY = std::cos(h);
                    const float rightX = -fwdY, rightY = fwdX;
                    const Vector3 wv = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, v, FALSE);
                    if (std::isfinite(wv.x) && std::isfinite(wv.y)) {
                        const float vFwd = wv.x * fwdX + wv.y * fwdY;
                        const float vLat = wv.x * rightX + wv.y * rightY;
                        // Bleed the lateral slip: at most kRaceFactor m/s a step (0.2), scaled to the real step time.
                        if (std::fabs(vLat) > 0.2f) {
                            const float bleed = std::min(std::fabs(vLat), kRaceFactor * scale) * (vLat > 0.f ? -1.f : 1.f);
                            ENTITY::APPLY_FORCE_TO_ENTITY(v, 1, game::vec(rightX * bleed, rightY * bleed, 0.f),
                                game::vec(0, 0, 0), 0, TRUE, TRUE, FALSE, FALSE, TRUE);
                        }
                        // Hold the forward speed: a corner doesn't slow you down.
                        if (vFwd > 2.f) VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, vFwd, FALSE);
                    }
                    // Less direct steering: damp the yaw rate (world z) a little each step.
                    if (game::nativeOk(kGetRotationVelocity) && game::nativeOk(kSetAngularVelocity)) {
                        const Vector3 av = vh::invoke<Vector3>(kGetRotationVelocity, v);
                        if (std::isfinite(av.x) && std::isfinite(av.y) && std::isfinite(av.z) && std::fabs(av.z) > 0.02f) {
                            const float keep = std::pow(kRaceYawKeep, scale);
                            vh::invoke<void>(kSetAngularVelocity, v, av.x, av.y, av.z * keep);
                        }
                    }
                }
            }
        }
        // Drift Mode: amplify the slide the car already has, by rewriting its velocity directly. The game's own lateral
        // slip (the sideways velocity it produces in a corner at speed) is added to the current velocity, scaled by a
        // small fixed factor (kDriftFactor, 0.03), so the car steps out exactly like it does at the limit, only a little
        // more. A velocity write is one native call with no physics re-solve, so it costs nothing in frame time. 10 Hz
        // floor (a slower rate than Race Mode: no need to touch it every 50 ms), car ours, on the ground, upright, not in
        // water. No slider: the strength is fixed.
        if (g_drift && game::exists(v) && game::vehicle() == v && now >= g_driftNext) {
            if (g_driftLast != v) { g_driftNext = now; g_driftLast = v; }
            if (g_driftNext <= now) g_driftNext = now + 0.1;
            if (game::nativeOk(0x95BE623A0D24F67Eull) && VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) == me &&
                !noclip::active() && !teleport::busy() && roadVehicle(game::modelOf(v)) &&
                !ENTITY::IS_ENTITY_IN_AIR(v) && !ENTITY::IS_ENTITY_IN_WATER(v) &&
                ENTITY::GET_ENTITY_UPRIGHT_VALUE(v) >= kGripUpright) {
                const float speed = ENTITY::GET_ENTITY_SPEED(v);
                if (speed > 4.f) {
                    const float h = game::heading(v);
                    const float fwdX = -std::sin(h), fwdY = std::cos(h);
                    const float rightX = -fwdY, rightY = fwdX;
                    const Vector3 wv = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, v, FALSE);
                    if (std::isfinite(wv.x) && std::isfinite(wv.y)) {
                        const float vLat = wv.x * rightX + wv.y * rightY;  // the game's own lateral slip, right now
                        if (std::fabs(vLat) > 0.05f) {
                            // Rewrite the velocity: add a little of the lateral slip back along itself. SET_ENTITY_VELOCITY
                            // is a direct write (no force, no mass scaling, no physics push), so no frame-time hit.
                            const Vector3 vel = { wv.x + rightX * vLat * kDriftFactor, wv.y + rightY * vLat * kDriftFactor, wv.z };
                            ENTITY::SET_ENTITY_VELOCITY(v, game::vec(vel.x, vel.y, vel.z));
                        }
                    }
                }
            }
        }
        downforce(v);
        if (now < g_nextSlow) return;
        g_nextSlow = now + 0.5;
        if (g_god) {
            if (g_indestructibleVehicle != v) {
                restoreIndestructibleVehicle();
                setIndestructible(v, true);
                g_indestructibleVehicle = v;
            }
        } else if (g_indestructibleVehicle.valid()) {
            restoreIndestructibleVehicle();
        }
        if (g_autoRepair && damaged(v)) repair(v);
    }

void reset() {
    g_god = false;
    g_autoRepair = false;
    restoreIndestructibleVehicle();
    g_power = g_topSpeed = 0;
    g_performance.clear();
}
}  // namespace vehicles