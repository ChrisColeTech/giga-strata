# DeepSeek V4.1 Flash 1214: IQ2, IQ3 and Q3 on two RTX 5090s

2026-12-14, Windows, Core Ultra 9 285K, 4 × 32 GiB DDR5 running at 4400 MT/s,
2 × RTX 5090 32 GiB, Samsung 990 EVO Plus NVMe. Giga Strata base `a9d6b83`,
llama.cpp `6db3c578` (MSVC Release, CUDA 13, SM 120a) with `scripts/deepseek41-ssd.patch`.

## CPU expert replay

**Q3_K_M took less CPU time at all four thread counts.** With 16 threads it
used 22.6% less time than IQ3_XXS. The fastest short run for both was 20 threads.
These are milliseconds for three expert projections, not tokens per second.

| CPU threads | Xylolabs IQ3_XXS (ms) | Merve Q3_K_M (ms) |
|---:|---:|---:|
| 12 | 2.208 | 1.593 |
| 16 | 1.770 | 1.370 |
| 20 | 1.422 | 1.198 |
| 24 | 1.823 | 1.353 |

Each cell is the median of 10 batches of 25 GGML graph executions after two
warmup batches, alternating which quant runs first. One token, block 5, experts
0–5, `ggml_mul_mat_id` for gate, up and down. Real quantized weights, identical
seeded random inputs per projection. Output correlations across quants:
gate 0.9695, up 0.9699, down 0.9873 (sanity check, not a quality evaluation).
Weights were in memory before timing; the IQ3 download was running concurrently.
This excludes routing, nonlinearities, attention, GPU transfers, Engram, page
faults from streaming a full model, and sustained thermal effects.

### Reproduce from the repository root

Use Python with `gguf`, `requests` and `numpy`, and the matching x64 GGML
DLLs. The script reads local IQ3 shards and fetches only the required Q3
byte ranges (about 101 MB per invocation). Run sequentially.

```powershell
foreach ($t in 12,16,20,24) {
    python scripts/bench-deepseek41.py ..\giga-strata-ds41\server N:\models\DeepSeek-V4.1-Flash-1214\IQ3_XXS --threads $t
}
```

## Weight layout and limits

