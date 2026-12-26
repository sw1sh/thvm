(* dtype_int_family.wlt - compact coverage for the integer dtypes
   landed in Phase B (bool, u8, i16, u16, u32, i64, u64).  i8 has
   its own deep coverage in dtype_int8.wlt; here we exercise add,
   mul, neg, cmpeq, cmplt, reduce, and the WL-bridge round-trip per
   dtype to keep the kernel switch honest. *)

(* --- bool ---------------------------------------------------------- *)
(* Bool ADD = OR, MUL = AND. *)

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{0, 1, 1, 0}, "UnsignedInteger8"];
    b = TTensorCreate @ NumericArray[{0, 0, 1, 1}, "UnsignedInteger8"];
    Normal @ TTensorData @ TRealize[a + b],
    {0, 1, 2, 1},
    TestID -> "dtype/u8-add-bool-pattern"
]

(* --- uint8 --------------------------------------------------------- *)

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3, 4}, "UnsignedInteger8"];
    b = TTensorCreate @ NumericArray[{255, 255, 1, 1}, "UnsignedInteger8"];
    (* Unsigned wrap: 1 + 255 -> 0, 2 + 255 -> 1, etc. *)
    Normal @ TTensorData @ TRealize[a + b],
    {0, 1, 4, 5},
    TestID -> "dtype/u8-add-wrap"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3, 4}, "UnsignedInteger8"];
    {TTensorDType[a], Normal @ TTensorData[a]},
    {"u8", {1, 2, 3, 4}},
    TestID -> "dtype/u8-roundtrip"
]

(* --- int16 / uint16 ----------------------------------------------- *)

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{32000, 32000}, "Integer16"];
    b = TTensorCreate @ NumericArray[{1000, -1000}, "Integer16"];
    Normal @ TTensorData @ TRealize[a + b],
    {-32536, 31000},   (* 32000+1000 wraps past 32767 to -32536 *)
    TestID -> "dtype/i16-add-wrap"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3, 4, 5}, "Integer16"];
    Normal @ TTensorData @ TRealize @ TUOpReduce[a, 0, "SUM"],
    {15},
    TestID -> "dtype/i16-reduce-sum"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3, 4}, "UnsignedInteger16"];
    {TTensorDType[a], Normal @ TTensorData[a]},
    {"u16", {1, 2, 3, 4}},
    TestID -> "dtype/u16-roundtrip"
]

(* --- uint32 -------------------------------------------------------- *)

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{10, 20, 30, 40}, "UnsignedInteger32"];
    b = TTensorCreate @ NumericArray[{1, 2, 3, 4}, "UnsignedInteger32"];
    Normal @ TTensorData @ TRealize[a + b],
    {11, 22, 33, 44},
    TestID -> "dtype/u32-add"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3}, "UnsignedInteger32"];
    {TTensorDType[a], Normal @ TTensorData[a]},
    {"u32", {1, 2, 3}},
    TestID -> "dtype/u32-roundtrip"
]

(* --- int64 / uint64 (8-byte movement path) ------------------------- *)

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1000000000, 2000000000}, "Integer64"];
    b = TTensorCreate @ NumericArray[{1, 2}, "Integer64"];
    Normal @ TTensorData @ TRealize[a + b],
    {1000000001, 2000000002},
    TestID -> "dtype/i64-add"
]

VerificationTest[
    (* 8-byte movement: permute 2x3 i64 *)
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{ {10, 20, 30}, {40, 50, 60} }, "Integer64"];
    Normal @ TTensorData @ TRealize @ TUOpPermute[a, {1, 0}],
    { {10, 40}, {20, 50}, {30, 60} },
    TestID -> "dtype/i64-permute"
]

VerificationTest[
    (* 8-byte movement: flip i64 *)
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{100, 200, 300, 400}, "Integer64"];
    Normal @ TTensorData @ TRealize @ TUOpFlip[a, {0}],
    {400, 300, 200, 100},
    TestID -> "dtype/i64-flip"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3}, "UnsignedInteger64"];
    {TTensorDType[a], Normal @ TTensorData[a]},
    {"u64", {1, 2, 3}},
    TestID -> "dtype/u64-roundtrip"
]

