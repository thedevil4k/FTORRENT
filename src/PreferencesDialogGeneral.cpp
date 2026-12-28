#include "PreferencesDialog.h"
#include "AntivirusExclusion.h"
#include "FolderAccess.h"
#include "ProtectedDownload.h"
#include "SettingsManager.h"

#include <FL/fl_ask.H>

#include <string>

// The General tab's permission and protection status. Kept in its own file so
// PreferencesDialog.cpp stays under the source-size limit; all members belong
// to the one PreferencesDialog class.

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
    // Entering a folder and running a file in it are different OS answers:
    // the sealed folder stays enterable while a file dropped in it cannot run.
    setAccess(m_executeAccess, "Enter folder", permissions.executable);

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
    std::string sealError;
    const bool verified =
        !isProtected ||
        (ProtectedDownload::defaultSavePath(sealError) == folder &&
         sealError.empty());
    if (isProtected && !verified) {
        note = "Protected folder is not sealed (" + sealError +
               "). Re-seal it in the Security window.";
        color = fl_rgb_color(200, 50, 50);
    } else if (isProtected && enabled) {
        note = "Protected folder from Security in use: files here cannot "
               "run until they are copied elsewhere.";
        color = fl_rgb_color(0, 130, 0);
    } else if (isProtected) {
        note = "This is the protected folder. OK turns Security's "
               "protection on for new torrents.";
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
        // If the folder was unprotected by hand, send the user to the Security
        // window rather than silently stripping execute permission from files
        // that may already be there.
        if (!ProtectedDownload::defaultSavePath(error).empty() &&
            error.empty()) {
            ok = true;
            path = folder;
        } else {
            fl_alert("The protected folder could not be used:\n%s\n\n"
                     "Open the Security window to repair it.",
                     error.c_str());
            return;
        }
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
