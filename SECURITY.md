# Security policy

FTorrent downloads and inspects files it did not write, so a report about a
torrent, an archive or a search result being able to do more than it should is
welcome.

## Supported versions

Fixes go to the latest release on `main`. The `experimental` branch is where the
security work lands first and may be ahead of the release; a problem found there
is still worth reporting.

## Reporting a vulnerability

**Do not open a public issue.**

Use GitHub's private vulnerability reporting on this repository (Security tab ->
Report a vulnerability). If that is not available, contact the maintainer
through the address in the project metadata instead of posting details in
public.

Please include:

- the FTorrent version or commit, and the operating system;
- what you expected and what happened;
- the smallest reproduction you have (a torrent, archive or page, or the steps
  that build it);
- the impact you think it has.

Never include a provider API key, an Auth-Key or a personal path in a report.
Keys are stored outside `settings.ini`; a leaked one should be removed and
reissued, not pasted into an issue.

There is no bug bounty. Reports are answered on a best-effort basis, and you can
ask to be credited or to stay anonymous.

## Scope

In scope: the FTorrent code in this repository, the way it handles untrusted
torrent metadata, archives, search results, paths and stored keys, and the
permissions of the folders it creates.

Out of scope: vulnerabilities in libtorrent, FLTK, libarchive, OpenSSL, zlib or
the operating system (report them upstream, though a note here is useful if
FTorrent is exposed to them), and anything that requires an already compromised
user account. A file that runs because the user copied it out of the protected
folder and double-clicked it is not a bypass of the rule: the folder is
prevention against accident, not a sandbox.

## What FTorrent promises

The threat model in [docs/THREAT-MODEL.md](docs/THREAT-MODEL.md) lists the
assets, the adversaries and the known gaps. The short version:

- it never executes a downloaded file;
- a provider is asked only after a click, and only its hash is sent by a lookup;
- the file itself leaves the machine only through the explicit upload;
- files downloaded for inspection are written where they cannot run, and the
  rule is verified with the operating system;
- a clean result is "no known indicators", never "safe".
