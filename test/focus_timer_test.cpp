#include "focus_timer.h"
#include "due.h"
#include "test_util.h"
#include <cstdlib>
#include "scan_profile.h"
int main() {
    suite("Short timers and radio shares");
    ck("fresh alert opened during frame", !Schedule::expired(700,705,5000));
    ck("full display interval", !Schedule::expired(5705,705,5000) && Schedule::expired(5706,705,5000));
    ck("timer after millis rollover", !Schedule::expired(4,UINT32_MAX-2,7) && Schedule::expired(5,UINT32_MAX-2,7));
    ck("Wi-Fi coexistence",ScanProfile::TURN_MS==85 && ScanProfile::windowMs(75)==64 && ScanProfile::windowMs(99)==84);
    for (unsigned p=1; p<=100; ++p) {
        const int window = ScanProfile::windowMs(p);
        if (window<1 || window>85 || abs(100*window-85*int(p))>50) ck("BLE percentages in range",false);
    }
    suite("Focus and break timing");
    ck("unset timestamp", Schedule::due(97, 0));
    ck("event pending across rollover", Schedule::pending(UINT32_MAX - 3, 12));
    ck("past and current events", Schedule::due(12, UINT32_MAX - 3) && Schedule::due(12, 12));
    FocusTimer timer;
    uint32_t start = UINT32_MAX - 500;
    timer.toggle(start);
    ck("rollover does not start break early", !timer.tick(7) && timer.left(7)==timer.FOCUS_MS-508);
    const uint32_t end = start + timer.FOCUS_MS;
    ck("delayed frame keeps original deadline", timer.tick(end + 900) && timer.left(end + 900)==timer.BREAK_MS - 900);
    ck("a second band cannot chime twice", !timer.tick(end + 900));
    ck("break ends on schedule", timer.tick(end + timer.BREAK_MS) && timer.phase==FocusTimer::Phase::IDLE);
    timer.toggle(start);
    ck("both blocks elapsed while away", timer.tick(end + timer.BREAK_MS + 1) && !timer.left(end + timer.BREAK_MS + 1));
    timer.toggle(0);
    timer.toggle(5);
    ck("cancellation stays cancelled", !timer.tick(timer.FOCUS_MS + 10));
    return report();
}
