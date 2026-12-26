#include "../src/rapid_extra.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>
int main() {
    using namespace rapidextra;
    struct V {float x,y,z;};
    V target{};
    for (V dir : {V{1,0,0},V{-1,0,0},V{0,-1,0},V{0,0,1}}) {
        assert(cameraTarget(V{0,0,0},V{0,-10,4},dir,target));
        assert(target.x==500*dir.x && target.y==-10+500*dir.y && target.z==4+500*dir.z);
    }
    assert(!cameraTarget(V{},V{},V{},target));
    assert(!cameraTarget(V{},V{500,0,0},V{1,0,0},target));
    drivebygate::Identity id{1,2,3,4,-1,123,drivebygate::Mapping::Driver};
    Mounted m;
    assert(!m.tick(id,17,0));
    assert(!m.tick(id,0,.01));
    assert(m.tick(id,17,.02));
    assert(!m.tick(id,17,.04));
    assert(m.tick(id,17,.09));
    assert(!m.tick(id,18,.20));
    assert(!m.tick(id,18,.30));
    for (int i=0;i<4;++i) {
        assert(!m.tick(id,0,1+i));
        assert(m.tick(id,17,1.1+i));
        if(i==0) ++id.item;
        if(i==1) ++id.vehicleA;
        if(i==2) ++id.actorA;
        if(i==3) {id.seat=1; id.mapping=drivebygate::Mapping::Passenger;}
        assert(!m.tick(id,17,1.3+i));
    }
    const uint32_t items[]={0x82ACE2D4,0xC24E18BF,0x517AB3F0,0x25EAE03C};
    for (auto w:items) {
        assert(throwable(w));
        assert(!rampagegate::eligibleCategory(10));
    }
    assert(!throwable(0) && !throwable(0x5595784F));
    puts("Rapid extra tests OK");
}
