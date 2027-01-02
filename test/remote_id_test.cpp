// ASTM F3411 Remote ID decoder — src/remote_id.cpp
//
// Every offset in that file was read off a specification, and a wrong one
// produces a coordinate somewhere else in the world rather than an error.
// These build adverts from known values and check what comes back.
#include "remote_id.h"
#include "test_util.h"
#include <cstring>

static uint8_t adv[64];
static uint8_t advLen;

// Wraps a 25-byte message in the framing NimBLE's setServiceData produces:
// length, AD type 0x16, the 16-bit UUID little endian, then the body.
static void frame(const uint8_t* msg) {
    uint8_t i = 0;
    // A decoy structure first, so the AD walker has something to skip.
    adv[i++] = 2; adv[i++] = 0x01; adv[i++] = 0x06;      // Flags
    adv[i++] = (uint8_t)(1 + 2 + 1 + 1 + 25);
    adv[i++] = 0x16;                                     // service data, 16-bit
    adv[i++] = 0xFA; adv[i++] = 0xFF;                    // 0xFFFA
    adv[i++] = 0x0D;                                     // ODID application code
    adv[i++] = 0x01;                                     // message counter
    memcpy(adv + i, msg, 25); i = (uint8_t)(i + 25);
    advLen = i;
}

static void put32(uint8_t* p, int32_t v) {
    p[0] = (uint8_t)(v & 0xFF);         p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF); p[3] = (uint8_t)((v >> 24) & 0xFF);
}
static void put16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)((v >> 8) & 0xFF);
}

