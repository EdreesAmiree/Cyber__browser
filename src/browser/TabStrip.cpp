#include "TabStrip.h"

#include <algorithm>
#include <windowsx.h>
// WIN32_LEAN_AND_MEAN excludes COM declarations needed by GDI+ headers.
// Include them explicitly rather than changing the project-wide Windows flags.
#include <objidl.h>
#include <propidl.h>
#include <gdiplus.h>

#include "../ui/Icons.h"
#include "../ui/Theme.h"
#include "BrowserWindow.h"
#include "Tab.h"

namespace aegis {
namespace {
bool g_registered = false;
constexpr wchar_t kClass[] = L"AegisTabStrip";
constexpr int kBaseW = 200;
constexpr int kMinW = 46;
constexpr int kPinnedW = 46;
COLORREF blend(COLORREF from, COLORREF to, int amount) {
    amount = std::clamp(amount, 0, 6);
    auto channel = [amount](int a, int b) { return (a * (6 - amount) + b * amount) / 6; };
    return RGB(channel(GetRValue(from), GetRValue(to)),
               channel(GetGValue(from), GetGValue(to)),
               channel(GetBValue(from), GetBValue(to)));
}
} // namespace

TabStrip::~TabStrip() {
    if (font_) DeleteObject(font_);
    if (gdiplusToken_) Gdiplus::GdiplusShutdown(gdiplusToken_);
}

void TabStrip::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    Gdiplus::GdiplusStartupInput gdiplusInput;
    if (Gdiplus::GdiplusStartup(&gdiplusToken_, &gdiplusInput, nullptr) != Gdiplus::Ok)
        gdiplusToken_ = 0;
    if (!g_registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        g_registered = true;
    }
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 100,
                            38, parent, nullptr, hInst, this);
    updateFont();
}

int TabStrip::scale(int px) const {
    UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 96;
    return MulDiv(px, dpi ? dpi : 96, 96);
}

