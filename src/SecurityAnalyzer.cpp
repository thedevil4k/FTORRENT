#include "SecurityAnalyzer.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

std::string lowerAscii(std::string text) {
    for (char& ch : text) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return text;
}

std::string baseName(const std::string& path) {
    const std::size_t separator = path.find_last_of("/\\");
    return separator == std::string::npos ? path : path.substr(separator + 1);
}

bool hasSeparator(const std::string& path) {
    return path.find_first_of("/\\") != std::string::npos;
}

bool isAbsoluteLike(const std::string& path) {
    if (path.empty()) return false;
    if (path[0] == '/' || path[0] == '\\') return true;
    // A Windows drive letter, absolute or drive-relative (C:foo).
    return path.size() >= 2 &&
           std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':';
}

bool isUncLike(const std::string& path) {
    return path.size() >= 2 && ((path[0] == '\\' && path[1] == '\\') ||
                                (path[0] == '/' && path[1] == '/'));
}

bool hasTraversal(const std::string& path) {
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find_first_of("/\\", start);
        const std::size_t length =
            (end == std::string::npos ? path.size() : end) - start;
        if (length == 2 && path[start] == '.' && path[start + 1] == '.') {
            return true;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}

bool hasTrailingDotOrSpace(const std::string& base) {
    if (base.empty()) return false;
    const char last = base.back();
    return last == '.' || last == ' ';
}

bool isReservedWindowsName(const std::string& base) {
    std::string stem = lowerAscii(base);
    const std::size_t dot = stem.find('.');
    // Keep the part before the extension; resize only ever shortens here.
    if (dot != std::string::npos && stem.size() > dot) stem.resize(dot);
    if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") {
        return true;
    }
    if (stem.size() == 4 && stem[3] >= '1' && stem[3] <= '9') {
        return (stem.compare(0, 3, "com") == 0) ||
               (stem.compare(0, 3, "lpt") == 0);
    }
    return false;
}

bool containsBidiControl(const std::string& text) {
    // UTF-8 encodings of the bidi controls that can visually reorder a name:
    // U+202A..U+202E, U+2066..U+2069, U+200E/U+200F and U+061C.
    static const unsigned char sequences[][3] = {
        {0xE2, 0x80, 0xAA}, {0xE2, 0x80, 0xAB}, {0xE2, 0x80, 0xAC},
        {0xE2, 0x80, 0xAD}, {0xE2, 0x80, 0xAE}, {0xE2, 0x80, 0x8E},
        {0xE2, 0x80, 0x8F}, {0xE2, 0x81, 0xA6}, {0xE2, 0x81, 0xA7},
        {0xE2, 0x81, 0xA8}, {0xE2, 0x81, 0xA9}};
    for (const auto& sequence : sequences) {
        if (text.find(reinterpret_cast<const char*>(sequence), 0, 3) !=
            std::string::npos) {
            return true;
        }
    }
    // U+061C ARABIC LETTER MARK.
    return text.find("\xD8\x9C", 2) != std::string::npos;
}

bool containsAsciiControl(const std::string& text) {
    for (unsigned char byte : text) {
        if (byte < 0x20 || byte == 0x7f) return true;
    }
    return false;
}

bool hasNonAscii(const std::string& text) {
    for (unsigned char byte : text) {
        if (byte >= 0x80) return true;
    }
    return false;
}

bool extensionIn(const std::string& extension,
                 std::initializer_list<const char*> list) {
    for (const char* item : list) {
        if (extension == item) return true;
    }
    return false;
}

bool hasDoubleExtension(const std::string& path) {
    const std::string extension = SecurityAnalyzer::extensionLower(path);
    if (!SecurityAnalyzer::isExecutablePath(path) &&
        !SecurityAnalyzer::isInstallerPath(path) &&
        !SecurityAnalyzer::isScriptPath(path) &&
        !SecurityAnalyzer::isShortcutPath(path) &&
        !SecurityAnalyzer::isMacroDocumentPath(path)) {
        return false;
    }

    const std::string base = baseName(path);
    const std::size_t lastDot = base.find_last_of('.');
    if (lastDot == std::string::npos || lastDot == 0) return false;
    const std::size_t previousDot = base.find_last_of('.', lastDot - 1);
    // A leading dot is a hidden-file marker, not a second extension.
    return previousDot != std::string::npos && previousDot > 0;
}

