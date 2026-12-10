#include "larppad.h"

namespace larppad {

uint16_t toXInput(uint32_t buttons) {
    static const struct { uint32_t larp; uint16_t xinput; } kMap[] = {
        {0x0001, 0x0010}, {0x0002, 0x0020}, {0x0004, 0x1000}, {0x0008, 0x2000}, {0x0010, 0x4000},
        {0x0020, 0x8000}, {0x0040, 0x0001}, {0x0080, 0x0002}, {0x0100, 0x0004}, {0x0200, 0x0008},
        {0x0400, 0x0100}, {0x0800, 0x0200}, {0x1000, 0x0040}, {0x2000, 0x0080},
    };
    uint16_t out = 0;
    for (const auto& m : kMap)
        if (buttons & m.larp) out |= m.xinput;
    return out;
}

bool valid(const Page& p) { return p.magic == kMagic && p.version >= 1; }

void hold(Page& p, bool open) {
    p.menuOpen = open ? 1u : 0u;
    if (open) ++p.heartbeat;  // larp lets go of the pad a second after the heartbeat stops
}

}  // namespace larppad
