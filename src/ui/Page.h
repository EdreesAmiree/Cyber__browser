#pragma once
#include <windows.h>

namespace aegis {

class BrowserWindow;

// Common interface for side-panel pages.
class Page {
public:
    virtual ~Page() = default;
    virtual void create(HWND parent, BrowserWindow* owner, HINSTANCE hInst) = 0;
    virtual HWND hwnd() const = 0;
    virtual void setBounds(const RECT& r) = 0;
    virtual void refresh() = 0;
};

} // namespace aegis
