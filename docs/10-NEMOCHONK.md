# NemoChonk Nano 95B A7B Preview — Windows, 2026-12-17

Tested with two RTX 5090s and a Core Ultra 9 285K. Use the server from
[llama.cpp PR 35025](https://github.com/ggml-org/llama.cpp/pull/35025),
commit `374b0e32a84b8d34a7c839bdf9bc000312013628` (MSVC Release, CUDA 13,
SM 120). Select this server in Settings or deploy it separately. The standard
release server pin predates NemoChonk. This pairing is for text, not vision.

Download both parts and select the first. Both SHA-256 hashes matched the Hub.

```powershell
$repo = 'ox-ox/NemoChonk-Nano-95B-A7B-Preview-GGUF'
foreach ($i in 1,2) {
    hf download $repo "NemoChonk-Nano-95B-A7B-Preview-BF16-MXFP4-MTP-0000$i-of-00002.gguf" --revision 68a3cc45bbf9ea179e07087cdac0dc6d8e30d445 --local-dir N:\models\NemoChonk-Nano-95B-A7B-Preview --max-workers 1
}
```

Profile: GPUs 0,1; context 16384; micro-batch 512; flash attention on;
extra `-np 1 -t 8 --jinja --no-repack`. MTP uses one embedded draft token
without a separate `-md` file. At 768 MiB margin the planner placed all 28
expert layers in VRAM. After inference the GPUs had 3107 and 2749 MiB free.

Run `python scripts/bench-nemochonk.py` from the project root with the model
served on localhost:1234. The code prompt includes project source so its
length can change. These samples used 6309 input tokens, zero cached tokens,
low reasoning effort and greedy sampling. Timings exclude server startup.

| MTP | Margin MiB | Expert layers on GPU | Prompt tok/s | Generated tok/s | Generated tokens | First visible | Total |
|---|---:|---:|---:|---:|---:|---:|---:|
| Off | 1536 | 28 | 3763 | 109.5 | 567 | 5.50 s | 7.04 s |
| On | 1536 | 27 | 2208 | 104.8 | 363 | 4.95 s | 6.37 s |
| On | 768 | 28 | 4310 | 133.9 | 362 | 3.11 s | 4.23 s |

Single completed runs, not averages. The baseline was repeated after an
initial 512-token cap truncated the answer. Decode counts include reasoning;
output lengths differed. All completed reviews recovered the ticket ID,
corrected the upper bound and provided three boundary tests. The final
profile accepted 165/196 draft tokens, answered Paris and emitted a structured
`get_weather` call with `city=Paris`. The benchmark does not execute the tool.

## 1,048,576-token slot

Use micro-batch 128, 768 MiB margin, embedded MTP and
`-np 1 -t 16 --jinja --no-repack --no-op-offload -ctk q8_0 -ctv q8_0`.
The server confirmed the full slot. The planner budgets F16 caches even for
these Q8 overrides: 22 of 28 expert layers on GPU, six in system memory.
It estimated 11.1 GiB of host weights with 107.4 GiB available, so SSD
streaming was unnecessary. The main attention and indexer caches went from
10 GiB to 5.3125 GiB with Q8; the draft cache stayed at 1 GiB.

On the same 6309-token review the F16 run generated 73.1 tok/s (21.71 s
to visible output), Q8 72.1 tok/s (21.79 s). Both passed chat, code and tool
checks. Q8 recovered the early key in a 26,670-token synthetic log in
65.06 s. Use `python scripts/bench-nemochonk-context.py` to test a full
million-token input separately; this occupies the only slot for an extended time.

The Q8 run processed 1,000,044 input tokens (zero reused) in 3378.79 s
at 295.98 tok/s. It returned all three keys in order from records 00013,
42000 and 84000. First visible output arrived at 3384.94 s and the request
finished in 3385.34 s (56 min 25 s). Decode was 45.77 tok/s over 99 tokens
including reasoning; 45 of 53 draft tokens were accepted. This was one
synthetic retrieval test, not a million-token code review.

## RAM budget and SSD streaming

Apply `scripts/nemochonk-ram.patch` with `git apply` in the pinned llama.cpp
checkout, then rebuild `llama-server` and its DLLs. Use the same server for
preview and launch. The app checks its help for `STRATA_MOE_RAM_MIB`.
Manual overflow uses whole-layer placement, `-lm auto`, a 2048 MiB GPU
expert cache, and direct I/O for tensors outside the budget. Do not add
load-mode or MoE cache flags in Extra args. Auto needs no patch.

In **Serving → Parameters → Advanced**, enable RAM offload. RAM allocation
uses 1024 MiB per GB; Auto uses available RAM with space left for the OS.
The manual limit is for offloaded expert weights, not total RAM or OS file
cache. The engine uses whole tensors, subject to device registration limits;
on Windows it can use pageable mapped weights when registration fails.
Disabling SSD streaming blocks a manual overflow. Disabling RAM offload
requires all experts in VRAM, not necessarily embeddings or runtime buffers.

With the 1M Q8 profile, a 6 GB limit routed 5712 MiB of expert tensors
through pageable RAM and 8.77 GiB through the direct reader (including draft
weights). The 6763-token review finished in 80.69 s, 116.5 prompt tok/s and
36.7 decode tok/s. N: averaged 2258 MB/s over 14 seconds. Chat and tool calls passed.
Auto on the same 6763-token input used RAM without SSD streaming, processed
447.4 prompt tok/s and generated 73.7 tok/s, finishing in 21.07 s. Response
lengths differed (828 vs 434 generated tokens). With the manual limit set
to zero the server reported zero RAM-backed expert uploads and 14.34 GiB
on the direct reader; the chat smoke test returned Paris.

## SSD-only offload (earlier test)

The million-token retrieval above used RAM, not direct SSD reads. On the
tested Windows CUDA build, use **RAM allocation = 0** and enable **SSD streaming**
for NemoChonk. Use the Q8 profile above without `--no-op-offload`. The earlier
Force SSD prototype used `-lm mmap --moe-cache-mib 2048` and `LLAMA_MOE_CACHE_DIRECT_IO=1`
when there are host expert layers. Check the server log for `direct I/O on`
and `reading the uploaded experts with direct I/O`; mmap alone can be cached.
Choose Auto for normal RAM-first placement with automatic SSD fallback.

With the 1,048,576-token slot, the planner placed 20 expert layers on GPUs
and 8 on SSD. N: reads averaged 3,775 MB/s over 20 seconds of inference,
peaking at 4,117 MB/s. Chat, tool calling and a 6,600-token review passed.
The review processed 78.9 input tok/s and generated 31.7 tok/s, with first
visible text at 101.89 s and completion at 106.99 s. This review used updated
source, so the prompt and answer lengths differ from the RAM run.
