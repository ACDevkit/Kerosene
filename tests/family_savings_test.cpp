// Standalone: cl /std:c++17 /EHsc tests/family_savings_test.cpp
#include "../src/family_savings.h"

#include <cstdio>

int main() {
    using namespace savings;
    int failed = 0;
    auto check = [&](bool ok, const char* what) {
        printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        failed += !ok;
    };
    Plan first;
    check(first.offer(kTiers[0], 1, 2, 5000, 1000) && first.total == 1000, "first deposit stays within the request");
    Plan full;
    check(full.offer(kTiers[0], 1, 2, 0, 1000) && !full.total, "no room in the current chapter");
    Plan next;
    check(next.offer(kTiers[0], 1, 2, 0, 100000) && next.offer(kTiers[1], 1, 2, 95000, 100000) && next.total == 95000,
          "newly opened tier works even with a full earlier tier");
    Plan multi;
    check(multi.offer(kTiers[1], 1, 2, 100, 500) && multi.offer(kTiers[0], 1, 2, 500, 500) &&
          multi.offer(kTiers[2], 1, 2, 250, 500) && multi.part[0] == 100 && multi.part[1] == 400 && !multi.part[2] &&
          multi.total == 500, "out-of-order offers share the same budget");
    check(!multi.offer(kTiers[0], 1, 2, 500, 500), "reject duplicate tiers");
    Plan bad;
    check(!bad.offer(0x5A709045u, 1, 2, 100, 100) && !bad.offer(0, 1, 2, 100, 100), "reject checking and unknown slots");
    check(!bad.offer(kTiers[0], 0, 2, 100, 100) && !bad.offer(kTiers[0], 1, 0, 100, 100) &&
          !bad.offer(kTiers[0], 1, 2, -1, 100), "reject missing owners and negative offers");
    Plan wide;
    for (auto id : kTiers) check(wide.offer(id, 1, 2, INT64_MAX, 999999999), "all five tier IDs are recognized");
    check(wide.total == 999999999, "large offers cannot overflow the request");
    check(booking(true, 0, 500, 500) == Booking::Confirmed, "exact savings delta confirms");
    check(booking(true, 50, 500, 50) == Booking::Waiting && booking(true, 50, 500, 250) == Booking::Waiting,
          "late or partial booking is not a success");
    check(booking(true, 50, 500, 49) == Booking::Changed && booking(true, 50, 500, 551) == Booking::Changed &&
          booking(false, 50, 500, 550) == Booking::Changed, "unexpected delta or changed inventory cannot confirm");
    return failed;
}
