// SquachWatch-CYD PC emulator — stand-in DetectionEngine + SdLog.
//
// This replaces src/detection.cpp and src/sd_log.cpp in the sim build.
// The real ones are ~900 lines wired directly into WiFi.h, esp_wifi.h,
// NimBLEDevice.h, esp_bt.h and SD.h; faithfully stubbing that whole
// surface would be a large side quest on its own, and none of it
// affects what the emulator exists to show -- how the UI *renders*.
//
// So: same class from the same header (every ui_*.cpp still takes the
// real `const DetectionEngine&`, unchanged), backed here by plain
// in-memory data with no radios behind it. Scanning, signature
// matching, watch/hunt alerting and SD logging are all inert. What the
// screens read back -- log entries, per-type counts, lifetime totals,
// watch/hunt labels and RSSI history -- is whatever seed() puts there.
//
// The trade this makes: the emulator will faithfully show you a LOG
// screen full of detections, but it is NOT exercising the real matching
// logic that decides what counts as a detection in the first place.
#include "detection.h"
#include <cstring>
#include <cstdlib>

// ---- SdLog: no card, ever -------------------------------------------
void SdLog::describe(char* out, size_t cap) { snprintf(out, cap, "No mounted microSD card. The desktop emulator has no card hardware."); }
bool SdLog::begin() { _ready = false; return false; }
bool SdLog::logEvent(const Detection&) {return false;}
void SdLog::tick() {}
bool SdLog::safeEnd(){_ready=false;return true;}
void DetectionEngine::beginShutdown(){_stopping.store(true);}
bool DetectionEngine::shutdownTick(){return true;}
void SdLog::logPressure(uint32_t, uint32_t) {}
void SdLog::wipe() {}
void SdLog::openDaily() {}
bool SdLog::recoveryRemount() { strcpy(_recovery,"Mount failed: no card in desktop simulator.");return false; }
bool SdLog::recoveryTest() { strcpy(_recovery,"Test FAILED: cannot create temporary file. Check card write access.");return false; }
bool SdLog::recoveryFormat() { return false; }

// ---- DetectionEngine -------------------------------------------------
#if SQUACH_MESH
// The emulator has no radio, so the probe has nothing to count. Stubs keep
// the diagnostics screen renderable there without an #if around every row.
namespace MeshProbe {
    void  begin() {}
    void  tick(uint32_t) {}
    void  noteAdvert() {}
    Stats stats() { return Stats{}; }
    bool  concluded() { return false; }
}

// Mesh itself is no longer stubbed: src/mesh.cpp is compiled as-is, and
// sim/meshsim.cpp stands in for the radio underneath it.
#endif

unsigned simEngineInitCalls=0,simEngineLoopCalls=0;
bool DetectionEngine::init() { ++simEngineInitCalls;return true; }
void DetectionEngine::loop() { ++simEngineLoopCalls; }
// No radio, so nothing to restart and nothing freed.
ScanFlushStats scanFlushStats() { return ScanFlushStats{ 0, 0, 0 }; }
BootHeap bootHeap()             { return BootHeap{ 0, 0, 0, 0 }; }
bool     scanPassiveNow()       { return false; }
uint32_t advertsDropped()       { return 0; }
uint32_t advertRate()           { return 0; }
uint32_t wifiFramesSeen()       { return 0; }
uint32_t advertsSeen()          { return 0; }
static const volatile uint32_t s_kinds0[5] = { 0, 0, 0, 0, 0 };
const volatile uint32_t* advertKinds() { return s_kinds0; }
void     setScanWindow(uint8_t) {}
void     setScanWindowBase(uint8_t) {}
void     setScanBoost(bool) {}
void     setScanInterval(uint16_t, uint8_t) {}
void     setScanPin(uint8_t)    {}

void DetectionEngine::clearLog() {
    alerts.clear();
    _logCount = 0;
    _logHead = 0;
    _latest = nullptr;
    memset(_typeCounts, 0, sizeof(_typeCounts));
}

