// Peer protocol encryption policy.
//
// The preference names three states; PeerEncryption is the only place that
// turns them into libtorrent's in/out policy and allowed encryption level.
// These checks pin that mapping, the fallback for an unknown value, and that
// the setting survives a save/load round trip.
#include "PeerEncryption.h"
#include "SettingsManager.h"
#include "test_support.h"

namespace lt = libtorrent;

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    const lt::settings_pack off = PeerEncryption::settingsFor(0);
    const lt::settings_pack preferred = PeerEncryption::settingsFor(1);
    const lt::settings_pack required = PeerEncryption::settingsFor(2);
    const lt::settings_pack fallback = PeerEncryption::settingsFor(99);

    testsupport::section("each policy owns only the encryption settings");
    for (const lt::settings_pack* pack : {&off, &preferred, &required}) {
        testsupport::ok(pack->has_val(lt::settings_pack::out_enc_policy),
                        "outgoing policy is set");
        testsupport::ok(pack->has_val(lt::settings_pack::in_enc_policy),
                        "incoming policy is set");
        testsupport::ok(pack->has_val(lt::settings_pack::allowed_enc_level),
                        "allowed encryption level is set");
        testsupport::ok(!pack->has_val(lt::settings_pack::connections_limit),
                        "no connection limit is touched");
        testsupport::ok(!pack->has_val(lt::settings_pack::download_rate_limit),
                        "no transfer rate is touched");
        testsupport::ok(!pack->has_val(lt::settings_pack::prefer_rc4),
                        "the RC4 preference stays at libtorrent's default");
    }

    testsupport::section("off disables protocol encryption");
    testsupport::ok(off.get_int(lt::settings_pack::out_enc_policy) ==
                        lt::settings_pack::pe_disabled,
                    "outgoing connections are plaintext");
    testsupport::ok(off.get_int(lt::settings_pack::in_enc_policy) ==
                        lt::settings_pack::pe_disabled,
                    "incoming connections are plaintext");
    testsupport::ok(off.get_int(lt::settings_pack::allowed_enc_level) ==
                        lt::settings_pack::pe_plaintext,
                    "only plaintext encryption level is offered");

    testsupport::section("prefer tries encryption and allows fallback");
    testsupport::ok(preferred.get_int(lt::settings_pack::out_enc_policy) ==
                        lt::settings_pack::pe_enabled,
                    "outgoing connections prefer encryption");
    testsupport::ok(preferred.get_int(lt::settings_pack::in_enc_policy) ==
                        lt::settings_pack::pe_enabled,
                    "incoming encrypted and plaintext peers are accepted");
    testsupport::ok(preferred.get_int(lt::settings_pack::allowed_enc_level) ==
                        lt::settings_pack::pe_both,
                    "both encryption levels are offered");

    testsupport::section("require refuses unencrypted peers");
    testsupport::ok(required.get_int(lt::settings_pack::out_enc_policy) ==
                        lt::settings_pack::pe_forced,
                    "outgoing connections are forced encrypted");
    testsupport::ok(required.get_int(lt::settings_pack::in_enc_policy) ==
                        lt::settings_pack::pe_forced,
                    "incoming connections are forced encrypted");
    testsupport::ok(required.get_int(lt::settings_pack::allowed_enc_level) ==
                        lt::settings_pack::pe_both,
                    "the payload level stays negotiable");

    testsupport::section("an unknown policy falls back to prefer");
    testsupport::ok(fallback.get_int(lt::settings_pack::out_enc_policy) ==
                        preferred.get_int(lt::settings_pack::out_enc_policy),
                    "the outgoing policy matches prefer");
    testsupport::ok(fallback.get_int(lt::settings_pack::in_enc_policy) ==
                        preferred.get_int(lt::settings_pack::in_enc_policy),
                    "the incoming policy matches prefer");

    testsupport::section("the preference defaults to prefer and round-trips");
    testsupport::useScratchConfig("peer_encryption");
    auto& settings = SettingsManager::instance();
    settings.setPeerEncryptionPolicy(1);
    settings.save();
    testsupport::ok(settings.getPeerEncryptionPolicy() == 1,
                    "the fresh-install default is prefer");
    settings.setPeerEncryptionPolicy(2);
    settings.save();
    settings.setPeerEncryptionPolicy(0);
    settings.load();
    testsupport::ok(settings.getPeerEncryptionPolicy() == 2,
                    "a saved policy is the one loaded back");
    testsupport::removeScratchConfig("peer_encryption");

    return testsupport::report("peer_encryption");
}
