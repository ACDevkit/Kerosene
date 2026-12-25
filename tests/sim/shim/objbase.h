// COM, for phoneapp.cpp in the simulator: nothing to start.
#pragma once
#include "windows.h"
#define COINIT_MULTITHREADED 0
#ifndef SUCCEEDED
#define SUCCEEDED(hr) ((hr) >= 0)
#endif
inline long CoInitializeEx(void*, unsigned) { return 0; }
inline void CoUninitialize() {}
