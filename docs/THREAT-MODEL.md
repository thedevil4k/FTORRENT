# FTorrent threat model

This is what FTorrent tries to protect, from whom, and where the protection
stops. It is a working document: when a promise changes, this file changes with
it.

## Assets

- **The user's files and machine.** A downloaded file must never start on its
  own, and FTorrent must never write outside the folder the user chose.
- **Provider credentials.** The VirusTotal API key and the MalwareBazaar
  Auth-Key are the user's, not the application's.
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
  (8 files, 64 MiB each, 256 MiB total).
- **A protected download folder can be the default.** Only a new or empty
  folder is accepted, a populated one needs the marker written at seal time,
  and `Add Torrent` still lets one download choose another folder. The marker
  is checked with the OS before the folder is trusted again.
- **Path handling.** Torrent paths are never used as paths for extracted
  entries, and reading a downloaded file for hashing or archive listing
  requires a plain relative path inside the torrent (no absolute path, no
  symlink, no `..`).
- **Keys.** Stored with DPAPI on Windows or a 0600 file in a 0700 directory on
  Linux, outside `settings.ini`.
- **Providers.** Asked only after a click; a lookup sends only the SHA-256;
  the file itself is uploaded only from the explicit button or the opt-in
  checkbox, with confirmation and a 32 MiB cap.
- **Network input.** `HttpClient` refuses non-HTTPS URLs, caps the response at
  5 MiB, validates TLS, rejects header injection and does not follow redirects
  on provider calls. JSON parsing has a depth cap.
- **Wording.** A clean result says "no known indicators"; unknown stays
  unknown.
- **One instance, one config directory.** Settings and resume data live under
  `SystemUtils::getConfigDir()` (0700 on POSIX), saved atomically, with a
  per-directory instance lock.

## Known gaps and accepted risks

These are real today; the list is not an excuse, it is the backlog.

- **No sandbox.** libarchive, the JSON parser and the HTML parser run in the
  same process with full user rights. The extraction caps and the sealed folder
  reduce the impact of a hostile archive, but they do not contain a memory-safety
  bug in a parser. A separate, network-less helper process (Job Object or
  AppContainer on Windows, Landlock/seccomp or a user namespace on Linux) is the
  next step.
- **Name-based analysis is spoofable.** The shield reads metadata, not
  contents. `.bin` is no longer treated as an executable from its name, but a
  torrent's own executable flag still wins, and an opaque data file is reported
  as low risk rather than unknown. Neither proves what the file does.
- **No code signing or signed updates.** A user can be running an old build, and
  Windows cannot tell an official binary from a rebuilt one.
- **Dependencies are not locked.** CI installs whatever the runner's vcpkg
  provides; a manifest with a baseline is still missing.
- **No sanitizer or fuzzing gate.** ASan/UBSan/TSan and fuzz targets for the
  parsers are not part of CI.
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
- **Public IP lookup uses plain HTTP** to a third-party service when the user
  turns it on. It is opt-in and off by default, but it should move to HTTPS.
- **Trackers and discovery are on by default** (DHT, LSD, PEX, UPnP, NAT-PMP,
  and the trackers embedded in the torrent). A privacy-conscious user has to
  turn them off; there is no proxy or VPN binding yet.

## Non-goals

- Anonymity. FTorrent does not claim to hide the user from trackers or peers.
- A sandbox for arbitrary files the user chooses to run.
- Defending against a compromised operating system or an attacker who already
  has the user's account.
- Antivirus engine behaviour. FTorrent reports what it can read; it does not
  scan files itself.
