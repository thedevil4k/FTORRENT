#include "SearchResultsWidget.h"

#include "SecurityBadge.h"
#include "ReputationService.h"
#include "SecurityAnalyzer.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

void SearchResultsWidget::clearBadgeIcons() {
    for (BadgeArt& art : m_badgeArt) {
        delete art.confirmed;
        art.confirmed = nullptr;
        delete art.hint;
        art.hint = nullptr;
    }
}

Fl_Image* SearchResultsWidget::badgeIcon(ContentBadge badge, bool hinted) {
    const int index = static_cast<int>(badge);
    if (index < 0 || index >= static_cast<int>(ContentBadge::Count)) {
        return nullptr;
    }
    BadgeArt& art = m_badgeArt[index];
    Fl_Image*& cached = hinted ? art.hint : art.confirmed;
    if (cached) return cached;
    // The badge's asset, theme flip and hint fade live in SecurityBadge: the
    // Add Torrent file rows draw the same pictures and must not grow a second
    // copy of those rules.
    cached = SecurityBadge::loadContentBadge(badge, m_darkMode, hinted);
    return cached;
}

const SecurityReport& SearchResultsWidget::reportForRow(int row) {
    static const SecurityReport unknown = [] {
        SecurityReport report;
        report.summary = "No file list available. Metadata risk is unknown.";
        return report;
    }();

    const SearchResult* r = getResultAt(row);
    if (!r) return unknown;

    const std::string key = cacheKey(*r);
    auto cached = m_reports.find(key);
    if (cached != m_reports.end()) return cached->second;

    const FileListService::Entry rf = filesForRow(row);
    if (rf.state != FileListState::Loaded) return unknown;

    // The title is part of the analysis: a release can name an activation tool
    // that no file name repeats.
    auto inserted =
        m_reports.emplace(key, SecurityAnalyzer::analyze(rf.files, r->name));
    return inserted.first->second;
}

bool SearchResultsWidget::shieldHit(int row, int x, int y) {
    if (row < 0 || row >= rows()) return false;
    int cellX = 0, cellY = 0, cellW = 0, cellH = 0;
    if (!find_cell(CONTEXT_CELL, row, COL_NAME, cellX, cellY, cellW, cellH)) {
        return false;
    }
    (void)cellW;
    (void)cellH;
    // Same 15 px box the shield is drawn in, in the top slice of the row.
    return x >= cellX + 5 && x <= cellX + 5 + SHIELD_BOX && y >= cellY &&
           y <= cellY + SHIELD_BOX + 4;
}

void SearchResultsWidget::onShieldClicked(int row) {
    const SearchResult* result = getResultAt(row);
    if (!result) return;

    const std::string key = cacheKey(*result);
    const FileListService::Entry entry = filesForRow(row);
    if (entry.state != FileListState::Loaded || entry.files.empty()) {
        // No hashes yet. The click is the request for them: fetch the list and
        // run the lookup the moment it lands. This is still one user action,
        // not a background query.
        m_reputationPending[key] = true;
        requestFiles(row);
        redraw();
        return;
    }
    startReputationLookup(key, entry.files);
}

void SearchResultsWidget::startReputationLookup(
    const std::string& key, const std::vector<TorrentFileEntry>& files) {
    const ReputationTarget target = findReputationTarget(files);

    if (!target.found()) {
        m_reputation[key] = ReputationService::noHashResult();
        forEachRow([&](int row, const SearchResult& r) {
            if (cacheKey(r) == key) updateRowHeight(row);
        });
        redraw();
        return;
    }

    ReputationService& service = sharedReputationService();
    std::shared_ptr<bool> alive = m_alive;
    SearchResultsWidget* self = this;
    const ReputationService::Start start = service.request(
        target.sha256, [self, alive, key](const ReputationResult& answer) {
            if (!alive || !*alive) return;
            self->m_reputation[key] = answer;
            self->forEachRow([&](int row, const SearchResult& r) {
                if (SearchResultsWidget::cacheKey(r) == key) {
                    self->updateRowHeight(row);
                }
            });
            self->redraw();
        });

    switch (start) {
        case ReputationService::Start::Started:
        case ReputationService::Start::AlreadyRunning: {
            ReputationResult querying;
            querying.state = ReputationState::Querying;
            querying.sha256 = target.sha256;
            m_reputation[key] = querying;
            break;
        }
        case ReputationService::Start::Cached:
            m_reputation[key] = service.find(target.sha256);
            break;
        case ReputationService::Start::Rejected: {
            ReputationResult rejected;
            rejected.state = ReputationState::Error;
            rejected.sha256 = target.sha256;
            rejected.message = "Too many reputation checks are running. Try "
                               "again in a moment.";
            m_reputation[key] = rejected;
            break;
        }
    }

    forEachRow([&](int row, const SearchResult& r) {
        if (cacheKey(r) == key) updateRowHeight(row);
    });
    redraw();
}
