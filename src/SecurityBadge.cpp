#include "SecurityBadge.h"
#include "AssetLoader.h"
#include "SecurityAnalyzer.h"
#include "Format.h" // so an entry reads like the size column

#include <FL/Fl.H>
#include <FL/Fl_RGB_Image.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>

namespace {

bool backgroundIsDark() {
    uchar red = 255, green = 255, blue = 255;
    Fl::get_color(FL_BACKGROUND2_COLOR, red, green, blue);
    return red < 128;
}

// Every content badge and the shield share one 15x15 box. The asset is copied
// into exactly this size, so a landscape film strip and a square disc read as
// the same kind of mark.
constexpr int kContentBadgeBox = 15;
constexpr double kHintedAlpha = 0.55;

// A picture made of white or grey strokes has no colour of its own: max(r,g,b)
// and min(r,g,b) stay close on every visible pixel. A coloured icon such as a
// green archive fill does not. The 5% allowance keeps antialiased edges from
// classifying a coloured picture as ink.
bool isInkArt(const Fl_RGB_Image* rgb) {
    if (!rgb || !rgb->array || rgb->w() <= 0 || rgb->h() <= 0) return false;
    const int d = rgb->d();
    if (d != 3 && d != 4) return false;

    long visible = 0;
    long coloured = 0;
    for (int y = 0; y < rgb->h(); ++y) {
        for (int x = 0; x < rgb->w(); ++x) {
            const size_t i = (static_cast<size_t>(y) * rgb->w() + x) * d;
            if (d == 4 && rgb->array[i + 3] < 16) continue;
            const int r = rgb->array[i];
            const int g = rgb->array[i + 1];
            const int b = rgb->array[i + 2];
            const int high = std::max({r, g, b});
            const int low = std::min({r, g, b});
            if (high - low > 32) ++coloured;
            ++visible;
        }
    }
    return visible > 0 && coloured * 20 < visible;
}

// Applies the theme flip and/or the fade to a copy. Returns nullptr when the
// source cannot be transformed; the caller then uses it as loaded.
Fl_Image* variantCopy(Fl_Image* source, bool invert, double alphaScale) {
    const Fl_RGB_Image* rgb = dynamic_cast<const Fl_RGB_Image*>(source);
    if (!rgb || !rgb->array || rgb->w() <= 0 || rgb->h() <= 0) return nullptr;
    const int d = rgb->d();
    if (d != 3 && d != 4) return nullptr;
    if (alphaScale < 1.0 && d != 4) return nullptr;

    const int w = rgb->w();
    const int h = rgb->h();
    const size_t bytes = static_cast<size_t>(w) * static_cast<size_t>(h) *
                         static_cast<size_t>(d);
    unsigned char* pixels = new unsigned char[bytes];
    for (size_t i = 0; i < bytes; i += static_cast<size_t>(d)) {
        for (int channel = 0; channel < 3; ++channel) {
            const unsigned char value =
                static_cast<unsigned char>(rgb->array[i + channel]);
            pixels[i + channel] =
                invert ? static_cast<unsigned char>(255 - value) : value;
        }
        if (d == 4) {
            const double alpha = static_cast<unsigned char>(rgb->array[i + 3]);
            // lround, not (x + 0.5) cast: the cast truncates towards zero, so
            // the two only agree for the non-negative range an alpha byte has.
            // Naming the rounding keeps it correct if the range ever widens.
            pixels[i + 3] =
                static_cast<unsigned char>(std::lround(alpha * alphaScale));
        }
    }

    Fl_RGB_Image* image = new Fl_RGB_Image(pixels, w, h, d);
    image->alloc_array = 1; // the image frees the buffer it was given
    return image;
}

bool bidiSequenceAt(const std::string& text, std::size_t pos,
                    std::size_t& length) {
    // Bidi controls and line/paragraph separators that can reorder or split a
    // name visually: U+200E/U+200F, U+202A..U+202E, U+2028/U+2029,
    // U+2066..U+2069 and U+061C.
    static const unsigned char sequences[][3] = {
        {0xE2, 0x80, 0x8E}, {0xE2, 0x80, 0x8F}, {0xE2, 0x80, 0xAA},
        {0xE2, 0x80, 0xAB}, {0xE2, 0x80, 0xAC}, {0xE2, 0x80, 0xAD},
        {0xE2, 0x80, 0xAE}, {0xE2, 0x80, 0xA8}, {0xE2, 0x80, 0xA9},
        {0xE2, 0x81, 0xA6}, {0xE2, 0x81, 0xA7}, {0xE2, 0x81, 0xA8},
        {0xE2, 0x81, 0xA9}};
    if (pos + 3 > text.size()) return false;
    for (const auto& sequence : sequences) {
        if (static_cast<unsigned char>(text[pos]) == sequence[0] &&
            static_cast<unsigned char>(text[pos + 1]) == sequence[1] &&
            static_cast<unsigned char>(text[pos + 2]) == sequence[2]) {
            length = 3;
            return true;
        }
    }
    if (pos + 2 <= text.size() &&
        static_cast<unsigned char>(text[pos]) == 0xD8 &&
        static_cast<unsigned char>(text[pos + 1]) == 0x9C) {
        length = 2;
        return true;
    }
    return false;
}

} // namespace

