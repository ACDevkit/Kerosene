// Kerosene - PlayStation pads (DualSense, DualSense Edge, DualShock 4) read straight from HID.
//
// Under VIctory, darner and Ocean Drive the menu only sees XInput pads, so a PlayStation pad did nothing without
// DS4Windows or Steam Input. This reads a Sony pad's own HID reports on a thread of its own (so a pad that drops can't
// stall the game) and turns them into XInput's layout; util::padState merges them in, so the menu, noclip, freecam and
// the animal controls take a PlayStation pad as they take an Xbox one. Shared access: DS4Windows, Steam or larp's SDL
// can read the same pad at the same time.
//
// The method (which pads, where each report keeps its sticks, buttons and triggers) is from worldsmith by worldsmithh
// and the worldsmith contributors (GPL-3.0-or-later): its DualSense support (pull request #62) is by Syarx, who ported
// it here.
#include "kerosene.h"

#ifdef _MSC_VER
#include <cfgmgr32.h>
#include <dbt.h>
#include <hidsdi.h>
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "cfgmgr32.lib")
#endif

#include <atomic>
#include <string>
#include <vector>

namespace dualsense {
namespace {
constexpr WORD kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kStart = 0x0010, kBack = 0x0020,
               kL3 = 0x0040, kR3 = 0x0080, kLB = 0x0100, kRB = 0x0200, kA = 0x1000, kB = 0x2000, kX = 0x4000,
               kY = 0x8000;  // XINPUT_GAMEPAD_* bits

enum class Model { DualSense, DualShock4 };

// The latest report, packed so the game's thread reads each part in one load.
std::atomic<uint64_t> g_main{0};  // buttons | connected << 16 | L2 << 24 | R2 << 32
std::atomic<uint32_t> g_sticks{0};  // lx | ly << 8 | rx << 16 | ry << 24, raw (128 is the middle)
std::atomic<bool> g_stop{false}, g_out{true};
// What the reader saw, for the log: written on its thread, logged on the game's (ViceHook's log isn't for other
// threads). 0: nothing new; else 1 found / 2 gone, | 4 DualShock 4, | 8 Bluetooth.
std::atomic<int> g_news{0};
HANDLE g_thread = nullptr, g_wake = nullptr;

WORD buttons(BYTE b0, BYTE b1) {
    static const WORD kHat[8] = {kUp, kUp | kRight, kRight, kDown | kRight, kDown, kDown | kLeft, kLeft, kUp | kLeft};
    WORD out = (b0 & 0x0F) < 8 ? kHat[b0 & 0x0F] : 0;
    if (b0 & 0x10) out |= kX;  // square
    if (b0 & 0x20) out |= kA;  // cross
    if (b0 & 0x40) out |= kB;  // circle
    if (b0 & 0x80) out |= kY;  // triangle
    if (b1 & 0x01) out |= kLB;
    if (b1 & 0x02) out |= kRB;
    if (b1 & 0x10) out |= kBack;   // Create / Share
    if (b1 & 0x20) out |= kStart;  // Options
    if (b1 & 0x40) out |= kL3;
    if (b1 & 0x80) out |= kR3;
    return out;
}

// One input report (report id first) into the packed state; false for reports that carry no input.
bool parse(Model m, bool bluetooth, const BYTE* r, size_t n) {
    if (n < 1) return false;
    size_t s, b, t;  // where the sticks, buttons and triggers are
    if (m == Model::DualSense && r[0] == 0x01 && !bluetooth) s = 1, b = 8, t = 5;
    else if (m == Model::DualSense && r[0] == 0x31 && bluetooth) s = 2, b = 9, t = 6;
    else if (r[0] == 0x01) s = 1, b = 5, t = 8;  // DualShock 4 over USB or Bluetooth's short report, DualSense's too
    else if (m == Model::DualShock4 && r[0] == 0x11 && bluetooth) s = 3, b = 7, t = 10;
    else return false;
    if (n <= s + 3 || n <= b + 1 || n <= t + 1) return false;
    g_sticks.store(uint32_t(r[s]) | uint32_t(r[s + 1]) << 8 | uint32_t(r[s + 2]) << 16 | uint32_t(r[s + 3]) << 24);
    g_main.store(uint64_t(buttons(r[b], r[b + 1])) | 1ull << 16 | uint64_t(r[t]) << 24 | uint64_t(r[t + 1]) << 32);
    return true;
}

SHORT axis(BYTE v, bool flip) {
    int c = (int(v) - 128) * 258;
    if (flip) c = -c - 1;
    return SHORT(c < -32768 ? -32768 : c > 32767 ? 32767 : c);
}

#ifdef _MSC_VER
struct Found {
    HANDLE h = INVALID_HANDLE_VALUE;
    Model model = Model::DualSense;
    bool bluetooth = false;
};

bool find(Found* f) {
    GUID guid;
    HidD_GetHidGuid(&guid);
    ULONG len = 0;
    if (CM_Get_Device_Interface_List_SizeW(&len, &guid, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || len < 2)
        return false;
    std::vector<wchar_t> list(len);
    if (CM_Get_Device_Interface_ListW(&guid, nullptr, list.data(), len, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
        return false;
    for (const wchar_t* p = list.data(); *p; p += wcslen(p) + 1) {
        // Access 0 asks only for the attributes, which works even on a pad another program holds.
        HANDLE q = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (q == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES a{sizeof a};
        const bool ok = HidD_GetAttributes(q, &a) != FALSE;
        CloseHandle(q);
        if (!ok || a.VendorID != 0x054C) continue;
        Model m;
        if (a.ProductID == 0x0CE6 || a.ProductID == 0x0DF2) m = Model::DualSense;  // DualSense, DualSense Edge
        else if (a.ProductID == 0x05C4 || a.ProductID == 0x09CC || a.ProductID == 0x0BA0) m = Model::DualShock4;
        else continue;
        HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        std::wstring path(p);
        for (wchar_t& c : path) c = wchar_t(towlower(c));
        f->h = h;
        f->model = m;
        f->bluetooth = path.find(L"00001124-0000-1000-8000-00805f9b34fb") != std::wstring::npos;  // Bluetooth HID service
        g_news.store(1 | (m == Model::DualShock4 ? 4 : 0) | (f->bluetooth ? 8 : 0));
        return true;
    }
    return false;
}

// Looking for a pad means opening every HID device (keyboards, mice, headsets...), which holds the same device
// stack the game and the layer read their input from: done every 2 s, it can stutter the game (the game lagged
// more with this branch, 2026-12-10).
// So it's done once, then again only when Windows says a HID device arrived (a message-only window of this thread,
// registered for HID device interfaces), and once 2 s after a pad was lost. Without the window: every 30 s.
bool g_arrived = false;  // this thread only
LRESULT CALLBACK watchProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DEVICECHANGE && wp == DBT_DEVICEARRIVAL) g_arrived = true;
    return DefWindowProcW(w, msg, wp, lp);
}
// Window messages that came in; true when a device arrived.
bool pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    const bool a = g_arrived;
    g_arrived = false;
    return a;
}

// Reads reports until the pad goes away or Kerosene unloads.
void read(const Found& f) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ev) return;
    std::vector<BYTE> buf(1024);
    while (!g_stop.load()) {
        OVERLAPPED ov{};
        ov.hEvent = ev;
        ResetEvent(ev);
        if (!ReadFile(f.h, buf.data(), DWORD(buf.size()), nullptr, &ov) && GetLastError() != ERROR_IO_PENDING) break;
        HANDLE waits[2] = {ev, g_wake};
        DWORD w;
        // Window messages are handled while waiting: Windows waits on this thread's window when a device arrives.
        while ((w = MsgWaitForMultipleObjects(2, waits, FALSE, INFINITE, QS_ALLINPUT)) == WAIT_OBJECT_0 + 2) pump();
        DWORD n = 0;
        if (w != WAIT_OBJECT_0) {  // unloading
            CancelIoEx(f.h, &ov);
            GetOverlappedResult(f.h, &ov, &n, TRUE);
            break;
        }
        if (!GetOverlappedResult(f.h, &ov, &n, FALSE)) break;  // unplugged or switched off
        parse(f.model, f.bluetooth, buf.data(), n);
    }
    CloseHandle(ev);
}

DWORD WINAPI run(LPVOID) {
    HINSTANCE inst = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&watchProc), &inst);
    const wchar_t* const kClass = L"KeroseneHidWatch";
    WNDCLASSW wc{};
    wc.lpfnWndProc = watchProc;
    wc.hInstance = inst;
    wc.lpszClassName = kClass;
    RegisterClassW(&wc);  // already there after a hot reload: fine
    HWND win = CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, inst, nullptr);
    HDEVNOTIFY note = nullptr;
    if (win) {
        DEV_BROADCAST_DEVICEINTERFACE_W f{};
        f.dbcc_size = sizeof f;
        f.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
        HidD_GetHidGuid(&f.dbcc_classguid);
        note = RegisterDeviceNotificationW(win, &f, DEVICE_NOTIFY_WINDOW_HANDLE);
    }
    bool scan = true, retry = false;
    while (!g_stop.load()) {
        if (scan) {
            scan = false;
            pump();  // an arrival from before this look is covered by it
            Found f;
            if (find(&f)) {
                read(f);
                CloseHandle(f.h);
                g_main.store(0);
                g_news.store(2 | (f.model == Model::DualShock4 ? 4 : 0));
                retry = true;  // once more in 2 s (a read that failed with the pad still there)
                continue;
            }
            retry = false;
        }
        const DWORD r = MsgWaitForMultipleObjects(1, &g_wake, FALSE, !note ? 30000 : retry ? 2000 : INFINITE, QS_ALLINPUT);
        if (r == WAIT_OBJECT_0) break;  // unloading
        if (r == WAIT_OBJECT_0 + 1) {
            if (!pump()) continue;
            // A pad brings several interfaces at once: let them all arrive, then look once.
            if (WaitForSingleObject(g_wake, 500) == WAIT_OBJECT_0) break;
            pump();
        }
        scan = true;
    }
    if (note) UnregisterDeviceNotification(note);
    if (win) DestroyWindow(win);
    UnregisterClassW(kClass, inst);
    g_out.store(true);  // past this, only the return: DllMain may let the module go
    return 0;
}
#endif
}  // namespace

