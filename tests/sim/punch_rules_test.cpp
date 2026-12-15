#include <cassert>
#include <cstdio>
#include "types.h"
#include "punch_rules.h"

int main() {
    using namespace punch;
    const Entity v{7, 0};
    const Sample first{v, 1000, {1, 1, 1}};
    Sample dent{v, 1000, {.988f, 1, 1, true}};
    auto test = [](const Sample* prev, Sample cur, bool nearBody = true, bool shot = false) {
        return landed(prev, cur, true, false, false, nearBody, shot, 5);
    };
    assert(!test(nullptr, dent));
    assert(test(&first, dent));
    assert(!test(&dent, dent));
    assert(!test(&first, dent, true, true));
    assert(!test(&first, dent, false));
    Sample other = dent;
    other.v.player = false;
    assert(!test(&first, other));
    other.v.touch = true;
    assert(!test(&first, other));
    other.v.player = true;
    assert(test(&first, other, false));
    Sample flagged = first;
    flagged.v.player = true;
    assert(test(&first, flagged));
    assert(!test(&flagged, flagged));
    assert(test(&flagged, dent));
    Sample engine = flagged;
    engine.v.engine = .99f;
    assert(test(&flagged, engine));
    Sample hp = flagged;
    hp.hp--;
    assert(test(&flagged, hp));
    flagged.fired = 4.85;
    assert(!test(&flagged, hp));
    assert(!landed(&first, dent, false, true, true, true, false, 5));
    assert(landed(&first, hp, false, true, true, true, false, 5));
    assert(!landed(&first, hp, false, false, false, false, false, 5));
    // Same displacement, different actions. The blocker follows only the held ped through a release.
    Sample held = hp;
    auto pedHit = [&] { return landed(&first, held, false, true, true, true, false, 5); };
    held.pair.observe(1, .80f, 0.f, true, true, true);
    assert(!pedHit());
    held.pair.observe(1.12, .74f, .5f, true, true, false);
    assert(!pedHit());
    held.pair.observe(1.6, .72f, .6f, true, true, false);
    assert(pedHit());
    held.pair.blocked = true;
    assert(test(&first, held));  // independent vehicle path
    held.pair.observe(2, .42f, 6.32f, true, true, false);
    assert(!pedHit());
    held.pair.observe(3, .42f, .7f, true, true, false);
    assert(pedHit());
    held.pair.observe(4, .34f, 0, true, false, false);
    held.pair.observe(4.55, .34f, 0, true, true, false);
    assert(!pedHit());
    held.pair.observe(4.672, .34f, .41f, true, false, false);
    held.pair.observe(4.794, .38f, .84f, true, false, false);
    held.pair.observe(5.161, .71f, 1.32f, true, true, false);
    assert(!pedHit());
    held.pair.observe(5.35, .71f, 1.32f, true, true, false);
    assert(pedHit());
    held.pair.observe(6, .72f, 0, true, true, true);
    held.pair.observe(6.10, 2.2f, 0, false, false, false);
    held.pair.observe(6.30, .73f, .5f, true, true, false);
    assert(pedHit());
    // A slap marks the player as the source but can leave HP unchanged.
    Sample light = first;
    light.v.player = light.lightStrike = true;
    assert(landed(&first, light, false, true, true, true, false, 7));
    assert(!landed(&light, light, false, true, true, true, false, 7));
    assert(!landed(&first, light, false, true, false, true, false, 7));
    assert(!landed(&first, light, false, true, true, true, true, 7));
    light.pair.observe(7, .8f, 1.f, true, true, true);
    assert(!landed(&first, light, false, true, true, true, false, 7));
    Runner a{{1.7f,0,0}, 4.f, 5., true}, b{{1.35f,0,0}, 0.f, 5.1, true};
    Sample contact = first;
    contact.v.touch = true;
    approach(contact, &first, a, b, .7f, .35f);
    assert(test(&first, contact));
    Sample still = first;
    still.v.touch = true;
    approach(still, &contact, a, b, .7f, .35f);
    assert(!test(&contact, still));
    approach(still, &first, a, b, .35f, .35f);
    assert(!test(&first, still));  // passing parallel to a vehicle
    a.speed = 0;
    approach(still, &first, a, b, .7f, .35f);
    assert(!test(&first, still));
    a.speed = 4;
    b.onFoot = false;
    approach(still, &first, a, b, .7f, .35f);
    assert(!test(&first, still));
    int cases = 0;
    for (float halfLength : {1.1f, 2.6f, 6.5f, 11.f}) {
        const Vector3 lo{-1.15f,-halfLength,-.7f}, hi{1.15f,halfLength,1.4f};
        for (int i = 0; i < 360; ++i) {
            const float a = i * 0.01745329252f;
            const float x = std::cos(a), y = std::sin(a);
            const float surface = 1.f / std::max(std::abs(x) / hi.x, std::abs(y) / hi.y);
            const Vector3 pos{x * (surface + 1), y * (surface + 1), .5f};
            assert(test(&first, dent, gap(pos, lo, hi) <= reach));
            ++cases;
        }
        assert(gap({0,halfLength + 2.5f,0}, lo, hi) > reach);
        assert(gap({0,0,5}, lo, hi) > reach);
    }
    std::printf("OK - %d approach angles and sizes, damage sources, stale flags, contact, shots and repeats\n", cases);
}
