#include "AddressBar.h"

#include <commctrl.h>
#include <algorithm>

#include "../ui/Icons.h"
#include "../ui/PanelPage.h"
#include "../ui/Theme.h"
#include "BrowserWindow.h"

namespace aegis {
namespace {
bool g_registered = false;
constexpr wchar_t kClass[] = L"AegisAddressBar";
} // namespace

AddressBar::~AddressBar() {
    if (font_) DeleteObject(font_);
}

void AddressBar::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    if (!g_registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursor(nullptr, IDC_IBEAM);
        RegisterClassW(&wc);
        g_registered = true;
    }
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 100,
                            34, parent, nullptr, hInst, this);
    bgBrush_ = CreateSolidBrush(theme::kAddrBg);
    edit_ = CreateWindowExW(0, L"EDIT", L"",
                            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_,
                            nullptr, hInst, nullptr);
    updateFont();
    SendMessageW(edit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search or enter a web address"));
    SetWindowSubclass(edit_, EditSubclass, 0, reinterpret_cast<DWORD_PTR>(this));
}

void AddressBar::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layoutEdit();
}

int AddressBar::scale(int px) const {
    UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 96;
    return MulDiv(px, dpi ? dpi : 96, 96);
}

void AddressBar::updateFont() {
    HFONT font = CreateFontW(-scale(17), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (!font) return;
    HFONT old = font_;
    font_ = font;
    if (edit_) SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    if (old) DeleteObject(old);
    layoutEdit();
}

void AddressBar::layoutEdit() {
    if (!edit_ || !hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int height = scale(23);
    HDC dc = GetDC(edit_);
    if (dc) {
        HGDIOBJ previous = font_ ? SelectObject(dc, font_) : nullptr;
        TEXTMETRICW metrics{};
        if (GetTextMetricsW(dc, &metrics)) height = metrics.tmHeight + scale(4);
        if (previous) SelectObject(dc, previous);
        ReleaseDC(edit_, dc);
    }
    const int h = std::max(0, static_cast<int>(rc.bottom - rc.top));
    height = std::min(height, std::max(0, h - scale(8)));
    const int inset = scale(32);
    MoveWindow(edit_, inset, (h - height) / 2,
               std::max(0, static_cast<int>(rc.right - rc.left) - inset * 2), height, TRUE);
}

void AddressBar::setText(const std::wstring& t) {
    if (edit_ && GetFocus() != edit_) SetWindowTextW(edit_, t.c_str());
}

std::wstring AddressBar::text() const {
    if (!edit_) return L"";
    int n = GetWindowTextLengthW(edit_);
    std::wstring s(static_cast<size_t>(n) + 1, L'\0');
    int copied = GetWindowTextW(edit_, s.data(), n + 1);
    s.resize(static_cast<size_t>(copied));
    return s;
}

void AddressBar::setSecurityState(SecurityState s) {
    state_ = s;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void AddressBar::setBookmarked(bool b) {
    bookmarked_ = b;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void AddressBar::focusSelectAll() {
    if (edit_) {
        SetFocus(edit_);
        SendMessageW(edit_, EM_SETSEL, 0, -1);
    }
}

void AddressBar::setLoading(bool loading) {
    loading_ = loading;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void AddressBar::paint() {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd_, &ps);
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    HBRUSH bg = CreateSolidBrush(theme::kToolbarBg);
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    RECT frame = rc;
    InflateRect(&frame, -1, -3);
    HBRUSH fb = CreateSolidBrush(theme::kAddrBg);
    HPEN fp = CreatePen(PS_SOLID, 1, GetFocus() == edit_ ? theme::kAccent : theme::kBorder);
    HBRUSH oldB = (HBRUSH)SelectObject(hdc, fb);
    HPEN oldP = (HPEN)SelectObject(hdc, fp);
    RoundRect(hdc, frame.left, frame.top, frame.right, frame.bottom, 10, 10);
    SelectObject(hdc, oldB);
    SelectObject(hdc, oldP);
    DeleteObject(fb);
    DeleteObject(fp);

    int stateInt = 2;
    switch (state_) {
        case SecurityState::Secure: stateInt = 0; break;
        case SecurityState::Insecure: stateInt = 1; break;
        case SecurityState::Internal: stateInt = 2; break;
        case SecurityState::Error: stateInt = 3; break;
        case SecurityState::Private: stateInt = 4; break;
    }
    RECT lockRc{rc.left + scale(6), rc.top + scale(5), rc.left + scale(26), rc.bottom - scale(5)};
    ui::drawLockState(hdc, stateInt, lockRc);

    RECT starRc{rc.right - scale(28), rc.top + scale(5), rc.right - scale(8), rc.bottom - scale(5)};
    ui::drawIcon(hdc, bookmarked_ ? ui::Icon::StarFilled : ui::Icon::Star, starRc,
                 bookmarked_ ? theme::kAccent : theme::kTextDim);

    if (loading_) {
        int w = rc.right - rc.left;
        int phase = static_cast<int>(GetTickCount() / 30) % (w + 120);
        RECT prog{rc.left + phase - 120, rc.bottom - 3, rc.left + phase, rc.bottom - 1};
        HBRUSH pb = CreateSolidBrush(theme::kAccent);
        FillRect(hdc, &prog, pb);
        DeleteObject(pb);
    }
    EndPaint(hwnd_, &ps);
}

LRESULT CALLBACK AddressBar::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AddressBar* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<AddressBar*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<AddressBar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT AddressBar::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_DPICHANGED_AFTERPARENT:
            updateFont();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_PAINT:
            paint();
            return 0;
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp) == edit_) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, theme::kText);
                SetBkColor(hdc, theme::kAddrBg);
                return reinterpret_cast<LRESULT>(bgBrush_);
            }
            break;
        case WM_LBUTTONUP: {
            POINT pt{LOWORD(lp), HIWORD(lp)};
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            RECT lockRc{rc.left + scale(4), rc.top, rc.left + scale(30), rc.bottom};
            RECT starRc{rc.right - scale(32), rc.top, rc.right - scale(4), rc.bottom};
            if (PtInRect(&lockRc, pt)) {
                owner_->openPanel(PanelPage::Security);
            } else if (PtInRect(&starRc, pt)) {
                owner_->toggleBookmark();
            }
            return 0;
        }
        case WM_TIMER:
            if (loading_) InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_DESTROY:
            if (bgBrush_) DeleteObject(bgBrush_);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

LRESULT CALLBACK AddressBar::EditSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                          UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<AddressBar*>(ref);
    if (self && (msg == WM_SETFOCUS || msg == WM_KILLFOCUS))
        InvalidateRect(self->hwnd_, nullptr, FALSE);
    if (msg == WM_KEYDOWN && self) {
        if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == 'A') {
            SendMessageW(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
        if (wp == VK_RETURN) {
            self->owner_->onAddressEnter();
            return 0;
        }
        if (wp == VK_ESCAPE) {
            if (Tab* t = self->owner_->activeTab()) self->setText(t->url());
            return 0;
        }
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

} // namespace aegis
