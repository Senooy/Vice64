#include "core/updater.h"

#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "core/config.h"
#include "core/log.h"

namespace v64 {

namespace {

constexpr size_t kMaxApiBytes = 512u * 1024u;
constexpr size_t kMaxAssetBytes = 16u * 1024u * 1024u;

bool parseSemverParts(const std::string& s, int& maj, int& min, int& pat) noexcept {
    maj = min = pat = 0;
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == 'v' || s[i] == 'V')) ++i;
    if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
    const char* p = s.c_str() + i;
    char* end = nullptr;
    maj = static_cast<int>(std::strtol(p, &end, 10));
    if (end && *end == '.') {
        min = static_cast<int>(std::strtol(end + 1, &end, 10));
        if (end && *end == '.') {
            pat = static_cast<int>(std::strtol(end + 1, &end, 10));
        }
    }
    return true;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string bytesToSha256Lower(const uint8_t* data, size_t len) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};
    DWORD objLen = 0, cb = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0) != 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return {};
    }
    std::vector<uint8_t> obj(objLen);
    uint8_t digest[32]{};
    std::string out;
    if (BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0) == 0) {
        if ((!data || len == 0 || BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0) == 0) &&
            BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
            char hex[65]{};
            for (int i = 0; i < 32; ++i) {
                std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
            }
            out.assign(hex, 64);
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return out;
}

bool ensureDirW(const std::wstring& dir) {
    if (dir.empty()) return false;
    DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) return true;
    return CreateDirectoryW(dir.c_str(), nullptr) != FALSE || GetLastError() == ERROR_ALREADY_EXISTS;
}

bool writeAllBytesW(const std::wstring& path, const std::vector<uint8_t>& data) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return false;
    const size_t wrote = data.empty() ? 0u : std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    return wrote == data.size();
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

bool httpGetBytes(const std::string& url, size_t maxBytes, std::vector<uint8_t>& out,
                  const std::atomic<bool>& wantStop) {
    out.clear();
    if (wantStop.load(std::memory_order_acquire)) return false;

    std::wstring wurl = utf8ToWide(url);
    URL_COMPONENTSW uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        return false;
    }

    HINTERNET hSession = WinHttpOpen(L"Vice64/0.9.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 5000, 6000, 10000, 20000);
    DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

    bool ok = false;
    HINTERNET hConn = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
    if (hConn) {
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", pathBuf, nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
        if (hReq) {
            const wchar_t* hdrs = L"Accept: application/vnd.github+json\r\n";
            if (WinHttpSendRequest(hReq, hdrs, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hReq, nullptr)) {
                DWORD statusCode = 0;
                DWORD statusSz = sizeof(statusCode);
                if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSz,
                                        WINHTTP_NO_HEADER_INDEX) &&
                    statusCode == 200u) {
                    ok = true;
                    while (!wantStop.load(std::memory_order_acquire)) {
                        DWORD avail = 0;
                        if (!WinHttpQueryDataAvailable(hReq, &avail)) { ok = false; break; }
                        if (avail == 0) break;
                        if (out.size() + avail > maxBytes) { ok = false; break; }
                        const size_t prevSz = out.size();
                        out.resize(prevSz + avail);
                        DWORD read = 0;
                        if (!WinHttpReadData(hReq, out.data() + prevSz, avail, &read)) { ok = false; break; }
                        out.resize(prevSz + read);
                    }
                    if (wantStop.load(std::memory_order_acquire)) ok = false;
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hConn);
    }
    WinHttpCloseHandle(hSession);
    return ok;
}

// Extract a JSON string value for `"key":"value"` starting at `startPos` (handles escaped slashes).
std::string extractJsonString(const std::string& json, const char* key, size_t startPos = 0,
                              size_t* outEndPos = nullptr) {
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle, startPos);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;

    std::string val;
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '\\' && pos < json.size()) {
            char next = json[pos++];
            if (next == '"' || next == '\\' || next == '/') val.push_back(next);
            else if (next == 'n') val.push_back('\n');
            else if (next == 't') val.push_back('\t');
            else val.push_back(next);
        } else if (c == '"') {
            if (outEndPos) *outEndPos = pos;
            return val;
        } else {
            val.push_back(c);
        }
    }
    return {};
}

