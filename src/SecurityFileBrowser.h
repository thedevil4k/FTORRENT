#ifndef SECURITYFILEBROWSER_H
#define SECURITYFILEBROWSER_H

#include "SecurityTypes.h"

#include <FL/Fl_Check_Browser.H>
#include <FL/Fl_Image.H>

#include <string>
#include <unordered_map>
#include <vector>

/**
 * @brief The Add Torrent file list, with the security answer on every row.
 *
 * Fl_Check_Browser draws every line in one colour. This subclass keeps the
 * checkbox behaviour and draws each row with its own text colour and its own
 * content icons: a runnable file is drawn at maximum risk and an archive, disc
 * image, video or native binary carries the same 15 px badge the search rows
 * use. The rows come from the torrent the user opened, whatever the route:
 * Browse, a magnet, drag and drop or a search result.
 */
class SecurityFileBrowser : public Fl_Check_Browser {
public:
    SecurityFileBrowser(int x, int y, int w, int h,
                        const char* label = nullptr);
    ~SecurityFileBrowser() override;

    // Adds one file and the style derived from its metadata. The assessment is
    // the one the caller already computed for the label, so a row is analyzed
    // once rather than three times. The style is keyed by the browser's own
    // item pointer, not by a copy of the label text.
    int addFile(const std::string& label, const SecurityFile& file,
                const FileAssessment& assessment, bool checked);

    // clear() plus the row styles. Use this instead of clear().
    void clearRows();

    // Row answers, 1-based like the browser itself. Used by the tests and by
    // nothing that draws.
    RiskLevel rowRisk(int item) const;
    std::vector<ContentBadge> rowBadges(int item) const;

protected:
    void item_draw(void* item, int x, int y, int w, int h) const override;
    int item_width(void* item) const override;
    int item_height(void* item) const override;

private:
    struct RowStyle {
        RiskLevel level = RiskLevel::Unknown;
        bool runnable = false;
        std::vector<ContentBadge> badges;
    };

    const RowStyle* styleFor(const void* item) const;
    void ensureBadgeImages() const;

    std::unordered_map<const void*, RowStyle> m_styles;
    mutable Fl_Image* m_badgeImages[static_cast<int>(ContentBadge::Count)]{};
    mutable bool m_badgeDark = false;
    mutable bool m_badgeLoaded = false;
};

#endif // SECURITYFILEBROWSER_H
