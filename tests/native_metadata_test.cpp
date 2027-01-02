// Tagged synthetic files. Read metadata without opening the PCM decoder.
#include "kero_codec.h"
#include "kero_air.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <thread>
using namespace std::chrono_literals;
int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    using namespace kair;
    MediaSystem com;
    const std::filesystem::path dir(argv[1]);
    auto flac = (dir / L"01.flac").wstring(), mp3 = (dir / L"01.mp3").wstring();
    int failures = 0, count = 0;
    auto check = [&](bool ok, const char* message) { ++count; if (!ok) { ++failures; std::cerr << "FAIL " << message << '\n'; } };
    auto f = readTags(flac), m = readTags(mp3);
    check(f.title == L"Test title \u0416" && f.artist == L"Test artist", "FLAC tags use UTF-8");
    check(m.title == L"MP3 title \u0416" && m.artist == L"MP3 artist", "MP3 ID3v2 tags use UTF-16");
    auto empty = readTags((dir / L"Fallback Artist - Filename.flac").wstring());
    check(empty.title.empty() && empty.artist.empty(), "filename is not reported as embedded metadata");
    auto partial = readTags((dir / L"Fallback Artist - Partial.flac").wstring());
    check(partial.title == L"Tagged title" && partial.artist.empty(), "missing individual tag stays empty");
    fast(false); // verify metadata-only operation in economy mode
    program({flac, mp3}, false);
    auto wait = [](auto predicate, int ms) { for (int i=0;i<ms;i+=10) { if (predicate()) return true; std::this_thread::sleep_for(10ms); } return false; };
    check(wait([&]{return inspect().path == flac;}, 1500), "tagged programme starts while inaudible");
    TrackTags tags; double serial = 0;
    auto* path = current(serial, &tags);
    check(path && *path == flac && tags.title == f.title && tags.artist == f.artist && inspect().opens == 0, "on-air snapshot pairs tags and serial without opening decoder");
    check(wait([&]{return inspect().path == mp3;}, 3500), "silent track transition");
    auto prior = serial; path = current(serial, &tags);
    check(path && *path == mp3 && serial != prior && tags.title == m.title && tags.artist == m.artist, "slot metadata changes with identity");
    stop(); path = current(serial, &tags);
    check(!path && tags.title.empty() && tags.artist.empty(), "stop clears stale tags");
    auto chinese = (dir / L"CJK song.flac").wstring();
    program({chinese}, false);
    check(wait([&]{return inspect().path == chinese;}, 1500), "worker prepares CJK track while receiver is off");
    path = current(serial, &tags);
    check(path && *path == chinese && tags.title == L"\u82b1\u6708\u613f" && tags.artist == L"\u80e1\u590f", "worker preserves original CJK metadata");
    check(tags.efigsTitle == L"hua yue yuan" && tags.efigsArtist == L"hu xia" && inspect().opens == 0, "worker attaches romanized fields without opening decoder");
    stop(); path = current(serial, &tags);
    check(!path && tags.efigsTitle.empty() && tags.efigsArtist.empty(), "stop clears stale romanization");
    shutdown(); check(wait([]{return shutdownComplete();}, 1500), "worker shutdown");
    std::cout << count-failures << " metadata checks passed, " << failures << " failed\n";
    return failures ? 1 : 0;
}
