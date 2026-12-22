#include "PreferencesDialog.h"
#include "AntivirusExclusion.h"
#include "FolderAccess.h"
#include "NetworkBinding.h"
#include "PeerEncryption.h"
#include "ProtectedDownload.h"
#include "ProxyConfig.h"
#include "SettingsManager.h"
#include "Version.h"
#include <FL/Fl.H>
#include <FL/Fl_File_Chooser.H>
#include <FL/fl_ask.H>
#include "PathUtils.h"
#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <sstream>
#include <string>

PreferencesDialog::PreferencesDialog()
    : Fl_Window(600, 560, "Preferences")
    , m_tabs(nullptr)
    , m_okClicked(false) {
    // Create tabs
    m_tabs = new Fl_Tabs(10, 10, 580, 500);

    createGeneralTab();
    createConnectionTab();
    createBitTorrentTab();
    createQueueTab();
    createAdvancedTab();

    m_tabs->end();

    // Create buttons
    createButtons();

    end();
    set_modal();

    // Load current settings
    loadSettings();
}

PreferencesDialog::~PreferencesDialog() {}

void PreferencesDialog::createGeneralTab() {
    m_generalTab = new Fl_Group(10, 35, 580, 475, "General");
    m_generalTab->begin();

    // Download path
    Fl_Box* pathLabel = new Fl_Box(20, 50, 150, 25, "Download Path:");
    pathLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_downloadPath = new Fl_Input(20, 75, 450, 30);
    m_downloadPath->when(FL_WHEN_CHANGED);
    m_downloadPath->callback(onPathChanged, this);
    m_downloadPath->tooltip(
        "Used for torrents when the Security window's protected download "
        "folder is off. Add Torrent can still choose another folder for one "
        "download.");

    m_browsePath = new Fl_Button(480, 75, 100, 30, "Browse...");
    m_browsePath->callback(onBrowsePath, this);

    // What the operating system says this folder allows, one word per
    // permission and colored by the answer: the point is to see whether a
    // download could be read back or run from there before trusting it.
    m_readAccess = new Fl_Box(20, 110, 110, 20);
    m_writeAccess = new Fl_Box(135, 110, 110, 20);
    m_executeAccess = new Fl_Box(250, 110, 130, 20);
    for (Fl_Box* box : {m_readAccess, m_writeAccess, m_executeAccess}) {
        box->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
        box->labelsize(11);
    }
    m_executeAccess->tooltip(
        "On a folder, execute is the right to enter it. Whether files inside "
        "can run is the protection line below.");

    m_useProtectedPath =
        new Fl_Button(20, 136, 180, 26, "Use protected folder");
    m_useProtectedPath->callback(onUseProtectedPath, this);
    m_useProtectedPath->tooltip(
        "Fills the download path with the protected folder from the Security "
        "window. Files there cannot run until they are copied elsewhere.");

    m_pathProtection = new Fl_Box(210, 132, 370, 46);
    m_pathProtection->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    m_pathProtection->labelsize(11);

    // Whether an antivirus would skip this folder. Display only: nothing here
    // changes the product's configuration or the exclusion list.
    m_antivirusStatus = new Fl_Box(20, 180, 520, 20);
    m_antivirusStatus->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_antivirusStatus->labelsize(11);
    m_antivirusStatus->tooltip(
        "Read from Windows Defender's exclusion list when available. FTorrent "
        "only reports it; it never adds or removes an exclusion.");

    // Start with system
    m_startWithSystem = new Fl_Check_Button(20, 210, 250, 25,
                                            "Start FTorrent on system startup");

    // Minimize to tray
    m_minimizeToTray =
        new Fl_Check_Button(20, 240, 250, 25, "Minimize to system tray");

    // Show public IP in the status bar (privacy)
    m_showPublicIp =
        new Fl_Check_Button(20, 270, 300, 25, "Show public IP in status bar");
    m_showPublicIp->tooltip(
        "When off, the public IP is not displayed and is not looked up "
        "online.\n"
        "The eye button in the status bar censors the IP while this is on.");

    m_generalTab->end();
}