// Find `"browser_download_url"` for a specific GitHub release asset `"name":"<assetName>"`.
std::string findAssetDownloadUrl(const std::string& json, const std::string& assetName) {
    size_t assetsPos = json.find("\"assets\"");
    if (assetsPos == std::string::npos) return {};
    size_t cursor = assetsPos;
    while (cursor < json.size()) {
        size_t endName = 0;
        std::string name = extractJsonString(json, "name", cursor, &endName);
        if (name.empty() || endName == 0) break;
        cursor = endName;
        if (_stricmp(name.c_str(), assetName.c_str()) == 0) {
            size_t endUrl = 0;
            std::string url = extractJsonString(json, "browser_download_url", cursor, &endUrl);
            if (!url.empty()) return url;
        }
    }
    return {};
}

bool downloadVerifiedFile(const std::string& url, const std::string& expectedShaLower,
                          const std::wstring& stagingPath, const std::atomic<bool>& wantStop) {
    if (url.empty() || expectedShaLower.size() != 64u) return false;
    std::vector<uint8_t> bytes;
    if (!httpGetBytes(url, kMaxAssetBytes, bytes, wantStop) || bytes.empty()) return false;
    const std::string gotSha = bytesToSha256Lower(bytes.data(), bytes.size());
    if (gotSha != expectedShaLower) {
        logf("updater: SHA-256 mismatch for %s (got=%s expected=%s)", url.c_str(), gotSha.c_str(), expectedShaLower.c_str());
        return false;
    }
    return writeAllBytesW(stagingPath, bytes);
}

} // namespace

int compareSemver(const std::string& a, const std::string& b) noexcept {
    int a0 = 0, a1 = 0, a2 = 0;
    int b0 = 0, b1 = 0, b2 = 0;
    if (!parseSemverParts(a, a0, a1, a2) || !parseSemverParts(b, b0, b1, b2)) return 0;
    if (a0 != b0) return (a0 < b0) ? -1 : 1;
    if (a1 != b1) return (a1 < b1) ? -1 : 1;
    if (a2 != b2) return (a2 < b2) ? -1 : 1;
    return 0;
}

std::string findSha256InSums(const std::string& sumsText, const std::string& filename) {
    const std::string target = toLowerAscii(filename);
    size_t lineStart = 0;
    while (lineStart < sumsText.size()) {
        size_t lineEnd = sumsText.find('\n', lineStart);
        if (lineEnd == std::string::npos) lineEnd = sumsText.size();
        std::string line = sumsText.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        if (line.size() < 66u) continue;
        std::string hash = toLowerAscii(line.substr(0, 64));
        bool hexOk = true;
        for (char c : hash) {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) { hexOk = false; break; }
        }
        if (!hexOk) continue;

        size_t namePos = 64;
        while (namePos < line.size() && (line[namePos] == ' ' || line[namePos] == '\t' || line[namePos] == '*')) {
            ++namePos;
        }
        std::string fname = toLowerAscii(line.substr(namePos));
        // Match either exact filename or trailing path segment (e.g. "payload/vice64/plugins/Vice64.asi")
        if (fname == target ||
            (fname.size() > target.size() &&
             (fname[fname.size() - target.size() - 1] == '/' || fname[fname.size() - target.size() - 1] == '\\') &&
             fname.compare(fname.size() - target.size(), target.size(), target) == 0)) {
            return hash;
        }
    }
    return {};
}

