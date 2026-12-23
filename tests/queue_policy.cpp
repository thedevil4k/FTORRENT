// The download queue's policy: the numbers come from Preferences, become
// libtorrent's queue settings and decide when a seed has had enough.
#include "QueuePolicy.h"
#include "SettingsManager.h"
#include "test_support.h"

#include <libtorrent/settings_pack.hpp>

#include <cstdio>
#include <string>

namespace {

bool same(const QueuePolicy::Settings& a, const QueuePolicy::Settings& b) {
    return a.activeDownloads == b.activeDownloads &&
           a.activeSeeds == b.activeSeeds &&
           a.activeTorrents == b.activeTorrents &&
           a.shareRatioPercent == b.shareRatioPercent &&
           a.seedTimeMinutes == b.seedTimeMinutes;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    testsupport::section("defaults are a queue a fresh install can use");
    {
        const QueuePolicy::Settings d = QueuePolicy::defaults();
        testsupport::ok(
            d.activeDownloads == 3 && d.activeSeeds == 5 &&
                d.activeTorrents == 15,
            "three downloads, five seeds and fifteen active in total");
        testsupport::ok(d.shareRatioPercent == 200 &&
                            d.seedTimeMinutes == 24 * 60,
                        "seeds stop at 2.00x or after 24 hours by default");
        testsupport::ok(same(QueuePolicy::normalized(d), d),
                        "the defaults are inside the accepted ranges");
    }

    testsupport::section("the values are clamped to the accepted ranges");
    {
        QueuePolicy::Settings bad;
        bad.activeDownloads = -5;
        bad.activeSeeds = 999999999;
        bad.activeTorrents = -1;
        bad.shareRatioPercent = 999999999;
        bad.seedTimeMinutes = -10;
        const QueuePolicy::Settings fixed = QueuePolicy::normalized(bad);
        testsupport::ok(fixed.activeDownloads == 0 &&
                            fixed.activeTorrents == 0 &&
                            fixed.seedTimeMinutes == 0,
                        "negatives become zero (no limit)");
        testsupport::ok(fixed.activeSeeds == QueuePolicy::kMaxActive,
                        "too many active seeds are capped");
        testsupport::ok(fixed.shareRatioPercent ==
                            QueuePolicy::kMaxRatioPercent,
                        "an absurd ratio is capped");
    }

    testsupport::section("the settings reach libtorrent's queue keys");
    {
        QueuePolicy::Settings in;
        in.activeDownloads = 2;
        in.activeSeeds = 1;
        in.activeTorrents = 4;
        in.shareRatioPercent = 150;
        in.seedTimeMinutes = 30;

        lt::settings_pack pack = lt::default_settings();
        QueuePolicy::applyTo(pack, in);
        testsupport::ok(pack.get_int(lt::settings_pack::active_downloads) == 2,
                        "active downloads reach the session");
        testsupport::ok(pack.get_int(lt::settings_pack::active_seeds) == 1,
                        "active seeds reach the session");
        testsupport::ok(pack.get_int(lt::settings_pack::active_limit) == 4,
                        "the total active limit reaches the session");
        testsupport::ok(
            pack.get_int(lt::settings_pack::share_ratio_limit) == 150,
            "the ratio limit is a percentage, as libtorrent reads it");
        testsupport::ok(pack.get_int(lt::settings_pack::seed_time_limit) ==
                            30 * 60,
                        "the seed-time limit is sent in seconds");
        testsupport::ok(
            pack.get_int(lt::settings_pack::seed_time_ratio_limit) == 1000000,
            "libtorrent's hidden seed-time ratio (default 700%) is neutralised "
            "so "
            "only the user's limits count");
        testsupport::ok(pack.get_int(lt::settings_pack::auto_manage_interval) ==
                            1,
                        "the queue is re-evaluated every second, not every 30");
    }

    testsupport::section("zero means no limit");
    {
        QueuePolicy::Settings none;
        none.activeDownloads = 0;
        none.activeSeeds = 0;
        none.activeTorrents = 0;
        none.shareRatioPercent = 0;
        none.seedTimeMinutes = 0;

        lt::settings_pack pack = lt::default_settings();
        QueuePolicy::applyTo(pack, none);
        testsupport::ok(
            pack.get_int(lt::settings_pack::active_downloads) == -1 &&
                pack.get_int(lt::settings_pack::active_seeds) == -1 &&
                pack.get_int(lt::settings_pack::active_limit) == -1,
            "an unlimited active count is libtorrent's -1");
        const int ratio = pack.get_int(lt::settings_pack::share_ratio_limit);
        const int time = pack.get_int(lt::settings_pack::seed_time_limit);
        testsupport::ok(
            ratio > 0 && time > 0,
            "an off seed limit is a limit no real seed reaches, not "
            "zero (zero would mean 'already done')");
        testsupport::ok(ratio == 1000000 && time == 50 * 365 * 24 * 60 * 60,
                        "the sentinels are the intended values");
    }

    testsupport::section("a seed has reached its limit at the boundary");
    {
        QueuePolicy::Settings limits;
        limits.shareRatioPercent = 200;
        limits.seedTimeMinutes = 60;

        testsupport::ok(!QueuePolicy::seedLimitReached(1.99, 0, limits),
                        "199% is below a 200% limit");
        testsupport::ok(QueuePolicy::seedLimitReached(2.0, 0, limits),
                        "200% reaches the limit exactly");
        testsupport::ok(QueuePolicy::seedLimitReached(3.5, 0, limits),
                        "more than the limit also counts");
        testsupport::ok(!QueuePolicy::seedLimitReached(0.5, 59 * 60, limits),
                        "59 minutes is below a 60-minute limit");
        testsupport::ok(QueuePolicy::seedLimitReached(0.5, 60 * 60, limits),
                        "60 minutes reaches the limit exactly");
        testsupport::ok(QueuePolicy::seedLimitReached(0.5, 61 * 60, limits),
                        "the time limit can be reached without the ratio");
    }

    testsupport::section("a disabled limit never fires");
    {
        QueuePolicy::Settings off;
        off.shareRatioPercent = 0;
        off.seedTimeMinutes = 0;
        testsupport::ok(
            !QueuePolicy::seedLimitReached(999.0, 99999999, off),
            "with both limits off even an enormous seed keeps going");

        QueuePolicy::Settings ratioOnly;
        ratioOnly.shareRatioPercent = 100;
        ratioOnly.seedTimeMinutes = 0;
        testsupport::ok(
            !QueuePolicy::seedLimitReached(0.5, 99999999, ratioOnly),
            "a disabled time limit cannot fire on its own");
        testsupport::ok(QueuePolicy::seedLimitReached(1.0, 0, ratioOnly),
                        "the enabled ratio limit still fires");
    }

    testsupport::section("settings.ini round-trips the queue values");
    {
        testsupport::useScratchConfig("queue_policy");
        SettingsManager& settings = SettingsManager::instance();
        settings.load();

        // An older settings file has no queue keys: the getters fall back to
        // the same defaults QueuePolicy advertises.
        testsupport::ok(same(QueuePolicy::load(), QueuePolicy::defaults()),
                        "a fresh settings file yields the queue defaults");

        settings.setMaxActiveDownloads(7);
        settings.setMaxActiveSeeds(2);
        settings.setMaxActiveTorrents(9);
        settings.setSeedRatioLimitPercent(125);
        settings.setSeedTimeLimitMinutes(90);
        settings.save();

        const QueuePolicy::Settings loaded = QueuePolicy::load();
        testsupport::ok(
            loaded.activeDownloads == 7 && loaded.activeSeeds == 2 &&
                loaded.activeTorrents == 9 && loaded.shareRatioPercent == 125 &&
                loaded.seedTimeMinutes == 90,
            "the five queue values survive a save and load");

        settings.setMaxActiveDownloads(-4);
        settings.save();
        testsupport::ok(QueuePolicy::load().activeDownloads == 0,
                        "a hand-edited negative is read as no limit");

        settings.setMaxActiveDownloads(3);
        settings.setMaxActiveSeeds(5);
        settings.setMaxActiveTorrents(15);
        settings.setSeedRatioLimitPercent(200);
        settings.setSeedTimeLimitMinutes(24 * 60);
        settings.save();
        testsupport::removeScratchConfig("queue_policy");
    }

    return testsupport::report("queue_policy");
}
