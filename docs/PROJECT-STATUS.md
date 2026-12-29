# FTorrent project status

Living snapshot for whoever picks this up next. It records what is being
implemented, what already landed and what is still open. `AGENTS.md` is the
contract for how to work here; `ARCHITECTURE.md` explains the design; this file
is the state of the work.

- **Branch:** `experimental`
- **HEAD:** `b39f214` (Add magnet-backed favorites, quarantine permissions line and one-second long press)
- **Last status update:** 29 December 2026 (later: favorites)
- **Platforms:** Windows (primary), Linux. macOS is not supported (no hardware
  to test it). Flatpak is parked because Flathub declined the app. **32-bit is
  not supported**: CI builds and packages x86_64 and arm64 only, and the i386
  job was removed on 21 December.
- **Latest portable the owner is testing:** `D:\FTorrent-0.6.0-win64-portable-test-b39f214`
  (built from `b39f214`)

## Where we stopped (read this first)

The **start of Phase 4** landed, and with it the last open Phase 3 item that
could be closed:

1. `289a5fe` - **quarantined archives are read in a helper process**
   (`ArchiveSandbox`) with four caps: a marker that forbids a second helper, an
   address-space limit, a timeout and a one-process limit. It is the reference
   for the process-spawn rule in `AGENTS.md`. The first version had none of
   them and its test - which was also the helper and did not recognise its own
   flag - became an exponential fork bomb (14 000 processes, 32 GB of RAM and
   swap) that forced a reboot; the marker is what makes that impossible now.
2. `31607ae` - **`engines.ini` can add, replace or disable a search engine**,
   with the built-in catalogue as the floor a broken file cannot take away.
   `fc6b2bc` and `54fbacd` fixed the helper's memory cap under a sanitizer
   build and made the compiler detection of one portable.
3. `003d8da` - **32-bit dropped from CI**: x86_64 and arm64 only.
4. `2ac6690` - **search results are deduplicated by info hash**: the same
   torrent from several engines is one row, keeping the better seeder count,
   `.torrent` link, magnet and both engine names. It also repairs `README.md`,
   which `31607ae` had left with one CP1252 em dash (invalid UTF-8).
5. `74a2b4c` - **engines can be re-checked on demand**: the last row of the
   engine dropdown, **Re-check engines**, runs the reachability probes again
   without a restart. It restores the previous selection first, so the action
   row is never what a search is aimed at. `startEngineStatusCheck(force)`
   runs one round at a time, joins the previous round's threads first and
   leaves a running search's status line alone.
6. `88bc6fa` - **a real download queue**: Preferences gains a Queue tab with
   active download/seed/total limits and seed ratio/time limits, Add Torrent's
   Priority and "Start download immediately" finally do something, active
   torrents show Queued, and a seed stopped at its limit shows Seed limit.
   `QueuePolicy` owns the values and the mapping to libtorrent.
7. `a5a3ddf` - **the whole-project review fixes**: Pause re-arms a seed limit,
   raising/disabling a limit releases stopped seeds, libtorrent's hidden
   seed-time-ratio criterion is neutralised, v2-only identities no longer
   collide on zero hashes, Apply reaches the live queue, tray Exit runs the
   ordered shutdown, ArchiveSandbox fails closed when it cannot apply a cap,
   and CI/build/docs drift was corrected (cppcheck in CI, release waits for
   test-windows, manifest-mode DLL path, 32-bit and network-suite wording,
   missing test rows, stale script names, broken Debian fallback dependency).
   Two new regression rows were added: the Low priority stays queued behind
   Normal, and an Add Torrent dialog check pins Priority and Start immediately.
8. `bf08108` - **paused state and priority survive a restart**, and the two
   CI surprises of `a5a3ddf` are fixed: cppcheck 2.13 on the runner does not
   skip comments in a suppression list, and FLTK 1.3 has no
   `Fl::program_should_quit` (the tray falls back to hiding its top-level
   windows, which ends `Fl::run` on 1.3).
9. `9361a83` - **resize instead of self-substr** in the VirusTotal upload URL
   validator, the one finding cppcheck 2.13 reported.