std::string previousExtension(const std::string& path) {
    const std::string base = baseName(path);
    const std::size_t lastDot = base.find_last_of('.');
    if (lastDot == std::string::npos || lastDot == 0) return {};
    const std::size_t previousDot = base.find_last_of('.', lastDot - 1);
    if (previousDot == std::string::npos) return {};
    return lowerAscii(base.substr(previousDot, lastDot - previousDot));
}

// Words that name an activation or cracking tool, or the way one is
// distributed. They are matched on word boundaries, so "serial" does not fire
// on "serialize" and "kms" does not fire inside "kmspico"; the longer entry is
// the one that matches there. A publisher who writes one of these in a name is
// telling the user what the file is for, which is exactly the kind of warning
// a metadata-only analysis can give.
const char* const kSuspiciousKeywords[] = {
    "crack",        "cracked",      "keygen",  "patch",   "activator",
    "activador",    "serial",       "nulled",  "warez",   "hacktool",
    "bypass",       "kms",          "kmsauto", "autokms", "kmspico",
    "preactivated", "pre-activated"};

bool containsSuspiciousKeyword(const std::string& text,
                               std::string* matched = nullptr) {
    const std::string lower = lowerAscii(text);
    for (const char* keyword : kSuspiciousKeywords) {
        const std::string word(keyword);
        std::size_t pos = lower.find(word);
        while (pos != std::string::npos) {
            const bool leftOk =
                pos == 0 ||
                !std::isalnum(static_cast<unsigned char>(lower[pos - 1]));
            const std::size_t after = pos + word.size();
            const bool rightOk =
                after >= lower.size() ||
                !std::isalnum(static_cast<unsigned char>(lower[after]));
            if (leftOk && rightOk) {
                if (matched) *matched = word;
                return true;
            }
            pos = lower.find(word, pos + 1);
        }
    }
    return false;
}

bool isLongPath(const std::string& path) {
    if (path.size() > 240) return true;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find_first_of("/\\", start);
        const std::size_t length =
            (end == std::string::npos ? path.size() : end) - start;
        if (length > 255) return true;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}

RiskLevel riskForSeverity(Severity severity) {
    switch (severity) {
        case Severity::Low:
            return RiskLevel::Low;
        case Severity::Medium:
            return RiskLevel::Medium;
        case Severity::High:
            return RiskLevel::High;
        case Severity::Critical:
            return RiskLevel::Critical;
        case Severity::Info:
        default:
            return RiskLevel::Unknown;
    }
}

bool isSuspiciousNameCode(FindingCode code) {
    switch (code) {
        case FindingCode::DoubleExtension:
        case FindingCode::RtlOverride:
        case FindingCode::ControlCharacter:
        case FindingCode::NonAsciiExtension:
        case FindingCode::PathTraversal:
        case FindingCode::AbsolutePath:
        case FindingCode::UncPath:
        case FindingCode::ReservedName:
        case FindingCode::TrailingDotOrSpace:
        case FindingCode::HiddenFile:
        case FindingCode::AutorunFile:
        case FindingCode::SystemMetadataFile:
        case FindingCode::SuspiciousKeyword:
        case FindingCode::LongPath:
            return true;
        default:
            return false;
    }
}

std::string joinParts(const std::vector<std::string>& parts) {
    std::ostringstream out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out << ", ";
        out << parts[i];
    }
    return out.str();
}

std::string countLabel(int count, const char* singular, const char* plural) {
    return std::to_string(count) + " " + (count == 1 ? singular : plural);
}

void addTag(std::vector<std::string>& tags, const char* tag) {
    for (const std::string& existing : tags) {
        if (existing == tag) return;
    }
    tags.emplace_back(tag);
}

// The end of a title, ignoring the padding publishers add after the file name
// (apibay pads with spaces) and a closing bracket that wraps it
// ("[repack.zip]"). Returns the offset just past the last character that can
// belong to a name.
std::size_t titlePathEnd(const std::string& title) {
    std::size_t end = title.size();
    while (end > 0) {
        const char last = title[end - 1];
        if (std::isspace(static_cast<unsigned char>(last)) || last == ']' ||
            last == ')') {
            --end;
        } else {
            break;
        }
    }
    return end;
}

} // namespace