void PreferencesDialog::createConnectionTab() {
    m_connectionTab = new Fl_Group(10, 35, 580, 475, "Connection");
    m_connectionTab->hide();
    m_connectionTab->begin();

    // Listen port
    Fl_Box* portLabel = new Fl_Box(20, 50, 150, 25, "Listening Port:");
    portLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_listenPort = new Fl_Int_Input(180, 50, 100, 25);
    m_listenPort->value("6881");

    m_randomPort =
        new Fl_Check_Button(290, 50, 200, 25, "Use random port on startup");
    m_randomPort->callback(onRandomPort, this);

    // Max download rate
    Fl_Box* downLabel = new Fl_Box(20, 90, 150, 25, "Max Download Rate:");
    downLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_maxDownloadRate = new Fl_Int_Input(180, 90, 100, 25);
    m_maxDownloadRate->value("0");

    Fl_Box* downUnit = new Fl_Box(290, 90, 100, 25, "KB/s (0 = unlimited)");
    downUnit->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    // Max upload rate
    Fl_Box* upLabel = new Fl_Box(20, 125, 150, 25, "Max Upload Rate:");
    upLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_maxUploadRate = new Fl_Int_Input(180, 125, 100, 25);
    m_maxUploadRate->value("0");

    Fl_Box* upUnit = new Fl_Box(290, 125, 100, 25, "KB/s (0 = unlimited)");
    upUnit->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    // Max connections
    Fl_Box* connLabel = new Fl_Box(20, 160, 150, 25, "Max Connections:");
    connLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_maxConnections = new Fl_Int_Input(180, 160, 100, 25);
    m_maxConnections->value("200");

    // Proxy and kill switch. The mapping to libtorrent lives in ProxyConfig;
    // this tab only collects the values and validates them before saving.
    Fl_Box* proxyHeader =
        new Fl_Box(20, 190, 540, 20, "Proxy (BitTorrent traffic)");
    proxyHeader->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    proxyHeader->labelfont(FL_BOLD);

    Fl_Box* proxyLabel = new Fl_Box(20, 214, 80, 25, "Proxy:");
    proxyLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_proxyType = new Fl_Choice(100, 214, 220, 25);
    m_proxyType->add("None");
    m_proxyType->add("SOCKS5");
    m_proxyType->add("SOCKS5 with authentication");
    m_proxyType->add("HTTP");
    m_proxyType->add("HTTP with authentication");
    m_proxyType->callback(onProxyTypeChanged, this);
    m_proxyType->tooltip(
        "Proxy for trackers, peers and web seeds. SOCKS5 also carries UDP "
        "trackers; an HTTP proxy cannot. None means a direct connection.");

    Fl_Box* proxyHint =
        new Fl_Box(335, 214, 240, 25, "Changes apply on restart");
    proxyHint->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    proxyHint->labelsize(11);
    proxyHint->labelcolor(fl_rgb_color(100, 100, 100));

    Fl_Box* proxyHostLabel = new Fl_Box(20, 244, 80, 25, "Host:");
    proxyHostLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_proxyHost = new Fl_Input(100, 244, 200, 25);

    Fl_Box* proxyPortLabel = new Fl_Box(310, 244, 45, 25, "Port:");
    proxyPortLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_proxyPort = new Fl_Int_Input(360, 244, 70, 25);

    Fl_Box* proxyUserLabel = new Fl_Box(20, 274, 80, 25, "Username:");
    proxyUserLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_proxyUsername = new Fl_Input(100, 274, 140, 25);

    Fl_Box* proxyPasswordLabel = new Fl_Box(250, 274, 90, 25, "Password:");
    proxyPasswordLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_proxyPassword = new Fl_Secret_Input(345, 274, 140, 25);
    m_proxyPassword->tooltip(
        "Stored outside settings.ini: encrypted with Windows DPAPI on "
        "Windows, or in a 0600 file on Linux.");

    m_killSwitch = new Fl_Check_Button(
        20, 302, 540, 25, "Block all traffic outside the proxy (kill switch)");
    m_killSwitch->tooltip(
        "Routes tracker, peer and web-seed traffic through the proxy, turns "
        "off DHT, LSD, UPnP and NAT-PMP, and blocks torrent traffic if the "
        "proxy cannot be reached. This is not an OS firewall: other apps are "
        "unaffected.");

    m_proxyNote = new Fl_Box(
        20, 332, 550, 48,
        "All torrent traffic goes through the proxy and hostnames are resolved "
        "there. The kill switch also turns off DHT, LSD, UPnP and NAT-PMP and "
        "blocks torrent traffic if the proxy is unreachable. Search and report "
        "requests still use the system network.");
    m_proxyNote->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    m_proxyNote->labelsize(11);
    m_proxyNote->labelcolor(fl_rgb_color(100, 100, 100));

    // Network interface binding (VPN). The mapping to libtorrent lives in
    // NetworkBinding; this tab only chooses an adapter the OS reports.
    Fl_Box* networkHeader =
        new Fl_Box(20, 392, 540, 20, "Network interface (VPN)");
    networkHeader->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    networkHeader->labelfont(FL_BOLD);

    Fl_Box* networkLabel = new Fl_Box(20, 418, 80, 25, "Interface:");
    networkLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_networkInterface = new Fl_Choice(100, 418, 330, 25);
    m_networkInterface->callback(onNetworkInterfaceChanged, this);
    m_networkInterface->tooltip(
        "Binds every torrent session (downloads, magnets, archive checks and "
        "quarantine downloads) to this interface for listening and outgoing "
        "connections. If the interface is missing or down, torrent traffic "
        "fails closed instead of using the default route.");

    Fl_Box* networkHint =
        new Fl_Box(440, 418, 135, 25, "Changes apply on restart");
    networkHint->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    networkHint->labelsize(11);
    networkHint->labelcolor(fl_rgb_color(100, 100, 100));

    m_networkStatus = new Fl_Box(20, 448, 555, 20);
    m_networkStatus->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_networkStatus->labelsize(11);

    Fl_Box* networkNote = new Fl_Box(
        20, 470, 555, 36,
        "All torrent traffic listens and connects only through the chosen "
        "interface, for example a VPN adapter. Search, report and public-IP "
        "requests still use the system network, and this is not an OS "
        "firewall.");
    networkNote->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    networkNote->labelsize(11);
    networkNote->labelcolor(fl_rgb_color(100, 100, 100));

    m_connectionTab->end();
}

