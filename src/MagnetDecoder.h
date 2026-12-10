#ifndef MAGNETDECODER_H
#define MAGNETDECODER_H

#include <string>

/**
 * @brief Magnet links hidden behind a site's obfuscation.
 *
 * EliteTorrent does not print a magnet in its listing or its detail page. The
 * detail page links to an ad shortener whose i= parameter carries the magnet
 * after several base64 layers and a final ROT13. This module undoes exactly
 * that, with no network and no site state, so it can be tested on constructed
 * values and cannot turn a bad decode into a made-up link.
 */
namespace MagnetDecoder {

// Rotates ASCII letters by 13, the last step of EliteTorrent's encoding.
std::string rot13(const std::string& text);

// Decodes one shortener i= value: base64 repeatedly, then ROT13, and finally
// keeps only the magnet link. Returns empty when nothing decodes to one.
std::string eliteTorrentValue(const std::string& value);

// Tries every shortener link in a detail page and returns the first magnet it
// can decode, or empty. The page itself is untrusted text.
std::string eliteTorrentPage(const std::string& html);

} // namespace MagnetDecoder

#endif // MAGNETDECODER_H
