#include "Icons.h"

#include <algorithm>
#include <cmath>

#include "Theme.h"

namespace aegis::ui {
namespace {

class GdiPen {
public:
    GdiPen(HDC hdc, COLORREF color, int width) : hdc_(hdc) {
        old_ = (HPEN)SelectObject(hdc_, CreatePen(PS_SOLID, width, color));
    }
    ~GdiPen() {
        if (old_) DeleteObject(SelectObject(hdc_, old_));
    }

private:
    HDC hdc_;
    HPEN old_ = nullptr;
};

class GdiBrush {
public:
    explicit GdiBrush(HDC hdc, COLORREF color) : hdc_(hdc) {
        old_ = (HBRUSH)SelectObject(hdc_, CreateSolidBrush(color));
    }
    ~GdiBrush() {
        if (old_) DeleteObject(SelectObject(hdc_, old_));
    }

private:
    HDC hdc_;
    HBRUSH old_ = nullptr;
};

void line(HDC hdc, int x1, int y1, int x2, int y2) {
    MoveToEx(hdc, x1, y1, nullptr);
    LineTo(hdc, x2, y2);
}

void polyline(HDC hdc, const POINT* pts, int n) {
    MoveToEx(hdc, pts[0].x, pts[0].y, nullptr);
    for (int i = 1; i < n; ++i) LineTo(hdc, pts[i].x, pts[i].y);
}

void drawRectangle(HDC hdc, const RECT* r) {
    ::Rectangle(hdc, r->left, r->top, r->right, r->bottom);
}
void drawEllipse(HDC hdc, const RECT* r) {
    ::Ellipse(hdc, r->left, r->top, r->right, r->bottom);
}
void drawArc(HDC hdc, const RECT* r, double start, double end) {
    constexpr double pi = 3.14159265358979323846;
    const double cx = (r->left + r->right) / 2.0;
    const double cy = (r->top + r->bottom) / 2.0;
    const double rx = (r->right - r->left) / 2.0;
    const double ry = (r->bottom - r->top) / 2.0;
    auto x = [&](double a) { return static_cast<int>(cx + rx * std::cos(a * pi / 180.0)); };
    auto y = [&](double a) { return static_cast<int>(cy - ry * std::sin(a * pi / 180.0)); };
    ::Arc(hdc, r->left, r->top, r->right, r->bottom, x(start), y(start), x(end), y(end));
}

POINT pt(int cx, int cy, double dx, double dy) {
    return {cx + static_cast<int>(dx), cy + static_cast<int>(dy)};
}

} // namespace

void drawIcon(HDC hdc, Icon icon, const RECT& rc, COLORREF color) {
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    int cx = rc.left + w / 2, cy = rc.top + h / 2;
    double r = std::min(w, h) * 0.36;
    int lw = std::max(1, static_cast<int>(std::min(w, h) * 0.07));
    if (icon == Icon::Reload || icon == Icon::Download || icon == Icon::Menu)
        lw = std::max(2, static_cast<int>(std::min(w, h) * 0.1));
    int oldMode = SetBkMode(hdc, TRANSPARENT);
    GdiPen pen(hdc, color, lw);
    GdiBrush brush(hdc, color);

    switch (icon) {
        case Icon::Back:
            line(hdc, cx + static_cast<int>(r * 0.8), cy, cx - static_cast<int>(r * 0.8), cy);
            line(hdc, cx - static_cast<int>(r * 0.8), cy, cx - static_cast<int>(r * 0.1),
                 cy - static_cast<int>(r * 0.65));
            line(hdc, cx - static_cast<int>(r * 0.8), cy, cx - static_cast<int>(r * 0.1),
                 cy + static_cast<int>(r * 0.65));
            break;
        case Icon::Forward:
            line(hdc, cx - static_cast<int>(r * 0.8), cy, cx + static_cast<int>(r * 0.8), cy);
            line(hdc, cx + static_cast<int>(r * 0.8), cy, cx + static_cast<int>(r * 0.1),
                 cy - static_cast<int>(r * 0.65));
            line(hdc, cx + static_cast<int>(r * 0.8), cy, cx + static_cast<int>(r * 0.1),
                 cy + static_cast<int>(r * 0.65));
            break;
        case Icon::Reload: {
            RECT box{cx - static_cast<int>(r), cy - static_cast<int>(r),
                     cx + static_cast<int>(r), cy + static_cast<int>(r)};
            drawArc(hdc, &box, 35, 325);
            double a = 325.0 * 3.14159265 / 180.0;
            int ex = cx + static_cast<int>(r * std::cos(a));
            int ey = cy + static_cast<int>(r * std::sin(a));
            line(hdc, ex, ey, ex - static_cast<int>(r * 0.55), ey - static_cast<int>(r * 0.1));
            line(hdc, ex, ey, ex - static_cast<int>(r * 0.15), ey + static_cast<int>(r * 0.55));
            break;
        }
        case Icon::Stop:
        case Icon::Close:
            line(hdc, cx - static_cast<int>(r * 0.6), cy - static_cast<int>(r * 0.6),
                 cx + static_cast<int>(r * 0.6), cy + static_cast<int>(r * 0.6));
            line(hdc, cx + static_cast<int>(r * 0.6), cy - static_cast<int>(r * 0.6),
                 cx - static_cast<int>(r * 0.6), cy + static_cast<int>(r * 0.6));
            break;
        case Icon::Home: {
            POINT roof[] = {pt(cx, cy, -r, -r * 0.2), pt(cx, cy, 0, -r), pt(cx, cy, r, -r * 0.2)};
            polyline(hdc, roof, 3);
            POINT body[] = {pt(cx, cy, -r * 0.6, -r * 0.1), pt(cx, cy, -r * 0.6, r * 0.85),
                            pt(cx, cy, r * 0.6, r * 0.85), pt(cx, cy, r * 0.6, -r * 0.1)};
            polyline(hdc, body, 4);
            break;
        }
        case Icon::Star:
        case Icon::StarFilled: {
            POINT pts[10];
            for (int i = 0; i < 10; ++i) {
                double a = -90.0 * 3.14159265 / 180.0 + i * 36.0 * 3.14159265 / 180.0;
                double rad = (i % 2 == 0) ? r : r * 0.45;
                pts[i] = pt(cx, cy, rad * std::cos(a), rad * std::sin(a));
            }
            if (icon == Icon::StarFilled) {
                Polygon(hdc, pts, 10);
            } else {
                polyline(hdc, pts, 10);
                line(hdc, pts[9].x, pts[9].y, pts[0].x, pts[0].y);
            }
            break;
        }
        case Icon::Lock: {
            RECT body{cx - static_cast<int>(r * 0.65), cy - static_cast<int>(r * 0.15),
                      cx + static_cast<int>(r * 0.65), cy + static_cast<int>(r * 0.85)};
            drawRectangle(hdc, &body);
            RECT shackle{cx - static_cast<int>(r * 0.42), cy - static_cast<int>(r * 0.85),
                         cx + static_cast<int>(r * 0.42), cy - static_cast<int>(r * 0.15)};
            drawArc(hdc, &shackle, 180, 360);
            line(hdc, shackle.left, cy - static_cast<int>(r * 0.15), shackle.left,
                 cy + static_cast<int>(r * 0.15));
            line(hdc, shackle.right, cy - static_cast<int>(r * 0.15), shackle.right,
                 cy + static_cast<int>(r * 0.15));
            Ellipse(hdc, cx - lw, cy + static_cast<int>(r * 0.2) - lw,
                    cx + lw, cy + static_cast<int>(r * 0.2) + lw);
            break;
        }
        case Icon::Unlock: {
            RECT body{cx - static_cast<int>(r * 0.65), cy - static_cast<int>(r * 0.15),
                      cx + static_cast<int>(r * 0.65), cy + static_cast<int>(r * 0.85)};
            drawRectangle(hdc, &body);
            RECT shackle{cx - static_cast<int>(r * 0.42), cy - static_cast<int>(r * 0.85),
                         cx + static_cast<int>(r * 0.42), cy - static_cast<int>(r * 0.15)};
            drawArc(hdc, &shackle, 180, 270);
            line(hdc, shackle.left, cy - static_cast<int>(r * 0.15), shackle.left,
                 cy + static_cast<int>(r * 0.15));
            line(hdc, shackle.right, cy - static_cast<int>(r * 0.85), shackle.right,
                 cy - static_cast<int>(r * 0.15));
            break;
        }
        case Icon::Warn: {
            POINT tri[] = {pt(cx, cy, 0, -r), pt(cx, cy, r * 0.9, r * 0.8),
                           pt(cx, cy, -r * 0.9, r * 0.8)};
            polyline(hdc, tri, 3);
            line(hdc, tri[2].x, tri[2].y, tri[0].x, tri[0].y);
            line(hdc, cx, cy - static_cast<int>(r * 0.35), cx, cy + static_cast<int>(r * 0.25));
            Ellipse(hdc, cx - lw / 2, cy + static_cast<int>(r * 0.4) - lw / 2,
                    cx + lw / 2, cy + static_cast<int>(r * 0.4) + lw / 2);
            break;
        }
        case Icon::Menu: {
            const int dot = std::max(1, lw);
            for (int i = -1; i <= 1; ++i) {
                const int y = cy + i * static_cast<int>(r * 0.65);
                Ellipse(hdc, cx - dot, y - dot, cx + dot + 1, y + dot + 1);
            }
            break;
        }
        case Icon::Plus:
            line(hdc, cx, cy - static_cast<int>(r * 0.75), cx, cy + static_cast<int>(r * 0.75));
            line(hdc, cx - static_cast<int>(r * 0.75), cy, cx + static_cast<int>(r * 0.75), cy);
            break;
        case Icon::Shield: {
            POINT pts[] = {pt(cx, cy, -r * 0.7, -r * 0.85), pt(cx, cy, r * 0.7, -r * 0.85),
                           pt(cx, cy, r * 0.7, r * 0.05),  pt(cx, cy, r * 0.35, r * 0.5),
                           pt(cx, cy, 0, r * 0.9),         pt(cx, cy, -r * 0.35, r * 0.5),
                           pt(cx, cy, -r * 0.7, r * 0.05)};
            polyline(hdc, pts, 7);
            line(hdc, pts[6].x, pts[6].y, pts[0].x, pts[0].y);
            break;
        }
        case Icon::Account: {
            HBRUSH old = (HBRUSH)SelectObject(hdc, GetStockObject(NULL_BRUSH));
            RECT outer{cx - static_cast<int>(r), cy - static_cast<int>(r),
                       cx + static_cast<int>(r), cy + static_cast<int>(r)};
            drawEllipse(hdc, &outer);
            RECT head{cx - static_cast<int>(r * 0.28), cy - static_cast<int>(r * 0.53),
                      cx + static_cast<int>(r * 0.28), cy + static_cast<int>(r * 0.03)};
            drawEllipse(hdc, &head);
            RECT shoulders{cx - static_cast<int>(r * 0.55), cy + static_cast<int>(r * 0.02),
                           cx + static_cast<int>(r * 0.55), cy + static_cast<int>(r * 0.95)};
            drawArc(hdc, &shoulders, 20, 160);
            SelectObject(hdc, old);
            break;
        }
        case Icon::Download: {
            line(hdc, cx, cy - static_cast<int>(r * 0.85), cx, cy + static_cast<int>(r * 0.25));
            line(hdc, cx, cy + static_cast<int>(r * 0.25),
                 cx - static_cast<int>(r * 0.45), cy - static_cast<int>(r * 0.2));
            line(hdc, cx, cy + static_cast<int>(r * 0.25),
                 cx + static_cast<int>(r * 0.45), cy - static_cast<int>(r * 0.2));
            POINT tray[] = {pt(cx, cy, -r * 0.85, r * 0.45), pt(cx, cy, -r * 0.85, r * 0.85),
                            pt(cx, cy, r * 0.85, r * 0.85), pt(cx, cy, r * 0.85, r * 0.45)};
            polyline(hdc, tray, 4);
            break;
        }
        case Icon::History: {
            RECT box{cx - static_cast<int>(r), cy - static_cast<int>(r),
                     cx + static_cast<int>(r), cy + static_cast<int>(r)};
            drawEllipse(hdc, &box);
            line(hdc, cx, cy, cx, cy - static_cast<int>(r * 0.65));
            line(hdc, cx, cy, cx + static_cast<int>(r * 0.5), cy + static_cast<int>(r * 0.3));
            break;
        }
        case Icon::Bookmark: {
            POINT pts[] = {pt(cx, cy, -r * 0.5, -r * 0.85), pt(cx, cy, r * 0.5, -r * 0.85),
                           pt(cx, cy, r * 0.5, r * 0.85),  pt(cx, cy, 0, r * 0.4),
                           pt(cx, cy, -r * 0.5, r * 0.85)};
            polyline(hdc, pts, 5);
            line(hdc, pts[4].x, pts[4].y, pts[0].x, pts[0].y);
            break;
        }
        case Icon::Network: {
            RECT box{cx - static_cast<int>(r), cy - static_cast<int>(r),
                     cx + static_cast<int>(r), cy + static_cast<int>(r)};
            drawEllipse(hdc, &box);
            RECT inner{cx - static_cast<int>(r * 0.45), cy - static_cast<int>(r),
                       cx + static_cast<int>(r * 0.45), cy + static_cast<int>(r)};
            drawEllipse(hdc, &inner);
            line(hdc, cx - static_cast<int>(r), cy, cx + static_cast<int>(r), cy);
            break;
        }
        case Icon::Settings: {
            RECT box{cx - static_cast<int>(r * 0.45), cy - static_cast<int>(r * 0.45),
                     cx + static_cast<int>(r * 0.45), cy + static_cast<int>(r * 0.45)};
            drawEllipse(hdc, &box);
            for (int i = 0; i < 6; ++i) {
                double a = i * 60.0 * 3.14159265 / 180.0;
                line(hdc, cx + static_cast<int>(r * 0.55 * std::cos(a)),
                     cy + static_cast<int>(r * 0.55 * std::sin(a)),
                     cx + static_cast<int>(r * 0.95 * std::cos(a)),
                     cy + static_cast<int>(r * 0.95 * std::sin(a)));
            }
            break;
        }
        case Icon::Diagnostics: {
            POINT pts[] = {pt(cx, cy, -r, 0), pt(cx, cy, -r * 0.4, 0),
                           pt(cx, cy, -r * 0.2, -r * 0.65), pt(cx, cy, r * 0.1, r * 0.65),
                           pt(cx, cy, r * 0.3, 0), pt(cx, cy, r, 0)};
            polyline(hdc, pts, 6);
            break;
        }
        case Icon::Search: {
            RECT box{cx - static_cast<int>(r * 0.75), cy - static_cast<int>(r * 0.75),
                     cx + static_cast<int>(r * 0.25), cy + static_cast<int>(r * 0.25)};
            drawEllipse(hdc, &box);
            line(hdc, cx + static_cast<int>(r * 0.2), cy + static_cast<int>(r * 0.2),
                 cx + static_cast<int>(r * 0.8), cy + static_cast<int>(r * 0.8));
            break;
        }
        case Icon::Folder: {
            POINT pts[] = {pt(cx, cy, -r * 0.85, -r * 0.45), pt(cx, cy, -r * 0.3, -r * 0.45),
                           pt(cx, cy, -r * 0.1, -r * 0.8),  pt(cx, cy, r * 0.85, -r * 0.8),
                           pt(cx, cy, r * 0.85, r * 0.8),  pt(cx, cy, -r * 0.85, r * 0.8)};
            polyline(hdc, pts, 6);
            line(hdc, pts[5].x, pts[5].y, pts[0].x, pts[0].y);
            break;
        }
        case Icon::Trash: {
            POINT bin[] = {pt(cx, cy, -r * 0.6, -r * 0.3), pt(cx, cy, -r * 0.45, r * 0.85),
                           pt(cx, cy, r * 0.45, r * 0.85), pt(cx, cy, r * 0.6, -r * 0.3)};
            polyline(hdc, bin, 4);
            line(hdc, cx - static_cast<int>(r * 0.85), cy - static_cast<int>(r * 0.3),
                 cx + static_cast<int>(r * 0.85), cy - static_cast<int>(r * 0.3));
            line(hdc, cx - static_cast<int>(r * 0.25), cy - static_cast<int>(r * 0.55),
                 cx + static_cast<int>(r * 0.25), cy - static_cast<int>(r * 0.55));
            break;
        }
        case Icon::Check:
            line(hdc, cx - static_cast<int>(r * 0.75), cy, cx - static_cast<int>(r * 0.2),
                 cy + static_cast<int>(r * 0.55));
            line(hdc, cx - static_cast<int>(r * 0.2), cy + static_cast<int>(r * 0.55),
                 cx + static_cast<int>(r * 0.75), cy - static_cast<int>(r * 0.55));
            break;
        case Icon::Info: {
            RECT box{cx - static_cast<int>(r), cy - static_cast<int>(r),
                     cx + static_cast<int>(r), cy + static_cast<int>(r)};
            drawEllipse(hdc, &box);
            Ellipse(hdc, cx - lw / 2, cy - static_cast<int>(r * 0.6) - lw / 2,
                    cx + lw / 2, cy - static_cast<int>(r * 0.6) + lw / 2);
            line(hdc, cx, cy - static_cast<int>(r * 0.25), cx, cy + static_cast<int>(r * 0.55));
            break;
        }
        case Icon::External: {
            POINT box[] = {pt(cx, cy, -r * 0.85, -r * 0.1), pt(cx, cy, -r * 0.85, r * 0.85),
                           pt(cx, cy, r * 0.3, r * 0.85), pt(cx, cy, r * 0.3, r * 0.45),
                           pt(cx, cy, r * 0.85, r * 0.45), pt(cx, cy, r * 0.85, -r * 0.85)};
            polyline(hdc, box, 6);
            line(hdc, cx + static_cast<int>(r * 0.15), cy - static_cast<int>(r * 0.85),
                 cx + static_cast<int>(r * 0.85), cy - static_cast<int>(r * 0.85));
            line(hdc, cx + static_cast<int>(r * 0.85), cy - static_cast<int>(r * 0.85),
                 cx + static_cast<int>(r * 0.85), cy - static_cast<int>(r * 0.15));
            break;
        }
        case Icon::Pin: {
            RECT box{cx - static_cast<int>(r * 0.45), cy - static_cast<int>(r * 0.85),
                     cx + static_cast<int>(r * 0.45), cy - static_cast<int>(r * 0.05)};
            drawEllipse(hdc, &box);
            line(hdc, cx, cy - static_cast<int>(r * 0.05), cx, cy + static_cast<int>(r * 0.85));
            break;
        }
        case Icon::Duplicate: {
            RECT a{cx - static_cast<int>(r * 0.85), cy - static_cast<int>(r * 0.4),
                   cx + static_cast<int>(r * 0.4), cy + static_cast<int>(r * 0.85)};
            drawRectangle(hdc, &a);
            RECT b{cx - static_cast<int>(r * 0.4), cy - static_cast<int>(r * 0.85),
                   cx + static_cast<int>(r * 0.85), cy + static_cast<int>(r * 0.4)};
            drawRectangle(hdc, &b);
            break;
        }
        case Icon::Minimize:
            line(hdc, cx - static_cast<int>(r * 0.6), cy + static_cast<int>(r * 0.5),
                 cx + static_cast<int>(r * 0.6), cy + static_cast<int>(r * 0.5));
            break;
        case Icon::Maximize: {
            RECT box{cx - static_cast<int>(r * 0.6), cy - static_cast<int>(r * 0.6),
                     cx + static_cast<int>(r * 0.6), cy + static_cast<int>(r * 0.6)};
            drawRectangle(hdc, &box);
            break;
        }
        case Icon::Restore: {
            RECT a{cx - static_cast<int>(r * 0.6), cy - static_cast<int>(r * 0.2),
                   cx + static_cast<int>(r * 0.4), cy + static_cast<int>(r * 0.6)};
            drawRectangle(hdc, &a);
            RECT b{cx - static_cast<int>(r * 0.4), cy - static_cast<int>(r * 0.6),
                   cx + static_cast<int>(r * 0.6), cy + static_cast<int>(r * 0.2)};
            drawRectangle(hdc, &b);
            break;
        }
    }
    SetBkMode(hdc, oldMode);
}

void drawLockState(HDC hdc, int state, const RECT& rc) {
    switch (state) {
        case 0: drawIcon(hdc, Icon::Lock, rc, theme::kSecure); break;
        case 1: drawIcon(hdc, Icon::Unlock, rc, theme::kDanger); break;
        case 2: drawIcon(hdc, Icon::Shield, rc, theme::kAccent); break;
        case 3: drawIcon(hdc, Icon::Warn, rc, theme::kWarn); break;
        case 4: drawIcon(hdc, Icon::Lock, rc, theme::kPrivate); break;
        default: drawIcon(hdc, Icon::Lock, rc, theme::kTextDim); break;
    }
}

} // namespace aegis::ui
