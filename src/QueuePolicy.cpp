#include "QueuePolicy.h"

#include "SettingsManager.h"

#include <algorithm>
#include <limits>

namespace {

// How often libtorrent re-evaluates the auto-managed queue. Its default is 30
// seconds, which leaves a queued torrent waiting half a minute after a slot
// frees up; a second keeps the queue responsive without making it busy.
constexpr int kAutoManageIntervalSeconds = 1;

// share_ratio_limit, seed_time_ratio_limit and seed_time_limit have no "off"
// spelling in libtorrent: a zero would mean "reached immediately", so an
// unlimited value is a limit no real torrent meets. 1,000,000% is a 10,000x
// ratio; fifty years is longer than any session runs. The seed-time ratio is
// libtorrent's third, normally invisible criterion (default 700%): leaving it
// at that default would mark seeds done behind the user's back.
constexpr int kNoRatioLimitPercent = 1000000;
constexpr int kNoSeedTimeLimitSeconds = 50 * 365 * 24 * 60 * 60;

int activeFor(int value) {
    // libtorrent treats any negative value as unlimited.
    return value > 0 ? value : -1;
}

} // namespace

QueuePolicy::Settings QueuePolicy::normalized(const Settings& values) {
    Settings out = values;
    out.activeDownloads = std::clamp(out.activeDownloads, 0, kMaxActive);
    out.activeSeeds = std::clamp(out.activeSeeds, 0, kMaxActive);
    out.activeTorrents = std::clamp(out.activeTorrents, 0, kMaxActive);
    out.shareRatioPercent =
        std::clamp(out.shareRatioPercent, 0, kMaxRatioPercent);
    out.seedTimeMinutes = std::clamp(out.seedTimeMinutes, 0, kMaxSeedMinutes);
    return out;
}

QueuePolicy::Settings QueuePolicy::load() {
    const SettingsManager& settings = SettingsManager::instance();
    Settings values;
    values.activeDownloads = settings.getMaxActiveDownloads();
    values.activeSeeds = settings.getMaxActiveSeeds();
    values.activeTorrents = settings.getMaxActiveTorrents();
    values.shareRatioPercent = settings.getSeedRatioLimitPercent();
    values.seedTimeMinutes = settings.getSeedTimeLimitMinutes();
    return normalized(values);
}

void QueuePolicy::applyTo(lt::settings_pack& pack, const Settings& values) {
    const Settings in = normalized(values);
    pack.set_int(lt::settings_pack::active_downloads,
                 activeFor(in.activeDownloads));
    pack.set_int(lt::settings_pack::active_seeds, activeFor(in.activeSeeds));
    pack.set_int(lt::settings_pack::active_limit, activeFor(in.activeTorrents));
    pack.set_int(lt::settings_pack::share_ratio_limit,
                 in.shareRatioPercent > 0 ? in.shareRatioPercent
                                          : kNoRatioLimitPercent);
    pack.set_int(lt::settings_pack::seed_time_ratio_limit,
                 kNoRatioLimitPercent);
    pack.set_int(lt::settings_pack::seed_time_limit,
                 in.seedTimeMinutes > 0 ? in.seedTimeMinutes * 60
                                        : kNoSeedTimeLimitSeconds);
    pack.set_int(lt::settings_pack::auto_manage_interval,
                 kAutoManageIntervalSeconds);
}

void QueuePolicy::applyPriority(const lt::torrent_handle& handle,
                                Priority priority) {
    if (!handle.is_valid()) return;
    // A finished torrent has no download queue position (-1) and libtorrent
    // ignores the move; calling it is harmless and keeps the rule simple.
    if (priority == Priority::High) {
        handle.queue_position_top();
    } else if (priority == Priority::Low) {
        handle.queue_position_bottom();
    }
}

bool QueuePolicy::seedLimitReached(double ratio, std::int64_t seedSeconds,
                                   const Settings& values) {
    const Settings in = normalized(values);
    if (in.shareRatioPercent > 0 && ratio * 100.0 >= in.shareRatioPercent) {
        return true;
    }
    if (in.seedTimeMinutes > 0 &&
        seedSeconds >= static_cast<std::int64_t>(in.seedTimeMinutes) * 60) {
        return true;
    }
    return false;
}
