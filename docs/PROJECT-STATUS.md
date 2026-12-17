# FTorrent project status

Living snapshot for whoever picks this up next. It records what is being
implemented, what already landed and what is still open. `AGENTS.md` is the
contract for how to work here; `ARCHITECTURE.md` explains the design; this file
is the state of the work.

- **Branch:** `experimental`
- **Last status update:** 17 December 2026, at `fad767a`
- **Platforms:** Windows (primary), Linux. macOS is not supported (no hardware
  to test it). Flatpak is parked because Flathub declined the app.
- **Latest portable the owner is testing:** `D:\FTorrent-0.6.0-win64-portable-test-fad767a`

## At a glance

| Area | State |
| :--- | :--- |
| Core client (session, list, add/remove, resume) | Working |
| Metadata security analysis | Working, experimental wording rules |
| Reputation by hash (VirusTotal, MalwareBazaar) | Working, opt-in per click; an upload waits for the analysis and shows the verdict |
| Peer protocol encryption | Off / Prefer (default) / Require in Preferences; applied at session start |
| Proxy and kill switch | SOCKS5 or HTTP with optional authentication; kill switch also disables DHT/LSD/UPnP/NAT-PMP; applied to the main, probe and quarantine sessions on restart |
| IP blocklist | Off by default; CIDR, range, eMule and PeerGuardian files parsed under caps; applied to peers and trackers in the main and throwaway sessions; fails closed if an enabled file cannot be read |
| Quarantine + protected download folder | Working, verified with the OS |
| Archive index check (pre-download) | ZIP/RAR; other formats after download |
| Search engines | 10 built in; see below |
| Windows CI dependency pin | Added (`vcpkg.json` + pinned checkout), not yet CI-validated |
| Sanitizer gate | ASan+UBSan job added and locally clean |
| Fuzzing | Harnesses for four parsers, no crashes found |
| Code signing / signed updates | Deferred to 1.0 |
| `std::regex` cost | **Measured**: linear on the shipped selectors, bounded by the 5 MiB body cap, guarded by a test |
| Work on the UI thread | The public-IP lookup, the peer-latency sample, the hash download, the archive check, the local file hash and the resume-data write all run on workers; nothing in the UI timer blocks |

## The phase plan

### Phase 0 - make the promises true: COMPLETE
- Latency comes from connected peers, never from pinging a public host.
- A new torrent no longer receives trackers from `trackersadd.txt`.
- PEX and NAT-PMP reach libtorrent; dead switches were removed.
- One configuration directory, 0700/0600 on POSIX, atomic `settings.ini`.
- One instance per configuration directory.
- Shutdown saves resume data and follows libtorrent's teardown order.
- The hash download folder is unique and sealed; POSIX openers use `execvp`,
  not a shell.

### Phase 1 - hardening: IN PROGRESS
Done:
- `SECURITY.md` and `docs/THREAT-MODEL.md`.
- Dependabot for GitHub Actions.
- Protected folder verified by a marker the OS still refuses to execute.
- macOS dropped as a target; Flatpak job parked.
- libtorrent 2.0 floor enforced by CMake; `docs/DEPENDENCIES.md`.
- `FTORRENT_SANITIZE` CMake option and an ASan+UBSan CI job.
- libFuzzer harnesses for the search parser, magnet decoder, in-memory archive
  listing and metadata analyzer.
- vcpkg manifest with a pinned baseline, and both Windows jobs check out that
  same vcpkg commit.

Still open:
- **Validate the vcpkg pin in CI** (the only unverified part; the manifest
  resolves in WSL).
- cppcheck 2.19 over `src` and `tests` (warning, performance, portability):
  no findings; the suppressions file says which three patterns are on purpose.
- TSan in CI: it only reports races inside libcrypto/libtorrent teardown today.
- Code signing and signed updates: explicitly deferred to a stable 1.0.

### Phase 2 - performance and stability: IN PROGRESS
Done:
- Engine snapshot at 5 Hz instead of 10; linear torrent sync; rates reused
  from one status snapshot; info hash computed once.
- Add Torrent file list capped at 5000 rows with a selection model and
  **Show all**; one metadata assessment per row; styles keyed by text pointer.
- Search, file-list and reputation workers are owned futures, waited for at
  shutdown instead of detached.
- The search parser's regex cost is measured, not feared: on MSYS2/MinGW a
  hostile 1.6 MB listing costs 0.49 s and a real card parses in 1 ms, so the
  shipped selectors are linear in the body. `HttpClient` already refuses an
  answer above 5 MiB, which bounds the worst case at about 2 s on one worker
  thread. `tests/search_parse.cpp` pins that bound so a future selector cannot
  reintroduce a quadratic walk. PCRE2 stays unnecessary.
