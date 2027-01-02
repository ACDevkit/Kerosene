#include "../src/rampage_gate.h"
#include <cassert>
#include <iostream>
#include <limits>
int main() {
 using rampagegate::Gate; Gate g; unsigned n=0;
 auto check=[&](bool enabled,bool eligible,bool held,bool attack,unsigned w,bool expected){assert(g.tick(enabled,eligible,held,attack,w)==expected);++n;};
 check(true,true,true,true,1,false); check(true,true,false,false,1,false); check(true,true,true,false,1,false);
 check(true,true,true,true,1,true); for(int i=0;i<60;++i)check(true,true,true,false,1,true);
 check(true,true,false,false,1,false); check(true,true,true,true,1,true);
 check(true,true,true,true,2,false); check(true,true,true,true,2,false); check(true,true,false,false,2,false); check(true,true,true,true,2,true);
 check(true,false,true,true,2,false); check(true,true,true,true,2,false); check(true,true,false,false,2,false); check(true,true,true,true,2,true);
 check(false,true,true,true,2,false); check(true,true,true,true,2,false); check(true,true,false,false,2,false); check(true,true,true,true,2,true);
 check(true,true,true,true,0,false);check(true,true,true,true,2,false);
 g.reset();check(true,true,true,true,2,false);check(true,true,false,false,2,false);check(true,true,true,true,2,true);
 assert(rampagegate::validRay(0,0,0,1,0,0));assert(!rampagegate::validRay(0,0,0,0,0,0));assert(!rampagegate::validRay(0,0,0,2,0,0));assert(!rampagegate::validRay(std::numeric_limits<float>::quiet_NaN(),0,0,1,0,0));
 std::cout << n << " state cases and 4 camera validity cases passed\n";
}
