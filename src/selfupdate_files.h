// Kerosene - Install Update's work on files (selfupdate.cpp), apart from the game and the menu so that
// tests/selfupdate_test.cpp can run it on real folders: where a download may come from, the release's SHA-256 list,
// unpacking, the version inside a Kerosene.asi, and putting the new files in place all or nothing.
#pragma once
#include <windows.h>

#include <cstring>
#include <string>
#include <vector>

namespace selfupdate {
inline std::wstring withoutSlash(std::wstring p) {
    while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    return p;
}
inline bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// Everything under `dir` goes (files, then the folders), and `dir` itself. A link to another folder is removed, never
// followed: what it points to stays.
inline void removeTree(const std::wstring& dir) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = f.cFileName;
            if (name == L"." || name == L"..") continue;
            const std::wstring p = dir + L"\\" + name;
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryW(p.c_str());
                else removeTree(p);
            } else {
                SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(p.c_str());
            }
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}
// Every file under `dir`, as paths relative to it. False: there's a link in it (no release has one).
inline bool listFiles(const std::wstring& dir, const std::wstring& rel, std::vector<std::wstring>* out) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((dir + L"\\" + rel + L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return true;
    bool ok = true;
    do {
        const std::wstring name = f.cFileName;
        if (name == L"." || name == L"..") continue;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ok = false;
        else if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ok = listFiles(dir, rel + name + L"\\", out);
        else out->push_back(rel + name);
    } while (ok && FindNextFileW(h, &f));
    FindClose(h);
    return ok;
}
inline void makeDirsFor(const std::wstring& file) {
    for (size_t i = 3; i < file.size(); ++i)
        if (file[i] == L'\\') CreateDirectoryW(file.substr(0, i).c_str(), nullptr);
}

inline bool readFile(const std::wstring& p, std::string* out) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size = {};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < (256ll << 20);
    if (ok) {
        out->resize(size_t(size.QuadPart));
        DWORD got = 0;
        ok = out->empty() || (ReadFile(h, &(*out)[0], DWORD(out->size()), &got, nullptr) && got == out->size());
    }
    CloseHandle(h);
    return ok;
}
inline bool writeBytes(const std::wstring& p, const std::string& data) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0;
    const bool ok = data.empty() || (WriteFile(h, data.data(), DWORD(data.size()), &put, nullptr) && put == data.size());
    CloseHandle(h);
    return ok;
}
inline bool sameFile(const std::wstring& a, const std::wstring& b) {
    std::string x, y;
    return readFile(a, &x) && readFile(b, &y) && x == y;
}

// An https address on GitHub or its file servers, split for net::fetch. False: anything else (a redirect elsewhere).
inline bool splitUrl(const std::string& url, std::string* host, std::string* path) {
    const std::string scheme = "https://";
    if (url.compare(0, scheme.size(), scheme) != 0) return false;
    const size_t slash = url.find('/', scheme.size());
    if (slash == std::string::npos) return false;
    *host = url.substr(scheme.size(), slash - scheme.size());
    *path = url.substr(slash);
    const std::string files = ".githubusercontent.com";
    return *host == "github.com" || *host == "api.github.com" ||
           (host->size() > files.size() && host->compare(host->size() - files.size(), files.size(), files) == 0 &&
            host->find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-.") == std::string::npos);
}

// The release's download address whose file name ends in `suffix` (from its JSON: "browser_download_url":"...").
inline std::string assetUrl(const std::string& json, const std::string& suffix) {
    const std::string key = "\"browser_download_url\"";
    for (size_t at = json.find(key); at != std::string::npos; at = json.find(key, at + key.size())) {
        const size_t colon = json.find(':', at + key.size());
        const size_t q1 = colon == std::string::npos ? colon : json.find('"', colon + 1);
        const size_t q2 = q1 == std::string::npos ? q1 : json.find('"', q1 + 1);
        if (q2 == std::string::npos) break;
        const std::string url = json.substr(q1 + 1, q2 - q1 - 1);
        if (url.size() > suffix.size() && url.compare(url.size() - suffix.size(), suffix.size(), suffix) == 0) return url;
    }
    return {};
}

// `name`'s hash in the release's list ("<64 hex digits>  <file name>" a line), in lower case. "": it isn't in there.
inline std::string hashFor(const std::string& sums, const std::string& name) {
    for (size_t at = 0; at < sums.size();) {
        size_t end = sums.find('\n', at);
        if (end == std::string::npos) end = sums.size();
        std::string line = sums.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() < 66 || line.find_first_not_of("0123456789abcdefABCDEF") != 64) continue;
        const size_t n = line.find_first_not_of(" *", 64);
        if (n == std::string::npos || line.substr(n) != name) continue;
        std::string hex = line.substr(0, 64);
        for (char& c : hex) if (c >= 'A' && c <= 'F') c = char(c - 'A' + 'a');
        return hex;
    }
    return {};
}

// The version a Kerosene.asi says it is (main.cpp's marker, which update.bat reads too). "": it isn't one.
inline std::string asiVersion(const std::string& data) {
    const std::string mark = std::string("KEROSENE-") + "VERSION:";  // in two parts: this file is in Kerosene.asi as well
    const size_t at = data.find(mark);
    if (at == std::string::npos) return {};
    const size_t from = at + mark.size(), end = data.find(':', from);
    return end == std::string::npos || end - from > 40 ? std::string() : data.substr(from, end - from);
}

