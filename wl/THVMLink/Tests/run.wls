#!/usr/bin/env wolframscript
(* run.wls -- Run every *.wlt file in this directory under TestReport
   and report status to stdout.  Exits 1 if any regular test failed.

   Invoked from `make wl-test`.  Expects to be run from the repo root
   (the Makefile target cd's there before calling wolframscript).

   Files named `pending_*.wlt` are run as INFORMATIONAL only: their
   passes and failures are reported, but failures do not flip the
   overall exit code.  Use them to stage tests that document
   behaviour expected from a future commit.
*)

PacletDirectoryLoad["wl/THVMLink"];
Get["WolframInstitute`THVMLink`"];   (* Get not Needs: avoids Global`TInit shadow *)

(* Library tests live under wl/THVMLink/Tests; example-helper
   tests (wl/Examples/_lib/Tests) ride along the same runner so
   they're exercised by `make wl-test`.  Each example test Get's
   its own helper at the top of the file. *)
allFiles     = Join[
    FileNames["*.wlt", "wl/THVMLink/Tests"],
    FileNames["*.wlt", "wl/Examples/_lib/Tests"]
];
pendingFiles = Select[allFiles, StringStartsQ[FileBaseName[#], "pending_"] &];
regularFiles = Complement[allFiles, pendingFiles];

(* A file's top-level assignments (a = TTensorCreate[...]) would reach a later file that
   uses the same names as bare symbols, which it does not meet when run alone.  After each
   file, every Global` symbol without a definition before it is cleared: the runner's own
   symbols and the package's keep theirs (the ATP code names Global`a .. Global`z, so
   those exist before any test).  The symbols the file made are removed, since a name alone
   can matter: Wolfram 15's ProofFunction makes Global`CriticalPairLemma, and while it
   exists FindEquationalProof's proofs lose their critical pairs.  The locals are With
   constants, which nothing clears.  The library's state carries over, as in one session. *)
definedQ[name_String] := ToExpression[name, InputForm,
    Function[s, {OwnValues[s], DownValues[s], UpValues[s], SubValues[s]} =!= {{}, {}, {}, {}}, HoldAll]]

runFile[file_String] := With[{before = Names["Global`*"], keep = Select[Names["Global`*"], definedQ]},
    With[{results = Values[TestReport[file]["TestResults"]]},
        Quiet[ClearAll @@ Complement[before, keep]];
        Quiet[Remove @@ Complement[Names["Global`*"], before]];
        results
    ]
]

runReport[files_List] := If[ files === {}, Null, TestReport[Join @@ (runFile /@ files)]]

reg = runReport[regularFiles];
pen = runReport[pendingFiles];

regPass = If[reg === Null, 0, reg["TestsSucceededCount"]];
regFail = If[reg === Null, 0, reg["TestsFailedCount"]];
penPass = If[pen === Null, 0, pen["TestsSucceededCount"]];
penFail = If[pen === Null, 0, pen["TestsFailedCount"]];

WriteString["stdout",
    "wl tests: ", ToString[regPass], " passed, ",
                  ToString[regFail], " failed\n"];

Do[
    WriteString["stdout",
        "  FAIL  ", r["TestID"], "  (", r["Outcome"], ")\n",
        "         expected: ", ToString[r["ExpectedOutput"], InputForm], "\n",
        "         actual:   ", ToString[r["ActualOutput"],   InputForm], "\n"
    ],
    {r, If[reg === Null, {}, Select[Values[reg["TestResults"]], #["Outcome"] =!= "Success" &]]}
];

If[ pen =!= Null,
    WriteString["stdout",
        "wl pending tests: ", ToString[penPass], " passed, ",
                              ToString[penFail], " failed (informational)\n"];
    Do[
        WriteString["stdout",
            "  pend  ", r["TestID"], "  (", r["Outcome"], ")\n"
        ],
        {r, Select[Values[pen["TestResults"]], #["Outcome"] =!= "Success" &]}
    ]
];

Exit[If[regFail > 0, 1, 0]]
