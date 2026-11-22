#include "SecurityAnalyzer.h"

#include <string>

// How a finding is worded. Kept in its own file because it is the one part of
// the analyzer that answers a different question: what a finding is called,
// never which finding it is.

std::string SecurityAnalyzer::findingTitle(FindingCode code) {
    switch (code) {
        case FindingCode::Executable:
            return "Executable file";
        case FindingCode::Installer:
            return "Installer";
        case FindingCode::Script:
            return "Script";
        case FindingCode::Shortcut:
            return "Shortcut";
        case FindingCode::MacroDocument:
            return "Macro-enabled document";
        case FindingCode::Archive:
            return "Archive";
        case FindingCode::DiskImage:
            return "Disk image";
        case FindingCode::DoubleExtension:
            return "Double extension";
        case FindingCode::RtlOverride:
            return "Right-to-left override";
        case FindingCode::ControlCharacter:
            return "Control character";
        case FindingCode::NonAsciiExtension:
            return "Non-ASCII extension";
        case FindingCode::PathTraversal:
            return "Path traversal";
        case FindingCode::AbsolutePath:
            return "Absolute path";
        case FindingCode::UncPath:
            return "UNC path";
        case FindingCode::ReservedName:
            return "Windows reserved name";
        case FindingCode::TrailingDotOrSpace:
            return "Trailing dot or space";
        case FindingCode::HiddenFile:
            return "Hidden file";
        case FindingCode::AutorunFile:
            return "Autorun file";
        case FindingCode::SystemMetadataFile:
            return "System metadata file";
        case FindingCode::SuspiciousKeyword:
            return "Suspicious name";
        case FindingCode::Symlink:
            return "Symlink";
        case FindingCode::RootExecutable:
            return "Executable at torrent root";
        case FindingCode::ManyExecutables:
            return "Many executables";
        case FindingCode::ZeroByteExecutable:
            return "Zero-byte executable";
        case FindingCode::SizeTypeMismatch:
            return "Suspiciously small executable";
        case FindingCode::LongPath:
            return "Long path";
        case FindingCode::SuspiciousTitleKeyword:
            return "Suspicious title";
        case FindingCode::Unknown:
        default:
            return "Metadata finding";
    }
}

std::string SecurityAnalyzer::severityLabel(Severity severity) {
    switch (severity) {
        case Severity::Info:
            return "Info";
        case Severity::Low:
            return "Low";
        case Severity::Medium:
            return "Medium";
        case Severity::High:
            return "High";
        case Severity::Critical:
            return "Critical";
        default:
            return "Info";
    }
}

std::string SecurityAnalyzer::describeFinding(const Finding& finding) {
    const std::string title = findingTitle(finding.code);
    if (finding.detail.empty()) return title;
    return title + ": " + finding.detail;
}
