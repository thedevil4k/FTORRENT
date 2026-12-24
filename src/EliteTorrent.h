#ifndef ELITETORRENT_H
#define ELITETORRENT_H

#include <string>

/**
 * @brief EliteTorrent's ad-link bypass and detail-page reader.
 *
 * EliteTorrent does not print a magnet or .torrent URL directly in its detail
 * page. The download links go through an ad shortener whose i= parameter
 * carries the final URL (a magnet or a .torrent) after several base64 layers
 * and a final ROT13. This module is the only owner of that bypass: it turns the
 * ad link into the real target with no browser and no network, resolves the
 * relative .torrent paths some pages use, and reads the seeders/leechers the
 * detail page renders beside the links. Nothing here is shared with other
 * search engines.
 */
namespace EliteTorrent {

// Rotates ASCII letters by 13, the last step of EliteTorrent's encoding.
std::string rot13(const std::string& text);

// Decodes one shortener i= value and returns the first URL it carries: a
// magnet: link, an http(s) .torrent address or a site-relative /wp-content/
// path. Empty when nothing decodes.
std::string decodeValue(const std::string& value);

// Bypasses one ad-shortener link: accepts the full
// https://acortame-esto.com/s.php?i=...&st=et address (or a bare i= value) and
// returns the decoded magnet/http/relative target. A direct magnet or URL is
// returned unchanged.
std::string bypassShortener(const std::string& hrefOrValue);

// Decodes one shortener i= value but keeps only a magnet link. Returns empty
// when the value is not a magnet.
std::string decodeMagnet(const std::string& value);

// Tries every shortener link in a detail page and returns the first magnet it
// can decode, or empty. The page itself is untrusted text.
std::string magnetFromPage(const std::string& html);

// Everything one EliteTorrent detail page offers: the magnet and/or .torrent
// address (the ad shortener is decoded locally, never opened in a browser), and
// the seeders/leechers the page prints, or -1 when the page leaves them blank.
struct Detail {
    std::string magnet;
    std::string torrentUrl;
    int seeders = -1;
    int leechers = -1;
};

Detail parseDetail(const std::string& html);

} // namespace EliteTorrent

#endif // ELITETORRENT_H
