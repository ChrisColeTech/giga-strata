# 08 — MLX Backend Plan (macOS)

> Status: draft for review. Binding the same way `06` and `07` are: a phase is done only when its
> exit gate (section 9) passes. Written on 2026-12-07 on the M2 Ultra, after the owner asked why
> MLX models in `~/.lmstudio/models` do not appear. Section 1 records what was measured on this
> Mac. Claims not yet measured are marked **VERIFY**.
>
> This widens `00-REQUIREMENTS.md`, which scopes the app to GGUF ("large Mixture-of-Experts GGUF
> models", FR-1.1). MLX support is macOS-only. Windows and Linux are unchanged.

## 0. Executive summary

Giga Strata only lists GGUF models (`src/app/model_scanner.cpp:46`) because its only engine,
the fork's `llama-server`, only loads GGUF. Verified: pointed at an MLX `model.safetensors` it
fails with `invalid magic characters ... expected 'GGUF'`. On a Mac that leaves out MLX, Apple's
own framework and the format LM Studio uses for its fastest Mac models.

The plan adds a **second engine, `mlx-vlm`'s server**, chosen per model by its format:

- **Library:** MLX model folders appear in the Models table, labelled `MLX`. Folders whose
  architecture the bundled engine cannot run appear greyed out with the reason.
- **Serving:** Serve/Stop/Reload, logs, URL, tok/s, load progress, gauges and tray work the same
  for both engines. Behind them, an MLX run starts `mlx_vlm.server` instead of `llama-server`.
- **Planning:** the GPU/RAM/SSD planner stays GGUF-only. It produces llama.cpp options
  (`-ot`, `--moe-hot`) that MLX has no equivalent for. MLX models get a fit check instead
  (model size + KV cache vs the Metal working set).
- **Bundling:** a pinned Python + MLX runtime ships inside `Giga Strata.app`, so the app stays
  self-contained and movable to /Applications. The cost is size: the app grows from 160 MB to
  roughly 0.6–1 GB (section 7).

Proven on this Mac: the owner's `Qwen4-35B-A3B-Uncensored-MLX-AD-4bit` (33 GB, 256 experts)
loads in about 10 s under `mlx-vlm` 0.8.3 and generates at **~49 tok/s**.

## 1. Findings (measured 2026-12-07, M2 Ultra, macOS 27.2)

| Question | Finding |
|---|---|
| Can the fork's llama-server load MLX? | **No.** `gguf_init_from_reader: invalid magic characters: '????', expected 'GGUF'`. Its tree has no safetensors/MLX loader |
| Can llama.cpp's converter read MLX 4-bit directly? | **No.** `conversion/base.py` dequantizes declared `quant_method`s (GPTQ, FP8, bitnet...). MLX configs carry `{"group_size": 64, "bits": 4}` without one. `mlx_lm.convert --dequantize` then `convert_hf_to_gguf.py` works but quantizes twice |
| Which MLX models does the owner have? | `AtomicChat/Qwen4-35B-A3B-Uncensored-MLX-AD-4bit` (33 GB, `qwen4_moe`, vision + text, 40 layers, 256 experts / 8 active, mixed 4/8-bit) and `lmstudio-community/Qwen2.5-0.5B-Instruct-MLX-4bit` (280 MB) |
| Does `mlx-lm` run them? | Latest **`mlx-lm` 0.32.2 has no `qwen4*` model**: it stops at `qwen3_5_moe`/`qwen3_next`. An older `mlx-lm` 0.28.4 (`~/Projects/mlx-vlm` venv) served the Qwen2.5-0.5B: ready in 3 s, `GET /health` 200, OpenAI `/v1/chat/completions` |
| Does `mlx-vlm` run them? | **Yes.** `mlx-vlm` 0.8.3 ships `qwen4`, `qwen4_moe`, `qwen4_moe_text`, `qwen4_text` and the `qwen3*`/`qwen2*` families. It also handles text-only models |
| `mlx_vlm.server` startup | uvicorn/FastAPI. `--model` preloads in the background while `/health` already answers: `{"model_ready":false,"model_load_progress":{"stage":"evaluating_layers","completed_layers":1,"total_layers":40,...}}` then `"model_ready":true`. The Qwen4-35B took ~10 s (log: `Pre-loading` 03:16:18.8, `Language model ready.` 03:16:29.1) |
| Speed | Decode **48.9 tok/s** (`Decode completed: ... rate=48.9 tok/s`). The first request's prefill was 3.0 tok/s (35 tokens in 11.8 s, measured right after a reload). **Verified (M1):** served from the app, the first request after load prefilled at 8.0 tok/s (35 tokens in 4.3 s); the next, warm, at **285.6 tok/s** (35 tokens in 0.12 s). Decode 49.4–49.5 tok/s |
| Memory | Wired memory 3.1 GB idle → 42.2 GB serving. Process RSS stays ~3 GB because Metal buffers are wired, not resident. The app's existing wired-memory gauge (06 section 19) therefore shows MLX use correctly |
| Request quirk | **The request's `model` field is a load target.** `"model":"default"` unloaded the 33 GB model and tried to fetch `default` from Hugging Face (HTTP 400). Omitting `model` is a 422. Only the loaded path works. Most OpenAI clients send whatever model name they were configured with |
| Defaults to fix | `--host` defaults to `0.0.0.0`: the app must pass `127.0.0.1` unless Serve-on-LAN is on |
| Log formats | Python `logging`: `Prefill completed: request=… prompt_tokens=35 … rate=3.0 tok/s`, `Decode completed: request=… generated_tokens=68 … rate=48.9 tok/s`, `Decode progress: … rate=… tok/s`, `Uvicorn running on http://…`, failures as tracebacks plus `Failed to load model: …` |
| Expert offload | `--expert-cache-gb` bounds resident experts, but only for checkpoints converted with `mlx_vlm.moe_offload`, not ordinary MLX downloads |
| Install footprint | A venv with `mlx-vlm` 0.8.3 on Homebrew Python 3.15 is **1.0 GB**: `mlx` 244 MB (105 MB of it `mlx.metallib`), `transformers` 130, `pyarrow` 129, `scipy` 98, `pandas` 81, `cv2` 65, `mlx_vlm` 43, `numpy` 34, `mlx_audio` 29. `pyarrow`/`pandas`/`scipy` come from hard dependencies (`datasets`, `opencv-python`, `mlx-audio`) the server does not need for text/image chat |
| What does LM Studio use? | The same stack. A 3.6 MB Node bridge (`llm_engine_mlx_amphibian.node`) drives a bundled CPython 3.11 running LM Studio's `mlx_engine` (published at `github.com/lmstudio-ai/mlx-engine`) on `mlx` 0.32.5, **`mlx_vlm` 0.8.3** and `mlx_lm` 0.31.4.dev132, plus PyTorch (573 MB) for image preprocessing. ~1.1 GB for the current version, downloaded as an add-on (old versions kept). Not reusable as a server: no CLI, and its folder names change per update (`@46`) |
| Homebrew | `mlx-lm` has a formula (0.32.2). `mlx-vlm` has none |

## 2. Decisions

1. **Engine: `mlx-vlm`'s server only. `mlx-lm` is not added.** `mlx-vlm` runs the owner's largest
   model, which `mlx-lm` cannot. It covers text-only models too, and gives structured load
   progress over `/health`. A second MLX engine would add code, tests and size without
   adding a model we can run.
2. **Not considered further:** a Swift/C++ MLX server (every architecture would need porting
   from Python), LM Studio's engine (closed), or converting MLX → GGUF in the app (lossy: it
   quantizes twice).
