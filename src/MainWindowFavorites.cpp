#include "MainWindow.h"

#include "Favorites.h"

#include <FL/Fl.H>

#include <mutex>
#include <string>
#include <utility>
#include <vector>

// The Favorites view of the search table: flagging a result keeps its full
// magnet in config/favorites.txt, and the Favorites button swaps the table
// between search results and the saved list.

void MainWindow::updateFavoritesButton() {
    if (!m_btnFavorites) return;
    if (m_showingFavorites) {
        m_btnFavorites->copy_label("Back");
    } else {
        const std::size_t count = m_favorites.size();
        const std::string label =
            count > 0 ? "Favorites (" + std::to_string(count) + ")"
                      : std::string("Favorites");
        m_btnFavorites->copy_label(label.c_str());
    }
    m_btnFavorites->redraw();
}

void MainWindow::refreshFavoritesView() {
    if (!m_searchResults) return;
    std::vector<SearchResult> rows;
    rows.reserve(m_favorites.size());
    for (const FavoriteEntry& entry : m_favorites.entries()) {
        SearchResult row;
        row.name = entry.name.empty() ? entry.magnet : entry.name;
        row.magnet = entry.magnet;
        row.size = entry.size;
        row.seeders = entry.seeders;
        row.leechers = entry.leechers;
        row.source = entry.source.empty() ? "Favorites" : entry.source;
        rows.push_back(std::move(row));
    }
    m_searchResults->setResults(rows);
    updateFavoritesButton();
    if (m_searching) return;
    if (rows.empty()) {
        setSearchStatus(
            "No favorites yet: click the bookmark column in a search result "
            "to keep its magnet.");
    } else {
        setSearchStatus(
            std::to_string(rows.size()) +
            (rows.size() == 1 ? " favorite" : " favorites") +
            " kept by magnet link - double-click one to add it again");
    }
}

void MainWindow::onFavoritesChanged() {
    updateFavoritesButton();
    if (m_showingFavorites) {
        refreshFavoritesView();
    } else if (!m_searching && m_searchStatus) {
        const std::size_t count = m_favorites.size();
        const std::string text = m_favorites.empty()
                                     ? "Favorites cleared"
                                     : "Favorites: " + std::to_string(count) +
                                           " kept by magnet link";
        setSearchStatus(text);
    }
}

void MainWindow::toggleFavoritesView() {
    if (!m_searchResults) return;
    if (!m_showingFavorites) {
        // Showing the favorites list replaces whatever the table held: stop a
        // running search and leave selection mode first so no late batch or
        // checked row can land in the list.
        if (m_searching) {
            m_searchCancelled = true;
            m_searching = false;
            ++m_searchGeneration;
            {
                std::lock_guard<std::mutex> lock(m_searchMutex);
                m_pendingEvents.clear();
            }
            m_engineStates.clear();
            if (m_btnSearchCancel) m_btnSearchCancel->hide();
            if (m_btnSearchGo) m_btnSearchGo->activate();
        }
        if (m_searchResults->isSelectionMode()) {
            m_searchResults->exitSelectionMode();
        }
        // Pick up edits made to the file while the app was open.
        std::string error;
        (void)m_favorites.load(&error);
        m_showingFavorites = true;
        refreshFavoritesView();
    } else {
        m_showingFavorites = false;
        m_searchResults->clear();
        updateFavoritesButton();
        setSearchStatus("Type something and press Enter");
    }
}

void MainWindow::onFavoritesButton(Fl_Widget*, void* data) {
    auto* win = static_cast<MainWindow*>(data);
    if (win) win->toggleFavoritesView();
}
