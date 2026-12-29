#include "BookmarkIcon.h"

#include <FL/fl_draw.H>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;

// The mark is taller than it is wide, like the bookmark it stands for. The box
// a caller passes is often square (a table cell, a button icon), so the shape
// is centred inside it instead of being stretched to it.
constexpr double kAspect = 0.66;

// Four points per rounded shoulder is enough at 15 px and still smooth at the
// larger sizes a tooltip or a future header might draw it at.
constexpr int kCornerSteps = 4;

// Where the V cut starts, as a fraction of the height measured up from the
// foot. A deeper cut would read as a pennant, a shallower one as a torn tag.
constexpr double kFootNotch = 0.30;

double shoulderRadius(int w, int h) {
    return std::min(2.5, std::min(w, h) / 6.0);
}

// Traces the outline of the mark into the current FLTK path. Angles are in
// radians and y grows downwards, so 180 degrees is the left middle and 270 the
// top middle of a shoulder.
void tracePath(double left, double top, double right, double bottom) {
    const double r = shoulderRadius(static_cast<int>(right - left),
                                    static_cast<int>(bottom - top));
    const double foot = bottom - (bottom - top) * kFootNotch;
    const double centreX = (left + right) / 2.0;

    fl_vertex(left, top + r);
    for (int i = 1; i <= kCornerSteps; ++i) {
        const double a = kPi + (kPi / 2.0) * i / kCornerSteps;
        fl_vertex(left + r + r * std::cos(a), top + r + r * std::sin(a));
    }
    for (int i = 1; i <= kCornerSteps; ++i) {
        const double a = (3.0 * kPi / 2.0) + (kPi / 2.0) * i / kCornerSteps;
        fl_vertex(right - r + r * std::cos(a), top + r + r * std::sin(a));
    }
    fl_vertex(right, bottom);
    fl_vertex(centreX, foot);
    fl_vertex(left, bottom);
}

// The image wrapper Fl_Button needs. It paints through the same tracePath, so
// the toolbar button and the table cell can never drift into two shapes.
class BookmarkImage : public Fl_Image {
public:
    BookmarkImage(int size, Fl_Color color)
        : Fl_Image(size, size, 0)
        , m_color(color) {}

    void draw(int X, int Y, int W, int H, int cx = 0, int cy = 0) override {
        (void)cx;
        (void)cy;
        BookmarkIcon::draw(X, Y, W, H, m_color, false);
    }

    Fl_Image* copy(int W, int H) const override {
        (void)W;
        (void)H;
        return new BookmarkImage(w(), m_color);
    }

private:
    Fl_Color m_color;
};

} // namespace

namespace BookmarkIcon {

void draw(int x, int y, int w, int h, Fl_Color color, bool filled) {
    if (w < 5 || h < 5) return;

    const double markWidth = std::max(4.0, std::min<double>(w, h * kAspect));
    const double left = x + (w - markWidth) / 2.0;
    const double right = left + markWidth;
    // The outline is half a pixel inside the box: FLTK centres a 1 px line on
    // the path, so a path on the edge loses its top and left halves.
    const double top = y + 0.5;
    const double bottom = y + h - 0.5;

    fl_color(color);
    fl_line_style(FL_SOLID, 1);
    if (filled) {
        fl_begin_polygon();
        tracePath(left, top, right, bottom);
        fl_end_polygon();
    } else {
        fl_begin_loop();
        tracePath(left, top, right, bottom);
        fl_end_loop();
    }
    fl_line_style(0);
}

Fl_Image* image(int size, Fl_Color color) {
    if (size < 5) return nullptr;
    return new BookmarkImage(size, color);
}

} // namespace BookmarkIcon
