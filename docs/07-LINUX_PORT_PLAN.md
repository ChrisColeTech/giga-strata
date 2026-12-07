# 07 — Linux Port Plan

> Status: L0 done, L1 and L3 implemented (verified headless in CI), L2 implemented (CUDA build
> verified in CI, not yet on a GPU). Section 13 records what was built and what remains. Binding
> the same way `06` is: a phase is done only when its exit gate (section 10) passes. Written on
> 2026-12-07 on a Mac; Linux is verified by the `linux` CI job (ubuntu-22.04). Claims still
> unverified are marked **VERIFY**.
>
> Like `06`, this moves an item out of `00-REQUIREMENTS.md` section 6's deferred list
> ("macOS/Linux ports", `docs/00-REQUIREMENTS.md:149`).

## 0. Executive summary

- **Linux is closer to Windows than to macOS.** The GPU model is NVIDIA with discrete VRAM,
  `nvidia-smi`, `CUDA<n>` device names and `CUDA_VISIBLE_DEVICES`. Linux can reuse the Windows
  planner, probe and golden expectations unchanged. The macOS work supplies the rest: POSIX
  process launch, `rename(2)`, POSIX sockets, `PATH` lookup and separator-agnostic paths.
- **What breaks first is the `#else` branches.** The port wrote `#ifdef Q_OS_WIN … #else`, where
  `#else` means macOS. On Linux those branches either fail to compile (AppKit, Mach and
  `st_mtimespec`) or quietly do the macOS thing (the "Unified memory" label, `MTL` device
  names, `open -R`). Step one of L0 is to make every platform branch explicit (section 2).
- **Recommended v1 scope:** x86-64, NVIDIA only, Ubuntu 22.04+ class glibc. Ship an AppImage
  and a tarball, with a CUDA `llama-server` built from the `giga-strata` fork. Vulkan (AMD and
  Intel) is a later phase (L4).
- **Biggest risks.** (1) Shipping CUDA: either a very large static binary or bundled
  `libcublas*` with RPATH (section 7). (2) The tray: GNOME has none by default, and the
  close-to-tray path can strand the app with no window (section 4). (3) GCC `-Werror` will
  find warnings clang and MSVC did not.

## 1. Scope decisions (owner to confirm)

| # | Question | Recommendation |
|---|---|---|
| Q1 | GPU vendors in v1 | NVIDIA only. On a machine with no GPU, show the same "nvidia-smi was not found" message as Windows; whole-model RAM/SSD planning still works. |
| Q2 | Distro / glibc floor | glibc 2.35 (Ubuntu 22.04, Debian 12, Fedora 36+). Qt 6.8's own binaries set a floor near this (**VERIFY** against the Qt 6.8 supported-platforms page). |
| Q3 | Packaging | AppImage (one file, no root) plus `.tar.gz`. No `.deb` or Flatpak in v1. Flatpak's sandbox fights reading `/dev/nvidia*`, the model folders and spawning `nvidia-smi`. |
| Q4 | CUDA major version | CUDA 13, to match Windows (`llama-server-win64-cuda13`). Driver ≥ 580 required (**VERIFY**). Offer a CUDA 12.8 build only if users report old drivers. |
| Q5 | Architecture | x86-64 only. aarch64 (DGX Spark, Jetson) later. |
| Q6 | Process model | Same as Windows: close hides to the tray only while serving with "keep serving in tray" on, and only when a tray exists (section 4). |

## 2. Current state: what Linux hits today

Each item below falls through to the macOS branch on Linux (paths are on `main`):

