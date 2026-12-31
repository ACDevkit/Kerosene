// KERO's button asks the vehicle's radio to tune. No current station hash
// (off/unreported) isn't proof that there is no vehicle.
// cl /nologo /std:c++17 /EHsc /W4 /WX tests\kero_play_test.cpp /Fe:build\kero_play_test.exe
#include "../src/kero_play.h"
#include <iostream>
int main() {
    using namespace kero_play;
    int passed=0, failed=0, reads=0, tunes=0;
    uint32_t current=0, sent=0;
    bool accepted=true;
    const uint32_t target=0xBE6B6F99;
    auto read=[&]{++reads;return current;};
    auto tune=[&](uint32_t hash){++tunes;sent=hash;return accepted;};
    auto check=[&](bool ok,const char* why){if(ok)++passed;else{++failed;std::cerr<<"FAIL "<<why<<'\n';}};
    auto a=request(false,target,read,tune);
    check(a.result==Result::NoVehicle && reads==0 && tunes==0,"no car means no radio API calls");
    a=request(true,target,read,tune);
    check(a.result==Result::Tuned && a.previous==0 && tunes==1 && sent==target,"valid vehicle with zero current station still tunes");
    current=0x1234; accepted=false;
    a=request(true,target,read,tune);
    check(a.result==Result::Refused && a.previous==current && tunes==2,"actual tuning refusal is not no-vehicle");
    current=0; accepted=false;
    a=request(true,target,read,tune);
    check(a.result==Result::Refused && a.previous==0 && tunes==3,"zero hash plus refusal reports real refusal");
    current=0x5678; accepted=true;
    a=request(true,target,read,tune);
    check(a.result==Result::Tuned && a.previous==current && tunes==4,"regular radio selection unchanged");
    int stockCalls=0, nativeCalls=0;
    auto stock=[&](uint32_t hash){++stockCalls; return hash==0x1234;};
    auto native=[&](uint32_t hash){++nativeCalls; return hash==target;};
    check(kero_play::tune(true,target,stock,native) && nativeCalls==1 && stockCalls==0,"native station bypasses stock hash API");
    check(!kero_play::tune(true,0x1234,stock,native) && nativeCalls==2 && stockCalls==0,"native refusal never falls back to stock hash API");
    check(kero_play::tune(false,0x1234,stock,native) && nativeCalls==2 && stockCalls==1,"stock and addon station keeps stock API");
    current=target; accepted=true;
    int onReads=0;
    a=request(true,target,read,tune,[&]{++onReads;return true;});
    check(a.result==Result::AlreadyTuned && tunes==4 && onReads==1,"already receiving native station requires no override");
    a=request(true,target,read,tune,[&]{++onReads;return false;});
    check(a.result==Result::Tuned && tunes==5 && onReads==2,"same hash but radio off still requests tune");
    current=0x4567;
    a=request(true,target,read,tune,[&]{++onReads;return true;});
    check(a.result==Result::Tuned && tunes==6 && onReads==2,"different station does not need radio state query");
    std::cout<<passed<<" tune button checks passed, "<<failed<<" failed\n";
    return failed?1:0;
}