3. **The planner stays GGUF-only.** MLX loads the whole model into unified memory. There is no
   layer/expert placement to plan except `moe_offload` checkpoints (M4). MLX models get a fit check
   (section 5).
4. **The `model`-field quirk is fixed in the launcher, not left to clients.** Recommended: a
   small Python launch module we ship (`giga_mlx_serve.py`). It imports `mlx_vlm.server`, adds
   middleware that rewrites every request's `model` to the loaded path, then runs uvicorn with our
   host and port. Any client then works with any model name, as it does with llama-server.
   **Verified:** `mlx_vlm.server.app` is importable. The launcher wraps it by replacing
   `uvicorn.run` before calling `mlx_vlm.server`'s own `cli.main()`, so the server's command line
   is unchanged. **`/v1/completions` does not exist in 0.8.3** (404, no legacy completions route).
   The text routes are `/chat/completions`, `/responses`, `/responses/input_tokens`,
   `/responses/compact`, `/messages` and `/messages/count_tokens`, each with and without `/v1`;
   the middleware pins `model` on all twelve. Answered with `"model":"gpt-4o"`, `"default"`,
   `"anything"` (chat), `"claude-whatever"` (`/v1/messages`), `"default"` (`/v1/responses`) and
   with no `model` at all. Image, audio, embedding and rerank routes keep the client's value. The
   fallback was not needed.
