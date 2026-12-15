// Kerosene - Linux: Wine, Proton and Gamescope (0.12.1).
//
// Kerosene runs under Wine and Proton just as it does on Windows: the same Kerosene.asi and ViceHook.dll, loaded by the
// same layers. This file only notices Wine and helps where Linux differs; on Windows ntdll has no wine_get_version, so
// nothing here does anything there.
//  - One log line with what a Linux bug report needs: Wine's version, the host, the session (X11 or Wayland), the
//    desktop, Gamescope, Proton's Wayland driver (#22, #38, #87).
//  - Gamescope (Steam Deck's game mode, a gamescope session): Wine's X11 driver keeps the keyboard from the game when it
//    asks the window manager for focus, so the menu never sees a key (#38, To0wnn). With UseTakeFocus=N (Wine's
//    HKCU\Software\Wine\X11 Driver) it doesn't. Set once, only when it isn't set at all (yours is left alone), and the
//    player is told to restart once: Wine reads it when the game starts.
//  - Gamescope keeps showing the overlay's last picture when ViceHook hides its window (nothing left to draw): the menu
//    or a notification seems to stay on screen (#38). A pixel with an alpha of 1 (not visible) for a moment after
//    Kerosene's last drawing and its last notification lets Gamescope show the empty overlay first.
//  - Wayland without Proton's Wayland driver: the menu can be black, invisible or flicker (#22, #87). One tip, once.
//  - Wine's X11 driver (native X11, XWayland, Gamescope): ViceHook creates its overlay unowned to avoid Windows DWM's
//    hung-window grey-out (#47), so Wine sets _NET_WM_STATE_ABOVE without WM_TRANSIENT_FOR. Under EWMH stacking, a
//    focused borderless-fullscreen game window (_NET_WM_STATE_FULLSCREEN) covers unowned above-windows, hiding the
//    overlay. Setting the overlay's owner (GWLP_HWNDPARENT) to the game window restores WM_TRANSIENT_FOR; DWM doesn't
//    exist under Wine.
#include "kerosene.h"

#include <cstdio>
#include <cstring>
#include <cwchar>

#pragma comment(lib, "advapi32.lib")

