#ifndef SECURITYDIALOG_H
#define SECURITYDIALOG_H

#include <FL/Fl_Window.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Button.H>
#include <FL/Fl_Box.H>
#include <FL/Fl_Output.H>
#include <FL/Fl_Secret_Input.H>
#include <FL/Fl_Image.H>

#include "SecurityKeys.h"

/**
 * @brief The security window: the provider keys and what they allow.
 *
 * It used to be a tab buried in Preferences. The keys decide whether a shield
 * click can ask anyone at all, so they now have their own button in the toolbar
 * and an icon the user already associates with the feature.
 *
 * The window stores the provider keys and the protected download folder. It
 * never runs a lookup and never uploads anything; both of those stay explicit
 * actions on the surfaces that show a file (a shield click, and the optional
 * upload beside a quarantined file).
 *
 * It also names the files the keys live in. A user who wants to back a key up,
 * inspect it or delete it by hand no longer has to guess where the app put it.
 */
class SecurityDialog : public Fl_Window {
public:
    SecurityDialog();
    ~SecurityDialog() override;

    // Show the window and wait for Close. Returns true when a key changed, so
    // a caller can refresh whatever displays the provider state.
    bool show_modal();

private:
    Fl_Group* m_body;
    Fl_Secret_Input* m_virusTotalKey;
    Fl_Button* m_getVirusTotalKey;
    Fl_Button* m_saveVirusTotalKey;
    Fl_Button* m_clearVirusTotalKey;
    Fl_Secret_Input* m_malwareBazaarKey;
    Fl_Button* m_getBazaarKey;
    Fl_Button* m_saveBazaarKey;
    Fl_Button* m_clearBazaarKey;
    Fl_Box* m_keyStatus;
    Fl_Output* m_virusTotalPath;
    Fl_Output* m_bazaarPath;
    Fl_Box* m_uploadNote;
    Fl_Check_Button* m_useProtectedDownload;
    Fl_Box* m_protectedNote;
    Fl_Input* m_protectedPath;
    Fl_Button* m_chooseProtectedFolder;
    Fl_Button* m_createProtectedFolder;
    Fl_Button* m_elevateProtectedFolder;
    Fl_Box* m_elevationNote;
    Fl_Button* m_closeButton;

    // Runtime provider logos from assets/. Owned here because Fl_Box and
    // Fl_Button only borrow the image they draw.
    Fl_Image* m_virusTotalLogo = nullptr;
    Fl_Image* m_bazaarLogo = nullptr;
    Fl_Image* m_virusTotalButtonLogo = nullptr;
    Fl_Image* m_bazaarButtonLogo = nullptr;

    bool m_changed = false;

    void createUI();
    void loadKeys();
    void refreshKeyStatus();
    void loadProtectedFolder();
    void refreshProtectedFolder();
    // Stores one field when it holds a key. Returns false only when the write
    // failed; an empty field is a no-op.
    bool storeKey(SecurityKeys::Provider provider, Fl_Input* field);
    void saveKeyFromField(SecurityKeys::Provider provider, Fl_Input* field);
    void clearKeyFor(SecurityKeys::Provider provider, Fl_Input* field);

    static void onSaveVirusTotalKey(Fl_Widget* w, void* data);
    static void onClearVirusTotalKey(Fl_Widget* w, void* data);
    static void onSaveBazaarKey(Fl_Widget* w, void* data);
    static void onClearBazaarKey(Fl_Widget* w, void* data);
    static void onGetVirusTotalKey(Fl_Widget* w, void* data);
    static void onGetBazaarKey(Fl_Widget* w, void* data);
    static void onToggleProtectedFolder(Fl_Widget* w, void* data);
    static void onChooseProtectedFolder(Fl_Widget* w, void* data);
    static void onCreateProtectedFolder(Fl_Widget* w, void* data);
    static void onElevateProtectedFolder(Fl_Widget* w, void* data);
    static void onClose(Fl_Widget* w, void* data);
};

#endif // SECURITYDIALOG_H
