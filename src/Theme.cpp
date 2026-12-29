#include "Theme.h"

#include <FL/Fl.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace {

// A 4 px corner reads as a softened edge on a 26 px control and disappears on a
// 12 px one instead of turning it into a pill. Panels get a corner of their own
// so a framed box is not mistaken for a button.
constexpr int kControlCorner = 4;
constexpr int kPanelCorner = 6;

// How far a control is lifted from the window behind it. Small on purpose: the
// dark scheme reads the difference, a stronger tone looks like the old bevel.
constexpr double kSurfaceLift = 0.06;
constexpr double kPressedShade = 0.10;

bool fontsInstalled = false;

Fl_Color blend(Fl_Color from, Fl_Color to, double amount) {
    uchar fr = 0, fg = 0, fb = 0, tr = 0, tg = 0, tb = 0;
    Fl::get_color(from, fr, fg, fb);
    Fl::get_color(to, tr, tg, tb);
    const auto mix = [amount](int a, int b) {
        return static_cast<uchar>(
            std::lround(static_cast<double>(a) +
                        (static_cast<double>(b) - a) * amount));
    };
    return fl_rgb_color(mix(fr, tr), mix(fg, tg), mix(fb, tb));
}

// A rounded rectangle can only be as round as its shorter side allows; a
// checkbox indicator or a scrollbar trough would otherwise ask for a corner
// larger than the shape itself.
int cornerFor(int w, int h, int wanted) {
    const int most = std::min(w, h) / 2 - 1;
    if (most < 0) return 0;
    return wanted < most ? wanted : most;
}

// The 1 px outline every surface carries: darker than the fill on a light
// scheme, lighter on a dark one. Deriving it from the fill rather than naming
// a grey is what lets a coloured button (Cancel, the network-limit toggle) keep
// an edge that belongs to it.
Fl_Color edgeFor(Fl_Color fill) {
    return Theme::backgroundIsDark() ? blend(fill, FL_WHITE, 0.18)
                                     : blend(fill, FL_BLACK, 0.22);
}

void paintRounded(int x, int y, int w, int h, Fl_Color fill, int corner) {
    const int r = cornerFor(w, h, corner);
    fl_color(fill);
    fl_rounded_rectf(x, y, w, h, r);
    fl_color(edgeFor(fill));
    fl_rounded_rect(x, y, w - 1, h - 1, r);
}

// FL_UP_BOX: buttons, choices, the idle toolbar and any panel that is meant to
// sit on top of the window. A dark scheme lifts it slightly so a button is not
// the same black as the window behind it.
void drawRaised(int x, int y, int w, int h, Fl_Color c) {
    if (w <= 0 || h <= 0) return;
    const Fl_Color fill =
        Theme::backgroundIsDark() ? blend(c, FL_WHITE, kSurfaceLift) : c;
    paintRounded(x, y, w, h, fill, kControlCorner);
}

// FL_DOWN_BOX: text fields, list frames and a button while it is pressed. It
// is a shade darker than the raised controls instead of being lifted, so a
// field reads as a hole and a press reads as a press.
void drawSunken(int x, int y, int w, int h, Fl_Color c) {
    if (w <= 0 || h <= 0) return;
    const Fl_Color fill = blend(c, FL_BLACK, kPressedShade);
    paintRounded(x, y, w, h, fill, kControlCorner);
}

void drawPanel(int x, int y, int w, int h, Fl_Color c) {
    if (w <= 0 || h <= 0) return;
    paintRounded(x, y, w, h, c, kPanelCorner);
}

// A face's name as FLTK reports it, with the style suffix removed. FLTK's
// Windows driver names the bold face "Segoe UI bold" (and its attributes say
// FL_BOLD too), while X11 reports the plain family and leaves the style to the
// attributes, so the suffix is what has to be stripped before comparing. The
// order matters: "bold italic" ends with neither of the shorter suffixes on its
// own, and stripping "bold" first would leave a trailing " italic".
std::string familyOf(const char* name) {
    std::string base(name ? name : "");
    for (const char* suffix : {" bold italic", " bold", " italic"}) {
        const std::size_t length = std::strlen(suffix);
        if (base.size() > length &&
            base.compare(base.size() - length, length, suffix) == 0) {
            base.erase(base.size() - length);
            break;
        }
    }
    return base;
}

