#include "Pages.h"

#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <cstdio>
#include <psapi.h>
#include <shlobj.h>
#include <winternl.h>

#include "../browser/BrowserWindow.h"
#include "../browser/DownloadManager.h"
#include "../browser/Tab.h"
#include "../network/SystemNet.h"
#include "../storage/Settings.h"
#include "../util/WinUtil.h"
#include "Theme.h"

namespace aegis {
namespace {

void regClass(const wchar_t* name, WNDPROC proc, HINSTANCE hInst) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = hInst;
    wc.lpszClassName = name;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
}

HWND makeListView(HWND parent, HINSTANCE hInst) {
    HWND lv = CreateWindowExW(0, WC_LISTVIEWW, L"",
                              WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL |
                                  WS_CLIPSIBLINGS,
                              0, 0, 10, 10, parent, nullptr, hInst, nullptr);
    ListView_SetBkColor(lv, theme::kPanelBg);
    ListView_SetTextColor(lv, theme::kText);
    ListView_SetTextBkColor(lv, theme::kPanelBg);
    return lv;
}

void addColumn(HWND lv, int col, const wchar_t* title, int width) {
    LVCOLUMNW c{};
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.cx = width;
    c.pszText = const_cast<LPWSTR>(title);
    ListView_InsertColumn(lv, col, &c);
}

void setRow(HWND lv, int row, int col, const std::wstring& text) {
    if (col == 0) {
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = row;
        item.iSubItem = 0;
        item.pszText = const_cast<LPWSTR>(text.c_str());
        ListView_InsertItem(lv, &item);
    } else {
        ListView_SetItemText(lv, row, col, const_cast<LPWSTR>(text.c_str()));
    }
}

std::wstring getEditText(HWND edit) {
    int n = GetWindowTextLengthW(edit);
    std::wstring s(static_cast<size_t>(n) + 1, L'\0');
    int copied = GetWindowTextW(edit, s.data(), n + 1);
    s.resize(static_cast<size_t>(copied));
    return s;
}

HWND makeButton(HWND parent, HINSTANCE hInst, const wchar_t* text, int id, BrowserWindow* owner) {
    HWND b = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10,
                             10, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             hInst, nullptr);
    SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(owner->fontUi()), TRUE);
    return b;
}

} // namespace

// ------------------------------------------------------------ Downloads ---

void DownloadsPage::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        regClass(L"AegisDownloadsPage", WndProc, hInst);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, L"AegisDownloadsPage", L"", WS_CHILD | WS_VISIBLE |
                                                          WS_CLIPSIBLINGS,
                            0, 0, 100, 100, parent, nullptr, hInst, this);
    list_ = makeListView(hwnd_, hInst);
    addColumn(list_, 0, L"File", 130);
    addColumn(list_, 1, L"Size", 58);
    addColumn(list_, 2, L"Progress", 58);
    addColumn(list_, 3, L"Status", 66);
    btnOpen_ = makeButton(hwnd_, hInst, L"Open folder", 600, owner_);
    btnPause_ = makeButton(hwnd_, hInst, L"Pause/Resume", 601, owner_);
    btnCancel_ = makeButton(hwnd_, hInst, L"Cancel", 602, owner_);
    info_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10, 10,
                            hwnd_, nullptr, hInst, nullptr);
    SendMessageW(info_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    SetTimer(hwnd_, 1, 500, nullptr);
    layout();
}

void DownloadsPage::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void DownloadsPage::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    MoveWindow(list_, 8, 8, w - 16, h - 96, TRUE);
    int bw = (w - 16 - 12) / 3;
    MoveWindow(btnOpen_, 8, h - 84, bw, 26, TRUE);
    MoveWindow(btnPause_, 8 + bw + 6, h - 84, bw, 26, TRUE);
    MoveWindow(btnCancel_, 8 + (bw + 6) * 2, h - 84, bw, 26, TRUE);
    MoveWindow(info_, 8, h - 52, w - 16, 44, TRUE);
}

ActiveDownload* DownloadsPage::selected() {
    int idx = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
    const auto& dls = owner_->downloads().active();
    if (idx < 0 || idx >= static_cast<int>(dls.size())) return nullptr;
    return dls[idx].get();
}

