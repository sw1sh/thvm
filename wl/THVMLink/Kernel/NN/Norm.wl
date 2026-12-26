(* ::Package:: *)
(* NN/Norm.wl - normalization layers: LayerNorm (+ affine), RMSNorm,
   GroupNorm, and BatchNorm (inference + training form). *)

BeginPackage["WolframInstitute`THVMLink`", {"GeneralUtilities`"}];

SetUsage[TLayerNorm, "TLayerNorm[x$] and TLayerNorm[x$, eps$] normalise along the last axis: y = (x$ - mean) / sqrt(var + eps$), the biased variance (tinygrad's layernorm). Default eps$ = 1e-5."];
SetUsage[TLayerNormAffine, "TLayerNormAffine[x$, gamma$, beta$] applies TLayerNorm[x$] then multiplies by gamma$ and adds beta$ along the last axis. GPT-2's layer-norm carries learned gamma/beta; bare TLayerNorm normalises only."];
SetUsage[TRMSNorm, "TRMSNorm[x$, weight$, eps$] is RMS normalisation over the last axis: y = x$ * rsqrt(mean(x$^2) + eps$) * weight$, with weight$ a rank-1 {D} gain over the feature axis. The per-head q/k norm of FLUX / Qwen3 attention and the LLaMA-style pre-norm. No mean-subtraction (unlike LayerNorm)."];
SetUsage[TGroupNorm, "TGroupNorm[x$, weight$, bias$, groups$, eps$] is GroupNorm over a {C, H, W} tensor: split C into groups$ groups, normalise each group over its (C/groups$, H, W) elements, then apply a per-channel affine weight$/bias$ ({C}). The VAE / U-Net spatial normalisation."];
SetUsage[TBatchNorm, "TBatchNorm[x$, gamma$, beta$, mean$, var$] and TBatchNorm[x$, gamma$, beta$, mean$, var$, eps$] apply the inference-form batch-norm y = gamma$ * (x$ - mean$) / sqrt(var$ + eps$) + beta$ along the channel axis. x$ is rank-3 {C, H, W} or rank-4 {B, C, H, W}; gamma$, beta$, mean$, var$ are all rank-1 {C}. Default eps$ = 1e-5."];
SetUsage[TBatchNormTrain, "TBatchNormTrain[x$, gamma$, beta$] and TBatchNormTrain[x$, gamma$, beta$, eps$] compute batch-norm using statistics from x$, then apply per-channel gamma$ and beta$. Supports rank-3 {C, H, W} and rank-4 {B, C, H, W}."];

Begin["`Private`"];

(* TLayerNorm[x, eps] - normalize along the last axis.
       mean    = sum(x)         / N        scalar (per "row" if rank > 1)
       var     = sum((x-mean)^2) / N
       y       = (x - mean) / sqrt(var + eps)

   For a rank-1 input {N}, both reductions collapse to true scalars.
   For higher rank, reductions drop the last axis and we reshape +
   EXPAND back to broadcast across that axis (same shape pattern as
   TSoftmax).

   Two REDUCEs (mean + var) means the Phase-3 single-REDUCE relaxation
   doesn't fire; layernorm currently materializes mean as its own
   kernel.  The variance + normalise tail then fuses into one kernel
   via the same softmax-style relaxation when var's broadcast chain
   ends in an EXPAND (which it does - (x - mean) feeds into a
   square-sum-recip-sqrt-broadcast-mul). *)
