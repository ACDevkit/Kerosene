#pragma once
// Drive Underwater (0.15.1, the row is on Vehicle > Lights & Tricks): the car or bike you drive goes under and drives on
// the sea bed. Its hook on the game's water question is in drivetrain/water_question.inl. Game build 1.0.2.1 only.

namespace underwater {
#if defined(_WIN32) && defined(_MSC_VER) && !defined(KEROSENE_NO_VEHICLE_AUDIO)
bool usable();                    // game build 1.0.2.1, and its water code starts as known
bool tick(bool on, double now);   // every frame; false: it couldn't start, so the row goes off
void cancel();                    // the game's code as it was (waits for the game's threads)
#else
// The simulator and builds without the game hooks have no water question to answer.
inline bool usable() { return false; }
inline bool tick(bool, double) { return false; }
inline void cancel() {}
#endif
}  // namespace underwater
