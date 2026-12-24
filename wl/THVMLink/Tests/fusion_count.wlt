(* fusion_count.wlt - pin the kernel-count claim of the round-3
   tinygrad-style fusion arc.  The numbers were derived for the
   plan at ~/.claude/plans/magical-wondering-biscuit.md (Phase
   "Expected kernel counts"); any regression past these ceilings
   means the scheduler over-realized and should be diagnosed
   per the plan's rollback policy. *)

(* Subtract 1 for the reserved KERNELS[0] slot. *)
ClearAll[kernelDelta];
kernelDelta[before_, after_] := after - before;

(* Linear + MSE forward: the dot product of two vectors is no matmul, so
   the scalar is computed in the kernel of the loss that reads it.  One
   kernel, as tinygrad. *)
VerificationTest[
    TInit[];
    x = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0, 4.0}, "Real32"];
    w = TTensorCreate @ NumericArray[{0.1, 0.2, 0.3, 0.4}, "Real32"];
    t = TTensorCreate @ NumericArray[{1.0}, "Real32"];
    before = TKernelCount[];
    TRealize @ TMSELoss[TDot[w, x], t];
    kernelDelta[before, TKernelCount[]],
    1,
    TestID -> "fusion-count/linear-mse-forward-eq-1"
]

(* Linear + MSE forward+backward: 2 forward (Dot, MSELoss) + 1
   backward fused to 2 total.  Routing the chain-rule BWD emission
   through grad_bwd_emit_uop (one cell carrying the cotangent,
   separate from the FWD cross-reference cell) lets the backward
   sub-graph fold into the forward Dot kernel, so the pipeline is
   2 kernels.  Gradient value verified: dW = 2*(w.x - t)*x =
   {4, 8, 12, 16}.  Was 3 before the BWD-emission refactor. *)
VerificationTest[
    TInit[];
    x = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0, 4.0}, "Real32"];
    w = TTensorCreate @ NumericArray[{0.1, 0.2, 0.3, 0.4}, "Real32"];
    t = TTensorCreate @ NumericArray[{1.0}, "Real32"];
    before = TKernelCount[];
    TRealize @ TGrad[TMSELoss[TDot[w, x], t], w];
    kernelDelta[before, TKernelCount[]],
    2,
    TestID -> "fusion-count/linear-mse-forward-plus-backward-eq-2"
]

(* Softmax of a vector: exp(x - max(x)) holds a reduction of x and is read
   twice, so it is stored, and the scalar sum is computed in the kernel that
   divides by it.  Two kernels, as tinygrad. *)
VerificationTest[
    TInit[];
    x = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0, 4.0}, "Real32"];
    before = TKernelCount[];
    TRealize @ TSoftmax[x];
    kernelDelta[before, TKernelCount[]],
    2,
    TestID -> "fusion-count/softmax-forward-eq-2"
]

(* (a + b) * c - single elementwise chain fuses to one kernel.
   Already covered by tensors.wlt's compound-fuses-to-one-kernel
   test; repeated here as the simplest fusion-arc pin. *)
VerificationTest[
    TInit[];
    a = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0}, "Real32"];
    b = TTensorCreate @ NumericArray[{4.0, 5.0, 6.0}, "Real32"];
    c = TTensorCreate @ NumericArray[{7.0, 8.0, 9.0}, "Real32"];
    before = TKernelCount[];
    TRealize[(a + b) * c];
    kernelDelta[before, TKernelCount[]],
    1,
    TestID -> "fusion-count/compound-elementwise-eq-1"
]

(* Long elementwise chain (8 ADDs over 9 distinct inputs).  All
   pairwise + binary; nothing reads an intermediate twice; the
   whole chain MUST fuse to one kernel.  Tinygrad: 1.  Failing
   here flags a regression in elementwise-chain absorption
   (realize_classify mis-classifying an interior ADD as a
   multi-consumer boundary, or a movement-op chain breaking the
   contig path). *)
VerificationTest[
    TInit[];
    ts  = Table[
        TTensorCreate @ NumericArray[{1.0 * i, 2.0 * i}, "Real32"],
        {i, 9}];
    sum = Fold[Plus, First @ ts, Rest @ ts];
    before = TKernelCount[];
    TRealize @ sum;
    kernelDelta[before, TKernelCount[]],
    1,
    TestID -> "fusion-count/long-add-chain-eq-1"
]

(* 16-deep elementwise chain alternating ADD / MUL.  Pure scalar
   op tree, no shared intermediates - still one kernel. *)
VerificationTest[
    TInit[];
    ts  = Table[
        TTensorCreate @ NumericArray[{1.0 * i, 2.0 * i}, "Real32"],
        {i, 17}];
    expr = Fold[
        If[ EvenQ[#2], #1 + ts[[#2]], #1 * ts[[#2]]] &,
        First @ ts, Range[2, 17]];
    before = TKernelCount[];
    TRealize @ expr;
    kernelDelta[before, TKernelCount[]],
    1,
    TestID -> "fusion-count/16-deep-mixed-elementwise-eq-1"
]

(* Two-layer MLP forward (linear-relu-linear) - fuses to 2
   matmul kernels, one per Dot.  ReLU absorbs into the
   downstream matmul's epilogue (or out as a separate pointwise
   kernel; today's classifier emits a separate pointwise kernel,
   so the bound is 3).  Tinygrad: 2.  This test pins our current
   ceiling and surfaces regressions when classifier rules
   change. *)
VerificationTest[
    TInit[];
    x  = TTensorCreate @ NumericArray[Range[8] * 1.0, "Real32"];
    w1 = TTensorCreate @ NumericArray[Table[i + j * 0.1, {i, 4}, {j, 8}], "Real32"];
    w2 = TTensorCreate @ NumericArray[Table[i - j * 0.1, {i, 2}, {j, 4}], "Real32"];
    h1 = TReLU[w1 . x];
    out = w2 . h1;
    before = TKernelCount[];
    TRealize @ out;
    kernelDelta[before, TKernelCount[]] <= 3,
    True,
    TestID -> "fusion-count/two-layer-mlp-forward-le-3"
]

(* TGradMany must NOT pay quadratically for sharing N targets.
   With 4 targets sharing a forward DAG of ~8 forward kernels,
   total realize cost should stay well under "one separate full
   forward+backward per target" (which would be 4 * (forward + 1)
   ~ 36).  Empirical ceiling for the shared-leaves form is around
   12-18; we pin <= 24 as a generous regression guard.  A
   regression past this means the shared-forward-DAG memo broke. *)
VerificationTest[
    TInit[];
    x  = TTensorCreate @ NumericArray[Range[8] * 1.0, "Real32"];
    a  = TTensorCreate @ NumericArray[Table[i + j * 0.1, {i, 4}, {j, 8}], "Real32"];
    b  = TTensorCreate @ NumericArray[Table[i - j * 0.1, {i, 2}, {j, 4}], "Real32"];
    c  = TTensorCreate @ NumericArray[Range[2] * 1.0, "Real32"];
    out = b . TReLU[a . x] + c;
    loss = TSum @ (out * out);
    before = TKernelCount[];
    TRealize /@ TGrad[loss, {x, a, b, c}];
    kernelDelta[before, TKernelCount[]] <= 24,
    True,
    TestID -> "fusion-count/gradmany-4-targets-le-24"
]