Fl_Color SecurityBadge::riskColor(RiskLevel level) {
    return riskColor(level, backgroundIsDark());
}

bool SecurityBadge::darkBackground() {
    return backgroundIsDark();
}

Fl_Color SecurityBadge::riskColor(RiskLevel level, bool darkMode) {
    switch (level) {
        case RiskLevel::Low:
            return darkMode ? fl_rgb_color(135, 155, 165)
                            : fl_rgb_color(90, 110, 120);
        case RiskLevel::Medium:
            return darkMode ? fl_rgb_color(235, 175, 65)
                            : fl_rgb_color(190, 130, 20);
        case RiskLevel::High:
            return darkMode ? fl_rgb_color(245, 115, 70)
                            : fl_rgb_color(210, 80, 40);
        case RiskLevel::Critical:
            return darkMode ? fl_rgb_color(245, 75, 85)
                            : fl_rgb_color(180, 30, 40);
        case RiskLevel::Unknown:
        default:
            return darkMode ? fl_rgb_color(150, 150, 150)
                            : fl_rgb_color(120, 120, 120);
    }
}

Fl_Color SecurityBadge::outlineColor(bool darkMode) {
    return darkMode ? fl_rgb_color(245, 245, 245) : fl_rgb_color(35, 35, 35);
}

std::string SecurityBadge::riskLabel(RiskLevel level) {
    switch (level) {
        case RiskLevel::Low:
            return "Low risk";
        case RiskLevel::Medium:
            return "Medium risk";
        case RiskLevel::High:
            return "High risk";
        case RiskLevel::Critical:
            return "Critical risk";
        case RiskLevel::Unknown:
        default:
            return "Unknown";
    }
}

bool SecurityBadge::hasWarning(RiskLevel level) {
    return level == RiskLevel::High || level == RiskLevel::Critical;
}

std::string SecurityBadge::displayText(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char byte = static_cast<unsigned char>(text[i]);
        if (byte < 0x20 || byte == 0x7f) {
            out.push_back('?');
            ++i;
            continue;
        }
        std::size_t length = 0;
        if (bidiSequenceAt(text, i, length)) {
            out.push_back('?');
            i += length;
            continue;
        }
        out.push_back(text[i]);
        ++i;
    }
    return out;
}

std::string SecurityBadge::archiveEntryLine(const SecurityFile& file) {
    std::string line =
        "- " + displayText(file.path) + "  (" + Format::bytes(file.size) + ")";

    // The same tags the torrent tables show, capped at two so a hostile name
    // carrying every marker cannot push the size off the row.
    const std::vector<std::string> tags = SecurityAnalyzer::tagsForFile(file);
    if (!tags.empty()) {
        line += "  [";
        for (std::size_t i = 0; i < tags.size() && i < 2; ++i) {
            if (i) line += ", ";
            line += tags[i];
        }
        line += "]";
    }
    return line;
}

