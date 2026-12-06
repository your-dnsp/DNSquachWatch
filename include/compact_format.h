#pragma once
#include <stdarg.h>
// A narrow bridge to classic ESP32's ROM printf. Its missing 64-bit integer
// conversions are handled here; other conversions retain the platform backend.
// The callback must have vprintf return/count/truncation semantics.
namespace CompactFormat {
using Output = int (*)(void*, const char*, va_list);
int write(void* context, Output output, const char* format, va_list args);
int print(void* context, Output output, const char* format, ...);
}
