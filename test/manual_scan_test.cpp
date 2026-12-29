// Exercise the production sweep handlers with virtual time and a fake radio.
#include <Arduino.h>
#include "test_util.h"
#include "detection.h"
#include <string>

using String = std::string;
using portMUX_TYPE = int;
static constexpr int portMUX_INITIALIZER_UNLOCKED = 0;
static void portENTER_CRITICAL(int* lock) { ++*lock; }
static void portEXIT_CRITICAL(int* lock) { --*lock; }
constexpr int WIFI_AUTH_OPEN = 0, WIFI_SCAN_RUNNING = -1;
static unsigned resumes = 0;
static void esp_wifi_set_promiscuous(bool on) { if (on) ++resumes; }

static struct {
    int count = 0;
    int deletes = 0;
    void scanDelete() { ++deletes; count = 0; }
    void scanNetworks(bool async, bool, bool passive, int) {
        ck("Wi-Fi sweep stays passive", async && passive);
        count = WIFI_SCAN_RUNNING;
    }
    int scanComplete() { return count; }
    String SSID(int) { return "Sample"; }
    int RSSI(int) { return -60; }
    int channel(int) { return 1; }
    int encryptionType(int) { return WIFI_AUTH_OPEN; }
    const uint8_t* BSSID(int) { return nullptr; }
} WiFi;

#include "../src/detection_sweep.inc"

int main() {
    suite("Manual scan ownership");
    SimClock::virtualTime = true;
    SimClock::nowMs = UINT32_MAX - 500;
    DetectionEngine engine;
    engine.startRawBleScan();
    RawBleResult row{};
    row.rssi = -72;
    engine.postRawBle(row);
    ck("focused sweep still active", !engine.finishManualScan() && !resumes);
    SimClock::nowMs += 8000;
    ck("normal detection resumes on completion", engine.finishManualScan() && resumes==1 && g_rawMode==RawScanMode::NONE);
    row.rssi = -42;
    engine.postRawBle(row);
    ck("late callback cannot change snapshot", engine.rawBleScanDone() && engine.rawBleAt(0)->rssi==-72 && !s_rawMux);
    engine.startRawWifiScan();
    ck("switch clears BLE snapshot", !engine.rawBleScanDone() && !engine.finishManualScan());
    WiFi.count = 1;
    ck("Wi-Fi results retained while detecting", engine.finishManualScan() && resumes==2 &&
       engine.rawWifiCount()==1 && !strcmp(engine.rawWifiSsid(0),"Sample"));
    ck("redraw does not restart radios", engine.finishManualScan() && resumes==2);
    engine.stopRawScan();
    ck("back releases rows only once", WiFi.deletes==1 && !engine.rawWifiScanDone() && resumes==2);
    engine.startRawWifiScan();
    WiFi.count = -2;
    ck("scan failure releases radio", engine.finishManualScan() && engine.manualScanFailed() &&
       !engine.rawWifiCount() && resumes==3);
    engine.startRawBleScan();
    engine.stopRawScan();
    ck("cancel resumes and resets", !engine.manualScanFailed() && resumes==4 && !engine.finishManualScan());
    g_rawMode = RawScanMode::UPDATE;
    engine.stopRawScan();
    ck("never interrupts updater", resumes==4 && g_rawMode==RawScanMode::UPDATE);
    return report();
}
