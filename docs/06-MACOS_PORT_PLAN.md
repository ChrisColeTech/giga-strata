# 06 — macOS Port Plan

> Status: draft for review. This document is binding the same way `01` is: a work item is
> done only when its phase exit gate in section 12 passes. It was written by reading the
> `macos` branch of the repository (commit `fca215a`) and the owner's Mac, not by building
> it — every unverified claim is marked **VERIFY** or listed in section 14.
>
> This port contradicts `00-REQUIREMENTS.md` in several places (section 1); those
> contradictions are called out explicitly rather than silently resolved.

## 0. Executive summary

- **What already works unmodified.** The engine (`src/core`) is QtCore-only (`00` NFR-3) and
  the golden-tested planner math, GGUF reader, MoE/knapsack, tuning tables and command
  assembly are portable. The QML/Controls UI and every `src/app` controller are
  portable in principle; the Windows-specific parts are a small, enumerable set of call
  sites (section 4).
- **What must change.** Build system platform splits (section 3), ~10 Windows API call
  sites (section 4), the whole hardware/GPU model (section 5, the biggest design
  question), data locations (`%APPDATA%` / project-root walking) (section 6), the process
  launch model (`setNativeArguments` → `setArguments`) (section 8), the `.bat` scripts
  and packaging (section 9), and parts of the test harness (section 10). A full
  file-by-file table is in section 13.
