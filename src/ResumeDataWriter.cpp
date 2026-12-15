#include "ResumeDataWriter.h"

#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

ResumeDataWriter::ResumeDataWriter()
    : m_thread([this]() { run(); }) {}

ResumeDataWriter::~ResumeDataWriter() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        // Files already queued are still written: the last save before the
        // exit is the whole point of asking for one.
        m_stopping = true;
    }
    m_wake.notify_all();
    if (m_thread.joinable()) m_thread.join();
}

void ResumeDataWriter::submit(const std::string& directory,
                              const std::string& hash,
                              std::vector<char> bytes) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_jobs.push_back(Job{directory, hash, std::move(bytes)});
    }
    m_wake.notify_one();
}

void ResumeDataWriter::remove(const std::string& directory,
                              const std::string& hash) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Job job;
        job.directory = directory;
        job.hash = hash;
        job.removeOnly = true;
        m_jobs.push_back(std::move(job));
    }
    m_wake.notify_one();
}

void ResumeDataWriter::flush() {
    std::unique_lock<std::mutex> lock(m_mutex);
    m_idle.wait(lock, [this]() { return m_jobs.empty() && !m_busy; });
}

std::size_t ResumeDataWriter::pending() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_jobs.size() + (m_busy ? 1 : 0);
}

std::thread::id ResumeDataWriter::workerThread() const {
    return m_thread.get_id();
}

void ResumeDataWriter::run() {
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_wake.wait(lock, [this]() {
                return m_stopping || !m_jobs.empty();
            });
            // Stopping with an empty queue is the only exit. A queued file is
            // written even while stopping.
            if (m_jobs.empty()) return;
            job = std::move(m_jobs.front());
            m_jobs.pop_front();
            m_busy = true;
        }

        applyJob(job);

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_busy = false;
        }
        m_idle.notify_all();
    }
}

void ResumeDataWriter::applyJob(const Job& job) {
    std::error_code ec;
    const fs::path fileName =
        fs::path(job.directory) / (job.hash + ".fastresume");
    if (job.removeOnly) {
        fs::remove(fileName, ec);
        return;
    }

    fs::create_directories(job.directory, ec);
    if (ec) return; // a save that cannot be placed is not worth an alert

    std::ofstream os(fileName, std::ios::binary);
    if (!os.is_open()) return;
    os.write(job.bytes.data(),
             static_cast<std::streamsize>(job.bytes.size()));
    os.close();
#ifndef _WIN32
    // Resume data is the user's torrent state, not public information.
    fs::permissions(fileName,
                    fs::perms::owner_read | fs::perms::owner_write,
                    fs::perm_options::replace, ec);
#endif
}
