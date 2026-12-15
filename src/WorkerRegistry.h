#ifndef WORKERREGISTRY_H
#define WORKERREGISTRY_H

#include <atomic>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <vector>

/**
 * @brief Owns the workers that a dialog can outlive.
 *
 * A check started from Add Torrent or Details keeps running when its window
 * closes: the window cancels it, but the thread finishes on its own schedule.
 * Writing that thread down here is what makes the end of the run well defined.
 * `joinAll()` sets every worker's own cancellation flag and then waits, so a
 * closing application aborts the transfers instead of waiting out their
 * deadlines, and no worker posts to the UI after FLTK has gone.
 *
 * The flag is the worker's own: the worker polls it, and this class only sets
 * it at shutdown. That keeps one rule in one place instead of a global "the app
 * is closing" boolean that every task has to know about.
 *
 * The registry is a process-lifetime object on purpose. It is not a service a
 * window owns, because a worker it holds may be used by a window that is
 * already gone.
 */
class WorkerRegistry {
public:
    static WorkerRegistry& instance();

    // Starts `work` on a new thread. `cancel` must be the same flag the worker
    // polls, so joinAll() can stop it. Finished workers are reaped here, so a
    // long session does not keep one future per click.
    void start(std::shared_ptr<std::atomic<bool>> cancel,
               std::function<void()> work);

    // Sets every worker's flag and waits for it. Safe to call more than once,
    // and from main() after the event loop has ended.
    void joinAll();

    // Workers registered right now: running, or finished and not yet reaped.
    std::size_t size() const;

    WorkerRegistry(const WorkerRegistry&) = delete;
    WorkerRegistry& operator=(const WorkerRegistry&) = delete;

private:
    WorkerRegistry() = default;
    ~WorkerRegistry();

    struct Entry {
        std::shared_ptr<std::atomic<bool>> cancel;
        std::future<void> work;
    };

    // Joins the workers that already finished. Called with the lock held.
    void reapLocked();

    mutable std::mutex m_mutex;
    std::vector<Entry> m_entries;
};

#endif // WORKERREGISTRY_H