int main() {
    RemoteId::Info info;
    uint8_t m[25];

    suite("Basic ID (message type 0)");
    memset(m, 0, sizeof(m));
    m[0] = (uint8_t)(0x0 << 4) | 0x2;     // type 0, protocol 2
    m[1] = (uint8_t)(0x1 << 4) | 0x2;     // IDType 1 high, UAType 2 low
    memcpy(m + 2, "SQUACH1234567890ABCD", 20);
    frame(m);
    ck("decoded", RemoteId::merge(adv, advLen, info, 1000));
    ck("haveBasic set", info.haveBasic);
    ck("serial", strcmp(info.serial, "SQUACH1234567890ABCD") == 0);
    ck("UAType is the LOW nibble of byte 1", info.uaType == 2);
    ck("named QUAD", strcmp(RemoteId::uaTypeName(info.uaType), "QUAD") == 0);

    suite("Location (message type 1)");
    memset(m, 0, sizeof(m));
    m[0] = (uint8_t)(0x1 << 4) | 0x2;
    put32(m + 5,  (int32_t)( 40.7128 * 10000000.0));
    put32(m + 9,  (int32_t)(-74.0060 * 10000000.0));
    put16(m + 15, (uint16_t)((120.0f + 1000.0f) / 0.5f));   // (alt + 1000) * 2
    frame(m);
    ck("decoded", RemoteId::merge(adv, advLen, info, 2000));
    ck("haveLoc set", info.haveLoc);
    ckf("latitude", info.lat, 40.7128f, 0.00002f);
    ckf("longitude (negative, sign preserved)", info.lon, -74.0060f, 0.00002f);
    ckf("altitude, offset by 1000m", info.altM, 120.0f, 0.6f);

    suite("System (message type 4) — the operator");
    memset(m, 0, sizeof(m));
    m[0] = (uint8_t)(0x4 << 4) | 0x2;
    put32(m + 2, (int32_t)( 40.7580 * 10000000.0));
    put32(m + 6, (int32_t)(-73.9855 * 10000000.0));
    frame(m);
    ck("decoded", RemoteId::merge(adv, advLen, info, 3000));
    ck("haveOperator set", info.haveOperator);
    ckf("operator latitude", info.opLat, 40.7580f, 0.00002f);
    ckf("operator longitude", info.opLon, -73.9855f, 0.00002f);

    suite("Accumulation across adverts");
    ck("basic survived two later merges", info.haveBasic && info.serial[0] == 'S');
    ck("location survived", info.haveLoc);
    ck("all three parts held at once",
       info.haveBasic && info.haveLoc && info.haveOperator);
    ck("aircraft and operator are different places",
       fabsf(info.opLat - info.lat) > 0.01f);

    suite("Malformed input");
    RemoteId::Info fresh;
    ck("null buffer", !RemoteId::merge(nullptr, 0, fresh, 1));
    uint8_t junk[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    ck("AD length running past the buffer", !RemoteId::merge(junk, sizeof(junk), fresh, 1));
    uint8_t zeros[16] = { 0 };
    ck("all zeros", !RemoteId::merge(zeros, sizeof(zeros), fresh, 1));
    uint8_t trunc[10] = { 9, 0x16, 0xFA, 0xFF, 0x0D, 0x01, 0, 0, 0, 0 };
    ck("claims Remote ID but the message is short",
       !RemoteId::merge(trunc, sizeof(trunc), fresh, 1));
    // Right UUID, wrong application code -- must not be read as ODID.
    uint8_t badapp[36];
    memset(badapp, 0, sizeof(badapp));
    badapp[0] = 1 + 2 + 1 + 1 + 25; badapp[1] = 0x16;
    badapp[2] = 0xFA; badapp[3] = 0xFF; badapp[4] = 0x0E; badapp[5] = 0x01;
    ck("wrong application code", !RemoteId::merge(badapp, 31, fresh, 1));
    ck("nothing written by any reject",
       !fresh.haveBasic && !fresh.haveLoc && !fresh.haveOperator);

    suite("Zero coordinates are not a fix");
    memset(m, 0, sizeof(m));
    m[0] = (uint8_t)(0x1 << 4) | 0x2;      // Location, both coords zero
    frame(m);
    RemoteId::Info z;
    RemoteId::merge(adv, advLen, z, 1);
    ck("0,0 refused — it is a real place off Africa", !z.haveLoc);

    suite("present(): the only place a real drone puts it");
    // The standard advert: service data and nothing else, all 31 bytes.
    uint8_t real[31];
    real[0] = 30; real[1] = 0x16; real[2] = 0xFA; real[3] = 0xFF; real[4] = 0x0D; real[5] = 0x07;
    memset(real + 6, 0, 25); real[6] = (uint8_t)(0x0 << 4) | 0x2;
    ck("a bare Remote ID advert is Remote ID", RemoteId::present(real, 31));
    ck("with a Flags structure first, too", RemoteId::present(adv, advLen));
    uint8_t listOnly[4] = { 3, 0x03, 0xFA, 0xFF };        // 0xFFFA as a service UUID, no data
    ck("a UUID list naming 0xFFFA is not", !RemoteId::present(listOnly, 4));
    uint8_t other[8] = { 7, 0x16, 0x6F, 0xFD, 1, 2, 3, 4 }; // someone else's service data
    ck("other service data is not", !RemoteId::present(other, 8));

    suite("mergeBeacon(): the WiFi Beacon form");
    // SSID element, then the vendor element: OUI FA:0B:BC, type 0x0D, a
    // counter, and a pack of two messages (Basic ID and Location).
    uint8_t ies[96]; uint16_t n = 0;
    ies[n++] = 0; ies[n++] = 4; memcpy(ies + n, "RID1", 4); n += 4;
    ies[n++] = 221; ies[n++] = (uint8_t)(3 + 1 + 1 + 3 + 2 * 25);
    ies[n++] = 0xFA; ies[n++] = 0x0B; ies[n++] = 0xBC; ies[n++] = 0x0D; ies[n++] = 0x05;
    ies[n++] = (uint8_t)(0xF << 4) | 0x2; ies[n++] = 25; ies[n++] = 2;
    memset(ies + n, 0, 50);
    ies[n] = (uint8_t)(0x0 << 4) | 0x2; ies[n + 1] = 0x12; memcpy(ies + n + 2, "BEACONDRONE-7", 13);
    ies[n + 25] = (uint8_t)(0x1 << 4) | 0x2;
    put32(ies + n + 25 + 5, (int32_t)(51.5 * 10000000.0)); put32(ies + n + 25 + 9, (int32_t)(-0.12 * 10000000.0));
    n += 50;
    RemoteId::Info b;
    RemoteId::Info parrot;
    memcpy(ies+8,"\x90\x3a\xe6\x00",4);
    ck("Parrot frame supplies the same basic ID",RemoteId::mergeBeacon(ies,n,parrot,1) &&
       parrot.haveBasic && strcmp(parrot.serial,"BEACONDRONE-7")==0);
    memcpy(ies+8,"\xfa\x0b\xbc\x0d",4);
    ck("found past the SSID element", RemoteId::mergeBeacon(ies, n, b, 1));
    ck("serial from the pack's Basic ID", b.haveBasic && strcmp(b.serial, "BEACONDRONE-7") == 0);
    ckf("location from the pack's second message", b.lat, 51.5f, 0.00002f);
    RemoteId::Info c;
    ck("a pack claiming nine messages reads only the two it holds",
       (ies[8 + 7] = 9, RemoteId::mergeBeacon(ies, n, c, 1)) && c.haveBasic && c.haveLoc);
    RemoteId::Info d2;
    ck("an element cut short by the frame is refused", !RemoteId::mergeBeacon(ies, (uint16_t)(n - 10), d2, 1));
    uint8_t wps[9] = { 221, 7, 0x00, 0x50, 0xF2, 0x04, 0x10, 0x4A, 0x00 };   // an ordinary WPS element
    RemoteId::Info e2;
    ck("another vendor's element is not", !RemoteId::mergeBeacon(wps, 9, e2, 1));

    return report();
}

