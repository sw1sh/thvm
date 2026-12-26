(* ::Package:: *)
(* Jit.wl - capture / replay of a kernel-dispatch sequence.

   Per-iteration cost in a tight training loop
   (wl/Examples/beautiful-mnist/train.wls) is dominated by re-running
   the scheduler - realize_classify, topo-sort, materialize - on a
   graph whose shape is identical across iterations.  Only the input
   bytes change.

   TJit captures the kernel-dispatch sequence on the first call and
   replays it on subsequent calls.  Replay skips the scheduler
   entirely: it walks the recorded (kid, in_buf_ids, out_buf_id)
   tuples and dispatches each KernelEntry directly.  The dispatch
   target reads buffer bytes the caller refreshed (typically via
   TSet on a pre-allocated input TenDesc), so each replay computes
   against fresh data.

   Public surface
     TJit[fn]                     - HoldFirst.  Returns a closure
                                     that captures fn on first call,
                                     replays on subsequent calls.
     TJitOpCount[closure]         - captured op count (0 if not yet
                                     fired).
     TJitDrop[closure]            - release the slot the closure
                                     holds; next call re-captures.
     TJitSave[closure, file]      - write the capture to a file.
     TJitLoad[file]               - a closure that replays it.

   The captured sequence is keyed only on slot id.  TJit does NOT
   track input shape changes - if the wrapped fn's GRAPH SHAPE
   depends on inputs (e.g. branching on a Variable), the user
   should TJitDrop and re-capture when the shape changes. *)

BeginPackage["WolframInstitute`THVMLink`", {"GeneralUtilities`"}];

