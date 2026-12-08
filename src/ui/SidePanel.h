#pragma once
#include <windows.h>

#include <memory>

#include "Page.h"
#include "PanelPage.h"

namespace aegis {

class BrowserWindow;

// Right-side tools panel: a compact navigation list plus one page at a time
// (security, network, inspector, downloads, history, bookmarks, settings,
// diagnostics). Opens as an overlay so the web content is not resized.
class SidePanel {
public:
    ~SidePanel();
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst);
    void showPage(PanelPage page);
    void hide();
    bool visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    HWND hwnd() const { return hwnd_; }
    void setBounds(const RECT& r);
    void refresh();
    PanelPage current() const { return current_; }

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void layout();
    std::unique_ptr<Page> makePage(PanelPage page);

    HWND hwnd_ = nullptr;
    HWND navList_ = nullptr;
    HWND titleLabel_ = nullptr;
    HWND closeBtn_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    std::unique_ptr<Page> page_;
    PanelPage current_ = PanelPage::None;
    HBRUSH bgBrush_ = nullptr;
};

} // namespace aegis