void PreferencesDialog::createBitTorrentTab() {
    m_bittorrentTab = new Fl_Group(10, 35, 580, 475, "BitTorrent");
    m_bittorrentTab->hide();
    m_bittorrentTab->begin();

    Fl_Box* headerLabel =
        new Fl_Box(20, 50, 400, 25, "Enable/Disable Protocol Features:");
    headerLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    headerLabel->labelfont(FL_BOLD);

    m_enableDHT = new Fl_Check_Button(20, 85, 250, 25,
                                      "Enable DHT (Distributed Hash Table)");
    m_enablePEX =
        new Fl_Check_Button(20, 115, 250, 25, "Enable PEX (Peer Exchange)");
    m_enableLSD = new Fl_Check_Button(20, 145, 250, 25,
                                      "Enable LSD (Local Service Discovery)");
    m_enableUPnP =
        new Fl_Check_Button(20, 175, 250, 25, "Enable UPnP (Port Forwarding)");
    m_enableNATPMP = new Fl_Check_Button(20, 205, 250, 25, "Enable NAT-PMP");

    // Info texts
    Fl_Box* dhtInfo =
        new Fl_Box(280, 85, 290, 25, "Find peers without trackers");
    dhtInfo->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    dhtInfo->labelsize(11);
    dhtInfo->labelcolor(fl_rgb_color(100, 100, 100));

    Fl_Box* pexInfo =
        new Fl_Box(280, 115, 290, 25, "Exchange peers with other clients");
    pexInfo->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    pexInfo->labelsize(11);
    pexInfo->labelcolor(fl_rgb_color(100, 100, 100));

    Fl_Box* lsdInfo =
        new Fl_Box(280, 145, 290, 25, "Find peers on local network");
    lsdInfo->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    lsdInfo->labelsize(11);
    lsdInfo->labelcolor(fl_rgb_color(100, 100, 100));

    // Peer protocol encryption. The policy lives in PeerEncryption; here it
    // is only chosen so the switch always corresponds to a real setting.
    Fl_Box* encLabel = new Fl_Box(20, 245, 130, 25, "Peer encryption:");
    encLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_peerEncryption = new Fl_Choice(155, 245, 220, 25);
    m_peerEncryption->add("Off");
    m_peerEncryption->add("Prefer");
    m_peerEncryption->add("Require");
    m_peerEncryption->tooltip(
        "Off disables protocol encryption.\n"
        "Prefer encrypts when the peer supports it and falls back to "
        "plaintext.\n"
        "Require refuses peers that cannot use protocol encryption.");
    Fl_Box* encInfo = new Fl_Box(
        20, 278, 555, 42,
        "Off disables protocol encryption. Prefer encrypts when the peer "
        "supports it and accepts plaintext peers. Require refuses peers that "
        "cannot speak protocol encryption. Changes apply on restart.");
    encInfo->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    encInfo->labelsize(11);
    encInfo->labelcolor(fl_rgb_color(100, 100, 100));

    m_bittorrentTab->end();
}

