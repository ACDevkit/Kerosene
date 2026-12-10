#include "larppad.h"

#include <cstdint>
#include <cstdio>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

#define CHECK_EQ_HEX(actual, expected)                                           \
    do {                                                                         \
        ++g_checks;                                                              \
        unsigned long long a_ = (unsigned long long)(actual);                    \
        unsigned long long e_ = (unsigned long long)(expected);                  \
        if (a_ != e_) {                                                          \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d: %s == %s (got 0x%llX, want 0x%llX)\n",      \
                        __FILE__, __LINE__, #actual, #expected, a_, e_);         \
        }                                                                        \
    } while (0)

namespace larp {
constexpr uint32_t MENU = 0x1, VIEW = 0x2, A = 0x4, B = 0x8, X = 0x10, Y = 0x20, UP = 0x40, DOWN = 0x80,
                   LEFT = 0x100, RIGHT = 0x200, LEFT_SHOULDER = 0x400, RIGHT_SHOULDER = 0x800,
                   LEFT_STICK = 0x1000, RIGHT_STICK = 0x2000, PS = 0x10000, MUTE = 0x20000;
}

namespace xi {
constexpr uint16_t DPAD_UP = 0x0001, DPAD_DOWN = 0x0002, DPAD_LEFT = 0x0004, DPAD_RIGHT = 0x0008,
                   START = 0x0010, BACK = 0x0020, LEFT_THUMB = 0x0040, RIGHT_THUMB = 0x0080,
                   LEFT_SHOULDER = 0x0100, RIGHT_SHOULDER = 0x0200, A = 0x1000, B = 0x2000, X = 0x4000,
                   Y = 0x8000;
}

struct Mapping {
    uint32_t larpBit;
    uint16_t xinputBit;
};

static const Mapping kMappings[] = {
    {larp::MENU, xi::START},
    {larp::VIEW, xi::BACK},
    {larp::A, xi::A},
    {larp::B, xi::B},
    {larp::X, xi::X},
    {larp::Y, xi::Y},
    {larp::UP, xi::DPAD_UP},
    {larp::DOWN, xi::DPAD_DOWN},
    {larp::LEFT, xi::DPAD_LEFT},
    {larp::RIGHT, xi::DPAD_RIGHT},
    {larp::LEFT_SHOULDER, xi::LEFT_SHOULDER},
    {larp::RIGHT_SHOULDER, xi::RIGHT_SHOULDER},
    {larp::LEFT_STICK, xi::LEFT_THUMB},
    {larp::RIGHT_STICK, xi::RIGHT_THUMB},
};

static larppad::Page makePage(uint32_t magic, uint32_t version, uint32_t buttons = 0, uint32_t menuOpen = 0,
                              uint32_t heartbeat = 0) {
    larppad::Page p{};
    p.magic = magic;
    p.version = version;
    p.buttons = buttons;
    p.menuOpen = menuOpen;
    p.heartbeat = heartbeat;
    return p;
}

static void test_each_bit_maps_alone() {
    for (const Mapping& m : kMappings) {
        uint16_t got = larppad::toXInput(m.larpBit);
        if (got != m.xinputBit) {
            ++g_failures;
            std::printf("FAIL %s:%d: toXInput(0x%X) got 0x%X, want 0x%X\n", __FILE__, __LINE__,
                        (unsigned)m.larpBit, (unsigned)got, (unsigned)m.xinputBit);
        }
        ++g_checks;
    }
}

static void test_unmapped_bits_contribute_nothing() {
    CHECK_EQ_HEX(larppad::toXInput(0), 0);
    CHECK_EQ_HEX(larppad::toXInput(larp::PS), 0);
    CHECK_EQ_HEX(larppad::toXInput(larp::MUTE), 0);
    CHECK_EQ_HEX(larppad::toXInput(larp::PS | larp::MUTE), 0);
    for (int bit = 14; bit < 32; ++bit) {
        uint32_t b = 1u << bit;
        uint16_t got = larppad::toXInput(b);
        ++g_checks;
        if (got != 0) {
            ++g_failures;
            std::printf("FAIL %s:%d: toXInput(0x%X) got 0x%X, want 0\n", __FILE__, __LINE__, (unsigned)b,
                        (unsigned)got);
        }
    }
    CHECK_EQ_HEX(larppad::toXInput(0xFFFFC000u), 0);
    CHECK_EQ_HEX(larppad::toXInput(larp::A | larp::PS), xi::A);
    CHECK_EQ_HEX(larppad::toXInput(larp::MENU | larp::MUTE | 0x80000000u), xi::START);
}

static void test_several_bits_or_together() {
    CHECK_EQ_HEX(larppad::toXInput(larp::RIGHT_SHOULDER | larp::LEFT), 0x0200 | 0x0004);
    CHECK_EQ_HEX(larppad::toXInput(larp::A | larp::B), xi::A | xi::B);
    CHECK_EQ_HEX(larppad::toXInput(larp::UP | larp::DOWN | larp::MENU | larp::VIEW),
                 xi::DPAD_UP | xi::DPAD_DOWN | xi::START | xi::BACK);

    uint32_t all = 0;
    for (const Mapping& m : kMappings) all |= m.larpBit;
    CHECK_EQ_HEX(larppad::toXInput(all), 0xF3FF);
    CHECK_EQ_HEX(larppad::toXInput(all | larp::PS | larp::MUTE), 0xF3FF);
    CHECK_EQ_HEX(larppad::toXInput(0xFFFFFFFFu), 0xF3FF);
}

static void test_valid_accepts_magic_with_version() {
    CHECK(larppad::valid(makePage(0x5A524F58u, 1)));
    CHECK(larppad::valid(makePage(larppad::kMagic, 1)));
    CHECK(larppad::valid(makePage(0x5A524F58u, 2)));
    CHECK(larppad::valid(makePage(0x5A524F58u, 1, 0xFFFFFFFFu, 1, 0xFFFFFFFFu)));
}

static void test_valid_rejects_wrong_magic_or_version_zero() {
    CHECK(!larppad::valid(makePage(0, 1)));
    CHECK(!larppad::valid(makePage(0x584F525Au, 1)));
    CHECK(!larppad::valid(makePage(0x584F525Au, 2)));
    CHECK(!larppad::valid(makePage(0x5A524F58u, 0)));
    CHECK(!larppad::valid(makePage(0, 0)));
}

static void test_hold_open_sets_menu_and_bumps_heartbeat() {
    larppad::Page p = makePage(larppad::kMagic, 1, 0, 0, 0);
    uint32_t before = p.heartbeat;
    larppad::hold(p, true);
    CHECK_EQ_HEX(p.menuOpen, 1);
    CHECK(p.heartbeat != before);

    for (int i = 0; i < 5; ++i) {
        uint32_t prev = p.heartbeat;
        larppad::hold(p, true);
        CHECK_EQ_HEX(p.menuOpen, 1);
        CHECK(p.heartbeat != prev);
    }

    larppad::Page w = makePage(larppad::kMagic, 1, 0, 0, 0xFFFFFFFFu);
    larppad::hold(w, true);
    CHECK_EQ_HEX(w.menuOpen, 1);
    CHECK(w.heartbeat != 0xFFFFFFFFu);
    uint32_t afterWrap = w.heartbeat;
    larppad::hold(w, true);
    CHECK(w.heartbeat != afterWrap);

    larppad::Page q = makePage(larppad::kMagic, 1, 0, 1, 1234);
    larppad::hold(q, true);
    CHECK_EQ_HEX(q.menuOpen, 1);
    CHECK(q.heartbeat != 1234u);
}

static void test_hold_closed_clears_menu() {
    larppad::Page p = makePage(larppad::kMagic, 1, 0, 1, 42);
    larppad::hold(p, false);
    CHECK_EQ_HEX(p.menuOpen, 0);

    larppad::Page q = makePage(larppad::kMagic, 1, 0, 0, 42);
    larppad::hold(q, false);
    CHECK_EQ_HEX(q.menuOpen, 0);

    larppad::Page r = makePage(larppad::kMagic, 1, 0, 0, 0);
    larppad::hold(r, true);
    larppad::hold(r, false);
    CHECK_EQ_HEX(r.menuOpen, 0);
}

static void test_hold_leaves_magic_version_buttons() {
    const uint32_t buttons = larp::A | larp::LEFT | larp::PS | 0x80000000u;
    for (int open = 0; open < 2; ++open) {
        larppad::Page p = makePage(larppad::kMagic, 2, buttons, 0, 7);
        for (int i = 0; i < 3; ++i) larppad::hold(p, open != 0);
        CHECK_EQ_HEX(p.magic, larppad::kMagic);
        CHECK_EQ_HEX(p.version, 2);
        CHECK_EQ_HEX(p.buttons, buttons);
    }

    larppad::Page p = makePage(larppad::kMagic, 1, 0xFFFFFFFFu, 0, 0xFFFFFFFFu);
    larppad::hold(p, true);
    larppad::hold(p, false);
    CHECK_EQ_HEX(p.magic, larppad::kMagic);
    CHECK_EQ_HEX(p.version, 1);
    CHECK_EQ_HEX(p.buttons, 0xFFFFFFFFu);
}

int main() {
    test_each_bit_maps_alone();
    test_unmapped_bits_contribute_nothing();
    test_several_bits_or_together();
    test_valid_accepts_magic_with_version();
    test_valid_rejects_wrong_magic_or_version_zero();
    test_hold_open_sets_menu_and_bumps_heartbeat();
    test_hold_closed_clears_menu();
    test_hold_leaves_magic_version_buttons();

    std::printf("larppad: %d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
