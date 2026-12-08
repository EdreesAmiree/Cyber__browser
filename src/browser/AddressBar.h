#pragma once
#include <windows.h>

#include <string>

namespace aegis {

class BrowserWindow;

// Address/search bar: rounded frame with a security indicator (left, opens
// the security dashboard), a native EDIT for text entry, and a bookmark star
// (right). Shows an indeterminate progress line while a page loads.
class AddressBar {
public:
    enum class SecurityState { Secure, Insecure, Internal, Error, Private };

    ~AddressBar();
    void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst);
    HWND hwnd() const { return hwnd_; }
    void setBounds(const RECT& r);
    void setText(const std::wstring& t);
    std::wstring text() const;
    void setSecurityState(SecurityState s);
    void setBookmarked(bool b);
    void focusSelectAll();
    void setLoading(bool loading);

private:
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK EditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    LRESULT onMessage(UINT msg, WPARAM wp, LPARAM lp);
    void paint();
    void layoutEdit();
    void updateFont();
    int scale(int px) const;

    HWND hwnd_ = nullptr;
    HWND edit_ = nullptr;
    BrowserWindow* owner_ = nullptr;
    SecurityState state_ = SecurityState::Internal;
    bool bookmarked_ = false;
    bool loading_ = false;
    HBRUSH bgBrush_ = nullptr;
    HFONT font_ = nullptr;
};

} // namespace aegis
