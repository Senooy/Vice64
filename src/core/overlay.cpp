#include "core/overlay.h"

#include <algorithm>
#include <cmath>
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
constexpr int kPanelW = 780;
constexpr int kPanelH = 548;
constexpr int kCornerR = 14;
constexpr uint8_t kPanelAlpha = 232;

inline uint64_t fnvMix(uint64_t h, uint64_t v) noexcept {
    h ^= v;
    h *= 1099511628211ULL;
    return h;
}

inline uint64_t fnvStr(uint64_t h, const std::string& s) noexcept {
    for (unsigned char c : s) h = fnvMix(h, c);
    return fnvMix(h, 0xFFu);
}

std::wstring toWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

void fillRectColor(HDC dc, int x0, int y0, int x1, int y1, COLORREF col) {
    RECT r{x0, y0, x1, y1};
    HBRUSH br = CreateSolidBrush(col);
    FillRect(dc, &r, br);
    DeleteObject(br);
}

void drawRoundBox(HDC dc, int x0, int y0, int x1, int y1, int rad, COLORREF fillCol, COLORREF borderCol) {
    HBRUSH br = CreateSolidBrush(fillCol);
    HPEN pen = CreatePen(PS_SOLID, 1, borderCol);
    HGDIOBJ oldBr = SelectObject(dc, br);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, x0, y0, x1, y1, rad, rad);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBr);
    DeleteObject(pen);
    DeleteObject(br);
}

void drawTextUtf8(HDC dc, const std::string& text, int x0, int y0, int x1, int y1,
                  COLORREF col, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE) {
    SetTextColor(dc, col);
    RECT r{x0, y0, x1, y1};
    std::wstring w = toWide(text);
    DrawTextW(dc, w.c_str(), static_cast<int>(w.size()), &r, fmt | DT_NOPREFIX);
}

// Compute signed distance inside a rounded rectangle for crisp anti-aliased per-pixel alpha corners.
float roundedCornerCoverage(int x, int y, int w, int h, float r) noexcept {
    const float px = static_cast<float>(x) + 0.5f;
    const float py = static_cast<float>(y) + 0.5f;
    const float halfW = static_cast<float>(w) * 0.5f;
    const float halfH = static_cast<float>(h) * 0.5f;
    const float qx = std::fabs(px - halfW) - (halfW - r);
    const float qy = std::fabs(py - halfH) - (halfH - r);
    const float ox = (qx > 0.0f) ? qx : 0.0f;
    const float oy = (qy > 0.0f) ? qy : 0.0f;
    const float inside = std::min(std::max(qx, qy), 0.0f);
    const float sd = std::sqrt(ox * ox + oy * oy) + inside - r;
    return std::clamp(0.5f - sd, 0.0f, 1.0f);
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
    std::string cover;
    std::string crouchGta;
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
    L.move = formatKeyName(vkFwd) + " " + formatKeyName(vkLeft) + " " +
             formatKeyName(vkBack) + " " + formatKeyName(vkRight);
    if (vkFwd == 'Z' && vkLeft == 'Q') L.layoutBadge = "AZERTY";
    else if (vkFwd == 'W' && vkLeft == 'A') L.layoutBadge = "QWERTY";
    else L.layoutBadge = "CUSTOM";

    L.toggle = formatKeyName(cfg.keyToggle.load(std::memory_order_relaxed));
    L.help = formatKeyName(cfg.keyHelp.load(std::memory_order_relaxed));
    L.walk = formatKeyName(cfg.keyWalk.load(std::memory_order_relaxed));
    L.jump = formatKeyName(cfg.keyJump.load(std::memory_order_relaxed));

    const int p1 = cfg.keyPunch.load(std::memory_order_relaxed);
    const int p2 = cfg.keyPunchAlt.load(std::memory_order_relaxed);
    L.punch = formatKeyName(p1);
    if (p2 > 0 && p2 != p1) L.punch += " / " + formatKeyName(p2);

    L.crouchSm64 = formatKeyName(cfg.keyCrouchSm64.load(std::memory_order_relaxed));

    const int b1 = cfg.keyBowser.load(std::memory_order_relaxed);
    const int b2 = cfg.keyBowserAlt.load(std::memory_order_relaxed);
    L.bowser = formatKeyName(b1);
    if (b2 > 0 && b2 != b1) L.bowser += " / " + formatKeyName(b2);
    L.bowser += " + Mouse";

    L.blj = formatKeyName(cfg.keyBlj.load(std::memory_order_relaxed));
    L.weapon = formatKeyName(cfg.keyWeapon.load(std::memory_order_relaxed));
    L.aim = formatKeyName(cfg.keyAim.load(std::memory_order_relaxed));
    L.enter = formatKeyName(cfg.keyEnter.load(std::memory_order_relaxed)) + " (+ E)";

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
    L.cover = formatKeyName(vkCov);
    L.crouchGta = formatKeyName(cfg.keyCrouchGta.load(std::memory_order_relaxed));
    L.camReset = formatKeyName(cfg.keyCamReset.load(std::memory_order_relaxed));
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
    h = fnvMix(h, static_cast<uint64_t>(config().duoMode.load(std::memory_order_relaxed)));
    h = fnvMix(h, static_cast<uint64_t>(config().autoUpdate.load(std::memory_order_relaxed)));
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
    h = fnvStr(h, L.cover);
    h = fnvStr(h, L.crouchGta);
    h = fnvStr(h, L.camReset);
    return h;
}