10. `8ec9152` - **latency always has a value in the status bar**: connected
    peers still supply the median RTT, but with no peer sample the manager's
    sampler falls back to a payload-free TCP connect to fixed public endpoints
    (`NetworkLatency`). The indicator moved ahead of the RAM/version tail so it
    is not the part clipped at 720 px. `peer_latency` covers the loopback TCP
    measurement and `toolbar_clicks` pins the latency slot before the tail.
11. `bb87dcd` - **EliteTorrent rows carry both links and the swarm counts**:
    the ad shortener is decoded locally (magnet and `.torrent` values), a
    torrent-only detail page is turned into a magnet through its info hash, and
    the page's `Semillas` / `Clientes` numbers become seeders and leechers.
12. `8b11214` - **the Security window's provider sections and Get free key
    buttons carry the VirusTotal and MalwareBazaar logos** from `assets/`, with
    the text-only fallback when an asset is missing.
13. `3fed1a4` - documentation for those three changes.
14. `588f631` - **EliteTorrent detail resolution reaches the path the app
    uses**: `searchStreaming()` now calls `resolveDetails()` before batching a
    page (only `search()` did before, so the UI got rows with no magnet and no
    counts). A live streaming search gave 30/30 magnets, 30/30 `.torrent`
    links and 15 rows with seeders/leechers. Relative `.torrent` paths are
    resolved to absolute URLs and spaces encoded; `filelist_network` pins the
    streaming case.
15. `f0ad4d6` - **latency now leads the status bar** and keeps the last valid
    value if a later probe fails; the `-- ms` placeholder only survives a
    fresh start with no reachable probe. The status-bar lookup in `flows` and
    `toolbar_clicks` follows the new prefix.
16. `690c143` - documentation for the two follow-up fixes.
17. `d474add` - **the EliteTorrent bypass is its own module**: `MagnetDecoder`
    became `src/EliteTorrent.*`, with a clear API (`bypassShortener`,
    `decodeValue`, `decodeMagnet`, `magnetFromPage`, `parseDetail`) and its
    test became `tests/elite_torrent.cpp` (`elite_torrent`). The module is
    used only by the EliteTorrent decoder; behaviour is unchanged and already
    covered by the streaming and relative-path checks.
18. OpenCode's 27-29 December batch: `27ff594` explicit "Check hash only" and
    no automatic provider call from a quarantine download; `dcc7613` default
    trackers and clean session teardown for quarantine downloads; `be17c43`
    honest no-execute status, no silent resealing and a runnability probe for
    files in a protected folder; `bbf268a` optional `ElevatedSeal` helper;
    `08f813a` no plaintext Desktop keys and wider key-literal gate. Review
    fixes and new tests in `fba5ca7`: Linux `FolderAccess` compile fix,
    clang-tidy fix in `ElevatedSeal`, the accidental `800])` file removed,
    `button_audit`, `ui_lifecycle`, `elevated_seal`, and hash-only /
    auto-upload / retry assertions.

19. `b39f214` - **magnet-backed Favorites and quarantine permissions line**:
    `Favorites` keeps full magnets in `favorites.txt` (no `.torrent` files);
    the search table gains a Fav flag column and the search bar a Favorites
    button/list; long press in search is 1.0 s and opens selection with all
    boxes empty; Add Torrent shows the OS permissions line under the
    quarantine path (`FolderAccess::describePermissions`). Tests: `favorites`
    (33 checks), `search_results` flag test, `toolbar_clicks` Favorites view
    and `add_torrent_dialog_hash` permissions line. Windows and Linux offline
    53/53; cppcheck 147 files 0 findings; clang-tidy 0.

CI run #125 on `d474add` is green on every job, including `test-windows`,
`quality` (now including cppcheck), `sanitizers`, both Linux builds, both
Windows builds (`x64` after its long vcpkg configure) and `build-arch`.
Earlier, run #124 on `690c143`, run #123 on `3fed1a4`, run #122 on `9361a83`
and run #119 on `88bc6fa` were green.

Before it, the **clang-tidy and Phase 3 batch** landed as `045dcb4`, `425b541`
and `89fa4ed`: clang-tidy 21 wired up as the second half of the static-analysis
gate (12 real defects fixed, `.clang-tidy` records why each remaining check is
off), Authenticode signatures read with `WinVerifyTrust` without running the
file, and files over 32 MiB uploaded through VirusTotal's upload-URL flow.