std::string computeFileSha256Lower(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return {};
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
        std::fclose(f);
        return {};
    }
    DWORD objLen = 0, cb = 0;
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0) != 0) {
        BCryptCloseAlgorithmProvider(alg, 0);
        std::fclose(f);
        return {};
    }
    std::vector<uint8_t> obj(objLen);
    std::vector<uint8_t> chunk(65536);
    std::string out;
    if (BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0) == 0) {
        bool ok = true;
        while (true) {
            const size_t n = std::fread(chunk.data(), 1, chunk.size(), f);
            if (n > 0) {
                if (BCryptHashData(hash, chunk.data(), static_cast<ULONG>(n), 0) != 0) { ok = false; break; }
            }
            if (n < chunk.size()) break;
        }
        uint8_t digest[32]{};
        if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
            char hex[65]{};
            for (int i = 0; i < 32; ++i) {
                std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
            }
            out.assign(hex, 64);
        }
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    std::fclose(f);
    return out;
}

void AutoUpdater::start(const std::wstring& dataDir, const std::wstring& asiPath) {
    if (started_.exchange(true)) return;
    dataDir_ = dataDir;
    asiPath_ = asiPath;
    wantStop_.store(false, std::memory_order_release);
    thread_ = CreateThread(nullptr, 0, &AutoUpdater::threadEntry, this, 0, nullptr);
    if (thread_) {
        SetThreadPriority(thread_, THREAD_PRIORITY_BELOW_NORMAL);
    } else {
        started_.store(false, std::memory_order_release);
    }
}

