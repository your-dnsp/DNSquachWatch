// SquachWatch-CYD — the device pages. See include/device_info.h.
//
// Every claim here has to survive being read by somebody standing next to the
// thing. Where the evidence is a chip rather than a product, the page says so:
// an Espressif prefix under FLOCK is "maybe a Flock camera", never "a Flock
// camera", and the grades in docs/DETECTIONS.md are the source for which is
// which. Kept to seven lines of 34 characters -- the MORE INFO panel in
// portrait -- which the host test checks by wrapping each one.
#include "device_info.h"
#include "extended_text.h"
#include <string.h>
#include <strings.h>

namespace DeviceInfo {


const Device kDevices[] = {
    { DetectionType::AXON, "BODY CAMERA", "VIEVU|PRO-VISION|Zepcam|DigitalBarr", nullptr, 0xffff },
    { DetectionType::ALPR, "ROAD CAMERA", "Redflex|ALPR-Carmen", nullptr, 0xffff },
    { DetectionType::CAMERA, "ACTION CAMERA", "Insta360", nullptr, 0xffff },
    { DetectionType::HACKER, "NYANBOX", "nyanBOX", nullptr, 0xffff },
    { DetectionType::HACKER, "RADIO BRIDGE", "WardriveESP|Biscuit", nullptr, 0xffff },
    {DetectionType::FPV,"FPV EQUIPMENT","ELRS receiver setup|ELRS transmitter setup|ELRS TX Backpack",nullptr, 0 },
    // ---- HACKER -------------------------------------------------------------
    { DetectionType::HACKER, "FLIPPER ZERO", "Flipper", nullptr, 1 },
    { DetectionType::HACKER, "PWNAGOTCHI", "Pwnagotchi", nullptr, 2 },
    { DetectionType::HACKER, "PINEAPPLE", "Pineapple", nullptr, 3 },
    { DetectionType::HACKER, "DEAUTHER", "Deauther", nullptr, 4 },
    { DetectionType::HACKER, "HAK5 ADDRESS", "Hak5-LA", nullptr, 5 },

    // ---- FLOCK: names first, then the one registered block, then the maybes --
    { DetectionType::FLOCK, "FLOCK POWER", nullptr, "FS Ext Battery", 6 },
    { DetectionType::FLOCK, "FLOCK SETUP", "Flock-Setup", "Flock_Setup", 7 },
    { DetectionType::FLOCK, "FLOCK CAMERA", "Flock-MA-L", nullptr, 8 },
    { DetectionType::FLOCK, "FLOCK BLE", "Flock-BLE", nullptr, 9 },
    { DetectionType::FLOCK, "FLOCK HOTSPOT", "Flock-Cam", nullptr, 10 },
    { DetectionType::FLOCK, "LITEON CHIP", "Flock-Liteo", nullptr, 11 },
    { DetectionType::FLOCK, "WIFI MODULE", "Flock-UGSI|Flock-SiLab", nullptr, 12 },
    { DetectionType::FLOCK, "FACTORY MAC", "Flock-QCA", nullptr, 13 },
    { DetectionType::FLOCK, "FLOCK MAYBE", "Flock|Flock-OEM|Flock-DeFlk", nullptr, 14 },

    // ---- AXON ---------------------------------------------------------------
    { DetectionType::AXON, "AXON BODY 2", "Axon-Body2", nullptr, 15 },
    { DetectionType::AXON, "AXON BODY 3", "Axon-Body3", nullptr, 16 },
    { DetectionType::AXON, "AXON BODY 4", "Axon-Body4", nullptr, 17 },
    { DetectionType::AXON, "AXON NETWORK", "Axon-Field", nullptr, 18 },
    { DetectionType::AXON, "AXON TASER", "Axon", nullptr, 19 },
    { DetectionType::AXON, "AXON BODYCAM", "Axon-Body", nullptr, 20 },
    { DetectionType::AXON, "AXON SIGNAL", "Axon-Signal", nullptr, 21 },
    { DetectionType::AXON, "AXON BODY CAM", "Axon-BWC", nullptr, 22 },
    { DetectionType::AXON, "BODYWORN", "BodyWorn", "BodyWorn", 23 },
    { DetectionType::AXON, "WATCHGUARD", "WatchGuard", nullptr, 24 },
    { DetectionType::AXON, "DIGITAL ALLY", "DigitalAlly", nullptr, 25 },

    // ---- ALPR ---------------------------------------------------------------
    { DetectionType::ALPR, "MOTOROLA", "ALPR-Mtrla", nullptr, 26 },
    { DetectionType::ALPR, "GENETEC", "ALPR-Gentec", nullptr, 27 },

    // ---- SKIMMER: names first -- over Bluetooth the label is just "BLE" -------
    { DetectionType::SKIMMER, "HC-05 MODULE", "Skim-HC05", "HC-0", 28 },
    { DetectionType::SKIMMER, "RN42 MODULE", nullptr, "RN42", 29 },
    { DetectionType::SKIMMER, "BT04-A", nullptr, "BT04", 30 },
    { DetectionType::SKIMMER, "LINVOR", "Skim-Linvor", "linvor", 31 },
    { DetectionType::SKIMMER, "BT SERIAL", "Skim-SPP|Skim-CSR", nullptr, 32 },

    // ---- CAMERA -------------------------------------------------------------
    { DetectionType::CAMERA, "WYZE", "Wyze", nullptr, 33 },
    { DetectionType::CAMERA, "SIMPLISAFE", "SimpliSafe", nullptr, 34 },
    { DetectionType::CAMERA, "WYZE MODULE", "Wyze-Mod", nullptr, 35 },
    { DetectionType::CAMERA, "AMAZON", "Amazon", nullptr, 36 },
    { DetectionType::CAMERA, "HIKVISION", "Hikvision", nullptr, 37 },
    { DetectionType::CAMERA, "DAHUA", "Dahua", nullptr, 676 },
    { DetectionType::CAMERA, "UNIVIEW", "Uniview", nullptr, 677 },
    { DetectionType::CAMERA, "TIANDY", "Tiandy", nullptr, 678 },
    { DetectionType::CAMERA, "HANWHA", "Hanwha", nullptr, 679 },
    { DetectionType::CAMERA, "BOSCH", "Bosch", nullptr, 680 },
    { DetectionType::CAMERA, "VIVOTEK", "Vivotek", nullptr, 681 },
    { DetectionType::CAMERA, "MOBOTIX", "Mobotix", nullptr, 682 },
    { DetectionType::CAMERA, "GEOVISION", "GeoVision", nullptr, 683 },
    { DetectionType::CAMERA, "HANKVISION", "Hankvision", nullptr, 684 },
    { DetectionType::CAMERA, "AMCREST", "Amcrest", nullptr, 685 },
    { DetectionType::CAMERA, "LOREX", "Lorex", nullptr, 686 },
    { DetectionType::CAMERA, "SWANN", "Swann", nullptr, 687 },
    { DetectionType::CAMERA, "REOLINK", "Reolink", nullptr, 688 },
    { DetectionType::CAMERA, "EZVIZ", "EZVIZ", nullptr, 689 },
    { DetectionType::CAMERA, "YI", "Yi", nullptr, 690 },
    { DetectionType::CAMERA, "IMILAB", "Imilab", nullptr, 691 },
    { DetectionType::CAMERA, "NEST", "Nest", nullptr, 692 },
    { DetectionType::CAMERA, "GOPRO", "GoPro", nullptr, 693 },
    { DetectionType::CAMERA, "FLIR", "FLIR", nullptr, 694 },
    { DetectionType::CAMERA, "REALTEK", "Realtek", nullptr, 38 },
    { DetectionType::CAMERA, "ARLO", "Arlo", nullptr, 39 },
    { DetectionType::CAMERA, "BLINK", "Blink", nullptr, 40 },
    { DetectionType::CAMERA, "TUYA", "Tuya", nullptr, 41 },
    { DetectionType::CAMERA, "VERKADA", "Verkada", nullptr, 42 },
    { DetectionType::CAMERA, "AVIGILON", "Avigilon", nullptr, 43 },
    { DetectionType::CAMERA, "AXIS", "Axis", nullptr, 44 },
    { DetectionType::CAMERA, "I-PRO", "i-PRO", nullptr, 45 },
    { DetectionType::CAMERA, "DASHCAM", "Viofo|BlackVue|70mai|Thinkware|Nextbase|Vantrue|Rove|Redtiger", nullptr, 46 },
    { DetectionType::CAMERA, "FLEET CAMERA", "Lytx|Samsara", nullptr, 47 },
    { DetectionType::CAMERA, "HIDDEN CAMERA", "P2P-Cam|HDWifiCam|LookCam|TinyCam|V380|YCC365|Sricam|Yoosee|Zosi", nullptr, 48 },

    { DetectionType::AXON, "AXON EQUIP", "Axon-equip|TASER-equip", nullptr, 49 },
    { DetectionType::FLOCK, "FLOCK ACCESS", "Flock-acc?", nullptr, 50 },
    { DetectionType::FLOCK, "FLOCK NAME", "Flock-name?", nullptr, 51 },
    { DetectionType::META, "GLASSES", "Glasses?", nullptr, 52 },
    { DetectionType::META, "META RADIO", "Meta-radio", nullptr, 53 },
    // ---- META ---------------------------------------------------------------
    { DetectionType::META, "HEYCYAN", "HeyCyan", nullptr, 695 },
    { DetectionType::META, "RAY-BAN META", "RayBanMeta", nullptr, 54 },
    { DetectionType::META, "META DEVICE", "Meta|Meta-Tech", nullptr, 55 },
    { DetectionType::META, "LUXOTTICA", "Luxottica", nullptr, 56 },
    { DetectionType::META, "SPECTACLES", "Snap", nullptr, 57 },
    { DetectionType::META, "ROKID", "Rokid", nullptr, 58 },
    { DetectionType::META, "VUZIX", "Vuzix", nullptr, 59 },
};
const uint8_t kDeviceCount = sizeof(kDevices) / sizeof(kDevices[0]);

// Is `s` in the '|'-separated list -- exactly, or as a prefix of it when
// `prefix` is set, ignoring case for names (a person typed those).
static bool inList(const char* list, const char* s, bool prefix) {
    if (!list || !s || !s[0]) return false;
    const size_t sl = strlen(s);
    while (*list) {
        const char* end = strchr(list, '|');
        const size_t n = end ? (size_t)(end - list) : strlen(list);
        if (prefix ? (sl >= n && strncasecmp(s, list, n) == 0)
                   : (sl == n && strncmp(s, list, n) == 0))
            return true;
        if (!end) break;
        list = end + 1;
    }
    return false;
}

const char* description(const Device& d) {
    if (d.text==0xffff) return "Check WHY THIS MATCHED. A shared vendor or radio service cannot confirm a model, owner or active recording.";
    return ExtendedText::get(d.text,ExtendedText::Slot::DEVICE,"Radio clue only. See WHY THIS MATCHED. Extended details load from microSD when available."); }

const Device* find(DetectionType t, const char* vendor, const char* name) {
    for (uint8_t i = 0; i < kDeviceCount; i++)
        if (kDevices[i].type == t && inList(kDevices[i].names, name, true)) return &kDevices[i];
    for (uint8_t i = 0; i < kDeviceCount; i++)
        if (kDevices[i].type == t && inList(kDevices[i].vendors, vendor, false)) return &kDevices[i];
    return nullptr;
}

}