Before it, the **formatting and debt batch** landed as `eaed41f` and `3c4033f`:
the whole tree formatted with the project's own clang-format (23.1.5), which had
drifted to **318 findings across 37 files** since it was last run, plus
`TorrentSession::getSessionStats()` deleted (it returned a literal string and a
TODO, and nothing called it) and the last three Spanish comments translated.

Before it, the **benchmark batch** landed as `8adea5a`, corrected by `b8eafdd`.
It adds `tests/engine_benchmark.cpp`, which runs the old per-handle `status()`
sweep and one engine tick side by side and prints both, and it fixes the flaky
`add_torrent_dialog_hash` on the way (`2d1ccf2`). The follow-up removed the
timing gates the first version asserted: CI's sanitizer runner reversed the
comparison, which is exactly what the numbers are too fragile for. CI run #107
on `b8eafdd` is green on every job.

Before it, the **event-driven engine update is committed and pushed** as
`f253857`, the other Phase 2 item that was open. `TorrentSession` asks for
`post_torrent_updates()` and `TorrentItem::updateFromStatus()` copies what
libtorrent built on its own thread, so the UI thread no longer calls `status()`
once per handle; see the phase 2 notes below for the rate rule that came out of
reading libtorrent's source and for the test that pins it. CI run #105 on that
commit is green on every job.

Before it, the **network-interface (VPN) binding batch is committed and pushed**
as `0df7cef`, on top of `16ac032`. What landed, in order:

1. `src/NetworkBinding.{h,cpp}` - the single owner of what a chosen interface
   means for libtorrent, including adapter enumeration, validation and the
   fail-closed mapping.
2. Wired into all four libtorrent sessions: `TorrentSession` (main, the user's
   listen port), `TorrentFileList` (magnet probe, port 0),
   `ArchiveProbeSession` (archive probe, port 0) and `TorrentFileHashTask`
   (quarantine download, port 0), each right after `ProxyConfig::applyTo()` and
   before `IpBlocklist::applyTo()`.
3. `SettingsManager` gained the `NetworkInterface` key (empty = any).
4. Preferences > Connection gained the interface choice, a status line and a
   note; the window grew from 600x450 to 600x560 to fit them.
5. New unit suite `network_binding`; `torrent_session` and
   `preferences_dialog` extended.
6. `AGENTS.md`, `ARCHITECTURE.md`, `README.md`, `USER-GUIDE.md` and
   `docs/THREAT-MODEL.md` describe the batch; the proxy interaction is stated
   as libtorrent documents it, not as a guess.

Verified on this machine for the committed tree:

| Check | Result |
| :--- | :--- |
| Windows build (warnings-as-errors) + offline suite | 45/45 |
| Linux (WSL Ubuntu) build + offline suite | 45/45 |
| Linux ASan+UBSan (`detect_leaks=0`) | 45/45 |
| clang-format 23.1.5 over `src/` and `tests/` | clean everywhere since `eaed41f`, which formatted the 318 findings 37 files had accumulated |
| clang-tidy 21 over `src/` | 0 findings since `045dcb4`, which wired it up and fixed the 12 real defects the first scan found; `.clang-tidy` records why each disabled check is off |
| `check_invariants.py` | 17/17 |

One flake, recorded so it is not mistaken for a regression: the first offline
run on `0df7cef` lost `add_torrent_dialog_hash` to its 600 s timeout; the same
binary passed in 5.5 s alone and in the next full run. That test clicks
**Download to quarantine**, which starts a real libtorrent session against a
fake magnet, so the hang is the upstream session-teardown problem already
described under `archive_preflight_network`. The test's scratch config has no
interface chosen, so the binding is not in that path.

That test was fixed afterwards: it now joins its worker through
`WorkerRegistry::joinAll()` before returning, the way `main()` does after
`Fl::run()`, instead of leaving a thread to tear a libtorrent session down while
the runtime exits. Its CTest timeout also dropped from 600 s to 120 s, so a
future hang costs two minutes instead of ten. It hit the 600 s ceiling three
times before the fix and has not hung since (eight consecutive runs, 3.6-5.6 s
each).

