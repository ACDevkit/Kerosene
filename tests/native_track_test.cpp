// Focused tests for the input side of the native station. No game files loaded.
#define NOMINMAX
#define VICEHOOK_BUILDING
#define KERO_NATIVE_RADIO
#include "../src/kerosene.h"
#include "../src/radio_songs.h"
#include <iostream>
static std::wstring testPath;
static double testSince;
static std::string fakeTitle, fakeArtist;
static int numChanges, passes, fails, publishes;
static bool ready = true;
static void check(bool condition, const char* msg) {
    if (condition)
        ++passes;
    else {
        ++fails;
        std::cout << "FAIL " << msg << "\n";
    }
}
namespace songs {
const std::wstring* playingKero(double& s) {
    s = testSince;
    return testPath.empty() ? nullptr : &testPath;
}
} // namespace songs
namespace util {
void log(const char*, ...) {}
std::string toUtf8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string r(n, ' ');
    if (n) WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n, nullptr, nullptr);
    return r;
}
} // namespace util
extern "C" int kr_song(const char* t, const char* a) {
    if (!ready) return 0;
    ++numChanges;
    fakeTitle = t;
    fakeArtist = a;
    return 1;
}
extern "C" int kr_pump() {
    ++publishes;
    return int(ready);
}
#include "../src/kero_track.h"
int main() {
    native_track::State state;
    auto frame = [&](double now) { state.tick(now); };
    frame(0);
    check(!numChanges, "inactive");
    testPath = L"C:\\test\\Test Artist - Вторая дорожка.flac";
    testSince = 1;
    frame(1);
    check(fakeTitle == "Вторая дорожка" && fakeArtist == "Test Artist", "two fields");
    for (int i = 1; i <= 2000; ++i)
        frame(1 + i / 60.);
    check(numChanges == 1, "one update per song, no visibility timer");
    testPath.clear();
    frame(36);
    check(fakeTitle.empty() && fakeArtist.empty(), "clear on exit");
    testPath = L"Demo Artist - 03. Third Track ( Genre ) (СBR 320 kbps) (2011).mp3";
    testSince = 37;
    ready = false;
    frame(37);
    check(fakeTitle.empty(), "refused setter");
    ready = true;
    frame(38.1);
    check(fakeTitle == "Third Track" && fakeArtist == "Demo Artist", "retry and clean title");
    testPath = L"Band A - Demo.flac";
    testSince = 38.2;
    frame(38.2);
    check(fakeTitle == "Demo" && fakeArtist == "Band A", "instant change");
    testPath = L"5 Musicians - Example.mp3";
    testSince = 39;
    frame(39);
    check(fakeTitle == "Example" && fakeArtist == "5 Musicians", "digits at start of artist");
    testPath = L"Быстрый трек.mp3";
    testSince = 40;
    frame(40);
    check(fakeTitle == "Быстрый трек" && fakeArtist.empty(), "clear stale artist");
    testPath.clear();
    frame(40.2);
    frame(40.3);
    check(fakeTitle.empty() && fakeArtist.empty(), "stop clears fields");
    std::cout << passes << " passed, " << fails << " failed\n";
    return fails ? 1 : 0;
}