| File | Problem on Linux | Fix |
|---|---|---|
| `src/app/system_info.cpp:11` | `#else` includes `macos/system_info_macos.h` and calls `SystemInfoMac::*`. AppKit is only linked `if(APPLE)`, so the link fails. | Add a `Q_OS_LINUX` branch: motion scale 1.0, mono "DejaVu Sans Mono" falling back to the system fixed font, system UI font, no-op title bar. |
| `src/app/system_info.cpp:60-77` | `gpuLabel` / `deviceName` `#else` return "Unified memory" / `MTL<n>`. The UI would tell NVIDIA users their GPUs are Metal. | `#if defined(Q_OS_MACOS)` for the mac values; everything else uses `GPU<n>` / `CUDA<n>`. |
| `src/core/gguf/local_model_source.cpp:45-51` | `st_mtimespec` is Darwin-only; glibc spells it `st_mtim`. Compile error. | `#ifdef Q_OS_DARWIN` → `st_mtimespec`, else `st_mtim`. The ns value feeds hot-cache keys, so keep full precision. |
| `src/core/hardware/ram_info.cpp:5-13, 63-84` | Mach `host_statistics64` and `sysctl hw.memsize`. Compile error. | Linux: parse `/proc/meminfo` `MemAvailable` / `MemTotal` (kB → bytes). This is what psutil's `available` reports, matching the Python reference. |
| `src/app/model_library.cpp:146-152` | Reveal runs `open -R`, which does not exist on Linux. | D-Bus `org.freedesktop.FileManager1.ShowItems` (Nautilus, Dolphin, Nemo), falling back to `xdg-open <parent dir>`. Keep the `ShellActions` injection so tests record the call. |
| `src/core/launch/server_exit.cpp:18,45,64` | Signal deaths and missing-library messages are `Q_OS_MACOS` only, so a Linux SIGSEGV reads as "exited with code 11". | Make the crash branch `Q_OS_UNIX`. Linux missing-library text is `error while loading shared libraries: libcublas.so.13`, with exit code 127. |
| `src/core/launch/server_env.cpp:57-58` | Vendor folders are joined into `PATH` with `;`. On Linux PATH does not find `.so` files at all. | Implemented as `ServerEnv::forHost` (section 13). `build()` stays the Python-exact Windows reference the goldens record; the app launches with `forHost`, which on Unix leaves PATH alone and puts vendor folders on `LD_LIBRARY_PATH` (`DYLD_LIBRARY_PATH` on mac), `:`-joined. |
| `src/core/launch/server_finder.cpp:17,37-58` | Searches for `llama-server.exe` under `llama.cpp-*nvidia-cuda*`. | **No change needed:** on review, `ServerFinder` is only used by the Python-reference tools (`tests/tools/launch_cli.cpp`, `test_server_finder`), not the app. The app runs the bundled server or the Settings override. |
| `src/main.cpp:104-115` | `isBundled` is mac-only, so an installed Linux app walks up from the binary looking for a project root and writes settings next to a read-only AppImage mount. | Linux is "bundled" when `$APPIMAGE` is set or the binary is not under a checkout (no `CMakeLists.txt` found by `findProjectRoot`). Use the XDG data root (section 6). |
| `src/app/tray_host.h:46-53` | Linux takes the Windows branch (correct). But nothing checks `QSystemTrayIcon::isSystemTrayAvailable()`, so on stock GNOME hiding to the tray leaves no way back except a second launch. | Gate `shouldHideOnClose` and `shouldHideOnMinimize` on tray availability. On a single-instance activation, always show the window. |
| `scripts/_env.sh`, `configure.sh`, `build.sh` | Hard-code `$QT_ROOT/<ver>/macos`, Homebrew, `CMAKE_OSX_*`, `macdeployqt` and `codesign`. | Branch on `uname -s` inside the same scripts, or add `_env_linux.sh` (section 3). |

Tests with mac-only expectations in `#else` (they will fail on Linux, not just skip):

