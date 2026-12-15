#ifndef RESUMEDATAWRITER_H
#define RESUMEDATAWRITER_H

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

/**
 * @brief Puts .fastresume files on disk from a thread of its own.
 *
 * libtorrent hands the resume data over as an alert, and the alert is processed
 * on the UI thread. Serialising it there is cheap; creating the folder, opening
 * the file and writing it is not, and doing that in the timer callback is what
 * made the window stutter every time the periodic save ran while a slow disk
 * was busy.
 *
 * Only the bytes and the destination cross the boundary. `flush()` is what the
 * shutdown path calls: a clean exit must leave the last save on disk, and the
 * test uses the same call instead of sleeping.
 */
class ResumeDataWriter {
public:
    ResumeDataWriter();
    ~ResumeDataWriter();

    ResumeDataWriter(const ResumeDataWriter&) = delete;
    ResumeDataWriter& operator=(const ResumeDataWriter&) = delete;

    // Queues one file and returns at once. The bytes are moved in.
    void submit(const std::string& directory, const std::string& hash,
                std::vector<char> bytes);

    // Queues a delete. It goes through the same queue as the writes so that a
    // save queued before a removal cannot land after it and bring the torrent
    // back on the next start.
    void remove(const std::string& directory, const std::string& hash);

    // Waits until every queued file is written. Called by shutdown and by the
    // test; never by the UI timer.
    void flush();

    // Files queued or being written right now.
    std::size_t pending() const;

    // The thread that does the writing, so a test can prove the work is not on
    // the caller's thread.
    std::thread::id workerThread() const;

private:
    struct Job {
        std::string directory;
        std::string hash;
        std::vector<char> bytes;
        bool removeOnly = false;
    };

    void run();
    static void applyJob(const Job& job);

    mutable std::mutex m_mutex;
    std::condition_variable m_wake; // the worker waits for work
    std::condition_variable m_idle; // flush() waits for the queue to drain
    std::deque<Job> m_jobs;
    bool m_stopping = false;
    bool m_busy = false;
    std::thread m_thread;
};

#endif // RESUMEDATAWRITER_H