Nothing is open for this batch. `clang-format` over the changed ranges, the
commit (`0df7cef`), the push, the Linux and sanitizer runs above, the portable
package rebuilt from `0df7cef` (path and hashes below) and CI run #104 (every
job green, `build-flatpak` and `release` skipped) all landed in the same
sitting.

The `f253857` batch that followed it was verified the same way on its own tree
(all of it with the uncommitted work in the build): Windows 44/44, Linux 44/44,
ASan+UBSan 44/44, cppcheck 128/128 with no findings, `check_invariants.py`
17/17, `clang-format` clean on every file it touches, and CI run #105 green on
every job.

The batches after it moved the suite to 45 tests (the benchmark is the 45th):
`8adea5a`/`b8eafdd` and `eaed41f`/`3c4033f` were each verified with Windows
45/45, Linux 45/45, ASan+UBSan 45/45 and cppcheck 129/129 with no findings.
The formatting pass was also checked token by token: every changed file was
compared against its previous version with all whitespace removed, and the only
difference in the whole tree was one comment whose words had landed on
different lines. CI run #108 on `3c4033f` is green on every job.

## The batch, in detail

### Design decisions to keep

- `NetworkBinding` is the single owner of the mapping. Each session still
  writes its own default listen string, which is what survives when no
  interface is chosen; `applyTo()` replaces it only when a binding is
  configured, and it is the only place that writes the fail-closed device.
- Setting key `NetworkInterface`; **empty means any interface**, which is
  exactly libtorrent's default. There is no "Off" flag to get out of sync.
- A stored value must be a *single* identifier: 128 characters at most, no
  control characters, no whitespace, and none of `, : " [ ]`, because libtorrent
  reads `listen_interfaces` as a comma-separated list of `device:port` entries.
  Windows adapter GUIDs (`{E4F0B674-...}`, uppercase, in curly braces) and Linux
  device names (`wg0`, `tun0`) both pass.
- `applyTo(pack, port, settings, error)`:
  - empty setting: returns `false`, leaves `pack` untouched, so the caller's
    default listen string survives;
  - valid identifier: `listen_interfaces = "<id>:<port>"` and
    `outgoing_interfaces = "<id>"`;
  - invalid syntax: **fail closed** - `listen_interfaces` becomes the empty
    string and `outgoing_interfaces` names
    `ftorrent-no-such-interface`, a device that cannot exist. It returns `true`
    (a decision was written) and fills the error, so the three probes abort with
    that reason and the main session only logs it.
- The fail-closed value is deliberate: a hand-edited `settings.ini` must not
  silently turn into "any interface", which is what a VPN user is trying to
  avoid.
- Probes use port `0` (ephemeral) exactly like the rest of their settings.
- Adapter enumeration for the UI: Windows `GetAdaptersAddresses` with
  `AdapterName` (the GUID libtorrent resolves) as the id and `FriendlyName` in
  the label; Linux `getifaddrs` with the interface name. Unsupported platforms
  return an empty list and the saved identifier still applies.
- A saved adapter that is absent right now stays in the choice as
  "(not present)", so pressing OK cannot silently drop a binding.
- Like the blocklist, the choice applies on restart; the hint text in the tab
  says so.

### The proxy + binding answer

libtorrent documents that when a proxy is configured, `listen_interfaces` is
overridden and only a single interface is created to reach the proxy. The
answer recorded in `AGENTS.md`, `ARCHITECTURE.md`, `README.md`,
`USER-GUIDE.md` and `docs/THREAT-MODEL.md` is that same documented behaviour:
the app writes both keys, the proxy keeps its own precedence inside libtorrent,
and `outgoing_interfaces` still applies. None of the docs claims the binding is
unchanged by a proxy. `tests/torrent_session.cpp` starts one session that
carries both a SOCKS5 proxy with the kill switch and `wg-test0` and asserts
both keys, so the combination is pinned at the settings level; what libtorrent
does with `listen_interfaces` inside that session is its own documented
behaviour and is not asserted.

### One bug found while testing

`NetworkBinding::validate` trims before checking, so a trailing newline in a
hand-edited `settings.ini` is trimmed, not refused. That is the documented
behaviour ("normalize trims surrounding whitespace") and the test now uses an
embedded newline (`wg0\neth1`) as the rejected case.