| Test | Change |
|---|---|
| `tests/core/test_hardware_probe.cpp` `#else` (Apple GPU always present) | `#if defined(Q_OS_MACOS)`; Linux uses the Windows "nvidia-smi not found" cases. |
| `tests/app/test_model_library.cpp:112-117` (`open -R`) | A Linux expectation for the FileManager1/xdg-open call. |
| `tests/app/test_launch_controller.cpp:155` QSKIP for 0xC0000135 | `Q_OS_UNIX`, since 8-bit exit codes apply on Linux too. |
| `tests/golden/golden_test.cpp:29` `foldSeparators` | `Q_OS_UNIX`: Linux also has no `\` separator. |
| `tests/core/test_paths.cpp:13` | Check the `#else` branch's expectations are POSIX, not mac-specific. **VERIFY** |

**Rule going forward:** no bare `#else` after `Q_OS_WIN`. Write `#elif defined(Q_OS_MACOS)` /
`#elif defined(Q_OS_LINUX)` / `#else #error`, or use `Q_OS_UNIX` where the code really is POSIX
(launch argv, `rename`, sockets, `PATH`). Add a grep check to CI (`grep -n '^#else'` near
`Q_OS_WIN`) or just review for it.

## 3. Toolchain and the CI lane (L0)

**Local:** Ubuntu 24.04 (or 22.04), GCC 13 (or clang 18), CMake ≥ 3.27 and Ninja from apt or
the venv (as on Windows), and Qt 6.8.3 `linux_gcc_64` via
`aqt install-qt linux desktop 6.8.3 linux_gcc_64 -O ~/Qt`.

System packages Qt's xcb/Wayland plugins need (**VERIFY** the exact list on a clean image):

```
build-essential ninja-build libgl1-mesa-dev libxkbcommon-dev libxkbcommon-x11-0
libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-render-util0
libxcb-xinerama0 libxcb-shape0 libegl1 libfontconfig1 libdbus-1-3
```

**Compiler flags:** reuse the non-MSVC `giga_strata_warnings` (`-Wall -Wextra -Werror`). Expect
GCC-only hits (`-Wmaybe-uninitialized`, `-Wstringop-overflow`, `-Wclass-memaccess`). Fix them;
do not suppress them globally.

**Scripts:** in `_env.sh`, pick by `uname -s`:

| | Darwin | Linux |
|---|---|---|
| `QT_DIR` | `$QT_ROOT/$VER/macos` | `$QT_ROOT/$VER/gcc_64` |
| cmake/ninja | Homebrew, then PATH | venv, then PATH |
| configure extras | `CMAKE_OSX_ARCHITECTURES/DEPLOYMENT_TARGET` | none |
| deploy | `macdeployqt` + `codesign` | `linuxdeploy` + Qt plugin (L3); skipped in debug |
| app path | `bin/Giga Strata.app` | `bin/giga-strata` |

**CI lane** (`.github/workflows/ci.yml`, new `linux` job):

```yaml
  linux:
    runs-on: ubuntu-24.04
    timeout-minutes: 90
    env:
      GIGA_STRATA_JOBS: "4"
      QT_QPA_PLATFORM: offscreen
    steps:
      - uses: actions/checkout@v4
      - uses: actions/setup-python@v5
        with: { python-version: "3.12" }
      - name: System packages
        run: sudo apt-get update && sudo apt-get install -y <list above>
      - name: Tool venv
        run: |
          python3 -m venv .venv
          .venv/bin/python -m pip install -q cmake==4.4.4 ninja==1.13.2 aqtinstall==3.3.0
      - uses: actions/cache@v4
        with: { path: ~/Qt/6.8.3/gcc_64, key: qt-6.8.3-linux_gcc_64 }
      - run: scripts/setup.sh
      - run: scripts/run-tests.sh release
      - if: always()
        uses: actions/upload-artifact@v4
        with: { name: logs-linux, path: logs/ }
```

GitHub runners have no GPU. `nvidia-smi` is absent, so tests take the "no GPU" path, exactly
as Windows CI does today.

## 4. Platform services (L1)

