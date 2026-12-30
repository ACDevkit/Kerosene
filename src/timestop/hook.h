// The game's pose function with held skeletons put in front of it (hook.cpp). Script thread, all of it.
#pragma once
namespace posehold {
#if defined(_WIN32) && defined(_MSC_VER) && !defined(KEROSENE_NO_VEHICLE_AUDIO)  // as the drivetrain's: a build with SafetyHook
// PASS: the game's pose function. KEPT: room for a pointer that the next copy of Kerosene finds again, zero at first. True too when it's in already.
bool install(void* pass, void* kept);
void uninstall();  // before the module goes: the game's function runs as if there were no hook, and nobody is left in here. Doesn't wait
bool hold(const void* skeleton);
void letGo(const void* skeleton);
void letAllGo();
int held();
int faults();              // skeletons that couldn't be read
#else
inline bool install(void*, void*) { return false; }
inline void uninstall() {}
inline bool hold(const void*) { return false; }
inline void letGo(const void*) {}
inline void letAllGo() {}
inline int held() { return 0; }
inline int faults() { return 0; }
#endif
}  // namespace posehold
