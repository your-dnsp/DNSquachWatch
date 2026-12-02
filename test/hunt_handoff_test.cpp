#include "hunt_handoff.h"
#include <cassert>
#include <cstdio>

int main() {
    constexpr uint8_t target[6] = {2, 1, 2, 3, 4, 5};
    constexpr uint8_t near[6] = {2, 1, 2, 3, 4, 6};
    constexpr uint8_t other[6] = {2, 1, 2, 3, 4, 7};
    constexpr uint8_t simulated[6] = {2, 1, 2, 0xDD, 0xDD, 0xDD};
    HuntHandoff h;
    HuntHandoff::Offer offer{};
    h.reset(RAW_KIND_APPLE);
    assert(!h.enabled());
    h.reset(RAW_KIND_IPHONE);
    h.targetSeen(1000, -50);
    h.observe(near, RAW_KIND_IPHONE, -51, 10000);
    assert(!h.offer(11000, target, offer));  // one packet
    h.observe(near, RAW_KIND_IPHONE, -51, 10500);
    assert(!h.offer(10999, target, offer));  // target not quiet yet
    assert(h.offer(11000, target, offer) && !memcmp(offer.mac, near, 6));
    assert(!h.offer(15501, target, offer));  // no fresh candidate
    h.observe(other, RAW_KIND_ANDROID, -50, 10500);
    h.observe(other, RAW_KIND_ANDROID, -50, 10600);
    h.observe(simulated, RAW_KIND_IPHONE, -50, 10500);
    h.observe(simulated, RAW_KIND_IPHONE, -50, 10600);
    h.decline(near);
    assert(!h.offer(11000, target, offer));  // wrong kind, simulated, or declined
    h.reset(RAW_KIND_ANDROID);
    h.targetSeen(UINT32_MAX - 5000, -50);
    h.observe(near, RAW_KIND_ANDROID, -51, 4800);
    h.observe(near, RAW_KIND_ANDROID, -51, 5000);
    assert(h.offer(5000, target, offer));    // millis rollover
    h.targetSeen(5001, -52);
    assert(!h.offer(5002, target, offer));   // old target returned
    // A known bystander does not become new after five seconds of silence.
    h.reset(RAW_KIND_IPHONE);
    h.observe(near, RAW_KIND_IPHONE, -50, 1000);
    h.targetSeen(15000, -50);
    h.observe(near, RAW_KIND_IPHONE, -50, 25000);
    h.observe(near, RAW_KIND_IPHONE, -50, 25001);
    assert(!h.offer(25001, target, offer));
    // More live candidates than fit in the table makes the replacement uncertain.
    h.reset(RAW_KIND_IPHONE);
    h.targetSeen(1000, -50);
    for (uint8_t i = 0; i < 8; ++i) {
        uint8_t mac[6] = {2, 1, 2, 3, 5, i};
        h.observe(mac, RAW_KIND_IPHONE, -50, 10000);
    }
    h.observe(near, RAW_KIND_IPHONE, -50, 11000);
    h.observe(near, RAW_KIND_IPHONE, -50, 11001);
    assert(!h.offer(11001, target, offer));
    puts("Hunt handoff checks passed");
}
