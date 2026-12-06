// SquachWatch-CYD — MY ALERTS storage. See include/my_alerts.h.
#include "my_alerts.h"
#include <Preferences.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

namespace MyAlerts {

namespace {

// One NVS blob of fixed records, the ignore list's way: eight records of 49
// bytes is 392, one key, one read at boot.
struct Rec {
    char pat[PAT_MAX + 1];
    char label[LABEL_MAX + 1];
};

Rec         s_rec[MAX];
bool        s_began = false;
uint8_t     s_count = 0;
Preferences s_prefs;

const char* NS  = "myalerts";
const char* KEY = "list";

void recount() {
    s_count = 0;
    for (uint8_t i = 0; i < MAX; i++) if (s_rec[i].pat[0]) s_count++;
}

bool save() {
    if (!s_began) return false;
    if (!s_count) return !s_prefs.isKey(KEY) || s_prefs.remove(KEY);
    return s_prefs.putBytes(KEY, s_rec, sizeof s_rec) == sizeof s_rec;
}

void copyText(char* dst, size_t cap, const char* src) {
    snprintf(dst, cap, "%s", src ? src : "");
}

}  // namespace

void begin() {
    if (s_began) return;
    memset(s_rec, 0, sizeof s_rec);
    s_began = s_prefs.begin(NS, false);
    if (!s_began) return;
    const size_t have = s_prefs.getBytesLength(KEY);
    if (have == sizeof s_rec && s_prefs.getBytes(KEY, s_rec, have) != have)
        memset(s_rec, 0, sizeof s_rec);
    // Whatever came off the flash is terminated before anything prints it.
    for (uint8_t i = 0; i < MAX; i++) {
        s_rec[i].pat[PAT_MAX] = '\0';
        s_rec[i].label[LABEL_MAX] = '\0';
        if (check(s_rec[i].pat)==Check::TOO_WIDE) memset(&s_rec[i],0,sizeof s_rec[i]);
    }
    recount();
}

uint8_t count() { return s_count; }

bool used(uint8_t slot) { return slot < MAX && s_rec[slot].pat[0]; }

const char* pattern(uint8_t slot) { return slot < MAX ? s_rec[slot].pat : ""; }
const char* label(uint8_t slot)   { return slot < MAX ? s_rec[slot].label : ""; }

const char* tag(uint8_t slot) {
    if (slot >= MAX) return "";
    return s_rec[slot].label[0] ? s_rec[slot].label : s_rec[slot].pat;
}

int8_t nth(uint8_t n) {
    for (uint8_t i = 0; i < MAX; i++) {
        if (!s_rec[i].pat[0]) continue;
        if (n-- == 0) return (int8_t)i;
    }
    return -1;
}

int8_t add(const char* pat, const char* lab) {
    Rec candidate{};
    copyText(candidate.pat,sizeof candidate.pat,pat);
    copyText(candidate.label,sizeof candidate.label,lab);
    if (check(candidate.pat)==Check::TOO_WIDE) return -1;
    for (uint8_t i = 0; i < MAX; i++) {
        if (s_rec[i].pat[0]) continue;
        s_rec[i]=candidate;
        recount();
        if (!save()) {
            memset(&s_rec[i], 0, sizeof s_rec[i]);
            recount();
            return -1;
        }
        return (int8_t)i;
    }
    return -1;
}

bool setLabel(uint8_t slot, const char* lab) {
    if (!used(slot)) return false;
    char before[LABEL_MAX + 1];
    memcpy(before, s_rec[slot].label, sizeof before);
    copyText(s_rec[slot].label, sizeof s_rec[slot].label, lab);
    if (save()) return true;
    memcpy(s_rec[slot].label, before, sizeof before);
    return false;
}

bool remove(uint8_t slot) {
    if (!used(slot)) return false;
    const Rec before = s_rec[slot];
    memset(&s_rec[slot], 0, sizeof s_rec[slot]);
    recount();
    if (save()) return true;
    s_rec[slot] = before;
    recount();
    return false;
}

void forget() {
    memset(s_rec, 0, sizeof s_rec);
    s_count = 0;
}

void clear() {
    forget();
    save();
}

int8_t match(const char* ssid) {
    if (!s_count || !ssid || !ssid[0]) return -1;
    for (uint8_t i = 0; i < MAX; i++)
        if (s_rec[i].pat[0] && nameMatches(s_rec[i].pat, ssid)) return (int8_t)i;
    return -1;
}

}  // namespace MyAlerts

namespace MyAlerts {
const char* retainedTag(uint8_t slot) {
    // Bounded, on demand, main task only. Never overwrite a string while a
    // finding or pending queue can still reference it.
    static char (*pool)[LABEL_MAX+1]=nullptr;
    static uint8_t usedN=0;
    const char* source=tag(slot);
    if(!source[0])return "My WiFi rule";
    char labelText[LABEL_MAX+1];
    snprintf(labelText,sizeof labelText,"%s",source);
    if(!pool)pool=(char (*)[LABEL_MAX+1])calloc(16,LABEL_MAX+1);
    if(!pool)return "My WiFi rule";
    for(uint8_t i=0;i<usedN;++i)if(!strcmp(pool[i],labelText))return pool[i];
    if(usedN==16)return "My WiFi rule";
    snprintf(pool[usedN],LABEL_MAX+1,"%s",labelText);
    return pool[usedN++];
}
}
