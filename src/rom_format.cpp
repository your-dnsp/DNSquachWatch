// Classic ESP32 only: use its existing ROM formatter, with a checked bridge
// for 64-bit integer conversions and the pinned toolchain's floating backend.
#if defined(ARDUINO_ARCH_ESP32) && defined(CYD)
#include "sdkconfig.h"
#if !defined(CONFIG_IDF_TARGET_ESP32)
#error ROM formatting bridge requires the classic ESP32 target
#endif
#include "compact_format.h"
#include <stdio.h>
#include <reent.h>
#include <sys/stdio.h>
#include "esp32/rom/libc_stubs.h"
// Arduino's generic SDK advertises a PSRAM workaround even for WROOM CYDs.
// This bridge is scoped to the no-PSRAM receiver target; never apply it to
// a board which enables external RAM or passes external buffers into ROM.
#if defined(BOARD_HAS_PSRAM)
#error ROM formatting bridge is only for the classic no-PSRAM CYD
#endif
extern "C" {
int dnsp_rom_svfprintf(struct _reent*, FILE*, const char*, va_list);
int dnsp_rom_vfprintf(struct _reent*, FILE*, const char*, va_list);
int _printf_float(struct _reent*, void*, FILE*,
                  int (*)(struct _reent*, FILE*, const char*, size_t), va_list*);
void __real_esp_newlib_init(void);
void __sinit(struct _reent*);
void __wrap_esp_newlib_init(void) {
    __real_esp_newlib_init();
    // The pinned SDK initializes both core pointers to its syscall table.
    // Populate the same hook used by CONFIG_NEWLIB_NANO_FORMAT, without
    // changing scanf, allocators, FILE layouts, or any other libc functions.
    syscall_table_ptr_pro->_printf_float = &_printf_float;
    syscall_table_ptr_app->_printf_float = &_printf_float;
}
}
namespace {
struct Context { struct _reent* reent; FILE* file; bool string; };
int output(void* opaque, const char* format, va_list args) {
    Context& c = *(Context*)opaque;
    return c.string ? dnsp_rom_svfprintf(c.reent, c.file, format, args)
                    : dnsp_rom_vfprintf(c.reent, c.file, format, args);
}
int format(struct _reent* r, FILE* f, const char* text, va_list args, bool string) {
    Context context{r, f, string};
    if (!string) { if (!r->__sdidinit) __sinit(r); if (!(f->_flags & __SSTR)) __lock_acquire_recursive(f->_lock); }
    const int result = CompactFormat::write(&context, output, text, args);
    if (!string && !(f->_flags & __SSTR)) __lock_release_recursive(f->_lock);
    return result;
}
}
extern "C" int __wrap__svfprintf_r(struct _reent* r, FILE* f, const char* text, va_list a) {
    return format(r, f, text, a, true);
}
extern "C" int __wrap__svfiprintf_r(struct _reent* r, FILE* f, const char* text, va_list a)
    __attribute__((alias("__wrap__svfprintf_r")));
extern "C" int __wrap__vfprintf_r(struct _reent* r, FILE* f, const char* text, va_list a) {
    return format(r, f, text, a, false);
}
extern "C" int __wrap__vfiprintf_r(struct _reent* r, FILE* f, const char* text, va_list a)
    __attribute__((alias("__wrap__vfprintf_r")));
#endif
