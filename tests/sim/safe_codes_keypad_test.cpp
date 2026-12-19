#include "safe_codes_keypad_rules.h"

#include <array>
#include <cassert>
#include <cstdio>

using namespace safecodes::keypad;

int main() {
    constexpr uintptr_t fiber = 0x10000;
    constexpr uint32_t lock = 0x1234;
    PendingKeypad pending;
    pending.observe(0x7A953B, fiber, kKeyCodeInteraction, lock);
    assert(!pending.consume(kReadKeypadCombination, fiber, lock));

    pending.observe(kObjectKeypadSetup, fiber, kKeyCodeInteraction, lock);
    assert(!pending.consume(0x019F77, fiber, lock));  // A bank note reading the same lock.
    assert(!pending.consume(kReadKeypadCombination, fiber + 1, lock));
    assert(pending.consume(kReadKeypadCombination, fiber, lock));
    assert(!pending.consume(kReadKeypadCombination, fiber, lock));

    pending.observe(kNamedKeypadSetup, fiber, kKeyCodeInteraction, lock);
    assert(!pending.consume(kReadKeypadCombination, fiber, lock + 1));
    assert(!pending.consume(kReadKeypadCombination, fiber, lock));
    pending.observe(kNamedKeypadSetup, fiber, kKeyCodeInteraction, lock);
    assert(pending.consume(kReadKeypadCombination, fiber, lock));
    pending.observe(kNamedKeypadSetup, fiber, 0, lock);
    assert(!pending.consume(kReadKeypadCombination, fiber, lock));

    constexpr std::array<uint32_t, 8> longPin{0, 0, 1, 2, 3, 4, 5, 6};
    assert(decodePin(encodePin(longPin.data(), 8)) == "00123456");
    assert(decodePin(encodePin(longPin.data(), 3)) == "001");
    assert(encodePin(longPin.data(), 2) == 0 && encodePin(longPin.data(), 9) == 0);
    assert(encodePin(nullptr, 4) == 0 && decodePin(0).empty());

    constexpr std::array<uint32_t, 5> original{0, 1, 8, 1, 5};
    assert(decodePin(encodePin(original.data(), 4)) == "0181");
    const std::array<uint32_t, 4> invalid{0, 1, 8, 10};
    assert(encodePin(invalid.data(), 4) == 0);
    std::puts("OK - original digits, leading zeroes and both keypad contexts");
}