void PreferencesDialog::createAdvancedTab() {
    m_advancedTab = new Fl_Group(10, 35, 580, 475, "Advanced");
    m_advancedTab->hide();
    m_advancedTab->begin();

    // User agent
    Fl_Box* uaLabel = new Fl_Box(20, 50, 150, 25, "User Agent:");
    uaLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);

    m_userAgent = new Fl_Input(20, 75, 400, 30);
    m_userAgent->value(Version::defaultTrackerUserAgent().c_str());

    // IP blocklist. The parsing, cache and fail-closed filter live in
    // IpBlocklist; this tab only points at the file and shows what loaded.
    m_ipBlocklistEnabled = new Fl_Check_Button(
        20, 125, 540, 25, "Enable IP blocklist (block listed IP ranges)");
    m_ipBlocklistEnabled->callback(onBlocklistToggled, this);
    m_ipBlocklistEnabled->tooltip(
        "Blocks peers and trackers whose IP address is listed in the file. "
        "If the file cannot be read when a session starts, torrent traffic "
        "fails closed. A blocklist does not hide your IP address.");

    Fl_Box* blocklistLabel = new Fl_Box(20, 155, 115, 25, "Blocklist file:");
    blocklistLabel->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_ipBlocklistPath = new Fl_Input(135, 155, 315, 25);
    m_ipBlocklistPath->tooltip(
        "One IPv4/IPv6 address or CIDR per line, start-end ranges, eMule "
        "ipfilter.dat or PeerGuardian .p2p lists.");
    m_ipBlocklistBrowse = new Fl_Button(460, 155, 100, 25, "Browse...");
    m_ipBlocklistBrowse->callback(onBrowseBlocklist, this);

    m_ipBlocklistStatus = new Fl_Box(20, 186, 555, 22, "IP blocklist: off.");
    m_ipBlocklistStatus->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE);
    m_ipBlocklistStatus->labelsize(11);
    m_ipBlocklistStatus->labelcolor(fl_rgb_color(110, 110, 110));

    Fl_Box* blocklistNote = new Fl_Box(
        20, 212, 555, 72,
        "CIDR or single addresses (for example 192.0.2.0/24 or "
        "2001:db8::/32), start-end ranges, eMule ipfilter.dat or "
        "PeerGuardian .p2p lists. Every listed range is blocked for peers "
        "and trackers; if the file cannot be read at session start, torrent "
        "traffic fails closed. A blocklist does not hide your IP address. "
        "Changes apply on restart.");
    blocklistNote->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    blocklistNote->labelsize(11);
    blocklistNote->labelcolor(fl_rgb_color(100, 100, 100));

    Fl_Box* warning = new Fl_Box(
        20, 300, 550, 48,
        "Warning: Changing advanced settings may affect performance.\n"
        "Only modify these if you know what you're doing.");
    warning->align(FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_WRAP);
    warning->labelcolor(fl_rgb_color(200, 100, 0));

    m_advancedTab->end();
}

void PreferencesDialog::createButtons() {
    int btn_y = 520;
    int btn_w = 80;
    int btn_h = 30;

    m_okButton = new Fl_Button(320, btn_y, btn_w, btn_h, "OK");
    m_okButton->callback(onOK, this);

    m_cancelButton = new Fl_Button(410, btn_y, btn_w, btn_h, "Cancel");
    m_cancelButton->callback(onCancel, this);

    m_applyButton = new Fl_Button(500, btn_y, btn_w, btn_h, "Apply");
    m_applyButton->callback(onApply, this);
}

void PreferencesDialog::loadSettings() {
    auto& settings = SettingsManager::instance();
    settings.load();

    // General. The field shows the path a new torrent would actually use: the
    // protected folder from Security while it is on, the ordinary download
    // path otherwise. Saving the protected path does not overwrite the
    // ordinary one; see saveSettings().
    const std::string protectedFolder = settings.getProtectedDownloadFolder();
    const bool protectedOn =
        settings.getProtectedDownloadEnabled() && !protectedFolder.empty();
    m_downloadPath->value(
        (protectedOn ? protectedFolder : settings.getDefaultSavePath())
            .c_str());
    m_startWithSystem->value(settings.getStartWithSystem() ? 1 : 0);
    m_minimizeToTray->value(settings.getMinimizeToTray() ? 1 : 0);
    m_showPublicIp->value(settings.getShowPublicIp() ? 1 : 0);
    updatePathStatus();

    // Connection
    std::ostringstream port, maxDown, maxUp, maxConn;
    port << settings.getListenPort();
    maxDown << settings.getMaxDownloadRate();
    maxUp << settings.getMaxUploadRate();
    maxConn << settings.getMaxConnections();

    m_listenPort->value(port.str().c_str());
    m_maxDownloadRate->value(maxDown.str().c_str());
    m_maxUploadRate->value(maxUp.str().c_str());
    m_maxConnections->value(maxConn.str().c_str());

    const ProxyConfig::Settings proxy = ProxyConfig::load();
    m_proxyType->value(ProxyConfig::normalizeType(proxy.type));
    m_proxyHost->value(proxy.host.c_str());
    const std::string proxyPortText = std::to_string(proxy.port);
    m_proxyPort->value(proxyPortText.c_str());
    m_proxyUsername->value(proxy.username.c_str());
    m_proxyPassword->value(proxy.password.c_str());
    m_killSwitch->value(proxy.killSwitch ? 1 : 0);
    updateProxyControls();

    populateNetworkInterfaces();
    const NetworkBinding::Settings binding = NetworkBinding::load();
    int selectedInterface = 0;
    for (std::size_t i = 0; i < m_networkInterfaceIds.size(); ++i) {
        if (m_networkInterfaceIds[i] == binding.interfaceName) {
            selectedInterface = static_cast<int>(i);
            break;
        }
    }
    if (!binding.interfaceName.empty() && selectedInterface == 0) {
        // Keep a saved identifier visible even when the adapter is absent
        // right now, so pressing OK does not silently drop the binding.
        const std::string label = binding.interfaceName + " (not present)";
        m_networkInterface->add(label.c_str());
        m_networkInterfaceIds.push_back(binding.interfaceName);
        selectedInterface = static_cast<int>(m_networkInterfaceIds.size() - 1);
    }
    m_networkInterface->value(selectedInterface);
    updateNetworkStatus();

    // BitTorrent
    m_enableDHT->value(settings.getDHTEnabled() ? 1 : 0);
    m_enablePEX->value(settings.getPEXEnabled() ? 1 : 0);
    m_enableLSD->value(settings.getLSDEnabled() ? 1 : 0);
    m_enableUPnP->value(settings.getUPnPEnabled() ? 1 : 0);
    m_enableNATPMP->value(settings.getNATPMPEnabled() ? 1 : 0);
    m_peerEncryption->value(
        PeerEncryption::normalize(settings.getPeerEncryptionPolicy()));

    loadQueueSettings();

    // Advanced
    m_userAgent->value(settings.getUserAgent().c_str());
    const IpBlocklist::Settings blocklist = IpBlocklist::load();
    m_ipBlocklistEnabled->value(blocklist.enabled ? 1 : 0);
    m_ipBlocklistPath->value(blocklist.path.c_str());
    updateBlocklistControls();
    updateBlocklistStatus();
}