bool SecurityAnalyzer::isExecutablePath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension,
                       {".exe", ".com", ".scr", ".pif", ".cpl", ".dll", ".sys",
                        ".appimage", ".run", ".jar", ".class", ".elf"});
}

bool SecurityAnalyzer::isInstallerPath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension, {".msi", ".msix", ".appx", ".msu", ".pkg",
                                   ".deb", ".rpm", ".apk"});
}

bool SecurityAnalyzer::isScriptPath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension,
                       {".bat", ".cmd",  ".ps1",         ".psm1",   ".vbs",
                        ".vbe", ".js",   ".jse",         ".wsf",    ".wsh",
                        ".hta", ".reg",  ".sh",          ".bash",   ".zsh",
                        ".py",  ".pyw",  ".pl",          ".rb",     ".php",
                        ".lua", ".scpt", ".applescript", ".command"});
}

bool SecurityAnalyzer::isShortcutPath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension, {".lnk", ".url", ".desktop"});
}

bool SecurityAnalyzer::isMacroDocumentPath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension, {".docm", ".dotm", ".xlsm", ".xltm", ".xlam",
                                   ".pptm", ".potm", ".ppsm"});
}

bool SecurityAnalyzer::isArchivePath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension,
                       {".zip", ".rar", ".7z", ".tar", ".gz", ".bz2", ".xz",
                        ".zst", ".cab", ".arj", ".lzh", ".lha"});
}

bool SecurityAnalyzer::isDiskImagePath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension, {".iso", ".img", ".vhd", ".vhdx", ".vmdk",
                                   ".dmg", ".wim", ".esd"});
}

bool SecurityAnalyzer::isOpaqueDataPath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension, {".bin", ".dat", ".pak", ".sav", ".rom"});
}

bool SecurityAnalyzer::isDiscImagePath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension, {".iso", ".dmg", ".img"});
}

bool SecurityAnalyzer::isVideoPath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension,
                       {".mp4",  ".m4v",  ".mkv", ".avi",  ".mov",  ".wmv",
                        ".flv",  ".webm", ".mpg", ".mpeg", ".m2ts", ".mts",
                        ".vob",  ".ogv",  ".3gp", ".3g2",  ".divx", ".rm",
                        ".rmvb", ".asf",  ".f4v", ".mxf"});
}

bool SecurityAnalyzer::isNativeExecutablePath(const std::string& path) {
    const std::string extension = extensionLower(path);
    return extensionIn(extension, {".exe", ".com", ".scr", ".pif", ".cpl",
                                   ".appimage", ".run", ".elf"});
}

bool SecurityAnalyzer::titleSuggestsArchive(const std::string& title) {
    // Only the end of the title is looked at: an archive named in the middle
    // says little about what the torrent actually contains.
    const std::size_t end = titlePathEnd(title);
    return end > 0 && isArchivePath(title.substr(0, end));
}

bool SecurityAnalyzer::titleSuggestsDiscImage(const std::string& title) {
    const std::size_t end = titlePathEnd(title);
    return end > 0 && isDiscImagePath(title.substr(0, end));
}

bool SecurityAnalyzer::titleSuggestsNativeExecutable(const std::string& title) {
    const std::size_t end = titlePathEnd(title);
    return end > 0 && isNativeExecutablePath(title.substr(0, end));
}

std::string SecurityAnalyzer::extensionLower(const std::string& path) {
    const std::size_t separator = path.find_last_of("/\\");
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string::npos ||
        (separator != std::string::npos && dot < separator)) {
        return {};
    }

    std::string extension = path.substr(dot);
    for (char& ch : extension) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return extension;
}

bool SecurityAnalyzer::isRunnable(const SecurityFile& file) {
    if (file.padFile) return false;
    // Opaque data is what an installer reads, not a program. Some torrents
    // carry the executable bit on every payload file; accepting it here would
    // turn a .bin back into an executable the file list never runs.
    if (isOpaqueDataPath(file.path)) return false;
    if (file.executable) return true;
    return isExecutablePath(file.path) || isInstallerPath(file.path) ||
           isScriptPath(file.path) || isShortcutPath(file.path) ||
           isMacroDocumentPath(file.path);
}