| Service | Linux implementation | Notes |
|---|---|---|
| GPU probe | Unchanged `nvidia-smi` path (`hardware_probe.cpp` non-mac branch) | Same CSV and parser; `HiddenProcess` is a no-op. |
| RAM | `/proc/meminfo` | `MemAvailable` has existed since kernel 3.14. Planner and gauges use the same values (discrete VRAM, so no split as on mac). |
| File mtime ns | `st_mtim` | Section 2. |
| Free port, rename, PATH lookup, argv launch | Already POSIX (`free_port.cpp`, `usage_env.cpp`, `local_server_environment.cpp`, `server_process.cpp`) | Change the guards to `Q_OS_UNIX` where they are `#else`; no logic change. |
| Reveal in folder | FileManager1 D-Bus, then `xdg-open` on the parent | `QtDBus` is already part of Qt; link it only on Linux. |
| Open config file | `QDesktopServices::openUrl` (already portable) | Uses `xdg-open`. |
| Single instance | `QLocalServer` (Unix socket in `/tmp`), stale-socket `removeServer` already present (`single_instance.cpp:36`) | Raising the window from a second launch is restricted on Wayland (xdg-activation). Best effort: `raise()` + `requestActivate()`, plus a tray notification if that fails. |
| Tray | `QSystemTrayIcon` → StatusNotifierItem on KDE/XFCE; GNOME needs the AppIndicator extension | Gate hide-to-tray on `isSystemTrayAvailable()` (section 2). |
| Dark title bar | No-op | On Wayland the compositor draws decorations; Qt follows the desktop theme. |
| Reduced motion | 1.0, or `gsettings get org.gnome.desktop.interface enable-animations` | Optional; read once at startup like Windows. |
| Fonts | `QFontDatabase::systemFont(GeneralFont)`; mono "DejaVu Sans Mono" → `systemFont(FixedFont)` | `Theme.uiFamily` already comes from `SystemInfo` (mac port). |
| Case sensitivity | `path_key::of` lowercases; `ModelLibrary::removeFolder` compares case-insensitively | Keep lowercase keys (golden parity for the hot-cache and usage names). Make folder add/remove and shard de-duplication compare case-sensitively on Linux, so `/models/A` and `/models/a` are distinct. |

## 5. GPU and memory model

Unchanged from Windows: one row per NVIDIA GPU from `nvidia-smi`, device names `CUDA<n>`, and
`CUDA_DEVICE_ORDER=PCI_BUS_ID` + `CUDA_VISIBLE_DEVICES` so indices match `nvidia-smi`. The
golden plans recorded on Windows should reproduce byte-for-byte for hardware-dependent output.
Only path strings differ, and those are already folded by `GoldenScenario::localPath` and
`foldSeparators` (once that is `Q_OS_UNIX`).

**L4 (Vulkan/ROCm, deferred):** generalize the macOS idea of reading the server's own
`--list-devices`. It prints `Vulkan0: AMD Radeon RX 7900 XTX (24560 MiB, 24000 MiB free)`, which
gives device names and memory for any backend without vendor tools. The working-set cache from
`06` section 19 applies as-is. Device prefix becomes `Vulkan` (`gpuDevicePrefix`). Watch that
`--list-devices` is a one-shot reading, so live gauges would still need `nvidia-smi`, `rocm-smi`
or sysfs (`/sys/class/drm/card*/device/mem_info_vram_used` for amdgpu).

## 6. Paths and data locations

| Item | Checkout (dev) | Installed (AppImage/tarball) |
|---|---|---|
| Settings, models, `moe_usage` | project root (as today) | `$XDG_DATA_HOME/giga-strata` = `~/.local/share/giga-strata` (`QStandardPaths::GenericDataLocation`) |
| Run logs | `<root>/logs` | `$XDG_STATE_HOME/giga-strata/logs` (`~/.local/state/...`); Qt has no enum, so read the env var with that fallback |
| Model config dir | `APPDATA` is unset, so `paths.modelsDirectory()` (already the non-Windows path in `main.cpp`) | same |
| Bundled server | `<app dir>/server/llama-server` (already the non-Windows name in `main.cpp`) | inside the AppImage: `usr/bin/server/llama-server` |