void DownloadsPage::refresh() {
    int previousSelection = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
    ListView_DeleteAllItems(list_);
    const auto& dls = owner_->downloads().active();
    int row = 0;
    for (const auto& d : dls) {
        std::wstring name = d->path;
        size_t slash = name.find_last_of(L"\\/");
        if (slash != std::wstring::npos) name = name.substr(slash + 1);
        setRow(list_, row, 0, name);
        int64_t shown = std::max<int64_t>(d->total, d->received);
        setRow(list_, row, 1, win::toWide(win::formatBytes(static_cast<uint64_t>(shown))));
        std::wstring prog;
        if (d->total > 0)
            prog = std::to_wstring(static_cast<int>(d->received * 100 / d->total)) + L"%";
        else
            prog = win::toWide(
                win::formatBytes(static_cast<uint64_t>(std::max<int64_t>(d->received, 0))));
        setRow(list_, row, 2, prog);
        const wchar_t* st = L"in progress";
        if (d->state == 1) st = L"completed";
        else if (d->state == 2) st = L"canceled";
        else if (d->state == 3) st = L"interrupted";
        setRow(list_, row, 3, st);
        ++row;
    }
    if (previousSelection >= 0 && previousSelection < row)
        ListView_SetItemState(list_, previousSelection, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
    ActiveDownload* sel = selected();
    if (sel) {
        std::wstring info = sel->path;
        if (!sel->sha256.empty()) info += L"\nSHA-256: " + win::toWide(sel->sha256);
        SetWindowTextW(info_, info.c_str());
    } else {
        SetWindowTextW(info_, L"");
    }
}

LRESULT CALLBACK DownloadsPage::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DownloadsPage* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<DownloadsPage*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DownloadsPage*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT DownloadsPage::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            layout();
            return 0;
        case WM_TIMER:
            refresh();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            ActiveDownload* sel = selected();
            if (id == 600 && sel) owner_->downloads().openFolder(sel);
            else if (id == 601 && sel) {
                if (sel->paused) owner_->downloads().resume(sel);
                else owner_->downloads().pause(sel);
            } else if (id == 602 && sel) {
                owner_->downloads().cancel(sel);
            }
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd_, 1);
            return 0;
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

// -------------------------------------------------------------- History ---

void HistoryPage::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        regClass(L"AegisHistoryPage", WndProc, hInst);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, L"AegisHistoryPage", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                            0, 0, 100, 100, parent, nullptr, hInst, this);
    search_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                              WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_,
                              nullptr, hInst, nullptr);
    SendMessageW(search_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
    list_ = makeListView(hwnd_, hInst);
    addColumn(list_, 0, L"URL", 190);
    addColumn(list_, 1, L"Title", 110);
    addColumn(list_, 2, L"Time", 70);
    btnClear_ = makeButton(hwnd_, hInst, L"Clear history", 610, owner_);
    layout();
}

void HistoryPage::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void HistoryPage::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    MoveWindow(search_, 8, 8, w - 16, 24, TRUE);
    MoveWindow(list_, 8, 40, w - 16, h - 80, TRUE);
    MoveWindow(btnClear_, 8, h - 36, 110, 26, TRUE);
}

void HistoryPage::refresh() {
    ListView_DeleteAllItems(list_);
    shownUrls_.clear();
    std::string needle = win::toUtf8(getEditText(search_));
    auto entries = owner_->history().search(needle);
    int row = 0;
    for (const auto& e : entries) {
        setRow(list_, row, 0, win::toWide(e.url));
        setRow(list_, row, 1, win::toWide(e.title));
        setRow(list_, row, 2, win::toWide(win::formatTime(e.ts)));
        shownUrls_.push_back(e.url);
        ++row;
    }
}

