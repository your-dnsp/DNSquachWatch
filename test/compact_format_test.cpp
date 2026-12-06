#include "compact_format.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cassert>
#include <climits>
#include <cstdint>
#include <string>
#include <cmath>
struct Buffer { char* p; size_t capacity; size_t written; };
int backend(void* ctx, const char* fmt, va_list args) {
    auto& b = *(Buffer*)ctx;
    const size_t available = b.written < b.capacity ? b.capacity - b.written : 0;
    const int n = vsnprintf(available ? b.p + b.written : nullptr, available, fmt, args);
    if (n > 0 && available) b.written += (size_t)n < available ? n : available - 1;
    return n;
}
#ifdef DNSP_ESP32_FORMAT_PROBE
extern int dnspReferenceFormat(char*, size_t, const char*, va_list);
#endif
void check(const char* fmt, ...) {
    va_list a, b;
    va_start(a, fmt); va_copy(b, a);
    char reference[2048];
#ifdef DNSP_ESP32_FORMAT_PROBE
    const int expected = dnspReferenceFormat(reference, sizeof reference, fmt, a);
#else
    const int expected = vsnprintf(reference, sizeof reference, fmt, a);
#endif
    va_end(a);
    for (size_t capacity : {size_t(0), size_t(1), size_t(7), size_t(32), sizeof reference}) {
        char output[2050]; memset(output, 0x55, sizeof output);
        Buffer destination{output, capacity, 0};
        va_list copy; va_copy(copy, b);
        #ifdef DNSP_ESP32_FORMAT_PROBE
        const int n = vsnprintf(output, capacity, fmt, copy);
#else
        const int n = CompactFormat::write(&destination, backend, fmt, copy);
#endif
        va_end(copy);
        assert(n == expected);
        if (capacity) assert(!strncmp(output, reference, capacity - 1) && output[capacity - 1 < (size_t)expected ? capacity - 1 : expected] == 0);
        assert((unsigned char)output[capacity] == 0x55);
    }
    va_end(b);
}
#ifdef DNSP_ESP32_FORMAT_PROBE
int dnspFormatTests() {
#else
int main() {
#endif
    for (const char* fmt : {"%llu", "%lld", "%lli", "%llx", "%llX", "%llo", "%+020lld", "%#020llx", "%-#24llo", "%.0llu", "%#.0llo", "% 25.20lld", "%*.*llu"}) {
        for (unsigned long long v : {0ULL,1ULL,7ULL,8ULL,15ULL,16ULL,255ULL,4294967296ULL,ULLONG_MAX,1ULL<<63}) {
            if (!strcmp(fmt, "%*.*llu")) check(fmt, 26, 23, v);
            else check(fmt, v);
        }
    }
    for (const char* flags : {"", "-", "+", " ", "#", "0", "-#", "+0", " #0"}) {
        for (int width : {0, 1, 8, 24, 70}) {
            for (int precision : {-1, 0, 1, 16, 25}) {
                for (char conversion : std::string("diuoxX")) {
                    char fmt[80];
                    if (precision >= 0) snprintf(fmt, sizeof fmt, "A%%%s%d.%dll%cZ", flags, width, precision, conversion);
                    else snprintf(fmt, sizeof fmt, "A%%%s%dll%cZ", flags, width, conversion);
                    for (unsigned long long value : {0ULL, 1ULL, 8ULL, 0x100000001ULL, ULLONG_MAX, 1ULL << 63})
                        check(fmt, value);
                }
            }
        }
    }
    check("%s %u %.3f %llu -> %02x %lld %.2f %s", "before", 15u, 3.125, ULLONG_MAX, 0xDDu, LLONG_MIN, -0.125, "after");
    check("%llu/%*.*s/%lld/%.*f", ULLONG_MAX, -10, 3, "abcdef", LLONG_MIN, 3, 1.25);
    check("hello %% %llu tail %% world", 42ULL);
    check("literal ll with %03d %.2f %s %c %ld %lu", 17, 1.25, "label", 'x', -12L, 33UL);
    for (int precision = 0; precision <= 9; ++precision)
        for (double value : {0.0, -0.0, 0.00000001, 42.999999, -179.999999, 1.234567890123, 1e12}) {
            check("%.*f|%llu|%.8f", precision, value, ULLONG_MAX, -value);
            check("%+.3e|%lld|%.9g", value, LLONG_MIN, value);
        }
    check("Card: %llu MiB. Volume: %llu MiB. Used: %s; errors %lu", 8192ULL, 7674ULL, "12 MiB", 0UL);
    puts("compact_format_test: integer boundaries, mixed arguments, precision/padding, truncation/counts PASS");
    return 0;
}
