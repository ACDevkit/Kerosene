#pragma once

#include <cstdint>

namespace savings {
// Phone Savings on 1.0.2.1. The game decides which of these tiers are open
// and how much fits today. A checking slot must never receive a savings credit.
constexpr uint32_t kAccount = 0x54A4FBDBu;
constexpr uint32_t kTiers[] = {0x937A1270u, 0x788D0627u, 0xA4373F43u, 0x8D339A67u, 0x3AFC3978u};
constexpr unsigned kCount = sizeof(kTiers) / sizeof(*kTiers);

// Validate the whole offer before submitting any changes. The game can offer
// more than we asked for, across several tiers or in just one.
struct Plan {
    unsigned count = 0, seen = 0;
    int64_t part[kCount] = {}, total = 0;

    bool offer(uint32_t slot, uint64_t ownerLo, uint64_t ownerHi, int64_t room, int64_t request) {
        unsigned i = 0;
        while (i < kCount && kTiers[i] != slot) ++i;
        if (i == kCount || (seen & (1u << i)) || !ownerLo || !ownerHi || room < 0 || request < total) return false;
        seen |= 1u << i;
        const int64_t take = room < request - total ? room : request - total;
        part[count++] = take;
        total += take;
        return true;
    }
};

enum class Booking { Waiting, Confirmed, Changed };
inline Booking booking(bool samePurse, int64_t before, int64_t paid, int64_t now) {
    if (!samePurse || before < 0 || paid <= 0 || now < before || now - before > paid) return Booking::Changed;
    return now - before == paid ? Booking::Confirmed : Booking::Waiting;
}
}  // namespace savings
