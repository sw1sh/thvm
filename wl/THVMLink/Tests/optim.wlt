(* optim.wlt - TOptim["SGD"] / TOptim["Adam"] recursive lambda
   constructors.  The SGD case mirrors the recursion expected of any
   optimizer: a Wolfram-side gradient closure feeds the per-iteration
   step.  Numerics here match wl/THVMLink/Tests/sgd.wlt's
   "recursive-three-iters" check, which constructs the same loop by
   hand. *)

(* Shared gradient closure: d/dw [L2(w - target)] = 2(w - target).
   We build it as a TUOp graph each time the loop substitutes w. *)

VerificationTest[
    TInit[];
    target = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0}, "Real32"];
    lr     = TUOpConst[0.1, "f32"];
    gradFn = Function[w, TGrad[TL2Loss[TUOpAdd[w, TUOpNeg[target]]], w]];
    w0     = TTensorCreate @ NumericArray[{0.0, 0.0, 0.0}, "Real32"];
    out    = TOptim["SGD", lr][gradFn, w0, 3];
    Round[Normal @ TTensorData @ TRealize @ out, 0.001],
    {0.488, 0.976, 1.464},
    TestID -> "optim/sgd-three-iters-matches-by-hand-recursion"
]

(* zero iters returns w0 unchanged *)
VerificationTest[
    TInit[];
    target = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0}, "Real32"];
    lr     = TUOpConst[0.1, "f32"];
    gradFn = Function[w, TGrad[TL2Loss[TUOpAdd[w, TUOpNeg[target]]], w]];
    w0     = TTensorCreate @ NumericArray[{0.0, 0.0, 0.0}, "Real32"];
    out    = TOptim["SGD", lr][gradFn, w0, 0];
    Normal @ TTensorData @ TRealize @ out,
    {0.0, 0.0, 0.0},
    TestID -> "optim/sgd-zero-iters-returns-w0"
]

(* Adam construction smoke test - builds the recursive lambda
   without firing it.  Numeric correctness lands in the next task
   item (one-step + two-step against hand-computed references). *)
VerificationTest[
    TInit[];
    w0 = TTensorCreate @ NumericArray[{0.0, 0.0, 0.0}, "Real32"];
    Head @ TOptim["Adam", TUOpConst[0.001, "f32"], 0.9, 0.999, 1.*^-8][
        Function[w, w], w0, 0],
    TTerm,
    TestID -> "optim/adam-construct-returns-TTerm"
]

(* === Adam numerics ===

   Hand-computed against the textbook Adam update for a tiny
   quadratic loss L(w) = ||w - target||^2 with target = {1, 2, 3}.

   Step 1 (w = 0, m = v = 0, b1pow = beta1 = 0.9, b2pow = beta2 = 0.999):
       g       = 2(w - target) = {-2, -4, -6}
       m'      = 0.1 * g                      = {-0.2, -0.4, -0.6}
       v'      = 0.001 * g^2                  = {0.004, 0.016, 0.036}
       m_hat   = m' / (1 - 0.9)   = m' / 0.1  = {-2, -4, -6}
       v_hat   = v' / (1 - 0.999) = v' / 0.001= {4, 16, 36}
       update  = lr * m_hat / sqrt(v_hat)     = 0.1 * {-1, -1, -1}
       w_1     = w - update                   = {0.1, 0.1, 0.1}
   Bias correction makes step magnitude exactly `lr` per coord on
   the first step regardless of g's scale - that's Adam's whole
   point.

   Step 2 carries the same "step magnitude == lr" property to a
   precision of 0.001 (eps is negligible at this scale), so the
   two-step result is roughly 2*lr per coord = {0.2, 0.2, 0.2}. *)

VerificationTest[
    TInit[];
    target = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0}, "Real32"];
    lr     = TUOpConst[0.1, "f32"];
    gradFn = Function[w, TGrad[TL2Loss[TUOpAdd[w, TUOpNeg[target]]], w]];
    w0     = TTensorCreate @ NumericArray[{0.0, 0.0, 0.0}, "Real32"];
    out    = TOptim["Adam", lr, 0.9, 0.999, 1.*^-8][gradFn, w0, 1];
    Round[Normal @ TTensorData @ TRealize @ out, 0.001],
    {0.1, 0.1, 0.1},
    TestID -> "optim/adam-one-step-bias-corrected-magnitude-lr"
]

