#pragma once
#include <cstdarg>
#include <cstdio>
#include <string>

namespace v64 {

void setLogFile(FILE* f);
FILE* getLogFile();

void setDataDir(const std::wstring& dir);
const std::wstring& getDataDir();

void logf(const char* fmt, ...);

void noteV(FILE* f, const char* fmt, va_list va);

inline void note(FILE* f, const char* fmt, ...) {
    if (!f) return;
    va_list va;
    va_start(va, fmt);
    noteV(f, fmt, va);
    va_end(va);
}

} // namespace v64
