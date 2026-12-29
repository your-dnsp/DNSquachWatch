// Shared between the receiver and the host radio-lifecycle test.
// -------- manual raw scanner state (see startRawBleScan/startRawWifiScan) --------
// NONE = normal continuous signature-matched scanning (the default).
// Only one of these is ever active at a time -- see stopRawScan().
// REST is the watch's radio duty cycle: WiFi stopped, BLE scanning stopped
// or left running (s_restBle). Detections that do arrive are handled as
// usual, which is what sets it apart from UPDATE.
enum class RawScanMode : uint8_t { NONE, BLE, WIFI, UPDATE, REST };
static bool g_restBle = false;   // REST: is the BLE scan resting too?
static std::atomic<RawScanMode> g_rawMode{RawScanMode::NONE};
static RawScanMode g_rawKept = RawScanMode::NONE;
static bool g_wifiSweepFailed = false;
static portMUX_TYPE s_rawMux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t    g_rawBleStartMs  = 0;
// Freeze the manual result list after this focused dwell.
static const uint32_t RAW_BLE_SCAN_MS = 8000;

void DetectionEngine::postRawBle(RawBleResult r) {
    // Serialize the last advertisement with the transition to a snapshot.
    // No radio/driver calls with the spinlock held.
    portENTER_CRITICAL(&s_rawMux);
    if (g_rawMode != RawScanMode::BLE) {
        portEXIT_CRITICAL(&s_rawMux);
        return;
    }
    // Looked up by MAC and updated in place -- this is "everything
    // currently visible", not a chronological log, so a device seen
    // again just refreshes its existing row instead of duplicating it.
    for (uint8_t i = 0; i < _rawBleCount; i++) {
        if (memcmp(_rawBle[i].mac, r.mac, 6) == 0) {
            _rawBle[i].prev = _rawBle[i].rssi;   // for the NEARBY list's closer/further arrow
            _rawBle[i].rssi = r.rssi;
            if (r.name[0]) strncpy(_rawBle[i].name, r.name, sizeof(_rawBle[i].name) - 1);
            if (r.kind > _rawBle[i].kind) _rawBle[i].kind = r.kind;
            portEXIT_CRITICAL(&s_rawMux);
            return;
        }
    }
    if (_rawBleCount < RAW_BLE_CAP) {
        r.prev = r.rssi;
        _rawBle[_rawBleCount++] = r;
    }
    portEXIT_CRITICAL(&s_rawMux);
    // else: full -- ignore further new devices until the next
    // startRawBleScan() resets the list. RAW_BLE_CAP entries is plenty
    // for a single focused sweep and keeps this bounded regardless of
    // how many devices happen to be nearby.
}

static void clearSweepResults() {
    if (g_rawMode == RawScanMode::WIFI || g_rawKept == RawScanMode::WIFI) WiFi.scanDelete();
    g_rawKept = RawScanMode::NONE;
    g_wifiSweepFailed = false;
}

void DetectionEngine::startRawBleScan() {
    clearSweepResults();
    _rawBleCount = 0;
    // The continuous NimBLE scan (started once, forever, in init())
    // keeps running -- onResult() just routes into postRawBle() above
    // instead of the signature matcher while g_rawMode == BLE. WiFi's
    // promiscuous capture is switched off so the radio is focused on
    // BLE for the duration, per the "pause the continuous scan and
    // focus on what we're scanning for" design.
    esp_wifi_set_promiscuous(false);
    g_rawMode = RawScanMode::BLE;
    g_rawBleStartMs = millis();
}

bool DetectionEngine::rawBleScanDone() const {
    return g_rawKept == RawScanMode::BLE ||
           (g_rawMode == RawScanMode::BLE && (millis() - g_rawBleStartMs) >= RAW_BLE_SCAN_MS);
}

const RawBleResult* DetectionEngine::rawBleAt(uint8_t idx) const {
    if (idx >= _rawBleCount) return nullptr;
    return &_rawBle[idx];
}

void DetectionEngine::startRawWifiScan() {
    clearSweepResults();
    // Gate the BLE callback off first (it'd otherwise still be live
    // during the scan) before touching the radio.
    g_rawMode = RawScanMode::WIFI;
    esp_wifi_set_promiscuous(false);
    // Listen for beacons without sending probe requests.
    WiFi.scanNetworks(true /* async */, false /* no hidden */, true /* passive */, 150);
}

bool DetectionEngine::rawWifiScanDone() const {
    return g_rawKept == RawScanMode::WIFI ||
           (g_rawMode == RawScanMode::WIFI && WiFi.scanComplete() >= 0);
}

uint8_t DetectionEngine::rawWifiCount() const {
    if (g_wifiSweepFailed || !rawWifiScanDone()) return 0;
    int n = WiFi.scanComplete();
    return n > 255 ? 255 : n > 0 ? (uint8_t)n : 0;
}

const char* DetectionEngine::rawWifiSsid(uint8_t idx) const {
    // WiFi.SSID() returns a temporary String -- copy into a static
    // buffer rather than returning a pointer into it (same pattern as
    // macFmt() below).
    static char buf[33];
    buf[0] = 0;
    if (idx < rawWifiCount()) {
        String s = WiFi.SSID(idx);
        strncpy(buf, s.c_str(), sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = 0;
        if (buf[0] == 0) strncpy(buf, "(hidden)", sizeof(buf) - 1);
    }
    return buf;
}

int8_t DetectionEngine::rawWifiRssi(uint8_t idx) const {
    return idx < rawWifiCount() ? (int8_t)WiFi.RSSI(idx) : 0;
}

uint8_t DetectionEngine::rawWifiChannel(uint8_t idx) const {
    return idx < rawWifiCount() ? (uint8_t)WiFi.channel(idx) : 0;
}

bool DetectionEngine::rawWifiOpen(uint8_t idx) const {
    return idx < rawWifiCount() && WiFi.encryptionType(idx) == WIFI_AUTH_OPEN;
}

const uint8_t* DetectionEngine::rawWifiBssid(uint8_t idx) const {
    if (!rawWifiScanDone() || idx >= rawWifiCount()) return nullptr;
    return WiFi.BSSID(idx);
}

static void resumeAfterSweep() {
    portENTER_CRITICAL(&s_rawMux);
    g_rawMode = RawScanMode::NONE;
    portEXIT_CRITICAL(&s_rawMux);
    esp_wifi_set_promiscuous(true);
}

bool DetectionEngine::finishManualScan() {
    if (g_rawKept != RawScanMode::NONE) return true;
    const RawScanMode mode = g_rawMode.load();
    if (mode == RawScanMode::BLE) {
        if (!rawBleScanDone()) return false;
    } else if (mode == RawScanMode::WIFI) {
        const int result = WiFi.scanComplete();
        if (result == WIFI_SCAN_RUNNING) return false;
        g_wifiSweepFailed = result < 0;
    } else return false;
    g_rawKept = mode;
    resumeAfterSweep();
    return true;
}

bool DetectionEngine::manualScanFailed() const { return g_wifiSweepFailed; }

void DetectionEngine::stopRawScan() {
    clearSweepResults();
    if (g_rawMode == RawScanMode::BLE || g_rawMode == RawScanMode::WIFI) resumeAfterSweep();
}
