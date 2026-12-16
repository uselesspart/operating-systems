#include "common/logger.hpp"

#include <syslog.h>

#include <cstdarg>

namespace lab1::log {

void open(const char* identity) {
    openlog(identity, LOG_PID | LOG_NDELAY, LOG_DAEMON);
}

void info(const char* format, ...) {
    std::va_list arguments;
    va_start(arguments, format);
    vsyslog(LOG_INFO, format, arguments);
    va_end(arguments);
}

void error(const char* format, ...) {
    std::va_list arguments;
    va_start(arguments, format);
    vsyslog(LOG_ERR, format, arguments);
    va_end(arguments);
}

void close() {
    closelog();
}

}  // namespace lab1::log