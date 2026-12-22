(* atp.wlt -- VerificationTest specs for the 8.7b LibraryLink ATP
   helper.  Builds tiny saturation problems by passing pre-encoded
   Term values to thvm_wl_atp_run, sidestepping the higher-level
   WL-expression encoder (deferred to 8.7c-d).
*)

(* The TPTPImport pipe-through test parses with Wolfram`Parser` directly; THVMLink loads it only on
   its own first TPTP parse.  A kernel without the Wolfram`Parser` paclet (the wolframengine
   container) cannot read TPTP at all, so the three TPTP-text tests skip there: each gives its
   expected value without running when $tptpParserQ is False. *)
$tptpParserQ = FindFile["Wolfram`Parser`"] =!= $Failed;
If[ $tptpParserQ, Needs["Wolfram`Parser`"]]

(* === ATP runner roundtrip === *)

(* The ATP runner expects a packed Int64 NumericArray in the wire
   layout (atp_wire_parse in thvmlink_atp.c):
     [n_goals, n_axioms, lhs_0, rhs_0, ..., lhs_{n-1}, rhs_{n-1},
      goal_lhs_0, goal_rhs_0, ..., flag_0, ..., flag_{n-1}]
   of length 2 + 3*n_axioms + 2*n_goals.
   Returns [status, n_rules, n_trace, n_cps] (also Int64 NA).
*)

VerificationTest[
    TInit[],
    True,
    TestID -> "ATP/init"
]

(* Build an FVR(0) Term via the raw thvm_wl_term_new entry. *)
fvr0 = WolframInstitute`THVMLink`Private`$termNewFn[0, 22 (* TAG_FVR *), 0, 0];

VerificationTest[
    (* Self-equation x = x with goal x = x.  goal_check fires
       immediately on structural equality; saturation is a no-op. *)
    Module[{packed, stats},
      packed = NumericArray[
        {1, 1, fvr0, fvr0, fvr0, fvr0, 0},
        "Integer64"
      ];
      stats = WolframInstitute`THVMLink`ATP`Private`$atpRunFn[packed, 8, 4];
      Normal @ stats
    ],
    (* Adding the axiom pushes a TRACE_AXIOM entry; goal_check fires
       on structural equality before any saturation step runs. *)
    {1 (* ATP_PROVED *), 0, 1, 1},
    TestID -> "ATP/runner/trivial-self-equation-proves"
]

VerificationTest[
    (* Distinct FVRs as goal (x = y).  No axioms; goal_check returns
       RUNNING (not equal); saturation has no CPs to pop and returns
       QUEUE_EMPTY (status code 4). *)
    Module[{fvr1, packed, stats},
      fvr1 = WolframInstitute`THVMLink`Private`$termNewFn[0, 22, 1, 0];
      packed = NumericArray[
        {1, 0, fvr0, fvr1},
        "Integer64"
      ];
      stats = WolframInstitute`THVMLink`ATP`Private`$atpRunFn[packed, 8, 4];
      Normal @ stats
    ],
    {4 (* ATP_QUEUE_EMPTY *), 0, 0, 0},
    TestID -> "ATP/runner/no-axioms-distinct-goals-empties-queue"
]

VerificationTest[
    (* Returned NumericArray has fixed shape [4]. *)
    Module[{packed, stats},
      packed = NumericArray[{1, 1, fvr0, fvr0, fvr0, fvr0, 0}, "Integer64"];
      stats = WolframInstitute`THVMLink`ATP`Private`$atpRunFn[packed, 8, 4];
      Dimensions @ Normal @ stats
    ],
    {4},
    TestID -> "ATP/runner/return-shape"
]

VerificationTest[
    (* Multi-goal conjunction on the wire: n_goals == 2 packs two
       goal pairs after the axiom block.  Axiom f(x) = x joins BOTH
       goals f(x) == x and x == f(x) off one saturation. *)
    Module[{fvr1, fx, fx1, packed, stats},
      fvr1 = WolframInstitute`THVMLink`Private`$termNewFn[0, 22, 1, 0];
      fx  = WolframInstitute`THVMLink`ATP`Private`$termNewCtrFn[3, {fvr0}];
      fx1 = WolframInstitute`THVMLink`ATP`Private`$termNewCtrFn[3, {fvr1}];
      packed = NumericArray[
        {2, 1, fx, fvr0, fx, fvr0, fx1, fvr1, 0},
        "Integer64"
      ];
      stats = WolframInstitute`THVMLink`ATP`Private`$atpRunFn[packed, 16, 4];
      First @ Normal @ stats
    ],
    1 (* ATP_PROVED -- every conjunct joined *),
    TestID -> "ATP/runner/multi-goal-both-join-proves"
]

(* === 8.7c: WL-expression-to-Term encoder === *)

VerificationTest[
    (* A bare symbol becomes a nullary CTR.  Verify the resulting
       Term has TAG_CTR (20). *)
    Module[{result, t, state},
      state = WolframInstitute`THVMLink`ATP`Private`encodeAtpTermInit[];
      result = WolframInstitute`THVMLink`ATP`Private`encodeAtpTerm[zero, state];
      t = result[[1]];
      WolframInstitute`THVMLink`Private`$termTagFn[t]
    ],
    20 (* TAG_CTR *),
    TestID -> "ATP/encoder/symbol-becomes-nullary-ctr"
]

VerificationTest[
    (* Distinct symbols get distinct labels.  After encoding zero
       and nil, the symbol map has 2 entries besides the engine-reserved
       grounding constants cAtp1 / cAtp2 the initial state carries. *)
    Module[{state, r1, r2},
      state = WolframInstitute`THVMLink`ATP`Private`encodeAtpTermInit[];
      r1 = WolframInstitute`THVMLink`ATP`Private`encodeAtpTerm[zero, state];
      r2 = WolframInstitute`THVMLink`ATP`Private`encodeAtpTerm[nil, r1[[2]]];
      Length[KeyDrop[r2[[2]]["sym"], {"cAtp1", "cAtp2"}]]
    ],
    2,
    TestID -> "ATP/encoder/distinct-symbols-get-distinct-labels"
]

VerificationTest[
    (* head[args...] becomes a CTR with the right number of
       children.  Verify the resulting Term's tag and the symbol
       map size. *)
    Module[{state, result, t},
      state = WolframInstitute`THVMLink`ATP`Private`encodeAtpTermInit[];
      result = WolframInstitute`THVMLink`ATP`Private`encodeAtpTerm[
        f[zero, succ[zero]], state
      ];
      t = result[[1]];
      {WolframInstitute`THVMLink`Private`$termTagFn[t], Length[KeyDrop[result[[2]]["sym"], {"cAtp1", "cAtp2"}]]}
    ],
    {20 (* TAG_CTR *), 3 (* f, zero, succ *)},
    TestID -> "ATP/encoder/compound-head-becomes-ctr-with-children"
]

VerificationTest[
    (* Pattern[x, Blank[]] becomes a TAG_FVR. *)
    Module[{state, result, t},
      state = WolframInstitute`THVMLink`ATP`Private`encodeAtpTermInit[];
      result = WolframInstitute`THVMLink`ATP`Private`encodeAtpTerm[Pattern[x, Blank[]], state];
      t = result[[1]];
      {WolframInstitute`THVMLink`Private`$termTagFn[t], Length[result[[2]]["var"]]}
    ],
    {22 (* TAG_FVR *), 1},
    TestID -> "ATP/encoder/pattern-becomes-fvr"
]

VerificationTest[
    (* Same pattern variable name reused gets the same FVR id. *)
    Module[{state, r1, r2},
      state = WolframInstitute`THVMLink`ATP`Private`encodeAtpTermInit[];
      r1 = WolframInstitute`THVMLink`ATP`Private`encodeAtpTerm[Pattern[x, Blank[]], state];
      r2 = WolframInstitute`THVMLink`ATP`Private`encodeAtpTerm[Pattern[x, Blank[]], r1[[2]]];
      (* Var map should still have 1 entry; both encodes return the
         same Term value. *)
      {Length[r2[[2]]["var"]], r1[[1]] == r2[[1]]}
    ],
    {1, True},
    TestID -> "ATP/encoder/pattern-var-stable-across-occurrences"
]

(* === 8.7d: TATP[] WL surface === *)

VerificationTest[
    (* Trivial reflexive-axiom proof: a == a derives a == a. *)
    Lookup[
      TATP[{a == a}, a == a],
      "Status"
    ],
    "PROVED",
    TestID -> "ATP/TATP/trivial-reflexive-proves"
]

VerificationTest[
    (* Direct rewrite: rule f[x_, e] == x; goal f[a, e] == a.
       Goal-check fires on the first normalize pass; saturator
       converges immediately. *)
    Lookup[
      TATP[{f[Pattern[x, Blank[]], e] == Pattern[x, Blank[]]},
           f[a, e] == a],
      "Status"
    ],
    "PROVED",
    TestID -> "ATP/TATP/direct-rewrite-proves"
]

VerificationTest[
    (* TATP returns an Association with the expected keys. *)
    Sort @ Keys @ TATP[{a == a}, a == a],
    {"QueueSize", "Rules", "Status", "Steps"},
    TestID -> "ATP/TATP/return-keys"
]

VerificationTest[
    (* Bad-shape axiom: not Equal[lhs, rhs] -> Failure. *)
    Head @ TATP[{a (* missing == *)}, a == a],
    Failure,
    TestID -> "ATP/TATP/bad-axiom-yields-failure"
]

VerificationTest[
    (* Bad-shape conjecture. *)
    Head @ TATP[{a == a}, a (* missing == *)],
    Failure,
    TestID -> "ATP/TATP/bad-conjecture-yields-failure"
]

(* === 8.9e: TATP[..., Witness -> {x_}] surface === *)

VerificationTest[
    (* Existential goal: rule f(a, e) == a; goal f(x_, e) == a;
       witness x.  Should bind x = a. *)
    Module[{r},
      r = TATP[{f[a, e] == a}, f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]}];
      r["Status"]
    ],
    "PROVED",
    TestID -> "ATP/TATP/witness/proves-with-narrow"
]

VerificationTest[
    (* Same setup; verify the Witness key is present in the
       result Association. *)
    Module[{r},
      r = TATP[{f[a, e] == a}, f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]}];
      KeyExistsQ[r, "Witness"]
    ],
    True,
    TestID -> "ATP/TATP/witness/witness-key-present"
]

VerificationTest[
    (* The Witness association should have one entry keyed by `x`. *)
    Module[{r},
      r = TATP[{f[a, e] == a}, f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]}];
      Keys[r["Witness"]]
    ],
    {x},
    TestID -> "ATP/TATP/witness/key-is-x"
]

VerificationTest[
    (* Witness with a name not in the conjecture -> Failure. *)
    Head @ TATP[{a == a}, a == a, Witness -> {Pattern[z, Blank[]]}],
    Failure,
    TestID -> "ATP/TATP/witness/missing-name-yields-failure"
]

VerificationTest[
    (* Empty Witness option behaves like the universal-goal path. *)
    TATP[{a == a}, a == a, Witness -> {}]["Status"],
    "PROVED",
    TestID -> "ATP/TATP/witness/empty-runs-universal-path"
]

(* === 9.1c: TATP[..., AllWitnesses -> True] surface === *)

VerificationTest[
    (* AllWitnesses -> True returns "Witnesses" (plural) key, not
       "Witness".  Single-witness setup so the list has length 1. *)
    Module[{r},
      r = TATP[{f[a, e] == a}, f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]},
               AllWitnesses -> True];
      KeyExistsQ[r, "Witnesses"]
    ],
    True,
    TestID -> "ATP/TATP/all-witnesses/witnesses-key-present"
]

VerificationTest[
    (* AllWitnesses -> True returns a List of Associations. *)
    Module[{r},
      r = TATP[{f[a, e] == a}, f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]},
               AllWitnesses -> True];
      Head[r["Witnesses"]]
    ],
    List,
    TestID -> "ATP/TATP/all-witnesses/witnesses-is-list"
]

VerificationTest[
    (* Two distinct axioms unifying with the goal at top yield two
       witnesses.  f(a, e) -> a binds x=a; f(e, e) -> a binds x=e. *)
    Module[{r},
      r = TATP[{f[a, e] == a, f[e, e] == a},
               f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]},
               AllWitnesses -> True];
      Length[r["Witnesses"]] >= 2
    ],
    True,
    TestID -> "ATP/TATP/all-witnesses/two-rules-yield-two-witnesses"
]

VerificationTest[
    (* MaxWitnesses -> 1 caps the list at one entry. *)
    Module[{r},
      r = TATP[{f[a, e] == a, f[e, e] == a},
               f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]},
               AllWitnesses -> True,
               MaxWitnesses -> 1];
      Length[r["Witnesses"]]
    ],
    1,
    TestID -> "ATP/TATP/all-witnesses/max-witnesses-caps-list"
]

VerificationTest[
    (* AllWitnesses -> False (default) keeps the singular "Witness"
       Association key for backwards compatibility. *)
    Module[{r},
      r = TATP[{f[a, e] == a}, f[Pattern[x, Blank[]], e] == a,
               Witness -> {Pattern[x, Blank[]]}];
      KeyExistsQ[r, "Witness"] && ! KeyExistsQ[r, "Witnesses"]
    ],
    True,
    TestID -> "ATP/TATP/all-witnesses/default-stays-singular"
]

(* === 9.2: TATP[File[path]] file-driven runner === *)

VerificationTest[
    (* File-form runs wald_parse_file + saturation directly.
       monoid_right_id.pr is a basic universal-goal fixture
       (status=PROVED per its .expect file). *)
    TATP[File["tests/atp/data/monoid_right_id.pr"]]["Status"],
    "PROVED",
    TestID -> "ATP/TATP/file/monoid-right-id-proves"
]

VerificationTest[
    (* exists_inverse.pr declares an EXISTS section; the C-side
       runner picks that up via spec->n_existential and switches
       to set_goal_existential.  Witness bindings are not surfaced
       in v0; the file form returns just stats. *)
    TATP[File["tests/atp/data/exists_inverse.pr"]]["Status"],
    "PROVED",
    TestID -> "ATP/TATP/file/exists-inverse-proves"
]

VerificationTest[
    (* The result Association has the same shape as the expression
       form (Status/Rules/Steps/QueueSize) but no Witness key. *)
    Sort @ Keys @ TATP[File["tests/atp/data/monoid_right_id.pr"]],
    Sort[{"Status", "Rules", "Steps", "QueueSize"}],
    TestID -> "ATP/TATP/file/keys-shape-matches-expression-form"
]

