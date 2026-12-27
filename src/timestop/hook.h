// The game's pose function with held skeletons put in front of it (hook.cpp). Script thread, all of it.
#pragma once
namespace posehold {
#if defined(_WIN32) && defined(_MSC_VER) && !defined(KEROSENE_NO_VEHICLE_AUDIO)  // as the drivetrain's: a build with SafetyHook
bool install(void* pass);  // PASS: the game's pose function. True too when it's in already
void uninstall();          // before the module goes: the game's own code back, and nobody left in here
bool hold(const void* skeleton);
void letGo(const void* skeleton);
void letAllGo();
int held();
int faults();              // skeletons that couldn't be read
#else
inline bool install(void*) { return false; }
inline void uninstall() {}
inline bool hold(const void*) { return false; }
inline void letGo(const void*) {}
inline void letAllGo() {}
inline int held() { return 0; }
inline int faults() { return 0; }
#endif
}  // namespace posehold
