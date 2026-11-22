#ifndef SECURITYBADGE_H
#define SECURITYBADGE_H

#include "SecurityTypes.h"

#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Image.H>

#include <functional>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief Drawing and display text for the security shield.
 *
 * The badge owns the parts that are easy to get wrong in every widget: the
 * risk palette, the shield shape, and the text sanitising that keeps an
 * attacker-controlled file name from reordering or breaking a row. Widgets
 * only decide where the shield goes.
 *
 * There is deliberately no green "safe" state. Low risk is a neutral slate;
 * the report itself says "no known indicators", never "safe".
 */
class SecurityBadge {
public:
    static Fl_Color riskColor(RiskLevel level);
    static Fl_Color riskColor(RiskLevel level, bool darkMode);
    static Fl_Color outlineColor(bool darkMode);
    // True when the current FLTK background is dark. Drawing and asset
    // inversion both need the same answer.
    static bool darkBackground();

    // "Unknown", "Low risk", "Medium risk", "High risk", "Critical risk".
    static std::string riskLabel(RiskLevel level);

    // True only for High and Critical: the levels that deserve a confirmation.
    static bool hasWarning(RiskLevel level);

    // Replaces ASCII control characters and bidi controls with '?'. Everything
    // else, including valid UTF-8, is left byte-for-byte intact.
    static std::string displayText(const std::string& text);

    // One line for a file listed inside an archive the user just indexed, so
    // the search row and the Details panel cannot word it differently:
    // "- docs/readme.txt  (1.2 KB)  [ENCRYPTED]".
    // The name is sanitised, the size is formatted exactly like the tables
    // format theirs, and at most two tags are appended.
    static std::string archiveEntryLine(const SecurityFile& file);

    // Draws a shield into the given rectangle. Used by the tables directly and
    // by SecurityShieldBox.
    static void drawShield(int x, int y, int w, int h, RiskLevel level);

    // The content icons one file earns, in the product's order. The same
    // predicate answers for a search row's torrent and for an Add Torrent row.
    static std::vector<ContentBadge> contentBadgesFor(const SecurityFile& file);

    // The PNG behind a badge, and a copy adapted to the current theme. The
    // caller owns the returned image. Neutral ink art is flipped on a light
    // background; a coloured icon is left as designed. 'hinted' fades the
    // picture for a title-only badge.
    static const char* contentBadgeAsset(ContentBadge badge);
    static Fl_Image* loadContentBadge(ContentBadge badge, bool darkMode,
                                      bool hinted);

private:
    SecurityBadge() = delete;
};

/**
 * @brief A small shield widget for dialogs.
 *
 * It has no label of its own; callers put the summary next to it. setRisk()
 * also updates the tooltip, so hovering the shield explains the level.
 */
class SecurityShieldBox : public Fl_Box {
public:
    SecurityShieldBox(int x, int y, int w, int h, const char* label = nullptr);

    void setRisk(RiskLevel level, const std::string& tooltip = {});
    RiskLevel risk() const { return m_level; }

    // The shield is the only control that starts a reputation lookup. Without
    // a handler it stays a plain badge and ignores clicks, so a surface that
    // has nowhere to show an answer cannot start a request by accident.
    void onClick(std::function<void()> handler) {
        m_onClick = std::move(handler);
    }

    void draw() override;
    int handle(int event) override;

private:
    RiskLevel m_level = RiskLevel::Unknown;
    std::function<void()> m_onClick;
};

#endif // SECURITYBADGE_H
