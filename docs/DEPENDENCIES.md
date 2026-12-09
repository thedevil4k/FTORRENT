# Dependencies

FTorrent is C++20 and builds with CMake 3.15 or newer.

## Supported platforms

- **Windows** - the primary target (MSYS2/MinGW locally, MSVC + vcpkg in CI).
- **Linux** - supported (distribution packages, Flatpak).
- **macOS** - not supported. The sources contain the usual `__APPLE__`
  branches, but there is no Mac hardware to test on and no artifact is
  published.

## Required libraries

| Library | Used for | Floor | Known good (MSYS2, this machine) |
| :--- | :--- | :--- | :--- |
| libtorrent-rasterbar | the BitTorrent engine | **2.0** (enforced by CMake) | 2.1.2 |
| FLTK (+ images) | the interface | 1.3 or 1.4 | 1.4.4 |
| zlib, libpng, libjpeg-turbo | the assets and image handling | any current release | 1.3.2, 1.6.59, 3.2.0 |
| OpenSSL | TLS for HTTPS | any current release | 3.6.5 |
| libcurl | HTTPS on Linux and other POSIX systems | any current release | 8.23.0 |
| libarchive | optional: reading RAR/ZIP indexes in place | 3.4 for RAR5 | 3.8.10 |

On Windows, WinInet replaces libcurl. libarchive being absent is not an error:
the application builds and the archive reader reports that it is unavailable.

## Where the versions come from

- **Portable and local Windows builds:** MSYS2 (`C:/msys64/mingw64`). The
  versions above are the ones the current portable was built with.
- **Windows CI:** vcpkg, installing `fltk zlib libpng libjpeg-turbo libarchive`
  and `libtorrent[core]`. The `[core]` feature matters: without it libtorrent
  builds WebTorrent support and the installer needs `datachannel.dll`.
- **Linux CI and packages:** the distribution's packages (Ubuntu/Debian, Arch)
  or the Flatpak SDK.

## Pinning policy

The exact versions are recorded here and the libtorrent floor is enforced at
configure time, so an incompatible engine fails with a clear message rather
than a wall of compile errors.

The Windows CI dependency set is not locked to a vcpkg baseline yet. Doing that
means a `vcpkg.json` with a `builtin-baseline` **and** checking out that same
vcpkg commit in the workflow, so the baseline is guaranteed to exist; changing
only one of the two breaks the build. That change has to be validated by a CI
run, which is why it is not in this tree yet. Until then, a dependency bump is
a deliberate act: update this file when you move one.
