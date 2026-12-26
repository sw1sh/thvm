(* ::Package:: *)
(* NN/Embedding.wl - gather / take-along-axis, table embedding lookup, and
   the sinusoidal timestep / position embedding. *)

BeginPackage["WolframInstitute`THVMLink`", {"GeneralUtilities`"}];

SetUsage[TGather, "TGather[x$, axis$, index$] selects one element per slice along axis$ (0-indexed): out[$$, 0, $$] = x$[$$, index$, $$], keeping axis$ at size 1. The result has the dtype of x$, and is 0 where index$ is outside the axis. index$ is an integer TTerm or host list giving one index per slice (x$'s shape with axis$ -> 1, or the flat per-slice list). The gradient scatters the cotangent back to the selected positions, so it trains. See TTakeAlongAxis for the numpy (index$, axis$) order."];
SetUsage[TTakeAlongAxis, "TTakeAlongAxis[x$, index$, axis$] is TGather[x$, axis$, index$] with the numpy take_along_axis argument order: select x$ at integer index$ along axis$, keeping the axis at size 1. This is the per-sample selection a policy gradient uses to pick each action's log-prob from {batch, n_actions} logits$ with a {batch} action list (axis$ = 1)."];
SetUsage[TEmbedding, "TEmbedding[table$, idx$] returns row idx$ of a {V, D} table$ as a TTerm of shape {D}. idx$ is a host-side integer; TEmbeddingMatrix takes a tensor of them."];
SetUsage[TEmbeddingMatrix, "TEmbeddingMatrix[table$, ids$] gives the rows ids$ (0-indexed) of a {V, D} table$. ids$ is a list of integers, which gives a {Length[ids$], D} matrix, an array of them, or an integer TTerm, whose shape followed by {D} is the result's and which is read when the graph runs: an id outside the table gives a row of zeros. The gradient adds up over the ids that name one row."];
SetUsage[TSinusoidalEmbedding, "TSinusoidalEmbedding[t$, dim$] returns the {dim$} sinusoidal timestep / position embedding of scalar t$ in the diffusers cos-first order (flip_sin_to_cos): concat[cos(t$ * freqs), sin(t$ * freqs)] with freqs[i] = exp(-log(10000) * i / (dim$/2)). The weight-free part of a diffusion-model time embedder. t$ is a host number (or list), dim$ the embedding width."];

Begin["`Private`"];

(* === gather / take-along-axis ===
   nn_gather (src/nn/gather.c), tinygrad's gather: the index has the rank of x, and a position
   outside the axis reads 0.  TGather gives one position for every slice along the axis, slicesAt
   positions that each stand for a whole slice. *)
gather[head_, x_, axis_, index_] := nnCall[head, "gather", {x, index}, {axis}]

(* A position for each element of whole slices of a tensor of this shape, from the int tensor index
   of their places along axis. *)
sliceIndex[shape_, axis_, index_] := With[{n = Times @@ tUopShape[index]},
    TUOpExpand[
        TUOpReshape[index, ReplacePart[ConstantArray[1, Length[shape]], axis + 1 -> n]],
        ReplacePart[shape, axis + 1 -> n]]]

(* The slices of x at those places, the axes of index in the place of that one. *)
slicesAt[head_, x_, axis_, index_] := With[{shape = tUopShape[x]},
    TUOpReshape[
        gather[head, x, axis, sliceIndex[shape, axis, index]],
        Join[Take[shape, axis], tUopShape[index], Drop[shape, axis + 1]]]]

(* x with vals, slices as slicesAt gives them, added in ("SUM") or put in ("REPLACE", the last of a
   repeated place) by nn_scatter (src/nn/scatter.c), in x's dtype. *)
scatterSlices[head_, kind_, x_, axis_, index_, vals_] := With[{at = sliceIndex[tUopShape[x], axis, index]},
    Replace[
        nnCall[head, "scatter", {x, at, TUOpReshape[vals, tUopShape[at]]}, {axis, scatterKindCode[kind]}],
        y_TTerm :> TUOpCast[y, tUopDType[x]]]]

(* A list's positions outside the axis are all -1, so each of them fits an i32. *)
indexTensor[index_TTerm, _] := If[intDTypeQ[tUopDType[index]], index, TUOpCast[index, "i32"]]
indexTensor[index_List, n_] := TTensorCreate[Clip[Round[index], {0, n - 1}, {-1, -1}], "i32"]

(* The index holds one position for every slice along axis: a shorter list would leave slices
   without one. *)
gatherArgsOkQ[shape_List, axis_Integer, index_] := 0 <= axis < Length[shape] &&
    With[{want = Times @@ ReplacePart[shape, axis + 1 -> 1], got = gatherIndexShape[index]},
        ListQ[got] && Times @@ got === want]
gatherArgsOkQ[__] := False
gatherIndexShape[index_List] := Dimensions[index]
gatherIndexShape[index_TTerm] := tUopShape[index]
gatherIndexShape[_] := $Failed
TGather::args = "TGather on a tensor of shape `1` along axis `2` needs an index with one position for every slice; the index has shape `3`.";

TGather[x_TTerm, axis_Integer, index_] /; gatherArgsOkQ[tUopShape[x], axis, index] := With[{shape = tUopShape[x]},
    gather[TGather, x, axis, TUOpReshape[indexTensor[index, shape[[axis + 1]]], ReplacePart[shape, axis + 1 -> 1]]]]
TGather[x_TTerm, axis_Integer, index_] := Null /; (Message[TGather::args, tUopShape[x], axis, gatherIndexShape[index]]; False)

TTakeAlongAxis[x_TTerm, index_, axis_Integer] := TGather[x, axis, index]

TEmbedding[table_TTerm, idx_Integer] := With[{shape = tUopShape[table]},
    Module[{d},
        d = shape[[2]];
        TUOpReshape[TUOpShrink[table, {{idx, idx + 1}, {0, d}}], {d}]
    ]
]

(* A list of ids is checked here; a tensor's are read when the graph runs, and one outside the table
   gives a row of zeros. *)
rowIdsQ[ids_TTerm, _] := intDTypeQ[tUopDType[ids]]
rowIdsQ[ids_List, n_] := ArrayQ[ids, _, IntegerQ] && ids =!= {} && 0 <= Min[ids] && Max[ids] < n
rowIdsQ[_, _] := False
TEmbeddingMatrix::ids = "The ids `1` are not integers from 0 to `2`, the rows of the table.";

TEmbeddingMatrix[table_TTerm, ids_] /; rowIdsQ[ids, First[tUopShape[table]]] :=
    slicesAt[TEmbeddingMatrix, table, 0, indexTensor[ids, First[tUopShape[table]]]]
TEmbeddingMatrix[table_TTerm, ids_] := thvmFailure[TEmbeddingMatrix::ids, Short[ids], First[tUopShape[table]] - 1]

(* TSinusoidalEmbedding[t, dim]: diffusers get_timestep_embedding, cos-first
   (flip_sin_to_cos): freqs[i] = exp(-log(10000) * i / (dim/2)) for i in
   [0, dim/2); embedding = concat[cos(t*freqs), sin(t*freqs)].  Weight-free, so
   it is host-computed and wrapped as a TTerm leaf. *)
TSinusoidalEmbedding[t_ ? NumericQ, dim_Integer] := With[{half = dim / 2},
    With[{freqs = Exp[-Log[10000.] Range[0, half - 1] / half]},
        With[{args = t freqs},
            TTensorCreate[N @ Join[Cos[args], Sin[args]]]
        ]
    ]
]

End[];

EndPackage[];
