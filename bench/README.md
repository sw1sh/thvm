# Benchmarks

thvm against tinygrad, PyTorch and MLX, and the automated theorem proving (ATP)
engine against Vampire, Twee and its own inner loops. The neural network (NN)
Python scripts take tinygrad from the sibling checkout `../tinygrad` (put it on
`PYTHONPATH`, or set `TINYGRAD` where a script reads it); the thvm ones need
`make py` and `PYTHONPATH=py`.

| Benchmark | What it times |
| --- | --- |
| [bench_train.py](bench_train.py) | thvm's warm train step of the simple 2-conv net and beautiful_mnist (`MODEL`, `BS`, `NITER`, `DEV`): warm min and mean, loss, peak device bytes. The milestone check. |
| [bench_tinygrad_beautiful_mnist.py](bench_tinygrad_beautiful_mnist.py) | tinygrad's beautiful_mnist step on a fixed batch, with its warmup, capture and replay counters, for the same table. |
| `bench_tinygrad.py`, `bench_torch.py`, `bench_mlx.py` | The batch-size (`BS=512`) beautiful_mnist step (tinygrad's `examples/beautiful_mnist.py` net, Adam, sparse cross-entropy, real Modified National Institute of Standards and Technology (MNIST) digits) per framework: WARMUP=5, then STEPS=20 timed, each on its just-in-time (JIT) or compile path. |
| [mlp_bench/](mlp_bench/README.md) | The warm (JIT-replayed) train step of a real-size multilayer perceptron (MLP) on central processing unit (CPU): thvm, tinygrad and PyTorch. |
| [gpt2/](gpt2/README.md) | tinygrad's `examples/gpt2.py` on thvm's Python package, only the imports swapped. |
| [mnist-step/](mnist-step/README.md), [mnist-train/](mnist-train/README.md), [netmodel-mnist/](netmodel-mnist/README.md) | MNIST steps and training from the Wolfram side (`NetTrain`, LeNet, beautiful_mnist) beside tinygrad. |
| [xbackend_bench.c](xbackend_bench.c) | Raw kernel dispatch on CPU, Metal and Compute Unified Device Architecture (CUDA) (`make bin/xbackend_bench`). |
| [dsv2_decode_bench.c](dsv2_decode_bench.c) | The DeepSeek-V2-Lite BS=1 decode step (`make bin/dsv2_decode_bench`); its weight pack comes from `tools/dsv2/dsv2_pack_weights.py`. |
| [CASC against Vampire](casc/README.md) | FindProof against Vampire 5.1.2 and 5.0.1 on 9,824 competition problems. One core per solver, 15 seconds per input, two checks per FindProof refutation. |
| [TPTP sample](#tptp-sample-against-vampire) | In-process ATP portfolio and Vampire on the same 300 Thousands of Problems for Theorem Provers (TPTP) problems, followed by a separate proof check. |
| [sat/](sat/README.md) | ATP: the satisfiability solver of `src/cdcl/` on files in DIMACS form, beside CaDiCaL and Kissat. |
| [bench_twee.c](bench_twee.c) | ATP: the prover against Twee on `tests/atp/data/*.pr` at the same step budget (`make bench-twee`, needs `twee`), into `build/bench-twee.csv`. |
| [bench_flatcore.c](bench_flatcore.c) | ATP: a flatterm match, normalize and Knuth-Bendix ordering (KBO) core against the Interaction Calculus (IC) inner loop on a harvested Sheffer rule set (`make bin/bench_flatcore`). |
| [bench_wmfpa.c](bench_wmfpa.c) | ATP: the Waldmeister flatterm normalization port (`src/wmfpa/`) against the IC normalize, at several rule-set sizes (`make bin/bench_wmfpa`). |

## Run

```bash
make py
PYTHONPATH=py DEV=cpu MODEL=beautiful BS=16 NITER=5 python3 bench/bench_train.py
PYTHONPATH=../tinygrad DEV=METAL BS=512 python3 bench/bench_tinygrad.py
PYTHONPATH=../tinygrad BS=512 python3 bench/bench_torch.py          # COMPILE=1 for torch.compile
PYTHONPATH=../tinygrad BS=512 python3 bench/bench_mlx.py
```

The Wolfram-side canary is `wl/Examples/beautiful-mnist/bench-train.wls`:

```bash
BS=512 WARMUP_STEPS=5 N_STEPS=20 DEV=metal THVM_TILE=1 \
  wolframscript -f wl/Examples/beautiful-mnist/bench-train.wls
```

## TPTP sample against Vampire

The [CASC and TPTP tutorial](../wl/THVMLink/docs/Tutorials/CASCBenchmarks.md)
uses 30 problems in each of ten categories from
[TPTP 10.0.0](https://tptp.org/TPTP/Distribution/TPTP-v10.0.0.tgz).
The sample comes from the problem names in the 120-second asset. Both
provers get fresh processes, one slot and a 15-second solver limit.
The starting prover alternates with each problem in sorted name order.

Run the scripts from the repository root on macOS or Linux. Set `TPTP`
to the unpacked distribution directory and put [Vampire 5.0.1](https://github.com/vprover/vampire/releases/tag/v5.0.1)
on `PATH`. Set `ENGINE` to the source directory of the build to measure
and `WL_INCLUDE` to the directory containing `WolframLibrary.h`.
Use a clean source tree and two new output directories. On Linux, omit
`-Wl,-dead_strip` and set `ATP_CLI_LDFLAGS="-lm"` instead.

```bash
make -C "$ENGINE" -j1 bin/tptp_inproc WL_INCLUDE="$WL_INCLUDE" \
    CFLAGS="-std=c11 -O2 -Wno-unused-function -Wl,-dead_strip"
make -C "$ENGINE" -j1 bin/FindProof CC=clang CFLAGS="-std=c11 -O1 -Wl,-dead_strip" \
    ATP_CLI_LDFLAGS="-lm -framework Accelerate"
uv run --with pyarrow python tools/casc/benchmark_sample.py "$TPTP" build/sample15 \
    --thvm "$ENGINE/bin/tptp_inproc" --vampire vampire
uv run --with pyarrow python tools/casc/replay_sample.py "$TPTP" build/sample15 build/checked15 \
    --thvm "$ENGINE/bin/tptp_inproc" --checker "$ENGINE/bin/FindProof"
```

The tutorial measured `5b589c6a` on macOS Arm64. It used `-O2` for
`tptp_inproc` and `-O1` for the checker. The timed directory holds
the invocation logs, binary hashes, incremental JSON lines and
`tptp_sample_15s.parquet`. Elapsed times include startup and output.
An external timeout at 20 seconds and a sampled 1,400 MiB process-group
resident memory limit guard each invocation. Resource failures stay in
the results.

The second pass checks the solver hash and reruns the refutation claims
with proof output. It adds `RepeatStatus`, `StrictCheck` and `ControlCheck`
to a separate Parquet file. The strict checker has 13 seconds per proof,
reads the original problem and has its external prover hook disabled.
For each accepted proof the script repeats the check with the same
certificate and a file containing one unrelated first-order axiom.
Inspect any `Review` lines before interpreting the results.
A dash means no attempt was made.
Keep the timed and checked directories together when comparing builds.

### Check the same proofs and try the seven individual strategies

Keep `ENGINE` at `5b589c6a` for the preceding measurements. Set `CURRENT` to a
clean source tree at `8ca50caf` for the following checks. Use the same
platform, compiler options and `WL_INCLUDE` as above. Put Z3 on `PATH`
for the model check. Run the scripts from the tree containing this tutorial.

```bash
make -C "$CURRENT" -j1 bin/tptp_inproc WL_INCLUDE="$WL_INCLUDE" \
    CFLAGS="-std=c11 -O2 -Wno-unused-function -Wl,-dead_strip"
make -C "$CURRENT" -j1 bin/FindProof CC=clang CFLAGS="-std=c11 -O1 -Wl,-dead_strip" \
    ATP_CLI_LDFLAGS="-lm -framework Accelerate"
uv run --with pyarrow python tools/casc/recheck_sample.py "$TPTP" build/checked15 build/native15 \
    --checker "$CURRENT/bin/FindProof"
uv run --with pyarrow python tools/casc/sample_followup.py "$TPTP" build/followup15 \
    --thvm "$CURRENT/bin/tptp_inproc" --checker "$CURRENT/bin/FindProof"
```

The first command after the builds checks the original saved certificates.
It preserves the earlier columns and adds `NativeCheck`, `ChangedInputCheck`,
`ChangedRuleCheck`, `InputSHA256` and `ProofSHA256` in a new Parquet file.
The two digests identify the main problem and the exact proof text.
Keep the same TPTP distribution for included axioms. The checker uses
`THVM_PROOFCHECK_STRICT=native` with external proof search disabled.
Each accepted proof gets an unrelated input and an unsupported rule as
separate controls. In the retained sample 188 of 189 proofs verified.
The old `DAT033_1` certificate still gives `Unknown`. To generate and
check its corrected replacement without overwriting the old one, run

```bash
bash tests/atp/atp_tff_duplicate_sources.sh "$CURRENT/bin/FindProof" "$TPTP" build/new-dat033
bash tests/atp/native_tff_instances.sh "$CURRENT/bin/FindProof" build/new-dat033 \
    "$TPTP" build/checked15/DAT033_1
```

`sample_followup.py` runs seven strategies chosen after seeing the
timed results. `tools/casc/sample_strategies.tsv` records each explicit
lane, time limit and step cap. A dash omits the step cap for Horn
completion. The run writes `results.jsonl`, traces and certificates to
a separate directory. Six proofs verified. The checker refused both altered
versions of each proof. Search counts
can vary with elapsed time, especially on `ALG412-1`. The two builds
keep the same portfolio defaults. Do not add these results to the score.

To check the independent natural number interpretation of `SWV953-1`
alone, use the following command. The script verifies every original
clause and then changes the constructor and the goal in separate checks.

```bash
uv run python tools/casc/swv953_model.py "$TPTP/Problems/SWV/SWV953-1.p" build/model.smt2
uv run --with pyarrow python tests/atp/test_benchmark_sample.py
```

### Reproduce the SWW603_2 example

The 15-second paired run timed out on this problem with the standard
TFindProof portfolio. The tutorial also shows a separate strategy on
the same input. Hold selection, preprocessing, the three-second limit
and the 560-step cap fixed. The `doe` setting restricts rewriting to
equations at 1 and allows it inside predicates at 0.

```bash
data=tests/atp/data/tfa/native_replay/sww603
cmp "$TPTP/Problems/SWW/SWW603_2.p" "$data/input"
cfg=cfg:select=9,avatar=1,sac=0,lrs=0,sp=2,spb=0,s2a=0,slsq=0,sup=1,discount=0
cfg=$cfg,goal_tier=-1,sine=-1,lpo=0,fsr=1,bsr=0,urr=0,der=1,cond=0,bce=0,no_br=0
cfg=$cfg,rev_pol=0,kws=0,age_depth=1,fd_mode=0,bd_mode=2,fgj=0,nwc10=0
cfg=$cfg,input_eq_resolution=0,sos=2,unfold_defs=1,tgt=0,lcm=0,drc=1,bs_off=1,gtg=5
cfg=$cfg,awr=1:1,int_bijection=2,tha=1,avsq=on,avsqc=0,avsqr=1/1,avsql=off,gusq=on
cfg=$cfg,gusqr=3/1,otter_fd=1,vavatar=1,acc=0,vpp.updr=1,vpp.erd=1,otter_fsr=1,vav_fsr=1
cfg=$cfg,vav_thaw_fs=1
for d in 1 0; do
    THVM_ATP_SCHED_MAX_PAR=1 THVM_ATP_FOF_SAT=560 THVM_TPTP_TRACE=1 \
        THVM_TPTP_LANE="$cfg,doe=$d" THVM_ATP_RSS_ABORT_MB=1400 \
        "$ENGINE/bin/tptp_inproc" --proof --wall=3 "$data/input"
done
bash tests/atp/native_tff_sww603.sh "$ENGINE/bin/FindProof"
```

The final command checks the stored certificate and altered controls.
The 276-step run produced the same 176-record certificate byte for byte.
The shell test requires `timeout` from GNU coreutils.
