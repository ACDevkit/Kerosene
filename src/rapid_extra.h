#pragma once
#include "driveby_gate.h"
#include "rampage_gate.h"

namespace rapidextra {
// Aim at a point on the rendered camera's centre ray, even during free look.
template<class V> bool cameraTarget(V from,V cam,V dir,V& target) {
    if (!rampagegate::validRay(cam.x,cam.y,cam.z,dir.x,dir.y,dir.z)) return false;
    const float x=cam.x-from.x,y=cam.y-from.y,z=cam.z-from.z;
    if (!(x*x+y*y+z*z<100.f*100.f)) return false;
    target.x=cam.x+500.f*dir.x;
    target.y=cam.y+500.f*dir.y;
    target.z=cam.z+500.f*dir.z;
    return true;
}
inline bool throwable(uint32_t w) {
    return w==0x82ACE2D4u || w==0xC24E18BFu || w==0x517AB3F0u || w==0x25EAE03Cu;
}
struct Mounted {
    drivebygate::Gate gate;
    uint32_t action=0;
    double next=0;
    bool tick(const drivebygate::Identity& id,uint32_t input,double now) {
        if (!(gate.context==id)) { action=0; next=0; }
        if (action && input && action!=input) gate.reset();
        action=input;
        // The game action itself is the trigger, including custom aircraft bindings.
        if (!gate.step(true,id,input!=0,input!=0,true) || now<next) return false;
        next=now+.065;
        return true;
    }
};
}
