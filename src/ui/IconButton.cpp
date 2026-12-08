#include "IconButton.h"

#include <commctrl.h>
#include <algorithm>

#include "Theme.h"

namespace aegis::ui {
namespace {
bool g_registered = false;
constexpr wchar_t kClass[] = L"AegisIconButton";
} // namespace

void IconButton::create(HWND parent, HINSTANCE hInst, int id, Icon icon,
                        const std::wstring& tooltip) {
    if (!g_registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        g_registered = true;
    }
    hwnd_ = CreateWindowExW(0, kClass, tooltip.c_str(), WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 32,
                            32, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                            hInst, this);
    icon_ = icon;
    if (!tooltip.empty()) {
        tooltip_ = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                   WS_POPUP | TTS_NOPREFIX, CW_USEDEFAULT,
                                   CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, parent, nullptr,
                                   hInst, nullptr);
        tooltipText_ = tooltip;
        TOOLINFOW ti{};
        ti.cbSize = sizeof ti;
        ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        ti.hwnd = parent;
        ti.uId = reinterpret_cast<UINT_PTR>(hwnd_);
        ti.lpszText = tooltipText_.data();
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
        SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, 300);
    }
}

LRESULT CALLBACK IconButton::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    IconButton* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<IconButton*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<IconButton*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT IconButton::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd_, &ps);
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            HBRUSH bg = CreateSolidBrush(theme::kToolbarBg);
            FillRect(hdc, &rc, bg);
            DeleteObject(bg);
            if (enabled_ && (hover_ || pressed_)) {
                RECT hov = rc;
                InflateRect(&hov, -2, -2);
                COLORREF hoverColor = destructive_ ? (pressed_ ? RGB(0xB6, 0x30, 0x3B)
                                                               : RGB(0xD6, 0x45, 0x4E))
                                                    : (pressed_ ? theme::kPressed : theme::kHover);
                HBRUSH hb = CreateSolidBrush(hoverColor);
                HBRUSH old = (HBRUSH)SelectObject(hdc, hb);
                HPEN oldPen = (HPEN)SelectObject(hdc, GetStockObject(NULL_PEN));
                RoundRect(hdc, hov.left, hov.top, hov.right, hov.bottom, 8, 8);
                SelectObject(hdc, old);
                SelectObject(hdc, oldPen);
                DeleteObject(hb);
            }
            const int iconSize = std::min(MulDiv(20, GetDpiForWindow(hwnd_), 96),
                                          static_cast<int>(std::min(rc.right - rc.left, rc.bottom - rc.top)));
            const int ix = (rc.right - rc.left - iconSize) / 2;
            const int iy = (rc.bottom - rc.top - iconSize) / 2;
            RECT iconRc{ix, iy, ix + iconSize, iy + iconSize};
            if (pressed_) OffsetRect(&iconRc, 1, 1);
            drawIcon(hdc, icon_, iconRc,
                     enabled_ ? theme::kText : RGB(0x5A, 0x5B, 0x63));
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!hover_) {
                hover_ = true;
                TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            hover_ = false;
            pressed_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN:
            if (enabled_) {
                pressed_ = true;
                SetCapture(hwnd_);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            bool wasPressed = pressed_;
            pressed_ = false;
            ReleaseCapture();
            InvalidateRect(hwnd_, nullptr, FALSE);
            if (wasPressed && enabled_) {
                POINT pt{LOWORD(lp), HIWORD(lp)};
                RECT rc{};
                GetClientRect(hwnd_, &rc);
                if (PtInRect(&rc, pt)) {
                    HWND parent = GetParent(hwnd_);
                    int id = GetDlgCtrlID(hwnd_);
                    PostMessageW(parent, WM_COMMAND,
                                 MAKEWPARAM(id, BN_CLICKED),
                                 reinterpret_cast<LPARAM>(hwnd_));
                }
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (pressed_) {
                pressed_ = false;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_ENABLE:
            enabled_ = (wp != 0);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_DESTROY:
            if (tooltip_) DestroyWindow(tooltip_);
            return 0;
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

} // namespace aegis::ui
