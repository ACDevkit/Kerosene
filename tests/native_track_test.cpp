// Focused tests for the input side of the native station. No game files loaded.
#define NOMINMAX
#define VICEHOOK_BUILDING
#define KERO_NATIVE_RADIO
#include "../src/kerosene.h"
#include "../src/radio_songs.h"
#include "../src/kero_display_text.h"
#include <iostream>
static std::wstring testPath;
static kair::TrackTags testTags;
static double testSince;
static std::string fakeTitle, fakeArtist;
static int numChanges, passes, fails, publishes;
static bool ready = true, setterReady = true;
static int attempts = 0;
static void check(bool condition, const char* msg) {
    if (condition)
        ++passes;
    else {
        ++fails;
        std::cout << "FAIL " << msg << "\n";
    }
}
namespace songs {
const std::wstring* playingKero(double& s, kair::TrackTags* tags) {
    s = testSince;
    if (tags) {
        *tags = testTags;
        // Mirror the workers prepared metadata contract, not a UI transform.
        static kero_display::Romanizer romanizer;
        if (!testPath.empty()) kero_display::prepare(*tags, testPath, romanizer);
    }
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
    ++attempts;
    if (!setterReady) return 0;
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
    uint32_t language = kero_display::languageHash("ru");
    auto frame = [&](double now) { state.tick(now, [&] { return language; }); };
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
    setterReady = false;
    const int before = attempts;
    frame(37);
    check(attempts == before + 1 && fakeTitle.empty(), "available station actually refused setter");
    setterReady = true;
    frame(37.5);
    check(attempts == before + 1, "retry is rate limited");
    frame(38.1);
    check(attempts == before + 2 && fakeTitle == "Third Track" && fakeArtist == "Demo Artist", "retry same track and clean title");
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
    testPath = L"Fallback Artist - Filename.flac";
    testTags = {L"Embedded Title", L"Embedded Artist"};
    testSince = 40.1;
    frame(40.1);
    check(fakeTitle == "Embedded Title" && fakeArtist == "Embedded Artist", "embedded tags precede filename");
    testTags = {L"Partial Title", L""};
    testSince = 40.2;
    frame(40.2);
    check(fakeTitle == "Partial Title" && fakeArtist == "Fallback Artist", "fallback per missing field");
    testTags = {L"", L"Tagged Artist"};
    testSince = 40.3;
    frame(40.3);
    check(fakeTitle == "Filename" && fakeArtist == "Tagged Artist", "missing title only uses filename");
    testTags = {};
    testPath = L"Untagged.flac";
    testSince = 40.4;
    frame(40.4);
    check(fakeTitle == "Untagged" && fakeArtist.empty(), "no stale tag for untagged file");
    testPath = L"C:\\test\\CJK.flac";
    testTags = {L"\u82b1\u6708\u613f", L"\u80e1\u590f"};
    testSince = 40.45;
    frame(40.45);
    check(fakeTitle == "hua yue yuan" && fakeArtist == "hu xia", "unrenderable Chinese names use readable romanization in Russian UI");
    check(testTags.title == L"\u82b1\u6708\u613f" && testTags.artist == L"\u80e1\u590f", "raw metadata remains untouched");
    testSince = 40.46;
    testTags = {L"\u30ab\u30bf\u30ab\u30ca", L"\ud55c\uad6d\uc5b4"};
    frame(40.46);
    check(fakeTitle == "katakana" && fakeArtist == "hangug-eo", "Kana and Hangul romanization");
    testSince = 40.47;
    testTags = {L"\u041f\u0440\u0438\u0432\u0435\u0442 \u82b1", L"A \u80e1\u590f B"};
    frame(40.47);
    check(fakeTitle == util::toUtf8(L"\u041f\u0440\u0438\u0432\u0435\u0442 hua") && fakeArtist == "A hu xia B", "mixed Cyrillic and Latin are not romanized");
    testSince = 40.48;
    testPath = L"C:\\test\\\u80e1\u590f - \u82b1\u6708\u613f.flac";
    testTags = {};
    frame(40.48);
    check(fakeTitle == "hua yue yuan" && fakeArtist == "hu xia", "filename fallback follows the same display rules");
    language = kero_display::languageHash("zh-cn");
    frame(43);
    check(fakeTitle == util::toUtf8(L"\u82b1\u6708\u613f") && fakeArtist == util::toUtf8(L"\u80e1\u590f"), "preserve native CJK font and refresh current song on language change");
    language = kero_display::languageHash("unknown");
    frame(46);
    check(fakeTitle == util::toUtf8(L"\u82b1\u6708\u613f"), "unknown locale preserves originals");
    auto absent = [](std::wstring_view) { return std::wstring{}; };
    check(kero_display::fallback(L"\u82b1", kero_display::languageHash("ru"), absent) == L"U+82B1", "missing ICU cannot silently blank a label");
    check(kero_display::fallback(L"\U00020000", kero_display::languageHash("ru"), absent) == L"U+20000", "supplementary Han uses one Unicode scalar");
    check(kero_display::display(L"\u300c\u82b1\u300d", kero_display::languageHash("en")) == L"\"hua\"", "CJK punctuation gets renderable equivalents");
    check(kero_display::display(L"\u041f\u0440\u0438\u0432\u0435\u0442 \u00e9", kero_display::languageHash("ru")) == L"\u041f\u0440\u0438\u0432\u0435\u0442 \u00e9", "unrelated text unchanged");
    testPath.clear();
    frame(46.1);
    check(fakeTitle.empty() && fakeArtist.empty(), "stop clears fields");
    std::cout << passes << " passed, " << fails << " failed\n";
    return fails ? 1 : 0;
}