## At a glance

| Area | State |
| :--- | :--- |
| Core client (session, list, add/remove, resume) | Working |
| Metadata security analysis | Working, experimental wording rules |
| Reputation by hash (VirusTotal, MalwareBazaar) | Working, opt-in per click; an upload waits for the analysis and shows the verdict |
| Peer protocol encryption | Off / Prefer (default) / Require in Preferences; applied at session start |
| Proxy and kill switch | SOCKS5 or HTTP with optional authentication; kill switch also disables DHT/LSD/UPnP/NAT-PMP; applied to the main, probe and quarantine sessions on restart |
| IP blocklist | Off by default; CIDR, range, eMule and PeerGuardian files parsed under caps; applied to peers and trackers in the main and throwaway sessions; fails closed if an enabled file cannot be read |
| Network interface (VPN) binding | Working, committed as `0df7cef`; `NetworkBinding` owns validation, the listen/outgoing mapping and the fail-closed device, applied to all four sessions; binding + proxy documented as libtorrent's own precedence and pinned by `torrent_session` |
| Quarantine + protected download folder | Working, verified with the OS |
| Archive index check (pre-download) | ZIP/RAR; other formats after download |
| Search engines | 10 built in; see below |
| Windows CI dependency pin | Added (`vcpkg.json` + pinned checkout), CI green on the last runs |
| Sanitizer gate | ASan+UBSan job in CI; locally clean on `0df7cef` (44/44, `detect_leaks=0`) |
| Fuzzing | Harnesses for four parsers, no crashes found |
| Code signing / signed updates | Deferred to 1.0 |
| `std::regex` cost | **Measured**: linear on the shipped selectors, bounded by the 5 MiB body cap, guarded by a test |
| Work on the UI thread | The public-IP lookup, the peer-latency sample, the hash download, the archive check, the local file hash and the resume-data write all run on workers; the per-torrent status is built by libtorrent and handed over in batches, not polled per handle; nothing in the UI timer blocks |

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
- **cppcheck 2.19 over `src` and `tests`** (warning, performance, portability):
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
- **The engine reports its own status instead of being polled per handle.**
  `TorrentSession::requestTorrentUpdates()` calls `post_torrent_updates()`, so
  libtorrent builds one `torrent_status` per changed torrent on its own thread
  and delivers it in a `state_update_alert`. `TorrentManager::update()` applies
  those through `TorrentItem::updateFromStatus()` instead of calling `status()`
  once per handle on the UI thread, and asks for the next snapshot at the end
  of the tick, so nothing waits for the engine.
  One rule came out of reading libtorrent's source: `torrent::second_tick()`
  only marks a torrent changed while its low-pass rate is above 0, so a torrent
  that stops transferring drops out of the snapshot with its last non-zero rate
  still attached. `TorrentItem::clearRates()` zeroes the rates of every torrent
  absent from the snapshot, so a finished torrent shows 0 B/s instead of a
  frozen number. `tests/torrent_manager.cpp` pins both halves: the engine's
  status reaching an item, and a stopped rate being cleared.
- **There is a benchmark now.** `tests/engine_benchmark.cpp` runs both paths on
  the same session and prints what each costs. On this machine, with the fleet
  paused so the measurement is the bookkeeping and not libtorrent's peer
  searching, a `status()` sweep of 16 torrents costs ~140-380 us and one tick
  ~40-60 us. The fleet is built from magnets, so the measurement needs no
  fixture files and no swarm.
  **None of the timings is asserted.** A CI runner under ASan+UBSan reversed
  the comparison outright (sweep 8.9 us/torrent, tick 198 us), and the scaling
  ratio ranged from 4x to 20x for a 4x fleet on a loaded desktop, so any gate
  built on them would fail on the build or the machine rather than on the code.
  The benchmark asserts only what is deterministic - an empty start, the fleet
  listed exactly once, and a tick far below a frame - and prints the rest for
  comparing one build against the next by hand. That is the honest state of
  this item: measured, not guaranteed.

