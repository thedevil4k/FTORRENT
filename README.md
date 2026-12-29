# FTorrent

A lightweight, ad-free BitTorrent client for Windows and Linux, written in **C++20** on top of **FLTK** and **libtorrent-rasterbar**. No Electron, no bundled browser, no telemetry.

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![GitHub release (latest by date)](https://img.shields.io/github/v/release/thedevil4k/FTORRENT)](https://github.com/thedevil4k/FTORRENT/releases)
[![Build FTorrent](https://github.com/thedevil4k/FTORRENT/actions/workflows/build.yml/badge.svg)](https://github.com/thedevil4k/FTORRENT/actions/workflows/build.yml)
[![GitHub stars](https://img.shields.io/github/stars/thedevil4k/FTORRENT?style=social)](https://github.com/thedevil4k/FTORRENT/stargazers)
[![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux-lightgrey)](https://github.com/thedevil4k/FTORRENT/releases)

Current implementation status: [docs/PROJECT-STATUS.md](docs/PROJECT-STATUS.md).

![FTorrent main window](docs/img/app-screenshot.png)

> [!TIP]
> ### [Download the latest release](https://github.com/thedevil4k/FTORRENT/releases)
> Windows releases ship as an installer EXE and a portable ZIP (x64 and ARM64); Linux as Arch, Debian and RPM packages (x86_64 and ARM64).

---

## What it does

**Torrents**
- Add a `.torrent` file, a folder or a magnet link — or drop them onto the list window
- Create a `.torrent` from a folder
- Pause and resume per torrent, remove with confirmation
- **Download queue.** Preferences → Queue caps active downloads, active seeds and active torrents in total. Torrents beyond those limits wait as **Queued** and start as slots free up (the queue is re-evaluated every second). In Add Torrent, **Priority** sends a High torrent to the front of the waiting downloads and a Low one to the back, and unchecking **Start download immediately** adds it Paused until you Resume it; the priority and the paused state survive a restart. A seed that reaches the ratio or seed-time limit is paused, shows **Seed limit**, and frees its slot; Resume on it keeps it seeding past the limit until paused again, and raising/clearing the limit releases a stopped seed. 0 means no limit, and changes apply when you press OK or Apply
- Sortable list with name, size, progress, status, down speed, up speed, ETA, ratio and peers

**Speed and resource control**
- One-click **50 % rate limit** for the session (magenta when active), released back to your configured limits
- RAM usage mode: **ECO** (zero buffer), **NORMAL** (balanced), **TURBO** (max buffer)
- Global up/down rate limits, connection limits and listen port in Preferences

**Proxy and kill switch**
- The Connection tab can route tracker, peer and web-seed traffic through a SOCKS5 or HTTP proxy, with optional authentication and destination hostnames resolved through the proxy; the kill switch also turns off DHT, LSD, UPnP and NAT-PMP and leaves torrent traffic failing closed when the proxy cannot be reached
- The same rule covers the throwaway magnet, archive and quarantine sessions; the proxy password is stored with DPAPI on Windows or a 0600 file on Linux, never in `settings.ini`, and changes apply on restart
- It is not an OS firewall: search, provider and public-IP requests still use the system network, HTTP proxies cannot carry UDP trackers (use SOCKS5), and the proxy hostname itself is resolved locally

**Network interface (VPN) binding**
- The Connection tab can bind torrent traffic to one network interface, for example a VPN adapter: every session listens there and opens its outgoing connections there, and the choice list is what the operating system reports — the adapter GUID on Windows, the device name on Linux
- The same rule covers the throwaway magnet, archive and quarantine sessions; **Any interface** is the default and means the system route, and the choice applies on restart
- A bound interface that is missing or down fails closed instead of falling back to the default route: no listen sockets, no outgoing connections elsewhere, and the status line says which interface it is waiting for
- It binds torrent traffic only: search, provider and public-IP requests and the resolver's DNS lookups still use the system network, and it is not an OS firewall. A configured proxy takes precedence on the listen side inside libtorrent, while the outgoing binding still applies

**IP blocklist**
- The Advanced tab can block peers and trackers from a text file: single IPv4/IPv6 addresses, CIDR prefixes, inclusive start–end ranges, eMule `ipfilter.dat` or PeerGuardian `.p2p` lists, with the file size, line length and range count capped
- The filter applies to the main session and to the throwaway magnet, archive and quarantine sessions; if an enabled list cannot be read when a session starts, torrent traffic fails closed (all IPv4 and IPv6 addresses blocked) instead of silently dropping the list
- A blocklist only refuses the addresses it lists: it does not hide your address, is not anonymity, and does not filter search, provider or public-IP HTTP requests; changes apply on restart

**Search**
- Search torrents from the toolbar across SolidTorrents, BitSearch, Nyaa.si, The Pirate Bay (HTML and its apibay API), BTDig, Pirate Face, LimeTorrents, YTS Movies and EliteTorrent — with a proxy/mirror fallback wherever the site offers one
- A status dot next to each engine: green = reachable, red = unreachable, amber = being checked, gray = not checked yet. The check runs in the background when you first open search, and picking **Re-check engines** (the last row of the same dropdown) asks every enabled engine again without a restart; the dropdown returns to the site you had selected, so the action row can never be what a search is aimed at
- Picking a site in the dropdown queries **that site only**; the app never widens a search the user did not widen. **All engines** is an explicit first row that asks every enabled site at once, each in its own worker, with rows appearing as each one answers. A slow or blocked site costs its own line in the status bar and never holds up the rest, and the table is repainted once per burst of arrivals, not once per row
- Expand any result to see the files it downloads before downloading anything; names are shown in full whenever the window has room. When the site offers a `.torrent` link it is used directly, and its info hash is checked against the magnet so a mirror serving a different file is never shown as that row; otherwise the app asks the swarm, keeping every tracker the magnet came with and adding a few public ones for the sites that publish none. Expanding more results than can run at once queues them instead of dropping the click, and a swarm that does not answer says what the trackers and the DHT did. A torrent whose known file list contains a compressed package, a disc image (`.iso`/`.dmg`/`.img`), a video or a native Windows/Linux executable shows its badge right after the shield, before the name, in that order; when the on-demand archive check reads an index whose entries ask for a password (a RAR or ZIP file header carrying the encryption flag), a green lock is drawn between the archive and the disc-image badges and the row never pretends the content was inspected. A title that merely ends in an archive, disc-image or executable extension shows the same badge dimmed, so a hint is visible without passing for a fact — the lock has no title form, because a name cannot say whether an archive is encrypted. Video is badged only when the real file list contains one, and scripts or bytecode (`.jar`, `.py`, `.sh`, `.dll`…) never get the executable badge. Badges stop being added before the name would become unreadable
- Double-click a result (or press Enter) to download it; multi-file magnets offer one checkbox per file, so you fetch only what you want
- Press and hold any result for one second to start a multi selection: empty check boxes appear on every row, a click marks or unmarks it, and **Add (N)** opens the usual Add Torrent window for each marked result in turn. Enter adds the selection, Esc cancels it
- Mark a result with its bookmark column (Fav) to keep it in **Favorites**: the full magnet, name, size and last known seeders/leechers are saved to `favorites.txt` in the configuration directory, never as a `.torrent` file. The **Favorites** button in the search bar carries the same mark and swaps the table for that saved list (its label shows the count while searching); double-click a favorite to add it again, or click its bookmark to remove it
- Per-site categories and result pages, shown in a dedicated view with a **Back to my torrents** return

**Network monitor** — the globe button opens what the engine is connected to: every peer link with its torrent, address, port, direction, encryption state, client, rates and progress, plus the events libtorrent reported (peers banned, invalid requests, torrent, file and tracker errors). It shows the connections FTorrent has, not packet contents: there is no capture in this build.

**Preferences** — five tabs: General (download path with separate read/write/enter-folder permissions the OS reports for it, plus whether a file placed there could run, a button to switch to the protected folder, antivirus exclusion status, autostart, tray, public IP), Connection (listen port, rate and connection limits, SOCKS5/HTTP proxy with optional authentication and the kill switch, and the network interface binding with a status line for the interface it is bound to), BitTorrent (DHT, PEX, LSD, UPnP, NAT-PMP, peer encryption Off/Prefer/Require, applied on restart), Queue (active downloads, active seeds, active torrents in total, seed ratio and seed time limits) and Advanced (user agent, IP blocklist).

**Security** — the shield button in the toolbar (its icon is `security.png`) opens the provider keys in their own window: the VirusTotal API key and the MalwareBazaar Auth-Key, each with **Get free key**, **Save key** and **Remove key**. They are stored by the OS rather than in `settings.ini`, and the window shows the full path of the file that holds each one, selectable so it can be copied. The window is the only place that writes them. It also offers a **protected download folder**: a new or empty folder that becomes the default save path for every torrent (Add Torrent can still pick another one for that download), with the files inside denied execute permission, and an optional **Protect as Administrator** button that launches one short-lived elevated helper to seal it more strongly (SYSTEM-owned deny ACE and removal of the standard user's right to undo it on Windows; a `noexec` mount via polkit on Linux) while the application itself stays unprivileged.

**Security analysis before downloading**
- Every surface warns before the download starts: a shield next to the torrent name in search results, Add Torrent, the torrent list and Details
- Expanding a search row shows a risk summary and per-file tags such as `EXE`, `SCRIPT`, `ARCHIVE`, `DOUBLE EXT`, `PATH`, `SYMLINK` or `HIDDEN`
- The Add Torrent dialog analyzes the files that are currently checked, offers **Select only non-executables**, and asks for confirmation before a High/Critical selection is accepted. Every file row carries its own answer before any click: an executable is drawn in the maximum-risk red, and the row shows the same content icons as a search result (compressed, encrypted lock, ISO, video, executable), whatever route brought the torrent in — Browse, a magnet, drag and drop or a search result
- Details gains a **Security** tab with the report and every finding; the Files tab tags each entry with the same metadata analysis
- The analysis is metadata only: names, executable/hidden/symlink flags and symlink targets. No file contents are read for it, and no telemetry is sent. Opaque data containers (`.bin`, `.dat`, `.pak`, `.sav`, `.rom`) stay **Unknown** rather than low risk, and a torrent's executable flag cannot turn them into executables
- A clean report says **no known indicators**, never “safe”. When there is no file list yet, the shield stays **Unknown** instead of guessing
- **Activation and cracking keywords count.** Names are matched on word boundaries against `kmspico`, `kmsauto`, `autokms`, `kms`, `activator`, `activador`, `crack`, `cracked`, `keygen`, `patch`, `serial`, `nulled`, `warez`, `hacktool`, `bypass`, `preactivated` and `pre-activated`. On a runnable file, an archive or a disk image the finding is **High** risk; on a plain text file it is only context. The torrent **title** is analyzed too and becomes its own high-risk finding, so a `.rar` called “KMSPico 10.1.8 … Activator” is flagged even when no file name repeats it
- **Reputation by hash, on request.** Clicking a shield or **Check hash only** in Add Torrent asks VirusTotal and MalwareBazaar about the file's SHA-256, and only then. The hash comes from the torrent metadata; when the metadata does not carry a whole-file hash and the file is already complete on disk, FTorrent hashes it locally and asks about that, without uploading anything. Otherwise it says exactly `VT no disponible antes de descargar el archivo completo.` instead of downloading the file to compute one
- **Archives without the archive.** For a RAR or ZIP, **Check archive** reads the archive index from a temporary folder that is deleted immediately, lists the entries and reports whether anything inside can run; the answer comes with the entry list itself (path, size and tags such as `[EXE]` or `[ENCRYPTED]`), eight lines in the search row and all of them in Details. Available from a search row, Add Torrent and Details; in Add Torrent the highlighted `.zip`/`.rar` is the target, so it does not need to be checked for download. When the file is already downloaded, Details reads the real archive in place instead of fetching pieces, and a password-protected one is reported rather than opened
- Both providers need a key: VirusTotal's API key and the abuse.ch Auth-Key that MalwareBazaar now requires (it answers HTTP 401 without one). Keys never live in `settings.ini`: they are stored with Windows DPAPI, or in 0600 files on Linux, in the **Security** window opened from the toolbar shield. That window has a **Get free key** button for each provider; pasting a key and pressing **Save key** stores it. A provider without a key is skipped and the other is still asked. No key is ever shipped with FTorrent: a key inside a distributed binary is extracted in seconds, and both providers issue them per account
- **Download to quarantine, on request.** The **Download to quarantine** button in Add Torrent fetches only the pieces that cover the highlighted file into a fresh folder under the system temporary directory and seals it. Files there are denied execute permission (a `FILE_EXECUTE` deny ACE for `Everyone` on Windows, `0700`/`0600` on Linux), the ACE is inherited by files inside the subfolders libtorrent creates, and the module verifies with the operating system that a sealed file can no longer be opened for execution. Right under the quarantine path the dialog shows the permissions the OS reports for that folder (`read`, `write`, `enter (folder)` and whether files here can run), the same line Preferences shows, so the no-execute claim can be checked at a glance. The SHA-256 is computed from those bytes and shown with the folder it came from; asking the providers is a separate click on the shield or **Check hash only**, so a quarantine download never sends anything to a provider on its own. The download itself is unpaused from the first byte, adds the public trackers when the torrent carries none or dead ones, shows its phase and percentage (including “waiting for peers”), and gives up only after 60 seconds without progress instead of a flat deadline. The file is kept until the dialog closes so it can be read or uploaded, then the folder is deleted. When you add a torrent by magnet, the dialog fills its file list from the swarm once the metadata arrives, so there is something to select; the button enables when the list is known
- **The archive is opened where it cannot run.** When the quarantined file is a RAR or ZIP, FTorrent lists it in place, extracts up to eight entries into `<quarantine>/extracted`, and hashes each one as it is written. Those entries are the runnable ones plus any opaque data files beside them (for example an installer's `.bin` payload), which share the same cap; an archive with nothing runnable is not unpacked. Entry names are never used as paths: `../../evil.exe` is written as a plain file name inside the quarantine folder. A password-protected archive is reported as such; no password is guessed or asked for, and nothing inside it is hashed. Each extracted digest is then checked with VirusTotal and MalwareBazaar, one at a time, and shown with the full SHA-256 in the list under the panel
- **Optional upload.** **Upload to VirusTotal** sends the quarantined *file itself* (not only its hash) and asks for confirmation naming the file first. The **Upload automatically after quarantine** checkbox starts off in every dialog and never persists between runs; when ticked, each automatic upload still asks for confirmation naming the exact file because the file leaves the machine. Both are disabled without a key; files over 32 MiB go through VirusTotal's upload-URL flow, and anything over 650 MB is refused with that reason. This is the only path that uploads anything, it needs the user's click or opt-in, and a provider is never asked on its own. A file VirusTotal already holds is reported as a duplicate; the shield looks up its report. A report whose analysis has not finished says so, instead of claiming a count of zero engines
- **A protected download folder, for prevention.** The **Security** window can create a new or empty folder, apply the same no-execute rule as quarantine (`NoExecute`, verified by asking the operating system), and make it the default save path. Only a new or empty folder is accepted: sealing one that already holds the user's programs would stop those programs from running, and a populated folder without the protection marker is refused even on the repair button unless the user explicitly confirms. Add Torrent prefills the field with it and still lets one download choose another folder; copying a file out of the protected folder is how the user chooses to run it. FTorrent never executes anything it downloads
- The former post-download VirusTotal and RAR/ZIP inspection actions remain retired; `FileHash`, `ArchiveInspector` and `VirusTotal` stay as internal engines for the pre-download analysis and the explicit quarantine upload
- Archive support is optional at build time

### Archive formats

**Check archive** never downloads the archive itself, so what it can list depends on where the format keeps its index:

| Format | What you get | How it is read | Enabled today |
| :--- | :--- | :--- | :--- |
| ZIP | the complete list | central directory at the end (two pieces) | yes |
| RAR5 (RAR 5.0 and later) | the complete list | headers at both ends (two pieces) | yes |
| RAR 1.5–4.x | a **partial** list, labelled as such | headers walked one by one, packed data skipped, bounded to a tenth of the archive's pieces (64 at most) or to the deadline | yes |
| 7z | candidate for a complete list | metadata sits at the end and may be compressed, so it needs its own bounded read rather than two pieces | no |
| CAB | candidate for a complete list | file entries follow the header at the start | no |
| TAR (uncompressed), ARJ, LZH | partial, like old RAR | headers interleaved with the data | no |
| single-file `.gz`, `.bz2`, `.xz`, `.zst` | not listable | one stream, no index | no |

The extension only says `.rar`; the version comes from the file's signature (`RAR!` plus `0x01 0x00` is RAR5), which is why the variant is named after the index has been read. An archive whose headers are encrypted cannot be listed at all and is reported as password-protected, not as broken. The same answer is given when the headers look ordinary but skipping an entry's data fails because it is encrypted: the per-entry flag is not the only evidence the check uses.

#### How the pre-download check works (implementation attempt; needs real-world testing)

This flow is implemented on `experimental` and covered by offline/loopback tests, but it still needs testing against real torrents/swarms before it can be considered reliable.

1. **Target selection.** In Add Torrent the check uses the highlighted `.zip`/`.rar` row (falling back to a checked or first archive). In search rows and Details it uses the archive chosen there. Only `.rar`/`.zip` paths are accepted for pre-download listing.
2. **No full download.** A throwaway probe session asks peers for only the data needed to read the archive index: ZIP reads the central directory at the end (two pieces), RAR5 reads headers at both ends (two pieces), and RAR 1.5–4.x walks headers sequentially with a bounded piece budget and deadline.
3. **Read-only inspection.** The fetched bytes are written to a temporary folder under the config directory, read with the archive inspector (libarchive, when built in), and deleted afterwards. No file inside the archive is opened or decompressed, and nothing is written to the download folder.
4. **What is reported.** The result lists entries (path, size, tags such as `[EXE]` or `[ENCRYPTED]`) and summarizes runnable indicators by name/metadata. A partial RAR 1.5–4.x walk is always labelled **partial** and never presented as complete.
5. **Password protection.** If headers/entries report encryption, the UI marks it password-protected and states that the protected content cannot be inspected before downloading. It does not claim the archive contents were inspected.
6. **Limits/failure modes.** The check depends on peers delivering the required pieces before the deadline; a slow or unavailable swarm can make it fail or time out. Unsupported formats, unreadable indexes, or missing build-time archive support are reported as not listable/unsupported rather than guessed.


**Interface**
- Dark and light themes; dark is the default and theme choice is per session
- One palette and one typeface for every window: the scheme, the flat rounded buttons and fields and the UI font (`Segoe UI` where the system has it) come from one place, so a dialog opened later looks like the window it came from
- Censorship toggle in the status bar, to hide sensitive fields from screenshots
- Status bar with torrent counts, latency, RAM, version and — only if you ask for it — your public IP

---

## Building from source

Requires **CMake 3.15+** (**3.21+ on Windows**, where `RUNTIME_DEPENDENCIES` packages the DLLs), a C++20 compiler (GCC 11+, Clang 14+ or VS 2022), **FLTK**, **libtorrent-rasterbar 2.0+**, **OpenSSL**, zlib, libpng and libjpeg. **libarchive** is optional and backs the internal read-only RAR/ZIP engine. The exact versions and the pinning policy are in [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md).

```bash
# Linux — installs every build and test dependency first
./scripts/linux/setup/setup-linux.sh

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/FTorrent
```

```powershell
# Windows — installs vcpkg dependencies first
.\scripts\windows\setup-windows.bat

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

The app resolves its `assets/` folder next to the executable, so run the binary from the build tree or copy `src/assets/` beside it.

Full step-by-step instructions: **[COMPILE-GUIDE.md](COMPILE-GUIDE.md)**. Packaging and installers: **[scripts/BUILDING.md](scripts/BUILDING.md)**.

## Tests

The suite is CTest-based and off by default, so a normal build stays a plain app build with no test-only dependencies.

```bash
bash scripts/linux/tests/run-tests.sh        # configure, build and run the offline suites
bash scripts/linux/tests/run-tests.sh --all  # include `flows`, which needs the network
```

That is the same three steps CI runs, and on a machine without a graphical session it wraps the run in `xvfb-run`, so the suites still have the display FLTK asks for. By hand, the same thing is:

```bash
cmake -S . -B build -DFTORRENT_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

For the quick deterministic contract subset (UI buttons/lifecycle, hash-only
provider flow, quarantine flags and folder sealing):

```bash
ctest --test-dir build -L fast --output-on-failure
```

That subset runs in about 30 seconds on Windows and needs no network or API
key; the full offline suite remains the release gate.

For memory errors and undefined behaviour, build with the sanitizers CI also uses (GCC/Clang, Linux):

```bash
cmake -S . -B build_asan -DCMAKE_BUILD_TYPE=Debug \
    -DFTORRENT_BUILD_TESTS=ON -DFTORRENT_SANITIZE=address,undefined
cmake --build build_asan
ctest --test-dir build_asan --output-on-failure -LE network
```

The parsers also have libFuzzer harnesses (Clang), run for a bounded time each:

```bash
bash scripts/linux/tests/fuzz.sh              # 60 s per target
FUZZ_SECONDS=300 bash scripts/linux/tests/fuzz.sh
```

| test | what it covers |
| :--- | :--- |
| `toolbar_layout` | toolbar geometry and the level thresholds across every width from 400 to 1920 px |
| `toolbar_clicks` | every toolbar button hit-testable and clickable at the narrowest supported width, the latency slot always leading the status bar, plus opening/closing the search view, the engine status dots, the **Re-check engines** action row (it restores the previous selection and asks again), and a clean, segfault-free shutdown |
| `add_torrent_dialog` | the Add Torrent file list: every visible widget clear of the others, each row's risk colour and content icons (an executable at maximum risk), and the protected folder prefilling Save to while staying editable |
| `torrent_details` | the Torrent Details window: it is a top-level window with a corner X, Close hides only the dialog, and tearing it down leaves the main window alive |
| `icons_full` / `icons_missing` | icon rendering, toolbar levels and spacing, with and without the on-disk assets |
| `flows` | preferences, add, remove, rate limit, search, file lists, pause/resume end to end |
| `file_hash` | SHA-256 vectors and VirusTotal URL validation |
| `http_client` | the Windows proxy rule: a manual proxy and a PAC script are kept, automatic discovery is dropped |
| `archive_inspector` | read-only listing and hashing inside a generated ZIP and the RAR5/ZIP fixtures, plus its refusals for bad input (built when libarchive is found) |
| `archive_local` | a downloaded archive read in place through `ArchiveCheckTask`: a plain ZIP lists, a password-protected RAR reports the lock instead of an empty listing (built when libarchive is found) |
| `security_analyzer` | metadata heuristics: file families, hostile names, activation keywords, the torrent title, symlinks, torrent-level counts and the non-verdict wording |
| `security_badge` | risk labels/palette, name sanitising and the rendered shield |
| `security_keys` | the secret store through the provider key layer: round trip, removal, per-file separation and the absence of the key from the stored bytes |
| `proxy_config` | SOCKS5/HTTP mapping, the kill switch turning discovery off, the invalid port failing closed, the password stored outside `settings.ini`, and credentials cleared when the proxy stops using them |
| `network_binding` | the interface identifier rules, the settings round-trip, the `listen_interfaces`/`outgoing_interfaces` mapping, the fail-closed device for a malformed value and the adapter list the Preferences choice comes from |
| `security_dialog` | the Security window: one secret field and one Save/Remove pair per provider, both Get free key buttons carrying their provider logo, the real key-file path shown for each, pasted keys normalised, removing one key leaving the other alone, creating a protected folder that seals a file written afterwards, and the optional elevated-seal button |
| `quarantine` | the no-execute download folder: creation under the temp directory, a file still readable for hashing after sealing, a nested file inheriting the rule, and complete removal |
| `protected_download` | the preferred download folder: a new or empty folder is accepted, a populated one is refused and keeps its permissions, files written later inherit the rule, and a deleted folder is recreated and sealed before use |
| `folder_access` | the OS's answer for a path: a real folder is readable/writable/enterable, a sealed file stays readable but cannot run, a protected folder's future files are probed for runnability, a missing path claims nothing, and an ordinary executable is still reported as executable |
| `preferences_dialog` | the General tab: read/write/execute shown and colored separately, the antivirus line present, the protected folder shown when it is on, the button switching to it, and OK either keeping it or turning it off with a warning; the Connection tab's proxy and network-interface controls have no overlapping widgets, save an authenticated proxy and kill switch, store the chosen interface, report a bound interface that is absent as fail-closed and keep it across OK; the BitTorrent encryption choice is stored; the Queue tab shows the five limits, has no overlapping widgets and stores new values on OK |
| `peer_latency` | how peer round-trip samples become one number: unusable samples dropped, the median chosen, and no sample reported as -1; a loopback TCP connect proves the no-peer fallback measures a real number and a closed port reports none |
| `settings_manager` | one configuration directory, an atomic save that leaves no truncated file behind, malformed numbers falling back to the default, and 0700/0600 permissions on POSIX |
| `antivirus_exclusion` | the exclusion match by whole path component, separators and case, and the platform probe's honest "not available" |
| `single_instance` | one process per configuration directory: the first acquires the lock, the second is refused with a reason |
| `torrent_session` | a real session adds a torrent, applies the peer encryption policy, the authenticated proxy with the kill switch overriding discovery and the network interface binding, the default queue limits and a live queue change, and writes its resume data on shutdown (no peers, no network) |
| `queue_policy` | the queue's defaults and clamped ranges, zero as unlimited, the mapping to libtorrent's active/seed keys, the ratio/time hard-stop boundary and the settings round-trip |
| `torrent_manager` | the manager's engine list: one torrent listed once, rates from one snapshot, a removal reflected by the next sync; Queued versus Paused; a High priority magnet taking the only active slot and the normal one starting when it is paused; a resumed torrent beyond its seed limit; and a restored 1.00x seed paused by a 50% ratio limit |
| `engine_catalogue` | `engines.ini`: adding an engine, replacing a built-in by name, disabling one, the problems a broken file reports, and the floor that brings the built-ins back when everything is disabled |
| `archive_sandbox` | the helper process a quarantined archive is read in: the report round trip, the same answer as the in-process reader on a real ZIP, and the marker that stops a helper from starting another |
| `engine_benchmark` | the engine tick measured against the per-handle `status()` sweep it replaced, both printed side by side for comparing builds; only the deterministic checks are asserted (an empty start, the fleet listed once, a tick far below a frame) |
| `open_folder` | the POSIX opener gets a path as one literal argument and no shell interprets it (skipped where the opener is not xdg-open) |
| `quarantine_download` | the flags a quarantine download must clear (a parsed magnet starts paused), default trackers and the idempotent preparation used by a retry, and a RAR/ZIP read in place: runnable entries and accompanying opaque data extracted and hashed under the shared cap, a traversal name kept inside the folder, opaque data alone left packed, a password-protected archive reported, and everything sealed (built when libarchive is found) |
| `reputation` | provider parsing from canned answers, the service's states and wording, and the exact no-hash sentence |
| `archive_preflight` | piece arithmetic, sparse head+tail assembly, and a real ZIP/RAR5 listing rebuilt from only its two ends |
| `security_events` | the engine event log: order, the capacity cap and which end it drops |
| `search_results` | batched rows accumulate instead of replacing, and the sorted view follows the sort column as rows land |

| `favorites` | favorites kept by full magnet (trackers included) in `favorites.txt`: load/save round-trip across restart, dedupe by info hash, toggle/remove, odd characters escaped, malformed lines skipped, and no `.torrent` file written |
| `search_scope` | picking a site asks exactly that one engine; All engines is explicit |
| `search_parse` | a published magnet keeps its `tr=` trackers, each row gets its own `.torrent` link, and a relative link is never guessed |
| `filelist` | the trackers and DHT nodes every probe uses, `.torrent` hashing and the sample-torrent parser |
| `filelist_network` | against the real swarm: Nyaa's `.torrent`, the hash check that refuses a different torrent, a trackerless Pirate Bay magnet reaching its peers, the wording of an empty swarm, and the streaming search resolving EliteTorrent rows into magnets, `.torrent` links and counts |
| `add_torrent_dialog_hash` | the quarantine path shown while pieces are downloaded, the explicit **Check hash only** flow against a fake provider (one click, only the 64-character SHA-256, no upload), the auto-upload rule (off unless the box is ticked and the download succeeds), and the real worker is joined before exit (no swarm; the download itself is `torrent_file_hash`) |
| `elite_torrent` | EliteTorrent's own ad-shortener bypass module: base64 layers plus ROT13, full ad links and raw values, magnet and `.torrent` targets, relative paths with spaces turned into absolute URLs, and the page's `Semillas`/`Clientes` counts |
| `ram_mode` | ECO/NORMAL/TURBO decide buffering only: no connection, active-slot or rate limit is part of the pack |
| `peer_encryption` | Off/Prefer/Require mapping to libtorrent's encryption policy, unknown fallback and settings round-trip |
| `ip_blocklist` | CIDR/range/eMule/PeerGuardian parsing, file and rule caps, settings round-trip and the fail-closed filter |
| `authenticode` | Authenticode signatures read from disk without running the file, and the exact signature wording (operating-system fixtures, no network) |
| `public_ip` | ipinfo/ipapi answer parsing: a plausible address and two-letter country, nothing from markup |
| `virustotal_live` | manual live round trip with a real key and upload; skipped (exit 77) without a key; labelled `network` |
| `archive_preflight_network` | the preflight check against a loopback seeder; proves the archive itself was never downloaded (labelled `network`) |
| `format` | exact byte, rate and duration strings every surface uses |
| `ui_workers` | resume-writer, public-IP and peer-latency work off the UI thread, a hash download cancelled in flight, and the cancel-then-join path |
| `ui_lifecycle` | memory/lifecycle guard: 80 open/close cycles of Security, Preferences and Add Torrent dialogs in ~6 s, no worker left behind by `WorkerRegistry::joinAll()`, and RSS growth below 16 MiB on normal builds (skipped under ASan's quarantine) |
| `button_audit` | every button and choice in Security, Preferences and Add Torrent has a callback (and buttons have labels); safe non-modal buttons are clicked and Close/Cancel are verified to respond |
| `elevated_seal` | the optional elevated-seal helper: helper flag, second-generation marker refusal, and on Windows a real `FTorrent.exe --elevated-seal` run that seals an empty folder, writes the marker and makes a later file readable but not executable; a populated folder is refused |
| `quality_gates` | the promises that are about the tree and the wording rather than the behaviour: the file size limit, the exact no-hash sentence, the badge order, the shield on all four surfaces, the providers asked only from a click, and no API key in the binary |

`flows`, `filelist_network`, `archive_preflight_network`, `torrent_file_hash` and the manual `virustotal_live` are labelled `network`; drop them with `ctest --test-dir build -LE network` for an offline run. (`archive_preflight_network` and `torrent_file_hash` use a loopback peer and leave the machine; `virustotal_live` needs a key and is skipped without one.) Tests redirect the settings directory to their own scratch space and never read or delete yours.

CI builds and runs the offline subset on pushes and pull requests that touch code, and a `quality` job holds the tree to its own gates: the compiler is asked to fail on its own warnings (`-DFTORRENT_WARNINGS_AS_ERRORS=ON`), the product invariants are checked against the source tree, and cppcheck 2.19 plus clang-tidy are run; see [.github/workflows/build.yml](.github/workflows/build.yml).

---

## Repository layout

| path | contents |
| :--- | :--- |
| `src/` | the application: `MainWindow`, `TorrentSession`/`TorrentManager`, `SearchEngine`, `PreferencesDialog`, `AssetLoader`, `Resources`, `ToolbarLayout` |
| `tests/` | the CTest suite |
| `scripts/` | dependency setup, compilation and packaging scripts per platform |
| `docs/` | the public site sources (`index.html`) and its assets; `docs/history/` keeps the old phase reports |
| `packaging/` | Arch, deb and rpm packaging |

Architecture notes live in **[ARCHITECTURE.md](ARCHITECTURE.md)**; the rules a
change has to follow — invariants, module boundaries, test commands and recipes
— live in **[AGENTS.md](AGENTS.md)**.

---

## Documentation

- **[AGENTS.md](AGENTS.md)** — how to change this code: invariants, commands, module map, recipes
- **[ARCHITECTURE.md](ARCHITECTURE.md)** — how the code is put together
- **[USER-GUIDE.md](USER-GUIDE.md)** — using the client
- **[FUTURE_UPDATES_IDEAS.md](FUTURE_UPDATES_IDEAS.md)** — evaluated ideas we parked (and why)
- **[MULTITHREADING-ARCHITECTURE.md](MULTITHREADING-ARCHITECTURE.md)** — the asynchronous core
- **[COMPILE-GUIDE.md](COMPILE-GUIDE.md)** — building it yourself
- **[DEPLOYMENT.md](DEPLOYMENT.md)** — releases and packaging
- **[docs/history/](docs/history/README.md)** — phase reports kept for their decisions, not current

---

## What changed recently

- **The window wears the provider's own mark.** **Upload to VirusTotal** in Add Torrent now carries the VirusTotal logo the Security window already puts on its *Get free key* button, loaded from the same `assets/virustotal.png`, instead of a bare label; the report button beside it keeps its label and was resized to give both room.
- **Favorites are marked, not flagged.** The Fav column and the Favorites button draw one bookmark mark — an outline for a result that is not kept, a solid amber one for a favorite — from `BookmarkIcon`, so the two surfaces cannot drift apart. The column keeps its place and width, and clicking the mark still toggles the favorite.
- **One palette for the whole app.** `Theme` owns the dark and light schemes, the UI font and the flat, slightly rounded boxes every button and field is painted with; the dark scheme is a near-black rather than pure black, the light one a soft grey rather than the toolkit's bevel, and bold labels are the bold face of the same family. Dialogs opened after the window inherits the scheme instead of keeping the toolkit's grey.
- **Latency is always on screen.** It now *leads* the status bar, before torrents, RAM, version and IP, so no narrow window or long tail can clip it. With no peer RTT the manager falls back to a payload-free TCP connect to fixed public endpoints, and a failed later probe keeps the last valid number instead of flickering back to `--`; the peer median still wins as soon as one exists.
- **EliteTorrent rows carry both download links and the swarm counts.** Both search paths (`search()` and, crucially, the `searchStreaming()` the app uses) now resolve the detail pages before batching rows, so every row arrives with its magnet, its `.torrent` link and its counts. The ad shortener is still decoded locally and never opened; relative `.torrent` paths with spaces become absolute encoded URLs, a torrent-only page is turned into a magnet through the file's info hash, and `Semillas` / `Clientes` are read when the page prints them.
- **Provider buttons wear their logos.** The Security window loads the VirusTotal and MalwareBazaar PNGs from `assets/` for each provider section and its Get free key button; a missing asset leaves the text-only fallback.
- **There is a real download queue.** Preferences gains a **Queue** tab: active downloads, active seeds and active torrents in total, plus a ratio limit and a seed-time limit. Torrents beyond the active limits wait as **Queued** and start as slots free; the queue is libtorrent's auto-managed one, re-evaluated every second instead of every 30. A seed that reaches the ratio or the time limit is paused by the manager and shown as **Seed limit**; Resume keeps it seeding past the limit until paused again. The Priority dropdown in Add Torrent was never read before: High now goes to the front of the waiting downloads and Low to the back, and **Start download immediately** unchecked adds the torrent Paused until you Resume it. Zero means no limit, and limits apply when OK is pressed without a restart.
- **Engines can be re-checked on demand.** The reachability dots used to be asked once, when the search view was first opened, so a site that was down at that moment stayed red for the whole session. **Re-check engines** is now the last row of the engine dropdown: picking it puts the previous selection back (the action is not an engine, and a search is never aimed at it) and runs every enabled engine's probe again, with the amber "Checking search engines" line and the dots updating as they answer. Re-checks join the previous round's threads before starting another one, and a re-check waits if a round is still in flight. Re-checking while a search runs updates the dots without taking over the search's status line.
- **One row per torrent, however many engines found it.** With All engines the same info hash used to arrive once per site. Now a copy from a second engine is folded into the row already shown: the higher seeder count, the `.torrent` link if the first copy had none, the magnet with more trackers, and both engine names in Source. A check mark stays on the torrent it was put on, and a result with no magnet yet cannot be matched, so it is kept as it came.
- **The search engines are editable.** A new `engines.ini` next to `settings.ini` can add a site, point a built-in at a mirror by naming a section after it, or switch one off with `activo=0` — without waiting for a release. A missing or broken file leaves the built-in catalogue exactly as it was, and a file that disables everything brings it back.
- **The engine reports its own status.** libtorrent now builds the per-torrent status on its own thread and hands it over in a batch (`post_torrent_updates()`), instead of the UI thread asking every handle for one on each tick. The table and the speed totals read that batch. A torrent that stops transferring shows 0 B/s instead of the last speed it had, because libtorrent only reports a torrent while its rate is above zero and the app clears the rates of the ones it stops hearing about.
- **Torrent traffic can be bound to one interface.** The Connection tab lists what the operating system reports (a VPN adapter, for example) and every session — the main one, the magnet and archive probes and the quarantine download — listens and connects only there. A bound interface that disappears fails closed rather than using the default route, a saved interface that is absent stays in the list as "(not present)" so OK cannot drop it, and a hand-edited `settings.ini` with an unusable value fails closed instead of silently meaning "any interface".
- **Proxy and kill switch.** The Connection tab can route tracker, peer and web-seed traffic through SOCKS5 or HTTP (with optional authentication), with destination hostnames resolved through the proxy; the kill switch also turns off DHT, LSD, UPnP and NAT-PMP and fails closed when the proxy is unreachable. Probes and quarantine downloads follow the same rule, the proxy password never enters `settings.ini`, and settings can now be read safely from worker threads.
- **The suite can run under sanitizers.** A CMake option builds the tests with ASan and UBSan (GCC/Clang), and a CI job runs the headless half with leak detection and the UI half under xvfb. The first run is clean: 35/35 offline tests, with only FLTK/fontconfig leaks at exit.
- **More search engines.** LimeTorrents, YTS Movies and EliteTorrent join the catalogue: the first two turn the info hash the listing publishes into a magnet, and EliteTorrent's magnet is decoded from the ad shortener on each result's detail page.
- **A huge file list no longer freezes Add Torrent.** The first 5000 rows are drawn, every file stays selected in a model, and **Show all** adds the rest; the same model feeds the priority list, the hash and archive targets, so nothing hidden is silently skipped.
- **Less work per tick.** The engine snapshot now runs at 5 Hz instead of 10, synchronising the torrent list is linear instead of quadratic, and the status bar takes its rates from the one status snapshot already taken for the table instead of asking every handle twice more.
- **A downloaded archive can be read from Details.** Once the file is complete, **Check archive** lists the real archive in place instead of fetching pieces, and a password-protected one is reported rather than opened.
- **The download folder is inspected, not assumed.** Preferences shows read, write and execute as three separate green/red answers and reports whether Windows Defender excludes the folder; Add Torrent shows the same permissions before a download starts.
- **Checking engines is visible.** Opening search turns each engine dot amber while its probe is out and shows an animated "Checking search engines" line, instead of gray dots that could mean slow or broken.
- **Quieter, more honest defaults.** Latency comes from the peers already connected, with a short payload-free TCP connect as the fallback when none has answered; a new torrent no longer receives extra trackers from `trackersadd.txt`; the PEX and NAT-PMP switches reach libtorrent; all state lives in one private configuration directory saved atomically; a second instance is refused; and resume data is written before the session closes.
- **Preferences shows what the download folder allows.** The General tab prints the operating system's answer for read, write and execute on the path in the field, offers a button to switch to the protected folder from Security, and says before OK when saving another path would turn that protection off.
- **A protected download folder, on request.** The Security window can create a new or empty folder, deny execution there and make it the default save path; Add Torrent still overrides it for one download. Files written there later inherit the rule, and a populated folder is refused rather than sealed.
- **The file list answers before the download.** Every row of Add Torrent is drawn in its own risk colour (an executable at maximum risk) and carries the same content icons as a search row: compressed, encrypted lock, ISO, video and executable. It applies to a `.torrent` opened with Browse, dropped on the window, handed over by a search row or resolved from a magnet.
- **Security owns its own window now.** The shield in the toolbar opens the provider keys; at that point Preferences kept four tabs (the Queue tab came later). Add Torrent gains a real quarantine folder (no execute permission, deleted when the dialog closes), the optional file upload to VirusTotal behind its own confirmation, activation/cracking keywords and torrent-title analysis, and RAR password detection that also catches a data read that fails on encryption, not only the per-entry flag.
- **Toolbar rebuilt around one owner.** Bar and button sizes, spacing, the three toolbar levels and the centring arithmetic all live in [`src/ToolbarLayout`](src/ToolbarLayout.h), a policy module with no FLTK dependency. The bar is centred at every width from the 720 px minimum upwards, and the child count that `requiredWidth()` multiplies by the gap is derived from the same table that sizes the widgets, with a startup check that aborts if the pack ever disagrees.
- **Assets load from disk with a compiled-in fallback.** [`AssetLoader`](src/AssetLoader.h) provides the toolbar PNGs at the right size; if one is missing, the built-in glyph is used instead, so a button is never blank. The XPM glyphs are resampled to 26 px at startup rather than scaled by the widget.
- **Public IP in the status bar is off by default.** A new installation does not look its address up online until you tick the box; an existing `ShowPublicIp=true` is left alone.
- **The 50 % rate limit button says so.** Its tooltip now reads `Limit network speed 50%`.
- **A test suite in the repository.** CTest programs built from the same objects the app ships.
- **Post-download security UI retired.** The Details window no longer offers “Open in VirusTotal” or “Inspect Archive”. `FileHash`, `ArchiveInspector` and `VirusTotal` stay as internal engines for the pre-download analysis and the explicit quarantine upload; no file is uploaded on its own and no telemetry is sent.
- **Metadata risk analysis before downloading.** A shield now sits next to the torrent name in search results, Add Torrent, the torrent list and Details. Expanding a search row shows the risk summary and per-file tags; Add Torrent analyzes the checked files and can select only non-executables; Details has a Security tab. The analysis reads names and metadata only, and says “no known indicators” rather than “safe”.
- **The hash is always on show.** Every expanded result, the Security tab of Details and the Add Torrent panel print the whole-file **SHA-256** the metadata carries, with the file it belongs to, or say plainly that the metadata has none and that the file is never downloaded just to compute one. That line does not depend on a provider answering: the user is entitled to know which hash was used

- **Reputation and archive checks, on demand.** Clicking a shield looks the file's SHA-256 up in VirusTotal and MalwareBazaar; **Check archive** reads a ZIP or RAR index without downloading the archive. Neither runs without a click, a lookup sends only the hash, the archive check reads only an index, and without a whole-file hash FTorrent says so plainly instead of downloading the file.
- **Network monitor.** The toolbar globe shows every peer link and the events the engine reported, with no packet capture and no claim to one.
- **One version, one place.** `project(FTorrent VERSION ...)` feeds the user agents through `src/Version.h`; a release bumps one number, and the `security_events` suite fails if the definition stops reaching the code.
- **Both checks reach every surface.** Search rows offer the archive check under the expanded file list, Details has a **Check archive** button on its Security tab, and a completed file with no metadata hash is hashed on this machine and looked up only when the user asks. The local hash is described as local in the answer.
- **Search engines report their reachability.** A green, red, amber or gray dot next to each engine in the dropdown (amber while it is being checked), probed in the background when search is first opened with no new dependencies. **Re-check engines**, the last row of the same dropdown, asks every enabled engine again on demand without a restart; the dropdown goes back to the previous engine first, so the action row can never become the engine a search is aimed at.
- **Magnets can be picked file by file.** The Add dialog lists a magnet's already-resolved files with one checkbox each; the file rows under each result are separated so multi-file torrents read clearly.
- **Search results survive small windows and use wide ones.** Names ellipsize by pixels (full name when it fits), double-click and Enter both download, and cancelling the dialog keeps the results.
- **Probe threads shut down cleanly.** Engine checks are joinable workers instead of detached threads, which fixes an exit segfault the suite caught; `FUTURE_UPDATES_IDEAS.md` parks what we evaluated and deferred.
- **Expanding a result finds the file list again.** The generic parser was rebuilding every magnet from its info hash, which threw away the trackers the site published and left live swarms looking dead; the link is now kept as published. Nyaa.si, BitSearch and SolidTorrents also publish a `.torrent` button, which is now used first and accepted only when its info hash matches the magnet. The probe adds public trackers for trackerless magnets, bootstraps the DHT against nodes that actually answer, queues expansions beyond the four that can run at once instead of dropping the click, and names what the trackers and DHT did when nobody answers.

## Security

How to report a problem privately is in [SECURITY.md](SECURITY.md). What
FTorrent protects, from whom, and where the protection stops is in
[docs/THREAT-MODEL.md](docs/THREAT-MODEL.md).

## License

Distributed under the MIT License.
