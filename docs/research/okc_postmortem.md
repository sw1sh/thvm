# Open Kernel Challenge: post-mortem

The Muse Spark Open Kernel Challenge (OKC, openkernelchallenge.dev, run by
Paradigm with Meta and Andromeda) asked for faster kernels for one decoder
layer of Muse Spark Open, a mixture-of-experts (MoE) model with 256 experts and
4-bit NVFP4 weights, on one H200 of an 8-GPU node. Each submission was one
Python file with embedded CUDA, checked against a reference on fresh inputs
and timed against SGLang's own kernel in the same run. The kernel track closed
on 2026-11-04; the serving track (patches to SGLang on a whole node, where the
prizes were paid) ran from 2026-11-12 to 2026-11-19, and its awards were posted
on 2026-12-07.

We entered four of the five kernel problems and stopped working on
2026-10-26, nine days before the close. This page records where that left us, what the
winners did and what carries over to thvm. The kernels of the top 100
participants and every scored run are public (see Sources), so every number
below can be recomputed.

## Final standing

Speedups are over SGLang's kernel, from the final boards. "Rank" is our row
on the problem's board.

| Problem | Ours | Rank | Teams | #1 | #10 | #50 | #100 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| decode layer | 1.499 | 852 | 1297 | 2.614 | 2.499 | 2.372 | 2.301 |
| MoE experts (w4a16) | 1.580 | 956 | 1423 | 2.844 | 2.679 | 2.527 | 2.445 |
| attention decode | 1.563 | 910 | 1380 | 3.339 | 3.007 | 2.809 | 2.712 |
| BF16 projections | 1.308 | 673 | 1741 | 1.728 | 1.670 | 1.605 | 1.591 |
| prefill layer | not entered | | 896 | 2.147 | 2.033 | 1.938 | 1.918 |

- The overall placement is the decode-layer order: the final top 100
  (`overall.csv` on the kernels branch) is sorted exactly by the decode-layer
  rerun median. The layer problem contains the other three, so effort on
  attention, experts and projections counted only through the layer.
- Our projection runs at 1.514 and 1.508, built on Nathen Fernandes's
  MIT-licensed entry with credit, are not on the final board, which kept our
  1.308 run; the published material does not say why. Reuse with credit was
  common (45 of the top-100 projection files carry that code), so the reuse
  itself is an unlikely reason.
- Our unsubmitted candidates, measured on a rented H200 (which read 2 to 4%
  above the judge), would have placed about 708th (layer 1.72), 831st (MoE
  1.77) and 769th (attention 1.79). Better kernels from the same line of work
  would not have reached the top 100.

## What decided the board

### The field moved after we stopped

On every problem, 49 of the top 50 teams set their best run after
2026-10-26 17:00 UTC, the hour we stopped. The median top-50 best run came
0.3 days before the close on the layer, 0.7 to 0.9 days on the others. The
layer's #50 went from 1.896 on 2026-10-25 to 2.372 at the close.

The top 50 also ran many more scored attempts (each team had 10 a day per
problem, plus 20 unscored checks):

| Problem | Top-50 median attempts | Top-50 max | Ours |
| --- | --- | --- | --- |
| decode layer | 53 | 136 | 10 |
| MoE experts | 20 | 131 | 5 |
| attention decode | 23 | 131 | 10 |
| BF16 projections | 26.5 | 133 | 8 |

### One public entry became the common base

On 2026-10-27, the day after we stopped, vjeux published Apache-2.0 entries for
all five problems (github.com/vjeux/okc-2026). Counting the files that carry
its copyright notice:

| Lineage | Layer | MoE | Attention | Projections |
| --- | --- | --- | --- | --- |
| vjeux (Apache-2.0, 2026-10-27) | 56 | 43 | 47 | 46 |
| Nathen Fernandes (MIT) | 26 | 2 | 2 | 45 |
| chenwainuo (Apache-2.0) | 40 | 3 | 2 | 35 |

Counts are files out of the top 100 per problem; a file can carry several
lineages. The top 10 carry them less (4 of 10 layer files carry vjeux), so the
leaders built their own code, but most of the top 100 started from a public
base that appeared after we stopped.

### Everyone used the same Hopper toolkit

Keyword presence in the top-100 decode-layer files, by overall place (a crude
grep, so read it as prevalence, not proof of use on the hot path):

| Technique | 1-10 | 11-50 | 51-100 |
| --- | --- | --- | --- |
| lossless compressed weights (12-bit BF16 codes) | 9/10 | 40/40 | 48/50 |
| programmatic dependent launch (`griddepcontrol`) | 10/10 | 40/40 | 50/50 |
| cluster distributed shared memory (`mapa`) | 10/10 | 40/40 | 50/50 |
| tensor memory accelerator (TMA) bulk copies | 10/10 | 40/40 | 50/50 |
| `wgmma` tensor-core instructions | 10/10 | 40/40 | 50/50 |
| E4M3 (FP8) attention math | 10/10 | 40/40 | 50/50 |
| stream-K work split | 4/10 | 25/40 | 41/50 |
| Triton | 5/10 | 30/40 | 44/50 |

