#ifndef PEERENCRYPTION_H
#define PEERENCRYPTION_H

#include <libtorrent/settings_pack.hpp>

/**
 * @brief The peer protocol encryption policy the user picked.
 *
 * This is the single place that maps the preference to libtorrent's
 * out_enc_policy, in_enc_policy and allowed_enc_level settings:
 *
 * - 0 (Off): no protocol encryption; plaintext peers only.
 * - 1 (Prefer, default): try encryption, accept and fall back to plaintext.
 * - 2 (Require): refuse any peer or connection that is not encrypted.
 *
 * Anything else is treated as Prefer, which matches libtorrent's own default
 * and a fresh installation. The policy is applied when the session starts,
 * like the DHT/LSD/UPnP switches next to it in Preferences.
 */
namespace PeerEncryption {

// Maps any stored or UI value to 0 (Off), 1 (Prefer) or 2 (Require); an
// unknown value falls back to Prefer.
int normalize(int policy);

// Writes the three encryption settings for the policy into pack, so the
// caller can merge them with the rest of its session settings.
void applyTo(lt::settings_pack& pack, int policy);

// A stand-alone pack carrying only the encryption settings; used by tests and
// by callers that need to inspect the policy without building a full pack.
lt::settings_pack settingsFor(int policy);

} // namespace PeerEncryption

#endif // PEERENCRYPTION_H