LRESULT CALLBACK HistoryPage::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    HistoryPage* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<HistoryPage*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<HistoryPage*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT HistoryPage::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            layout();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (reinterpret_cast<HWND>(lp) == search_ && code == EN_CHANGE) {
                refresh();
            } else if (id == 610) {
                owner_->history().clear();
                refresh();
            }
            return 0;
        }
        case WM_NOTIFY: {
            auto* nm = reinterpret_cast<LPNMHDR>(lp);
            if (nm->code == NM_DBLCLK) {
                int idx = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
                if (idx >= 0 && idx < static_cast<int>(shownUrls_.size()))
                    owner_->navigateActive(win::toWide(shownUrls_[idx]));
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

// ------------------------------------------------------------ Bookmarks ---

void BookmarksPage::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        regClass(L"AegisBookmarksPage", WndProc, hInst);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, L"AegisBookmarksPage", L"", WS_CHILD | WS_VISIBLE |
                                                          WS_CLIPSIBLINGS,
                            0, 0, 100, 100, parent, nullptr, hInst, this);
    list_ = makeListView(hwnd_, hInst);
    addColumn(list_, 0, L"Name", 110);
    addColumn(list_, 1, L"URL", 190);
    addColumn(list_, 2, L"Folder", 60);
    btnAdd_ = makeButton(hwnd_, hInst, L"Add current", 620, owner_);
    btnOpen_ = makeButton(hwnd_, hInst, L"Open", 621, owner_);
    btnDelete_ = makeButton(hwnd_, hInst, L"Delete", 622, owner_);
    btnExport_ = makeButton(hwnd_, hInst, L"Export", 623, owner_);
    btnImport_ = makeButton(hwnd_, hInst, L"Import", 624, owner_);
    layout();
}

void BookmarksPage::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void BookmarksPage::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    MoveWindow(list_, 8, 8, w - 16, h - 76, TRUE);
    int bw = (w - 16 - 16) / 5;
    MoveWindow(btnAdd_, 8, h - 64, bw, 26, TRUE);
    MoveWindow(btnOpen_, 8 + bw + 4, h - 64, bw, 26, TRUE);
    MoveWindow(btnDelete_, 8 + (bw + 4) * 2, h - 64, bw, 26, TRUE);
    MoveWindow(btnExport_, 8 + (bw + 4) * 3, h - 64, bw, 26, TRUE);
    MoveWindow(btnImport_, 8 + (bw + 4) * 4, h - 64, bw, 26, TRUE);
}

void BookmarksPage::refresh() {
    ListView_DeleteAllItems(list_);
    shownUrls_.clear();
    int row = 0;
    for (const auto& b : owner_->bookmarks().entries()) {
        setRow(list_, row, 0, win::toWide(b.name.empty() ? b.url : b.name));
        setRow(list_, row, 1, win::toWide(b.url));
        setRow(list_, row, 2, win::toWide(b.folder));
        shownUrls_.push_back(b.url);
        ++row;
    }
}

