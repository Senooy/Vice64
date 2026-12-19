#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <string>

// Minimal native-mod bootstrap + next-launch auto-update applier for VISE under VODKA 0.7.7+ launcher.
// Compiled as `mods\vise_bootstrap.dll` (NOT `.asi`) so ViceHook.dll never hijacks it.
// VODKA 0.7.7's Tauri launcher inherits ProcessImageLoadPolicy PreferSystem32=True,
// which causes Windows to load System32\xinput1_4.dll instead of VISE's local proxy.
// Loading VISE via VODKA's official `mods\` folder uses an absolute path, so VISE
// (and plugins\Vice64.asi) works seamlessly whether launched via vodka-launcher or CLI!
//
// Auto-Update Stage 2:
// Because this DLL executes BEFORE `vise_core.dll` loads `plugins\Vice64.asi`,
// any SHA-256-verified update staged by Vice64 in `<plugins_dir>\Vice64\update\pending\`
// is applied atomically right here with zero file-lock conflicts and zero user clicks!

static HMODULE gCore = nullptr;

static bool fileExistsW(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

static bool isEnvEqualOne(const wchar_t* name) {
    wchar_t buf[32]{};
    DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    return (n == 1 && buf[0] == L'1');
}

// Parse optional `plugins_dir = ...` from `<root>\vise.ini` (defaults to `plugins`).
static std::wstring readPluginsDir(const std::wstring& root) {
    std::wstring iniPath = root + L"\\vise.ini";
    FILE* f = nullptr;
    if (_wfopen_s(&f, iniPath.c_str(), L"r") != 0 || !f) return L"plugins";

    std::wstring result = L"plugins";
    char line[256]{};
    while (std::fgets(line, sizeof(line), f)) {
        const char* p = line;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == '#' || *p == ';' || *p == '[' || *p == '\0') continue;
        if (_strnicmp(p, "plugins_dir", 11) == 0) {
            p += 11;
            while (*p == ' ' || *p == '\t') ++p;
            if (*p != '=') continue;
            ++p;
            while (*p == ' ' || *p == '\t' || *p == '"' || *p == '\'') ++p;
            std::string val;
            while (*p && *p != '\r' && *p != '\n' && *p != '#' && *p != ';' && *p != '"' && *p != '\'') {
                val.push_back(*p++);
            }
            while (!val.empty() && (val.back() == ' ' || val.back() == '\t' || val.back() == '\\' || val.back() == '/')) {
                val.pop_back();
            }
            if (!val.empty() && val.find("..") == std::string::npos && val.find(':') == std::string::npos) {
                std::wstring wval;
                for (char ch : val) wval.push_back(ch == '/' ? L'\\' : static_cast<wchar_t>(static_cast<unsigned char>(ch)));
                result = wval;
            }
            break;
        }
    }
    std::fclose(f);
    return result;
}

