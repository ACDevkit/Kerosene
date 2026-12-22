// Native counts, guarded display placement, formation persistence, and station recognition.
namespace railspawn {
bool isRail(uint64_t);
int stationsMenu();
bool station(Vehicle, int&);
void despawn(); void reset();
}
namespace ui { void push(int); }
namespace game {
bool createVehicle(uint64_t, Vector3, float, Vehicle*);
bool createParkedRail(uint64_t, Vector3, float, Vehicle*);
}
namespace railway { bool train(Vehicle); }
namespace vehicles {
bool parkedRail(Entity);
bool parkedRailInWay(Vector3, float, float);
void spawnKey(uint64_t, const std::string&);
void spawnWith(uint64_t, const std::string&, const std::string&, std::function<void(const Vehicle&)>);
}

namespace railtrial {
int build();
void testMetroRequest(Vector3, Vehicle);
void late(Vehicle);
void tick();
void reset();
void despawn();
unsigned metroReceipt(Vehicle, bool, bool);
}
namespace railSpawnTest {
static std::vector<uint64_t> consist;
static uint64_t refuseDisplay = 0, walker = 0;
static int refused = 0;
static bool outsideScan = false;
static bool track = true;
static uint64_t car = 0;
bool native(const std::string& n) {
    if (n == "IS_THIS_MODEL_A_TRAIN")
        g_ret[0] = g_cells[0] == mkey("metrotrain2") || g_cells[0] == mkey("test_rail") ||
                   g_cells[0] == mkey("freight") || g_cells[0] == mkey("freightgrain");
    else if (n == "_IS_ENTITY_ON_TRAIN_TRACK") g_ret[0] = track;
    else if (n == "GET_PED_NEARBY_VEHICLES" && outsideScan) {
        static uint64_t empty[5] = {0x7FFB10294750ull};
        *reinterpret_cast<uint64_t*>(g_cells[2]) = reinterpret_cast<uint64_t>(empty);
    }
    else if (n == "_GET_TRAIN_CAR") retEnt(g_playerVeh);
    else if (n == "GET_TRAIN_CARRIAGE" && !consist.empty() && g_cells[0] == consist.front())
        retEnt(g_cells[2] < consist.size() ? consist[g_cells[2]] : 0);
    else if (n == "GET_TRAIN_CARRIAGE") retEnt(g_cells[2] == 0 ? car : 0);
    else if (n == "DELETE_MISSION_TRAIN" && !consist.empty()) {
        auto* ref = reinterpret_cast<uint64_t*>(g_cells[0]);
        if (ref && ref[0] == consist.front()) for (auto id : consist) W[id].deleted = true;
    } else if ((n == "DELETE_VEHICLE" || n == "DELETE_ENTITY") && refuseDisplay &&
               g_cells[0] && *reinterpret_cast<uint64_t*>(g_cells[0]) == refuseDisplay) {
        ++refused;
        W[walker].x = W[refuseDisplay].x;
    }
    else return false;
    return true;
}

static int run() {
    active = true;
    Ent player;
    player.model = PLAYER_KEY;
    W[PLAYER] = player;
    g_pedOk.insert(PLAYER_KEY);
    for (const char* model : {"banshee", "train", "traincar2", "metrotrain2", "test_rail", "freighttrailer", "quadtrailer",
                              "freight", "freightgrain"})
        g_vehKeys.insert(mkey(model));
    simGetPadState() = reinterpret_cast<FARPROC>(&simGetPadStateFn);
    DllMain((HMODULE)0x5000, DLL_PROCESS_ATTACH, nullptr);
    frames(60);
    const std::string path = g_root + "mods/Kerosene/trains_saved.ini";
    if (std::filesystem::exists(path)) { printf("Rail plan tests need a clean simulator directory.\n"); return 1; }
    railspawn::reset();
    tap(getenv("KEROSENE_SIM_LAYER") ? VK_F4 : VK_F7); frames(8);
    auto press = [](const char* row, int button = VK_RETURN) {
        if (!selectRow(row, 48)) return false; // the mixed trailer list has more than 32 entries
        tap(button);
        frames(4);
        return true;
    };
    for (const char* name : {"metrotrain2", "metromule", "train", "traincar2", "freight", "freightcar", "freightgrain", "tankercar"})
        CHECK(railspawn::isRail(mkey(name)), "rail catalog guard: %s", name);
    CHECK(railspawn::isRail(mkey("test_rail")) && !railspawn::isRail(mkey("freighttrailer")),
          "64-bit game classification catches additional models and permits road trailers");
    CHECK(open("Spawner") && open("Vehicle Spawner") && open("Trailers & Trains"), "open the mixed trailer and rail list");
    const int category = ui::testPageByTitle("Trailers & Trains");
    CHECK(ui::testRowValue(category, "Metrotrain") == ">" && ui::testRowValue(category, "AML 205") == ">" &&
          ui::testRowValue(category, "AML C2") == ">", "metro, locomotive and carriage show the versions arrow");
    const auto rows = ui::testRowLabels();
    CHECK(std::find(rows.begin(), rows.end(), "Quad Trailer") != rows.end() && ui::testRowValue(category, "Quad Trailer").empty(),
          "ordinary trailers keep their existing row");
    CHECK(press("Metrotrain", VK_RIGHT) && ui::testCurrentTitle() == "Metrotrain" &&
          ui::testSelectedLabel() == "Free Placement", "Right opens placement choices for a rail model");
    if (ui::testCurrentTitle() == "Metrotrain") ui::pop();
    const auto noLine = g_notes.size();
    CHECK(press("Metrotrain") && ui::testCurrentTitle() == "Metrotrain" && press("Spawn on Tracks") &&
          ui::testCurrentTitle() == "Metrotrain", "on-track action stays on the model page");
    frames(35);
    CHECK(!countCalls("<spawnVehicle>") && notedSince("Face a metro line", noLine),
          "without an observed line, explain how to get one and do not create a vehicle");
    for (int i = 0; i < 4 && ui::testCurrentTitle() != "Main Menu"; ++i) ui::pop();
    Vehicle result = {0x999, 0xbeef};
    bool rejected = false;
    jobs::post("test rail refusal", [&] { rejected = !game::createVehicle(mkey("test_rail"), {}, 0.f, &result); });
    frames(10);
    CHECK(rejected && !result.valid(), "generic caller rejected, result cleared");
    vehicles::spawnKey(mkey("train"), "train");
    frames(3);
    CHECK(ui::testCurrentTitle() == "Train Spawner", "hash or typed rail model opens the native train menu");
    ui::pop();
    bool modified = false;
    vehicles::spawnWith(mkey("metrotrain2"), "metro", "", [&](const Vehicle&) { modified = true; });
    frames(10);
    CHECK(!modified && countCalls("<spawnVehicle>") == 0 && countCalls("DELETE_ENTITY") == 0 &&
          countCalls("FREEZE_ENTITY_POSITION") == 0, "saved train refused before road placement, deletion, freeze or restore");
    ui::push(railspawn::stationsMenu()); frames(3);
    CHECK(press("Platform Side", VK_RIGHT),
          "select station and left platform");
    press("Save Station");
    CHECK(!std::filesystem::exists(path), "cannot mark the player's position on foot");
    g_playerVeh = newEnt(1, mkey("metrotrain2"), 100, 200, 30, 0);
    car = newEnt(1, mkey("metrotrain2"), 100, 184, 30, 0);
    const Vehicle lead = {g_playerVeh, 0xbeef};
    g_simSeat = true;
    track = false;
    press("Save Station");
    CHECK(!std::filesystem::exists(path), "off-track train refused");
    track = true;
    g_simCarSpeed = 6.f;
    press("Save Station");
    CHECK(!std::filesystem::exists(path), "moving train refused");
    g_simCarSpeed = 0.f;
    press("Save Station");
    int side = 0;
    CHECK(std::filesystem::exists(path) && railspawn::station(lead, side) && side == -1, "saved station matches stopped cab and left platform");
    auto& e = W[g_playerVeh];
    e.h = 3.14159265f;
    CHECK(railspawn::station(lead, side) && side == 1, "reversed cab faces the other platform side");
    e.h = 1.5708f;
    CHECK(!railspawn::station(lead, side) && !side, "crossing rejected and platform reset");
    e.h = 0.f;
    e.x += 3.f;
    CHECK(!railspawn::station(lead, side), "parallel track rejected");
    e.x = 100.f; e.z += 4.f;
    CHECK(!railspawn::station(lead, side), "different elevation rejected");
    e.z = 30.f; e.y += 6.f;
    CHECK(!railspawn::station(lead, side), "outside longitudinal station tolerance");
    e.y = 200.f;
    track = false;
    CHECK(!railspawn::station(lead, side), "on-track signal rechecked every match");
    track = true;
    ui::pop();
    railspawn::reset();
    CHECK(railspawn::station(lead, side) && side == -1, "saved station survives reload");
    railspawn::despawn();
    CHECK(alive(lead.a) && alive(car) && !countCalls("DELETE_MISSION_TRAIN") && !countCalls("DELETE_ALL_TRAINS") &&
          !countCalls("_0xD726B338CE1546BF") && !countCalls("<spawnVehicle>"),
          "no unverified train creation, loose carriage or deletion of ambient trains");
    jobs::post("test road spawn", [&] { game::createVehicle(mkey("banshee"), {}, 0.f, &result); });
    frames(10);
    CHECK(result.valid() && alive(result.a) && countCalls("<spawnVehicle>") == 1,
          "ordinary vehicle can still be created through the same worker");
    const auto road = result.a;
    CHECK(!game::createParkedRail(mkey("test_rail"), {}, 0.f, &result) && !result.valid() &&
          !game::createParkedRail(mkey("banshee"), {}, 0.f, &result) && !result.valid(),
          "display creation is limited to catalogued rail models");
    g_playerVeh = 0;
    g_simSeat = false;
    W[PLAYER].x = 300; W[PLAYER].y = 310; W[PLAYER].z = 30; W[PLAYER].h = 0;
    g_simGround = 29;
    g_simDims[mkey("metrotrain2")] = {{-1.5f, -11.f, -1.25f}, {1.5f, 11.f, 3.f}};
    for (int i = 0; i < 6 && ui::testCurrentTitle() != "Main Menu"; ++i) ui::pop();
    CHECK(open("Spawner") && open("Vehicle Spawner") && open("Trailers & Trains") && press("Metrotrain"),
          "reach the metro placement page");
    const auto person = newEnt(0, PLAYER_KEY, 310, 316, 30, 0);
    const auto obstruction = g_notes.size();
    CHECK(press("Free Placement"), "check the far end for pedestrians");
    frames(30);
    CHECK(countCalls("<spawnVehicle>") == 1 && notedSince("Someone is in the way", obstruction),
          "report the pedestrian near the end of the coach");
    W[person].x = 390;
    g_simGround = 45;
    press("Free Placement"); frames(30);
    CHECK(countCalls("<spawnVehicle>") == 1 && notedSince("No level ground", obstruction), "explain overhead ground");
    g_simGround = 29;
    g_sinkNext = true;
    press("Free Placement"); frames(40);
    uint64_t placed = 0;
    for (const auto& [id, ent] : W)
        if (ent.model == mkey("metrotrain2") && id != lead.a && id != car && !ent.deleted) placed = id;
    const Vehicle display{placed, 0xbeef};
    CHECK(placed && countCalls("<spawnVehicle>") == 2 && W[placed].frozen &&
          std::fabs(W[placed].z - 30.29f) < .02f && std::fabs(W[placed].y - 316.f) < .02f &&
          std::fabs(std::cos(W[placed].h)) < .01f,
          "single metro placed broadside on its base and frozen even after a low initial spawn");
    CHECK(placed && vehicles::parkedRail(display) && !railway::train(display) &&
          !g_playerVeh && alive(road) && alive(lead.a) && alive(car),
          "no automatic seat, road replacement or ambient train takeover");
    CHECK(vehicles::parkedRailInWay({309.f, 316.f, 30.f}, 0.f, 145.f) &&
          !vehicles::parkedRailInWay({330.f, 316.f, 30.f}, 0.f, 145.f),
          "a native train must clear the coach ends even when its centre is off the track");
    press("Free Placement"); frames(30);
    CHECK(countCalls("<spawnVehicle>") == 2, "another placement cannot overlap this car");
    ui::pop(); ui::pop();
    W[person].x = 300;
    CHECK(press("Delete Last Spawned"), "try to remove the occupied display");
    frames(25);
    CHECK(placed && alive(placed), "a passenger standing inside blocks deletion");
    W[person].x = 390;
    outsideScan = true;
    press("Delete Last Spawned"); frames(30);
    CHECK(alive(placed), "an empty pedestrian list cannot clear a display outside the local vehicle scan");
    outsideScan = false;
    refuseDisplay = placed;
    walker = person;
    press("Delete Last Spawned"); frames(30);
    CHECK(refused == 2 && alive(placed), "a pedestrian enters during a refused delete: no retry after the wait");
    refuseDisplay = 0;
    W[person].x = 390;
    press("Delete Last Spawned"); frames(30);
    CHECK(placed && !alive(placed) && !vehicles::parkedRail(display) && alive(road) && alive(lead.a) && alive(car),
          "delete only the parked metro when empty");
    CHECK(open("Trailers & Trains"), "return to trailer list");
    CHECK(press("AML C2") && ui::testCurrentTitle() == "AML C2", "select a standalone coach");
    CHECK(press("Free Placement"), "place a standalone coach");
    frames(35);
    CHECK(countCalls("<spawnVehicle>") == 3 && lastCall("<spawnVehicle>")->cells[0] == mkey("traincar2") &&
          !countCalls("DELETE_MISSION_TRAIN"), "a coach uses its own model without calling train services");
    uint64_t coach = 0;
    for (const auto& [id, ent] : W) if (ent.model == mkey("traincar2") && !ent.deleted) coach = id;
    ui::pop();
    CHECK(press("Freight Container"), "open Freight Container placement");
    W[PLAYER].x = 450;
    const auto loco = newEnt(1, mkey("freight"), 430, 316, 30, 1.5708f);
    car = newEnt(1, mkey("freightgrain"), 450, 316, 30, 1.5708f);
    g_simDims[mkey("freightgrain")] = {{-1.65f, -8.7f, -.04f}, {1.65f, 8.7f, 3.f}};
    frames(50);
    const auto occupied = g_notes.size();
    press("Spawn on Tracks"); frames(30);
    CHECK(countCalls("<spawnVehicle>") == 3 && notedSince("vehicle is in the way", occupied),
          "the observed freight train still occupies the line");
    W[loco].x -= 120; W[car].x -= 120;
    ui::pop();
    CHECK(press("Metrotrain") && press("Spawn on Tracks"), "try a metro near the freight line");
    frames(30);
    CHECK(countCalls("<spawnVehicle>") == 3, "a freight observation cannot place a metro");
    ui::pop();
    CHECK(press("Freight Container") && press("Spawn on Tracks"), "place the exact observed container");
    frames(35);
    uint64_t placedContainer = 0;
    for (const auto& [id, ent] : W)
        if (ent.model == mkey("freightgrain") && id != car && !ent.deleted) placedContainer = id;
    CHECK(placedContainer && W[placedContainer].frozen && std::abs(W[placedContainer].z - 30.f) < .01f &&
          std::abs(W[placedContainer].y - 316.f) < .01f && std::abs(W[placedContainer].h - 1.5708f) < .01f &&
          countCalls("<spawnVehicle>") == 4 && !countCalls("_0xD726B338CE1546BF") && !g_playerVeh,
          "one parked container at the observed rail pose, no locomotive or seat transfer");
    W[person].x = 450;
    CHECK(press("Remove Placed Vehicle") && placedContainer && alive(placedContainer), "standing inside blocks removal");
    W[person].x = 390;
    CHECK(press("Remove Placed Vehicle") && placedContainer && !alive(placedContainer) &&
          alive(loco) && alive(car) && coach && alive(coach) && alive(road),
          "remove only the selected container, preserving the coach, ambient train and car");
    press("Remove Placed Vehicle");
    CHECK(alive(coach) && alive(car), "repeat removal never falls through to another model");
    g_simTime += 301.;
    press("Spawn on Tracks"); frames(35);
    CHECK(countCalls("<spawnVehicle>") == 4, "stale observations do not place vehicles");
    // Exercise the timeout path independently of the asynchronous worker.
    railtrial::build();
    auto advance = [](int n) { while (n-- > 0) { g_simTime += .45; railtrial::tick(); } };
    auto metro = [] {
        consist.clear();
        for (int i = 0; i < 4; ++i)
            consist.push_back(newEnt(1, mkey("metrotrain2"), 700, 800 - i * 16.f, 30, i % 2 ? 3.14159f : 0.f));
        return Vehicle{consist.front(), 0xbeef};
    };
    const Vector3 spot{700, 800, 30};
    const auto delayed = metro();
    railtrial::testMetroRequest(spot, {});
    W[delayed.a].deleted = true;
    railtrial::late(delayed);
    advance(1);
    W[delayed.a].deleted = false;
    track = false;
    advance(11);
    CHECK(!railtrial::metroReceipt(delayed, true, true), "identity alone does not prove a late metro is on track");
    track = true;
    for (auto id : consist) W[id].x += 20;
    advance(11);
    CHECK(!railtrial::metroReceipt(delayed, true, true), "recovery validates the original requested spot");
    for (auto id : consist) W[id].x -= 20;
    advance(9);
    CHECK(!railtrial::metroReceipt(delayed, true, true), "nine stable samples are insufficient");
    advance(1);
    const unsigned receipt = railtrial::metroReceipt(delayed, true, true);
    CHECK(receipt && !g_playerVeh, "late handle becomes visible and settles without boarding");
    railtrial::testMetroRequest(spot, {});
    railtrial::reset();
    CHECK(receipt && railtrial::metroReceipt(delayed, true, true) == receipt, "a stalled later request leaves cab and doors available");
    W[person].x = 700; W[person].y = 800; W[person].z = 31.6f; // standing on the raised aisle floor
    railtrial::despawn(); frames(15);
    CHECK(alive(delayed.a) && !countCalls("DELETE_MISSION_TRAIN"), "occupancy still vetoes removal during a timeout");
    W[person].x = 390;
    railtrial::despawn(); frames(25);
    CHECK(!alive(delayed.a) && alive(lead.a) && alive(loco) && countCalls("DELETE_MISSION_TRAIN") == 1,
          "a stalled request cannot lock removal of an earlier verified train");
    railtrial::late({});
    const auto direct = metro();
    railtrial::testMetroRequest(spot, direct);
    advance(10);
    CHECK(railtrial::metroReceipt(direct, true, true) && !g_playerVeh, "a foreground timeout also continues settlement without boarding");
    CHECK(g_argMismatch.empty(), "rail planning native widths agree with NativeDB");
    printf("Rail spawn guard and plans: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
} // namespace railSpawnTest