LRESULT CALLBACK BookmarksPage::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    BookmarksPage* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<BookmarksPage*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<BookmarksPage*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT BookmarksPage::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            layout();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int sel = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
            if (id == 620) {
                Tab* t = owner_->activeTab();
                if (t && !t->url().empty()) {
                    owner_->bookmarks().add(Bookmark{win::toUtf8(t->title()),
                                                     win::toUtf8(t->url()), "", win::nowUnix()});
                    refresh();
                }
            } else if (id == 621 && sel >= 0 && sel < static_cast<int>(shownUrls_.size())) {
                owner_->navigateActive(win::toWide(shownUrls_[sel]));
            } else if (id == 622 && sel >= 0 && sel < static_cast<int>(shownUrls_.size())) {
                owner_->bookmarks().remove(shownUrls_[sel]);
                refresh();
            } else if (id == 623) {
                wchar_t path[MAX_PATH] = L"";
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof ofn;
                ofn.hwndOwner = hwnd_;
                ofn.lpstrFile = path;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrFilter = L"JSON files (*.json)\0*.json\0";
                ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
                if (GetSaveFileNameW(&ofn)) owner_->bookmarks().exportTo(win::toUtf8(path));
            } else if (id == 624) {
                wchar_t path[MAX_PATH] = L"";
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof ofn;
                ofn.hwndOwner = hwnd_;
                ofn.lpstrFile = path;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrFilter = L"JSON files (*.json)\0*.json\0";
                ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    owner_->bookmarks().importFrom(win::toUtf8(path));
                    refresh();
                }
            }
            return 0;
        }
        case WM_NOTIFY: {
            auto* nm = reinterpret_cast<LPNMHDR>(lp);
            if (nm->code == NM_DBLCLK) {
                int idx = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
                if (idx >= 0 && idx < static_cast<int>(shownUrls_.size()))
                    owner_->navigateActive(win::toWide(shownUrls_[idx]));
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

// ------------------------------------------------------------- Settings ---

void SettingsPage::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        regClass(L"AegisSettingsPage", WndProc, hInst);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, L"AegisSettingsPage", L"", WS_CHILD | WS_VISIBLE |
                                                          WS_CLIPSIBLINGS,
                            0, 0, 100, 100, parent, nullptr, hInst, this);
    auto makeLabel = [&](const wchar_t* text) {
        HWND l = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10,
                                 10, hwnd_, nullptr, hInst, nullptr);
        SendMessageW(l, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
        return l;
    };
    auto makeEdit = [&]() {
        HWND e = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_,
                                 nullptr, hInst, nullptr);
        SendMessageW(e, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
        return e;
    };
    auto makeCheck = [&](const wchar_t* text) {
        HWND c = CreateWindowExW(0, L"BUTTON", text,
                                 WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 10, 10, hwnd_,
                                 nullptr, hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
        return c;
    };
    auto makeCombo = [&]() {
        HWND c = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
                                 WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST, 0, 0, 10, 10, hwnd_,
                                 nullptr, hInst, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontUi()), TRUE);
        return c;
    };

    // Labels are created in layout order; store them in a static array via
    // window IDs is overkill -- instead we keep them in a vector on the heap
    // attached to this page through a member-like static map. Simpler: create
    // labels as children and position by index in layout().
    labels_.clear();
    auto addLabel = [&](const wchar_t* text) {
        labels_.push_back(makeLabel(text));
    };
    addLabel(L"Home page");
    edHomepage_ = makeEdit();
    addLabel(L"Search engine");
    cbEngine_ = makeCombo();
    for (const auto& e : searchEngines())
        SendMessageW(cbEngine_, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(win::toWide(e.name).c_str()));
    addLabel(L"Download folder (empty = Downloads)");
    edDownloadDir_ = makeEdit();
    ckHttps_ = makeCheck(L"HTTPS-first navigation");
    ckCookies_ = makeCheck(L"Block third-party cookies (restart)");
    ckTracking_ = makeCheck(L"Tracking protection");
    ckDoh_ = makeCheck(L"DNS over HTTPS (restart)");
    ckRestore_ = makeCheck(L"Restore session on startup");
    ckDevTools_ = makeCheck(L"Enable developer tools");
    ckConfirm_ = makeCheck(L"Confirm before opening external apps");
    ckCache_ = makeCheck(L"Clear browser cache on startup");
    addLabel(L"Referrer policy");
    cbReferrer_ = makeCombo();
    SendMessageW(cbReferrer_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Default"));
    SendMessageW(cbReferrer_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Strict (origin only)"));
    SendMessageW(cbReferrer_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Never send"));
    addLabel(L"WebRTC privacy (restart)");
    cbWebRtc_ = makeCombo();
    SendMessageW(cbWebRtc_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Allow"));
    SendMessageW(cbWebRtc_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Hide local IPs"));
    SendMessageW(cbWebRtc_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Block"));
    addLabel(L"User agent override (restart)");
    edUa_ = makeEdit();
    btnSave_ = makeButton(hwnd_, hInst, L"Save settings", 630, owner_);
    btnClearHist_ = makeButton(hwnd_, hInst, L"Clear history", 631, owner_);
    btnClearCookies_ = makeButton(hwnd_, hInst, L"Clear cookies", 632, owner_);
    note_ = makeLabel(L"Settings marked (restart) apply after restarting AEGIS.");
    layout();
}

void SettingsPage::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void SettingsPage::layout() {
    if (!hwnd_ || labels_.size() < 6) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left;
    int y = 8;
    auto row = [&](HWND label, HWND ctrl) {
        if (label) MoveWindow(label, 8, y, w - 16, 16, TRUE);
        y += 18;
        if (ctrl) MoveWindow(ctrl, 8, y, w - 16, 22, TRUE);
        y += 26;
    };
    row(labels_[0], edHomepage_);
    row(labels_[1], cbEngine_);
    row(labels_[2], edDownloadDir_);
    HWND checks[] = {ckHttps_, ckCookies_, ckTracking_, ckDoh_,
                     ckRestore_, ckDevTools_, ckConfirm_, ckCache_};
    for (HWND c : checks) {
        MoveWindow(c, 8, y, w - 16, 20, TRUE);
        y += 22;
    }
    row(labels_[3], cbReferrer_);
    row(labels_[4], cbWebRtc_);
    row(labels_[5], edUa_);
    int bw = (w - 16 - 12) / 3;
    MoveWindow(btnSave_, 8, y, bw, 26, TRUE);
    MoveWindow(btnClearHist_, 8 + bw + 6, y, bw, 26, TRUE);
    MoveWindow(btnClearCookies_, 8 + (bw + 6) * 2, y, bw, 26, TRUE);
    y += 32;
    MoveWindow(note_, 8, y, w - 16, 32, TRUE);
}

void SettingsPage::refresh() {
    const Settings& s = owner_->settings();
    SetWindowTextW(edHomepage_, win::toWide(s.homepage).c_str());
    SetWindowTextW(edDownloadDir_, win::toWide(s.downloadDir).c_str());
    SetWindowTextW(edUa_, win::toWide(s.userAgentOverride).c_str());
    int engineIdx = 0;
    for (int i = 0; i < static_cast<int>(searchEngines().size()); ++i)
        if (searchEngines()[i].id == s.searchEngineId) engineIdx = i;
    SendMessageW(cbEngine_, CB_SETCURSEL, engineIdx, 0);
    SendMessageW(cbReferrer_, CB_SETCURSEL, s.referrerPolicy, 0);
    SendMessageW(cbWebRtc_, CB_SETCURSEL, s.webrtcPolicy, 0);
    SendMessageW(ckHttps_, BM_SETCHECK, s.httpsFirst ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ckCookies_, BM_SETCHECK, s.blockThirdPartyCookies ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ckTracking_, BM_SETCHECK, s.trackingProtection ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ckDoh_, BM_SETCHECK, s.dnsOverHttps ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ckRestore_, BM_SETCHECK, s.restoreSession ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ckDevTools_, BM_SETCHECK, s.devToolsEnabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ckConfirm_, BM_SETCHECK, s.confirmExternalApps ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(ckCache_, BM_SETCHECK, s.clearCacheOnStart ? BST_CHECKED : BST_UNCHECKED, 0);
}

void SettingsPage::save() {
    Settings& s = owner_->settings();
    s.homepage = win::toUtf8(getEditText(edHomepage_));
    s.downloadDir = win::toUtf8(getEditText(edDownloadDir_));
    s.userAgentOverride = win::toUtf8(getEditText(edUa_));
    int engineIdx = static_cast<int>(SendMessageW(cbEngine_, CB_GETCURSEL, 0, 0));
    if (engineIdx >= 0 && engineIdx < static_cast<int>(searchEngines().size()))
        s.searchEngineId = searchEngines()[engineIdx].id;
    s.referrerPolicy = static_cast<int>(SendMessageW(cbReferrer_, CB_GETCURSEL, 0, 0));
    s.webrtcPolicy = static_cast<int>(SendMessageW(cbWebRtc_, CB_GETCURSEL, 0, 0));
    s.httpsFirst = SendMessageW(ckHttps_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    s.blockThirdPartyCookies = SendMessageW(ckCookies_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    s.trackingProtection = SendMessageW(ckTracking_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    s.dnsOverHttps = SendMessageW(ckDoh_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    s.restoreSession = SendMessageW(ckRestore_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    s.devToolsEnabled = SendMessageW(ckDevTools_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    s.confirmExternalApps = SendMessageW(ckConfirm_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    s.clearCacheOnStart = SendMessageW(ckCache_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    owner_->saveSettings();
    owner_->applySettingsToTabs();
}

LRESULT CALLBACK SettingsPage::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    SettingsPage* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<SettingsPage*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<SettingsPage*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT SettingsPage::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_SIZE:
            layout();
            return 0;
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == 630) save();
            else if (id == 631) owner_->history().clear();
            else if (id == 632) {
                Tab* t = owner_->activeTab();
                if (t && t->web) {
                    Microsoft::WRL::ComPtr<ICoreWebView2CookieManager> cm;
                    Microsoft::WRL::ComPtr<ICoreWebView2_2> web2;
                    if (SUCCEEDED(t->web.As(&web2)) && SUCCEEDED(web2->get_CookieManager(&cm)) && cm)
                        cm->DeleteAllCookies();
                }
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

// ----------------------------------------------------------- Diagnostics ---

void DiagnosticsPage::create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) {
    owner_ = owner;
    static bool registered = false;
    if (!registered) {
        regClass(L"AegisDiagnosticsPage", WndProc, hInst);
        registered = true;
    }
    hwnd_ = CreateWindowExW(0, L"AegisDiagnosticsPage", L"", WS_CHILD | WS_VISIBLE |
                                                          WS_CLIPSIBLINGS,
                            0, 0, 100, 100, parent, nullptr, hInst, this);
    bgBrush_ = CreateSolidBrush(theme::kPanelBg);
    btnRefresh_ = makeButton(hwnd_, hInst, L"Refresh", 640, owner_);
    out_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
                               ES_READONLY,
                           0, 0, 10, 10, hwnd_, nullptr, hInst, nullptr);
    SendMessageW(out_, WM_SETFONT, reinterpret_cast<WPARAM>(owner_->fontMono()), TRUE);
    layout();
}

void DiagnosticsPage::setBounds(const RECT& r) {
    if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    layout();
}

void DiagnosticsPage::layout() {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    MoveWindow(btnRefresh_, 8, 8, 90, 26, TRUE);
    MoveWindow(out_, 8, 42, w - 16, h - 50, TRUE);
}

void DiagnosticsPage::refresh() {
    std::string out = "=== AEGIS diagnostics ===\n";
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) {
        out += "Working set:  " + win::formatBytes(pmc.WorkingSetSize) + "\n";
        out += "Peak working: " + win::formatBytes(pmc.PeakWorkingSetSize) + "\n";
        out += "Pagefile:     " + win::formatBytes(pmc.PagefileUsage) + "\n";
    }
    FILETIME created{}, exit{}, user{}, kernel{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exit, &user, &kernel)) {
        auto toSec = [](const FILETIME& ft) {
            ULARGE_INTEGER u;
            u.LowPart = ft.dwLowDateTime;
            u.HighPart = ft.dwHighDateTime;
            return u.QuadPart / 10000000.0;
        };
        char buf[128];
        std::snprintf(buf, sizeof buf, "CPU time:     %.1f s (user %.1f s)\n",
                      toSec(user) + toSec(kernel), toSec(user));
        out += buf;
    }
    int priv = 0;
    for (const auto& t : owner_->tabs())
        if (t->isPrivate()) ++priv;
    out += "Tabs:         " + std::to_string(owner_->tabs().size()) + " (" +
           std::to_string(priv) + " private)\n";
    out += "WebView2:     " + owner_->browserVersion() + "\n";
    out += "Profile size: " + win::formatBytes(owner_->profile().totalSize()) + "\n";
    out += "Adapters:     " + std::to_string(listAdapters().size()) + "\n";
    using RtlGetVersionFn = LONG(WINAPI*)(RTL_OSVERSIONINFOW*);
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
    if (fn) {
        RTL_OSVERSIONINFOW os{};
        os.dwOSVersionInfoSize = sizeof os;
        if (fn(&os) == 0) {
            char buf[128];
            std::snprintf(buf, sizeof buf, "Windows:      build %lu\n",
                          static_cast<unsigned long>(os.dwBuildNumber));
            out += buf;
        }
    }
    ULONGLONG up = GetTickCount64() / 1000;
    char buf[128];
    std::snprintf(buf, sizeof buf, "Uptime:       %llu:%02llu:%02llu\n", up / 3600,
                  (up / 60) % 60, up % 60);
    out += buf;
    out += "\nAll values are measured live. No telemetry is collected.\n";
    SetWindowTextW(out_, win::toWide(out).c_str());
}

LRESULT CALLBACK DiagnosticsPage::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    DiagnosticsPage* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<LPCREATESTRUCTW>(lp);
        self = static_cast<DiagnosticsPage*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DiagnosticsPage*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->onMessage(msg, wp, lp);
}

LRESULT DiagnosticsPage::onMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            FillRect(reinterpret_cast<HDC>(wp), &rc, bgBrush_);
            return 1;
        }
        case WM_CTLCOLOREDIT:
            if (reinterpret_cast<HWND>(lp) == out_) {
                HDC hdc = reinterpret_cast<HDC>(wp);
                SetTextColor(hdc, theme::kText);
                SetBkColor(hdc, theme::kPanelBg);
                return reinterpret_cast<LRESULT>(bgBrush_);
            }
            break;
        case WM_SIZE:
            layout();
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == 640) refresh();
            return 0;
        case WM_DESTROY:
            if (bgBrush_) DeleteObject(bgBrush_);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

} // namespace aegis
