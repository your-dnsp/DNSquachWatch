// SquachWatch-CYD — optional SD card event log
// If the SD card is mounted at boot, each Detection is appended to
// a unique /squachwatch-session-XXXXXXXX.log as one CSV line.
// If the card is absent, every call is a silent no-op.
#pragma once
#include <Arduino.h>
#include "state.h"

class SdLog {
public:
    bool describe(char* out, size_t cap);
    bool startupPending() const { return _bootPending; }
    void logPressure(uint32_t alerts, uint32_t ble);
    bool begin();              // returns true if card mounted
    void scheduleBoot(uint32_t now);
    bool ready() const { return _ready; }
    bool logEvent(const Detection& d);
    uint32_t writeErrors() const { return _writeErrors; }
    bool safeEnd(); // sync block device, unmount; false if writes could not be confirmed
    bool recoveryRemount();
    bool recoveryTest();
    bool recoveryFormat();
    const char* recoveryStatus() const { return _recovery; }
    void tick();               // flush / housekeeping (called from loop)
    // Deletes every squachwatch log file on the card. For the security wipe --
    // the phrase and the ignore list live in NVS, but the detection history a
    // wipe must also erase is here. A no-op when no card is mounted.
    void wipe();
private:
    bool _bootPending = false;
    uint32_t _bootStart = 0;
    uint32_t _pressureAt = 0, _loggedAlerts = 0, _loggedBle = 0;
    uint8_t  _drive = 255;
    uint32_t _writeErrors = 0;
    bool     _ready = false;
    bool     _memoryLimited = false;
    uint32_t _lastFlush = 0;
    uint32_t _session=0;
    char     _filename[48] = {0};
    char     _recovery[120] = "No recovery action run.";
    void     openDaily();
};
