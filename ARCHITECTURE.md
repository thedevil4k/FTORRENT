# FTorrent - Project Architecture

## How the source tree is split

The code in `src/` is flat - one directory, the only exception being
`src/assets/`, where the images live - and no file grows past roughly 800
lines. A file that outgrew that was split by topic, moving whole functions
unchanged rather than rewriting them, so the split is a move and not a
behaviour change.

The tree is formatted with the project's own `.clang-format`: four spaces,
eighty columns, the opening brace on the line that opens it. The file
describes the style the code was already written in, so the pass that
applied it only fixed what was inconsistent - trailing whitespace, lines
over the limit, the wrapping of a long call - and left the shape of every
function alone.

`MainWindow` is the clearest example. The class still lives in
`src/MainWindow.{h,cpp}`; its implementation is spread over four files that
answer one question each:

| File | What it holds |
| :--- | :--- |
| `src/MainWindow.cpp` | the window itself: construction, toolbar, torrent list, status bar, layout, window state |
| `src/MainWindowSearch.cpp` | the search view, the engine reachability check and the search worker |
| `src/MainWindowTheme.cpp` | theme, icons, limits, censorship and the status bar text |
| `src/MainWindowActions.cpp` | the dialogs the menu and the toolbar open |
| `src/MainWindowTray.cpp` | the Windows system tray, which is the only part of the window that is not portable |

`SearchResultsWidget` follows the same rule:

| File | What it holds |
| :--- | :--- |
| `src/SearchResultsWidget.cpp` | the table itself: columns, rows, sorting, theme, and the drawing of a cell |
| `src/SearchResultsWidgetBadges.cpp` | the shield, the content badges and the reputation lookup a shield click starts |
| `src/SearchResultsWidgetArchive.cpp` | the archive check line under an expanded row |
| `src/SearchResultsWidgetFiles.cpp` | the file list of a row: the fetch, the expansion and its drawing |

`SearchEngine` follows it too:

| File | What it holds |
| :--- | :--- |
| `src/SearchEngine.cpp` | the engine: URLs, categories, the fetch, the search and the details a row needs |
| `src/SearchEngineParse.cpp` | the page reader: the selectors, the JSON paths, the magnet harvester and the number parsing |
| `src/SearchEngineCatalogue.cpp` | the catalogue: the built-in sites and the INI format a site is described in |

`EliteTorrent` (`src/EliteTorrent.{h,cpp}`) is the EliteTorrent-only ad-bypass
module: the shortener's `i=` value is base64 layers followed by ROT13, so
`bypassShortener()`/`decodeValue()` return the final magnet and/or `.torrent`
address locally and the shortener itself is never opened. `parseDetail()` also
reads the page's `Semillas` and `Clientes` counts and turns a relative
`.torrent` path (including file names with spaces) into an absolute URL. A
detail page that only offers a `.torrent` is resolved through that file's info
hash, so the row still carries a magnet. `SearchEngine` calls
`resolveDetails()` from both `search()` and `searchStreaming()`, before the
streaming path batches a page to the table; the UI uses `searchStreaming()`.

The split is a file-level decision, not a class-level one: `MainWindow` is
still one class with one header, and the private members the other files touch
stay in that header. The numbers that decide how a search row is drawn moved
into `SearchResultsWidget` as `static constexpr` members, so the files that
draw the row share one answer instead of each carrying a copy. The three
helpers that more than one of the `SearchEngine` files need - `urlEncode()`,
`jsonField()` and `normalizeResult()` - became private static members of
`SearchEngine` for the same reason.

The look has two owners, neither of them a window:

| File | What it holds |
| :--- | :--- |
| `src/Theme.{h,cpp}` | the palette for both schemes, the UI font (`Segoe UI` where the system has it) and the flat, slightly rounded `FL_UP_BOX`/`FL_DOWN_BOX` every control is painted with |
| `src/BookmarkIcon.{h,cpp}` | the one bookmark mark the Favorites column and the Favorites button draw, as an outline or a solid, in the colour of the surface |

`Theme::apply(dark)` is called from `MainWindow::applyTheme()`, which is what
makes a dialog opened later inherit the scheme. A widget that owns a colour
still repaints it (`SearchResultsWidget::applyTheme()`,
`TorrentListWidget::refreshThemeColors()`), but it no longer decides what the
scheme's base colours are.

`BookmarkIcon::image(size, color)` wraps the same path in an `Fl_Image` for the
button, so the tab's mark cannot drift into a second shape; the colour is
resolved when the image is painted, which is why the theme flip reloads no
icon for it.

`TorrentDetailsDialog` follows the same rule, with the security half in its
own file:

| File | What it holds |
| :--- | :--- |
| `src/TorrentDetailsDialog.cpp` | the window: the tabs, the general information, the trackers, the peers and the file list |
| `src/TorrentDetailsDialogSecurity.cpp` | the security tab: the report, the archive check, the local hash and the provider lookup |

The `icons` test follows it too: `tests/icons.cpp` checks the pictures the
buttons draw, `tests/icons_geometry.cpp` checks the geometry of the bar they
sit in, and `tests/icons_support.h` holds the helpers both halves need. The
Security window is the sixth toolbar icon; its key handling is tested by
`tests/security_dialog.cpp`, the quarantine folder by `tests/quarantine.cpp`,
and the protected download folder by `tests/protected_download.cpp`.

One file was not code at all: `src/LogoIcon.h` held the window logo as 3 300
lines of hex bytes. The PNG is the source of truth now
(`src/assets/window-logo.png`), and CMake turns it into the same C array at
configure time, so the logo is still compiled into the binary and the source
tree holds a picture instead of a wall of hex.

## Toolbar and assets: where things live

Two small modules own the parts that are pure policy, so a change to either
lands in one file and can be reasoned about on its own.

**`AssetLoader`** (`src/AssetLoader.{h,cpp}`) owns *file-based* assets: where
`assets/` lives (resolved from the running executable) and how one PNG becomes a
drawable image. It is not `Resources`, which owns what is compiled INTO the
binary (the XPM set and the logo); two different stores, two different owners.
Every icon load goes through `AssetLoader::load(name, size)`, which returns
`nullptr` when the file is missing — the caller then keeps whatever fallback it
had. Do not open a PNG anywhere else: a `d() == 0` guard does not work (FLTK
reports `d() == 3` for a missing file), which is why the guard lives here once.

Two different icon sizes would show up as two different-looking buttons in the
same bar, so there is one number for both stores: `ToolbarLayout::kIconSize`.
`AssetLoader` loads the PNGs at it, and `Resources::rescaleGlyph()` resamples
the compiled-in glyphs to it. The resampling has to live in `Resources` — a
`Fl_Pixmap::copy()` at the call site would be nearest-neighbour, and on 16x16
art with 4px strokes that turns a pause bar into irregular 7x18 blocks.
`rescaleGlyph()` box-filters instead and returns an RGBA image so the soft edge
blends with the button behind it. Note that **both** `Fl_RGB_Image` constructors
that take raw pixels only alias the buffer they are given (`alloc_array` stays
`0`), so the buffer has to outlive the image.

