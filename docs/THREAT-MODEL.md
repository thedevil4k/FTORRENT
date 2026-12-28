# FTorrent threat model

This is what FTorrent tries to protect, from whom, and where the protection
stops. It is a working document: when a promise changes, this file changes with
it.

## Assets

- **The user's files and machine.** A downloaded file must never start on its
  own, and FTorrent must never write outside the folder the user chose.
- **Credentials.** The VirusTotal API key, the MalwareBazaar Auth-Key and an
  optional proxy password are the user's, not the application's.
- **Privacy.** Which torrents the user opens, which files are hashed or looked
  up, and the user's IP address.
- **Integrity of the answer.** A risk level or a reputation line must not be
  more confident than the evidence behind it.
- **Availability.** A hostile torrent, archive or page must not hang or exhaust
  the application.

## Adversaries and trust boundaries

| Adversary | What they control | Where FTorrent meets them |
| :--- | :--- | :--- |
| Malicious torrent author | File names, sizes, flags, symlink targets, piece layout | `SecurityAnalyzer`, `TorrentItem`, `TorrentFileList`, Add Torrent |
| Malicious archive | Archive headers, entry names, compressed sizes, password flags | `ArchiveInspector`, `ArchivePreflight`, `QuarantineArchive` (libarchive in-process) |
| Malicious search site | HTML, magnets, `.torrent` links | `SearchEngineParse`, `TorrentFileList`, `HttpClient` |
| Network attacker | Trackers, peers, HTTP responses | libtorrent, `HttpClient` (HTTPS only) |
| Local unprivileged user | Shared temp directories, files left behind | `Quarantine`, `NoExecute`, config permissions |
| Compromised dependency | Any library in the build | packaging, CI |
| The user's own mistake | Double-clicking the wrong file, choosing the wrong folder | protection folder, permissions display, confirmations |

Trust boundaries:

1. **The UI process.** Everything runs in it today: libtorrent, libarchive and
   the parsers. There is no sandbox between them and the rest of the program.
2. **The operating system's permission check.** The no-execute promise is
   verified by asking the OS, not by trusting the ACL that was written.
3. **The providers.** Remote text is untrusted; keys never go to a host the
   caller did not choose, and redirects are off for provider calls.
4. **The download folder.** The user chooses it; FTorrent may write there but
   must not run what it wrote.

Assumptions: the OS and the user's account are not already compromised. A
process running as the same user can undo any permission FTorrent sets, so
same-user attackers are outside what the no-execute rule can stop.

## What is defended today

- **No execution of downloads.** FTorrent never starts a downloaded file, an
  archive entry or an extracted payload.
- **Inspection happens where it cannot run.** `Quarantine` creates a random
  folder under the system temp directory and seals it with `NoExecute`; the
  rule is inherited by files and subfolders created later and is verified with
  the operating system (`GENERIC_EXECUTE` on Windows, `access(X_OK)` elsewhere).
  Archive entries are extracted under sanitised base names with caps
  (8 files, 64 MiB each, 256 MiB total) shared by runnable entries and the
  opaque data beside them; an archive with nothing runnable is not unpacked.
- **A protected download folder can be the default.** Only a new or empty
  folder is accepted, a populated one needs the marker written at seal time,
  and `Add Torrent` still lets one download choose another folder. The folder
  is trusted again only when that marker is present and every file inside is
  refused execution by the OS; a populated folder without the marker is
  refused even by the repair button unless the user confirms it explicitly.
  An optional `ElevatedSeal` helper can perform the seal with admin/root
  rights (SYSTEM-owned deny ACE and removal of the user's `WRITE_DAC` on
  Windows, a `noexec` mount via polkit on Linux), under the four process caps;
  the GUI itself remains unprivileged. This is still prevention against
  accidental execution and unprivileged tampering, not a sandbox against an
  administrator or root.
- **Path handling.** Torrent paths are never used as paths for extracted
  entries, and reading a downloaded file for hashing or archive listing
  requires a plain relative path inside the torrent (no absolute path, no
  symlink, no `..`).
- **Keys and passwords.** Provider keys and the optional proxy password are
  stored with DPAPI on Windows or a 0600 file in a 0700 directory on Linux,
  outside `settings.ini`.
- **Providers.** Asked only after a click on the shield, "Check hash only" or
  an explicit upload button; a quarantine download only computes the digest.
  A lookup sends only the SHA-256; the file itself is uploaded only from the
  explicit button or the opt-in checkbox (which starts off in every dialog),
  always with a confirmation naming the file. Files over 32 MiB go through VirusTotal's upload-URL flow, whose address is checked to be VirusTotal before the file is sent; anything over 650 MB is refused.
- **Network input.** `HttpClient` refuses non-HTTPS URLs, caps the response at
  5 MiB, validates TLS, rejects header injection and does not follow redirects
  on provider calls. JSON parsing has a depth cap.
- **Wording.** A clean result says "no known indicators"; unknown stays
  unknown.
- **One instance, one config directory.** Settings and resume data live under
  `SystemUtils::getConfigDir()` (0700 on POSIX), saved atomically, with a
  per-directory instance lock.
- **Peer protocol encryption is selectable.** Preferences offers Off, Prefer
  (the default: try encryption, accept plaintext) and Require (refuse
  unencrypted peers in both directions). It raises the cost of passive traffic
  inspection but is not anonymity and does not hide the user's address from
  trackers or peers.