namespace wine {
namespace {
bool g_checked = false, g_wine = false, g_gamescope = false, g_wayland = false, g_waylandDriver = false;
char g_version[64] = "";
std::string g_host;
double g_lastDraw = -1e9, g_lastToast = -1e9;
HWND g_ownerOv = nullptr, g_owner = nullptr;
HWND g_lastOwnerTryOv = nullptr, g_lastOwnerTryTarget = nullptr;
double g_lastOwnerScan = -1e9, g_lastOwnerTryAt = -1e9;
// ViceHook shows a notification for 4.5 s and fades it for 0.4 s (overlay.cpp kToastMs, kFadeMs); then Gamescope needs
// a frame or two of the empty overlay.
constexpr double kLinger = 0.4, kToastLinger = 4.5 + 0.4 + 0.4;

std::string env(const char* name) {
    char b[1024];
    const DWORD n = GetEnvironmentVariableA(name, b, sizeof(b));
    return n > 0 && n < sizeof(b) ? std::string(b, n) : std::string();
}

void check() {
    if (g_checked) return;
    g_checked = true;
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    if (!nt) return;
    using VersionFn = const char*(__cdecl*)();
    auto version = reinterpret_cast<VersionFn>(reinterpret_cast<void*>(GetProcAddress(nt, "wine_get_version")));
    if (!version) return;
    g_wine = true;
    if (const char* v = version()) snprintf(g_version, sizeof(g_version), "%s", v);
    using HostFn = void(__cdecl*)(const char**, const char**);
    if (auto host = reinterpret_cast<HostFn>(reinterpret_cast<void*>(GetProcAddress(nt, "wine_get_host_version")))) {
        const char* sys = nullptr;
        const char* rel = nullptr;
        host(&sys, &rel);
        g_host = std::string(sys ? sys : "?") + (rel ? std::string(" ") + rel : std::string());
    }
    g_gamescope = !env("GAMESCOPE_WAYLAND_DISPLAY").empty() || util::lower(env("XDG_CURRENT_DESKTOP")) == "gamescope";
    g_wayland = util::lower(env("XDG_SESSION_TYPE")) == "wayland" || !env("WAYLAND_DISPLAY").empty();
    // Proton's Wayland driver (PROTON_ENABLE_WAYLAND=1; Wine's winewayland.drv): the game draws straight to Wayland.
    g_waylandDriver = GetModuleHandleW(L"winewayland.drv") != nullptr || env("PROTON_ENABLE_WAYLAND") == "1";
}

bool isGameWindow(HWND w, HWND ov) {
    if (!w || w == ov || !IsWindow(w) || !IsWindowVisible(w)) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId() || GetWindow(w, GW_OWNER) != nullptr) return false;
    const LONG_PTR ex = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (ex & (WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)) return false;
    wchar_t cls[32] = {};
    if (GetClassNameW(w, cls, 32) &&
        (wcscmp(cls, L"ViceHookOverlay") == 0 || wcscmp(cls, L"ConsoleWindowClass") == 0))
        return false;
    RECT rc{};
    if (!GetClientRect(w, &rc)) return false;
    return rc.right - rc.left >= 320 && rc.bottom - rc.top >= 180;
}

HWND findGameWindow(HWND ov) {
    struct Pick { HWND ov, best; long long area; } p{ov, nullptr, 0};
    EnumWindows([](HWND w, LPARAM lp) -> BOOL {
        auto* pick = reinterpret_cast<Pick*>(lp);
        if (!isGameWindow(w, pick->ov)) return TRUE;
        RECT rc{};
        if (!GetClientRect(w, &rc)) return TRUE;
        const long long area = static_cast<long long>(rc.right - rc.left) * (rc.bottom - rc.top);
        if (area > pick->area) { pick->best = w; pick->area = area; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&p));
    return p.best;
}

// Wine's X11 driver (winex11.drv): give ViceHookOverlay the game window as its GW_OWNER so Wine sets WM_TRANSIENT_FOR
// and EWMH window managers (KWin, Mutter, X11 WMs) keep the overlay stacked above borderless-fullscreen game windows.
void overlayOwner(double now) {
    HWND ov = ui::overlayWindow(now);
    if (!ov) return;
    HWND cur = GetWindow(ov, GW_OWNER);
    HWND fg = GetForegroundWindow();
    if (cur && cur == fg && cur == g_owner && ov == g_ownerOv) return;
    HWND target = nullptr;
    if (isGameWindow(fg, ov)) {
        target = fg;
    } else if (isGameWindow(cur, ov)) {
        g_ownerOv = ov;
        g_owner = cur;
        return;
    } else {
        if (now - g_lastOwnerScan < 0.5) return;
        g_lastOwnerScan = now;
        target = findGameWindow(ov);
    }
    if (!target || target == cur) {
        if (target) { g_ownerOv = ov; g_owner = target; }
        return;
    }
    if (ov == g_lastOwnerTryOv && target == g_lastOwnerTryTarget && now - g_lastOwnerTryAt < 1.0) return;
    g_lastOwnerTryOv = ov;
    g_lastOwnerTryTarget = target;
    g_lastOwnerTryAt = now;
    SetWindowLongPtrW(ov, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(target));
    SetWindowPos(ov, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_ASYNCWINDOWPOS);
    if (GetWindow(ov, GW_OWNER) == target) {
        g_ownerOv = ov;
        g_owner = target;
        util::log("Linux: attached overlay %p to game window %p (Wine X11)", (void*)ov, (void*)target);
    }
}

const char* orNone(const std::string& s) { return s.empty() ? "-" : s.c_str(); }

// Gamescope: Wine's UseTakeFocus off, once, if it isn't set (#38).
void takeFocus() {
    static const char kKey[] = "Software\\Wine\\X11 Driver";
    HKEY k = nullptr;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, kKey, 0, KEY_QUERY_VALUE, &k) == ERROR_SUCCESS) {
        char v[32] = "";
        DWORD type = 0, size = sizeof(v) - 1;
        const LONG r = RegQueryValueExA(k, "UseTakeFocus", nullptr, &type, reinterpret_cast<BYTE*>(v), &size);
        RegCloseKey(k);
        if (r == ERROR_SUCCESS) {
            v[size < sizeof(v) ? size : sizeof(v) - 1] = 0;
            util::log("Linux: Gamescope; Wine's UseTakeFocus is set (%s), left as it is (N lets the menu get your keys)", v);
            return;
        }
    }
    k = nullptr;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) {
        util::log("Linux: Gamescope, but Wine's settings (HKCU\\%s) couldn't be opened to turn UseTakeFocus off: if the "
                  "menu doesn't get your keys, set UseTakeFocus=N there yourself (INSTALL.txt, Linux)", kKey);
        return;
    }
    const LONG r = RegSetValueExA(k, "UseTakeFocus", 0, REG_SZ, reinterpret_cast<const BYTE*>("N"), 2);
    RegCloseKey(k);
    if (r != ERROR_SUCCESS) {
        util::log("Linux: Gamescope, but UseTakeFocus=N couldn't be saved in HKCU\\%s (error %ld)", kKey, long(r));
        return;
    }
    util::log("Linux: Gamescope: set UseTakeFocus=N in HKCU\\%s (it wasn't set), so Wine hands the game the keyboard "
              "from the next start on (#38)", kKey);
    util::notify("Gamescope: Kerosene turned off Wine's UseTakeFocus so the menu gets your keys. Restart the game once");
}
}  // namespace

