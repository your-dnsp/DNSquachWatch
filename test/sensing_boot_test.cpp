#include "sensing_boot.h"
#include <cassert>
#include <cstdio>
int main() {
    uint32_t token = SensingBoot::REQUEST;
    assert(SensingBoot::consume(token, true) && token == 0);
    assert(!SensingBoot::consume(token, true));
    token = SensingBoot::REQUEST;
    assert(!SensingBoot::consume(token, false) && token == 0);
    uint32_t locked = SensingBoot::LOCK_REQUEST;
    assert(SensingBoot::consumeLock(locked, true) && !locked);
    locked = SensingBoot::LOCK_REQUEST;
    assert(!SensingBoot::consumeLock(locked, false) && !locked);
    assert(!SensingBoot::mayStart(true, true, false, false));
    assert(!SensingBoot::mayStart(true, false, true, false));
    assert(!SensingBoot::mayStart(true, false, false, true));
    assert(!SensingBoot::mayStart(false, false, false, false));
    assert(SensingBoot::mayStart(true, false, false, false));
    assert(!SensingBoot::restoreDue(true, true, 59999, 0));
    assert(SensingBoot::restoreDue(true, true, 60000, 0));
    assert(!SensingBoot::restoreDue(true, false, 60000, 0));
    assert(!SensingBoot::restoreDue(false, true, 60000, 0));
    assert(SensingBoot::restoreDue(true, true, 59000, UINT32_MAX - 1000));
    puts("One-shot sensing boot, PIN/recovery gates, radio recovery and rollover: PASS");
}
