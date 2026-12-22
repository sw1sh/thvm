#!/usr/bin/env wolframscript

(* Generate images from text with FLUX.2-klein-4B. This script rents an
   H100 through the PrimeIntellect service and runs the workload with
   RemoteEvaluate.

     provision        ServiceExecute[so,"LaunchWolframPod"]          (waits FINISHED)
     weights+paclet   RemoteEvaluate[conf, RunProcess[...]+PacletInstall]   (on the pod)
     generate         RemoteEvaluate[conf, FluxGenerate[...]]        (cold then warm)
     get images       the pixel arrays come back over WSTP -> Export locally
     teardown         ServiceExecute[so,"TerminatePod"]

   The cold run loads weights and captures the four-step sampler and decoder.
   The warm run replays the cached $fxSession. Compare cold_<i>.png and
   warm_<i>.png in ./flux_out_cuda using the same seed.

   Run in a CLOUD-CONNECTED kernel ($CloudConnected===True).  Env:
     PROMPT (single) | BATCH (n, def 2) ; IMGSIZE (px, def 512) ; SEED (def 0).
   The published paclet already carries the CUDA bf16 + WMMA tensor-core path. *)

If[! TrueQ[$CloudConnected], Quiet @ CloudConnect[]];

If[ ! TrueQ[$CloudConnected],
    Print[
        "ERROR: not cloud-connected. Run CloudConnect[] first (the entitlement + LaunchWolframPod need it)."
    ];
    Exit[1]
];

(* Install the private PrimeIntellect paclet first or point
   PRIMEINTELLECT_PACLET_DIR at a local checkout. *)

With[{dir = Environment["PRIMEINTELLECT_PACLET_DIR"]},
    If[StringQ[dir] && DirectoryQ[dir], PacletDirectoryLoad[dir]]
];

so = ServiceConnect["PrimeIntellect"];

If[ ! MatchQ[so, _ServiceObject],
    Print["ERROR: ServiceConnect[\"PrimeIntellect\"] failed: ", so];
    Print["  Set PRIMEINTELLECT_PACLET_DIR to a local PrimeIntellect paclet checkout."];
    Exit[1]
];

env[k_, d_] := With[{v = Environment[k]},
    If[v === $Failed || v === None, d, v]
];

batch = ToExpression @ env["BATCH", "2"];

side = ToExpression @ env["IMGSIZE", "512"];

seed = ToExpression @ env["SEED", "0"];

imgSize = {side, side};

hfRepo = env["FLUX_HF_REPO", "black-forest-labs/FLUX.2-klein-4B"]; (* apache-2.0, no token *)

pacletUrl = "https://www.wolframcloud.com/obj/nikm/THVMLink-cuda.paclet";

template = env["WOLFRAM_POD_TEMPLATE", "cmqct4j5z003fvxxj2e2gre02"];

defaultPrompts = {"a red apple on a wooden table, studio lighting", "a blue bird on a branch, soft morning light"};

prompts = With[{p = Environment["PROMPT"]},
    If[p =!= $Failed && p =!= None, {p}, PadRight[defaultPrompts, batch, defaultPrompts]]
];

(* ---- provision ---------------------------------------------------------- *)

Print["provisioning H100 (LaunchWolframPod, waits for installationStatus=FINISHED)..."];

{tProv, pid} = AbsoluteTiming @
    ServiceExecute[
        so
        ,
        "LaunchWolframPod"
        ,
        {
            "GPUType" -> "H100 80GB",
            "Name" -> "flux-e2e",
            "CustomTemplateID" -> template,
            "DiskGB" -> 256,
            "Wait" -> True,
            "MaxWaitMinutes" -> 14
        }
    ];

If[ ! StringQ[pid],
    Print["ERROR: LaunchWolframPod -> ", pid];
    Exit[1]
];

Print["  provisioned ", pid, " in ", Round[tProv, 0.1], " s"];

terminate[] := Quiet @ ServiceExecute[so, "TerminatePod", {"PodID" -> pid}];