5. **Bundle the runtime in the app** (section 7, option A). This follows the app's convention: it
   ships everything it needs, and the built `.app` is self-contained and movable.
6. **GGUF and MLX copies of a model are separate rows.** Matching downloads by name is
   unreliable, and each copy has its own quant, size and settings.
7. **Unrunnable MLX folders are listed greyed out with the reason** (section 3), not hidden,
   so a model never silently disappears.
8. **Pin everything.** `mlx-vlm` is 0.x and changes quickly. The runtime is built from a lock
   file. Upgrading it is a deliberate change with the section 9 gates rerun, as with the server pin.

## 3. Model discovery

An **MLX model** is a folder holding `config.json` and `*.safetensors` (one file, or shards listed
by `model.safetensors.index.json`). The scanner already walks the configured folders and adds:

- **Engine detection:** a folder is MLX when `config.json` has a `quantization` (or
  `quantization_config`) object, or when it has safetensors and no GGUF. Unquantized
  Hugging Face folders run in MLX too.
- **Row fields** (`ModelEntry`), from `config.json` and file sizes alone (no MLX import):

  | Field | GGUF source today | MLX source |
  |---|---|---|
  | name | model stem | folder name |
  | path | first shard | the folder |
  | type | `general.architecture` | `model_type` (top level; see below) |
  | quant | `general.file_type` | `MLX 4-bit`, `MLX 4/8-bit` when per-layer overrides differ |
  | size | all shards | all `*.safetensors` |
  | experts | layout | `num_experts` (top level or `text_config`), 0 when absent |
  | files | shards | safetensors count |
  | projector | `mmproj` sibling | `vision_config` present |
  | draft, usage | finders | false (not supported for MLX) |

- **As built, type is the top-level `model_type`** (`qwen4_moe`), not `text_config.model_type`
  (`qwen4_moe_text`). The top-level value is what `mlx-vlm` resolves to pick its module and what
  the supported-architecture check tests, so the row shows the architecture that actually runs.
- **New fields:** `engine` (`GGUF`/`MLX`, the strings the Engine column shows) and
  `unsupportedReason` (empty when runnable).
  `unsupportedReason` is decided without loading weights or starting Python, the same way
  `mlx-vlm` decides (`mlx_vlm/utils.py`, `get_model_type` + `get_model_and_args`). It reads
  `config.json`'s `model_type` (or `speculators_model_type`), lowercases it, applies
  `MODEL_REMAPPING`, and checks that a module of that name exists under `mlx_vlm/models`.
  If none does, `mlx-vlm` itself fails with `Model type X not supported` before reading
  any weights. `scripts/build-mlx-runtime.sh` exports the module names (packages under
  `mlx_vlm/models` and `mlx_vlm/speculative/drafters`: 306 in 0.8.3) and the remapping table as
  `mlx-runtime/mlx_models.json` (`giga_mlx_serve.py --list-models`), which the scanner reads. A
  Python chosen in Settings has no such file, so the app runs `--list-models` with it once. Other reasons: no `model_type`, or a `model_file` entry
  (custom code that needs `--trust-remote-code`; not offered).
  This catches unsupported architectures only. A supported architecture can still fail to
  load (missing tokenizer, an unsupported quantization mode). That shows as a normal Failed run
  with the engine's message (section 4).
- **UI:** an Engine column/filter in the Models table. Unsupported rows are greyed out, their
  Serve is disabled, and a tooltip gives the reason. On Windows and Linux, MLX folders are skipped
  entirely.
- **Not listed:** `.cache/huggingface` working folders and folders without weights (an empty
  `bartowski/` today).

## 4. Launch path

Today `LaunchController::startServe` → `PlanJob` (worker) → `LaunchPreparer` → `ServerProcess`
with one `LogParser`. Making the engine a per-run choice:

