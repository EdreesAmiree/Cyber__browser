#pragma once
#include <windows.h>

namespace aegis::theme {

// AEGIS dark theme palette (single source of truth for chrome colors).
inline constexpr COLORREF kWindowBg   = RGB(0x0B, 0x10, 0x1B);
inline constexpr COLORREF kTabStripBg = RGB(0x0B, 0x10, 0x1B);
inline constexpr COLORREF kToolbarBg  = RGB(0x0B, 0x10, 0x1B);
inline constexpr COLORREF kTabActive  = RGB(0x22, 0x32, 0x46);
inline constexpr COLORREF kTabIdle    = RGB(0x15, 0x20, 0x30);
inline constexpr COLORREF kAddrBg     = RGB(0x1B, 0x2A, 0x3B);
inline constexpr COLORREF kText       = RGB(0xE8, 0xE9, 0xEC);
inline constexpr COLORREF kTextDim    = RGB(0x9A, 0x9C, 0xA5);
inline constexpr COLORREF kAccent     = RGB(0x5E, 0xE4, 0xDF);
inline constexpr COLORREF kSecure     = RGB(0x3F, 0xB9, 0x50);
inline constexpr COLORREF kWarn       = RGB(0xD2, 0x99, 0x22);
inline constexpr COLORREF kDanger     = RGB(0xF8, 0x51, 0x49);
inline constexpr COLORREF kBorder     = RGB(0x39, 0x4E, 0x5B);
inline constexpr COLORREF kHover      = RGB(0x2A, 0x3A, 0x46);
inline constexpr COLORREF kPressed    = RGB(0x35, 0x49, 0x56);
inline constexpr COLORREF kPanelBg    = RGB(0x15, 0x20, 0x30);
inline constexpr COLORREF kPrivate    = RGB(0xB0, 0x83, 0xF0);

} // namespace aegis::theme
