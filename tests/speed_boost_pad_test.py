"""Exercise the settings.cpp controller defaults and INI round trips with MSVC."""
from pathlib import Path
import subprocess
import tempfile

src = Path(__file__).resolve().parents[1] / "src"
settings = (src / "settings.cpp").read_text(encoding="utf8")
ui = (src / "ui.cpp").read_text(encoding="utf8")


def section(text, start, end="\n}"):
    i = text.index(start)
    return text[i:text.index(end, i) + len(end)] + "\n"


code = r"""
#include <cassert>
#include <map>
#include <string>
using WORD = unsigned short;
namespace util {
std::string lower(std::string s){for (char& c : s) c = char(tolower(c)); return s;}
std::string trim(std::string s){return s;}
int padFamily(){return 1;}
void log(const char*, ...){}
}
namespace vehicles { bool boostHotkeyEnabled = false; }
// The real reset and delayed persistence are exercised in remember_off_test.cpp.
namespace remember {
bool resetCalled = false;
void resetToggle(bool& value){
    assert(&value == &vehicles::boostHotkeyEnabled);
    resetCalled = true;
    value = false;
}
}
namespace input { bool used; bool padUsed(int, void*){return used;} }
namespace keybinds { bool used; bool padUsed(int, void*){return used;} }
namespace ui {
enum class Hotkey { Menu, Other, SpeedBoost, Count };
struct {int pads[3], keys[3];} settings;
const char* hotkeyIniKey(Hotkey h){
    return h == Hotkey::SpeedBoost ? "speed_boost_key" : h == Hotkey::Menu ? "menu_key" : "other_key";
}
const char* hotkeyLabel(Hotkey h){return hotkeyIniKey(h);}
constexpr int kPadLT = 0x400, kPadRT = 0x800, kMenuPadAuto = 0x204;
"""
code += section(ui, "struct PadButton {", "\n};")
code += section(ui, "int bitCount(int m)", "return n == 2 || (n == 1 && !(c & kNoSingle));\n}")
for func in ("int padCombo(Hotkey h)", "std::string padComboName(int combo,", "int padComboFromName(",
             "bool padCombosClash(", "bool reservedPad("):
    code += section(ui, func)
code += r"""
}
struct Ini {
    bool present = false;
    std::map<std::string,std::string> values;
    bool load(int){return present;}
    std::string get(std::string k, std::string def){return values.count(k) ? values[k] : def;}
    void set(std::string k, std::string v){values[k] = v; present = true;}
} ini;
int path(){return 0;}
bool hotkeyUsesPad(int c, void*){
    for(int b : ui::settings.pads) if(ui::padCombosClash(c,b)) return true;
    return false;
}
auto& s = ui::settings;
"""
code += section(settings, "static std::string padIniKey(")
code += section(settings, "static void defaultBoostPad()")
code += "void load(){\n" + section(settings, "const bool fresh =", ";")
code += section(settings, "for (int i = 0; i < int(ui::Hotkey::Count); ++i) {  // pad combos",
                "if (fresh) defaultBoostPad();")
code += "}\nvoid save(){for(int i=0;i<3;++i) " + section(settings, "ini.set(padIniKey(", ";") + "}\n"
code += "void reset(){\n" + section(settings, "for (int& k : ui::settings.keys)", "save();") + "}\n"
code += "void clear(ui::Hotkey h){\n" + section(settings, "ui::settings.pads[int(h)] = 0;", "save();") + "}\n"
code += r"""
int main(){
    using H = ui::Hotkey;
    auto boost = []{return ui::padCombo(H::SpeedBoost);};
    load();
    assert(boost() == 0x40 && !vehicles::boostHotkeyEnabled);
    assert(ui::padComboName(boost(), false) == "L3");
    save();
    assert(ini.values["speed_boost_pad"] == "LS");
    s = {}; load(); assert(boost() == 0x40);
    clear(H::SpeedBoost); load(); assert(!boost() && ini.values["speed_boost_pad"] == "none");
    ini.values.erase("speed_boost_pad"); load(); assert(!boost());
    ini.set("speed_boost_pad", "LB+X"); load(); assert(boost() == 0x4100);
    save(); s = {}; load(); assert(boost() == 0x4100);
    ini.set("other_pad","LS+X"); ini.set("speed_boost_pad","LS"); load();
    assert(!boost() && ui::padCombo(H::Other) == 0x4040);
    vehicles::boostHotkeyEnabled = true;
    reset(); load(); assert(remember::resetCalled && boost() == 0x40 && !vehicles::boostHotkeyEnabled);
    keybinds::used = true; reset(); load(); assert(!boost());
    keybinds::used = false; input::used = true; reset(); load(); assert(!boost());
}
"""
with tempfile.TemporaryDirectory() as folder:
    Path(folder, "pad.cpp").write_text(code, encoding="utf8")
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "pad.cpp"], cwd=folder, check=True)
    subprocess.run([str(Path(folder, "pad.exe"))], cwd=folder, check=True)
print("Speed Boost fresh, existing, clear, save, reload, reset and conflict checks passed")