const Detection* DetectionEngine::logAt(uint8_t idx) const {
    if (idx >= _logCount) return nullptr;
    // Newest first, matching the real ring-buffer walk order the LOG
    // screen's scrolling assumes.
    uint8_t slot = (uint8_t)((_logHead + LOG_CAP - 1 - idx) % LOG_CAP);
    return &_log[slot];
}

void DetectionEngine::resetLifetime() {
    _lifetimeTotal = 0;
    memset(_lifetimeByType, 0, sizeof(_lifetimeByType));
}

void DetectionEngine::pushLog(const Detection& d) {
    appendLive(d);
}

// Radio-fed entry points: inert here, nothing calls them in the sim.
void DetectionEngine::postWiFi(const uint8_t*, int8_t, uint8_t, const char*, bool, bool, bool, AddressRole) {}
void DetectionEngine::postDeauth(const DeauthFrameEvidence&) {}
void DetectionEngine::postBle(Detection d) { if(!_stopping.load())pushLog(d); }

// Not a stub. Everything else in this file is inert because it would need
// a radio, but the Remote ID decoder is pure arithmetic over a byte
// buffer -- so the emulator runs the REAL one, and the drone info panel it
// renders is showing genuinely decoded values rather than a mock-up.
void DetectionEngine::mergeRemoteId(const uint8_t* mac, const uint8_t* payload,
                                    uint8_t len) {
    if (!mac || !payload) return;
    if (memcmp(mac, _ridMac, 6) != 0) {
        RemoteId::reset(_rid);
        memcpy(_ridMac, mac, 6);
    }
    RemoteId::merge(payload, len, _rid, millis());
}
void DetectionEngine::postBtClassic(Detection d) { pushLog(d); }
void DetectionEngine::postRawBle(RawBleResult r) {
    if (_rawBleCount < RAW_BLE_CAP) _rawBle[_rawBleCount++] = r;
}

// Raw scanner: reports "done, nothing found" so the raw-scan screen
// renders its empty-result state rather than spinning forever.
void DetectionEngine::startRawBleScan() { _rawBleCount = 0; }
bool DetectionEngine::rawBleScanDone() const { return true; }
const RawBleResult* DetectionEngine::rawBleAt(uint8_t idx) const {
    return idx < _rawBleCount ? &_rawBle[idx] : nullptr;
}
void DetectionEngine::startRawWifiScan() {}
bool DetectionEngine::rawWifiScanDone() const { return true; }
// Opt-in fixture for the Masked Mode rendering regression check.
uint8_t DetectionEngine::rawWifiCount() const { return rawWifiSsid(0)[0] ? 1 : 0; }
const char* DetectionEngine::rawWifiSsid(uint8_t idx) const {
    const char* name = std::getenv("DNSP_TEST_RAW_WIFI_SSID");
    return idx == 0 && name ? name : "";
}
int8_t DetectionEngine::rawWifiRssi(uint8_t) const { return 0; }
uint8_t DetectionEngine::rawWifiChannel(uint8_t) const { return 0; }
bool DetectionEngine::rawWifiOpen(uint8_t) const { return false; }
const uint8_t* DetectionEngine::rawWifiBssid(uint8_t) const { return nullptr; }
void DetectionEngine::stopRawScan() {}
void DetectionEngine::startUpdateRadio() {}
void DetectionEngine::stopUpdateRadio() {}

// ---- watch / hunt ----------------------------------------------------
void DetectionEngine::watchBle(const uint8_t* mac, const char* name) {
    _watchKind = WatchKind::BLE;
    if (mac) memcpy(_watchMac, mac, 6);
    snprintf(_watchLabel, sizeof(_watchLabel), "%s", name ? name : "");
    _watchRssiCount = 0;
}
void DetectionEngine::watchWifi(const uint8_t* bssid, const char* ssid) {
    _watchKind = WatchKind::WIFI;
    if (bssid) memcpy(_watchMac, bssid, 6);
    snprintf(_watchLabel, sizeof(_watchLabel), "%s", ssid ? ssid : "");
    _watchRssiCount = 0;
}
void DetectionEngine::clearWatch() { _watchKind = WatchKind::NONE; _watchLabel[0] = 0; _watchRssiCount = 0; }
int8_t DetectionEngine::watchRssiAt(uint8_t idx) const {
    if (idx >= _watchRssiCount) return 0;
    uint8_t slot = (uint8_t)((_watchRssiHead + WATCH_RSSI_CAP - _watchRssiCount + idx) % WATCH_RSSI_CAP);
    return _watchRssiHist[slot];
}
bool DetectionEngine::watchHitPending() { bool f = _watchHitFlag; _watchHitFlag = false; return f; }
void DetectionEngine::checkWatchBle(const uint8_t*, int8_t) {}
void DetectionEngine::checkWatchWifi(const uint8_t*, int8_t) {}
void DetectionEngine::recordWatchRssi(int8_t rssi) {
    _watchRssiHist[_watchRssiHead] = rssi;
    _watchRssiHead = (uint8_t)((_watchRssiHead + 1) % WATCH_RSSI_CAP);
    if (_watchRssiCount < WATCH_RSSI_CAP) _watchRssiCount++;
}

