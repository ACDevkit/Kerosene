// Kerosene - the phone app: the whole menu as an app on the in-game phone, with quick switches on its first page. The tile,
// the keys and what is shown are phoneapp.cpp's, the drawing phoneapp_ui.cpp's.
#pragma once

namespace phoneapp {
void tick(double now);  // UI fiber, after ui::tick
void shutdown();        // DllMain's detach: the painter is told to stop
}  // namespace phoneapp
