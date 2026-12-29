# 📖 User Guide - FTorrent

Welcome to FTorrent! This guide will help you take your first steps with the lightest and most powerful torrent client.

## 🚀 Quick Start

1.  **Run the application:** Open the `FTorrent.exe` executable.
2.  **Initialize Session:** When you open it for the first time, you will see the main interface. The download engine starts automatically.
3.  **Configure Downloads:** Go to `Preferences` (gear icon) and choose your default download folder. The **Security** window can also create a protected folder where downloaded files cannot run.

## 📥 How to Add Torrents

You have two ways to start downloading:

### 1. .torrent Files
Click the **"+"** icon or the `Add Torrent` button. Select the file from your computer and accept.

### 2. Magnet Links
Click the `Add Torrent` button, paste the magnet link in the corresponding field, and accept.

## ⚙️ Network Settings

To get the best performance, you can adjust:

-   **Download Limit:** Useful if you want to browse while downloading.
-   **Upload Limit:** Recommended to leave some room to not saturate your connection.
-   **Ports:** FTorrent uses UPnP to open ports automatically, but you can configure it manually in the Preferences.

## 📋 Download queue and seed limits

**Preferences → Queue** controls how many torrents run at once and when a seed stops:

-   **Max active downloads**, **Max active seeds** and **Max active torrents** (the hard cap on both together). A torrent waiting for a slot shows **Queued** and starts by itself when one frees up; the queue is re-evaluated every second. `0` means no limit.
-   **Stop seeding at ratio (%)**: `200` means 2.00× (uploaded ÷ downloaded).
-   **Stop seeding after (minutes)**: active time as a finished seed.

When a seed reaches either limit it is paused, the Status column says **Seed limit**, and its slot goes to a queued seed. Pressing **Resume** on that row keeps it seeding past the limit until you pause it again. `0` turns that limit off. Limits apply when you press **OK** or **Apply**, without a restart; raising or turning off a seed limit releases seeds that were stopped by it.

In **Add Torrent**, **Priority** decides which waiting download starts first: **High** goes to the front of the queue, **Low** to the back, and **Normal** keeps the order it was added in. Unchecking **Start download immediately** adds the torrent **Paused**; press **Resume** when you want it to join the queue with the priority you chose. Both the priority and the paused state are remembered across restarts.

## 💎 System Tray Integration

FTorrent can run in the background:
-   **Minimize to Tray:** Closing the window or clicking minimize (if configured) will move FTorrent to the system tray.
-   **Context Menu:** Right-click the tray icon to quickly Pause/Resume all torrents or Exit the application.
-   **Quick Restore:** Double-click the tray icon to bring the window back to front.

## 🔒 Privacy & Stealth

FTorrent includes built-in features to protect your sensitive information:
-   **IP Censorship:** Click the **eye icon** in the status bar to mask your public IP address. This is useful for streamers or when sharing screenshots.
-   **Persistent Privacy:** Your censorship preference is saved automatically for future sessions.

## 🔎 Searching

The magnifier button switches to the search view. The dropdown opens on the first site and queries **only the site you have selected**, with the category you pick for it — choosing The Pirate Bay (API), for instance, sends requests to that engine and no other.

The first row, **All engines**, is an explicit choice: select it and every enabled site is asked at once.

With **All engines**, each site runs on its own, so results appear as they answer rather than all at the end: a fast site fills the table while a slow one is still connecting, and a site that fails is named in the status line (`Searching 4/7 engines · 120 results · failed: Nyaa`) without stopping the others. The table is repainted once per burst of arrivals, which is what keeps the window responsive while thousands of rows are landing. **Cancel** stops every engine at once and keeps the rows already shown.

Sites overlap, so the same torrent often comes back from several of them. It is shown once: the copies are merged by info hash, keeping the higher seeder count, a `.torrent` link if any site offers one, and the magnet with the most trackers, and the Source column lists every engine that returned it (`Nyaa.si + SolidTorrents`). A row that has no magnet yet cannot be matched, so it is kept exactly as it arrived. Merging never moves a row, so a check mark stays on the torrent you put it on.

Each site in the dropdown carries a coloured dot: green when the site answered the last reachability check, red when it did not, amber while it is being asked and grey before the first check. That check runs on its own the first time you open search. If a site was down at that moment, choose **Re-check engines**, the last row of the same dropdown, to ask every enabled engine again without restarting the app — the dropdown returns to the site you had selected, so the action row is never the engine a search is aimed at.