void TabStrip::updateFont() {
    HFONT replacement = CreateFontW(-scale(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (replacement) {
        if (font_) DeleteObject(font_);
        font_ = replacement;
    }
}

void TabStrip::clampScroll() {
    if (!hwnd_ || tabs_.empty()) { scrollX_ = 0; return; }
    RECT client{};
    GetClientRect(hwnd_, &client);
    RECT last = tabRect(static_cast<int>(tabs_.size()) - 1);
    int overflow = std::max(0, static_cast<int>(last.right) + scrollX_ -
                                   static_cast<int>(client.right) + scale(2));
    scrollX_ = std::clamp(scrollX_, 0, overflow);
}

void TabStrip::refresh(const std::vector<Tab*>& tabs, Tab* active) {
    tabs_ = tabs;
    active_ = active;
    clampScroll();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

int TabStrip::nextButtonX() const {
    if (tabs_.empty()) return scale(6);
    RECT r = tabRect(static_cast<int>(tabs_.size()) - 1);
    return std::max(scale(6), static_cast<int>(r.right) + scale(5));
}

RECT TabStrip::tabRect(int i) const {
    RECT rc{};
    if (!hwnd_ || i < 0 || i >= static_cast<int>(tabs_.size())) return rc;
    GetClientRect(hwnd_, &rc);
    int avail = rc.right - rc.left;
    int n = static_cast<int>(tabs_.size());
    int pinnedCount = 0;
    for (auto* t : tabs_)
        if (t->pinned()) ++pinnedCount;
    int unpinned = n - pinnedCount;
    int w = scale(kBaseW);
    const int pinnedW = scale(kPinnedW);
    if (unpinned > 0) {
        int remaining = avail - pinnedCount * pinnedW;
        w = std::max(scale(kMinW), remaining / unpinned);
        w = std::min(w, scale(kBaseW));
    }
    int x = -scrollX_;
    for (int j = 0; j < i; ++j) x += tabs_[j]->pinned() ? pinnedW : w;
    int tw = tabs_[i]->pinned() ? pinnedW : w;
    return RECT{x, rc.top + scale(4), x + tw - scale(2), rc.bottom};
}

int TabStrip::tabAt(int x) const {
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        RECT r = tabRect(i);
        if (x >= r.left && x < r.right) return i;
    }
    return -1;
}

RECT TabStrip::closeRect(int i) const {
    RECT r = tabRect(i);
    int s = scale(24);
    return RECT{r.right - s - scale(4), r.top + (r.bottom - r.top - s) / 2,
                r.right - scale(4), r.top + (r.bottom - r.top + s) / 2};
}

void TabStrip::paint() {
    PAINTSTRUCT ps;
    HDC screen = BeginPaint(hwnd_, &ps);
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int width = rc.right - rc.left, height = rc.bottom - rc.top;
    if (width <= 0 || height <= 0) { EndPaint(hwnd_, &ps); return; }
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = memory ? CreateCompatibleBitmap(screen, width, height) : nullptr;
    HGDIOBJ oldBitmap = bitmap ? SelectObject(memory, bitmap) : nullptr;
    HDC hdc = bitmap ? memory : screen;
    HBRUSH bg = CreateSolidBrush(theme::kTabStripBg);
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    HFONT oldFont = (HFONT)SelectObject(hdc, font_);
    int oldMode = SetBkMode(hdc, TRANSPARENT);

    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        Tab* t = tabs_[i];
        RECT r = tabRect(i);
        if (r.right < 0 || r.left > rc.right) continue;
        bool isActive = (t == active_);
        COLORREF fill = isActive ? theme::kTabActive :
                         (i == hover_ ? blend(theme::kTabIdle, theme::kHover, hoverFade_) : theme::kTabIdle);
        if (gdiplusToken_) {
            Gdiplus::Graphics graphics(hdc);
            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            Gdiplus::GraphicsPath path;
            const Gdiplus::REAL x = static_cast<Gdiplus::REAL>(r.left);
            const Gdiplus::REAL y = static_cast<Gdiplus::REAL>(r.top);
            const Gdiplus::REAL w = static_cast<Gdiplus::REAL>(r.right - r.left);
            const Gdiplus::REAL h = static_cast<Gdiplus::REAL>(r.bottom - r.top);
            const Gdiplus::REAL d = std::min<Gdiplus::REAL>(static_cast<Gdiplus::REAL>(scale(12)), std::min(w, h));
            if (w > 0 && h > 0 && d > 0) {
                path.AddArc(x, y, d, d, 180, 90);
                path.AddArc(x + w - d, y, d, d, 270, 90);
                path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
                path.AddArc(x, y + h - d, d, d, 90, 90);
                path.CloseFigure();
                COLORREF light = blend(fill, RGB(0x6c, 0x88, 0xa6), isActive ? 1 : 0);
                Gdiplus::LinearGradientBrush brush(
                    Gdiplus::PointF(x, y), Gdiplus::PointF(x, y + h),
                    Gdiplus::Color(255, GetRValue(light), GetGValue(light), GetBValue(light)),
                    Gdiplus::Color(255, GetRValue(fill), GetGValue(fill), GetBValue(fill)));
                graphics.FillPath(&brush, &path);
                if (isActive) {
                    Gdiplus::Pen edge(Gdiplus::Color(100, 122, 218, 226), 1.0f);
                    graphics.DrawPath(&edge, &path);
                }
            }
        } else {
            HBRUSH hb = CreateSolidBrush(fill);
            HPEN oldPen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
            HBRUSH oldBrush = (HBRUSH)SelectObject(hdc, hb);
            RoundRect(hdc, r.left, r.top, r.right, r.bottom, 12, 12);
            SelectObject(hdc, oldBrush);
            SelectObject(hdc, oldPen);
            DeleteObject(hb);
        }
        if (isActive) {
            HBRUSH ab = CreateSolidBrush(theme::kAccent);
            RECT line{r.left + scale(8), r.top, r.right - scale(8), r.top + scale(2)};
            FillRect(hdc, &line, ab);
            DeleteObject(ab);
        }

        int iconSize = scale(16);
        int iconX = r.left + scale(8);
        int iconY = r.top + (r.bottom - r.top - iconSize) / 2;
        if (t->favicon()) {
            DrawIconEx(hdc, iconX, iconY, t->favicon(), iconSize, iconSize, 0, nullptr, DI_NORMAL);
        } else {
            RECT ir{iconX, iconY, iconX + iconSize, iconY + iconSize};
            ui::drawIcon(hdc, ui::Icon::Network, ir, theme::kTextDim);
        }

        int textX = iconX + scale(22);
        int closeW = scale((isActive || i == hover_) && !t->pinned() ? 30 : 6);
        RECT tr{textX, r.top, r.right - closeW, r.bottom};
        SetTextColor(hdc, t->isPrivate() ? theme::kPrivate
                                         : (isActive ? theme::kText : theme::kTextDim));
        std::wstring title = t->title().empty() ? L"New Tab" : t->title();
        DrawTextW(hdc, title.data(), static_cast<int>(title.size()), &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        if ((isActive || i == hover_) && !t->pinned()) {
            RECT cr = closeRect(i);
            ui::drawIcon(hdc, ui::Icon::Close, cr, theme::kTextDim);
        }
    }

    SetBkMode(hdc, oldMode);
    SelectObject(hdc, oldFont);
    if (bitmap) {
        BitBlt(screen, 0, 0, width, height, memory, 0, 0, SRCCOPY);
        SelectObject(memory, oldBitmap);
        DeleteObject(bitmap);
    }
    if (memory) DeleteDC(memory);
    EndPaint(hwnd_, &ps);
}

LRESULT CALLBACK TabStrip::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    TabStrip* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<TabStrip*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<TabStrip*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT TabStrip::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            clampScroll();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED_AFTERPARENT:
            updateFont();
            clampScroll();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_PAINT:
            paint();
            return 0;
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(lp);
            int idx = tabAt(x);
            if (idx >= 0) {
                owner_->activateTab(tabs_[idx]);
                dragFrom_ = idx;
                dragging_ = false;
                dragStart_ = {x, GET_Y_LPARAM(lp)};
                SetCapture(hwnd_);
            } else {
                ReleaseCapture();
                POINT screenPoint{x, GET_Y_LPARAM(lp)};
                ClientToScreen(hwnd_, &screenPoint);
                SendMessageW(GetParent(hwnd_), WM_NCLBUTTONDOWN, HTCAPTION,
                             MAKELPARAM(screenPoint.x, screenPoint.y));
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lp);
            if (dragFrom_ >= 0) {
                if (!dragging_ && abs(x - dragStart_.x) >= scale(5)) dragging_ = true;
                if (dragging_) {
                    int target = tabAt(x);
                    if (target >= 0 && target != dragFrom_) {
                        owner_->moveTab(tabs_[dragFrom_], target);
                        dragFrom_ = target;
                    }
                }
            } else {
                int idx = tabAt(x);
                if (idx != hover_) {
                    hover_ = idx;
                    hoverFade_ = 0;
                    if (hover_ >= 0) {
                        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hwnd_, 0};
                        TrackMouseEvent(&track);
                        SetTimer(hwnd_, 1, 20, nullptr);
                    } else KillTimer(hwnd_, 1);
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            hover_ = -1;
            hoverFade_ = 0;
            KillTimer(hwnd_, 1);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_TIMER:
            if (wp == 1) {
                hoverFade_ = std::min(6, hoverFade_ + 1);
                InvalidateRect(hwnd_, nullptr, FALSE);
                if (hoverFade_ >= 6) KillTimer(hwnd_, 1);
            }
            return 0;
        case WM_LBUTTONUP: {
            int x = GET_X_LPARAM(lp);
            if (!dragging_ && dragFrom_ >= 0) {
                RECT cr = closeRect(dragFrom_);
                if (!tabs_[dragFrom_]->pinned() &&
                    PtInRect(&cr, {x, GET_Y_LPARAM(lp)}))
                    owner_->closeTab(tabs_[dragFrom_]);
            }
            dragging_ = false;
            dragFrom_ = -1;
            ReleaseCapture();
            return 0;
        }
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            dragFrom_ = -1;
            dragging_ = false;
            if (msg == WM_CANCELMODE && GetCapture() == hwnd_) ReleaseCapture();
            return 0;
        case WM_MBUTTONDOWN: {
            int idx = tabAt(LOWORD(lp));
            if (idx >= 0) owner_->closeTab(tabs_[idx]);
            return 0;
        }
        case WM_LBUTTONDBLCLK:
            owner_->newTab(L"aegis://newtab", active_ && active_->isPrivate());
            return 0;
        case WM_RBUTTONUP: {
            int idx = tabAt(LOWORD(lp));
            if (idx >= 0) owner_->showTabMenu(tabs_[idx]);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            scrollX_ = std::max(0, scrollX_ - MulDiv(delta, scale(30), WHEEL_DELTA));
            clampScroll();
            InvalidateRect(hwnd_, nullptr, FALSE);
            PostMessageW(GetParent(hwnd_), BrowserWindow::WM_AEGIS_TABS_SCROLLED, 0, 0);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

} // namespace aegis
