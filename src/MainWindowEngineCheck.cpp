#include "MainWindow.h"

#include <FL/Fl.H>

#include <string>

// The animated "Checking search engines" line. Kept out of MainWindowSearch.cpp
// so that file stays under the source-size limit; it is still one class.

// The spinner frames are U+25D0..U+25D3, in the same geometric-shapes block as
// the bullet the rows use, so a font that draws one draws the others.
void MainWindow::updateEngineCheckStatus() {
    if (!m_engineCheckOwnsStatus) return;
    static const char* frames[] = {"\xE2\x97\x90", "\xE2\x97\x93",
                                   "\xE2\x97\x91", "\xE2\x97\x92"};
    setSearchStatus(std::string("Checking search engines ") +
                    frames[m_engineCheckFrame % 4] + " ...");
    if (m_searchStatus) {
        m_searchStatus->labelcolor(fl_rgb_color(225, 155, 30));
    }
}

void MainWindow::animateEngineCheck() {
    if (m_engineChecksPending <= 0 || !m_engineCheckOwnsStatus) return;
    ++m_engineCheckFrame;
    updateEngineCheckStatus();
}

void MainWindow::stopEngineCheckAnimation() {
    if (!m_engineCheckOwnsStatus) return;
    m_engineCheckOwnsStatus = false;
    setSearchStatus("Type something and press Enter");
    if (m_searchStatus) {
        m_searchStatus->labelcolor(fl_rgb_color(120, 120, 120));
    }
}