In the results table, press and hold any row for one second to start a multi selection: empty check boxes appear on every row, a click marks or unmarks it, and **Add (N)** opens the usual Add Torrent window for each marked torrent, one after another. Enter adds the selection and Esc cancels it.

To keep a torrent for later, click its flag in the **Fav** column. The full magnet (trackers included), name, size and last known seeders/leechers go into `favorites.txt` in the configuration directory; no `.torrent` file is stored. The **Favorites** button in the search bar shows the saved list (its label also shows the count while searching) and turns into **Back** to return; double-click a favorite to add it again, or click its flag to remove it.

### Adding or changing a search engine

The built-in sites are compiled in, and a file next to `settings.ini` can change them: `engines.ini`, in the configuration directory (`%APPDATA%\FTorrent\` on Windows). Each engine is one section, and the keys are the ones the search parser already reads:

```ini
[My Site]
url=https://example.org/search?q=%s&page=%p
tipo=html
fila=<article[\s\S]*?</article>
magnet=(magnet:[^"]+)
titulo=<h3>(.*?)</h3>
semillas=(\d+) seeders
```

`url` is the only required key (the section name becomes the engine's name if `nombre=` is absent). `%s` is the search text and `%p` the page number. Naming a section after a built-in site **replaces** it, which is how a mirror is pointed at without waiting for a release; adding `activo=0` instead turns that site off while keeping its address, so turning it back on is one character.

A missing, empty or broken file never costs you your search: lines that do not parse are skipped, a section without a `url` is ignored, and a file that disables every engine brings the built-in catalogue back. Changes apply the next time FTorrent starts, and anything still wrong is reported in the search view rather than swallowed.

## 📊 Understanding the Interface

-   **Torrent List:** Shows the name, size, progress, speed, and status of each download.
-   **Status Bar:** At the bottom, you will see:
    -   **Total Speed:** Combined download and upload rates.
    -   **Latency:** The first item in the status bar: the median round-trip time of connected peers, or a short payload-free TCP connect to a public endpoint when no peer has answered yet. It stays ahead of every other field so it is visible even at the narrowest window; `-- ms` appears only if no probe answers.
    -   **Privacy Toggle:** Hidden/Visible eye icon to mask your public IP and sensitive data.
    -   **Resource Monitor:** Real-time RAM consumption of the application.
    -   **Session Status:** Indicates if the engine is running or paused.
-   **Control Icons:**
    -   ▶️ **Resume:** Starts the selected download.
    -   ⏸️ **Pause:** Temporarily stops the download.
    -   🗑️ **Remove:** Removes the torrent (you can choose to also delete the downloaded files).

## 🛡️ Security Analysis

FTorrent analyzes a torrent **before** the download starts. The shield next to the name tells you what the metadata shows:

-   **Unknown** (grey): there is no file list yet. A magnet that was never expanded has no names to inspect.
-   **Low risk**: no known indicators in the names or metadata.
-   **Medium risk**: for example an executable, installer, archive or disk image.
-   **High risk**: a script, shortcut, macro-enabled document, hidden runnable file or other strong warning.
-   **Critical risk**: a double extension, path traversal, absolute/UNC path, bidi override or symlink.

The shield appears in search results, the Add Torrent dialog, the torrent list and the Details window. Expanding a search result shows a summary line and one tagged line per file (`EXE`, `SCRIPT`, `ARCHIVE`, `DOUBLE EXT`, `PATH`, `SYMLINK`, `HIDDEN`, and so on). Details has a **Security** tab with the complete report.

Expanding a row obtains the file list in the cheapest way available. When the site publishes a `.torrent` button (Nyaa.si, BitSearch and SolidTorrents do), that file is downloaded and its info hash is checked against the magnet, so a mirror serving a different torrent is refused rather than shown as this row. Otherwise FTorrent asks the swarm from a throwaway session, keeping every tracker the magnet carried and adding a few public ones for sites that publish none, which is what makes The Pirate Bay's trackerless magnets work. Expanding more rows than can run at once queues them rather than losing the click; the row says **Reading the file list...** until it is its turn. When nobody answers, the message names what the trackers replied and whether the DHT came up, instead of blaming an empty swarm.

When the file list is known, content badges appear right after the shield, before the name, so the risk colour and the content type are read together. They are, in this order: compressed (`.zip`, `.rar`, `.7z`, `.tar`, `.gz`, `.xz`, `.cab` and friends), a green lock when the archive check found entries that ask for a password, disc image (`.iso`, `.dmg`, `.img`), video (`.mp4`, `.mkv`, `.avi`, `.mov` and other common containers) and native executable (`.exe`, `.com`, `.scr`, `.pif`, `.cpl`, `.appimage`, `.run`, `.elf`). The lock is the one badge that can never come from a name or from the torrent's file list: it appears only after **Check archive** reads the archive index and finds a RAR or ZIP entry whose own header says it needs a password, and the answer line says how many entries are protected and that their content cannot be inspected before downloading. Before the list is known, a title that itself ends in an archive, disc-image or native-executable extension shows that badge **dimmed**: the publisher wrote that name, so it is a hint and not a fact. The moment the real list arrives the hint gives way to what the files confirm, and a title alone never adds a badge after that. Video is never guessed from a title. `.dll`, `.sys`, `.jar`, `.class`, `.py`, `.sh` and other scripts or bytecode never get the executable badge, even when the risk analysis still treats them as runnable. If the Name column is too narrow, badges stop being added so the torrent name stays readable.

In **Add Torrent**, the panel analyzes the files that are currently checked. **Select only non-executables** unchecks executables, scripts, shortcuts and macro documents, but keeps archives and disk images because they are containers. If the checked selection is High or Critical, FTorrent asks for confirmation before accepting it. When you paste a magnet, the file list fills in as soon as the swarm delivers the metadata; until then the panel stays **Unknown**.

Every row of **Files to download** carries its own answer before you click anything: an executable is drawn in the maximum-risk red, and the row shows the same content icons as a search result (compressed package, encrypted lock, disc image, video, executable). The list is built from the torrent itself, so the answer is the same whether the `.torrent` came from **Browse**, was dropped on the window, arrived from a search result or was resolved from a magnet.

The analysis reads names and the metadata libtorrent already carries: size, hidden/executable/symlink flags and symlink targets. **No file contents are read for it, and no telemetry is sent.** Names are also matched against activation and cracking keywords (`kmspico`, `kmsauto`, `kms`, `activator`, `crack`, `keygen`, `serial`, `preactivated` and friends): on an executable, an archive or a disk image that is **High risk**, because that is the shape a bundled activator takes. The torrent title is analyzed too, so a `.rar` called “KMSPico 10.1.8 … Activator” is flagged even when the file names look ordinary. A keyword in a plain text file is only context.

A clean report means **no known indicators**, not that the file is safe: a name cannot prove what a program does. Treat the shield as a warning system, not a guarantee. The former post-download **Open in VirusTotal** and **Inspect Archive** actions remain retired.

### A protected download folder

The **Security** window can create a protected place for torrents. Press **Choose...** or type a path, then **Create and protect**: FTorrent creates the folder when it does not exist and denies execute permission to every file inside, using the same rule as quarantine and verifying it with the operating system. Tick **Use a protected download folder for every torrent** and Add Torrent will offer it as the save path from then on.

Only a new or empty folder is accepted. Sealing a folder that already holds your programs would stop them from running, and FTorrent will not touch them. Add Torrent still lets you type another folder for one download; that choice wins for that torrent only. Downloaded files stay in the protected folder: copy one somewhere else if you decide to run it. Nothing is run by FTorrent. If the folder loses its protection, Add Torrent does not use it: it uses the ordinary download path, says why, and the folder can be repaired from **Security** with **Create and protect**.

**Preferences** shows the same thing from the other side. The General tab prints what the operating system allows for the download path in the field as three separate answers (read, write, execute, each green or red), updates it as you type, and has a **Use protected folder** button that switches the field to the folder from Security. When the protected folder is on, Preferences opens on it; choosing another path there and pressing OK turns the protection off, and the note beside the field says so before you do.

It also reports whether the folder is excluded from antivirus scanning, without changing anything: on Windows it reads the Windows Defender exclusion list when the account is allowed to, and says so when it needs administrator access; on other systems it says the status is not available. An excluded download folder is a real gap in the first barrier, so it is shown in red.

The **BitTorrent** tab chooses the peer encryption policy: **Off** disables protocol encryption, **Prefer** (the default) encrypts when the peer supports it and falls back to plaintext, and **Require** refuses peers that cannot use protocol encryption. Changes apply the next time FTorrent starts. Protocol encryption protects peer connections from passive observers; it is not anonymity and does not hide your address from trackers or peers.

The **Connection** tab also configures a proxy for BitTorrent traffic: **None**, **SOCKS5**, **SOCKS5 with authentication**, **HTTP** or **HTTP with authentication**. Trackers, peers and web seeds use it, and destination hostnames are resolved by the proxy rather than locally; the proxy password is stored with Windows DPAPI or in a 0600 file on Linux, never in `settings.ini`. **Block all traffic outside the proxy (kill switch)** also turns off DHT, LSD, UPnP and NAT-PMP and leaves torrent traffic failing closed if the proxy cannot be reached. Changes apply the next time FTorrent starts. It is not an OS firewall: search, report and public-IP requests still use the system network, HTTP proxies cannot carry UDP trackers (use SOCKS5 for those), and the proxy hostname itself is looked up locally. Throwaway sessions for magnet file lists, archive checks and quarantine downloads follow the same proxy and kill switch.

The same tab can bind torrent traffic to one network interface. Choose a VPN adapter — or any other interface the operating system reports — and every session listens there and opens its outgoing connections through it: the download session, the magnet and archive probes and the quarantine download. **Any interface** is the default and means the system route. The status line under the choice says whether the interface is up, or that it is down or missing, in which case torrent traffic fails closed instead of using another route: no listening socket is opened anywhere else and connections do not fall back. A saved interface that is not present right now stays in the list marked "(not present)", so pressing OK cannot silently drop the binding, and a value edited by hand in `settings.ini` that is not a single interface identifier fails closed the same way. Changes apply the next time FTorrent starts. Like the proxy, it covers torrent traffic only: search, report and public-IP requests and the resolver's DNS lookups still use the system network, it is not an OS firewall, and when a proxy is configured libtorrent gives the proxy precedence on the listening side while the bound interface still carries outgoing connections.

The **Advanced** tab can enable an IP blocklist. Point it at a text file with one IPv4/IPv6 address or CIDR prefix per line, inclusive start–end ranges, an eMule `ipfilter.dat` or a PeerGuardian `.p2p` list; comment lines and inline `#` comments are ignored, zero-padded IPv4 octets are accepted, and the size, line length and range count are capped. Listed ranges are blocked for peers and trackers in the main session and in the throwaway magnet, archive and quarantine sessions. The status line shows how many ranges loaded or why the file was refused. If the box is ticked when FTorrent starts and the file cannot be read or contains no usable range, torrent traffic fails closed (all IPv4 and IPv6 addresses blocked) rather than silently running without the list. A blocklist only refuses the addresses it lists: it is not anonymity, does not hide your address from trackers or peers, and does not filter search, report or public-IP requests. Changes apply the next time FTorrent starts.

### Downloading a file into quarantine

In **Add Torrent**, select a file and press **Download to quarantine**. FTorrent fetches only the pieces that cover that file into a fresh folder under the system temporary directory, then seals the folder: files inside are denied execute permission (an ACE on Windows, `0700`/`0600` on Linux, inherited by the subfolders a torrent creates and verified against the operating system), so a payload you have not inspected cannot be started by accident. It computes the SHA-256 from those bytes, shows the digest and the folder, and asks VirusTotal and MalwareBazaar about that hash — hashes only, never the file. Right under the quarantine path the dialog prints the permissions the operating system reports for that folder (read, write, enter (folder), and whether files here can run), the same line Preferences shows, so the protected claim can be checked at a glance. The progress bar names the phase (waiting for peers, downloading, hashing, inspecting the archive) and its percentage; a download that receives nothing for 60 seconds stops and says so.

When the quarantined file is a RAR or ZIP, it is opened where it cannot run: up to eight entries are extracted into `<quarantine>/extracted`, each is hashed as it is written, and each digest is checked the same way. Those entries are the runnable ones plus any opaque data files beside them (for example an installer's `.bin` payload), which share the same cap; an archive with nothing runnable is not unpacked. A name like `../evil.exe` is stored as a plain file name inside the quarantine folder, never used as a path. A password-protected archive is reported as such: no password is guessed or asked for, and nothing inside it is hashed. The file is kept until you close the dialog, then the folder is deleted. Nothing is run, and no file is uploaded by this step.

**Upload to VirusTotal** sends the quarantined **file itself**, not only its hash, and asks for confirmation first; the **Upload each quarantined file automatically** checkbox is off by default and asks once when you tick it. Both need a stored VirusTotal key. Files over 32 MiB are uploaded through VirusTotal's upload-URL flow; anything over 650 MB is refused, because VirusTotal recommends submitting the files inside such a bundle instead. This is the only path in FTorrent that lets a file leave the machine.

### Reputation by hash

Click the shield to ask **VirusTotal** and **MalwareBazaar** about a file's SHA-256. Nothing is sent before that click, and only the hash travels: no file, no name, no torrent.

- If the torrent metadata carries the whole-file SHA-256 (BitTorrent v2), the answer appears in the search row, the Add Torrent panel or the Details **Security** tab.
- If it does not and the file is **already complete on your disk**, FTorrent computes its SHA-256 on this machine, says that it did so, and asks about that digest. Nothing is uploaded.
- If it does not and the file is not on disk, FTorrent says exactly `VT no disponible antes de descargar el archivo completo.` It will not download the file just to compute the hash.
- A record with no detections is reported as such, and is not a guarantee.

Both providers need a key, so open **Security** from the shield button in the toolbar (its icon is `security.png`) and paste two:

- **VirusTotal API key** — from your VirusTotal account, 64 characters.
- **MalwareBazaar Auth-Key** — from abuse.ch. MalwareBazaar answers HTTP 401 without it, so it cannot be asked anonymously.

Each is stored with Windows DPAPI, or in a file only your user can read on Linux; neither is ever written to `settings.ini`. The window also shows the full path of each key file, so you can find, back up or delete it yourself — select a path and press Ctrl+C to copy it. Pasting a key and pressing **Save key** stores it; **Remove key** is the only button that deletes one. If one is missing, that provider is skipped and the other is still asked; the dialog says which.

### Looking inside a RAR or ZIP

Under every expanded result, and in the **Security** tabs of **Details** and **Add Torrent**, the small print shows the whole-file **SHA-256** the torrent metadata carries and the file it belongs to, so you can check it yourself anywhere you like. When the metadata carries none, the line says so — *SHA-256: none in the torrent metadata, and the file is never downloaded just to compute one* — instead of leaving you to guess whether a hash was found. The line appears whether or not a provider was ever asked, because knowing which hash was used is not the same question as what VirusTotal or MalwareBazaar said about it.

Press **Check archive**: it is in **Add Torrent** next to the file list, on the **Security** tab of **Details**, and under the expanded file list of a search result. In **Add Torrent** the highlighted `.zip`/`.rar` is the one checked, even when its download checkbox is off; this is deliberate, because clicking a row to select it also toggles that checkbox. If the archive is **already downloaded**, Details reads the real file in place and lists its whole index. Otherwise FTorrent fetches only the first and the last piece of the archive, reads its index, and reports how many entries it lists and whether any of them can run. ZIP keeps its index at the end and RAR5 at both ends, so that is enough to see what is inside without downloading the archive. The check waits for peers too, so it can take a minute on a swarm that answers slowly; only those two pieces are ever requested, and the download stops the moment both are in hand. The answer is followed by the entries themselves, one line each with the path, the size and short tags such as `[EXE]` or `[ENCRYPTED]`: the search row shows the first eight and summarises the rest, **Add Torrent** and **Details** list them all. An archive is reported as password-protected not only when an entry carries the encryption flag: a data read that fails because the data is encrypted counts too, so a RAR whose headers look ordinary is still caught. A password-protected archive is never opened: FTorrent says so and shows nothing inside it. Only names and sizes are read — no file inside the archive is opened or decompressed. The pieces go to a temporary folder under the config directory and are deleted as soon as the list is read: nothing is written to your download folder. If the archive's index cannot be read, FTorrent says so instead of guessing.

## 🌐 Network monitor

The globe button in the toolbar opens two views of what FTorrent's engine is doing:

-   **Connections** — every peer link right now: torrent, address, port, whether FTorrent opened it (`out`) or the peer did (`in`), whether the link is encrypted, the client, the rates and how much of the torrent that peer has. The line above the list counts them.
-   **Events** — what the engine reported and acted on: peers banned, peer errors, invalid requests, torrent and file errors, tracker failures. It is cleared with **Clear events** and capped, so a long session cannot grow it without bound.

The list refreshes itself once a second while the window is open.

What this is **not**: it does not capture packets and cannot show what travels over a connection. It shows the connections and the engine's own decisions about them. A packet view would need a different mechanism (raw sockets or libpcap) and is not part of this build.

## ❓ Frequently Asked Questions

**Where are my files saved?**
By default in your system's download folder, unless you enabled the protected download folder in the **Security** window; in that case torrents are offered that folder instead. Add Torrent can still choose another folder for one download, and the normal path is changed in the Preferences.

**Why is my download not progressing?**
Make sure the torrent has "Seeds". Without seeds, there is no one sharing the complete file.

---
*FTorrent - Simple, Fast, Mythical.*