// Adopts one family for all four Helvetica slots, so bold and italic labels do
// not fall back to a different face and give the window two typefaces.
bool adoptFamily(const char* family, Fl_Font faces) {
    Fl_Font normal = -1;
    Fl_Font bold = -1;
    Fl_Font italic = -1;
    Fl_Font boldItalic = -1;

    // The table's first entries are FLTK's own faces; the enumerated ones start
    // at FL_FREE_FONT.
    for (Fl_Font face = FL_FREE_FONT; face < faces; ++face) {
        int attributes = 0;
        const char* name = Fl::get_font_name(face, &attributes);
        if (familyOf(name) != family) continue;
        switch (attributes) {
            case 0:
                if (normal < 0) normal = face;
                break;
            case FL_BOLD:
                if (bold < 0) bold = face;
                break;
            case FL_ITALIC:
                if (italic < 0) italic = face;
                break;
            case FL_BOLD | FL_ITALIC:
                if (boldItalic < 0) boldItalic = face;
                break;
            default:
                break;
        }
    }

    if (normal < 0) return false;
    Fl::set_font(FL_HELVETICA, normal);
    if (bold >= 0) Fl::set_font(FL_HELVETICA_BOLD, bold);
    if (italic >= 0) Fl::set_font(FL_HELVETICA_ITALIC, italic);
    if (boldItalic >= 0) {
        Fl::set_font(FL_HELVETICA_BOLD_ITALIC, boldItalic);
    }
    return true;
}

} // namespace

namespace Theme {

bool backgroundIsDark() {
    uchar red = 255, green = 255, blue = 255;
    Fl::get_color(FL_BACKGROUND2_COLOR, red, green, blue);
    return red < 128;
}

void installFonts() {
    if (fontsInstalled) return;
    fontsInstalled = true;

    // Asked first inside the executable's own platform: a family that ships
    // with the system is the one the user's other windows already use.
#ifdef _WIN32
    const char* const candidates[] = {"Segoe UI"};
#else
    const char* const candidates[] = {"Noto Sans", "Cantarell", "Ubuntu",
                                      "DejaVu Sans"};
#endif

    const Fl_Font faces = Fl::set_fonts();
    for (const char* family : candidates) {
        if (adoptFamily(family, faces)) return;
    }
}

void apply(bool dark) {
    if (dark) {
        // Near-black rather than pure black: a #000 window against #1e1e1e
        // panels is what made the old scheme read as harsh.
        Fl::background(32, 32, 34);
        Fl::background2(24, 24, 26);
        Fl::foreground(232, 232, 232);

        Fl::set_color(FL_SELECTION_COLOR, 14, 99, 156);

        // The 3D greys the toolkit's remaining boxes still use. Without them a
        // standard frame keeps its light edges and glows against the dark
        // background.
        Fl::set_color(FL_GRAY0, 70, 70, 70);
        Fl::set_color(FL_DARK3, 40, 40, 40);
        Fl::set_color(FL_LIGHT3, 100, 100, 100);
    } else {
        Fl::background(244, 244, 246);
        Fl::background2(255, 255, 255);
        Fl::foreground(26, 26, 26);

        Fl::set_color(FL_SELECTION_COLOR, 0, 102, 190);

        // Restored, not left alone: the old code only wrote these in the dark
        // branch, so a flip back to light kept the dark shadows.
        Fl::set_color(FL_GRAY0, 180, 180, 180);
        Fl::set_color(FL_DARK3, 199, 199, 199);
        Fl::set_color(FL_LIGHT3, 250, 250, 250);
    }

    // The insets are the toolkit's own for these two boxes, so the layout of
    // every existing widget is unchanged; only how the box is painted differs.
    Fl::set_boxtype(FL_UP_BOX, drawRaised, 2, 2, 4, 4);
    Fl::set_boxtype(FL_DOWN_BOX, drawSunken, 2, 2, 4, 4);
    // The framed panel the security summary sits in, and the page area
    // Fl_Tabs paints: one outline instead of the toolkit's engraved ridge.
    Fl::set_boxtype(FL_THIN_DOWN_BOX, drawPanel, 1, 1, 2, 2);
}

} // namespace Theme