void PreferencesDialog::updatePathStatus() {
    if (!m_downloadPath || !m_readAccess) return;

    const std::string path =
        m_downloadPath->value() ? m_downloadPath->value() : "";
    const FolderAccess::Permissions permissions = FolderAccess::inspect(path);

    // One word per permission, colored by the OS answer. The labels carry the
    // answer too, so the colors are not the only signal.
    const auto setAccess = [](Fl_Box* box, const char* name, bool allowed) {
        if (!box) return;
        const std::string text =
            std::string(name) + (allowed ? ": yes" : ": no");
        box->copy_label(text.c_str());
        box->labelcolor(allowed ? fl_rgb_color(0, 130, 0)
                                : fl_rgb_color(200, 50, 50));
        box->redraw();
    };
    setAccess(m_readAccess, "Read", permissions.readable);
    setAccess(m_writeAccess, "Write", permissions.writable);
    setAccess(m_executeAccess, "Execute", permissions.executable);

    if (m_antivirusStatus) {
        std::string text;
        Fl_Color color = fl_rgb_color(110, 110, 110);
        if (path.empty()) {
            text = "Antivirus: no folder selected.";
        } else if (!permissions.exists) {
            text = "Antivirus: the folder does not exist.";
        } else {
            const AntivirusExclusion::ExclusionStatus av =
                AntivirusExclusion::forPath(path);
            if (!av.available) {
                text = "Antivirus: " + (av.reason.empty()
                                            ? "exclusion status not available."
                                            : av.reason);
            } else if (av.excluded) {
                text = "Antivirus: excluded from " + av.product + ".";
                color = fl_rgb_color(200, 50, 50);
            } else {
                text = "Antivirus: not excluded from " + av.product + ".";
                color = fl_rgb_color(0, 130, 0);
            }
        }
        m_antivirusStatus->copy_label(text.c_str());
        m_antivirusStatus->labelcolor(color);
        m_antivirusStatus->redraw();
    }

    if (!m_pathProtection) return;
    auto& settings = SettingsManager::instance();
    const std::string folder = settings.getProtectedDownloadFolder();
    const bool enabled = settings.getProtectedDownloadEnabled();
    const bool isProtected =
        !folder.empty() && ProtectedDownload::samePath(path, folder);

    std::string note;
    Fl_Color color = fl_rgb_color(110, 110, 110);
    if (isProtected && enabled) {
        note = "Protected folder from Security in use: files here cannot "
               "run until they are copied elsewhere.";
        color = fl_rgb_color(0, 130, 0);
    } else if (isProtected) {
        note = "This is the protected folder. OK turns Security's protection "
               "on for new torrents.";
        color = fl_rgb_color(0, 130, 0);
    } else if (enabled) {
        note = "Security's protected folder is on. Saving this path turns it "
               "off for new torrents.";
        color = fl_rgb_color(150, 110, 0);
    } else if (folder.empty()) {
        note = "No protected folder yet. Create one in the Security window "
               "for a first barrier.";
    } else {
        note = "No protected folder in use. The button switches to the one "
               "from Security.";
    }
    m_pathProtection->copy_label(note.c_str());
    m_pathProtection->labelcolor(color);
    m_pathProtection->redraw();
}

