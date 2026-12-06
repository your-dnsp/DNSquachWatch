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
    h.reset(RAW_KIND_IPHONE);
    h.targetSeen(1000,-50);
    for(unsigned i=0;i<9;++i){uint8_t m[6]={2,1,3,0,0,(uint8_t)i};h.observe(m,RAW_KIND_IPHONE,-50,10500);h.observe(m,RAW_KIND_IPHONE,-50,10600);}
    assert(!h.offer(11000,target,offer)); // busy table must never guess after forgetting a bystander
    h.reset(RAW_KIND_IPHONE);
    h.targetSeen(1000,-50);
    h.observe(near,RAW_KIND_IPHONE,-50,10500);h.observe(near,RAW_KIND_IPHONE,-50,10600);
    h.decline(near);
    h.observe(near,RAW_KIND_IPHONE,-50,30000);h.observe(near,RAW_KIND_IPHONE,-50,30100);
    assert(!h.offer(30100,target,offer)); // decline survives a quiet interval
    puts("Hunt handoff checks passed");
}
