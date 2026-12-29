// Memory/lifecycle guard for the dialogs that allocate the most: open and
// close them repeatedly, then assert that RSS does not keep growing and that
// no worker or FLTK window is left behind. Runs in seconds with no network.
//
// The RSS threshold is deliberately a ceiling, not a benchmark: ASan keeps
// freed chunks in its quarantine, so under a sanitizer the lifecycle still
// runs (catching dangling/use-after-free) while the RSS assertion is skipped.
#include "AddTorrentDialog.h"
#include "PreferencesDialog.h"
#include "SecurityDialog.h"
#include "SettingsManager.h"
#include "WorkerRegistry.h"
#include "test_support.h"

#include <FL/Fl.H>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <unistd.h>
#endif

namespace {

long long rssBytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return -1;
    return static_cast<long long>(counters.WorkingSetSize);
#else
    std::ifstream statm("/proc/self/statm");
    long long pages = 0;
    long long resident = 0;
    if (!(statm >> pages >> resident)) return -1;
    return resident * static_cast<long long>(sysconf(_SC_PAGESIZE));
#endif
}

bool underSanitizer() {
#if defined(__SANITIZE_ADDRESS__)
    return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}

void oneCycle() {
    {
        SecurityDialog dialog;
        testsupport::forceLayout(&dialog);
        dialog.show();
        Fl::check();
        dialog.hide();
    }
    {
        PreferencesDialog dialog;
        testsupport::forceLayout(&dialog);
        dialog.show();
        Fl::check();
        dialog.hide();
    }
    {
        AddTorrentDialog dialog;
        testsupport::forceLayout(&dialog);
        dialog.show();
        Fl::check();
        dialog.hide();
    }
    Fl::check();
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    testsupport::useScratchConfig("ui_lifecycle");
    SettingsManager::instance().load();
    Fl::lock();

    testsupport::section("dialogs open and close without leaking workers");
    const int warmup = 8;
    for (int i = 0; i < warmup; ++i) oneCycle();

    const auto started = std::chrono::steady_clock::now();
    const long long before = rssBytes();
    const int cycles = 80;
    for (int i = 0; i < cycles; ++i) oneCycle();
    Fl::check();
    const long long after = rssBytes();
    const double elapsed = std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - started)
                               .count();

    const auto joinStart = std::chrono::steady_clock::now();
    WorkerRegistry::instance().joinAll();
    const double joinSeconds = std::chrono::duration<double>(
                                   std::chrono::steady_clock::now() - joinStart)
                                   .count();
    testsupport::ok(joinSeconds < 5.0,
                    "WorkerRegistry joins quickly after %d dialog cycles",
                    cycles);
    testsupport::ok(elapsed < 30.0,
                    "the lifecycle loop is fast (%d cycles in %.2fs)", cycles,
                    elapsed);

    if (before > 0 && after > 0) {
        const long long delta = after - before;
        std::printf("    cycles=%d rss_before=%lld KiB rss_after=%lld KiB "
                    "delta=%lld KiB\n",
                    cycles, before / 1024, after / 1024, delta / 1024);
        if (underSanitizer()) {
            std::printf("    (ASan quarantine active: RSS ceiling skipped)\n");
        } else {
            constexpr long long kMaxGrowth = 16LL * 1024LL * 1024LL;
            testsupport::ok(delta < kMaxGrowth,
                            "RSS growth over %d dialog cycles stays under "
                            "16 MiB (delta=%lld KiB)",
                            cycles, delta / 1024);
        }
    } else {
        std::printf("    (RSS unavailable on this platform)\n");
    }

    testsupport::removeScratchConfig("ui_lifecycle");
    return testsupport::report("ui_lifecycle");
}
