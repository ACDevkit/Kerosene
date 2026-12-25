// Kerosene - the phone app: the whole menu as an app on the in-game phone, with quick switches on its first page. The tile,
// the keys and what is shown are phoneapp.cpp's, the drawing phoneapp_ui.cpp's.
#pragma once

namespace phoneapp {
void tick(double now);  // UI fiber, after ui::tick
void shutdown();        // DllMain's detach: the painter is told to stop
void stop();            // Unload Kerosene, or before a reload: the tile and the picture go (script thread)
bool inFront();         // UI fiber: the app is open, so an addon's stays closed (addon_phone.inl)
unsigned cleared();     // how often something was taken off the phone's screen here: ViceHook takes off any picture of Kerosene's, an addon's too
int shownRow(int menu, int index, int by = 0);  // the row the phone shows as picked for this one (itself, or the next where it leaves it out), or BY rows on
}  // namespace phoneapp
