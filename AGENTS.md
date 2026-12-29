# AGENTS.md - working on FTorrent

FTorrent is a BitTorrent client in C++20 (FLTK for the UI, libtorrent for the
engine, libarchive for archives). Windows is the primary target and Linux is
the other supported platform; macOS is not supported, because there is no Mac
to test it on. This file is the contract for any change: read it before editing,
and update it when a rule changes.

## Product invariants

These are not style preferences. A change that breaks one is a bug even if it
compiles and the tests pass.

- **A clean result says "no known indicators", never "safe".** Unknown stays
  "unknown".
- **No uploads without an explicit opt-in, and no telemetry.** A hash lookup
  sends only the hash and starts only from a click on the shield or "Check hash
  only"; a quarantine download never asks a provider on its own. Sending the
  file itself to VirusTotal happens only from the Add Torrent button or from
  the automatic-upload checkbox, which starts off in every dialog and never
  persists between runs, always after a confirmation that names the file.
  Nothing else the user downloads or checks leaves the machine. The latency
  fallback opens a short payload-free TCP connection to a fixed public endpoint
  when no peer has an RTT; nothing about the user or the torrent is sent.
- **Downloads for inspection go to quarantine.** The only place pieces are
  written for hashing or uploading is a fresh folder under the system temp
  directory, sealed with `NoExecute` through `Quarantine::denyExecution()` (no
  execute permission) and deleted when its owner is done. Never the download
  folder, never a file that can run. On Windows the deny ACE is inherited by
  files in the subdirectories a torrent creates; on POSIX mode bits are not
  inherited, so the folder stays 0700 and the rule is applied again before any
  bytes are read or uploaded. Sealing is verified by asking the operating
  system whether a file can still be opened for execution; a file that can is a
  failure.
- **The protected download folder keeps its files from running.** When the user
  asks the Security window for one, only a new or empty folder is accepted
  (sealing a populated folder would stop programs the user already has from
  running), it is sealed with `NoExecute`, and Add Torrent offers it as the save
  path. A per-download path in Add Torrent still wins. A folder is trusted again
  only when the marker written at seal time is present and every file in it is
  still refused execution by the OS; a populated folder without the marker is
  refused even by the repair action, and only an explicit confirmation in the
  Security window may seal it. The folder is not quarantine: files stay there
  after the download, so the rule is prevention, and copying a file out is how
  the user chooses to run it. An optional, capped elevated helper can seal a
  new or empty folder with admin/root rights (`ElevatedSeal`: SYSTEM-owned deny
  ACE and removal of the user's `WRITE_DAC` on Windows, `noexec` mount via
  polkit on Linux), while the application itself stays unprivileged.
- **A quarantined archive is read where it cannot run.** When the kept file is
  a RAR/ZIP, `QuarantineArchive` lists it in place, extracts its runnable
  entries and the opaque data beside them (for example an installer's `.bin`
  payload) into `<quarantine>/extracted` under sanitised base names, hashes
  the bytes as they are written, and seals the folder again. Opacity alone does
  not cause extraction: an archive with nothing runnable is not unpacked. Entry
  names are never used as paths. A password-protected archive is reported, never
  guessed at, and nothing inside it is hashed.
- **Providers are asked only after a click.** VirusTotal and MalwareBazaar are
  never queried on their own.
- **The provider keys have their own window.** The toolbar shield button opens
  `SecurityDialog`; Preferences keeps General, Connection, BitTorrent, Queue
  and Advanced. No other surface writes a provider key.
- **No API key ships with the binary.** Keys belong to the user, are stored with
  DPAPI (Windows) or a 0600 file (Linux), and a provider without a key is
  skipped, not asked anonymously. The optional proxy password uses the same
  store and never enters `settings.ini`.
- **Never download a whole file to hash it.** When the metadata carries no
  whole-file SHA-256 and the file is not already on disk, the answer is exactly
  `VT no disponible antes de descargar el archivo completo.` That is about a
  shield click, which must never turn into a download. **Download to
  quarantine** in Add Torrent is different: the user explicitly asked for one
  highlighted file's pieces, they land in the sealed quarantine, and the hash
  comes from those bytes.