void PreferencesDialog::saveSettings() {
    auto& settings = SettingsManager::instance();

    // General. The field is the path in effect. Choosing the protected folder
    // turns the Security rule on and leaves the ordinary fallback untouched;
    // choosing anything else becomes the ordinary path and turns the rule
    // off, which the note beside the field says before OK is pressed.
    const std::string path =
        m_downloadPath->value() ? m_downloadPath->value() : "";
    const std::string protectedFolder = settings.getProtectedDownloadFolder();
    if (!protectedFolder.empty() &&
        ProtectedDownload::samePath(path, protectedFolder)) {
        settings.setProtectedDownloadEnabled(true);
    } else {
        settings.setDefaultSavePath(path);
        if (settings.getProtectedDownloadEnabled()) {
            settings.setProtectedDownloadEnabled(false);
        }
    }
    settings.setStartWithSystem(m_startWithSystem->value() != 0);
    settings.setMinimizeToTray(m_minimizeToTray->value() != 0);
    settings.setShowPublicIp(m_showPublicIp->value() != 0);

    // Connection
    settings.setListenPort(atoi(m_listenPort->value()));
    settings.setMaxDownloadRate(atoi(m_maxDownloadRate->value()));
    settings.setMaxUploadRate(atoi(m_maxUploadRate->value()));
    settings.setMaxConnections(atoi(m_maxConnections->value()));

    // BitTorrent
    settings.setDHTEnabled(m_enableDHT->value() != 0);
    settings.setPEXEnabled(m_enablePEX->value() != 0);
    settings.setLSDEnabled(m_enableLSD->value() != 0);
    settings.setUPnPEnabled(m_enableUPnP->value() != 0);
    settings.setNATPMPEnabled(m_enableNATPMP->value() != 0);
    settings.setPeerEncryptionPolicy(
        PeerEncryption::normalize(m_peerEncryption->value()));

    saveQueueSettings();

    // Advanced
    settings.setUserAgent(m_userAgent->value());

    std::string blocklistError;
    // IpBlocklist::save validates and records the blocklist keys; both saves
    // rewrite settings.ini atomically, so the general values set above land in
    // the same file.
    if (!IpBlocklist::save(currentBlocklistSettings(), blocklistError)) {
        fl_alert("Could not save the IP blocklist settings:\n%s",
                 blocklistError.c_str());
    }

    std::string proxyError;
    // ProxyConfig::save writes settings.ini too, so the ordinary settings
    // above and the proxy keys are persisted in the same atomic save.
    if (!ProxyConfig::save(currentProxySettings(), proxyError)) {
        fl_alert("Could not save the proxy settings:\n%s", proxyError.c_str());
    }

    std::string networkError;
    if (!NetworkBinding::save(currentNetworkBindingSettings(), networkError)) {
        fl_alert("Could not save the network interface setting:\n%s",
                 networkError.c_str());
    }
    updatePathStatus();
    updateBlocklistStatus();
    updateNetworkStatus();
}

ProxyConfig::Settings PreferencesDialog::currentProxySettings() const {
    ProxyConfig::Settings proxy;
    proxy.type = m_proxyType ? ProxyConfig::normalizeType(m_proxyType->value())
                             : ProxyConfig::Off;
    proxy.host =
        m_proxyHost && m_proxyHost->value() ? m_proxyHost->value() : "";
    proxy.port =
        m_proxyPort && m_proxyPort->value() ? atoi(m_proxyPort->value()) : 0;
    proxy.username = m_proxyUsername && m_proxyUsername->value()
                         ? m_proxyUsername->value()
                         : "";
    proxy.password = m_proxyPassword && m_proxyPassword->value()
                         ? m_proxyPassword->value()
                         : "";
    proxy.killSwitch = m_killSwitch && m_killSwitch->value() != 0;
    return proxy;
}

void PreferencesDialog::updateProxyControls() {
    if (!m_proxyType) return;
    const int type = ProxyConfig::normalizeType(m_proxyType->value());
    const bool enabled = type != ProxyConfig::Off;
    const bool auth = ProxyConfig::requiresAuthentication(type);
    const auto setEnabled = [](Fl_Widget* widget, bool on) {
        if (!widget) return;
        if (on) {
            widget->activate();
        } else {
            widget->deactivate();
        }
    };
    setEnabled(m_proxyHost, enabled);
    setEnabled(m_proxyPort, enabled);
    setEnabled(m_proxyUsername, auth);
    setEnabled(m_proxyPassword, auth);
    setEnabled(m_killSwitch, enabled);
    if (!enabled && m_killSwitch) m_killSwitch->value(0);
}

void PreferencesDialog::populateNetworkInterfaces() {
    if (!m_networkInterface) return;
    m_networkInterface->clear();
    m_networkInterfaceIds.clear();
    m_networkInterface->add("Any interface (default route)");
    m_networkInterfaceIds.push_back(std::string());
    for (const NetworkBinding::Interface& iface :
         NetworkBinding::listInterfaces()) {
        if (iface.id.empty()) continue;
        m_networkInterface->add(iface.label.c_str());
        m_networkInterfaceIds.push_back(iface.id);
    }
}

NetworkBinding::Settings
PreferencesDialog::currentNetworkBindingSettings() const {
    NetworkBinding::Settings binding;
    const int selected = m_networkInterface ? m_networkInterface->value() : -1;
    if (selected >= 0 &&
        static_cast<std::size_t>(selected) < m_networkInterfaceIds.size()) {
        binding.interfaceName =
            m_networkInterfaceIds[static_cast<std::size_t>(selected)];
    }
    return binding;
}