| Piece | Change |
|---|---|
| `LaunchController` | `startServe` branches on the entry's engine. GGUF: unchanged. MLX: skip planning, assemble directly, start |
| `MlxLaunch` (new, built in `src/core/mlx/`) | Builds the argv and environment: `<runtime>/bin/python3 -I -B -u <Resources>/giga_mlx_serve.py --model <folder> --host 127.0.0.1\|0.0.0.0 --port <port> [mapped parameters] [extra args]`. Environment: no `PYTHONPATH`/`PYTHONHOME` leakage, `HF_HUB_OFFLINE=1` so a stray load target never downloads |
| `ServerProcess` | Takes the parser by engine (a `LogParser` interface: `LlamaLogParser` is today's class, plus `MlxLogParser`). Stop: SIGTERM, then kill after 5 s (uvicorn shuts down cleanly. The llama-server kill rule exists because of Windows consoles) |
| `MlxLogParser` (new) | `Uvicorn running on` → process up (not ready). `Prefill completed … rate=X tok/s` → prompt timing. `Decode completed … rate=X tok/s` → generation timing. `Failed to load model:` and a Python traceback's final line → the failure summary. Fixtures: the real lines captured in section 1 |
| `MlxHealthPoller` (new) | Readiness comes from `/health` rather than a log line. Polls every 500 ms from `Uvicorn running` until `model_ready:true`. `completed_layers/total_layers` → `LoadProgress`. A non-empty `preload_failures` → Failed with its message. Timeout 10 min |
| `ServerExit` | Python exit codes: 1 with a traceback → crash text from the summary. Missing runtime → "The MLX engine is missing from this app; rebuild with scripts/build-mlx-runtime.sh" |
| `ModelConfigStore` | Unchanged: keyed by path (a folder path for MLX) |

## 5. Parameters and the fit check

The Model Config window shows a reduced form for MLX models. Mapping of today's keys:

| Key | MLX |
|---|---|
| `ctx` | `--max-kv-size`. **Verified: a hard limit, like llama.cpp's `-c`.** With `--max-kv-size 64`, `/health` reports `configured_context_limit: 64`, and a 120-word prompt is refused with `"Protected conversation exceeds the available context budget."`; short prompts answer. Labelled "Context" in the UI |
| KV quantization (from `extra` today) | `--kv-bits`: the form offers 16-bit (off), 8 and 4; 3.5 (TurboQuant) goes in Extra args |
| `ubatch` | `--prefill-step-size` (closest equivalent) |
| `vision` / `mmproj` | Automatic: vision loads when the model has `vision_config` |
| `mtp` | `--draft-kind mtp` when the model supports it. Not verified; hidden, as planned |
| `extra` | Appended verbatim, as today |
| `gpus`, `headroom`, `margin`, `mmap`, `per_expert`, `record_usage` | Hidden (llama.cpp placement only) |
| port, Serve on LAN | App-wide, as today |

**Fit check:** before Serve and live in the config window, compare weight bytes + KV estimate
(`2 × layers × kv_heads × head_dim × ctx × bytes`, from `config.json`) with the Metal working set
the app already reads (`MTL0` line, 06 section 19). Show one line: "Fits: 33.1 GB of 51.8 GB",
or a warning that the model may swap. This advises and never blocks; the owner may know better.

**Measured (M3):** for the Qwen4-35B at 32K context, 16-bit KV, the line reads "Fits: 33.7 GB of
51.8 GB" (GB here are GiB: 33.1 weights + 0.6 KV; working set from Metal). Wired memory rose from
3.90 GiB idle to a 41.14 GiB peak during a 568-token answer: **37.2 GiB in use, so the estimate is
9.5% low**. That is inside the 10% gate, but it errs on the unsafe side. The gap (~3.5 GiB) is
activations and MLX's buffer cache, which the formula leaves out. Not changed: one measurement is
not enough to fit an overhead term. If a model near the working-set limit swaps while the line
says "Fits", add a margin here first.

## 6. Monitor and memory

No change. MLX buffers are wired memory, so the wired-memory gauge (06 section 19) already shows
MLX use. Measured: 3.1 → 42.2 GB while serving the 33 GB model. **As built (M1):** MLX wires
its buffers only while it computes. Wired memory was 3.9 GiB idle with the 35B loaded, peaked at
41.1 GiB during a 568-token answer, and fell back to 3.9 GiB when the request ended. Tok/s readouts come from the MLX
parser. Uptime, URL copy and tray state come from `LaunchController` unchanged.

## 7. Bundling the MLX runtime

| Option | Size | Pros | Cons |
|---|---|---|---|
| **A. In the app** (`Contents/Resources/mlx-runtime`): python-build-standalone CPython + pinned wheels | +0.5–0.9 GB (**measured: 538 MB; the app is 704 MB**) | Self-contained, movable (the owner's stated requirement), offline, one version tested | Big app; every `.so` must be signed (notarization later needs hardened-runtime entitlements, **VERIFY**) |
| B. Installed on demand into `~/Library/Application Support/giga-strata/mlx-runtime` | App stays 160 MB | Small download for GGUF-only users | Needs network on first MLX serve; a second thing to version; not self-contained |
| C. User-provided Python (Settings path, like the server override) | 0 | Trivial; good for development | Not a product answer: breaks on version drift |

**Decision: A** (decision 5), with C kept as a developer override (Settings → "MLX Python", mirroring
the llama-server override). Trimming: install `mlx-vlm` with `--no-deps`, then only what
`mlx_vlm.server` imports for text and image chat (`mlx`, `transformers`, `tokenizers`, `numpy`,
`Pillow`, `jinja2`, `sentencepiece`, `fastapi`, `starlette`, `uvicorn`, `pydantic`, `httpx`,
`safetensors`, `huggingface_hub`, `llguidance`?). Drop `datasets`/`pyarrow`/`pandas`/`scipy`,
`opencv`, `mlx-audio` unless an import test needs them. **Verified** by adding packages one at a
time until `import mlx_vlm.server` worked, then serving both owner models (text chat, and an image
chat on the Qwen4-35B). Result: 43 packages, listed with hashes in `packaging/mlx-runtime.lock`.
Differences from the guess above: **`mlx-audio` is needed** (`mlx_vlm/server/audio.py` imports
it at start-up; installed without its own dependencies), and so are `requests`, `urllib3`,
`truststore`, `cryptography`/`cffi`, `opentelemetry-api` and `httpx` (imported by `mlx_vlm` or
`huggingface_hub` at start-up), plus `charset-normalizer` to silence a `requests` warning in
every run log. **Not needed:** `sentencepiece`, `llguidance`, `opencv`, `datasets`, `scipy`,
`pandas`, `pyarrow`, `sounddevice`, `miniaudio`, `kernels`, `typer`, `websockets`.

New script `scripts/build-mlx-runtime.sh` (as built):
1. Download the python-build-standalone `aarch64-apple-darwin` `install_only_stripped` build
   the lock names (CPython **3.13.18**, release 20261201), and check its sha256 against the lock.
2. `pip download --require-hashes` the locked wheels for `macosx_14_0_arm64`/`macosx_11_0_arm64`/
   `any` only, so each pin resolves to its one hashed file, then
   `pip install --no-deps --require-hashes --no-index`. Remove `pip`, `ensurepip`, Tk/IDLE, the
   headers and pip's console scripts (their `#!` lines hold the build path).
3. Drop absolute `LC_RPATH`s that wheels keep from their CI machines (Pillow's `libjpeg` had
   `/Users/runner/...`) and re-sign that file.
4. **Compile all `.pyc` (`--invalidation-mode unchecked-hash`) instead of stripping
   `__pycache__`**: the app runs Python with **`-B`**, so nothing is ever written into the signed
   `.app` and imports stay fast. Copies keep the `.pyc` valid whatever happens to file times.
5. Generate **`mlx_models.json`** (not `.txt`): the model types and `MODEL_REMAPPING`, from
   `giga_mlx_serve.py --list-models`. The scanner needs the remapping table as well as the names.
6. The result, `build/mlx-runtime`, is reused until the lock or the script changes.
   `build.sh` runs the script on macOS and `ditto`s the runtime into the bundle before signing. The
   self-containment gate covers the runtime's `.so`/`.dylib` files and executables (61 Mach-O
   files) and skips its ~17,000 Python sources. It now also ignores a library's own install name
   (`otool -D`), which `otool -L` lists but is not a load; wheels leave theirs as CI paths.

## 8. Tests

- **Scanner:** fixture folders (quantized MLX, mixed-bit MLX, unquantized HF, an unsupported
  `model_type`, weights-less folder), row field values, GGUF rows unchanged.
- **`MlxLogParser`:** the captured lines from section 1 → events and summary.
- **`MlxHealthPoller`:** JSON fixtures for loading/ready/failure, and the timeout.
- **`MlxLaunch`:** argv/env for loopback vs LAN, parameter mapping, extra args, `HF_HUB_OFFLINE`.
- **`LaunchController`:** an MLX run against a fake server. `tests/tools/fake_mlx_server` is a
  small Qt HTTP stub: `/health` progress then ready, and the log lines.
- **Goldens:** untouched, since the GGUF path does not change. CI: the macOS job runs the new
  tests. A runtime smoke test (import + `/health` against the 0.5B model) runs locally only,
  because CI runners have no model.

## 9. Phases and exit gates

| Phase | Work | Exit gate |
|---|---|---|
| **M0** | Discovery (section 3): engine detection, MLX row fields, supported-arch list, Engine column, greyed unsupported rows | Both owner MLX models listed with correct type/quant/size/experts. Tests green on all 3 OSes. Windows/Linux list no MLX rows |
| **M1** | Launch path (section 4) using option C (Settings → MLX Python) | From the app: Serve the Qwen4-35B, Ready with load progress, chat from an OpenAI client using an arbitrary model name, tok/s shown, Stop frees wired memory. Same for the 0.5B |
| **M2** | Bundled runtime (section 7), gate extended | A fresh `rm -rf` build copied to /Applications serves both models with no Python on PATH. `codesign --verify --deep --strict` passes. Recorded app size |
| **M3** | Parameters and fit check (section 5) | `ctx`, KV bits and prefill step reach argv. Fit line matches measured wired memory within 10%. Unsupported/verify-only options hidden |
| **M4** (optional) | `moe_offload` checkpoints with `--expert-cache-gb` planned like GGUF experts | A model larger than the working set serves via expert offload |

## 10. Risks and VERIFY list

1. **`model` field rewrite** (decision 4): depends on `mlx_vlm.server`'s internals. Pin, and
   test on every runtime upgrade.
2. **`--max-kv-size` semantics:** verified as a hard context limit (section 5), so "Context" is
   the honest label.
3. **Cold prefill** measured at 3 tok/s right after a reload. Warm prefill measured at 285.6 tok/s
   (section 1); only the first request after a load is slow.
4. **Memory beyond the working set:** MLX does not tier to SSD for ordinary checkpoints. An
   oversize model swaps or is killed. The fit check warns, and `ServerExit` must explain a
   killed (SIGKILL/jetsam) run.
5. **Bundle size and signing:** 61 Mach-O files in the runtime. Ad-hoc signing with
   `codesign --deep` passes `codesign --verify --deep --strict`, and the app serves from
   /Applications. Notarization (hardened runtime, and whether Python needs
   `com.apple.security.cs.disable-library-validation`) is still **not verified**: there is no
   Developer ID in v1.
6. **Licenses:** `mlx`/`mlx-lm`/`mlx-vlm` MIT, `transformers` Apache-2.0, CPython PSF.
   Add them to the About window's notices.
7. **Upstream churn:** `mlx-vlm` 0.x. Its CLI and log lines may change. The parser keys only on
   the stable prefixes in section 1, and the fixtures catch drift.

## 11. Open questions (owner)

None blocking. Bundling, separate rows, greyed-out unsupported folders and `mlx-vlm` only are
decided (section 2). The app size after trimming is 704 MB (section 12), under 1 GB.

## 12. Implementation status (2026-12-07)

Built on branch `macos-review-fixes`, not pushed. Evidence per phase:

| Phase | State | Evidence |
|---|---|---|
| **M0** | Done (macOS); Windows/Linux by construction only | Both owner MLX folders listed from the app: `Qwen2.5-0.5B-Instruct-MLX-4bit` MLX · qwen2 · MLX 4-bit · 0.3 GB · 1 file; `Qwen4-35B-A3B-Uncensored-MLX-AD-4bit` MLX · qwen4_moe · MLX 4/8-bit · 33.1 GB · 256 experts · 7 shards. The GGUF row is unchanged. Unit tests: `test_mlx_model_reader`, `test_mlx_support`, plus `test_mlx_library` (fixture tree with a GGUF, both kinds of MLX folder, an unsupported `nosuch_arch`, a `.cache` working copy, a weights-less folder; no-engine reason). The scanner and Serve path are `#ifdef Q_OS_MACOS`; elsewhere `test_mlx_library` expects the GGUF row only. **Not run on Windows or Linux** (no CI, no push): those builds compile by construction, not by evidence |
| **M1** | Done | Driven in the real app through the accessibility API (clicks only), with Settings → MLX Python set to an mlx-vlm 0.8.3 venv. 0.5B: Serving after ~1 s, chat with `"model":"gpt-4o"` answered, status bar 276.7 tok/s, prompt 489.7 tok/s, Stop ended the engine and closed the port. 35B: load progress over `/health` (`evaluating_layers 21/40` at 5 s), ready at 13 s, chat with `"model":"default"` answered, decode 49.5 tok/s, warm prefill 285.6 tok/s, Stop ended the engine and wired memory went back to 3.86 GiB. Run logs in `~/Library/Logs/giga-strata/server-run-*.log` hold the `[LAUNCHER] Executing command` line, the engine log and `Stopped.`. `test_mlx_launch_controller` (fake engine) covers progress, speeds, argv, a failed preload and a missing runtime |
| **M2** | Done | `rm -rf build` then `PIP_NO_CACHE_DIR=1 scripts/build.sh release`: configure, build, deploy, server, MLX runtime (Python and 43 wheels re-downloaded and hash-checked), self-containment and sign all SUCCESS. `codesign --verify --deep --strict` passes. **App 704 MB** (runtime 538 MB). Copied to `/Applications` (old copy deleted first, then `ditto`), started with `env -i PATH=/var/empty`: the 0.5B and the 35B both served from `Contents/Resources/mlx-runtime/bin/python3` and answered chats with arbitrary model names; the signature was still valid afterwards (nothing written into the bundle) |
| **M3** | Done | ctx 8K, KV 8-bit set in the config window and saved; prefill step 256 set in the saved config file (the form's number field could not be committed without synthetic keystrokes). Serve ran `--max-kv-size 8192 --kv-bits 8 --prefill-step-size 256`, and `/health` reported `configured_context_limit: 8192`. Fit line 9.5% under measured wired memory (section 5). GGUF-only options (memory split, GPUs, experts, advanced, MTP, projector) are hidden for MLX rows. `test_mlx_launch`, `test_mlx_fit` |
| **M4** | Not started | Optional; skipped |

**After release (v0.2.1): `/v1/models`.** mlx-vlm's own answer was the bare folder path (which
exposed the home folder over Serve on LAN) with `loaded`/`reasoning_efforts`, plus anything in
the Hugging Face cache. `giga_mlx_serve.py` now answers GET `/models` and `/v1/models` itself in
llama-server's shape: `id` is the folder name; `owned_by`; `architecture` (text, plus image and
video when the model has them); `meta` with `n_ctx` (`--max-kv-size`, else the training
context), `n_ctx_train`, `n_vocab`, `n_embd`, `n_params` and `size`; and the Ollama-style
`models` list with `capabilities` and `format: mlx`. Built once at start-up from `config.json`
and the safetensors headers (no weights read). `n_params` unpacks quantized weights
(32 / bits values per uint32, per-module bits). It is 494,032,768 for the Qwen2.5-0.5B, the
published count, and 55.96B for the Qwen4-35B, whose 128 n-gram embedding shards per layer
(~20B) are real parameters that the name leaves out.

Tests: 51 pass (42 before: the 9 new are the seven core `test_mlx_*` tests, `test_mlx_library`
and `test_mlx_launch_controller`). `golden_test` passes and is unchanged.

**Deviations from this plan, as built:**
- No `/v1/completions` route exists in mlx-vlm 0.8.3; the middleware covers the twelve text
  routes that do exist (decision 4).
- Row type is the top-level `model_type`, not `text_config.model_type` (section 3).
- `MlxLaunch` and the other core pieces live in `src/core/mlx/`, not `src/core/launch/`.
- `LaunchController` stayed under 250 lines by moving Serve's prepare step to `RunStarter` and
  run-log writing to `LaunchLog`. Model deletion moved to `ModelFiles`; an MLX folder goes to
  the Trash instead of being deleted.
- The resource is `mlx_models.json`, not `mlx_models.txt`, and the launch adds `-B`, with
  precompiled `.pyc` instead of stripped `__pycache__` (section 7).
- `--max-kv-size` turned out to be a hard limit, not a rotating cache (section 5).
- The fit formula is unchanged although it reads 9.5% low (section 5).

**Not verified:** Windows and Linux builds; notarization and hardened runtime; MTP drafts on MLX;
the About window's license notices for the runtime (risk 6) are not added yet.
