#pragma once

namespace uni {

enum class LogLevel { Info, Warn, Error };

void logf(LogLevel level, const char* fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

} // namespace uni

#define UNI_INFO(...)  ::uni::logf(::uni::LogLevel::Info, __VA_ARGS__)
#define UNI_WARN(...)  ::uni::logf(::uni::LogLevel::Warn, __VA_ARGS__)
#define UNI_ERROR(...) ::uni::logf(::uni::LogLevel::Error, __VA_ARGS__)