bool detected() {
    check();
    return g_wine;
}
bool gamescope() {
    check();
    return g_wine && g_gamescope;
}

void startup() {
    if (!detected()) return;
    util::log("Linux: Wine %s on %s; session %s (WAYLAND_DISPLAY %s, DISPLAY %s), desktop %s, Gamescope %s, "
              "Proton's Wayland driver %s",
              g_version[0] ? g_version : "?", g_host.empty() ? "?" : g_host.c_str(), orNone(env("XDG_SESSION_TYPE")),
              orNone(env("WAYLAND_DISPLAY")), orNone(env("DISPLAY")), orNone(env("XDG_CURRENT_DESKTOP")),
              g_gamescope ? "yes" : "no", g_waylandDriver ? "on" : "off");
    if (g_gamescope) {
        takeFocus();
        return;
    }
    if (!g_wayland || g_waylandDriver) return;
    // Wayland through XWayland: the overlay can come out black or not at all (#22) or flicker (#87). Once, ever.
    util::log("Linux: Wayland through XWayland: if the menu is black, invisible or flickers, play borderless (Alt+Enter) "
              "or start the game with PROTON_ENABLE_WAYLAND=1 (#22, #87)");
    const std::wstring file = util::dataDir() + L"settings.ini";
    util::Ini ini;
    ini.load(file);
    if (ini.geti("linux_wayland_tip", 0) != 0) return;
    ini.seti("linux_wayland_tip", 1);
    ini.save(file, nullptr);
    util::notify("Linux on Wayland: menu black or flickering? Play borderless (Alt+Enter), or add "
                 "PROTON_ENABLE_WAYLAND=1 to the game's launch options");
}

void frame(double now, bool drew) {
    if (!detected()) return;
    if (!g_waylandDriver) overlayOwner(now);
    if (!g_gamescope) return;
    if (drew) {
        g_lastDraw = now;
        return;
    }
    if (now - g_lastDraw < kLinger || now - g_lastToast < kToastLinger)
        drawRect(0.f, 0.f, ui::PX(1.f), ui::PY(1.f), 0x00000001u);
}

void noteToast() {
    if (detected()) g_lastToast = util::now();
}

std::string scripts(std::string s) {
    if (!detected()) return s;
    for (const char* from : {"update.bat", "install.bat"}) {
        const std::string f = from, t = f.substr(0, f.size() - 3) + "sh";
        for (size_t p = s.find(f); p != std::string::npos; p = s.find(f, p + t.size())) s.replace(p, f.size(), t);
    }
    return s;
}
}  // namespace wine
