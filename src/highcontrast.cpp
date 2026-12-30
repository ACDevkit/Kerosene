// Kerosene - High Contrast Shaders: the game's native Display > High Contrast Shaders, as a Kerosene switch
// and hotkey (game build 1.0.2.1 only).
//
// What the game does:
//   The profile's settings object is behind one static pointer (game+0xAAD3CE0 -> provider object; provider+8
//   -> settings manager). It keeps 0x6F8-byte frame settings blocks at manager+0x848 (applied), +0xF40 (normal
//   source), +0x1638 (pending) and +0x1D30 (a later copy). Every block has the Display group at block+0x2B8
//   (vtable game+0x6556BF8) and High Contrast Shaders is the byte at block+0x2ED.
//   frame_settings_mgr_apply(manager, source, 0) (game+0x1D70C40) copies the source block to manager+0x848
//   through sub_141D70750 (game+0x1D70750) and then applies it to the renderer. On this build the launcher's
//   gamma mod already detours frame_settings_mgr_apply, so Kerosene hooks the block copy helper instead: when
//   the game copies into the applied block, Kerosene puts its own value in the High Contrast byte before the
//   caller reads the block and applies it. The game's own source blocks are not changed.
//
// What Kerosene does:
//   - While the feature is off and has not been used, Kerosene follows the game's own High Contrast value.
//     The row shows that value; no memory is changed.
//   - Switching the row or its hotkey takes over the value and applies it immediately through the game's own
//     frame_settings_mgr_apply. The choice is kept in settings.ini (high_contrast_owned / high_contrast).
//   - "Use the Game's Own Setting" releases the override and applies the game's current value again.
//   - Every game-driven apply keeps the Kerosene value while the feature owns it.
#include "kerosene.h"
#include "vhx.h"

#include <atomic>
#include <cstring>