- **The archive check never downloads the archive.** ZIP and RAR5 are listed
  from two pieces; RAR 1.5-4.x is walked header by header under a budget and the
  result is labelled **partial**. A partial list never claims to be complete.
- **The small print always shows the hash** the answer was based on, or says the
  metadata carried none.
- **Badges**: the shield sits next to the torrent name in search results, Add
  Torrent, the torrent list and Details. Content badges appear in search results
  only, in the order compressed, encrypted lock, ISO, video, executable, in the
  same 15 px box as the shield.
- **No streaming**: `play.png` stays unused because the app does not stream
  torrents.

## Building and testing

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFTORRENT_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure -LE network   # offline suite
ctest --test-dir build --output-on-failure -L unit       # headless subset
ctest --test-dir build --output-on-failure -L fast       # quick contract subset
# static analysis (cppcheck 2.19), from the repository root
cppcheck --std=c++20 --enable=warning,performance,portability --inline-suppr \
  --suppress=missingIncludeSystem --suppress=unusedFunction \
  --suppressions-list=cppcheck-suppressions.txt -I src src tests
```

The static-analysis command reports nothing today. The three entries in
`cppcheck-suppressions.txt` are patterns that are on purpose (FLTK's `void*`
callback casts in the tests, a fake fetcher that matches a by-value signature,
and a file-scope window pointer that is cleared before `main` returns); each
one says why. Anything else it reports is a defect.

The other half of the gate is `clang-tidy` (21), which reads the tree with a
real AST instead of cppcheck's model. It also reports nothing; `.clang-tidy`
holds the check list and says why each disabled check is off:

```bash
cmake -S . -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
clang-tidy -p build --quiet $(git ls-files 'src/*.cpp')
```

The rule for a finding is the same as for cppcheck: fix it, or disable the
check in `.clang-tidy` with the reason written down. Never a `// NOLINT` at the
call site - that silences the next real finding on the same line.

The build asks the compiler for its warnings (`-Wall -Wextra`, or `/W4` on
MSVC), and the same flags reach the tests, so a warning in a test program is
as much a defect as a warning in the app. `-DFTORRENT_WARNINGS_AS_ERRORS=ON`
turns them into failures; that is the gate CI uses:

```bash
cmake -S . -B build -DFTORRENT_BUILD_TESTS=ON -DFTORRENT_WARNINGS_AS_ERRORS=ON
```

A parameter the body never reads has no name in the definition; the
declarations in the headers keep their names. A parameter that one branch of a
conditional reads and another does not keeps its name and a `(void)` cast.

On this machine (MSYS2/MinGW-w64) CMake and the compiler live under
`C:/msys64/mingw64/bin/`. Call `cmake` and `ctest` by that full path, with the
directory first in `PATH`: a Git Bash session starts with `/ucrt64/bin`, and a
test that loads that other ABI's DLLs dies with `0xc0000139` before `main()`.
The test labels are `unit` (headless, offline), `ui`
(FLTK, no network), `fast` (a deterministic quick subset: buttons/lifecycle,
hash-only flow, quarantine flags and folder sealing) and `network` (real trackers/DHT; `flows` and
`filelist_network`). `archive_preflight_network` is also labelled `network`,
but it is a loopback test: a seeder in the same process on 127.0.0.1, so
nothing leaves the machine. It runs every scenario in a child process, because
libtorrent 2.1.2 (the version this machine has) has an intermittent
use-after-free of its own: a session that is torn down while its disk thread
is still working dies with an access violation in a background thread. It
reproduces with a program that contains no FTorrent code, so it is not this
code's bug. A child that dies that way is retried, and a child that keeps
dying fails the test with that as the reason, so an upstream crash is never
mistaken for a broken archive check.

