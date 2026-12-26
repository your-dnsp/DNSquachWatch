#include "simulation.h"
#include "extended_text.h"
// SquachWatch-CYD — detection type explanations
#include "detection_info.h"
#include "privacy.h"
#include <Arduino.h>
#include "research.h"
#include "detection.h"
#include "device_info.h"
#include "signatures.h"
#include <stdio.h>

namespace DetectionInfo {

// Indexed by DetectionType -- keep in the exact same order as the enum
// in state.h (UNKNOWN..DEAUTH), one entry per value up to COUNT.
static const uint16_t EXPLAIN_TEXT[] = {396, 397, 398, 399, 400, 401, 402, 403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415, 416};
static const uint8_t EXPLAIN_TEXT_N = sizeof(EXPLAIN_TEXT) / sizeof(EXPLAIN_TEXT[0]);

// Add a DetectionType without writing its MORE INFO paragraph and this
// fails the build. Without it explain() quietly clamps out-of-range to 0,
// so the new detection would show UNKNOWN's text -- wrong, plausible, and
// invisible until somebody happened to tap it.
static_assert(EXPLAIN_TEXT_N == (uint8_t)DetectionType::COUNT,
              "every DetectionType needs a MORE INFO entry, in enum order");

const char* explain(DetectionType t) {
    uint8_t idx = (uint8_t)t;
    if (idx >= EXPLAIN_TEXT_N) idx = 0;
    const char* fallback = t == DetectionType::DEAUTH
        ? "Burst evidence is in WHY THIS MATCHED. A claimed transmitter address may be spoofed."
        : "A radio match is a clue, not proof of identity, ownership or recording. See WHY THIS MATCHED. Extended details load from microSD.";
    return ExtendedText::get(EXPLAIN_TEXT[idx], ExtendedText::Slot::DEVICE, fallback);
}

const char* explainLive(DetectionType t, const DetectionEngine& eng) {
    if (t != DetectionType::DRONE) return explain(t);

    const RemoteId::Info& rid = eng.remoteId();
    if (!rid.haveBasic && !rid.haveLoc && !rid.haveOperator) return explain(t);

    // Replaces the paragraph rather than appending to it: Theme::wrapText
    // caps at 320 characters and the stock DRONE text already spends 185.
    // Only the parts actually received are printed -- the three messages
    // arrive as separate adverts, and 0,0 is a real place off Africa rather
    // than a safe stand-in for "not known yet".
    static char buf[320];
    int n = 0;
    if (rid.haveBasic)
        n += snprintf(buf + n, sizeof(buf) - n, "ID %s, a %s. ",
                      rid.serial, RemoteId::uaTypeName(rid.uaType));
    if (rid.haveLoc && n < (int)sizeof(buf))
        n += snprintf(buf + n, sizeof(buf) - n, "AIRCRAFT %.5f, %.5f at %dm. ",
                      (double)rid.lat, (double)rid.lon, (int)rid.altM);
    if (rid.haveOperator && n < (int)sizeof(buf))
        n += snprintf(buf + n, sizeof(buf) - n,
                      "Broadcast operator position %.5f, %.5f. ",
                      (double)rid.opLat, (double)rid.opLon);
    if(n<(int)sizeof buf)snprintf(buf+n,sizeof buf-n," %s.",RemoteId::qualityText(rid,millis()));
    buf[sizeof(buf) - 1] = '\0';
    return buf;
}

const char* explainFor(DetectionType t, const char* vendor, const char* name,
                       const DetectionEngine& eng) {
    if (t == DetectionType::DRONE) return explain(t); // no aircraft MAC here: never attach another aircraft's live position
    const DeviceInfo::Device* d = DeviceInfo::find(t, vendor, name);
    return d ? DeviceInfo::description(*d) : explain(t);
}

const char* titleFor(DetectionType t, const char* vendor, const char* name) {
    const DeviceInfo::Device* d = DeviceInfo::find(t, vendor, name);
    return d ? d->title : detectionTypeName(t);
}

static const char* whyBase(const Detection& d) {
    static char text[256];
    const char* reason = "The original match evidence was not saved. No specific rule can be confirmed for this record.";
    switch (d.evidence) {
        case MatchEvidence::OUI:
            reason = d.conf == Confidence::LOW_CONF
                ? "Shared manufacturer prefix. This does not confirm the device type."
                : "The MAC prefix matches a registered manufacturer in the signature list. It does not prove the model or owner.";
            break;
        case MatchEvidence::RESEARCH_COMPOSITE:
            snprintf(text, sizeof text, "Experimental rule %u. Fields:%s%s%s%s%s%s%s%s. Grade: %s. Does not confirm model, owner or recording.",
                     d.signature, d.evidenceBits & Research::COMPANY ? " company" : "",
                     d.evidenceBits & Research::SERVICE ? " service" : "",
                     d.evidenceBits & Research::NAME ? " name" : "",
                     d.evidenceBits & Research::OUI ? " prefix" : "",
                     d.evidenceBits & Research::SSID ? " WiFi-name" : "",
                     d.evidenceBits & Research::SERIAL_PATTERN ? " serial-pattern" : "",
                     d.evidenceBits & Research::FINGERPRINT ? " IE-shape" : "",
                     d.evidenceBits & Research::IMPORTED ? " imported-rule" : "", confidenceLabel(d.conf));
            return text;
        case MatchEvidence::BLE_REMOTE_ID: reason = "A Remote ID message was decoded from Bluetooth service data. Broadcast identity and position are not authenticated."; break;
        case MatchEvidence::WIFI_REMOTE_ID: reason = "A structurally valid WiFi Remote ID message pack was received. Broadcast identity and position are not authenticated."; break;
        case MatchEvidence::USER_SSID: reason = "This WiFi name matches a pattern you entered in MY ALERTS. It confirms the text match, not a device model or owner."; break;
        case MatchEvidence::SSID: reason = "The WiFi network name matches a known naming pattern. Names can be changed or imitated."; break;
        case MatchEvidence::BLE_PAYLOAD:
            reason = d.type == DetectionType::LISTENER
                ? "Apple company data contains a Hey Siri frame with the HomePod device class. Broadcast payloads can be imitated; this does not establish recording status."
                : "The Bluetooth payload contains the BWCDEVICE body-camera signature. Payloads can be imitated; this does not establish recording status.";
            break;
        case MatchEvidence::BLE_COMPANY: reason = "Bluetooth company data matches a listed manufacturer. It does not prove a particular model."; break;
        case MatchEvidence::BLE_SERVICE: reason = "An advertised Bluetooth service matches the signature list. Other products can share or imitate a service."; break;
        case MatchEvidence::BLE_NAME: reason = "The Bluetooth name matches a listed pattern. Names can be changed or imitated."; break;
        case MatchEvidence::FIND_MY: reason = "The advert matches a Find My tag payload pattern. This cannot establish its owner or intent."; break;
        case MatchEvidence::IBEACON: reason = "The manufacturer payload has the iBeacon structure. This is a proximity beacon, not proof of a camera."; break;
        case MatchEvidence::DEAUTH_BURST: {
            const unsigned targets = d.evidenceBits & DEAUTH_META_TARGET_MASK;
            const unsigned long duration = (unsigned long)(d.lastSeen - d.firstSeen);
            const char* protection = (d.evidenceBits & DEAUTH_META_PROTECTED_SEEN) &&
                                     (d.evidenceBits & DEAUTH_META_UNPROTECTED_SEEN)
                ? "mixed protected/unprotected"
                : (d.evidenceBits & DEAUTH_META_PROTECTED_SEEN) ? "protected" : "unprotected";
            char reasonPart[36] = "reason unavailable";
            if (d.evidenceBits & DEAUTH_META_REASON_VALID)
                snprintf(reasonPart, sizeof reasonPart, "reason %u", (unsigned)d.signature);
            char bssidPart[52] = "BSSID varied";
            if ((d.evidenceBits & DEAUTH_META_SAME_BSSID) && d.name[0])
                {char pv[40];snprintf(bssidPart, sizeof bssidPart, "BSSID %s",Privacy::name(d.name,pv,sizeof pv));}
            snprintf(text, sizeof text,
                     "%u deauth/disassoc frames from one claimed transmitter in %lums; %u target%s, %s, %s, %s. Source MACs can be spoofed. Channel hopping means Squachy observed only part of the traffic. This does not prove an attack.",
                     (unsigned)d.hits, duration, targets, targets == 1 ? "" : "s",
                     bssidPart, reasonPart, protection);
            return text;
        }
        case MatchEvidence::EVIL_TWIN: reason = "One WiFi name appeared with different manufacturer prefixes and encryption. Legitimate networks can do this too."; break;
        case MatchEvidence::PWNAGOTCHI: reason = "A beacon contains Pwnagotchi-format data. Radio identity can be imitated."; break;
        default: break;
    }
    if (d.evidence == MatchEvidence::BLE_COMPANY || (d.evidence == MatchEvidence::BLE_SERVICE && d.signature))
        snprintf(text, sizeof text, "%s Rule ID: 0x%04X. Grade: %s.", reason, d.signature, confidenceLabel(d.conf));
    else if (d.evidence == MatchEvidence::OUI)
        snprintf(text, sizeof text, "%s Prefix: %02X:%02X:%02X. Grade: %s.", reason, d.mac[0], d.mac[1], d.mac[2], confidenceLabel(d.conf));
    else snprintf(text, sizeof text, "%s Grade: %s.", reason, confidenceLabel(d.conf));
    return text;
}

const char* why(const Detection& d) {
    const char* base=whyBase(d);if(!Simulation::marked(d))return base;
    static char text[440];snprintf(text,sizeof text,"%s %s Address: %s.",base,Simulation::note(),Simulation::roleName(d.addressRole));return text;
}

const char* rssiConfidencePrimer() {
    // Trimmed to fit the bigger text size this now renders at --
    // shorter sentences, same two facts.
    return "RSSI measures signal strength, not distance. Walls, antennas and interference change it. "
           "Confidence grades the rule match, not identity. WiFi stops are session estimates, not proof of following.";
}

}