Still open:
- Full virtualization of the file list if 5000 rows is not enough.
- A timing gate in the benchmark. It needs a harness whose result survives a
  shared CI runner (a stable baseline committed next to it, or a comparison
  against the same binary built two ways), not a threshold picked by hand.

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
- Network interface binding owned by `NetworkBinding` and chosen in
  Preferences' Connection tab: the OS adapter list, a single-identifier
  validation, `listen_interfaces`/`outgoing_interfaces` for the main session,
  the magnet and archive probes and the quarantine download, and a fail-closed
  device when the stored value cannot be used. Committed as `0df7cef`.
- Authenticode signatures read without running the file, owned by
  `Authenticode` and shown in the Details security tab next to the locally
  computed hash. `WinVerifyTrust` is asked with `WTD_UI_NONE` and
  `WTD_CACHE_ONLY_URL_RETRIEVAL`, so a shield click never becomes a request to
  a certificate authority: a chain that would need the network is reported as
  untrusted rather than fetched. The answer is a sentence about the signature
  ("Signed by X, and the signature matches the file"), never about the program,
  and a platform without Authenticode says so instead of showing a green tick.
  `tests/authenticode.cpp` pins the wording and checks a real OS binary.

- Quarantined archives are read in a helper process, owned by
  `ArchiveSandbox` and described under Phase 3 below: the application no longer
  runs libarchive over a file whose contents are unknown, and the helper cannot
  chain, cannot exceed its memory limit, cannot outlive its timeout and cannot
  start children of its own.

Still open:
- A real anonymous mode (the old checkbox was removed because it did nothing).
- The same helper for the JSON and HTML parsers, and a stronger containment
  inside it (AppContainer or seccomp), which the threat model names as the next
  step.


### Phase 4 - product: IN PROGRESS
Feature work that is neither security nor performance.

Done:
- **Editable engine catalogue.** `engines.ini`, next to `settings.ini`, can add
  an engine, replace a built-in by name or disable one with `activo=0`. The
  file is read through the parser the engine code already had
  (`SearchEngine::parseDefinition`), so there is one syntax rather than two.
  `EngineCatalogue` owns the merge and the floor: a missing, empty or broken
  file leaves the built-in catalogue untouched, a section with no `url` is
  skipped with the line number, and a file that disables every engine brings
  the built-ins back, because a search view with no engines has no way to
  recover. `tests/engine_catalogue.cpp` pins all of it, including the floor.
- **Deduplicated search results by info hash.** `SearchResultsWidget::addUniqueResults()`
  folds a result whose v1 info hash is already in the table into the row that
  holds that torrent: the higher seeder count, the `.torrent` link if the first
  copy had none, the magnet with more trackers, and both engine names in
  Source. It mutates in place, so a check mark stays on the torrent it was put
  on and the file-list cache keys do not move. A result with no magnet yet
  cannot be matched and is kept as it came. The identity comes from
  `TorrentFileList::magnetHash()` (hex or base32), not from a second parser.
- **Engines re-checked on demand.** The reachability probes used to be asked
  only once, when the search view was first opened. **Re-check engines** is now
  the last row of the engine dropdown: picking it restores the previous engine
  selection first (the action row is not an engine and must never be what a
  search is aimed at) and runs the same probes again with the amber checking
  line. `startEngineStatusCheck(force)` guards one round at a time, joins the
  previous round's threads before starting another, and does not steal the
  status line while a search is in flight. `tests/toolbar_clicks.cpp` covers the
  action row, the restored selection and the checking line coming back.
- **Download queue with active limits, seed limits and priorities.**
  Preferences → Queue sets active downloads, active seeds, active torrents in
  total, a seed ratio limit and a seed time limit. The active and seed limits
  are libtorrent's own auto-managed queue (`active_downloads`, `active_seeds`,
  `active_limit`, `share_ratio_limit`, `seed_time_limit`), written only by
  `QueuePolicy`, with a one-second auto-manage interval and 0 mapped to
  unlimited. Libtorrent pauses a waiting torrent while keeping `auto_managed`,
  which `TorrentItem` shows as **Queued** rather than Paused. A seed that
  reaches either limit is paused by `TorrentManager::enforceSeedLimits()` and
  shown as **Seed limit**; an explicit Resume marks it as allowed past the
  limit until paused again. The Add Torrent Priority choice (previously a dead
  dropdown) now goes through `TorrentSession::add*` to `QueuePolicy::applyPriority`:
  High goes to the head of the download queue, Low to the tail, Normal keeps
  add order; the item keeps its priority for a later Resume. "Start download
  immediately" (also previously unread) adds the torrent Paused when unchecked.
  `tests/queue_policy.cpp` pins defaults, clamps, libtorrent mapping, the
  boundary and the settings round-trip; `tests/torrent_manager.cpp` adds a real
  High/Normal/Low queue run, a paused add, a restored 1.00x seed paused at 50%
  and its resume; `tests/torrent_session.cpp` checks the session settings.

