#pragma once
#include <windows.h>

namespace aegis::ui {

// AEGIS chrome icons are drawn with GDI primitives (no image assets, no font
// glyph dependencies), so they stay crisp at any DPI and the distribution
// stays small.
enum class Icon {
    Back, Forward, Reload, Stop, Home, Star, StarFilled, Lock, Unlock, Warn,
    Menu, Plus, Close, Shield, Download, History, Bookmark, Network, Settings,
    Diagnostics, Search, Folder, Trash, Check, Info, External, Pin, Duplicate,
    Minimize, Maximize, Restore, Account
};

// Draws the icon centered in rc with the given stroke color.
void drawIcon(HDC hdc, Icon icon, const RECT& rc, COLORREF color);

// Security-state indicator used in the address bar.
// state: 0 = secure (HTTPS), 1 = insecure (HTTP), 2 = internal page,
//        3 = error, 4 = private window.
void drawLockState(HDC hdc, int state, const RECT& rc);

} // namespace aegis::ui