## 7. The llama-server dependency (L2)

Build the `giga-strata` fork with CUDA. Two shapes; pick one after measuring (**VERIFY** sizes):

| | A. Static CUDA runtime | B. Bundled shared CUDA libs |
|---|---|---|
| CMake | `-DGGML_CUDA=ON -DGGML_STATIC=ON -DBUILD_SHARED_LIBS=OFF` (ggml links `cudart_static`, `cublas_static`, `cublasLt_static`) | `-DGGML_CUDA=ON -DBUILD_SHARED_LIBS=OFF`, then copy `libcudart.so.13`, `libcublas.so.13`, `libcublasLt.so.13` into `server/` with `RPATH=$ORIGIN` |
| Result | one binary, only `libcuda.so.1` (from the driver) + glibc/libstdc++ | binary + ~700 MB of `.so` |
| Pros | simplest staging; mirrors the mac "one self-contained binary" | standard; matches what LM Studio ships |
| Cons | very large binary, slow link, `cublasLt_static` licensing to re-check | RPATH must be correct; `ldd` check in the script |

Common flags: `-DGGML_NATIVE=OFF` (the lesson from `06` section 19) and
`-DCMAKE_CUDA_ARCHITECTURES="86-real;89-real;120-real;120-virtual"` (Ampere, Ada, Blackwell, plus
PTX for newer GPUs). Also `-DLLAMA_CURL=OFF -DLLAMA_OPENSSL=OFF`, and build on an old-glibc
image (`manylinux_2_28` with the CUDA toolkit, or `nvidia/cuda:13.x-devel-ubuntu22.04`) so the
binary runs on the Q2 floor.

Scripts and release:

- `scripts/build-server.sh` gains a Linux branch with the flags above. It fails if `ldd` shows
  anything outside glibc/libstdc++/libgcc/libm/libdl/libpthread/librt and `libcuda.so.1`
  (plus the bundled `.so` for shape B).
- `scripts/stage-server.sh` already handles extensionless binaries. Extend its sibling copy to
  include `*.so*` on Linux.
- Release: publish `llama-server-linux-x64-cuda13.tar.gz` under the same tag as the Windows zip,
  so `scripts/server-release.txt` stays one pin for both. This also closes the pin divergence
  noted in `06` section 19.
- **VERIFY** `--moe-hot` and expert-usage recording on Linux CUDA. They were written and
  measured on Windows CUDA (2x5090), so this should work, but the usage-file rename path on
  POSIX (`usage_env.cpp`) has only been exercised on mac.

## 8. Packaging and release (L3)

- **AppImage:** `linuxdeploy --appdir AppDir --plugin qt --executable bin/giga-strata
  --desktop-file packaging/giga-strata.desktop --icon-file assets/app-icon-256.png`, then copy
  `server/` into `AppDir/usr/bin/server/` and run `appimagetool`. Needs a `.desktop` file and a
  PNG icon (render `assets/app-icon.svg` at 256 px and commit it, as `scripts/make-icns.sh` does
  for the `.icns`).
  `QML_SOURCES_PATHS=src/ui/qml` so the Qt plugin finds the QML imports.
- **Tarball:** the same AppDir, tarred, with a `giga-strata` launcher script.
- **Release job:** `release.yml` gets a `linux` job (ubuntu-22.04 for the glibc floor) that runs
  setup, run-tests, downloads the Linux server asset by `server-release.txt`, packages, and
  uploads `Giga-Strata-<ver>-x86_64.AppImage` and `.tar.gz` to the same GitHub release. Add the
  missing macOS job at the same time (`06` section 19).
- No signing in v1. Optionally publish an AppImage `.zsync` for updates later.

## 9. Tests

- All 42 ctest targets must build and pass under `QT_QPA_PLATFORM=offscreen` (section 2's table
  lists the expectation changes).