TLayerNorm[x_TTerm] := TLayerNorm[x, 1.0*^-5]
TLayerNorm[x_TTerm, eps_ ? NumericQ] := inFloat[nnCall[TLayerNorm, "layernorm", {#}, {-1}, {eps}] &, x]

(* f[x], an f16 x computed in f32: the square of 256 is past 65504, and a variance of inf
   normalizes every element to 0. *)
inFloat[f_, x_] := If[tUopDType[x] === "f16", TUOpCast[f[TUOpCast[x, "f32"]], "f16"], f[x]]

TLayerNormAffine[x_TTerm, gamma_TTerm, beta_TTerm] := With[{shape = tUopShape[x], norm = TLayerNorm[x]},
    Module[{rank, gammaB, betaB, broadcastShape},
        rank = Length[shape];
        broadcastShape = ConstantArray[1, rank];
        broadcastShape[[rank]] = shape[[rank]];
        (* Reshape rank-1 {D} -> {1,...,1,D} then EXPAND to full
           shape.  Without the explicit EXPAND, the elementwise
           numel-cycle in MUL/ADD reads gamma/beta in the wrong
           stride pattern across the leading axes and silently
           produces denormals.  Tested at seq=4, dim=16: bare
           {seq,dim}*{1,dim} returns garbage; EXPAND[{1,dim} ->
           {seq,dim}] is correct. *)
        gammaB = TUOpExpand[TUOpReshape[gamma, broadcastShape], shape];
        betaB = TUOpExpand[TUOpReshape[beta, broadcastShape], shape];
        norm * gammaB + betaB
    ]
]

(* The mean of x over the axes, highest first, n elements in all. *)
meanOver[x_, axes_List, n_] := Fold[TUOpReduce[#1, #2, "SUM"] &, x, axes] / n

(* TRMSNorm[x, weight, eps]: RMS norm over the last axis (the FLUX / Qwen3
   per-head q/k norm and the LLaMA pre-norm), weight a rank-1 {D} gain:
       y = x * rsqrt(mean(x^2) + eps) * weight
   No mean-subtraction.  mean(x^2) drops the last axis; reshape + EXPAND it
   (and the weight) back to broadcast over the feature axis. *)
TRMSNorm[x_TTerm, weight_TTerm, eps_ ? NumericQ] := With[{shape = tUopShape[x]},
    Module[{rank, d, sumShape, normed, wB},
        rank = Length[shape];
        d = Last[shape];
        sumShape = ReplacePart[shape, rank -> 1];
        normed = inFloat[
            t |-> t * TUOpExpand[TUOpReshape[1 / Sqrt[meanOver[t * t, {rank - 1}, d] + eps], sumShape], shape],
            x];
        wB = TUOpExpand[TUOpReshape[weight, Append[ConstantArray[1, rank - 1], d]], shape];
        normed * wB
    ]
]

(* TGroupNorm[x, weight, bias, groups, eps]: GroupNorm over {C, H, W}:
   split C into `groups` groups, normalise each group over its
   (C/groups, H, W) elements, then per-channel affine.  The VAE / U-Net
   spatial normalisation. *)
TGroupNorm[x_TTerm, weight_TTerm, bias_TTerm, groups_Integer, eps_ ? NumericQ] := With[{shape = tUopShape[x]},
    Module[{c, h, w, gsz, perGroup, normed, wB, bB},
        {c, h, w} = shape;
        gsz = c * h * w / groups;
        perGroup = t |-> TUOpExpand[TUOpReshape[t, {groups, 1}], {groups, gsz}];
        normed = inFloat[
            t |-> With[{xc = t - perGroup[meanOver[t, {1}, gsz]]},
                xc * perGroup[1 / Sqrt[meanOver[xc * xc, {1}, gsz] + eps]]],
            TUOpReshape[x, {groups, gsz}]];
        normed = TUOpReshape[normed, shape];
        wB = TUOpExpand[TUOpReshape[weight, {c, 1, 1}], shape];
        bB = TUOpExpand[TUOpReshape[bias, {c, 1, 1}], shape];
        normed * wB + bB
    ]
]

(* TBatchNorm[x, gamma, beta, mean, var, eps] - inference form.
       y[c, h, w] = gamma[c] * (x[c, h, w] - mean[c]) / sqrt(var[c] + eps)
                  + beta[c]
   Refactored so the per-channel scale/shift collapse to scalar
   computations once each: scale = gamma / sqrt(var + eps),
   shift = beta - mean * scale.  Then both broadcast across {H, W}
   as one MUL + one ADD on the rank-3 tensor.  Rank-1 ops on {C}
   stay tiny; the rank-3 ops fuse cleanly with the JIT path. *)
TBatchNorm[x_TTerm, gamma_TTerm, beta_TTerm, mean_TTerm, var_TTerm] := TBatchNorm[x, gamma, beta, mean, var, 1.0*^-5]
TBatchNorm[x_TTerm, gamma_TTerm, beta_TTerm, mean_TTerm, var_TTerm, eps_ ? NumericQ] := With[{shape = tUopShape[x]},
    Module[{rank, b, c, h, w, scaleC, shiftC, bcastShape, scaleBcast, shiftBcast},
        rank = Length[shape];
        If[ rank === 3,
            c = shape[[1]];
            h = shape[[2]];
            w = shape[[3]];
            bcastShape = {c, 1, 1}
            ,
            If[ rank === 4,
                b = shape[[1]];
                c = shape[[2]];
                h = shape[[3]];
                w = shape[[4]];
                bcastShape = {1, c, 1, 1}
                ,
                Return @ Failure["NotImplemented", <|"Message" -> "TBatchNorm expects rank-3 or rank-4 input", "InputShape" -> shape|>]
            ]
        ];
        scaleC = gamma / Sqrt[var + eps];
        shiftC = beta - mean * scaleC;
        scaleBcast = TUOpExpand[TUOpReshape[scaleC, bcastShape], shape];
        shiftBcast = TUOpExpand[TUOpReshape[shiftC, bcastShape], shape];
        x * scaleBcast + shiftBcast
    ]
]

TBatchNormTrain[x_TTerm, gamma_TTerm, beta_TTerm] := TBatchNormTrain[x, gamma, beta, 1.0*^-5]
TBatchNormTrain[x_TTerm, gamma_TTerm, beta_TTerm, eps_ ? NumericQ] := With[{shape = tUopShape[x]},
    Module[{rank, b, c, h, w, axes, reduceCount, bcastShape, broadcast, normed},
        rank = Length[shape];
        If[ rank === 3,
            c = shape[[1]];
            h = shape[[2]];
            w = shape[[3]];
            reduceCount = h * w;
            bcastShape = {c, 1, 1};
            axes = {2, 1}
            ,
            If[ rank === 4,
                b = shape[[1]];
                c = shape[[2]];
                h = shape[[3]];
                w = shape[[4]];
                reduceCount = b * h * w;
                bcastShape = {1, c, 1, 1};
                axes = {3, 2, 0}
                ,
                Return @ Failure["NotImplemented", <|"Message" -> "TBatchNormTrain expects rank-3 or rank-4 input", "InputShape" -> shape|>]
            ]
        ];
        broadcast[t_] := TUOpExpand[TUOpReshape[t, bcastShape], shape];
        normed = inFloat[
            t |-> With[{centered = t - broadcast[meanOver[t, axes, reduceCount]]},
                centered / Sqrt[broadcast[meanOver[centered * centered, axes, reduceCount]] + eps]],
            x];
        normed * broadcast[gamma] + broadcast[beta]
    ]
]

End[];

EndPackage[];