void AutoUpdater::shutdown() {
    wantStop_.store(true, std::memory_order_release);
    if (thread_) {
        WaitForSingleObject(thread_, 2000);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    started_.store(false, std::memory_order_release);
}

std::string AutoUpdater::statusText() const {
    std::lock_guard lock(statusLock_);
    return status_;
}

void AutoUpdater::setStatus(const std::string& text) {
    std::lock_guard lock(statusLock_);
    status_ = text;
}

DWORD WINAPI AutoUpdater::threadEntry(LPVOID param) {
    auto* self = static_cast<AutoUpdater*>(param);
    if (self) self->runCheck();
    return 0;
}

void AutoUpdater::runCheck() {
    // Wait 4s after plugin load so GTA VI startup is never touched.
    for (int i = 0; i < 20; ++i) {
        if (wantStop_.load(std::memory_order_acquire)) return;
        Sleep(200);
    }

    // Load tune.cfg once in case the user disabled auto_update=off before pressing F3!
    config().reloadIfChanged(dataDir_);
    if (config().autoUpdate.load(std::memory_order_relaxed) == 0) {
        setStatus("Auto-update: OFF");
        logf("updater: disabled via tune.cfg (auto_update=off)");
        return;
    }

    setStatus("Checking for updates...");
    std::vector<uint8_t> apiBytes;
    if (!httpGetBytes("https://api.github.com/repos/Senooy/Vice64/releases/latest",
                      kMaxApiBytes, apiBytes, wantStop_)) {
        setStatus(std::string("v") + kVice64Version + " (offline)");
        logf("updater: GitHub check skipped/offline");
        return;
    }

    const std::string json(reinterpret_cast<const char*>(apiBytes.data()), apiBytes.size());
    const std::string remoteTag = extractJsonString(json, "tag_name");
    if (remoteTag.empty()) {
        setStatus(std::string("v") + kVice64Version);
        return;
    }

    if (compareSemver(remoteTag, kVice64Version) < 0) {
        setStatus(std::string("Up to date (v") + kVice64Version + ")");
        return;
    }

    const std::string sumsUrl = findAssetDownloadUrl(json, "SHA256SUMS.txt");
    const std::string asiUrl  = findAssetDownloadUrl(json, "Vice64.asi");
    if (sumsUrl.empty() || asiUrl.empty()) {
        setStatus(std::string("Up to date (v") + kVice64Version + ")");
        logf("updater: release %s has no direct Vice64.asi asset yet", remoteTag.c_str());
        return;
    }

    std::vector<uint8_t> sumsBytes;
    if (!httpGetBytes(sumsUrl, 64u * 1024u, sumsBytes, wantStop_)) {
        setStatus(std::string("v") + kVice64Version + " (offline)");
        return;
    }
    const std::string sumsText(reinterpret_cast<const char*>(sumsBytes.data()), sumsBytes.size());
    const std::string remoteAsiSha = findSha256InSums(sumsText, "Vice64.asi");
    if (remoteAsiSha.size() != 64u) {
        setStatus(std::string("Up to date (v") + kVice64Version + ")");
        return;
    }

    const std::string localAsiSha = computeFileSha256Lower(asiPath_);
    if (!localAsiSha.empty() && localAsiSha == remoteAsiSha) {
        setStatus(std::string("Up to date (") + remoteTag + ")");
        logf("updater: already up to date (%s, sha256=%.12s...)", remoteTag.c_str(), localAsiSha.c_str());
        return;
    }

    const std::wstring updateDir  = dataDir_ + L"\\update";
    const std::wstring stagingDir = updateDir + L"\\staging";
    const std::wstring pendingDir = updateDir + L"\\pending";
    const std::wstring pendingAsi = pendingDir + L"\\Vice64.asi";
    const std::wstring readyFlag  = pendingDir + L"\\ready.flag";

    // If the exact same update is already staged & verified in pending\, don't re-download it!
    if (GetFileAttributesW(readyFlag.c_str()) != INVALID_FILE_ATTRIBUTES &&
        computeFileSha256Lower(pendingAsi) == remoteAsiSha) {
        setStatus("Update " + remoteTag + " ready (next launch)");
        logf("updater: %s already staged and ready for next launch", remoteTag.c_str());
        return;
    }

    ensureDirW(updateDir);
    ensureDirW(stagingDir);
    ensureDirW(pendingDir);

    setStatus("Downloading " + remoteTag + "...");
    logf("updater: new build detected (%s, remote=%.12s local=%.12s) -> downloading...",
         remoteTag.c_str(), remoteAsiSha.c_str(), localAsiSha.empty() ? "none" : localAsiSha.c_str());

    const std::wstring stagedAsi = stagingDir + L"\\Vice64.asi";
    if (!downloadVerifiedFile(asiUrl, remoteAsiSha, stagedAsi, wantStop_)) {
        DeleteFileW(stagedAsi.c_str());
        setStatus(std::string("v") + kVice64Version + " (update retry next launch)");
        return;
    }

    // Optionally stage sm64.dll and tune.cfg.default ONLY if their SHA-256 differs from local!
    auto maybeStageExtra = [&](const char* assetName, const wchar_t* localRelName) -> bool {
        const std::string remoteHash = findSha256InSums(sumsText, assetName);
        if (remoteHash.size() != 64u) return true;
        const std::wstring localFile = dataDir_ + L"\\" + localRelName;
        if (computeFileSha256Lower(localFile) == remoteHash) return true;
        const std::string url = findAssetDownloadUrl(json, assetName);
        if (url.empty()) return true;
        const std::wstring staged = stagingDir + L"\\" + localRelName;
        if (!downloadVerifiedFile(url, remoteHash, staged, wantStop_)) {
            DeleteFileW(staged.c_str());
            return false;
        }
        MoveFileExW(staged.c_str(), (pendingDir + L"\\" + localRelName).c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
        return true;
    };

    maybeStageExtra("sm64.dll", L"sm64.dll");
    maybeStageExtra("tune.cfg.default", L"tune.cfg.default");

    if (!MoveFileExW(stagedAsi.c_str(), pendingAsi.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        DeleteFileW(stagedAsi.c_str());
        setStatus(std::string("v") + kVice64Version + " (staging failed)");
        return;
    }

    // Write ready.flag LAST so vise_bootstrap.dll never sees a partial update!
    if (FILE* rf = nullptr; _wfopen_s(&rf, readyFlag.c_str(), L"w") == 0 && rf) {
        std::fprintf(rf, "%s\n%s\n", remoteTag.c_str(), remoteAsiSha.c_str());
        std::fclose(rf);
    }

    setStatus("Update " + remoteTag + " ready (next launch)");
    logf("updater: staged %s (SHA-256 verified) -> will apply automatically on next VODKA launch!",
         remoteTag.c_str());
}

} // namespace v64