FileAssessment SecurityAnalyzer::assessFile(const SecurityFile& file) {
    FileAssessment assessment;
    if (file.padFile || file.path.empty()) return assessment;

    const std::string base = baseName(file.path);
    const std::string extension = extensionLower(file.path);
    const bool script = isScriptPath(file.path);
    const bool shortcut = isShortcutPath(file.path);
    const bool macro = isMacroDocumentPath(file.path);
    const bool installer = isInstallerPath(file.path);
    const bool opaque = isOpaqueDataPath(file.path);
    const bool executable =
        !opaque && (isExecutablePath(file.path) || file.executable);
    const bool archive = isArchivePath(file.path);
    const bool disk = isDiskImagePath(file.path);
    const bool runnable =
        script || shortcut || macro || installer || executable;
    assessment.runnable = runnable;

    std::vector<Finding>& findings = assessment.findings;
    const auto add = [&](FindingCode code, Severity severity,
                         std::string detail) {
        Finding finding;
        finding.code = code;
        finding.severity = severity;
        finding.fileIndex = file.fileIndex;
        finding.detail = std::move(detail);
        findings.push_back(std::move(finding));
    };

    if (script) {
        add(FindingCode::Script, Severity::High, base);
    } else if (shortcut) {
        add(FindingCode::Shortcut, Severity::High, base);
    } else if (macro) {
        add(FindingCode::MacroDocument, Severity::High, base);
    } else if (installer) {
        add(FindingCode::Installer, Severity::Medium, base);
    } else if (executable) {
        add(FindingCode::Executable, Severity::Medium, base);
    }
    if (archive) {
        add(FindingCode::Archive, Severity::Medium, base);
    }
    if (disk) {
        add(FindingCode::DiskImage, Severity::Medium, base);
    }

    if (hasTraversal(file.path)) {
        add(FindingCode::PathTraversal, Severity::Critical, file.path);
    }
    if (file.absolutePath || isAbsoluteLike(file.path)) {
        add(isUncLike(file.path) ? FindingCode::UncPath
                                 : FindingCode::AbsolutePath,
            Severity::Critical, file.path);
    }
    if (isReservedWindowsName(base)) {
        add(FindingCode::ReservedName, Severity::High, base);
    }
    if (hasTrailingDotOrSpace(base)) {
        add(FindingCode::TrailingDotOrSpace, Severity::Medium, base);
    }
    if (isLongPath(file.path)) {
        add(FindingCode::LongPath, Severity::Medium, file.path);
    }

    if (hasDoubleExtension(file.path)) {
        add(FindingCode::DoubleExtension, Severity::Critical,
            base + " (looks like " + previousExtension(file.path) +
                ", runs as " + extension + ")");
    }
    if (containsBidiControl(file.path)) {
        add(FindingCode::RtlOverride, Severity::Critical, base);
    }
    if (containsAsciiControl(file.path)) {
        add(FindingCode::ControlCharacter, Severity::High, base);
    }
    if (hasNonAscii(extension)) {
        add(FindingCode::NonAsciiExtension, Severity::High, base);
    }

    const bool hidden = file.hidden || (!base.empty() && base[0] == '.');
    if (hidden) {
        add(FindingCode::HiddenFile, Severity::Low, base);
    }
    if (lowerAscii(base) == "autorun.inf") {
        add(FindingCode::AutorunFile, Severity::High, base);
    }
    if (lowerAscii(base) == "desktop.ini" || lowerAscii(base) == "thumbs.db") {
        add(FindingCode::SystemMetadataFile, Severity::Low, base);
    }
    std::string keyword;
    if (containsSuspiciousKeyword(base, &keyword)) {
        // On its own a word is only context. On a file that can run, or inside
        // a container that hides what will run after extraction, it is a
        // meaningful warning: that is the shape a bundled activator takes.
        const Severity severity =
            (runnable || archive || disk) ? Severity::High : Severity::Low;
        add(FindingCode::SuspiciousKeyword, severity,
            base + " (mentions \"" + keyword + "\")");
    }

    if (file.symlink || !file.symlinkPath.empty()) {
        std::string detail =
            base + " -> " +
            (file.symlinkPath.empty() ? "unknown target" : file.symlinkPath);
        if (isAbsoluteLike(file.symlinkPath) ||
            hasTraversal(file.symlinkPath)) {
            detail = base + " -> " + file.symlinkPath +
                     " (target is outside the torrent)";
        }
        add(FindingCode::Symlink, Severity::Critical, detail);
    }

    if (runnable && file.size == 0) {
        add(FindingCode::ZeroByteExecutable, Severity::High, base);
    } else if (runnable && file.size > 0 && file.size < 512) {
        add(FindingCode::SizeTypeMismatch, Severity::Medium, base);
    }
    if (runnable && !hasSeparator(file.path)) {
        add(FindingCode::RootExecutable, Severity::Medium, base);
    }

    // Hidden and "crack/keygen" names are only context on their own. Next to
    // something that can run, they are a meaningful warning.
    if (runnable) {
        for (Finding& finding : findings) {
            if (finding.code == FindingCode::HiddenFile ||
                finding.code == FindingCode::SuspiciousKeyword) {
                finding.severity = Severity::High;
            }
        }
    }

    for (const Finding& finding : findings) {
        const RiskLevel risk = riskForSeverity(finding.severity);
        if (risk > assessment.level) assessment.level = risk;
    }
    if (assessment.level == RiskLevel::Unknown && !opaque) {
        assessment.level = RiskLevel::Low;
    }

    std::vector<std::string>& tags = assessment.tags;
    if (script) addTag(tags, "SCRIPT");
    else if (shortcut) addTag(tags, "LNK");
    else if (macro) addTag(tags, "MACRO");
    else if (installer) addTag(tags, "INSTALLER");
    else if (executable) addTag(tags, "EXE");
    if (archive) addTag(tags, "ARCHIVE");
    if (disk) addTag(tags, "DISK");
    if (file.encrypted) addTag(tags, "ENCRYPTED");

    for (const Finding& finding : findings) {
        switch (finding.code) {
            case FindingCode::DoubleExtension:
                addTag(tags, "DOUBLE EXT");
                break;
            case FindingCode::RtlOverride:
                addTag(tags, "RTL");
                break;
            case FindingCode::ControlCharacter:
                addTag(tags, "CONTROL");
                break;
            case FindingCode::NonAsciiExtension:
                addTag(tags, "NON-ASCII");
                break;
            case FindingCode::PathTraversal:
            case FindingCode::AbsolutePath:
            case FindingCode::UncPath:
            case FindingCode::ReservedName:
            case FindingCode::TrailingDotOrSpace:
            case FindingCode::LongPath:
                addTag(tags, "PATH");
                break;
            case FindingCode::HiddenFile:
                addTag(tags, "HIDDEN");
                break;
            case FindingCode::AutorunFile:
                addTag(tags, "AUTORUN");
                break;
            case FindingCode::SystemMetadataFile:
                addTag(tags, "SYSTEM");
                break;
            case FindingCode::SuspiciousKeyword:
                addTag(tags, "SUSPICIOUS");
                break;
            case FindingCode::Symlink:
                addTag(tags, "SYMLINK");
                break;
            case FindingCode::RootExecutable:
                addTag(tags, "ROOT");
                break;
            case FindingCode::ZeroByteExecutable:
            case FindingCode::SizeTypeMismatch:
                addTag(tags, "SIZE");
                break;
            default:
                break;
        }
    }

    return assessment;
}

