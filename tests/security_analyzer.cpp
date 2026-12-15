// SecurityAnalyzer checks.
//
// The analyzer is the whole of phase 1's detection: it reads names and the
// metadata libtorrent already carries, never a byte of content. These checks
// pin down the classification of every file type, the hostile-name findings,
// the torrent-level summary and -- importantly -- the wording. A clean report
// must say "no known indicators", never "safe".
#include "SecurityAnalyzer.h"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

void ok(bool condition, const char* what) {
    checks++;
    if (!condition) {
        failures++;
        std::cout << "    FAIL " << what << '\n';
    }
}

void section(const char* title) {
    std::cout << "\n== " << title << " ==\n";
}

SecurityFile file(const std::string& path, std::int64_t size = 1024) {
    SecurityFile f;
    f.path = path;
    f.size = size;
    return f;
}

bool hasCode(const FileAssessment& assessment, FindingCode code) {
    for (const Finding& finding : assessment.findings) {
        if (finding.code == code) return true;
    }
    return false;
}

bool hasTag(const FileAssessment& assessment, const std::string& tag) {
    for (const std::string& existing : assessment.tags) {
        if (existing == tag) return true;
    }
    return false;
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

} // namespace

int main() {
    section("extension parsing");
    ok(SecurityAnalyzer::extensionLower("SETUP.EXE") == ".exe",
       "extensions are lowercased");
    ok(SecurityAnalyzer::extensionLower("dir.v2/setup.ExE") == ".exe",
       "the last extension after a separator wins");
    ok(SecurityAnalyzer::extensionLower("C:\\temp\\a.tar.gz") == ".gz",
       "backslashes are separators too");
    ok(SecurityAnalyzer::extensionLower("no-extension") == "",
       "a name without a dot has no extension");
    ok(SecurityAnalyzer::extensionLower("dir.with.dot/readme") == "",
       "a dot in a folder is not an extension");

    section("file families");
    ok(SecurityAnalyzer::isExecutablePath("a.EXE"), "exe is executable");
    ok(SecurityAnalyzer::isExecutablePath("a.jar"), "jar is executable");
    ok(SecurityAnalyzer::isInstallerPath("a.msi"), "msi is an installer");
    ok(SecurityAnalyzer::isInstallerPath("a.apk"), "apk is an installer");
    ok(SecurityAnalyzer::isScriptPath("a.PS1"), "ps1 is a script");
    ok(SecurityAnalyzer::isShortcutPath("a.lnk"), "lnk is a shortcut");
    ok(SecurityAnalyzer::isMacroDocumentPath("a.docm"),
       "docm is a macro document");
    ok(SecurityAnalyzer::isArchivePath("a.RAR"), "rar is an archive");
    ok(SecurityAnalyzer::isDiskImagePath("a.iso"), "iso is a disk image");
    ok(SecurityAnalyzer::isDiscImagePath("a.ISO"),
       "iso also gets the disc-image content badge");
    ok(SecurityAnalyzer::isDiscImagePath("a.dmg"), "dmg is a disc image");
    ok(SecurityAnalyzer::isDiscImagePath("a.img"), "img is a disc image");
    ok(!SecurityAnalyzer::isDiscImagePath("a.vmdk"),
       "a VM disk stays a risk finding, not a disc badge");
    ok(SecurityAnalyzer::isVideoPath("a.MKV"), "mkv is video");
    ok(SecurityAnalyzer::isVideoPath("a.mp4"), "mp4 is video");
    ok(!SecurityAnalyzer::isVideoPath("a.ts"),
       "ts is not badged as video, so TypeScript is never mistaken for one");
    ok(SecurityAnalyzer::isNativeExecutablePath("a.EXE"),
       "exe is a native binary");
    ok(SecurityAnalyzer::isNativeExecutablePath("tool.appimage"),
       "appimage is a native Linux binary");
    ok(!SecurityAnalyzer::isNativeExecutablePath("lib.dll"),
       "a dll is not a native executable badge");
    ok(!SecurityAnalyzer::isNativeExecutablePath("app.jar"),
       "a jar is bytecode, not a native binary");
    ok(!SecurityAnalyzer::isNativeExecutablePath("script.py"),
       "a python script is not a native binary");
    ok(!SecurityAnalyzer::isExecutablePath("a.txt"), "txt is not executable");
    ok(!SecurityAnalyzer::isExecutablePath("fg-01.bin"),
       "a bin data file is not an executable: the setup exe is");
    ok(SecurityAnalyzer::isOpaqueDataPath("fg-01.bin"), "bin is opaque data");
    ok(SecurityAnalyzer::isOpaqueDataPath("payload.DAT"),
       "dat is opaque data whatever its case");
    ok(SecurityAnalyzer::isOpaqueDataPath("resources/pack.pak"),
       "pak is opaque data");
    ok(SecurityAnalyzer::isOpaqueDataPath("save.sav"), "sav is opaque data");
    ok(SecurityAnalyzer::isOpaqueDataPath("firmware.rom"),
       "rom is opaque data");
    ok(!SecurityAnalyzer::isOpaqueDataPath("setup.exe"),
       "an exe is not opaque data");

    section("runnable files");
    ok(SecurityAnalyzer::isRunnable(file("setup.exe")), "exe runs");
    ok(SecurityAnalyzer::isRunnable(file("install.bat")), "script runs");
    ok(SecurityAnalyzer::isRunnable(file("game.msi")), "installer runs");
    ok(!SecurityAnalyzer::isRunnable(file("album.zip")),
       "an archive is a container, not code");
    ok(!SecurityAnalyzer::isRunnable(file("image.iso")),
       "a disk image is a container, not code");
    SecurityFile flagged = file("launcher");
    flagged.executable = true;
    ok(SecurityAnalyzer::isRunnable(flagged),
       "the executable metadata flag is honoured without an extension");
    SecurityFile flaggedBin = file("fg-01.bin");
    flaggedBin.executable = true;
    ok(!SecurityAnalyzer::isRunnable(flaggedBin),
       "the executable metadata flag does not make opaque data runnable");
    SecurityFile flaggedDat = file("payload.dat");
    flaggedDat.executable = true;
    ok(!SecurityAnalyzer::isRunnable(flaggedDat),
       "the same holds for .dat data files");
    SecurityFile pad = file("setup.exe");
    pad.padFile = true;
    ok(!SecurityAnalyzer::isRunnable(pad), "a pad file never runs");
    ok(!SecurityAnalyzer::isRunnable(file("fg-01.bin")),
       "a bin file is data the setup exe reads, not a program");

    section("ordinary files");
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("photo.jpg"));
        ok(a.level == RiskLevel::Low, "a plain picture is low risk");
        ok(a.findings.empty(), "a plain picture has no findings");
        ok(a.tags.empty(), "a plain picture has no tags");
        ok(!a.runnable, "a plain picture does not run");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("setup.exe"));
        ok(a.level == RiskLevel::Medium, "an exe alone is medium risk");
        ok(hasCode(a, FindingCode::Executable), "the exe is reported");
        ok(hasCode(a, FindingCode::RootExecutable),
           "an exe at the torrent root is called out");
        ok(hasTag(a, "EXE"), "the exe gets an EXE tag");
        ok(a.runnable, "the exe is runnable");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("install.bat"));
        ok(a.level == RiskLevel::High, "a script is high risk");
        ok(hasCode(a, FindingCode::Script), "the script is reported");
        ok(hasTag(a, "SCRIPT"), "the script gets a SCRIPT tag");
    }
    {
        const FileAssessment a = SecurityAnalyzer::assessFile(file("game.msi"));
        ok(a.level == RiskLevel::Medium, "an installer alone is medium risk");
        ok(hasCode(a, FindingCode::Installer), "the installer is reported");
    }
    {
        // Some torrents set the executable attribute on every file. Without
        // an extension that flag is all the metadata has; on opaque data it
        // must not override what the file is.
        SecurityFile launcher = file("launcher");
        launcher.executable = true;
        const FileAssessment flagged = SecurityAnalyzer::assessFile(launcher);
        ok(flagged.runnable,
           "an executable flag still marks an extensionless file runnable");
        ok(hasCode(flagged, FindingCode::Executable),
           "the extensionless file is reported as executable");
        ok(hasTag(flagged, "EXE"), "and gets an EXE tag");

        SecurityFile payload = file("fg-01.bin");
        payload.executable = true;
        const FileAssessment data = SecurityAnalyzer::assessFile(payload);
        ok(!data.runnable,
           "an executable flag does not make .bin data runnable");
        ok(data.level == RiskLevel::Unknown,
           "flagged opaque data is still unknown");
        ok(!hasCode(data, FindingCode::Executable),
           "flagged opaque data gets no executable finding");
        ok(!hasTag(data, "EXE"), "flagged opaque data gets no EXE tag");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("album.zip"));
        ok(a.level == RiskLevel::Medium, "an archive is medium risk");
        ok(hasCode(a, FindingCode::Archive), "the archive is reported");
        ok(hasTag(a, "ARCHIVE"), "the archive gets an ARCHIVE tag");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("movie.iso"));
        ok(a.level == RiskLevel::Medium, "a disk image is medium risk");
        ok(hasCode(a, FindingCode::DiskImage), "the disk image is reported");
    }

    section("hostile names");
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("invoice.pdf.exe"));
        ok(a.level == RiskLevel::Critical, "a double extension is critical");
        ok(hasCode(a, FindingCode::DoubleExtension),
           "the double extension is reported");
        ok(hasTag(a, "DOUBLE EXT"), "the double extension gets a tag");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("..\\..\\evil.exe"));
        ok(a.level == RiskLevel::Critical, "path traversal is critical");
        ok(hasCode(a, FindingCode::PathTraversal), "traversal is reported");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("C:\\Windows\\evil.exe"));
        ok(a.level == RiskLevel::Critical, "an absolute path is critical");
        ok(hasCode(a, FindingCode::AbsolutePath),
           "the absolute path is reported");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("\\\\server\\share\\evil.exe"));
        ok(hasCode(a, FindingCode::UncPath), "a UNC path is reported as UNC");
        ok(!hasCode(a, FindingCode::AbsolutePath),
           "a UNC path is not double-counted as absolute");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("evil.\xE2\x80\xAE"
                                              "exe.txt"));
        ok(a.level == RiskLevel::Critical, "a bidi override is critical");
        ok(hasCode(a, FindingCode::RtlOverride), "the override is reported");
    }
    {
        const FileAssessment a = SecurityAnalyzer::assessFile(
            file("evil.\xEF\xBD\x85\xEF\xBD\x98\xEF\xBD\x85"));
        ok(a.level == RiskLevel::High, "a non-ASCII extension is high risk");
        ok(hasCode(a, FindingCode::NonAsciiExtension),
           "the non-ASCII extension is reported");
    }
    {
        const FileAssessment a = SecurityAnalyzer::assessFile(file("con.txt"));
        ok(a.level == RiskLevel::High, "a reserved device name is high risk");
        ok(hasCode(a, FindingCode::ReservedName),
           "the reserved name is reported");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("evil.exe."));
        ok(hasCode(a, FindingCode::TrailingDotOrSpace),
           "a trailing dot is reported");
        ok(a.level == RiskLevel::Medium, "a trailing dot alone is medium risk");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file(".hidden.exe"));
        ok(a.level == RiskLevel::High,
           "hidden plus runnable is high risk, not low");
        ok(hasTag(a, "HIDDEN"), "the hidden marker gets a tag");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("autorun.inf"));
        ok(a.level == RiskLevel::High, "autorun.inf is high risk");
        ok(hasCode(a, FindingCode::AutorunFile), "autorun.inf is reported");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("keygen.exe"));
        ok(a.level == RiskLevel::High,
           "a crack keyword next to an executable is high risk");
        ok(hasTag(a, "SUSPICIOUS"), "the keyword gets a tag");
    }
    {
        SecurityFile link = file("docs/passwords");
        link.symlink = true;
        link.symlinkPath = "../../etc/passwd";
        const FileAssessment a = SecurityAnalyzer::assessFile(link);
        ok(a.level == RiskLevel::Critical, "a symlink is critical");
        ok(hasCode(a, FindingCode::Symlink), "the symlink is reported");
        ok(contains(SecurityAnalyzer::describeFinding(a.findings.front()),
                    "outside the torrent"),
           "an escaping symlink says its target is outside the torrent");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("tool.exe", 0));
        ok(a.level == RiskLevel::High, "a zero-byte executable is high risk");
        ok(hasCode(a, FindingCode::ZeroByteExecutable),
           "the zero-byte executable is reported");
    }

    section("torrent report");
    {
        const SecurityReport r = SecurityAnalyzer::analyze({});
        ok(r.level == RiskLevel::Unknown, "an empty list is unknown");
        ok(!r.hasFileList(), "an empty list says there is no file list");
        ok(contains(r.summary, "unknown"), "the empty summary says unknown");
    }
    {
        std::vector<SecurityFile> files = {
            file("readme.txt"), file("photo.jpg"), file("music.mp3")};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.files == 3, "all three files are counted");
        ok(r.level == RiskLevel::Low, "a clean list is low risk");
        ok(r.findings.empty(), "a clean list has no findings");
        ok(r.summary == "No known indicators in file names or metadata.",
           "a clean list uses the exact non-verdict wording");
        ok(!contains(r.summary, "safe"), "a clean list never says safe");
    }
    {
        // A .bin is where an installer's payload lives. It is not runnable, but
        // nothing read it either, so Low would be a guess.
        const FileAssessment data =
            SecurityAnalyzer::assessFile(file("payload.bin"));
        ok(data.level == RiskLevel::Unknown,
           "opaque data is unknown, not low risk");
        ok(!data.runnable, "and still not runnable");

        const SecurityReport mixed =
            SecurityAnalyzer::analyze({file("payload.bin"), file("notes.txt")});
        ok(mixed.level == RiskLevel::Unknown,
           "a list holding opaque data stays unknown");
        ok(contains(mixed.summary, "Opaque"), "and says why it is unknown");

        const SecurityReport plain =
            SecurityAnalyzer::analyze({file("notes.txt")});
        ok(plain.level == RiskLevel::Low,
           "plain files keep the low-risk wording");

        SecurityFile flaggedPayload = file("fg-01.bin");
        flaggedPayload.executable = true;
        const SecurityReport repack =
            SecurityAnalyzer::analyze({file("setup.exe"), flaggedPayload});
        ok(repack.executables == 1,
           "an executable flag on .bin does not inflate the executable count");
        ok(repack.nativeExecutables == 1,
           "and only setup.exe draws the executable badge");
    }
    {
        std::vector<SecurityFile> files = {file("setup.exe"), file("crack.exe"),
                                           file("tool.exe")};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.executables == 3, "three executables are counted");
        bool many = false;
        for (const Finding& f : r.findings) {
            if (f.code == FindingCode::ManyExecutables) many = true;
        }
        ok(many, "three executables add the torrent-level finding");
        ok(r.level >= RiskLevel::Medium,
           "three executables are at least medium");
        ok(contains(r.summary, "3 executables"), "the summary counts them");
    }
    {
        std::vector<SecurityFile> files;
        for (int i = 0; i < 6; ++i) {
            files.push_back(file("bin/tool" + std::to_string(i) + ".exe"));
        }
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.executables == 6, "six executables are counted");
        ok(r.level == RiskLevel::High,
           "six executables are high risk, not medium");
    }
    {
        std::vector<SecurityFile> files = {
            file("install.bat"), file("album.zip"), file("notes.txt")};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.scripts == 1, "scripts are counted");
        ok(r.archives == 1, "archives are counted");
        ok(r.level == RiskLevel::High, "a script raises the torrent to high");
        ok(contains(r.summary, "1 script"), "the summary mentions the script");
        ok(contains(r.summary, "1 archive"),
           "the summary mentions the archive");
        ok(contains(r.summary, "Review before downloading"),
           "a high-risk list asks for review before downloading");
    }
    {
        // The search row draws its "compressed package" badge from this count,
        // so the count has to cover the containers a user calls an archive and
        // not only the two the preflight can index.
        std::vector<SecurityFile> files = {file("pack.7z"), file("pack.tar.gz"),
                                           file("disc.iso")};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.archives == 2, "7z and tar.gz count as archives, an ISO does not");
    }
    {
        // The content badges use their own counters, narrower than the risk
        // ones: a dll or a script is still an executable for risk purposes, but
        // only a native binary may draw the executable badge.
        std::vector<SecurityFile> files = {
            file("movie.mkv"),  file("disc.iso"), file("setup.exe"),
            file("bundle.rar"), file("lib.dll"),  file("tool.py"),
            file("notes.txt")};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.videos == 1, "one video is counted");
        ok(r.discImages == 1, "one disc image is counted");
        ok(r.archives == 1,
           "one archive is counted alongside the other content types");
        ok(r.nativeExecutables == 1,
           "only the native binary counts, not the dll or the script");
        ok(r.executables == 2,
           "the risk counter still counts the dll, as it always did");
    }
    {
        // A FitGirl-style repack: one setup exe and a pile of .bin files it
        // reads. Only the setup is a program; the data files are not.
        std::vector<SecurityFile> files = {file("setup.exe"), file("fg-01.bin"),
                                           file("fg-02.bin")};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.executables == 1,
           "the data files do not inflate the executable count");
        ok(r.nativeExecutables == 1,
           "only the setup exe can draw the executable badge");
        const FileAssessment data =
            SecurityAnalyzer::assessFile(file("fg-01.bin"));
        ok(!data.runnable, "a bin file is not runnable");
        ok(!hasTag(data, "EXE"), "a bin file gets no EXE tag");
    }
    {
        // A password-protected entry still lists its name, but nothing behind
        // that name can be read or hashed before the download. The lock badge
        // is drawn from this counter, so it must follow the archive header and
        // nothing else.
        SecurityFile locked = file("album/photo.jpg");
        locked.encrypted = true;
        std::vector<SecurityFile> files = {locked, file("readme.txt")};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.encrypted == 1, "only the password-protected entry is counted");
        const FileAssessment assessment = SecurityAnalyzer::assessFile(locked);
        ok(hasTag(assessment, "ENCRYPTED"),
           "the per-file row marks the entry as encrypted");
        ok(!hasTag(SecurityAnalyzer::assessFile(file("readme.txt")),
                   "ENCRYPTED"),
           "a plain entry is not marked as encrypted");

        const SecurityReport plain =
            SecurityAnalyzer::analyze({file("readme.txt")});
        ok(plain.encrypted == 0,
           "a file list with no archive headers reports nothing encrypted");
    }
    {
        // The whole-file hash in the metadata is what the small print shows.
        // A file that can run wins: it is the hash whose reputation matters.
        SecurityFile notes = file("docs/notes.txt");
        notes.sha256 = std::string(64, 'a');
        notes.sha256Complete = true;
        SecurityFile setup = file("setup.exe");
        setup.sha256 = std::string(64, 'b');
        setup.sha256Complete = true;
        const SecurityReport r = SecurityAnalyzer::analyze({notes, setup});
        ok(r.sha256 == setup.sha256,
           "the runnable file's hash is the one reported");
        ok(r.sha256Path == "setup.exe", "and it names that file");

        const SecurityReport onlyNotes = SecurityAnalyzer::analyze({notes});
        ok(onlyNotes.sha256 == notes.sha256,
           "a hash on a plain file is still reported");

        // A partial hash (a v2 Merkle root, say) must never be presented as
        // the file's SHA-256.
        SecurityFile partial = file("big.bin");
        partial.sha256 = std::string(64, 'c');
        partial.sha256Complete = false;
        const SecurityReport none = SecurityAnalyzer::analyze({partial});
        ok(none.sha256.empty(),
           "an incomplete hash is never shown as the file's own");
    }
    {
        // The badge shown before the file list is known comes from the title.
        // It is a hint, so the rule is deliberately narrow: the end of the
        // name.
        ok(SecurityAnalyzer::titleSuggestsArchive(
               "Adobe Premiere Pro CC 2018 15.3.1.72 + Optimized.zip"),
           "a title ending in .zip is a hint");
        ok(SecurityAnalyzer::titleSuggestsArchive("pack.tar.gz"),
           "so is one ending in .tar.gz");
        ok(SecurityAnalyzer::titleSuggestsArchive("Something.RAR"),
           "the extension is matched whatever its case");
        ok(SecurityAnalyzer::titleSuggestsArchive("Movie 1080p.zip   "),
           "apibay pads names with spaces and that is still the same title");
        ok(SecurityAnalyzer::titleSuggestsArchive("Movie [repack.zip]"),
           "a closing bracket after the extension does not hide it");
        ok(!SecurityAnalyzer::titleSuggestsArchive("Ubuntu 22.04 LTS"),
           "a title with no extension hints at nothing");
        ok(!SecurityAnalyzer::titleSuggestsArchive("Some.Show.S01E01.mkv"),
           "a video is not an archive");
        ok(!SecurityAnalyzer::titleSuggestsArchive("zip it and ship it"),
           "the word zip in the text is not an extension");
        ok(!SecurityAnalyzer::titleSuggestsArchive(""),
           "an empty title hints at nothing");
    }
    {
        ok(SecurityAnalyzer::titleSuggestsDiscImage("Ubuntu 24.04.iso"),
           "a title ending in .iso is a disc-image hint");
        ok(SecurityAnalyzer::titleSuggestsDiscImage("Game [repack.dmg]"),
           "bracket and case do not hide the disc-image hint");
        ok(!SecurityAnalyzer::titleSuggestsDiscImage("Movie 1080p.mkv"),
           "a video is not a disc image");
        ok(!SecurityAnalyzer::titleSuggestsDiscImage("Ubuntu 24.04"),
           "a title with no extension hints at nothing");
        ok(SecurityAnalyzer::titleSuggestsNativeExecutable("Setup.exe"),
           "a title ending in .exe is an executable hint");
        ok(SecurityAnalyzer::titleSuggestsNativeExecutable("Tool.exe   "),
           "padding is ignored");
        ok(!SecurityAnalyzer::titleSuggestsNativeExecutable("Setup.msi"),
           "an installer is not the native-binary badge");
        ok(!SecurityAnalyzer::titleSuggestsNativeExecutable("script.py"),
           "a script is not the native-binary badge");
    }
    {
        SecurityFile pad = file("__pad.exe");
        pad.padFile = true;
        std::vector<SecurityFile> files = {file("readme.txt"), pad};
        const SecurityReport r = SecurityAnalyzer::analyze(files);
        ok(r.files == 1, "pad files are not counted as content");
        ok(r.executables == 0, "pad files are not counted as executables");
    }

    section("activation and cracking keywords");
    {
        // The case that made the keyword list matter: KMSPico wrapped in a
        // RAR. The name is the only warning a metadata-only analysis can give,
        // and an archive is where the payload would be hidden, so it has to be
        // high risk rather than "an archive, medium".
        const FileAssessment a = SecurityAnalyzer::assessFile(
            file("KMSPico 10.1.8 FINAL + Portable (Office and Windows 10 "
                 "Activator) [TechTools].rar"));
        ok(a.level == RiskLevel::High,
           "an activation tool named in an archive is high risk");
        ok(hasCode(a, FindingCode::SuspiciousKeyword),
           "the activation keyword is reported");
        ok(hasTag(a, "SUSPICIOUS"), "the keyword gets a SUSPICIOUS tag");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("holiday-photos.zip"));
        ok(a.level == RiskLevel::Medium,
           "an ordinary archive stays medium risk");
        ok(!hasCode(a, FindingCode::SuspiciousKeyword),
           "an ordinary archive has no keyword finding");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("serialize.cpp"));
        ok(!hasCode(a, FindingCode::SuspiciousKeyword),
           "a word containing a keyword is not the keyword");
    }
    {
        const FileAssessment a =
            SecurityAnalyzer::assessFile(file("keygen.txt"));
        ok(a.level == RiskLevel::Low,
           "a keyword without anything runnable is only context");
    }
    {
        // The title is written by the publisher and is analyzed on its own: a
        // release can name an activation tool that no file name repeats.
        const SecurityReport r = SecurityAnalyzer::analyze(
            {file("readme.txt")},
            "KMSPico 10.1.8 FINAL + Portable (Office and Windows 10 "
            "Activator)");
        ok(r.level == RiskLevel::High, "a suspicious title raises the level");
        bool titleFinding = false;
        for (const Finding& finding : r.findings) {
            if (finding.code == FindingCode::SuspiciousTitleKeyword) {
                titleFinding = true;
                ok(finding.fileIndex == -1,
                   "the title finding is torrent-level, not per file");
            }
        }
        ok(titleFinding, "the title keyword is reported as its own finding");
        ok(contains(r.summary, "activation"),
           "the summary says the title names an activation tool");
    }
    {
        const SecurityReport r = SecurityAnalyzer::analyze(
            {file("readme.txt")}, "Ubuntu 24.04 Desktop amd64");
        ok(r.level == RiskLevel::Low, "an ordinary title changes nothing");
        ok(r.findings.empty(), "an ordinary title adds no finding");
    }
    {
        // Even with no file list, a title that names an activation tool is a
        // warning; the rest stays unknown.
        const SecurityReport r =
            SecurityAnalyzer::analyze({}, "KMSpico portable activator");
        ok(r.level == RiskLevel::High,
           "an empty file list with a suspicious title is high risk");
        ok(!r.hasFileList(), "and it still says there is no file list");
        ok(contains(r.summary, "activation"),
           "the summary explains what raised the level");
    }

    section("text");
    ok(SecurityAnalyzer::findingTitle(FindingCode::DoubleExtension) ==
           "Double extension",
       "finding titles are stable");
    ok(SecurityAnalyzer::severityLabel(Severity::Critical) == "Critical",
       "severity labels are stable");
    {
        Finding f;
        f.code = FindingCode::Executable;
        f.detail = "setup.exe";
        ok(SecurityAnalyzer::describeFinding(f) == "Executable file: setup.exe",
           "a finding description combines title and detail");
    }

    std::cout << "\nsecurity_analyzer checks=" << checks
              << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