**`ToolbarLayout`** (`src/ToolbarLayout.{h,cpp}`) owns the level-of-detail
policy: which level of label detail fits in a given width, how wide each button
is at that level, and what happens to the room going spare. It is pure data plus
arithmetic — no widgets. The required width of a level is *derived* from the
same table that `MainWindow` applies, so a button cannot be resized without the
level that contains it following. `MainWindow::layoutToolbar()` only moves
widgets.

Three things about the bar are Fl_Pack behaviour, not policy, and are easy to
break by accident:

- The pack **shrinks to the width of its children**, so centring needs a spacer
  at *both* ends (`m_leadSpacer`, `m_trailSpacer`). With only a leading spacer
  the pack shrinks, sits at the left of the window and the block ends up centred
  inside itself.
- The pack **stretches every child to its own height**, so the *pack* is sized to
  `kButtonHeight` and the taller `kBarHeight` strip is a plain group around it.
  Sizing the pack to the bar height instead pins every button to the bar's edge
  with no padding, which is what it used to do.
- The pack **skips a hidden child together with the gap on either side of it**.
  `requiredWidth()` counts `kChildCount - 1` gaps, which is only true while all
  thirteen children are in the pack, so a spacer that has collapsed to zero
  width stays *visible* and simply draws nothing. Hiding it takes two gaps out
  of the row: at 720px the pack came up 11px short of the window and the block
  sat against the left edge with the shortfall as dead bar on the right.
  `ToolbarLayout::spacerStaysVisible()` is that rule, and `setSpacer()` in
  `MainWindow` asks it rather than repeating the reasoning.

`kChildCount` is *derived* — the same terms `requiredWidth()` sums, grouped as
labelled buttons, icon buttons, group spacers, other fixed widgets and the
elastic pair — so a new widget has to be added to a group rather than beside the
number. Derivation is not enough on its own, though: the pack is built out of
individual `new` calls and nothing in the types connects them. So
`MainWindow::createToolbar()` compares `m_toolbarPack->children()` against
`kChildCount` immediately after the pack is finished and **aborts with both
numbers** if they disagree. A fourteenth widget used to produce a bar a few
pixels out of centre with no error anywhere; it now refuses to start.

The slack is then spent exactly: `growPerButton(slack) * kGrowableCount +
2 * margin(slack) == slack`. Two equal margins can only be an even number of
pixels, so when the fair share leaves an odd one over, the buttons give it back
and it becomes margin. Rounding it away instead leaves a pixel of dead bar, and
that pixel is enough to make the block visibly off-centre at the narrowest
width the window allows. The one slack no pair of widths can express is 1, so
the row is a single pixel short at exactly three window widths (477, 645, 789).

State ownership for the toolbar button itself:

| State | Owner | Notes |
|---|---|---|
| Limit on/off | `MainWindow::m_limitModerate` | session only, never written to settings |
| Background when off | `MainWindow::m_limitIdleColor` | captured once at creation, so it matches the toolbar |
| Level of detail | `MainWindow::m_toolbarLevel` | derived from the window width via `ToolbarLayout` |
| Eye icons | `MainWindow::reloadEyeIcons()` | the only images that follow the theme |
| Pause/play/remove glyphs | `Resources` | resampled to `kIconSize` at `initialize()`; `updateToolbar()` only chooses between pause and play |
| Icon size | `ToolbarLayout::kIconSize` | the one number both asset stores draw at |
| Centring margins | `MainWindow::layoutToolbar()` | written to both spacers from `ToolbarLayout::margin()`; a spacer is shown even at zero width, because a hidden one takes its gaps with it |
| Last layout applied | `MainWindow::m_toolbarLevel` + `m_toolbarSlack` | the level alone is not enough: widening the window inside one level still has to re-centre |
| Public IP in the status bar | `SettingsManager::ShowPublicIp` | **off by default**: showing it makes `TorrentManager::update()` ask an external service for the address, so a fresh install contacts nothing until Preferences turns it on. The default lives in `setDefaults()` *and* in the `getBool` fallback, which have to agree; once the key is in `settings.ini` the stored value wins, so changing the default never overrides a choice the user already made |
| Where are saved torrents kept? | `Favorites` writes `favorites.txt` in the config directory: each line stores name, full magnet, size, seeders, leechers and source (escaped), keyed by `TorrentFileList::magnetHash()`; no `.torrent` file is written. `SearchResultsWidget::toggleFavorite()` owns the Fav column and `MainWindowFavorites.cpp` owns the Favorites/Back view |
| Latency in the status bar | `MainWindow::m_latency` | It leads the status bar, before torrents/RAM/version/IP. `PeerLatency` summarises the round-trip time of connected peers at a bounded interval. When no peer has an RTT, the manager's sampler thread uses `NetworkLatency::fallbackMs()`: a payload-free TCP connect to fixed public endpoints, so a working connection still has a number. A failed later probe keeps the last valid value instead of flickering to `--`. No setting gates it; `MainWindow` only reads the stored value, never samples |

Data flow: window width → `ToolbarLayout::forWidth()` → `Spec` →
`MainWindow::layoutToolbar()` moves widgets → `applyLimitStyle()` paints the
limit button. The base colours of both schemes are `Theme`'s; a widget that
paints its own rows (`SearchResultsWidget::applyTheme()`,
`TorrentListWidget::refreshThemeColors()`) reads them from there instead of
carrying a copy.

## Tests

`tests/` holds the test programs that build the REAL `MainWindow` and assert
against the real widgets, so nothing here reads a screenshot and all of it runs
headless:

| suite | what it holds down |
|---|---|
| `toolbar_layout` | every window width from 400 to 1920: the pack spans the window, the two margins are equal and match `margin(slack) + kSpacing`, and the level on the buttons is the one `forWidth()` promised — plus the level thresholds at each boundary and one pixel below it |
| `toolbar_clicks` | every toolbar button clicked at 720px, the narrowest width `size_range()` allows, and the bar still centred afterwards |
| `torrent_details` | the details dialog closes on its own Close button and corner X, is a top-level window, and its teardown does not touch the text buffers after the displays that reference them are gone |
| `icons` | the toolbar icons, the level/width/padding rules and the centring, in both the assets-present and assets-missing variants |
| `flows` | the user journeys end to end: preferences, add, remove, the limit toggle, a live search and its cancel path, and a real torrent through pause and resume. Labelled `network` |
| `security_analyzer` | metadata heuristics: file families, hostile names, symlinks, torrent-level counts and the non-verdict wording |
| `security_badge` | risk labels and palette, name sanitising and the shield rendered offscreen |
| `security_keys` | the key store: round trip, removal and the absence of the key from the stored bytes |
| `reputation` | provider parsing from canned answers, the service's states, the choice of hash, and the exact no-hash sentence |
| `archive_preflight` | piece arithmetic, the lazy RAR 1.5-4.x header walk over fixtures, and the partial/encrypted rulings |
| `archive_local` | a downloaded archive read in place through `ArchiveCheckTask`: a plain ZIP lists, a password-protected RAR reports the lock instead of an empty listing |
| `archive_preflight_network` | the same check against a seeder on 127.0.0.1: a RAR 1.5-4.x lists its entries from a swarm, and the seeder's upload counter is the witness that the archive was never downloaded. Labelled `network`, but nothing leaves the machine. Each scenario runs in a child process, because libtorrent itself crashes now and then |
| `format` | the exact strings a size, a rate and a duration print as |
| `peer_latency` | how peer RTT samples become one number: unusable samples dropped, the median chosen, no sample reported as -1 |
| `settings_manager` | one configuration directory, an atomic save with no truncated file left, and 0700/0600 on POSIX |
| `antivirus_exclusion` | the exclusion match by whole path component, separators and case, and the platform probe's honest "not available" |
| `single_instance` | one process per configuration directory: the first gets the lock, the second is refused with a reason |
| `torrent_session` | a real session adds a torrent and writes its resume data on shutdown (no peers, no network) |
| `queue_policy` | the queue defaults and clamped ranges, zero as unlimited, the mapping to libtorrent's active and seed keys, the ratio/time hard-stop boundary and the settings round-trip |
| `torrent_manager` | one torrent listed once, rates from one snapshot, Queued versus Paused; a High/Normal/Low queue with one active slot, a paused add, and a restored 1.00x seed paused at a 50% ratio limit, released by raising the limit and stopped again by Pause then Resume |
| `preferences_dialog` | the General, Connection, BitTorrent, Queue and Advanced controls reach the settings they own; no two widgets on the same tab overlap; the Queue tab opens on the defaults and stores new limits on OK |
| `open_folder` | the POSIX opener receives a path as one argument and no shell interprets it (skipped where it is not xdg-open) |

They link `ftorrent_core`, the same object library the app is built from, so a
test exercises the objects that ship rather than a second copy that can drift.

Off by default, because a normal build should be a plain application build:

```
cmake -S . -B build -DFTORRENT_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
ctest --test-dir build -LE network      # skip the tests that need the internet
```

Two things worth knowing if you write one:

- **Never touch the developer's config.** `test_support.h`'s `useScratchConfig()`
  points the app at a scratch directory via `XDG_CONFIG_HOME` (or `APPDATA`) and
  removes it afterwards. The earlier out-of-tree probes ran
  `rm -rf ~/.config/ftorrent`, which is not something a test may do to the
  machine it runs on. `SystemUtils::getConfigDir()` is now the one place that
  resolves and creates that directory, so settings, resume data and the key
  store all follow the same override.
- **Let the container draw before reading positions.** `Fl_Pack` places its
  children while it draws, so `test_support.h`'s `forceLayout()` renders into an
  offscreen surface first. Reading coordinates without it gets you stale ones.

## Security analysis before downloading

The security path is deliberately split into three small pieces, none of which
downloads a byte of content.

**`SecurityTypes`** (`src/SecurityTypes.h`) is the shared plain-data model:
`SecurityFile`, `Finding`, `FileAssessment` and `SecurityReport`. It has no
libtorrent and no FLTK types, so the same record can be filled by
`TorrentFileList` (search metadata), `TorrentItem` (an active torrent) or a
test. `TorrentFileEntry` is an alias of `SecurityFile`; the old name stays
because it is the public type of the file-list fetcher.

**`SecurityAnalyzer`** (`src/SecurityAnalyzer.{h,cpp}`, with the wording in
`src/SecurityAnalyzerText.cpp`) is pure and takes a
`const std::vector<SecurityFile>&` plus the torrent title. It classifies files
by extension and by the metadata flags libtorrent already exposes, then
produces per-file findings and a torrent-level report:

| severity | examples |
|---|---|
| Medium | native executables, installers, archives, disk images |
| High | scripts, shortcuts, macro documents, reserved device names, `autorun.inf`, zero-byte executables, hidden files that can run; an activation/cracking keyword on a runnable file, archive or disk image; a keyword in the torrent title |
| Critical | double extensions, bidi overrides, path traversal, absolute/UNC paths, symlinks |

`Unknown` is a real state: with no file list the analyzer returns it instead of
assuming a clean result. A report with no findings says **“No known indicators
in file names or metadata”** and never “safe”; the module has no network code
and never opens a file.

The keyword table is matched on word boundaries, so `serial` does not fire on
`serialize` and `kms` does not fire inside `kmspico`; the longer entry is the
one that matches. A keyword on its own (a `keygen.txt`) is context, but on a
file that can run, or inside an archive or disk image where something else
will, it is High risk. The title is analyzed on its own and becomes a
torrent-level `SuspiciousTitleKeyword` finding: a release can name the
activation tool in the title while every file name looks ordinary.

**`SecurityBadge`** (`src/SecurityBadge.{h,cpp}`) owns the presentation rules:
the risk palette, the shield geometry, the `SecurityShieldBox` widget, the
`displayText()` sanitiser that replaces control and bidi characters before an
attacker-controlled name reaches a row, and the content icons. The shared
`ContentBadge` enum and `contentBadgesFor()` live here so a search row and an
Add Torrent row cannot disagree about whether a file is a video, an archive or
an executable. `loadContentBadge()` also owns the theme flip for neutral ink
art and the fade used by a title-only hint. There is deliberately no green
“safe” state.

Where the report is consumed:

- `SearchResultsWidget` fetches the file list on row expansion (through
  `FileListService`), analyzes it once, caches the report by infohash and draws
  the shield, the summary line and per-file tags under the expanded name.
- `AddTorrentDialog` analyzes the files that are currently checked, with the
  torrent's name. Its **Select only non-executables** button unchecks everything
  `SecurityAnalyzer::isRunnable()` considers code, while leaving archives and
  disk images checked. A High/Critical selection needs explicit confirmation.
  Its layout lives in `src/AddTorrentDialogLayout.cpp` so the class stays one
  file under the size limit; the window, its state and its actions stay in
  `AddTorrentDialog.cpp`.
- `SecurityFileBrowser` (`src/SecurityFileBrowser.*`) is the file list itself.
  It subclasses `Fl_Check_Browser`, keeps the checkboxes, and draws each row
  with its own risk colour and content icons: an executable is drawn at
  maximum risk, a container or video keeps the normal text colour with its
  badge. The row style is derived from the same `SecurityAnalyzer` and
  `SecurityBadge` rules as every other surface, not from the row text.
- `TorrentListWidget` caches the report by infohash and draws the shield next
  to the name.
