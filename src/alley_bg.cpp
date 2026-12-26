// ALLEY CAT background -- see include/alley_bg.h. Pixel art by Alley Cat.
#include "alley_bg.h"
#include "draw_band.h"
#include "alley_surface.h"

#if SQW_ART_PACK

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "settings.h"
#include "theme.h"

#if defined(ARDUINO_ARCH_ESP32)
#include <fcntl.h>
#include "ff.h"
#include <esp_heap_caps.h>
#include <unistd.h>
#include "frame_push.h"
// g_frameSprite: the screen buffer, so a draw can tell it was handed that and
// not the panel. Only then is writing its bytes the same as drawing.
#include "fast_sprite.h"
extern bool frameBufferOk;
#else
#include <cstdio>
#include <cstdlib>
#include <vector>
#endif

namespace AlleyBg {
namespace {

// ---- the file ----------------------------------------------------------
// Laid out by tools/make_pack.py; that file's docstring is the reference.
const uint16_t HEAD = 128;
const uint16_t BG_W = 320, BG_H = 192;
const uint16_t FR = 48;
const uint16_t FR_BYTES = FR * FR;
const uint16_t MIN_FRAMES = 64;        // every pose below is in the first 64
const uint8_t  KIND_ALLEY = 1;

bool     s_ready = false;
bool s_checkPending=false;
uint32_t s_checkAt=0,s_checkEnd=0,s_checkCRC=0,s_expectedCRC=0;
uint32_t s_bgOff = 0, s_frOff = 0;
uint32_t s_txOff = 0, s_txLen = 0;     // her words; 0 long in a pack from before them
uint8_t  s_key = 0xE3;

#if defined(ARDUINO_ARCH_ESP32)
// Through the VFS, not the Arduino File: that puts a 4 KB stdio buffer on
// the heap (see SdLog::logEvent), and a big read goes straight from the
// card into the destination this way. The file is opened and closed every
// frame, so the pack never holds one of the card's two file slots.
char s_path[80] = {0};
int  s_fd = -1;
// Keep a sequential reader only during idle validation. A dedicated FatFs
// handle leaves both Arduino file slots available to the logger and backups.
FIL* checkFile = nullptr;
uint8_t checkDrive = 255;
void closeCheck() {
    if (checkFile) { f_close(checkFile); free(checkFile); checkFile=nullptr; }
}
bool checkRead(uint8_t* bytes, size_t n) {
    if (!checkFile && checkDrive < 10 &&
        heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= sizeof(FIL)+12288) {
        char path[84];
        snprintf(path,sizeof path,"%u:%s",unsigned(checkDrive),s_path+3); // strip /sd
        FIL* f = (FIL*)calloc(1,sizeof(FIL));
        if (f) {
            if (f_open(f,path,FA_READ)==FR_OK) {
                checkFile=f;
                if (f_size(f)!=s_checkEnd || f_lseek(f,s_checkAt)!=FR_OK || f_tell(f)!=s_checkAt) {
                    closeCheck();return false;
                }
            } else free(f);
        }
    }
    if (checkFile) {
        UINT got=0;
        return f_read(checkFile,bytes,n,&got)==FR_OK && got==n;
    }
    return false;
}
bool srcOpen() {
    if (s_fd >= 0) return true;
    s_fd = ::open(s_path, O_RDONLY);
    return s_fd >= 0;
}
void srcClose() { if (s_fd >= 0) { ::close(s_fd); s_fd = -1; } }
bool srcRead(uint32_t off, void* dst, size_t n) {
    if (s_fd < 0 || ::lseek(s_fd, (off_t)off, SEEK_SET) != (off_t)off) return false;
    uint8_t* p = (uint8_t*)dst;
    while (n) {
        const ssize_t r = ::read(s_fd, p, n);
        if (r <= 0) return false;
        p += r; n -= (size_t)r;
    }
    return true;
}
uint32_t srcSize() {
    const off_t end = s_fd >= 0 ? ::lseek(s_fd, 0, SEEK_END) : -1;
    return end > 0 ? (uint32_t)end : 0;
}
#else
std::vector<uint8_t> s_mem;
bool srcOpen() { return !s_mem.empty(); }
void srcClose() {}
bool srcRead(uint32_t off, void* dst, size_t n) {
    if ((size_t)off + n > s_mem.size()) return false;
    memcpy(dst, s_mem.data() + off, n);
    return true;
}
uint32_t srcSize() { return (uint32_t)s_mem.size(); }
#endif

uint32_t crc32(uint32_t c, const uint8_t* p, size_t n) {
    c = ~c;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

// The header, the sizes, and a CRC over all of it: a pack copied half-way,
// or a different file with the same name, is turned away once here rather
// than drawn as noise every frame.
const char* validate(bool checksum=true) {
    uint8_t h[HEAD];
    if (!srcRead(0, h, HEAD)) return "too short";
    auto u16 = [&](int o) { return (uint16_t)(h[o] | (h[o + 1] << 8)); };
    auto u32 = [&](int o) { return (uint32_t)u16(o) | ((uint32_t)u16(o + 2) << 16); };
    if (memcmp(h, "SQPK", 4) != 0)                  return "not a SquachWatch pack";
    if (u16(4) != 1 || u16(6) != HEAD)              return "a newer pack version";
    if (h[23] != KIND_ALLEY)                        return "not the ALLEY CAT pack";
    if (u16(8) != BG_W || u16(10) != BG_H)          return "picture is the wrong size";
    if (u16(16) != FR || u16(18) != FR)             return "cat frames are the wrong size";
    const uint16_t frames = u16(20);
    if (frames < MIN_FRAMES || frames > 256)                        return "too few cat frames";
    const uint32_t bgOff = u32(12), frOff = u32(24);
    if (bgOff < HEAD || bgOff + (uint32_t)BG_W * BG_H > frOff) return "bad layout";
    const uint32_t artEnd = frOff + (uint32_t)frames * FR_BYTES;
    const uint32_t txOff = u32(96), txLen = u32(100);
    if (txLen && (txOff < artEnd || txLen > 0xFFFF)) return "bad layout";
    const uint32_t size = txLen ? txOff + txLen : artEnd;
    if (size > 1024u*1024u || bgOff > size || frOff > size || artEnd < frOff || (txLen && size < txOff) || srcSize() != size)                          return "wrong length (copied part-way?)";
    uint32_t crc = 0;
    uint8_t buf[512];
    for (uint32_t off = HEAD; checksum && off < size; off += sizeof buf) {
        const size_t n = (size - off) < sizeof buf ? (size_t)(size - off) : sizeof buf;
        if (!srcRead(off, buf, n)) return "read failed";
        crc = crc32(crc, buf, n);
    }
    if (checksum && crc != u32(28))                             return "damaged (checksum)";
    s_bgOff = bgOff; s_frOff = frOff; s_key = h[22];
    s_txOff = txLen ? txOff : 0; s_txLen = txLen;
    return nullptr;
}

// ---- colour ------------------------------------------------------------
// The panel's own 8 -> 16 bit expansion (TFT_eSPI's, and sim/TFT_eSPI.h's).
uint16_t c565(uint8_t v) {
    const uint8_t r3 = (v >> 5) & 7, g3 = (v >> 2) & 7, b2 = v & 3;
    const uint8_t r5 = (uint8_t)((r3 << 2) | (r3 >> 1));
    const uint8_t g6 = (uint8_t)((g3 << 3) | g3);
    const uint8_t b5 = (uint8_t)((b2 << 3) | (b2 << 1) | (b2 >> 1));
    return (uint16_t)((r5 << 11) | (g6 << 5) | b5);
}
uint8_t c332(uint16_t c) {
    return (uint8_t)(((c >> 8) & 0xE0) | ((c >> 6) & 0x1C) | ((c >> 3) & 0x03));
}

// Behind a menu every other background fades toward BG (dimPaletteForOverlay);
// a picture has no palette to fade, so its bytes go through this instead.
uint8_t  s_lut[256];
uint16_t s_lutDim = 0, s_lutBg = 0;
const uint8_t* dimLut() {
    const uint16_t dim = Theme::overlayDim();
    if (!dim) return nullptr;
    if (dim != s_lutDim || Theme::BG != s_lutBg) {
        for (int v = 0; v < 256; v++) s_lut[v] = c332(Theme::blend(c565((uint8_t)v), Theme::BG, dim));
        s_lutDim = dim; s_lutBg = Theme::BG;
    }
    return s_lut;
}

// ---- drawing -------------------------------------------------------------
// One destination for both routes: the screen buffer's bytes on a board, or
// drawPixel() in the emulator (whose sprite keeps 16 bits a pixel).
struct Dst {
    TFT_eSPI* t = nullptr;
    uint8_t*  fb = nullptr;
    int w = 0, yBase = 0, height = 240;
    inline void put(int x, int y, uint8_t v) {
        if (fb) { AlleySurface::put(fb,w,height,yBase,x,y,v); }
        else    t->drawPixel(x, y, c565(v));
    }
};

// Where to draw: the 320x240 screen this pack was made for.
bool target(TFT_eSPI& t, Dst& d) {
    if (!s_ready || t.width() != BG_W || t.height() != 240) return false;
    d.t = &t;
    d.w = t.width();
#if defined(ARDUINO_ARCH_ESP32)
    // Bytes straight into the buffer only when this IS the 8-bit screen
    // buffer; anything else (the panel itself, after a failed allocation)
    // is not drawn at all. Pixel by pixel to the panel would be far too slow.
    FastSprite* s = g_frameSprite;
    if (!s || (TFT_eSPI*)s != &t || !frameBufferOk || s->getColorDepth() != 8 || !s->buf() ||
        s->bufW() != BG_W || (s->bufH() != 120 && s->bufH() != 240)) return false;
    d.fb = s->buf();
    d.w  = s->bufW();
    d.height=s->bufH();
    d.yBase=DrawBand::top(0);
#endif
    return true;
}

// A card pulled out mid-run reads as failures from here on. A few in a row
// and the pack is treated as gone until the next mount.
void failed(bool ok) {
    static uint8_t fails = 0;
    if (ok) { fails = 0; return; }
    if (++fails >= 8) {
        fails = 0;
        Serial.println("[pack] the card stopped answering: ALLEY CAT is off until it is back");
        cardGone();
    }
}

// Each frame's opaque box in art pixels (x0, y0, x1, y1), read the first time
// the frame is painted. Her paint() stands the lowest visible row on the feet,
// so it needs these before it draws a pixel.
uint8_t  s_box[MIN_FRAMES][4];
uint64_t s_boxKnown = 0;

bool frameBox(uint8_t f, uint8_t b[4]) {
    if (!(s_boxKnown >> f & 1u)) {
        uint8_t rows[12 * FR];
        int x0 = FR, y0 = FR, x1 = 0, y1 = 0;
        const uint32_t base = s_frOff + (uint32_t)f * FR_BYTES;
        for (int r0 = 0; r0 < FR; r0 += 12) {
            if (!srcRead(base + (uint32_t)r0 * FR, rows, sizeof rows)) return false;
            for (int j = 0; j < 12; j++)
                for (int i = 0; i < FR; i++) {
                    if (rows[j * FR + i] == s_key) continue;
                    if (i < x0) x0 = i;
                    if (i + 1 > x1) x1 = i + 1;
                    if (r0 + j < y0) y0 = r0 + j;
                    y1 = r0 + j + 1;
                }
        }
        if (x1 <= x0) x0 = x1 = y0 = y1 = 0;
        s_box[f][0] = (uint8_t)x0; s_box[f][1] = (uint8_t)y0;
        s_box[f][2] = (uint8_t)x1; s_box[f][3] = (uint8_t)y1;
        s_boxKnown |= (uint64_t)1 << f;
    }
    memcpy(b, s_box[f], 4);
    return true;
}

}  // namespace

bool ready() { return s_ready; }

void endFrame() { srcClose(); }

namespace {
// One of her words' small reads, inside the words block. A touch asks for a
// line between frames, with the file shut, so it is opened for the read and
// shut again unless a frame was already holding it.
bool wordsRead(uint32_t off, void* dst, size_t n) {
    if (!s_ready || !s_txLen || off + n > s_txLen) return false;
#if defined(ARDUINO_ARCH_ESP32)
    const bool wasOpen = s_fd >= 0;
#else
    const bool wasOpen = true;
#endif
    if (!srcOpen()) return false;
    const bool ok = srcRead(s_txOff + off, dst, n);
    if (!wasOpen) srcClose();
    return ok;
}
// Group g's entry: its line count and the index of its first line.
bool group(uint8_t g, uint8_t& count, uint16_t& first) {
    uint8_t e[3];
    if (!wordsRead(0, e, 1) || g >= e[0] || !wordsRead(1 + 3u * g, e, 3)) return false;
    count = e[0];
    first = (uint16_t)(e[1] | (e[2] << 8));
    return true;
}
}  // namespace

uint8_t lineCount(uint8_t g) {
    uint8_t count = 0;
    uint16_t first = 0;
    return group(g, count, first) ? count : 0;
}

bool line(uint8_t g, uint8_t i, char* out, size_t n) {
    if (!out || n < 2) return false;
    out[0] = 0;
    uint8_t count = 0, groups = 0;
    uint16_t first = 0;
    if (!group(g, count, first) || i >= count || !wordsRead(0, &groups, 1)) return false;
    uint8_t o[2];
    if (!wordsRead(1 + 3u * groups + 2u * (first + i), o, 2)) return false;
    const uint32_t at = (uint32_t)(o[0] | (o[1] << 8));
    if (at >= s_txLen) return false;
    size_t take = n - 1;
    if (take > s_txLen - at) take = s_txLen - at;
    if (!wordsRead(at, out, take)) { out[0] = 0; return false; }
    out[take] = 0;   // the NUL in the file ends it sooner
    return out[0] != 0;
}

bool paint(TFT_eSPI& t, uint8_t f, int feetX, int feetY, int size, bool mirror,
           int yTop, int yBottom, int& left, int& top, int& right, int& bottom) {
    left = top = right = bottom = 0;
    Dst d;
    if (f >= MIN_FRAMES || size <= 0 || !target(t, d)) return false;
    if (!srcOpen()) { failed(false); return false; }
    uint8_t b[4];
    if (!frameBox(f, b)) { failed(false); return false; }
    if (b[2] <= b[0]) return true;                     // an empty frame: nothing to show
    auto sc = [size](int v) { return v * size / FR; };
    // Mirrored, column i lands where column 47-i would.
    const int ax0 = mirror ? FR - b[2] : b[0], ax1 = mirror ? FR - b[0] : b[2];
    const int sx0 = sc(ax0), sx1 = sc(ax1), sy0 = sc(b[1]), sy1 = sc(b[3]);
    if (sx1 <= sx0 || sy1 <= sy0) return true;
    const int l = feetX - size / 2, tp = feetY - sy1;
    left = l + sx0; top = tp + sy0; right = l + sx1; bottom = feetY;
    const uint8_t* lut = dimLut();
#if defined(ARDUINO_ARCH_ESP32)
    // DNSP: SD has its own controller; foreground reads are serialized.
#endif
    uint8_t rows[12 * FR];
    const uint32_t base = s_frOff + (uint32_t)f * FR_BYTES;
    bool ok = true;
    for (int r0 = b[1] / 12 * 12; r0 < b[3] && ok; r0 += 12) {
        if (tp + sc(r0) >= yBottom) break;
        if (tp + sc(r0 + 12) <= yTop) continue;
        if (!srcRead(base + (uint32_t)r0 * FR, rows, sizeof rows)) { ok = false; break; }
        for (int j = 0; j < 12; j++) {
            const int r = r0 + j;
            const int y0 = tp + sc(r), y1 = tp + sc(r + 1);
            if (y1 <= y0) continue;
            const uint8_t* row = rows + j * FR;
            for (int i = b[0]; i < b[2]; i++) {
                const uint8_t v = row[i];
                if (v == s_key) continue;
                const int pos = mirror ? FR - 1 - i : i;
                int x0 = l + sc(pos), x1 = l + sc(pos + 1);
                if (x1 <= x0) continue;
                if (x0 < 0) x0 = 0;
                if (x1 > d.w) x1 = d.w;
                const uint8_t c = lut ? lut[v] : v;
                for (int y = y0 < yTop ? yTop : y0; y < y1 && y < yBottom; y++)
                    for (int x = x0; x < x1; x++) d.put(x, y, c);
            }
        }
    }
#if defined(ARDUINO_ARCH_ESP32)

#endif
    failed(ok);
    return ok;
}

bool drawScene(TFT_eSPI& t, int yTop, int yBottom, int floor) {
    Dst d;
    if (yBottom <= yTop || floor <= 0 || !target(t, d)) return false;
    // Her layout: the picture's 192 rows stretched over screen rows 0..floor,
    // the way her alley_scene.cpp draws it, so every spot she knows (the
    // crate, the dumpster, the door) is where her numbers say. Below the
    // floor the wet ground carries on, mirrored.
    auto artRow = [floor](int y) {
        if (y >= floor) y = 2 * floor - 1 - y;
        if (y < 0) y = 0;
        int r = y * BG_H / floor;
        return r >= BG_H ? BG_H - 1 : r;
    };
    yTop=DrawBand::top(yTop);yBottom=DrawBand::bot(yBottom);
    if (yBottom > 240) yBottom = 240;
    const uint8_t* lut = dimLut();
#if defined(ARDUINO_ARCH_ESP32)
    // DNSP: SD has its own controller; foreground reads are serialized.
#endif
    bool ok = srcOpen();
#if defined(ARDUINO_ARCH_ESP32)
    if (ok && yTop == 0 && d.height == 240) {
        // The whole picture in one read into the top of the buffer, then
        // spread over the band in place: downward from the bottom when the
        // floor is lower than 192 (a source row is never above where it
        // goes), upward from the top when it is higher.
        uint8_t* fb = d.fb;
        ok = srcRead(s_bgOff, fb, (size_t)BG_W * BG_H);
        if (ok) {
            const int lim = floor < yBottom ? floor : yBottom;
            if (floor >= BG_H) {
                for (int y = lim - 1; y >= 0; y--) {
                    const int r = artRow(y);
                    if (r != y) memcpy(fb + (size_t)y * BG_W, fb + (size_t)r * BG_W, BG_W);
                }
            } else {
                for (int y = 0; y < lim; y++) {
                    const int r = artRow(y);
                    if (r != y) memcpy(fb + (size_t)y * BG_W, fb + (size_t)r * BG_W, BG_W);
                }
            }
            for (int y = floor; y < yBottom; y++)
                memcpy(fb + (size_t)y * BG_W, fb + (size_t)(2 * floor - 1 - y >= 0 ? 2 * floor - 1 - y : 0) * BG_W, BG_W);
            if (lut)
                for (int y = 0; y < yBottom; y++) {
                    uint8_t* p = fb + (size_t)y * BG_W;
                    for (int x = 0; x < BG_W; x++) p[x] = lut[p[x]];
                }
        }
    } else
#endif
    if (ok) {
        uint8_t line[BG_W];
        for (int y = yTop; y < yBottom && ok; y++) {
            ok = srcRead(s_bgOff + (uint32_t)artRow(y) * BG_W, line, BG_W);
            for (int x = 0; ok && x < BG_W; x++) d.put(x, y, lut ? lut[line[x]] : line[x]);
        }
    }
#if defined(ARDUINO_ARCH_ESP32)

#endif
    failed(ok);
    return ok;
}

bool draw(TFT_eSPI& t, uint32_t, int yTop, int yBottom) {
    const bool ok = drawScene(t, yTop, yBottom, yBottom);
    endFrame();
    return ok;
}

void cardMounted(uint8_t drive) {
#if defined(ARDUINO_ARCH_ESP32)
    closeCheck();
    checkDrive=drive;
    static const char* const PATHS[] = { "/sd/DNSP Content/v2.0/packs/ALLEYCAT.PAK" };
    s_ready = false;
    s_boxKnown = 0;
    // Validate the header now; the body checksum is bounded idle work.
    // Never scan a 200 KB pack synchronously in the mount or drawing path.
    s_checkPending=false;
    for (const char* p : PATHS) {
        strncpy(s_path,p,sizeof s_path-1);
        if(!srcOpen())continue;
        const char* why=validate(false);
        uint8_t header[HEAD];
        if(!why && srcRead(0,header,HEAD)) {
            s_expectedCRC=uint32_t(header[28])|(uint32_t(header[29])<<8)|(uint32_t(header[30])<<16)|(uint32_t(header[31])<<24);
            s_checkAt=HEAD;s_checkEnd=srcSize();s_checkCRC=0;s_checkPending=true;
        }
        srcClose();
        if(s_checkPending)break;
        if(why)Serial.printf("[pack] rejected: %s\n",why);
    }
    Settings::setArtPackReady(false);
#endif
}

void tick(bool storageIdle) {
#if defined(ARDUINO_ARCH_ESP32)
    if(!s_checkPending)return;
    if(!storageIdle){closeCheck();return;}
    uint8_t bytes[512];
    // End the first transfer on a sector boundary. Keep the CRC over exactly
    // the original payload, including its short first and final sectors.
    size_t n=sizeof bytes-(s_checkAt%sizeof bytes);
    if(n>s_checkEnd-s_checkAt)n=s_checkEnd-s_checkAt;
    bool ok=checkRead(bytes,n);
    if(!checkFile) {
        // No allocation headroom: the original bounded reader still works.
        ok=srcOpen() && srcRead(s_checkAt,bytes,n);srcClose();
    }
    if(!ok){cardGone();Serial.println("[pack] read failed; companion unavailable");return;}
    s_checkCRC=crc32(s_checkCRC,bytes,n);s_checkAt+=n;
    if(s_checkAt==s_checkEnd){
        closeCheck();
        s_checkPending=false;s_ready=s_checkCRC==s_expectedCRC;Settings::setArtPackReady(s_ready);
        Serial.println(s_ready?"[pack] ALLEY CAT verified; art by Alley Cat":"[pack] checksum failed; companion unavailable");
    }
#else
    (void)storageIdle;
#endif
}

void cardGone() {
    s_checkPending=false;
#if defined(ARDUINO_ARCH_ESP32)
    closeCheck();
    srcClose();
#endif
    s_ready = false;
    Settings::setArtPackReady(false);
}

bool loadFromMemory(const uint8_t* data, size_t len) {
#if defined(ARDUINO_ARCH_ESP32)
    (void)data; (void)len;
    return false;
#else
    s_mem.assign(data, data + len);
    s_boxKnown = 0;
    const char* why = validate();
    s_ready = !why;
    if (!s_ready) s_mem.clear();
    Settings::setArtPackReady(s_ready);
    return s_ready;
#endif
}

}  // namespace AlleyBg

#if !defined(ARDUINO_ARCH_ESP32)
// The emulator's card: packs/alleycat/ALLEYCAT.PAK next to the sim folder, or
// SQUACH_PACK (empty to run without one). Read before main() so --bg can pick
// it; the browser build has no files and gets its copy from the page instead.
namespace {
struct SimCard {
    SimCard() {
        const char* p = getenv("SQUACH_PACK");
        if (!p) p = "../microSD-content/DNSP Content/v2.0/packs/ALLEYCAT.PAK";
        if (!*p) return;
        FILE* f = fopen(p, "rb");
        if (!f) return;
        std::vector<uint8_t> b;
        uint8_t buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
        fclose(f);
        AlleyBg::loadFromMemory(b.data(), b.size());
    }
} s_simCard;
}  // namespace
#endif

#else  // no card pack on this board

namespace AlleyBg {
void cardMounted(uint8_t) {}
void cardGone() {}
bool ready() { return false; }
bool draw(TFT_eSPI&, uint32_t, int, int) { return false; }
bool drawScene(TFT_eSPI&, int, int, int) { return false; }
bool paint(TFT_eSPI&, uint8_t, int, int, int, bool, int, int, int& l, int& t, int& r, int& b) { l = t = r = b = 0; return false; }
void endFrame() {}
void tick(bool) {}
uint8_t lineCount(uint8_t) { return 0; }
bool line(uint8_t, uint8_t, char* out, size_t n) { if (out && n) out[0] = 0; return false; }
bool loadFromMemory(const uint8_t*, size_t) { return false; }
}

#endif