The harness can fail too, and that is not the product's answer. A child
whose loopback seeder never started, or whose fixture could not be written,
exits with `SETUP_FAILED` (3) and the parent runs the scenario again; a
scenario whose own checks fail exits with 1 and is never retried. The exit
code is decoded the way each platform packs it (`WIFEXITED`/`WEXITSTATUS` on
POSIX), so a failed check is never mistaken for a crash.

Tests link `ftorrent_core`, the same object library the application is built
from. There is no second copy of the code under `tests/`.

One test is not a program: `quality_gates` runs
`scripts/quality/check_invariants.py`, which reads the source tree and checks
the promises that are about its shape and its wording rather than about
behaviour - the size limit, the exact no-hash sentence, the badge order, the
shield on all four surfaces, the providers asked only from a click, no API key
in the binary. It is labelled `unit` and it can also be run by hand:

```bash
python scripts/quality/check_invariants.py --root .
```

## Where things live

The code in `src/` is flat - one directory, the only exception being
`src/assets/`, where the images live - and no file grows past roughly 1000
lines. A file that outgrew that is split by topic: whole functions move
unchanged into a new file that answers one question, and the class stays one
class with one header. The private members the new files touch stay in that
header.

| area | files |
| :--- | :--- |
| Entry point and wiring | `src/main.cpp`, `src/MainWindow.*` (the window, its search view, its theme, its actions and its tray) |
| Look | `src/Theme.*` (the palette for both schemes, the UI font and the flat box types every control is painted with) |
| Torrent engine | `src/TorrentSession.*`, `src/TorrentManager.*`, `src/TorrentItem.*`, `src/QueuePolicy.*` (active and seed limits, queue priority) |
| Search | `src/SearchEngine.*` (the engine, the page reader and the catalogue), `src/EliteTorrent.*` (EliteTorrent-only ad-shortener bypass, link decode and detail counts), `src/SearchScope.*`, `src/SearchResultsWidget.*` (the table, its badges, its archive line and its file list), `src/SearchManager.*` |
| Favorites | `src/Favorites.*` (magnet-only saved list in `favorites.txt`), `src/MainWindowFavorites.cpp` (Favorites view), `src/BookmarkIcon.*` (the mark the Fav column and the Favorites button draw) |
| File list of a magnet | `src/TorrentFileList.*` (metadata over the swarm), `src/FileListService.*` (queued, one worker per row) |
| Security analysis | `src/SecurityAnalyzer.*` (metadata rules), `src/SecurityTypes.h`, `src/SecurityBadge.*`, `src/SecurityEvents.*` |
| Reputation | `src/Reputation.*` (providers/parsers, the optional upload), `src/ReputationService.*` (cache, one request per hash), `src/SecurityReputation.*` (which hash, wording), `src/SecurityKeys.*` (provider ids and key normalisation) |
| Secrets | `src/SecretStore.*` (DPAPI on Windows or a 0600 file on Linux, outside `settings.ini`; provider keys and the proxy password) |
| Security window | `src/SecurityDialog.*` (the provider keys and the protected download folder, opened from the toolbar shield) |
| Quarantine | `src/Quarantine.*` (the no-execute download folder), `src/QuarantineArchive.*` (what a RAR/ZIP in it holds, and the entries safe to extract and hash) |
| Reading an archive safely | `src/ArchiveSandbox.*` (the helper process a quarantined archive is read in, its memory and process caps, and the report format that crosses the process boundary) |
| No execute | `src/NoExecute.*` (the one folder-sealing rule quarantine and the protected download folder share) |
| Optional elevation | `src/ElevatedSeal.*` (one capped admin/root helper that seals a protected folder; the app stays unprivileged) |
| Process identity | `src/SingleInstance.*` (one instance per configuration directory) |
| Protected download folder | `src/ProtectedDownload.*` (create/accept, seal, preferred save path) |
| Archive check | `src/ArchivePreflight.*` (what to read and what to say), `src/ArchiveProbeSession.*` (the throwaway libtorrent session that fetches pieces), `src/ArchiveInspector.*` (libarchive), `src/ArchiveCheckTask.*` (worker + UI delivery) |
| HTTP | `src/HttpClient.*` (WinInet on Windows, libcurl elsewhere) |
| Background work | `src/WorkerRegistry.*` (owned threads, joined at exit), `src/ResumeDataWriter.*` (resume files off the UI thread), `src/PublicIpService.*` (the public address), `src/PeerLatencyService.*` (the peer sample) |
| UI shell | `src/MainWindowFavorites.cpp` (the Favorites button, saved-list view and mark refresh), `src/PreferencesDialog.*`, `src/AddTorrentDialog.*` (window and state) + `src/AddTorrentDialogLayout.cpp` (its layout) + `src/SecurityFileBrowser.*` (its coloured file rows), `src/TorrentDetailsDialog.*`, `src/TorrentListWidget.*`, `src/NetworkMonitorDialog.*` |
| Policies without FLTK | `src/ToolbarLayout.*`, `src/SecurityHashes.*`, `src/PathUtils.*`, `src/Format.*`, `src/FolderAccess.*`, `src/PeerLatency.*`, `src/NetworkLatency.*`, `src/PeerEncryption.*`, `src/ProxyConfig.*`, `src/IpBlocklist.*`, `src/NetworkBinding.*`, `src/AntivirusExclusion.*` |

