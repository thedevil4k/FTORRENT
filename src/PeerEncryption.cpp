#include "PeerEncryption.h"

namespace lt = libtorrent;

int PeerEncryption::normalize(int policy) {
    if (policy == 0) return 0;
    if (policy == 2) return 2;
    return 1;
}

void PeerEncryption::applyTo(lt::settings_pack& pack, int policy) {
    const int normalized = normalize(policy);
    if (normalized == 0) {
        pack.set_int(lt::settings_pack::out_enc_policy,
                     lt::settings_pack::pe_disabled);
        pack.set_int(lt::settings_pack::in_enc_policy,
                     lt::settings_pack::pe_disabled);
        pack.set_int(lt::settings_pack::allowed_enc_level,
                     lt::settings_pack::pe_plaintext);
    } else if (normalized == 2) {
        // Both directions refuse an unencrypted handshake and no plaintext
        // retry is made when the encrypted attempt fails. The payload level
        // stays negotiable (RC4 or obfuscated plaintext), which is what the
        // BitTorrent protocol-encryption handshake offers; forcing RC4 only
        // would cut off peers that speak protocol encryption without RC4.
        pack.set_int(lt::settings_pack::out_enc_policy,
                     lt::settings_pack::pe_forced);
        pack.set_int(lt::settings_pack::in_enc_policy,
                     lt::settings_pack::pe_forced);
        pack.set_int(lt::settings_pack::allowed_enc_level,
                     lt::settings_pack::pe_both);
    } else {
        pack.set_int(lt::settings_pack::out_enc_policy,
                     lt::settings_pack::pe_enabled);
        pack.set_int(lt::settings_pack::in_enc_policy,
                     lt::settings_pack::pe_enabled);
        pack.set_int(lt::settings_pack::allowed_enc_level,
                     lt::settings_pack::pe_both);
    }
}

lt::settings_pack PeerEncryption::settingsFor(int policy) {
    lt::settings_pack pack;
    applyTo(pack, policy);
    return pack;
}