- **Torrent traffic can go through a proxy, with a kill switch.** Preferences
  offers SOCKS5 or HTTP, with optional authentication, for tracker, peer and
  web-seed traffic, resolving destination hostnames through the proxy when
  supported. Libtorrent does not fall back to a direct connection while a proxy
  is selected; the kill switch additionally turns off DHT, LSD, UPnP and
  NAT-PMP. The main session and every throwaway probe or quarantine download
  apply the same rule. It is not a VPN or an OS firewall: search, provider API
  and public-IP HTTP requests still use the system network, an HTTP proxy cannot
  carry UDP trackers, the proxy hostname is resolved locally, and changes apply
  on restart. The network-interface binding below is a separate control.
- **Torrent traffic can be bound to one network interface.** Preferences lists
  what the operating system reports (a VPN adapter, a physical adapter, a Linux
  device such as `wg0`) and binds every session to it: the main download session
  listens there, and the magnet and archive probes and the quarantine download
  use the same device for listening and for outgoing connections.
  `NetworkBinding` accepts only a single identifier and fails closed when the
  stored value cannot be used - no listening socket, and outgoing connections
  aimed at a device that cannot exist - so a hand-edited `settings.ini` never
  silently means "any interface". A bound interface that is missing or down has
  the same effect: a VPN that drops leaves torrent traffic with no route to fall
  back to. Like the proxy, it covers torrent traffic only: search, provider API
  and public-IP HTTP requests and the resolver's DNS lookups still use the
  system network, and it is not an OS firewall. When a proxy is configured,
  libtorrent gives the proxy precedence on the listening side while outgoing
  connections still use the bound interface. Changes apply on restart.
- **Listed peers and trackers can be blocked.** Preferences' Advanced tab
  accepts a user-provided blocklist in CIDR/single-address, range, eMule
  `ipfilter.dat` or PeerGuardian `.p2p` form. `IpBlocklist` parses it under
  fixed file, line and rule caps, shares a cached immutable filter and installs
  it for peers and trackers on the main session and every throwaway session. If
  an enabled list cannot be read when a session starts, all IPv4 and IPv6
  addresses are blocked (fail closed). A blocklist only refuses the addresses
  it lists: it is not anonymity, does not hide the user's address from trackers
  or peers, and does not cover search, provider API or public-IP HTTP requests;
  changes apply on restart.

## Known gaps and accepted risks

These are real today; the list is not an excuse, it is the backlog.

- **No sandbox for most parsers.** libarchive is now the exception: a
  quarantined archive is read by a helper process (`ArchiveSandbox`) with a
  marker that forbids a second helper, an address-space limit, a wall-clock
  timeout and a one-process limit, plus a network namespace on Linux where the
  kernel allows it. A memory-safety bug there costs a report, not the window.
  The JSON parser and the HTML parser still run in the application process with
  full user rights, and the extraction caps and the sealed folder remain the
  only containment around them. Applying the same helper to those parsers, and
  hardening the helper with an AppContainer or seccomp filter, is the next step.
- **Name-based analysis is spoofable.** The shield reads metadata, not
  contents. Opaque data (`.bin`, `.dat`, `.pak`, `.sav`, `.rom`) stays Unknown
  and a torrent's executable flag cannot turn it into an executable, but a
  name cannot prove what any file does.
- **No code signing or signed updates.** A user can be running an old build, and
  Windows cannot tell an official binary from a rebuilt one.
- **Linux system dependencies are not locked.** The Windows vcpkg manifest is
  pinned by baseline, but Linux builds use the distribution's FLTK and
  libtorrent versions.
- **TSan is not in CI.** ASan/UBSan and the parser fuzz harnesses run in CI;
  TSan stays local because third-party crypto and libtorrent teardown dominate
  its reports.
- **Antivirus exclusion is best effort.** Reading Windows Defender's exclusion
  list needs administrator access; the window says so instead of guessing.
  Third-party products are not queried at all.
- **The no-execute rule is not a sandbox.** It prevents an accidental start; it
  does not stop a process that reads the bytes and runs them elsewhere, and a
  same-user process can change the permissions.
- **Password-protected archives are not inspected.** Their contents are not
  listed or hashed, by design: no password is asked for or guessed.
- **Heuristic archive support.** Only ZIP and RAR indexes are read before
  download; other formats are checked after the file is on disk when libarchive
  can read them.
- **Public IP lookup contacts a third party.** When the user turns it on,
  FTorrent asks `ipinfo.io` over HTTPS for the public address, which reveals the
  user's address to that service. It is opt-in and off by default.
- **Trackers and discovery are on by default and there is no OS-level kill
  switch.** DHT, LSD, PEX, UPnP, NAT-PMP and the trackers embedded in the
  torrent are enabled by default; peer encryption defaults to Prefer and the
  proxy, network-interface binding and IP blocklist are off. The Connection
  tab's proxy, kill switch and interface binding and the Advanced tab's
  blocklist cover torrent traffic and its throwaway sessions, but not
  search/provider HTTP requests, and they are not a VPN or a firewall. A
  privacy-conscious user has to configure those explicitly.

## Non-goals

- Anonymity. FTorrent does not claim to hide the user from trackers or peers.
- A sandbox for arbitrary files the user chooses to run.
- Defending against a compromised operating system or an attacker who already
  has the user's account.
- Antivirus engine behaviour. FTorrent reports what it can read; it does not
  scan files itself.