Still open: the ideas list below.

## What is implemented, by area

### Engine and data
- libtorrent session with DHT/PEX/LSD/UPnP/NAT-PMP preferences, peer protocol
  encryption policy (Off/Prefer/Require), SOCKS5/HTTP proxy and kill switch,
  IP blocklist, rate limits, connection limit, resume data, one instance, RAM
  modes that only touch disk buffering.
- Network interface binding: `listen_interfaces` and `outgoing_interfaces`
  written by `NetworkBinding` in all four sessions, with a fail-closed device
  when the stored identifier is unusable; the Connection tab offers the
  interfaces the OS reports and says whether the bound one is up, down or
  absent.
- Torrent list, details, trackers, peers, network monitor, create torrent.

### Security
- Metadata-only analysis of names, flags, symlinks, torrent title. Never a
  verdict: "no known indicators", and opaque data stays Unknown.
- Shield on search results, Add Torrent, torrent list and Details.
- Provider keys and the optional proxy password outside `settings.ini` (DPAPI
  or 0600 file), provider calls only after a click, only the hash by default,
  explicit upload with confirmation: at the direct endpoint up to 32 MiB, and
  through VirusTotal's upload-URL flow above that (the URL is checked to be
  VirusTotal before the file is sent, and anything over 650 MB is refused).
- Quarantine: random sealed folder, inherited deny on Windows, re-sealed
  before reading on POSIX, archive extraction caps and sanitised names.
