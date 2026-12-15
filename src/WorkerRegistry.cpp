#include "WorkerRegistry.h"

#include <chrono>
#include <utility>

WorkerRegistry& WorkerRegistry::instance() {
    static WorkerRegistry registry;
    return registry;
}

WorkerRegistry::~WorkerRegistry() {
    // Whatever the owner forgot to stop is stopped here: a thread still running
    // while the static objects it uses are destroyed is exactly the crash this
    // class exists to prevent.
    joinAll();
}

void WorkerRegistry::reapLocked() {
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        if (it->work.wait_for(std::chrono::seconds(0)) ==
            std::future_status::ready) {
            it = m_entries.erase(it); // joins the finished thread
        } else {
            ++it;
        }
    }
}

void WorkerRegistry::start(std::shared_ptr<std::atomic<bool>> cancel,
                           std::function<void()> work) {
    std::lock_guard<std::mutex> lock(m_mutex);
    reapLocked();
    Entry entry;
    entry.cancel = std::move(cancel);
    entry.work = std::async(std::launch::async, std::move(work));
    m_entries.push_back(std::move(entry));
}

void WorkerRegistry::joinAll() {
    std::vector<Entry> entries;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        // Ask every worker to stop before waiting for any of them: the tasks
        // are independent, so cancelling them one at a time would let the last
        // one run for its whole deadline while the others are already joined.
        for (Entry& entry : m_entries) {
            if (entry.cancel) entry.cancel->store(true);
        }
        entries = std::move(m_entries);
        m_entries.clear();
    }
    for (Entry& entry : entries) {
        if (entry.work.valid()) entry.work.wait();
    }
}

std::size_t WorkerRegistry::size() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_entries.size();
}
