#include "compact_format.h"
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <errno.h>
#include <string.h>

namespace CompactFormat {
namespace {
struct Sink {
    void* context;
    Output output;
    int total = 0;
    Sink(void* c, Output f) : context(c), output(f) {}
    bool add(int n) {
        if (n < 0) return false;
        if (n > INT_MAX - total) { errno = EOVERFLOW; return false; }
        total += n;
        return true;
    }
    bool text(const char* p, int n) { return add(print(context, output, "%.*s", n, p)); }
    bool pad(int n, bool zero) {
        static const char spaces[] = "                                ";
        static const char zeros[] = "00000000000000000000000000000000";
        while (n > 0) {
            const int take = n > 32 ? 32 : n;
            if (!text(zero ? zeros : spaces, take)) return false;
            n -= take;
        }
        return true;
    }
};
struct Spec {
    bool left = false, plus = false, space = false, alternate = false, zero = false;
    int width = 0, precision = -1;
    char length = 0, conversion = 0;
};
bool number(const char*& p, int& v) {
    v = 0;
    while (*p >= '0' && *p <= '9') {
        if (v > (INT_MAX - (*p - '0')) / 10) return false;
        v = v * 10 + *p++ - '0';
    }
    return true;
}
bool parse(const char*& p, Spec& s, va_list& cursor) {
    for (;;) {
        if (*p == '-') s.left = true;
        else if (*p == '+') s.plus = true;
        else if (*p == ' ') s.space = true;
        else if (*p == '#') s.alternate = true;
        else if (*p == '0') s.zero = true;
        else break;
        ++p;
    }
    if (*p == '*') {
        ++p;
        s.width = va_arg(cursor, int);
        if (s.width == INT_MIN) return false;
        if (s.width < 0) { s.left = true; s.width = -s.width; }
    } else if (!number(p, s.width)) return false;
    if (*p == '.') {
        ++p;
        if (*p == '*') { ++p; s.precision = va_arg(cursor, int); if (s.precision < 0) s.precision = -1; }
        else if (!number(p, s.precision)) return false;
    }
    if (*p == 'l' || *p == 'h') {
        s.length = *p++;
        if (*p == s.length) { ++p; s.length = s.length == 'l' ? 'q' : 'H'; }
    } else if (*p == 'z' || *p == 'j' || *p == 't' || *p == 'L') s.length = *p++;
    if (!*p) return false;
    s.conversion = *p++;
    return true;
}
// Consume the same promoted type as the platform formatter. Each backend call
// receives its own va_copy; the mixed 32/64-bit cursor never depends on the
// backend's undocumented post-call va_list state.
bool advance(const Spec& s, va_list& cursor) {
    switch (s.conversion) {
    case 'd': case 'i':
        if (s.length == 'q') (void)va_arg(cursor, long long);
        else if (s.length == 'l') (void)va_arg(cursor, long);
        else if (s.length == 'j') (void)va_arg(cursor, intmax_t);
        else if (s.length == 'z' || s.length == 't') (void)va_arg(cursor, ptrdiff_t);
        else (void)va_arg(cursor, int);
        return true;
    case 'u': case 'o': case 'x': case 'X':
        if (s.length == 'q') (void)va_arg(cursor, unsigned long long);
        else if (s.length == 'l') (void)va_arg(cursor, unsigned long);
        else if (s.length == 'j') (void)va_arg(cursor, uintmax_t);
        else if (s.length == 'z' || s.length == 't') (void)va_arg(cursor, size_t);
        else (void)va_arg(cursor, unsigned int);
        return true;
    case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
        if (s.length == 'L') (void)va_arg(cursor, long double);
        else (void)va_arg(cursor, double);
        return true;
    case 'c': (void)va_arg(cursor, int); return true;
    case 's': (void)va_arg(cursor, const char*); return true;
    case 'p': (void)va_arg(cursor, void*); return true;
    case '%': return true;
    default: return false;
    }
}
bool wide(Sink& out, const Spec& s, va_list& cursor) {
    const bool signedValue = s.conversion == 'd' || s.conversion == 'i';
    uint64_t value;
    char sign = 0;
    if (signedValue) {
        const long long v = va_arg(cursor, long long);
        value = (uint64_t)v;
        if (v < 0) { sign = '-'; value = ~value + 1; }
        else if (s.plus) sign = '+';
        else if (s.space) sign = ' ';
    } else value = va_arg(cursor, unsigned long long);
    const bool nonzero = value != 0;
    const unsigned base = s.conversion == 'o' ? 8 : (s.conversion == 'x' || s.conversion == 'X') ? 16 : 10;
    const char* alphabet = s.conversion == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
    char buffer[64];
    char* p = buffer + sizeof buffer;
    if (value || s.precision != 0) {
        do { *--p = alphabet[value % base]; value /= base; } while (value);
    }
    int digits = (int)(buffer + sizeof buffer - p);
    char prefix[2]; int prefixN = 0;
    if (sign) prefix[prefixN++] = sign;
    if (s.alternate && base == 16 && nonzero) { prefix[0] = '0'; prefix[1] = s.conversion; prefixN = 2; }
    int leading = s.precision > digits ? s.precision - digits : 0;
    if (s.alternate && base == 8 && !leading && (!digits || *p != '0')) leading = 1;
    if (leading > INT_MAX - digits - prefixN) { errno = EOVERFLOW; return false; }
    const int content = prefixN + leading + digits;
    const int padding = s.width > content ? s.width - content : 0;
    const bool zeroPad = s.zero && !s.left && s.precision < 0;
    if (!s.left && !zeroPad && !out.pad(padding, false)) return false;
    if (prefixN && !out.text(prefix, prefixN)) return false;
    if (zeroPad && !out.pad(padding, true)) return false;
    if (!out.pad(leading, true) || !out.text(p, digits)) return false;
    return !s.left || out.pad(padding, false);
}
bool hasWide(const char* p) {
    while (*p) {
        if (*p++ != '%') continue;
        if (*p == '%') { ++p; continue; }
        while (*p && (*p < 'A' || (*p > 'Z' && *p < 'a') || *p > 'z')) ++p;
        if (p[0] == 'l' && p[1] == 'l') return true;
        if (*p) ++p;
    }
    return false;
}
}
int print(void* context, Output output, const char* format, ...) {
    va_list args; va_start(args, format);
    const int n = output(context, format, args);
    va_end(args);
    return n;
}
int write(void* context, Output output, const char* format, va_list args) {
    if (!hasWide(format)) return output(context, format, args);
    Sink out{context, output};
    va_list cursor; va_copy(cursor, args);
    const char* p = format;
    bool okay = true;
    while (*p && okay) {
        const char* start = p;
        while (*p && *p != '%') ++p;
        if (p != start && !out.text(start, (int)(p - start))) { okay = false; break; }
        if (!*p) break;
        start = p++;
        va_list before; va_copy(before, cursor);
        Spec spec;
        if (!parse(p, spec, cursor)) { va_end(before); okay = false; errno = EINVAL; break; }
        const bool integer = strchr("diuoxX", spec.conversion) != nullptr;
        if (spec.length == 'q' && integer) okay = wide(out, spec, cursor);
        else {
            char token[96];
            const size_t n = (size_t)(p - start);
            if (n >= sizeof token) { errno = EINVAL; okay = false; }
            else {
                memcpy(token, start, n); token[n] = 0;
                okay = out.add(output(context, token, before)) && advance(spec, cursor);
            }
        }
        va_end(before);
    }
    va_end(cursor);
    return okay ? out.total : -1;
}
}
