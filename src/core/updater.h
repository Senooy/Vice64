#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>

namespace v64 {

inline constexpr const char* kVice64Version = "0.9.0";

// Compare two semver tags (optional leading 'v'/'V', e.g. "v0.9.1" vs "0.9.0").
// Returns -1 if a < b, 0 if equal, +1 if a > b.
int compareSemver(const std::string& a, const std::string& b) noexcept;

// Extract lowercase 64-hex SHA-256 for `filename` from a standard SHA256SUMS.txt payload.
std::string findSha256InSums(const std::string& sumsText, const std::string& filename);

// Compute lowercase hex SHA-256 of a local file using Windows BCrypt (empty string on error).
std::string computeFileSha256Lower(const std::wstring& path);

// Asynchronous GitHub Releases auto-updater:
// - Stage 1 (here, background thread while playing): checks Senooy/Vice64 latest release over
//   WinHTTP HTTPS, verifies SHA-256 against SHA256SUMS.txt via BCrypt, and stages updated
//   binaries in `<dataDir>\update\pending\` (never touching tune.cfg or baserom.us.z64).
// - Stage 2 (mods\vise_bootstrap.dll on next launch): atomically replaces Vice64.asi before
//   VISE loads it into memory (zero locked files, zero user clicks).
class AutoUpdater {
public:
    void start(const std::wstring& dataDir, const std::wstring& asiPath);
    void shutdown();

    std::string statusText() const;

private:
    static DWORD WINAPI threadEntry(LPVOID param);
    void runCheck();
    void setStatus(const std::string& text);

    std::wstring dataDir_;
    std::wstring asiPath_;
    HANDLE thread_ = nullptr;
    std::atomic<bool> started_{false};
    std::atomic<bool> wantStop_{false};

    mutable std::mutex statusLock_;
    std::string status_ = "Auto-update: checking...";
};

} // namespace v64