- Nothing blocking runs in the UI timer any more. The five flows that used to
  share that thread are off it: the public-IP lookup (`PublicIpService`), the
  peer-latency sample (`PeerLatencyService`), the hash download
  (`TorrentFileHashTask`), the archive check (`ArchiveCheckTask`) and the
  resume-data write (`ResumeDataWriter`). The first four hand their answer
  back with `Fl::awake()`; the fifth only receives bytes. `WorkerRegistry`
  owns the threads a closed window can leave behind: `main()` cancels and
  joins them right after `Fl::run()`. `PeerLatencyService` is the one worker
  with its own thread and a join in its destructor, because one sample is
  bounded local work that reads the session: it has to be finished before the
  session is destroyed, and waiting for it cannot stall a close.
  `tests/ui_workers.cpp` pins the scheduling, the delivery thread, the
  cancel-then-join path, a hash download cancelled mid-flight and the
  cancelled latency sample.

Still open:
- Event-driven engine instead of polling `status()` on a timer.
- Full virtualization of the file list if 5000 rows is not enough.
- No benchmarks yet, so performance claims are reasoned, not measured.

### Phase 3 - "definitive" security: IN PROGRESS
Done:
- Opaque data (`.bin`, `.dat`, `.pak`, `.sav`, `.rom`) stays Unknown and a
  torrent's executable flag cannot turn it into an executable.
- Hashing opaque data that accompanies an installer: `QuarantineArchive`
  extracts and hashes opaque entries beside runnable ones under the same caps
  and sanitised names; an archive with nothing runnable is not unpacked.
- Peer protocol encryption Off / Prefer / Require chosen in Preferences and
  applied by `TorrentSession` through `PeerEncryption`, the single owner of the
  libtorrent mapping; Prefer is the default and unknown values fall back to it.
- SOCKS5/HTTP proxy with optional authentication and a torrent kill switch,
  chosen in Preferences and owned by `ProxyConfig`; the proxy password goes
  through `SecretStore`, never `settings.ini`. The main session, magnet probe,
  archive probe and quarantine download all apply it.
- IP blocklist chosen in Preferences' Advanced tab and owned by `IpBlocklist`:
  single addresses, CIDR prefixes, ranges, eMule `ipfilter.dat` and
  PeerGuardian `.p2p` files under fixed file, line and rule caps, with a
  process-wide cache and a fail-closed filter. The main session, magnet probe,
  archive probe and quarantine download all apply it for peers and trackers.

Still open:
- VPN / network-interface binding (the proxy covers torrent traffic only and is
  not an OS firewall).
- A real anonymous mode (the old checkbox was removed because it did nothing).
- Reading/extracting archives in an isolated, network-less process.
- Showing an Authenticode signature without executing the file.
- VirusTotal's separate upload-URL flow for files over 32 MiB.

### Phase 4 - product: PENDING
Feature work that is neither security nor performance; see the ideas list
below.

## What is implemented, by area

### Engine and data
- libtorrent session with DHT/PEX/LSD/UPnP/NAT-PMP preferences, peer protocol
  encryption policy (Off/Prefer/Require), SOCKS5/HTTP proxy and kill switch,
  IP blocklist, rate limits, connection limit, resume data, one instance, RAM
  modes that only touch disk buffering.
- Torrent list, details, trackers, peers, network monitor, create torrent.

### Security
- Metadata-only analysis of names, flags, symlinks, torrent title. Never a
  verdict: "no known indicators", and opaque data stays Unknown.
- Shield on search results, Add Torrent, torrent list and Details.
- Provider keys and the optional proxy password outside `settings.ini` (DPAPI
  or 0600 file), provider calls only after a click, only the hash by default,
  explicit upload with confirmation and a 32 MiB cap.
- Quarantine: random sealed folder, inherited deny on Windows, re-sealed
  before reading on POSIX, archive extraction caps and sanitised names.