void ControlsOverlay::redrawAndPosition() {
    if (!hwnd_ || wantStop_.load(std::memory_order_acquire)) return;

    HWND gHwnd = nullptr;
    bool gFocused = false;
    bool mActive = false;
    bool mPeach = false;
    std::string updText;
    {
        std::lock_guard lock(stateLock_);
        gHwnd = gameHwnd_;
        gFocused = gameFocused_;
        mActive = modActive_;
        mPeach = usePeach_;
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

    // Position cleanly near top-right of the GTA VI window (with 24 px margin)
    int posX = gRect.right - kPanelW - 24;
    int posY = gRect.top + 28;
    if (posX < gRect.left + 16) posX = gRect.left + 16;
    if (posY < gRect.top + 16) posY = gRect.top + 16;

    if (!lastShown_ || curHash != lastRenderHash_) {
        HDC screenDc = GetDC(nullptr);
        HDC memDc = CreateCompatibleDC(screenDc);

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = kPanelW;
        bmi.bmiHeader.biHeight = -kPanelH; // top-down DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dib && bits) {
            HGDIOBJ oldBmp = SelectObject(memDc, dib);
            SetBkMode(memDc, TRANSPARENT);

            // Base dark glass fill
            fillRectColor(memDc, 0, 0, kPanelW, kPanelH, RGB(15, 18, 26));

            // Header bar with Mario red accent strip
            fillRectColor(memDc, 0, 0, kPanelW, 56, RGB(24, 28, 40));
            fillRectColor(memDc, 0, 0, kPanelW, 4, RGB(229, 46, 45));
            fillRectColor(memDc, 0, 55, kPanelW, 56, RGB(46, 54, 74));

            HFONT fTitle = CreateFontW(21, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HFONT fBadge = CreateFontW(14, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                       ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HFONT fHead = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HFONT fRow = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
            HFONT fKey = CreateFontW(14, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

            const ActiveKeyLabels L = resolveActiveLabels();

            // Title & live badges
            SelectObject(memDc, fTitle);
            drawTextUtf8(memDc, "VICE64 v0.9.0", 20, 10, 185, 48, RGB(255, 214, 74));
            SelectObject(memDc, fHead);
            drawTextUtf8(memDc, "IN-GAME CONTROLS", 185, 13, 365, 47, RGB(215, 222, 236));

            // Layout badge (AZERTY / QWERTY)
            SelectObject(memDc, fBadge);
            drawRoundBox(memDc, 385, 16, 468, 42, 8, RGB(34, 46, 68), RGB(80, 130, 195));
            drawTextUtf8(memDc, L.layoutBadge, 385, 16, 468, 42, RGB(140, 215, 255), DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            // Mod status pill
            if (mActive) {
                std::string st = (config().duoMode.load(std::memory_order_relaxed) != 0)
                                     ? "ACTIVE (DUO)"
                                     : (mPeach ? "ACTIVE (PEACH)" : "ACTIVE (MARIO)");
                drawRoundBox(memDc, 480, 16, 632, 42, 8, RGB(22, 66, 44), RGB(62, 195, 118));
                drawTextUtf8(memDc, st, 480, 16, 632, 42, RGB(125, 255, 175), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            } else {
                drawRoundBox(memDc, 480, 16, 632, 42, 8, RGB(70, 52, 22), RGB(230, 170, 55));
                drawTextUtf8(memDc, "STANDBY (" + L.toggle + ")", 480, 16, 632, 42, RGB(255, 220, 120),
                             DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            // Close hint pill
            drawRoundBox(memDc, 644, 16, 760, 42, 8, RGB(44, 32, 38), RGB(190, 75, 82));
            drawTextUtf8(memDc, "[" + L.help + "] Hide", 644, 16, 760, 42, RGB(255, 175, 180),
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);

            // Column headers
            SelectObject(memDc, fHead);
            drawTextUtf8(memDc, "ACTION", 22, 64, 300, 86, RGB(145, 160, 190));
            drawTextUtf8(memDc, "KEYBOARD & MOUSE", 308, 64, 545, 86, RGB(115, 210, 255));
            drawTextUtf8(memDc, "DUALSENSE / XBOX", 554, 64, 760, 86, RGB(255, 210, 110));
            fillRectColor(memDc, 18, 88, kPanelW - 18, 89, RGB(42, 50, 68));

            struct Row {
                const char* action;
                std::string kb;
                const char* pad;
            };
            const Row rows[] = {
                {"Toggle Vice64 On / Off",         L.toggle,                        "Hold R3 + D-Pad Left"},
                {"Move",                           L.move,                          "Left Stick"},
                {"Slow Walk / Precision (SM64)",   "Hold " + L.walk + " + Move",    "Tilt Left Stick"},
                {"Jump (Double / Triple) & Swim",  L.jump,                          "Cross (X) / A"},
                {"Punch / Kick / Dive (SM64)",     L.punch,                         "Square / X"},
                {"SM64 Crouch / Long Jump / BLJ",  L.crouchSm64,                    "R1 / RB"},
                {"Bowser-Spin Grab & Throw",       L.bowser,                        "R2 / RT + Spin L-Stick"},
                {"Instant BLJ Turbo Test",         L.blj,                           "L3 / LS"},
                {"Draw / Holster Weapon (Wheel)",  L.weapon,                        "Tap L1 / LB (Hold: Wheel)"},
                {"Aim / NPC Lock-On (Greet)",      L.aim,                           "L2 / LT"},
                {"Enter Vehicle / Loot / Interact",L.enter,                         "Triangle / Y"},
                {"Take Wall Cover",                L.cover,                         "Circle / B"},
                {"Native GTA VI Crouch (Armed)",   L.crouchGta,                     "Circle / B (Armed)"},
                {"Recenter Camera Behind Mario",   L.camReset,                      "R3 / RS (Short Tap)"},
            };

            const int rowY0 = 94;
            const int rowH = 29;
            for (int i = 0; i < static_cast<int>(std::size(rows)); ++i) {
                const int ry = rowY0 + i * rowH;
                if ((i & 1) == 1) {
                    fillRectColor(memDc, 14, ry, kPanelW - 14, ry + rowH, RGB(21, 25, 36));
                }
                SelectObject(memDc, fRow);
                drawTextUtf8(memDc, rows[i].action, 22, ry, 300, ry + rowH, RGB(232, 236, 245));

                drawRoundBox(memDc, 306, ry + 3, 540, ry + rowH - 3, 6, RGB(26, 36, 52), RGB(55, 82, 118));
                SelectObject(memDc, fKey);
                drawTextUtf8(memDc, rows[i].kb, 314, ry + 3, 534, ry + rowH - 3, RGB(150, 232, 255));

                SelectObject(memDc, fRow);
                drawTextUtf8(memDc, rows[i].pad, 554, ry, 762, ry + rowH, RGB(242, 212, 138));
            }

            // Footer bar (live tune.cfg hint + auto-update status)
            const int footY = kPanelH - 40;
            fillRectColor(memDc, 0, footY, kPanelW, kPanelH, RGB(20, 24, 34));
            fillRectColor(memDc, 0, footY, kPanelW, footY + 1, RGB(46, 54, 74));

            SelectObject(memDc, fBadge);
            drawTextUtf8(memDc, "Live rebind: plugins\\Vice64\\tune.cfg", 20, footY + 4, 360, kPanelH - 4,
                         RGB(145, 160, 188));

            const bool hasPendingUpd = (updText.find("ready") != std::string::npos ||
                                        updText.find("Update v") != std::string::npos);
            const COLORREF updCol = hasPendingUpd ? RGB(115, 255, 155) : RGB(155, 175, 205);
            drawTextUtf8(memDc, updText, 365, footY + 4, kPanelW - 20, kPanelH - 4,
                         updCol, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

            // Subtle outer 1px border
            HPEN bPen = CreatePen(PS_SOLID, 1, RGB(66, 78, 104));
            HGDIOBJ oldP = SelectObject(memDc, bPen);
            HGDIOBJ oldB = SelectObject(memDc, GetStockObject(NULL_BRUSH));
            RoundRect(memDc, 0, 0, kPanelW, kPanelH, kCornerR * 2, kCornerR * 2);
            SelectObject(memDc, oldB);
            SelectObject(memDc, oldP);
            DeleteObject(bPen);

            DeleteObject(fTitle);
            DeleteObject(fBadge);
            DeleteObject(fHead);
            DeleteObject(fRow);
            DeleteObject(fKey);

            // Premultiply RGB with per-pixel rounded-corner alpha for UpdateLayeredWindow!
            auto* px = static_cast<uint8_t*>(bits);
            for (int y = 0; y < kPanelH; ++y) {
                const bool nearYCorner = (y < kCornerR + 2 || y >= kPanelH - kCornerR - 2);
                for (int x = 0; x < kPanelW; ++x) {
                    uint8_t a = kPanelAlpha;
                    if (nearYCorner && (x < kCornerR + 2 || x >= kPanelW - kCornerR - 2)) {
                        const float cov = roundedCornerCoverage(x, y, kPanelW, kPanelH, static_cast<float>(kCornerR));
                        a = static_cast<uint8_t>(std::lround(cov * static_cast<float>(kPanelAlpha)));
                    }
                    uint8_t* p = px + (static_cast<size_t>(y) * kPanelW + static_cast<size_t>(x)) * 4u;
                    p[0] = static_cast<uint8_t>((static_cast<unsigned>(p[0]) * a + 127u) / 255u);
                    p[1] = static_cast<uint8_t>((static_cast<unsigned>(p[1]) * a + 127u) / 255u);
                    p[2] = static_cast<uint8_t>((static_cast<unsigned>(p[2]) * a + 127u) / 255u);
                    p[3] = a;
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

    // Periodic 300ms refresh when visible so live tune.cfg edits or Alt+Shift keyboard switches update automatically!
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