result = Catch[
    (* PodKernelConfiguration creates the entitlement on the controller. *)
    conf = ServiceExecute[so, "PodKernelConfiguration", {"PodID" -> pid}];
    If[! MatchQ[conf, _KernelConfiguration], Throw["PodKernelConfiguration -> " <> ToString[conf]]];
    (* ---- one-time pod setup (weights + paclet), all RemoteEvaluate --- *)
(* CUDA_PATH + the nvrtc loader path are baked into the wolfram-cuda image
   (scripts/docker/Dockerfile), so no per-run nvrtc staging is needed. *)
    Print["setup on pod: weights (", hfRepo, ") + paclet ..."];
    With[{repo = hfRepo, url = pacletUrl},
        RemoteEvaluate[
            conf
            ,
            Module[{mk = "/root/.cache/thvm/flux2-klein-4b"},
                If[ ! FileExistsQ[mk <> "/transformer/diffusion_pytorch_model.safetensors"],
                    RunProcess[
                        {
                            "bash"
                            ,
                            "-c"
                            ,
                            "pip install -q -U 'huggingface_hub[hf_transfer]' >/dev/null 2>&1; "
                            <>
                            "HF_HUB_ENABLE_HF_TRANSFER=1 huggingface-cli download "
                            <>
                            repo
                            <>
                            " --local-dir "
                            <>
                            mk
                            <>
                            " 2>&1 | tail -2"
                        }
                    ]
                ];
                PacletInstall[url, ForceVersionInstall -> True];
                "setup-done"
            ]
        ]
    ];
    (* ---- cold + warm in ONE eval so $fxSession persists; pixels come back via WSTP --- *)
    Print["generating: batch=", Length[prompts], "  ", side, "x", side, "  cold then warm ..."];
    res = With[{ps = prompts, sz = imgSize, sd = seed},
        RemoteEvaluate[
            conf
            ,
            Module[
                {loc, gen}
                ,
                (* CUDA_PATH comes from the wolfram-cuda image ENV (nvrtc include path). *)
                SetEnvironment["THVM_FWD_RECLAIM" -> "1"];
                SetEnvironment["THVM_MMAP_NO_WILLNEED" -> "1"];
                SetEnvironment["THVM_MAX_LIVE_BYTES" -> "70000000000"];
                loc = PacletObject["WolframInstitute/THVMLink"]["Location"];
                Get["WolframInstitute`THVMLink`"];
                Get[FileNameJoin[{loc, "Examples", "flux", "FluxGenerate.wl"}]];
(* ToExpression after the Gets so FluxGenerate resolves on the pod.  Map
   ImageData on the pod so the {3,H,W} pixel arrays (not Image objects) cross
   back over WSTP for the local Export + pixel-identical check. *)
                gen = ToExpression[
                    "Function[{p,z,s}, AbsoluteTiming[ImageData/@FluxGenerate[p,\"ImageSize\"->z,RandomSeeding->s,\"Device\"->\"cuda\"]]]"
                ];
                With[{c = gen[ps, sz, sd], w = gen[ps, sz, sd]},
                    {c[[1]], w[[1]], c[[2]], w[[2]]}
                ]
            ]
        ]
    ];
    If[ ! MatchQ[res, {_ ? NumericQ, _ ? NumericQ, _List, _List}],
        Throw["generation -> " <> ToString[Short[res]]]
    ];
    res
    ,
    _
    ,
    (
        terminate[];
        Print["pod terminated (after error)"];
        #1
    )&
];

If[ StringQ[result],
    Print["ERROR: ", result];
    terminate[];
    Exit[1]
];

{tCold, tWarm, pxCold, pxWarm} = result;

(* ---- export the images locally + report -------------------------------- *)

outDir = FileNameJoin[{Directory[], "flux_out_cuda"}];

If[! DirectoryQ[outDir], CreateDirectory[outDir]];

saveImgs[px_, tag_] := MapIndexed[
    Function[{p, idx},
        With[{path = FileNameJoin[{outDir, tag <> "_" <> ToString[First[idx]] <> ".png"}]},
            Export[path, Image[Clip[p, {0., 1.}], Interleaving -> False, ColorSpace -> "RGB"]];
            Print["  ", path]
        ]
    ]
    ,
    px
];

saveImgs[pxCold, "cold"]; saveImgs[pxWarm, "warm"];

Print["cold/warm pixel-identical: ", Max[Abs[Flatten[pxCold] - Flatten[pxWarm]]] < 1.*^-4];

Print[""];

Print["==== FLUX.2-klein-4B on H100, batch=", Length[prompts], " ", side, "x", side, " ===="];

Print["  PROVISION = ", Round[tProv, 0.1], " s"];

Print[
    "  COLD      = ", Round[tCold, 0.01], " s   (session build: weights + JIT capture + sampler + VAE)"
];

Print[
    "  WARM      = ",
    Round[tWarm, 0.01],
    " s   (",
    Round[tWarm / Length[prompts], 0.01],
    " s/image, cached session)"
];

terminate[];

Print["pod terminated."];