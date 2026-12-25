(* ::Package:: *)

PacletObject[<|
    "Name" -> "WolframInstitute/THVMLink",
    "PublisherID" -> "WolframInstitute",
    "Description" -> "Compute with interaction nets, compile tensor graphs, differentiate models and find and shorten equational proofs.",
    "Creator" -> "Wolfram Institute",
    "License" -> "MIT",
    "Version" -> "0.2.12",
    "WolframVersion" -> "13.0+",
    "PrimaryContext" -> "WolframInstitute`THVMLink`",
    "Dependencies" -> {{"Wolfram/Parser", "1.3.2+"}},
    "Extensions" -> {
        {
            "Kernel",
            "Root" -> "Kernel",
            (* Examples` is opt-in: its loader (NN/Examples/Examples.wl) is mapped
               explicitly so Get["WolframInstitute`THVMLink`Examples`"] pulls in the
               main runtime + the example models, while the base paclet load skips
               everything under Kernel/.../Examples/ (see THVMLink.wl scanner). *)
            "Context" -> {
                "WolframInstitute`THVMLink`",
                "WolframInstitute`THVMLink`ATP`",
                {"WolframInstitute`THVMLink`Examples`", "NN/Examples/Examples.wl"}
            }
        },
        {"LibraryLink"},
        {"Documentation", "Language" -> "English", "MainPage" -> "Guides/THVMLink"},
        {
            "Asset",
            "Root" -> "Assets",
            "Assets" -> {
                {"Hero", "hero.png"},
                {"GCNAtpScorer", "gcn_atp.safetensors"},
                {"TPTPResults", "tptp_results.parquet"},
                {"CASCEditions", "casc_editions.parquet"},
                {"CASCOfficial", "casc_official.parquet"},
                {"CASC15s", "casc_15s.parquet"},
                {"CASC15sV501", "casc_15s_v501.parquet"},
                {"CASC120s", "casc_120s.parquet"},
                {"TPTPSample15s", "tptp_sample_15s.parquet"},
                {"CASCSamples", "casc_samples.parquet"}
            }
        }
    }
|>]
