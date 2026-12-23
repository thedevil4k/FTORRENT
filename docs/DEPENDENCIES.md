# Dependencies

FTorrent is C++20 and builds with CMake 3.15 or newer (3.21 or newer on
Windows, where `RUNTIME_DEPENDENCIES` packages the DLLs).

## Supported platforms

- **Windows** - the primary target (MSYS2/MinGW locally, MSVC + vcpkg in CI).
- **Linux** - supported (distribution packages).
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
- **Windows CI:** vcpkg in manifest mode. `vcpkg.json` at the repository root
  pins `builtin-baseline` to `cdf9806d2285c3a1894247ee2f53172f75f315e8` and
  declares `fltk`, `libarchive`, `libjpeg-turbo`, `libpng`, `zlib`, `libtorrent`
  with `default-features: false` (no WebTorrent), and `fltk` as a host
  dependency for `fluid` when cross-building ARM64. The workflow checks out the
  same vcpkg commit.
- **Linux CI and packages:** the distribution's packages (Ubuntu/Debian, Arch).

## Pinning policy

The exact versions are recorded here and the libtorrent floor is enforced at
configure time, so an incompatible engine fails with a clear message rather
than a wall of compile errors.

The Windows dependency set is locked to a vcpkg baseline: `vcpkg.json` names
the baseline and the two Windows jobs check out that same commit before
bootstrapping, so the baseline is guaranteed to exist. Bumping a dependency
means changing the baseline in `vcpkg.json`, the two `ref:` values in the
workflow, and this file, then letting CI build it. MSYS2 (the portable build)
still follows the local package versions listed above.
