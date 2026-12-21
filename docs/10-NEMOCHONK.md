# NemoChonk Nano 95B A7B Preview — Windows, 2026-12-17

Use the bundled server. If you previously selected an older external server,
clear that override in File > Settings > Server. The fork integrates
[llama.cpp PR 35025](https://github.com/ggml-org/llama.cpp/pull/35025)
through `374b0e32a84b8d34a7c839bdf9bc000312013628`, the revision used for
the benchmarks below (two RTX 5090s, Core Ultra 9 285K, MSVC Release,
CUDA 13, SM 120). These tests cover text, not vision.

For the early text-only NemoChonk GGUF template (including Uncensored
Q3_K_M), the bundled server uses the v15 template for reasoning and tools.
No template file or special launcher is needed. Explicit template overrides
still take precedence.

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

The RAM budget is built into the pinned fork. Use the same server for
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

## AtomicChat Q3_K_M comparison

### Q3 versus IQ3

**Q3 in these benchmarks means Q3_K_M. We did not test IQ3.** Both are
called 3-bit, but they encode weights differently. Q3_K_M is a mixed
K-quant preset that uses higher precision for selected tensors. IQ3 variants
such as IQ3_S and IQ3_XXS encode groups of weights with a codebook.

For a 256-weight block, including scales and other encoding overhead:

| Tensor format | Bytes per block | Bits per weight |
|---|---:|---:|
| Q3_K | 110 | 3.44 |
| IQ3_S | 110 | 3.44 |
| IQ3_XXS | 98 | 3.06 |

These are [tensor block sizes](https://github.com/ChrisColeTech/llama.cpp/blob/bdd09c18f0417bdf794e3da17c7fe280d8cbb9e3/ggml/src/ggml-common.h#L340-L452),
not whole-model averages. Equal block sizes do not imply equal file sizes,
speed or accuracy. The results below cannot tell us whether IQ3 would save
VRAM or preserve answer quality on NemoChonk.

### Tested Q3_K_M profile

Tested `AtomicChat/NemoChonk-Nano-95B-A7B-Preview-GGUF` revision
`33135485d074dfb14ae97e65f0c42b35b320fa89`, file
`NemoChonk-Nano-95B-A7B-Preview-Q3_K_M/NemoChonk-Nano-95B-A7B-Preview-Q3_K_M.gguf`.
Verified SHA-256 `2aa9ec382b285157a400cc46cc219fb787c8f80e2df9d83e6e0afe3b2da75b2d`.
Used the same PR 35025 server with the RAM-budget patch, Q8 K/V, 16 threads,
768 MiB margin, one slot, context 1000000 (server padded to 1000192).
Q3 used the v15 template exported from the MXFP4 server's `/props` via
`--chat-template-file`. All 28 Q3 expert layers were GPU-resident.

Same 6763-token review, no prompt reuse, one sample per profile:

| Profile | Micro-batch | Input tok/s | Decode tok/s | Generated tokens | First visible | Total |
|---|---:|---:|---:|---:|---:|---:|
| BF16/MXFP4 with MTP | 1024 | 679 | 38.3 | 468 | 18.33 s | 22.21 s |
| Q3_K_M without MTP | 128 | 3069 | 155.7 | 518 | 4.65 s | 5.60 s |

This compares working profiles, not quantization alone. Q3 passed short chat,
code review and structured tool calling, then retrieved three keys in order
from 34793 input tokens in 11.77 s. The million-token retrieval above was
only tested on MXFP4.

### Q3_K_M on one versus two RTX 5090s

Same Q3 settings and 6763-token input as above; only the GPU selection
changed. One sample per configuration, zero cached prompt tokens.

| GPUs | GPU expert layers | Input tok/s | Decode tok/s | Generated tokens | First visible | Total |
|---|---:|---:|---:|---:|---:|---:|
| 0 | 11/28 | 224.8 | 56.8 | 587 | 37.82 s | 40.47 s |
| 0,1 | 28/28 | 3068.8 | 155.7 | 518 | 4.65 s | 5.60 s |

`CUDA_VISIBLE_DEVICES=0` left 17 expert layers on the CPU (25.6 GiB host
model buffer), without SSD streaming. Chat, code review and tool calling
passed. Both runs reserved a 1M context; neither filled it.

### Paired quality evaluation

Run `python scripts/quality-nemochonk.py LABEL --groups js crux math tools qualified 32k 128k 512k 998k`
with `requests` and `mini-racer` installed, using a fresh label per profile.
Results resume from `logs/nemo-eval/LABEL.jsonl`. Use `--port` for a non-default server.
Both profiles used two GPUs, context 1000000, Q8 K/V, micro-batch 128,
the same v15 template, low reasoning effort, temperature zero and no prompt reuse.
MXFP4 used one MTP token and six host expert layers; Q3 used neither.

| Test | Q3_K_M | BF16/MXFP4 |
|---|---:|---:|
| MultiPL-E HumanEval JS, executable tests | 27/30 | 27/30 |
| CRUXEval Python output prediction | 19/20 | 18/20 |
| GSM8K numeric answers | 19/20 | 19/20 |
| Tool arguments, short repository names | 16/20 | 16/20 |
| Same patterns, owner/repository names | 20/20 | 16/20 |
| Total, excluding retrieval | 101/110 in 184.5 s | 96/110 in 358.8 s |

Each retrieval prompt requested three ordinary hexadecimal values from a
log of similar records. At 32K, 128K, 512K and 998K respectively, Q3 returned
3, 2, 1 and 0 correct values; MXFP4 returned 3, 2, 0 and 0. This is harder than
finding distinctive named markers in the earlier million-token test.
One run per case, repeated tool patterns and one log per length limit generalization.

## NemoChonk Flash 422B A24B IQ3_XXS (2026-12-21)

Tested `Xylolabs/NemoChonk-Flash-422B-A24B-Preview-GGUF`, folder `IQ3_XXS` (four shards,
163.2 GiB, sizes matched the repository MANIFEST), with server `340456c0be59`, two GPUs,
context 32768, Auto micro-batch and Auto RAM allocation. The file has no draft block.

Each token reads about 2.9 GiB of expert weights and 22% of the model fits in 64 GiB of
VRAM, so this model depends on the GPU expert cache. Same `bench-nemochonk.py` code review
(about 7000 input tokens), one sample per profile:

| Profile | Experts | Input tok/s | Decode tok/s |
|---|---|---:|---:|
| Auto before this change | 7 whole layers in VRAM, rest mmap | 13 (stopped) | not reached |
| Manual RAM allocation before this change | 7 whole layers in VRAM, 2048 MiB cache | 59.9 | 3.4 |
| Auto now | 32709 MiB cache over all layers, 102.5 GiB RAM, 44.2 GiB SSD | 57.1 | 9.7 |

The 2048 MiB cache held 0.9 tokens' worth of host experts, so nearly every token uploaded
its experts again. The planner now gives the whole-layer VRAM to one cache when the fixed
cache would hold under four tokens' worth. Micro-batch 128 with a 768 MiB margin allowed a
42000 MiB cache and 12 to 14 tok/s on repeated topics, 6 to 10 on a new one.

Chat, code review and tool calling passed. A quality run was stopped after 28 paired cases:
Flash 26/28 against 25/28 for Nano Uncensored Q3_K_M on the same cases (GSM8K 9/10 and
9/10, CRUXEval 10/10 and 8/10, tool arguments 7/8 and 8/8). On `--count 100` the Nano
scored 275/300 at about 150 tok/s. Too few cases to separate the models; the Nano stays
the working model on this machine.
