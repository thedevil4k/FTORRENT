#include "PreferencesDialog.h"
#include "QueuePolicy.h"
#include "SettingsManager.h"

#include <FL/fl_ask.H>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <string>

namespace {

// A queue field is an integer; an empty or malformed field is not the same as
// "0 = no limit". Returns -1 for anything that is not a complete non-negative
// integer, which validateQueueSettings() reports as out of range.
int readQueueField(const Fl_Int_Input* input) {
    if (!input || !input->value() || input->value()[0] == '\0') return -1;
    errno = 0;
    char* end = nullptr;
    const long value = std::strtol(input->value(), &end, 10);
    if (errno != 0 || end == input->value() || *end != '\0' || value < 0 ||
        value > INT_MAX) {
        return -1;
    }
    return static_cast<int>(value);
}

} // namespace

// The Queue tab of Preferences. It lives apart from PreferencesDialog.cpp so
// that file stays under the source-size limit, while the tab is still built by
// the same class and uses the same settings.

void PreferencesDialog::createQueueTab() {
    m_queueTab = new Fl_Group(10, 35, 580, 475, "Queue");
    m_queueTab->hide();
    m_queueTab->begin();

    Fl_Box* activeHeader = new Fl_Box(20, 50, 400, 25, "Active torrents");
    activeHeader->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    activeHeader->labelfont(FL_BOLD);

    auto label = [](int y, const char* text) {
        Fl_Box* box = new Fl_Box(20, y, 205, 25, text);
        box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
        return box;
    };
    auto hint = [](int x, int y, int w, const char* text) {
        Fl_Box* box = new Fl_Box(x, y, w, 25, text);
        box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
        box->labelsize(11);
        box->labelcolor(fl_rgb_color(100, 100, 100));
    };

    label(85, "Max active downloads:");
    m_maxActiveDownloads = new Fl_Int_Input(225, 85, 80, 25);
    m_maxActiveDownloads->tooltip(
        "How many torrents may download at once. The rest wait as Queued.");
    hint(315, 85, 255, "0 = no limit");

    label(120, "Max active seeds:");
    m_maxActiveSeeds = new Fl_Int_Input(225, 120, 80, 25);
    m_maxActiveSeeds->tooltip("How many finished torrents may seed at once.");
    hint(315, 120, 255, "0 = no limit");

    label(155, "Max active torrents:");
    m_maxActiveTorrents = new Fl_Int_Input(225, 155, 80, 25);
    m_maxActiveTorrents->tooltip(
        "Hard cap on active downloads plus active seeds together.");
    hint(315, 155, 255, "0 = no limit");

    Fl_Box* seedHeader = new Fl_Box(20, 205, 400, 25, "Seed limits");
    seedHeader->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    seedHeader->labelfont(FL_BOLD);

    Fl_Box* ratioLabel =
        new Fl_Box(20, 240, 205, 25, "Stop seeding at ratio (%):");
    ratioLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_seedRatioLimit = new Fl_Int_Input(225, 240, 80, 25);
    m_seedRatioLimit->tooltip(
        "200 means 2.00x (uploaded / downloaded). The seed is paused when "
        "it reaches this ratio.");
    hint(315, 240, 255, "0 = no ratio limit");

    Fl_Box* timeLabel =
        new Fl_Box(20, 275, 215, 25, "Stop seeding after (minutes):");
    timeLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_seedTimeLimit = new Fl_Int_Input(245, 275, 80, 25);
    m_seedTimeLimit->tooltip(
        "Active time as a finished seed before it is paused.");
    hint(335, 275, 235, "0 = no time limit");

    Fl_Box* note = new Fl_Box(
        20, 320, 555, 115,
        "Torrents beyond the active limits wait as Queued, and start when a "
        "slot frees up. In Add Torrent, a High priority torrent goes to the "
        "front of the waiting downloads and a Low one to the back.\n\n"
        "A seed that reaches the ratio or the time limit is paused and frees "
        "its slot. Resume on that row keeps it seeding past the limit until "
        "you pause it again. 0 turns a limit off. Changes apply when you "
        "press OK or Apply.");
    note->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    note->labelsize(11);
    note->labelcolor(fl_rgb_color(100, 100, 100));

    m_queueTab->end();
}

void PreferencesDialog::loadQueueSettings() {
    if (!m_maxActiveDownloads) return;
    const SettingsManager& settings = SettingsManager::instance();
    m_maxActiveDownloads->value(
        std::to_string(settings.getMaxActiveDownloads()).c_str());
    m_maxActiveSeeds->value(
        std::to_string(settings.getMaxActiveSeeds()).c_str());
    m_maxActiveTorrents->value(
        std::to_string(settings.getMaxActiveTorrents()).c_str());
    m_seedRatioLimit->value(
        std::to_string(settings.getSeedRatioLimitPercent()).c_str());
    m_seedTimeLimit->value(
        std::to_string(settings.getSeedTimeLimitMinutes()).c_str());
}

QueuePolicy::Settings PreferencesDialog::currentQueueSettings() const {
    QueuePolicy::Settings queue;
    queue.activeDownloads = readQueueField(m_maxActiveDownloads);
    queue.activeSeeds = readQueueField(m_maxActiveSeeds);
    queue.activeTorrents = readQueueField(m_maxActiveTorrents);
    queue.shareRatioPercent = readQueueField(m_seedRatioLimit);
    queue.seedTimeMinutes = readQueueField(m_seedTimeLimit);
    return queue;
}

void PreferencesDialog::saveQueueSettings() {
    SettingsManager& settings = SettingsManager::instance();
    const QueuePolicy::Settings queue =
        QueuePolicy::normalized(currentQueueSettings());
    settings.setMaxActiveDownloads(queue.activeDownloads);
    settings.setMaxActiveSeeds(queue.activeSeeds);
    settings.setMaxActiveTorrents(queue.activeTorrents);
    settings.setSeedRatioLimitPercent(queue.shareRatioPercent);
    settings.setSeedTimeLimitMinutes(queue.seedTimeMinutes);
}

bool PreferencesDialog::validateQueueSettings() {
    const QueuePolicy::Settings queue = currentQueueSettings();
    if (queue.activeDownloads < 0 ||
        queue.activeDownloads > QueuePolicy::kMaxActive ||
        queue.activeSeeds < 0 || queue.activeSeeds > QueuePolicy::kMaxActive ||
        queue.activeTorrents < 0 ||
        queue.activeTorrents > QueuePolicy::kMaxActive) {
        fl_alert("Active queue limits must be between 0 and %d",
                 QueuePolicy::kMaxActive);
        if (m_tabs && m_queueTab) m_tabs->value(m_queueTab);
        return false;
    }
    if (queue.shareRatioPercent < 0 ||
        queue.shareRatioPercent > QueuePolicy::kMaxRatioPercent) {
        fl_alert("Seed ratio limit must be between 0 and %d percent",
                 QueuePolicy::kMaxRatioPercent);
        if (m_tabs && m_queueTab) m_tabs->value(m_queueTab);
        return false;
    }
    if (queue.seedTimeMinutes < 0 ||
        queue.seedTimeMinutes > QueuePolicy::kMaxSeedMinutes) {
        fl_alert("Seed time limit must be between 0 and %d minutes",
                 QueuePolicy::kMaxSeedMinutes);
        if (m_tabs && m_queueTab) m_tabs->value(m_queueTab);
        return false;
    }
    return true;
}