// Windows' own tar.exe unpacks `name`, a zip in the folder `dir` (a plain ASCII file name), into the empty folder `into`
// right inside `dir` (it refuses paths that lead out of it). False: no tar.exe, or it failed.
// It runs in `into` and is given no full path: tar.exe can't open a folder whose name has letters outside Windows'
// own code page (a Chinese user name on an English Windows).
inline bool unzip(const std::wstring& name, const std::wstring& into) {
    wchar_t sys[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    const std::wstring tar = std::wstring(sys) + L"\\tar.exe";
    if (!exists(tar)) return false;
    std::wstring line = L"\"" + tar + L"\" -xf \"..\\" + name + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(tar.c_str(), &line[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, into.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread);
    const bool done = WaitForSingleObject(pi.hProcess, 120000) == WAIT_OBJECT_0;
    DWORD code = 1;
    if (done) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hProcess);
    return done && code == 0;
}

// The new files put in place, all or nothing. Each one that differs is first written whole beside its target (*.new)
// and the file it replaces is copied to `backup`; only when all of that worked are they renamed into place, in the order
// given (Kerosene.asi last: cut off halfway, the old one still loads). If one can't be, those already in place go back.
// Where the loader of the larp zip (its bin\xinput1_4.dll) may be for this copy: in bin\ beside the mods folder (larp),
// beside the mods folder (Vodka) or beside the game's program (MiniXS, whose mods folder is elsewhere).
inline std::vector<std::wstring> loaderPlaces(const std::wstring& mods, const std::wstring& exeDir) {
    std::vector<std::wstring> out;
    const size_t cut = mods.find_last_of(L'\\');
    if (cut != std::wstring::npos) {
        out.push_back(mods.substr(0, cut) + L"\\bin\\xinput1_4.dll");
        out.push_back(mods.substr(0, cut) + L"\\xinput1_4.dll");
    }
    if (!exeDir.empty()) out.push_back(exeDir + L"\\xinput1_4.dll");
    return out;
}
// One of those is there and isn't the release's.
inline bool loaderChanged(const std::wstring& shipped, const std::vector<std::wstring>& places) {
    for (const std::wstring& p : places) if (exists(p) && !sameFile(shipped, p)) return true;
    return false;
}

// The update window's sign: a named event it inherits and nobody else keeps, so the name is there exactly as long as
// the window is, also for the Kerosene a plugin reload starts.
inline bool signUp(const std::wstring& name) {
    HANDLE h = OpenEventW(SYNCHRONIZE, FALSE, name.c_str());
    if (h) CloseHandle(h);
    return h != nullptr;
}
// Starts `line` with `sign` as the only handle it inherits.
inline bool startWithSign(const std::wstring& exe, std::wstring line, std::wstring* env, const std::wstring& dir, WORD show, HANDLE sign) {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> buf(size);
    const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buf.data());
    if (!size || !InitializeProcThreadAttributeList(list, 1, 0, &size)) return false;
    STARTUPINFOEXW si = {};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
    si.StartupInfo.wShowWindow = show;
    si.lpAttributeList = list;
    PROCESS_INFORMATION pi = {};
    const bool ok = UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &sign, sizeof sign, nullptr, nullptr) &&
                    CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, TRUE,
                                   CREATE_NEW_CONSOLE | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                   env ? &(*env)[0] : nullptr, dir.c_str(), &si.StartupInfo, &pi) != FALSE;
    DeleteProcThreadAttributeList(list);
    if (!ok) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

struct Job { std::wstring from, to; };
struct Placed {
    bool ok = false;        // every file is in place
    bool restored = true;   // not ok: everything is as it was before
    int changed = 0;        // files replaced or added
    std::wstring failed;    // the first file that couldn't be written, saved or replaced
};
inline Placed placeAll(const std::vector<Job>& all, const std::wstring& root, const std::wstring& backup) {
    Placed r;
    struct Item { std::wstring from, to, fresh, keep; bool had; };
    std::vector<Item> items;
    for (const Job& j : all) {
        const bool had = exists(j.to);
        if (had && sameFile(j.from, j.to)) continue;
        items.push_back({j.from, j.to, j.to + L".new", backup + j.to.substr(root.size()), had});
    }
    const auto dropFresh = [&] { for (const Item& i : items) DeleteFileW(i.fresh.c_str()); };
    for (const Item& i : items) {
        makeDirsFor(i.to);
        bool ok = CopyFileW(i.from.c_str(), i.fresh.c_str(), FALSE) && sameFile(i.from, i.fresh);
        if (ok && i.had) {
            makeDirsFor(i.keep);
            ok = CopyFileW(i.to.c_str(), i.keep.c_str(), FALSE) && sameFile(i.to, i.keep);
        }
        if (!ok) {
            r.failed = i.to;
            dropFresh();
            return r;
        }
    }
    size_t done = 0;
    for (; done < items.size(); ++done)
        if (!MoveFileExW(items[done].fresh.c_str(), items[done].to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) break;
    if (done == items.size()) {
        r.ok = true;
        r.changed = int(items.size());
        return r;
    }
    r.failed = items[done].to;
    dropFresh();
    while (done-- > 0) {
        const Item& i = items[done];
        const bool back = i.had ? CopyFileW(i.keep.c_str(), i.fresh.c_str(), FALSE) && MoveFileExW(i.fresh.c_str(), i.to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                                : DeleteFileW(i.to.c_str()) != 0;
        if (!back) r.restored = false;
    }
    dropFresh();
    return r;
}
}  // namespace selfupdate