void SecurityBadge::drawShield(int x, int y, int w, int h, RiskLevel level) {
    if (w < 4 || h < 4) return;

    const bool dark = backgroundIsDark();
    const Fl_Color fill = riskColor(level, dark);
    const Fl_Color outline = outlineColor(dark);

    const double left = x + 1.0;
    const double right = x + w - 1.0;
    const double top = y + 1.0;
    const double upper = y + h * 0.28;
    const double middle = y + h * 0.56;
    const double bottom = y + h - 1.0;
    const double centre = x + w / 2.0;

    fl_color(fill);
    fl_begin_polygon();
    fl_vertex(centre, top);
    fl_vertex(right, upper);
    fl_vertex(right, middle);
    fl_vertex(centre, bottom);
    fl_vertex(left, middle);
    fl_vertex(left, upper);
    fl_end_polygon();

    fl_color(outline);
    fl_begin_loop();
    fl_vertex(centre, top);
    fl_vertex(right, upper);
    fl_vertex(right, middle);
    fl_vertex(centre, bottom);
    fl_vertex(left, middle);
    fl_vertex(left, upper);
    fl_end_loop();

    if (level == RiskLevel::Unknown || level == RiskLevel::High ||
        level == RiskLevel::Critical) {
        fl_color(FL_WHITE);
        fl_font(FL_HELVETICA_BOLD, std::max(8, h / 2));
        const char* glyph = level == RiskLevel::Unknown ? "?" : "!";
        fl_draw(glyph, x, y, w, h, FL_ALIGN_CENTER);
    }
}

const char* SecurityBadge::contentBadgeAsset(ContentBadge badge) {
    switch (badge) {
        case ContentBadge::Archive:
            return "compressed.png";
        case ContentBadge::Encrypted:
            return "encrypted.png";
        case ContentBadge::DiscImage:
            return "iso.png";
        case ContentBadge::Video:
            return "video.png";
        case ContentBadge::NativeExecutable:
            return "executable.png";
        case ContentBadge::Count:
        default:
            return nullptr;
    }
}

std::vector<ContentBadge>
SecurityBadge::contentBadgesFor(const SecurityFile& file) {
    std::vector<ContentBadge> badges;
    if (SecurityAnalyzer::isArchivePath(file.path)) {
        badges.push_back(ContentBadge::Archive);
    }
    // Only an archive index knows this; a torrent's file list does not.
    if (file.encrypted) badges.push_back(ContentBadge::Encrypted);
    if (SecurityAnalyzer::isDiscImagePath(file.path)) {
        badges.push_back(ContentBadge::DiscImage);
    }
    if (SecurityAnalyzer::isVideoPath(file.path)) {
        badges.push_back(ContentBadge::Video);
    }
    if (SecurityAnalyzer::isNativeExecutablePath(file.path)) {
        badges.push_back(ContentBadge::NativeExecutable);
    }
    return badges;
}

Fl_Image* SecurityBadge::loadContentBadge(ContentBadge badge, bool darkMode,
                                          bool hinted) {
    const char* asset = contentBadgeAsset(badge);
    if (!asset) return nullptr;

    std::unique_ptr<Fl_Image> loaded(
        AssetLoader::load(asset, kContentBadgeBox));
    if (!loaded) return nullptr; // no asset: no badge, never a blank square

    // Ink art needs its strokes flipped on a light row; a coloured icon is
    // drawn as designed on both backgrounds.
    const Fl_RGB_Image* rgb = dynamic_cast<const Fl_RGB_Image*>(loaded.get());
    const bool invert = !darkMode && isInkArt(rgb);
    Fl_Image* adapted =
        variantCopy(loaded.get(), invert, hinted ? kHintedAlpha : 1.0);
    if (!adapted) return loaded.release();
    return adapted;
}

SecurityShieldBox::SecurityShieldBox(int x, int y, int w, int h,
                                     const char* label)
    : Fl_Box(x, y, w, h, label) {
    box(FL_NO_BOX);
    align(FL_ALIGN_CENTER);
}

void SecurityShieldBox::setRisk(RiskLevel level, const std::string& tooltip) {
    m_level = level;
    if (tooltip.empty()) {
        this->tooltip(nullptr);
    } else {
        copy_tooltip(tooltip.c_str());
    }
    redraw();
}

void SecurityShieldBox::draw() {
    SecurityBadge::drawShield(x() + 1, y() + 1, w() - 2, h() - 2, m_level);
}

int SecurityShieldBox::handle(int event) {
    if (!m_onClick) return Fl_Box::handle(event);

    switch (event) {
        case FL_PUSH:
            // Claimed so the click does not fall through to the label beside
            // the shield, which would look like the whole row reacted.
            return 1;
        case FL_RELEASE:
            if (Fl::event_inside(this)) {
                m_onClick();
                return 1;
            }
            return 0;
        case FL_ENTER:
            if (window()) window()->cursor(FL_CURSOR_HAND);
            return 1;
        case FL_LEAVE:
            if (window()) window()->cursor(FL_CURSOR_DEFAULT);
            return 1;
        default:
            break;
    }
    return Fl_Box::handle(event);
}
