// Kerosene - NPC Clothing: who takes its hooks out when Kerosene is unloaded (npcclothes.cpp). The unload handler does it while the
// menu's own thread is gone already, else that thread on its way out: one of them, always, and never both. Only then can the next copy
// start. The DLL's own end isn't waited for: ViceHook can keep an old copy in memory for good, and that end then never comes.
#pragma once
#include <atomic>

struct Leaving {
    std::atomic<bool> stop{false};
    bool asked() { stop = true; return ended && !gone.exchange(true); }  // the unload handler; true: take them out now
    bool over() { ended = true; return stop && !gone.exchange(true); }   // the thread has put in all it will; true: the same

private:
    std::atomic<bool> ended{false}, gone{false};
};