namespace highcontrast {
namespace {

#if defined(_WIN32) && defined(_MSC_VER)
constexpr uint32_t kCopyBlockRva = 0x01D70750;   // sub_141D70750: copy a 0x6F8-byte frame settings block
constexpr uint32_t kFrameApplyRva = 0x01D70C40;  // sub_141D70C40: frame_settings_mgr_apply
constexpr uint32_t kSettingsRootRva = 0x0AAD3CE0;  // qword: provider object; provider+8: settings manager
constexpr uint32_t kDisplayVtableRva = 0x06556BF8;
constexpr uint32_t kAppliedBlockOff = 0x848;     // manager + 0x848: applied frame settings block
constexpr uint32_t kSourceBlockOff = 0xF40;      // manager + 0xF40: normal source block
constexpr uint32_t kDisplayVtableOff = 0x2B8;    // block + 0x2B8: Display group vtable pointer
constexpr uint32_t kHighContrastOff = 0x2ED;     // block + 0x2ED: High Contrast Shaders bool
const uint8_t kCopySig[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x42, 0x08, 0x48, 0x89, 0xCE,
                            0x48, 0x89, 0xD7, 0x41, 0xB8, 0x34, 0x01, 0x00, 0x00};

using CopyBlockFn = void(__fastcall*)(void*, const void*);
using FrameApplyFn = __int64(__fastcall*)(uintptr_t, uintptr_t, uint32_t);

CopyBlockFn g_copyOriginal = nullptr;
std::atomic<uintptr_t> g_manager{0};
std::atomic<bool> g_owned{false};
std::atomic<bool> g_on{false};
bool g_showOn = false;  // the UI thread's copy for the toggle row (std::atomic<bool> can't be passed as bool*)

uint8_t* g_base = nullptr;
bool g_started = false, g_hookTried = false, g_hooked = false, g_pending = false;
int g_state = 0;                 // 0 not checked, 1 ready, -1 unavailable
std::string g_why;
double g_nextManagerCheck = 0;

bool peek(uintptr_t p, void* out, size_t n) {
    if (!p || p < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(reinterpret_cast<const void*>(p), &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || p + n > reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize)
        return false;
    __try {
        memcpy(out, reinterpret_cast<const void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readable(uintptr_t p, size_t n) {
    if (!p || p < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(reinterpret_cast<const void*>(p), &mi, sizeof mi) || mi.State != MEM_COMMIT ||
        (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;
    return p + n <= reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
}

bool checkBase() {
    if (g_base) return true;
    uint8_t* base = static_cast<uint8_t*>(getGameBase());
    if (!base || getGameVersion() != KEROSENE_GAME_BUILD) {
        g_why = "not game build " KEROSENE_GAME_BUILD_STR;
        return false;
    }
    uint32_t pe = 0, stamp = 0;
    if (!peek(reinterpret_cast<uintptr_t>(base) + 0x3C, &pe, 4) || pe < 0x40 || pe > 0x1000 ||
        !peek(reinterpret_cast<uintptr_t>(base) + pe + 8, &stamp, 4) || stamp != KEROSENE_GAME_BUILD) {
        g_why = "not game build " KEROSENE_GAME_BUILD_STR;
        return false;
    }
    uint8_t sig[sizeof kCopySig] = {};
    if (!peek(reinterpret_cast<uintptr_t>(base) + kCopyBlockRva, sig, sizeof sig) ||
        memcmp(sig, kCopySig, sizeof kCopySig) != 0) {
        g_why = "the game's settings copy code isn't where 1.0.2.1 has it";
        return false;
    }
    g_base = base;
    return true;
}

uintptr_t findManager() {
    if (!checkBase()) return 0;
    const uintptr_t base = reinterpret_cast<uintptr_t>(g_base);
    uintptr_t provider = 0, manager = 0, vt = 0;
    if (!peek(base + kSettingsRootRva, &provider, 8) || !provider) return 0;
    if (!peek(provider + 8, &manager, 8) || !manager) return 0;
    if (!peek(manager + kAppliedBlockOff + kDisplayVtableOff, &vt, 8) || vt != base + kDisplayVtableRva) return 0;
    if (!peek(manager + kSourceBlockOff + kDisplayVtableOff, &vt, 8) || vt != base + kDisplayVtableRva) return 0;
    return manager;
}

bool readGameValue(bool* out) {
    const uintptr_t manager = g_manager.load(std::memory_order_relaxed);
    if (!manager || !out) return false;
    uint8_t v = 0;
    if (!peek(manager + kSourceBlockOff + kHighContrastOff, &v, 1)) return false;
    *out = v != 0;
    return true;
}

// After the game's block copy lands in the applied block, replace the High Contrast byte before
// frame_settings_mgr_apply builds its value list from that block.
void __fastcall copyBlockDetour(void* dest, const void* src) {
    if (!g_copyOriginal) return;
    g_copyOriginal(dest, src);
    if (!g_owned.load(std::memory_order_relaxed)) return;
    const uintptr_t manager = g_manager.load(std::memory_order_relaxed);
    if (!manager || reinterpret_cast<uintptr_t>(dest) != manager + kAppliedBlockOff) return;
    __try {
        *reinterpret_cast<volatile uint8_t*>(reinterpret_cast<uint8_t*>(dest) + kHighContrastOff) =
            g_on.load(std::memory_order_relaxed) ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool installHook() {
    if (g_hooked) return true;
    if (g_hookTried) return false;
    g_hookTried = true;
    if (!vhx::calls().hookInstall) {
        g_why = "ViceHook's hook support is missing";
        return false;
    }
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&copyBlockDetour), &self) ||
        !self) {
        g_why = "Kerosene's module handle wasn't found";
        return false;
    }
    void* const target = g_base + kCopyBlockRva;
    const int id = vhx::calls().hookInstall(self, target, reinterpret_cast<void*>(&copyBlockDetour),
                                           reinterpret_cast<void**>(&g_copyOriginal), kCopySig, (int)sizeof kCopySig);
    if (!id || !g_copyOriginal) {
        g_why = "ViceHook couldn't hook the game's settings copy";
        return false;
    }
    g_hooked = true;
    return true;
}

bool applyNow() {
    if (g_state != 1 || !g_base) return false;
    uintptr_t manager = g_manager.load(std::memory_order_relaxed);
    if (!manager) {
        manager = findManager();
        if (manager) g_manager.store(manager, std::memory_order_relaxed);
    }
    if (!manager) return false;
    const auto apply = reinterpret_cast<FrameApplyFn>(g_base + kFrameApplyRva);
    bool ok = false;
    __try {
        apply(manager, manager + kSourceBlockOff, 0);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_why = "the game's settings apply faulted";
        g_state = -1;
    }
    return ok;
}

void loadSettings() {
    static bool done = false;
    if (done) return;
    done = true;
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    const bool owned = ini.geti("high_contrast_owned", 0) != 0;
    const bool on = ini.geti("high_contrast", 0) != 0;
    g_owned.store(owned, std::memory_order_relaxed);
    g_on.store(on, std::memory_order_relaxed);
    g_showOn = on;
    if (owned) g_pending = true;
}

void saveSettings() {
    util::Ini ini;
    ini.load(util::dataDir() + L"settings.ini");
    ini.seti("high_contrast_owned", g_owned.load(std::memory_order_relaxed) ? 1 : 0);
    ini.seti("high_contrast", g_on.load(std::memory_order_relaxed) ? 1 : 0);
    ini.save(util::dataDir() + L"settings.ini",
             "# Kerosene settings (written by the menu; safe to edit while the game is closed)\n");
}

void syncWhileNotOwned() {
    if (g_owned.load(std::memory_order_relaxed)) return;
    bool gameOn = false;
    if (readGameValue(&gameOn)) {
        g_on.store(gameOn, std::memory_order_relaxed);
        g_showOn = gameOn;
    }
}

bool take(bool want) {
    loadSettings();
    if (g_state != 1) {
        util::notify("High Contrast Shaders: %s", i18n::tr(g_why.c_str()).c_str());
        return false;
    }
    g_owned.store(true, std::memory_order_relaxed);
    g_on.store(want, std::memory_order_relaxed);
    g_showOn = want;
    saveSettings();
    g_pending = true;
    if (applyNow()) g_pending = false;
    util::notify(want ? "High Contrast Shaders on" : "High Contrast Shaders off");
    return true;
}

bool release() {
    loadSettings();
    if (!g_owned.load(std::memory_order_relaxed)) return true;
    g_owned.store(false, std::memory_order_relaxed);
    g_pending = false;
    const bool ok = applyNow();
    syncWhileNotOwned();
    g_showOn = g_on.load(std::memory_order_relaxed);
    saveSettings();
    util::notify("High Contrast Shaders: using the game's own setting");
    return ok;
}

void resetForVisualsReset() {
    loadSettings();
    const bool wasOwned = g_owned.exchange(false, std::memory_order_relaxed);
    g_pending = false;
    if (wasOwned && g_state == 1) applyNow();
    syncWhileNotOwned();
    g_showOn = g_on.load(std::memory_order_relaxed);
    if (wasOwned) saveSettings();
}

const char* statusText() {
    if (g_state < 0) return g_why.c_str();
    if (g_state == 0) return "Waiting for the game";
    if (!g_owned.load(std::memory_order_relaxed)) return "Following the game's own setting";
    return g_on.load(std::memory_order_relaxed) ? "On (Kerosene)" : "Off (Kerosene)";
}

#else
bool g_owned = false, g_on = false, g_showOn = false;
const char* statusText() { return "Windows build only"; }
bool take(bool) { return false; }
bool release() { return false; }
#endif

}  // namespace

void start() {
#if defined(_WIN32) && defined(_MSC_VER)
    if (g_started) return;
    g_started = true;
    loadSettings();
    if (!checkBase()) {
        g_state = -1;
        util::log("highcontrast: off: %s", g_why.c_str());
        return;
    }
    if (!installHook()) {
        g_state = -1;
        util::log("highcontrast: off: %s", g_why.c_str());
        return;
    }
    const uintptr_t manager = findManager();
    if (manager) g_manager.store(manager, std::memory_order_relaxed);
    g_state = 1;
    if (!g_owned.load(std::memory_order_relaxed)) syncWhileNotOwned();
    g_showOn = g_on.load(std::memory_order_relaxed);
    util::log("highcontrast: ready (manager %llX, %s, game value %d)", (unsigned long long)manager,
              g_owned.load(std::memory_order_relaxed) ? "owned" : "following game",
              g_on.load(std::memory_order_relaxed) ? 1 : 0);
#endif
}

int buildMenu() {
#if defined(_WIN32) && defined(_MSC_VER)
    loadSettings();
    if (g_state == 1) {
        const uintptr_t manager = findManager();
        if (manager) g_manager.store(manager, std::memory_order_relaxed);
        syncWhileNotOwned();
    }
    g_showOn = g_on.load(std::memory_order_relaxed);
#endif
    const int id = ui::create("High Contrast Shaders", "high_contrast_shaders");
    ui::Menu& m = ui::get(id);
    m.toggle("High Contrast Shaders", &g_showOn,
             "The game's own Display > High Contrast Shaders: the high-contrast shader look. Switching it "
             "takes over the value and applies it right away; the hotkey does the same. Applies to the actual "
             "game rendering, not an overlay. Game build 1.0.2.1 only.",
             [] { take(g_showOn); }).noSave();
#if defined(_WIN32) && defined(_MSC_VER)
    if (g_state != 1) {
        const std::string why = i18n::tr(g_why.empty() ? "not available" : g_why.c_str());
        m.offIf(why);
    }
    m.info("Status", "Whether Kerosene is following the game's own value or controlling it now.",
           [] { return i18n::tr(statusText()); });
    m.action("Use the Game's Own Setting", "Stop overriding High Contrast Shaders; the game's own value "
             "is applied again.", [] { release(); });
#else
    m.offIf("Windows build only");
#endif
    settingsm::hotkeyRow(m, ui::Hotkey::HighContrast, "High Contrast Shaders Hotkey");
    return id;
}

void reset() {
#if defined(_WIN32) && defined(_MSC_VER)
    if (g_started) resetForVisualsReset();
#endif
}

void tick(double now) {
#if defined(_WIN32) && defined(_MSC_VER)
    loadSettings();
    if (g_state == 1 && now >= g_nextManagerCheck) {
        g_nextManagerCheck = now + 1.0;
        const uintptr_t manager = findManager();
        if (manager) g_manager.store(manager, std::memory_order_relaxed);
    }
    if (g_state == 1) {
        if (g_pending) {
            if (applyNow()) g_pending = false;
        }
        syncWhileNotOwned();
        g_showOn = g_on.load(std::memory_order_relaxed);
    }
    if (ui::hotkeyPressed(ui::Hotkey::HighContrast)) take(!g_on.load(std::memory_order_relaxed));
#else
    (void)now;
#endif
}

void shutdown() {
#if defined(_WIN32) && defined(_MSC_VER)
    // ViceHook removes the hook with Kerosene's module. The applied block keeps the last value until the
    // game next applies its settings; nothing unsafe is done here in DllMain.
    g_owned.store(false, std::memory_order_relaxed);
#endif
}

}  // namespace highcontrast