| GGUF | Total GB | Excluding Engram GB | Gate/up | Down |
|---|---:|---:|---|---|
| [Xylolabs IQ3_XXS](https://huggingface.co/Xylolabs/DeepSeek-V4.1-Flash-1214-GGUF/tree/d684f2c6d12e98ed53ec91d73fea3ebafeb832aa/IQ3_XXS) | 310.30 | 225.81 | IQ3_XXS | IQ3_S |
| [Merve Q3_K_M](https://huggingface.co/merve/DeepSeek-V4.1-Flash-1214-GGUF/tree/611f670c5b215d9c34e002cbcc31c5b9807c3db1/Q3_K_M) | 347.43 | 262.95 | Q3_K | Q4_K (38 layers), Q5_K (2) |

Both contain an 84,482,513,500-byte Q3_K `per_layer_token_embd.weight`.
Xylolabs puts it in shard 10. Load shard 1 with all ten present. No separate
Engram download. `--lazy-mode on` keeps the table host-mapped and fetches
rows as needed. This is separate from `ngram-mod` speculative decoding.

## Full-server comparison

Run `python scripts/bench-deepseek41-server.py --runs 3` against port 1234.
37 prompt tokens, 64 generated, greedy, no prompt reuse (`cache_n=0`).
8192 context, batch 2048, micro-batch 512, one slot, flash attention, mmap,
lazy mode, no repacking, no draft, both GPUs. Numbers below are decode tokens/s;
wall time includes prompt processing. The first request is after a server
restart, **not** a controlled cold disk cache. Repeating the prompt lets
Windows reuse mapped expert pages. Different placements can change the output.

| IQ3 configuration | GPU expert layers | First | Repeat 1 | Repeat 2 | Last wall time |
|---|---:|---:|---:|---:|---:|
| 16 threads, 4608 MiB margin | 4+4 | 2.08 | 12.81 | — | 9.42 s |
| 20 threads, 4608 MiB margin | 4+4 | 6.82 | 13.94 | 13.96 | 7.01 s |
| 20 threads, 1536 MiB margin, `--no-op-offload` | 5+4 | 2.48 | 14.04 | 13.92 | 5.89 s |

At 1536 MiB margin with default op offload, CUDA0 ran out of memory at
both `-ub 512` and `-ub 128` (3520.75 and 3512.69 MiB requested). Disabling
host op offload kept the CPU experts on the planned tier, reduced CUDA0
scratch to 278.76 MiB, and allowed another 5163.75 MiB expert layer on GPU.
The working run loaded in 28.57 s. CUDA0/1 model buffers: 29708/24892 MiB;
the 80568 MiB Engram table was CPU-mapped with lazy reads and row prefetch.
Last two prompt rates: 28.26 and 27.16 tokens/s. First wall time: 32.64 s.
The short repeated test does not predict sustained throughput on new prompts.

### Q3_K_M comparison, 2026-12-15

The same 20-thread, 1536 MiB margin, `--no-op-offload` profile ran with all
12 Merve shards. The server reported 62.95 s to load, 4+4 expert layers on
GPU, CUDA0/1 model buffers of 26232/26617 MiB, compute buffers 278.76/263.38
MiB and an 80568.80 MiB lazy CPU-mapped Engram table.

| Run | Prompt tok/s | Decode tok/s | Wall time |
|---|---:|---:|---:|
| First | 1.14 | 0.97 | 97.56 s |
| Repeat 1 | 29.01 | 13.53 | 5.94 s |
| Repeat 2 | 29.48 | 13.36 | 5.97 s |

**IQ3_XXS was faster than Q3_K_M on this machine.** Its mean repeat decode was
13.98 tok/s vs 13.45 for Q3_K_M (about 4% faster). The small CPU-only Q3
advantage did not carry over to this full run. Q3 adds 37.13 GB outside Engram
and fits one fewer expert layer on GPU. The first-request gap is observational:
Windows file caches were not reset, and the models generated different text.
Q3 continued the list correctly through 9 whereas IQ3 skipped to 100.
Both answered “Paris” in a separate chat check; the new 18-token prompt took
22.53 s to process on Q3. Repeated-prompt speed is not typical of every turn.

### AtomicChat IQ2_XXS, 2026-12-15

All seven [IQ2_XXS shards](https://huggingface.co/AtomicChat/DeepSeek-V4.1-Flash-1214-GGUF/tree/b26cf7244a61c4590c8940ab4421694f4a483e33/IQ2_XXS)
passed SHA-256 checks (213.51 GB total). The same 20-thread, 1536 MiB margin,
`--no-op-offload` profile placed seven expert layers on each GPU, leaving 26
on the host. The server loaded in 29.50 s. Engram was lazy-mapped (61525 MiB);
CUDA0/1 model buffers were 26457/26724 MiB and scratch was 278.76/263.38 MiB.

| Run | Prompt tok/s | Decode tok/s | Wall time |
|---|---:|---:|---:|
| First | 3.65 | 8.71 | 17.38 s |
| Repeat 1 | 42.34 | 21.34 | 3.83 s |
| Repeat 2 | 43.82 | 21.41 | 3.79 s |

**IQ2_XXS was fastest on this workload.** Mean repeat decode was 21.37 tok/s,
53% above IQ3_XXS and 59% above Q3_K_M. The separate 18-token chat prompt
took 3.40 s to process and returned “Paris”. Like IQ3, IQ2 skipped from 3 to
100 on the sequence prompt. This test measures speed, not overall quality.

### Interactive workload (same IQ2 server, 8192 context)

The 43.82 tok/s figure is **input processing on a repeated 37-token prompt**,
not reply generation or time to first token. In the live server log, a 551-token
request evaluated 550 input tokens in 51.36 s (10.71 tok/s), then generated
209 tokens in 36.60 s (5.68 tok/s). A subsequent 8302-token request was
rejected by the 8192 limit. The next 5578-token prompt reused only one token.
During prefill, available memory was 488 MiB and N: reads averaged 498 MB/s
over six seconds. The local profile was raised to 16384 for the next launch;
all measurements above were taken at 8192.
