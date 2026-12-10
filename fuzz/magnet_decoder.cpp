// Fuzzes the EliteTorrent magnet decoder with arbitrary shortener values and
// pages: base64 layers and ROT13 on untrusted text must never overrun or loop.
#include "MagnetDecoder.h"

#include <cstddef>
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data,
                                      std::size_t size) {
    if (size > 64 * 1024) return 0;
    const std::string input(reinterpret_cast<const char*>(data), size);
    (void)MagnetDecoder::eliteTorrentValue(input);
    (void)MagnetDecoder::eliteTorrentPage(input);
    return 0;
}
