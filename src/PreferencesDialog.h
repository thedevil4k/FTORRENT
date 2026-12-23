#ifndef PREFERENCESDIALOG_H
#define PREFERENCESDIALOG_H

#include <FL/Fl_Window.H>
#include <FL/Fl_Tabs.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Int_Input.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Box.H>

#include "IpBlocklist.h"
#include "NetworkBinding.h"
#include "ProxyConfig.h"
#include "QueuePolicy.h"

#include <string>
#include <vector>

/**
 * @brief Preferences window of FTorrent.
 *
 * Organised in tabs:
 * - General: paths and behaviour
 * - Connection: port, speed and connection limits, proxy and kill switch,
 *   and the network interface (VPN) binding
 * - BitTorrent: DHT, PEX, LSD, UPnP, NAT-PMP and peer encryption policy
 * - Queue: active download/seed/total limits and the seed ratio/time limits
 * - Advanced: the user agent and the IP blocklist
 *
 * The provider keys are not here: they have their own window, opened from the
 * shield button in the toolbar. A key decides whether the security checks can
 * ask anyone, so it belongs next to them rather than at the bottom of the
 * settings.
 */
class PreferencesDialog : public Fl_Window {
public:
    PreferencesDialog();
    ~PreferencesDialog();

    // Show dialog and return true if OK was clicked
    bool show_modal();

private:
    // Tabs
    Fl_Tabs* m_tabs;

    // General tab widgets
    Fl_Group* m_generalTab;
    Fl_Input* m_downloadPath;
    Fl_Button* m_browsePath;
    Fl_Box* m_readAccess;
    Fl_Box* m_writeAccess;
    Fl_Box* m_executeAccess;
    Fl_Box* m_antivirusStatus;
    Fl_Button* m_useProtectedPath;
    Fl_Box* m_pathProtection;
    Fl_Check_Button* m_startWithSystem;
    Fl_Check_Button* m_minimizeToTray;
    Fl_Check_Button* m_showPublicIp;

    // Connection tab widgets
    Fl_Group* m_connectionTab;
    Fl_Int_Input* m_listenPort;
    Fl_Check_Button* m_randomPort;
    Fl_Int_Input* m_maxDownloadRate;
    Fl_Int_Input* m_maxUploadRate;
    Fl_Int_Input* m_maxConnections;
    Fl_Choice* m_proxyType;
    Fl_Input* m_proxyHost;
    Fl_Int_Input* m_proxyPort;
    Fl_Input* m_proxyUsername;
    Fl_Secret_Input* m_proxyPassword;
    Fl_Check_Button* m_killSwitch;
    Fl_Box* m_proxyNote;
    Fl_Choice* m_networkInterface;
    Fl_Box* m_networkStatus;
    // Identifier each choice index selects; index 0 is "any interface".
    std::vector<std::string> m_networkInterfaceIds;

    // BitTorrent tab widgets
    Fl_Group* m_bittorrentTab;
    Fl_Check_Button* m_enableDHT;
    Fl_Check_Button* m_enablePEX;
    Fl_Check_Button* m_enableLSD;
    Fl_Check_Button* m_enableUPnP;
    Fl_Check_Button* m_enableNATPMP;
    Fl_Choice* m_peerEncryption;

    // Queue tab widgets
    Fl_Group* m_queueTab;
    Fl_Int_Input* m_maxActiveDownloads;
    Fl_Int_Input* m_maxActiveSeeds;
    Fl_Int_Input* m_maxActiveTorrents;
    Fl_Int_Input* m_seedRatioLimit;
    Fl_Int_Input* m_seedTimeLimit;

    // Advanced tab widgets
    Fl_Group* m_advancedTab;
    Fl_Input* m_userAgent;
    Fl_Check_Button* m_ipBlocklistEnabled;
    Fl_Input* m_ipBlocklistPath;
    Fl_Button* m_ipBlocklistBrowse;
    Fl_Box* m_ipBlocklistStatus;

    // Buttons
    Fl_Button* m_okButton;
    Fl_Button* m_cancelButton;
    Fl_Button* m_applyButton;

    // State
    bool m_okClicked;

    // UI Creation
    void createGeneralTab();
    void createConnectionTab();
    void createBitTorrentTab();
    void createQueueTab();
    void createAdvancedTab();
    void createButtons();

    // Load/Save
    void loadSettings();
    void saveSettings();
    void applySettings();

    // Rewrites the permissions line and the protection note for the path
    // currently in the field. Called on every edit, so it only inspects the
    // path and never writes anything.
    void updatePathStatus();

    // Enables the proxy fields only when a proxy type is selected, and the
    // credentials only for the types that use authentication.
    void updateProxyControls();

    // Reads the proxy fields into the structure ProxyConfig validates/saves.
    ProxyConfig::Settings currentProxySettings() const;

    // Fills the network-interface choice from the interfaces the OS reports.
    void populateNetworkInterfaces();

    // Rewrites the network-interface status line for the selected choice,
    // including whether a bound interface is up, down or absent.
    void updateNetworkStatus();

    // Reads the interface choice into the structure NetworkBinding validates
    // and saves.
    NetworkBinding::Settings currentNetworkBindingSettings() const;

    // Enables the blocklist path controls only while the blocklist is on.
    void updateBlocklistControls();

    // Rewrites the blocklist status line for the configuration currently in
    // the widgets, including the parsed range count or the load error.
    void updateBlocklistStatus();

    // Reads the blocklist widgets into the structure IpBlocklist validates and
    // saves.
    IpBlocklist::Settings currentBlocklistSettings() const;

    // Reads the queue widgets into the structure QueuePolicy validates and
    // saves. Values are as entered; QueuePolicy::normalized() clamps them.
    QueuePolicy::Settings currentQueueSettings() const;
    // The Queue tab's three halves live in PreferencesDialogQueue.cpp: loading
    // saved values into the fields, saving them and validating them.
    void loadQueueSettings();
    void saveQueueSettings();
    bool validateQueueSettings();

    // Validation
    bool validateSettings();

    // Callbacks
    static void onBrowsePath(Fl_Widget* w, void* data);
    static void onPathChanged(Fl_Widget* w, void* data);
    static void onUseProtectedPath(Fl_Widget* w, void* data);
    static void onRandomPort(Fl_Widget* w, void* data);
    static void onProxyTypeChanged(Fl_Widget* w, void* data);
    static void onNetworkInterfaceChanged(Fl_Widget* w, void* data);
    static void onBlocklistToggled(Fl_Widget* w, void* data);
    static void onBrowseBlocklist(Fl_Widget* w, void* data);
    static void onOK(Fl_Widget* w, void* data);
    static void onCancel(Fl_Widget* w, void* data);
    static void onApply(Fl_Widget* w, void* data);

    // Helper
    void generateRandomPort();
};

#endif // PREFERENCESDIALOG_H
