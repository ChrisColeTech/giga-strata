<p align="center">
  <a href="https://github.com/ChrisColeTech/giga-strata"><img src="docs/images/readme/banner.png" alt="Giga Strata" width="100%"></a>
</p>

<p align="center">Run 100 GB Mixture-of-Experts models on your own GPUs: Giga Strata plans where every part of the model goes, then serves it with llama.cpp.</p>

<p align="center">
  <a href="https://github.com/ChrisColeTech/giga-strata/releases/latest"><img src="https://img.shields.io/badge/Download-latest-4fc1a8" alt="Download"></a>
  <a href="https://github.com/ChrisColeTech/giga-strata/actions/workflows/release.yml"><img src="https://github.com/ChrisColeTech/giga-strata/actions/workflows/release.yml/badge.svg" alt="Release"></a>
  <img src="https://img.shields.io/badge/Windows-10%20%2F%2011-4fc1a8" alt="Windows 10 / 11">
</p>

<p align="center">
  <a href="#install">Install</a> •
  <a href="#getting-started">Getting started</a> •
  <a href="#build-from-source">Build from source</a> •
  <a href="#credits">Credits</a>
</p>

<p align="center">
  <img src="docs/images/readme/hero.gif" alt="Giga Strata setting Qwen4-35B-A3B to a one-million-token context, serving it on two GPUs and generating at 180 tokens per second" width="100%">
</p>

> [!IMPORTANT]
> No models are included. Bring your own GGUF files; split sets, MTP drafts and vision projectors are found next to them.

## Key features

- **Plans the memory for you.** Reads each model's GGUF header and splits it across your GPUs, system RAM and SSD,
  budgeting the KV cache, compute buffers, MTP drafts and vision projectors.
- **Live re-planning.** Change the context, the GPUs or any parameter and the memory split updates before
  anything loads.
- **Per-expert placement.** Record which experts a model routes to, then keep the busiest ones in VRAM.
- **Serves an OpenAI-compatible API** with a bundled `llama-server`, with speed, VRAM and the server log in view.

## Install

Download for Windows, unzip it anywhere and run `giga-strata.exe`. There is nothing else to install: the
`llama-server` it runs comes in the download.

| OS | Download |
|---|---|
| **Windows&nbsp;10&nbsp;/&nbsp;11** | [x64&nbsp;(.zip)](https://github.com/ChrisColeTech/giga-strata/releases/latest) |

You need one or more NVIDIA GPUs with a driver that supports CUDA 13 (the bundled server is built for the RTX 50
series), and enough RAM or SSD space for the part of the model that does not fit in VRAM.

## Getting started

1. **File > Model folders…** and add the folders that hold your GGUF files.
2. Open a model's **Model config** (the gear on its row), set the context and GPUs and watch the memory plan.
   **Save**.
3. Press **Serve**.
4. Point any OpenAI-compatible client at the URL on the **Serving** screen.

Each model keeps its own parameters. Every run's server log is saved in `logs\` next to the app.

## Build from source

With Visual Studio 2022 (C++ workload) and Python 3.12:

```bat
git clone https://github.com/ChrisColeTech/giga-strata
cd giga-strata
scripts\setup.bat
scripts\build.bat release
start.cmd
```

`setup.bat` installs Qt 6.8.3 once; `build.bat` builds, deploys Qt and packages the server into
`build\release\bin`. `scripts\run-tests.bat` runs the unit and golden parity tests. The bundled server is built
from a llama.cpp fork with the planner's extra flags (`--moe-hot`); without it, point **File > Settings > Server**
at any `llama-server.exe`. Toolchain, scripts and design: [docs](docs/).

## Credits

Serving is [llama.cpp](https://github.com/ggml-org/llama.cpp)'s `llama-server` (MIT). The interface is
[Qt](https://www.qt.io/) 6 (LGPL v3), with [Lucide](https://lucide.dev/) icons (ISC) and
[VS Code codicons](https://github.com/microsoft/vscode-codicons) (CC BY 4.0).
