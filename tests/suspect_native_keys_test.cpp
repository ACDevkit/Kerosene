// Suspect Native's optional F1-F4 (#687). MinGW-w64, from the repo root:
// g++ -std=c++17 -O1 -flto -flto-partition=one -fwhole-program -DVICEHOOK_BUILDING -Isrc -Isdk/vicehook/inc tests/suspect_native_keys_test.cpp src/settings.cpp src/i18n.cpp src/utf8.cpp -o build/suspect_keys.exe
// PowerShell: 'suspect-native','victory-suspect-native','suspect-classic','victory-suspect','leila','darner','victory' | ForEach-Object { .\build\suspect_keys.exe $_ }
#include "../src/kerosene.h"
#include <filesystem>

// The layer is cached once per process. Use an isolated folder for the plugin and its settings.
static std::wstring program, plugin;
static DWORD modulePath(HMODULE m, wchar_t* p, DWORD size) {
    const auto& path = m ? plugin : program;
    return DWORD(wcscpy_s(p, size, path.c_str()) == 0 ? path.size() : 0);
}
HMODULE g_module = GetModuleHandleW(nullptr);
#define GetModuleFileNameW modulePath
#include "../src/ui.cpp"
// Use writeFileSoon's synchronous fallback so the INI on disk can be checked immediately.
#define GetModuleHandleExW(...) FALSE
#include "../src/util.cpp"
#undef GetModuleHandleExW
#undef GetModuleFileNameW

void logLine(const char*) {}
namespace remember { void pageBuilt(int) {} }
namespace addons { std::vector<std::pair<std::string, std::string>> themeSources() { return {}; } }
namespace workshop { std::vector<ThemeDir> themeDirs() { return {}; } }
namespace wine { void noteToast() {} }
namespace pads { bool enabled() { return false; } }
namespace updates { bool& enabled() { static bool on; return on; } }
namespace vehicles {
bool setPlate(const std::string&) { return false; }
const std::string& plate() { static std::string empty; return empty; }
}
namespace keroradio { void read(const util::Ini&) {} void write(util::Ini&) {} }
namespace addons { void readSettings(const util::Ini&) {} void writeSettings(util::Ini&) {} }
namespace workshop { void readSettings(const util::Ini&) {} void writeSettings(util::Ini&) {} }
namespace blocklist { void readSettings(const util::Ini&) {} void writeSettings(util::Ini&) {} }
namespace hud { void readSettings(const util::Ini&) {} void writeSettings(util::Ini&) {} }
namespace wardrobe { void readSettings(const util::Ini&) {} }
namespace input {
void readSettings(const util::Ini&) {} void writeSettings(util::Ini&) {}
bool keyUsed(int, int, std::string*) { return false; }
bool padUsed(int, std::string*) { return false; }
}
namespace keybinds {
bool keyUsed(int, int, std::string*) { return false; }
bool padUsed(int, std::string*) { return false; }
}
namespace noclip { bool ownsKey(int) { return false; } }
namespace spooner { bool ownsKey(int) { return false; } }

static int passed, failed;
static void check(bool ok, const char* what) {
    if (ok) ++passed;
    else ++failed, std::printf("FAIL: %s\n", what);
}

static void rebind(ui::Hotkey h, int vk) {
    settingsm::rebindHotkey(h);
    ui::onKeyboard(vk, 0, 0, FALSE, FALSE, FALSE, FALSE);
    ui::onKeyboard(vk, 0, 0, FALSE, FALSE, TRUE, TRUE);
    ui::captureTick(util::now());
    check(!ui::capturingKey(), "key captured");
}

