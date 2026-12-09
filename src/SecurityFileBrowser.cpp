#include "SecurityFileBrowser.h"
#include "SecurityAnalyzer.h"
#include "SecurityBadge.h"

#include <FL/fl_draw.H>

#include <algorithm>
#include <cstring>
#include <utility>

namespace {

// The same slot the search rows use. The asset is squared to it by the loader.
constexpr int kBadgeBox = 15;
constexpr int kBadgeGap = 3;

} // namespace

SecurityFileBrowser::SecurityFileBrowser(int x, int y, int w, int h,
                                         const char* label)
    : Fl_Check_Browser(x, y, w, h, label) {}

SecurityFileBrowser::~SecurityFileBrowser() {
    for (Fl_Image*& image : m_badgeImages) {
        delete image;
        image = nullptr;
    }
}

int SecurityFileBrowser::addFile(const std::string& label,
                                 const SecurityFile& file,
                                 const FileAssessment& assessment,
                                 bool checked) {
    RowStyle style;
    style.runnable = SecurityAnalyzer::isRunnable(file);
    // An executable is the row that has to read as maximum risk, whatever the
    // metadata severity says. A warning finding (double extension, traversal)
    // keeps its own colour.
    style.level =
        style.runnable ? RiskLevel::Critical : assessment.level;
    style.badges = SecurityBadge::contentBadgesFor(file);
    const int line = add(label.c_str(), checked ? 1 : 0);
    if (line > 0) {
        // The browser owns this text buffer and keeps it until the row is
        // removed, so its pointer is a stable key: no copy of the label.
        m_styles[text(line)] = std::move(style);
    }
    return line;
}

void SecurityFileBrowser::clearRows() {
    // The keys are text buffers owned by the browser; drop them before the
    // items are deleted.
    m_styles.clear();
    clear();
}

RiskLevel SecurityFileBrowser::rowRisk(int item) const {
    const char* key = item > 0 ? text(item) : nullptr;
    if (!key) return RiskLevel::Unknown;
    const auto found = m_styles.find(key);
    return found == m_styles.end() ? RiskLevel::Unknown : found->second.level;
}

std::vector<ContentBadge> SecurityFileBrowser::rowBadges(int item) const {
    const char* key = item > 0 ? text(item) : nullptr;
    if (!key) return {};
    const auto found = m_styles.find(key);
    return found == m_styles.end() ? std::vector<ContentBadge>()
                                   : found->second.badges;
}

const SecurityFileBrowser::RowStyle*
SecurityFileBrowser::styleFor(const void* item) const {
    if (!item) return nullptr;
    const auto* row = static_cast<const cb_item*>(item);
    if (!row->text) return nullptr;
    const auto found = m_styles.find(row->text);
    return found == m_styles.end() ? nullptr : &found->second;
}

void SecurityFileBrowser::ensureBadgeImages() const {
    const bool dark = SecurityBadge::darkBackground();
    if (m_badgeLoaded && dark == m_badgeDark) return;

    for (Fl_Image*& image : m_badgeImages) {
        delete image;
        image = nullptr;
    }
    for (int i = 0; i < static_cast<int>(ContentBadge::Count); ++i) {
        m_badgeImages[i] = SecurityBadge::loadContentBadge(
            static_cast<ContentBadge>(i), dark, false);
    }
    m_badgeDark = dark;
    m_badgeLoaded = true;
}

int SecurityFileBrowser::item_height(void*) const {
    // The rows have to be at least as tall as a badge, or a 15 px icon would
    // be clipped by (or bleed into) the line above. Fl_Check_Browser's own
    // answer is textsize() + 2; it is private in FLTK 1.3, so the rule is
    // written here instead of calling it.
    return std::max(textsize() + 2, kBadgeBox + 2);
}

int SecurityFileBrowser::item_width(void* item) const {
    // Same arithmetic Fl_Check_Browser uses (text width plus the checkbox and
    // its margins), plus the badges this subclass draws. Written here for the
    // same reason as item_height().
    const auto* row = static_cast<const Fl_Check_Browser::cb_item*>(item);
    const char* text = row && row->text ? row->text : "";
    const int checkSize = textsize() - 2;
    fl_font(textfont(), textsize());
    int width = static_cast<int>(fl_width(text)) + checkSize + 8;
    if (const RowStyle* style = styleFor(item)) {
        width += static_cast<int>(style->badges.size()) *
                 (kBadgeBox + kBadgeGap);
    }
    return width;
}

void SecurityFileBrowser::item_draw(void* item, int x, int y, int,
                                    int h) const {
    const auto* row = static_cast<const Fl_Check_Browser::cb_item*>(item);
    const char* text = row && row->text ? row->text : "";
    const RowStyle* style = styleFor(item);

    const int size = textsize();
    const int box = size - 2;
    const int left = x + 2;

    // The checkbox, drawn exactly as Fl_Check_Browser draws it: this subclass
    // changes the colour and adds the badges, not the control.
    int cy = y + (size + 1 - box) / 2;
    fl_color(active_r() ? FL_FOREGROUND_COLOR
                        : fl_inactive(FL_FOREGROUND_COLOR));
    fl_loop(left, cy, left, cy + box, left + box, cy + box, left + box, cy);
    if (row && row->checked) {
        int tx = left + 3;
        int tw = box - 4;
        int d1 = tw / 3;
        int d2 = tw - d1;
        int ty = cy + (box + d2) / 2 - d1 - 2;
        for (int n = 0; n < 3; n++, ty++) {
            fl_line(tx, ty, tx + d1, ty + d1);
            fl_line(tx + d1, ty + d1, tx + tw - 1, ty + d1 - d2 + 1);
        }
    }

    // Risk colour: high and critical rows are the ones that must be read
    // before the checkbox, and an executable is deliberately drawn at the
    // maximum level. Low and medium files keep the normal list colour; their
    // content badge already says what they are.
    Fl_Color colour = active_r() ? textcolor() : fl_inactive(textcolor());
    if (style && (style->runnable ||
                  SecurityBadge::hasWarning(style->level))) {
        colour = SecurityBadge::riskColor(style->level);
        if (!active_r()) colour = fl_inactive(colour);
    }
    if (row && row->selected) colour = fl_contrast(colour, selection_color());

    int textX = left + box + 8;
    if (style && !style->badges.empty()) {
        ensureBadgeImages();
        int badgeX = left + box + 6;
        for (ContentBadge badge : style->badges) {
            const int index = static_cast<int>(badge);
            if (index < 0 || index >= static_cast<int>(ContentBadge::Count)) {
                continue;
            }
            Fl_Image* image = m_badgeImages[index];
            if (!image) continue;
            image->draw(badgeX, y + (h - image->h()) / 2);
            badgeX += image->w() + kBadgeGap;
        }
        if (badgeX > left + box + 6) textX = badgeX + 2;
    }

    fl_font(textfont(), size);
    fl_color(colour);
    fl_draw(text, textX, y + size - 1);
}
