#pragma once
#include <windows.h>

#include <vector>

namespace aegis {

class BrowserWindow;
class Tab;

// Custom-drawn tab strip: favicon + title + close button per tab, drag to
// reorder, middle-click to close, double-click to open a new tab.
class TabStrip {
public:
    ~TabStrip();
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst);
    HWND hwnd() const { return hwnd_; }
    void setBounds(const RECT& r) {
        if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    }
    void refresh(const std::vector<Tab*>& tabs, Tab* active);
    int nextButtonX() const;

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    int tabAt(int x) const;
    RECT tabRect(int i) const;
    RECT closeRect(int i) const;
    int scale(int px) const;
    void clampScroll();
    void updateFont();
    void paint();

    HWND hwnd_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    std::vector<Tab*> tabs_;
    Tab* active_ = nullptr;
    HFONT font_ = nullptr;
    int scrollX_ = 0;
    int hover_ = -1;
    int dragFrom_ = -1;
    bool dragging_ = false;
    int hoverFade_ = 0;
    ULONG_PTR gdiplusToken_ = 0;
    POINT dragStart_{};
};

} // namespace aegis