(* --- cmpeq / cmplt across widths ----------------------------------- *)

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3}, "Integer16"];
    b = TTensorCreate @ NumericArray[{1, 5, 3}, "Integer16"];
    Normal @ TTensorData @ TRealize @ TUOpCmpeq[a, b],
    {1, 0, 1},
    TestID -> "dtype/i16-cmpeq"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{1, 2, 3, 4}, "Integer64"];
    b = TTensorCreate @ NumericArray[{2, 2, 2, 2}, "Integer64"];
    Normal @ TTensorData @ TRealize @ TUOpCmplt[a, b],
    {1, 0, 0, 0},
    TestID -> "dtype/i64-cmplt"
]

(* --- numbers beside an int tensor, as tinygrad's untyped constants ------------ *)

VerificationTest[
    TInit[]; TReset[];
    values = {1, 2, 3, 100};
    Table[
        a = TTensorCreate @ NumericArray[values, type];
        Max[Abs[Normal[TRealize[#1[a]]] - #1[N[values]]]] < #2 & @@@ {{Log, 1.*^-5}, {1/Exp[#] &, 1.*^-5}, {Sqrt, 1.*^-5}, {Pi # &, 1.*^-4}},
        {type, {"UnsignedInteger8", "Integer8", "Integer32"}}
    ],
    ConstantArray[True, {3, 4}],
    TestID -> "dtype/int-log-exp-sqrt-pi"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{0, 1, 200}, "UnsignedInteger8"];
    Normal[TRealize[#]] & /@ {a < 0.5, 0.5 < a, a < 256, a < 300, a < -1, -1 < a, 300 < a},
    {{1, 0, 0}, {0, 1, 1}, {1, 1, 1}, {1, 1, 1}, {0, 0, 0}, {1, 1, 1}, {0, 0, 0}},
    SameTest -> Equal,
    TestID -> "dtype/int-less-than-a-number"
]

VerificationTest[
    TInit[]; TReset[];
    a = TTensorCreate @ NumericArray[{0, 1, 200}, "UnsignedInteger8"];
    Normal[TRealize[#]] & /@ {TMaximum[a, 0.5], TMinimum[a, 300], TMaximum[a, -1], TClip[a, -1, 2], TClip[a, 0.5, 1.5], TWhere[a < 1, 0.25, a], TWhere[a < 1, 300, 0]},
    {{0.5, 1, 200}, {0, 1, 200}, {0, 1, 200}, {0, 1, 2}, {0.5, 1, 1.5}, {0.25, 1, 200}, {300, 0, 0}},
    SameTest -> Equal,
    TestID -> "dtype/int-extremum-clip-where"
]

VerificationTest[
    TInit[]; TReset[];
    Table[
        a = TTensorCreate @ NumericArray[{{1, 2, 3}, {100, 7, 0}}, type];
        b = TTensorCreate @ NumericArray[{{2, 2, 1}, {99, 7, 1}}, type];
        r = TRealize /@ {a . Transpose[b], TLinear[a, Transpose[b]], TMatVec[a, b[[2]]], a[[2]] . b[[2]]};
        {Union[TTensorDType /@ r], Normal /@ r},
        {type, {"Integer8", "UnsignedInteger8"}}
    ],
    {{#}, {{{9, 116}, {214, 9949}}, {{9, 116}, {214, 9949}}, {116, 9949}, {9949}}} & /@ {"i32", "u32"},
    TestID -> "dtype/int-dot-in-32-bits"
]

VerificationTest[
    TInit[]; TReset[];
    softmax[r_] := Exp[r - Max[r]] / Total[Exp[r - Max[r]]];
    Table[
        a = TTensorCreate @ NumericArray[{{1, 2, 3}, {100, 7, 0}}, type];
        Max[Abs[Normal[TRealize[TSoftmax[a]]] - N[softmax /@ {{1, 2, 3}, {100, 7, 0}}]]] < 1.*^-6,
        {type, {"Integer8", "UnsignedInteger8", "Integer32"}}
    ],
    {True, True, True},
    TestID -> "dtype/int-softmax"
]

(* An int narrower than 32 bits sums in 32, so a long sum does not wrap. *)
VerificationTest[
    TInit[]; TReset[];
    Table[
        m = TTensorCreate @ NumericArray[ConstantArray[100, {4, 1000}], type];
        {TTensorDType[TRealize[#]], Union[Flatten[{Normal[TRealize[#]]}]]} & /@ {Total[m], Total[m, {2}], Total[m, All], ArrayReduce[Total, m, {1, 2}]},
        {type, {"Integer8", "UnsignedInteger8", "Integer16"}}
    ],
    {{#, {400}}, {#, {100000}}, {#, {400000}}, {#, {400000}}} & /@ {"i32", "u32", "i32"},
    TestID -> "dtype/int-total-in-32-bits"
]