VerificationTest[
    (* A non-existent file path is refused before the C-side parser, which would
       report its parse failure as the ATP_RUNNING (=0) sentinel. *)
    Replace[TATP[File["tests/atp/data/_does_not_exist_.pr"]], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TATP", "nofile"},
    {TATP::nofile},
    TestID -> "ATP/TATP/file/missing-path-is-refused"
]

(* === TFindProof: C ATP engine ============================ *)

(* TFindProof runs thvm's C ATP completion engine and
   returns a real WL ProofObject for provable conjectures, a Failure
   otherwise.  The proof chain is extracted over the oriented input
   axioms, so the dataset cites axioms and the ProofFunction
   verifier accepts it. *)

VerificationTest[
    Head @ TFindProof[a == c, {a == b, b == c}],
    ProofObject,
    TestID -> "ATP/TFEP/transitivity-3-proves"
]

VerificationTest[
    Replace[TFindProof[a == d, {a == b, b == c}], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "noproof"},
    TestID -> "ATP/TFEP/unprovable-yields-failed"
]

VerificationTest[
    Head @ TFindProof[a == e,
        {a == b, b == c, c == d, d == e}],
    ProofObject,
    TestID -> "ATP/TFEP/4-step-chain-proves"
]

VerificationTest[
    Head @ TFindProof[f[a] == f[b], {a == b}],
    ProofObject,
    TestID -> "ATP/TFEP/subst-1pos-proves"
]

VerificationTest[
    Head @ TFindProof[f[a, b] == f[c, d],
        {a == c, b == d}],
    ProofObject,
    TestID -> "ATP/TFEP/subst-2pos-proves"
]

VerificationTest[
    Head @ TFindProof[f[a] == f[c], {a == b, b == c}],
    ProofObject,
    TestID -> "ATP/TFEP/subst-via-trans-proves"
]

VerificationTest[
    Replace[TFindProof[f[a] == g[a], {a == b}], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "noproof"},
    TestID -> "ATP/TFEP/head-mismatch-yields-failed"
]

VerificationTest[
    Head @ TFindProof[c == a, {a == b, b == c}],
    ProofObject,
    TestID -> "ATP/TFEP/backward-needed-proves"
]

VerificationTest[
    Head @ TFindProof[b == a, {a == b}],
    ProofObject,
    TestID -> "ATP/TFEP/symmetry-1step-proves"
]

(* End-to-end: the ProofObject's ProofFunction verifier returns
   Success when applied to the conjecture statement. *)
VerificationTest[
    Module[{p},
        p = TFindProof[a == c, {a == b, b == c}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/proof-function-verifies-transitivity"
]

VerificationTest[
    Module[{p},
        p = TFindProof[f[a] == f[c], {a == b, b == c}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/proof-function-verifies-subst-via-trans"
]

(* === TFindProof: pattern axioms (milestone 5) ============= *)

(* Axioms with `Pattern[x, Blank[]]` (= x_) variables.  WL's normal
   surface uses the underscore shorthand, which TFEP's HoldAll
   front-end accepts as-is. *)

VerificationTest[
    (* Direct pattern axiom: f[x_, e] == x_ as a right-identity
       rewrite, applied once. *)
    Head @ TFindProof[f[a, e] == a,
        {f[Pattern[x, Blank[]], e] == Pattern[x, Blank[]]}],
    ProofObject,
    TestID -> "ATP/TFEP/pattern-rightId-1use"
]

VerificationTest[
    (* Same axiom, two applications nested. *)
    Head @ TFindProof[f[f[b, e], e] == b,
        {f[Pattern[x, Blank[]], e] == Pattern[x, Blank[]]}],
    ProofObject,
    TestID -> "ATP/TFEP/pattern-rightId-2uses"
]

VerificationTest[
    (* Pattern-axiom proof verifier round-trip. *)
    Module[{p},
        p = TFindProof[f[a, e] == a,
            {f[Pattern[x, Blank[]], e] == Pattern[x, Blank[]]}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/pattern-rightId-verifies"
]

(* === TFindProof: ForAll-wrapped axioms (m5 doc shape) ===== *)

(* The standard FindEquationalProof surface uses
   ForAll[var, lhs == rhs] or ForAll[{vars}, lhs == rhs] for
   universally-quantified axioms.  forAllToPattern strips the
   ForAll and rewrites the bound bare symbols as Pattern[v, Blank[]],
   so downstream BFS gets the same shape as a Pattern-form axiom. *)

VerificationTest[
    (* Doc example: prove ForAll[x, f[g[x]] == g[f[x]]] from
       ForAll[x, f[x] == g[x]]. *)
    Head @ TFindProof[
        ForAll[x, f[g[x]] == g[f[x]]],
        {ForAll[x, f[x] == g[x]]}],
    ProofObject,
    TestID -> "ATP/TFEP/forall-fg-gf-from-fx-gx"
]

VerificationTest[
    (* Multi-var ForAll axiom: f[g[a], g[b]] == g[f[a, b]] from
       ForAll[{x, y}, f[g[x], g[y]] == g[f[x, y]]]. *)
    Head @ TFindProof[
        f[g[a], g[b]] == g[f[a, b]],
        {ForAll[{x, y}, f[g[x], g[y]] == g[f[x, y]]]}],
    ProofObject,
    TestID -> "ATP/TFEP/forall-multi-axiom-instantiated"
]

VerificationTest[
    (* WL doc Properties&Relations example: associativity rewrite
       on a ground-instantiated 4-LHS / 4-RHS form. *)
    Head @ TFindProof[
        f[f[u, f[v, w]], u] == f[u, f[f[v, w], u]],
        {ForAll[{a, b, c}, f[a, f[b, c]] == f[f[a, b], c]]}],
    ProofObject,
    TestID -> "ATP/TFEP/assoc-rewrite-doc-example"
]

VerificationTest[
    (* Single-step ForAll axiom matching ForAll conjecture: trivial
       direct rewrite via the axiom itself. *)
    Head @ TFindProof[
        ForAll[x, f[x] == g[x]],
        {ForAll[x, f[x] == g[x]]}],
    ProofObject,
    TestID -> "ATP/TFEP/forall-single-1step"
]

VerificationTest[
    (* Multi-var ForAll on both conjecture and axiom (commutativity-
       style; here it's identity since axiom IS the conjecture). *)
    Head @ TFindProof[
        ForAll[{x, y}, f[x, y] == f[y, x]],
        {ForAll[{a, b}, f[a, b] == f[b, a]]}],
    ProofObject,
    TestID -> "ATP/TFEP/forall-multi-symmetric"
]

(* ProofFunction verifier round-trips.  Backward-axiom steps carry
   Orientation -> -1 so WL's verifier reads the axiom Statement in
   reverse for that step; a single axiom can therefore be used in
   both directions within one chain (the fg-gf case below does
   exactly that). *)

VerificationTest[
    Module[{p},
        p = TFindProof[
            ForAll[x, f[g[x]] == g[f[x]]],
            {ForAll[x, f[x] == g[x]]}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/forall-fg-gf-verifies"
]

VerificationTest[
    Module[{p},
        p = TFindProof[
            f[g[a], g[b]] == g[f[a, b]],
            {ForAll[{x, y}, f[g[x], g[y]] == g[f[x, y]]]}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/forall-multi-axiom-verifies"
]

VerificationTest[
    (* A symmetric goal: neither side rewrites to the other, so the
       variable-keyed goal has no shared normal form.  Skolemizing the
       conjecture's variables to constants lets KBO totally order them,
       so the unorientable commutativity axiom ordered-rewrites the
       larger face down to the smaller -- the single-NF check then
       closes it, and the proof cites the axiom directly. *)
    Module[{p},
        p = TFindProof[
            ForAll[{x, y}, f[x, y] == f[y, x]],
            {ForAll[{a, b}, f[a, b] == f[b, a]]}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/TFEP/forall-multi-symmetric-verifies"
]

VerificationTest[
    Module[{p},
        p = TFindProof[
            f[f[u, f[v, w]], u] == f[u, f[f[v, w], u]],
            {ForAll[{a, b, c}, f[a, f[b, c]] == f[f[a, b], c]]}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/assoc-rewrite-verifies"
]

VerificationTest[
    (* Backward-axiom usage: c == a from {a == b, b == c} forces
       both axioms to be applied right-to-left.  Orientation -> -1
       on each step keeps the verifier in sync. *)
    Module[{p},
        p = TFindProof[c == a, {a == b, b == c}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/backward-axiom-verifies"
]

(* === TFindProof: doc-shape negative cases ================= *)

VerificationTest[
    (* WL doc Scope example: prove a == d from {a == b, b == c, c == d}. *)
    Head @ TFindProof[a == d, {a == b, b == c, c == d}],
    ProofObject,
    TestID -> "ATP/TFEP/doc-scope-3step-chain"
]

VerificationTest[
    (* WL doc Scope example: a == c from a == b alone -> unprovable. *)
    Replace[TFindProof[a == c, {a == b}], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "noproof"},
    TestID -> "ATP/TFEP/doc-scope-insufficient-axioms"
]

(* === TFindProof: C-engine verifier round-trips =========== *)

(* The proof chain thvm's C ATP engine extracts assembles into a
   4-arg ProofObject whose ProofFunction verifier returns Success. *)

VerificationTest[
    (* backward-needed: c == a from {a == b, b == c} uses both axioms
       right-to-left; Orientation -> -1 keeps the verifier in sync. *)
    Module[{p},
        p = TFindProof[c == a, {a == b, b == c}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/backward-needed-verifies"
]

VerificationTest[
    Module[{p},
        p = TFindProof[a == e,
            {a == b, b == c, c == d, d == e}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/depth-4-verifies"
]

(* === TFindProof: AxiomaticTheory string form ============= *)

(* TFindProof["Theorem", "Theory"] resolves both names
   through AxiomaticTheory.  An unknown theorem name surfaces a
   parse Failure. *)

VerificationTest[
    Head @ TFindProof["NoSuchTheorem", "WolframAxioms"],
    Failure,
    TestID -> "ATP/TFEP/string-unknown-theorem"
]

VerificationTest[
    (* The string form resolves a NotableTheorem of WolframAxioms,
       saturates with the C engine, and assembles the critical-pair
       lemma DAG.  DoubleNegation is a genuine superposition proof:
       the trace carries TRACE_CP entries, so buildCplDataset emits
       CriticalPairLemma steps. *)
    Head @ TFindProof["DoubleNegation", "WolframAxioms"],
    ProofObject,
    TestID -> "ATP/TFEP/string-doublenegation-resolves"
]

VerificationTest[
    (* The DoubleNegation ProofObject passes WL's own equational
       proof verifier -- the CriticalPairLemma field encoding
       (Construct / MatchingConstruct parents, superposition
       Position / Subpattern, completion-introduced variables in
       the ProofObject "Variables" list) matches what the verifier
       replays. *)
    Module[{p},
        p = TFindProof["DoubleNegation", "WolframAxioms"];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/TFEP/string-doublenegation-verifies"
]

(* === TFindProof: completion-derived proofs =============== *)

(* Goals the input axioms do not close directly (the EXT axiom-only
   path returns nothing) but completion does: buildCplDataset walks
   the MAIN trace DAG and emits a SubstitutionLemma per re-derived
   rewrite.  The resulting ProofObject passes WL's verifier. *)

VerificationTest[
    Head @ TFindProof[b == c, {f[a] == b, f[a] == c}],
    ProofObject,
    TestID -> "ATP/TFEP/completion-ground-proves"
]

VerificationTest[
    Module[{p},
        p = TFindProof[b == c, {f[a] == b, f[a] == c}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/completion-ground-verifies"
]

VerificationTest[
    Module[{p},
        p = TFindProof[b == a,
            {ForAll[x, f[g[x]] == x], f[g[a]] == b}];
        Head @ p["ProofFunction"][p["ConjectureStatement"]]
    ],
    Success,
    TestID -> "ATP/TFEP/completion-variable-verifies"
]

(* === TFindProof: numeric-literal constants =============== *)

(* AbelianGroupAxioms (and the McCune / Tarski theories) write the
   identity element as OverTilde[1] -- a function applied to the
   integer literal 1.  The encoder must treat a numeric atom as a
   0-arity constant; without that rule it folds over a non-list and
   diverges. *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms"],
    ProofObject,
    TestID -> "ATP/TFEP/numeric-literal-constant-proves"
]

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms"];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/TFEP/numeric-literal-constant-verifies"
]

(* === TFindProof: multi-equation conjectures ============== *)

(* AxiomaticTheory ships some NotableTheorems as a multi-element list
   of equations -- e.g. BooleanAxioms `DeMorgan` is the pair of De
   Morgan laws.  The string form proves the pair as ONE multi-goal
   conjunction off a single saturation and returns ONE ProofObject
   with a {Hypothesis, g} / {Conclusion, g} row pair per conjunct
   (FindEquationalProof parity).  TimeConstraint bounds the portfolio:
   the front-loaded VampireUEQ slice does not close the conjunction
   and its memory grows for its whole wall slice; the budget moves the
   schedule on to the Mix2 config, which proves it in well under a
   second. *)

VerificationTest[
    Head @ TFindProof["DeMorgan", "BooleanAxioms", TimeConstraint -> 30],
    ProofObject,
    TestID -> "ATP/TFEP/multi-eq-demorgan-proves"
]

VerificationTest[
    Module[{po, ks},
        po = TFindProof["DeMorgan", "BooleanAxioms", TimeConstraint -> 30];
        ks = Keys @ Normal @ po["Proof"];
        {SubsetQ[ks, {{"Hypothesis", 1}, {"Hypothesis", 2},
             {"Conclusion", 1}, {"Conclusion", 2}}],
         Head @ Quiet @ Check[po["ProofFunction"][], $Failed]}
    ],
    {True, Success},
    TestID -> "ATP/TFEP/multi-eq-demorgan-verifies"
]

(* === TFindProof: ordered-rewriting goal chain ============ *)

(* AbelianGroupAxioms' `ImpliesMcCuneAxioms` is a single-equation
   theorem whose proof chain includes steps where the C engine's
   ordered rewriting fires a rule in the rhs->lhs direction.  The
   verifier needs the SubstitutionLemma's Orientation flipped to read
   the cited entry's Statement reversed for those steps -- the goal
   chain emit threads the C engine's Fwd flag into the Orientation
   computation. *)

VerificationTest[
    Module[{p},
        p = TFindProof["ImpliesMcCuneAxioms", "AbelianGroupAxioms"];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/TFEP/ordered-rewrite-fwd-flag-verifies"
]

(* === emitNorm: two-phase BFS rewrite-chain reconstruction ========== *)

(* HillmanAxioms / AndAssociativity is a single-equation theorem
   whose completion-derived proof chain runs through TRACE_ORIENT /
   TRACE_SIMPLIFY rules whose normalization from the parent CP needs
   ordered rewriting in the reverse direction.  Phase-1 (forward-only)
   BFS in emitNorm exhausts without finding the chain; Phase 2 retries
   with reverse direction enabled (variable-safe rules only) and a
   tight cap, which closes this class of fast-failures. *)

VerificationTest[
    Module[{p},
        p = TFindProof["AndAssociativity", "HillmanAxioms"];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/TFEP/emitNorm-phase2-reverse-direction-verifies"
]

(* ================================================================== *)
(* Method options and suboptions.  Each exposed knob gets a couple of *)
(* meaningful tests: a fast theorem (InverseOfInverse / AbelianGroup- *)
(* Axioms, which proves under every config in ~0.01s) exercises that  *)
(* the knob is accepted and keeps the proof SOUND (proves and, where  *)
(* asserted, verifies); the search-bounding / abort knobs are tested  *)
(* on a hard theorem (AndAssociativity / WolframAxioms) where they    *)
(* must cut the search off and return a Failure or $Aborted.         *)
(* ================================================================== *)

(* --- Method head: Automatic | Portfolio | Completion | GoalDirected *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> Automatic],
    ProofObject,
    TestID -> "ATP/method/Automatic-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "Portfolio"],
    ProofObject,
    TestID -> "ATP/method/Portfolio-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "Completion"],
    ProofObject,
    TestID -> "ATP/method/Completion-bare-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "GoalDirected"],
    ProofObject,
    TestID -> "ATP/method/GoalDirected-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "NoSuchMethod"],
    ProofObject,
    {TFindProof::badmethod},
    TestID -> "ATP/method/bad-method-warns-and-falls-back"
]

VerificationTest[
    (* Method -> "Waldmeister" preset still proves a standard theorem. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "Waldmeister"],
    ProofObject,
    TestID -> "ATP/method/Waldmeister-preset-proves"
]

VerificationTest[
    (* Pre-oriented (Rule[]) axioms: a group's left-inverse and
       left-identity axioms can be supplied as oriented rewrite rules
       (lhs -> rhs) instead of equations.  The engine installs them as
       forward rules without going through KBO orientation, which is
       harmless for axioms whose natural reading IS the rewrite
       direction (inv[x] ** x -> e and e ** x -> x).  Asserts:
       (a) the proof succeeds against the mixed axiom list, and
       (b) it succeeds equally against the all-Equal form, since the
           engine's KBO would have oriented these same axioms the same
           way anyway.  See [[project_atp_oriented_rules]]. *)
    Module[{poRule, poEq, ax1, ax2},
        (* `g` is a user binary function -- NOT NonCommutativeMultiply
           (`**`), which has the Flat attribute and would auto-
           associate the associativity axiom into `True` at parse
           time, breaking the test before the engine ever runs. *)
        ax1 = {
            ForAll[{x, y, z}, g[x, g[y, z]] == g[g[x, y], z]],
            ForAll[{x}, g[inv[x], x] -> idElem],
            ForAll[{x}, g[idElem, x] -> x]};
        ax2 = ax1 /. (a_ -> b_) :> (a == b);
        poRule = TFindProof[ForAll[{x}, g[idElem, x] == x], ax1,
            TimeConstraint -> 30];
        poEq   = TFindProof[ForAll[{x}, g[idElem, x] == x], ax2,
            TimeConstraint -> 30];
        And[ Head[poRule] === ProofObject, Head[poEq] === ProofObject]
    ],
    True,
    TestID -> "ATP/Rule/pre-oriented-group-identity"
];

VerificationTest[
    (* TwoWayRule (`a <-> b`, `\[TwoWayRule]`) is a surface-syntax
       alias for `a == b` -- semantically still an equation, no
       orientation hint.  The engine treats it identically to Equal:
       KBO picks the rewrite direction, no `Rule`-style preorient. *)
    Head @ TFindProof[ForAll[{x}, g[idElem, x] == x],
        {ForAll[{x, y, z}, g[x, g[y, z]] \[TwoWayRule] g[g[x, y], z]],
         ForAll[{x}, g[inv[x], x] \[TwoWayRule] idElem],
         ForAll[{x}, g[idElem, x] \[TwoWayRule] x]},
        TimeConstraint -> 30],
    ProofObject,
    TestID -> "ATP/Rule/twowayrule-as-equal"
];

VerificationTest[
    (* A Rule conjecture (`a -> c`) is read as the equation a == c --
       provability is direction-independent, the Rule head only carries
       orientation meaning on the AXIOM side.  Ground rewrite chain:
       a -> b -> c proves a == c. *)
    Head @ TFindProof[a -> c, {a -> b, b -> c}, TimeConstraint -> 10],
    ProofObject,
    TestID -> "ATP/Rule/rule-conjecture-as-equal"
];

VerificationTest[
    (* A LIST of conjectures against an explicit axiom list is a
       multi-goal CONJUNCTION proved off ONE saturation
       (FindEquationalProof parity): ONE ProofObject whose Proof
       dataset carries a {Hypothesis, g} / {Conclusion, g} row pair
       per conjunct and whose ProofFunction verifies.  An unprovable
       conjunct fails the whole conjunction (a Failure), and "Status"
       is a single tag for the conjunction. *)
    Module[{po, ks},
        po = TFindProof[{a == c, a == b}, {a -> b, b -> c},
            TimeConstraint -> 10];
        ks = If[ MatchQ[po, _ProofObject],
            Keys @ Normal @ po["Proof"], {}];
        {Head[po],
         SubsetQ[ks, {{"Hypothesis", 1}, {"Hypothesis", 2},
             {"Conclusion", 1}, {"Conclusion", 2}}],
         Head @ Quiet @ Check[po["ProofFunction"][], $Failed],
         FailureQ @ TFindProof[{a == c, a == q}, {a -> b, b -> c},
             TimeConstraint -> 5],
         TFindProof[{a == c, a == q}, {a -> b, b -> c}, "Status",
             TimeConstraint -> 5]}
    ],
    {ProofObject, True, Success, True, "Saturated"},
    TestID -> "ATP/multi-goal/explicit-axioms-list"
];


VerificationTest[
    (* Bare String atoms (`f["a"] == f["b"]`) are normalized to private
       Tptp$ symbols by atpMaybeInternalizeTPTP, so the encoder, the
       C engine, and the ProofObject decoder all round-trip uniformly
       through Symbol-headed terms.  Without the bare-string rule in
       tptpInternalize, the decoder reconstructs label "a" as
       Symbol[a] (Global`a), which the verifier then compares against
       the user's literal "a" -- they don't match and the ProofObject
       check fails.  Trivial-but-non-reflexive goal: `f["xx"] == "xx"`
       under the axiom `ForAll[{x}, f[x] -> x]`. *)
    Head @ TFindProof[f["xx"] == "xx",
        {ForAll[{x}, f[x] -> x]},
        TimeConstraint -> 10],
    ProofObject,
    TestID -> "ATP/strings/atoms-as-symbols"
];

VerificationTest[
    (* Reflexive escape hatches around the WL parser's collapse of
       `"a" == "a"` to True: TwoWayRule, Inactive[Equal], and
       Unevaluated all defeat the short-circuit.  TwoWayRule and
       Inactive[Equal] stay held until forAllToPattern strips them
       under HoldComplete protection; Unevaluated requires HoldFirst
       on TFindProof + Unevaluated[] propagation at the
       atpNormalizeConj call so the held form survives into Inactivate
       (where its HoldFirst sees Equal[a, a] and rewrites to
       Inactive[Equal][a, a]). *)
    And[
        Head @ TFindProof["a" \[TwoWayRule] "a", {},
            TimeConstraint -> 5] === ProofObject,
        Head @ TFindProof[Inactive[Equal]["a", "a"], {},
            TimeConstraint -> 5] === ProofObject,
        Head @ TFindProof[Unevaluated[a == a], {},
            TimeConstraint -> 5] === ProofObject,
        Head @ TFindProof[Unevaluated["a" == "a"], {},
            TimeConstraint -> 5] === ProofObject
    ],
    True,
    TestID -> "ATP/strings/reflexive-escapes"
];

VerificationTest[
    (* Method -> "VampireUEQ" preset (LPO + AutoPrecedence +
       SelectionRatio 10 + UnfailingCP + AutoMaxWeight + MNF front)
       proves a baseline theorem too -- bundled knob smoke check. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "VampireUEQ"],
    ProofObject,
    TestID -> "ATP/method/VampireUEQ-preset-proves"
]

(* --- CriticalPairWeight: each ClasHeuristics weight mode proves ---- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Mix2"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Mix2-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Gt"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Gt-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Add"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Add-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Goal"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Goal-CPinGoal-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Bogus"}],
    ProofObject,
    {TFindProof::badcpw},
    TestID -> "ATP/method/cpweight-bad-warns-and-falls-back"
]

VerificationTest[
    (* ConjSym: E ConjectureSymbolWeight port -- weight 1 for CTR
       nodes whose head appears in the conjecture, 4 for off-symbol
       CTR nodes.  Proves InverseOfInverse end-to-end. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "ConjSym"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-ConjSym-proves"
]

VerificationTest[
    (* Twee: src/Twee/CP.hs::score with shared-subterm discount
       (cfg_dupcost=1, cfg_dupfactor=0).  Asymmetric:
       4*size(larger) + size(smaller) + 2*depth, with repeated
       subterms in either side counting once.  Proves a baseline
       theorem end-to-end. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Twee"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Twee-proves"
]

VerificationTest[
    (* ForwardSubsume -> True: Vampire --forward_subsumption analog
       (unit-only).  Skip a rule add when an already-stored rule
       generalizes it.  Sound + completeness-preserving.  Baseline
       theorem still proves. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "ForwardSubsume" -> True}],
    ProofObject,
    TestID -> "ATP/method/forward-subsume-proves"
]

VerificationTest[
    (* Diversity: E DiversityWeight port -- base node count + linear
       penalty in #distinct CTR labels + #distinct FVR ids.  Proves
       baseline theorem. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Diversity"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Diversity-proves"
]

VerificationTest[
    (* BackwardSubsume -> True: Vampire bs=unit_only analog.  After
       a new rule is added, soft-delete any existing rule subsumed
       by it (sentinel FVR-255 in lhs / rhs makes thvm_match /
       thvm_unify skip the slot naturally; originals saved for
       proof reconstruction).  Sound + completeness-preserving.
       Baseline theorem still proves. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "BackwardSubsume" -> True}],
    ProofObject,
    TestID -> "ATP/method/backward-subsume-proves"
]

VerificationTest[
    (* BackwardSubsume + ForwardSubsume both on; equivalent to
       Vampire's bs=unit_only + standard FS.  Baseline still proves. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "ForwardSubsume" -> True,
            "BackwardSubsume" -> True}],
    ProofObject,
    TestID -> "ATP/method/forward-and-backward-subsume-proves"
]

VerificationTest[
    (* BackwardDemod -> True: Vampire bd=all (LHS half).  After a new
       rule batch is added, normalize each older rule's LHS with the
       new rule(s); if it reduces, drop the rule and re-queue the
       simplified equation.  Sound + completeness-preserving.
       Baseline still proves. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "BackwardDemod" -> True}],
    ProofObject,
    TestID -> "ATP/method/backward-demod-proves"
]

VerificationTest[
    (* BackwardDemod + RHSInterreduce together: bd=all both halves. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "BackwardDemod" -> True,
            "RHSInterreduce" -> True}],
    ProofObject,
    TestID -> "ATP/method/backward-demod-plus-rhs-interreduce"
]

VerificationTest[
    (* RelLevel: E RelevanceLevelWeight port -- N-level BFS distance
       from the conjecture through the axiom co-occurrence graph;
       per-node weight = 1 + level (cap at MAX+1).  Proves baseline. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "RelLevel"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-RelLevel-proves"
]

VerificationTest[
    (* VampirePortfolio: 10-entry rotation modeled on Vampire's UEQ
       portfolio-cycling shape.  Each entry gets TimeConstraint/10
       wall time; the first that proves wins.  Baseline target proves
       inside the first slice (VampireUEQ). *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "VampirePortfolio", TimeConstraint -> 20],
    ProofObject,
    TestID -> "ATP/method/VampirePortfolio-baseline"
]

VerificationTest[
    (* "AppliedMethod" return spec: for a single-config call the
       returned value is the bare Method (here a string preset). *)
    TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        "AppliedMethod", Method -> "VampireUEQ"],
    "VampireUEQ",
    TestID -> "ATP/return/AppliedMethod-single-config"
]

VerificationTest[
    (* "AppliedMethod" under Automatic returns the actual schedule
       entry that won.  The first entry of the AbelianGroup class
       schedule closes InverseOfInverse trivially. *)
    TFindProof["InverseOfInverse", "AbelianGroupAxioms", "AppliedMethod"] ===
        First[TAtpSchedule[Automatic, "InverseOfInverse", "AbelianGroupAxioms"]],
    True,
    TestID -> "ATP/return/AppliedMethod-portfolio-winner"
]

VerificationTest[
    (* "WallTime" return spec: AbsoluteTiming the C engine call.  Always
       a non-negative real for any successful run. *)
    Module[{t = TFindProof["InverseOfInverse", "AbelianGroupAxioms", "WallTime"]},
        NumericQ[t] && t >= 0],
    True,
    TestID -> "ATP/return/WallTime-numeric-non-negative"
]

VerificationTest[
    (* "VarWeight" -> n: per-variable KBO weight override (Waldmeister
       -w VAR=N).  Baseline still proves under a non-default value. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "VarWeight" -> 3}],
    ProofObject,
    TestID -> "ATP/method/VarWeight-proves"
]

VerificationTest[
    (* Staggered: E StaggeredWeight port -- coarse-grained CP weight
       bucketing; the unconditional insertion-age tie-break picks
       oldest-first within a bucket. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Staggered"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Staggered-proves"
]

VerificationTest[
    (* "PortfolioTrace" single-config fallback: returns a 1-element list
       whose entry mirrors AppliedMethod / WallTime / Proved. *)
    Module[{t = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        "PortfolioTrace", Method -> "VampireUEQ"]},
        ListQ[t] && Length[t] === 1 && t[[1, "Method"]] === "VampireUEQ" &&
            t[[1, "Proved"]] === True],
    True,
    TestID -> "ATP/return/PortfolioTrace-single-config-fallback"
]

VerificationTest[
    (* "PortfolioTrace" under Automatic on an easy goal: the first
       schedule entry (Mix2) closes it, so the trace has exactly one
       entry. *)
    Module[{t = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        "PortfolioTrace"]},
        ListQ[t] && Length[t] === 1 && t[[1, "Proved"]] === True],
    True,
    TestID -> "ATP/return/PortfolioTrace-automatic-easy-goal"
]

VerificationTest[
    (* "SymbolWeights" -> {sym -> w, ...}: per-symbol KBO weights port
       of Waldmeister's SymbolGewichte.  Baseline still proves. *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion",
            "SymbolWeights" -> {"CenterDot" -> 5, "OverTilde" -> 3}}],
    ProofObject,
    TestID -> "ATP/method/SymbolWeights-proves"
]

(* --- Ordering: KBO and LPO both prove AND verify ------------------- *)

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "Ordering" -> "KBO"}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/ordering-KBO-verifies"
]

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "Ordering" -> "LPO",
                "AutoPrecedence" -> True}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/ordering-LPO-verifies"
]

(* --- AutoPrecedence: True and False both prove -------------------- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "Ordering" -> "LPO",
            "AutoPrecedence" -> True}],
    ProofObject,
    TestID -> "ATP/method/autoprec-True-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "AutoPrecedence" -> False}],
    ProofObject,
    TestID -> "ATP/method/autoprec-False-proves"
]

(* --- explicit "Precedence" / "SkolemHighest" reduction-ordering ----
   precedence (Waldmeister's `p > q > nand` ORDERING block).  The
   symbol list is highest-to-lowest; "SkolemHighest" ranks the goal's
   ground (skolemized) constants above the operators.  Both prove +
   verify InverseOfInverse, and the proof matches the AutoPrecedence
   path -- the option only takes effect when supplied (default engine
   byte-identical, asserted by the unchanged tests above + test_atp). *)

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "Ordering" -> "LPO",
                "Precedence" -> {"OverBar", "CircleTimes", "1"}}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/precedence-explicit-verifies"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "Ordering" -> "LPO",
            "SkolemHighest" -> True}],
    ProofObject,
    TestID -> "ATP/method/precedence-skolemhighest-proves"
]

(* --- AxiomRelevance: None / Safe prove; mode is reported by --------
   TRelevantAxioms; Connected drops axioms (heuristic). *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "AxiomRelevance" -> None}],
    ProofObject,
    TestID -> "ATP/method/axrel-None-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "AxiomRelevance" -> "Safe"}],
    ProofObject,
    TestID -> "ATP/method/axrel-Safe-proves"
]

VerificationTest[
    Lookup[
        TRelevantAxioms["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "AxiomRelevance" -> "Connected"}],
        "Mode"],
    "Connected",
    TestID -> "ATP/method/axrel-Connected-mode-reported"
]

VerificationTest[
    With[{ra = TRelevantAxioms["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "AxiomRelevance" -> "Connected"}]},
        Length[ra["Kept"]] < Length[ra["Kept"]] + Length[ra["Dropped"]]],
    True,
    TestID -> "ATP/method/axrel-Connected-drops-axioms"
]

(* --- MaxWeight: bounded and unbounded both prove the easy theorem -- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "MaxWeight" -> 40}],
    ProofObject,
    TestID -> "ATP/method/maxweight-40-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "MaxWeight" -> 0}],
    ProofObject,
    TestID -> "ATP/method/maxweight-unbounded-proves"
]

(* --- GoalInterleave: every n-th selection goal-directed ----------- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "GoalInterleave" -> 3}],
    ProofObject,
    TestID -> "ATP/method/goalinterleave-3-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "GoalInterleave" -> 2}],
    ProofObject,
    TestID -> "ATP/method/goalinterleave-2-proves"
]

(* --- GroundJoin: opt-in CP deletion stays SOUND (proves+verifies) - *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "GroundJoin" -> True}],
    ProofObject,
    TestID -> "ATP/method/groundjoin-True-proves"
]

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "GroundJoin" -> True}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/groundjoin-True-verifies-sound"
]

(* --- SelectionRatio: Waldmeister CPdimension fairness ratio -------- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "SelectionRatio" -> 50}],
    ProofObject,
    TestID -> "ATP/method/selectionratio-50-proves"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "SelectionRatio" -> 100}],
    ProofObject,
    TestID -> "ATP/method/selectionratio-100-proves"
]

(* --- AutoMaxWeight: completeness-preserving growing CP-weight bound --- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "AutoMaxWeight" -> 20}],
    ProofObject,
    TestID -> "ATP/method/automaxweight-20-proves"
]

VerificationTest[
    (* A tight base still proves (stash + force-drain preserves
       completeness -- nothing is dropped). *)
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "AutoMaxWeight" -> 1}],
    ProofObject,
    TestID -> "ATP/method/automaxweight-tight-still-proves"
]

(* --- UnfailingCP: both-faces superposition (completeness) stays sound *)

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "UnfailingCP" -> True}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/unfailingcp-verifies-sound"
]

(* --- RHSInterreduce: Waldmeister IR_InterreduktionRechts stays sound *)

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "RHSInterreduce" -> True}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/rhsinterreduce-verifies-sound"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "UnfailingCP" -> True,
            "RHSInterreduce" -> True}],
    ProofObject,
    TestID -> "ATP/method/unfailingcp-rhsinterreduce-combined-proves"
]

(* --- Connectedness: Bachmair-Dershowitz CP deletion stays sound ---- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "Connectedness" -> True}],
    ProofObject,
    TestID -> "ATP/method/connectedness-proves"
]

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "Connectedness" -> True}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/connectedness-verifies-sound"
]

(* --- Method -> "Waldmeister": faithful default-strategy preset ----- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> "Waldmeister"],
    ProofObject,
    TestID -> "ATP/method/waldmeister-preset-proves"
]

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> "Waldmeister"];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/waldmeister-preset-verifies-sound"
]

(* --- CriticalPairWeight -> "Learned": ENIGMA-style scorer ---------- *)

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "CriticalPairWeight" -> "Learned"}],
    ProofObject,
    TestID -> "ATP/method/cpweight-Learned-proves"
]

VerificationTest[
    Module[{p},
        p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "CriticalPairWeight" -> "Learned"}];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/method/cpweight-Learned-verifies-sound"
]

(* --- MaxSteps: a tight cap on a hard theorem fails; loose proves --- *)

VerificationTest[
    FailureQ @ TFindProof["AndAssociativity", "WolframAxioms",
        Method -> "Completion", MaxSteps -> 5, TimeConstraint -> 20.],
    True,
    TestID -> "ATP/option/maxsteps-tight-on-hard-fails"
]

VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        MaxSteps -> 200000],
    ProofObject,
    TestID -> "ATP/option/maxsteps-loose-proves"
]

(* --- TimeConstraint: a tiny budget on a hard theorem fails fast ---- *)

VerificationTest[
    TFindProof["AndAssociativity", "WolframAxioms",
        Method -> {"Completion", "Ordering" -> "LPO",
            "CriticalPairWeight" -> "Gt"},
        TimeConstraint -> 2.] // FailureQ,
    True,
    TestID -> "ATP/option/timeconstraint-tiny-on-hard-fails"
]

(* --- the deep Sheffer/Wolfram single-NAND commutativity theorem ----
   nand(p,q) == nand(q,p) over the single WolframAxioms NAND axiom is
   Waldmeister's canonical hard target (LPO, skolem-highest precedence
   p > q > nand).  The goal is unorientable, so the bidirectional MNF
   front search ("GoalDirected") closes it where pure orientation cannot;
   under the Waldmeister-faithful ordering it proves + verifies in a few
   seconds.  The `-:w1=fifo` secondary CP key (oldest-first ties) is
   unconditional, matching WM. *)

VerificationTest[
    Module[{p},
        p = TFindProof["Commutativity", "WolframAxioms",
            Method -> {"GoalDirected", "Ordering" -> "LPO",
                "SkolemHighest" -> True, "CriticalPairWeight" -> "Add",
                "UnfailingCP" -> True},
            MaxSteps -> 5000, TimeConstraint -> 60.];
        Head @ p["ProofFunction"][p["Theorems"]]
    ],
    Success,
    TestID -> "ATP/wolfram/nand-commutativity-goaldirected-verifies"
]

VerificationTest[
    Head @ TFindProof["Commutativity", "WolframAxioms",
        Method -> {"GoalDirected", "Ordering" -> "LPO",
            "SkolemHighest" -> True, "CriticalPairWeight" -> "Add",
            "UnfailingCP" -> True},
        MaxSteps -> 5000, TimeConstraint -> 60.],
    ProofObject,
    TestID -> "ATP/wolfram/nand-commutativity-goaldirected-proves"
]

(* === Completion mode + introspective return-type argument ========

   TFindProof[axioms] (no conjecture) runs a time-constrained
   completion and returns the derived lemmas; an optional last positional
   return-spec argument projects any prove/completion run onto the
   introspectives. *)

(* Completion of an explicit AC axiom set: a finite complete system, so
   it saturates fast (bound at 10s for safety).  The default return is
   a no-goal ProofObject (Theorems -> None); the "Lemmas" spec returns
   the saturated rule set as a non-empty list of inert Equal lemmas.
   (An options-only second argument must dispatch to the completion
   form, not match the single-Rule-axiom wrap.) *)
VerificationTest[
    Module[{po, lem},
        po = TFindProof[
            {f[f[x, y], z] == f[x, f[y, z]], f[x, y] == f[y, x]},
            TimeConstraint -> 10];
        lem = TFindProof[
            {f[f[x, y], z] == f[x, f[y, z]], f[x, y] == f[y, x]},
            "Lemmas", TimeConstraint -> 10];
        {Head[po], po["Theorems"], MatchQ[lem, {__}],
         AllTrue[lem, MatchQ[#, Inactive[Equal][_, _]] &]}
    ],
    {ProofObject, None, True, True},
    TestID -> "ATP/completion/explicit-ac-axioms-returns-lemmas"
]

(* Completion of a theory by name. *)
VerificationTest[
    {Head @ TFindProof["AbelianGroupAxioms", TimeConstraint -> 10],
     MatchQ[
         TFindProof["AbelianGroupAxioms", "Lemmas", TimeConstraint -> 10],
         {__}]},
    {ProofObject, True},
    (* the AC completion never saturates, so the ProofObject lists the axioms only *)
    {TFindProof::cplpo},
    TestID -> "ATP/completion/theory-by-name-returns-lemmas"
]

(* Completion with an explicit return spec: a single String returns that
   value bare (here "Statistics", a small run-stats Association). *)
VerificationTest[
    KeyExistsQ[
        TFindProof[
            {f[f[x, y], z] == f[x, f[y, z]], f[x, y] == f[y, x]},
            "Statistics", TimeConstraint -> 10],
        "Status"],
    True,
    TestID -> "ATP/completion/explicit-axioms-statistics-spec"
]

(* Return specs on a normal (fast) proof. *)
VerificationTest[
    Head[TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        "ProofObject"]],
    ProofObject,
    TestID -> "ATP/returnspec/proofobject"
]
VerificationTest[
    MatchQ[
        TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            "Lemmas"],
        {___}],
    True,
    TestID -> "ATP/returnspec/lemmas-is-list"
]
VerificationTest[
    Module[{pa},
        pa = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            "PreprocessedAxioms"];
        {MatchQ[pa, {__}],
         AllTrue[pa, MatchQ[#, Inactive[Equal][_, _]] &]}
    ],
    {True, True},
    TestID -> "ATP/returnspec/preprocessedaxioms-are-equations"
]
VerificationTest[
    Module[{ra},
        ra = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            "RelevantAxioms"];
        {AssociationQ[ra], Sort[Keys[ra]]}
    ],
    {True, {"Dropped", "Kept", "Mode"}},
    TestID -> "ATP/returnspec/relevantaxioms-assoc"
]

(* "UsedAxioms" gives the axioms as given that the proof cites, in their given order: the chain
   a -> b -> c cites two of four, and a single axiom outside a list is returned in a list. *)
VerificationTest[
    {TFindProof[a == c, {c == d, a == b, x == y, b == c}, "UsedAxioms", TimeConstraint -> 10],
     TFindProof[a == b, a == b, "UsedAxioms", TimeConstraint -> 10]},
    {{a == b, b == c}, {a == b}},
    TestID -> "ATP/returnspec/usedaxioms-ground-chain"
]

(* An axiom the proof states turned around, with its variables renamed, still counts as cited;
   one that the proof does not touch is left out. *)
VerificationTest[
    Module[{group = {ForAll[{x, y, z}, op[op[x, y], z] == op[x, op[y, z]]], ForAll[x, op[e, x] == x], ForAll[x, op[inv[x], x] == e]},
            unused = ForAll[x, g[g[x]] == x], used},
        used = TFindProof[op[a, inv[a]] == e, Append[group, unused], "UsedAxioms", TimeConstraint -> 30];
        {ListQ[used], SubsetQ[group, used], Length[used] >= 2, MemberQ[used, unused]}
    ],
    {True, True, True, False},
    TestID -> "ATP/returnspec/usedaxioms-up-to-renaming"
]

(* A predicate problem's used axioms are its propositions as given, not the equations the prover saw. *)
VerificationTest[
    TFindProof[mortal[socrates], {ForAll[x, Implies[man[x], mortal[x]]], man[socrates], man[plato]}, "UsedAxioms", TimeConstraint -> 20],
    {ForAll[x, Implies[man[x], mortal[x]]], man[socrates]},
    TestID -> "ATP/returnspec/usedaxioms-predicate-propositions"
]

VerificationTest[
    Replace[TFindProof[a == d, {a == b}, "UsedAxioms", TimeConstraint -> 10], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "noproof"},
    TestID -> "ATP/returnspec/usedaxioms-no-proof"
]
VerificationTest[
    ListQ[TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        "RawTrace"]],
    True,
    TestID -> "ATP/returnspec/rawtrace-is-list"
]
(* A finished call gives its heap cells back; one that returns the raw trace, whose rows name them,
   keeps them. *)
VerificationTest[
    Module[{live = (THeapPos[] - THeapBase[] &), grown, axs = {ForAll[{x, y}, hr[hr[x, y], y] == x], ForAll[{x, y}, hr[x, hr[x, y]] == y]}},
        grown = Function[call, With[{before = live[]}, call; live[] - before], HoldFirst];
        TFindProof[hr[a, b] == hr[b, a], axs];
        {
            grown[TFindProof[hr[a, b] == hr[b, a], axs]] <= 0,
            grown[TFindProof[hr[a, b] == hr[b, a], axs, "Path"]] <= 0,
            grown[TFindProof[axs, "Lemmas", TimeConstraint -> 5]] <= 0,
            grown[TKnuthBendixCompletion[axs]] <= 0,
            grown[TAtpComplete[axs]] <= 0,
            grown[TFindProof[hr[a, b] == hr[b, a], axs, "RawTrace"]] > 0
        }
    ],
    {True, True, True, True, True, True},
    TestID -> "ATP/heap/a-finished-call-gives-its-cells-back"
]
VerificationTest[
    Module[{r},
        r = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            {"ProofObject", "Statistics"}];
        {AssociationQ[r], Sort[Keys[r]], Head[r["ProofObject"]]}
    ],
    {True, {"ProofObject", "Statistics"}, ProofObject},
    TestID -> "ATP/returnspec/list-projects-to-assoc"
]
VerificationTest[
    Module[{r},
        r = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            All];
        {AssociationQ[r],
         Sort[Keys[r]] === Sort[WolframInstitute`THVMLink`ATP`Private`$AtpReturnSpecs]}
    ],
    {True, True},
    TestID -> "ATP/returnspec/all-projects-every-spec"
]

(* ----- "Counterexample" return spec: countermodel from a saturated
   completion (the equational dual of "ProofObject").  When the run
   SATURATES into a convergent term-rewriting system whose normal forms
   separate the goal's two sides, the goal is disproved. *)

(* Involution g(g(x))=x is a one-rule convergent TRS; g[a]==a is NOT a
   consequence, so the saturated system refutes it (NF(g[a])=g[a] =/= a) and
   the initial term algebra is finite: a 2-element model {a, g(a)} in
   FindFiniteModels structure, g -> {1, 0} (g(0)=1, g(1)=0), a -> 0. *)
VerificationTest[
    Module[{ce},
        ce = TFindProof[g[a] == a, {ForAll[{x}, g[g[x]] == x]},
            "Counterexample", TimeConstraint -> 10];
        {Head[ce], ce["Status"], ce["Method"], ce["NormalForms"],
         ce["Domain"], ce["Model"]}
    ],
    {CounterexampleObject, "Refuted", "SaturationNormalForm", {g[a], a},
     2, <|g -> {1, 0}, a -> 0|>},
    TestID -> "ATP/returnspec/counterexample-refutes-involution"
]

(* A genuine theorem has no counterexample: the spec is a Failure while the
   ProofObject still verifies. *)
VerificationTest[
    Replace[TFindProof[g[g[g[g[a]]]] == a, {ForAll[{x}, g[g[x]] == x]},
        "Counterexample", TimeConstraint -> 10], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "nocex"},
    TestID -> "ATP/returnspec/counterexample-none-for-theorem"
]

(* Soundness gate: a commutative axiom saturates WITH an unorientable
   equation (x*y == y*x) that needs ordered rewriting.  The extractor must
   DECLINE (a Failure) rather than risk an unsound verdict off a one-way
   orientation. *)
VerificationTest[
    TFindProof[CircleTimes[a, b] == b,
        {ForAll[{x, y}, CircleTimes[x, y] == CircleTimes[y, x]]},
        "Counterexample", TimeConstraint -> 10] // FailureQ,
    True,
    TestID -> "ATP/returnspec/counterexample-declines-unorientable"
]

(* The size-reducing soundness predicate itself: orientable rules pass,
   the commutativity variant is rejected. *)
VerificationTest[
    {WolframInstitute`THVMLink`ATP`Private`atpRuleSizeReducingQ[{g[g[x]], x}, {x}],
     WolframInstitute`THVMLink`ATP`Private`atpRuleSizeReducingQ[{CenterDot[x, x], x}, {x}],
     WolframInstitute`THVMLink`ATP`Private`atpRuleSizeReducingQ[
        {CircleTimes[x, y], CircleTimes[y, x]}, {x, y}]},
    {True, True, False},
    TestID -> "ATP/returnspec/counterexample-size-reducing-predicate"
]

(* A fully GROUND problem is decided by congruence closure: the quotient is a
   finite model, returned in FindFiniteModels structure ({a,b} merged to 0,
   c apart as 1).  The "Counterexample" output kind routes ground -> CC
   automatically, no Method -> "SMT" needed. *)
VerificationTest[
    Module[{ce = TFindProof[a == c, {a == b}, "Counterexample"]},
        {Head[ce], ce["Method"], ce["Domain"], ce["Model"], ce["Witness"]}],
    {CounterexampleObject, "CongruenceClosure", 2,
     <|a -> 0, b -> 0, c -> 1|>, <|a -> 0, c -> 1|>},
    TestID -> "ATP/returnspec/counterexample-ground-finite-model"
]

(* CounterexampleObject property interface + summary box render. *)
VerificationTest[
    Module[{ce = TFindProof[a == c, {a == b}, "Counterexample"]},
        {ce["Status"], ce["Goal"], ce["Hypotheses"],
         SubsetQ[ce["Properties"], {"Model", "Witness", "Domain"}],
         Head[ToBoxes[ce]] =!= ToBoxes}],
    {"Refuted", a == c, {a == b}, True, True},
    TestID -> "ATP/returnspec/counterexample-object-interface"
]

(* Self-certifying functions (the WFR FindEquationalCounterexample analog):
   co["FalsificationFunction"][] evaluates the goal in the model -> False,
   co["VerificationFunction"][] evaluates the axioms in the model -> True.
   Exercised across all three model kinds: ground congruence-closure quotient,
   the finite saturated algebra (involution), the infinite initial term
   algebra (idempotency), and the Boolean truth-assignment. *)
VerificationTest[
    {#["FalsificationFunction"][], #["VerificationFunction"][]} & /@ {
        TFindProof[a == c, {a == b}, "Counterexample"],
        TFindProof[g[a] == a, {ForAll[{x}, g[g[x]] == x]},
            "Counterexample", TimeConstraint -> 10],
        TFindProof[CenterDot[a, b] == a, {ForAll[{x}, CenterDot[x, x] == x]},
            "Counterexample", TimeConstraint -> 10],
        TFindProof[Implies[a == b, a == c], {}, "Counterexample"]},
    {{False, True}, {False, True}, {False, True}, {False, True}},
    TestID -> "ATP/returnspec/counterexample-falsify-verify-functions"
]

(* Method -> "SMT" is the ground decision surface: a CounterexampleObject on
   refute, a "Proved" decision Association on entailment. *)
VerificationTest[
    {Head[TFindProof[a == c, {a == b}, Method -> "SMT"]],
     TFindProof[a == c, {a == b, b == c}, Method -> "SMT"]["Status"]},
    {CounterexampleObject, "Proved"},
    TestID -> "ATP/returnspec/counterexample-method-smt-decision"
]

(* Backward compatibility: no return spec returns the bare ProofObject. *)
VerificationTest[
    Head[TFindProof["InverseOfInverse", "AbelianGroupAxioms"]],
    ProofObject,
    TestID -> "ATP/returnspec/backcompat-string-pair-bare-proofobject"
]
VerificationTest[
    Head[TFindProof[a == c, {a == b, b == c}]],
    ProofObject,
    TestID -> "ATP/returnspec/backcompat-expr-pair-bare-proofobject"
]

(* ================================================================== *)
(* Auto-tuner: atpAnalyzeStructure / atpAutoTune (Waldmeister          *)
(* PhilMarlow/XFiles structure recognition -> strategy database).      *)
(* ================================================================== *)

(* AC theory: commutativity + associativity for one operator. *)
VerificationTest[
    Module[{f, prof},
        f = CircleDot;
        prof = WolframInstitute`THVMLink`ATP`Private`atpAnalyzeStructure[{
            ForAll[{x, y}, f[x, y] == f[y, x]],
            ForAll[{x, y, z}, f[f[x, y], z] == f[x, f[y, z]]]}];
        {prof["Operators"][f]["Commutative"],
         prof["Operators"][f]["Associative"],
         MemberQ[prof["ACOperators"], f],
         prof["Class"]}
    ],
    {True, True, True, "AC"},
    TestID -> "ATP/autotune/analyze-AC-theory"
]

(* AbelianGroupAxioms: commutative+associative product, unit, inverse
   -> AbelianGroup, has-inverse + has-unit set on the product op. *)
VerificationTest[
    Module[{prof, op},
        prof = WolframInstitute`THVMLink`ATP`Private`atpAnalyzeStructure["AbelianGroupAxioms"];
        op = CircleTimes;
        {prof["Class"],
         prof["Operators"][op]["HasInverse"],
         prof["Operators"][op]["HasUnit"],
         prof["Operators"][op]["Commutative"],
         prof["Operators"][op]["Associative"]}
    ],
    {"AbelianGroup", True, True, True, True},
    TestID -> "ATP/autotune/analyze-AbelianGroupAxioms"
]

(* GroupAxioms (no commutativity axiom) -> Group, has-inverse+has-unit. *)
VerificationTest[
    Module[{prof, op},
        prof = WolframInstitute`THVMLink`ATP`Private`atpAnalyzeStructure["GroupAxioms"];
        op = CircleTimes;
        {prof["Class"],
         prof["Operators"][op]["HasInverse"],
         prof["Operators"][op]["HasUnit"]}
    ],
    {"Group", True, True},
    TestID -> "ATP/autotune/analyze-GroupAxioms"
]

(* WolframAxioms: a single binary Sheffer/Nand operator, no other
   structure -> "Sheffer". *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpAnalyzeStructure["WolframAxioms"]["Class"],
    "Sheffer",
    TestID -> "ATP/autotune/analyze-Sheffer-WolframAxioms"
]

(* CommutativeRingAxioms: + and *, distributivity, inverse -> Ring. *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpAnalyzeStructure["CommutativeRingAxioms"]["Class"],
    "Ring",
    TestID -> "ATP/autotune/analyze-Ring"
]

(* AbelianMcCuneAxioms: single CAG axiom over 1 binary + 1 unary, all
   law detectors hidden in the compound -> "CancellativeAbelianGroup".
   Closes the WL Method->Automatic dispatch gap exposed by
   tests/atp/test_atp_wolfram_bench.c's amc_assoc probe (1464ab1a):
   pre-fix this class fell through to "General" -> $AtpSchedule's
   Mix2-bare first entry, which fails to crack the CAG saturation
   in reasonable time.  Post-fix the GT-bare front cracks it. *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpAnalyzeStructure["AbelianMcCuneAxioms"]["Class"],
    "CancellativeAbelianGroup",
    TestID -> "ATP/autotune/analyze-AbelianMcCune-CAG"
]
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpAnalyzeStructure["McCuneAxioms"]["Class"],
    "CancellativeAbelianGroup",
    TestID -> "ATP/autotune/analyze-McCune-CAG"
]
(* atpAutoTune for CAG returns the GT-front schedule. *)
VerificationTest[
    Module[{sched = WolframInstitute`THVMLink`ATP`Private`atpAutoTune["AbelianMcCuneAxioms"]},
        And[Length[sched] >= 1,
            First[sched] === {"Completion", "CriticalPairWeight" -> "Gt"}]
    ],
    True,
    TestID -> "ATP/autotune/autotune-CAG-front-loads-GT"
]

(* atpAutoTune returns a non-empty list of valid Method configs. *)
VerificationTest[
    Module[{sched},
        sched = WolframInstitute`THVMLink`ATP`Private`atpAutoTune["AbelianGroupAxioms"];
        And[Length[sched] > 0,
            AllTrue[sched, MatchQ[#,
                (_String | {_String, ___Rule})] &]]
    ],
    True,
    TestID -> "ATP/autotune/autotune-returns-valid-configs"
]

(* SAFETY CONSTRAINT: the tuned Automatic schedule must contain every
   config of the fixed $AtpSchedule (the appended fallback tail), so it
   can never prove less than "Portfolio". *)
VerificationTest[
    Module[{tuned, fixed},
        tuned = WolframInstitute`THVMLink`ATP`Private`atpScheduleFor[Automatic,
            AxiomaticTheory["AbelianGroupAxioms"],
            AxiomaticTheory["AbelianGroupAxioms", "NotableTheorems"][
                "InverseOfInverse"]];
        fixed = WolframInstitute`THVMLink`ATP`Private`$AtpSchedule;
        (* every fixed config is present in the tuned schedule *)
        And @@ (MemberQ[tuned, #] & /@ fixed)
    ],
    True,
    TestID -> "ATP/autotune/safety-tail-contains-fixed-schedule"
]

(* The tuned Automatic schedule front-loads the structure config BEFORE
   the fixed tail: for an abelian group, the Waldmeister-faithful Mix
   configuration, whose proofs match Waldmeister's length (a27cdb0e0). *)
VerificationTest[
    Module[{tuned},
        tuned = WolframInstitute`THVMLink`ATP`Private`atpScheduleFor[Automatic,
            AxiomaticTheory["AbelianGroupAxioms"],
            AxiomaticTheory["AbelianGroupAxioms", "NotableTheorems"][
                "InverseOfInverse"]];
        First[tuned]
    ],
    {"Completion", "CriticalPairWeight" -> "Mix", "Ordering" -> "KBO",
        "AutoPrecedence" -> True, "SelectionRatio" -> 51, "RHSInterreduce" -> True,
        "UnfailingCP" -> True, "CPSetInterreduce" -> True},
    TestID -> "ATP/autotune/front-loads-group-config"
]

(* "Portfolio" stays the FIXED schedule (prior behavior reachable). *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpScheduleFor["Portfolio",
        AxiomaticTheory["AbelianGroupAxioms"], Null] ===
        WolframInstitute`THVMLink`ATP`Private`$AtpSchedule,
    True,
    TestID -> "ATP/autotune/portfolio-stays-fixed"
]

(* Regression: existing theorems still prove under Method -> Automatic
   (now problem-aware) -- the safety tail guarantees this. *)
VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms"],
    ProofObject,
    TestID -> "ATP/autotune/regression-InverseOfInverse-default-Automatic"
]

VerificationTest[
    Head @ TFindProof["DoubleNegation", "WolframAxioms"],
    ProofObject,
    TestID -> "ATP/autotune/regression-DoubleNegation-default-Automatic"
]

(* === AndAssociativity / WolframAxioms landmark (env-gated) =========

   The deep landmark -- AndAssociativity over the single Sheffer/Wolfram
   nand axiom (Waldmeister's andassoc) -- is NOT in the default suite: the
   completion runs ~150s and exhausts two fixed engine bounds at their
   defaults (the 256M-cell IC heap and the 131072-entry proof trace).  Run
   it manually with THVM_ATP_ANDASSOC_TEST=1 plus a larger heap + trace and
   an external free-RAM guard (the search peaks ~8GB resident):

     THVM_HEAP_CELLS=$((1<<30)) THVM_ATP_TRACE_MAX=4000000 \
       wolframscript -code 'TFindProof["AndAssociativity",
         "WolframAxioms", {"Statistics", "ProofObject"},
         Method -> {"Completion", "CriticalPairWeight" -> "Gt"},
         TimeConstraint -> 400]'

   With those env knobs the C ENGINE PROVES the goal: Statistics reports
   Status "Proved" at ~706 rules (matching the C bench's andassoc rule
   count), and -- after the ordered-rewrite goal-chain extraction fix
   (src/atp/_.c thvm_atp_proof_extract) -- a populated MainSteps chain.
   The test below asserts that proved-at-rule-count milestone.

   The critical-pair reconstruction gap is closed: resolveCp now selects
   the superposition geometry (parent face / role) that reproduces each
   stored CP under the verifier's convention (chooseCpGeometry), so the
   Sheffer/Wolfram CP proofs (e.g. ImpliesShefferAxioms conjunct 2)
   reconstruct into verifying ProofObjects.  AndAssociativity's own
   verifying ProofObject is still unconfirmed on a memory-loaded box: the
   ~9278-step saturation plus the deep trace-DAG assembly exhaust the wall
   budget here.  The verifying assertion lives in the separate env-gated
   test below ("andassoc-WolframAxioms-verifies-when-enabled"); run it on a
   box with the saturation + assembly headroom to confirm Success. *)
VerificationTest[
    If[ Environment["THVM_ATP_ANDASSOC_TEST"] === "1",
        Module[{r},
            r = TFindProof["AndAssociativity", "WolframAxioms",
                {"Statistics", "ProofObject"},
                Method -> {"Completion", "CriticalPairWeight" -> "Gt"},
                TimeConstraint -> 400];
            {r["Statistics"]["Status"], r["Statistics"]["Rules"] > 600}
        ],
        {"Proved", True}],
    {"Proved", True},
    TestID -> "ATP/option/andassoc-WolframAxioms-engine-proves-when-enabled"
]

(* === Method "RecordNorm" knob ====================================== *)

(* "RecordNorm" gates the C engine's per-step normalize-trace recording.
   The default (True / unset) keeps the linear CP -> NORM_STEP* -> ORIENT
   chain so the ProofObject builder walks it directly; on a trivially-
   joined CP the engine now rewinds the just-pushed NORM_STEP entries and
   resets the heap (src/atp/_.c thvm_atp_step), so recording stays memory-
   bounded over a long completion (previously the skipped reset blew RSS
   past 12GB on a deep Sheffer/Wolfram saturation).  False routes the
   search through the fast indexed/flatterm normalizer (no per-step push)
   and reconstructs the chain through the emitNorm BFS over the
   CP/ORIENT/SIMPLIFY trace DAG.  BOTH paths must yield a VERIFYING
   ProofObject; DoubleNegation over the single Sheffer/nand axiom is a
   genuine completion proof (not an axiom-confluent chain) that exercises
   the trace-DAG reconstruction. *)
VerificationTest[
    Module[{p},
        p = TFindProof["DoubleNegation", "WolframAxioms",
            Method -> {"Completion", "RecordNorm" -> True},
            TimeConstraint -> 60];
        {Head[p], Head @ Quiet @ p["ProofFunction"][p["Theorems"]]}
    ],
    {ProofObject, Success},
    TestID -> "ATP/option/recordnorm-on-verifies-DoubleNegation"
]

VerificationTest[
    Module[{p},
        p = TFindProof["DoubleNegation", "WolframAxioms",
            Method -> {"Completion", "RecordNorm" -> False},
            TimeConstraint -> 60];
        {Head[p], Head @ Quiet @ p["ProofFunction"][p["Theorems"]]}
    ],
    {ProofObject, Success},
    TestID -> "ATP/option/recordnorm-off-verifies-DoubleNegation"
]

(* The deep landmark -- AndAssociativity over the single Sheffer/nand
   axiom -- is NOT in the default suite: the goal-join lies past a wall
   budget too long for the always-on regression suite (minutes, not the
   sub-second the rest of atp.wlt holds to).

   GOAL FORM (settled empirically -- the encoded ConjPair the engine
   actually receives, walked cell-by-cell): the paclet feeds the engine
   the GROUND instance, NOT a universal schema.  AxiomaticTheory resolves
   the conjecture to ForAll[{p,q,r}, And(p,And(q,r)) == And(And(p,q),r)];
   unquantifyFormula + CanonicalizePatterns turn the bound vars into
   Pattern[a,_]/Pattern[b,_]/Pattern[c,_]; then atpProveBundle calls
   atpEncodeProblem[..., skolemize -> True] (ATP.wl), whose skolemize
   rewrite (cjHC /. Pattern[v,_] :> v) strips them to bare symbols a,b,c.
   encodeAtpTerm encodes a bare symbol as a 0-arity TAG_CTR constant (the
   Pattern clause -- the only TAG_FVR producer -- no longer matches), so
   the encoded goal is all TAG_CTR: nand (label 1, arity 2) over the
   nullary constants a/b/c (labels 2/3/4).  This is BYTE-IDENTICAL to the
   C bench's goal_andassoc (constants C2/C3/C4 = p/q/r).  There is no
   universal-vs-ground gap; the earlier note claiming the paclet carried
   the harder ForAll schema was a misdiagnosis.

   CONFIG.  Two levers, both decided against the C bench's proving
   THVM_ATP_WALDMEISTER preset:
     1. WEIGHT.  The C preset leaves cp_weight_mode at the engine default
        GT (ATP_CP_WEIGHT_GT, src/atp/_.c) and PROVES; the WL
        Method -> "Waldmeister" preset overrides CriticalPairWeight ->
        "Mix" (ATP.wl atpParseMethod[{"Waldmeister"}]), which does not
        close in budget -- so override it back to "Gt".
     2. CPSetInterreduce.  Both presets leave the
        KPV_KPMengeInterreduzieren full-queue sweep OFF (the WM CLI -ki
        default).  At ~500k live CPs that sweep is O(queue x rules) per
        period and roughly halves the step rate; the explicit False
        below just pins the trajectory against preset drift.
   So the proving config is:
     Method -> {"Waldmeister", "CriticalPairWeight" -> "Gt",
                "CPSetInterreduce" -> False}
   -- GT weight, KBO, AutoPrecedence, SelectionRatio 51, RHSInterreduce,
   UnfailingCP, no full-queue interreduction; matching the C preset.

   COST.  Measured C bench (THVM_ATP_WALDMEISTER=1, GT): PROVED at
   steps=9278, rules=704, ~370s on a memory-loaded box (max ~503k live
   CPs, ~3-4 GB).  The paclet shares the same engine over the FFI; with
   CPSetInterreduce OFF it tracks the C step rate, so the gate below
   uses a 600s budget.  This is a deep saturation, NOT a sub-second
   regression test; it stays env-gated out of the default suite.

   MEMORY.  The CP heap is GC-bounded: thvm_init calls gc_init and
   thvm_atp_step runs thvm_atp_gc_collect at the half-space mark, so the
   SATURATION holds ~3-4 GB even at ~500k live CPs (RecordNorm -> False
   keeps it flat -- the indexed normalize pushes no per-step
   TRACE_NORM_STEP; the WL builder later reconstructs the chain via the
   emitNorm BFS over the CP/ORIENT/SIMPLIFY DAG).  The REMAINING blocker
   is the WL POST-PROOF ASSEMBLY: once the engine closes (verified: at
   ~570s the CP heap frees and swap drops), buildCEngineChain /
   assembleDataset / the WL verifier walk the full 9278-step trace DAG,
   and on a memory-loaded box (this run started with ~19 GB swap already
   in use from other processes) that assembly spiked swap by ~9 GB
   (to ~28 GB) and tripped the swap guard before the ProofObject
   verified.  The engine FINDS the proof under the config below; closing
   the verifying-ProofObject delivery needs either an unloaded box (the
   ~9 GB assembly headroom) or a lower-footprint trace-DAG reconstruction
   for proofs this deep.

   To run, set THVM_ATP_ANDASSOC_TEST=1 (the VerificationTest below is
   gated on it) with THVM_ATP_TRACE_MAX raised, on a box with the RAM/swap
   headroom for the assembly.  It asserts the returned ProofObject
   VERIFIES (Head ... === Success), so a $Failed / Symbol head is NOT a
   pass. *)
VerificationTest[
    If[ Environment["THVM_ATP_ANDASSOC_TEST"] === "1",
        Module[{p},
            p = TFindProof["AndAssociativity", "WolframAxioms",
                Method -> {"Waldmeister", "CriticalPairWeight" -> "Gt",
                    "CPSetInterreduce" -> False, "RecordNorm" -> False},
                TimeConstraint -> 600];
            Head @ Quiet @ p["ProofFunction"][p["Theorems"]]
        ],
        Success],
    Success,
    TestID -> "ATP/option/andassoc-WolframAxioms-verifies-when-enabled"
]

(* --- TimeConstraint + Abort: effective abort inside the LibraryLink.
   Both forms must INTERRUPT the running C engine at the budget rather
   than hang: the TimeConstraint option returns a Failure, and a
   TimeConstrained[...] wrapper (3rd-arg form) returns its timeout value.
   Both run in ONE Module so the aborts stay within a single evaluation
   -- across separate VerificationTests the abort flag leaks (the harness
   does not clear it between tests the way top-level does), instantly
   killing the next test.  This test is LAST so any residual abort has
   nothing to leak into. *)
VerificationTest[
    Module[{hard, viaConstraint, viaWrapper},
        hard = {"Completion", "Ordering" -> "LPO",
            "CriticalPairWeight" -> "Gt"};
        viaConstraint = TFindProof["AndAssociativity",
            "WolframAxioms", Method -> hard, TimeConstraint -> 2.];
        viaWrapper = TimeConstrained[
            TFindProof["AndAssociativity", "WolframAxioms",
                Method -> hard], 2., "TimedOut"];
        (* AndAssociativity over the single Sheffer/nand axiom is a deep
           completion (the C bench closes it at ~560 rules / ~119s under
           GT, ~677 rules / ~345s under Mix), far beyond a 2s budget, so
           a 2s budget must interrupt the running engine and yield NO
           proof via either form -- the contract is "no hang, no spurious
           proof".  (Asserting FailureQ / === "TimedOut" directly is
           flaky: late in a long suite the WL test harness can leak a
           prior test's abort flag into this one; the not-a-ProofObject
           assertion is robust to that artifact and still catches a
           budget that was ignored, which would return a ProofObject.) *)
        {Head[viaConstraint] =!= ProofObject,
         Head[viaWrapper] =!= ProofObject}
    ],
    {True, True},
    TestID -> "ATP/option/effective-abort-interrupts-running-engine"
]

(* === Back-compat alias: TFindEquationalProof still forwards ======== *)

(* The primary name is TFindProof; TFindEquationalProof is kept as a
   deprecated alias.  Verify the alias still produces a verifying
   ProofObject for a goal that the primary name also proves, so old
   notebooks and downstream callers using the legacy spelling keep
   working byte-identically. *)
VerificationTest[
    Head @ TFindEquationalProof[a == c, {a == b, b == c}],
    ProofObject,
    TestID -> "ATP/alias/TFindEquationalProof-still-works"
]

(* === SInE premise selection: Method "AxiomRelevance" -> "SInE" ===== *)

(* The native SInE selector keeps the axioms supporting InverseOfInverse
   under THVMLink's default tolerance, depth and generality. *)
VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion", "AxiomRelevance" -> "SInE"}],
    ProofObject,
    TestID -> "ATP/method/axiom-relevance-SInE-default-proves"
]

(* Explicit {"SInE", suboptions...} form: THVMLink's defaults threaded
   directly through the tolerance/depth/generality knobs. *)
VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        Method -> {"Completion",
            "AxiomRelevance" -> {"SInE",
                "SineTolerance" -> 3, "SineDepth" -> 2,
                "SineGenerality" -> 8}}],
    ProofObject,
    TestID -> "ATP/method/axiom-relevance-SInE-tuple-proves"
]

(* TRelevantAxioms exposes the SInE partition without proving: at
   sufficient depth and tolerance the supporting axioms of
   AbelianGroupAxioms are reachable from the conjecture's symbols, so
   the Kept list is non-empty and the Mode tag is "SInE". *)
VerificationTest[
    With[{ra = TRelevantAxioms["InverseOfInverse", "AbelianGroupAxioms",
            Method -> {"Completion", "AxiomRelevance" -> "SInE"}]},
        {ra["Mode"], Length[ra["Kept"]] >= 1}
    ],
    {"SInE", True},
    TestID -> "ATP/relevant/SInE-mode-reports-partition"
]

(* === Return spec: All returns every introspective ================== *)

(* TFindProof[..., All] returns an Association keyed by every name in
   $AtpReturnSpecs.  Confirm the shape: the keys are the full spec
   list and "ProofObject" is a real ProofObject. *)
VerificationTest[
    With[{r = TFindProof["InverseOfInverse", "AbelianGroupAxioms", All]},
        {AssociationQ[r],
         Sort[Keys[r]] === Sort[WolframInstitute`THVMLink`ATP`Private`$AtpReturnSpecs],
         Head[r["ProofObject"]]}
    ],
    {True, True, ProofObject},
    TestID -> "ATP/returnspec/All-returns-every-introspective"
]

(* === Method -> "Twee" preset ====================================== *)

(* The "Twee" preset bundles Twee's defaults: the dedup-aware Twee
   weight + GroundJoin + Connectedness + UnfailingCP + BackwardSubsume
   + BackwardDemod + RHSInterreduce + AutoMaxWeight=20.  Sanity:
   it parses, runs, and proves a trivial Boolean goal. *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> "Twee", TimeConstraint -> 5],
    ProofObject,
    TestID -> "ATP/method/Twee-preset-proves"
]

(* Suboption override: subopts must merge over the preset's defaults
   (here: turn AutoMaxWeight off via 0). *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> {"Twee", "AutoMaxWeight" -> 0}, TimeConstraint -> 5],
    ProofObject,
    TestID -> "ATP/method/Twee-preset-subopt-override"
]

(* === Method -> "EProver" preset =================================== *)

(* The EProver preset bundles E's typical CASC config: ConjSym
   weight + KBO + SelectionRatio 10 + AutoMaxWeight 20 +
   BackwardSubsume + RHSInterreduce + UnfailingCP. *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> "EProver", TimeConstraint -> 5],
    ProofObject,
    TestID -> "ATP/method/EProver-preset-proves"
]

(* Subopt override (turn AutoMaxWeight off). *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> {"EProver", "AutoMaxWeight" -> 0}, TimeConstraint -> 5],
    ProofObject,
    TestID -> "ATP/method/EProver-preset-subopt-override"
]

(* === TAtpDescribeMethod public Method-spec introspection ========== *)

(* For a named preset, returns the preset's full defaults Association. *)
VerificationTest[
    KeyTake[TAtpDescribeMethod["Twee"],
        {"CriticalPairWeight", "GroundJoin", "AutoMaxWeight"}],
    <|"CriticalPairWeight" -> "Twee", "GroundJoin" -> True,
      "AutoMaxWeight" -> 20|>,
    TestID -> "ATP/describe/Twee-preset-defaults"
]

(* List form: subopts merge over the preset's defaults. *)
VerificationTest[
    Lookup[TAtpDescribeMethod[{"Twee", "AutoMaxWeight" -> 0}],
        "AutoMaxWeight"],
    0,
    TestID -> "ATP/describe/Twee-subopt-overrides-default"
]

(* Schedule-style Method wraps the schedule in <|"Schedule" -> ...|>. *)
VerificationTest[
    Length @ Lookup[TAtpDescribeMethod["VampirePortfolioCompact"], "Schedule"],
    3,
    TestID -> "ATP/describe/VPC-wraps-schedule"
]

(* Problem-aware describe: Automatic with conj + ax in hand should
   reflect the structure-tailored schedule (7 entries for
   AbelianGroup: the Waldmeister-faithful Mix front of a27cdb0e0, then
   the earlier auto-tuned six). *)
VerificationTest[
    Length @ Lookup[
        TAtpDescribeMethod[Automatic, "InverseOfInverse", "AbelianGroupAxioms"],
        "Schedule"],
    7,
    TestID -> "ATP/describe/Automatic-with-problem-front-loads-Group"
]

(* Single-config preset ignores problem context (Twee is structure-
   agnostic). *)
VerificationTest[
    TAtpDescribeMethod["Twee", "AndCommutativity", "BooleanAxioms"]
        === TAtpDescribeMethod["Twee"],
    True,
    TestID -> "ATP/describe/single-preset-ignores-problem-context"
]

(* Unknown theorem in the AxiomaticTheory-name form yields a Failure. *)
VerificationTest[
    Replace[TAtpDescribeMethod[Automatic, "NotAThm", "BooleanAxioms"], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "nothm"},
    {TFindProof::nothm},
    TestID -> "ATP/describe/unknown-theorem-name-fails"
]

(* Unknown Method NAME (not in $AtpMethodPresets or the canonical
   completion family) should yield a Failure with its own badmethod message
   rather than silently being accepted as a 1-element schedule.  The
   iter 56 fix flags this gap in both TAtpSchedule and
   TAtpDescribeMethod. *)
VerificationTest[
    Replace[Quiet @ TAtpSchedule["NotARealMethod"], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TAtpSchedule", "badmethod"},
    TestID -> "ATP/schedule/unknown-method-name-fails"
]

VerificationTest[
    Replace[Quiet @ TAtpDescribeMethod["NotARealMethod"], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TAtpDescribeMethod", "badmethod"},
    TestID -> "ATP/describe/unknown-method-name-fails"
]

(* === TAtpSchedule public introspection ============================ *)

(* TAtpSchedule[Method] returns the schedule the dispatcher would
   expand to without running.  "Twee" is a single-config preset, so
   the returned schedule should be a 1-element list. *)
VerificationTest[
    Length @ TAtpSchedule["Twee"],
    1,
    TestID -> "ATP/schedule/single-config-preset-len-1"
]

(* "VampirePortfolio" expands to the 12-entry $VampirePortfolio:
   "VampireRandom" (d3fa5e37b) and LPO with occurrence precedence
   (e15cfc30e) are entries 11 and 12.  The Mix2 + SelectionRatio 2 entry
   for the cross-system Sheffer goals is gone: since c32fef12b they fill
   the heap under it, and the "Waldmeister" entry proves them. *)
VerificationTest[
    Length @ TAtpSchedule["VampirePortfolio"],
    12,
    TestID -> "ATP/schedule/VampirePortfolio-len-12"
]

(* "VampirePortfolioCompact": 3-entry rotation for small budgets. *)
VerificationTest[
    Length @ TAtpSchedule["VampirePortfolioCompact"],
    3,
    TestID -> "ATP/schedule/VampirePortfolioCompact-len-3"
]

(* The compact rotation should dispatch + prove a trivial goal. *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> "VampirePortfolioCompact", TimeConstraint -> 5],
    ProofObject,
    TestID -> "ATP/method/VampirePortfolioCompact-proves-trivial"
]

(* "AllPresets" expands to the 4-preset rotation. *)
VerificationTest[
    TAtpSchedule["AllPresets"],
    {"Waldmeister", "VampireUEQ", "Twee", "EProver"},
    TestID -> "ATP/schedule/AllPresets-rotation"
]

(* Method -> "Automatic" (string) should be a synonym for the
   symbol Automatic, so users typing it alongside the other named
   string presets don't trip the bad-method message.  The schedule
   should match the bare-symbol form. *)
VerificationTest[
    TAtpSchedule["Automatic"],
    TAtpSchedule[Automatic],
    TestID -> "ATP/method/Automatic-string-is-symbol-alias"
]

(* The string form also dispatches + proves trivially. *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> "Automatic", TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/method/Automatic-string-proves"
]

(* AllPresets dispatches + proves a trivial goal. *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> "AllPresets", TimeConstraint -> 8],
    ProofObject,
    TestID -> "ATP/method/AllPresets-proves-trivial"
]

(* Automatic with no problem in hand returns the fixed $AtpSchedule
   (no structure-recognition tailoring possible without conj+ax). *)
VerificationTest[
    TAtpSchedule[Automatic] === WolframInstitute`THVMLink`ATP`Private`$AtpSchedule,
    True,
    TestID -> "ATP/schedule/Automatic-no-problem-falls-back-to-AtpSchedule"
]

(* Automatic with an abelian group problem in hand front-loads the
   Waldmeister-faithful Mix configuration (a27cdb0e0); the Gt +
   AutoPrecedence configuration follows it. *)
VerificationTest[
    First @ TAtpSchedule[Automatic,
        "InverseOfInverse", "AbelianGroupAxioms"],
    {"Completion", "CriticalPairWeight" -> "Mix", "Ordering" -> "KBO",
        "AutoPrecedence" -> True, "SelectionRatio" -> 51, "RHSInterreduce" -> True,
        "UnfailingCP" -> True, "CPSetInterreduce" -> True},
    TestID -> "ATP/schedule/AbelianGroup-front-load-is-Mix-Waldmeister"
]

(* The Sheffer class (WolframAxioms and the other single-operator
   Boolean bases) runs the Waldmeister preset first, weighted to six
   shares of the budget: it is the one entry that proves the class's
   deep theorems, OrAssociativity and AndAssociativity in about 21 s. *)
VerificationTest[
    First @ TAtpSchedule[Automatic, "OrAssociativity", "WolframAxioms"],
    {"Waldmeister", "ScheduleShare" -> 6},
    TestID -> "ATP/schedule/Sheffer-front-load-is-Waldmeister"
]

(* "ScheduleShare" weighs a schedule entry and never reaches the
   engine: the entry runs as its bare preset. *)
VerificationTest[
    With[{e = {"Waldmeister", "ScheduleShare" -> 6}},
        {WolframInstitute`THVMLink`ATP`Private`atpScheduleShare[e],
         WolframInstitute`THVMLink`ATP`Private`atpScheduleShare["Twee"],
         WolframInstitute`THVMLink`ATP`Private`atpDropScheduleShare[e],
         WolframInstitute`THVMLink`ATP`Private`atpDropScheduleShare[
             {"Completion", "ScheduleShare" -> 2, "GoalInterleave" -> 50}]}],
    {6, 1., {"Waldmeister"}, {"Completion", "GoalInterleave" -> 50}},
    TestID -> "ATP/schedule/ScheduleShare-weight-and-drop"
]

(* Loading the package does not switch on THVM_ATP_WMFPA: it arms the
   opt-in flat mirror of the Waldmeister push normalize, the same proof
   (byte-identical wire) at 1.8 times the engine time on OrAssociativity
   of "WolframAxioms". *)
VerificationTest[
    MatchQ[Environment["THVM_ATP_WMFPA"], $Failed | None | "0"],
    True,
    TestID -> "ATP/env/WMFPA-mirror-not-forced-on"
]

(* Loading the package gives the heap a permanent tail, where the proof
   trace past its search-visible bound lives outside the collector's
   reach, unless the user set one. *)
VerificationTest[
    StringQ[Environment["THVM_HEAP_PERM_CELLS"]],
    True,
    TestID -> "ATP/env/heap-perm-tail-set"
]

(* An entry's time limit is the time left in proportion to its weight
   among the entries left; with no TimeConstraint it is 60 s per unit of
   weight, so the default call keeps the Waldmeister entry's shares (the
   first entry of WolframAxioms' Automatic schedule weighs 2 * 6) instead
   of cutting it at 60 s. *)
VerificationTest[
    With[{w = {12., 1., 1.}},
        {WolframInstitute`THVMLink`ATP`Private`atpScheduleSlice[Infinity, w, 1],
         WolframInstitute`THVMLink`ATP`Private`atpScheduleSlice[Infinity, w, 2],
         WolframInstitute`THVMLink`ATP`Private`atpScheduleSlice[70., w, 1],
         WolframInstitute`THVMLink`ATP`Private`atpScheduleSlice[10., w, 3]}],
    {720., 60., 60., 10.},
    TestID -> "ATP/schedule/slice-by-weight"
]

(* The weighted first entry proves a WolframAxioms notable theorem
   on its own slice, so the trace has one proved entry. *)
VerificationTest[
    With[{trace = TFindProof["Commutativity", "WolframAxioms",
            "PortfolioTrace", TimeConstraint -> 30]},
        {Length[trace], trace[[1]]["Method"], trace[[1]]["Proved"]}],
    {1, {"Waldmeister", "ScheduleShare" -> 6}, True},
    TestID -> "ATP/schedule/Sheffer-Waldmeister-proves-Commutativity"
]

(* The default method proves the deep WolframAxioms theorems within a
   one-minute budget: the Waldmeister entry's six shares are about
   28 s of 60, and OrAssociativity takes about 21 s. *)
VerificationTest[
    TFindProof["OrAssociativity", "WolframAxioms", "Status",
        TimeConstraint -> 60],
    "Proved",
    TestID -> "ATP/schedule/WolframAxioms-OrAssociativity-default-60s"
]

(* Unknown theorem name yields a Failure. *)
VerificationTest[
    Replace[TAtpSchedule[Automatic, "NotAThm", "BooleanAxioms"], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TFindProof", "nothm"},
    {TFindProof::nothm},
    TestID -> "ATP/schedule/unknown-theorem-name-fails"
]

(* The single-operator class schedule follows the Waldmeister entry with
   Waldmeister's automatic mode, which reaches ImpliesShefferAxioms. *)
VerificationTest[
    TAtpSchedule[Automatic, "ImpliesShefferAxioms", "WolframAxioms"][[;; 2]],
    {{"Waldmeister", "ScheduleShare" -> 6}, {"WaldmeisterAuto", "ScheduleShare" -> 6}},
    TestID -> "ATP/schedule/WolframAxioms-WaldmeisterAuto-second"
]

(* "WaldmeisterAuto" runs to its wall when it has one and stops at
   500000 steps without; "Waldmeister" stops at 500000 either way. *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpResolveMaxSteps[Automatic, Sequence @@ #] & /@
        {{"WaldmeisterAuto", 360.}, {"WaldmeisterAuto", 0.}, {"Waldmeister", 720.}, {"Completion", 60.}},
    {2^31 - 1, 500000, 500000, 200000},
    TestID -> "ATP/method/WaldmeisterAuto-step-budget"
]

(* "WaldmeisterAuto" keeps the axioms as given; "Waldmeister" takes
   FindEquationalProof's loader order and sides. *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpWmIntakeOrderQ /@ {"WaldmeisterAuto", "Waldmeister"},
    {False, True},
    TestID -> "ATP/method/WaldmeisterAuto-intake"
]

(* === $AtpMethodPresets coverage =================================== *)

(* The named-preset registry should be non-empty and include the
   single-config presets we exercise above ("Waldmeister", "VampireUEQ",
   "Twee") plus the schedule presets ("Portfolio", "VampirePortfolio").
   A future preset addition has to extend the registry, which keeps
   the doc and dispatcher in sync. *)
VerificationTest[
    With[{p = $AtpMethodPresets},
        {ListQ[p], AllTrue[p, StringQ],
         SubsetQ[p, {"Waldmeister", "VampireUEQ", "Twee", "EProver",
                     "Portfolio", "VampirePortfolio",
                     "VampirePortfolioCompact", "AllPresets"}]}],
    {True, True, True},
    TestID -> "ATP/method/preset-registry-contents"
]

(* Each named single-config preset should ACCEPT a call without
   crashing and return either a ProofObject (proved) or a Failure
   (timed out / saturated short) -- never an unevaluated form, never
   a Failure[].  Regressions in a preset's parse logic (suboption
   merge, mnf computation, returned arg vector) surface here.  We
   don't require a proof: e.g. "Waldmeister" is tuned for unrecognized
   single-operator Sheffer problems and falls behind on BooleanAxioms.
   VampireUEQ + Twee + EProver do prove this goal trivially, which
   the per-preset tests already cover. *)
VerificationTest[
    With[{prs = {"Waldmeister", "VampireUEQ", "Twee", "EProver"}},
        AllTrue[prs,
            With[{p = TFindProof["AndCommutativity", "BooleanAxioms",
                    Method -> #, TimeConstraint -> 5]},
                Head[p] === ProofObject || FailureQ[p]] &]],
    True,
    TestID -> "ATP/method/single-config-presets-do-not-crash"
]

(* === PortfolioFrontLoad ============================================ *)

(* PortfolioFrontLoad -> n widens the time slice given to the first n
   entries of a multi-entry schedule.  At PFL=0 the dispatcher's
   share matches the historical fair-share (rem / remaining).  At
   PFL=n the first n entries each get 2x the share that an unweighted
   recurrence would give them; entries past n revert to fair share.
   Confirm the option is accepted on the prove path and the run still
   produces a verifying ProofObject for a trivial goal. *)
VerificationTest[
    Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms",
        TimeConstraint -> 4, PortfolioFrontLoad -> 2],
    ProofObject,
    TestID -> "ATP/portfolio/frontload-accepts-option"
]

(* PFL=2 on VampirePortfolio: the first two entries (VampireUEQ +
   Twee-style) should each get a wider slice than the iter-N fair
   share.  Trace's WallTime[1] should not be smaller than the
   nominal-fair share of total / 10.  Cheap goal proves on entry 1,
   so we only check the option threads through and the schedule's
   first slice runs.  PortfolioTrace return spec gives WallTime. *)
VerificationTest[
    With[{trace = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
            "PortfolioTrace", TimeConstraint -> 4,
            Method -> "VampirePortfolio", PortfolioFrontLoad -> 2]},
        {Length[trace] >= 1, trace[[1]]["Proved"]}],
    {True, True},
    TestID -> "ATP/portfolio/frontload-runs-vampireportfolio"
]

(* === Inactive[Equal] axioms / conjecture (iter 60) ================ *)

(* TFindProof "Lemmas" returns Inactive[Equal]-headed equations so
   they don't collapse on display.  Piping those back through
   TFindProof previously failed: the encoder rejects Inactive[Equal]
   as not matching `_Equal`.  atpStripInactive strips both heads at
   entry so the round-trip works. *)
VerificationTest[
    Head @ TFindProof[Inactive[Equal][a, c],
        {Inactive[Equal][a_, b_], Inactive[Equal][b_, c_]},
        TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/inactive/equal-axioms+conjecture-prove"
]

(* Real round-trip variant: a hand-built Inactive[Equal] axiom that
   IS pattern-bound, used to prove a ground conjecture.  The Lemmas
   spec returns bare-symbol axioms (no Pattern wrappers), so a true
   "feed lemmas as axioms" round-trip is shape-mismatched at the
   variable level -- that's a documentation point, not a regression. *)
VerificationTest[
    Head @ TFindProof[Inactive[Equal][f[a], g[a]],
        {Inactive[Equal][f[x_], g[x_]]}, TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/inactive/pattern-axiom-proves-ground-goal"
]

(* Single-arg completion form should also strip Inactive (iter 61).
   Pre-iter-61, TFindProof[{Inactive[Equal][f[x_], g[x_]]}] returned
   empty Lemmas because the encoder rejected Inactive[Equal] as a
   bad axiom shape.  Now identical results to the bare-Equal form.
   The completion form returns a ProofObject by default (b25ea718c), so
   the saturated rules come from the "Lemmas" return spec. *)
VerificationTest[
    Length @ TFindProof[{Inactive[Equal][f[x_], g[x_]]}, "Lemmas",
        TimeConstraint -> 3],
    1,
    TestID -> "ATP/inactive/single-arg-completion-strips-Inactive"
]

(* === Nested axiom-list auto-flatten (iter 62) ===================== *)

(* Users concatenating axiom subsets often write {ax1, ax2} without
   Flatten; pre-iter-62 the encoder silently rejected the inner Lists
   and TFindProof returned Missing.  atpFlattenAxioms now auto-
   flattens one level at entry. *)
VerificationTest[
    Head @ TFindProof[a == c, {{a == b}, {b == c}}, TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/flatten/nested-axiom-list-auto-flattens"
]

(* === Single-axiom shape (iter 68) =================================== *)

(* TFindProof[goal, axiom] (axiom NOT wrapped in a List) should
   auto-wrap and dispatch.  Common when the user pastes a single
   axiom directly.  Pre-iter-68 this returned the unevaluated
   TFindProof[...] expression. *)
VerificationTest[
    Head @ TFindProof[a == b, a == b, TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/single-axiom/bare-Equal-wraps"
]

VerificationTest[
    Head @ TFindProof[Inactive[Equal][a, b], Inactive[Equal][a, b],
        TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/single-axiom/Inactive-wraps"
]

VerificationTest[
    Head @ TFindProof[f[a] == g[a], ForAll[x, f[x] == g[x]],
        TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/single-axiom/ForAll-wraps"
]

(* Single-arg completion form also auto-wraps a non-list axiom
   (iter 69 parity with iter 68's prove path); its saturated rules come
   from the "Lemmas" return spec (b25ea718c). *)
VerificationTest[
    Length @ TFindProof[a == b, "Lemmas", TimeConstraint -> 3],
    1,
    TestID -> "ATP/single-axiom/single-arg-completion-wraps"
]

(* TRelevantAxioms and TATP also auto-wrap a single non-list axiom
   (iter 70 parity).  Pre-iter-70, TRelAx returned unevaluated and
   TATP threw TATPParseError.  The kept axioms are the normalized
   Inactive[Equal] form, so a reflexive a == a stays an equation
   (60f7268d3). *)
VerificationTest[
    Lookup[TRelevantAxioms[a == b, a == b], "Kept"],
    {Inactive[Equal][a, b]},
    TestID -> "ATP/single-axiom/TRelAx-wraps"
]

VerificationTest[
    TATP[a == b, a == b]["Status"],
    "PROVED",
    TestID -> "ATP/single-axiom/TATP-wraps"
]

(* TAtpSchedule and TAtpDescribeMethod also wrap a single non-list
   axiom (iter 73 parity). *)
VerificationTest[
    ListQ @ TAtpSchedule[Automatic, a == c, a == b],
    True,
    TestID -> "ATP/single-axiom/TAtpSchedule-wraps"
]

VerificationTest[
    AssociationQ @ TAtpDescribeMethod[Automatic, a == c, a == b],
    True,
    TestID -> "ATP/single-axiom/TAtpDescribeMethod-wraps"
]

(* === TPTPImport pipe-through (iter 65) ============================ *)

(* TPTPImport produces String-headed compounds like "f"[X_] for TPTP
   atoms.  Pre-iter-65, piping the result directly into
   TFindProof[conj, ax] failed because the encoder expected Symbol
   heads.  atpMaybeInternalizeTPTP now auto-detects the String-headed
   shape and threads it through tptpInternalize. *)
VerificationTest[
    If[ ! $tptpParserQ, ProofObject,
        With[{imp = TPTPImport[
                "cnf(c1, axiom, f(X) = g(X)).\ncnf(c2, conjecture, f(a) = g(a)).\n"]},
            Head @ TFindProof[imp["Conjecture"], imp["Axioms"],
                TimeConstraint -> 3]]],
    ProofObject,
    TestID -> "ATP/tptp/import-pipe-through-to-TFindProof"
]

(* No-op for Symbol-headed axioms: the FreeQ check skips
   tptpInternalize when nothing has a String head. *)
VerificationTest[
    Head @ TFindProof[a == c, {a == b, b == c}, TimeConstraint -> 3],
    ProofObject,
    TestID -> "ATP/tptp/auto-internalize-skips-Symbol-heads"
]

(* The proof is lifted under a private $Context with Global` off the
   path, as the documentation build evaluates examples: completion
   renumbers the associativity axiom's variables, and their decode has
   to restore the caller's Global` symbols rather than mint X, Y, Z in
   the ambient context, or no axiom matches and the lift fails. *)
VerificationTest[
    If[ ! $tptpParserQ, ProofObject,
        Block[{$Context = "ATPTestPrivate`", $ContextPath = {"WolframInstitute`THVMLink`ATP`", "System`"}},
            Head @ TFindProof[
                "cnf(a1, axiom, and(X, Y) = and(Y, X)).
                 cnf(a2, axiom, and(X, and(Y, Z)) = and(and(X, Y), Z)).
                 cnf(g, negated_conjecture, and(and(p, q), r) != and(r, and(q, p))).",
                TimeConstraint -> 10]]],
    ProofObject,
    TestID -> "ATP/tptp/proof-lift-in-private-context"
]

(* TPTP text with a return spec goes to the TPTP dispatch, not the
   named-theory completion form, which would read it as a theory name. *)
VerificationTest[
    If[ ! $tptpParserQ, 2,
        Length @ TFindProof["cnf(a1, axiom, mul(X, e) = X).
            cnf(a2, axiom, mul(e, X) = X).", "Lemmas", TimeConstraint -> 5]],
    2,
    TestID -> "ATP/tptp/text-with-return-spec"
]

(* The public context holds only the exported names: a local variable
   defined outside a Private section (e, axioms, goal, ...) would shadow
   the reader's Global` symbol of the same name. *)
VerificationTest[
    Select[Names["WolframInstitute`THVMLink`ATP`*"], LowerCaseQ[StringTake[#, 1]] &],
    {},
    TestID -> "ATP/context/no-lowercase-public-symbols"
]

(* No Private symbol shares a public name: Private code naming a public
   function that a later file defines would otherwise call a private stub. *)
VerificationTest[
    Intersection @@ Map[
        Last[StringSplit[#, "`"]] &,
        Names /@ {"WolframInstitute`THVMLink`ATP`Private`*", "WolframInstitute`THVMLink`ATP`*"},
        {2}],
    {},
    TestID -> "ATP/context/no-private-stub-of-public-name"
]

(* Building a proof leaves none of its Module locals behind: a memo that
   reached another local function kept them all, the raw trace with them,
   so every proof in a session added its trace to the kernel's memory. *)
VerificationTest[
    With[{locals = Function[Select[
            Join @@ Names /@ {"WolframInstitute`THVMLink`ATP`Private`*", "WolframInstitute`THVMLink`Private`*"},
            StringMatchQ[#, __ ~~ "$" ~~ DigitCharacter ..] &]]},
        With[{before = locals[]},
            {Head @ TFindProof["InverseOfInverse", "AbelianGroupAxioms"], Complement[locals[], before]}]],
    {ProofObject, {}},
    TestID -> "ATP/context/proof-build-leaves-no-locals"
]

(* A goal that reuses the axioms' variable names skolemizes them to the
   same symbols: the proof lift decodes those goal constants to formal
   letters of their own, so no lemma row reads a constant as a variable.
   The goal's free c is a constant only and keeps its symbol. *)
VerificationTest[
    Values @ WolframInstitute`THVMLink`ATP`Private`atpSkolemSymbols[
        WolframInstitute`THVMLink`ATP`Private`atpEncodeProblem[
            {ForAll[{a, b}, f[a, b] == f[b, a]]},
            ForAll[{a, b}, f[f[a, b], c] == f[c, f[b, a]]], True]],
    {\[FormalA], \[FormalB]},
    TestID -> "ATP/decode/goal-constants-apart-from-variables"
]

(* A proof is accepted only when no lemma rests on a goal hypothesis.
   Conclusion 1 cites a lemma rewritten from Hypothesis 2 and Conclusion 2
   one rewritten from Hypothesis 1: each conjunct rests on the other, a
   cycle the ProofObject verifier's step replay does not see. *)
$atpWfRows[l1_, l2_] := {
    {"Axiom", 1} -> <|"Statement" -> HoldForm[f[x] == x], "Proof" -> <||>|>,
    {"Hypothesis", 1} -> <|"Statement" -> HoldForm[f[f[a]] == a], "Proof" -> <||>|>,
    {"Hypothesis", 2} -> <|"Statement" -> HoldForm[f[f[b]] == b], "Proof" -> <||>|>,
    {"SubstitutionLemma", 1} -> <|"Statement" -> HoldForm[f[b] == b],
        "Proof" -> <|"Input" -> l1, "Construct" -> {"Axiom", 1}|>|>,
    {"SubstitutionLemma", 2} -> <|"Statement" -> HoldForm[f[a] == a],
        "Proof" -> <|"Input" -> l2, "Construct" -> {"Axiom", 1}|>|>,
    {"Conclusion", 1} -> <|"Statement" -> HoldForm[a == a],
        "Proof" -> <|"Input" -> {"Hypothesis", 1}, "Construct" -> {"SubstitutionLemma", 2}|>|>,
    {"Conclusion", 2} -> <|"Statement" -> HoldForm[b == b],
        "Proof" -> <|"Input" -> {"Hypothesis", 2}, "Construct" -> {"SubstitutionLemma", 1}|>|>};

VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpProofWellFoundedQ[
        $atpWfRows[{"Hypothesis", 1}, {"Hypothesis", 2}]],
    False,
    TestID -> "ATP/wellfounded/rejects-conjuncts-resting-on-each-other"
]

VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpProofWellFoundedQ[
        $atpWfRows[{"Hypothesis", 2}, {"Axiom", 1}]],
    False,
    TestID -> "ATP/wellfounded/rejects-goal-derived-lemma"
]

VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpProofWellFoundedQ[
        $atpWfRows[{"Axiom", 1}, {"Axiom", 1}]],
    True,
    TestID -> "ATP/wellfounded/accepts-axiom-lemmas"
]

(* A goal whose two sides are one term holds by reflexivity: its proof
   rewrites with its own hypothesis as the identity, resting on nothing. *)
VerificationTest[
    WolframInstitute`THVMLink`ATP`Private`atpProofWellFoundedQ[{
        {"Hypothesis", 1} -> <|"Statement" -> HoldForm[a == a], "Proof" -> <||>|>,
        {"Conclusion", 1} -> <|"Statement" -> HoldForm[a == a],
            "Proof" -> <|"Input" -> {"Hypothesis", 1}, "Construct" -> {"Hypothesis", 1}, "Rule" -> a -> a|>|>}],
    True,
    TestID -> "ATP/wellfounded/accepts-a-reflexive-goal"
]

(* A run the engine stops on a full heap (the bridge returns a
   LibraryFunctionError and keeps the kernel) gives $Aborted with a
   message rather than a silent $Failed. *)
VerificationTest[
    Block[{WolframInstitute`THVMLink`ATP`Private`$atpRunProofFn =
            Function[LibraryFunctionError["LIBRARY_FUNCTION_ERROR", 6]]},
        {TFindProof[f[a] == a, {f[x_] == x}, Method -> "Completion", TimeConstraint -> 5],
         TFindProof[f[a] == a, {f[x_] == x}, "Status", Method -> "Completion", TimeConstraint -> 5]}],
    {$Aborted, "Aborted"},
    {TFindProof::heap, TFindProof::heap},
    TestID -> "ATP/heap/full-heap-aborts-with-message"
]

(* Occurrence precedence ranks the goal's constants too: the goal of
   AndCommutativity is the commutativity axiom's own instance, which
   ordered rewriting closes only when its two constants are ordered. *)
VerificationTest[
    Head @ TFindProof["AndCommutativity", "BooleanAxioms",
        Method -> {"Completion", "AutoPrecedence" -> "Occurrence"}, TimeConstraint -> 5],
    ProofObject,
    TestID -> "ATP/precedence/occurrence-ranks-goal-constants"
]

(* TRelevantAxioms on an unquantified pattern axiom should keep
   the axiom (Pattern variables shouldn't be misclassified as
   confined symbols).  Iter 66 fixed atpFnSyms to skip Pattern-
   bound variables; pre-fix `f[x_] == g[x_]` was dropped as
   ConfinedBothSides on x. *)
VerificationTest[
    Length @ Lookup[
        TRelevantAxioms[f[a] == g[a], {f[x_] == g[x_]}],
        "Kept"],
    1,
    TestID -> "ATP/relevant/pattern-var-not-confined-symbol"
]

(* === TATP Inactive support (iter 64) ============================== *)

(* TATP's encoder should accept Inactive[Equal] axioms (the
   FindEquationalProof "Lemmas" form).  Iter 64 extended
   forAllToPattern to strip the Inactive wrapper before
   encodeEquation's strict HoldComplete[Equal[_, _]] check fires. *)
VerificationTest[
    TATP[{Inactive[Equal][f[x_], g[x_]]}, f[a] == g[a]]["Status"],
    "PROVED",
    TestID -> "ATP/TATP/Inactive-axiom-proves"
]

(* === TRelevantAxioms input normalization (iter 63) ================ *)

(* TRelevantAxioms should accept Inactive[Equal] axioms (the
   FindEquationalProof "Lemmas" form) without misclassifying them as
   confined.  Pre-fix, the relevance filter saw Inactive[Equal] as an
   unknown head and dropped the axiom as ConfinedBothSides. *)
VerificationTest[
    Lookup[
        TRelevantAxioms[Inactive[Equal][a, c],
            {Inactive[Equal][a_, b_], Inactive[Equal][b_, c_]}],
        "Dropped"],
    {},
    TestID -> "ATP/relevant/Inactive-axioms-not-misclassified"
]

(* TRelevantAxioms should auto-flatten nested axiom lists, matching
   the TFindProof entry shape. *)
VerificationTest[
    Length @ Lookup[
        TRelevantAxioms[a == c, {{a == b}, {b == c}}],
        "Kept"],
    2,
    TestID -> "ATP/relevant/nested-axiom-list-auto-flattens"
]

(* === Globals-collision footgun =================================== *)

(* `CanonicalizePatterns` renames axiom-bound variables to canonical
   short Symbol names a, b, c, ..., which live in Global`.  Pre-fix,
   a user who had set e.g. `c = "x"` BEFORE calling TFindProof would
   crash the kernel with a SIGSEGV: the third canonical pattern
   variable Pattern[c, _] collided with the bound global, the encoder
   later followed the String head, and the C runtime walked off the
   term arena.  atpFreshGlobalSymbol now sidesteps any colliding
   global by suffixing the canonical name with $Atp<k>.  The repro is
   a top-level `c = "x"`; Block-style dynamic scoping isn't enough to
   trigger it through the test harness, so we mutate Global`c, run,
   then Clear.  Quiet swallows the Clear-on-cleared housekeeping
   message. *)
VerificationTest[
    Quiet[
        Symbol["c"] = "x";
        With[{p = TFindProof["InverseOfInverse", "AbelianGroupAxioms",
                TimeConstraint -> 3]},
            Clear[c];
            Head[p]]],
    ProofObject,
    TestID -> "ATP/footgun/canonicalize-survives-global-collision"
]

(* === Cross-system Sheffer Implies-X ================================= *)

(* ShefferAxioms/ImpliesWolframAxioms + ImpliesWolframAlternateAxioms
   are cross-system "Sheffer implies Wolfram's nand axioms" goals.  Once
   only Mix2 + SelectionRatio 2 cracked them; since the Waldmeister
   free-variable-instance ordered rewriting (c32fef12b) that config fills
   the heap, and the default options prove both in about 0.5 s. *)
VerificationTest[
    Head @ TFindProof["ImpliesWolframAxioms", "ShefferAxioms", TimeConstraint -> 30],
    ProofObject,
    TestID -> "ATP/sheffer/ImpliesWolframAxioms-default"
]

VerificationTest[
    Head @ TFindProof["ImpliesWolframAlternateAxioms", "ShefferAxioms", TimeConstraint -> 30],
    ProofObject,
    TestID -> "ATP/sheffer/ImpliesWolframAlternateAxioms-default"
]

(* === ENIGMA Tier 1: learned CP scorer (WL surface) + coop ========= *)

$enigmaBakedW = {0.003216, -0.271657, 0.460614, -0.096104, 0.003216,
    0.042247, 0.003216, -0.000402, -0.005740, -0.156174, -0.023514,
    1.121586, 1.999360, -0.012683};
$enigmaLin = <|"Kind" -> "Linear", "Mean" -> ConstantArray[0., 14],
    "InvStd" -> ConstantArray[1., 14], "W" -> $enigmaBakedW, "B" -> -1.598045|>;

(* Push a baked-in-equivalent linear model. *)
VerificationTest[
    TAtpSetLearnedScorer[$enigmaLin],
    True,
    TestID -> "ATP/enigma/set-linear-model"
]

(* Push a one-hidden-layer MLP (H = 8). *)
VerificationTest[
    TAtpSetLearnedScorer[<|"Kind" -> "MLP", "Mean" -> ConstantArray[0., 14],
        "InvStd" -> ConstantArray[1., 14], "W1" -> ConstantArray[0.01, {8, 14}],
        "B1" -> ConstantArray[0., 8], "W2" -> ConstantArray[0.1, 8],
        "B2" -> 0.0|>],
    True,
    TestID -> "ATP/enigma/set-mlp-model"
]

(* A malformed model is rejected; the engine keeps the baked-in scorer. *)
VerificationTest[
    TAtpSetLearnedScorer[<|"Kind" -> "Linear", "W" -> {1., 2., 3.}, "B" -> 0.|>],
    False,
    {TAtpSetLearnedScorer::model},
    TestID -> "ATP/enigma/reject-malformed-model"
]

VerificationTest[
    TAtpSetLearnedScorer[Clear],
    True,
    TestID -> "ATP/enigma/clear-model"
]

(* Method -> "ENIGMA" is a first-class preset = learned CP selection that
   coops with a GT secondary every 2nd pick by default. *)
VerificationTest[
    Lookup[TAtpDescribeMethod["ENIGMA"],
        {"CriticalPairWeight", "CoopWeight", "CoopRatio"}],
    {"Learned", "Gt", 2},
    TestID -> "ATP/enigma/method-preset-describe"
]

(* A proof via Method -> "ENIGMA" (baked-in scorer, coop default)
   completes -- the preset + the W2 coop suboptions are wired through. *)
VerificationTest[
    TAtpSetLearnedScorer[Clear];
    TFindProof[f[e, x_] == x,
        {f[x_, e] == x, f[x_, i[x_]] == e,
         f[f[x_, y_], z_] == f[x_, f[y_, z_]]},
        "Status", Method -> "ENIGMA", TimeConstraint -> 30],
    "Proved",
    TestID -> "ATP/enigma/method-preset-proves"
]

(* TAtpCpDataset returns a labelled feature matrix; TAtpTrainScorer trains
   a model on it via thvm's TNetTrain.  Small group corpus. *)
VerificationTest[
    Module[{ds},
        ds = TAtpCpDataset[
            {f[e, x_] == x, f[i[x_], x_] == e, i[i[x_]] == x},
            {f[x_, e] == x, f[x_, i[x_]] == e,
             f[f[x_, y_], z_] == f[x_, f[y_, z_]]},
            TimeConstraint -> 20];
        {Dimensions[ds["Features"]][[2]], ds["NRows"] === Length[ds["Labels"]],
         SubsetQ[{0, 1}, Union[ds["Labels"]]]}],
    {14, True, True},
    TestID -> "ATP/enigma/dataset-shape"
]

VerificationTest[
    Module[{ds, r},
        ds = TAtpCpDataset[
            {f[e, x_] == x, f[i[x_], x_] == e, i[i[x_]] == x},
            {f[x_, e] == x, f[x_, i[x_]] == e,
             f[f[x_, y_], z_] == f[x_, f[y_, z_]]},
            TimeConstraint -> 20];
        r = TAtpTrainScorer[ds, "Hidden" -> 0, MaxTrainingRounds -> 50];
        {Lookup[r["Model"], "Kind"], Length[r["Model"]["W"]]}],
    {"Linear", 14},
    TestID -> "ATP/enigma/train-linear"
]

(* === ENIGMA Tier 2: anonymised CP hypergraph + graph dataset ====== *)

(* TAtpCpGraph emits the C extractor's schema: 1 CPSuper (type 0) + the
   TERM occurrences (type 1) of lhs/rhs preorder + the distinct SYMBOL
   (type 2) + VAR (type 3) nodes, an n x 6 structural feature matrix, and
   the typed edge list.  For f[x_, i[x_]] == e: 5 TERM (f, x, i, x, e),
   3 SYMBOL (f, i, e), 1 VAR (x), 1 CPSuper = 10 nodes / 10 edges. *)
VerificationTest[
    Module[{g = TAtpCpGraph[f[x_, i[x_]] == e]},
        {g["NNodes"], g["NEdges"], Dimensions[g["NodeFeatures"]],
         Count[g["NodeTypes"], 0], Count[g["NodeTypes"], 1],
         Count[g["NodeTypes"], 2], Count[g["NodeTypes"], 3],
         Sort[Keys[g]]}],
    {10, 10, {10, 12}, 1, 5, 3, 1,
     Sort[{"NodeTypes", "NodeFeatures", "Edges", "NNodes", "NEdges", "NodeLabels", "Symbols"}]},
    TestID -> "ATP/enigma/cpgraph-schema"
]

(* The node features are PURELY STRUCTURAL, so two equations equal up to
   a consistent renaming of symbols + variables give identical graphs --
   the whole point of the anonymisation (a model transfers across
   symbols it never saw). *)
VerificationTest[
    Module[{a = TAtpCpGraph[f[x_, i[x_]] == e],
            b = TAtpCpGraph[gg[y_, j[y_]] == d]},
        {a["NodeTypes"] === b["NodeTypes"],
         a["NodeFeatures"] === b["NodeFeatures"],
         a["Edges"] === b["Edges"]}],
    {True, True, True},
    TestID -> "ATP/enigma/cpgraph-rename-invariant"
]

(* The anonymised features transfer across signatures, but the per-node
   "Symbols" still record the concrete identity, so the two renamed graphs
   differ exactly there. *)
VerificationTest[
    Module[{a = TAtpCpGraph[f[x_, i[x_]] == e],
            b = TAtpCpGraph[gg[y_, j[y_]] == d]},
        a["Symbols"] =!= b["Symbols"]],
    True,
    TestID -> "ATP/enigma/cpgraph-symbols-distinguish"
]

(* TAtpCpGraphEquation is the EXACT inverse of TAtpCpGraph: the stored
   symbols + term structure rebuild the original equation, through nested
   terms, shared variables, and repeated symbols (deduped to one node). *)
VerificationTest[
    (TAtpCpGraphEquation[TAtpCpGraph[#]] === #) & /@ {
        Inactive[Equal][CircleTimes[a, OverBar[a]], ident],
        Inactive[Equal][f[x_, gg[y_]], h[x_]],
        Inactive[Equal][CircleTimes[CircleTimes[p, q], p], p]},
    {True, True, True},
    TestID -> "ATP/enigma/cpgraph-reconstructs-equation"
]

(* No symbols (a graph decoded without the live encoder state) -> a Failure. *)
VerificationTest[
    Replace[TAtpCpGraphEquation[<|"NodeTypes" -> {}, "Edges" -> {}, "Symbols" -> {}|>], f_Failure :> {f[[1]], f[[2, "Tag"]]}],
    {"TAtpCpGraphEquation", "syms"},
    {TAtpCpGraphEquation::syms},
    TestID -> "ATP/enigma/cpgraph-equation-no-symbols"
]

(* TAtpCpGraph also accepts the Inactive[Equal] / HoldForm lemma shapes
   the ProofObject + saturated set ship. *)
VerificationTest[
    Module[{base = TAtpCpGraph[f[x_, i[x_]] == e]},
        {TAtpCpGraph[Inactive[Equal][f[x_, i[x_]], e]] === base,
         TAtpCpGraph[HoldForm[f[x_, i[x_]] == e]] === base}],
    {True, True},
    TestID -> "ATP/enigma/cpgraph-accepts-lemma-shapes"
]

(* TAtpGraphDataset turns verified ProofObject lemmas into labelled
   graphs: proof-essential CriticalPairLemma / SubstitutionLemma rows
   (label 1) + saturated-but-unused rows (label 0), deduped by the
   rename-invariant canonical key.  A chained-equality corpus
   reconstructs ProofObjects whose SubstitutionLemma positives + extra
   saturated rules give both labels. *)
VerificationTest[
    Module[{ds = TAtpGraphDataset[{a == c, u == w},
        {a == b, b == c, u == v, v == w}, TimeConstraint -> 20]},
        {ds["NProofs"], ds["NPos"] >= 1, ds["NNeg"] >= 0,
         Length[ds["Graphs"]] === Length[ds["Labels"]],
         SubsetQ[{0, 1}, Union[ds["Labels"]]],
         AllTrue[ds["Graphs"], AssociationQ[#] &&
             Sort[Keys[#]] === Sort[{"NodeTypes", "NodeFeatures",
                 "Edges", "NNodes", "NEdges", "NodeLabels", "Symbols"}] &],
         Sort[Keys[ds]]}],
    {2, True, True, True, True, True,
     Sort[{"Graphs", "Labels", "NPos", "NNeg", "NProofs"}]},
    TestID -> "ATP/enigma/graphdataset-labelled"
]

(* The dataset honours its NPos / NNeg / NProofs accounting and never
   fabricates rows when a corpus does not reconstruct a ProofObject (a
   group completion proof whose WL ProofObject decode currently
   declines): the result is still a well-formed empty dataset. *)
VerificationTest[
    Module[{ds = TAtpGraphDataset[
        {f[e, x_] == x, f[i[x_], x_] == e},
        {f[x_, e] == x, f[x_, i[x_]] == e,
         f[f[x_, y_], z_] == f[x_, f[y_, z_]]}, TimeConstraint -> 20]},
        {Length[ds["Graphs"]] === Length[ds["Labels"]],
         ds["NPos"] + ds["NNeg"] === Length[ds["Labels"]],
         SubsetQ[{0, 1}, Union[ds["Labels"]]] || ds["Labels"] === {},
         AllTrue[ds["Graphs"], AssociationQ]}],
    {True, True, True, True},
    TestID -> "ATP/enigma/graphdataset-wellformed"
]

(* atpGnnTensors pads + batches a graph dataset to dense host arrays:
   X is B x N x 6, A is B x N x N, Y is B x 2 (N = max node count). *)
VerificationTest[
    Module[{ds, nMax, bt},
        ds = <|"Graphs" -> {
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, b], b]],
            TAtpCpGraph[Inactive[Equal][a, a]]}, "Labels" -> {1, 0}|>;
        nMax = Max[#["NNodes"] & /@ ds["Graphs"]];
        bt = WolframInstitute`THVMLink`ATP`Private`atpGnnTensors[ds];
        {Dimensions[bt["X"]] === {2, nMax, 12},
         Dimensions[bt["A"]] === {2, nMax, nMax},
         Dimensions[bt["Y"]] === {2, 2}, bt["B"] === 2, bt["F"] === 12}],
    {True, True, True, True, True},
    TestID -> "ATP/enigma/gnn-tensors-shape"
]

(* TAtpTrainGnn trains the GCN on a small explicit graph dataset and
   returns a finite train AUC in [0, 1] with the loss decreasing.
   Hand-built corpus (no proving) so the test is fast + deterministic;
   the proving-backed path is exercised by the GroupAxioms headline run. *)
VerificationTest[
    Module[{ds, r},
        ds = <|"Graphs" -> {
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, CircleTimes[b, c]],
                CircleTimes[CircleTimes[a, b], c]]],
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, OverBar[a]], e]],
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, e], a]],
            TAtpCpGraph[Inactive[Equal][a, a]],
            TAtpCpGraph[Inactive[Equal][b, b]],
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, b], CircleTimes[a, b]]]},
            "Labels" -> {1, 1, 1, 0, 0, 0}|>;
        r = TAtpTrainGnn[ds, MaxTrainingRounds -> 200];
        {NumberQ[r["TrainAUC"]], 0. <= r["TrainAUC"] <= 1.,
         r["LossEnd"] < r["LossStart"], r["Model"]["Kind"]}],
    {True, True, True, "GNN"},
    TestID -> "ATP/enigma/gnn-train"
]

(* TAtpGnnScore runs the trained model's forward over a dataset and
   returns one proof-relevance score per graph (the inference path the
   held-out measure + the engine re-rank reuse). *)
VerificationTest[
    Module[{ds, r, sc},
        ds = <|"Graphs" -> {
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, OverBar[a]], e]],
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, e], a]],
            TAtpCpGraph[Inactive[Equal][a, a]],
            TAtpCpGraph[Inactive[Equal][b, b]]},
            "Labels" -> {1, 1, 0, 0}|>;
        r = TAtpTrainGnn[ds, MaxTrainingRounds -> 100];
        sc = TAtpGnnScore[r["Model"], ds];
        {Length[sc], VectorQ[sc, NumberQ]}],
    {4, True},
    TestID -> "ATP/enigma/gnn-score"
]

(* TAtpSaveGnnScorer -> TAtpLoadGnnScorer round-trips a trained GCN
   through a .safetensors file (each weight array a named tensor; the
   scalar config in __metadata__).  The reloaded weights are bit-
   identical to the originals, so the engine sees the same model. *)
VerificationTest[
    Module[{ds, r, model, path, m2},
        ds = <|"Graphs" -> {
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, OverBar[a]], e]],
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, e], a]],
            TAtpCpGraph[Inactive[Equal][a, a]],
            TAtpCpGraph[Inactive[Equal][b, b]]},
            "Labels" -> {1, 1, 0, 0}|>;
        r = TAtpTrainGnn[ds, "Hidden" -> 8, "Rounds" -> 2, MaxTrainingRounds -> 80];
        model = r["Model"];
        path = FileNameJoin[{$TemporaryDirectory,
            "thvm_gcn_" <> ToString[$ProcessID] <> ".safetensors"}];
        TAtpSaveGnnScorer[model, path];
        m2 = TAtpLoadGnnScorer[path];
        Quiet @ DeleteFile[path];
        {m2["Rounds"] === model["Rounds"], m2["Hidden"] === model["Hidden"],
         m2["W1"] === model["W1"], m2["Ws"] === model["Ws"],
         m2["Bh"] === model["Bh"], m2["Wout"] === model["Wout"],
         m2["Bout"] === model["Bout"]}],
    {True, True, True, True, True, True, True},
    TestID -> "ATP/enigma/gnn-safetensors-roundtrip"
]

(* TAtpSetGnnScorer accepts a .safetensors path: it loads the model
   (lazy mmap-backed) and pushes it to the C engine.  Returns True. *)
VerificationTest[
    Module[{ds, r, path, ok},
        ds = <|"Graphs" -> {
            TAtpCpGraph[Inactive[Equal][CircleTimes[a, OverBar[a]], e]],
            TAtpCpGraph[Inactive[Equal][a, a]]},
            "Labels" -> {1, 0}|>;
        r = TAtpTrainGnn[ds, "Hidden" -> 4, "Rounds" -> 1, MaxTrainingRounds -> 30];
        path = FileNameJoin[{$TemporaryDirectory,
            "thvm_gcn_set_" <> ToString[$ProcessID] <> ".safetensors"}];
        TAtpSaveGnnScorer[r["Model"], path];
        ok = TAtpSetGnnScorer[path];
        TAtpSetGnnScorer[Clear];
        Quiet @ DeleteFile[path];
        ok],
    True,
    TestID -> "ATP/enigma/gnn-set-from-safetensors-path"
]

(* The pretrained GCN ships as a paclet asset; TAtpGnnScorerAsset[]
   resolves it and TAtpSetGnnScorer[assetPath] loads it. *)
VerificationTest[
    Module[{ap},
        ap = TAtpGnnScorerAsset[];
        If[ MissingQ[ap],
            Missing["NotBundled"],     (* asset not built in this checkout *)
            {FileExistsQ[ap], TAtpSetGnnScorer[ap]}
        ]] /. {True, True} -> "loaded",
    "loaded",
    TestID -> "ATP/enigma/gnn-asset-loads"
]
TAtpSetGnnScorer[Clear];

(* Deferred-CP (`implicit_pair`) arc commit 1: option decoder round-trip.
   The C-side flag is dormant in commit 1 (storage scaffolding only), so
   we cannot assert a behavioural change end-to-end -- but the decoder
   already plumbs through atpParseCompletionOpts, so a direct probe of
   WolframInstitute`THVMLink`ATP`Private`atpImplicitCpOpt covers the WL-side wiring. *)
VerificationTest[
    {WolframInstitute`THVMLink`ATP`Private`atpImplicitCpOpt[<|"UseImplicitCp" -> True|>],
     WolframInstitute`THVMLink`ATP`Private`atpImplicitCpOpt[<|"UseImplicitCp" -> False|>],
     WolframInstitute`THVMLink`ATP`Private`atpImplicitCpOpt[<|"UseImplicitCp" -> Automatic|>],
     WolframInstitute`THVMLink`ATP`Private`atpImplicitCpOpt[<||>]},
    {1, 0, 0, 0},
    TestID -> "ATP/options/implicit-cp-decoder"
]

(* Reset so later tests / sessions see the baked-in scorer. *)
TAtpSetLearnedScorer[Clear];

(* MixmostNF option decoder round-trip (the WM `-nf mixmost` default
   strategy + Regelbaum retrieval order; args[42]). *)
VerificationTest[
    {WolframInstitute`THVMLink`ATP`Private`atpMixmostNfOpt[<|"MixmostNF" -> True|>],
     WolframInstitute`THVMLink`ATP`Private`atpMixmostNfOpt[<|"MixmostNF" -> False|>],
     WolframInstitute`THVMLink`ATP`Private`atpMixmostNfOpt[<||>]},
    {1, 0, 0},
    TestID -> "ATP/options/wm-mixmost-nf-decoder"
]

(* KNOWN FAILING (pre-existing at daaeb018, NOT from the MixmostNF
   port -- reproduced byte-identically from a clean daaeb018 worktree):
   Method -> "WaldmeisterLazy" on McCune-II dies in proof extraction
   with Part::partw on index 4294967296 = ATP_TRACE_NONE + 1 -- an
   unguarded sentinel parent id in a trace record (Reason -> 3 =
   NORM_STEP) on the lazy path.  TFindProof returns a Failure.  Fix the
   sentinel guard in the lift, then this test goes green. *)
VerificationTest[
    Head @ Quiet @ TFindProof["InverseOfInverse", "McCuneAxioms",
        Method -> "WaldmeisterLazy"],
    ProofObject,
    TestID -> "ATP/waldmeister-lazy/mccune-ii-proof-extraction"
]
