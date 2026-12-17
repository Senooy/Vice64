#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

// Minimal native-mod bootstrap for VISE under VODKA 0.7.7+ launcher.
// Compiled as `mods\vise_bootstrap.dll` (NOT `.asi`) so ViceHook.dll never hijacks it.
// VODKA 0.7.7's Tauri launcher inherits ProcessImageLoadPolicy PreferSystem32=True,
// which causes Windows to load System32\xinput1_4.dll instead of VISE's local proxy.
// Loading VISE via VODKA's official `mods\` folder uses an absolute path, so VISE
// (and plugins\Vice64.asi) works seamlessly whether launched via vodka-launcher or CLI!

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