- `golden_test` must pass unchanged. It is the proof that Linux plans equal Windows plans.
- Add `test_ram_info` coverage for `/proc/meminfo` parsing via an injectable path (a fixture
  file), so the parser is tested without depending on the CI machine's memory.
- Manual gate (real NVIDIA box): plan and serve one dense GGUF and one MoE GGUF with the bundled
  server, check that the gauges move, and serve with `--moe-hot` from a recorded usage file.

## 10. Phases and exit gates

| Phase | Work | Exit gate |
|---|---|---|
| **L0** | Explicit platform branches (section 2), Linux script branches, CI `linux` job | CI `linux` green: build with `-Werror`, 42/42 tests, golden unchanged; Windows and macOS jobs still green |
| **L1** | Platform services (section 4), XDG paths (section 6), tray gating | App runs on a GNOME and a KDE desktop (X11 and Wayland); reveal, open-config, single-instance and tray behave as specified; settings survive relaunch from an AppImage |
| **L2** | CUDA server build + release asset (section 7) | `ldd` clean; `--list-devices` shows `CUDA0..n`; dense + MoE + `--moe-hot` serve on a real NVIDIA machine |
| **L3** | AppImage + tarball + release job (section 8) | A release from `main` publishes Windows, macOS and Linux assets from one server pin; the AppImage runs on Ubuntu 22.04 and Fedora (current) |
| **L4** (optional) | Vulkan server + `--list-devices` probe (section 5) | AMD GPU plans and serves |

## 11. Risks and VERIFY list

1. Qt 6.8.3 `linux_gcc_64` glibc floor and the exact xcb package list (section 3).
2. Static-CUDA binary size and link time vs. shape B (section 7).
3. LM Studio Linux backend folder naming for `server_finder` (section 2).
4. Wayland focus stealing on second launch (section 4).
5. GCC `-Werror` fallout size (section 3). Budget a day.
6. Driver floor for CUDA 13 (Q4).
7. `--moe-hot` usage-file rotation under POSIX `rename` while the server holds the file open
   (on Linux, like mac, the rename succeeds and the server keeps writing the old inode). Confirm
   that the usage reader tolerates this.

## 12. Open questions

Q1 to Q6 in section 1. Until they are answered, L0 proceeds on the recommendations, since none
of them change L0.

## 13. Implementation status (2026-12-07, branch `macos-review-fixes`)

Implemented on a Mac and verified by the `linux` job in `.github/workflows/ci.yml`
(ubuntu-22.04, GCC 11, Qt 6.8.3 `linux_gcc_64`, offscreen). Windows and macOS stayed green in
the same runs.

| Phase | State | Evidence |
|---|---|---|
| **L0** | **Done.** Gate met | `linux` job: release build warning-free under `-Wall -Wextra -Werror`, 42/42 ctest including `golden_test` unchanged; `windows` and `macos` green |
| **L1** | Implemented; headless parts verified | Unit tests below. The desktop gate (GNOME/KDE, X11/Wayland, tray, reveal) still needs a real session: **VERIFY** |
| **L2** | Implemented; CUDA build verified in CI | On-demand `linux-cuda-server` job (Run workflow > `cuda_server`), run 47734164206: fork `eb3d1b2` built with CUDA 13.1 in ~50 min. `ldd` resolves `libcudart`/`libcublas`/`libcublasLt.so.13` from beside the binary (`$ORIGIN`), and `libcuda.so.1` is the only unresolved library (the driver, absent on the runner). Staged into `bin/server` and packaged into the AppImage (artifact `appimage-linux-cuda`). Note `libcublasLt` alone is 542 MB. Serving on a real NVIDIA GPU is not yet done: **VERIFY** |
| **L3** | AppImage + tarball implemented and smoke-started; release job not added | `linux` job packages `Giga_Strata-0.2.0-x86_64.AppImage` and runs it offscreen for 15 s (still running = healthy). It is uploaded as the `appimage-linux` artifact. |

