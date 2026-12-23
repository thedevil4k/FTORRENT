#ifndef QUEUEPOLICY_H
#define QUEUEPOLICY_H

#include <libtorrent/settings_pack.hpp>
#include <libtorrent/torrent_handle.hpp>

#include <cstdint>

/**
 * @brief What the download queue does: how many torrents run and when a seed
 *        stops.
 *
 * The active limits and the seed ratio/time limits are libtorrent's own
 * auto-managed queue (`active_downloads`, `active_seeds`, `active_limit`,
 * `share_ratio_limit`, `seed_time_limit`); libtorrent's third, hidden criterion
 * (`seed_time_ratio_limit`, default 700%) is set to an unreachable value so
 * only the user's two limits count. This class is the one place that translates
 * the user's settings into those keys, so no widget or session invents its own
 * numbers. Torrents waiting for a slot are paused by libtorrent with
 * `auto_managed` still set: that is what lets the queue start them again
 * without a second scheduler.
 *
 * The one limit libtorrent does not enforce by itself is the hard stop: a seed
 * that reaches the ratio or the time limit is only de-prioritised, it may keep
 * seeding while a slot is free. TorrentManager pauses it, and
 * seedLimitReached() is the predicate both sides use for "reached".
 */
class QueuePolicy {
public:
    // The priority chooses which waiting download starts first. High goes to
    // the head of libtorrent's download queue, Low to the tail, Normal keeps
    // its place. It is a download-order priority, not a bandwidth cap.
    enum class Priority { Low = 0, Normal = 1, High = 2 };

    // All limits use the same units as the Preferences tab: torrents for the
    // active limits, percent (200 = 2.00x) for the ratio and minutes for the
    // seed time. A zero disables that particular limit.
    struct Settings {
        int activeDownloads = 3;
        int activeSeeds = 5;
        int activeTorrents = 15;
        int shareRatioPercent = 200;
        int seedTimeMinutes = 24 * 60;
    };

    // Ranges accepted by the Preferences tab. A file edited by hand is
    // normalised into the same ranges, never trusted as-is.
    static constexpr int kMaxActive = 10000;
    static constexpr int kMaxRatioPercent = 100000;
    static constexpr int kMaxSeedMinutes = 525600; // one year

    static Settings defaults() { return Settings{}; }

    // Clamps every value to its accepted range (negative becomes zero).
    static Settings normalized(const Settings& values);

    // Reads the five values from SettingsManager, with the same defaults as
    // defaults() for a settings file written before the queue existed.
    static Settings load();

    // Writes the queue keys into 'pack'. 0 means unlimited: libtorrent spells
    // that as -1 (its get_int_setting() turns any negative into INT_MAX).
    static void applyTo(lt::settings_pack& pack, const Settings& values);

    // Places a newly added torrent in the queue according to its priority.
    static void applyPriority(const lt::torrent_handle& handle,
                              Priority priority);

    // True when a seeding torrent has reached either hard limit. 'ratio' is
    // uploaded / downloaded (1.0 = 100%); 'seedSeconds' is the time it has
    // been finished and active. A zero limit is off.
    static bool seedLimitReached(double ratio, std::int64_t seedSeconds,
                                 const Settings& values);
};

#endif // QUEUEPOLICY_H