SecurityReport SecurityAnalyzer::analyze(const std::vector<SecurityFile>& files,
                                         const std::string& title) {
    SecurityReport report;
    bool shaIsRunnable = false;
    bool hasOpaqueUnknown = false;

    // The title is written by the publisher, so it cannot prove anything. But
    // when it names an activation or cracking tool it is a warning about the
    // whole release, and no file name has to repeat it for that to be true.
    bool titleKeyword = false;
    if (!title.empty()) {
        std::string word;
        if (containsSuspiciousKeyword(title, &word)) {
            titleKeyword = true;
            Finding finding;
            finding.code = FindingCode::SuspiciousTitleKeyword;
            finding.severity = Severity::High;
            finding.fileIndex = -1;
            finding.detail = "title mentions \"" + word + "\"";
            report.findings.push_back(finding);
            report.level = RiskLevel::High;
        }
    }

    const std::string noList =
        titleKeyword
            ? "The torrent title names an activation or cracking tool. No "
              "file list is available, so the rest is unknown."
            : "No file list available. Metadata risk is unknown.";
    if (files.empty()) {
        report.summary = noList;
        return report;
    }

    for (const SecurityFile& file : files) {
        if (file.padFile) continue;
        ++report.files;

        const FileAssessment assessment = assessFile(file);
        if (assessment.level == RiskLevel::Unknown) hasOpaqueUnknown = true;
        for (const Finding& finding : assessment.findings) {
            report.findings.push_back(finding);
        }
        if (assessment.level > report.level) report.level = assessment.level;

        if (!isOpaqueDataPath(file.path) &&
            (isExecutablePath(file.path) || isInstallerPath(file.path) ||
             file.executable)) {
            ++report.executables;
        }
        if (isScriptPath(file.path)) ++report.scripts;
        if (isArchivePath(file.path)) ++report.archives;
        if (isDiscImagePath(file.path)) ++report.discImages;
        if (isVideoPath(file.path)) ++report.videos;
        if (isNativeExecutablePath(file.path)) ++report.nativeExecutables;
        if (file.encrypted) ++report.encrypted;
        if (isShortcutPath(file.path)) ++report.shortcuts;
        if (file.symlink || !file.symlinkPath.empty()) ++report.symlinks;

        // The whole-file hash the metadata carries, so every surface can show
        // it in the small print. A file that can run is the one whose hash
        // matters, so it wins over whatever came first.
        if (file.sha256Complete && !file.sha256.empty()) {
            const bool runnable = isRunnable(file);
            if (report.sha256.empty() || (runnable && !shaIsRunnable)) {
                report.sha256 = file.sha256;
                report.sha256Path = file.path;
                shaIsRunnable = runnable;
            }
        }

        bool suspiciousName = false;
        for (const Finding& finding : assessment.findings) {
            if (isSuspiciousNameCode(finding.code)) {
                suspiciousName = true;
                break;
            }
        }
        if (suspiciousName) ++report.suspiciousNameCount;
    }

    if (report.files == 0) {
        // Pad files only: there is no content to judge. A title keyword still
        // stands, because it is a statement about the release itself.
        if (!titleKeyword) report.level = RiskLevel::Unknown;
        report.summary = noList;
        return report;
    }

    if (report.executables >= 3) {
        Finding finding;
        finding.code = FindingCode::ManyExecutables;
        finding.severity =
            report.executables >= 6 ? Severity::High : Severity::Medium;
        finding.fileIndex = -1;
        finding.detail = countLabel(report.executables, "executable file",
                                    "executable files");
        report.findings.push_back(finding);
        const RiskLevel risk = riskForSeverity(finding.severity);
        if (risk > report.level) report.level = risk;
    }

    if (report.findings.empty()) {
        if (hasOpaqueUnknown) {
            // Nothing could be read from a name alone, and at least one file
            // is a data container nobody looked inside. Low would be a guess.
            report.level = RiskLevel::Unknown;
            report.summary =
                "Opaque data files: their contents are not inspected, so the "
                "risk is unknown.";
        } else {
            report.level = RiskLevel::Low;
            report.summary = "No known indicators in file names or metadata.";
        }
        return report;
    }

    std::vector<std::string> parts;
    if (report.executables > 0) {
        parts.push_back(
            countLabel(report.executables, "executable", "executables"));
    }
    if (report.scripts > 0) {
        parts.push_back(countLabel(report.scripts, "script", "scripts"));
    }
    if (report.archives > 0) {
        parts.push_back(countLabel(report.archives, "archive", "archives"));
    }
    if (report.shortcuts > 0) {
        parts.push_back(countLabel(report.shortcuts, "shortcut", "shortcuts"));
    }
    if (report.symlinks > 0) {
        parts.push_back(countLabel(report.symlinks, "symlink", "symlinks"));
    }
    if (report.suspiciousNameCount > 0) {
        parts.push_back(countLabel(report.suspiciousNameCount,
                                   "suspicious name", "suspicious names"));
    }
    if (parts.empty()) {
        parts.push_back(countLabel(static_cast<int>(report.findings.size()),
                                   "metadata finding", "metadata findings"));
    }

    std::string summary = joinParts(parts) + ".";
    if (titleKeyword) {
        summary = "Title names an activation or cracking tool. " + summary;
    }
    if (report.level == RiskLevel::Critical ||
        report.level == RiskLevel::High) {
        summary += " Review before downloading.";
    } else if (report.level == RiskLevel::Medium) {
        summary += " Review before running.";
    } else {
        summary += " Low-risk indicators only.";
    }
    report.summary = std::move(summary);
    return report;
}

std::vector<std::string>
SecurityAnalyzer::tagsForFile(const SecurityFile& file) {
    return assessFile(file).tags;
}