- `TorrentDetailsDialog` has a Security tab with the full report and tags each
  row of the Files tab with the same analysis.

File priorities are indexed by libtorrent's `file_index_t`, not by visible row.
Pad files occupy indices but have no row, so both the Add dialog and the magnet
handoff in `MainWindow` build a full-size priority vector and leave pad gaps at
zero. Getting this wrong shifts every later file by one.

The analysis runs on the UI thread because it is pure string/flag work over a
few thousand entries. Fetching the metadata itself still runs in the
`FileListService` worker.

### Quarantine and the optional upload

`NoExecute` (`src/NoExecute.{h,cpp}`) is the one implementation of "files in
this folder cannot run". It is a deny `FILE_EXECUTE` ACE for `Everyone` with
`OBJECT_INHERIT_ACE`, `CONTAINER_INHERIT_ACE` and `INHERIT_ONLY_ACE` on Windows,
and 0700 directories with 0600 files on Linux, plus a direct non-inheritable
deny on each regular file. After writing the rule, `NoExecute::seal()` asks the
operating system whether every regular file can still be opened with
`GENERIC_EXECUTE` (on Linux, `access(X_OK | F_OK)`); a file that can is a
failure, not a claim. Symlinks inside the tree are refused instead of followed,
and repeated seals prune the explicit deny ACEs this function wrote so the DACL
does not grow on every repair. That verification, not the presence of the ACE,
is what the tests pin.

`Quarantine` (`src/Quarantine.{h,cpp}`) owns the only place a downloaded file
is written for inspection. `create()` makes a fresh directory under the system
temp folder and seals it through `NoExecute`; `denyExecution()` re-applies the
rule after a download; `remove()` deletes the whole folder. Nothing in the
module executes a file, and the download folder is never used for this.

The Windows ACE is `INHERIT_ONLY` so the quarantine folder itself stays
traversable, and carries `CONTAINER_INHERIT_ACE` as well so a file in the
subfolder libtorrent creates for a torrent's own layout still inherits the
deny. `NoExecute::seal()` asks the operating system about each regular file,
which is what makes the inheritance a fact rather than an assumption.

`QuarantineArchive` (`src/QuarantineArchive.{h,cpp}`) reads a RAR/ZIP that is
already in quarantine: it first checks that the archive holds something
runnable, then lists the runnable entries and the opaque data files beside them
(`SecurityAnalyzer::isOpaqueDataPath()`, for example an installer's `.bin`
payload). An archive of opaque data alone is not unpacked. Each selected entry
is written into `<quarantine>/extracted` under a sanitised base name (never a
path taken from the archive), hashed as the bytes are written, and the folder
is sealed again before returning. Caps of 8 files, 64 MiB each and 256 MiB
total are shared by runnable and opaque entries and keep a hostile archive from
turning one click into an unbounded decompression. A password flag or an
encrypted payload stops the walk and is reported; no password is asked for or
guessed.

**`ArchiveSandbox`** (`src/ArchiveSandbox.{h,cpp}`) is where that read actually
happens. A quarantined archive is the one file whose contents are unknown by
definition, and libarchive is a C parser: running it in the window's process
means a memory-safety bug in the reader is a bug in FTorrent. So
`QuarantineArchive::inspect()` spawns a helper - this same binary with
`--archive-helper` - which runs `inspectInProcess()` and writes the report to a
file the parent named. The parent reads that file and returns the same
structures, so no caller can tell which side of the process boundary it ran on;
`tests/archive_sandbox.cpp` checks exactly that, by running both and comparing.

The helper is started with four caps, because a process that can spawn is a
process that can spawn too many:

1. a marker in its environment (`FTORRENT_ARCHIVE_HELPER`) that makes any
   second-generation helper refuse to run. This is the one that matters when
   the child is the same binary as its parent: a test whose `main()` does not
   recognise the flag would otherwise re-run the whole suite as its own child,
   and each of those children would do the same. The marker caps the chain at
   one child by construction, not by the child behaving;
2. an address-space limit of 512 MiB that the helper applies to itself before
   parsing (`setrlimit(RLIMIT_AS)`), or a job object with a process-memory
   limit on Windows, where the parent also sets it to one active process;
3. a wall-clock timeout after which it is killed;
4. on Linux, a network namespace (`unshare(CLONE_NEWUSER | CLONE_NEWNET)`), so
   the reader has no socket to the outside even if something in it opened one.
   Where the kernel refuses, the read still happens and the report says the
   isolation is not there rather than the claim being made anyway.

`AddTorrentDialog`'s **Download to quarantine** downloads the highlighted
file's pieces into that folder through `TorrentFileHashTask` with
`keepFile=true`, then hashes those bytes. The task clears the `paused` and
`auto_managed` flags a parsed magnet carries, adds the default trackers so a
.torrent with dead trackers or a bare magnet is not left with DHT alone,
applies the file priorities once the metadata arrives, and closes its session
in order on every exit including failures. A kept archive is passed to
`QuarantineArchive`, and its result gives the Add Torrent panel one row per
extracted file. The digest is shown with the quarantine folder; providers are
asked only from a click on the shield or **Check hash only**, which call
`AddTorrentDialog::checkReputation()` -> `requestHashLookup()`. The file is
kept because the optional upload needs something to send, and the folder is
deleted when the dialog is destroyed.

The upload is the one path that lets a file leave the machine, and it cannot
start on its own:

- the **Upload to VirusTotal** button asks for confirmation naming the file in
  words that say the file itself will be sent;
- the **Upload automatically after quarantine** checkbox starts off in every
  dialog and is never persisted in settings; when ticked, every automatic
  upload still asks for confirmation naming the exact file;
- both need a stored VirusTotal key, and the 32 MiB boundary between the direct upload and the upload-URL flow (plus the 650 MB ceiling) lives in named constants in
  `Reputation`;
- `VirusTotalProvider::uploadFile()` builds the multipart body in
  `Reputation.cpp` and sends it through the same `HttpClient`, with redirects
  off, so the key is never replayed to another host.

**`SecretStore`** (`src/SecretStore.{h,cpp}`) stores small secrets outside
`settings.ini`: DPAPI (`CryptProtectData`) on Windows, and a 0600 file inside a
0700 directory on Linux, created with `open()` rather than written and then
chmod'ed. Each secret has a stable ASCII id (the provider ids and
`proxy-password`) that is part of the protected payload, so one file cannot be
swapped for another. **`SecurityKeys`** wraps it for provider keys; those are
written only by `SecurityDialog`, the window behind the toolbar shield button;
`PreferencesDialog` no longer has a Security tab.