**Changes made (section 2's table, as built):**

- Explicit platform branches everywhere `#else` meant macOS: `system_info.cpp` (Linux fonts,
  motion 1.0, no-op title bar; NVIDIA `GPU<n>`/`CUDA<n>` labels), `ram_info.cpp`
  (`/proc/meminfo`, parser `RamInfo::meminfoBytes` tested on every host),
  `local_model_source.cpp` (`st_mtim`).
- **Found during the port, not in the plan:** the `nvidia-smi` probe set `CREATE_NO_WINDOW`
  directly (Windows-only API); it now goes through `HiddenProcess`. Also, an AppImage mounts at
  a new `/tmp/.mount_*` path each launch, which would have defeated the single-instance lock, so
  the key now uses `$APPIMAGE` when set.
- `ServerExit`: signal deaths and missing shared libraries (glibc text, or exit 127 before
  loading) on all Unix. Tests: `missingSharedLibraryIsExplained`, `signalDeathIsACrash`.
- `ServerEnv::forHost` (app launches and flag scraping): Windows is `build()`; Unix leaves PATH
  alone and puts vendor folders on `LD_LIBRARY_PATH` / `DYLD_LIBRARY_PATH`. `build()` is still
  the Python-exact reference, so `t-vendor-cuda12` stays byte-identical.
  Test: `hostEnvironmentPutsVendorFoldersWhereTheLoaderLooks`.
- `TrayHost`: on Linux, hide-on-close/minimize require `QSystemTrayIcon::isSystemTrayAvailable()`.
  Test: `noTrayNeverHides`.
- `ModelLibrary`: reveal via `dbus-send … FileManager1.ShowItems`, falling back to opening the
  folder. Model folders compare case-sensitively on Linux. Tests: `rowActionsUseTheShell`,
  `revealFallsBackToTheFolder`, `folderCaseFollowsThePlatform`.
- `main.cpp`: Linux counts as installed under an AppImage or outside a checkout. Data goes to
  `~/.local/share/giga-strata` and logs to `$XDG_STATE_HOME` (default
  `~/.local/state/giga-strata/logs`).
- Scripts: `_env.sh` branches on `uname` (Qt `gcc_64`, cmake/ninja from the venv); `setup.sh`
  installs `linux_gcc_64`; `configure.sh` passes OSX flags on mac only; `build.sh` stages the
  server into `bin/server` on Linux; `stage-server.sh` copies `.so`/`.so.N` siblings;
  `start.sh` runs `bin/giga-strata`.
- `build-server.sh` (Linux): `GGML_CUDA=ON`, `GGML_NATIVE=OFF`, archs
  `86-real;89-real;120-real;120-virtual`. It copies `libcudart`/`libcublas`/`libcublasLt` beside
  the binary with RPATH `$ORIGIN` (shape B from section 7) and fails if `ldd` shows anything but
  glibc-family libraries, the driver (`libcuda`, `libnvidia-ml`) and those copies. CUDA builds
  also need NVML headers (`cuda-nvml-dev`), which the CI job found.
- `package-linux.sh`: linuxdeploy + Qt plugin, with xcb plus Wayland/offscreen platform plugins
  when present, `packaging/giga-strata.desktop` and `assets/app-icon-256.png`. Output is an
  AppImage and a `.tar.gz` of the same AppDir, and the script fails if the app still loads Qt
  from the build machine.

**Not done (next steps):**

1. Run the desktop gate for L1 on a real Linux desktop (section 10).
2. Serve dense, MoE and `--moe-hot` with the bundled CUDA server on an NVIDIA machine (L2 gate).
3. Publish `llama-server-linux-x64-cuda13.tar.gz` under the shared server pin, then add `linux`
   (and `macos`) jobs to `release.yml`. Not added yet: a release job would fail on `main` until
   that asset exists.
4. L4 (Vulkan) remains optional.