- Upload to VirusTotal: only from the button or the optional checkbox; the
  same worker then waits in a bounded loop (four samples, 25 s apart, inside
  the free API's four requests a minute) for the analysis and the dialog shows
  `N of M engines flag this file` plus the three named results (worst first,
  best-known engine first), with a button that opens the public report.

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
  proxy controls on Connection, the network interface choice on Connection and
  the IP blocklist on Advanced.

## Recent commits

```
9361a83 Resize the upload URL host instead of copying its own prefix
bf08108 Keep paused torrents and queue priority across a restart; fix CI gates
a5a3ddf Fix what the whole-project review found, from the queue to CI and docs
88bc6fa Give torrents a real download queue with limits and priorities
66c2b83 Wait for the engine probes on the clock, not on Fl::wait calls
2ac6690 Show one row per torrent across engines, and fix the README encoding
eff9a8c Record the head after dropping 32-bit
003d8da Drop 32-bit from CI now that it is not a target
54fbacd Fix the sanitizer guard so every compiler parses it
fc6b2bc Skip the helper's memory cap under a sanitizer build
31607ae Let engines.ini add, replace and disable a search engine
289a5fe Read quarantined archives in a helper process with hard caps
85c1432 Record the clang-tidy wiring and two Phase 3 items
425b541 Read Authenticode signatures without running the file
045dcb4 Wire up clang-tidy as the second half of the static-analysis gate
3c4033f Remove dead session stats and the last Spanish comments
eaed41f Format the tree with the project's own clang-format
b8eafdd Report the engine timings without gating on them
8adea5a Measure the engine tick instead of arguing about it
2d1ccf2 Join the quarantine worker before the dialog test exits
f253857 Take torrent status from the engine instead of polling each handle
0df7cef Bind torrent traffic to a network interface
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
| Windows build + offline suite | 53/53 (warnings-as-errors) on `b39f214`; `fast` subset 12/12 in ~30 s |
| Linux (WSL Ubuntu, GCC 15, FLTK 1.3.11, libtorrent 2.0.12, libarchive 3.8.5) | 53/53 on the same tree |
| `filelist_network` (live search, EliteTorrent streaming) | 21/21 on Windows, including 30/30 magnets, 30/30 `.torrent` links and 15 rows with seeders/leechers |
| `torrent_file_hash` (loopback, Windows and Linux) | passes on both |
| cppcheck 2.19, warning/performance/portability | 144 files, exit 0, no findings; clang-tidy 0 findings |
| clang-tidy 21 | 0 findings |
| `check_invariants.py` | 17/17 |
| ASan+UBSan (Linux, Debug) | 49/49 with `ASAN_OPTIONS=detect_leaks=0`. With leak detection on, the only reports are libfontconfig/libXft leaks at exit, never project code |
| libFuzzer, 45 s per target | no crashes; found the Clang-only `Json` type issue (fixed) |
| vcpkg manifest at the pinned baseline | resolves (`vcpkg install --dry-run`, x64-linux) |
| GitHub CI | run #125 on `d474add`: every job green, including cppcheck in `quality`, `test-windows`, `sanitizers`, Windows x64/ARM64, Linux x86_64/ARM64 and `build-arch`. Earlier: #124 on `690c143`, #123 on `3fed1a4` and #122 on `9361a83` every job green; #119 `88bc6fa` every job green; #118 `74a2b4c` green on attempt 2 after a vcpkg 404; #117 `2ac6690`, #116 `003d8da`, #115 `54fbacd` green; #114 failed on a preprocessor line fixed in `54fbacd`; #113 failed `sanitizers` on the helper memory cap, fixed in `fc6b2bc`/`54fbacd` |

The portable build `D:\FTorrent-0.6.0-win64-portable-test-b39f214` has 48 files
and 18 DLLs; `FTorrent.exe` SHA-256 is
`6c03b528c4779c3bc4eedcfb8c5abb503d66a538fc11f5ea991141ec55d176af` and the ZIP
SHA-256 is
`1e206a1705140b6e762f973e4fa56a8e30a2e5da5105b9b303d520c1c3c1d815`. It was built
from `b39f214`, includes `README.md`, `USER-GUIDE.md`, the two provider logos
and an updated `README-TEST-BUILD.txt`, and its start/close smoke test exited 0.
The old Desktop copy (`...-9361a83`) and its ZIP were also replaced with this
build, and a Desktop `FTorrent.lnk` now points at the current package. The
previous package (`...-fba5ca7`) has exe
`3c002f699f3f79f271bab168eb09e0635b9df0c6dbaa9afc9ccea759a12e937c`; the one
before (`...-d474add`) has exe
`d0637fe00f25cd4993a0ad99c64cfe2e24cb039c2edf9bd063e352ff3ee6f0ee`; the one
before (`...-690c143`) has exe
`899630c3baca3cd8d0fd1b0a8acd3a75b612f3ab9cc00742178843b8d2570264` and ZIP
`a5451cab75907ff62565de8ed4852903b1d3bc827c2f323e8bef80d7f05e0563`.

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

Static analysis is two halves over `src` and `tests`: cppcheck 2.19
(`--enable=warning,performance,portability`, three documented suppressions in
`cppcheck-suppressions.txt`) and clang-tidy 21 with the check list and reasons
in `.clang-tidy`. Both report nothing and both run in the CI `quality` job on
every push. TSan still only reports inside libcrypto/libtorrent teardown, as
recorded in phase 1.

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
- The proxy and kill switch cover torrent traffic (including probes and
  quarantine downloads), not search/provider/public-IP HTTP requests; they are
  not a VPN or an OS firewall. HTTP proxies cannot carry UDP trackers (use
  SOCKS5), and the proxy hostname itself is resolved locally.
- The interface binding is also not an OS firewall: it does not cover search,
  provider or public-IP HTTP requests, nor the resolver's DNS lookups, and a
  proxy overrides `listen_interfaces` inside libtorrent while
  `outgoing_interfaces` still applies.

## Product ideas not started


- Per-torrent speed limits and a bandwidth scheduler.
- RSS feeds.
- More local archive formats in the UI (the reader now handles tar, 7z, ISO
  and compressed streams once downloaded).
- Notifications, UI localisation, a rotating local log and opt-in crash dumps.