**`ProxyConfig`** (`src/ProxyConfig.{h,cpp}`) is the single owner of the proxy
choice and the kill switch. Preferences offers SOCKS5 or HTTP, each with or
without authentication; `validate()` refuses a kill switch without a proxy, a
blank host, an invalid port and a missing username for authenticated types.
The non-secret fields live in `settings.ini` (`ProxyType`, `ProxyHost`,
`ProxyPort`, `ProxyUsername`, `ProxyKillSwitch`); the password goes through
`SecretStore` under `proxy-password`, and switching to an unauthenticated type
or None clears it. `applyTo()` maps the choice to libtorrent's `proxy_type`,
hostname, port and credentials, sets `proxy_peer_connections`,
`proxy_tracker_connections` and `proxy_hostnames` true so peer, tracker and
web-seed traffic and destination hostnames use the proxy, and writes an invalid
port as 0 so the configuration fails closed. Libtorrent never falls back to a
direct connection while a proxy is configured, and uTP runs through the SOCKS5
UDP tunnel (HTTP proxies cannot carry UDP trackers). The kill switch disables
DHT, LSD, UPnP and NAT-PMP after the user's own discovery switches, so it wins
over them. `TorrentSession`, `TorrentFileList`, `ArchiveProbeSession` and
`TorrentFileHashTask` all apply it, so throwaway probes and quarantine
downloads follow the same rule as the main session. Search, provider API and
public-IP HTTP requests still use the system network; this is not an OS
firewall and changes take effect on the next session start.

**`IpBlocklist`** (`src/IpBlocklist.{h,cpp}`) is the single owner of the IP
blocklist. The Advanced tab of Preferences enables it and points at a text
file; `validate()` and `save()` require an enabled list to parse with at least
one range and store `IpBlocklistEnabled` and `IpBlocklistPath` in
`settings.ini`. `loadFile()` accepts single IPv4/IPv6 addresses and CIDR
prefixes, inclusive start-end ranges, eMule `ipfilter.dat` lines
(`start - end , level , description`) and PeerGuardian `.p2p` lines
(`description:start-end`), with `#` and `//` comments; zero-padded IPv4 octets
and a UTF-8 BOM are accepted, malformed lines are counted and skipped, and a
file with no usable range is refused. The caps are named constants (64 MiB
file, 1,000,000 ranges, 4096-byte line) so a wrong path cannot turn into an
unbounded read. A process-wide cache keyed by path, size and modification time
shares the immutable filter between the main session and worker sessions. On a
cache miss the file is parsed under a mutex; the returned `ip_filter` is
copied into each session's parameters. `applyTo()` installs the filter for
peers and trackers (`apply_ip_filter_to_trackers` is set true), and when an
enabled list cannot be read it blocks every IPv4 and IPv6 address (fail closed)
instead of silently dropping the filter. A blocklist only refuses the addresses
it lists: it is not anonymity and does not hide the user's address from
trackers or peers. `TorrentSession` also exposes the active filter for tests
through `getSessionIpFilter()`.

**`NetworkBinding`** (`src/NetworkBinding.{h,cpp}`) is the single owner of the
network-interface choice. The Connection tab of Preferences offers what the OS
reports: `GetAdaptersAddresses` on Windows, where the stored identifier is
`AdapterName` (the GUID libtorrent resolves) and the label is the friendly name,
and `getifaddrs` on Linux, where it is the device name. **Any interface** is
the default and leaves libtorrent's own behaviour alone. `validate()` trims the
value and accepts only a single identifier: at most 128 characters, no control
character or whitespace, and none of `, : " [ ]`, the characters libtorrent's
listen syntax uses as delimiters, so a stored `wg0,eth0` cannot turn into two
listen entries. `applyTo()` writes `listen_interfaces` as `<id>:<port>` and
`outgoing_interfaces` as `<id>`; with no interface chosen it returns false and
leaves the session's default listen string untouched, which is why every caller
applies it after writing that string. A stored value that fails validation
fails closed: no listen sockets, and `outgoing_interfaces` naming
`ftorrent-no-such-interface`, a device that cannot exist, so a hand-edited
`settings.ini` never silently means "any interface". The adapter list keeps a
saved identifier that is absent right now as "(not present)", so pressing OK
cannot drop a binding. `TorrentSession`, `TorrentFileList`,
`ArchiveProbeSession` and `TorrentFileHashTask` all apply it, with the user's
port for the main session and `0` for the throwaway ones. It binds torrent
traffic only: search, provider and public-IP requests and the resolver's DNS
lookups still use the system network, and it is not an OS firewall. Libtorrent
documents that a configured proxy overrides `listen_interfaces` and opens a
single interface to reach the proxy, while `outgoing_interfaces` still applies;
proxy and binding are two rules with the proxy's own precedence, not one rule.

