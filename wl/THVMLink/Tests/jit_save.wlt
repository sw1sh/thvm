(* jit_save.wlt - TJitSave and TJitLoad: a recording as a file, and back.  The file holds the kernels and
   the tensors they read, so a loaded closure computes what the recorded one does without the function;
   a tensor given as a ref stays out of it.  py/tests/test_jit_save.py tests the C side (src/jit/save.c)
   with more kinds of kernel.  Small tensors on the default device. *)

withFile[body_] := With[{file = FileNameJoin[{$TemporaryDirectory, "thvm-" <> CreateUUID[] <> ".safetensors"}]},
    Internal`WithLocalSettings[Null, body[file], Quiet @ DeleteFile[file]]]

weights[] := TRealize[TTensorCreate[{{0.5, -0.25, 0.125}, {0.25, 0.5, -0.5}, {-0.125, 0.25, 0.5}}]]

inputs = {{{1., 2., 3.}, {-2., 0., 4.}}, {{0., 1., 0.}, {5., 5., 5.}}, {{-1., -2., -3.}, {7., 0., 0.5}}};

(* The loaded closure computes the recorded one's bits, whatever was realized in between. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{w = weights[], f, want, load},
        f = TJit[Function[x, TRealize[Exp[TRealize[TMatMul[x, w]]] + 1.]]];
        want = Normal[f[TTensorCreate[#]]] & /@ inputs;
        withFile[Function[file,
            TJitSave[f, file] === file && (
                TJitDrop[f];
                Normal[TRealize[TTensorCreate[N @ Range[64]] * 3.]];
                load = TJitLoad[file];
                (Normal[load[TTensorCreate[#]]] & /@ inputs) === want && TJitOpCount[load] > 0)]]],
    True,
    TestID -> "TJitSave/a-loaded-closure-computes-the-recorded-values"
]

(* The result keeps its lists, its associations and an argument it returns; a tensor in it may be a view. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[x, <|"sum" -> {TRealize[x + 1.], Null}, "x" -> x, "t" -> Transpose[TRealize[x * 2.]]|>]], load, r},
        f[TTensorCreate[First[inputs]]];
        withFile[Function[file,
            TJitSave[f, file, "Metadata" -> <|"name" -> "test"|>];
            load = TJitLoad[File[file]];
            r = load[TTensorCreate[inputs[[2]]]];
            {TSafeTensorLoadMetadata[file]["name"], Normal[r["sum"][[1]]], r["sum"][[2]], Normal[r["x"]], Normal[TRealize[r["t"]]]}]]],
    {"test", inputs[[2]] + 1., Null, inputs[[2]], Transpose[2. inputs[[2]]]},
    TestID -> "TJitSave/the-result-keeps-its-structure"
]

(* A ref stays out of the file and is given again, by name, on loading. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{w = weights[], f, want},
        f = TJit[Function[x, TRealize[TMatMul[x, w]]]];
        want = Normal[f[TTensorCreate[First[inputs]]]];
        withFile[Function[file,
            TJitSave[f, file, "Refs" -> <|"w" -> w|>];
            {Length[TSafeTensorLoad[file]],
             Normal[TJitLoad[file, "Refs" -> <|"w" -> weights[]|>][TTensorCreate[First[inputs]]]] === want,
             FailureQ[Quiet[TJitLoad[file], TJitLoad::refs]]}]]],
    {0, True, True},
    TestID -> "TJitSave/a-ref-is-given-again-on-loading"
]

(* A saved recording has its number arguments and its shapes built in. *)
VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[{x, s}, TRealize[x * s]]], load, x = TTensorCreate[First[inputs]]},
        f[x, 3.];
        withFile[Function[file,
            TJitSave[f, file];
            load = TJitLoad[file];
            {Normal[load[x, 3.]] === 3. First[inputs],
             FailureQ[load[x, 4.]],
             FailureQ[load[TTensorCreate[{1., 2.}], 3.]],
             TJitDrop[load]; FailureQ[load[x, 3.]]}]]],
    {True, True, True, True},
    {TJit::args, TJit::args, TJit::dropped},
    TestID -> "TJitLoad/other-arguments-are-refused"
]

VerificationTest[
    TInit[]; TReset[];
    Module[{f = TJit[Function[x, {TRealize[x * 2.], "name"}]]},
        f[TTensorCreate[{1., 2.}]];
        withFile[Function[file,
            {FailureQ[TJitSave[TJit[Function[x, x]], file]],
             FailureQ[TJitSave[f, file]],
             TSafeTensorSave[<|"a" -> TTensorCreate[{1., 2.}]|>, file]; FailureQ[TJitLoad[file]]}]]],
    {True, True, True},
    {TJitSave::none, TJitSave::result, TJitLoad::format},
    TestID -> "TJitSave/what-cannot-be-saved-or-loaded"
]
