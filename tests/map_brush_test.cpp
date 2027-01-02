// #674. From the repo root with MinGW-w64. LTO drops the unrelated World and engine functions.
// g++ -std=c++17 -O1 -flto=2 -fwhole-program -DVICEHOOK_BUILDING -Isrc -Isdk/vicehook/inc tests/map_brush_test.cpp src/engine_vicehook.cpp -o build/map_brush_test.exe
#include "../src/world.cpp"
#include <limits>

using Point = std::pair<float, float>;
static int passed, failed;
static void check(bool ok, const char* what) {
    if (ok) ++passed;
    else ++failed, std::printf("FAIL: %s\n", what);
}

// Keep a simulated exploration history, including an old point inside the first stamp.
static std::set<Point> explored{{100, 200}, {-3000, 6100}, {700, -500}}, stamp;
static Vector3 pin{100, 200, 90};
static bool active = true, queueFull;
static double seconds;
static int calls, updateCalls, jobsPosted;
static uint64_t missing, id, args[4], result[2];
static int count;
namespace util {
double now() { return seconds; }
void notify(const char*, ...) {}
void log(const char*, ...) {}
}
namespace game {
bool nativeOk(uint64_t n) { return n != missing; }
Vector3 vec(float x, float y, float z) { return {x, y, z}; }
}
namespace jobs {
bool post(const char*, std::function<void()>) {
    if (queueFull) return false;
    ++jobsPosted;
    return true;
}
}
void scriptWait(DWORD) { check(false, "brush must not yield"); }
void nativeInit(uint64_t n) { id = n; count = 0; }
void nativePush64(uint64_t cell) { args[count++] = cell; }
uint64_t* nativeCall() {
    if (id == 0x3954A11BDFD4E440ull) result[0] = active;
    else if (id == 0x3C0878C4D64CF2F8ull) std::memcpy(result, &pin, sizeof(pin));
    else if (id == 0xA99134918CCB7BFDull) {
        Vector3 v;
        std::memcpy(&v, args, sizeof(v));
        if (count != 3 || args[2] != 0x36548962 || v.z != 0 || updateCalls) check(false, "reveal arguments or order");
        ++calls;
        stamp.emplace(v.x, v.y);
        explored.emplace(v.x, v.y);
    } else if (id == 0x0815AC2C9CD55EF4ull) {
        if (count != 2 || args[0] != TRUE || args[1] != 0x36548962 || !calls) check(false, "update arguments or order");
        ++updateCalls;
    } else check(false, "unexpected native (including fog reset)");
    return result;
}

int main() {
    using namespace world;
    auto press = [] { revealAtWaypoint(); };
    auto quiet = [] { return calls == 0 && updateCalls == 0 && jobsPosted == 0; };
    auto paint = [&](int radius, int points) {
        g_brushRadius = radius;
        auto expected = explored;
        std::set<Point> disk;
        for (int y = -100; y <= 100; y += 25)
            for (int x = -100; x <= 100; x += 25) {
                const float u = pin.x + x, v = pin.y + y;
                if (std::hypot(x, y) <= radius && u >= -10500 && u <= 3800 && v >= -8700 && v <= 9600)
                    disk.emplace(u, v);
            }
        expected.insert(disk.begin(), disk.end());
        press();
        check(quiet(), "first press only asks");
        seconds += 4;
        press();
        check(stamp == disk && calls == points && updateCalls == 1, "one clipped disk at the confirmation deadline");
        check(explored == expected, "exact union with previous progress");
        stamp.clear();
        calls = updateCalls = 0;
    };
    paint(25, 5);
    paint(25, 5);  // repeating a stamp cannot remove exploration
    paint(50, 13);
    paint(75, 29);
    paint(100, 49);
    pin = {-10500, -8700};
    paint(100, 17);
    pin = {3800, 9600};
    paint(25, 3);

    const auto saved = explored;
    for (Vector3 bad : {Vector3{}, Vector3{3801, 12}, Vector3{-10501, 20}, Vector3{10, -8701}, Vector3{7, 9601},
                        Vector3{std::numeric_limits<float>::quiet_NaN(), 1}, Vector3{1, std::numeric_limits<float>::infinity()}}) {
        pin = bad;
        press(); press();
        check(quiet(), "invalid waypoint");
    }
    pin = {120, -170};
    press();
    active = false;
    press();
    active = true;
    press();
    check(quiet(), "losing the waypoint cancels confirmation");
    for (auto n : {0x3954A11BDFD4E440ull, 0x3C0878C4D64CF2F8ull, 0xA99134918CCB7BFDull, 0x0815AC2C9CD55EF4ull}) {
        missing = n;
        press(); press();
        missing = 0;
        press();
        check(quiet(), "missing native cancels confirmation");
    }
    seconds += 4.01;
    press();
    check(quiet(), "expired");
    pin.x += 1;
    press();
    pin.y -= 1;
    press();
    check(quiet(), "changed waypoint");
    g_brushRadius = 50;
    press();
    check(quiet(), "changed radius");
    cancelFogConfirmation();
    press();
    check(quiet(), "cancelled");
    revealMap(); press(); revealMap();
    check(quiet(), "switching actions cannot confirm either one");
    queueFull = true;
    revealMap();
    check(!g_revealing && quiet(), "rejected full-map job leaves brush usable");
    queueFull = false;
    paint(50, 13);
    revealMap(); revealMap();
    press(); press();
    check(g_revealing && jobsPosted == 1 && !calls && !updateCalls, "full-map job blocks brush");
    check(std::includes(explored.begin(), explored.end(), saved.begin(), saved.end()), "original progress still present");
    std::printf("Map Fog Brush: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