void DetectionEngine::huntBle(const uint8_t* mac, const char* name, uint8_t kind) {
    lockHunt();
    _huntKind = WatchKind::BLE;
    memcpy(_huntMac, mac, 6);
    snprintf(_huntLabel, sizeof _huntLabel, "%s", name && name[0] ? name : "Unnamed device");
    _huntRssiHead = _huntRssiCount = 0;
    _huntRssiLastMs = 0;
    _handoff.reset(kind);
    unlockHunt();
}

void DetectionEngine::huntWifi(const uint8_t* bssid, const char* ssid) {
    lockHunt();
    _huntKind = WatchKind::WIFI;
    memcpy(_huntMac, bssid, 6);
    snprintf(_huntLabel, sizeof _huntLabel, "%s", ssid && ssid[0] ? ssid : "(hidden)");
    _huntRssiHead = _huntRssiCount = 0;
    _huntRssiLastMs = 0;
    _handoff.reset();
    unlockHunt();
}

void DetectionEngine::clearHunt() {
    lockHunt();
    _huntKind = WatchKind::NONE;
    _huntRssiHead = _huntRssiCount = 0;
    _handoff.reset();
    unlockHunt();
}

void DetectionEngine::checkHuntBle(const uint8_t* mac, int8_t rssi, const uint8_t* payload, size_t len) {
    if (_huntLock.test_and_set(std::memory_order_acquire)) return;
    if (_huntKind == WatchKind::BLE) {
        if (!memcmp(mac, _huntMac, 6)) {
            recordHuntRssi(rssi);
            if (_handoff.enabled()) _handoff.targetSeen(millis(), rssi);
        } else if (_handoff.enabled() && payload) {
            _handoff.observe(mac, rawBleKindOf(payload, len), rssi, millis());
        }
    }
    unlockHunt();
}

void DetectionEngine::checkHuntWifi(const uint8_t* mac, int8_t rssi) {
    lockHunt();
    if (_huntKind == WatchKind::WIFI && !memcmp(mac, _huntMac, 6)) recordHuntRssi(rssi);
    unlockHunt();
}

void DetectionEngine::recordHuntRssi(int8_t rssi) {
    _huntRssiHist[_huntRssiHead] = rssi;
    _huntRssiHead = (_huntRssiHead + 1) % WATCH_RSSI_CAP;
    if (_huntRssiCount < WATCH_RSSI_CAP) ++_huntRssiCount;
}

int8_t DetectionEngine::huntRssiAt(uint8_t idx) const {
    lockHunt();
    const uint8_t count = _huntRssiCount.load(std::memory_order_relaxed);
    const uint8_t start = count < WATCH_RSSI_CAP ? 0 : _huntRssiHead;
    const int8_t value = idx < count ? _huntRssiHist[(start + idx) % WATCH_RSSI_CAP] : 0;
    unlockHunt();
    return value;
}

// ---- housekeeping the real engine runs from loop() -------------------
void DetectionEngine::processWiFiQ() {}
void DetectionEngine::processDeauthQ() {}
void DetectionEngine::expireStale() {}
void DetectionEngine::hopChannel() {}
void DetectionEngine::decayChannelActivity() {}

void DetectionEngine::skipBleThisBoot() {}
bool DetectionEngine::bleUp() { return true; }
