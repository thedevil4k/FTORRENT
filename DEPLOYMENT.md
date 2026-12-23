# 📦 FTorrent Deployment Guide

This guide provides instructions for building FTorrent as a distributable package for Windows and Linux. macOS is not a supported target: there is no Mac hardware to test it on, so no artifact is published for it.

## 🚀 Unified Deployment Strategy

FTorrent uses **CMake** and **CPack** to generate native installers automatically.

### Prerequisites (All Platforms)
- **CMake 3.15+** (**3.21+ on Windows**, where `RUNTIME_DEPENDENCIES` packages the DLLs)
- **vcpkg** (Cross-platform package manager)
- **Compiler** (MSVC on Windows, GCC/Clang on Linux)

---

## 🪟 Windows Deployment

### 1. Build Architectures (x64 & ARM64)

Open a terminal (PowerShell or CMD) and run:

**For 64-bit (x64):**
```powershell
mkdir build64
cd build64
cmake .. -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows
cmake --build . --config Release
```

**For ARM64:**
```powershell
mkdir build_arm64
cd build_arm64
cmake .. -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=arm64-windows
cmake --build . --config Release
```

### 2. Generate Installer (EXE)
FTorrent uses **NSIS** to create professional installers.

From the `build` directory:
```powershell
cpack -C Release
```
This will generate (the number is `project(FTorrent VERSION ...)`, 0.6.0 today):
- `FTorrent-<version>-win64.exe` (Installer)
- `FTorrent-<version>-win64.zip` (Portable version)

---

## 🐧 Linux Deployment

FTorrent supports `.deb` (Debian/Ubuntu) and `.rpm` (Fedora/RedHat) packages.

### 1. Install Dependencies
You can use the helper script:
```bash
./scripts/linux/setup/setup-linux.sh
```

### 2. Build and Package
You can use the automated scripts:

**Debian/Ubuntu:**
```bash
./scripts/linux/installers/create-linux-deb.sh
```

**Fedora/RedHat:**
```bash
./scripts/linux/installers/create-linux-rpm.sh
```

Or manually:
```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build .
cpack
```

This will generate (version from `CMakeLists.txt`, as above):
- `FTorrent-<version>-Linux.deb`
- `FTorrent-<version>-Linux.rpm`
- `FTorrent-<version>-Linux.tar.gz`

### 3. Flatpak (parked)
Flathub declined the app, so the Flatpak is not a release artifact and CI no
longer builds it. The manifest (`io.github.thedevil4k.FTorrent.json`) and the
scripts stay in the tree for a future submission or a self-hosted bundle; the
job can be turned back on in `.github/workflows/build.yml`. For a local check:

```bash
bash ./scripts/flatpak/build-flatpak.sh
bash ./scripts/flatpak/test-flatpak.sh
```

---

## 🍎 macOS

Not supported. The sources keep the usual `__APPLE__` branches, but there is no
Mac to test on and no artifact is published. A volunteer with a Mac can try the
CMake DragNDrop packaging, but it is not a supported build.

---

## 🛡️ Distribution Security

### Code Signing
- **Windows**: Use `signtool.exe` with a certificate to avoid "SmartScreen" warnings.

### What the 0.6.0 binaries promise about data
These are worth checking before a release, because a regression here is silent:

- Security analysis runs before the download: metadata first, and provider lookups only when a user clicks a shield.
- No file, name or torrent is uploaded unless the user presses **Upload to VirusTotal** (or opts into automatic upload) and confirms. Hash lookups send only a SHA-256; the opt-in upload of a quarantined file is the one exception.
- API keys never reach `settings.ini`: Windows DPAPI, or a 0600 file under the config directory on Linux.
- Archive preflight pieces go to a temporary directory under the config folder and are deleted when the read ends. Nothing is written to the download folder.
- The network monitor records engine events only; there is no packet capture in this build.

## ✅ Release checklist

1. Bump `project(FTorrent VERSION ...)` in `CMakeLists.txt`. That number becomes the user agents through `src/Version.h`; nothing else needs editing. `security_events` fails if the definition did not reach the source.
2. `ctest --test-dir build --output-on-failure -LE network` must be green. That excludes every suite labelled `network`: `flows`, `filelist_network`, `archive_preflight_network`, `torrent_file_hash` and the manual `virustotal_live`.
3. Check the packaged binary shows the right version: Preferences ▸ Advanced shows the tracker user agent, and it should read `FTORRENT <version>`.
4. Update "What changed recently" in `README.md` and the version line in the docs that quote it.

## 📊 Summary of Packages

| Platform | Format | Technology | Result |
|----------|--------|------------|--------|
| **Windows** | .exe | NSIS | Professional Installer |
| **Windows** | .zip | Portable | No installation required |
| **Debian/Ubuntu** | .deb | dpkg | Native Linux Package |
| **Fedora/SUSE** | .rpm | rpmbuild | Native Linux Package |
| **macOS** | - | - | Not supported |
| **Universal Linux** | Flatpak | Flatpak | Parked (Flathub declined) |

---

## 🔧 Automation (CI/CD)

For automated builds, use **GitHub Actions**. The workflow is `.github/workflows/build.yml`.
