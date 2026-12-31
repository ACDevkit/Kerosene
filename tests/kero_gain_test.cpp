#include "../src/kero_gain.h"
#include <cassert>
#include <cmath>
#include <limits>
#include <iostream>
int main() {
    using namespace kero_gain;
    auto near=[](float a,float b){return std::abs(a-b)<1e-5f;};
    auto effective=[](Gain g){return g.pcm*std::pow(10.f,g.mixerDb/20.f);};
    assert(maxPercent(false)==100);
    assert(maxPercent(true)==200);
    assert(near(effective(native(0)),0));
    assert(near(effective(native(.5f)),.2125f));
    assert(near(effective(native(1)),.425f));
    assert(near(effective(native(1.5f)),1.2125f));
    assert(near(effective(native(2)),2.0f));
    assert(near(native(2).pcm,1.0f));
    assert(near(native(2).mixerDb,6.0206f));
    assert(near(effective(native(4)),2.0f));
    assert(near(effective(native(-1)),0));
    assert(near(effective(native(std::numeric_limits<float>::quiet_NaN())),0));
    assert(near(native(1).mixerDb,0));
    assert(near(legacy(2),1));
    assert(near(legacy(.25f),.25f));
    for(int p=0;p<=200;++p){auto g=native(p/100.f);assert(g.pcm>=0 && g.pcm<=1 && g.mixerDb>=0 && g.mixerDb<=6.021f);if(p)assert(effective(g)>=effective(native((p-1)/100.f)));}
    std::cout << "15 volume calibration checks and 201 monotonic gain steps passed\n";
}
