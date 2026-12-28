#include "AddTorrentDialog.h"
#include "FolderAccess.h"
#include "ProtectedDownload.h"
#include "SettingsManager.h"

#include <FL/Fl.H>

#include <string>

// The Save to row of Add Torrent: what the chosen folder allows, and whether
// it is the sealed protected folder. Kept in its own file so the dialog's main
// translation unit stays under the source-size limit.

void AddTorrentDialog::updateSavePathStatus() {
    if (!m_savePathPermissions) return;

    const std::string path = m_savePathInput && m_savePathInput->value()
                                 ? m_savePathInput->value()
                                 : "";
    const FolderAccess::Permissions permissions = FolderAccess::inspect(path);

    std::string line;
    if (path.empty()) {
        line = "Permissions: no folder selected.";
    } else if (!permissions.exists) {
        line = "Permissions: the folder does not exist.";
    } else {
        std::string allowed;
        const auto add = [&allowed](const char* name) {
            if (!allowed.empty()) allowed += ", ";
            allowed += name;
        };
        if (permissions.readable) add("read");
        if (permissions.writable) add("write");
        if (permissions.executable) {
            add(permissions.isDirectory ? "enter" : "execute");
        }
        if (allowed.empty()) allowed = "none";
        line = "Permissions: " + allowed;
        line += permissions.isDirectory ? " (folder)" : " (file)";
        if (permissions.isDirectory) {
            line += permissions.filesRunnable
                        ? " - files here can run"
                        : " - files here cannot run";
        } else if (!permissions.executable) {
            line += " - execute denied";
        }
    }
    m_savePathPermissions->copy_label(line.c_str());
    m_savePathPermissions->labelcolor(permissions.exists || path.empty()
                                          ? FL_FOREGROUND_COLOR
                                          : fl_rgb_color(200, 100, 0));
    m_savePathPermissions->redraw();

    if (!m_savePathProtection) return;
    const std::string folder =
        SettingsManager::instance().getProtectedDownloadFolder();
    const bool isProtected =
        !folder.empty() && ProtectedDownload::samePath(path, folder);
    if (isProtected && !permissions.filesRunnable) {
        m_savePathProtection->copy_label(
            "Protected folder: files here cannot run.");
        m_savePathProtection->labelcolor(fl_rgb_color(0, 130, 0));
    } else if (isProtected) {
        m_savePathProtection->copy_label(
            "Protected folder is not sealed: a file here could still run. "
            "Repair it in the Security window.");
        m_savePathProtection->labelcolor(fl_rgb_color(200, 50, 50));
    } else if (folder.empty()) {
        m_savePathProtection->copy_label(
            "No protected folder: a downloaded program could run from here.");
        m_savePathProtection->labelcolor(fl_rgb_color(150, 110, 0));
    } else {
        m_savePathProtection->copy_label(
            "Not the protected folder: a downloaded program could run here.");
        m_savePathProtection->labelcolor(fl_rgb_color(150, 110, 0));
    }
    m_savePathProtection->redraw();
}

void AddTorrentDialog::onSavePathChanged(Fl_Widget*, void* data) {
    auto* dlg = static_cast<AddTorrentDialog*>(data);
    if (dlg) dlg->updateSavePathStatus();
}