- Upload to VirusTotal: only from the button or the optional checkbox; the
  same worker then waits in a bounded loop (four samples, 25 s apart, inside
  the free API's four requests a minute) for the analysis and the dialog shows
  `N of M engines flag this file` plus the three named results (worst first,
  best-known engine first), with a button that opens the public report.
  Files over 32 MiB are still refused with that reason.
- Protected download folder, default save path, and per-download override.

### Search
Built-in engines: SolidTorrents, BitSearch, Nyaa.si, The Pirate Bay (HTML),
The Pirate Bay (API), BTDig, Pirate Face, LimeTorrents, YTS Movies and
EliteTorrent.

- LimeTorrents: info hash from the `itorrents.net` link becomes a magnet.
- YTS Movies: JSON API; first torrent per movie.
- EliteTorrent: one detail request per row; the magnet is decoded from the
  ad shortener's `i=` parameter (base64 layers + ROT13).
- Not added: Mejortorrent, TorrentDownloads, Torlock. Their searches answer
  403 with Cloudflare's JavaScript challenge, which this HTTP client cannot
  pass without a browser session.

### UI
- Search results with per-row badges, file list, archive check, reputation.
- Mobile-style multi selection in results: long press, check boxes, **Add (N)**
  opens Add Torrent for each checked result; Enter adds, Esc cancels.
- Add Torrent shows the save folder's permissions and whether it is sealed.
- Preferences shows read/write/execute separately and the antivirus exclusion
  when it can be read (Windows Defender needs administrator access), plus the
  proxy controls on Connection and the IP blocklist on Advanced.

## Recent commits

```
fad767a Add an IP blocklist for peers and trackers
663679f Make the blocking fetch test react to cancellation
d3ac8ac Add SOCKS5/HTTP proxy and torrent kill switch
9cd17fa Make settings safe to read from worker threads
f9fad76 Add peer protocol encryption policy
4abc282 Accept libarchive builds without RAR5 encryption flags
f27bc7f Keep opaque data unknown and hash it beside installers
2380682 Move blocking work off the UI thread
f33af8c Call opaque data unknown and list more local formats
1362c4d Harden the session, its limits and the public IP answer
411857f Keep redirects on HTTPS
c2e38fc Own the file-list and reputation workers too
b4811f9 Pin the Windows dependencies to one vcpkg baseline
f3b2d0d Add mobile-style multi selection to search results
4437840 Raise the source-size limit to 1000 lines
c2fddf0 Own the search workers instead of detaching them
9d87f55 Add libFuzzer harnesses for the parsers
dcd46d9 Build cleanly with Clang as well
fa4d773 Keep the duplicate reputation request deterministic
30ed157 Add an ASan+UBSan build and CI job
c4c7cd5 Add LimeTorrents, YTS Movies and EliteTorrent engines
7a90f4e Park the Flatpak job
919eb15 Cap and model the Add Torrent file list
87e92df Build on FLTK 1.3 and libtorrent 2.0
2beb012 Analyze each file row once and key its style by item
7915fef Record the supported platforms and the dependency floor
73c857f Start phase 1: disclose, model the threat, verify the protected folder
04b3efa Do less work on every engine tick
802d80e Read a downloaded archive in place from Details
4d641a3 Split the save-path status out of AddTorrentDialog
78c2dda Show each folder permission and the antivirus exclusion
66d07f0 Show the save folder's permissions in Add Torrent
53ec2ea Always show the peer latency
```

## Verification status

| Check | Result |
| :--- | :--- |
| Windows build + offline suite | 43/43, warnings-as-errors, from an empty prefix outside the source tree |
| Linux (WSL Ubuntu 26.04, GCC 15, FLTK 1.3.11, libtorrent 2.0.12, libarchive 3.8.5) | 43/43, warnings-as-errors, clean configure |
| `torrent_file_hash` (loopback, Windows and Linux) | passes on both |
| cppcheck 2.19, warning/performance/portability | 126 files, no findings |
| ASan+UBSan (Linux, Debug) | 43/43 with `ASAN_OPTIONS=detect_leaks=0`; with leak detection on, the only reports are libfontconfig/libXft leaks at exit, never project code |
| libFuzzer, 45 s per target | no crashes; found the Clang-only `Json` type issue (fixed) |
| vcpkg manifest at the pinned baseline | resolves (`vcpkg install --dry-run`, x64-linux) |
| GitHub CI on the latest commits | run #101 on `f9fad76`: all jobs green (`build-flatpak` and `release` skipped); run #103 on `fad767a` in progress |

The portable build `D:\FTorrent-0.6.0-win64-portable-test-fad767a` has 44 files
and 18 DLLs; `FTorrent.exe` SHA-256 is
`09fb3e0f222f6b8942aaef079e136c4f6ff595f9756672565dd30faa61222586` and the ZIP
SHA-256 is
`1e17357c8867d406670016e4cf3791421d208666e939dd3f998c1616010d734e`.

Run #100 failed only `archive_local` on the Ubuntu 24.04 jobs: libarchive 3.7.2
discards the RAR5 encryption flag, unlike 3.8.5 on Windows/WSL. `4abc282` asks
the reader what it exposes before asserting the lock, as the other archive tests
already did.

The CI failures on `2beb012` were Linux-only build errors (FLTK 1.3 private
members, non-existent `perms::group_none`, a Windows-only helper, an X11
`Status` clash, tests using libtorrent 2.1 APIs). They are fixed in `87e92df`
and verified locally on both platforms.

The Linux tree used for these runs is a copy of the working tree, built out of
it (the tests write scratch configuration there). Its one real finding was a
test bug, not a product one: `torrent_file_hash` never called `Fl::lock()`, so
FLTK on Linux dropped the worker's `Fl::awake()` and the test timed out with an
empty error. The same code failed identically before this change, which is how
it was told apart from a regression; with the lock it passes on both platforms.

Static analysis is cppcheck 2.19 over `src` and `tests`
(`--enable=warning,performance,portability`, 124 files): no findings after the
fixes below and three documented suppressions, listed with their reasons in
`cppcheck-suppressions.txt`. `clang-tidy` is not installed on this machine and
no package under `C:/msys64/mingw64/bin` provides it, so that half of the gate
still needs a machine that has it; TSan still only reports inside
libcrypto/libtorrent teardown, as recorded in phase 1.

Each of those fixes was read against the code it replaced, and every call
site was followed:

- The three `x = x.substr(0, n)` calls are now `if (x.size() > n) x.resize(n)`.
  That is the same value for every n, and it cannot pad a short string with
  NULs. Each n came from `find`/`rfind` (`. `, `:`, `.`), so it was already
  inside the string; the guard makes the truncation hold by construction.
- The four `AddTorrentDialog` getters return a reference with no extra
  lifetime: their only caller copies all four into locals, and the dialog is
  deleted after those copies, at the end of the same function.
- The hash delivery takes a reference; every field it reads is copied, never
  moved from, and the value it binds to is the task's own result, which the
  task frees right after the callback returns.
- The logo `static_cast` is the same qualification conversion the C cast
  performed; `Resources::getLogoImage()` already returns `Fl_RGB_Image*`.
- `TorrentManager` builds the session and the last-IP checkpoint in the
  initializer list, in declaration order, before anything reads them.
- The two test edits add an early, reported exit when the button is missing
  and clear the window pointer at the end. No assertion was removed.

## Build and test

Windows (MSYS2/MinGW):

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFTORRENT_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure -LE network
```

Linux is the same with `-j"$(nproc)"`.

Sanitizers (GCC/Clang, Linux):

```bash
cmake -S . -B build_asan -DCMAKE_BUILD_TYPE=Debug \
    -DFTORRENT_BUILD_TESTS=ON -DFTORRENT_SANITIZE=address,undefined
cmake --build build_asan
ctest --test-dir build_asan --output-on-failure -LE network
```

Fuzzing (Clang):

```bash
bash scripts/linux/tests/fuzz.sh
```

Dependencies: `docs/DEPENDENCIES.md`. Windows CI uses `vcpkg.json` and the
workflow checks out the matching vcpkg commit; do not change one without the
other.

## Known gaps and debt

- POSIX does not inherit mode bits: the protected folder is 0700 and is
  re-sealed before reading, unlike Windows' inherited deny ACE.
- Antivirus exclusion is Windows Defender only, and only readable as admin.
- One detached worker is left on purpose: the VirusTotal upload, which refuses
  to let Add Torrent close while it runs, so its owner cannot go away first.
- No code signing, no updater.
- Flatpak parked, macOS unsupported.
- CI has not validated the vcpkg rewiring.
- The proxy and kill switch cover torrent traffic (including probes and
  quarantine downloads), not search/provider/public-IP HTTP requests; they are
  not a VPN, network-interface binding or OS firewall. HTTP proxies cannot carry
  UDP trackers (use SOCKS5), and the proxy hostname itself is resolved locally.

## Product ideas not started

- Editable engine catalogue (`engines.ini`); parse/serialize already exist.
- Re-check engines on demand instead of once per session.
- Deduplicate results across engines by info hash.
- Download queue with active limits, ratio/seed-time, priorities.
- Per-torrent speed limits and a bandwidth scheduler.
- RSS feeds.
- More local archive formats in the UI (the reader now handles tar, 7z, ISO
  and compressed streams once downloaded).
- Notifications, UI localisation, a rotating local log and opt-in crash dumps.
