#pragma once

namespace lab1::log {

void open(const char* identity);
void info(const char* format, ...) __attribute__((format(printf, 1, 2)));
void error(const char* format, ...) __attribute__((format(printf, 1, 2)));
void close();

}  // namespace lab1::log