# thvm environment knobs

Every environment variable the NN track reads at run time: in C through
`getenv`, `env_flag_on` or `hand_opt_getenv_int`, in Python through
`os.environ`, in the Wolfram Language through `Environment`. A `THVM_*` name
absent from this list is a compile-time define (`THVM_HAS_CUDA`) or does not
exist.

Conventions:
- Boolean knobs are "on" when the value's first character is `'1'` unless noted.
- Defaults reflect the value used when the variable is unset.
- "Behavior-preserving" means toggling the knob changes performance / diagnostics
  only, never numerical results. "Gate" means it changes the realized math and
  must be validated before use.

This index is maintained by hand. When you add or remove a `getenv`, update
the matching row here in the same change. The variables of the benchmarks are
documented in their sources under `bench/`. The ATP rows (`THVM_ATP*`,
`THVM_FOL*`, `THVM_PROOFCHECK*`) live in [../ATP/env_knobs.md](../ATP/env_knobs.md).

---

## Names shared with tinygrad

These have tinygrad's name and meaning, except the `AUTOTUNE*` ones and
`HAND_CODED_OPTS`, which are thvm's own.

| Knob | Default | Effect |
| --- | --- | --- |
| `DEV` | `cpu` | The device: `cpu`, `metal` or `cuda`. |
| `JIT` | on (`1`) | Python: `TinyJit` captures and replays. `0` runs every call eagerly. |
| `UNSAFE_ALLOW_JIT_BUFFER` | off | Python: `1` lets a `TinyJit` capture read a tensor's value (`numpy`, `item`, `tolist`), which every replay then uses. Off, the read raises `JitError`. |
| `NOOPT` | off | `1` turns the hand-coded kernel optimizations off. Read at every kernel. |
| `HAND_CODED_OPTS` | on | `0` does the same. |
| `NOLOCALS` | off | `1` applies no LOCAL split. |
| `MV`, `MV_BLOCKSIZE`, `MV_THREADS_PER_ROW`, `MV_ROWS_PER_THREAD` | 1, 4, 8, 4 | The matrix-vector rule and its split sizes (GPU). |
| `SPLIT_REDUCEOP` | on | `0` keeps a large reduction in one kernel (`src/schedule/split_reduceop.c`). |
| `BEAM` | 0 | A positive width searches each kernel's optimizations by timing them. |
| `JITBEAM` | `BEAM` | The width inside a JIT capture. |
| `BEAM_TIMEOUT_SEC` | 10 | Wall-clock budget of one kernel's search; the best found so far is kept. |
| `AUTOTUNE` | off | `1` searches as a positive `BEAM` does. |
| `AUTOTUNE_DEPTH` | 1, or 2 for a tiled convolution on Metal | Optimizations tried in sequence, at most 4. |
| `AUTOTUNE_CACHE` | on | `0` neither reads nor writes the search's disk cache; `AUTOTUNE_DISABLE=1` is the same. |
| `AUTOTUNE_CACHE_DIR` | `$XDG_CACHE_HOME/thvm/autotune` | That cache's directory. |
| `CUDA_HOME`, `CUDA_PATH` | unset | Where the CUDA toolkit is. |

