(* index_certificate.wlt - TIndexCertificate: the index simplifier's rewrites while scheduling,
   each with its rule (src/uop/cert.c, tests/atp/uop_rules/IndexRules.wl). *)

VerificationTest[
    TInit[];
    x = TTensorCreate[Range[1., 32.]];
    KeySort @ Association @ TIndexCertificate[ArrayReshape[Transpose[ArrayReshape[x, {4, 8}]], {32}], "Rewrites"],
    <|"th.affinediv" -> ("((a0 * 4) + a1) / 4" -> "a0"), "th.affinemod" -> ("((a0 * 4) + a1) % 4" -> "a1"),
      "th.mul1" -> ("a0 * 1" -> "a0"), "th.recomb1" -> ("((a0 / 4) * 4) + (a0 % 4)" -> "a0")|>,
    TestID -> "index-certificate/transpose-rewrites"
]

VerificationTest[
    TInit[];
    x = TTensorCreate[Range[1., 32.]];
    cert = TIndexCertificate[2 * ArrayReshape[Transpose[ArrayReshape[x, {4, 8}]], {32}]];
    {Keys[cert], Length[cert["Steps"]], AllTrue[cert["Steps"], StringQ[First[#]] &],
     AllTrue[cert["Steps"], Last[#] <= Length[cert["Nodes"]] &]},
    {{"Nodes", "Steps"}, 4, True, True},
    TestID -> "index-certificate/steps-name-their-rules-and-nodes"
]

VerificationTest[
    TInit[];
    x = TTensorCreate[Range[1., 8.]];
    TIndexCertificate[x + 1, "Rewrites"],
    {},
    TestID -> "index-certificate/no-index-arithmetic-no-steps"
]