VerificationTest[
    TInit[];
    target = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0}, "Real32"];
    lr     = TUOpConst[0.1, "f32"];
    gradFn = Function[w, TGrad[TL2Loss[TUOpAdd[w, TUOpNeg[target]]], w]];
    w0     = TTensorCreate @ NumericArray[{0.0, 0.0, 0.0}, "Real32"];
    out    = TOptim["Adam", lr, 0.9, 0.999, 1.*^-8][gradFn, w0, 2];
    Round[Normal @ TTensorData @ TRealize @ out, 0.001],
    {0.2, 0.2, 0.2},
    TestID -> "optim/adam-two-step-bias-corrected-cumulative"
]

VerificationTest[
    TInit[];
    target = TTensorCreate @ NumericArray[{1.0, 2.0, 3.0}, "Real32"];
    lr     = TUOpConst[0.1, "f32"];
    gradFn = Function[w, TGrad[TL2Loss[TUOpAdd[w, TUOpNeg[target]]], w]];
    w0     = TTensorCreate @ NumericArray[{0.0, 0.0, 0.0}, "Real32"];
    out    = TOptim["Adam", lr, 0.9, 0.999, 1.*^-8][gradFn, w0, 0];
    Normal @ TTensorData @ TRealize @ out,
    {0.0, 0.0, 0.0},
    TestID -> "optim/adam-zero-iters-returns-w0"
]

(* === the dtype of a step: f64 for an f64 weight, f32 for a half-precision one === *)

VerificationTest[
    TInit[];
    target = {1., 2., 3.} / 7;
    w0 = {0.1, -0.2, 0.3};
    lossOf = w |-> TL2Loss[w - TTensorCreate[target, "f64"]];
    gradFn = w |-> TGrad[lossOf[w], w];
    gradAt[w_] := 2 (w - target);
    sgd = Nest[# - 0.1 gradAt[#] &, w0, 3];
    adam = First @ Fold[
        {s, t} |-> With[{g = gradAt[s[[1]]]},
            With[{m = 0.9 s[[2]] + 0.1 g, v = 0.999 s[[3]] + 0.001 g^2},
                {s[[1]] - 0.1 m / (1 - 0.9^t) / (Sqrt[v / (1 - 0.999^t)] + 1.*^-8), m, v}]],
        {w0, 0, 0},
        Range[3]];
    {
        Max[Abs[Normal[TRealize[TOptim["SGD", TUOpConst[0.1, "f64"]][gradFn, TTensorCreate[w0, "f64"], 3]]] - sgd]] < 1.*^-14,
        Max[Abs[Normal[TRealize[TOptim["Adam", TUOpConst[0.1, "f64"], 0.9, 0.999, 1.*^-8][gradFn, TTensorCreate[w0, "f64"], 3]]] - adam]] < 1.*^-12
    },
    {True, True},
    TestID -> "optim/f64-steps-are-f64"
]

(* The first Adam step is lr per coordinate however small the gradient is, here 2^-10. *)
VerificationTest[
    TInit[];
    adamStepOf[dtype_, momentDType_] := With[{
        w = TTensorCreate[{1., -0.5, 0.25}, dtype],
        m = TZeros[{3}, momentDType],
        v = TZeros[{3}, momentDType]
    },
        Replace[
            TAdam[Total[w * TTensorCreate[{1., -1., 1.} / 1024, dtype]], {w}, {m}, {v}, 1, "lr" -> 0.125],
            {l_List :> Normal[TRealize[TUOpCast[First[l], "f32"]]], f_Failure :> f["Tag"]}]
    ];
    {adamStepOf["f16", "f32"], adamStepOf["bf16", "f32"], adamStepOf["f16", "f16"]},
    {{0.875, -0.375, 0.125}, {0.875, -0.375, 0.125}, "moments"},
    {TAdam::moments},
    TestID -> "optim/adam-half-weights-need-f32-moments"
]
