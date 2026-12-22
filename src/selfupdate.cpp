// Kerosene - Install Update (Settings > Advanced): the newer release, installed while the game runs.
//
// Only when you press the row, and only when the update check (updates.cpp) found a newer release. A background thread:
//   1. asks GitHub for that release's files (api.github.com/repos/ACDevkit/Kerosene/releases/tags/<tag>);
//   2. downloads the zip for this layer (larp's for larp and its forks, Vodka and SHADDER, VIctory / darner's otherwise)
//      and the release's SHA-256 list through net::fetch (HTTPS, GitHub's own servers only), and checks the zip against
//      the list: a zip that doesn't match, or is cut off, installs nothing;
//   3. unpacks it with Windows' own tar.exe (Windows 10 1803 and newer, as update.bat's curl.exe) into
//      %LOCALAPPDATA%\Kerosene\update\live, and checks that its Kerosene.asi is the version the release says;
//   4. compares the release's ViceHook (mods\ViceHook.dll, and larp's bin\xinput1_4.dll) with the one running: those are
//      locked while the game runs, so a release that changes them is left to its own update.bat, started minimized to
//      run once the game closes (the paths go to its script in the environment, so a folder name in any language works);
//   5. otherwise puts the zip's mods\Kerosene\ files and then Kerosene.asi over this copy (ViceHook runs a plugin from
//      a copy of it, so Kerosene.asi can be replaced): all of them or none (selfupdate_files.h). What they replace is
//      saved first in Kerosene-backup\before-<new version>\, beside the mods folder, where install.bat keeps its own.
//      A file that can't be replaced now (something has it open) puts everything back, and update.bat does it after the
//      game. Your settings, outfits and bookmarks aren't in the zip: they stay.
// Then, on the UI fiber, a notification says what was installed and ViceHook reloads the plugins three seconds later
// (requestPluginReload, ViceHook 0.3.3), so the new Kerosene starts in place. An older ViceHook can't: then it asks
// you to press its reload key. The thread never touches the game or the menu (its answer is an atomic and a few strings
// the UI reads after it), holds a reference to Kerosene's module until it ends, and writes only under the folders
// above and the mods folder. One install runs at a time, also across a plugin reload or in two games (a named mutex).
#include "kerosene.h"
#include "workshop.h"

#include <atomic>
#include <cstring>
#include <vector>

#if defined(_WIN32) && defined(_MSC_VER)
#include "selfupdate_files.h"
#endif

