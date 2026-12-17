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

#include "ProxyConfig.h"

/**
 * @brief Preferences window of FTorrent.
 *
 * Organised in tabs:
 * - General: paths and behaviour
 * - Connection: port, speed and connection limits, proxy and kill switch
 * - BitTorrent: DHT, PEX, LSD, UPnP, NAT-PMP and peer encryption policy
 * - Advanced: the user agent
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

    // BitTorrent tab widgets
    Fl_Group* m_bittorrentTab;
    Fl_Check_Button* m_enableDHT;
    Fl_Check_Button* m_enablePEX;
    Fl_Check_Button* m_enableLSD;
    Fl_Check_Button* m_enableUPnP;
    Fl_Check_Button* m_enableNATPMP;
    Fl_Choice* m_peerEncryption;

    // Advanced tab widgets
    Fl_Group* m_advancedTab;
    Fl_Input* m_userAgent;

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

    // Validation
    bool validateSettings();

    // Callbacks
    static void onBrowsePath(Fl_Widget* w, void* data);
    static void onPathChanged(Fl_Widget* w, void* data);
    static void onUseProtectedPath(Fl_Widget* w, void* data);
    static void onRandomPort(Fl_Widget* w, void* data);
    static void onProxyTypeChanged(Fl_Widget* w, void* data);
    static void onOK(Fl_Widget* w, void* data);
    static void onCancel(Fl_Widget* w, void* data);
    static void onApply(Fl_Widget* w, void* data);

    // Helper
    void generateRandomPort();
};

#endif // PREFERENCESDIALOG_H
