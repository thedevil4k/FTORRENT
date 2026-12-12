# FTorrent project status

Living snapshot for whoever picks this up next. It records what is being
implemented, what already landed and what is still open. `AGENTS.md` is the
contract for how to work here; `ARCHITECTURE.md` explains the design; this file
is the state of the work.

- **Branch:** `experimental`
- **Last status update:** 12 December 2026, at `f33af8c`
- **Platforms:** Windows (primary), Linux. macOS is not supported (no hardware
  to test it). Flatpak is parked because Flathub declined the app.
- **Latest portable the owner is testing:** `D:\FTorrent-0.6.0-win64-portable-test-f33af8c`

## At a glance

| Area | State |
| :--- | :--- |
| Core client (session, list, add/remove, resume) | Working |
| Metadata security analysis | Working, experimental wording rules |
| Reputation by hash (VirusTotal, MalwareBazaar) | Working, opt-in per click |
| Quarantine + protected download folder | Working, verified with the OS |
| Archive index check (pre-download) | ZIP/RAR; other formats after download |
| Search engines | 10 built in; see below |
| Windows CI dependency pin | Added (`vcpkg.json` + pinned checkout), not yet CI-validated |
| Sanitizer gate | ASan+UBSan job added and locally clean |
| Fuzzing | Harnesses for four parsers, no crashes found |
| Code signing / signed updates | Deferred to 1.0 |
| `std::regex` hardening | **Not done** - the main known performance risk |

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
- Static analysis (clang-tidy/cppcheck).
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

Still open:
- **`std::regex` in the search parser**: unbounded backtracking on hostile
  HTML is the main CPU risk left. Needs a measurement first, then either a
  bounded engine (PCRE2 with match limits, which supports the lookahead the
  selectors use) or manual parsers for the built-in selectors.
- Event-driven engine instead of polling `status()` on a timer.
- Full virtualization of the file list if 5000 rows is not enough.
- Resume data is still written on the UI thread.
- Peer-latency sampling still runs on the UI thread.
- No benchmarks yet, so performance claims are reasoned, not measured.

### Phase 3 - "definitive" security: PENDING
- Proxy/VPN binding and a kill switch.
- Peer encryption policy (nothing is configured today).
- A real anonymous mode (the old checkbox was removed because it did nothing).
- Reading/extracting archives in an isolated, network-less process.
- Showing an Authenticode signature without executing the file.
- Hashing opaque data that accompanies an installer.
- IP blocklist.

### Phase 4 - product: PENDING
Feature work that is neither security nor performance; see the ideas list
below.

## What is implemented, by area

### Engine and data
- libtorrent session with DHT/PEX/LSD/UPnP/NAT-PMP preferences, rate limits,
  connection limit, resume data, one instance, RAM modes that only touch disk
  buffering.
- Torrent list, details, trackers, peers, network monitor, create torrent.

### Security
- Metadata-only analysis of names, flags, symlinks, torrent title. Never a
  verdict: "no known indicators", and opaque data stays Unknown.
- Shield on search results, Add Torrent, torrent list and Details.
- Provider keys outside `settings.ini` (DPAPI or 0600 file), provider calls
  only after a click, only the hash by default, explicit upload with
  confirmation and a 32 MiB cap.
- Quarantine: random sealed folder, inherited deny on Windows, re-sealed
  before reading on POSIX, archive extraction caps and sanitised names.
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
  when it can be read (Windows Defender needs administrator access).

## Recent commits

```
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
| Windows build + offline suite | 38/38, warnings-as-errors |
| Linux (WSL Ubuntu 26.04, GCC 15, FLTK 1.3, libtorrent 2.0.12) | 38/38, warnings-as-errors |
| ASan+UBSan (Linux, Debug) | 38/38; leaks only from FLTK/fontconfig at exit |
| libFuzzer, 45 s per target | no crashes; found the Clang-only `Json` type issue (fixed) |
| vcpkg manifest at the pinned baseline | resolves (`vcpkg install --dry-run`, x64-linux) |
| GitHub CI on the latest commits | **not run yet** - the last run was on `2beb012` |

The CI failures on `2beb012` were Linux-only build errors (FLTK 1.3 private
members, non-existent `perms::group_none`, a Windows-only helper, an X11
`Status` clash, tests using libtorrent 2.1 APIs). They are fixed in `87e92df`
and verified locally on both platforms.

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

- `std::regex` in `SearchEngineParse` is the remaining CPU risk.
- A `.bin` is Unknown by name, but a torrent's own executable flag still wins.
- `QuarantineArchive` extracts and hashes runnable entries only; opaque data
  beside an installer is not hashed.
- POSIX does not inherit mode bits: the protected folder is 0700 and is
  re-sealed before reading, unlike Windows' inherited deny ACE.
- Antivirus exclusion is Windows Defender only, and only readable as admin.
- The public IP fetch is still a detached thread; it is now guarded by an
  alive flag, but it is not joined.
- `TorrentFileHashTask` and `ArchiveCheckTask` are still detached threads
  (they are `shared_ptr`-owned; delivery checks an alive flag).
- No code signing, no updater.
- Flatpak parked, macOS unsupported.
- CI has not validated the vcpkg rewiring.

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
