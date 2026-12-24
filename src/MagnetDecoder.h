#ifndef MAGNETDECODER_H
#define MAGNETDECODER_H

#include <string>

/**
 * @brief Magnet links hidden behind a site's obfuscation.
 *
 * EliteTorrent does not print a magnet or .torrent URL directly in its detail
 * page. The download links go through an ad shortener whose i= parameter
 * carries the final URL (a magnet or a .torrent) after several base64 layers
 * and a final ROT13. This module undoes exactly that, with no network and no
 * site state, so it can be tested on constructed values and cannot turn a bad
 * decode into a made-up link. It also reads the seeders and leechers the
 * detail page renders beside those links, when present.
 */
namespace MagnetDecoder {

// Rotates ASCII letters by 13, the last step of EliteTorrent's encoding.
std::string rot13(const std::string& text);

// Decodes one shortener i= value and returns the first URL it carries, either
// a magnet: link or an http(s) .torrent address. Empty when nothing decodes.
std::string eliteTorrentLink(const std::string& value);

// Decodes one shortener i= value: base64 repeatedly, then ROT13, and finally
// keeps only the magnet link. Returns empty when nothing decodes to one.
std::string eliteTorrentValue(const std::string& value);

// Tries every shortener link in a detail page and returns the first magnet it
// can decode, or empty. The page itself is untrusted text.
std::string eliteTorrentPage(const std::string& html);

// Everything one EliteTorrent detail page offers: the magnet and/or .torrent
// address (the ad shortener is decoded locally, never opened in a browser), and
// the seeders/leechers the page prints, or -1 when the page leaves them blank.
struct EliteTorrentDetail {
    std::string magnet;
    std::string torrentUrl;
    int seeders = -1;
    int leechers = -1;
};

EliteTorrentDetail eliteTorrentDetails(const std::string& html);

} // namespace MagnetDecoder

#endif // MAGNETDECODER_H