The window logo is the one binary payload in the tree. The PNG
(`src/assets/window-logo.png`) is the source of truth and CMake turns it into
the C array that `Resources.cpp` hands to FLTK, so the logo stays compiled
into the binary and the source tree holds a picture instead of a wall of hex.

## One rule, one place

Never add a second list or predicate for a question the code already answers.
The owner of each rule:

| question | owner |
| :--- | :--- |
| Can this file run? | `SecurityAnalyzer::isRunnable()` (executables, installers, scripts, shortcuts, macros; never opaque data) |
| Is this opaque data with unknown contents? | `SecurityAnalyzer::isOpaqueDataPath()` (`.bin`, `.dat`, `.pak`, `.sav`, `.rom`) |
| Is this an archive (risk classification)? | `SecurityAnalyzer::isArchivePath()` |
| Can its index be read before downloading? | `ArchiveInspector::canListBeforeDownload()` |
| Which hash may be sent to a provider? | `SecurityHashes`, `findReputationTarget()` |
| Which proxy settings does an HTTP session use? | `HttpClient::proxyFlagsWithoutDetection` (manual proxy and PAC kept; automatic discovery dropped) |
| Which proxy and kill switch apply to torrent traffic? | `ProxyConfig` (validation, storage and libtorrent mapping; the password goes through `SecretStore`, never `settings.ini`) |
| Which peers and trackers may be contacted? | `IpBlocklist` (the accepted file formats, caps, shared cache and the fail-closed libtorrent `ip_filter`; applied for peers and trackers) |
| Which interface does torrent traffic use? | `NetworkBinding` (identifier validation, `listen_interfaces`/`outgoing_interfaces`, the adapter list and the fail-closed device; an empty choice leaves libtorrent's default) |
| Where are provider keys and the proxy password stored? | `SecretStore` (DPAPI on Windows, 0600 file on Linux) |
| Who waits for a VirusTotal analysis after an upload? | `VirusTotalProvider::waitForAnalysis` (bounded poll) |
| Where does a downloaded file wait for inspection? | `Quarantine` (temp folder, no execute permission) |
| Can a file in a sealed folder run? | `NoExecute` (the ACE/permission rule and the OS check; used by `Quarantine` and `ProtectedDownload`) |
| Can a helper elevate to seal a folder? | `ElevatedSeal` (one capped UAC/polkit helper; never called from a worker or a probe) |
| What can this folder do? | `FolderAccess` (the OS's read/write/traverse answer and whether a file inside could run, shown in Preferences and Add Torrent) |
| Is the download folder excluded from antivirus? | `AntivirusExclusion` (read-only, best effort, says when it cannot know) |
| How is peer latency summarised? | `PeerLatency` (sample limits and the median) |
| Who samples peer latency? | `PeerLatencyService` (own thread, joined before the session dies) |
| What latency is shown before a peer has an RTT? | `NetworkLatency` (payload-free TCP connect to fixed public endpoints; `TorrentManager`'s sampler uses it only when `samplePeerRtt()` returns -1) |
| Who joins a background worker when the app closes? | `WorkerRegistry` (sets the worker's flag, then joins) |
| Where is a `.fastresume` file written? | `ResumeDataWriter` (own thread, flushed on shutdown) |
| Who asks for the public address? | `PublicIpService` (worker + UI-thread delivery) |
| Who may run at once? | `SingleInstance` (one process per configuration directory) |
| Where do torrents land by default? | `ProtectedDownload::defaultSavePath()` (the Security window's folder, else the Preferences path) |
| What does a quarantined archive hold? | `QuarantineArchive` (listing, safe extraction, hashes) |
| Where is a quarantined archive read? | `ArchiveSandbox` (a helper process with four caps: no second helper, an address-space limit, a timeout, one process) |
| What starts, finds and prioritises a quarantine download? | `TorrentFileHashTask::prepareForDownload()` and its session loop |
| Which file does the optional upload send? | `AddTorrentDialogFileHash` keeps it; `m_quarantineFilePath` names it |
| Are these two search results the same torrent? | `TorrentFileList::magnetHash()` (lowercase hex, hex or base32), applied by `SearchResultsWidget::addUniqueResults()` when a batch lands |
| Which search path resolves detail rows? | `SearchEngine::resolveDetails()`; both `search()` and `searchStreaming()` call it before returning or batching rows, because the UI uses `searchStreaming()` and a row without its detail page has no magnet, `.torrent` link or counts |
| Where are favorites stored, and what do they keep? | `Favorites` (`src/Favorites.*`): full magnet links only, in `favorites.txt` under the configuration directory, keyed by info hash, persisted on every toggle; the table's Fav column calls `SearchResultsWidget::toggleFavorite()` and the Favorites button swaps in that saved list |
| How is an EliteTorrent ad link bypassed? | `EliteTorrent` (`src/EliteTorrent.*`): `bypassShortener()`/`decodeValue()` undo the shortener's base64+ROT13 locally, `parseDetail()` reads links and counts; no browser and no network, and no other engine uses it |
| What does a shield say? | `SecurityBadge` |
| What colour and shape is a control? | `Theme` (both palettes, the UI font and the flat box types; a widget may paint its own rows but never decides the base colours) |
| How is a favorite drawn? | `BookmarkIcon` (one path: the table draws it in the row's colour, the Favorites button wraps the same path in an `Fl_Image`) |
| Which content icons does a file earn? | `SecurityBadge::contentBadgesFor()` |
| What colour is an Add Torrent file row? | `SecurityFileBrowser` (runnable is maximum risk) |
| What does an archive check print? | `archiveSummary()` + `archiveCheckMessage()` in `SecurityReputation.*` |
| How is a size printed? | `Format::bytes()` / `Format::perSecond()` |
| How does a torrent's status reach the UI? | `TorrentSession::requestTorrentUpdates()` (`post_torrent_updates()`) fills `TorrentManager`'s pending statuses through a `state_update_alert`, and `TorrentItem::updateFromStatus()` copies them; never `status()` per handle on the UI thread |
| What does the peer encryption policy mean? | `PeerEncryption` (Off/Prefer/Require mapped to libtorrent's in/out policy and allowed level; unknown falls back to Prefer) |
| Which torrents may run, and when does a seed stop? | `QueuePolicy` (defaults, clamped ranges, mapping to libtorrent's auto-managed `active_*`/`share_ratio_limit`/`seed_time_limit`, and `seedLimitReached()`); `TorrentManager::enforceSeedLimits()` pauses a seed at that limit and `TorrentItem` remembers it as `Seed limit` until an explicit Resume |
| Which priority does an added torrent get? | `QueuePolicy::Priority` chosen in Add Torrent and carried through `TorrentManager`/`TorrentSession::add*` to `QueuePolicy::applyPriority()` (High to the head, Low to the tail; Normal keeps add order). The item keeps it for a later Resume and `TorrentSession` stores it per info hash in settings so a High/Low survives a restart; an unchecked "Start download immediately" adds it Paused, and a pause the user asked for is read back from the resume flags on load instead of being auto-started |
| Which libtorrent settings does a session use? | `TorrentSession` (download), `TorrentFileList` (magnet probe), `ArchiveProbeSession` (archive probe) and `TorrentFileHashTask` (quarantine download); `PeerEncryption` writes the encryption keys, `ProxyConfig` writes the proxy and kill-switch keys, `NetworkBinding` writes `listen_interfaces` and `outgoing_interfaces`, and `IpBlocklist` sets the `ip_filter` and `apply_ip_filter_to_trackers` |

## Conventions

- **Language:** identifiers and comments in English. User-facing strings are
  English; the one exception is the exact sentence above, which is product copy.
- **Comments explain why**, especially where a libtorrent or FLTK behaviour is
  surprising. Do not restate the code.
- **Names:** `PascalCase` types, `camelCase` functions and locals, `m_` members,
  `SCREAMING_SNAKE` constants. Files are named after their primary type.
- **Formatting:** 4 spaces, 80 columns, one statement per line. `.clang-format`
  describes the current style, and the tree is formatted with it: a
  `clang-format --dry-run` over `src/` and `tests/` reports nothing **with
  clang-format 23.1.5**, the version the last whole-tree pass used. Another
  major version may disagree about wrapping and one-line functions, so do not
  "fix" the tree with a different one: a version change is its own pass, and a
  whole-tree reformat is its own commit, never mixed with a behaviour change.
  Do not reformat a whole file in a behaviour commit.
- **Errors:** a library function returns `false` and fills a human-readable
  reason; UI code prefixes it with what was being attempted. Do not swallow an
  exception without a comment saying why the failure is irrelevant.
- **Threads:** a worker never touches FLTK. It posts to the UI thread with
  `Fl::awake()` and the receiver checks a `std::shared_ptr<bool> alive` flag
  first. Reuse `ArchiveCheckTask`, `FileListService` or `ReputationService`
  instead of writing a fourth copy of that pattern. A worker that a window can
  outlive is started through `WorkerRegistry`, which keeps the thread, shares
  the worker's own cancellation flag, and joins it when the run ends; `main()`
  calls `WorkerRegistry::joinAll()` after `Fl::run()` returns. A detached
  thread is only for work whose owner cannot go away before it finishes (the
  upload, which refuses to close the dialog while it runs). A worker whose
  whole job is a bounded local read that needs the session to still exist
  (`PeerLatencyService`) instead owns its thread and joins it in its
  destructor, before the session it reads is destroyed.
- **A process this code starts has four caps before it starts.** A helper is
  spawned only with (1) a marker in its environment that makes a
  second-generation helper refuse to exist, so a chain cannot form even if the
  child mishandles its own arguments; (2) an address-space limit it applies to
  itself, or a job object with a process-memory limit on Windows; (3) a
  wall-clock timeout after which it is killed; (4) a limit of one process, so
  it cannot spawn children of its own. `ArchiveSandbox` is the reference. A
  helper that is the same binary as its parent is exactly how a test that does
  not recognise its own flag becomes an exponential fork bomb - the marker is
  what makes that impossible by construction rather than by good behaviour.
  A test that spawns must also be run once by hand under an external timeout
  and checked for leftover processes before it goes into the suite.
- **Never introduce a magic timeout or size**: give it a named constant where it
  is used and say what it protects.
- **A throwaway libtorrent session is closed in one order**: the torrent is
  removed, the removal is waited for (the handle stops being valid once
  libtorrent's own I/O tasks are done with it), and only then is the session
  destroyed and its files deleted. libtorrent keeps the torrent alive while
  that work is queued, and a session torn down before it is gone leaves the
  disk thread working on freed memory. `ArchiveProbeSession::shutdown()` is
  that sequence; use it instead of writing another one (`TorrentFileHashTask`
  uses it both in its loop and in its destructor).
- **A probe that already knows its peers does not join the DHT.** The
  discovery is off when the caller handed the session its endpoints, which
  also keeps the probe from talking to the public routers.
- **Every libtorrent session follows the user's proxy, kill switch, network
  interface and IP blocklist.** `TorrentSession`, `TorrentFileList`,
  `ArchiveProbeSession` and `TorrentFileHashTask` all call
  `ProxyConfig::applyTo()` with `ProxyConfig::load()` after their own discovery
  switches, so the kill switch wins, then `NetworkBinding::applyTo()` with
  `NetworkBinding::load()` and the port the session would listen on, which
  overrides the session's own default listen string only when an interface is
  chosen, and then `IpBlocklist::applyTo()` on the session parameters, so an
  enabled blocklist that cannot be read fails closed. A new session must not
  skip any of the three calls.

## Recipes

**Add an archive format to the pre-download check**

1. Extend `ArchiveInspector::canListBeforeDownload()` and enable the reader in
   `openArchive()` and `listEntriesFromWindows()`.
2. Decide which rule applies: two pieces (index at both ends), a bounded walk
   (headers interleaved), or not listable. Implement it in
   `ArchivePreflight::inspect()`.
3. If it is a bounded walk, `ArchiveProbeSession::setPieceBudget()` and the
   partial note are mandatory; the result must never look complete.
4. Add a fixture under `tests/fixtures/archives/` with its source URL and
   licence in the README there, plus an offline test in `archive_preflight`.
5. Update the format table in `README.md` and the portable README.

**Add or change a content badge**

1. The predicate goes in `SecurityAnalyzer` (one place).
2. The asset, the icon loader and `contentBadgesFor()` go in `SecurityBadge`;
   the order, the 15 px box and the theme flip are set there, not in the
   widgets.
3. Both surfaces consume it: search rows through `SearchResultsWidget`'s
   badge plan, and Add Torrent file rows through `SecurityFileBrowser`.
4. Extend `tests/security_badge.cpp` (the mapping and the assets) and
   `tests/add_torrent_dialog.cpp` (the row).

**Change what a name or a title is suspected of**

1. The keyword table, the severity rule and the word-boundary match live in
   `src/SecurityAnalyzer.cpp`; the title finding is in `SecurityAnalyzer::analyze()`.
2. A title finding is torrent-level (`fileIndex = -1`) and High: it is a
   warning about the release, not proof about a file.
3. Extend `tests/security_analyzer.cpp` with the keyword, the near-miss word
   (`serialize`), the ordinary archive and the title cases.

**Add a reputation provider**

1. Implement `ReputationProvider` in `src/Reputation.cpp` (request, parse,
   wording) and register it in the service.
2. Its key, if any, is a `SecurityKeys::Provider`; never a literal.
3. Redirects stay off for provider calls: a redirect would replay the key.
4. An upload, if the provider has one, is opt-in and says the file itself is
   sent. It never runs from a lookup and never without a stored key; keep the
   multipart body and the size cap in `Reputation.cpp`.
5. Add canned-answer tests in `tests/reputation.cpp`; no network.

**Add a test**

1. `tests/CMakeLists.txt` lists sources by hand: add the executable with
   `ftorrent_add_test()`, register it with `add_test()`, and give it a label.
2. Prefer a headless `unit` test. If it needs FLTK, use `tests/test_support.h`
   (scratch config + offscreen layout) and label it `ui`.
3. A test that needs the internet or a swarm is labelled `network` and must be
   excluded by `-LE network`.

## Definition of done

- `cmake --build` clean and `ctest -LE network` green.
- The new behaviour has a test that fails without the change, unless it is
  purely cosmetic.
- User-visible behaviour is reflected in `README.md`; structure changes are
  reflected in `ARCHITECTURE.md`.
- One commit, one intent. Do not mix a refactor with a behaviour change, and do
  not reformat unrelated code.
- Update this file when a rule, a command or a module boundary changes.