Programmatic dependent launch (PDL) lets a kernel start before its predecessor
finishes and load everything the predecessor does not write (weights,
constants, page tables) before it waits. The rules allowed lossless repacking
of weights and E4M3 queries and attention probabilities, as SGLang's FA3
kernel does; every top entry used both.

### What the #1 entry did

pjmullin3 placed first overall and first on three of the four problems. The
docstrings of the published files describe the design:

- Decode layer: every stage is a CUDA kernel chained by PDL inside the
  harness's captured graph. Weights are repacked once, losslessly: BF16 as
  12-bit codes with escape lists; NVFP4 codes kept, with the E4M3 block
  scales re-encoded exactly as E5M3 bytes or as 5- and 6-bit codes when the
  exponents allow. `prepare()` decodes the codes back and checks them against
  the originals, falling back to the exact layout on any mismatch.
- Experts: a separate kernel for each token range (up to 4, 5 to 8, 17 to
  32, up to 64, 65 to 288, then 256-token chunks). We had two paths.
- Attention: one thread block covers both key-value heads of a head pair, so
  each token is one whole 128-byte row of the cache (FA3 reads 64-byte
  halves); page-table entries are prefetched several tiles ahead; QK and PV
  run on E4M3 `mma.sync`. Small batches and sliding windows split a request
  across a thread-block cluster and reduce through distributed shared
  memory; large full-attention batches split the total key count evenly over
  the GPU and reduce through a per-request counter in the same launch.
- Process: each file is about 20,000 lines assembled from dated layers of
  generated source patches, each asserted to apply once and to leave outputs
  bitwise unchanged where it only reschedules. One layer fixes a race in the
  expert kernel's weight ring found with a forced-lag oracle (output
  corrupted without the fix, bitwise clean with it). It reads like many
  parallel workstreams, probably agents, under strict equality checks.

### The review was strict

The organizers reran the top 250 of each problem at least five times, also on
nearby shapes, and read the top submissions. Board speedups exceeded the rerun
medians by a median of 0.6 to 1.5% (at most 5.7%, on attention). Afterwards
they required serving patches to be lossless, "based on what we learned in the
kernel track".

## What was right, and what was missing

- Our ideas matched the winners'. We used lossless 12-bit BF16 weights in the
  projections and a decode path that reads both key-value heads in one thread
  block in attention; both are the core of the #1 entry. We applied the first only up to 16 tokens and to the
  projections; the leaders applied it to every weight, including the expert
  scales.
- The bandwidth floor was not the limit for the winners on projections. The
  task's floor (bytes at 4.8 TB/s or math at 989 TFLOP/s, whichever is longer)
  allows 2.04x over SGLang for uncompressed BF16 weights; the winner reached
  1.728x, 85% of that, and compression moves the floor itself.
- The decisive losses were time and throughput of attempts, not technique:
  stopping nine days early, 5 to 10 scored runs against a median of 20 to 53,
  and not being there when the strongest public base appeared.

## What carries over to thvm

- Lossless 12-bit BF16 weight codes (sign, exponent window and an escape
  list) for bandwidth-bound decode, decoded in the GEMV or GEMM prologue.
  This applies to thvm's CUDA and Metal decode paths (the language-model and
  speech ports).
- PDL-style chaining: issue weight and constant loads before waiting on the
  previous kernel. On CUDA this is `griddepcontrol`; thvm's captured graphs
  (`src/jit/`) are where it would go.
- Shape-keyed specialization: separate kernels per token range, chosen at
  capture time. thvm's BEAM search already keys kernels by shape; the lesson
  is to keep several hand-written paths per range, not one tuned kernel.
- Split-K with in-cluster reduction through distributed shared memory for
  small batches, stream-K for large ones.
- Process: layered, generated patches with bitwise-equality checks per layer,
  and oracles that force bad schedules to expose races.
- For any future competition: watch for public releases and build on the best
  one at once (permissive licenses with credit were the norm), keep running
  until the close, and spend every scored attempt.

## Sources

- Rules and updates: https://openkernelchallenge.dev/llms.txt
- Final boards: `GET https://openkernelchallenge.dev/api/v1/leaderboard/<problem>`
- Top-100 kernels, final standings and reruns:
  https://github.com/paradigmxyz/muse-spark-open-kernel-challenge/tree/kernels
  (`overall.csv`, `reruns/<problem>.csv`, `<problem>/NNN-login.py`)
- Every scored run (71,475 kernel runs, 1,690 serving runs):
  https://huggingface.co/datasets/paradigmxyz/muse-spark-open-kernel-challenge
- The vjeux entries: https://github.com/vjeux/okc-2026