- **llama-server recommendation (the owner's question).** For the first bring-up, point
  **Settings > Server > Use a different llama-server** at a Homebrew `llama-server`
  (`/opt/homebrew/bin/llama-server`) or the already-present LM Studio build
  (`/Users/chris/.lmstudio/extensions/backends/llama.cpp-mac-arm64-apple-metal-advsimd-2.86.1/llama-server`).
  Build the owner's fork for arm64/Metal only if per-expert `--moe-hot` placement is
  wanted; that build path does not exist in this checkout today and `--moe-hot` has no
  evidence of a Metal implementation (section 7).
- **Biggest risk.** Apple Silicon is a **unified-memory** machine with no NVIDIA GPU and no
  `nvidia-smi`. The tier planner, `gpu_headroom`, `MonitorController` and every GPU gauge
  assume a discrete VRAM pool (`src/core/hardware/*`, `src/core/plan/*`,
  `src/ui/qml/panels/StatusVram.qml:9`). Section 5 proposes one synthetic "Apple GPU"
  tier over the Metal working set and keeps the plan math valid, but it is a design
  decision the maintainers must ratify (**OPEN QUESTION 5**).

Environment this plan was written against (verified with `sw_vers`, `uname -m`,
`brew --version`, `cmake --version`, `clang --version`):

| Fact | Value |
|---|---|
| OS | macOS 27.2.1 (build 26B131) |
| CPU | Apple M2 Ultra, arm64; `hw.memsize` = 68719476736 (64 GiB) |
| Homebrew | 7.0.19 at `/opt/homebrew` |
| CMake / Ninja | 4.1.2 / 1.13.2 |
| Apple clang | 21.0.0 (target `arm64-apple-darwin27.2.0`) |
| Python | `/usr/bin/python3` 3.9.6; `python3` on PATH is 3.15.2 |
| Qt | **not installed** (`/opt/homebrew/opt/qt` empty; `macdeployqt` and `qmake` not found) |
| `aqt` | not installed (no `aqt` module) |
| LM Studio server | present and working (section 7) |

Target machines run macOS 26; the build machine runs macOS 27.2. Deployment target and
`LSMinimumSystemVersion` must therefore be ≤ 26.0 (section 2).

## 1. Where this contradicts the existing docs (what must change)

| Existing text | Conflict | Required change |
|---|---|---|
| `00` NFR-1: "Windows 10/11 x64 only for v1" (`docs/00-REQUIREMENTS.md:133`) | Blocks any macOS cost | Restate as "Windows 10/11 x64 **and macOS arm64** for v2", or split NFR-1 into per-platform build requirements. OPEN QUESTION 1. |
| `00` section 6: "macOS/Linux ports … out of scope" (`docs/00-REQUIREMENTS.md:149`) | The port is this document | Move "macOS arm64 port" from the deferred backlog into scope; leave Linux deferred. |
| `00` section 2: "Single power user on their own Windows machine with one or more NVIDIA GPUs" (`docs/00-REQUIREMENTS.md:29`) | Assumes NVIDIA + Windows | Reword to "a Windows machine with NVIDIA GPUs, or an Apple Silicon Mac with unified memory". |
| `00` FR-1.4: "per-GPU free VRAM (nvidia-smi)" (`docs/00-REQUIREMENTS.md:46`) | nvidia-smi does not exist on macOS | Add the macOS sampling path (section 5). |
| `00` FR-1.9: "vendor DLL path", `CUDA_VISIBLE_DEVICES` (`docs/00-REQUIREMENTS.md:56`) | Windows DLL/PATH model | macOS has no DLL search; the equivalent is `@rpath`/`DYLD_*`, and `CUDA_*` is meaningless (section 7). |
| `00` NFR-6 + `02` section 1 (golden parity) | Golden fixtures are Windows-path-shaped (section 10) | Decide whether goldens stay Windows-CI-authoritative or are ported (OPEN QUESTION 6). |
| `01` R32: MSVC flags `/W4 /WX …` (`docs/01-ARCHITECTURE_AND_STYLE_GUIDE.md:294`) | MSVC-only | Add the Clang equivalent `-Wall -Wextra -Werror` (section 3). |
| `01` section 3 / `03` section 5: `C:\Qt`, `windeployqt`, `giga-strata.exe` (`docs/03-BUILD_ENVIRONMENT_GUIDE.md:84`) | Windows-only tooling | Add `aqt` mac install, `macdeployqt`, `.app` bundle (section 9). |
| `01` section 6.3 T1 / `Theme.qml:47`: `Segoe UI`; `system_info.cpp:24` Cascadia/Consolas | Windows fonts | Use the macOS system font and `SF Mono`/`Menlo` (section 4). |
| `04` section 6: source is `third_party\llama.cpp-upstream`, built by `scripts\build-server.bat` (`docs/04-UI-DESIGN.md:147-157`) | `build-server.bat` is **not in this checkout** (see section 7) and the build is CUDA/sm_120 | Document the macOS server path and fix the stale doc reference. |
| `05` section 2: configs in `%APPDATA%\giga-strata\models` (`docs/05-APP-CONTRACTS.md:48`) | Windows location | Use `~/Library/Application Support/giga-strata/models` (section 6). |
| `01` R25: presets in `%APPDATA%\giga-strata` (`docs/01-ARCHITECTURE_AND_STYLE_GUIDE.md:275`) | Windows location | Same data root as above. |
| `README.md:43` "Windows 10 / 11" badge and install table | Windows-only product claim | Add a macOS row once shippable. |

Also note: `01` R35 references a repo-root `.clang-format`, but the file is **absent**
(`ls .clang-format` → "No such file or directory"). That is a pre-existing gap, not a port
blocker, but the macOS work should not be the first commit to need it.

## 2. Toolchain and environment

### 2.1 What to install

| Tool | Version | Where | Notes |
|---|---|---|---|
| Xcode Command Line Tools | latest for macOS 27 | `xcode-select --install` | `clang --version` already reports Apple clang 21.0.0. Full Xcode is present (`/Applications/Xcode.app`), so the CLT are satisfied. |
| CMake | 4.1.2 (already present) | Homebrew `/opt/homebrew/bin/cmake` | Reuse the installed one; the Windows plan's pip `cmake` fallback (`.venv/.../data/bin/cmake`) is a Windows artifact (`03` section 7 item 1) and does not apply. |
| Ninja | 1.13.2 (already present) | Homebrew `/opt/homebrew/bin/ninja` | |
| Qt | 6.8.3, `clang_64` | `~/Qt/6.8.3/macos` via `aqt` | See 2.2. |
| Python | 3.9.6 (`/usr/bin/python3`) | system | Tooling only (NFR-2): `aqt`, fixture helpers. |
| llama-server | LM Studio build present, or Homebrew `llama.cpp` | see section 7 | |

### 2.2 Qt install: `aqt` vs Homebrew vs the online installer

| Option | Command | Pros | Cons |
|---|---|---|---|
| **`aqt` (recommended)** | `python3 -m venv .venv && .venv/bin/pip install aqtinstall==3.3.0 && .venv/bin/python -m aqt install-qt mac desktop 6.8.3 clang_64 -O ~/Qt` | Pins the **exact version the Windows build uses** (`03` section 1: Qt 6.8.3), reproducible in CI, ships `macdeployqt`, no Qt account | Downloads ~1 GB |
| Homebrew `qt` | `brew install qt` | Simple, `/opt/homebrew/opt/qt` | Moving target (unpinned patch), keg-only, module set can differ from the Windows install, not version-matched to 6.8.3 |
| Qt online installer | GUI / `qt.io` account | Same official binaries | Requires an account, manual, poor for agents/CI |

**Recommendation: `aqt` 6.8.3 `clang_64` into `~/Qt`, mirroring `scripts/setup.bat` and
`docs/03` section 1.** `clang_64` is Qt's universal (arm64 + x86_64) macOS package;
building the app arm64-only still works against universal Qt (section 2.3). The `setup.sh`
script in section 9 wraps this.

`aqt` correctness to verify: `python -m aqt install-qt mac desktop 6.8.3 clang_64` and
that `~/Qt/6.8.3/macos/lib/cmake/Qt6/Qt6Config.cmake` exists — that path is the mac analog
of the `setup.bat` idempotency check (`scripts/setup.bat:8`).

### 2.3 Deployment target and architecture

- **Architecture: arm64 only** for v1 mac. Set `CMAKE_OSX_ARCHITECTURES=arm64`. The M2
  Ultra is arm64; the owner's other Macs are Apple Silicon. Universal is possible later
  (`arm64;x86_64`) but doubles build time and has no known x86 target.
- **Deployment target: `CMAKE_OSX_DEPLOYMENT_TARGET=14.0`.** Rationale: target machines run
  macOS 26, so any value ≤ 26.0 works; 14.0 (Sonoma) is comfortably below Qt 6.8's own
  floor and leaves headroom. CMake feeds this into the bundle's `LSMinimumSystemVersion`
  (section 9). Do **not** leave it unset: a build on macOS 27 would otherwise stamp the
  current SDK as the minimum and refuse to launch on macOS 26.
- **VERIFY:** Qt 6.8.3's official macOS support matrix. Qt 6.8 was released in 2024 and
  macOS 26/27 post-date it; a 6.8.x patch may be needed, or Qt 6.9/6.10 (OPEN QUESTION 2).
  This is the single most likely "cannot get past M0" issue.

## 3. CMake platform splits

Every MSVC/Windows-ism and its replacement. Line references are to the current files.

### 3.1 `CMakeLists.txt`

`CMakeLists.txt:20-24` hardcodes MSVC flags and `NOMINMAX`/`WIN32_LEAN_AND_MEAN`:

```cmake
function(giga_strata_warnings target)
    target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8 /external:anglebrackets /external:W0)
    target_compile_definitions(${target} PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_NARROWING_CONVERSIONS_IN_CONNECT
                                                 NOMINMAX WIN32_LEAN_AND_MEAN)
endfunction()
```

Replace with a platform split (keep the function name so every caller is unchanged):

```cmake
if(MSVC)
    function(giga_strata_warnings target)
        target_compile_options(${target} PRIVATE /W4 /WX /permissive- /utf-8 /external:anglebrackets /external:W0)
        target_compile_definitions(${target} PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_NARROWING_CONVERSIONS_IN_CONNECT
                                                     NOMINMAX WIN32_LEAN_AND_MEAN)
    endfunction()
else()
    # Apple clang / GCC. -Werror mirrors R32; Qt's include dirs are imported as SYSTEM
    # (the analog of /external:W0), so Qt headers stay silent.
    function(giga_strata_warnings target)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        target_compile_definitions(${target} PRIVATE QT_NO_CAST_FROM_ASCII QT_NO_NARROWING_CONVERSIONS_IN_CONNECT)
    endfunction()
endif()
```

Mapping table:

| Windows flag/define | macOS/clang equivalent | Notes |
|---|---|---|
| `/W4` | `-Wall -Wextra` | Clang's warning set; good enough for R32 |
| `/WX` | `-Werror` | |
| `/permissive-` | (none) | MSVC conformance flag, no clang analog |
| `/utf-8` | (none) | Clang assumes UTF-8 sources |
| `/external:anglebrackets /external:W0` | SYSTEM include dirs (`-isystem`) | Qt6 imported targets already mark their includes SYSTEM |
| `NOMINMAX`, `WIN32_LEAN_AND_MEAN` | drop | Only meaningful with `<windows.h>` |

**Warning-set risk (reviewer note).** `/W4 /WX` passing on MSVC does **not** guarantee
`-Wall -Wextra -Werror` is clean: clang's `-Wextra` adds `-Wunused-parameter`,
`-Wmissing-field-initializers`, `-Wsign-compare` and friends, and the moc / qmlcachegen /
qmltyperegistrar-generated sources plus Qt-internal headers are the usual first casualties.
Stage the gate instead of switching it on whole: M0 builds with `-Wall -Werror` plus a
curated extra set (e.g. `-Wno-unused-parameter` or a generated-target exception), then widen
to `-Wextra` once the tree is clean. Keep the `giga_strata_warnings` function name so every
caller is unchanged, and add a second narrower variant for generated/third-party targets if
needed (R32's intent is "no warnings in *project* code", not "no warnings in Qt's output").

`CMAKE_RUNTIME_OUTPUT_DIRECTORY` (`CMakeLists.txt:11`) and the `find_package`/`qt_standard_project_setup`
(`CMakeLists.txt:13-14`) need no change; `build/<cfg>/bin` becomes `build/<cfg>/bin` containing
`Giga Strata.app` (section 9).

### 3.2 `src/CMakeLists.txt`

`src/CMakeLists.txt:5` is `qt_add_executable(giga-strata WIN32 main.cpp)`. Add the bundle
flag and mac bundle metadata:

```cmake
# WIN32 is ignored off Windows; MACOSX_BUNDLE is ignored on Windows. Both are harmless together.
qt_add_executable(giga-strata WIN32 MACOSX_BUNDLE main.cpp)
target_compile_definitions(giga-strata PRIVATE GIGA_STRATA_VERSION="${PROJECT_VERSION}")
giga_strata_warnings(giga-strata)
target_link_libraries(giga-strata PRIVATE giga_app giga_appplugin giga_ui giga_uiplugin giga_core
                                          Qt6::Widgets Qt6::Quick Qt6::QuickControls2)

if(APPLE)
    set_target_properties(giga-strata PROPERTIES
        OUTPUT_NAME "Giga Strata"                     # -> build/<cfg>/bin/Giga Strata.app
        MACOSX_BUNDLE_BUNDLE_NAME "Giga Strata"
        MACOSX_BUNDLE_EXECUTABLE_NAME "giga-strata"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.chriscoletech.giga-strata"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE "app-icon.icns"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/Info.plist.in")
endif()
```

### 3.3 `src/core/CMakeLists.txt`

`src/core/CMakeLists.txt:88` `set_property(TARGET giga_knapsack PROPERTY MSVC_RUNTIME_CHECKS "")`
and the `#pragma optimize("gt", on)` at `src/core/moe/hot_builder.cpp:5` are MSVC-only.

- CMake: replace line 88 with
  ```cmake
  if(MSVC)
      set_property(TARGET giga_knapsack PROPERTY MSVC_RUNTIME_CHECKS "")
  else()
      # Debug defaults to -O0; the knapsack needs -O2 regardless of config (comment at line 82-84).
      target_compile_options(giga_knapsack PRIVATE -O2)
  endif()
  ```
- Source: guard the pragma in `hot_builder.cpp`:
  ```cpp
  #ifdef _MSC_VER
  #pragma optimize("gt", on)
  #endif
  ```
  Without the guard, clang emits `-Wunknown-pragmas`, which `-Werror` turns into a build
  failure. This is the only `#pragma optimize`/MSVC pragma in the tree.

### 3.4 `src/app/CMakeLists.txt`

`src/app/CMakeLists.txt:44` links `dwmapi`. That library does not exist on macOS.

```cmake
target_include_directories(giga_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(giga_app PUBLIC giga_core Qt6::Gui Qt6::Qml Qt6::Concurrent Qt6::Widgets Qt6::Network
                               PRIVATE Qt6::Svg)
if(WIN32)
    target_link_libraries(giga_app PRIVATE dwmapi)
elseif(APPLE)
    # AppKit is needed only for the reduced-motion / title-bar / activation helpers (section 4).
    enable_language(OBJCXX)
    target_sources(giga_app PRIVATE macos/system_info_macos.mm)
    target_link_libraries(giga_app PRIVATE "-framework AppKit")
endif()
```

`enable_language(OBJCXX)` must run once (top level is cleaner; either is fine). The
`.mm` helper is described in section 4 (`system_info`).

### 3.5 `src/ui/CMakeLists.txt`

No Windows-isms. The module (URI `GigaStrata`) and icon resource block are portable. Only
verify `qmllint`/`qmlcachegen` are clean under clang (they are separate tools, not
affected by the C++ flags).

### 3.6 `tests/CMakeLists.txt`

- `tests/CMakeLists.txt:52-53` and `:80-81` compute
  `"${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}/platforms"`. See section 10; wrap in a
  platform guard if the variables/paths differ on mac.
- The test/tool targets (`qt_add_executable(...)` at lines 3, 57-68, 87) get `.app`
  bundles only if `MACOSX_BUNDLE` is set; it is not, so they stay plain executables —
  correct for ctest. No change.
- `target_compile_definitions(... GIGA_STRATA_TEST_DATA/GIGA_STRATA_APP_FIXTURES/GIGA_STRATA_GOLDEN)`
  are path strings and portable.

## 4. Windows API call sites → macOS replacements

Every `#include <windows.h>` / `winsock2.h` in the tree (grep result, `src` + `tests`):

```
src/app/system_info.cpp            src/core/launch/local_server_environment.cpp
src/app/single_instance.cpp        src/core/launch/hidden_process.cpp
src/core/hardware/ram_info.cpp     src/core/gguf/local_model_source.cpp
src/core/hardware/hardware_probe.cpp   src/core/launch/free_port.cpp   (winsock2.h)
src/core/launch/usage_env.cpp      tests/golden/golden_scenario.h       tests/tools/fake_server.cpp
```

| File:line | Windows API/symbol | macOS replacement |
|---|---|---|
| `src/core/hardware/ram_info.cpp:3,7-26` | `GlobalMemoryStatusEx`, `MEMORYSTATUSEX` | `RamInfo::freeBytes()` = `(free_count + inactive_count + speculative_count) * page_size` from `host_statistics64(mach_host_self(), HOST_VM_INFO64, …)`; `totalBytes()` = `sysctlbyname("hw.memsize")`. Both are plain C in libSystem; no Metal/AppKit, so NFR-3 holds. Alternative: parse `vm_stat` / `sysctl -n hw.memsize` (already the "shell out" pattern used for nvidia-smi). Header change: `ram_info.h:7` comment. |
| `src/core/hardware/hardware_probe.cpp:11,26-28` | `#include <windows.h>`, `CREATE_NO_WINDOW` on `setCreateProcessArgumentsModifier` | Drop the `setCreateProcessArgumentsModifier` call (no console is shown from a `.app`). Add a `#ifdef Q_OS_MACOS` backend described in section 5 (synthetic Apple GPU). The probe no longer runs `nvidia-smi`; it reads `sysctl`/Mach. |
| `src/core/launch/usage_env.cpp:12,29-31` | `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)` | POSIX `rename(2)` replaces atomically: `::rename(from.toUtf8().constData(), to.toUtf8().constData()) == 0`. Keep the `.bak` naming (H-fact: `moe_usage` layout unchanged). |
| `src/core/launch/local_server_environment.cpp:14,31,35-36,59,94,96` | `<windows.h>`, `NeedCurrentDirectoryForExePathW`, `PATHEXT`, `C:\\bin`, `USERPROFILE`/`HOMEDRIVE`+`HOMEPATH`, `;` PATH | `homeDirectory()` → `QDir::homePath()` (honours `HOME`). `findOnPath()` → split `PATH` on `':'`, no PATHEXT expansion, bare name only (plus the name's existing suffix). `needsCurrentDirectory()` → `false`. This class is library code (D9: not in the app flow) but is used by `ServerFinder`/`ServerEnv`; port it for the golden/library tests. |
| `src/core/launch/hidden_process.cpp:5,7-10` | `<windows.h>`, `CREATE_NO_WINDOW` | Make the body a no-op under `#ifndef _WIN32` (guard the include). Callers (`server_process.cpp`, `server_probe.cpp`, `local_server_environment.cpp`) stay unchanged. |
| `src/core/gguf/local_model_source.cpp:8,28-39` | `GetFileAttributesExW` → 100 ns `FILETIME` | Use `stat` and `st_mtimespec`: `::stat(path.toUtf8().constData(), &st)` then `return (qint64(st.st_mtimespec.tv_sec) * 1000000000LL + qint64(st.st_mtimespec.tv_nsec));`. This preserves the nanosecond mtime the hot-cache key hashes (02 H9/H10). |
| `src/core/launch/free_port.cpp:3-7,9-31` | `<winsock2.h>`, `ws2_32.lib`, `WSAStartup`, `SOCKET` | POSIX sockets: `socket(AF_INET, SOCK_STREAM, 0)`, `bind` a `sockaddr_in` with `INADDR_LOOPBACK`/port 0, `getsockname`, `close`. Delete the `#pragma comment(lib, ...)`. `free_port` lives in `giga_core` (QtCore only), so plain POSIX sockets are correct — do **not** pull in `Qt6::Network`/`QTcpServer`. |
| `src/app/system_info.cpp:7,14-20,22-26,43-47` | `<windows.h>`, `<dwmapi.h>`, `SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION)`, `DwmSetWindowAttribute`, Cascadia Mono/Consolas | Motion: `NSWorkspace.accessibilityDisplayShouldReduceMotion` via a new `src/app/macos/system_info_macos.mm` (section 3.4). Mono family: `QFontDatabase::hasFamily("SF Mono") ? "SF Mono" : "Menlo"`. Title bar: `applyDarkTitleBar()` becomes a no-op or sets `NSWindow.appearance` through the same `.mm`. See OPEN QUESTION 7. |
| `src/app/single_instance.cpp:9,45-47` | `<windows.h>`, `AllowSetForegroundWindow(ASFW_ANY)` | Guard or drop. The existing instance's `showWindow()` already calls `raise()`/`requestActivate()` (`tray_host.cpp:130-141`); on macOS foreground handoff is best-effort. Optional polish: `[NSApp activateIgnoringOtherApps:YES]` in the `.mm`. |
| `src/core/launch/server_exit.cpp:7-16,21,35-38,57-59` | `0xC0000135` DLL-not-found, `0xC0000005` access violation, NTSTATUS hex, "Windows could not find a DLL" | macOS has neither code. Detect a missing dylib from the captured log lines (`"dyld: Library not loaded"`, `"Library not loaded:"`) and map a `QProcess::CrashExit` (SIGSEGV/SIGABRT) to the crash sentence. See section 8.4. |
| `src/core/launch/server_env.cpp:46-54` | `CUDA_DEVICE_ORDER`, `CUDA_VISIBLE_DEVICES`, `;` PATH | Harmless on macOS (llama.cpp Metal ignores them) and required to keep golden `env_delta` byte-identical. Recommendation: leave `ServerEnv::build` as-is for v1 and add a comment; do not make it conditional (section 10). |
| `src/app/model_library.cpp:142-147` | `explorer.exe /select,` | `open -R <path>` via the injected `ShellActions::system()` (`shell_actions.cpp:6-15`), or `QDesktopServices` + Finder. |
| `src/core/plan/placement_planner.cpp:34,74`; `src/core/launch/command_builder.cpp:47,80` | "nvidia-smi reports", `CUDA<n>` device names | See section 5 and 8.3: the device label must be `MTL0` on Metal, and the not-found message mentions nvidia-smi. |
| `src/core/plan/tuning_tables.cpp:9` | `GGML_CUDA_GRAPH_CHUNK_SIZE` env | Harmless no-op on Metal; leave (golden env_delta equality) or gate later. |

## 5. GPU and memory model (the biggest design question)

### 5.1 The problem

Every hardware assumption is discrete-NVIDIA-shaped:

- `Gpu` is one nvidia-smi row (`src/core/hardware/gpu.h:5-10`).
- `HardwareProbe` runs `nvidia-smi` (`hardware_probe.cpp:23-43`) with the only program
  default being `"nvidia-smi"` (`hardware_probe.h:16`).
- `RamInfo` is `GlobalMemoryStatusEx` (`ram_info.cpp`).
- The planner fills per-GPU VRAM then a RAM tier then SSD (`placement_planner.cpp:90-108`,
  `layer_placer`, `plan_tiers.cpp:62-89`).
- `gpu_headroom` is "GB of VRAM each GPU leaves free" (`src/app/gpu_headroom.cpp:43-48`,
  `docs/04` section 3).
- QML renders one gauge row per GPU from `freeMib`/`totalMib`
  (`StatusVram.qml:9-15`, `ServingReadout.qml:109-112`, `GpuChecks.qml:34-38`).

Apple Silicon has **one unified memory pool** shared by CPU and GPU; there is no separate
VRAM and no nvidia-smi. Crucially, llama.cpp **already reports the correct number for us**:

```
$ /Users/chris/.lmstudio/extensions/backends/llama.cpp-mac-arm64-apple-metal-advsimd-2.86.1/llama-server --list-devices
Available devices:
  MTL0: Apple M2 Ultra (53084 MiB, 53083 MiB free)
  BLAS: Accelerate (0 MiB, 0 MiB free)
```

`53084 MiB` is Metal's `recommendedMaxWorkingSetSize` (≈ 81% of the 64 GiB machine), the
closest true analog of "VRAM". The device label llama.cpp accepts for `-ot`/`-devd` is
`MTL0`.

### 5.2 Options considered

| Option | What it means | Verdict |
|---|---|---|
| (a) **Single synthetic "Apple GPU" over the unified pool** | One `Gpu{index:0}`, capacity = Metal working set; RAM tier = the residual pool | **Recommended.** Keeps the planner/UI math valid; maps GPU tier → Metal-wired bytes and RAM tier → the rest, which is exactly what `-ngl` vs CPU layers does on Metal. |
| (b) Treat everything as one tier | GPU = whole free unified memory; no RAM tier | Simpler, but `decideRamTier` then either never preloads (if RAM unknown) or double-counts the pool. Loses the fits-vs-streams signal. |
| (c) Metal device memory via the Metal framework | `MTLCreateSystemDefaultDevice().recommendedMaxWorkingSetSize` | Correct number, but Metal must not enter `giga_core` (NFR-3). Could live in `src/app` and be injected, but the probe is a core class. |
| (d) Parse `llama-server` logs / `LLAMA_METAL` info | Read `ggml_metal_init: recommendedMaxWorkingSetSize` after launch | Good for **live** gauge refinement, not for planning before a server runs. Use as an optional enhancement. |
| (e) `sysctl`/`vm_stat` only, with a fixed working-set fraction | total via `sysctl hw.memsize`, free via Mach, GPU share = 0.75 × total | **Recommended fallback** when no server binary is available. |

### 5.3 Recommended model (concrete)

1. **`RamInfo` (mac):** `totalBytes` = `sysctlbyname("hw.memsize")`; `freeBytes` =
   `(free + inactive + speculative) * page_size` from `host_statistics64`. Fabricate a
   method to be reused by the probe.
2. **`HardwareProbe` (mac):** return exactly one GPU:
   - `index = 0`, `name` = `sysctlbyname("machdep.cpu.brand_string")` (e.g. `Apple M2 Ultra`).
   - `totalMib = freeMib = workingSetMib`, where `workingSetMib` is the Metal
     `recommendedMaxWorkingSetSize` if obtainable (parse the `MTL0:` line of the resolved
     server's `--list-devices`, matching the numbers above: **53084 MiB** on this Mac),
     else `0.75 * totalBytes / MiB` as the documented fallback.
   - `snapshot().freeRamBytes` = `max(0, freeUnifiedBytes − workingSetBytes)` so the GPU
     tier and the RAM tier **sum to one pool** and the planner cannot double-count.
3. **Planner:** unchanged. `selectGpus` (`placement_planner.cpp:21-41`) now finds index 0;
   whole layers fill GPU0 up to the working set; the remainder becomes the RAM tier
   (`freeRamBytes`) and then SSD. `-ts` is not emitted (single GPU, `placement_planner.cpp:60`);
   the last-GPU path correctly carries `outputBytes`/`reserveLastBytes`
   (`layer_placer`).
4. **`gpuHeadroom`** (`docs/04` section 3) keeps its meaning if interpreted as "GB of the
   Metal working set to leave free for the display/other apps" — it subtracts from
   `freeMib` (`gpu_headroom.cpp:43-48`), which is correct.
5. **UI relabel.** The gauge/legend labels say `GPU<n>`. On mac, label the single tier
   `Unified` (or `Apple GPU`) so the strata viz is honest. Concretely, add
   `SystemInfo.gpuLabel` (Windows → `"GPU%1"`, mac → `"Unified memory"`) and use it in
   `StatusVram.qml:15`, `ServingReadout.qml:112`, `GpuChecks.qml:38`, `plan_tiers.cpp:28-30`.
   OPEN QUESTION 4.

**Budget subtlety (reviewer note).** The GPU tier and the RAM tier draw from **one** physical
pool on Apple Silicon, so `freeRamBytes = freeUnified − workingSetBytes` (5.3 item 2)
double-subtracts. The GPU tier's bytes come out of that same free pool, and after the OS and
other apps have taken their share `freeUnified` is already well below `hw.memsize`, so the
residual can be ~0 and `decideRamTier` (`placement_planner.cpp:90-108`) will fall back to SSD
streaming even when the model actually fits comfortably. Budget against the pool the app may
use, not two independent pools:

```
gpuCap = recommendedMaxWorkingSetSize                 # e.g. 53084 MiB
ramCap = max(0, usableUnified − gpuCap − OS_RESERVE)   # usableUnified = hw.memsize − OS_RESERVE
```

with `usableUnified` = `hw.memsize` minus a fixed OS reserve (or `freeUnified` while the
server is stopped), so `gpuCap + ramCap` never exceeds the machine and neither tier is
starved. The exact reserve and whether `usableUnified` is total- or free-based fold into
OPEN QUESTION 3.

### 5.4 Device names in the command line

On Metal the `CUDA0` string in two places is invalid:

- `placement_planner.cpp:74` builds `...=CUDA<gpu>` for `-ot`.
- `command_builder.cpp:47` (`-devd CUDA<n>` draft device) and `:80`
  (`--mmproj-device CUDA<n>`).

Replace `CUDA%1` with a per-platform device label: `MTL0` on mac (from
`--list-devices`/`LLAMA_ARG_DEVICE`), `CUDA%1` on Windows. The `-ot ffn_.*exps=CPU`
catch-all (`placement_planner.cpp:78`) is valid on Metal and stays. Until a mac device
label is wired, per-expert `-ot ...=CUDA0` would be rejected by Metal; the safe first
bring-up uses `--moe-hot` (fork only) or no per-expert placement.

## 6. Paths and data locations

Today everything derives from a project-root walk:

- `src/main.cpp:32-37` `modelConfigDirectory()` uses `%APPDATA%\giga-strata\models`.
- `src/main.cpp:65` `Paths::findProjectRoot(applicationDirPath())`.
- `src/core/common/paths.cpp:16-24` walks up to `src/main.cpp`; `:26-48` put
  `launcher_settings.json`, `moe_usage`, `moe_usage/hot`, `models`, `logs` beside it.
- `main.cpp:68-69` also resolves the bundled server as `<app dir>/server/llama-server.exe`.
- `main.cpp:75` reads `<app dir>/server/BUILD_INFO.txt`.

In a shipped `.app`, `applicationDirPath()` is `Giga Strata.app/Contents/MacOS`, so the
walk finds nothing and `findProjectRoot` falls back to the (read-only, signed) bundle.
All writable state must move to `QStandardPaths`.

| Data | Windows today | macOS location |
|---|---|---|
| App data root | `%APPDATA%\giga-strata` | `~/Library/Application Support/giga-strata` (`QStandardPaths::GenericDataLocation` + `/giga-strata`) |
| Settings | `<project root>\launcher_settings.json` | `<data root>/launcher_settings.json` |
| Per-model configs | `%APPDATA%\giga-strata\models\<stem>.json` | `<data root>/models/<stem>.json` |
| Usage + hot cache | `<project root>\moe_usage[/hot]` | `<data root>/moe_usage[/hot]` |
| Draft/mmproj search dir (`models`) | `<project root>\models` | `<data root>/models` |
| Run logs + script logs | `<project root>\logs` | `~/Library/Logs/giga-strata` (`GenericLogLocation` + `/giga-strata`) |
| Bundled server | `<app dir>\server\llama-server.exe` | `Giga Strata.app/Contents/MacOS/server/llama-server` |

**Implementation:** keep `Paths` (R24, read-only) but add a mac-aware factory:

```cpp
// paths.h
static Paths forDataRoot(const QString &dataRoot, const QString &logRoot = QString());
```

`main.cpp` chooses it when running from a bundle:

```cpp
const bool isBundled = QCoreApplication::applicationDirPath().endsWith("/Contents/MacOS");
const Paths paths = isBundled
    ? Paths::forDataRoot(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/giga-strata",
                         QStandardPaths::writableLocation(QStandardPaths::GenericLogLocation) + "/giga-strata")
    : Paths(Paths::findProjectRoot(QCoreApplication::applicationDirPath()));
```

The existing constructor and `findProjectRoot` stay so the unit tests (`test_paths.cpp`) and
a dev build in the checkout keep the current layout. `test_paths.cpp:12-20` asserts
`D:\...` native separators and **will fail on mac** (see section 10).

**Self-contained `.app` finding model/game dirs:** the app never scans a fixed `models\`
dir for the model library — `ModelLibrary` scans `SettingsStore.modelFolders()`
(`model_library.cpp:62-102`), which the user sets via **File > Model folders…**. So a
self-contained `.app` needs no path convention for user models; the user points at
wherever their GGUFs live. `Paths::modelsDirectory()` is only the extra draft/mmproj
search root (`run_planner.cpp:56,78`); default it under the data root. `MacOS/server`
keeps the `applicationDirPath()/server/...` lookup unchanged apart from dropping `.exe`.

## 7. The llama-server dependency (the owner's exact question)

The owner asked: "how do we reference my installed llama.cpp or the LM Studio one, or do
we build it from source?" All three were investigated on this Mac.

### 7.1 Option A — Homebrew `llama.cpp`

- Formula exists: `brew info llama.cpp` → **stable 1.1.1**, license MIT, deps `ggml`,
  `openssl@4`; **not currently installed**.
- After `brew install llama.cpp` the binary is `/opt/homebrew/bin/llama-server` — a stable,
  fixed path, upstream (ggml-org) build with the Metal backend.
- It is upstream, so it will **not** have `--moe-hot`. It advertises the other flags the
  app probes.

### 7.2 Option B — LM Studio's bundled server (present today)

```
/Users/chris/.lmstudio/extensions/backends/llama.cpp-mac-arm64-apple-metal-advsimd-2.86.1/llama-server
```

- `file` → `Mach-O 64-bit executable arm64`; `--version` →
  `1.1.0-dev (build 1, commit 59b7165), built with AppleClang 17.0.0 for Darwin arm64`.
- It is a **thin 52 KB launcher** that links `@rpath/libllama*.dylib`, `libggml-*.dylib`,
  `libmtmd.dylib`, `libllama-server-impl.dylib` from its sibling folder (verified with
  `otool -L`). Running it by absolute path resolves those via the embedded `@rpath`, so it
  works standalone (`--help`, `--list-devices` both succeed).
- Flag probe result against `FlagProbe::knownFlags()` (`flag_probe.cpp:34-38`), all as
  substring tests:

  | Probe flag | In this build |
  |---|---|
  | `--fit` | present |
  | `--load-mode` | present |
  | `--override-tensor` | present |
  | `--lazy-mode` | present |
  | `backend-sampling` | present |
  | `draft-mtp` | present |
  | `ngram-mod` | present |
  | `--alias` | present |
  | `--mmproj-device` | present |
  | **`--moe-hot`** | **absent** |

- LM Studio's folder naming is `llama.cpp-mac-arm64-apple-metal-advsimd-<ver>`, which does
  **not** match the Windows glob in `server_finder.cpp:37-58` (`llama.cpp-*nvidia-cuda*`)
  and there is no `.exe`. But per `02` D9 the app no longer uses `find_servers` — the
  override is a Settings field. The Windows-isms that still matter are the `.exe` suffix
  (`main.cpp:68-69`, `server_finder.cpp:17`) and the vendor-DLL/PATH logic
  (`server_env.cpp`), none of which is needed when pointing at this binary directly.
- **Redistribution:** LM Studio's build folder is llama.cpp (MIT) but packaged by LM
  Studio; do **not** ship it inside a Giga Strata release without checking LM Studio's
  terms. Use it for local bring-up only. OPEN QUESTION 9.

### 7.3 Option C — build the owner's fork for arm64/Metal

- `docs/04` section 6 says the server is built from `third_party\llama.cpp-upstream`
  branch `giga-strata` by `scripts\build-server.bat` (`docs/04-UI-DESIGN.md:147-157`,
  `:156`). **`scripts/build-server.bat` is not in this checkout**: `ls scripts` shows
  `_env.bat build.bat capture-window.ps1 clean.bat configure.bat publish-server.bat
  readme run-tests.bat server-release.txt setup.bat` — no `build-server.bat`, and
  `third_party/` does not exist (`ls third_party` → No such file or directory). The
  reference is stale; flag it to the maintainers.
- The fork adds `--moe-hot` (per-expert hot/cold placement) and expert-usage recording
  (`docs/04` section 6). Those are scheduler/placement features written against CUDA's
  discrete VRAM; whether they build and behave on the Metal backend is unknown. On unified
  memory the "hot experts in VRAM vs cold in CPU" split is a wired-vs-unwired distinction,
  not a bus crossing, so the payoff is smaller than on a discrete GPU even if it compiles.
- `publish-server.bat` and `server-release.txt` (`llama-server-19fa9cdebd5b`) and the
  release workflow (`.github/workflows/release.yml:85`) download a **win64 CUDA 13** server
  only; there is no mac asset.
- **VERIFY:** clone the fork and try `cmake -B build -DGGML_METAL=ON; cmake --build build
  --target llama-server` on this Mac. Until that succeeds, treat per-expert macOS as
  unbuilt. OPEN QUESTION 8.

### 7.4 Graceful degradation when `--moe-hot` is absent

`ServerBuild::planningFlagsFor` (`src/app/server_build.cpp:29-34`) returns the **full
known-flag set** when the binary does not exist, otherwise the scraped set. `FlagProbe`
substring-scans `--help` (`flag_probe.cpp:24-32`). With the LM Studio/Homebrew build the
scraped set lacks `--moe-hot`, so:

- `UsageEnv::plan` logs `"[MOE] WARNING: this llama-server build predates expert usage
  recording; nothing may be written"` (`usage_env.cpp:63-66`).
- Per-expert args (`expert_usage_args.cpp` / `placement_planner` per-expert branch) are
  gated on `--moe-hot` and the usage data; with no flag the planner falls back to
  whole-layer placement.
- The user loses **per-expert hot/cold placement** and **expert-usage recording** only; the
  whole-layer CPU/GPU tier plan and serving still work.

### 7.5 Recommendation and the exact Settings value

1. **First bring-up (recommended default):** install Homebrew `llama.cpp` and point the
   override at it. It is pinned to a stable path and is a legitimate artifact to depend on:
   ```
   brew install llama.cpp
   ```
   Then set **Settings > Server > Use a different llama-server** to:
   ```
   /opt/homebrew/bin/llama-server
   ```
   (`SettingsStore.server_override`, `docs/05` section 6.) If Homebrew is not wanted, the
   LM Studio path works today with no install:
   ```
   /Users/chris/.lmstudio/extensions/backends/llama.cpp-mac-arm64-apple-metal-advsimd-2.86.1/llama-server
   ```
2. **Bundling (later):** ship a mac `llama-server` built from a fork (or upstream) into
   `Contents/MacOS/server/` with a `BUILD_INFO.txt`, mirroring `03` section 3 item 4. Do
   not bundle LM Studio's copy in a public release.
3. **Per-expert placement:** only after confirming the fork builds and runs `--moe-hot` on
   Metal (7.3). Until then, macOS runs whole-layer placement.

Because `server_override` is stored relative-agnostic and passed straight to
`ServerBuild::binaryFor` (`server_build.cpp:13-16`) and then `QProcess`, an absolute unix
path needs no other change.

## 8. Launch and process model

### 8.1 `QProcess` arguments

`src/app/server_process.cpp:27-28`:

```cpp
m_process.setProgram(launch.argv.value(0));
m_process.setNativeArguments(CommandLine::join(launch.argv.mid(1)));
```

`setNativeArguments` + `CommandLine::join` (`command_line.cpp`, a `subprocess.list2cmdline`
clone) exist because on Windows `CreateProcess` takes one string. On macOS `argv` is passed
as an array. Replace with:

```cpp
m_process.setProgram(launch.argv.value(0));
m_process.setArguments(launch.argv.mid(1));   // POSIX: argv passed directly
```

This is the single most important launch change. Keep `setProgram`/`setWorkingDirectory`
behavior otherwise.

### 8.2 `CommandLine` and the golden log line

`CommandLine::join` is also used for the **displayed** command line only
(`launch_assembler.cpp:56` `"[LAUNCHER] Executing command: ..."` and
`command_builder.cpp:36`). The golden fixtures compare this string verbatim
(`tests/core/test_command_line.cpp`, `tests/core/data/list2cmdline.json`, and every
scenario's `log`/expected `argv` is Windows-shaped — section 10). Recommendation:
**keep `CommandLine` for the log line** so the golden `log` field is unchanged, and use
`setArguments` for the actual launch. The displayed line will look Windows-quoted on mac;
that is a cosmetic deviation. OPEN QUESTION 5.

### 8.3 `extra_args` tokenization

`src/core/launch/extra_args.cpp:27-93` is a faithful `shlex.split(posix=False)` +
`strip('"')` port (Python H11). On macOS the natural expectation is POSIX tokenization
(quotes group, backslash escapes, `'single'` literals). Changing it would break the
golden `shlex` fixtures (`tests/golden/fixtures/small/shlex.json`, README section 8 item 5).
Recommendation for v1: keep the Python-parity tokenizer so goldens pass; add a
platform-selected POSIX mode later, with its own mac fixture set. OPEN QUESTION 11.

### 8.4 `hidden_process` and `server_exit`

- `HiddenProcess::configure` (`hidden_process.cpp`) becomes a no-op on mac (no console
  window to suppress).
- `ServerExit` (`server_exit.cpp`): drop the `0xC0000135`/`0xC0000005` logic on mac.
  Detect a **missing dylib** from the log summary (`"dyld: Library not loaded"` /
  `"Library not loaded:"`) and map a crash to `QProcess::exitStatus() == CrashExit`. This
  needs `ServerProcess` to carry the `QProcess::ExitStatus` (currently `onFinished(int
  exitCode)` at `server_process.cpp:49` only forwards the code; on Unix `exitCode()` is the
  signal number on a crash). `missingDllHint()` text becomes a mac sentence about a missing
  dylib instead of `cudart64_*.dll` (`server_exit.cpp:57-59`).
- `LaunchController::startServe` message at `launch_controller.cpp:122` says "Rebuild the
  app with scripts\build.bat" — update to the mac script.

## 9. Scripts and packaging

Mirror `docs/03` (one script per step, logs under `logs/`, one `SUCCESS`/`FAILED` line,
zero-warning gate, portable project-root detection), in POSIX shell. Keep the `.bat`
files for Windows; add `.sh` alongside.

| New script | Replaces | Job |
|---|---|---|
| `scripts/_env.sh` | `_env.bat` | Resolve `ROOT`, `LOGS`, `PY`, `CMAKE`, `CTEST`, `NINJA`, `QT_DIR`, `JOBS` to absolute paths; be `source`d, not run. |
| `scripts/setup.sh` | `setup.bat` | `python -m venv .venv`; `pip install aqtinstall==3.3.0`; `aqt install-qt mac desktop 6.8.3 clang_64 -O ~/Qt`; idempotent on `Qt6Config.cmake`. |
| `scripts/configure.sh` | `configure.bat` | `cmake -S -B build/<cfg> -G Ninja -DCMAKE_BUILD_TYPE=Debug|Release -DCMAKE_PREFIX_PATH=$QT_DIR -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DCMAKE_EXPORT_COMPILE_COMMANDS=ON` |
| `scripts/build.sh` | `build.bat` | Configure if needed, `ninja`, zero-warning gate, `macdeployqt`, server staging. |
| `scripts/run-tests.sh` | `run-tests.bat` | `build.sh`, then `ctest --test-dir build/<cfg> --output-on-failure --timeout 60`. |
| `scripts/clean.sh` | `clean.bat` | Remove `build/<cfg>` or all of `build/`. |
| `start.sh` | `start.cmd` | `open "build/release/bin/Giga Strata.app"` (release first, debug fallback). |

Key bodies:

```bash
# build.sh (deploy + warning gate)
ninja -C "$BUILD_DIR" -j "$JOBS" ${TARGET:+"$TARGET"} >"$LOG" 2>&1 || fail
grep -Eq '^\[[0-9]' "$LOG" || grep -q 'no work to do' "$LOG" || fail "ninja did not run"
grep -q 'warning:' "$LOG" && fail "warnings present (R32)"
APP="$BUILD_DIR/bin/Giga Strata.app"
if [ -d "$APP" ]; then
  "$QT_DIR/bin/macdeployqt" "$APP" -qmldir="$ROOT/src/ui/qml" -always-overwrite >"$LOGS/deploy_$CONFIG.log" 2>&1 || fail
fi
```

`macdeployqt` replaces `windeployqt` (`build.bat:61`): it copies Qt frameworks, the
platform plugin and the QML imports into `Giga Strata.app/Contents/Frameworks`,
`Contents/PlugIns` and `Contents/Resources`. Windows' `--no-system-d3d-compiler
--no-opengl-sw` have no mac equivalent.

**`.app` bundle layout** (`build/<cfg>/bin/Giga Strata.app`):

```
Contents/
  Info.plist                 # LSMinimumSystemVersion <= 26.0, NSHighResolutionCapable, CFBundleIconFile
  MacOS/
    giga-strata              # the executable (MACOSX_BUNDLE_EXECUTABLE_NAME)
    server/                  # optional bundled llama-server + BUILD_INFO.txt (section 7)
  Frameworks/                # Qt frameworks (macdeployqt)
  PlugIns/platforms/         # libqcocoa.dylib, libqoffscreen.dylib (macdeployqt)
  Resources/                 # qml, icons, app-icon.icns
```

`packaging/Info.plist.in` (bundle metadata; CMake fills `@…@` tokens):

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Giga Strata</string>
  <key>CFBundleExecutable</key><string>giga-strata</string>
  <key>CFBundleIdentifier</key><string>com.chriscoletech.giga-strata</string>
  <key>CFBundleIconFile</key><string>app-icon.icns</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>LSMinimumSystemVersion</key><string>@CMAKE_OSX_DEPLOYMENT_TARGET@</string>
  <key>NSHighResolutionCapable</key><true/>
</dict></plist>
```

High-DPI: Qt 6 is high-DPI by default; `NSHighResolutionCapable` true is the only plist
requirement. No `AA_EnableHighDpiScaling` (removed in Qt 6).

**Icon:** `assets/app-icon.svg` → `app-icon.icns`. Add `scripts/make-icns.sh` using
`sips`/`iconutil` (or a build step) and set `MACOSX_BUNDLE_ICON_FILE`.

**Server staging:** mirror `03` section 3 item 4 — copy `llama-server` (and its sibling
`*.dylib` when the source is a shim like LM Studio's) into `Contents/MacOS/server/` and
write `BUILD_INFO.txt` (`commit`, `branch`, `built`). If `GIGA_STRATA_FORK_DIR` is absent
or the binary is referenced by override, **SKIP** (exit 0), as Windows does when no fork
exists. Recommendation for first bring-up: skip staging and use the override (section 7.5).

### 9.1 Signing, minimum OS and Gatekeeper (reviewer note)

The owner's other Macs run macOS 26 while the build host runs 27.2, so two things must be
explicit before the `.app` is copied to another machine:

- **Deployment floor on every linked binary.** `CMAKE_OSX_DEPLOYMENT_TARGET` feeds
  `LSMinimumSystemVersion` (14.0 here; keep ≤ 26.0), but the *linked* binaries can still
  inherit the host SDK: a build on macOS 27 that omits the deployment target stamps the host
  OS as the floor — exactly the failure the owner hit lowering the SENRAN KAGURA apps to
  26.0. Audit with `vtool -show-build` on `Contents/MacOS/giga-strata` **and** on the bundled
  `llama-server` (an upstream/LM Studio/Metal build may claim a higher floor), and lower +
  re-seal if needed. This belongs in the M5 gate.
- **Ad-hoc signing and quarantine.** An unsigned or modified bundle copied to another Mac
  draws Gatekeeper prompts. After `macdeployqt` (and after staging the server), run
  `codesign --force --deep --sign - "Giga Strata.app"`; sign a nested `llama-server` helper
  separately if one is staged. A local/LAN copy runs without a prompt; AirDrop or a download
  adds `com.apple.quarantine` and asks for confirmation. No Developer ID / notarization is
  required for the owner's own machines, so keep that out of v1 scope.

**`start.cmd` vs `start.sh`:** keep `start.cmd` for Windows; add `start.sh`. Launching via
`open` gets proper Finder/LaunchServices behavior (dock icon, activation); running the inner
binary directly works for debugging.

## 10. Tests

### 10.1 Platform plugin path

`tests/CMakeLists.txt:52-53,80-81` set `GIGA_STRATA_QT_PLATFORMS` to
`"${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}/platforms"`, and
`test_tray_host.cpp:94`/`test_log_model.cpp:73` set `QT_QPA_PLATFORM_PLUGIN_PATH` to it.

- **VERIFY** that `QT6_INSTALL_PREFIX` and `QT6_INSTALL_PLUGINS` are defined for the aqt
  mac Qt and that `${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}/platforms/libqoffscreen.dylib`
  exists. On a standard Qt install the cocoa/offscreen plugins live under
  `<Qt>/6.8.3/macos/plugins/platforms`, so the same expression likely resolves.
- If aqt's layout differs, the test executables (which link Qt with an rpath into the Qt
  install) can usually find the platform plugin without the override. Make the define
  conditional:
  ```cmake
  if(WIN32)
      target_compile_definitions(test_tray_host PRIVATE
          GIGA_STRATA_QT_PLATFORMS="${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}/platforms")
  endif()
  ```
  (same for `test_log_model`), and confirm tests still find `offscreen` on mac.

### 10.2 Golden tests are Windows-path-shaped

This is the largest test risk. The golden scenarios and small fixtures encode literal
Windows paths and Windows command-line forms:

- `tests/golden/golden_scenario.h:22` `#include <windows.h>`; `:124-135` set file mtimes
  with `CreateFileW`/`SetFileTime`. **Port:** `utimensat(AT_FDCWD, path, times, 0)` with a
  `timespec` built from the fixture nanoseconds.
- `tests/golden/golden_scenario.h:100-120,151,211-223` materialize and list files with
  fixture paths like `moe_usage\hot\...` and compare `files_after` directory listings. On
  macOS `\` is not a separator, so `QDir().mkpath("moe_usage\\hot")` creates one oddly
  named directory. The `argv`/`log`/`report` comparisons must keep the original Windows
  strings (or every scenario's expected file changes), while filesystem operations need a
  local-path translation (`\` → `/`) applied **only** at the materialize/list/stat
  boundary.
- `tests/tools/fake_server.cpp:8` `#include <windows.h>`; `:29` records the raw command
  line with `GetCommandLineW()`. **Port:** on mac record `argv[1..]` (they are already
  available) joined by spaces. `test_launch_controller.cpp:111` asserts the recorded text
  contains `" -m " + CommandLine::join({model}) + " -ngl 999 -c 32768"`, which still holds.
- `tests/app/test_launch_controller.cpp:33,45` hardcode `C:\no-such-dir\llama-server.exe`
  and `applicationDirPath() + "/fake_server.exe"`. **Port:** use `/no-such-dir/llama-server`
  and `"/fake_server"` (no `.exe`). `:190` asserts
  `"nvidia-smi reports [0]"` — see 10.4.
- `tests/core/data/list2cmdline.json` and `tests/golden/fixtures/small/*.json` are pure
  string data and keep passing (they do not touch the OS).

**Recommendation:** port the golden harness for macOS (mtime via `utimensat`, local-path
translation for FS ops, `argv` recording in `fake_server`) and run all 182 scenarios; keep
the Windows CI job (`release.yml`) as the authoritative golden gate meanwhile. OPEN
QUESTION 6.

### 10.3 Other Windows-only tests

- `tests/core/test_paths.cpp:12-20` asserts `D:\…` native separators. On mac
  `toNativeSeparators("D:/...")` returns `D:/...`, so this test fails. Guard with
  `#ifdef Q_OS_WIN` and add a mac expectation (or a data-root variant).
- `tests/core/test_ram_info.cpp:9-16` expects `freeBytes()`/`totalBytes()` to return
  values — satisfied once `RamInfo` is ported (section 5.3).
- `tests/core/test_hardware_probe.cpp:11-16` expects the error text "nvidia-smi was not
  found". Platform-neutralize the probe's message or guard the assertion. `:18-23` expects
  `freeRamBytes` present, satisfied by the `RamInfo` port.
- `tests/app/test_tray_host.cpp` uses `QSystemTrayIcon` (works on mac) and asserts
  geometry/pixels — portable. The offscreen plugin path is 10.1.

### 10.4 Engine messages that name Windows

`placement_planner.cpp:34` `"GPU id(s) %1 not found; nvidia-smi reports %2"` and
`hardware_probe.cpp`'s messages are compared in golden `error` fields (e.g.
`test_launch_controller.cpp:190`) and shown to users. Changing the text breaks the golden
fields. Recommendation: **keep the core strings byte-identical** for v1 (parity) and
reword only where the app can translate (`src/app`), or re-record the affected goldens in a
later pass. OPEN QUESTION 5.

## 11. Build order / phased execution plan

Each phase is independently verifiable; a phase is done only when its gate passes. The
final gate is: **the app launches on macOS 26+, opens a GGUF, plans, and serves via
llama-server.**

| Phase | Work | Exit gate |
|---|---|---|
| **M0 Toolchain** | `scripts/_env.sh setup.sh configure.sh`; aqt Qt 6.8.3 `clang_64`; CMake platform splits (section 3) only; `giga-strata.app` links an empty shell | `scripts/configure.sh && scripts/build.sh` produce `build/debug/bin/Giga Strata.app`; a trivial window opens; `cmake --version`/Qt prefix log clean |
| **M1 Core compiles** | Guard Windows APIs; port `RamInfo`, `free_port` (POSIX), `usage_env` (rename), `local_model_source` (stat), `hidden_process` (no-op), `hard_builder` pragma; CMake `giga_knapsack -O2`; keep `free_port` QtCore-only | `giga_core` builds warning-free; `test_paths`/`test_path_key`/`test_gguf_reader`/`test_layout_reader`/`test_hot_*`/`test_usage_io` pass |
| **M2 App layer** | `server_process` `setArguments`; `main.cpp` data root + server path (`.exe` removed); `Paths::forDataRoot`; `single_instance` guard; `system_info` `.mm` (motion/mono); `model_library` reveal | App opens; Settings persist to `~/Library/Application Support/giga-strata`; add a folder, scan finds a real GGUF; per-model config writes |
| **M3 GPU/memory model** | macOS `HardwareProbe` (synthetic Apple GPU over Metal working set) + `RamInfo`; inject; UI label | Open a GGUF: live plan renders (one unified tier + RAM residual + SSD), gauges update 1 s, no "GPU not found" error |
| **M4 Launch/serve** | Flag probe against the chosen server; device-label fix (section 5.4); `server_exit` mac; launch via `setArguments`; log tail | App plans and **serves** a model through `llama-server`; log shows `listening`; tok/s appears; Stop kills the process |
| **M5 Tests + packaging** | Golden harness port (mtime, path translation, fake_server argv); offscreen plugin path; `macdeployqt`; `Info.plist`; `make-icns.sh`; server staging/SKIP | `scripts/run-tests.sh` green (or a documented subset); `Giga Strata.app` runs from `build/release/bin` on macOS 26; bundle self-contained |
| **M6 Polish** | Title-bar appearance, mono fonts, tray template icon, POSIX extra-args, About `BUILD_INFO` | Cosmetic checklist; no functional regressions |

Deployment target stays `14.0` (≤ 26.0) throughout; the final gate explicitly exercises a
macOS 26 machine.

## 12. Exact Settings override

For the recommended first bring-up (section 7.5):

- **File > Settings > Server > "Use a different llama-server"** (on), path:
  - Homebrew: `/opt/homebrew/bin/llama-server`
  - or LM Studio (present now, no install):
    `/Users/chris/.lmstudio/extensions/backends/llama.cpp-mac-arm64-apple-metal-advsimd-2.86.1/llama-server`

Persisted as `server_override` in `~/Library/Application Support/giga-strata/launcher_settings.json`
(`docs/05` section 6).

## 13. File-by-file change table

| File | Windows assumption | macOS change | Risk |
|---|---|---|---|
| `CMakeLists.txt:20-24` | `giga_strata_warnings` MSVC flags | Platform split, clang `-Wall -Wextra -Werror` | Low |
| `CMakeLists.txt:3-5` | `CMP0184`, MSVC runtime checks | Leave; no-op off MSVC | Low |
| `src/CMakeLists.txt:5` | `qt_add_executable(... WIN32 ...)` | Add `MACOSX_BUNDLE` + bundle properties | Low |
| `src/core/CMakeLists.txt:85-89` | `MSVC_RUNTIME_CHECKS` on `giga_knapsack` | `-O2` on non-MSVC | Low |
| `src/app/CMakeLists.txt:44` | links `dwmapi` | Drop on mac; add AppKit `.mm` + `-framework AppKit` | Medium |
| `src/core/moe/hot_builder.cpp:5` | `#pragma optimize` MSVC | `#ifdef _MSC_VER` guard | Low |
| `src/core/hardware/ram_info.cpp` | `GlobalMemoryStatusEx` | Mach `host_statistics64` + `sysctl hw.memsize` | Medium |
| `src/core/hardware/hardware_probe.cpp` | nvidia-smi + `CREATE_NO_WINDOW` | Synthetic Apple GPU; drop the modifier | High (design) |
| `src/core/hardware/hardware_probe.h:16` | default program `"nvidia-smi"` | Default/select per platform | Medium |
| `src/core/hardware/gpu.h` | comment "one row of nvidia-smi" | Re-comment; one synthetic row | Low |
| `src/core/launch/free_port.cpp` | winsock2, `ws2_32.lib` | POSIX sockets | Low |
| `src/core/launch/usage_env.cpp:12,28-32` | `MoveFileExW` | `rename(2)` | Low |
| `src/core/launch/local_server_environment.cpp` | PATHEXT, `C:\bin`, USERPROFILE | PATH `:`, `QDir::homePath()` | Medium |
| `src/core/launch/hidden_process.cpp` | `CREATE_NO_WINDOW` | no-op on mac | Low |
| `src/core/gguf/local_model_source.cpp:28-39` | `GetFileAttributesExW` | `stat` + `st_mtimespec` | Low |
| `src/core/launch/server_exit.cpp` | NTSTATUS codes, DLL hint | dyld detection, crash signal | Medium |
| `src/core/launch/server_env.cpp` | CUDA env, `;` PATH | Leave for golden parity; comment | Low (parity) |
| `src/core/plan/placement_planner.cpp:34,74` | "nvidia-smi", `CUDA<n>` | Device label `MTL0`; message policy (10.4) | Medium |
| `src/core/launch/command_builder.cpp:47,80` | `CUDA<n>` draft/mmproj device | mac device label | Medium |
| `src/core/plan/tuning_tables.cpp:9` | `GGML_CUDA_*` env | No-op on Metal | Low |
| `src/app/server_process.cpp:27-28` | `setNativeArguments` + `CommandLine::join` | `setArguments(argv.mid(1))` | Low |
| `src/app/server_process.cpp:49` | only exit code | Also carry `ExitStatus` (crash) | Medium |
| `src/app/system_info.cpp` | Win32 motion/DWM, Cascadia/Consolas | `.mm` (AppKit), SF Mono/Menlo | Medium |
| `src/app/single_instance.cpp:47` | `AllowSetForegroundWindow` | guard/no-op | Low |
| `src/app/model_library.cpp:142-147` | `explorer.exe /select,` | `open -R` | Low |
| `src/main.cpp:32-37,65-69,75` | `%APPDATA%`, project root, `.exe` | `QStandardPaths` data root, no `.exe` | Medium |
| `src/core/common/paths.cpp/.h` | project-root layout | add `Paths::forDataRoot`; keep old ctor | Medium |
| `src/core/common/model_names.cpp`, `path_key.cpp` | `\` join/normcase | Portable enough; `find_servers` only (library) | Low |
| `src/app/gpu_headroom.cpp` | "VRAM" wording | Reinterpret as working-set share; wording | Low |
| `src/ui/qml/Theme.qml:47` | `uiFamily: "Segoe UI"` | macOS system font | Low |
| `src/ui/qml/panels/StatusVram.qml:9-15` | per-GPU VRAM | Relabel to "Unified" | Low |
| `src/ui/qml/panels/ServingReadout.qml:109-112` | per-GPU | Relabel | Low |
| `src/ui/qml/panels/GpuChecks.qml:34-38` | "GPU0 5090" | Label; short name is the chip | Low |
| `src/ui/qml/panels/ParametersMain.qml:23` | "become CUDA0…" tooltip | mac wording | Low |
| `tests/CMakeLists.txt:52-53,80-81` | Windows platform plugins | Make the define Windows-only; rely on the Qt rpath on mac | Medium |
| `tests/golden/golden_scenario.h:22,124-135` | `<windows.h>`, `SetFileTime` | `utimensat`; local-path translation | High |
| `tests/golden/golden_scenario.h:100-120,211-223` | backslash paths | Translate at FS boundary only | High |
| `tests/tools/fake_server.cpp:8,29` | `<windows.h>`, `GetCommandLineW` | Record `argv` | Low |
| `tests/app/test_launch_controller.cpp:33,45,190` | `.exe`, `C:\`, nvidia-smi | Unix paths, no `.exe`, message policy | Medium |
| `tests/core/test_paths.cpp:12-20` | `D:\` separators | Platform guard | Low |
| `tests/core/test_hardware_probe.cpp:11-16` | "nvidia-smi was not found" | Platform-neutral message | Low |
| `scripts/*.bat`, `start.cmd` | Windows shell | Add parallel `scripts/*.sh`, `start.sh` | Low |
| `.github/workflows/release.yml` | `windows-2022` only | Add a `macos-14`/`macos-15` job once M5 passes | Medium |

## 14. Assumptions and risks to verify

Things this document asserts but could not fully confirm on the build machine, or that
depend on facts outside the repo. A reviewer should check each.

1. **Qt 6.8.3 runs on macOS 26/27.** Not verified (Qt is not installed). If it does not
   configure/build/run, the whole plan shifts to a newer Qt (6.9/6.10). Highest-impact
   unknown. (OPEN QUESTION 2)
2. **`aqt install-qt mac desktop 6.8.3 clang_64` works and yields a universal Qt whose
   `plugins/platforms` matches the `QT6_INSTALL_PREFIX`/`QT6_INSTALL_PLUGINS` assumption**
   (section 10.1). Not verified.
3. **The Metal working-set numbers are stable.** `--list-devices` reported `53084 MiB`
   total / `53083 MiB` free on this 64 GiB machine. Whether to read it from
   `--list-devices`, the Metal API, or a `0.75 × total` fallback is a design choice, and
   the exact share affects every plan. (OPEN QUESTION 3)
4. **`recommendedMaxWorkingSetSize` is the right "VRAM" analog** for the tier planner.
   It is Metal's own recommendation, but the GPU can exceed it; the planner treats it as
   hard capacity. Whether to use it as-is or scale it is a decision. (OPEN QUESTION 3)
5. **`-ot ...=MTL0` is accepted by the Metal backend** for per-expert placement. Not
   tested (no fork build). Until confirmed, per-expert on mac is unbuilt. (OPEN QUESTION 8)
6. **The fork's `--moe-hot` has a Metal implementation.** Not verified; it may be
   CUDA-only. `scripts/build-server.bat` referenced by `docs/04` does not exist here.
   (OPEN QUESTION 8)
7. **`LLAMA_MOE_USAGE_*` recording works under a non-fork build**: it will be a silent
   no-op (the server ignores unknown env), so the UI may show "recording" without output.
   `usage_env.cpp:63-66` already warns when `--moe-hot` is absent.
8. **`NSWorkspace.accessibilityDisplayShouldReduceMotion` and `NSWindow.appearance`** are
   the right AppKit calls and require `enable_language(OBJCXX)` + `-framework AppKit`. The
   exact reduced-motion truth and whether to force a dark title bar on mac are unverified.
   (OPEN QUESTION 7)
9. **Redistributing LM Studio's `llama-server` is not covered by llama.cpp's MIT alone.**
   Use it for local bring-up only; do not ship it. (OPEN QUESTION 9)
10. **Golden fixtures remain valid on macOS** only if the harness's FS operations are
    translated while string comparisons keep the Windows text. This is fiddly and could
    surface per-scenario differences. (OPEN QUESTION 6)
11. **`test_launch_controller` `fake_server` argv text**: recording `argv` joined by spaces
    must reproduce the substring the test checks (`-m <path> -ngl 999 -c 32768`); true only
    if `CommandLine::join` of a space-free path equals the path, which holds for temp
    paths without spaces. Temp dirs under `/var/folders/...` are space-free.
12. **`QSystemTrayIcon` menu-bar behavior on macOS 26/27**: it maps to `NSStatusItem`; the
    context-menu and activation semantics differ slightly from Windows. The tray tests use
    the offscreen platform and do not exercise the real menu bar. Not verified on device.
13. **`CMAKE_OSX_DEPLOYMENT_TARGET=14.0` with the macOS 27 SDK** still runs on macOS 26.
    Standard CMake behavior, but verify the linked Qt frameworks' own minimum (Qt 6.8's
    floor) to avoid a startup dyld error. If Qt's framework minimum is higher than 14.0,
    raise the deployment target to match Qt (still ≤ 26.0).
14. **No `third_party/` in this checkout** (`ls third_party` fails), so nothing here was
    built against the fork. The server recommendation assumes an external binary.

## 15. OPEN QUESTIONS (with recommendations)

1. **Scope wording.** Should NFR-1/section 6 be rewritten to admit macOS? *Recommendation:*
   yes — split NFR-1 per platform and move "macOS arm64 port" into scope, leave Linux
   deferred.
2. **Qt version.** Is 6.8.3 acceptable on macOS 26/27? *Recommendation:* try 6.8.3 first
   (matches Windows); fall back to the newest 6.8.x, then 6.9/6.10, if it fails M0.
3. **GPU/memory model & working-set source.** *Recommendation:* one synthetic "Apple GPU"
   whose capacity is the Metal `recommendedMaxWorkingSetSize` (from `llama-server
   --list-devices` when available, else `0.75 × hw.memsize`), with `freeRamBytes` = the
   residual pool so the two tiers sum to one; ratify the 0.75 fallback and the source.
4. **Tier labels.** Should the UI say "GPU0" or "Unified memory"? *Recommendation:* add
   `SystemInfo.gpuLabel` and show "Unified memory" on mac.
5. **Windows-flavored core strings.** (a) `placement_planner.cpp:34` "nvidia-smi reports";
   (b) the displayed `[LAUNCHER] Executing command:` uses `list2cmdline` quoting.
   *Recommendation:* keep the engine string for golden parity in v1; translate in `src/app`
   or re-record later.
6. **Golden harness on mac.** Port it (mtime + path translation) or keep goldens
   Windows-CI-authoritative? *Recommendation:* port for mac and run both; keep the Windows
   CI job as the authoritative gate until parity is proven on mac.
7. **Title bar / motion on mac.** *Recommendation:* v1 no-op (accept the system title-bar
   appearance); add the AppKit `.mm` reduced-motion + optional dark appearance in M6.
8. **Fork build for arm64/Metal.** Does `--moe-hot` build and mean anything on Metal?
   *Recommendation:* investigate (clone the fork, `-DGGML_METAL=ON`); do not block the port
   on it. Re-add the missing `scripts/build-server.*` to `docs/04` or fix the reference.
9. **Server redistribution.** *Recommendation:* use Homebrew or a self-built server for
   releases; do not ship LM Studio's copy.
10. **`CommandLine`/`setNativeArguments` removal.** *Recommendation:* keep `CommandLine`
    as a display helper (golden log parity), switch the launch to `setArguments`.
11. **`extra_args` POSIX tokenization.** *Recommendation:* defer; keep Python parity for v1
    so the `shlex` goldens pass; add a mac POSIX mode with its own fixtures later.
12. **CI.** Add a mac runner? *Recommendation:* add `macos-15` (or later) after M5 passes,
    building/tests only (no code signing yet).

## 16. Implementation notes (added on execution — corrections to this plan)

The port was implemented from this document on an Apple M2 Ultra, macOS 27.2.1, Qt 6.8.3
`clang_64` (aqt). All phases M0–M5 passed. Points where this document was wrong or needed a
decision beyond it:

1. **`QStandardPaths::GenericLogLocation` does not exist** (§6 table, §6 implementation sketch).
   Qt has no log-location enum. `main.cpp` builds `~/Library/Logs/giga-strata` from
   `QDir::homePath()` instead; `Paths::forDataRoot(dataRoot, logRoot)` still takes the log
   root.
2. **`MACOSX_BUNDLE_EXECUTABLE_NAME` must equal `OUTPUT_NAME`** (§3.2 snippet set them to
   `giga-strata` and `Giga Strata`). `macdeployqt` and LaunchServices read `CFBundleExecutable`
   from the plist and look for a file of that name inside `Contents/MacOS`; the mismatch made
   `macdeployqt` fail with "Could not find bundle binary". Both are `Giga Strata` here. The
   §9 bundle layout drawing (`MacOS/giga-strata`) is therefore `MacOS/Giga Strata`.
3. **Qt 6.8.3 still links `-framework AGL`, which macOS 26+ SDKs no longer ship** (§2.3
   "VERIFY", OPEN QUESTION 2). The runtime `AGL.framework` is a stub with no linkable binary,
   so `-framework AGL` cannot resolve. The top-level `CMakeLists.txt` pre-creates
   `WrapOpenGL::WrapOpenGL` (linking only `OpenGL::GL`); Qt's `FindWrapOpenGL.cmake` returns
   early when that target exists. Qt 6.8.3 otherwise configures, builds, deploys and runs.
4. **A hardcoded `'\'` is not a path separator on macOS, and `QDir::toNativeSeparators` /
   `fromNativeSeparators` do not fold it** (`fromNativeSeparators("a\\b") == "a\\b"` on Qt
   6.8/mac). §10.2's "translate only at the materialize/list/stat boundary" is not sufficient:
   the engine derives hot-file and usage paths (`path_key::join`, `ModelNames::usagePath`,
   `HotCache`) and hands them to the server, so those must be native too. `path_key` now keeps
   the reference's lowercase+backslash **keys** (so caches/de-dupe match the Windows
   recordings) but its **join** follows the separator the directory already uses, and its
   **absolute** treats a `N:` drive path as absolute off Windows. `ModelNames::baseName` is
   used for base names instead of `QFileInfo::fileName()`.
5. **The golden harness passes 182/182 on macOS.** Beyond §10.2's mtime/argv/path work, the
   fixture usage/hot directories are passed to the engine with a trailing native separator
   (bare `moe_usage` made `path_key::join` pick `'\'`), and the comparison folds `'\'`→`'/'`
   on macOS so the Windows-recorded expected strings still match. The Windows CI job remains
   authoritative.
6. **Unified-budget constants.** `RamInfo::OS_RESERVE_BYTES` is 4 GiB;
   `ramCap = max(0, hw.memsize − gpuCap − OS_RESERVE)` (this Mac: 65536 − 53084 − 4096 =
   8356 MiB RAM tier). The synthetic GPU's `totalMib == freeMib == 53084` (Metal's
   `recommendedMaxWorkingSetSize`, read from the resolved server's `MTL0:` line, else
   `0.75 × hw.memsize`).
7. **`test_single_instance`** used a 53-char socket key, which exceeds the macOS Unix-domain
   socket path limit (the temp dir is ~50 chars); `QLocalServer::listen` returns "Name error".
   The test key is shortened. The real `keyForInstallation` key (24 chars) is fine.
8. **R32 gate vs linker warnings.** `build.sh` ignores `ld: warning: ignoring duplicate
   libraries` (CMake links the static libs through both the app and its QML plugin); R32 is
   about project-code compiler warnings.
9. **Serving verified** with the LM Studio `llama-server` (decision 2): the engine's
   `-ot …=MTL0`, `--devd MTL0`, `--mmproj-device MTL0` are accepted by the Metal backend; the
   app's `LaunchController` drove a real serve of both an embedding GGUF and a 70 GiB MoE
   GGUF, reached `listening`, served a request and stopped. The Homebrew server was not
   installed; the LM Studio override was used for bring-up only (not shipped).

## 17. Owner feedback round (2026-12-06, after first install)

Four issues the owner hit running the installed app; all fixed on the `macos` branch and
verified except the tray close (needs a live window to confirm).

1. **Models-grid "Add a model folder" opened Settings instead of a folder picker.** `docs/04`
   section 2 designed it that way; the owner wants the picker. `ModelsPage.qml` now owns a
   `FolderDialog` and calls `ModelLibrary.addFolder(selectedFolder)` directly; the
   `addFolderRequested` signal and its `Main.qml` handler are removed. `docs/04` section 2
   updated. Verified: a native panel sheet now attaches on click (0 before).
2. **Custom llama-server picker only looked for `.exe`** (`SettingsServer.qml`), hiding the
   extensionless mac `llama-server`. The filter and placeholder are now platform-aware, and
   enabling the "Use a different llama-server" toggle opens the picker (new
   `PathField.openPicker()`, called via `Qt.callLater`).
3. **Close quit the app instead of hiding to the menu bar.** `TrayHost::shouldHideOnClose()`
   was `m_isServing && m_isKeepingServingInTray`, so a plain close quit. On macOS it now always
   hides (menu-bar idiom) and `main.cpp` sets `setQuitOnLastWindowClosed(false)`; Quit is Cmd+Q
   or the tray menu.
4. **No bundled llama-server.** Decision 2 deferred bundling, so the "bundled" default pointed
   at nothing. The build now bundles **upstream llama.cpp** for arm64/Metal, statically linked
   (one self-contained binary):
   - `third_party/llama.cpp-upstream`, configured `-DGGML_METAL=ON -DBUILD_SHARED_LIBS=OFF
     -DLLAMA_CURL=OFF -DLLAMA_OPENSSL=OFF`, staged by the existing `scripts/stage-server.sh`
     into `Contents/MacOS/server/` with `BUILD_INFO.txt`.
   - **Ordering bug fixed:** `build.sh` signed the app *before* staging the server, leaving the
     server outside the seal. It now stages, then ad-hoc signs (`codesign --deep` covers the
     nested server).
   - Upstream has **no `--moe-hot`**, so per-expert placement stays off until the owner's fork
     is built for Metal; whole-layer GPU/RAM/SSD planning works.
   - `-DLLAMA_OPENSSL=OFF` matters: with SSL on, llama-server dynamically linked Homebrew
     OpenSSL (`/opt/homebrew/opt/openssl@4/lib/...`, built for macOS 27), breaking
     self-containment and the macOS 26 floor.

Verified: bundle 161 MB, app and server both `minos 14.0`, server self-contained (system
frameworks only) and reports `MTL0: Apple M2 Ultra (53084 MiB)`; `codesign --verify --deep
--strict` OK.

## 18. Persistence fixes (2026-12-06, second feedback round)

The chosen model folder did not survive a relaunch. Two independent bugs, both in the settings
path the mac port newly exercised (data root under `~/Library/Application Support`).

1. **The data root was never created.** `SettingsFile::write` uses `QSaveFile`, which fails when
   its parent directory does not exist, and nothing created
   `~/Library/Application Support/giga-strata` on first run, so the first save failed silently
   (the error signal was connected to no UI). `main.cpp` now `mkpath`s the settings file's parent
   and the run-log directory at startup.
2. **`model_folders` is a Settings-window key.** `flush()` deliberately strips unsaved window
   keys, so a folder added outside the Settings Save button (the new Models-grid picker, or the
   Settings rows) reached `m_document` but never the file. Worse, closing Settings calls
   `discardSettings()`, which reverted `model_folders` to the empty saved snapshot and wiped it.
   New `SettingsStore::commitModelFolders()` snapshots the folder list as saved and flushes;
   `ModelLibrary::addFolder/removeFolder` call it, so folder changes persist at once. The
   settings-write error is now surfaced in the log drawer.

Verified by driving the app: with no data root, picking a folder wrote `launcher_settings.json`
with it, opening then closing Settings kept it, and a relaunch loaded it (the model was scanned
and the empty-state button was gone).

## 19. Post-merge review fixes (2026-12-07)

A review of the merged port (PR #1) found four defects and two process gaps. Fixed on
`macos-review-fixes`; 42/42 tests pass on this Mac (two new: `workingSetIsReadOnceAndCached`,
`macGaugesShowLiveUseWhilePlanningStaysWhole`).

1. **The monitor spawned `llama-server --list-devices` every second.** `MonitorController::poll`
   calls `HardwareProbe::queryGpus()` each tick, and on mac that ran the server binary: a Metal
   device enumeration per second, also while serving. The working set is fixed for a given
   machine and binary, so `hardware_probe.cpp` now caches it per server build (absolute path +
   size + mtime) for the process lifetime. A failed query is retried at most every 30 s. The
   cache lock is held across the query so the monitor and Run's own reading never enumerate
   twice. `fake_server` answers `--list-devices` and counts calls; the new test asserts three
   probes start it once.
2. **The gauges never moved.** Planning deliberately uses `freeMib == totalMib` (5.3 item 2) and
   a constant RAM tier (5.3 "Budget subtlety"), and the gauges drew those same numbers, so the
   Unified memory meter always read 0 used and the RAM meter a constant. `MonitorController` now
   keeps two views: `snapshot()` (planner input) is unchanged, while the QML properties carry
   gauge values. The Unified gauge shows **wired** memory (`host_statistics64` `wire_count`, new
   `RamInfo::wiredBytes()`) against the working set. Metal's working-set cap is a wired-memory
   cap (`iogpu.wired_limit_mb`), and resident model buffers are wired. The RAM gauge shows
   available memory (`free + inactive + speculative`) against `hw.memsize`. Idle wired memory
   (kernel, a few GB) reads as used, which is accurate. Windows is unchanged (both views are
   identical there).
3. **The bundled server only ran on M2 and newer.** The fork's CMake cache had `GGML_NATIVE=ON`,
   which compiled the CPU kernels with `-mcpu=native+dotprod+i8mm`; M1 has no `i8mm`, so the
   CPU paths could SIGILL there. New `scripts/build-server.sh` builds with `GGML_NATIVE=OFF` (plain
   `-arch arm64`, the apple-m1 baseline) and fails if `-mcpu=native` survives in `build.ninja`.
   The Metal kernels, which do the heavy lifting, are unaffected.
4. **The probe binary was frozen at startup.** `main.cpp` resolved the probe program once, so
   changing "Use a different llama-server" kept probing the old binary. A small locked
   `ProbeProgram` holder now follows `SettingsStore::valuesChanged`; the monitor gets the new
   probe through `MonitorController::setProbe`, and Run's worker-thread reading reads the holder.
5. **First-exec timeout.** A freshly built or copied server's first run took 5.1 s (Gatekeeper's
   scan; warm runs take 0.05 s), over the old 3 s limit, so the first reading fell back to
   0.75 x RAM (48 GiB instead of 52 GiB) and the plan changed one poll later. The limits are now
   5 s to start and 15 s to finish. Because of the cache (item 1) they are paid at most once.
6. **No scripted fork build (7.3).** `scripts/build-server.sh` is the mac counterpart of the
   Windows server build: it builds the checked-out fork (normally `giga-strata`), warns on
   uncommitted changes, and verifies the binary links only `/usr/lib` and `/System/Library`.
   Then `scripts/build.sh` stages it into the .app before signing. Verified: `eb3d1b237`
   (giga-strata, the 946-commit upstream merge) builds, reports `--moe-hot` in `--help` and
   `MTL0: Apple M2 Ultra (53084 MiB)`, and the signed bundle passes
   `codesign --verify --deep --strict`.

**Still open (not fixed here):**

- **Server pins diverge.** The Windows release bundles `scripts/server-release.txt`
  (`llama-server-19fa9cdebd5b`, pre-merge); a local mac build bundles whatever the fork has
  checked out (now `eb3d1b237`). Publish a new server release from the merged fork and move
  both platforms to one pin.
- **No mac release asset.** `.github/workflows/release.yml` packages Windows only. Add a
  `macos-15` job (build-server.sh, build.sh, zip the .app with `ditto -c -k --keepParent`).
- **`--moe-hot` on Metal is unverified at runtime** (OPEN QUESTION 8). The flag builds and is
  advertised; a serve with a usage-derived hot file on this Mac is the next check.

### 19.1 Self-contained bundle (move to /Applications)

The .app must keep working after being moved anywhere, on a Mac with no Qt, Homebrew or
checkout. `scripts/build.sh` now runs a gate after staging the server and before signing. Every
Mach-O in the bundle may load only `/usr/lib`, `/System/Library` or bundle-relative
(`@rpath`/`@executable_path`/`@loader_path`) libraries, and may carry no absolute `LC_RPATH`.

- **Found:** `macdeployqt` copies every Qt SQL driver, and Qt's prebuilt mimer/odbc/psql drivers
  link `/usr/local/lib/libmimerapi.dylib`, `/usr/local/opt/libiodbc/...` and
  `/Applications/Postgres.app/...`. The app uses no SQL, so a **plugin** with an outside
  dependency is removed (logged to `logs/selfcontained_<config>.log`). Anything else with one
  fails the build.
- Dependency lines are read from `otool -L`'s tab-indented lines only. Qt's frameworks are
  universal (x86_64 + arm64), so `otool` prints one unindented header per slice.
- **Pitfall:** `macdeployqt -always-overwrite` does not restore plugins deleted from an existing
  bundle. If a bundle has been hand-pruned, `rm -rf` the .app and rebuild.
- The server is built with `-ffile-prefix-map`, so its assert strings no longer carry the
  builder's home path (previously 307 occurrences).

Verified: the app was copied with `ditto` outside the build tree and launched with
`DYLD_PRINT_LIBRARIES=1 QT_DEBUG_PLUGINS=1`. 1203 images loaded, all from the copy (35) or the
OS, with zero references to `~/Qt` or the checkout. Settings went to
`~/Library/Application Support/giga-strata` and logs to `~/Library/Logs/giga-strata`. The copy's
signature verifies (`codesign --verify --deep --strict`), and its server reports
`MTL0: Apple M2 Ultra (53084 MiB)`. Bundle: 160 MB.
