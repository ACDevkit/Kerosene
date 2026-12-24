// Kerosene - Install Update's file work (src/selfupdate_files.h) on real folders, with no game and no network.
//   cl /nologo /std:c++17 /EHsc /utf-8 /W4 /DUNICODE /D_UNICODE tests\selfupdate_test.cpp /Fe:build\selfupdate_test.exe
//   build\selfupdate_test.exe <an empty folder to work in>
#include "../src/selfupdate_files.h"

#include <cstdio>

using namespace selfupdate;
static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    ++(ok ? g_pass : g_fail);
}
static std::string text(const std::wstring& p) {
    std::string s;
    return readFile(p, &s) ? s : "<none>";
}
static void put(const std::wstring& p, const std::string& s) {
    makeDirsFor(p);
    if (!writeBytes(p, s)) printf("(couldn't write a test file)\n");
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 2;
    // Turkish letters, a space and Chinese in the path.
    const std::wstring root = withoutSlash(argv[1]) + L"\\\u015E\u0131k O\u011Fuz \u6E38\u620F";
    removeTree(root);
    const std::wstring mods = root + L"\\mods", src = root + L"\\new", bak = root + L"\\Kerosene-backup\\before-v9\\mods";
    std::vector<Job> jobs = {{src + L"\\a.txt", mods + L"\\Kerosene\\a.txt"}, {src + L"\\b.txt", mods + L"\\Kerosene\\sub\\b.txt"},
                             {src + L"\\same.txt", mods + L"\\Kerosene\\same.txt"}, {src + L"\\k.asi", mods + L"\\Kerosene.asi"}};
    const auto reset = [&] {
        removeTree(root);
        put(src + L"\\a.txt", "a new"); put(src + L"\\b.txt", "b new"); put(src + L"\\same.txt", "same"); put(src + L"\\k.asi", "asi new");
        put(mods + L"\\Kerosene\\a.txt", "a old"); put(mods + L"\\Kerosene\\same.txt", "same"); put(mods + L"\\Kerosene.asi", "asi old");
        put(mods + L"\\Kerosene\\settings.ini", "mine");
    };
    const auto untouched = [&] {
        return text(mods + L"\\Kerosene\\a.txt") == "a old" && !exists(mods + L"\\Kerosene\\sub\\b.txt") && text(mods + L"\\Kerosene.asi") == "asi old" &&
               text(mods + L"\\Kerosene\\settings.ini") == "mine";
    };
    const auto noLeftovers = [&] {
        std::vector<std::wstring> all;
        listFiles(mods, L"", &all);
        for (const std::wstring& f : all) if (f.size() > 4 && f.compare(f.size() - 4, 4, L".new") == 0) return false;
        return true;
    };

    reset();
    Placed p = placeAll(jobs, mods, bak);
    check(p.ok && p.changed == 3, "an install: the three files that differ are put in place");
    check(text(mods + L"\\Kerosene\\a.txt") == "a new" && text(mods + L"\\Kerosene\\sub\\b.txt") == "b new" && text(mods + L"\\Kerosene.asi") == "asi new", "with the new contents, in a folder with Turkish and Chinese letters");
    check(text(bak + L"\\Kerosene\\a.txt") == "a old" && text(bak + L"\\Kerosene.asi") == "asi old" && !exists(bak + L"\\Kerosene\\same.txt"), "the replaced files are in Kerosene-backup");
    check(text(mods + L"\\Kerosene\\settings.ini") == "mine" && noLeftovers(), "your own files stay and nothing is left over");
    p = placeAll(jobs, mods, bak);
    check(p.ok && p.changed == 0 && text(bak + L"\\Kerosene.asi") == "asi old", "again: nothing to do, and the backup keeps the old files");

    reset();
    HANDLE h = CreateFileW((mods + L"\\Kerosene.asi").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    p = placeAll(jobs, mods, bak);
    CloseHandle(h);
    check(!p.ok && p.restored && p.failed == mods + L"\\Kerosene.asi", "Kerosene.asi is held open: the install fails and says which file");
    check(untouched() && noLeftovers(), "and the files already replaced went back, the added one is gone");

    reset();
    put(root + L"\\Kerosene-backup", "a file where the backup folder should be");
    p = placeAll(jobs, mods, bak);
    check(!p.ok && p.restored && untouched() && noLeftovers(), "no backup can be written: nothing is replaced");

    reset();
    DeleteFileW((src + L"\\b.txt").c_str());
    p = placeAll(jobs, mods, bak);
    check(!p.ok && untouched() && noLeftovers(), "a new file is missing: nothing is replaced");

    // The zip.
    const std::wstring out = root + L"\\out";
    CreateDirectoryW(out.c_str(), nullptr);
    put(root + L"\\bad.zip", std::string("PK\x03\x04 cut off", 12));
    check(!unzip(L"bad.zip", out), "a cut-off zip doesn't unpack");
    if (argc > 2) {
        CopyFileW(argv[2], (root + L"\\good.zip").c_str(), FALSE);
        check(unzip(L"good.zip", out), "a real zip unpacks into that folder");
        std::vector<std::wstring> files;
        check(listFiles(out, L"", &files) && !files.empty(), "and its files are listed");
    }
    if (argc > 3) {
        const std::wstring in = root + L"\\slip";
        CreateDirectoryW(in.c_str(), nullptr);
        CopyFileW(argv[3], (root + L"\\slip.zip").c_str(), FALSE);
        unzip(L"slip.zip", in);
        check(!exists(root + L"\\escaped.txt"), "a zip with ..\\escaped.txt in it writes nothing outside the folder");
    }

    // The larp zip's loader, in each layout.
    const std::wstring shipped = src + L"\\xinput1_4.dll", prog = root + L"\\program";
    put(shipped, "loader new");
    check(!loaderChanged(shipped, loaderPlaces(mods, prog)), "no loader anywhere (SHADDER): nothing to compare");
    for (const std::wstring& at : {root + L"\\bin\\xinput1_4.dll", root + L"\\xinput1_4.dll", prog + L"\\xinput1_4.dll"}) {
        put(at, "loader old");
        const bool old = loaderChanged(shipped, loaderPlaces(mods, prog));
        put(at, "loader new");
        check(old && !loaderChanged(shipped, loaderPlaces(mods, prog)), "larp's, Vodka's, MiniXS's place: an older loader is seen, the same one isn't");
    }

    // The update window's sign.
    const std::wstring name = L"Local\\KeroseneSelfupdateTest-" + std::to_wstring(GetCurrentProcessId());
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE sign = CreateEventW(&sa, TRUE, FALSE, name.c_str());
    wchar_t sys[MAX_PATH] = {};
    GetSystemDirectoryW(sys, MAX_PATH);
    const std::wstring ping = std::wstring(sys) + L"\\ping.exe";
    const bool started = startWithSign(ping, L"ping -n 3 127.0.0.1", nullptr, root, SW_HIDE, sign);
    CloseHandle(sign);
    check(started && signUp(name), "the window runs: its sign is up, though nobody here holds it");
    for (int i = 0; i < 100 && signUp(name); ++i) Sleep(100);
    check(!signUp(name), "it closed: the sign is gone");

    // Addresses, the SHA-256 list, the version.
    std::string host, path;
    check(splitUrl("https://github.com/a/b", &host, &path) && host == "github.com" && path == "/a/b", "github.com is taken");
    check(splitUrl("https://release-assets.githubusercontent.com/x?y=1", &host, &path), "GitHub's file servers are taken");
    check(!splitUrl("http://github.com/a", &host, &path) && !splitUrl("https://github.com.evil.example/a", &host, &path) &&
              !splitUrl("https://evilgithubusercontent.com/a", &host, &path) && !splitUrl("https://me@evil.example/.githubusercontent.com", &host, &path) &&
              !splitUrl("https://github.com:444/a", &host, &path) && !splitUrl("https://evil.example:1@x.githubusercontent.com/a", &host, &path),
          "http, other hosts, ports and user names aren't");
    const std::string hex(64, 'A');
    check(hashFor(hex + "  Kerosene-1-larp.zip\r\n", "Kerosene-1-larp.zip") == std::string(64, 'a'), "the list's hash for the zip");
    check(hashFor(hex + "  Kerosene-1-larp.zip.txt\n", "Kerosene-1-larp.zip").empty() && hashFor("<html>", "x").empty() &&
              hashFor("abc  Kerosene-1-larp.zip\n", "Kerosene-1-larp.zip").empty(), "no hash for another name, a page or a short line");
    check(asiVersion(std::string("xx\0KEROSENE-", 12) + "VERSION:0.14.2-alpha:yy") == "0.14.2-alpha" && asiVersion("nothing").empty(), "the version inside a Kerosene.asi");
    const std::string json = "{\"assets\":[{\"browser_download_url\":\"https://github.com/r/Kerosene-1-larp.zip\"}]}";
    check(assetUrl(json, "/Kerosene-1-larp.zip") == "https://github.com/r/Kerosene-1-larp.zip" && assetUrl(json, "/none.zip").empty(), "the release's address for a file");

    removeTree(root);
    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