`ProtectedDownload` (`src/ProtectedDownload.{h,cpp}`) is the preferred save
path. `create()` accepts only a new or empty folder: sealing a populated one
would stop programs the user already has from running, and deleting them is not
this module's business. It then calls `NoExecute::seal()` and returns the
absolute path, which `SecurityDialog` stores as `ProtectedDownloadFolder` with
`ProtectedDownloadEnabled`. A marker (`.ftorrent-protected`) is written inside
the sealed folder and covered by the rule; a populated folder is trusted on a
later start only when that marker is present and `NoExecute::seal()` verifies
every file inside is refused execution by the OS. A missing marker means the
folder is refused with a reason and the ordinary path is used, because sealing
it automatically could strip permissions from the user's own programs; even
`reseal()` refuses an unmarked populated folder unless the Security window
explicitly confirms the repair. `defaultSavePath()` returns the protected folder
while it is enabled, recreates and seals it if it disappeared, and falls back to
`DefaultSavePath` with a reason when the rule cannot be applied - a folder is
never handed out unprotected. `ElevatedSeal` (`src/ElevatedSeal.{h,cpp}`) is
the optional admin/root path: Security launches one capped helper with `runas`
on Windows (Everyone's deny ACE plus a deny of `WRITE_DAC`/`DELETE` for Users)
or `pkexec` on Linux (a `noexec` bind mount), under the four process caps; the
application itself stays unprivileged.
`AddTorrentDialog::loadDefaults()` is its only consumer; the Save to field
stays editable, so a per-download path still wins. Unlike quarantine, the
folder is not deleted: its files stay there until the user moves or deletes
them.

`FolderAccess` (`src/FolderAccess.{h,cpp}`) answers one question for the
Preferences and Add Torrent windows: what can this user do with this path? On
Windows it opens the path with the access the operation needs
(`FILE_LIST_DIRECTORY`, `FILE_ADD_FILE`, `GENERIC_EXECUTE`, with
`FILE_FLAG_BACKUP_SEMANTICS` for a directory); on POSIX it asks `access(2)`.
For a directory, `executable` means traverse, so `filesRunnable` probes a
short-lived file created inside the folder and answers the question users
actually care about: could a program dropped here run? The permissions printed
are therefore the operating system's answer rather than an inference from mode
bits, and a sealed folder is no longer labelled "Execute: yes" beside a claim
that files cannot run. Preferences shows the protected folder as the path in
effect when it is on, and its button selects it; pressing OK with another path
turns the protection off, which the note beside the field says first.

`AntivirusExclusion` (`src/AntivirusExclusion.{h,cpp}`) answers whether an
antivirus would skip the folder. It is display-only: it reads the value names
of Windows Defender's `Exclusions\Paths` registry key and matches them by whole
path component (case-insensitively on Windows), and it never writes an
exclusion. A missing key means no exclusions; an unreadable one means the
answer needs administrator access, which the window says instead of guessing.
Other platforms have no query this app can trust, so they report unavailable.

### How a row's file list is obtained

`TorrentFileList::resolve()` tries the engine's `.torrent` link first: one HTTPS
request, no peer needed. Its v1 info hash is compared with the magnet's, so a
mirror serving a different torrent is refused instead of being attributed to the
row the user clicked. When there is no link, when the download fails, or when the
hash does not match, the probe opens a throwaway libtorrent session, keeps the
trackers the magnet carried, appends `TorrentFileList::defaultTrackers()` for the
sites that publish none (apibay's magnets are trackerless) and bootstraps the DHT
against `TorrentFileList::dhtBootstrapNodes()`, because the routers libtorrent
assumes by default do not answer from every network. Expansions beyond the four
`FileListService` runs at once are queued and started as slots free up; the row
keeps showing **Reading the file list...** while it waits.

`ArchivePreflight` follows the same rule: it accepts the same `.torrent` link,
checks it against the magnet, and falls back to the swarm. Both the magnet
probe and the archive probe, like the quarantine download, apply
`ProxyConfig`, `NetworkBinding` and `IpBlocklist` so a configured proxy, kill
switch, network interface and blocklist cover throwaway sessions too.

## Threads and the UI thread

The event loop owns the widgets; no worker touches them. A background flow
posts its answer with `Fl::awake()` and the receiver checks a
`shared_ptr<bool> alive` flag before it uses a widget, so a closed window drops
the answer instead of being written to.

Three rules keep that honest:

- **Long-lived workers are owned.** `WorkerRegistry` takes the thread and the
  worker's own cancellation flag. The dialog that started the work may close
  first, so `main()` calls `WorkerRegistry::joinAll()` after `Fl::run()`
  returns: it sets every flag and then waits. A cancelled task posts nothing,
  which is what keeps a dead surface from being woken. Nothing is detached
  except the VirusTotal upload, which refuses to let its dialog close while it
  runs, so its owner cannot go away first.
- **The timer does no I/O.** `TorrentManager::update()` runs on the FLTK timer.
  It asks `PublicIpService` for the address (the HTTPS request is on a worker)
  and hands completed resume data to `ResumeDataWriter` (the file write is on
  its own thread, flushed by `TorrentSession::shutdown()`). It waits for
  neither. Deletes go through the same queue as the writes, so a save queued
  before a removal cannot land after it.
- **The peer sample has its own thread, joined by its owner.**
  `PeerLatencyService` walks libtorrent's peer list for the status bar. That is
  a bounded local read that needs the session to exist, so the service owns the
  thread and joins it in its destructor, and `TorrentManager::shutdown()`
  destroys the service before the session. The same thread runs
  `NetworkLatency`'s short TCP fallback when the peer walk found no RTT; it
  still never touches FLTK. Registering the service instead would leave a
  sample able to read a destroyed session, while joining a transfer at that
  point could stall the close.

## Reputation and archive preflight

**`SecurityHashes`** decides whether a hash may be sent to a provider at all.
A BitTorrent v2 file stores the root of a Merkle tree built from 16 KiB blocks,
and that root equals the SHA-256 of the file only when the file is a single
block. Anything larger is a Merkle root, so it is deliberately left without a
hash: a wrong digest would produce a confident "no record" for a file that is
known to be bad. That is why `SecurityFile::sha256Complete` exists next to
`sha256`.

**`Reputation`** holds the providers. Each one is a `ReputationProvider` and is
queried with the 64 hex characters of a hash and nothing else. VirusTotal uses
`GET /api/v3/files/<hash>` with an `x-apikey` header; MalwareBazaar uses a form
`POST` to `mb-api.abuse.ch` with an `Auth-Key` header. Both headers are set from
headers the user stored; a provider without one is skipped rather than asked
anonymously. (abuse.ch began requiring the Auth-Key; a live check answered 401
without it, which is why the "open service" assumption in the first version of
this module was wrong.) Both go through `HttpClient`, which now supports
request headers and a body, and both refuse to follow redirects: a redirect
would replay the API key to a host the user never chose. Answers are parsed by
a small JSON reader with a depth limit and no tolerance for malformed input, so
a broken reply becomes an error rather than a fabricated verdict.


**`ReputationService`** is the only thing that touches the network, and it never
starts on its own. A lookup exists because a shield was clicked. It caches per
hash, keeps several waiters per in-flight hash (so the same click from two
surfaces is one request), and delivers on the UI thread through `Fl::awake()`.
`NoCompleteHash` is a first-class state carrying the exact sentence the product
requires.

**`SecurityReputation`** picks the file a click should ask about (a runnable
file wins over a picture) and words the answer. **`ArchivePreflight`** is the
level-2 path: it decides what has to be read and what the answer says.
**`ArchiveProbeSession`** is the throwaway libtorrent session that reads the
pieces: it computes which pieces hold a file's bytes from
`file_offset()`/`file_size()` and fetches only those, into a temporary
directory that never touches the download folder. For ZIP and RAR5 the two ends
hold the index, so two pieces are enough. Password protection is not only the
per-entry flag: `ListingAll::passwordProtected()` also treats a failed entry
data-skip and an encrypted data block as proof, which is what catches an
archive whose flags look ordinary until its data is read. A RAR 1.5-4.x has no central index,
so libarchive walks its headers through a lazy stream: the reader asks for a
header, the session fetches the piece that holds it and skips the packed data,
under a budget of a tenth of the archive's own pieces (64 at most) and the
check's deadline. When the walk stops early the result is labelled partial,
with the number of entries read and the data fetched. An archive whose headers
are encrypted cannot be listed at all and is reported as password-protected.
The temporary directory is removed before the call returns.

Two libtorrent behaviours make that session work, and both were found with a
local seeder. With every file deselected the torrent is marked "finished" as
soon as the last wanted piece lands, and then drops its peers; the session
therefore remembers the endpoints it was seen with, and revives the torrent by
clearing the peer list and connecting again. And a piece that is already in
hand must stop being wanted: otherwise the revival serves the same piece from
the new peer a second time.

The session is closed in a fixed order, because libtorrent does not close it
for us: the torrent is removed, the removal is waited for (the handle stops
being valid once libtorrent's own I/O tasks are done with it), and only then
is the session destroyed and the temporary directory deleted. A session torn
down while that work is still queued leaves the disk thread running on freed
memory. `ArchiveProbeSession::shutdown()` is that sequence, and the loopback
test uses the same one for its seeder.

A probe that was handed its peers does not join the DHT: the discovery is off
when the caller already knows the endpoints, which spares the probe a trip to
the public routers and one more thing that can go wrong on the way.

libtorrent 2.1.2, the version this machine has, has an intermittent
use-after-free of its own: a session with transfers in flight that is torn
down can leave its disk thread touching freed memory, and the process dies
with an access violation in a background thread. It reproduces with a program
that contains no FTorrent code, so it is an upstream bug rather than one of
these. The order above and the missing DHT cut it down a long way, and the
loopback test isolates what is left: every scenario runs in a child process,
a child that dies with an access violation is retried, and a child that keeps
dying fails the test saying so.

Two entry points, one body: `ArchivePreflight` accepts either a magnet or
`.torrent` path (search rows, Add Torrent) or an `add_torrent_params` carrying
the metadata (Details). The second one means a torrent the app already knows
does not exchange metadata with the swarm a second time.

**`ArchiveCheckTask`** is what the surfaces actually call. It owns the
worker thread, the cancellation flag and the hop back to the UI thread, and it
is the only place that builds the answer line: a surface says which archive to
check and what to do with the result, and cannot word it differently from the
others. It reports through `Fl::awake()` behind the same `alive` flag the
reputation lookups use, and the surfaces that own one keep it so their
destructor can stop it. The surfaces share `archiveSummary()` and
`archiveCheckMessage()` for the wording and each keeps its own result line;
the search-row line is hit-tested from the rectangle the draw recorded.
`startFromLocalFile()` is the same task for a file already on disk, used by
Details when the archive is complete: it lists the real archive in place
through `ArchiveInspector`, with no swarm and no pieces, and reports a
password-protected one instead of showing it as empty.

**Local hashing.** When the metadata has no whole-file hash, Details asks
`findLocalHashTarget()` for a file that is complete, can run, and whose recorded
path stays inside the torrent (no absolute path, no symlink, no `..` segment).
If there is one, `FileHash::sha256File()` runs on a worker with a cancel flag the
destructor sets, and the digest is then looked up like any other. The answer
says the SHA-256 was computed locally, because a hash the user did not expect to
be computed is a surprise worth naming.

## Network monitor

Two pieces, both fed only by what libtorrent reports.

**`SecurityEvents`** is a bounded, mutex-guarded ring buffer of `SecurityEvent`
(time, torrent, kind, detail). `TorrentSession::processAlerts()` appends peer
bans, peer errors, invalid requests, torrent/file errors and tracker failures as
it drains the alert queue. The cap (300) drops the oldest event, because a
monitor that forgets the newest one is useless.

**`NetworkMonitorDialog`** reads `TorrentManager::getAllTorrents()` and each
`TorrentItem::getPeers()`. `PeerInfo` carries port, direction and encryption
next to the fields the Details window already used. The dialog rebuilds only the
visible tab on its one-second timer, and appends new events instead of
rebuilding the list.

There is deliberately no packet capture: showing traffic would need raw sockets
or libpcap, a different privilege level and a different failure mode. The
dialog says what it shows.

## 📐 Overview

FTorrent is designed with a modular, object-oriented architecture that clearly separates responsibilities:

```
┌─────────────────────────────────────────┐
│           FLTK UI Layer (UI)            │
│          (main.cpp, widgets)            │
└──────────────┬──────────────────────────┘
               │
               ▼
┌─────────────────────────────────────────┐
│         TorrentManager (Facade)         │
│      - Coordinates operations           │
│      - Callback system                  │
└──────┬──────────────────────────────────┘
       │
       ├──────▶ TorrentSession
       │        (libtorrent Wrapper)
       │
       ├──────▶ TorrentItem
       │        (Individual Torrent Model)
       │
       └──────▶ SettingsManager
                (Global Configuration)
```

## 📦 Main Components

### 1. TorrentSession
**File:** `TorrentSession.h/cpp`

**Responsibility:** Low-level wrapper over libtorrent-rasterbar

**Features:**
- libtorrent session initialization and configuration
- Basic operations: add/remove torrents
- libtorrent alert processing
- Retrieval of global statistics

**Main API:**
```cpp
bool initialize();
bool addTorrentFile(const std::string& file, const std::string& path);
bool addMagnetLink(const std::string& magnet, const std::string& path);
std::vector<lt::torrent_handle> getTorrents();
void processAlerts();
```

---

### 2. TorrentItem
**File:** `TorrentItem.h/cpp`

**Responsibility:** Data model for an individual torrent

**Features:**
- Encapsulates all information of a torrent
- Caches data for performance
- Provides formatting methods (size, speed, time)
- Predefined states: Queued, Checking, Downloading, Seeding, Paused, Error, Complete

**Data managed:**
- Basic info: name, hash, path
- Progress: total size, downloaded, progress %
- Speeds: download/upload rate
- Peers: number of peers and seeds
- Times: ETA, added time, completed time
- Upload ratio

**Main API:**
```cpp
void update(); // Update from libtorrent
std::string getName();
double getProgress();
int getDownloadRate();
State getState();
std::string formatSize(int64_t bytes);
```

---

### 3. TorrentManager
**File:** `TorrentManager.h/cpp`

**Responsibility:** Central manager that coordinates everything

**Features:**
- Main facade for the UI
- Maintains a list of TorrentItems
- Callback system to notify changes
- Automatic synchronization with libtorrent
- High-level operations on torrents

**Callback System:**
```cpp
using TorrentAddedCallback = std::function<void(TorrentItem*)>;
using TorrentRemovedCallback = std::function<void(const std::string& hash)>;
using TorrentUpdatedCallback = std::function<void(TorrentItem*)>;
using StatsUpdatedCallback = std::function<void()>;
using ErrorCallback = std::function<void(const std::string& error)>;
```

**Main API:**
```cpp
bool initialize();
bool addTorrentFile(const std::string& file, const std::string& path);
void removeTorrent(const std::string& hash, bool deleteFiles);
void pauseTorrent(const std::string& hash);
void resumeTorrent(const std::string& hash);
std::vector<TorrentItem*> getAllTorrents();
void update(); // Regular call from UI timer
```

---

### 3.1 Download queue (QueuePolicy)
**File:** `QueuePolicy.h/cpp`

**Responsibility:** the one owner of the active/seed limits and queue priority.

`Preferences`' Queue tab stores five values in `SettingsManager`; `QueuePolicy`
clamps them, maps them to libtorrent's auto-managed queue (`active_downloads`,
`active_seeds`, `active_limit`, `share_ratio_limit`, `seed_time_limit`, plus a
one-second `auto_manage_interval`) and decides whether a seed has reached its
ratio or seed-time limit. Torrents waiting for a slot are paused by libtorrent
with `auto_managed` still set, which `TorrentItem` reports as Queued. At the
hard seed limit `TorrentManager::enforceSeedLimits()` pauses the seed and marks
it `Seed limit`; an explicit Resume lets it seed past the limit until paused
again. The Add Torrent Priority is translated to a queue position by
`QueuePolicy::applyPriority()`: High to the head, Low to the tail, Normal keeps
add order. No widget talks to the libtorrent queue keys directly.

---

### 4. SettingsManager
**File:** `SettingsManager.h/cpp`

**Responsibility:** Persistent configuration management

**Features:**
- Singleton pattern
- Load/save configuration in INI file
- One configuration directory (`SystemUtils::getConfigDir()`), created and kept to the user
- Atomic save: a temporary file renamed over `settings.ini`, so a crash never leaves a truncated file
- Reasonable default values
- Cross-platform configuration (Windows/Linux)
- Safe reads from worker threads (the map is guarded by a recursive mutex); a malformed integer falls back to the caller's default instead of throwing
- Proxy and kill-switch keys are owned by `ProxyConfig`; the proxy password is not stored here
- IP blocklist keys are owned by `IpBlocklist`; only the flag and the file path are stored, never the list itself
- The network-interface key is owned by `NetworkBinding`; an empty value means any interface

**Settings Categories:**
- **General:** download path, protected download folder, start with system
- **Network:** rate limits, port, connections, proxy and kill switch, network interface
- **BitTorrent:** DHT, PEX, LSD, UPnP, NAT-PMP, peer encryption (Off/Prefer/Require)
- **UI:** window position and size, public IP, latency
- **Advanced:** user agent, IP blocklist, custom configurations

Peer encryption is stored as `PeerEncryptionPolicy` (0 Off, 1 Prefer, 2 Require;
default 1) and translated for libtorrent only by `PeerEncryption`
(`src/PeerEncryption.{h,cpp}`): Off sets `pe_disabled` and `pe_plaintext`;
Prefer sets `pe_enabled` and `pe_both`; Require sets `pe_forced` and `pe_both`
for both `out_enc_policy` and `in_enc_policy`. An unknown stored value falls
back to Prefer. The session applies the policy when it starts, like the
DHT/LSD/UPnP switches beside it in Preferences, and `prefer_rc4` stays at
libtorrent's default so peers that can encrypt without RC4 are not refused.

**Main API:**
```cpp
static SettingsManager& instance(); // Singleton
bool load();
bool save();
std::string getDefaultSavePath();
int getMaxDownloadRate();
bool getDHTEnabled();
// ... many more getters/setters
```

`SingleInstance` (`src/SingleInstance.{h,cpp}`) makes the configuration directory a
mutual-exclusion key: a named mutex on Windows, an exclusive `flock` on
`ftorrent.lock` elsewhere. `main()` acquires it before creating the manager and
reports the refusal instead of starting a second engine that would race the
first over `settings.ini` and the `.fastresume` files.

---

## 🔄 Data Flow

### Adding a Torrent:
```
UI → TorrentManager::addTorrentFile()
   → TorrentSession::addTorrentFile()
   → libtorrent adds the torrent
   → TorrentManager::syncTorrents()
   → Creates new TorrentItem
   → Callback: onTorrentAdded(item)
   → UI updates the list
```

### Periodic Update:
```
Timer (10 Hz) → every other tick (5 Hz): TorrentManager::update()
      → TorrentSession::processAlerts()
      → a state_update_alert inside it fills the pending statuses
      → TorrentManager::syncTorrents()   (hash map, linear in torrents)
      → applyPendingUpdates()            (copies the engine's statuses)
      → Sum the rates from those statuses
      → Callback: onTorrentUpdated(item)
      → UI updates speeds/progress
      → Status bar reads the cached totals, not the handles again
      → TorrentManager::requestTorrentUpdates() asks for the next snapshot
```

The timer stays at 10 Hz for the engine-check spinner, but the engine snapshot
and repaint run at 5 Hz: progress bars are still smooth and the work per second
is halved. `TorrentManager::getTotalDownloadRate()`/`getTotalUploadRate()`
return the totals of the last snapshot.

The statuses themselves are collected by the engine, not by the UI thread.
`TorrentSession::requestTorrentUpdates()` calls `post_torrent_updates()`, and
libtorrent builds one `torrent_status` per torrent that changed **on its own
thread**, delivering them in a `state_update_alert` that `processAlerts()`
hands to `TorrentManager`. `update()` then copies those statuses into its
items through `TorrentItem::updateFromStatus()` instead of calling `status()`
once per handle on the UI thread. Asking at the end of a tick means the request
covers everything that tick did, and the answer is applied by the next one, so
no tick ever waits for the engine.

One consequence is deliberate: libtorrent only lists a torrent that changed,
and `torrent::second_tick()` marks it changed only while its low-pass rate is
above 0. A torrent that just stopped transferring therefore stops appearing in
the snapshot, and the last status it sent still carries the rate it had a
moment before. `TorrentItem::clearRates()` zeroes the two rates for every
torrent that is not in the snapshot, so a finished or disconnected torrent
shows 0 B/s instead of a frozen number. Every other field keeps the last value
the engine reported, which is why an idle torrent still shows its name, size
and progress.

### Configuration:
```
UI Settings Dialog → SettingsManager::setMaxDownloadRate(500)
                    → SettingsManager::save()
                    → INI file updated
```

---

## 🎯 Advantages of this Architecture

1. **Separation of Concerns:** Each class has a clear purpose.
2. **Testable:** Each component can be tested independently.
3. **Extensible:** Easy to add new features.
4. **Callbacks:** UI reacts to changes without constant polling.
5. **Persistent Configuration:** Settings survive restarts.
6. **Abstraction:** UI doesn't need to know libtorrent details.
7. **Thread Safety:** Dedicated worker thread ensures smooth UI performance.

---

## 🚀 Advanced Features Implemented

### UI Components:
- ✅ `MainWindow` - Main window with toolbar and status bar
- ✅ `TorrentListWidget` - Multi-column sortable table
- ✅ `TorrentDetailsDialog` - Detailed stats, peers, and file lists
- ✅ `AddTorrentDialog` - File/Magnet support with preview
- ✅ `PreferencesDialog` - Comprehensive settings management

### Performance & Integration:
- ✅ **System Tray:** Full integration with Windows tray icons.
- ✅ **Real-time Engine:** Immediate application of bandwidth limits.
- ✅ **Resource Tracking:** Real-time RAM and throughput monitoring.
- ✅ **Zero Blocking:** Decoupled alert processing for high responsiveness.

---

## 📝 Implementation Notes

- **Thread Safety:** TorrentManager uses a dedicated thread for libtorrent alerts, with results posted back to the UI thread safely.
- **UI Update:** FLTK timers (100ms) ensure the UI stays synchronized with the backend.
- **Performance:** XPM icons are embedded to minimize disk I/O and bundle size.
- **Memory:** Strict RAII with smart pointers throughout the codebase.
