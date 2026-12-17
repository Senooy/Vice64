#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "log.h"
#include "math.h"

#include <atomic>
#include <mutex>

namespace v64 {
namespace {

std::mutex g_logMutex;
std::atomic<FILE*> g_logFile{nullptr};
std::wstring g_dataDir;

} // namespace

void setLogFile(FILE* f) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_logFile.store(f, std::memory_order_release);
}

FILE* getLogFile() {
    return g_logFile.load(std::memory_order_acquire);
}

void setDataDir(const std::wstring& dir) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_dataDir = dir;
}

const std::wstring& getDataDir() {
    return g_dataDir;
}

void noteV(FILE* f, const char* fmt, va_list va) {
    if (!f || !fmt) return;
    SYSTEMTIME t{};
    GetLocalTime(&t);
    std::lock_guard<std::mutex> lock(g_logMutex);
    std::fprintf(f, "%02u:%02u:%02u ",
                 static_cast<unsigned>(t.wHour),
                 static_cast<unsigned>(t.wMinute),
                 static_cast<unsigned>(t.wSecond));
    std::vfprintf(f, fmt, va);
    std::fputc('\n', f);
    std::fflush(f);
}

void logf(const char* fmt, ...) {
    if (!fmt) return;
    SYSTEMTIME t{};
    GetLocalTime(&t);
    std::lock_guard<std::mutex> lock(g_logMutex);
    FILE* f = g_logFile.load(std::memory_order_acquire);
    if (!f) return;
    std::fprintf(f, "%02u:%02u:%02u ",
                 static_cast<unsigned>(t.wHour),
                 static_cast<unsigned>(t.wMinute),
                 static_cast<unsigned>(t.wSecond));
    va_list va;
    va_start(va, fmt);
    std::vfprintf(f, fmt, va);
    va_end(va);
    std::fputc('\n', f);
    std::fflush(f);
}

double qpcSeconds() {
    static const double invFreq = []() {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f.QuadPart > 0 ? 1.0 / static_cast<double>(f.QuadPart) : 0.001;
    }();
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * invFreq;
}

} // namespace v64
