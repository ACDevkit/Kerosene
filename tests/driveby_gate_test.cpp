#include "../src/driveby_gate.h"
#include <cstdio>
using namespace drivebygate;
static unsigned checks=0;
#define CHECK(x) do {++checks;if(!(x)){std::fprintf(stderr,"failed line %d: %s\n",__LINE__,#x);return 1;}}while(0)
int main() {
    Gate g;
    Identity id{1,2,3,4,-1,99,Mapping::Driver};
    auto step=[&](bool phys,bool logical,bool doing,bool allowed=true){return g.step(allowed,id,phys,logical,doing);};
    CHECK(!step(true,true,true)); // entry with a held action
    CHECK(!step(false,false,false));
    CHECK(!step(true,false,false)); // accelerator alone
    CHECK(!step(true,false,true)); // even a native drive-by pose is not attack
    CHECK(!step(true,true,false)); // game has not yet entered pose
    CHECK(step(true,true,true)); CHECK(step(true,true,true));
    CHECK(!step(true,false,true)); // actual logical release while RT remains held
    CHECK(!step(true,true,true));  // no fresh physical release
    CHECK(!step(false,false,true)); CHECK(step(true,true,true));
    CHECK(!step(true,true,false)); CHECK(!step(true,true,true)); // game's pose ended
    CHECK(!step(false,false,true)); CHECK(step(true,true,true));
    id.seat=0;id.mapping=Mapping::Passenger;
    CHECK(!step(true,true,true)); // moving seats invalidates active hold
    CHECK(!step(false,false,true)); CHECK(step(true,true,true));
    id.seat=1; CHECK(!step(true,true,true)); // same mapping, different seat
    CHECK(!step(false,false,true)); CHECK(step(true,true,true));
    id.actorB=10;CHECK(!step(true,true,true));CHECK(!step(false,false,true));CHECK(step(true,true,true));
    id.vehicleA=100;CHECK(!step(true,true,true));CHECK(!step(false,false,true));CHECK(step(true,true,true));
    id.item=100;CHECK(!step(true,true,true));CHECK(!step(false,false,true));CHECK(step(true,true,true));
    CHECK(!step(true,true,true,false));CHECK(!step(true,true,true)); // menu/focus/invalid scene
    CHECK(!step(false,false,true)); CHECK(step(true,true,true));
    g.reset();CHECK(!step(true,true,true)); // gap/enable-off resets
    CHECK(!step(false,false,true)); CHECK(!step(false,true,true));CHECK(!step(true,true,true)); // preexisting game action
    CHECK(!step(false,false,true)); CHECK(step(true,true,true));
    id.mapping=Mapping::Driver; CHECK(!step(true,true,true)); // wrong seat mapping
    id.mapping=Mapping::Passenger;CHECK(!step(true,true,true));
    CHECK(!step(false,false,true)); CHECK(step(true,true,true));
    id.seat=16;CHECK(!step(true,true,true));id.seat=1;
    CHECK(!step(true,true,true));
    CHECK(!step(false,false,true));CHECK(!step(true,true,false));CHECK(!step(true,false,true));CHECK(!step(true,true,true));
    CHECK(!step(false,false,false));CHECK(step(true,true,true));
    Identity invalid=id;invalid.vehicleA=invalid.vehicleB=0;CHECK(!g.step(true,invalid,true,true,true));
    invalid=id;invalid.actorA=invalid.actorB=0;CHECK(!g.step(true,invalid,true,true,true));
    invalid=id;invalid.item=0;CHECK(!g.step(true,invalid,true,true,true));
    CHECK(mappingForSeat(-2)==Mapping::None);CHECK(mappingForSeat(-1)==Mapping::Driver);
    for(int i=0;i<16;++i)CHECK(mappingForSeat(i)==Mapping::Passenger);
    CHECK(mappingForSeat(16)==Mapping::None);
    for(int i=-1;i<18;++i)CHECK(portableCategory(i)==(i>=0&&i<=7));
    // Stress verification: prohibit any activity without a valid scene and actual logical state.
    unsigned seed=17;
    for(int i=0;i<1000;++i) {
        seed=1664525u*seed+1013904223u;
        const bool p=(seed&0x10)!=0, a=(seed&0x20)!=0, d=(seed&0x40)!=0, ok=(seed&0x80)!=0;
        auto fired=step(p,a,d,ok);
        CHECK(!fired||(p&&a&&d&&ok));
    }
    std::printf("%u drive-by state/category/mapping checks passed\n",checks);
}
