#include "../src/kero_backend.h"
#include <cassert>
#include <iostream>
int main() {
    using namespace kero_backend;
    int probes=0;
    auto yes=[&]{++probes;return true;};
    auto no=[&]{++probes;return false;};
    // No unsafe probe when a prerequisite is missing.
    assert(choose(false,true,true,true,true,true,yes)==Path::Standard && probes==0);
    assert(choose(true,false,true,true,true,true,yes)==Path::Standard && probes==0);
    assert(choose(true,true,false,true,true,true,yes)==Path::Standard && probes==0);
    assert(choose(true,true,true,false,true,true,yes)==Path::Standard && probes==0);
    assert(choose(true,true,true,true,false,true,yes)==Path::Standard && probes==0);
    assert(choose(true,true,true,true,true,false,yes)==Path::Standard && probes==0);
    // Same exact layout and capabilities, independent of loader name.
    assert(choose(true,true,true,true,true,true,yes)==Path::Native && probes==1);
    assert(choose(true,true,true,true,true,true,no)==Path::Standard && probes==2);
    int nativeReads=0;
    auto known=[&]{++nativeReads;return uint32_t(0xBE6B6F99);};
    assert(current(0x1234,true,true,known)==0x1234 && nativeReads==0);
    assert(current(0,false,true,known)==0 && nativeReads==0);
    assert(current(0,true,false,known)==0 && nativeReads==0);
    assert(current(0,true,true,known)==0xBE6B6F99 && nativeReads==1);
    std::cout << "12 backend compatibility checks passed\n";
}
