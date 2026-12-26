(* jit_inputs.wlt - the arguments of a TJit function: each call's tensor arguments are that call's
   inputs, whether they come realized or lazy.  A lazy argument is computed before the capture, as
   tinygrad's TinyJit realizes its inputs before it captures (engine/jit.py:93, 127), so the kernels that
   compute it are not replayed.  Small tensors on the default device. *)

(* A realized argument: every replay computes on that call's tensor. *)
(* Metal computes here; TContextNew["metal"] falls back to the default device, so its
   slot never says. *)
metalQ[] := ! FailureQ[Quiet @ TToDevice[TTensorCreate[{0.}], "metal"]];

VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[x, TRealize[x * 2. + 1.]]]},
        Normal[f[TTensorCreate[#]]] & /@ {{1., 2., 3.}, {10., 20., 30.}, {-1., 0., 5.}, {4., 4., 4.}}],
    {{3., 5., 7.}, {21., 41., 61.}, {-1., 1., 11.}, {9., 9., 9.}},
    TestID -> "TJit/each-call-computes-on-its-own-argument"
]

(* An argument that the function returns is each call's own, not the recorded call's, as TinyJit has it. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[x, <|"twice" -> TRealize[x * 2.], "x" -> {x}|>]]},
        Normal /@ {#["twice"], First[#["x"]]} &[f[TTensorCreate[#]]] & /@ {{1., 2.}, {3., 4.}, {5., 6.}}],
    {{{2., 4.}, {1., 2.}}, {{6., 8.}, {3., 4.}}, {{10., 12.}, {5., 6.}}},
    TestID -> "TJit/a-returned-argument-is-each-call's-own"
]

(* A lazy argument, a cast of a tensor that changes between the calls: the replays compute on the new
   tensor, not on the one the capture saw. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[x, TRealize[x * 2. + 1.]]]},
        Normal[f[TUOpCast[TTensorCreate[#], "bf16"]]] & /@ {{1., 2., 3.}, {10., 20., 30.}, {-1., 0., 5.}, {4., 4., 4.}}],
    {{3., 5., 7.}, {21., 41., 61.}, {-1., 1., 11.}, {9., 9., 9.}},
    TestID -> "TJit/a-lazy-cast-argument-is-each-call's-own"
]

(* A lazy argument that is arithmetic on a running value, with a second argument that also changes: the
   shape of a sampling loop, z <- z + dt f(cast(z), t).  The loop through TJit is the loop without it. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{w = TTensorCreate[{{0.5, -0.25, 0.125}, {0.25, 0.5, -0.5}, {-0.125, 0.25, 0.5}}], body, loop},
        body = Function[{z, t}, TRealize[TMatMul[z, w] * t + 0.5]];
        loop[step_] := Module[{z = TTensorCreate[{{1., 2., 3.}, {-2., 0., 4.}}]},
            Do[z = TRealize[z + TUOpCast[step[TUOpCast[z, "bf16"], TTensorCreate[{{0.5 k}}]], "f32"] * (-0.25)], {k, 4}];
            Normal[z]];
        loop[TJit[body]] === loop[body]],
    True,
    TestID -> "TJit/a-sampling-loop-with-a-lazy-argument-is-the-loop-without-TJit"
]

(* A lazy sum as the argument. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[x, TRealize[x * x]]]},
        Normal[f[TTensorCreate[#] + 1.]] & /@ {{1., 2.}, {3., 4.}, {0., -3.}}],
    {{4., 9.}, {16., 25.}, {1., 4.}},
    TestID -> "TJit/a-lazy-sum-argument-is-each-call's-own"
]

(* "Prune" -> True: a dispatch that reads no input, here the doubling of a fixed tensor, runs in the
   capture call only (tinygrad's TinyJit prune, engine/jit.py:14-22).  The replays still compute each
   call's own result, and the capture records one dispatch fewer to replay. *)
replayedDispatches[f_] := Count[TJitCaptureOps[f], row_ /; KeyExistsQ[row, "Kid"] && ! TrueQ[row["ReplaySkip"]]]

VerificationTest[
    TInit[]; TReset[];
    Module[{w = TRealize[TTensorCreate[{1., 2., 3., 4.}]], body, plain, pruned, xs, want},
        body = Function[x, TRealize[TRealize[w * 2.] + x]];
        plain = TJit[body];
        pruned = TJit[body, "Prune" -> True];
        xs = {{1., 1., 1., 1.}, {10., 20., 30., 40.}, {-1., 0., 5., 2.}, {4., 4., 4., 4.}};
        want = ({2., 4., 6., 8.} + #) & /@ xs;
        {Normal[plain[TTensorCreate[#]]] & /@ xs, Normal[pruned[TTensorCreate[#]]] & /@ xs,
         replayedDispatches[plain], replayedDispatches[pruned]} === {want, want, 2, 1}],
    True,
    TestID -> "TJit/prune-runs-an-input-free-dispatch-once"
]

(* The same on Metal, where the capture records without running and the first replay fills the results:
   the pruned dispatch's output must still be there for the replays that read it. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{ctx = TContextNew["metal"], ok},
        If[ ! metalQ[], TContextDestroy[ctx]; Return[True, Module]];
        ok = TInContext[ctx,
            Module[{w = TRealize[TTensorCreate[N @ Range[64]]], pruned, xs},
                pruned = TJit[Function[x, TRealize[TRealize[w * 2.] + x]], "Prune" -> True];
                xs = Table[N[k] + 0. Range[64], {k, {1, 7, -3, 20}}];
                {(Normal[pruned[TTensorCreate[#]]] & /@ xs) === ((2. Range[64] + #) & /@ xs), replayedDispatches[pruned]}]];
        TContextDestroy[ctx];
        ok === {True, 1}],
    True,
    TestID -> "TJit/prune-on-metal-keeps-the-pruned-output"
]

(* Several input-free dispatches of one size, each read at a different point of the chain
   y <- c_k w_k + y.  On a graphics processor the replay gives their outputs one buffer, which holds the
   last one's bytes once the capture has run: a pruned output is saved as its dispatch finishes, where a
   copy taken afterwards gave every reader the last weight. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{ctx = TContextNew["metal"], ok},
        If[ ! metalQ[], TContextDestroy[ctx]; Return[True, Module]];
        ok = TInContext[ctx,
            Module[{hs = Table[N[Mod[k Range[64], 7]] + k, {k, 4}], ws, body, pruned, xs, want},
                ws = TRealize[TTensorCreate[#]] & /@ hs;
                body = Function[x, Fold[Function[{acc, kw}, TRealize[TRealize[kw[[2]] * kw[[1]]] + acc]], x, Transpose[{{2., 3., 5., 7.}, ws}]]];
                pruned = TJit[body, "Prune" -> True];
                xs = Table[N[j] + 0. Range[64], {j, {1, 10, -3, 4}}];
                want = (2. hs[[1]] + 3. hs[[2]] + 5. hs[[3]] + 7. hs[[4]] + #) & /@ xs;
                {(Normal[pruned[TTensorCreate[#]]] & /@ xs) === want, replayedDispatches[pruned]}]];
        TContextDestroy[ctx];
        ok === {True, 4}],
    True,
    TestID -> "TJit/prune-saves-outputs-that-share-a-replay-buffer"
]

(* A tensor the body makes and the caller keeps: a loader that prepares a weight on first use and stores
   it, as a model's lazy weight loader does inside its captured forward.  Pruned, the weight is made once,
   so it must keep its own buffer through the replays (tinygrad holds every buffer a live tensor reaches
   out of its planner, engine/jit.py:161): the kept weights still read their values afterwards, and a
   second capture that reuses them computes with the right ones. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{ctx = TContextNew["metal"], ok},
        If[ ! metalQ[], TContextDestroy[ctx]; Return[{True, True, True}, Module]];
        ok = TInContext[ctx,
            Module[{hs = Table[N[Mod[k Range[64], 7]] + k, {k, 4}], ws, cache = <||>, load, first, second, xs, r1, kept, r2},
                ws = TRealize[TTensorCreate[#]] & /@ hs;
                load = Function[k, Lookup[cache, k, cache[k] = TRealize[ws[[k]] * 2.]]];
                first = TJit[Function[x, Fold[Function[{acc, k}, TRealize[load[k] + acc]], x, Range[4]]], "Prune" -> True];
                xs = Table[N[j] + 0. Range[64], {j, {1, 10, -3, 4}}];
                r1 = Normal[first[TTensorCreate[#]]] & /@ xs;
                kept = Normal /@ Values[KeySort[cache]];
                second = TJit[Function[x, Fold[Function[{acc, k}, TRealize[load[k] * 3. + acc]], x, Range[4]]], "Prune" -> True];
                r2 = Normal[second[TTensorCreate[#]]] & /@ xs;
                {r1 === ((2. Total[hs] + #) & /@ xs), kept === (2. # & /@ hs), r2 === ((6. Total[hs] + #) & /@ xs)}]];
        TContextDestroy[ctx];
        ok],
    {True, True, True},
    TestID -> "TJit/prune-keeps-a-tensor-the-caller-holds"
]

(* A value read while recording is a constant to every replay (tinygrad raises, tensor.py:276-280).  The
   message comes for what changes between the calls: an argument, a view of one, a recorded kernel's
   output, a tensor the body sets.  A table no call changes is read in silence. *)
readInside[read_] := Module[{f = TJit[Function[x, TRealize[x * Total[Flatten[{Normal[read[x]]}]]]]]},
    Normal[f[TTensorCreate[#]]] & /@ {{1., 2.}, {10., 20.}}]

VerificationTest[
    TInit[]; TReset[];
    readInside[TRealize[# * 2.] &],
    {{6., 12.}, {60., 120.}},
    {TJit::baked},
    TestID -> "TJit/reading-a-recorded-kernel's-output-is-reported"
]

VerificationTest[
    TInit[]; TReset[];
    readInside[Identity],
    {{3., 6.}, {30., 60.}},
    {TJit::baked},
    TestID -> "TJit/reading-an-argument-is-reported"
]

VerificationTest[
    TInit[]; TReset[];
    readInside[TRealize[#[[1 ;; 1]]] &],
    {{1., 2.}, {10., 20.}},
    {TJit::baked},
    TestID -> "TJit/reading-a-view-of-an-argument-is-reported"
]

VerificationTest[
    TInit[]; TReset[];
    Module[{acc = TTensorCreate[{0., 0.}]}, readInside[(TSet[acc, TRealize[# * 2.]]; acc) &]],
    {{6., 12.}, {60., 120.}},
    {TJit::baked},
    TestID -> "TJit/reading-a-tensor-the-body-sets-is-reported"
]

VerificationTest[
    TInit[]; TReset[];
    Module[{table = TRealize[TTensorCreate[{1., 3.}]]}, readInside[table &]],
    {{4., 8.}, {40., 80.}},
    TestID -> "TJit/reading-a-constant-table-is-silent"
]

(* A body that throws while recording gives its slot back: 70 of them, with 63 slots. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{x = TTensorCreate[{1., 2.}], f},
        Do[Catch[TJit[Function[y, TRealize[y + 1.]; Throw[k]]][x]], {k, 70}];
        f = TJit[Function[y, TRealize[y * 2.]]];
        {Normal[f[x]], Normal[f[TTensorCreate[{5., 6.}]]], TJitOpCount[f]}],
    {{2., 4.}, {10., 12.}, 1},
    TestID -> "TJit/a-body-that-throws-frees-its-slot"
]

(* A closure nobody holds gives its slot back: 70 of them, with 63 slots.  The first one's result keeps
   its values, and a closure still held replays. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{x = TTensorCreate[{1., 2.}], held = TJit[Function[y, TRealize[y * 2.]]], first, others},
        held[x];
        first = TJit[Function[y, TRealize[y * 3.]]][x];
        others = Table[Normal[TJit[Function[y, TRealize[y + k]]][x]], {k, 1., 70.}];
        {others === Table[{1., 2.} + k, {k, 1., 70.}], Normal[first], Normal[held[TTensorCreate[{5., 6.}]]]}],
    {True, {3., 6.}, {10., 12.}},
    TestID -> "TJit/closures-nobody-holds-free-their-slots"
]

(* TReset drops every capture.  A closure from before it records afresh; it used to replay whichever
   capture had taken its slot since. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[y, TRealize[y * 2.]]], g = TJit[Function[y, TRealize[y * 5.]]], after},
        f[TTensorCreate[{1., 2.}]];
        TReset[];
        after = Normal[#[TTensorCreate[{1., 2.}]]] & /@ {g, f};
        TJitDrop[f];
        {after, Normal[g[TTensorCreate[{3., 4.}]]]}],
    {{{5., 10.}, {2., 4.}}, {15., 20.}},
    TestID -> "TJit/a-closure-from-before-TReset-records-afresh"
]

(* The buffers of a capture made in another context are that context's.  Its closure is gone when the
   next capture releases it, and the default context's tensors, whose buffers have the same numbers,
   keep their values. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{kept = Table[TRealize[TTensorCreate[{1., 2.} k]], {k, 8}], ctx = TContextNew["cpu"], inside, later},
        inside = TInContext[ctx, Normal[TJit[Function[y, TRealize[y * 2.]]][TTensorCreate[{1., 2.}]]]];
        TJit[Function[y, TRealize[y + 1.]]][TTensorCreate[{7., 7.}]];
        later = Table[TRealize[TTensorCreate[{100., 100.}] + N[k]], {k, 8}];
        TContextDestroy[ctx];
        {inside, Normal /@ kept === Table[{1., 2.} k, {k, 8}], Normal /@ later === Table[{100., 100.} + k, {k, 8}]}],
    {{2., 4.}, True, True},
    TestID -> "TJit/a-capture-is-released-in-its-own-context"
]