static bool atomicReplaceFile(const std::wstring& srcPending, const std::wstring& dstTarget, bool keepBackup) {
    if (!fileExistsW(srcPending)) return false;
    if (keepBackup && fileExistsW(dstTarget)) {
        CopyFileW(dstTarget.c_str(), (dstTarget + L".prev").c_str(), FALSE);
    }
    if (MoveFileExW(srcPending.c_str(), dstTarget.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        return true;
    }
    if (CopyFileW(srcPending.c_str(), dstTarget.c_str(), FALSE)) {
        DeleteFileW(srcPending.c_str());
        return true;
    }
    return false;
}

static void applyPendingVice64Update(const std::wstring& root) {
    const std::wstring pluginsRel = readPluginsDir(root);
    const std::wstring pluginsAbs = root + L"\\" + pluginsRel;
    const std::wstring v64Dir     = pluginsAbs + L"\\Vice64";
    const std::wstring updateDir  = v64Dir + L"\\update";
    const std::wstring pendingDir = updateDir + L"\\pending";
    const std::wstring readyFlag  = pendingDir + L"\\ready.flag";

    if (!fileExistsW(readyFlag)) return;

    // Read staged version tag from ready.flag (for apply.log)
    char verTag[64] = "unknown";
    if (FILE* rf = nullptr; _wfopen_s(&rf, readyFlag.c_str(), L"r") == 0 && rf) {
        if (std::fgets(verTag, sizeof(verTag), rf)) {
            for (char* q = verTag; *q; ++q) {
                if (*q == '\r' || *q == '\n') { *q = '\0'; break; }
            }
        }
        std::fclose(rf);
    }

    int applied = 0;
    if (atomicReplaceFile(pendingDir + L"\\Vice64.asi", pluginsAbs + L"\\Vice64.asi", true)) {
        ++applied;
    }
    if (atomicReplaceFile(pendingDir + L"\\sm64.dll", v64Dir + L"\\sm64.dll", true)) {
        ++applied;
    }
    if (atomicReplaceFile(pendingDir + L"\\tune.cfg.default", v64Dir + L"\\tune.cfg.default", false)) {
        ++applied;
    }

    DeleteFileW(readyFlag.c_str());
    RemoveDirectoryW(pendingDir.c_str());

    if (applied > 0) {
        FILE* lf = nullptr;
        if (_wfopen_s(&lf, (updateDir + L"\\apply.log").c_str(), L"a") == 0 && lf) {
            SYSTEMTIME st{};
            GetLocalTime(&st);
            std::fprintf(lf, "%04u-%02u-%02u %02u:%02u:%02u applied %s (%d file(s))\n",
                         st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, verTag, applied);
            std::fclose(lf);
        }
    }
}

static DWORD WINAPI bootThread(LPVOID) {
    // 1. If xinput1_4.dll already loaded vise_core.dll (e.g. direct CLI launch), do nothing.
    if (GetModuleHandleW(L"vise_core.dll") != nullptr) return 0;

    // 2. Respect explicit VISE opt-out environment variable.
    if (isEnvEqualOne(L"VISE_XINPUT_NO_BOOTSTRAP")) return 0;

    wchar_t exePath[32768]{};
    DWORD n = GetModuleFileNameW(nullptr, exePath, 32767);
    if (n == 0 || n >= 32767) return 0;

    std::wstring root(exePath, n);
    size_t slash = root.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return 0;
    root.resize(slash);

    // 3. Respect VODKA 0.7.7's VISE OFF toggle:
    //    when xinput1_4.dll is renamed to .off or .disabled, stay dormant.
    std::wstring xinputActive   = root + L"\\xinput1_4.dll";
    std::wstring xinputOff      = root + L"\\xinput1_4.dll.off";
    std::wstring xinputDisabled = root + L"\\xinput1_4.dll.disabled";
    if (!fileExistsW(xinputActive) && (fileExistsW(xinputOff) || fileExistsW(xinputDisabled))) {
        return 0;
    }

    // Re-check in case xinput1_4.dll finished loading vise_core.dll concurrently.
    if (GetModuleHandleW(L"vise_core.dll") != nullptr) return 0;

    // 4. Apply any SHA-256-verified Vice64 update staged from the previous session BEFORE VISE loads Vice64.asi!
    applyPendingVice64Update(root);

    std::wstring corePath = root + L"\\vise_core.dll";
    HMODULE core = LoadLibraryExW(
        corePath.c_str(),
        nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
    );
    if (!core) core = LoadLibraryW(corePath.c_str());
    if (!core) return 0;

    gCore = core;
    using PFN_Boot = int (*)(const wchar_t*);
    auto pfn = reinterpret_cast<PFN_Boot>(GetProcAddress(core, "vise_core_bootstrap"));
    if (pfn) pfn(root.c_str());
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hMod, DWORD reason, LPVOID lpvReserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hMod);
        HANDLE th = CreateThread(nullptr, 0, &bootThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH && lpvReserved == nullptr && gCore) {
        // Only run shutdown on explicit FreeLibrary (lpvReserved == nullptr),
        // never during process termination where calling into another DLL under
        // the OS loader lock can deadlock.
        using PFN_Shut = void (*)();
        auto pfn = reinterpret_cast<PFN_Shut>(GetProcAddress(gCore, "vise_core_shutdown"));
        if (pfn) pfn();
        gCore = nullptr;
    }
    return TRUE;
}