void PreferencesDialog::updateNetworkStatus() {
    if (!m_networkStatus) return;
    const NetworkBinding::Settings binding = currentNetworkBindingSettings();
    Fl_Color color = fl_rgb_color(110, 110, 110);
    std::string text;
    if (binding.interfaceName.empty()) {
        text = "Any interface: torrent traffic uses the system route.";
    } else {
        std::string error;
        if (!NetworkBinding::validate(binding, error)) {
            text = "Network interface: " + error;
            color = fl_rgb_color(200, 50, 50);
        } else {
            const auto interfaces = NetworkBinding::listInterfaces();
            const auto found = std::find_if(
                interfaces.begin(), interfaces.end(),
                [&binding](const NetworkBinding::Interface& iface) {
                    return iface.id == binding.interfaceName;
                });
            if (found == interfaces.end()) {
                text = "Bound to " + binding.interfaceName +
                       ": not present now, so torrent traffic fails closed "
                       "until it exists.";
                color = fl_rgb_color(150, 110, 0);
            } else if (!found->up) {
                text = "Bound to " + found->label +
                       ": the interface is down, so torrent traffic fails "
                       "closed until it comes up.";
                color = fl_rgb_color(150, 110, 0);
            } else {
                text = "Bound to " + found->label +
                       ": incoming and outgoing torrent traffic use only it.";
                color = fl_rgb_color(0, 130, 0);
            }
        }
    }
    m_networkStatus->copy_label(text.c_str());
    m_networkStatus->labelcolor(color);
    m_networkStatus->redraw();
}

IpBlocklist::Settings PreferencesDialog::currentBlocklistSettings() const {
    IpBlocklist::Settings blocklist;
    blocklist.enabled =
        m_ipBlocklistEnabled && m_ipBlocklistEnabled->value() != 0;
    blocklist.path = m_ipBlocklistPath && m_ipBlocklistPath->value()
                         ? m_ipBlocklistPath->value()
                         : "";
    return blocklist;
}

void PreferencesDialog::updateBlocklistControls() {
    const bool enabled =
        m_ipBlocklistEnabled && m_ipBlocklistEnabled->value() != 0;
    const auto setEnabled = [](Fl_Widget* widget, bool on) {
        if (!widget) return;
        if (on) {
            widget->activate();
        } else {
            widget->deactivate();
        }
    };
    setEnabled(m_ipBlocklistPath, enabled);
    setEnabled(m_ipBlocklistBrowse, enabled);
}

void PreferencesDialog::updateBlocklistStatus() {
    if (!m_ipBlocklistStatus) return;
    const IpBlocklist::Settings config = currentBlocklistSettings();
    Fl_Color color = fl_rgb_color(110, 110, 110);
    std::string text;
    if (!config.enabled) {
        text = "IP blocklist: off.";
    } else {
        IpBlocklist::Stats stats;
        std::string error;
        if (IpBlocklist::validate(config, &stats, error)) {
            text = "IP blocklist: " + std::to_string(stats.ranges) +
                   " ranges loaded";
            if (stats.skippedLines > 0) {
                text += " (" + std::to_string(stats.skippedLines) +
                        " lines skipped)";
            }
            text += ".";
            color = fl_rgb_color(0, 130, 0);
        } else {
            text = "IP blocklist: " + error;
            color = fl_rgb_color(200, 50, 50);
        }
    }
    m_ipBlocklistStatus->copy_label(text.c_str());
    m_ipBlocklistStatus->labelcolor(color);
    m_ipBlocklistStatus->redraw();
}

void PreferencesDialog::applySettings() {
    if (validateSettings()) {
        saveSettings();
        fl_message("Settings applied successfully.\nRestart may be required "
                   "for some changes.");
    }
}

bool PreferencesDialog::validateSettings() {
    // Validate port
    int port = atoi(m_listenPort->value());
    if (port < 1024 || port > 65535) {
        fl_alert("Port must be between 1024 and 65535");
        m_tabs->value(m_connectionTab);
        return false;
    }

    // Validate download path
    if (strlen(m_downloadPath->value()) == 0) {
        fl_alert("Download path cannot be empty");
        m_tabs->value(m_generalTab);
        return false;
    }

    // Validate connection limits
    int maxConn = atoi(m_maxConnections->value());
    if (maxConn < 2 || maxConn > 10000) {
        fl_alert("Max connections must be between 2 and 10000");
        m_tabs->value(m_connectionTab);
        return false;
    }

    if (!validateQueueSettings()) return false;

    std::string blocklistError;
    if (!IpBlocklist::validate(currentBlocklistSettings(), nullptr,
                               blocklistError)) {
        updateBlocklistStatus();
        fl_alert("%s", blocklistError.c_str());
        m_tabs->value(m_advancedTab);
        return false;
    }

    std::string proxyError;
    if (!ProxyConfig::validate(currentProxySettings(), proxyError)) {
        fl_alert("%s", proxyError.c_str());
        m_tabs->value(m_connectionTab);
        return false;
    }

    std::string networkError;
    if (!NetworkBinding::validate(currentNetworkBindingSettings(),
                                  networkError)) {
        updateNetworkStatus();
        fl_alert("%s", networkError.c_str());
        m_tabs->value(m_connectionTab);
        return false;
    }

    return true;
}

