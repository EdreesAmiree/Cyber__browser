#include "SidePanel.h"

#include <commctrl.h>

#include "../browser/BrowserWindow.h"
#include "../network/InspectorPanel.h"
#include "../network/NetworkPanel.h"
#include "../security/SecurityPanel.h"
#include "../util/WinUtil.h"
#include "Pages.h"
#include "Theme.h"

namespace aegis {
namespace {
bool g_registered = false;
constexpr wchar_t kClass[] = L"AegisSidePanel";
enum { IDC_CLOSE = 500 };
} // namespace

SidePanel::~SidePanel() {
    if (page_ && page_->hwnd() && IsWindow(page_->hwnd())) DestroyWindow(page_->hwnd());
    page_.reset();
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
}

void SidePanel::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    if (!g_registered) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = WndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kClass;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        g_registered = true;
    }
    hwnd_ = CreateWindowExW(WS_EX_DLGMODALFRAME, kClass, L"",
                            WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER, 0, 0, 460, 600, parent,
                            nullptr, hInst, this);
    bgBrush_ = CreateSolidBrush(theme::kPanelBg);
    titleLabel_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10,
                                  10, hwnd_, nullptr, hInst, nullptr);
    SendMessageW(titleLabel_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    closeBtn_ = CreateWindowExW(0, L"BUTTON", L"X", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0,
                                10, 10, hwnd_,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CLOSE)), hInst,
                                nullptr);
    SendMessageW(closeBtn_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    navList_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
                               WS_CHILD | WS_VISIBLE | LBS_NOTIFY | WS_VSCROLL, 0, 0, 10, 10,
                               hwnd_, nullptr, hInst, nullptr);
    SendMessageW(navList_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    const wchar_t* items[] = {L"Security", L"Network", L"Inspector", L"Downloads",
                              L"History",  L"Bookmarks", L"Settings",  L"Diagnostics"};
    for (const wchar_t* s : items)
        SendMessageW(navList_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(s));
    layout();
}

void SidePanel::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void SidePanel::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    MoveWindow(titleLabel_, 10, 6, w - 60, 22, TRUE);
    MoveWindow(closeBtn_, w - 36, 4, 28, 24, TRUE);
    int navW = 118;
    MoveWindow(navList_, 8, 34, navW, h - 42, TRUE);
    if (page_) page_->setBounds({8 + navW + 6, 34, w - 8, h - 8});
}

std::unique_ptr<Page> SidePanel::makePage(PanelPage page) {
    switch (page) {
        case PanelPage::Security: return std::make_unique<SecurityPanel>();
        case PanelPage::Network: return std::make_unique<NetworkPanel>();
        case PanelPage::Inspector: return std::make_unique<InspectorPanel>();
        case PanelPage::Downloads: return std::make_unique<DownloadsPage>();
        case PanelPage::History: return std::make_unique<HistoryPage>();
        case PanelPage::Bookmarks: return std::make_unique<BookmarksPage>();
        case PanelPage::Settings: return std::make_unique<SettingsPage>();
        case PanelPage::Diagnostics: return std::make_unique<DiagnosticsPage>();
        default: return nullptr;
    }
}

void SidePanel::showPage(PanelPage page) {
    if (page == PanelPage::None) {
        hide();
        return;
    }
    if (page_ && page_->hwnd() && IsWindow(page_->hwnd())) DestroyWindow(page_->hwnd());
    page_.reset();
    current_ = page;
    page_ = makePage(page);
    if (page_) {
        page_->create(hwnd_, owner_, owner_->hInst());
        const wchar_t* titles[] = {L"", L"Security", L"Network", L"Inspector", L"Downloads",
                                   L"History", L"Bookmarks", L"Settings", L"Diagnostics"};
        SetWindowTextW(titleLabel_, titles[static_cast<int>(page)]);
        int navIndex = static_cast<int>(page) - 1;
        SendMessageW(navList_, LB_SETCURSEL, navIndex, 0);
        page_->refresh();
    }
    ShowWindow(hwnd_, SW_SHOW);
    layout();
}

void SidePanel::hide() {
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void SidePanel::refresh() {
    if (page_) page_->refresh();
}

LRESULT CALLBACK SidePanel::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SidePanel* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<SidePanel*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<SidePanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT SidePanel::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, bgBrush_);
            return 1;
        }
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp) == navList_) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, theme::kText);
                SetBkColor(hdc, theme::kPanelBg);
                return reinterpret_cast<LRESULT>(bgBrush_);
            }
            break;
        case WM_SIZE:
            layout();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (reinterpret_cast<HWND>(lp) == navList_ && code == LBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(navList_, LB_GETCURSEL, 0, 0));
                showPage(static_cast<PanelPage>(sel + 1));
            } else if (id == IDC_CLOSE) {
                owner_->closePanel();
            }
            return 0;
        }
        case WM_DESTROY:
            if (bgBrush_) DeleteObject(bgBrush_);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace aegis
