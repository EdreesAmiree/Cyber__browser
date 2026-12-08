#pragma once
#include <windows.h>

#include <string>

#include "Icons.h"

namespace aegis::ui {

// Small custom-drawn toolbar button with hover/pressed/disabled states and a
// tooltip. Posts WM_COMMAND (BN_CLICKED) to the parent on activation.
class IconButton {
public:
    void create(HWND parent, HINSTANCE hInst, int id, Icon icon,
                const std::wstring& tooltip);
    HWND hwnd() const { return hwnd_; }
    void setBounds(const RECT& r) {
        if (hwnd_) MoveWindow(hwnd_, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
    }
    void setDestructive(bool destructive) { destructive_ = destructive; }
    void setIcon(Icon i) {
        icon_ = i;
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    }
    void setEnabled(bool e) {
        enabled_ = e;
        if (hwnd_) {
            EnableWindow(hwnd_, e);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
    void setVisible(bool v) {
        if (hwnd_) ShowWindow(hwnd_, v ? SW_SHOW : SW_HIDE);
    }

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void paint();

    HWND hwnd_ = nullptr;
    HWND tooltip_ = nullptr;
    std::wstring tooltipText_;
    Icon icon_ = Icon::Back;
    bool hover_ = false, pressed_ = false, enabled_ = true;
    bool destructive_ = false;
};

} // namespace aegis::ui
