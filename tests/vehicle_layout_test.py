"""Exercise the menu builders with game callbacks removed and a recording menu (VS developer prompt)."""
from pathlib import Path
import re
import subprocess
import tempfile

src = Path(__file__).resolve().parents[1] / "src"
vehicles, custom, shop = [(src / f).read_text(encoding="utf8") for f in ("vehicles.cpp", "vehcustom.cpp", "vehshop.cpp")]


def block(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i)]


def mock_callbacks(text):
    # Leave the actual row declarations, links and conditional grouping intact.
    return re.sub(r"\[\w*\]\s*\{(?:[^{}]|\{[^{}]*\})*\}", "0", text)


top = block(vehicles, 'ui::get(id)\n        .action("Instant Repair"', 'std::vector<std::string> gripOptions')
first = block(vehicles, 'm\n        .action("Mod Shop Anywhere"', '\n    });')
perf = block(vehicles, 'ui::get(perfM)\n        .link("Handling Tuner"', 'ui::get(jumpM)')
nitro = block(custom, 'void addNitrous(', 'void tick(')
root = block(shop, 'void buildRoot(', '}  // namespace')
rebuild = block(shop, 'first(m);', '\n    };')
assert 'paintM).rememberAs = "vehicle_mods"' in custom
for filename in ("favorites.cpp", "keybinds.cpp"):
    assert "vehicleRoutes::migrate(" in (src / filename).read_text(encoding="utf8")

code = r"""
#include <algorithm>
#include <cassert>
#include <string>
#include <vector>
using namespace std;
namespace i18n {string tr(string s){return "translated:"+s;}}
#include "vehicle_routes.h"
namespace ui {
struct Menu {
    vector<string> rows;
    string remembered;
    template<class... T> Menu& action(string s,T...){rows.push_back(s);return *this;}
    template<class... T> Menu& link(string s,T...){return action(s);}
    template<class... T> Menu& toggle(string s,T...){return action(s);}
    template<class... T> Menu& list(string s,T...){return action(s);}
    template<class... T> Menu& integer(string s,T...){return action(s);}
    template<class... T> Menu& info(T...){return *this;}
    Menu& rememberUnder(string s){assert(rows.back()=="Unlimited Nitrous");remembered=s;return *this;}
    Menu& exp(){return *this;}
    Menu& quietRestore(){return *this;}
    Menu& na(){return *this;}
    Menu& markNew(string){return *this;}
    Menu& indicator(int){return *this;}
    Menu& val(int){return *this;}
} menus[3];
Menu& get(int n){return menus[n];}
}
namespace game {bool exists(int n){return n;}}
namespace util {string fmt(const char*,size_t){return "";}}
namespace tires {bool neverOffered(int){return false;}}
namespace personalVehicle {int replace;}
namespace keroradio {int buildMenu(){return 0;}}
namespace vtuner {int buildMenu(){return 0;}}
namespace surfaceGrip {int mode;bool usable(){return true;}}
int g_armour,g_wheels,g_groupPage,kGroupCount=3,kWheels=2;
int g_power,g_topSpeed,g_brake,nitrousState;
int id=0,perfM=1,shop=2,paint,drivetrain,protM,jumpM,fuelM,speedo,saved,autoDrive;
bool g_missing,g_everything,g_unlimited;
string powers,gripOptions,kBrakeNames[1],kGroups[]={"Performance","Body","Wheels & Tires"};
struct Car {int v;bool readable;vector<unsigned> slots;} current;
const Car& car(bool){return current;}
int groupOf(int s){return s;}
void load(){}
string carName(){return "";}
namespace vcustom {
""" + mock_callbacks(nitro) + """
}
""" + mock_callbacks(root) + """
void first(ui::Menu& m){
""" + mock_callbacks(first) + """
}
void build(ui::Menu& m){
""" + rebuild + """
}
int main(){
""" + mock_callbacks(top + perf) + r"""
    using Rows=vector<string>;
    assert((ui::get(id).rows==Rows{"Instant Repair","Flip Upright","Mod Shop","Performance","Drivetrain & Sound",
        "Protection & Repair","Vehicle Jump","Fuel & Keys","Speedometer","Saved Vehicles",
        "Make It My Personal Vehicle","Auto Drive","KERO Radio","Delete Current Vehicle"}));
    auto& p=ui::get(perfM);
    assert(p.remembered=="vehicle_mods");
    for(string key:{"Nitrous","Unlimited Nitrous","Refill Nitrous","Speed Boost"})
        assert(count(p.rows.begin(),p.rows.end(),key)==1);
    auto& m=ui::get(shop);
    for(Car c:vector<Car>{{0,false,{}},{1,true,{0,1,2,2}},{1,false,{}},{0,false,{}}}){
        current=c;m.rows.clear();build(m);
        Rows expected={"Mod Shop Anywhere","Paint","Next Preset","Previous Preset","Remove Tracker","Police Siren","Remove Police Siren"};
        if(c.v){
            for(auto s:{"Full Upgrade","Back to Stock","Random Look","Vehicle Armour"})expected.push_back(s);
            if(!c.slots.empty()){expected.push_back("Performance");expected.push_back("Body");}
        }
        expected.push_back("Wheels & Tires");
        if(c.v)expected.push_back("Show Every Slot");
        assert(m.rows==expected);
    }
    for(string key:{"Nitrous","Unlimited Nitrous","Refill Nitrous","Police Siren","Remove Police Siren","translated:Remove Tracker","Paint"}){
        string page="vehicle_mods";Rows path={"Vehicle","Vehicle Modifications"};
        vehicleRoutes::migrate(page,key,&path);
        const bool nitro=key.find("Nitrous")!=string::npos;
        assert(page==(nitro?"vehicle_performance":"vehicle_shop"));
        assert(path[1]==(nitro?"Performance":"Mod Shop"));
        auto& rows=nitro?p.rows:m.rows;
        assert(count(rows.begin(),rows.end(),key)==1);
    }
    string page="vehicle_wheels",key="Tires";
    Rows path={"Vehicle","Wheels & Tires","Tires"};
    for(int n=0;n<2;++n)vehicleRoutes::migrate(page,key,&path);
    assert((path==Rows{"Vehicle","Mod Shop","Wheels & Tires","Tires"}));
    page="Vehicle";key="Mod Shop Anywhere";vehicleRoutes::migrate(page,key);
    assert(page=="vehicle_shop");
    page="vehicle_options";key="Vehicle Modifications";vehicleRoutes::migrate(page,key);
    assert(key=="Mod Shop");
    path={"Vehicle","Vehicle Modifications","Paint"};page="vehicle_paint";key="Primary";
    vehicleRoutes::migrate(page,key,&path);assert(path[1]=="Mod Shop" && path.back()=="Paint");
}
"""
with tempfile.TemporaryDirectory() as folder:
    Path(folder, "layout.cpp").write_text(code, encoding="utf8")
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/I"+str(src), "layout.cpp"], cwd=folder, check=True)
    subprocess.run([str(Path(folder, "layout.exe"))], cwd=folder, check=True)
print("Vehicle order, Mod Shop rebuilds, Performance, saved routes and remembered key passed")
