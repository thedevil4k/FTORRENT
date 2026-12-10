// Fuzzes the read-only archive listing on in-memory bytes.
//
// The pre-download check feeds libarchive a head and a tail window of a file
// it has not downloaded. Arbitrary bytes there reach one of the largest
// third-party parsers in the program, so this is the harness that matters most
// for memory safety. Nothing is written to disk.
#include "ArchiveInspector.h"

#include <cstddef>
#include <cstdint>
#include <string>

#ifdef FTORRENT_HAVE_LIBARCHIVE
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data,
                                      std::size_t size) {
    if (size < 32 || size > 512 * 1024) return 0;
    const std::size_t middle = size / 2;
    const std::string head(reinterpret_cast<const char*>(data), middle);
    const std::string tail(reinterpret_cast<const char*>(data + middle),
                           size - middle);
    (void)ArchiveInspector::listEntriesFromWindows(
        static_cast<std::int64_t>(size), head, tail);
    return 0;
}
#else
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t*, std::size_t) {
    return 0;
}
#endif
