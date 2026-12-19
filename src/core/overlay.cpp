#include "core/overlay.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/config.h"
#include "core/input.h"
#include "core/log.h"

namespace v64 {

namespace {

constexpr UINT WM_V64_SYNC = WM_APP + 1;
constexpr UINT_PTR kTrackTimerId = 1;
constexpr int kPanelW = 456;
constexpr int kPanelH = 374;
constexpr uint8_t kBgAlpha = 182;

inline uint64_t fnvMix(uint64_t h, uint64_t v) noexcept {
    h ^= v;
    h *= 1099511628211ULL;
    return h;
}

inline uint64_t fnvStr(uint64_t h, const std::string& s) noexcept {
    for (unsigned char c : s) h = fnvMix(h, c);
    return fnvMix(h, 0xFFu);
}

std::string toUpperAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

std::wstring toWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// Sentinel near-black RGB(1,1,1) distinguishes drawn 2px shadows/outlines from pure RGB(0,0,0) translucent dialog fill!
constexpr COLORREF kShadowSentinel = RGB(1, 1, 1);

void drawSm64Text(HDC dc, const std::string& text, int x0, int y0, int x1, int y1,
                  COLORREF col, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    std::wstring w = toWide(text);
    RECT rSh{x0 + 2, y0 + 2, x1 + 2, y1 + 2};
    SetTextColor(dc, kShadowSentinel);
    DrawTextW(dc, w.c_str(), static_cast<int>(w.size()), &rSh, fmt | DT_NOPREFIX);

    RECT rFg{x0, y0, x1, y1};
    SetTextColor(dc, col);
    DrawTextW(dc, w.c_str(), static_cast<int>(w.size()), &rFg, fmt | DT_NOPREFIX);
}

void drawSm64LogoChar(HDC dc, const wchar_t* ch, COLORREF col, int x, int y) {
    const int len = static_cast<int>(wcslen(ch));
    SetTextColor(dc, kShadowSentinel);
    for (int ox = -2; ox <= 2; ox += 2) {
        for (int oy = -2; oy <= 2; oy += 2) {
            if (ox == 0 && oy == 0) continue;
            TextOutW(dc, x + ox, y + oy, ch, len);
        }
    }
    SetTextColor(dc, col);
    TextOutW(dc, x, y, ch, len);
}

void drawTriangle(HDC dc, int x, int y, COLORREF fillCol) {
    POINT pts[3] = {{x, y}, {x + 10, y}, {x + 5, y + 8}};
    HBRUSH br = CreateSolidBrush(fillCol);
    HPEN pen = CreatePen(PS_NULL, 0, 0);
    HGDIOBJ oldB = SelectObject(dc, br);
    HGDIOBJ oldP = SelectObject(dc, pen);
    Polygon(dc, pts, 3);
    SelectObject(dc, oldP);
    SelectObject(dc, oldB);
    DeleteObject(pen);
    DeleteObject(br);
}

struct ActiveKeyLabels {
    std::string layoutBadge;
    std::string toggle;
    std::string help;
    std::string move;
    std::string walk;
    std::string jump;
    std::string punch;
    std::string crouchSm64;
    std::string bowser;
    std::string blj;
    std::string weapon;
    std::string aim;
    std::string enter;
    std::string coverCrouch;
    std::string camReset;
};

ActiveKeyLabels resolveActiveLabels() {
    const auto& cfg = config();
    const int layout = cfg.kbLayout.load(std::memory_order_relaxed);
    int vkFwd = 'W', vkLeft = 'A', vkBack = 'S', vkRight = 'D';
    if (layout == 2) {
        vkFwd = 'Z';
        vkLeft = 'Q';
    } else if (layout == 0) {
        const int scF = InputPoller::scanCodeToVk(0x11);
        const int scL = InputPoller::scanCodeToVk(0x1E);
        const int scB = InputPoller::scanCodeToVk(0x1F);
        const int scR = InputPoller::scanCodeToVk(0x20);
        if (scF > 0) vkFwd = scF;
        if (scL > 0) vkLeft = scL;
        if (scB > 0) vkBack = scB;
        if (scR > 0) vkRight = scR;
    }

    ActiveKeyLabels L{};
    L.move = toUpperAscii(formatKeyName(vkFwd) + " " + formatKeyName(vkLeft) + " " +
                          formatKeyName(vkBack) + " " + formatKeyName(vkRight));
    if (vkFwd == 'Z' && vkLeft == 'Q') L.layoutBadge = "AZERTY";
    else if (vkFwd == 'W' && vkLeft == 'A') L.layoutBadge = "QWERTY";
    else L.layoutBadge = "CUSTOM";

    L.toggle = toUpperAscii(formatKeyName(cfg.keyToggle.load(std::memory_order_relaxed)));
    L.help = toUpperAscii(formatKeyName(cfg.keyHelp.load(std::memory_order_relaxed)));
    L.walk = toUpperAscii(formatKeyName(cfg.keyWalk.load(std::memory_order_relaxed)));
    L.jump = toUpperAscii(formatKeyName(cfg.keyJump.load(std::memory_order_relaxed)));

    const int p1 = cfg.keyPunch.load(std::memory_order_relaxed);
    const int p2 = cfg.keyPunchAlt.load(std::memory_order_relaxed);
    L.punch = toUpperAscii(formatKeyName(p1));
    if (p2 > 0 && p2 != p1) L.punch += " / " + toUpperAscii(formatKeyName(p2));

    L.crouchSm64 = toUpperAscii(formatKeyName(cfg.keyCrouchSm64.load(std::memory_order_relaxed)));

    const int b1 = cfg.keyBowser.load(std::memory_order_relaxed);
    L.bowser = toUpperAscii(formatKeyName(b1)) + " + MOUSE";

    L.blj = toUpperAscii(formatKeyName(cfg.keyBlj.load(std::memory_order_relaxed)));
    L.weapon = toUpperAscii(formatKeyName(cfg.keyWeapon.load(std::memory_order_relaxed)));
    L.aim = toUpperAscii(formatKeyName(cfg.keyAim.load(std::memory_order_relaxed)));
    L.enter = toUpperAscii(formatKeyName(cfg.keyEnter.load(std::memory_order_relaxed))) + " / E";

    const int covCfg = cfg.keyCover.load(std::memory_order_relaxed);
    int vkCov = covCfg;
    if (covCfg < 0) {
        if (layout == 2) vkCov = 'A';
        else if (layout == 1) vkCov = 'Q';
        else {
            const int scC = InputPoller::scanCodeToVk(0x10);
            vkCov = (scC > 0) ? scC : 'Q';
        }
    }
    L.coverCrouch = toUpperAscii(formatKeyName(vkCov)) + " / " +
                    toUpperAscii(formatKeyName(cfg.keyCrouchGta.load(std::memory_order_relaxed)));
    L.camReset = toUpperAscii(formatKeyName(cfg.keyCamReset.load(std::memory_order_relaxed)));
    return L;
}

} // namespace

void ControlsOverlay::start() {
    if (running_.exchange(true)) return;
    wantStop_.store(false, std::memory_order_release);
    thread_ = CreateThread(nullptr, 0, &ControlsOverlay::threadEntry, this, 0, nullptr);
    if (!thread_) {
        running_.store(false, std::memory_order_release);
    }
}

void ControlsOverlay::shutdown() {
    wantStop_.store(true, std::memory_order_release);
    visible_.store(false, std::memory_order_release);
    if (hwnd_) {
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    }
    if (thread_) {
        WaitForSingleObject(thread_, 1500);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    hwnd_ = nullptr;
    running_.store(false, std::memory_order_release);
}

void ControlsOverlay::toggleVisible() {
    const bool next = !visible_.load(std::memory_order_relaxed);
    visible_.store(next, std::memory_order_release);
    logf("controls overlay (F4) %s", next ? "ON" : "OFF");
    if (hwnd_) {
        PostMessageW(hwnd_, WM_V64_SYNC, 0, 0);
    }
}

void ControlsOverlay::syncState(HWND gameHwnd, bool gameFocused, bool modActive, bool usePeach,
                                const std::string& updateStatus) {
    bool notify = false;
    {
        std::lock_guard lock(stateLock_);
        if (gameHwnd != gameHwnd_ || gameFocused != gameFocused_ ||
            modActive != modActive_ || usePeach != usePeach_ ||
            updateStatus != updateStatus_) {
            gameHwnd_ = gameHwnd;
            gameFocused_ = gameFocused;
            modActive_ = modActive;
            usePeach_ = usePeach;
            updateStatus_ = updateStatus;
            notify = true;
        }
    }
    if (notify && hwnd_) {
        PostMessageW(hwnd_, WM_V64_SYNC, 0, 0);
    }
}

DWORD WINAPI ControlsOverlay::threadEntry(LPVOID param) {
    auto* self = static_cast<ControlsOverlay*>(param);
    if (self) self->runLoop();
    return 0;
}

LRESULT CALLBACK ControlsOverlay::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<ControlsOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_V64_SYNC:
        case WM_TIMER:
            if (self) self->redrawAndPosition();
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

uint64_t ControlsOverlay::computeStateHash() const {
    const ActiveKeyLabels L = resolveActiveLabels();
    uint64_t h = 14695981039346656037ULL;
    h = fnvMix(h, modActive_ ? 1u : 0u);
    h = fnvMix(h, usePeach_ ? 1u : 0u);
    h = fnvStr(h, updateStatus_);
    h = fnvStr(h, L.layoutBadge);
    h = fnvStr(h, L.toggle);
    h = fnvStr(h, L.help);
    h = fnvStr(h, L.move);
    h = fnvStr(h, L.walk);
    h = fnvStr(h, L.jump);
    h = fnvStr(h, L.punch);
    h = fnvStr(h, L.crouchSm64);
    h = fnvStr(h, L.bowser);
    h = fnvStr(h, L.blj);
    h = fnvStr(h, L.weapon);
    h = fnvStr(h, L.aim);
    h = fnvStr(h, L.enter);
    h = fnvStr(h, L.coverCrouch);
    h = fnvStr(h, L.camReset);
    return h;
}

void ControlsOverlay::redrawAndPosition() {
    if (!hwnd_ || wantStop_.load(std::memory_order_acquire)) return;

    HWND gHwnd = nullptr;
    bool gFocused = false;
    bool mActive = false;
    std::string updText;
    {
        std::lock_guard lock(stateLock_);
        gHwnd = gameHwnd_;
        gFocused = gameFocused_;
        mActive = modActive_;
        updText = updateStatus_;
    }

    const bool wantShow = visible_.load(std::memory_order_acquire) && gFocused;
    if (!wantShow) {
        if (lastShown_) {
            ShowWindow(hwnd_, SW_HIDE);
            lastShown_ = false;
        }
        return;
    }

    RECT gRect{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (gHwnd && IsWindow(gHwnd)) {
        RECT r{};
        if (GetWindowRect(gHwnd, &r) && (r.right - r.left) >= 640 && (r.bottom - r.top) >= 360) {
            gRect = r;
        }
    }

    const uint64_t curHash = computeStateHash();
    const bool rectMoved = (gRect.left != lastGameRect_.left || gRect.top != lastGameRect_.top ||
                            gRect.right != lastGameRect_.right || gRect.bottom != lastGameRect_.bottom);

    if (lastShown_ && curHash == lastRenderHash_ && !rectMoved) {
        return;
    }

    int posX = gRect.right - kPanelW - 24;
    int posY = gRect.top + 24;
    if (posX < gRect.left + 16) posX = gRect.left + 16;
    if (posY < gRect.top + 16) posY = gRect.top + 16;

    if (!lastShown_ || curHash != lastRenderHash_) {
        HDC screenDc = GetDC(nullptr);
        HDC memDc = CreateCompatibleDC(screenDc);

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = kPanelW;
        bmi.bmiHeader.biHeight = -kPanelH;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dib && bits) {
            // Pure RGB(0,0,0) base — premultiplied below into classic SM64 translucent black dialog box!
            std::memset(bits, 0, static_cast<size_t>(kPanelW) * kPanelH * 4u);

            HGDIOBJ oldBmp = SelectObject(memDc, dib);
            SetBkMode(memDc, TRANSPARENT);

            HFONT fLogo = CreateFontW(22, 0, 0, 0, FW_HEAVY, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Arial Black");
            HFONT fSub = CreateFontW(13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Trebuchet MS");
            HFONT fRow = CreateFontW(15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Trebuchet MS");
            HFONT fKey = CreateFontW(15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Bahnschrift");
            HFONT fFoot = CreateFontW(13, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Trebuchet MS");

            const COLORREF cRed    = RGB(255, 76, 68);
            const COLORREF cBlue   = RGB(86, 168, 255);
            const COLORREF cYellow = RGB(255, 218, 42);
            const COLORREF cGreen  = RGB(78, 224, 112);
            const COLORREF cWhite  = RGB(250, 250, 250);
            const COLORREF cPad    = RGB(198, 198, 198);

            const ActiveKeyLabels L = resolveActiveLabels();

            // Classic 1996 SM64 multicolored chunky logo: ★ VICE 64
            SelectObject(memDc, fLogo);
            struct LogoGlyph { const wchar_t* ch; COLORREF col; int adv; };
            const LogoGlyph logo[] = {
                {L"\u2605", cYellow, 22},
                {L"V",      cRed,    16},
                {L"I",      cBlue,    9},
                {L"C",      cYellow, 15},
                {L"E",      cGreen,  16},
                {L" ",      cWhite,   7},
                {L"6",      cRed,    14},
                {L"4",      cYellow, 15},
            };
            int lx = 16;
            for (const auto& g : logo) {
                drawSm64LogoChar(memDc, g.ch, g.col, lx, 11);
                lx += g.adv;
            }

            // Right header hint: active layout + F4 close (or STANDBY reminder if not toggled yet)
            SelectObject(memDc, fSub);
            const std::string hdrRight = mActive
                                             ? (L.layoutBadge + "   [" + L.help + "] HIDE")
                                             : ("PRESS " + L.toggle + "   [" + L.help + "] HIDE");
            drawSm64Text(memDc, hdrRight, kPanelW - 210, 12, kPanelW - 16, 36,
                         mActive ? cPad : cYellow, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

            // Compact SM64 controls list (pure N64 button color coding, zero boxes/zebra stripes!)
            struct Row {
                const char* act;
                std::string kb;
                const char* pad;
                COLORREF col;
            };
            const Row rows[] = {
                {"TOGGLE MOD",     L.toggle,      "R3 + LEFT",  cYellow},
                {"MOVE",           L.move,        "L-STICK",    cWhite},
                {"SLOW WALK",      L.walk,        "TILT STICK", cWhite},
                {"JUMP / SWIM",    L.jump,        "X / A",      cBlue},
                {"PUNCH / DIVE",   L.punch,       "SQ / X",     cGreen},
                {"CROUCH / BLJ",   L.crouchSm64,  "R1 / RB",    cRed},
                {"BOWSER SPIN",    L.bowser,      "R2 + SPIN",  cYellow},
                {"BLJ TURBO",      L.blj,         "L3 / LS",    cYellow},
                {"WEAPONS",        L.weapon,      "L1 / LB",    cWhite},
                {"AIM / GREET",    L.aim,         "L2 / LT",    cWhite},
                {"CAR / USE",      L.enter,       "TRI / Y",    cWhite},
                {"COVER / CROUCH", L.coverCrouch, "CIR / B",    cWhite},
                {"CENTER CAM",     L.camReset,    "R3 TAP",     cWhite},
            };

            int ry = 48;
            constexpr int rh = 22;
            for (const auto& r : rows) {
                SelectObject(memDc, fRow);
                drawSm64Text(memDc, r.act, 18, ry, 174, ry + rh, cWhite, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SelectObject(memDc, fKey);
                drawSm64Text(memDc, r.kb,  178, ry, 314, ry + rh, r.col,  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                drawSm64Text(memDc, r.pad, 316, ry, kPanelW - 18, ry + rh, cPad, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                ry += rh;
            }

            // Classic SM64 footer + authentic yellow dialog triangle ▼
            SelectObject(memDc, fFoot);
            drawSm64Text(memDc, "REBIND: tune.cfg", 18, kPanelH - 29, 190, kPanelH - 9, cPad,
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            const std::string updUpper = toUpperAscii(updText);
            const bool hasUpd = (updUpper.find("READY") != std::string::npos ||
                                 updUpper.find("UPDATE V") != std::string::npos);
            drawSm64Text(memDc, updUpper, 195, kPanelH - 29, kPanelW - 34, kPanelH - 9,
                         hasUpd ? cGreen : cYellow, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

            drawTriangle(memDc, kPanelW - 22, kPanelH - 20, kShadowSentinel);
            drawTriangle(memDc, kPanelW - 24, kPanelH - 22, cYellow);

            DeleteObject(fLogo);
            DeleteObject(fSub);
            DeleteObject(fRow);
            DeleteObject(fKey);
            DeleteObject(fFoot);

            // Convert pure-black background to kBgAlpha (182), shadows/outlines to opaque black (245),
            // and keep colored/white text at full crisp 255 alpha!
            auto* px = static_cast<uint8_t*>(bits);
            const size_t totalPx = static_cast<size_t>(kPanelW) * kPanelH;
            for (size_t i = 0; i < totalPx; ++i) {
                uint8_t* p = px + i * 4u;
                const uint8_t b = p[0], g = p[1], r = p[2];
                if (r == 0 && g == 0 && b == 0) {
                    p[3] = kBgAlpha;
                } else if (r <= 2 && g <= 2 && b <= 2) {
                    p[0] = p[1] = p[2] = 0;
                    p[3] = 245;
                } else {
                    p[3] = 255;
                }
            }

            POINT dstPt{posX, posY};
            SIZE dstSz{kPanelW, kPanelH};
            POINT srcPt{0, 0};
            BLENDFUNCTION bf{};
            bf.BlendOp = AC_SRC_OVER;
            bf.SourceConstantAlpha = 255;
            bf.AlphaFormat = AC_SRC_ALPHA;

            UpdateLayeredWindow(hwnd_, screenDc, &dstPt, &dstSz, memDc, &srcPt, 0, &bf, ULW_ALPHA);
            SelectObject(memDc, oldBmp);
            DeleteObject(dib);
        }
        DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        lastRenderHash_ = curHash;
    } else if (rectMoved) {
        SetWindowPos(hwnd_, HWND_TOPMOST, posX, posY, kPanelW, kPanelH,
                     SWP_NOACTIVATE | SWP_NOSIZE | SWP_SHOWWINDOW);
    }

    if (!lastShown_) {
        SetWindowPos(hwnd_, HWND_TOPMOST, posX, posY, kPanelW, kPanelH,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        lastShown_ = true;
    }
    lastGameRect_ = gRect;
}

void ControlsOverlay::runLoop() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static const wchar_t* kClassName = L"Vice64ControlsOverlayWnd";

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &ControlsOverlay::wndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kClassName, L"Vice64 Controls", WS_POPUP,
        0, 0, kPanelW, kPanelH,
        nullptr, nullptr, hInst, this);

    if (!hwnd_) return;

    SetTimer(hwnd_, kTrackTimerId, 300, nullptr);

    MSG msg{};
    while (!wantStop_.load(std::memory_order_acquire) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (hwnd_ && IsWindow(hwnd_)) {
        KillTimer(hwnd_, kTrackTimerId);
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

} // namespace v64