SetUsage[TJit, "TJit[fn$] returns a closure that captures fn$'s kernel-dispatch sequence on the first call and replays it on later calls, returning the same result handle whose buffer each replay rewrites.
closure$[x$] passes per-call TTerm inputs: the first call captures over x$, and each later call rebinds its input in place (tinygrad's input_replace), so a fixed forward generates by closure$[next$] with no explicit TSet.
Per-call wallclock drops from materialize+dispatch to dispatch only. HoldFirst; recapture with TJitDrop[closure$] then re-create.
TJit[fn$, \"Prune\" -> True] replays only the dispatches that depend on the call's inputs: one that reads no input, directly or through another dispatch, ran for the last time in the capture call (tinygrad's TinyJit prune)."];
SetUsage[TJitOpCount, "TJitOpCount[closure$] returns the number of kernel dispatches captured for the JIT closure (0 before the first call)."];
SetUsage[TJitCaptureOps, "TJitCaptureOps[closure$] returns the decoded captured TJit replay sequence as a list of associations.
Dispatch rows carry Kid, DispatchKind, ProgramKey, NInputs, OutBuf, Input0, Input1, OutputNumel, OpCount, ScalarUopCount, TileUopCount, ReplaySkip, and ReplayPacked; assign rows carry DstTid and SrcTid."];
SetUsage[TJitCaptureRuns, "TJitCaptureRuns[closure$] groups a captured TJit replay sequence into consecutive dispatch runs split by assign records, with per-run dispatch-kind, program-key, output-size, and lowering summaries."];
SetUsage[TJitCaptureGraphRuns, "TJitCaptureGraphRuns[closure$] groups a captured TJit replay sequence into Metal ICB-eligible replay chunks of live metal-tile dispatches (metal-alias records consumed but not encoded), split by assign and non-tile dispatch records."];
SetUsage[TJitCaptureSummary, "TJitCaptureSummary[closure$] returns compact counts for a captured TJit replay sequence: dispatch/assign counts, dispatch-kind counts, consecutive dispatch-run lengths, top program-key counts, and the largest dispatch runs."];
SetUsage[TJitDrop, "TJitDrop[closure$] releases the JIT closure's capture slot so the closure re-captures on its next call."];
SetUsage[TJitSave, "TJitSave[closure$, file$] writes what the TJit closure closure$ recorded, its kernels and the tensors they read, to file$ and returns file$.
TJitLoad reads the file, in this session or a new one; thvm.engine.jit.jit_load reads it in Python.
TJitSave[closure$, file$, \"Refs\" -> <|name$ -> t$, $$|>] leaves the tensors t$ out of the file, and \"Metadata\" -> <|key$ -> value$, $$|> adds strings to its header."];
SetUsage[TJitLoad, "TJitLoad[file$] returns a closure that replays the recording in file$, written by TJitSave or by thvm.engine.jit.jit_save in Python, without the function it was made from.
Its arguments are tensors of the recorded shapes and types, and the numbers and strings the recording was made with.
TJitLoad[file$, \"Refs\" -> <|name$ -> t$, $$|>] gives the tensors that TJitSave left out of the file, by name."];
SetUsage[TJitClosure, "TJitClosure[assoc$] is the wrapped form returned by TJit; treat it as opaque and invoke it through the documented surface."];

(* Forward-declare a symbol of SafeTensors.wl, which loads after this file. *)
{TSafeTensorLoadMetadata};

Begin["`Private`"];

(* Library-function loaders for the JIT bridge.  All return Integer;
   begin / end take no args, the others take a slot id.  Capture
   slots are 1-indexed; 0 means "no slot available" / "no capture
   active". *)
$jitCaptureBeginFn := $jitCaptureBeginFn = load["thvm_wl_jit_capture_begin", {}, Integer]
$jitCaptureEndResultFn := $jitCaptureEndResultFn = load["thvm_wl_jit_capture_end_result", {Integer}, Integer]
$jitCaptureEndResultMultiFn := $jitCaptureEndResultMultiFn = load["thvm_wl_jit_capture_end_result_multi", {{Integer, 1}}, Integer]
$jitCaptureDropFn := $jitCaptureDropFn = load["thvm_wl_jit_capture_drop", {Integer}, Integer]
$jitCaptureOpCountFn := $jitCaptureOpCountFn = load["thvm_wl_jit_capture_op_count", {Integer}, Integer]
$jitCaptureOpsFn := $jitCaptureOpsFn = load["thvm_wl_jit_capture_ops", {Integer}, {Integer, 1}]
$jitCaptureVariesFn := $jitCaptureVariesFn = load["thvm_wl_jit_capture_varies", {{Integer, 1}}, Integer]
$jitReplayFn := $jitReplayFn = load["thvm_wl_jit_replay", {Integer}, Integer]
$jitCaptureSetInputsFn := $jitCaptureSetInputsFn = load["thvm_wl_jit_capture_set_inputs", {Integer, {Integer, 1}}, Integer]
$jitCapturePruneFn := $jitCapturePruneFn = load["thvm_wl_jit_capture_prune", {Integer}, Integer]
$jitPlanFn := $jitPlanFn = load["thvm_wl_jit_plan", {Integer}, Integer]
$jitCaptureHoldHostFn := $jitCaptureHoldHostFn = load["thvm_wl_jit_capture_hold_host", {Integer}, Integer]
$jitSaveFn := $jitSaveFn = load["thvm_wl_jit_save", {Integer, {Integer, 1}, "UTF8String", "UTF8String"}, "UTF8String"]
$jitLoadFn := $jitLoadFn = load["thvm_wl_jit_load", {"UTF8String", {Integer, 1}}, {Integer, 1}]
$jitLoadErrorFn := $jitLoadErrorFn = load["thvm_wl_jit_load_error", {}, "UTF8String"]
$tensorViewWordsFn := $tensorViewWordsFn = load["thvm_wl_tensor_view_words", {Integer}, {Integer, 1}]
$jitReplayWithInputsFn := $jitReplayWithInputsFn = load["thvm_wl_jit_replay_with_inputs", {Integer, {Integer, 1}}, Integer]

(* Side-store of captured slot ids, keyed by the closure's
   association hash.  Each TJit closure starts un-captured; the
   first invocation runs through the capture path, allocates a slot,
   and parks (slot id, captured-flag) in this map.  Subsequent
   invocations of the SAME closure value (same hash) read the map
   and replay.

   Why a side store rather than mutating the closure: WL Set on a
   Module-bound symbol rebinds, but a TJit closure value held by
   the user can't be mutated from inside the call site without
   the user knowing the symbol name.  The side-store keys on the
   association content's hash.

   The "id" key (a per-call Unique symbol) gives each closure its
   own identity: copying a closure value preserves the id, so the
   copy replays the original capture; but two closures built by
   separate TJit calls - even over a structurally identical fn -
   get distinct ids, hence distinct hashes, so the second one's
   first call captures fresh instead of colliding on the first's
   slot and short-circuiting to a Null-returning replay. *)
$tJitState = <||>

(* TJit - HoldFirst.  Returns a TJitClosure that wraps the fn.
   No slot is allocated until the first call so wrapping a function
   that's never invoked is free. *)
SetAttributes[TJit, HoldFirst]
Options[TJit] = {"Prune" -> False};
TJit[fn_, opts : OptionsPattern[]] := TJitClosure[<|
    "id" -> Unique["WolframInstitute`THVMLink`Private`jit$", {Temporary}],
    "fn" -> Function[args, fn[Sequence @@ args]],
    "prune" -> TrueQ[OptionValue["Prune"]]
|>]

(* A call's arguments with each tensor argument realized, done before the capture
   or the replay: tinygrad's TinyJit realizes its inputs first and then captures
   (engine/jit.py:93 in _prepare_jit_inputs, called at :127 before capturing at
   :139).  The function body gets these realized tensors.  Realized inside the
   capture instead, the kernels that compute a lazy argument (a cast of a running
   value, say) are recorded with it; every replay then runs them again on the
   capture call's source and writes the result over the call's fresh input, so
   each replay computes on the first call's argument. *)
jitRealizeArgs[args_List] := Replace[args, t_TTerm :> TRealize[t], {1}]

(* The TenDesc tids of the realized tensor arguments.  These are the per-call
   INPUTS: on capture they declare the input_replace baseline; on replay each
   call's tids are substituted at the captured input sites, so passing a new
   input rebinds it with no explicit TSet.  No TTerm args (the slot-feeding
   TJit[fn] usage) -> {}. *)
jitArgTids[args_List] := TTermVal /@ Cases[args, _TTerm]

TJit::baked = "The recorded function read the values of a tensor that changes between its calls. Every later call uses the values read now.";
TJit::slots = "Every capture slot is in use. TJitDrop[closure] releases one.";
TJit::args = "The recording was made with the arguments `1`, each tensor seen through the same view of its buffer; this call has `2`.";
TJit::dropped = "The recording was released: load its file again.";
TJitSave::none = "The closure has recorded nothing yet: apply it once before saving it.";
TJitSave::result = "Only tensors, and lists and associations of tensors, can be saved as the function's result.";
TJitSave::fail = "The recording cannot be saved: `1`.";
TJitLoad::format = "`1` is no file that TJitSave wrote.";
TJitLoad::refs = "The file leaves out the tensors `1`: give them as \"Refs\".";
TJitLoad::fail = "`1` cannot be loaded: `2`.";

(* What a recording is made for: a tensor argument by its shape, its dtype and the views it
   reads its buffer through, a number, a string, True or False by its value.  Of any other
   argument (a list of weights, a function) nothing is kept. *)
jitArgInfo[t_TTerm] := jitTensor[tUopShape[t], tUopDType[t], If[TTermTag[t] === $TagTEN, Normal @ $tensorViewWordsFn[TTermVal[t]], {}]]
jitArgInfo[x_] := If[NumberQ[x] || StringQ[x] || BooleanQ[x], x, Nothing]

(* The function's result, an argument it returns standing as jitInput[k]: a replay returns that
   call's own argument, as TinyJit does (py/thvm/_misc.py, _ret_inputs). *)
jitResultForm[res_, tids_List] := res /. t_TTerm :> With[
    {at = If[TTermTag[t] === $TagTEN, FirstPosition[tids, TTermVal[t], {0}, {1}], {0}]},
    If[at === {0}, t, jitInput[First[at]]]]

jitResult[rec_Association, args_List] := With[{ts = Cases[args, _TTerm]}, rec["result"] /. jitInput[k_] :> ts[[k]]]

(* The full name of a closure's id.  The symbol is Temporary, so no symbol has the name
   once no copy of the closure is left. *)
jitIdName[a_Association] := With[{id = a["id"]}, Context[id] <> SymbolName[id]]

(* Releases the captures whose closure is gone, as a Python capture goes with its TinyJit.
   Every capture starts with it, so a loop that builds a closure per pass, or a function
   that builds one per call, holds the last one's slot and buffers and no more. *)
jitDropUnreachable[] := jitDropWhere[! NameQ[#["name"]] &]

(* Releases the captures whose record satisfies crit.  Every context shares the slots, but a
   capture's buffers are its own context's, so it is released there: elsewhere the same
   buffer numbers are other tensors'. *)
jitDropWhere[crit_] := With[{gone = Select[$tJitState, crit]},
    Scan[withCtx[TContext[#["context"]], $jitCaptureDropFn[#["slot"]]] &, gone];
    $tJitState = KeyDrop[$tJitState, Keys[gone]]
]

(* The argument tids of the call being recorded, None outside a recording. *)
$jitRecording = None

(* A value read while recording is a constant to every replay.  tinygrad refuses such a
   read (tensor.py:276-280); here one of a tensor that no call changes, such as a table of
   weights, is legitimate and stays silent. *)
jitCheckRead[t_] := If[ $jitRecording =!= None && $jitCaptureVariesFn[Prepend[$jitRecording, TTermVal[t]]] === 1,
    Message[TJit::baked]
]

(* One capture pass over the held fn on realized arguments: begin a slot, run the
   body, end+pin the result roots, declare the input-rebind sites.  Returns the
   state assoc <|slot, result|> or a Failure when every slot is in use.  A body
   left by an Abort or a Throw gives its slot back. *)
jitCaptureOnce[a_Association, args_List] := Module[{slot, fnRes, done = False, inTids = jitArgTids[args]},
    jitDropUnreachable[];
    slot = $jitCaptureBeginFn[];
    If[ slot === 0,
        thvmFailure[TJit::slots],
        (* A pruned dispatch runs once, so a tensor the body makes and the caller
           keeps (a weight a loader prepares on first use) must keep its own
           buffer: the capture is told before it ends. *)
        If[TrueQ[a["prune"]] && inTids =!= {}, $jitCaptureHoldHostFn[slot]];
        Internal`WithLocalSettings[
            Null,
            fnRes = Block[{$jitRecording = inTids}, a["fn"][args]];
            done = True,
            (* Mark EVERY returned tensor handle (a bare TTerm, or any
               in a list / nested structure) as a capture result, so all
               their output buffers are pinned + replayed.  A list return
               (TGrad over several params) needs each root pinned, else
               it is reclaimed as garbage. *)
            With[{roots = Cases[{fnRes}, t_TTerm :> ttermRaw[t], Infinity]},
                If[roots === {}, $jitCaptureEndResultFn[0], $jitCaptureEndResultMultiFn[roots]]];
            If[! done, $jitCaptureDropFn[slot]]
        ];
        (* Declare this call's input tensors so later calls rebind them
           in place of an explicit TSet. *)
        If[inTids =!= {}, $jitCaptureSetInputsFn[slot, inTids]];
        (* tinygrad prunes right after the capture (engine/jit.py:178-183).  Without
           a declared input every dispatch would count as independent of the
           inputs, so a closure called with no tensor argument is left whole. *)
        If[TrueQ[a["prune"]] && inTids =!= {}, $jitCapturePruneFn[slot]];
        (* One arena for the temporaries of the captured call, on the CPU. *)
        $jitPlanFn[slot];
        (* A capture whose kernels did not all run holds no result to replay. *)
        If[ $realizeErrorFn[] === "",
            <|"slot" -> slot, "result" -> jitResultForm[fnRes, inTids], "args" -> jitArgInfo /@ args,
                "names" -> Flatten[Position[args, _TTerm, {1}, Heads -> False]] - 1|>,
            $jitCaptureDropFn[slot];
            realizeFailure[]]
    ]
]

(* Direct invocation: dispatch through the side store.  Two paths:
     (a) closure has captured -> replay only
     (b) first call -> capture-begin, run fn, capture-end, store slot. *)
TJitClosure[a_Association][args___] := Module[{key = Hash[a], rec, inTids, st, realized},
    ensureInit[];
    realized = jitRealizeArgs[{args}];
    rec = $tJitState[key];
    If[ ! MissingQ[rec]
        ,
        (* (a) replay: substitute this call's input buffers at the captured
           sites (tinygrad input_replace), re-dispatch, and return the SAME
           result handle - the replay rewrites its pinned output buffer, so
           reading it surfaces the fresh result.  No inputs -> plain
           re-dispatch (the slot-feeding usage). *)
        If[ a["fn"] === None && ! jitArgsMatchQ[rec["args"], jitArgInfo /@ realized],
            Return @ thvmFailure[TJit::args, Sequence @@ Replace[{rec["args"], jitArgInfo /@ realized}, jitTensor[s_, d_, _] :> {s, d}, {2}]]];
        inTids = jitArgTids[realized];
        If[inTids === {}, $jitReplayFn[rec["slot"]], $jitReplayWithInputsFn[rec["slot"], inTids]];
        If[$realizeErrorFn[] === "", jitResult[rec, realized], realizeFailure[]]
        ,
        (* (b) capture, on the realized arguments. *)
        If[a["fn"] === None, Return @ thvmFailure[TJit::dropped]];
        st = jitCaptureOnce[a, realized];
        If[ FailureQ[st],
            st,
            $tJitState[key] = Join[st, <|"name" -> jitIdName[a], "context" -> $contextCurrentFn[]|>];
            jitResult[st, realized]]
    ]
]

TJitOpCount[TJitClosure[a_Association]] := Module[{rec},
    rec = $tJitState[Hash[a]];
    If[MissingQ[rec], 0, $jitCaptureOpCountFn[rec["slot"]]]
]

TJitCaptureOps[TJitClosure[a_Association]] := Module[{rec, raw, n, rowWidth},
    rec = $tJitState[Hash[a]];
    If[MissingQ[rec], Return[{}]];
    raw = Normal @ $jitCaptureOpsFn[rec["slot"]];
    If[Length[raw] < 2, Return[{}]];
    n = raw[[1]];
    rowWidth = raw[[2]];
    Table[
        With[{base = 2 + (i - 1) * rowWidth},
            If[ raw[[base + 1]] === 0,
                <|
                    "Kind" -> "DISPATCH",
                    "Kid" -> raw[[base + 2]],
                    "DispatchKind" -> decodeDispatchKind[raw[[base + 3]]],
                    "NInputs" -> raw[[base + 4]],
                    "OutBuf" -> raw[[base + 5]],
                    "Input0" -> raw[[base + 6]],
                    "Input1" -> raw[[base + 7]],
                    "ProgramKey" -> raw[[base + 8]],
                    "OutputNumel" -> raw[[base + 9]],
                    "OpCount" -> raw[[base + 10]],
                    "ScalarUopCount" -> raw[[base + 11]],
                    "TileUopCount" -> raw[[base + 12]],
                    "ReplaySkip" -> (rowWidth >= 15 && raw[[base + 15]] =!= 0),
                    "ReplayPacked" -> (rowWidth >= 16 && raw[[base + 16]] =!= 0)
                |>
                ,
                <|
                    "Kind" -> "ASSIGN",
                    "DstTid" -> raw[[base + 13]],
                    "SrcTid" -> raw[[base + 14]],
                    "ReplaySkip" -> (rowWidth >= 15 && raw[[base + 15]] =!= 0),
                    "ReplayPacked" -> False
                |>
            ]
        ]
        ,
        {i, n}
    ]
]

captureCounts[rows_, key_] := ReverseSort @ Counts[Lookup[rows, key, 0] /. 0 -> Nothing]

jitGraphRunLimit[] := Module[{raw = Environment["THVM_METAL_GRAPH_MAX_DISPATCHES"], n},
    If[! StringQ[raw] || StringLength[StringTrim[raw]] == 0, Return[256]];
    If[! StringMatchQ[StringTrim[raw], DigitCharacter ..], Return[256]];
    n = ToExpression[StringTrim[raw]];
    If[2 <= n <= 512, n, 256]
]

TJitCaptureRuns[c_TJitClosure] := Module[{ops = TJitCaptureOps[c], runs = {}, cur = {}, start = 0, flush},
    flush[end_] := If[Length[cur] > 0,
        AppendTo[runs, <|
            "Start" -> start,
            "End" -> end,
            "Count" -> Length[cur],
            "DispatchKindCounts" -> Counts[Lookup[cur, "DispatchKind", ""]],
            "TopProgramKeys" -> Take[captureCounts[cur, "ProgramKey"], UpTo[8]],
            "TopOutputNumels" -> Take[captureCounts[cur, "OutputNumel"], UpTo[8]],
            "TopOpCounts" -> Take[captureCounts[cur, "OpCount"], UpTo[8]],
            "ScalarLowered" -> Count[Lookup[cur, "ScalarUopCount", 0], _?(# > 0 &)],
            "TileLowered" -> Count[Lookup[cur, "TileUopCount", 0], _?(# > 0 &)],
            "TotalOutputNumel" -> Total[Lookup[cur, "OutputNumel", 0]]
        |>];
        cur = {}];
    Do[
        If[ops[[i]]["Kind"] === "DISPATCH",
            If[Length[cur] === 0, start = i];
            cur = Append[cur, ops[[i]]],
            flush[i - 1]
        ],
        {i, Length[ops]}];
    flush[Length[ops]];
    runs
]

TJitCaptureGraphRuns[c_TJitClosure] := Module[{ops = TJitCaptureOps[c], runs = {}, i = 1, n, j, consumed, aliases, skipped, encoded, tileCount, jitCount, blocker, blockerOp, op, kind, limit = jitGraphRunLimit[]},
    n = Length[ops];
    While[i <= n,
        j = i;
        consumed = 0;
        aliases = 0;
        skipped = 0;
        encoded = {};
        tileCount = 0;
        jitCount = 0;
        blocker = "end";
        blockerOp = <||>;
        While[j <= n && consumed < limit,
            op = ops[[j]];
            If[TrueQ[op["ReplaySkip"]],
                skipped++;
                consumed++;
                j++;
                Continue[]];
            If[op["Kind"] =!= "DISPATCH",
                blocker = "assign";
                blockerOp = op;
                Break[]];
            kind = op["DispatchKind"];
            Which[
                kind === "metal-alias",
                    aliases++;
                    consumed++;
                    j++,
                kind === "metal-tile",
                    encoded = Append[encoded, op];
                    tileCount++;
                    consumed++;
                    j++,
                True,
                    blocker = kind;
                    blockerOp = op;
                    Break[]]];
        If[Length[encoded] >= 2 && consumed >= 2,
            AppendTo[runs, <|
                "Start" -> i,
                "End" -> i + consumed - 1,
                "Consumed" -> consumed,
                "EncodedDispatches" -> Length[encoded],
                "TileDispatches" -> tileCount,
                "JitDispatches" -> jitCount,
                "AliasDispatches" -> aliases,
                "SkippedDispatches" -> skipped,
                "Blocker" -> blocker,
                "BlockerKid" -> Lookup[blockerOp, "Kid", 0],
                "BlockerProgramKey" -> Lookup[blockerOp, "ProgramKey", 0],
                "BlockerOutputNumel" -> Lookup[blockerOp, "OutputNumel", 0],
                "BlockerOpCount" -> Lookup[blockerOp, "OpCount", 0],
                "TopProgramKeys" -> Take[captureCounts[encoded, "ProgramKey"], UpTo[8]],
                "TopOutputNumels" -> Take[captureCounts[encoded, "OutputNumel"], UpTo[8]],
                "TopOpCounts" -> Take[captureCounts[encoded, "OpCount"], UpTo[8]],
                "ScalarLowered" -> Count[Lookup[encoded, "ScalarUopCount", 0], _?(# > 0 &)],
                "TileLowered" -> Count[Lookup[encoded, "TileUopCount", 0], _?(# > 0 &)],
                "TotalOutputNumel" -> Total[Lookup[encoded, "OutputNumel", 0]]
            |>];
            i += consumed,
            i++]];
    runs
]

TJitCaptureSummary[c_TJitClosure] := Module[{ops = TJitCaptureOps[c], dispatches, runs, graphRuns, programCounts, liveDispatches},
    dispatches = Select[ops, #["Kind"] === "DISPATCH" &];
    liveDispatches = Select[dispatches, !TrueQ[#["ReplaySkip"]] &];
    runs = TJitCaptureRuns[c];
    graphRuns = TJitCaptureGraphRuns[c];
    programCounts = captureCounts[dispatches, "ProgramKey"];
    <|
        "OpCount" -> Length[ops],
        "KindCounts" -> Counts[Lookup[ops, "Kind", ""]],
        "DispatchKindCounts" -> Counts[Lookup[dispatches, "DispatchKind", ""]],
        "ReplaySkipped" -> Count[Lookup[ops, "ReplaySkip", False], True],
        "ReplayPackedDispatches" -> Count[Lookup[dispatches, "ReplayPacked", False], True],
        "ReplayLiveDispatches" -> Length[liveDispatches],
        "DispatchRuns" -> Lookup[runs, "Count", {}],
        "RunCount" -> Length[runs],
        "GraphRunCount" -> Length[graphRuns],
        "GraphEncodedDispatches" -> Total[Lookup[graphRuns, "EncodedDispatches", {}]],
        "GraphTileDispatches" -> Total[Lookup[graphRuns, "TileDispatches", {}]],
        "GraphJitDispatches" -> Total[Lookup[graphRuns, "JitDispatches", {}]],
        "GraphAliasDispatches" -> Total[Lookup[graphRuns, "AliasDispatches", {}]],
        "GraphSkippedDispatches" -> Total[Lookup[graphRuns, "SkippedDispatches", {}]],
        "GraphRunEncodedCounts" -> Lookup[graphRuns, "EncodedDispatches", {}],
        "GraphRunTileCounts" -> Lookup[graphRuns, "TileDispatches", {}],
        "GraphBlockers" -> Counts[Lookup[graphRuns, "Blocker", {}]],
        "TopProgramKeys" -> Take[programCounts, UpTo[12]],
        "TopOutputNumels" -> Take[captureCounts[dispatches, "OutputNumel"], UpTo[12]],
        "TopRuns" -> Take[ReverseSortBy[runs, #["Count"] &], UpTo[8]],
        "TopGraphRuns" -> Take[ReverseSortBy[graphRuns, #["EncodedDispatches"] &], UpTo[8]]
    |>
]

(* === A recording as a file (src/jit/save.c) ===
   The header entry "host" describes the arguments and the result in the form that jit_save and
   jit_load of py/thvm/_misc.py share, so each language reads the other's files:
     ret    the result: {"out", k}, the k-th saved tensor, {"in", k}, the k-th tensor argument,
            {"list" | "tuple", items}, {"dict", {{key, item}, ...}} or {"none", 0}; k from 0
     outs   {shape, dtype} of each saved tensor
     info   {shape, dtype, view words} of each tensor argument, and names, its place or keyword
     sig    {"c", value} of each number, string, True or False among the arguments
     refs   the names of the tensors left out *)

jitEncode[jitInput[k_], _] := {"in", k - 1}
jitEncode[t_TTerm, outs_] /; ListQ[tUopShape[t]] := {"out", First @ FirstPosition[outs, ttermRaw[t]] - 1}
jitEncode[l_List, outs_] := {"list", jitEncode[#, outs] & /@ l}
jitEncode[l_Association, outs_] /; AllTrue[Keys[l], StringQ[#] || NumberQ[#] &] := {"dict", KeyValueMap[{#1, jitEncode[#2, outs]} &, l]}
jitEncode[Null, _] := {"none", 0}
jitEncode[_, _] := Throw[$Failed, jitEncode]

jitDecode[{"in", k_}, _] := jitInput[k + 1]
jitDecode[{"out", k_}, outs_] := outs[[k + 1]]
jitDecode[{"list" | "tuple", l_}, outs_] := jitDecode[#, outs] & /@ l
jitDecode[{"dict", l_}, outs_] := Association[#1 -> jitDecode[#2, outs] & @@@ l]
jitDecode[{"none", _}, _] := Null

jitBakedArgs[info_List] := DeleteCases[info, _jitTensor]

jitArgsMatchQ[want_List, got_List] := Cases[want, _jitTensor] === Cases[got, _jitTensor] &&
    Length[want] === Length[got] && And @@ MapThread[TrueQ[#1 == #2] &, {jitBakedArgs[want], jitBakedArgs[got]}]

jitJSON[x_] := Developer`WriteRawJSONString[x, "Compact" -> True]

Options[TJitSave] = {"Refs" -> <||>, "Metadata" -> <||>};
TJitSave[TJitClosure[a_Association], file : _String | File[_String], OptionsPattern[]] := Module[
    {rec = $tJitState[Hash[a]], refs = KeySort @ OptionValue["Refs"], outs, ret, host, more, why},
    If[MissingQ[rec], Return @ thvmFailure[TJitSave::none]];
    outs = DeleteDuplicatesBy[Cases[{rec["result"]}, _TTerm, Infinity], ttermRaw];
    ret = Catch[jitEncode[rec["result"], ttermRaw /@ outs], jitEncode];
    If[ret === $Failed, Return @ thvmFailure[TJitSave::result]];
    host = <|"ret" -> ret, "outs" -> ({tUopShape[#], tUopDType[#]} & /@ outs), "refs" -> Keys[refs],
        "names" -> rec["names"], "sig" -> ({"c", #} & /@ jitBakedArgs[rec["args"]]),
        "info" -> List @@@ Cases[rec["args"], _jitTensor]|>;
    more = StringJoin @ KeyValueMap[{",", jitJSON[ToString[#1]], ":", jitJSON[#2]} &,
        Prepend[ToString /@ OptionValue["Metadata"], "host" -> jitJSON[host]]];
    why = withCtx[TContext[rec["context"]],
        $jitSaveFn[rec["slot"], Join[{Length[outs]}, ttermRaw /@ outs, ttermRaw /@ TRealize /@ Values[refs]], more, ExpandFileName[file]]];
    If[why === "", file, thvmFailure[TJitSave::fail, why]]
]

Options[TJitLoad] = {"Refs" -> <||>};
TJitLoad[file : _String | File[_String], OptionsPattern[]] := Module[
    {path = ExpandFileName[file], host, refs, got, outs, a},
    ensureInit[];
    host = Quiet @ Check[Developer`ReadRawJSONString[TSafeTensorLoadMetadata[path]["host"]], $Failed];
    If[! AssociationQ[host], Return @ thvmFailure[TJitLoad::format, path]];
    refs = Lookup[OptionValue["Refs"], host["refs"]];
    If[MemberQ[refs, _Missing], Return @ thvmFailure[TJitLoad::refs, Pick[host["refs"], MissingQ /@ refs]]];
    jitDropUnreachable[];
    got = Normal @ $jitLoadFn[path, Prepend[ttermRaw /@ TRealize /@ refs, Length[host["outs"]]]];
    If[First[got] === 0, Return @ thvmFailure[TJitLoad::fail, path, $jitLoadErrorFn[]]];
    outs = TTerm /@ Rest[got];
    (* The planner leaves alone what the session holds, so the results are held first. *)
    $jitPlanFn[First[got]];
    a = <|"id" -> Unique["WolframInstitute`THVMLink`Private`jit$", {Temporary}], "fn" -> None, "prune" -> False|>;
    $tJitState[Hash[a]] = <|"slot" -> First[got], "result" -> jitDecode[host["ret"], outs],
        "args" -> Join[jitTensor @@@ host["info"], Last /@ host["sig"]], "names" -> host["names"],
        "name" -> jitIdName[a], "context" -> $contextCurrentFn[]|>;
    TJitClosure[a]
]

TJitDrop[TJitClosure[a_Association]] := With[{name = jitIdName[a]},
    jitDropWhere[#["name"] === name &];
    Null
]

End[];
EndPackage[];
