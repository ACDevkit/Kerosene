"""Run python -I tests/speed_boost_test.py from an x64 VS developer prompt.

Compile the actual menu input and vehicle shortcut paths with isolated game state.
"""
from pathlib import Path
import subprocess
import tempfile

src = Path(__file__).resolve().parents[1] / "src"
ui = (src / "ui.cpp").read_text(encoding="utf8")
vehicles = (src / "vehicles.cpp").read_text(encoding="utf8")


def block(source, start, end="\n}"):
    i = source.index(start)
    return source[i:source.index(end, i) + len(end)] + "\n"


code = r"""
#include <windows.h>
#include <cassert>
#include <initializer_list>
enum Vehicle { None, Car, Bike, Truck, Plane, Helicopter, Boat, JetSki };
Vehicle boosted = None;
int boostCalls = 0;
float speed;
bool driver = true, flying = false, moving = false;
namespace game { bool exists(Vehicle v){return v != None;} int me(){return 1;} }
namespace ENTITY { float GET_ENTITY_SPEED(Vehicle){return 20;} }
namespace VEHICLE {
int GET_PED_IN_VEHICLE_SEAT(Vehicle, int seat){assert(seat == -1); return driver ? 1 : 2;}
void SET_VEHICLE_FORWARD_SPEED(Vehicle v, float s, bool){++boostCalls; boosted = v; speed = s;}
}
namespace noclip { bool active(){return flying;} bool ownsKey(int){return false;} }
namespace teleport { bool busy(){return moving;} }
namespace spooner { bool ownsKey(int){return false;} }
namespace ui {
enum class Hotkey { SpeedBoost, ReloadPlugins, FavoriteRow, Count };
enum class Layer { Suspect };
bool open, typing, g_capturing;
bool isOpen(){return open;}
bool textInputActive(){return typing;}
int binding, pressed, pad;
int hotkey(Hotkey h){return h == Hotkey::SpeedBoost ? binding : h == Hotkey::FavoriteRow ? 'F' : 0;}
bool keyPressed(int vk){return vk && vk == pressed;}
int padCombo(Hotkey){return pad;}
bool noclipSpeedKey(Hotkey){return false;}
bool underLarpMoreBetter(){return false;}
Layer layer(){return Layer::Suspect;}
int keyMods(int){return 0;}
constexpr int kModCtrl = 1, kPadLT = 0x400, kPadRT = 0x800;
WORD g_padNow, g_padPrev, g_padSwallow;
struct {int padWindow;} settings;
"""
code += block(ui, "const int kMenuNavKeys[]", "};")
code += block(ui, "constexpr WORD kPadNav =", ";")
code += ui[ui.index("int bitCount(int m)"):ui.index("bool comboPressed(int c) {")]
code += block(ui, "bool comboPressed(int c) {")
code += block(ui, "bool hotkeyPressed(Hotkey h) {")
code += block(ui, "bool hotkeyUsesKey(int vk) {") + "}\n"
code += block(vehicles, "bool boostHotkeyEnabled =", ";")
code += block(vehicles, "int g_boostStrength =")
code += "void tick(Vehicle v){\n" + block(vehicles, "    if (boostHotkeyEnabled && ui::hotkeyPressed", "speedBoost(v);")
code += r"""
}
void check(Vehicle v, bool expect) {
    boosted = None;
    speed = 0;
    boostCalls = 0;
    tick(v);
    assert(boostCalls == (expect ? 1 : 0));
    assert(boosted == (expect ? v : None));
    if (expect) assert(speed == 20 + g_boostStrength);
}
int main(){
    using namespace ui;
    assert(!boostHotkeyEnabled && g_boostStrength == 15);
    binding = pressed = 'K';
    check(Car, false);
    boostHotkeyEnabled = true;
    binding = 0;
    check(Car, false);
    for (bool browsing : {false, true}) {
        open = browsing;
        for (Vehicle v : {Car, Bike, Truck, Plane, Helicopter, Boat, JetSki}) {
            binding = pressed = 'K';
            check(v, true);
            pressed = 0;
            pad = g_padNow = 0x40;
            check(v, true);
            g_padPrev = g_padNow;
            check(v, false);
            pad = g_padNow = g_padPrev = 0;
        }
    }
    for (int k : kMenuNavKeys) { binding = pressed = k; check(Car, false); }
    for (int k : {VK_ADD, VK_DIVIDE, VK_OEM_2}) {
        binding = pressed = k;
        check(Car, false);
        assert(!hotkeyUsesKey(k));
    }
    binding = pressed = 'F';
    check(Car, false);
    binding = pressed = 0;
    pad = g_padNow = 1;
    check(Boat, false);
    open = false;
    check(Boat, true);
    open = true;
    pad = g_padNow = 0x40;
    binding = pressed = 'K';
    typing = true; check(Plane, false); typing = false;
    g_capturing = true; check(Plane, false); g_capturing = false;
    driver = false; check(Plane, false); driver = true;
    flying = true; check(Car, false); flying = false;
    moving = true; check(Car, false); moving = false;
    check(None, false);
    g_boostStrength = 50; check(Boat, true);
}
"""
with tempfile.TemporaryDirectory() as folder:
    Path(folder, "boost.cpp").write_text(code, encoding="utf8")
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "boost.cpp"], cwd=folder, check=True)
    subprocess.run([str(Path(folder, "boost.exe"))], cwd=folder, check=True)
print("Speed Boost keyboard, pad, menu and vehicle tests passed")