bool PreferencesDialog::show_modal() {
    m_okClicked = false;
    show();

    while (shown()) {
        Fl::wait();
    }

    return m_okClicked;
}

void PreferencesDialog::generateRandomPort() {
    srand(time(nullptr));
    int port = 49152 + (rand() % (65535 - 49152 + 1));

    std::ostringstream oss;
    oss << port;
    m_listenPort->value(oss.str().c_str());
}

// Static callbacks
void PreferencesDialog::onBrowsePath(Fl_Widget*, void* data) {
    PreferencesDialog* dlg = (PreferencesDialog*)data;

    const char* dir = PathUtils::showDirChooser(
        "Select Default Download Directory", dlg->m_downloadPath->value());
    if (dir) {
        dlg->m_downloadPath->value(dir);
        dlg->updatePathStatus();
    }
}

void PreferencesDialog::onPathChanged(Fl_Widget*, void* data) {
    auto* dlg = static_cast<PreferencesDialog*>(data);
    if (dlg) dlg->updatePathStatus();
}

void PreferencesDialog::onUseProtectedPath(Fl_Widget*, void* data) {
    auto* dlg = static_cast<PreferencesDialog*>(data);
    if (!dlg) return;

    auto& settings = SettingsManager::instance();
    const std::string folder = settings.getProtectedDownloadFolder();
    if (folder.empty()) {
        fl_alert("Create a protected download folder in the Security window "
                 "first.");
        return;
    }

    std::string path;
    std::string error;
    bool ok = false;
    if (ProtectedDownload::exists(folder)) {
        // Re-apply the rule on the way in: a folder that was unprotected by
        // hand should not be offered as protected.
        ok = ProtectedDownload::reseal(folder, error);
        path = folder;
    } else {
        ok = ProtectedDownload::create(folder, path, error);
    }
    if (!ok) {
        fl_alert("The protected folder could not be used:\n%s", error.c_str());
        return;
    }

    dlg->m_downloadPath->value(path.c_str());
    dlg->updatePathStatus();
}

void PreferencesDialog::onProxyTypeChanged(Fl_Widget*, void* data) {
    auto* dlg = static_cast<PreferencesDialog*>(data);
    if (dlg) dlg->updateProxyControls();
}

void PreferencesDialog::onNetworkInterfaceChanged(Fl_Widget*, void* data) {
    auto* dlg = static_cast<PreferencesDialog*>(data);
    if (dlg) dlg->updateNetworkStatus();
}

void PreferencesDialog::onBlocklistToggled(Fl_Widget*, void* data) {
    auto* dlg = static_cast<PreferencesDialog*>(data);
    if (!dlg) return;
    dlg->updateBlocklistControls();
    dlg->updateBlocklistStatus();
}

void PreferencesDialog::onBrowseBlocklist(Fl_Widget*, void* data) {
    auto* dlg = static_cast<PreferencesDialog*>(data);
    if (!dlg) return;
    const char* file = PathUtils::showFileChooser(
        "Select IP Blocklist File", "*", nullptr, Fl_File_Chooser::SINGLE);
    if (!file || !file[0]) return;
    dlg->m_ipBlocklistPath->value(file);
    dlg->m_ipBlocklistEnabled->value(1);
    dlg->updateBlocklistControls();
    dlg->updateBlocklistStatus();
}

void PreferencesDialog::onRandomPort(Fl_Widget*, void* data) {
    PreferencesDialog* dlg = (PreferencesDialog*)data;

    if (dlg->m_randomPort->value()) {
        dlg->generateRandomPort();
        dlg->m_listenPort->deactivate();
    } else {
        dlg->m_listenPort->activate();
    }
}

void PreferencesDialog::onOK(Fl_Widget*, void* data) {
    PreferencesDialog* dlg = (PreferencesDialog*)data;

    if (dlg->validateSettings()) {
        dlg->saveSettings();
        dlg->m_okClicked = true;
        dlg->hide();
    }
}

void PreferencesDialog::onCancel(Fl_Widget*, void* data) {
    PreferencesDialog* dlg = (PreferencesDialog*)data;
    dlg->m_okClicked = false;
    dlg->hide();
}

void PreferencesDialog::onApply(Fl_Widget*, void* data) {
    PreferencesDialog* dlg = (PreferencesDialog*)data;
    dlg->applySettings();
}