void start() {
#ifdef _MSC_VER
    if (g_thread) return;
    g_stop.store(false);
    g_wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!g_wake) return;
    g_out.store(false);
    g_thread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr);
    if (!g_thread) g_out.store(true);
#endif
}

void stop(bool processExit) {
#ifdef _MSC_VER
    if (!g_thread) return;
    g_stop.store(true);
    SetEvent(g_wake);
    // DllMain holds the loader lock, so the thread's own exit can't finish while we wait: wait for it to leave
    // Kerosene's code instead (it notices within one wait). At process exit Windows has already stopped it.
    if (!processExit)
        for (int i = 0; i < 100 && !g_out.load(); ++i) Sleep(10);
    Sleep(processExit ? 0 : 20);
    CloseHandle(g_thread);
    g_thread = nullptr;
#endif
    (void)processExit;
    g_main.store(0);
}

bool state(util::Pad* out) {
    if (const int n = g_news.exchange(0))
        util::log(n & 1 ? "pad: %s found over %s (read from HID)" : "pad: %s gone", n & 4 ? "DualShock 4" : "DualSense",
                  n & 8 ? "Bluetooth" : "USB");
    const uint64_t m = g_main.load();
    if (!(m & 1ull << 16)) return false;
    const uint32_t s = g_sticks.load();
    out->buttons = WORD(m & 0xFFFF);
    out->leftTrigger = BYTE(m >> 24);
    out->rightTrigger = BYTE(m >> 32);
    out->lx = axis(BYTE(s), false);
    out->ly = axis(BYTE(s >> 8), true);
    out->rx = axis(BYTE(s >> 16), false);
    out->ry = axis(BYTE(s >> 24), true);
    return true;
}

}  // namespace dualsense