int main(int argc, char** argv) {
    using H = ui::Hotkey;
    namespace fs = std::filesystem;
    if (argc > 2) return 2;
    const std::string name = argc == 2 ? argv[1] : "suspect-native";
    const auto dir = fs::absolute("build") / ("keys-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    if (!fs::create_directory(dir)) return 2;
    program = (dir / (name + ".exe")).wstring();
    plugin = (dir / "Kerosene.asi").wstring();
    if (plugin.size() >= MAX_PATH) return 2;
    const auto path = util::dataDir() + L"settings.ini";
    if (fs::path(path) != dir / "Kerosene" / "settings.ini") return 2;
    const std::string option = "suspect_native_allow_f1_f4";
    const auto load = [&](const std::string& text) {
        check(util::writeFile(path, text), "write fixture");
        settingsm::load();
    };
    const auto saved = [&] {
        util::Ini ini;
        check(ini.load(path), "read saved settings");
        return ini;
    };
    load("");
    bool reserved[256] = {};
    for (int vk = 1; vk < 256; ++vk) reserved[vk] = ui::reservedKey(vk, nullptr);
    load(option + "=1\n");
    const bool native = name == "suspect-native" || name == "victory-suspect-native";
    for (int vk = 1; vk < 256; ++vk) {
        const bool released = native && vk >= VK_F1 && vk <= VK_F4;
        check(ui::reservedKey(vk, nullptr) == (reserved[vk] && !released), "only Native F1-F4 can change");
    }
    if (native) {
        const H actions[] = {H::Menu, H::CleanMode, H::Ghost, H::Noclip};
        const int defaults[] = {VK_F6, VK_F8, VK_HOME, VK_END};
        const std::string keys = "menu_key=F1\nclean_key=F2\nghost_key=F3\nnoclip_key=F4\n";
        for (int i = 0; i < 4; ++i) {
            check(reserved[VK_F1 + i], "reserved by default");
            check(ui::hotkey(actions[i]) == defaults[i], "automatic keys unchanged");
        }
        for (int vk : {VK_F7, VK_F9, VK_F10, VK_F11, VK_F12})
            check(ui::reservedKey(vk, nullptr), "other Suspect keys still reserved");
        for (const char* value : {"0", "2", "-1", "1oops", "", "true"}) {
            load(keys + option + "=" + value + "\n");
            for (int i = 0; i < 4; ++i)
                check(ui::hotkey(actions[i]) == defaults[i], "off or invalid restores automatic keys");
        }
        rebind(H::Menu, VK_F1);
        check(ui::hotkey(H::Menu) == VK_F6, "capture refused without opt-in");
        load(keys + option + " = 1\n");
        settingsm::save();
        const auto ini = saved();
        check(ini.get(option) == "1", "save opt-in");
        settingsm::load();
        for (int i = 0; i < 4; ++i) {
            const int vk = VK_F1 + i;
            check(ini.get(ui::hotkeyIniKey(actions[i])) == ui::keyName(vk), "saved binding");
            check(ui::hotkey(actions[i]) == vk, "reloaded binding");
            ui::g_pressedNow[vk] = true;  // one frame
            for (H h : actions) check(ui::hotkeyPressed(h) == (h == actions[i]), "only the assigned hotkey fires");
            ui::g_pressedNow[vk] = false;
        }
        rebind(H::CleanMode, VK_F1);
        check(ui::hotkey(H::CleanMode) == VK_F2, "capture refuses a duplicate");
        load(option + "=1\nmenu_key=F1\nclean_key=0x70\n");
        check(ui::hotkey(H::Menu) == VK_F1 && ui::hotkey(H::CleanMode) == VK_F8, "duplicate in file");
        rebind(H::CleanMode, VK_F3);
        check(ui::hotkey(H::CleanMode) == VK_F3 && saved().get("clean_key") == "F3", "capture and save");
        load(option + "=1\nclean_key=F6\n");
        check(ui::hotkey(H::CleanMode) == VK_F6 && ui::hotkey(H::Menu) == VK_F5 &&
              ui::hotkey(H::FirstPerson) == VK_F4, "automatic keys take free spares in order after a clash");
        load(keys + option + "=0\n");
        check(ui::hotkey(H::Menu) == VK_F6 && ui::reservedKey(VK_F1, nullptr), "switch off after opt-in");
        load(option + "=1\n");
        load(keys);
        settingsm::save();
        check(saved().get(option) == "0", "removing the option resets it");
        for (int i = 0; i < 4; ++i) check(ui::hotkey(actions[i]) == defaults[i], "reserved again");
    } else {
        settingsm::save();
        check(saved().get(option) == "1", "another launcher leaves the Native preference alone");
    }
    std::printf("%s (%s): %d passed, %d failed\n", name.c_str(), ui::layerName(), passed, failed);
    return failed ? 1 : 0;
}