## Core scheduling & JIT

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_JIT_TRACE_CAPTURE` | on | Metal: a capture records its kernels without submitting them, and one replay fills the first results. `0` submits each kernel while recording. |
| `THVM_JIT_CAPTURE_RECYCLE` | on | Metal: a capture reuses the buffers whose last recorded reader has passed. |
| `THVM_JIT_PACK_RESULT` | on | Pack the buffers of a capture that returns a result too. `0` packs only captures without one. |
| `THVM_JIT_STATIC_PACK` | off | `1` plans every buffer internal to a capture by its lifetime, as tinygrad's memory planner does, in place of the default packer. |
| `THVM_JIT_TWO_PHASE` (WL) | off | `1` captures Krea's whole velocity network as one schedule instead of realizing block by block. |
| `THVM_JIT_NO_PIN` | off | Disable JIT buffer pinning. |
| `THVM_JIT_REPLAY_PACK` | on | Pack replay dispatch records. `0` disables. |
| `THVM_PRECISE_FIRE_MEMO` | on | Skip a kernel re-fire when none of its buffers was written since its last dispatch this pass. `0` disables. |
| `THVM_DISPATCH_TRACE` | off | Trace dispatch memoization. |
| `THVM_MAX_KERNEL_BUFFERS` | Metal 31, else no cap | tinygrad's `MAX_KERNEL_BUFFERS`: a positive value caps the distinct buffers (output included) one kernel may bind on every device, splitting wider elementwise fusions (`ru_limit_bufs`). `0` turns the cap off everywhere, Metal included. |

## Codegen tuning

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_TILE` | see effect | Metal's tiled convolution kernels, on unless `0`. The search proposes tile sizes for them only when it is `1`. |
| `THVM_FUSE_MATMUL_INPUT` | off | Metal: `1` computes a matmul's elementwise operand inside its kernel instead of in a buffer (`ru_fuse_matmul_input_on`). |
| `THVM_FUSE_MATMUL_EPILOGUE` | off | Metal: `1` computes the elementwise chain after a matmul at that matmul's store. |
| `THVM_TC_BATCHED` | off | `1` runs batched matmuls on the tiled tensor-core kernel. A whole FLUX generation decodes wrong with it. |
| `THVM_TC_TRANSPOSE` | off | `1` stores FLUX's transposed weights and pins them, which gives CUDA's tensor cores a contiguous operand. Read at every call. |
| `THVM_FP8_IN_TILE_LAZY` | on | Metal: a tiled matmul decodes its fp8 weight inside the tile. `0` decodes it into a bf16 buffer first. |
| `THVM_NO_FP8_CAST_REALIZE` | off | `1` lets every other matmul decode its fp8 weight in place too. |
| `THVM_NO_RMSNORM_MATMUL_REALIZE` | off | `1` lets a batched matmul on Metal fuse a normalized operand, whose per-row scale it then indexes wrong. For bisecting. |
| `THVM_NO_FAST_IDIV` | off | A/B revert (read in `index_simplify.c`, not hand_opts): disable the fast_idiv/magicgu late-rewrite that lowers `x//c` -> `(x*m)>>s` at the C-render root (tinygrad's codegen/decomp/op.py). On = keep literal IDIV/IMOD. Upstream defaults the rewrite off (`DISABLE_FAST_IDIV=1`); thvm defaults it on for the C target. |

## Memory, GC & buffer management

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_GC_KB` | half a semi-space | Heap in use, in KB, past which a realize collects. |
| `THVM_GC_DEVICE_MB` | 512 | Growth of the live Metal bytes since the last collection that also triggers one; 0 turns it off. |
| `THVM_CUDA_GC_FLOOR_GB` | 0 (off) | The same on CUDA, once more than this many GB are live. |
| `THVM_FWD_RECLAIM` | on | Metal: free the buffers nothing reaches at each realize. FLUX sets `0`, which keeps its weights in memory. |
| `THVM_CUDA_FWD_RECLAIM` | off | `1` does the same on CUDA. |
| `THVM_RECLAIM_MB` | 64 | py: free dead tensors' backend buffers once resident bytes exceed the last reclaim's survivors by max(this many MB, half the survivors); 0 reclaims after any growth. |
| `THVM_HEAP_CELLS` | 2^28 | Cells of 8 bytes in the heap's two semi-spaces together. |
| `THVM_BOOK_CELLS` | 2^28 | Cells for the static definitions. Memory is used only as they are written. |
| `THVM_HEAP_PERM_CELLS` | 0 (THVMLink sets 536870912) | Cells of the permanent tail past the semi-spaces: append-only atom-only nodes (the ATP proof trace past its search-visible bound) go there, and the collector never scans it. Read when the heap is first mapped. |
| `THVM_MAX_BUF_BYTES` | 1 GiB | Largest single buffer, in bytes; a larger request is refused. 0 lifts the limit. |
| `THVM_MAX_LIVE_BYTES` | 8 GiB | Most bytes live in buffers at once; 0 lifts the limit. |
| `THVM_METAL_REUSE_BUFS` | on | Metal: kernels of one realize reuse whole buffers ([memory.md](memory.md)). |
| `THVM_METAL_ARENA` | off | `1` plans an arena on Metal, as on the CPU and CUDA. |
| `THVM_ZEROCOPY` | on | Metal binds a mapped weight file's pages instead of copying them. `0` uploads each weight. |
| `THVM_MMAP_NO_WILLNEED` | off | `1` maps a weight file without asking for read-ahead, so each weight is read when it is first used. |
| `THVM_PREFETCH_THREADS` | 4 | Threads that read a weight file ahead, at most 16. |
| `THVM_FAULT_THREADS` | `THVM_PREFETCH_THREADS`, else 8 | Threads that touch a mapped weight's pages before its first use, at most 16. |
| `THVM_METAL_MMAP_WRAP` | off | `1` wraps a disk tensor's mapped pages as the Metal buffer in place of reading the file into a driver-owned buffer (docs/NN/metal.md, Weights from disk). Behavior-preserving. |

## CPU backend

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_THREADS` | 1 | Threads of the parallel reducer (`src/wnf/nf.c`). Tensor kernels do not use it. |
| `AOT_THREADS` | 1 | Threads of an ahead-of-time compiled program. |
| `THVM_CPU_JIT_OPT` | `O3` | clang's optimization level for kernels, `O0` to `O3`. |
| `THVM_CPU_JIT_WARMUP` | 0 | Any nonzero value runs every kernel the JIT would take in the UOp walker, however warm the caches are: the batched precompile at realize (`THVM_CPU_JIT_PARALLEL`) builds nothing, and the dispatch neither compiles nor loads a dylib cached under `/tmp`. Kernels that match a BLAS pattern still dispatch to cblas unless `THVM_CPU_BLAS_DISABLE=1`. Unset or 0, a kernel compiles on its first fire. Walker-mode test runs set `1000000000`. Read once per process. |
| `THVM_CPU_JIT_PARALLEL` | on | Batched cold-start precompile: at realize, every kernel the JIT takes compiles into one combined dylib before the dispatch fires it (none under `THVM_CPU_JIT_WARMUP`). `0` leaves each kernel to compile at its own fire. |
| `THVM_CPU_CC` | `$CC`, else clang / cc / gcc | C compiler for CPU JIT kernels and for ahead-of-time modules (clang-only flags are added only for clang). |
| `THVM_CPU_JIT_VERBOSE` | off | Show the C compiler's diagnostics when a JIT compile fails (a failed kernel runs in the interpreter; thvm warns once). |
| `THVM_CPU_UOP_WALK_TRACE` | off | Trace each UOp-walk entry (lift outcome + root op). |
| `THVM_TRACE_RENDER_DECLINE` | off | Print why the C kernel renderer declined a kernel (overflow, untyped slot, or a body reading an unclaimed input slot), sending it to the CPU walker. |
| `THVM_TRACE_UOP_WALK_DECLINE` | off | Trace why the UOp walk declined a kernel. |
| `THVM_CPU_BLAS_DISABLE` | off | Disable the cblas dispatch path (force the generic walker). |

## CUDA backend

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_CUDA_FAST_MATH` | off | `1` compiles kernels with `--use_fast_math`. |
| `THVM_CUDA_SYNC` | off | Force a CUDA sync after each kernel. |
| `THVM_CUDA_GPU_TIME` | off | Time each launch on the GPU, for the `THVM_KERNEL_PROFILE` table; replays then launch kernel by kernel instead of as a graph. |
| `THVM_CUDA_JIT_GRAPH` | on | Replay a capture as one CUDA graph. |
| `THVM_CUDA_JIT_GRAPH_NOHIT` | off | Any value builds that graph anew at every replay, to bisect a stale one. |
| `THVM_CUDA_JIT_GRAPH_TIME` | off | Print CUDA JIT-graph build/run time. |
| `THVM_CUDA_JIT_GRAPH_TRACE` | off | Trace CUDA JIT-graph construction. |
| `THVM_CUDA_DISK_CACHE` | on | Keep compiled kernels on disk. |
| `THVM_CUDA_CACHE_DIR` | `$XDG_CACHE_HOME/thvm/cuda_ptx` | That cache's directory. |
| `THVM_CUDA_KE_CACHE` | on | Keep each kernel's loaded function between launches. |
| `THVM_CUDA_OOM_DUMP` | on | At the first failed allocation, print where the device memory is held. |
| `THVM_CUDA_LOG_COMPILES` | off | Log CUDA compilations. |
| `THVM_CUDA_ALLOC_TRACE` | off | Trace CUDA buffer allocation. |
| `THVM_CUDA_LAUNCH_TRACE` | off | Trace CUDA kernel launches. |
| `THVM_CUDA_RENDER_TRACE` | off | Trace CUDA PTX rendering. |
| `THVM_CUDA_DUMP_DISPATCH` | off | Dump dispatch metadata. |
| `THVM_CUDA_DUMP_KID` | off | Dump kernel IDs. |
| `THVM_CUDA_DUMP_FAIL_PTX` | off | Dump PTX for failed compiles. |
| `THVM_CUDA_DUMP_FAILED_KERNEL` | off | Dump the failed kernel program. |
| `THVM_CUDA_DUMP_SHARED` | off | Dump shared-memory usage. |

## Metal backend

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_METAL_GRAPH_REPLAY` | on | Replay a capture as an indirect command buffer. |
| `THVM_METAL_SERIAL_REPLAY` | on | Replay the captures that cannot use one on a single serial encoder. `0` encodes each kernel by itself. |
| `THVM_JIT_GRAPH_FORCE_ICB` | off | `1` puts captures that recycle buffers into an indirect command buffer too, whose writes an M3 does not order reliably. |
| `THVM_JIT_GRAPH_RENAME` | off | `1` gives every write of a recycled buffer its own buffer, to bisect that ordering. |
| `THVM_METAL_GRAPH_MAX_DISPATCHES` | 256 | Most dispatches in one indirect command buffer, 2 to 512. |
| `THVM_METAL_GRAPH_TRACE` | off | Trace Metal graph construction. |
| `THVM_METAL_BATCH` | on | Encode the kernels of a realize into one command buffer. |
| `THVM_METAL_PIPELINE` | off | `1` encodes the next realize while the GPU runs this one. |
| `THVM_METAL_JIT_PARALLEL` | on | Compile the kernels of a realize in parallel. |
| `THVM_METAL_LIB_CACHE` | on | Keep compiled Metal libraries on disk. |
| `THVM_METAL_MPS` | off | `1` sends large matmuls to Metal Performance Shaders, one submission each; slower inside a replay. |
| `THVM_METAL_MPS_DTYPE` | `f16` | `f32` runs those matmuls in float32. |
| `THVM_METAL_MPS_MIN_MACS` | 2^26 | Fewest multiply-adds of a matmul sent there. |
| `THVM_METAL_DEFER_BYTES` | 256 MiB | Bytes waiting to be freed that force a flush. |
| `THVM_METAL_FREELIST_BYTES` | 256 MiB | Most bytes kept for reuse. |
| `THVM_METAL_JIT_STATS` | off | Print Metal JIT stats. |
| `THVM_METAL_PROFILE_PEROP` | off | Per-op Metal profiling. |
| `THVM_METAL_PSO_CACHE` | on | Keep compiled pipeline states on disk. |
| `THVM_METAL_PSO_CACHE_DIR` | under `$XDG_CACHE_HOME/thvm` | That cache's directory. |
| `THVM_METAL_PSO_CACHE_STATS` | off | Print PSO cache stats. |
| `THVM_AOT_METAL_DUMP` | off | Dump AOT Metal IR. |
| `THVM_AOT_METAL_KEEP_BOOK` | off | Keep the AOT Metal bookkeeping artifacts. |
| `THVM_CONV_POOL` (WL) | on | NN conv-pool path; `0` disables. |

## Diagnostics, tracing & dumps (behavior-preserving)

| Knob | Default | Effect |
| --- | --- | --- |
| `THVM_KERNEL_PROFILE` | off | Per-kernel wall-time profile (top N rows), with each kernel's fastest fire beside its floor ([research/roofline.md](../research/roofline.md)). |
| `THVM_DUMP_KERNEL_SRC` | off | Dump generated kernel source. |
| `THVM_DUMP_TILE_JIT_SRC` | off | Dump tiled-JIT kernel source. |
| `THVM_KCNT` | off | Kernel-count debug. |
| `THVM_FATAL_BACKTRACE` | off | Print the C call stack with a fatal error. |
| `DUMP_UOP_REWRITE` | off | Count the rules each graph rewrite applies. |
| `THVM_AUTOTUNE_TRACE` | off | Print each optimization sequence the search times. |
| `THVM_JIT_PACK_DEBUG` | off | Print the buffers and bytes each capture packs. |
| `THVM_JIT_CAPRECYCLE_DEBUG` | off | Print the buffers each capture reuses. |
| `THVM_JIT_GRAPH_DIAG`, `THVM_ICB_STATS`, `THVM_SERIAL_TRACE` | off | Print how Metal replays each capture. |
| `THVM_WM_TRACE` | off | `1` prints each pin of a moved weight and each free of a pinned CUDA buffer. |
| `THVM_PREFETCH_STATS`, `THVM_ZC_PHASE_STATS` | off | Print the time spent reading and mapping weight files. |
| `THVM_METAL_JIT_PARALLEL_DBG`, `THVM_METAL_CGS_DEBUG`, `THVM_METAL_MPS_TRACE` | off | Print the parallel compile's time, how the Metal compiler service was found, and each matmul sent to Metal Performance Shaders. |

## Misc

| Knob | Default | Effect |
| --- | --- | --- |
| `FLUX_Q8` (WL) | off | `1` quantizes FLUX's weights to 8 bits, as the option `"Q8" -> True`. |
| `THVM_VAE_CONV_GEMM` (WL) | off | `1` runs the FLUX decoder's convolutions as matmuls: faster, with much more memory at large image sizes. |
| `THVM_VAE_PRETUNE` (WL) | off | Any value searches the decoder's kernels before the first image. It slows the later stages down. |
| `THVM_FLUX_TIMING` (WL) | off | Any value prints the time of each stage. |
| `THVM_BENCH_OPT` | off | Benchmark optimization selector (`bench/xbackend_bench.c`). |
| `THVM_WL_TENSOR_VIEW_DEBUG` | off | WL tensor-view debug output. |