namespace updates {
namespace {
enum class Step { Idle, Busy, Installed, AfterExit, Failed };
std::atomic<int> g_step{int(Step::Idle)};
std::string g_tag;        // the release being installed (the UI writes it before the thread starts)
std::string g_flavor;     // "larp" or "victory-darner"
std::string g_note;       // the thread's answer: why it failed, or what it installed (read after g_step changes)
std::string g_log;        // for ViceHook.log, written by the UI fiber
int g_files = 0;          // files the release changed
bool g_reported = false;
bool g_queued = false;    // update.bat waits for the game to close
double g_nextLook = 0;    // the next look whether its window is still there
double g_reloadAt = -1.0;

#if defined(_WIN32) && defined(_MSC_VER)
std::wstring localDir() {
    wchar_t local[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    const std::wstring dir = std::wstring(local) + L"\\Kerosene";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
using namespace selfupdate;

// One file from GitHub, its redirects followed to GitHub's own servers (net::fetch never follows them itself). saveTo
// empty: into a->body. False: no answer, not a 200, more than `limit` bytes, cut off, or sent somewhere else.
bool download(std::string url, uint64_t limit, const std::wstring& saveTo, net::Answer* a) {
    for (int hop = 0; hop < 6; ++hop) {
        std::string host, path;
        if (!splitUrl(url, &host, &path)) {
            a->error = "not one of GitHub's servers";
            return false;
        }
        net::Request r;
        r.host = util::toWide(host);
        r.path = util::toWide(path);
        r.maxBytes = limit;
        r.saveTo = saveTo;
        r.purpose = "Install Update";
        r.readTimeoutMs = 30000;
        if (host == "api.github.com") r.accept = "application/vnd.github+json";
        if (!net::fetch(r, a)) return false;
        if (a->status == 200) return true;
        if (a->status < 300 || a->status >= 400 || a->location.empty()) {
            a->error = util::fmt("status %d", a->status);
            return false;
        }
        url = a->location;
    }
    a->error = "too many redirects";
    return false;
}

// The ViceHook files the game is running with, beside the ones in the release: any that differ means a restart.
std::string vicehookChanged(const std::wstring& unpacked, const std::wstring& mods) {
    std::string changed;
    wchar_t vh[MAX_PATH] = {};
    HMODULE m = GetModuleHandleW(L"ViceHook.dll");
    const std::wstring running = m && GetModuleFileNameW(m, vh, MAX_PATH) ? std::wstring(vh) : mods + L"\\ViceHook.dll";
    const std::wstring shipped = unpacked + L"\\mods\\ViceHook.dll";
    if (exists(shipped) && !sameFile(shipped, running)) changed = "ViceHook.dll";
    const std::wstring loader = unpacked + L"\\bin\\xinput1_4.dll";
    wchar_t exe[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring exeDir = n && n < MAX_PATH ? std::wstring(exe) : std::wstring();
    exeDir.resize(exeDir.empty() ? 0 : exeDir.find_last_of(L'\\'));
    if (exists(loader) && loaderChanged(loader, loaderPlaces(mods, exeDir))) changed += changed.empty() ? "xinput1_4.dll" : ", xinput1_4.dll";
    return changed;
}

// The name of the update window's sign (selfupdate_files.h) for this game process.
std::wstring signName() { return util::toWide(util::fmt("Local\\KeroseneUpdateWindow-%lu", GetCurrentProcessId())); }

// The release's own update.bat for this copy, in its own minimized window, once this game process has ended.
bool runAfterExit(const std::wstring& bat, const std::wstring& mods, std::string* why) {
    const std::wstring dir = localDir();
    if (dir.empty()) { *why = "LOCALAPPDATA isn't set"; return false; }
    const std::wstring script = dir + L"\\update-after-game.cmd";
    // ASCII only: the paths come in the environment (KEROSENE_AFTER_*), not in the file, which cmd reads in the OEM code page.
    const std::string text =
        "@echo off\r\n"
        "rem Kerosene's Install Update (Settings > Advanced): waits for the game to close, then runs update.bat for this copy.\r\n"
        "rem Kerosene writes it again each time it's used. Close this window to cancel.\r\n"
        "title Kerosene update\r\n"
        "echo.\r\n"
        "echo  Kerosene %KEROSENE_AFTER_TAG% has files that can't be replaced while the game runs.\r\n"
        "echo  It will be installed as soon as you close the game. Close this window to cancel.\r\n"
        ":wait\r\n"
        "%KEROSENE_AFTER_SYS%\\tasklist.exe /nh /fi \"PID eq %KEROSENE_AFTER_PID%\" 2>nul | %KEROSENE_AFTER_SYS%\\find.exe \" %KEROSENE_AFTER_PID% \" >nul || goto run\r\n"
        "%KEROSENE_AFTER_SYS%\\timeout.exe /t 2 /nobreak >nul\r\n"
        "goto wait\r\n"
        ":run\r\n"
        "echo  The game has closed: starting update.bat...\r\n"
        "\"%KEROSENE_AFTER_BAT%\" /y \"%KEROSENE_AFTER_MODS%\"\r\n";  // /y: you said yes in the menu. No call: it'd expand a % in the path again
    if (!writeBytes(script, text)) { *why = "couldn't write its script in AppData\\Local\\Kerosene"; return false; }
    std::wstring env;  // ours, plus the five values (Unicode, so any folder name survives)
    if (wchar_t* block = GetEnvironmentStringsW()) {
        for (const wchar_t* e = block; *e; e += wcslen(e) + 1)
            if (_wcsnicmp(e, L"KEROSENE_AFTER_", 15) != 0) env.append(e).push_back(L'\0');
        FreeEnvironmentStringsW(block);
    }
    const auto add = [&env](const wchar_t* k, const std::wstring& v) { env.append(k).append(L"=").append(v).push_back(L'\0'); };
    add(L"KEROSENE_AFTER_PID", std::to_wstring(GetCurrentProcessId()));
    add(L"KEROSENE_AFTER_BAT", bat);
    add(L"KEROSENE_AFTER_MODS", mods);
    add(L"KEROSENE_AFTER_TAG", util::toWide(g_tag));
    wchar_t sys[MAX_PATH] = {};
    const UINT sn = GetSystemDirectoryW(sys, MAX_PATH);
    // Windows' own tools by path: with Git's or MSYS2's folder first on PATH, "find" is another program and the wait
    // would end at once, with the game still running.
    add(L"KEROSENE_AFTER_SYS", sn && sn < MAX_PATH ? std::wstring(sys) : std::wstring(L"C:\\Windows\\System32"));
    env.push_back(L'\0');
    const std::wstring cmd = sn && sn < MAX_PATH ? std::wstring(sys) + L"\\cmd.exe" : std::wstring(L"cmd.exe");
    std::wstring line = L"\"" + cmd + L"\" /d /c \"\"" + script + L"\"\"";
    SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
    HANDLE sign = CreateEventW(&sa, TRUE, FALSE, signName().c_str());
    if (sign && GetLastError() == ERROR_ALREADY_EXISTS) {  // a window waits already: one is enough
        CloseHandle(sign);
        return true;
    }
    // minimized, never taking the focus from the game
    const bool ok = sign && startWithSign(cmd, line, &env, dir, SW_SHOWMINNOACTIVE, sign);
    if (sign) CloseHandle(sign);  // the window's own from here on
    if (!ok) {
        *why = "the update window didn't start";
        return false;
    }
    return true;
}

HMODULE g_self = nullptr;

// update.bat, once the game has closed.
Step afterExit(const std::wstring& mods) {
    const std::wstring bat = util::dataDir() + L"update.bat";
    if (!exists(bat)) {
        g_note = "this release can't be installed while the game runs, and there's no update.bat in the Kerosene folder";
        return Step::Failed;
    }
    std::string why;
    if (!runAfterExit(bat, mods, &why)) { g_note = why; return Step::Failed; }
    return Step::AfterExit;
}

Step work() {
    const std::wstring mods = withoutSlash(util::moduleDir());
    const std::wstring base = localDir();
    if (base.empty() || mods.empty()) { g_note = "LOCALAPPDATA isn't set"; return Step::Failed; }
    const std::wstring live = base + L"\\update";
    CreateDirectoryW(live.c_str(), nullptr);
    const std::wstring dir = live + L"\\live";
    removeTree(dir);
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring unpacked = dir + L"\\files";
    CreateDirectoryW(unpacked.c_str(), nullptr);
    struct Clean { std::wstring d; ~Clean() { removeTree(d); } } clean{dir};

    net::Answer a;
    if (!download("https://api.github.com/repos/ACDevkit/Kerosene/releases/tags/" + g_tag, 1 << 20, L"", &a)) {
        g_note = "GitHub didn't answer";
        g_log = "the release: " + a.error;
        return Step::Failed;
    }
    const std::string json = a.body;
    std::string ver = g_tag;
    if (!ver.empty() && (ver[0] == 'v' || ver[0] == 'V')) ver.erase(0, 1);
    const std::string zipName = "Kerosene-" + ver + "-" + g_flavor + ".zip";
    const std::string zipUrl = assetUrl(json, "/" + zipName), sumsUrl = assetUrl(json, "/Kerosene-" + ver + "-SHA256SUMS.txt");
    if (zipUrl.empty() || sumsUrl.empty()) {
        g_note = "the release's files aren't all there yet: try again later";
        g_log = "the release has no " + zipName + " or no SHA-256 list";
        return Step::Failed;
    }
    if (!download(sumsUrl, 64 * 1024, L"", &a)) {
        g_note = "the SHA-256 list didn't download";
        g_log = "the SHA-256 list: " + a.error;
        return Step::Failed;
    }
    const std::string want = hashFor(a.body, zipName);
    const std::wstring zipPath = dir + L"\\" + util::toWide(zipName);
    if (!download(zipUrl, 128u << 20, zipPath, &a)) {
        g_note = "the zip didn't download";
        g_log = zipName + ": " + a.error;
        return Step::Failed;
    }
    // The file on the disk is what's checked: it's what tar.exe opens.
    uint8_t digest[32] = {};
    const std::string got = wcrypto::sha256File(zipPath, digest, nullptr) ? wcrypto::hex(digest, 32) : std::string();
    if (want.empty() || got != want) {
        g_note = "the download doesn't match the release's SHA-256 list: nothing was installed";
        g_log = util::fmt("%s: SHA-256 %s, the list says %s", zipName.c_str(), got.c_str(), want.empty() ? "nothing" : want.c_str());
        return Step::Failed;
    }
    if (!unzip(util::toWide(zipName), unpacked)) { g_note = "the zip couldn't be unpacked (Windows' tar.exe)"; return Step::Failed; }
    std::string asi;
    if (!readFile(unpacked + L"\\mods\\Kerosene.asi", &asi)) { g_note = "the zip has no mods\\Kerosene.asi"; return Step::Failed; }
    std::vector<std::wstring> files;
    // Every release has its ViceHook, and larp's zip the loader too (release.bat): without them it can't be compared.
    if (!exists(unpacked + L"\\mods\\ViceHook.dll") || (g_flavor == "larp" && !exists(unpacked + L"\\bin\\xinput1_4.dll"))) {
        g_note = "the zip isn't that release: nothing was installed";
        g_log = zipName + " has no ViceHook.dll or no loader";
        return Step::Failed;
    }
    if (asiVersion(asi) != ver || !listFiles(unpacked + L"\\mods\\Kerosene", L"", &files) || files.empty()) {
        g_note = "the zip isn't that release: nothing was installed";
        g_log = util::fmt("%s: its Kerosene.asi says it's %s, with %d file(s) in mods\\Kerosene", zipName.c_str(),
                          asiVersion(asi).empty() ? "no version" : asiVersion(asi).c_str(), int(files.size()));
        return Step::Failed;
    }

    const std::string vh = vicehookChanged(unpacked, mods);
    if (!vh.empty()) {
        g_log = "the release changes " + vh + ": update.bat installs it once the game closes";
        return afterExit(mods);
    }

    // version.txt, as install.bat writes it: which version this is, for you to read.
    if (writeBytes(unpacked + L"\\mods\\Kerosene\\version.txt", ver + "\r\n")) files.push_back(L"version.txt");
    std::vector<Job> jobs;
    for (const std::wstring& f : files) jobs.push_back({unpacked + L"\\mods\\Kerosene\\" + f, mods + L"\\Kerosene\\" + f});
    jobs.push_back({unpacked + L"\\mods\\Kerosene.asi", mods + L"\\Kerosene.asi"});
    const size_t cut = mods.find_last_of(L'\\');
    if (cut == std::wstring::npos) { g_note = "a file couldn't be replaced: everything is as it was"; return Step::Failed; }
    const std::wstring backup = mods.substr(0, cut) + L"\\Kerosene-backup\\before-" + util::toWide(g_tag) + mods.substr(cut);
    const Placed p = placeAll(jobs, mods, backup);
    if (p.ok) {
        g_files = p.changed;
        g_log = util::fmt("%d file(s) replaced from %s; the old ones are in %s", p.changed, zipName.c_str(), util::toUtf8(backup).c_str());
        return Step::Installed;
    }
    g_log = util::fmt("couldn't replace %s; %s", util::toUtf8(p.failed.substr(mods.size() + 1)).c_str(),
                      p.restored ? "everything is as it was" : ("not every file could be put back: they are in " + util::toUtf8(backup)).c_str());
    return afterExit(mods);
}

DWORD WINAPI worker(void*) {
    Step s = Step::Failed;
    // One install at a time: a plugin reload starts a fresh Kerosene while this thread may still be at it, and a second
    // game would use the same folders.
    HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\KeroseneInstallUpdate");
    const DWORD got = one ? WaitForSingleObject(one, 0) : WAIT_FAILED;
    if (got == WAIT_OBJECT_0 || got == WAIT_ABANDONED) {
        s = work();
        ReleaseMutex(one);
    } else {
        g_note = "it's already downloading";
    }
    if (one) CloseHandle(one);
    g_step.store(int(s), std::memory_order_release);
    FreeLibraryAndExitThread(g_self, 0);  // the reference install() took
}

bool start() {
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&worker), &g_self)) return false;
    HANDLE t = CreateThread(nullptr, 256 * 1024, worker, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!t) {
        FreeLibrary(g_self);
        return false;
    }
    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(t);
    return true;
}
bool windowOpen() { return signUp(signName()); }
#else
bool windowOpen() { return false; }
bool start() {
    g_note = "Windows only";
    g_step.store(int(Step::Failed));
    return true;
}
#endif
}  // namespace

bool install(std::string* why) {
    std::string w;
    if (!why) why = &w;
    const int step = g_step.load();
    if (step == int(Step::Busy)) { *why = "it's already downloading"; return false; }
    if (step == int(Step::Installed)) { *why = "it's installed: reloading"; return false; }
    if (step == int(Step::AfterExit) || windowOpen()) { *why = "it's already waiting for the game to close"; return false; }
    if (wine::detected()) { *why = "on Linux, run update.sh in the Kerosene folder"; return false; }
    if (state() != State::Outdated) {
        *why = state() == State::UpToDate ? "this is the latest release" : "no newer release is known yet (Latest Release checks)";
        return false;
    }
    g_tag = latestText();
    // It goes into addresses and folder names: a version's own characters only.
    if (g_tag.empty() || g_tag.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos) {
        *why = "the download couldn't start";
        return false;
    }
    const ui::Layer l = ui::layer();
    g_flavor = l == ui::Layer::Larp || l == ui::Layer::Vodka || l == ui::Layer::Shadder ? "larp" : "victory-darner";
    g_note.clear();
    g_log.clear();
    g_files = 0;
    g_reported = false;
    g_step.store(int(Step::Busy));
    if (!start()) {
        g_step.store(int(Step::Idle));
        *why = "the download couldn't start";
        return false;
    }
    util::log("updates: Install Update: downloading %s (%s zip)", g_tag.c_str(), g_flavor.c_str());
    return true;
}

std::string installStatus() {
    switch (Step(g_step.load())) {
        case Step::Busy: return i18n::tr("downloading...");
        case Step::Installed: return i18n::tr("installed");
        case Step::AfterExit: return i18n::tr("after the game closes");
        case Step::Failed: return i18n::tr("failed");
        default: return {};
    }
}

void installTick(double now) {
    const Step s = Step(g_step.load(std::memory_order_acquire));
    if (!g_reported && (s == Step::Installed || s == Step::AfterExit || s == Step::Failed)) {
        g_reported = true;
        if (!g_log.empty()) util::log("updates: Install Update: %s", g_log.c_str());
        if (s == Step::Failed) {
            util::log("updates: Install Update failed: %s", g_note.c_str());
            util::notify(i18n::tr("Kerosene %s wasn't installed: %s").c_str(), g_tag.c_str(), i18n::tr(g_note).c_str());
        } else if (s == Step::AfterExit) {
            g_queued = true;
            g_nextLook = now + 1.0;
            util::notify(i18n::tr("Kerosene %s can't be installed while the game runs: it will be when you close it (see the Kerosene update window)").c_str(),
                         g_tag.c_str());
        } else if (ui::vhReloadable()) {
            g_reloadAt = now + 3.0;
            util::notify(i18n::tr("Kerosene %s installed (%d files; the old ones are in Kerosene-backup): reloading in 3 seconds").c_str(),
                         g_tag.c_str(), g_files);
        } else {
            util::notify(i18n::tr("Kerosene %s installed (%d files; the old ones are in Kerosene-backup): press ViceHook's reload key (Insert) to load it").c_str(),
                         g_tag.c_str(), g_files);
        }
    }
    if (now >= g_nextLook && s != Step::Busy) {
        g_nextLook = now + 1.0;
        const bool open = windowOpen();
        if (g_queued && !open) {  // closed while the game still runs: cancelled, so the row can start it again
            g_queued = false;
            g_step.store(int(Step::Idle));
            util::log("updates: Install Update: the update window was closed, nothing will be installed");
        } else if (!g_queued && open && (s == Step::Idle || s == Step::Failed)) {  // started before a plugin reload
            g_queued = g_reported = true;
            g_step.store(int(Step::AfterExit));
        }
    }
    if (g_reloadAt > 0 && now >= g_reloadAt && !workshop::working()) {  // a reload would cut a Workshop install short
        g_reloadAt = -1.0;
        util::log("updates: Install Update: reloading the plugins for %s", g_tag.c_str());
        ui::vhReload();
    }
}
}  // namespace updates
