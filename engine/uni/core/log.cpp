#include "uni/core/log.h"
#include "uni/platform/platform.h"

#include <cstdarg>
#include <cstdio>

namespace uni {

void logf(LogLevel level, const char* fmt, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    platform::writeLog(level, buffer);
}

} // namespace uni
