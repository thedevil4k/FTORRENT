// Reading a downloaded archive from Details.
//
// Once a torrent's file is complete on disk there is no reason to ask the
// swarm for its index: the real archive can be read in place. These checks pin
// both outcomes of that read: a plain ZIP lists its entries, and a RAR that
// needs a password is reported as such instead of being shown as an ordinary
// empty archive.
#include "ArchiveCheckTask.h"
#include "ArchiveInspector.h"
#include "test_support.h"

#include <FL/Fl.H>

#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <utility>

namespace {

struct Delivery {
    bool done = false;
    ArchiveCheckTask::Result result;
};

// Runs one local check to completion through the FLTK awake queue, the way
// the Details dialog does.
bool run(const std::filesystem::path& archive, Delivery& delivery) {
    std::shared_ptr<ArchiveCheckTask> task =
        ArchiveCheckTask::startFromLocalFile(
            archive.string(), [&delivery](ArchiveCheckTask::Result result) {
                delivery.result = std::move(result);
                delivery.done = true;
            });
    for (int i = 0; i < 400 && !delivery.done; ++i) {
        Fl::wait(0.05);
    }
    task.reset();
    return delivery.done;
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    Fl::lock();
    const std::filesystem::path fixtures(FTORRENT_ARCHIVE_FIXTURES);

    testsupport::section("a downloaded ZIP is read in place");
    Delivery plain;
    testsupport::ok(run(fixtures / "setup.zip", plain),
                    "the answer reaches the UI thread");
    testsupport::ok(plain.result.ok, "the archive lists");
    testsupport::ok(!plain.result.entries.empty(), "its entries are shown");
    testsupport::ok(plain.result.encrypted == 0,
                    "an ordinary ZIP does not report a password");

    testsupport::section("a password-protected archive is not opened");
    Delivery encrypted;
    const std::filesystem::path encryptedRar5 =
        fixtures / "test_read_format_rar5_encrypted.rar";
    testsupport::ok(run(encryptedRar5, encrypted),
                    "the answer reaches the UI thread");
    // libarchive before 3.8 drops RAR5's EX_CRYPT record and lists the archive
    // as an ordinary one (Ubuntu 24.04 ships 3.7.2). Ask the reader directly
    // whether this build exposes the flag; when it does, the task must carry
    // the lock through to the result.
    if (ArchiveInspector::listEntries(encryptedRar5.string())
            .passwordProtected()) {
        testsupport::ok(encrypted.result.encrypted > 0,
                        "the archive-level lock is reported");
    } else {
        std::cout << "    libarchive does not report RAR5 encryption; "
                     "lock assertion skipped\n";
    }

    Delivery lockedHeaders;
    testsupport::ok(run(fixtures / "test_read_format_rar_encryption_header.rar",
                        lockedHeaders),
                    "the answer reaches the UI thread");
    testsupport::ok(!lockedHeaders.result.ok,
                    "an archive whose headers need a password is not listed "
                    "as if it were open");
    testsupport::ok(lockedHeaders.result.encrypted > 0,
                    "it is reported as password-protected");
    testsupport::ok(contains(lockedHeaders.result.message, "password"),
                    "the message says why nothing is shown");

    return testsupport::report("archive_local");
}
