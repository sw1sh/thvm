(* ::Package:: *)
(* ATP.wl - WL surface for the IC-native ATP saturation engine.

   Public surface
     TATP[axioms, conjecture, opts]
         Run the ATP saturator on a list of equational axioms + a
         single conjecture.  Returns an Association with
         Status / Steps / Rules / QueueSize.  With Witness opts,
         result also carries Witness / Witnesses bindings.

     TATP[File["path.pr"], opts]
         File-form: parse a Waldmeister .pr spec via wald_parse_file
         on the C side, run the saturator, return the same kind of
         Association (no witnesses).

     TFindProof[conjecture, axioms, opts]
     TFindProof["Theorem", "Theory", opts]
         Run thvm's C ATP completion engine on the conjecture +
         axioms and return a real WL ProofObject -- the same head
         FindEquationalProof returns, supporting the property
         interface (p["ProofDataset"], p["ProofGraph"],
         p["ProofFunction"], p["ProofLength"], ...).  The string
         form resolves theorem + theory names through
         AxiomaticTheory.  Returns a Failure when the conjecture is
         not proved.

         The legacy spelling TFindEquationalProof is kept as a
         back-compat alias (deprecated) and forwards every call
         to TFindProof.

   Options
     MaxSteps       (TATP)                  -> 64
     MaxSteps       (TFindProof)            -> Automatic (200000;
                     500000 under the "Waldmeister"* presets)
     Witness        (TATP)                  -> {}    list of x_
     AllWitnesses   (TATP)                  -> False
     MaxDepth       (TATP / AllWitnesses)   -> 8
     MaxWitnesses   (TATP / AllWitnesses)   -> 16 *)

(* WolframInstitute`THVMLink`ATP` is the single ATP entry context.  All public ATP /
   SMT symbols live here so user code can do `Get["WolframInstitute`THVMLink`ATP`"]`
   (or equivalently `<< WolframInstitute`THVMLink`ATP``) and call them by bare name.
   WolframInstitute`THVMLink` is on the context path so bare IC primitives (TDef /
   TRef / TLam / ...) owned by sibling Kernel files still resolve
   transparently.  Wolfram`Parser` (TPTPImport) loads on the first TPTP
   parse, through tptpImport: a plain TFindProof never needs it. *)

(* Implementation split across sibling files in this directory (Gotten
   after this one by the recursive Kernel loader, all sharing the
   WolframInstitute`THVMLink`ATP`Private` context):
     ATP_ProofGraph.wl   proof decoder + ProofDataset + critical-pair-lemma DAG
     ATP_Method.wl       TAtpSchedule / TAtpDescribeMethod + structure auto-tune
     ATP_Relevance.wl    TRelevantAxioms premise-selection filter *)
BeginPackage["WolframInstitute`THVMLink`ATP`", {"GeneralUtilities`", "WolframInstitute`THVMLink`"}];

SetUsage[TATP, "TATP[{lhs$1 == rhs$1, $$}, conjecture$] runs the IC-native ATP saturation on the given equational axioms and conjecture, returning an Association with Status, Steps, Rules, QueueSize.
TATP[File[path$]] parses a Waldmeister .pr file and runs the saturator directly.
Variables are written as x_ (Pattern[name, Blank[]]); with Witness options the result also carries Witness / Witnesses bindings.
Options: MaxSteps, Witness, AllWitnesses, MaxDepth, MaxWitnesses."];

SetUsage[TFindProof, "TFindProof[conjecture$, axioms$] runs thvm's C equational-completion engine and returns a WL ProofObject (same head FindEquationalProof returns, with the full property interface: p[\"ProofDataset\"], p[\"ProofGraph\"], p[\"ProofFunction\"], p[\"ProofLength\"], etc.).
TFindProof[\"Theorem\", \"Theory\"] resolves names through AxiomaticTheory; a multi-equation theorem (an n$-element list) is proved as one conjunction off a single saturation, returning ONE ProofObject with a {\"Hypothesis\", g$} / {\"Conclusion\", g$} row pair per conjunct (FindEquationalProof parity).
TFindProof[conjecture$, \"Theory\"] proves the conjecture (an equation, a list of equations, or an Association whose Values are taken) against the named theory's axioms.
TFindProof[axioms$] and TFindProof[\"Theory\"] saturate with no goal, returning a ProofObject whose Theorems is None; bound these with TimeConstraint since a non-terminating axiom set never saturates.
TFindProof[\"TPTP\" -> text$, spec$] runs thvm's clausal prover in the kernel on a TPTP problem given as text (typed tff or tcf, including arithmetic, or thf, fof or cnf): \"Status\" gives the SZS status word, \"UsedAxioms\" the names of the formulas the proof cites, in the order the problem writes them, \"TPTP\" the TSTP proof, and \"ProofSteps\" that proof as a list of steps <|\"Name\", \"Role\", \"Formula\", \"Inference\", \"Parents\", \"Bindings\", \"Certificate\"|>.
Argument order is conjecture-first (matching FindEquationalProof); TATP is the axioms-first surface. Equations may be written lhs$ == rhs$, a pre-oriented rewrite rule, or a two-way rule (plus their Inactive forms). A List conjecture is a multi-goal conjunction proved off ONE saturation: the result is one ProofObject whose Proof dataset carries one Hypothesis/Conclusion row pair per conjunct, a Failure unless every conjunct is proved; \"Status\" returns a single tag for the whole conjunction.
An optional last argument picks the return type from \"ProofObject\", \"Lemmas\", \"PreprocessedAxioms\", \"RelevantAxioms\", \"UsedAxioms\", \"RawTrace\", \"Statistics\", \"Status\", \"Path\", \"Counterexample\", \"TPTP\", \"ProofSteps\" (or a list of these, or All); default \"ProofObject\". A single string returns that value bare, a list an Association keyed by the requested names. Returns a Failure that says why when not proved. \"TPTP\" renders the proof as an SZS-wrapped TPTP CNFRefutation string, the CASC output format, for File / TPTP-string input.
\"UsedAxioms\" returns the axioms as given that the proof cites, in their given order.
\"Path\" returns the witnessing rewrite path of a proved goal: the list of terms from the conjecture's lhs to its rhs (the lhs-side goal chain forward, then the rhs-side chain reversed through the shared normal form; one path per conjunct for a multi-goal conjunction), or a Failure when no goal chain was recorded. TFindEquationalPath is the dedicated surface for this spec.
\"Counterexample\" returns a CounterexampleObject disproving the goal (a finite model in FindFiniteModels structure for a ground problem, the convergent rules plus separating normal forms otherwise), or a Failure when no countermodel is extractable. Method \"SMT\" decides a ground entailment by congruence closure and accepts a TPTP File or cnf/fof string.
Options: MaxSteps, TimeConstraint, Method, PortfolioFrontLoad. Method accepts Automatic (problem-aware structure detection that front-loads a tailored config then falls back to the fixed portfolio), \"Portfolio\", a named preset (\"Waldmeister\", \"VampireUEQ\", \"Twee\", \"EProver\", \"VampirePortfolio\", \"VampirePortfolioCompact\", \"ENIGMA\", \"SMT\"), or an explicit config association whose keys include \"CriticalPairWeight\", \"Ordering\", \"AutoPrecedence\", \"AxiomRelevance\", \"MaxWeight\", \"AutoMaxWeight\", \"SelectionRatio\", \"GoalInterleave\", \"GroundJoin\", \"Connectedness\", \"RHSInterreduce\", \"UnfailingCP\", \"CPSetInterreduce\", \"DemoteOnLhsSimplify\", \"OrphanMurder\", \"PopSubsume\", \"ESetSubsume\", \"QueueSubsume\", \"EmissionOrder\", \"IntakeOrder\", \"MixmostNF\", \"BackwardGroundJoin\", \"Einsstern\", \"NoOverlapBelowSkolem\", \"Reclassify\", \"ReversedCompletion\", \"SUEManagement\", \"CriticalGoalInterreduce\", \"CriticalGoalWeight\", \"BackwardGoalArgue\", \"CPSide\", \"FlatSubsume\", \"CommSubsume\", \"FormationFifo\", \"EsetDistdir\", \"TracePack\", \"Precedence\", \"SkolemHighest\", \"RecordNorm\", \"SimplerJoin\", \"EncompassDemod\", \"GoalNarrow\", \"CPSetIRBudget\", \"PopRulesOnly\", \"GjDeleteRule\", \"FullInterreduce\", \"FlattenGoal\". $AtpMethodPresets lists the named presets; TAtpSchedule and TAtpDescribeMethod expand a Method. See the ATP documentation for the full option surface."];

SetUsage[TFindEquationalProof, "TFindEquationalProof[$$] is a deprecated alias for TFindProof; every call forwards to TFindProof. New code should call TFindProof."];

SetUsage[CounterexampleObject, "CounterexampleObject[method$, proposition$, axioms$, data$] is the equational dual of ProofObject -- the disproof artifact TFindProof[conjecture$, axioms$, \"Counterexample\"] returns when the goal is refutable, mirroring the Wolfram Function Repository's FindEquationalCounterexample result.
It renders as a summary box and supports a property interface co[prop$]: \"Method\", \"Proposition\"/\"Goal\", \"Axioms\"/\"Hypotheses\", \"Setup\"/\"Model\" (the refuting model), \"Counterexample\"/\"Witness\" (the falsifying assignment), \"NormalForms\", \"Domain\", \"FalsificationFunction\" (a nullary function returning False in the model), \"VerificationFunction\" (returns True since the axioms hold), \"Data\", \"Properties\".
For a finite model (a ground congruence-closure quotient) \"Model\" follows the FindFiniteModels structure: a Cayley table per operator and an element per constant over {0, $$, k$-1}. For an infinite initial term algebra it carries the convergent rules, and \"NormalForms\" the two normal forms separating the goal's sides."];

SetUsage[TAtpCpDataset, "TAtpCpDataset[conjectures$, axioms$] proves each conjecture against the shared axioms with per-critical-pair feature recording on, labels the processed critical pairs by trace-DAG reachability from each proof (1 = proof-relevant, 0 = not), and returns the dataset keyed \"Features\" (an n$ by 14 matrix), \"Labels\" (a 0/1 vector), \"FeatureNames\", \"NRows\", \"NPositive\", \"NProofs\".
TAtpCpDataset[theory$] runs every AxiomaticTheory[theory$, \"NotableTheorems\"] against the theory's axioms. Only proved runs contribute rows.
This is the ENIGMA training-data foundation: feed \"Features\" / \"Labels\" to a classifier (e.g. TNetTrain) and push the result back with TAtpSetLearnedScorer.
Options: Method, TimeConstraint, MaxSteps."];

SetUsage[TAtpTrainScorer, "TAtpTrainScorer[dataset$] trains a critical-pair selection model on a TAtpCpDataset result (or any Association keyed \"Features\" and \"Labels\") with thvm's own TNetTrain and returns <|\"Model\", \"TrainAUC\", \"NRows\", \"NPositive\", \"Hidden\"|>. The \"Model\" is exactly the Association TAtpSetLearnedScorer consumes (Mean / InvStd standardization folded in). A two-class softmax network is trained and its head collapsed to the single proof-relevance logit the engine ranks by.
TAtpTrainScorer[theory$] and TAtpTrainScorer[conjectures$, axioms$] prep the dataset via TAtpCpDataset and train in one call (the dataset options route to the proof phase, the rest to training); the result also reports \"NProofs\".
Pair with TAtpSetLearnedScorer to close the ENIGMA loop (prove, dataset, train, push, reprove with Method \"ENIGMA\").
Options: \"Hidden\" (0 = linear/logistic, >0 = one-hidden-layer ReLU MLP, default 16, max 64), MaxTrainingRounds, \"LearningRate\", \"Method\" (the optimizer)."];

SetUsage[TAtpSetLearnedScorer, "TAtpSetLearnedScorer[model$] pushes a trained critical-pair selection model into the C ATP engine; proofs run with \"CriticalPairWeight\" set to \"Learned\" then use it instead of the baked-in logistic regression. Returns True on success, False on a malformed model.
TAtpSetLearnedScorer[Clear] (or None) drops the model and reverts to the baked-in scorer.
model$ is an Association keyed \"Kind\" (\"Linear\" or \"MLP\"), \"Mean\", \"InvStd\", and the weights (\"W\"/\"B\" for linear, \"W1\"/\"B1\"/\"W2\"/\"B2\" for a one-hidden-layer ReLU network, hidden width at most 64). Features are standardized by Mean and InvStd before the forward pass (default identity); the model outputs a raw logit, higher = selected sooner."];

SetUsage[TAtpCpGraph, "TAtpCpGraph[lhs$ == rhs$] encodes one equation or critical pair (also accepts Inactive[Equal][lhs$, rhs$] and a HoldForm of either) into the anonymised typed hypergraph the ENIGMA Tier 2 graph neural network message-passes over. Returns an Association keyed \"NodeTypes\", \"NodeFeatures\" (an NNodes by ATP_CPG_FEAT_DIM matrix, 12 columns in the phase-2 schema), \"Edges\" (a list of {src$, dst$, type$}), \"NNodes\", \"NEdges\", \"NodeLabels\", \"Symbols\".
Node 0 is the critical-pair super-node; the rest are term occurrences (preorder walk of lhs then rhs), symbol nodes (one per distinct operator/constant), and var nodes (one per distinct variable). Node types code 0 CPSuper, 1 Term, 2 Symbol, 3 Var; edge types code the term-to-symbol, term-to-child, and cp-to-side-root links.
The node-feature columns are purely structural (kind, arity, occurrence counts) and never encode the concrete label/id/value, so equations equal up to a consistent symbol/variable renaming produce bit-identical graphs. \"NodeLabels\" and \"Symbols\" keep the concrete per-node identity so TAtpCpGraphEquation reconstructs the original equation. lhs and rhs share one encoder state (a shared symbol or variable is a single deduped node).
This is the per-equation encoder TAtpGraphDataset emits; pair it with a GNN trained on the dataset."];

SetUsage[TAtpCpGraphEquation, "TAtpCpGraphEquation[graph$] reconstructs the original equation from a TAtpCpGraph result, returning Inactive[Equal][lhs$, rhs$]. It is the exact inverse of TAtpCpGraph, reading the per-node \"Symbols\" identities and the \"Edges\" term structure (each term node's head, ordered children, and the two side roots).
Returns a Failure if the graph carries no \"Symbols\" (e.g. a graph decoded without the live encoder state)."];

SetUsage[TAtpGraphDataset, "TAtpGraphDataset[conjectures$, axioms$] proves each conjecture against the shared axioms and turns the verified ProofObject's lemmas into a labelled graph dataset <|\"Graphs\", \"Labels\", \"NPos\", \"NNeg\", \"NProofs\"|>, where each graph is a TAtpCpGraph Association, label 1 marks a proof-essential lemma and 0 a saturated-but-unused rule.
TAtpGraphDataset[theory$] runs every AxiomaticTheory[theory$, \"NotableTheorems\"] against the theory's axioms.
TAtpGraphDataset[proofObject$] (or a list of them) yields the proof-essential positives only; TAtpGraphDataset[proofObject$, lemmas$] adds negatives from a supplied saturated set (TFindProof[$$, \"Lemmas\"]).
Positives are the CriticalPairLemma / SubstitutionLemma equations of the proof chain; negatives are the saturated rule set minus any rule structurally equal to a positive (a canonical-key match that anonymises variables and treats each equation as an unordered pair). Only proved runs contribute graphs.
Unlike TAtpCpDataset's per-critical-pair rows, this sources clean positives straight from the verified proof object; feed \"Graphs\" / \"Labels\" to a GNN.
Options: Method, TimeConstraint, MaxSteps."];

SetUsage[TAtpTrainGnn, "TAtpTrainGnn[dataset$] trains a graph convolutional network (GCN) on a TAtpGraphDataset (or any <|\"Graphs\", \"Labels\"|>) in thvm's own tensor stack and returns <|\"Model\", \"TrainAUC\", \"LossStart\", \"LossEnd\", \"NPos\", \"NNeg\"|>, where \"Model\" is the \"GNN\"-kind weight Association the scorers consume.
The forward batches every graph to a common padded node count, runs \"Rounds\" rounds of row-normalised-adjacency message passing, masked-mean-pools to a graph embedding, and reads out a two-class proof-relevance head trained with categorical cross-entropy and Adam. The reported \"TrainAUC\" is the Mann-Whitney rank AUC on the training graphs.
TAtpTrainGnn[theory$] and TAtpTrainGnn[conjectures$, axioms$] prep the dataset via TAtpGraphDataset and train in one call.
This is the Tier 2 deliverable, a symbol-independent network learning proof relevance from clause structure, complementing the Tier 1 hand-feature scorer.
Options: \"Hidden\", \"Rounds\", MaxTrainingRounds, \"LearningRate\"."];

SetUsage[TAtpGnnScore, "TAtpGnnScore[model$, dataset$] scores a graph dataset (TAtpGraphDataset output, or any <|\"Graphs\"|>) with a trained GNN model$ (the \"Model\" from TAtpTrainGnn), returning the per-graph proof-relevance score (the readout's logit_pos minus logit_neg) as a list, one entry per graph.
It runs the same forward as training with the model's weights held constant. The GCN is node-count agnostic, so a model trained on one corpus scores graphs of any size; this is what held-out evaluation and the engine's critical-pair re-rank use."];

SetUsage[TFindProofReranked, "TFindProofReranked[conjecture$, axioms$, model$] proves the conjecture while re-ranking the critical-pair queue with a trained GNN model$ (the \"Model\" from TAtpTrainGnn): it drives the C saturation in \"RerankPeriod\"-step chunks and, between chunks, pulls the live queued critical pairs, scores each with TAtpGnnScore, and pushes the priorities back into the engine's selection heap. Returns the status string (\"PROVED\", \"TIMEOUT\", \"QUEUE_EMPTY\", $$).
This is the ENIGMA inference loop driven from WL over the persistent-handle bridge; completeness is preserved (re-ranking only permutes selection order, the periodic FIFO pick still fires).
Options: \"RerankPeriod\", MaxSteps, \"CriticalPairWeight\", \"Ordering\", \"AutoPrecedence\", \"QueueCap\"."];

SetUsage[TAtpSetGnnScorer, "TAtpSetGnnScorer[model$] pushes a trained GCN model (the \"Model\" Association from TAtpTrainGnn) into the C ATP engine, so a persistent proof handle with a non-zero re-rank period (TFindProofGnnReranked) re-ranks the critical-pair queue by running the GCN forward on thvm's own tensor runtime in C, with no WL round-trip in the proof loop.
TAtpSetGnnScorer[path$] loads a pretrained GCN from a .safetensors file (TSafeTensorLoad, lazy mmap-backed) and pushes it.
TAtpSetGnnScorer[Clear] (or None) drops the model.
Returns True on success, False on a malformed model."];

SetUsage[TAtpSaveGnnScorer, "TAtpSaveGnnScorer[model$, path$] saves a trained GCN model (the \"Model\" Association from TAtpTrainGnn) to path$ as a .safetensors file (TSafeTensorSave): each weight array becomes one named tensor and the scalar config (Rounds / Hidden / NMax) rides in the file's __metadata__. TAtpSetGnnScorer[path$] reloads it. Returns path$.
This is how a pretrained GCN ships as a paclet asset."];

SetUsage[TAtpGnnScorerAsset, "TAtpGnnScorerAsset[] returns the bundled-asset path of the pretrained GCN scorer (wl/THVMLink/Assets/gcn_atp.safetensors); TAtpSetGnnScorer[TAtpGnnScorerAsset[]] loads it.
Returns Missing[\"NotBundled\"] if the asset file is absent."];

SetUsage[TAtpLoadGnnScorer, "TAtpLoadGnnScorer[path$] loads a GCN scorer .safetensors file (saved by TAtpSaveGnnScorer) and returns the \"Model\" Association (the W1 / Ws / Bh / Wout / Bout weights plus Rounds / Hidden / NMax).
TAtpSetGnnScorer[path$] is shorthand for TAtpSetGnnScorer[TAtpLoadGnnScorer[path$]]."];

SetUsage[TFindProofGnnReranked, "TFindProofGnnReranked[conjecture$, axioms$, model$] proves the conjecture with the trained GCN model$ (the \"Model\" from TAtpTrainGnn) guiding critical-pair selection entirely in C: it pushes the GCN weights into the engine (TAtpSetGnnScorer), then drives one saturation in which the engine re-ranks the live queue every \"RerankPeriod\" selections on thvm's own tensor runtime. Returns the status string (\"PROVED\", \"TIMEOUT\", \"QUEUE_EMPTY\", $$).
Unlike TFindProofReranked there is no WL round-trip in the proof loop, so it is far faster; completeness is preserved (re-ranking only permutes selection order, the periodic FIFO pick still fires).
Options: \"RerankPeriod\", MaxSteps, \"CriticalPairWeight\", \"Ordering\", \"AutoPrecedence\"."];

SetUsage[PortfolioFrontLoad, "PortfolioFrontLoad is an option for TFindProof that gives each of the first k$ entries of a Method schedule twice the equal share of the TimeConstraint."];

(* Forward-declare sibling-file public symbols (SMT.wl owns
   TSatEUF / TSmtDecide) so bare references inside this file's
   Begin[`Private`] resolve to the shared WolframInstitute`THVMLink`ATP`X symbol
   rather than creating a phantom WolframInstitute`THVMLink`ATP`Private`X.  The
   alphabetical autoload order means those symbols don't exist yet
   when this file is parsed; the bare mention here pre-creates them
   in the public context. *)
{TSatEUF, TSmtDecide};

(* SafeTensors.wl (a depth-4 sibling, loaded earlier) owns these; the
   bare mention keeps GCN save/load resolving to the public symbols. *)
{TSafeTensorSave, TSafeTensorLoad, TSafeTensorLoadMetadata, TTensorCreate};

(* (The IC primitives TDef / TRef / TLam / TCollapse / ... are owned by
   the depth-4 sibling Switch.wl, which already loaded before this
   depth-5 file -- bare references resolve via the context path
   WolframInstitute`THVMLink` pushed by the BeginPackage second arg.) *)

Begin["`Private`"];

(* The Failures the ATP functions return.  atpFailure issues the message: an error in the input or
   the environment.  atpOutcome only describes a result the run did not reach, such as no proof,
   which is no error, so it is quiet as the bare $Failed it replaces was. *)
SetAttributes[{atpFailure, atpOutcome}, HoldFirst];
atpFailure[args___] := WolframInstitute`THVMLink`Private`thvmFailure[args];
atpOutcome[mn : MessageName[sym_Symbol, tag_String], args___] :=
    Failure[SymbolName[sym], <|"MessageTemplate" :> mn, "MessageParameters" -> {args}, "Tag" -> tag|>];
(* The Failure for a named theorem or theory that AxiomaticTheory does not give. *)
atpTheoryFailure[theory_String] := atpFailure[TFindProof::notheory, theory];
atpTheoryFailure[theory_String, thm_String] :=
    If[ ListQ[Quiet @ AxiomaticTheory[theory]], atpFailure[TFindProof::nothm, thm, theory], atpTheoryFailure[theory]];

(* Run a shell command under a wall-clock limit of tc seconds.  perl ships with macOS and Linux,
   and an alarm set before exec survives it, so the prover itself gets SIGALRM at the limit (exit
   code 142) instead of running on as an orphan. *)
atpRunLimited[cmd_String, tc_] := atpRunLimited[{"sh", "-c", "exec " <> cmd}, tc, False]

atpRunLimited[argv : {__String}, tc_, merge_ : True] := Module[{secs, r, program},
    program = If[TrueQ[merge], "open STDERR, '>&', STDOUT or die $!; ", ""] <> "alarm shift; exec @ARGV";
    {secs, r} = AbsoluteTiming @ RunProcess[
        Join[{"perl", "-e", program, ToString[Max[1, Ceiling[tc]]]}, argv]];
    <|"Output" -> r["StandardOutput"], "Seconds" -> secs, "TimedOut" -> r["ExitCode"] === 142|>
]

TFindProof::processargs = "\"Arguments\" must be Automatic or a list of strings.";
atpProcessArgv[bin_String, file_String, defaults_List, arguments_] := Switch[arguments,
    Automatic, Join[{bin}, defaults, {file}],
    {___String}, Join[{bin}, arguments, {file}],
    _, atpFailure[TFindProof::processargs]
]

(* Suppress General::shdw during definition load.  The TFindProof
   dispatch defensively Block-localizes Global`a..z + xN names
   (see [[project_atp_tfindproof_iter_leak]]) and some of those
   names (i, s, t, e) overlap private context symbols inside this
   package -- the shdw message is benign (the Block fires at runtime
   under the package context, not load) but the warning is noisy.
   Restored at End[] below so the user's own shdw conditions still
   surface. *)
Off[General::shdw];

(* Default-on the C-engine fast paths.  Without these, Sheffer / nand
   theorems like WolframAxioms / AndAssociativity time out at 60s
   even with KBO + Gt + RecordNorm -> False; with them, the same
   config matches Waldmeister's ~14s wall (C-bench measured 14.7s,
   paclet ~25s end-to-end).  Each is byte-identical to the default
   path on simpler problems within measurement noise.  Set BEFORE
   any TFindProof call so the AtpState picks them up at init.

   THVM_ATP_FLATTERM    fast indexed/flatterm mixed-normalize loop
   THVM_ATP_KBO_FLAT    cache-dense pre-order KBO compare
   THVM_ATP_CP_INDEX    CP-generation overlap-partner unification index

   THVM_ATP_WMFPA is not among them: it now arms the opt-in flat mirror
   of the Waldmeister preset's push normalize, which gives the same
   proof in 1.8 times the time (OrAssociativity of "WolframAxioms").

   Users can disable any of them by SetEnvironment["..." -> "0"]
   before the call - the engine reads at AtpState init. *)
Scan[
    With[{ev = #},
        If[ Environment[ev] === $Failed || Environment[ev] === None,
            SetEnvironment[ev -> "1"]]] &,
    {"THVM_ATP_FLATTERM", "THVM_ATP_KBO_FLAT", "THVM_ATP_CP_INDEX"}];

(* Default the proof-trace cap high enough that real completions (e.g.
   MeredithAxioms OrAssociativity, ~hundreds of thousands of trace entries
   with the NORM_STEP chain recorded) do not overflow the buffer.  A CP formed
   past t_max gets trace = ATP_TRACE_NONE, which orphans its NORM_STEP chain
   (parent = none) and makes the proof-object reconstruction in ATP_ProofGraph
   fail with a Part 2^32 error.  The buffer grows on demand (atp_trace_ensure),
   so a high cap costs no memory until it is actually reached.  The cap is
   memoized at the engine's first proof call, so set it before then; users can
   still override THVM_ATP_TRACE_MAX. *)
If[ Environment["THVM_ATP_TRACE_MAX"] === $Failed || Environment["THVM_ATP_TRACE_MAX"] === None,
    SetEnvironment["THVM_ATP_TRACE_MAX" -> "33554432"]];

(* The trace entries past the search-visible bound (ATP_MAX_TRACE) hold only numbers, so they
   go to the heap's permanent tail, which the collector never scans; without one they stay on
   the collected heap, where a deep run's trace is almost the whole live set and every
   collection copies it (ImpliesShefferAxioms of "WolframAxioms": 101M of 101M live cells at
   1.5M steps, then a collection every few steps).  536870912 cells is 4 GiB of address space,
   touched only as entries arrive (about 9 cells each, so room for the 2^25-entry trace cap
   above); it is read when the heap is first mapped, so set it here. *)
If[ Environment["THVM_HEAP_PERM_CELLS"] === $Failed || Environment["THVM_HEAP_PERM_CELLS"] === None,
    SetEnvironment["THVM_HEAP_PERM_CELLS" -> "536870912"]];

(* `load` is the LibraryFunctionLoad helper defined in
   WolframInstitute`THVMLink`Private` by THVMLink.wl; alias it here so bare `load[...]`
   in $atpRunProofFn / $atpRunExistFn / ... resolves to the same
   helper (WolframInstitute`THVMLink`ATP`Private is a separate context). *)
load = WolframInstitute`THVMLink`Private`load;
(* Same aliasing for ensureInit: atpEncodeProblem / TAtpBench call it
   before their first heap-touching library call.  Without the alias the
   bare name would be a fresh (undefined) WolframInstitute`THVMLink`ATP`Private`
   symbol and the call a silent no-op -- masked historically by an eager
   load-time init in Pool.wl; with lazy init it must actually fire. *)
ensureInit = WolframInstitute`THVMLink`Private`ensureInit;

(* Diagnostic: when True, every Throw[$Failed] inside the ProofObject
   dataset assembly (buildCplDataset / buildCEngineChain / cplOrient)
   logs a tag to stderr first.  Off by default; flip from a probe to
   pinpoint which assembly invariant fails on a given trace. *)
$AtpDebugDataset = False;
atpDbgFail[tag_] := If[ TrueQ[$AtpDebugDataset] ||
        Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed,
    WriteString["stderr", "atp-fail @ ", tag, "\n"]];

(* When True (default), resolveTrace emits a SubstitutionLemma per
   TRACE_NORM_STEP -- linear chain extraction.  When False,
   NORM_STEP entries are transparent (pass through their parent's
   resolved info), so resolveTrace's ORIENT/SIMPLIFY branch reaches
   the CP directly and the older emitNorm BFS bridges the chain.
   TFindProof flips this for a fallback retry when chain
   extraction produces a Statement the verifier rejects (e.g. the
   Boolean XOR Orderless interaction on DeMorgan). *)
$AtpUseChain = True;

(* === LibraryLink loaders =========================================== *)

(* ATP runner.  Takes a packed Int64 NumericArray
     [n_goals, n_axioms, lhs_0, rhs_0, ...,
      goal_lhs_0, goal_rhs_0, ..., flag_0, ...]
   (the atpEncodeProblem wire layout) plus max_steps and max_label.
   Returns a 4-element Int64 NumericArray
   [status, n_rules, n_trace, n_cps]. *)
$atpRunFn := $atpRunFn = load[
    "thvm_wl_atp_run",
    {{"NumericArray", "Shared"}, Integer, Integer},
    "NumericArray"
]

(* Waldmeister loader canonicalization (SpezNormierung): takes the
   packed problem wire, returns Int64 NumericArray
   [n_ax, order_0.., swap_0..] -- the canonical intake permutation
   (0-based input indices in canonical rank order) and per-axiom LR
   swap flags.  The Waldmeister preset applies it BEFORE encoding so
   axiom numbering / sides in the ProofObject match FEQ / the external
   wmcli protocol (see thvm_wl_atp_wm_intake_order in thvmlink_atp.c). *)
$atpWmIntakeOrderFn := $atpWmIntakeOrderFn = load[
    "thvm_wl_atp_wm_intake_order",
    {{"NumericArray", "Shared"}},
    "NumericArray"
]

(* Proof runner: $atpRunFn + proof extraction.  Returns one
   self-describing Int64 NumericArray -- a 5-int header
   [status, n_rules, n_trace, n_cps, n_steps] followed by the
   rules / r_trace / trace / steps blocks (see thvmlink_atp.c). *)
$atpRunProofFn := $atpRunProofFn = load[
    "thvm_wl_atp_run_proof",
    {{"NumericArray", "Shared"}, Integer, Integer, Real,
     Integer, Integer, Integer, Integer, Integer, Integer, Integer, Integer,
     Integer, Integer, Integer, Integer, Integer, {Integer, 1},
     Integer, Integer, Integer, Integer, Integer, Integer, {Integer, 1},
     Integer, Integer, Integer, Integer, Integer, Integer, Integer,
     (* args[32] = use_fvi: Waldmeister RechtsUnfreiErzeugen (FVI) toggle *)
     Integer,
     (* args[33] = use_implicit_cp: deferred-CP arc commit 1 toggle (dormant) *)
     Integer,
     (* args[34] = use_wm_demote: Waldmeister IR-victim demotion
        (KPV_IROpferBehandeln; Method "DemoteOnLhsSimplify") *)
     Integer,
     (* args[35] = orphan layout: Waldmeister -ocrit lazy at-pop orphan
        murder ON + eager interreduce sweep OFF (Method "OrphanMurder") *)
     Integer,
     (* args[36] = pop-time E-subsumption drop: Waldmeister -ks "s"
        stage (Method "PopSubsume") *)
     Integer,
     (* args[37] = E-set subsumption destroy on new-equation entry:
        Waldmeister GMSubsummierenMitGleichung (Method "ESetSubsume") *)
     Integer,
     (* args[38] = backward ground-joinability sterilization: Waldmeister
        -gj RueckwaertsGrundzusammenfuehrbarkeit (Method
        "BackwardGroundJoin"; OFF by default = the WM -gj default) *)
     Integer,
     (* args[39] = push-time queue-vs-queue subsumption gate (Method
        "QueueSubsume"; thvm-native, no WM counterpart -- ON by
        default, OFF in the "Waldmeister"* presets) *)
     Integer,
     (* args[40] = Waldmeister CP-emission ORDER (Method
        "EmissionOrder"; sorts each new fact's CP batch into WM's
        emission order so equal-weight CPs receive their FIFO ages in
        WM's order -- OFF by default, ON in the "Waldmeister"* presets) *)
     Integer,
     (* args[41] = Waldmeister loader-level axiom INTAKE (Method
        "IntakeOrder"; SpezNormierung canonical sort of the initial
        axiom set + the initial=ultimate MIN_INT/FIFO stamp so axioms
        pop first in sorted order -- OFF by default, ON in the
        "Waldmeister"* presets) *)
     Integer,
     (* args[42] = Waldmeister normal-form STRATEGY (Method
        "MixmostNF"; the -nf mixmost default = local fixpoint at the
        reduced position + ancestor ascent, plus the Regelbaum
        within-position retrieval order -- OFF by default, ON in the
        "Waldmeister"* presets) *)
     Integer,
     (* args[43] = Waldmeister -einsstern CP filter (Method "Einsstern";
        EinsSternUeberlappung, INF/Unifikation1.c:1039-1055 -- keep only
        CPs whose overlap position is on the "1*" leftmost-argument
        spine.  OFF by default = WM's -einsstern default; live CP-gen
        gate, NOT in the "Waldmeister"* presets) *)
     Integer,
     (* args[44] = Waldmeister -nusfu CP filter (Method
        "NoOverlapBelowSkolem"; NusfUeberlappung, Unifikation1.c:
        1082-1090 -- skip overlap positions inside a skolem-function
        subterm.  OFF by default; inert on ground goals, no skolem
        symbols) *)
     Integer,
     (* args[45] = Waldmeister -reclas CP reweight during the CP-set IR
        sweep (Method "Reclassify"; C_ReClassify,
        CLAS/NewClassification.c:398-430).  OFF by default; inert unless
        CPSetInterreduce is enabled, distinct from DemoteOnLhsSimplify) *)
     Integer,
     (* args[46] = Waldmeister -kern head-stand / reversed completion
        (Method "ReversedCompletion"; KernUeberlappung,
        Unifikation1.c:1243-1268).  OFF by default; vacuous on the
        ground-goal surface, the combinator/existential lane) *)
     Integer,
     (* args[47] = Waldmeister -sue SUE-management statistics module
        selector (Method "SUEManagement"; RUN/Parameter.c:138-145).  OFF
        by default; pure statistics selector, no trajectory effect) *)
     Integer,
     (* args[48] = Waldmeister -cg CG-set interreduction (Method
        "CriticalGoalInterreduce"; KPV_CGMengeInterreduzieren,
        KPVerwaltung.c:835-849).  OFF by default; inert on ground goals,
        CG heap empty) *)
     Integer,
     (* args[49] = Waldmeister -cgclas CG classification (Method
        "CriticalGoalWeight").  OFF by default; inert on ground goals) *)
     Integer,
     (* args[50] = Waldmeister -back backward-argue critical goals
        (Method "BackwardGoalArgue"; RueckwartigeUeberlappung,
        Unifikation1.c:1313).  OFF by default; existential / CG-
        paramodulation lane, inert on universal/ground goals) *)
     Integer,
     (* args[51] = Waldmeister CP-formation side geometry swap (Method
        "CPSide"; store each derived unorientable equation with WM's
        KPLinks=sigma(r_Vater) as the stored LHS, Unifikation1.c:916-917).
        OFF by default; advances the Sheffer OrAssociativity prefix but
        forks one combinator FIFO-age cascade, so off in the presets) *)
     Integer,
     (* args[52] = Waldmeister flatterm-faithful eset-subsume matcher
        (Method "FlatSubsume"; MO_TermpaarSubsummiertZweites over-eager
        counter-cross removal of axiom2 on commutativity-add).  OFF by
        default; standalone regresses soa firstdiv 19->16 via broader
        orphan-murder than WM's KPV_KillParent *)
     Integer,
     (* args[53] = Waldmeister commutativity-aware E-set subsumption
        widening (Method "CommSubsume").  DIAGNOSTIC, OFF by default:
        drops the soa slot15 equation but forks firstdiv 125->99 and
        explodes commutative-ring baselines via remove-and-rederive thrash *)
     Integer,
     (* args[54] = Waldmeister CP-formation FIFO lineage (Method
        "FormationFifo"; the faithful-stack master knob.  CP formation
        emits natively in WM's U1 order -- the single-walk former -- so
        this arms only the shared WM order refinements outside
        formation: the IR-victim drain-order keys and the
        distinguished-direction E-set subsumption).  OFF by default *)
     Integer,
     (* args[55] = Waldmeister distinguished-direction E-set subsumption
        (Method "EsetDistdir"; test each old equation only in its stored
        orientation, Interreduktion.c:261; auto-on under FormationFifo).
        TRI-STATE: -1 = Automatic, 0 = off, 1 = on *)
     Integer,
     (* args[56] = off-heap packed proof trace (Method "TracePack"; the
        on-heap trace is ~99.9% of the GC live set on a deep completion,
        see atpTracePackOpt -- trajectory byte-identical, ON in the
        "Waldmeister"* presets).  TRI-STATE: -1 = Automatic (engine
        default: on-heap, or THVM_ATP_TRACE_PACK=1 env), 0 = off,
        1 = on *)
     Integer,
     (* args[57] = force-orient combinator definitions (Method
        "ForceCombinatorOrient"; orient a KBO-unorientable, var-safe,
        terminating combinator def S x y z = (xz)(yz) as a directed rule so
        goal normalization applies it unconditionally, as WM -auto's
        orient(7,x) does.  The redex is detected on EITHER side (the WL wire
        stores it RHS-first vs the .pr's LHS-first), closing the BCKWToSKI
        combinator -auto byte-parity gap.  Criterion excludes symmetric/nand
        axioms + Y fixpoints, so non-combinator theorems are byte-identical.
        -1 = off (default), 0 = off, 1 = on.  ON in the "Waldmeister"*
        presets) *)
          Integer,
     (* args[58..64] = CLI-parity engine knobs (the FindProof KNOBS[]
        rows that were env-only).  Each is TRI-STATE: -1 = Automatic
        (leave thvm_atp_init's default, which already honors the
        matching THVM_ATP_* env), 0 = force off, positive = force on.
        args[58] = Twee simplerThan-gated CP join (Method "SimplerJoin";
        1 = generation + selection, 2 = selection-only) *)
     Integer,
     (* args[59] = Twee reducesSkolem encompassment demodulation
        (Method "EncompassDemod") *)
     Integer,
     (* args[60] = ground-CC + goal-cone e-match endgame (Method
        "GoalNarrow"; src/atp/goal_narrow.c) *)
     Integer,
     (* args[61] = Twee renormalise task budget %, swaps the CP-set IR
        sweep's rule-count period for the time-budget discipline
        (Method "CPSetIRBudget"; pair with "CPSetInterreduce" -> True) *)
     Integer,
     (* args[62] = Twee pop-join base discipline: pop-time normalize is
        oriented-rules-only, no ungated doE (Method "PopRulesOnly") *)
     Integer,
     (* args[63] = Twee interreduce1 rule-delete port (Method
        "GjDeleteRule") *)
     Integer,
     (* args[64] = Twee full-R interreduction port (Method
        "FullInterreduce") *)
     Integer,
     (* args[65] = "FlattenGoal" fresh-constant labels (inner-first
        collection order) for the minimal precedence band -- the WL
        problem transform (atpFlattenGoalTransform) appends the
        definitional axioms and cEngineProof resolves the fresh names
        to labels here; empty = inert *)
     {Integer, 1}},
    "NumericArray"
]

(* Existential runner: $atpRunFn + a witness-id MTensor; output
   gains n_witness trailing Term values. *)
$atpRunExistFn := $atpRunExistFn = load[
    "thvm_wl_atp_run_existential",
    {{"NumericArray", "Shared"}, Integer, Integer, {Integer, 1}},
    "NumericArray"
]

(* Multi-witness: saturate first, then thvm_atp_narrow_all.  Output
   layout:
     [status, n_rules, n_trace, n_cps, n_found,
      w_0_id_0, ..., w_(max_witnesses-1)_id_(n_witness-1)].
   Length = 5 + max_witnesses * n_witness. *)
$atpRunAllFn := $atpRunAllFn = load[
    "thvm_wl_atp_run_all_witnesses",
    {{"NumericArray", "Shared"}, Integer, Integer, {Integer, 1},
     Integer, Integer},
    "NumericArray"
]

(* File-driven runner: parses a Waldmeister .pr spec via
   wald_parse_file and runs the saturator. *)
$atpRunFileFn := $atpRunFileFn = load[
    "thvm_wl_atp_run_file",
    {"UTF8String", Integer},
    "NumericArray"
]

(* ENIGMA Tier 1: push a trained CP-selection model into the engine.
   Takes a flat Real parameter vector (kind, hidden, mean[14],
   inv_std[14], then LINEAR or MLP weights -- see TAtpSetLearnedScorer);
   an EMPTY list clears the model and reverts to the baked-in logistic
   regression.  Returns 1 on success, 0 on a malformed blob. *)
$atpSetLearnedScorerFn := $atpSetLearnedScorerFn = load[
    "thvm_wl_atp_set_learned_scorer",
    {{Real, 1}},
    Integer
]

(* ENIGMA Tier 2: anonymised CP hypergraph for a single equation.  Takes
   the two Term integer values (lhs, rhs); returns one self-describing
   Real (f64) NumericArray -- a 4-real header [ok, n_nodes, n_edges,
   feat_dim] followed by node_type[n_nodes], node_feat[n_nodes*feat_dim]
   (row-major), edge_src[n_edges], edge_dst[n_edges], edge_type[n_edges]
   (see thvm_wl_atp_cp_graph in thvmlink_atp.c). *)
$atpCpGraphFn := $atpCpGraphFn = load[
    "thvm_wl_atp_cp_graph",
    {Integer, Integer},
    "NumericArray"
]

(* ENIGMA Tier 2: persistent step-wise proof handle (GNN re-rank).
   _init returns an AtpState handle (an Integer); _step runs k steps and
   returns the AtpStatus code (0 = RUNNING); _queued packs the live CPs
   as [count, lhs, rhs, seq, ...]; _setpri pushes WL-computed priorities
   by seq; _free releases the handle. *)
$atpProofInitFn := $atpProofInitFn = load[
    "thvm_wl_atp_proof_init",
    {{"NumericArray", "Shared"}, Integer, Integer, Integer, Integer, Integer},
    Integer]
$atpProofStepFn := $atpProofStepFn = load[
    "thvm_wl_atp_proof_step", {Integer, Integer}, Integer]
$atpProofQueuedFn := $atpProofQueuedFn = load[
    "thvm_wl_atp_proof_queued", {Integer, Integer}, "NumericArray"]
$atpProofSetPriFn := $atpProofSetPriFn = load[
    "thvm_wl_atp_proof_setpri", {Integer, {Integer, 1}, {Integer, 1}}, Integer]
$atpProofFreeFn := $atpProofFreeFn = load[
    "thvm_wl_atp_proof_free", {Integer}, Integer]

(* ENIGMA Tier 2 (in-engine GCN): push the trained GCN weights into the
   C engine as a flat Real blob (thvm_atp_set_gnn_scorer layout: [R, H],
   then per-round W1/Ws/Bh, then Wout/Bout); an EMPTY list clears it.
   _set_gnn_period sets the re-rank period on a persistent proof handle,
   so thvm_atp_step itself re-ranks the queue every N selections by
   running the GCN forward on thvm's OWN tensor runtime -- no WL in the
   per-step loop. *)
$atpSetGnnScorerFn := $atpSetGnnScorerFn = load[
    "thvm_wl_atp_set_gnn_scorer", {{Real, 1}}, Integer]
$atpProofSetGnnPeriodFn := $atpProofSetGnnPeriodFn = load[
    "thvm_wl_atp_proof_set_gnn_period", {Integer, Integer}, Integer]

(* Flatten a model Association into the C parameter blob
   (thvm_atp_set_learned_scorer layout): {kind, hidden, mean[14],
   inv_std[14], <weights>}.  Clear / None / {} -> {} (clears the
   model).  $AtpFeatureDim mirrors the C ATP_CP_FEATURE_DIM. *)
$AtpFeatureDim = 14;

serializeLearnedModel[Clear | None | {}] := {}
serializeLearnedModel[m_Association] := Block[{
    kind = Lookup[m, "Kind", "Linear"],
    mean = N[Lookup[m, "Mean", ConstantArray[0., $AtpFeatureDim]]],
    invStd = N[Lookup[m, "InvStd", ConstantArray[1., $AtpFeatureDim]]],
    w1, h
},
    If[ MemberQ[{"Linear", "Logistic"}, kind],
        Join[{1., 0.}, mean, invStd, N[m["W"]], {N[m["B"]]}],
        (* MLP: W1 is an H x 14 matrix, flattened row-major (one row per
           hidden unit, matching the C forward's per-unit weight row). *)
        w1 = N[m["W1"]];
        h = Length[w1];
        Join[{2., N[h]}, mean, invStd,
             Flatten[w1], N[m["B1"]], N[m["W2"]], {N[m["B2"]]}]
    ]
]

TAtpSetLearnedScorer::model = "A learned scorer is a \"Linear\" or \"Logistic\" model with a `1`-element \"W\" and a number \"B\", or an \"MLP\" model with \"W1\" (h by `1`), \"B1\" and \"W2\" (h each) and a number \"B2\"; optional \"Mean\" and \"InvStd\" have `1` elements.";
numVecQ[v_, n_] := VectorQ[v, NumericQ] && Length[v] === n
learnedModelOkQ[m_Association] := With[{kind = Lookup[m, "Kind", "Linear"], d = $AtpFeatureDim},
    numVecQ[Lookup[m, "Mean", ConstantArray[0, d]], d] && numVecQ[Lookup[m, "InvStd", ConstantArray[1, d]], d] &&
    If[ MemberQ[{"Linear", "Logistic"}, kind],
        numVecQ[Lookup[m, "W", None], d] && NumericQ[Lookup[m, "B", None]],
        MatrixQ[Lookup[m, "W1", None], NumericQ] && Last[Dimensions[m["W1"]]] === d &&
            With[{h = Length[m["W1"]]},
                numVecQ[Lookup[m, "B1", None], h] && numVecQ[Lookup[m, "W2", None], h] && NumericQ[Lookup[m, "B2", None]]]]
]
TAtpSetLearnedScorer[model_Association] /; ! learnedModelOkQ[model] := (Message[TAtpSetLearnedScorer::model, $AtpFeatureDim]; False)
TAtpSetLearnedScorer[model : (_Association | Clear | None | {})] := $atpSetLearnedScorerFn[
    N[serializeLearnedModel[model]]] === 1

(* Flatten a trained GCN model (the "Model" from TAtpTrainGnn) into the C
   parameter blob (thvm_atp_set_gnn_scorer layout): {R, H}, then per round
   r the row-major W1[r] ({in_r, H}), Ws[r] ({in_r, H}), Bh[r] ({H}), then
   Wout ({H, 2}) and Bout ({2}).  in_r is the GCN feature dim
   (ATP_CPG_FEAT_DIM, 12 in the phase-2 schema) on round 0 and H thereafter -- TAtpTrainGnn builds W1/Ws as {in_r, H} TGlorot
   matrices, so Flatten gives the row-major order the C side reads.  Clear
   / None / {} -> {} (clears the model). *)
serializeGnnModel[Clear | None | {}] := {}
serializeGnnModel[m_Association] := Block[{rR = Lookup[m, "Rounds", Length[m["W1"]]], hH = Lookup[m, "Hidden", Length[m["Bh"][[1]]]]},
    Join[
        {N[rR], N[hH]},
        Flatten @ Table[
            Join[Flatten[N[m["W1"][[r]]]], Flatten[N[m["Ws"][[r]]]],
                 N[m["Bh"][[r]]]],
            {r, rR}],
        Flatten[N[m["Wout"]]], N[m["Bout"]]
    ]
]

TAtpSetGnnScorer::rejected = "The engine rejected the GCN: its layer shapes (first layer `1`) do not match the engine's clause-graph features. Train it again with TAtpTrainGnn.";
TAtpSetGnnScorer::model = "A GCN model has \"W1\", \"Ws\" and \"Bh\" (one matrix, matrix and vector per round), a matrix \"Wout\" and a vector \"Bout\", as TAtpTrainGnn gives.";
gnnModelOkQ[m_Association] := AllTrue[{"W1", "Ws", "Bh", "Wout", "Bout"}, KeyExistsQ[m, #] &] &&
    ListQ[m["W1"]] && Length[m["W1"]] >= 1 && Length[m["W1"]] === Length[m["Ws"]] === Length[m["Bh"]] &&
    AllTrue[Join[m["W1"], m["Ws"]], MatrixQ[#, NumericQ] &] && AllTrue[m["Bh"], VectorQ[#, NumericQ] &] &&
    MatrixQ[m["Wout"], NumericQ] && VectorQ[m["Bout"], NumericQ]
TAtpSetGnnScorer[model_Association] /; ! gnnModelOkQ[model] := (Message[TAtpSetGnnScorer::model]; False)
TAtpSetGnnScorer[model_Association] := If[ $atpSetGnnScorerFn[N[serializeGnnModel[model]]] === 1,
    True,
    Message[TAtpSetGnnScorer::rejected, Quiet @ Dimensions[First[Lookup[model, "W1", {{}}]]]]; False]
TAtpSetGnnScorer[Clear | None | {}] := $atpSetGnnScorerFn[{}] === 1

(* Path overload: load a pretrained GCN from a .safetensors file (lazy,
   mmap-backed via TSafeTensorLoad), rebuild the "Model" Association, and push
   it to the C engine.  This is how a bundled paclet asset loads. *)
TAtpSetGnnScorer[path_String] := With[{m = TAtpLoadGnnScorer[path]},
    If[ AssociationQ[m], TAtpSetGnnScorer[m], False]]

(* === GCN <-> .safetensors ===
   Each weight array becomes one named tensor: W1_<r>, Ws_<r>, Bh_<r>
   (r = 0-based round), plus Wout and Bout.  The scalar config (Rounds,
   Hidden, NMax) rides in the file's __metadata__ (string values, per the
   safetensors spec).  TAtpLoadGnnScorer reverses this into the Model
   Association that serializeGnnModel + the C engine consume. *)
gnnModelTensors[m_Association] := Module[{rR, tens},
    rR = Lookup[m, "Rounds", Length[m["W1"]]];
    tens = <||>;
    Do[
        tens["W1_" <> ToString[r - 1]] = TTensorCreate[N[m["W1"][[r]]], "f32"];
        tens["Ws_" <> ToString[r - 1]] = TTensorCreate[N[m["Ws"][[r]]], "f32"];
        tens["Bh_" <> ToString[r - 1]] = TTensorCreate[N[m["Bh"][[r]]], "f32"],
        {r, rR}
    ];
    tens["Wout"] = TTensorCreate[N[m["Wout"]], "f32"];
    tens["Bout"] = TTensorCreate[N[m["Bout"]], "f32"];
    tens
]

TAtpSaveGnnScorer[model_Association, path_String] := Module[{rR, hH, nMax, meta},
    rR   = Lookup[model, "Rounds", Length[model["W1"]]];
    hH   = Lookup[model, "Hidden", Length[model["Bh"][[1]]]];
    nMax = Lookup[model, "NMax", 0];
    meta = <|"Kind" -> "GNN", "Rounds" -> rR, "Hidden" -> hH, "NMax" -> nMax|>;
    TSafeTensorSave[gnnModelTensors[model], path, meta]
]

(* Rebuild the Model Association from a .safetensors file (lazy tensors
   read via Normal). *)
TAtpLoadGnnScorer::nofile = "The model file `1` does not exist.";
TAtpLoadGnnScorer[path_String] := Module[{meta, tens, rR},
    If[ ! FileExistsQ[path], Return[atpFailure[TAtpLoadGnnScorer::nofile, path]]];
    meta = TSafeTensorLoadMetadata[path];
    tens = TSafeTensorLoad[path];
    rR = ToExpression @ Lookup[meta, "Rounds", ToString @ Length @ Select[Keys[tens], StringStartsQ["W1_"]]];
    <|
        "Kind" -> "GNN",
        "W1" -> Table[Normal @ tens["W1_" <> ToString[r - 1]], {r, rR}],
        "Ws" -> Table[Normal @ tens["Ws_" <> ToString[r - 1]], {r, rR}],
        "Bh" -> Table[Normal @ tens["Bh_" <> ToString[r - 1]], {r, rR}],
        "Wout" -> Normal @ tens["Wout"],
        "Bout" -> Normal @ tens["Bout"],
        "Rounds" -> rR,
        "Hidden" -> ToExpression @ Lookup[meta, "Hidden", ToString @ Length @ First @ Normal @ tens["Bh_0"]],
        "NMax" -> ToExpression @ Lookup[meta, "NMax", "0"]
    |>
]

(* Bundled-asset path: wl/THVMLink/Assets/gcn_atp.safetensors.  Captured
   at file-LOAD time (when $InputFileName names this Kernel/ATP/ file);
   $InputFileName is empty in the running session, so the directory is
   frozen here exactly as THVMLink.wl freezes $libDir.  When the paclet
   is installed, PacletObject["..."]["AssetLocation", "GCNAtpScorer"]
   resolves too; we prefer that when it succeeds. *)
$atpGnnAssetDir = FileNameJoin[{
    DirectoryName[$InputFileName], "..", "..", "Assets"}];

atpGnnAssetCandidate[] := Module[{viaPaclet},
    viaPaclet = Quiet @ Check[
        PacletObject["WolframInstitute/THVMLink"]["AssetLocation", "GCNAtpScorer"],
        $Failed];
    If[ StringQ[viaPaclet] && FileExistsQ[viaPaclet],
        viaPaclet,
        FileNameJoin[{$atpGnnAssetDir, "gcn_atp.safetensors"}]
    ]
]

TAtpGnnScorerAsset[] := With[{p = atpGnnAssetCandidate[]},
    If[ FileExistsQ[p], p, Missing["NotBundled"]]]

(* ENIGMA Tier 1a: generate a labelled critical-pair dataset by proving
   a corpus with feature recording on.  The C bridge records + labels +
   appends a TSV when THVM_ATP_CP_DATASET names a file (one row per
   PROCESSED CP on each PROVED run); we set it to a fresh temp file,
   prove, then read it back.  Robust to the bridge's once-per-session
   header line: Import "TSV" parses numeric rows and we drop any header
   row (non-numeric first field). *)
$AtpFeatureNames = {"size_sum", "max_depth", "n_distinct_vars",
    "n_var_occ", "weight_add", "weight_gt", "weight_mix2", "goal_weight",
    "age", "top_symbol_l", "top_symbol_r", "shares_goal_sub",
    "orientable", "unif_measure"};

Options[TAtpCpDataset] = {Method -> {"Completion"}, TimeConstraint -> 30, MaxSteps -> Automatic};

(* Run `proveFn[]` for its dataset side-effect with the recorder pointed
   at a fresh temp file, then parse the accumulated TSV into the result
   Association.  `proveFn` returns the proof statuses; "NProofs" counts the proved ones. *)
atpDatasetCollect[proveFn_] := Module[{nProofs,
    path = FileNameJoin[{$TemporaryDirectory,
        "thvm_enigma_cp_" <> ToString[$ProcessID] <> "_"
            <> ToString[RandomInteger[10^9]] <> ".tsv"}],
    raw, dataRows, labels
},
    Quiet @ DeleteFile[path];
    SetEnvironment["THVM_ATP_CP_DATASET" -> path];
    nProofs = Count[Flatten[{proveFn[]}], "Proved"];
    SetEnvironment["THVM_ATP_CP_DATASET" -> None];
    raw = If[ FileExistsQ[path], Import[path, "TSV"], {}];
    Quiet @ DeleteFile[path];
    dataRows = Select[raw,
        ListQ[#] && Length[#] === 15 && NumberQ[First[#]] &];
    If[ dataRows === {},
        Return[
            <|
                "Features" -> {},
                "Labels" -> {},
                "FeatureNames" -> $AtpFeatureNames,
                "NRows" -> 0,
                "NPositive" -> 0,
                "NProofs" -> nProofs
            |>
        ]
    ];
    labels = Round[dataRows[[All, 1]]];
    <|
        "Features" -> dataRows[[All, 2 ;; 15]],
        "Labels" -> labels,
        "FeatureNames" -> $AtpFeatureNames,
        "NRows" -> Length[dataRows],
        "NPositive" -> Total[labels],
        "NProofs" -> nProofs
    |>
]

TAtpCpDataset[theory_String, opts : OptionsPattern[]] := Module[{
    thms = atpAxiomaticTheory[theory, "NotableTheorems"],
    m = OptionValue[Method],
    tc = OptionValue[TimeConstraint]
},
    atpDatasetCollect[
        Function[TFindProof[thms, theory, "Status",
            Method -> m, TimeConstraint -> tc]]]
]

TAtpCpDataset[conjectures_List, axioms_List, opts : OptionsPattern[]] := Module[{m = OptionValue[Method], tc = OptionValue[TimeConstraint]},
    atpDatasetCollect[
        Function[Map[
            TFindProof[#, axioms, "Status", Method -> m, TimeConstraint -> tc] &,
            conjectures]]]
]

(* ENIGMA Tier 1c: train a scorer on a dataset via thvm's TNetTrain. *)

(* The single proof-relevance logit a model assigns a STANDARDIZED
   feature row z (length 14).  Mirrors the C atp_learned_forward so the
   WL-side AUC matches what the engine ranks by. *)
atpScorerLogit[model_Association, z_List] := If[
    MemberQ[{"Linear", "Logistic"}, Lookup[model, "Kind", "Linear"]],
    model["B"] + model["W"] . z,
    model["B2"] + model["W2"] . (Ramp /@ (model["B1"] + model["W1"] . z))
]

(* Mann-Whitney AUC: P(score of a positive > score of a negative). *)
atpScorerAuc[scores_List, labels_List] := Module[{nP, nN, ranks},
    nP = Total[labels];
    nN = Length[labels] - nP;
    If[ nP == 0 || nN == 0, Return[Missing["DegenerateLabels"]]];
    ranks = Ordering[Ordering[scores]];
    N[(Total[Pick[ranks, labels, 1]] - nP (nP + 1)/2) / (nP nN)]
]

Options[TAtpTrainScorer] = {"Hidden" -> 16, MaxTrainingRounds -> 300, "LearningRate" -> 0.01, "Method" -> "Adam"};

TAtpTrainScorer::data = "A dataset has a \"Features\" matrix of rows of `1` numbers and as many \"Labels\", each 0 or 1, as TAtpCpDataset gives.";
TAtpTrainScorer::hidden = "\"Hidden\" is a number of hidden units from 0 to 64; `1` is not.";
TAtpTrainScorer::empty = "The dataset has no rows to train on.";
TAtpTrainScorer::noproofs = "No proof of the corpus gave a critical pair to train on.";
TAtpGnnScore::empty = "The dataset has no graphs to score.";
TFindProofReranked::init = "The engine could not start a proof of the problem.";
TFindProofGnnReranked::model = "The GCN model could not be loaded into the engine.";
scorerDataOkQ[d_Association] := With[{f = Lookup[d, "Features"], y = Lookup[d, "Labels"]},
    MatrixQ[f, NumericQ] && Last[Dimensions[f]] === $AtpFeatureDim && ListQ[y] && Length[y] === Length[f] && SubsetQ[{0, 1}, y]]
TAtpTrainScorer[dataset_Association, opts : OptionsPattern[]] /; ! scorerDataOkQ[dataset] :=
    atpFailure[TAtpTrainScorer::data, $AtpFeatureDim]
TAtpTrainScorer[dataset_Association, opts : OptionsPattern[]] /; ! MatchQ[OptionValue[TAtpTrainScorer, {opts}, "Hidden"], _Integer ? (0 <= # <= 64 &)] :=
    atpFailure[TAtpTrainScorer::hidden, OptionValue[TAtpTrainScorer, {opts}, "Hidden"]]
TAtpTrainScorer[dataset_Association, opts : OptionsPattern[]] := Module[{
    x = N[dataset["Features"]], y = dataset["Labels"], mean, sd, invStd,
    z, h = OptionValue["Hidden"], net, yOneHot, trained, pv,
    w1, b1, w2, b2, wMat, bVec, model, scores
},
    If[ Length[x] === 0, Return[atpFailure[TAtpTrainScorer::empty]]];
    mean = Mean[x];
    sd = StandardDeviation[x];
    invStd = MapThread[If[ # > 0., 1./#, 1.] &, {sd}] // Quiet;
    z = (# - mean) * invStd & /@ x;
    yOneHot = (If[ # == 1, {0., 1.}, {1., 0.}] &) /@ y;
    net = If[ h > 0,
        NetChain[{LinearLayer[h], Ramp, LinearLayer[2], SoftmaxLayer[]},
            "Input" -> 14],
        NetChain[{LinearLayer[2], SoftmaxLayer[]}, "Input" -> 14]];
    net = NetInitialize[net];
    trained = TNetTrain[net, z, yOneHot,
        MaxTrainingRounds -> OptionValue[MaxTrainingRounds],
        "LearningRate" -> OptionValue["LearningRate"],
        "Method" -> OptionValue["Method"]];
    If[ FailureQ[trained], Return[trained]];
    (* Read trained parameters back, identifying each by shape.  thvm may
       store a LinearLayer's weight transposed relative to WL's
       {output, input}; orientW forces columns = inDim (so W . z works
       with z a length-inDim row). *)
    pv = Normal /@ trained["Params"];
    With[{
        mats = Select[pv, MatrixQ],
        vecs = Select[pv, VectorQ],
        orientW = {w, inDim} |-> If[ Last[Dimensions[w]] === inDim, w, Transpose[w]]
    },
        If[ h > 0,
            w1 = orientW[SelectFirst[mats, MemberQ[Dimensions[#], 14] &], 14];
            w2 = orientW[SelectFirst[mats, FreeQ[Dimensions[#], 14] &], h];
            b1 = SelectFirst[vecs, Length[#] === h &];
            b2 = SelectFirst[vecs, Length[#] === 2 &];
            (* Collapse the 2-class head to a single proof-relevance logit:
               score = z1 - z0 (the log-odds). *)
            model = <|
                "Kind" -> "MLP",
                "Mean" -> mean,
                "InvStd" -> invStd,
                "W1" -> w1,
                "B1" -> b1,
                "W2" -> (w2[[2]] - w2[[1]]),
                "B2" -> (b2[[2]] - b2[[1]])
            |>,
            wMat = orientW[First[mats], 14];
            bVec = SelectFirst[vecs, Length[#] === 2 &];
            model = <|
                "Kind" -> "Linear",
                "Mean" -> mean,
                "InvStd" -> invStd,
                "W" -> (wMat[[2]] - wMat[[1]]),
                "B" -> (bVec[[2]] - bVec[[1]])
            |>
        ]
    ];
    scores = atpScorerLogit[model, #] & /@ z;
    <|
        "Model" -> model,
        "TrainAUC" -> atpScorerAuc[scores, y],
        "NRows" -> Length[x],
        "NPositive" -> Total[y],
        "Hidden" -> h
    |>
]

(* Corpus overloads: prep the dataset (TAtpCpDataset) AND train in one
   call, so `TAtpTrainScorer["GroupTheory"]` or
   `TAtpTrainScorer[conjectures, axioms]` returns a ready model.  Dataset
   options (Method = the base prover, TimeConstraint, MaxSteps) and
   training options ("Hidden", MaxTrainingRounds, "LearningRate",
   "Method" = the optimizer -- a STRING key, distinct from the Method
   symbol) are routed to the right callee by FilterRules.  The result
   carries the dataset stats back too (NProofs).  Push the model with
   TAtpSetLearnedScorer to activate Method -> "ENIGMA". *)
TAtpTrainScorer[theory_String, opts : OptionsPattern[]] :=
    atpTrainOnCorpus[
        TAtpCpDataset[theory,
            Sequence @@ FilterRules[{opts}, Options[TAtpCpDataset]]],
        {opts}]

TAtpTrainScorer[conjectures_List, axioms_List, opts : OptionsPattern[]] :=
    atpTrainOnCorpus[
        TAtpCpDataset[conjectures, axioms,
            Sequence @@ FilterRules[{opts}, Options[TAtpCpDataset]]],
        {opts}]

atpTrainOnCorpus[ds_Association, opts_List] := If[
    ds["NRows"] === 0,
    atpFailure[TAtpTrainScorer::noproofs],
    Join[
        TAtpTrainScorer[ds,
            Sequence @@ FilterRules[opts, Options[TAtpTrainScorer]]],
        <|"NProofs" -> ds["NProofs"]|>]]
atpTrainOnCorpus[f_Failure, _] := f

(* CTR-builder for the expression encoder: takes a label + a
   NumericArray of child Term values, returns the packed Term value
   of the new TAG_CTR. *)
$termNewCtrFn := $termNewCtrFn = load[
    "thvm_wl_term_new_ctr",
    {Integer, {Integer, 1}},
    Integer
]

(* The remaining term / heap LibraryLink primitives the encoder and the
   proof decoder need live in the base package's private context; bind
   them to bare names here so the encode / decode bodies read without the
   long context prefix. *)
$termNewFn := $termNewFn = WolframInstitute`THVMLink`Private`$termNewFn
$termTagFn := $termTagFn = WolframInstitute`THVMLink`Private`$termTagFn
$termExtFn := $termExtFn = WolframInstitute`THVMLink`Private`$termExtFn
$termValFn := $termValFn = WolframInstitute`THVMLink`Private`$termValFn
$heapReadFn := $heapReadFn = WolframInstitute`THVMLink`Private`$heapReadFn
$atpHeapRecycleFn := $atpHeapRecycleFn = WolframInstitute`THVMLink`Private`$atpHeapRecycleFn

(* === WL-expression to Term encoder ================================ *)

(* Map:
     Pattern[name, Blank[]]   -> term_new_fvr(var_id)
     Symbol[name]             -> nullary CTR
     head[args...]            -> CTR with encoded children
   State is threaded explicitly: takes (expr, state) and returns
   {term, state'} where state is
     <|"sym" -> <|name -> label|>,
       "var" -> <|name -> id|>,
       "next_lab" -> next_label|>.
   Patterns are matched via Verbatim[Pattern] so the Pattern head
   isn't itself parsed as a pattern. *)

(* Look up an existing var or extend the var table; return
   {var_id, state'}. *)
ensureVar[varName_String, state_Association] := Block[{vars = state["var"]},
    If[ KeyExistsQ[vars, varName],
        {vars[varName], state},
        {Length[vars], Append[state, "var" -> Append[vars, varName -> Length[vars]]]}
    ]
]

(* Look up an existing symbol or assign a fresh label; return
   {label, state'}. *)
ensureSym[sym_String, state_Association] := Block[{syms = state["sym"], nextLab = state["next_lab"]},
    If[ KeyExistsQ[syms, sym],
        {syms[sym], state},
        {
            nextLab,
            Append[state,
                <|
                    "sym" -> Append[syms, sym -> nextLab],
                    "next_lab" -> nextLab + 1
                |>
            ]
        }
    ]
]

encodeAtpTerm[Verbatim[Pattern][name_Symbol, Blank[]], state_Association] := Block[{varName = SymbolName[Unevaluated[name]], varId, st},
    {varId, st} = ensureVar[varName, state];
    {$termNewFn[0, 22 (* TAG_FVR *), varId, 0], atpKeepVarObj[st, varId, Hold[name]]}
]

encodeAtpTerm[s_Symbol, state_Association] := Block[{sym = ToString[Unevaluated[s]], lab, st},
    {lab, st} = ensureSym[sym, state];
    {$termNewCtrFn[lab, {}], atpKeepSymObj[st, lab, Hold[s]]}
]

(* A numeric literal (e.g. the `1` in OverTilde[1], the identity-
   element marker AbelianGroup / McCune / Tarski axiom sets use) is a
   0-arity constant: encode it by value.  Without this rule the
   general clause below folds over List @@ n -- a non-list for an
   atom -- and the encoder diverges. *)
encodeAtpTerm[n : (_Integer | _Real | _Rational), state_Association] := Block[{sym = ToString[n, InputForm], lab, st},
    {lab, st} = ensureSym[sym, state];
    {$termNewCtrFn[lab, {}], st}
]

(* A String literal -- the user spelling an atom as `"a"` instead of
   bare `a` (useful when the symbol name isn't a valid WL identifier,
   e.g. starts with a digit or contains punctuation; also the natural
   TPTP-import form before tptpInternalize runs).  Encode it as a
   0-arity constant whose label uses the string verbatim, so two
   distinct strings -> two distinct labels and equal strings collapse
   to the same label.  Without this rule the general clause below
   folds over List @@ "a" -- a non-list for an atom -- and the
   encoder diverges. *)
encodeAtpTerm[s_String, state_Association] := Block[{lab, st},
    {lab, st} = ensureSym[s, state];
    {$termNewCtrFn[lab, {}], st}
]

(* Fold step that threads the encoder state through a list of
   children: accumulator is {encoded_terms_so_far, state}. *)
encodeChildStep[{terms_, state_}, child_] := Block[{enc = encodeAtpTerm[child, state]},
    {Append[terms, enc[[1]]], enc[[2]]}
]

encodeAtpTerm[expr_, state_Association] := Block[{sym = ToString[Head[expr]], lab, st, childEncs},
    {lab, st} = ensureSym[sym, state];
    st = atpKeepSymObj[st, lab, Extract[expr, 0, Hold]];
    {childEncs, st} = Fold[encodeChildStep, {{}, st}, List @@ expr];
    {$termNewCtrFn[lab, childEncs], st}
]

(* Waldmeister `SO_const1` / `SO_const2` (SymbolOperationen.c:386-389):
   pre-reserve labels 1 and 2 for engine-introduced constants.  The C
   engine materializes `s->min_const = term_new_ctr(1, NULL, 0)` in
   `thvm_atp_init` and uses it in the FVI rule emission within
   `thvm_atp_orient_and_add` to ground free RHS variables of
   unorientable equations.  Reserving them here means user labels start
   at 3 and `max_label` (passed to the C runner as `args[2]`) already
   covers the reserved range.  Decoder names them `cAtp1` / `cAtp2`. *)
encodeAtpTermInit[] := <|
    "sym" -> <|"cAtp1" -> 1, "cAtp2" -> 2|>,
    "var" -> <||>,
    (* Original-symbol tables: label -> Hold[symbol] and varId ->
       Hold[symbol] for every USER symbol the encoder sees.  The proof
       decoder (decodeAtpTerm) restores these held originals instead of
       re-interning Symbol[name] in the ambient $Context, so a decoded
       term carries the caller's actual symbols -- identity-preserving and
       context-free (a Global`-forced string-rewriting symbol round-trips
       the same whatever context the lift runs in).  Engine-introduced
       labels (cAtp1/cAtp2, FVI extension vars) have no entry and fall back
       to the name table. *)
    "symObj" -> <||>,
    "varObj" -> <||>,
    "next_lab" -> 3
|>

(* Remember the held original for a label / var id, first writer wins (a
   repeated symbol keeps its initial capture). *)
atpKeepSymObj[st_Association, lab_, held_] := If[
    KeyExistsQ[Lookup[st, "symObj", <||>], lab], st,
    Append[st, "symObj" -> Append[Lookup[st, "symObj", <||>], lab -> held]]]
atpKeepVarObj[st_Association, id_, held_] := If[
    KeyExistsQ[Lookup[st, "varObj", <||>], id], st,
    Append[st, "varObj" -> Append[Lookup[st, "varObj", <||>], id -> held]]]

(* === ENIGMA Tier 2: anonymised CP hypergraph export ================ *)

(* Strip the equation wrappers TAtpCpGraph accepts down to a held
   {lhs, rhs} pair.  IgnoringInactive[Equal[...]] matches an equation
   whether or not its head is wrapped in Inactive, so the bare == and the
   Inactive[Equal] forms collapse to one clause each (with vs without an
   outer HoldForm).  The two sides stay held (HoldComplete) so pattern
   variables (`x_`) and tautology shapes (`a == a`) survive intact for
   the encoder. *)
SetAttributes[atpCpSides, HoldAllComplete];
atpCpSides[HoldPattern[HoldForm[IgnoringInactive[Equal[l_, r_]]]]] :=
    {HoldComplete[l], HoldComplete[r]}
atpCpSides[HoldPattern[IgnoringInactive[Equal[l_, r_]]]] :=
    {HoldComplete[l], HoldComplete[r]}
atpCpSides[_] := $Failed

(* Decode the self-describing f64 NumericArray $atpCpGraphFn returns into
   the public graph Association.  Header [ok, n_nodes, n_edges, feat_dim]
   then node_type, node_feat (row-major), edge_src, edge_dst, edge_type,
   and (tail) node_label -- the concrete symbol identity per node for exact
   reconstruction.  "NodeLabels" are the raw intern keys; atpCpGraphFromSides
   resolves them to "Symbols" using the live encoder state. *)
atpCpGraphDecode[raw_List] := Module[{
    ok = Round[raw[[1]]], nN = Round[raw[[2]]], nE = Round[raw[[3]]],
    fd = Round[raw[[4]]], off, nodeTypes, nodeFeat, eSrc, eDst, eType, nLabel
},
    If[ ok =!= 1,
        Return[<|"NodeTypes" -> {}, "NodeFeatures" -> {}, "Edges" -> {},
            "NodeLabels" -> {}, "NNodes" -> 0, "NEdges" -> 0|>]];
    off = 4;
    nodeTypes = Round[raw[[off + 1 ;; off + nN]]];
    off += nN;
    nodeFeat = If[ nN > 0,
        Partition[raw[[off + 1 ;; off + nN*fd]], fd], {}];
    off += nN*fd;
    eSrc = Round[raw[[off + 1 ;; off + nE]]]; off += nE;
    eDst = Round[raw[[off + 1 ;; off + nE]]]; off += nE;
    eType = Round[raw[[off + 1 ;; off + nE]]]; off += nE;
    nLabel = If[ Length[raw] >= off + nN, Round[raw[[off + 1 ;; off + nN]]], ConstantArray[0, nN]];
    <|
        "NodeTypes" -> nodeTypes,
        "NodeFeatures" -> nodeFeat,
        "Edges" -> Transpose[{eSrc, eDst, eType}],
        "NodeLabels" -> nLabel,
        "NNodes" -> nN,
        "NEdges" -> nE
    |>
]

(* Encode a held {lhs, rhs} pair into the anonymised hypergraph: one
   shared encoder state so a symbol / variable common to both sides is a
   single deduped node, then call the C extractor + decode.  The final
   encoder state carries the symbol/variable name <-> label maps, so we
   resolve each SYMBOL / VAR node's raw label to its concrete name and
   attach the per-node "Symbols" list -- the un-anonymised identity that
   makes TAtpCpGraphEquation an exact inverse. *)
atpCpGraphFromSides[{lhsHC_HoldComplete, rhsHC_HoldComplete}] := Module[{st = encodeAtpTermInit[], lr, rr, lt, rt, fin, symInv, varInv, g},
    (* encodeAtpTerm writes heap terms through $termNewCtrFn, so the
       runtime must be up -- TAtpCpGraph is reachable on a fresh kernel
       (unlike the TFindProof path, which inits in atpEncodeProblem). *)
    ensureInit[];
    lr = encodeAtpTerm[lhsHC[[1]], st];
    rr = encodeAtpTerm[rhsHC[[1]], lr[[2]]];
    lt = lr[[1]];
    rt = rr[[1]];
    fin = rr[[2]];
    g = atpCpGraphDecode[Normal[$atpCpGraphFn[lt, rt]]];
    symInv = Association[Reverse /@ Normal[fin["sym"]]];
    varInv = Association[Reverse /@ Normal[fin["var"]]];
    Append[g, "Symbols" -> MapThread[
        Switch[#1,
            2, Lookup[symInv, #2, Missing["Unresolved"]],
            3, Lookup[varInv, #2, Missing["Unresolved"]],
            _, Missing["NotASymbol"]] &,
        {g["NodeTypes"], g["NodeLabels"]}]]
]

TAtpCpGraph::eq = "`1` is not an equation lhs == rhs.";
TAtpCpGraph[eq_] := Module[{sides = atpCpSides[eq]},
    If[ sides === $Failed, atpFailure[TAtpCpGraph::eq, HoldForm[eq]], atpCpGraphFromSides[sides]]]
SetAttributes[TAtpCpGraph, HoldAllComplete];

(* Exact inverse of TAtpCpGraph: rebuild the original equation from a graph
   carrying per-node "Symbols".  The CP super-node's E_CP_LHS / E_CP_RHS
   edges (type 2 / 3) name the two side roots; each TERM node's E_TERM_SYM
   edge (type 0) names its head and its E_TERM_CHILD edges (type 1) its
   children in order.  Node ids in "Edges" are 0-based; "Symbols" is
   1-based.  Returns Inactive[Equal][lhs, rhs], or a Failure without symbols. *)
TAtpCpGraphEquation::syms = "The graph has no \"Symbols\" to name its nodes with.";
TAtpCpGraphEquation[graph_Association] := Module[{
    types = graph["NodeTypes"], syms = graph["Symbols"], edges = graph["Edges"],
    symOf, childOf, rootSide, rebuild
},
    If[ MissingQ[syms] || syms === {}, Return[atpFailure[TAtpCpGraphEquation::syms]]];
    symOf[t_] := SelectFirst[edges, MatchQ[#, {t, _, 0}] &][[2]];
    childOf[t_] := Cases[edges, {t, c_, 1} :> c];
    rootSide[e_] := SelectFirst[edges, MatchQ[#, {0, _, e}] &][[2]];
    rebuild[t_] := With[{s = symOf[t]},
        With[{name = syms[[s + 1]], kids = rebuild /@ childOf[t]},
            Which[
                types[[s + 1]] === 3, ToExpression[name <> "_"],
                kids === {},          ToExpression[name],
                True,                 ToExpression[name] @@ kids
            ]
        ]
    ];
    Inactive[Equal][rebuild[rootSide[2]], rebuild[rootSide[3]]]
]

(* === ENIGMA Tier 2: canonical equation key (rename-invariant dedup) === *)

(* The canonical key normalises a held equation so two equations equal
   up to a consistent renaming of VARIABLES, AND up to swapping the two
   sides, collapse to the same key.  Only pattern (`x_`) / Slot / Blank
   variables are anonymised to positional placeholders (first-appearance
   order over the {lhs, rhs} preorder); concrete constant + operator
   symbols and numeric literals keep their literal identity, so genuinely
   different ground equations (`a == b` vs `c == a`) stay distinct while
   `f[x_, i[x_]]` and `f[y_, i[y_]]` collapse.  This is the WL-level
   dedup key for separating proof-essential positives from the saturated
   negatives + dropping duplicate rows.  (The C extractor anonymises far
   more aggressively -- it is structural by design for the GNN -- but
   that bit-identity is too coarse for distinguishing dataset rows.) *)

(* Rewrite an (inert) equation side to its canonical form, threading a
   <|varname -> placeholder, "n" -> next|> variable-renaming state.
   Returns {canonExpr, state'}.  Mirrors encodeAtpTerm's clause shape:
   only the variable clauses intern a fresh placeholder; constants,
   numerics and compound heads keep their literal identity. *)
atpCanonRec[Verbatim[Pattern][name_Symbol, Blank[]], st_] :=
    atpCanonVar["v$" <> SymbolName[Unevaluated[name]], st]
atpCanonRec[Verbatim[Slot][k_], st_] := atpCanonVar["s$" <> ToString[k], st]
atpCanonRec[Verbatim[Blank][], st_] := atpCanonVar["b$", st]
atpCanonRec[s_Symbol, st_] := {$atpCanonConst[ToString[Unevaluated[s]]], st}
atpCanonRec[n : (_Integer | _Real | _Rational), st_] :=
    {$atpCanonConst[ToString[n, InputForm]], st}
atpCanonRec[expr_, st_] := Module[{st2, childCanon},
    {childCanon, st2} = Fold[atpCanonStep, {{}, st}, List @@ expr];
    {$atpCanonNode[ToString[Head[expr]], childCanon], st2}
]

(* Intern a variable name into a positional placeholder (first-appearance
   order); a repeat occurrence reuses its placeholder so shared variables
   are tracked. *)
atpCanonVar[id_String, st_Association] := If[
    KeyExistsQ[st, id],
    {$atpCanonVar[st[id]], st},
    With[{p = st["n"]},
        {$atpCanonVar[p], Append[Append[st, id -> p], "n" -> p + 1]}]
]

atpCanonStep[{acc_, st_}, child_] := Block[{r = atpCanonRec[child, st]},
    {Append[acc, r[[1]]], r[[2]]}]

(* === ENIGMA Tier 2: ProofObject lemmas -> labelled graph dataset === *)

(* The proof-essential lemma types: a CriticalPairLemma or a
   SubstitutionLemma in the ProofObject's proof chain is a lemma the
   proof actually used (a clean positive). *)
$AtpPositiveLemmaTypes = {"CriticalPairLemma", "SubstitutionLemma"};

(* Pull a ProofObject's proof chain as a genuine Association keyed by
   the {Type, k} tuples.  The bare 4th arg's "Proof" value is a List of
   Rules, so we go through the public ProofDataset property (a Dataset)
   and Normal it -- that yields the {Type, k} -> <|Statement, ...|>
   Association the entry lookups below need. *)
atpProofChain[p_] := If[ MatchQ[p, _ProofObject],
    With[{nd = Quiet[Normal[p["ProofDataset"]]]},
        If[ AssociationQ[nd], nd, <||>]],
    <||>]

(* The held {lhs, rhs} sides of a proof-chain entry whose Statement is a
   HoldForm[lhs == rhs].  Returns $Failed on an unexpected shape. *)
atpEntrySides[entry_Association] := With[{st = Lookup[entry, "Statement"]},
    If[ MissingQ[st], $Failed, atpCpSides[st]]]
atpEntrySides[_] := $Failed

(* The proof-essential POSITIVE equations of a ProofObject: the held
   {lhs, rhs} sides of every CriticalPairLemma / SubstitutionLemma
   entry.  Keyed by type-string match on the {Type, k} chain keys; each
   key is a list, so index the chain Association via Key[...]. *)
atpProofPositives[p_] := Module[{chain = atpProofChain[p], keys},
    keys = Select[Keys[chain],
        MatchQ[#, {t_String, _} /; MemberQ[$AtpPositiveLemmaTypes, t]] &];
    DeleteCases[atpEntrySides[Lookup[chain, Key[#]]] & /@ keys, $Failed]
]

(* The saturated NEGATIVE candidates: TFindProof[..., "Lemmas"] yields
   Inactive[Equal][l, r] rules; peel each to held {lhs, rhs} sides. *)
atpSatSides[lemmas_List] := DeleteCases[atpCpSides /@ lemmas, $Failed]
atpSatSides[_] := {}

(* Assemble one proof's labelled rows: positives (label 1) from the
   proof chain, negatives (label 0) from the saturated set minus any
   rule structurally equal (canonical key) to a positive; then dedup
   rows by canonical key (positives win a tie).  Each row is
   {heldSides, label}. *)
atpGraphRows[p_, lemmas_] := Block[{posKept, posKeySet, negKept},
    (* Positives: drop unkeyable sides, keep the first row per canonical
       key. *)
    posKept = DeleteDuplicatesBy[
        Select[atpProofPositives[p], atpEqCanonKeyOf[#] =!= $Failed &],
        atpEqCanonKeyOf];
    posKeySet = atpEqCanonKeyOf /@ posKept;
    (* Negatives: keyable, not already a positive, first row per key. *)
    negKept = DeleteDuplicatesBy[
        Select[atpSatSides[lemmas],
            With[{k = atpEqCanonKeyOf[#]},
                k =!= $Failed && ! MemberQ[posKeySet, k]] &],
        atpEqCanonKeyOf];
    Join[{#, 1} & /@ posKept, {#, 0} & /@ negKept]
]

(* Canonical key directly off a held {lhsHC, rhsHC} pair (the shape
   atpProofPositives / atpSatSides produce).  ONE shared renaming state
   threads lhs-then-rhs so a symbol / variable common to both sides maps
   to the same placeholder (cross-side sharing is part of the equation's
   identity), then the two canonical sides are sorted into an UNORDERED
   pair so l == r and r == l collapse. *)
atpEqCanonKeyOf[{lhsHC_HoldComplete, rhsHC_HoldComplete}] := Module[{lr, rr},
    lr = atpCanonRec[lhsHC[[1]], <|"n" -> 0|>];
    rr = atpCanonRec[rhsHC[[1]], lr[[2]]];
    Sort[{lr[[1]], rr[[1]]}]
]
atpEqCanonKeyOf[_] := $Failed

Options[TAtpGraphDataset] = {Method -> {"Completion"}, TimeConstraint -> 30, MaxSteps -> Automatic};

(* Prove `conj` against `axioms`, collect its labelled graph rows.
   Returns {rows, proved} where proved is 1 when the run yielded a
   ProofObject (so the proof contributed), else 0. *)
atpGraphRowsForProof[conj_, axioms_, m_, tc_] := Module[{p, lemmas},
    p = Quiet[TFindProof[conj, axioms, Method -> m, TimeConstraint -> tc]];
    If[ ! MatchQ[p, _ProofObject], Return[{{}, 0}]];
    lemmas = Quiet[TFindProof[conj, axioms, "Lemmas",
        Method -> m, TimeConstraint -> tc]];
    If[ ! ListQ[lemmas], lemmas = {}];
    {atpGraphRows[p, lemmas], 1}
]

(* Turn a list of {heldSides, label} rows into the dataset Association,
   encoding each kept equation to a graph via the C extractor. *)
atpGraphDatasetFromRows[rows_, nProofs_] := Module[{graphs, labels, nPos},
    graphs = atpCpGraphFromSides[#[[1]]] & /@ rows;
    labels = #[[2]] & /@ rows;
    nPos = Total[labels];
    <|
        "Graphs" -> graphs,
        "Labels" -> labels,
        "NPos" -> nPos,
        "NNeg" -> Length[labels] - nPos,
        "NProofs" -> nProofs
    |>
]

(* From verified ProofObjects directly -- the core source the
   conjecture / theory forms reduce to.  TAtpGraphDataset[po] yields
   POSITIVES only (the proof-essential CriticalPairLemma /
   SubstitutionLemma lemmas, label 1); a bare ProofObject does not carry
   the saturated rule set, so pass it (TFindProof[..., "Lemmas"]) as the
   second argument to add the unused-rule NEGATIVES, or use the
   conjecture / theory forms which collect both.  A list of ProofObjects
   is the positives-only union. *)
TAtpGraphDataset[po_ProofObject] :=
    atpGraphDatasetFromRows[atpGraphRows[po, {}], 1]
TAtpGraphDataset[po_ProofObject, sat_List] :=
    atpGraphDatasetFromRows[atpGraphRows[po, sat], 1]
TAtpGraphDataset[pos : {__ProofObject}] :=
    atpGraphDatasetFromRows[Catenate[atpGraphRows[#, {}] & /@ pos], Length[pos]]

TAtpGraphDataset[conjectures_List, axioms_List, opts : OptionsPattern[]] := Module[{m = OptionValue[Method], tc = OptionValue[TimeConstraint], results, rows, nProofs},
    results = (atpGraphRowsForProof[#, axioms, m, tc] & /@ conjectures);
    rows = Catenate[First /@ results];
    nProofs = Total[Last /@ results];
    atpGraphDatasetFromRows[rows, nProofs]
]

TAtpGraphDataset[theory_String, opts : OptionsPattern[]] := Module[{
    thms = atpAxiomaticTheory[theory, "NotableTheorems"],
    m = OptionValue[Method],
    tc = OptionValue[TimeConstraint],
    results, rows, nProofs
},
    results = (atpGraphRowsForProof[#, theory, m, tc] & /@ Values[thms]);
    rows = Catenate[First /@ results];
    nProofs = Total[Last /@ results];
    atpGraphDatasetFromRows[rows, nProofs]
]

(* === ENIGMA Tier 2: GCN over the CP hypergraph dataset =========== *)

(* Batched matmul (B, P, K) . (B, K, Q) -> (B, P, Q), built from the
   RESHAPE / EXPAND / MUL / REDUCE_SUM pattern (TMatMul is 2-D only).
   Used for the adjacency propagation A.H and the masked-mean pool. *)
atpBatchMatMul[a_TTerm, b_TTerm, bs_, p_, k_, q_] := Module[{ae, be},
    ae = TUOpExpand[TUOpReshape[a, {bs, p, k, 1}], {bs, p, k, q}];
    be = TUOpExpand[TUOpReshape[b, {bs, 1, k, q}], {bs, p, k, q}];
    TUOpReduce[TUOpMul[ae, be], 2, "SUM"]
]

(* Apply a (K x H) weight to a (B, P, K) node tensor: flatten the batch
   + node axes to (B*P, K), 2-D matmul, reshape back to (B, P, H). *)
atpGnnApplyW[h_TTerm, w_TTerm, bs_, p_, k_, hi_] :=
    ArrayReshape[TMatMul[ArrayReshape[h, {bs * p, k}], w], {bs, p, hi}]

(* Broadcast a length-D bias over a (B, P, D) tensor. *)
atpGnnBcastBias[bias_TTerm, bs_, p_, d_] :=
    TUOpExpand[TUOpReshape[bias, {1, 1, d}], {bs, p, d}]

(* Batch a graph dataset into padded host arrays for the GCN: X
   (B x N x F node features), A (B x N x N row-normalised adjacency with
   self-loops, edge types merged), Mask + NNodes for the masked-mean
   pool, Y (B x 2 one-hot).  Reads the TAtpCpGraph schema (NodeFeatures
   matrix, 0-indexed Edges, NNodes). *)
atpGnnTensors[dataset_Association] := atpGnnTensors[dataset, Infinity]

(* nCap bounds the padded node dim: n = Min[nCap, max NNodes], and any
   graph with more than n nodes is truncated to its first n (features +
   self-loops capped, out-of-range edges dropped).  nCap = Infinity (the
   1-arg form) is byte-identical to the uncapped batch -- every graph has
   NNodes <= n, so no truncation fires.  Minibatched TAtpTrainGnn passes a
   finite cap so one large graph can't inflate the whole padded batch and
   memory stays O(B * nCap^2). *)
atpGnnTensors[dataset_Association, nCap_] := Module[{
    graphs = dataset["Graphs"], labels = dataset["Labels"],
    b, n, f, eff, xArr, aArr, maskArr, nNodesArr, yArr
},
    b = Length[graphs];
    If[ b === 0, Return[$Failed]];
    (* Feature width from the data (the cp-super node is always present) so
       the zero-pad row tracks the C ATP_CPG_FEAT_DIM with no magic number. *)
    f   = Length @ First @ graphs[[1]]["NodeFeatures"];
    n   = Min[nCap, Max[#["NNodes"] & /@ graphs]];
    eff = (Min[#["NNodes"], n] &) /@ graphs;
    xArr = Table[
        With[{feats = graphs[[bi]]["NodeFeatures"]},
            Table[
                If[ ni <= eff[[bi]], feats[[ni]], ConstantArray[0., f]],
                {ni, n}]],
        {bi, b}];
    aArr = Table[
        Module[{adj, rowSums, edge},
            adj = ConstantArray[0., {n, n}];
            Do[ With[{src = edge[[1]] + 1, dst = edge[[2]] + 1},
                    If[ src <= n && dst <= n,
                        adj[[src, dst]] = 1.;
                        adj[[dst, src]] = 1.]],
                {edge, graphs[[bi]]["Edges"]}];
            Do[ adj[[i, i]] = 1., {i, eff[[bi]]}];
            rowSums = Total /@ adj;
            Table[
                If[ rowSums[[i]] > 0., adj[[i]] / rowSums[[i]], adj[[i]]],
                {i, n}]],
        {bi, b}];
    maskArr = Table[
        Table[If[ ni <= eff[[bi]], 1., 0.], {ni, n}],
        {bi, b}];
    nNodesArr = N[eff];
    yArr = (If[ # == 1, {0., 1.}, {1., 0.}] &) /@ labels;
    <|
        "X" -> xArr,
        "A" -> aArr,
        "Mask" -> maskArr,
        "NNodes" -> nNodesArr,
        "Y" -> yArr,
        "N" -> n,
        "B" -> b,
        "F" -> f
    |>
]

(* The GCN forward, shared by training (params = trainable TGlorot
   weights) and inference (params = a trained model's weights as
   TTensors): R rounds of row-normalised-adjacency message passing
   (relu(A.H.W1 + H.Ws + b)), masked-mean pool, two-class readout ->
   (B, 2) logits.  Node-count agnostic: the weights are per-feature and
   the pool is masked-mean, so a model trained at one N scores graphs at
   any other N. *)
atpGnnForwardLogits[xT_, aT_, maskRowT_, nNodesT_,
    w1s_, wss_, bhs_, wout_, bout_, b_, n_, f_, hH_, rR_] :=
    Module[{h = xT, lastDim = f, ah, neighbour, self, msg, pooled3, pooled},
        Do[
            ah = atpBatchMatMul[aT, h, b, n, n, lastDim];
            neighbour = atpGnnApplyW[ah, w1s[[r]], b, n, lastDim, hH];
            self = atpGnnApplyW[h, wss[[r]], b, n, lastDim, hH];
            msg = neighbour + self + atpGnnBcastBias[bhs[[r]], b, n, hH];
            h = TReLU[msg];
            lastDim = hH,
            {r, rR}];
        pooled3 = atpBatchMatMul[maskRowT, h, b, 1, n, hH];
        pooled = ArrayReshape[
            pooled3 * TUOpRecip[TUOpExpand[nNodesT, {b, 1, hH}]],
            {b, hH}];
        pooled . wout + TUOpExpand[TUOpReshape[bout, {1, 2}], {b, 2}]
    ]

(* Defaults: Hidden 32 + Rounds 3.  The term graphs are shallow but the
   lemma corpus is small and class-skewed, so 2 rounds at width 16
   under-propagates and the rank AUC stays near chance; H = 32 / R = 3
   reliably lifts the train AUC.  See docs/ATP/ml_guidance.md section 6. *)
Options[TAtpTrainGnn] = {
    "Hidden" -> 32,
    "Rounds" -> 3,
    MaxTrainingRounds -> 300,
    "LearningRate" -> 0.01,
    "BatchSize" -> 128,
    "NodeCap" -> 64
}

(* Minibatched trainer.  Keeps the params + Adam state (m / v / b1pow /
   b2pow) persistent and runs each Adam step over a minibatch of
   "BatchSize" graphs (reshuffled each epoch), capping the node dim at
   "NodeCap" (64, matching the in-engine inference scorer).  Peak memory
   is O(BatchSize * NodeCap^2): only one minibatch's forward + backward is
   realized at a time.  Final scores for the train-AUC are read back in
   the same bounded chunks.  Uses the b1pow/b2pow TAdam form so bias
   correction tracks the live step. *)
TAtpTrainGnn[dataset_Association, opts : OptionsPattern[]] := Module[{
    graphs = dataset["Graphs"], labels = dataset["Labels"], f,
    hH, rR, lrVal, rounds, bs, nCap, nMax, nG,
    w1s, wss, bhs, wout, bout, params, ms, vs,
    fwd, lossStart, lossEnd, scores, auc, model
},
    nG = Length[graphs];
    If[ nG === 0, Return[atpFailure[TAtpTrainGnn::empty]]];
    (* the node-feature width of the data, which the engine's TAtpCpGraph sets *)
    f = Length @ First @ graphs[[1]]["NodeFeatures"];
    hH = OptionValue["Hidden"];  rR = OptionValue["Rounds"];
    lrVal  = N @ OptionValue["LearningRate"];
    rounds = OptionValue[MaxTrainingRounds];
    bs     = Min[OptionValue["BatchSize"], nG];
    nCap   = OptionValue["NodeCap"];
    nMax   = Min[nCap, Max[#["NNodes"] & /@ graphs]];
    (* persistent params, updated in place by every step *)
    w1s = Table[TGlorot[{If[ r == 1, f, hH], hH}], {r, rR}];
    wss = Table[TGlorot[{If[ r == 1, f, hH], hH}], {r, rR}];
    bhs = Table[TZeros[{hH}], {r, rR}];
    wout = TGlorot[{hH, 2}];
    bout = TZeros[{2}];
    params = Join[w1s, wss, bhs, {wout, bout}];
    ms = (TZeros[TTensorShape[#]] &) /@ params;
    vs = (TZeros[TTensorShape[#]] &) /@ params;
    (* {logits, yT} for the graphs at indices `ix`, capped at nCap and
       padded to that slice's own node count -- a fresh forward per call
       so only this slice is ever live (bounded O(|ix| * nCap^2)). *)
    fwd[ix_] := Module[{bt = atpGnnTensors[
            <|"Graphs" -> graphs[[ix]], "Labels" -> labels[[ix]]|>, nCap]},
        {atpGnnForwardLogits[
            TTensorCreate[bt["X"]],
            TTensorCreate[bt["A"]],
            TTensorCreate[ArrayReshape[bt["Mask"], {bt["B"], 1, bt["N"]}]],
            TTensorCreate[ArrayReshape[bt["NNodes"], {bt["B"], 1, 1}]],
            w1s, wss, bhs, wout, bout, bt["B"], bt["N"], f, hH, rR],
         TTensorCreate[bt["Y"]]}];
    If[ nG <= bs,
        (* Whole dataset fits one batch (memory already bounded): keep the
           fast path -- build the batch once and run `rounds` Adam steps in
           a C-side loop (no per-step re-materialize). *)
        Module[{lg = fwd[Range[nG]], logits, yT, loss, grads, lr, name},
            logits = lg[[1]];  yT = lg[[2]];
            loss = TCategoricalCrossEntropy[logits, yT];
            (* The starting loss comes from a forward of its own, so the forward the loop
               differentiates stays lazy until the loop runs (Optim.wl's adamStep: realize
               nothing before TGrad). *)
            lossStart = First[Normal @ TRealize @ (TCategoricalCrossEntropy @@ fwd[Range[nG]])];
            grads = TGrad[loss, params];
            lr = TUOpConst[lrVal];
            name = WolframInstitute`THVMLink`Private`freshTrainName[];
            WolframInstitute`THVMLink`Private`buildLoopAdam[params, grads, ms, vs, lr, name];
            TWnf @ TApp[TRef[name], TNum[rounds]];
            lossEnd = First[Normal @ TRealize @ loss];
            scores = With[{p = Normal @ TRealize @ logits}, p[[All, 2]] - p[[All, 1]]]
        ]
        ,
        (* Bigger than one batch: minibatch with the b1pow/b2pow TAdam form.
           Persistent params + Adam state; one minibatch's forward+backward
           realized per step; reshuffle each epoch; scores read back in the
           same bounded chunks. *)
        Module[{b1pow = TOnes[{1}], b2pow = TOnes[{1}], firstBatch, idx, done},
            firstBatch = Take[Range[nG], bs];
            lossStart = First[Normal @ TRealize @ (TCategoricalCrossEntropy @@ fwd[firstBatch])];
            done = 0;
            While[ done < rounds,
                idx = RandomSample[Range[nG]];
                Do[
                    If[ done >= rounds, Break[]];
                    With[{lg = fwd[idx[[bStart ;; Min[bStart + bs - 1, nG]]]]},
                        TAdam[TCategoricalCrossEntropy[lg[[1]], lg[[2]]], params,
                            ms, vs, b1pow, b2pow, "lr" -> lrVal]];
                    done += 1,
                    {bStart, 1, nG, bs}]];
            lossEnd = First[Normal @ TRealize @ (TCategoricalCrossEntropy @@ fwd[firstBatch])];
            scores = Join @@ Table[
                With[{p = Normal @ TRealize @ First @ fwd[Range[bStart, Min[bStart + bs - 1, nG]]]},
                    p[[All, 2]] - p[[All, 1]]],
                {bStart, 1, nG, bs}]
        ]
    ];
    auc = atpScorerAuc[scores, labels];
    model = <|
        "Kind" -> "GNN",
        "W1" -> (Normal @ TRealize @ # & /@ w1s),
        "Ws" -> (Normal @ TRealize @ # & /@ wss),
        "Bh" -> (Normal @ TRealize @ # & /@ bhs),
        "Wout" -> (Normal @ TRealize @ wout),
        "Bout" -> (Normal @ TRealize @ bout),
        "NMax" -> nMax,
        "Hidden" -> hH,
        "Rounds" -> rR
    |>;
    <|
        "Model" -> model,
        "TrainAUC" -> auc,
        "LossStart" -> lossStart,
        "LossEnd" -> lossEnd,
        "NPos" -> Total[labels],
        "NNeg" -> (nG - Total[labels])
    |>
]

(* Corpus overloads: prep the dataset (TAtpGraphDataset) AND train. *)
TAtpTrainGnn[theory_String, opts : OptionsPattern[]] :=
    atpTrainGnnOnCorpus[
        TAtpGraphDataset[theory, FilterRules[{opts}, Options[TAtpGraphDataset]]],
        {opts}]

TAtpTrainGnn[conjectures_List, axioms_List, opts : OptionsPattern[]] :=
    atpTrainGnnOnCorpus[
        TAtpGraphDataset[conjectures, axioms,
            FilterRules[{opts}, Options[TAtpGraphDataset]]],
        {opts}]

TAtpTrainGnn::empty = "The dataset has no graphs to train on.";
TAtpTrainGnn::noproofs = "No proof of the corpus gave a critical-pair graph to train on.";
atpTrainGnnOnCorpus[ds_Association, opts_List] := If[
    Length[ds["Graphs"]] === 0,
    atpFailure[TAtpTrainGnn::noproofs],
    Join[
        TAtpTrainGnn[ds, FilterRules[opts, Options[TAtpTrainGnn]]],
        <|"NProofs" -> ds["NProofs"]|>]]
atpTrainGnnOnCorpus[f_Failure, _] := f

(* Score a graph dataset with a trained GNN model (the "Model" from
   TAtpTrainGnn): run the same forward with the model's weights as
   constant TTensors, returning the per-graph proof-relevance score
   logit_pos - logit_neg.  This is the inference path -- used for the
   held-out (by-problem) measure and, later, the engine re-rank hook. *)
TAtpGnnScore[model_Association, dataset_Association] := Module[{bt, b, n, f, hH, rR, xT, aT, maskRowT, nNodesT, w1s, wss, bhs, wout, bout, logits, p},
    bt = atpGnnTensors[dataset];
    If[ bt === $Failed, Return[atpFailure[TAtpGnnScore::empty]]];
    b = bt["B"];  n = bt["N"];  f = bt["F"];
    hH = model["Hidden"];  rR = model["Rounds"];
    xT       = TTensorCreate[bt["X"]];
    aT       = TTensorCreate[bt["A"]];
    maskRowT = TTensorCreate[ArrayReshape[bt["Mask"], {b, 1, n}]];
    nNodesT  = TTensorCreate[ArrayReshape[bt["NNodes"], {b, 1, 1}]];
    w1s  = TTensorCreate[#] & /@ model["W1"];
    wss  = TTensorCreate[#] & /@ model["Ws"];
    bhs  = TTensorCreate[#] & /@ model["Bh"];
    wout = TTensorCreate[model["Wout"]];
    bout = TTensorCreate[model["Bout"]];
    logits = atpGnnForwardLogits[xT, aT, maskRowT, nNodesT,
        w1s, wss, bhs, wout, bout, b, n, f, hH, rR];
    p = Normal @ TRealize @ logits;
    p[[All, 2]] - p[[All, 1]]
]

(* === ENIGMA Tier 2: GNN-guided critical-pair re-rank ============== *)

(* Map a GNN proof-relevance score to a CP-queue priority: higher score
   -> lower priority (selected sooner), clamped to a safe u32 band, the
   same shape the baked-in learned scorer uses. *)
atpRerankPriority[score_] := Round[Clip[1000000. - 10000. * score, {0., 2.*^9}]]

Options[TFindProofReranked] = {
    "RerankPeriod" -> 200,
    MaxSteps -> 30000,
    "CriticalPairWeight" -> "Gt",
    "Ordering" -> "KBO",
    "AutoPrecedence" -> True,
    "QueueCap" -> 4096
}

(* Drive a proof in chunks, re-ranking the live CP queue with the GNN
   every "RerankPeriod" steps: pull the queued CPs, encode each to its
   anonymised graph, score with TAtpGnnScore, push priorities back.
   Between re-ranks the base "CriticalPairWeight" orders newly-generated
   CPs.  Returns the status string ("PROVED" / "TIMEOUT" / ...).  This is
   the inference loop that wires the Tier 2 GNN into live selection;
   completeness holds (re-ranking only permutes order + the periodic FIFO
   pick still fires). *)
TFindProofReranked[conjecture_, axioms_List, model_Association, opts : OptionsPattern[]] := Module[{
    enc = atpEncodeProblem[axioms, conjecture],
    k = OptionValue["RerankPeriod"], maxSteps = OptionValue[MaxSteps],
    cpw = Lookup[$AtpCpWeightCodes, OptionValue["CriticalPairWeight"], 3],
    ord = If[ OptionValue["Ordering"] === "LPO", 1, 0],
    ap = If[ TrueQ[OptionValue["AutoPrecedence"]], 1, 0],
    cap = OptionValue["QueueCap"],
    handle, st = 0, chunks, q, cnt, tri, seq, graphs, scores
},
    handle = $atpProofInitFn[enc["Packed"], maxSteps, enc["MaxLab"],
        cpw, ord, ap];
    If[ handle == 0, Return[atpFailure[TFindProofReranked::init]]];
    chunks = Ceiling[maxSteps / k] + 2;
    Do[
        st = $atpProofStepFn[handle, k];
        If[ st =!= 0, Break[]];
        q = Normal @ $atpProofQueuedFn[handle, cap];
        cnt = First[q];
        If[ cnt > 0,
            tri = Partition[Rest[q], 3];
            seq = tri[[All, 3]];
            graphs = MapThread[
                atpCpGraphDecode[Normal[$atpCpGraphFn[#1, #2]]] &,
                {tri[[All, 1]], tri[[All, 2]]}];
            scores = TAtpGnnScore[model,
                <|"Graphs" -> graphs, "Labels" -> ConstantArray[0, cnt]|>];
            $atpProofSetPriFn[handle, seq, atpRerankPriority /@ scores]
        ],
        {chunks}];
    $atpProofFreeFn[handle];
    atpStepBudgetStatus[st]
]

Options[TFindProofGnnReranked] = {
    "RerankPeriod" -> 200,
    MaxSteps -> 30000,
    "CriticalPairWeight" -> "Gt",
    "Ordering" -> "KBO",
    "AutoPrecedence" -> True
}

(* C-driven inference loop: push the model once, set the re-rank period on
   the persistent handle, run the saturation in a SINGLE chunk (the C
   engine re-ranks itself between selections), then free.  The GCN forward
   runs in C on thvm's tensor runtime, so the WL kernel is idle while the
   proof runs. *)
TFindProofGnnReranked[conjecture_, axioms_List, model_Association, opts : OptionsPattern[]] := Module[{
    enc = atpEncodeProblem[axioms, conjecture],
    k = OptionValue["RerankPeriod"], maxSteps = OptionValue[MaxSteps],
    cpw = Lookup[$AtpCpWeightCodes, OptionValue["CriticalPairWeight"], 3],
    ord = If[ OptionValue["Ordering"] === "LPO", 1, 0],
    ap = If[ TrueQ[OptionValue["AutoPrecedence"]], 1, 0],
    handle, st
},
    If[ TAtpSetGnnScorer[model] =!= True, Return[atpOutcome[TFindProofGnnReranked::model]]];
    handle = $atpProofInitFn[enc["Packed"], maxSteps, enc["MaxLab"],
        cpw, ord, ap];
    If[ handle == 0, TAtpSetGnnScorer[Clear]; Return[atpFailure[TFindProofReranked::init]]];
    $atpProofSetGnnPeriodFn[handle, k];
    st = $atpProofStepFn[handle, maxSteps];
    $atpProofFreeFn[handle];
    TAtpSetGnnScorer[Clear];
    atpStepBudgetStatus[st]
]

(* === Status decoder + stats Association builder =================== *)

$atpStatusName = <|0 -> "RUNNING", 1 -> "PROVED", 2 -> "REFUTED", 3 -> "TIMEOUT", 4 -> "QUEUE_EMPTY"|>

atpStatusFor[code_Integer] :=
    Lookup[$atpStatusName, code, "UNKNOWN(" <> ToString[code] <> ")"]

(* A stepping loop that ends still RUNNING has spent its MaxSteps budget. *)
atpStepBudgetStatus[code_Integer] := atpStatusFor[If[code === 0, 3, code]]

(* Build the public Status/Steps/Rules/QueueSize assoc from the
   first four entries of any runner's stats array. *)
atpStatsAssoc[stats_List] := <|
    "Status" -> atpStatusFor[stats[[1]]],
    "Steps" -> stats[[3]],
    "Rules" -> stats[[2]],
    "QueueSize" -> stats[[4]]
|>

(* === Shared problem encoder ======================================= *)

(* Apply Pattern[v, Blank[]] substitution for each bound symbol to
   a held body, returning HoldComplete[body-with-patterns].  Building
   the substitution rules via Function with HoldFirst keeps each
   bound symbol unevaluated during rule construction. *)
applyForAllSubst[hcBody_HoldComplete, vars_List] := Block[{rules},
    rules = Function[{v}, v :> Pattern[v, Blank[]], {HoldAll}] /@ vars;
    hcBody /. rules
]

(* Strip the outermost ForAll wrapper from a held equation, replacing
   each bound bare-symbol occurrence inside the body with
   Pattern[var, Blank[]].  Pass-through when there's no ForAll.
   Wrapping body in HoldComplete before /. keeps tautology shapes
   like `f[x] == f[x]` from evaluating to True before substitution
   runs. *)
forAllToPattern[axHC_HoldComplete] := Replace[axHC, {
    (* ForAll wrapping Rule / Inactive[Rule]: strip the quantifier AND
       convert to Equal in one pass (Replace runs each rule once, so
       a separate Rule->Equal rule below would never fire after the
       ForAll-strip rule consumed the input).  The pre-orient flag is
       picked up by axiomOrientationFlag on the ORIGINAL HoldComplete
       before this rewrite runs.

       Why `HoldComplete @@ Hold[Equal[a, b]]` instead of bare
       `HoldComplete[Equal[a, b]]`: the RHS of a RuleDelayed evaluates
       at match time, so writing `HoldComplete[Equal[a, b]]` collapses
       a reflexive `Equal[a, a]` to `HoldComplete[True]` before
       HoldComplete's HoldAllComplete attribute can protect it.  Apply
       via `@@` substitutes the head AFTER the inner Equal is already
       inside a Hold, so the Equal stays unevaluated and reaches the
       Pattern-substituting downstream as a proper Equal[lhs, rhs]. *)
    HoldComplete[ForAll[v_Symbol, Rule[a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]], {v}],
    HoldComplete[ForAll[Verbatim[List][vars__Symbol], Rule[a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]],
            List @@ Hold[vars]],
    HoldComplete[ForAll[v_Symbol, Inactive[Rule][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]], {v}],
    HoldComplete[ForAll[Verbatim[List][vars__Symbol],
            Inactive[Rule][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]],
            List @@ Hold[vars]],
    (* ForAll wrapping TwoWayRule / Inactive[TwoWayRule] (`a <-> b`):
       semantically an equation, just a different surface syntax.  Flag
       stays 0 -- the engine still picks the orientation via KBO. *)
    HoldComplete[ForAll[v_Symbol, TwoWayRule[a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]], {v}],
    HoldComplete[ForAll[Verbatim[List][vars__Symbol],
            TwoWayRule[a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]],
            List @@ Hold[vars]],
    HoldComplete[ForAll[v_Symbol, Inactive[TwoWayRule][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]], {v}],
    HoldComplete[ForAll[Verbatim[List][vars__Symbol],
            Inactive[TwoWayRule][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]],
            List @@ Hold[vars]],
    (* ForAll wrapping Inactive[Equal] / Inactive[Unequal]: same
       reason as Rule -- single-pass Replace would leave the Inactive
       wrapper if only the generic ForAll-strip below fired. *)
    HoldComplete[ForAll[v_Symbol, Inactive[Equal][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]], {v}],
    HoldComplete[ForAll[Verbatim[List][vars__Symbol],
            Inactive[Equal][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Equal[a, b]],
            List @@ Hold[vars]],
    HoldComplete[ForAll[v_Symbol, Inactive[Unequal][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Unequal[a, b]], {v}],
    HoldComplete[ForAll[Verbatim[List][vars__Symbol],
            Inactive[Unequal][a_, b_]]] :>
        applyForAllSubst[HoldComplete @@ Hold[Unequal[a, b]],
            List @@ Hold[vars]],
    HoldComplete[ForAll[v_Symbol, body_]] :>
        applyForAllSubst[HoldComplete[body], {v}],
    HoldComplete[ForAll[Verbatim[List][vars__Symbol], body_]] :>
        applyForAllSubst[HoldComplete[body], List @@ Hold[vars]],
    (* Inactive[Equal] / Inactive[Unequal] = FindEquationalProof's
       inert ProofObject lemma form.  Strip the Inactive wrapper so
       downstream encodeEquation's strict HoldComplete[Equal[_, _]]
       check fires.  Same `HoldComplete @@ Hold[..]` trick to keep a
       reflexive Equal from collapsing at RHS evaluation. *)
    HoldComplete[Inactive[Equal][a_, b_]] :>
        HoldComplete @@ Hold[Equal[a, b]],
    HoldComplete[Inactive[Unequal][a_, b_]] :>
        HoldComplete @@ Hold[Unequal[a, b]],
    (* Bare Rule / Inactive[Rule] (no ForAll wrapper): convert to
       Equal so encodeEquation accepts it.  The orientation flag
       was already captured by axiomOrientationFlag. *)
    HoldComplete[Rule[a_, b_]] :>
        HoldComplete @@ Hold[Equal[a, b]],
    HoldComplete[Inactive[Rule][a_, b_]] :>
        HoldComplete @@ Hold[Equal[a, b]],
    (* Bare TwoWayRule / Inactive[TwoWayRule] (`a <-> b`): an
       equation, no orientation hint. *)
    HoldComplete[TwoWayRule[a_, b_]] :>
        HoldComplete @@ Hold[Equal[a, b]],
    HoldComplete[Inactive[TwoWayRule][a_, b_]] :>
        HoldComplete @@ Hold[Equal[a, b]],
    _ :> axHC
}]

(* Inspect the raw HoldComplete-wrapped axiom (BEFORE forAllToPattern
   converts Rule to Equal) and return its orientation flag: 0 =
   equation (engine orients via KBO), 1 = pre-oriented (use lhs ->
   rhs directly).  Read off the syntactic head only -- a bare `Rule`
   or `Inactive[Rule]` (with or without a ForAll wrapper) means the
   user wants direction trust.  No HoldAll: the caller always passes
   HoldComplete-wrapped values, which already prevent inner
   evaluation, so a plain pattern match is enough. *)
axiomOrientationFlag[axHC_HoldComplete] := Replace[axHC, {
    HoldComplete[ForAll[_, Rule[_, _]]] -> 1,
    HoldComplete[ForAll[_, Inactive[Rule][_, _]]] -> 1,
    HoldComplete[Rule[_, _]] -> 1,
    HoldComplete[Inactive[Rule][_, _]] -> 1,
    _ -> 0
}]

(* Encode a single equation HoldComplete[Equal[lhs, rhs]] (or
   HoldComplete[ForAll[..., Equal[lhs, rhs]]]) into
   {term_lhs, term_rhs, state'}.  Throws "TATPError" Failure on
   shape mismatch. *)
encodeEquation[axHCRaw_HoldComplete, state_, label_] := Block[{axHC, lhs, rhs, lr, rr},
    axHC = forAllToPattern[axHCRaw];
    If[ ! MatchQ[axHC, HoldComplete[Equal[_, _]]],
        Throw[Failure["TATPParseError",
            <|"Axiom" -> label, "Reason" -> "expected `lhs == rhs`"|>],
            "TATPError"
        ]
    ];
    lhs = Extract[axHC, {1, 1}, HoldComplete];
    rhs = Extract[axHC, {1, 2}, HoldComplete];
    lr = encodeAtpTerm[lhs[[1]], state];
    rr = encodeAtpTerm[rhs[[1]], lr[[2]]];
    {lr[[1]], rr[[1]], rr[[2]]}
]

(* Fold step over axiom HoldCompletes; threads the encoder state
   and accumulates packed [lhs, rhs] term pairs. *)
encodeAxiomFold[{terms_, state_, idx_}, axHC_] := Block[{r = encodeEquation[axHC, state, idx]},
    {Join[terms, {r[[1]], r[[2]]}], r[[3]], idx + 1}
]

(* Encode the (axioms, conjecture) pair into the packed Int64 NA
   the FFI runners expect, plus everything the WL-side
   post-processors need.  Throws "TATPError" Failures on shape
   mismatch.  HoldComplete is used throughout so `a == a` doesn't
   pre-evaluate to True. *)
SetAttributes[atpEncodeProblem, HoldAll];
atpEncodeProblem[axioms_, conjecture_] :=
    atpEncodeProblem[axioms, conjecture, False];
atpEncodeProblem[axioms_, conjecture_, skolemize_] := (
    If[ ! ListQ[Unevaluated[axioms]],
        Throw[Failure["TATPParseError",
            <|"Reason" -> "axioms must be a List"|>], "TATPError"
        ]
    ];
    ensureInit[];
    atpEncodeHeld[HoldComplete /@ Unevaluated[axioms],
        HoldComplete[conjecture], skolemize]
)

(* LR side swap of one HELD axiom (WM LRSortieren storage form):
   swap Equal / Inactive[Equal] sides inside the HoldComplete, through
   an optional ForAll wrapper.  Any other shape is returned as-is. *)
atpWmSwapHeld[hc_] := Replace[hc, {
    HoldComplete[(h : Equal | Inactive[Equal])[l_, r_]] :> HoldComplete[h[r, l]],
    HoldComplete[ForAll[v_, (h : Equal | Inactive[Equal])[l_, r_]]] :> HoldComplete[ForAll[v, h[r, l]]]
}]

(* True iff the held axiom has a shape atpWmSwapHeld can swap -- the
   gate for the loader canonicalization pass (pre-oriented Rule-form
   axioms and anything exotic keep their input order). *)
atpWmSwappableQ[hc_] := MatchQ[hc,
    HoldComplete[(Equal | Inactive[Equal])[_, _]] |
    HoldComplete[ForAll[_, (Equal | Inactive[Equal])[_, _]]]]

(* Encoder core over an ALREADY-HELD axiom list (each element a
   HoldComplete[axiom]) + the held conjecture.  Split out of
   atpEncodeProblem so the WM loader canonicalization pass below can
   re-enter with a permuted held list without ever evaluating an
   axiom (`a == a` must not collapse to True).

   $atpWmIntakeApply (dynamic, set by the IntakeOrder-preset callers):
   after the first encode, ask the C SpezNormierung port
   ($atpWmIntakeOrderFn, src/atp/wm_intake.c) for WM's canonical
   intake permutation + per-axiom LR swaps on the packed wire, and
   when non-trivial re-encode ONCE from the permuted+swapped held
   axioms.  The engine-level intake hook reorders the QUEUE the same
   way in either case; this pass aligns the WL-visible axiom
   numbering and statement sides (FEQ / wmcli protocol parity).
   Applies only when every axiom is a plain (possibly ForAll-wrapped)
   equation with no pre-oriented Rule (axFlags all 0). *)
atpEncodeHeld[axHCsRawIn_List, cjHeldWhole_HoldComplete, skolemize_] := Block[{
    axHCsRaw = axHCsRawIn, axHCs, cjHCs, axTermsAndState, axTerms, st, axFlags,
    goalRes, goalTerms, axPairs, conjPairs, conjPair, n, nGoals, res
},
    n = Length[axHCsRaw];
    (* Orientation flag must be read off the ORIGINAL HoldComplete
       (before ForAll-strip / Rule->Equal conversion) so the syntactic
       Rule head is still visible.  Mapped here, not inside the fold,
       to keep the existing encodeAxiomFold signature intact. *)
    axFlags = axiomOrientationFlag /@ axHCsRaw;
    (* Normalize each axiom: strip the outermost ForAll wrapper (if
       present) and rewrite bound bare-symbol occurrences as
       Pattern[var, Blank[]]. *)
    axHCs = forAllToPattern /@ axHCsRaw;
    axTermsAndState = Fold[encodeAxiomFold, {{}, encodeAtpTermInit[], 1}, axHCs];
    axTerms = axTermsAndState[[1]];
    st = axTermsAndState[[2]];
    (* Conjecture forms: None means "no goal" (completion mode, n_goals
       0 -- the C runner saturates the axioms instead of running a goal
       check); a List is a multi-goal conjunction (every conjunct proved
       off ONE saturation, FindEquationalProof[{g1, g2}, axioms]
       parity); anything else is the single-conjecture case. *)
    cjHCs = Which[
        cjHeldWhole === HoldComplete[None],
            {},
        MatchQ[cjHeldWhole, HoldComplete[_List]],
            forAllToPattern /@ Thread[cjHeldWhole],
        True,
            {forAllToPattern[cjHeldWhole]}
    ];
    (* Skolemize: a universal conjecture is proved for an arbitrary
       fixed instance, so strip the bound variables' Pattern wrappers
       to bare constants.  KBO totally orders constants, so an
       unorientable equation (commutativity-style) becomes ordered-
       applicable to the goal -- the single-NF check then closes a
       symmetric goal the variable-keyed goal could not.  Done inside
       HoldComplete so a reflexive `f[x] == f[x]` does not collapse to
       True before encoding. *)
    If[ skolemize, cjHCs = cjHCs /. Verbatim[Pattern][v_, _] :> v ];
    nGoals = Length[cjHCs];
    (* Encode every conjunct with the SHARED encoder state so symbol
       labels stay consistent across the axioms and all goals. *)
    goalRes = Fold[
        {acc, cjHC} |-> Block[{r = encodeEquation[cjHC, acc[[2]], "conjecture"]},
            {Join[acc[[1]], {r[[1]], r[[2]]}], r[[3]]}
        ],
        {{}, st},
        cjHCs
    ];
    goalTerms = goalRes[[1]];
    st = goalRes[[2]];
    (* Extract {lhs, rhs} pairs from each (stripped) held axiom
       directly via positions {1,1}/{1,2} of
       HoldComplete[lhs==rhs].  Avoids ReleaseHold which
       auto-evaluates `a == a` axioms to True. *)
    axPairs = (
        {Extract[#, {1, 1}], Extract[#, {1, 2}]} & /@ axHCs
    );
    conjPairs = (
        {Extract[#, {1, 1}], Extract[#, {1, 2}]} & /@ cjHCs
    );
    (* "ConjPair" keeps the single-goal consumers' shape: a flat
       {lhs, rhs} when there is exactly one conjecture ({0, 0} for
       None) and the LIST of pairs for a multi-goal conjunction.
       "ConjPairs" is the uniform list-of-pairs view. *)
    conjPair = Which[
        nGoals == 0, {0, 0},
        nGoals == 1, First[conjPairs],
        True, conjPairs
    ];
    (* Wire layout: [n_goals, n, lhs_0, rhs_0, ..., lhs_{n-1},
       rhs_{n-1}, goal_lhs_0, goal_rhs_0, ..., goal_lhs_{n_goals-1},
       goal_rhs_{n_goals-1}, flag_0, ..., flag_{n-1}].  The C reader
       (atp_wire_parse in thvmlink_atp.c) takes each axiom's lhs/rhs at
       data[2 + 2*i + 0/1], goal g at data[2 + 2*n + 2*g + 0/1], and
       the per-axiom orientation flag at data[2 + 2*n + 2*n_goals + i]
       to dispatch between thvm_atp_add_equation (flag == 0) and
       thvm_atp_install_oriented_rule (flag == 1); total length
       2 + 3*n + 2*n_goals.  n_goals == 0 is completion mode.  See
       [[project_atp_oriented_rules]]. *)
    res = <|
        "Packed" -> NumericArray[
            Join[{nGoals, n}, axTerms, goalTerms, axFlags],
            "Integer64"
        ],
        "MaxLab" -> st["next_lab"],
        "State" -> st,
        "AxPairs" -> axPairs,
        "AxFlags" -> axFlags,
        "ConjPair" -> conjPair,
        "ConjPairs" -> conjPairs,
        "AxHCsRaw" -> axHCsRaw,
        "ConjHCRaw" -> Which[
            nGoals == 0, HoldComplete[None],
            ! skolemize, cjHeldWhole,
            nGoals == 1, First[cjHCs],
            True, cjHCs
        ]
    |>;
    (* WM loader canonicalization pass (see the header comment).  Runs
       at most once: the re-entry clears the dynamic flag. *)
    If[ TrueQ[$atpWmIntakeApply] && n > 0 && VectorQ[axFlags, # === 0 &] &&
            AllTrue[axHCsRaw, atpWmSwappableQ],
        Block[{$atpWmIntakeApply = False, wmRaw, order, swaps, permuted},
            wmRaw = Quiet @ Check[Normal @ $atpWmIntakeOrderFn[res["Packed"]], $Failed];
            If[ ListQ[wmRaw] && Length[wmRaw] === 1 + 2 n && wmRaw[[1]] === n,
                order = wmRaw[[2 ;; n + 1]] + 1;
                swaps = wmRaw[[n + 2 ;;]];
                If[ order =!= Range[n] || Max[swaps] === 1,
                    permuted = MapThread[
                        {hc, sw} |-> If[ sw === 1, atpWmSwapHeld[hc], hc],
                        {axHCsRaw, swaps}][[order]];
                    res = atpEncodeHeld[permuted, cjHeldWhole, skolemize]
                ]
            ]
        ]
    ];
    res
]

(* === TATP[] WL surface ============================================ *)

(* HoldAll: WL evaluates `a == a` to True before reaching us; we
   need the syntactic Equal[lhs, rhs] form to destructure. *)
SetAttributes[TATP, HoldAll];
Options[TATP] = {
    MaxSteps -> 64,
    Witness -> {},
    AllWitnesses -> False,
    MaxDepth -> 8,
    MaxWitnesses -> 16
};

(* Resolve one Witness entry to its {name, id} pair using the
   encoder state.  Throws on names not present in axioms. *)
witnessPair[w_, state_Association] := Block[{wn, wid},
    If[ ! MatchQ[w, Verbatim[Pattern][_Symbol, Blank[]]],
        Throw[Failure["TATPParseError",
            <|"Reason" -> "Witness entries must be `x_` patterns"|>],
            "TATPError"]
    ];
    wn = Replace[w, Verbatim[Pattern][s_Symbol, Blank[]] :> SymbolName[Unevaluated[s]]];
    wid = Lookup[state["var"], wn, $Failed];
    If[ wid === $Failed,
        Throw[Failure["TATPParseError",
            <|"Reason" -> "Witness var `" <> wn <> "` not present in axioms / conjecture"|>],
            "TATPError"]
    ];
    {wn, wid}
]

(* Map all Witness specs to {names, ids}. *)
atpResolveWitnessIds[witnessSpec_List, state_Association] := Block[{pairs = Map[witnessPair[#, state] &, witnessSpec]},
    {pairs[[All, 1]], pairs[[All, 2]]}
]

(* File-form dispatch (.pr file). *)
TATP::nofile = "The problem file `1` does not exist.";
TATP[File[path_String], OptionsPattern[]] /; ! FileExistsQ[path] := atpFailure[TATP::nofile, path]
TATP[File[path_String], OptionsPattern[]] := Catch[
    Block[{stats},
        ensureInit[];
        stats = Normal @ $atpRunFileFn[path, OptionValue[MaxSteps]];
        atpStatsAssoc[stats]
    ],
    "TATPError"
]

(* Universal goal: just status + stats. *)
tatpUniversal[enc_, maxSteps_] := Block[{stats = Normal @ $atpRunFn[enc["Packed"], maxSteps, enc["MaxLab"]]},
    atpStatsAssoc[stats]
]

(* Single-witness narrow: one binding per witness name. *)
tatpWitness[enc_, maxSteps_, witnessSpec_List] := Block[{names, ids, stats, witnessVals, witnessAssoc},
    {names, ids} = atpResolveWitnessIds[witnessSpec, enc["State"]];
    stats = Normal @ $atpRunExistFn[enc["Packed"], maxSteps, enc["MaxLab"], ids];
    witnessVals = stats[[5 ;; 4 + Length[ids]]];
    witnessAssoc = AssociationThread[Symbol /@ names -> witnessVals];
    Append[atpStatsAssoc[stats], "Witness" -> witnessAssoc]
]

(* Multi-witness: saturate then narrow_all. *)
tatpAllWitnesses[enc_, maxSteps_, witnessSpec_, maxDepth_, maxWitnesses_] := Block[{names, ids, stats, nFound, k, witnessRows, witnessAssocs},
    {names, ids} = atpResolveWitnessIds[witnessSpec, enc["State"]];
    stats = Normal @ $atpRunAllFn[enc["Packed"], maxSteps, enc["MaxLab"], ids, maxDepth, maxWitnesses];
    nFound = stats[[5]];
    k = Length[ids];
    witnessRows = If[ nFound > 0 && k > 0, Partition[stats[[6 ;; 5 + nFound * k]], k], {}];
    witnessAssocs = Table[AssociationThread[Symbol /@ names -> ws], {ws, witnessRows}];
    Append[atpStatsAssoc[stats], "Witnesses" -> witnessAssocs]
]

(* Single non-list axiom: auto-wrap to a 1-element list, same shape
   as the TFindProof single-axiom wrap.  TATP is HoldAll so pattern
   matching doesn't evaluate; the wrap re-dispatches the held form. *)
TATP[axiom : (_Equal | _Unequal | _ForAll | Inactive[Equal][_, _] | Inactive[Unequal][_, _]), conjecture_, opts : OptionsPattern[]] :=
    TATP[{axiom}, conjecture, opts];

TATP[axioms_, conjecture_, OptionsPattern[]] := Catch[
    Block[{
        enc = atpEncodeProblem[axioms, conjecture],
        witnessSpec = OptionValue[Witness],
        maxSteps = OptionValue[MaxSteps]
    },
        Which[
            Length[witnessSpec] === 0,
                tatpUniversal[enc, maxSteps],
            OptionValue[AllWitnesses],
                tatpAllWitnesses[enc, maxSteps, witnessSpec,
                    OptionValue[MaxDepth], OptionValue[MaxWitnesses]],
            True,
                tatpWitness[enc, maxSteps, witnessSpec]
        ]
    ],
    "TATPError"
]

(* === TFindProof ========================================= *)

(* Method-option vocabulary.  The completion suboptions map onto the
   C engine's runtime knobs (thvm_atp_set_cp_weight_mode /
   thvm_atp_set_lpo / atp_auto_precedence / thvm_atp_set_use_mnf),
   threaded through cEngineProof as the
   {cpWeight, ordering, autoPrec, useMnf} tuple.

   "CriticalPairWeight" -- Waldmeister ClasHeuristics CP-selection
     weight (which pending critical pair to process next):
       "Add"  CH_AddWeight  (bare wl+wr symbol-count sum)
       "Max"  CH_MaxWeight
       "Ord"  CH_OrdWeight
       "Gt"   CH_GtWeight    (ordering-directed; engine default)
       "Mix"  CH_MixWeight   "Mix2" CH_MixWeight2
       "Unif" CH_Unifikationsmass
       Automatic -> engine default (Gt).
   "Ordering" -- reduction ordering: "KBO" (default) | "LPO" |
     Automatic (-> KBO).
   "AutoPrecedence" -- True/Automatic = Waldmeister structure-driven
     precedence (PhilMarlow port), False = identity precedence. *)
$AtpCpWeightCodes = <|
    "Add" -> 0,
    "Max" -> 1,
    "Ord" -> 2,
    "Gt" -> 3,
    "Mix" -> 4,
    "Mix2" -> 5,
    "Unif" -> 6,
    "Goal" -> 7,
    "CPinGoal" -> 7,
    "Twee" -> 8,   (* Twee KB-completion asymmetric weight (Smallbone),
                     biases toward CPs whose smaller side is small;
                     ported from src/Twee/CP.hs Twee.CP.score. *)
    "Learned" -> 9,
    "ConjSym" -> 10,  (* E ConjectureSymbolWeight (HEURISTICS/
                         che_funweights.c::ConjectureSymbolWeightInit).
                         Walks both sides; CTR nodes whose head symbol
                         appears in the conjecture get weight 1, others
                         get weight 4 (E's fweight=4 vs conj_fweight=1
                         penalty).  Cheap symbol-set biasing toward
                         goal-relevant CPs -- a poor man's "Goal" mode
                         that does not need structural matching. *)
    "Diversity" -> 11, (* E DiversityWeight (HEURISTICS/
                         che_diversityweight.c::DiversityWeightCompute).
                         base + #distinct CTR labels + #distinct FVR
                         ids.  Penalizes CPs whose sides drag in many
                         unrelated symbols / variables -- favors
                         structurally compact CPs.  Linear shape
                         (E's fdiff1=1, fdiff2=0, vdiff1=1, vdiff2=0). *)
    "RelLevel" -> 12,  (* E RelevanceLevelWeight (HEURISTICS/
                         che_funweights.c::RelevanceLevelWeightInit +
                         init_relevance_vector).  N-level scoring:
                         each CTR symbol gets its BFS distance from the
                         conjecture through the "co-occurs-in-an-axiom"
                         relation, capped at ATP_REL_LEVEL_MAX = 8.  A
                         node's weight is 1 + sym_level[label]; remote
                         symbols (unreachable) collapse to level MAX+1.
                         Variable nodes weight 1.  Deeper goal-
                         relevance bias than ConjSym (the 1-level
                         analog). *)
    "Staggered" -> 13, (* E StaggeredWeight (HEURISTICS/
                         che_varweights.c::StaggeredWeightCompute).
                         base_weight / max(1, max_axiom_weight / 2).
                         Buckets CPs by integer stagger group; within a
                         bucket the insertion-age tie-break picks
                         oldest-first. *)
    "WMQ" -> 14,       (* Waldmeister -auto (Automodus/StdS) CP measure:
                         weight = S^2 + S - 1, S = total symbol count of the
                         CP.  DERIVED exactly from wmcli -a4 verbose weights
                         on WolframAxioms/OrAssociativity (S->w: 14->209,
                         26->701, 30->929).  Depends ONLY on total size S,
                         not the l/r split -> structurally-close CPs share a
                         weight bucket and the cp_seq FIFO age tie-break
                         decides, matching WM's best-first (fixes the OrAssoc
                         rule-52 compound-vs-collapser selection where Mix's
                         split-aware g factor over-distinguishes same-S CPs). *)
    Automatic -> -1
|>;

TFindProof::badmethod =
    "Unrecognized Method `1`; using Automatic (completion).";
TFindProof::badcpw =
    "Unrecognized \"CriticalPairWeight\" `1`; using engine default.";
TFindProof::dropax =
    "Axiom-relevance filter (mode `2`) dropped axiom(s) keyed on \
symbol set(s) `1` as irrelevant to the conjecture.  Mode \"Safe\" is \
sound and completeness-preserving (the symbols are private to the \
dropped axiom and occur on both sides, so it cannot enter a proof of \
this goal); modes \"Connected\" and \"SInE\" are heuristics and may \
drop a needed axiom.  Inspect with TRelevantAxioms, or set \
\"AxiomRelevance\" -> None in Method to keep every axiom.";
TFindProof::badrel =
    "Unrecognized \"AxiomRelevance\" `1`; using \"Safe\".";
TFindProof::badorient =
    "Pre-oriented axiom `1` has variables on the right-hand side not \
present on the left -- the rewrite would introduce fresh variables \
and may loop the rewriter.  Use `lhs == rhs` instead, or rewrite the \
axiom so vars(rhs) is a subset of vars(lhs).  The rule was installed \
anyway; downstream behavior is undefined.";

(* parse a Method spec into {cpWeight, ordering, autoPrec, useMnf} ints
   for cEngineProof.  Automatic = Mix2 critical-pair weight
   (CH_MixWeight2, g*10 + (wl+wr)), KBO, identity precedence, MNF off.
   Mix2 reaches the proof far sooner than the engine's bare GT default
   on the harder associativity / cross-axiom Boolean theorems (e.g.
   MeredithAxioms AndAssociativity: ~7s under Mix2 vs ~60s under GT)
   while leaving the easy cases and atp.wlt unchanged.  Auto-precedence,
   LPO, and MNF change the search globally, so they stay opt-in via
   explicit Method suboptions / "GoalDirected".

   useMnf = the 4th element flips the runtime MNF goal-directed front
   search (thvm_atp_set_use_mnf).  The paclet dylib always compiles MNF
   in (WL_ATP_MNF), so "GoalDirected" asks the engine to run the
   bidirectional collision search alongside completion, the only detector
   that closes a symmetric goal whose two sides never share a single
   normal form. *)
(* "MaxWeight" -> n (Waldmeister MaxWeight): drop critical pairs whose
   combined term weight exceeds n; 0 / Automatic = unbounded. *)
atpMaxWeightOpt[o_Association] := With[{w = Lookup[o, "MaxWeight", 0]},
    If[ IntegerQ[w] && w > 0, w, 0]];
(* "GoalInterleave" -> n: every n-th CP selection is a goal-directed
   (CPinGoal) pick; the rest use the chosen weight.  0/Automatic = off. *)
atpGoalInterleaveOpt[o_Association] := With[{n = Lookup[o, "GoalInterleave", 0]},
    If[ IntegerQ[n] && n > 0, n, 0]];
(* "GroundJoin" -> True: drop ground-joinable critical pairs (a sound
   Martin-Nipkow / Twee redundancy criterion -- every ground instance of
   the CP joins, so it adds nothing).  False/Automatic = off. *)
atpGroundJoinOpt[o_Association] := Switch[Lookup[o, "GroundJoin", Automatic],
    True, 1, False | Automatic, 0, _, 0];
(* "SelectionRatio" -> n (Waldmeister CPdimension / YFiles Schrittweiten):
   1 FIFO (oldest-CP) pick per n CP selections, the rest by weight.  The
   fairness lever against smallest-weight starvation.  0/Automatic keeps
   the engine default (11); Waldmeister also uses 50/100/200. *)
atpSelectionRatioOpt[o_Association] := With[{n = Lookup[o, "SelectionRatio", 0]},
    If[ IntegerQ[n] && n > 0, n, 0]];
(* "AutoMaxWeight" -> b: a growing CP-weight bound (base b + 2*deepest-
   rule-weight) that defers over-weight critical pairs to a stash and
   force-drains them when the active queue empties.  Keeps the CP queue
   small (measured ~3.5x) WITHOUT losing completeness (nothing is dropped).
   0/Automatic = off. *)
atpAutoMaxWeightOpt[o_Association] := With[{b = Lookup[o, "AutoMaxWeight", 0]},
    If[ IntegerQ[b] && b > 0, b, 0]];
(* ENIGMA "coop": interleave the primary CP weight (e.g. the learned
   scorer) with a hand-tuned SECONDARY weight, the WM CPdimension d=1
   mechanism (thvm_atp_set_w2).  "CoopWeight" -> a CriticalPairWeight name
   names the secondary (default Automatic = -1 = off); "CoopRatio" -> n
   makes every n-th selection use the secondary instead of the primary.
   Pairing a "Learned" primary with a "Gt" secondary mirrors real ENIGMA,
   which selects cooperatively with the base heuristic, not by the model
   alone.  Note: the secondary uses the engine's structural weight base,
   so naming "Learned" here is a no-op (it is not the learned scorer). *)
atpCoopWeightOpt[o_Association] := Lookup[$AtpCpWeightCodes,
    Lookup[o, "CoopWeight", Automatic], -1];
atpCoopRatioOpt[o_Association] := With[{n = Lookup[o, "CoopRatio", 0]},
    If[ IntegerQ[n] && n > 0, n, 0]];
(* "RandomRatio" -> n: Vampire-style random CP-selection.  When n > 0,
   every n-th CP selection picks a uniformly-random queued CP via a
   deterministic xorshift64 stream (seedable via "RandomSeed").  Default
   0 = off, engine byte-identical.  Mirrors Vampire's `random_seed=...`
   portfolio entries; trajectory differs from heap-min so portfolios
   can sample paths the weight-greedy walk misses. *)
atpRandomRatioOpt[o_Association] := With[{n = Lookup[o, "RandomRatio", 0]},
    If[ IntegerQ[n] && n > 0, n, 0]];
(* "RandomSeed" -> u64: deterministic seed for "RandomRatio".  0 picks a
   fixed nonzero default; runs under a given seed are reproducible. *)
atpRandomSeedOpt[o_Association] := With[{s = Lookup[o, "RandomSeed", 0]},
    If[ IntegerQ[s], s, 0]];
(* "KboWeightScheme" -> "InvPrecedence": derive per-symbol KBO weights
   from the just-computed precedence (max_prec - prec + 1).  Mirrors
   Vampire `kws=inv_precedence` -- frequent operators (high precedence
   under sp=reverse_frequency) get LOW weight, so the KBO ordering's
   weight and precedence components reinforce rather than fight.
   Default 0 = off (uniform-1 weights, engine byte-identical). *)
atpKboWeightSchemeOpt[o_Association] :=
    Switch[Lookup[o, "KboWeightScheme", Automatic],
        "InvPrecedence", 1, False | Automatic, 0, _, 0];
(* "RHSInterreduce" -> True: Waldmeister IR_InterreduktionRechts in the
   -irrp default "modify rule" mode -- when a new fact touches an
   oriented rule's RHS, that RHS is brought to full R+E normal form IN
   PLACE (no requeue); an unorientable equation with a reducible RHS
   face is dropped and re-queued (GMInterred).  Keeps R fully reduced
   so the CP set stays small.  True/Automatic-when-Waldmeister = on;
   the engine default (and other methods) leave it off. *)
atpRHSInterreduceOpt[o_Association] := Switch[Lookup[o, "RHSInterreduce", Automatic],
    True, 1, False | Automatic, 0, _, 0];
(* "UnfailingCP" -> True: superpose BOTH faces of every unorientable
   equation (unfailing completion's completeness requirement).  True =
   on; False/Automatic = off (the default lhs-only overlap). *)
atpUnfailingCPOpt[o_Association] := Switch[Lookup[o, "UnfailingCP", Automatic],
    True, 1, False | Automatic, 0, _, 0];
(* "LazyNormalize" -> True: Waldmeister KPBehandelt CP treatment
   (KPVerwaltung.c:439-467 under the lohntSichBehandlung < 50 raw-size
   gate): a small CP gets the doR-only generation-time normalize +
   joined-drop and queues on its treated form; a CP at-or-above the
   gate is queued RAW -- untreated, weighed on the raw pair -- with the
   joinability verdict deferred to selection time.  Engine-side lever
   thvm_atp_set_use_lazy_normalize; the push site is
   atp_push_cps_traced in src/atp/_.c.
   IMPORTANT MEMORY CAVEAT (see [[project_lazy_normalize_memory_blowup]]):
   the raw >= 50 class stores larger (over-deep) queued forms, so on a
   saturating workload the queue can grow unboundedly.  The raw class
   deliberately BYPASSES the AutoMaxWeight deferral stash (WM buries it
   in the heap where the FIFO dimension still reaches it), so the
   effective leashes are periodic `CPSetInterreduce -> True` (the
   KPV_KPMengeInterreduzieren sweep that drops joinable CPs) or the
   lossy `MaxWeight -> n` hard cap (the WM -mw analog, applied to the
   raw weight).  Without either, a hard residual will OOM the kernel.
   When set, this dispatcher emits a TFindProof::lazyunsafe warning but
   proceeds. *)
atpLazyNormalizeOpt[o_Association] := Switch[Lookup[o, "LazyNormalize", Automatic],
    True, (
        If[ (Lookup[o, "CPSetInterreduce", Automatic] === Automatic
                || Lookup[o, "CPSetInterreduce", Automatic] === False)
            && Lookup[o, "MaxWeight", Automatic] === Automatic,
            Message[TFindProof::lazyunsafe]];
        1),
    False | Automatic, 0, _, 0];
(* `backticks` are StringForm slots in WL Messages; quote names with '
   instead so the StringForm::sfr noise doesn't fire on every call. *)
TFindProof::lazyunsafe =
    "LazyNormalize -> True without CPSetInterreduce -> True or a MaxWeight cap is unbounded: the raw-queued (>= 50 symbol) CP class can grow until the kernel OOMs on a saturating workload.  It bypasses AutoMaxWeight by design (WM KPBehandelt raw queuing); pair with 'CPSetInterreduce -> True' or 'MaxWeight -> 20'.";
(* "CPSetInterreduce" -> True: Waldmeister KPV_KPMengeInterreduzieren --
   periodically re-normalize the whole CP queue against the full rule set,
   deleting CPs that became joinable and reweighting the rest, so the
   heap-min selection tracks live, irreducible CPs.  True = on; the engine
   default (and other methods) leave it off. *)
atpCPSetInterreduceOpt[o_Association] := Switch[Lookup[o, "CPSetInterreduce", Automatic],
    True, 1, False | Automatic, 0, _, 0];
(* "Connectedness" -> True: Bachmair-Dershowitz connectedness CP deletion
   (Twee section 6.2) -- drop a critical pair whose two sides join through
   intermediate terms STRICTLY BELOW the peak in the reduction order.  A
   sound generation-cut redundancy criterion (stronger than trivial
   joinability): such a CP is a consequence of smaller overlaps, so it adds
   nothing.  True = on; False/Automatic = off (engine byte-identical). *)
atpConnectednessOpt[o_Association] := Switch[Lookup[o, "Connectedness", Automatic],
    True, 1, False | Automatic, 0, _, 0];
(* "Precedence" -> {sym1, sym2, ...} (highest-to-lowest symbol names) or
   "SkolemHighest" -> True: an explicit reduction-ordering precedence,
   resolved against the engine's symbol labels in cEngineProof
   (atpPrecedenceArray).  Mirrors Waldmeister's `p > q > nand` ORDERING
   block.  None/Automatic/absent = the chosen default (identity or
   AutoPrecedence), keeping the engine byte-identical. *)
atpPrecedenceOpt[o_Association] := Block[{p, sk},
    sk = Lookup[o, "SkolemHighest", Automatic];
    If[ sk === True, Return["SkolemHighest"]];
    p = Lookup[o, "Precedence", Automatic];
    Which[
        ListQ[p], p,
        p === "SkolemHighest", "SkolemHighest",
        True, None]];
(* "SymbolWeights" -> {sym1 -> w1, ...} | <|sym1 -> w1, ...|>: an
   explicit per-symbol KBO weight map.  Waldmeister `SymbolGewichte`
   port (CLAS/SymbolGewichte.c).  Resolved against engine labels in
   cEngineProof (atpSymbolWeightsArray).  Absent / None / Automatic =
   the uniform-1 default (engine byte-identical). *)
atpSymbolWeightsOpt[o_Association] :=
    Replace[Lookup[o, "SymbolWeights", None],
        Automatic -> None];
(* "VarWeight" -> n: per-variable KBO weight override (default 1).
   Mirrors Waldmeister `-w VAR=N`.  Engine byte-identical when absent
   or set to <= 0 (the bridge clamps to default 1 in that case). *)
atpVarWeightOpt[o_Association] :=
    Replace[Lookup[o, "VarWeight", 0], Automatic -> 0];
(* "FreeVarInstance" -> True | False | Automatic: Waldmeister
   RechtsUnfreiErzeugen (FVI) -- when an unorientable equation is added
   to R, also push a grounded sibling that substitutes the engine-
   reserved minimal constant (cAtp1) for every free RHS variable
   absent from the LHS.  Required to crack the FVI-gated theorems
   (ExcludedMiddle, Noncontradiction, EqualityOfInverses) under
   Method->"Waldmeister".  True forces on (use
   Method->{"Waldmeister", "FreeVarInstance" -> True} for the standard
   FVI Waldmeister path).  False forces off.
   Automatic also forces off on plain "Waldmeister" (matching the
   OK_OK baseline byte-for-byte); a future autotuner may turn this on
   when atpAxiomsNeedFvi fires and the in-budget trajectory shift is
   measured-safe per axiom class. *)
atpFreeVarInstanceOpt[o_Association] := Switch[Lookup[o, "FreeVarInstance", Automatic],
    True, 1, False | Automatic, 0, _, 0];

(* "UseImplicitCp" -> True/False: deferred-CP (implicit_pair) storage
   path.  Functional end-to-end (push/select/IR routed) but OPT-IN:
   flipping the WM presets measures 2.8x steps and +55% wall on the
   mccune probe (PROVED both ways) and RAISES peak RSS (+17% mccune,
   2.13x AndAssoc) -- the 20B descriptor saving is swamped by implicit
   slots pinning their raw overlap terms via the trace GC root plus a
   ~2x larger live queue from losing queue-vs-queue subsumption.
   Default Automatic / False -> 0. *)
atpImplicitCpOpt[o_Association] := Switch[Lookup[o, "UseImplicitCp", Automatic],
    True, 1, False | Automatic, 0, _, 0];

(* "DemoteOnLhsSimplify" -> True | False: Waldmeister-faithful
   interreduction-victim demotion (KPV_IROpferBehandeln,
   INF/KPVerwaltung.c:514-528, drained by IR_PufferAuslesen,
   INF/Interreduktion.c:387-392).  When a newly-added rule OR
   unorientable equation simplifies an existing rule's side, the rule
   leaves R immediately (so the new fact's critical pairs never
   overlap it) but re-enters the passive queue only AFTER the new
   fact's CPs are generated, with its ORIGINAL sides, a fresh
   heuristic weight, and a fresh FIFO age -- plus WM's KPBehandelt
   `-kg r` treatment (combined-size < 50 gate, oriented-rules-only
   renormalize, joined victims discarded).  False/off keeps the legacy
   behavior: the slice-reduced pair re-queues during interreduction
   (engine byte-identical).  On in the "Waldmeister" preset -- it
   closes the McCune-II selection-4 trajectory fork against wmcli. *)
atpWmDemoteOpt[o_Association] := Switch[Lookup[o, "DemoteOnLhsSimplify", Automatic],
    True, 1, False | Automatic, 0, _, 0];

(* "OrphanMurder" -> True | False: Waldmeister's orphan layout (-ocrit,
   default ON in WM; INF/KPVerwaltung.c:535-556 selectNonOrphan + the
   per-rule lebtNoch liveness bit).  True selects WM's layout: a queued
   CP whose parent rule was interreduced away is discarded lazily at
   selection time (for free, no queue sweep), and the eager
   interreduce-time queue sweep -- a thvm extra WM does not have, which
   changes live-queue composition (heap size, FIFO ages) -- is gated
   OFF.  Requeued interreduction victims (TRACE_SIMPLIFY entries) are
   never orphaned, matching WM's NULL-parent = alive convention.
   False/Automatic keeps the legacy layout (eager sweep ON, lazy
   discard OFF), engine byte-identical.  On in the "Waldmeister"*
   presets. *)
atpOrphanMurderOpt[o_Association] := Switch[Lookup[o, "OrphanMurder", Automatic],
    True, 1, False | Automatic, 0, _, 0];

(* "PopSubsume" -> True | False: Waldmeister's -ks "s" stage (the
   default CP treatment after selection is "r:e:s:p",
   RUN/Parameter.c:407; the branch is KPV_Select,
   INF/KPVerwaltung.c:667).  A popped CP whose R+E-normalized pair is
   UNORIENTABLE (WM Unvergleichbar) and subsumed by an existing
   unorientable equation is dropped before orientation.  Subsumption
   (SS_TermpaarSubsummiertVonGM, INF/Subsumption.c:91): the pair -- or
   the subpair reached by stripping the common context along the unique
   differing-subterm path -- is an instance of an E-member under one
   substitution covering both sides, in either orientation.
   False/Automatic keeps the legacy behavior (no pop-time subsumption,
   engine byte-identical).  On in the "Waldmeister"* presets. *)
atpPopSubsumeOpt[o_Association] := Switch[Lookup[o, "PopSubsume", Automatic],
    True, 1, False | Automatic, 0, _, 0];

(* "ESetSubsume" -> True | False: Waldmeister's E-set subsumption on
   new-equation entry (GMSubsummierenMitGleichung,
   INF/Interreduktion.c:251-274, run unconditionally from
   IR_InterreduktionLinks :371-373 for every non-rule new fact).  A
   new unorientable equation destroys every existing E-member it
   subsumes (SS_TermpaarSubsummiertTermpaar, Subsumption.c:104-110:
   one substitution covering both sides, either pattern orientation,
   context-stripping descent) -- twin included, with no requeue and
   no CP made.  False/Automatic keeps the legacy behavior (no E-vs-E
   subsumption, engine byte-identical).  On in the "Waldmeister"*
   presets. *)
atpESetSubsumeOpt[o_Association] := Switch[Lookup[o, "ESetSubsume", Automatic],
    True, 1, False | Automatic, 0, _, 0];

(* "QueueSubsume" -> True | False: push-time queue-vs-queue
   subsumption (atp_cp_queue_subsumed) -- a freshly-generated CP that
   is a substitution instance of an already-QUEUED CP (either side
   order) is dropped before reaching the heap.  thvm-native filter
   with NO Waldmeister counterpart: WM's recentCPinsert
   (INF/KPVerwaltung.c:383-417) queues every treated survivor straight
   into the heap (SS_TermpaarSubsummiertTermpaar's only set-level
   caller is the E-set sweep, Interreduktion.c:262, never the passive
   queue), and every insert consumes a w2 = ++CPNr FIFO age, so the
   filter shifts every later CP's age relative to WM.
   True/Automatic keeps the historical thvm engine (filter on);
   False = WM-exact queue composition, set in the "Waldmeister"*
   presets. *)
atpQueueSubsumeOpt[o_Association] :=
    Switch[Lookup[o, "QueueSubsume", Automatic],
        False, 0, True | Automatic, 1, _, 1];

(* "EmissionOrder" -> True | False: Waldmeister CP-emission ORDER
   (src/atp/wm_order.c).  WM assigns each queued CP a FIFO age
   w2 = ++CPNr in EMISSION order, and the heap breaks equal-weight
   ties on it; the mirror sorts each new fact's CP batch into WM's
   emission order (U1_KPsBildenZuFaktum phase walk: toplevel overlaps
   per new-face subterm in preorder, then eTT overlaps in DSBaum
   LEAF-LIST order -- depth classes, insert-after-head) before
   pushing.  Closes the McCune-II equal-weight FIFO-tie residual
   (selection-sequence identity 118/118 vs wmcli).  False/Automatic =
   off (engine byte-identical); True set in the "Waldmeister"*
   presets. *)
atpEmissionOrderOpt[o_Association] :=
    Switch[Lookup[o, "EmissionOrder", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "IntakeOrder" -> True | False: Waldmeister loader-level axiom
   canonicalization + intake semantics (src/atp/wm_intake.c).  WM's
   spec loader canonically SORTS the initial equation set
   (SpezNormierung: symbol order -> per-equation side order -> variable
   renumber -> equation sort, WASIC/SpezNormierung.c:758-791) and the
   `-clas` default initial=ultimate (RUN/Parameter.c:165-167) stamps
   every axiom w1 = minimalWeight() = INT32_MIN with w2 = ++CPNr in
   SORTED order (CLAS/NewClassification.c:315-330), so axioms pop
   FIRST, in canonical-sort FIFO order; thvm popped them by computed
   weight, interleaved with early CPs.  False/Automatic = off (engine
   byte-identical); True set in the "Waldmeister"* presets. *)
atpIntakeOrderOpt[o_Association] :=
    Switch[Lookup[o, "IntakeOrder", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "MixmostNF" -> True | False: Waldmeister normal-form STRATEGY
   (src/atp/ft_norm.c).  WM's `-nf` default "mixmost"
   (RUN/Parameter.c:418-419; NF/NFBildung.c:349-377) re-reduces a
   reduced position to a LOCAL fixpoint and then re-tries only the
   ancestors along the path -- never a rescan from the root (thvm's
   legacy walk = WM's "outermost") -- and the Regelbaum retrieval
   order (MO_RegelGefunden, INF/MatchOperationen.c:565-651) fires the
   most-specific pattern when several rules match one position.  On a
   non-confluent mid-completion R the strategies reach different
   normal forms, deciding generation-time CP join verdicts -- the
   duplicate-CP multiplicity alignment class (WM queues a copy thvm
   joined away: McCune EqualityOfInverses, HigmanNeumann
   Associativity).  False/Automatic = off (engine byte-identical);
   True set in the "Waldmeister"* presets. *)
atpMixmostNfOpt[o_Association] :=
    Switch[Lookup[o, "MixmostNF", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "BackwardGroundJoin" -> True | False: Waldmeister's -gj backward
   ground-joinability sterilization
   (RueckwaertsGrundzusammenfuehrbarkeit, INF/Hauptkomponenten.c:
   260-306, run at the end of ArbeitsAufnahme :329 AFTER CP
   generation).  After every new fact, each existing rule/equation is
   re-tested for ground joinability against the extended system (the
   victim excluded from rewriting, its maximal face(s) root-protected
   by the strict-encompassment Dreieck gate); a fact shown joinable is
   sterilized per the compiled GZ_ZSFB_BEHALTEN=1: it stays in R/E for
   rewriting but forms no further CPs and its queued CPs are orphaned
   (KPV_KillParent).  The same flag runs WM's forward fact test at
   creation (RUndEVerwaltung.c:182-183/:457-460), which also shields
   A/C/extended-C shaped facts (PROTECT_3_PERMS -> GZ_wertvoll).
   False/Automatic = off, matching the WM CLI default (-gj defaults
   FALSE, RUN/Parameter.c:317, and no strategy table enables it), so
   the "Waldmeister"* presets do NOT set it -- the faithful default is
   OFF on both sides. *)
atpBwdGroundJoinOpt[o_Association] :=
    Switch[Lookup[o, "BackwardGroundJoin", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* === Waldmeister CP-generation filter knobs (KPFilterErgaenzen,
   INF/Unifikation1.c:1947-2014).  Each is a default-OFF WM CLI flag
   (the unconfigured .pr Orkus run leaves them inactive), so the engine
   default + the "Waldmeister"* presets stay byte-identical with all of
   these off.  Exposed for full WM-knob coverage. === *)

(* "Einsstern" -> True | False: WM -einsstern CP filter
   (EinsSternUeberlappung, INF/Unifikation1.c:1039-1055 via
   AnEinsSternIn :1028-1036).  Keep a CP only if its overlap position
   lies on the "1*" leftmost-argument spine of the overlapped LHS (the
   filter descends from the root taking the first subterm repeatedly
   until it reaches the overlap position).  Live CP-gen gate: True
   restricts critical-pair generation.  False/Automatic = off (WM's
   -einsstern default, RUN/Parameter.c:250); NOT in the "Waldmeister"*
   presets. *)
atpEinssternOpt[o_Association] :=
    Switch[Lookup[o, "Einsstern", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "NoOverlapBelowSkolem" -> True | False: WM -nusfu CP filter
   (NusfUeberlappung, Unifikation1.c:1082-1090 via Nusfu :1063-1079).
   Skip overlap positions that lie physically below a skolem-function
   symbol on the overlapped LHS.  Skolem functions only arise from
   existential-conjecture skolemization, so on the ground-goal corpus no
   symbol is a skolem and the filter is inert (a no-op even when on).
   False/Automatic = off (the thvm Method default keeps the engine
   byte-identical; WM's own -nusfu CLI default is TRUE but inert without
   skolems). *)
atpNoOverlapBelowSkolemOpt[o_Association] :=
    Switch[Lookup[o, "NoOverlapBelowSkolem", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "Reclassify" -> True | False: WM -reclas reclassification of
   unselected equations during the CP-set IR sweep (C_ReClassify,
   CLAS/NewClassification.c:398-430, reached from
   KPV_KPMengeInterreduzieren, INF/KPVerwaltung.c:996-1008).  Re-derives
   a touched CP's weight (keeping its FIFO age) when the CP-set sweep
   reweights it.  Inert unless CPSetInterreduce is also enabled (the
   sweep is default OFF) and the -reclas criteria list is non-empty
   (default ""); DISTINCT from DemoteOnLhsSimplify, which is the rule-
   DEMOTE victim requeue (KPV_IROpferBehandeln), a different mechanism.
   False/Automatic = off. *)
atpReclassifyOpt[o_Association] :=
    Switch[Lookup[o, "Reclassify", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "ReversedCompletion" -> True | False: WM -kern head-stand / reversed
   completion (KernUeberlappung, Unifikation1.c:1243-1268), a CP filter
   gated on the combinator-consultation stage KO_Stufe (Konsulat.c) and
   the existential backward-reasoning apparatus -- VACUOUS on the
   ground-goal comparison surface (thvm routes existential conjectures
   through a separate narrowing lane).  Exposed for coverage;
   False/Automatic = off. *)
atpReversedCompletionOpt[o_Association] :=
    Switch[Lookup[o, "ReversedCompletion", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "SUEManagement" -> True | False: WM -sue SUE (Selected-Unselected-
   Equation) management (RUN/Parameter.c:138-145).  The -sue InfoString
   (default "") only selects which SUE statistics module is reported
   (SUE_ParamInfo); it carries no trajectory-affecting parameter -- the
   queue economics are the -clas/-pq/-ki knobs, already covered by
   CriticalPairWeight / SelectionRatio / CPSetInterreduce.  Exposed for
   coverage; False/Automatic = off, a pure statistics selector. *)
atpSueManagementOpt[o_Association] :=
    Switch[Lookup[o, "SUEManagement", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "CriticalGoalInterreduce" -> True | False: WM -cg interreduction of
   critical goals (KPV_CGMengeInterreduzieren, INF/KPVerwaltung.c:
   835-849).  Acts only on the critical-goal heap, which is gated on
   PM_Existenzziele (a conclusion containing a variable, WASIC/
   SymbolOperationen.c:315-326): every conclusion in the ground-goal
   corpus is skC*-ground, so the CG heap is empty and the lane is
   provably INERT (inventory row B/G, double vacuity -- -cg default ""
   never schedules, and the heap it would walk is empty).  Exposed for
   coverage; False/Automatic = off. *)
atpCriticalGoalInterreduceOpt[o_Association] :=
    Switch[Lookup[o, "CriticalGoalInterreduce", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "CriticalGoalWeight" -> True | False: WM -cgclas classification of
   critical goals (the CG analog of -clas).  Inert on ground goals (CG
   heap empty, as for CriticalGoalInterreduce).  Exposed for coverage;
   False/Automatic = off. *)
atpCriticalGoalWeightOpt[o_Association] :=
    Switch[Lookup[o, "CriticalGoalWeight", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "BackwardGoalArgue" -> True | False: WM -back backward-argue critical
   goals (RueckwartigeUeberlappung, Unifikation1.c:1313, registered with
   the combinator apparatus :2005-2008).  Drives WM's backward critical-
   goal reasoning -- the existential / CG-paramodulation lane, against
   which thvm has no comparable baseline (existential conjectures take
   thvm's narrowing budget).  Exposed for coverage; False/Automatic =
   off, inert on the universal/ground-goal surface. *)
atpBackwardGoalArgueOpt[o_Association] :=
    Switch[Lookup[o, "BackwardGoalArgue", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* === Waldmeister CP-order knobs (src/atp/_.c).  CP formation itself
   emits natively in WM's U1 order (the single-walk former), so the
   historical batch re-key corrections are gone; what remains is the
   side/subsumption geometry (CPSide / FlatSubsume / CommSubsume) and the
   FormationFifo master knob arming the shared drain-order + EsetDistdir
   refinements.  See tools/baselines/wm_align_reports/soa.txt. === *)

(* "CPSide" -> True | False: Waldmeister CP-formation side geometry
   swap (Unifikation1.c:916-917).  Store each derived UNORIENTABLE
   equation with WM's KPLinks=sigma(r_Vater) (the overlapped rule's RHS)
   as the stored LHS, parent-overlap-aware (atp_cp_wm_side_swaps), so the
   equation's own CP batch overlaps WM's redex set.  Advances the Sheffer
   OrAssociativity prefix to 124, but a residual axiom-orientation case
   forks one combinator FIFO-age cascade (BCKWToSKI__c2), so it is NOT in
   the "Waldmeister"* presets.  False/Automatic = off. *)
atpCpSideOpt[o_Association] :=
    Switch[Lookup[o, "CPSide", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "FlatSubsume" -> True | False: Waldmeister flatterm-faithful
   eset-subsume matcher (MO_TermpaarSubsummiertZweites).  WM removes
   axiom2 `x*x = x*(y*(y*y))` on commutativity-add via a binding-slot vs
   variable-symbol cross; the matcher is faithful but standalone its
   broader orphan-murder (vs WM's KPV_KillParent re-deriving + reselecting
   axiom2 at pick 16) regresses soa firstdiv 19->16.  Pairs with the
   CP-emission set to advance.  False/Automatic = off. *)
atpFlatSubsumeOpt[o_Association] :=
    Switch[Lookup[o, "FlatSubsume", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "CommSubsume" -> True | False: commutativity-aware E-set subsumption
   widening.  DIAGNOSTIC knob (not a parity win): drops the soa slot15
   equation as WM does, but ON forks soa firstdiv 125->99 (slot15 uniquely
   parents the displaced pick-99 COMM copy) and explodes commutative-ring
   baselines via remove-and-rederive thrash.  False/Automatic = off. *)
atpCommSubsumeOpt[o_Association] :=
    Switch[Lookup[o, "CommSubsume", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* "FormationFifo" -> True | False: Waldmeister CP-formation FIFO lineage.
   The faithful-stack master knob.  CP formation emits natively in WM's U1
   order (the single-walk former stamps cp_seq = WM's w2 = ++CPNr by
   construction), so this arms only the shared WM order refinements outside
   formation: the IR-victim drain-order keys (drain_chainpos /
   drain_revface) and the distinguished-direction E-set subsumption
   (EsetDistdir, Automatic = FormationFifo's value; set False to override).
   False/Automatic = off. *)
atpFormationFifoOpt[o_Association] :=
    Switch[Lookup[o, "FormationFifo", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* EsetDistdir is AUTO-ON under FormationFifo (the C setter turns it on),
   so it takes a TRI-STATE override rather than the binary OFF-by-default
   decode the knobs above use: -1 = Automatic (leave at whatever
   FormationFifo set), 0 = force off, 1 = force on.  The C bridge only
   calls the individual setter on an explicit 0/1, so Automatic preserves
   FormationFifo's value. *)

(* "EsetDistdir" -> True | False: WM distinguished-direction E-set
   subsumption (Interreduktion.c:261).  Test each old equation only in its
   distinguished (stored) orientation, dropping the two subject-swapped
   match attempts of the general 4-way flat subsumer.  This is a
   SUBSUMPTION-faithfulness knob (which equations the E-set discards), not
   an emission-order tiebreak.  Auto-on under FormationFifo; Automatic =
   leave at FormationFifo's value. *)
atpEsetDistdirOpt[o_Association] :=
    Switch[Lookup[o, "EsetDistdir", Automatic],
        True, 1, False, 0, _, -1];

(* "TracePack" -> True | False: off-heap packed proof trace.  The
   on-heap trace's raw CP terms are ~99.9% of the GC live set on a deep
   completion (WolframAxioms/OrAssociativity: 32.4M of 46.8M live
   K-nodes; 35 heap-pressure collections = 6.6s, 25% of the bench
   wall), so packing the (lhs, rhs) pairs off-heap at push -- NUM
   sentinels on-heap, every search-time reader through
   atp_trace_eq_load -- collapses the GC tax with the trajectory
   byte-identical (steps/rules/cps exact on the full alignment
   battery).  The bridge's post-run thvm_atp_materialize_trace rebuilds
   live Term entries before extraction, so the WL lift is unaffected.
   True in the "Waldmeister"* presets (matching the C bench default);
   False forces the on-heap trace; Automatic = the engine default
   (on-heap, or THVM_ATP_TRACE_PACK=1 env). *)
atpTracePackOpt[o_Association] :=
    Switch[Lookup[o, "TracePack", Automatic],
        True, 1, False, 0, _, -1];

(* "ForceCombinatorOrient" -> True | False | Automatic: force-orient a
   KBO-unorientable, var-safe, terminating combinator definition
   (S x y z = (xz)(yz)) as a directed rule so goal normalization applies it
   unconditionally, matching WM -auto's orient(7,x).  The redex side is
   detected on either LHS or RHS, so it fires through the WL wire's flipped
   SpezNormierung orientation too -- closing the BCKWToSKI combinator -auto
   byte-parity gap on the WL/FEQ path.  The src/atp/_.c criterion
   (thvm_atp_orient_and_add) fires only on combinator definitions --
   symmetric axioms (nand on both sides) and Y fixpoints are excluded -- so
   non-combinator theorems are byte-identical.  ON in the "Waldmeister"*
   presets. *)
atpForceCombinatorOrientOpt[o_Association] :=
    Switch[Lookup[o, "ForceCombinatorOrient", Automatic],
        True, 1, False, 0, _, -1];

(* True iff at least one axiom in `axParts` (atpAxiomParts triples
   {vars, lhs, rhs}) has a side whose variables are not a subset of
   the other side -- i.e. a free-on-one-side variable that the
   Waldmeister `RechtsUnfreiErzeugen` (FVI) hook can ground against
   the reserved minimal constant (src/atp/_.c:12515-12547).  Used by
   atpAnalyzeStructure as a precondition flag; an axiom-set autotuner
   may consult it to enable FVI on the "Waldmeister" preset for
   FVI-gated theorems.  Direct enabling on the plain "Waldmeister"
   preset is measured to drift several short Boolean trajectories
   outside the 2x baseline budget, so the present autotuner does not
   flip FVI on from this predicate alone; the user opts in via
   Method->{"Waldmeister", "FreeVarInstance" -> True}. *)
atpAxiomsNeedFvi[axParts_List] := AnyTrue[axParts,
    Block[{vars = #[[1]], l = #[[2]], r = #[[3]], lv, rv},
        lv = Cases[l, v_ /; MemberQ[vars, v], {0, Infinity}, Heads -> True];
        rv = Cases[r, v_ /; MemberQ[vars, v], {0, Infinity}, Heads -> True];
        (! SubsetQ[lv, rv]) || (! SubsetQ[rv, lv])] &];
atpAxiomsNeedFvi[_] := False;
(* "RecordNorm" -> True/False: per-step normalize-trace recording for the
   ProofObject builder.  Default True (engine byte-identical, the
   historical path: WL walks CP -> NORM_STEP* -> ORIENT linearly).  False
   routes the search through the fast indexed/flatterm normalize so a long
   completion saturates at the C-bench rate; WL then reconstructs the
   chain through the emitNorm BFS over the CP/ORIENT/SIMPLIFY trace DAG. *)
atpRecordNormOpt[o_Association] := Switch[Lookup[o, "RecordNorm", Automatic],
    False, 0, True | Automatic, 1, _, 1];
(* "LRS" -> True: Vampire Limited Resource Strategy (Riazanov & Voronkov,
   JSC 36, 2003).  Under a wall-clock budget, periodically prune the CP
   queue of CPs above the predicted-reachable weight horizon -- the
   saturator concentrates on the budget-tractable subset.  The reach
   estimate runs on process CPU time, so machine load does not move the
   horizon (the analog of CASC Vampire's sil instruction estimate).
   Sound (the discarded CPs cannot be reached in budget; same
   incomplete-in-principle, complete-in-budget tradeoff Vampire ships).
   True = on; False/Automatic = off (default), engine byte-identical. *)
atpLRSOpt[o_Association] := Switch[Lookup[o, "LRS", Automatic],
    True, 1, False | Automatic, 0, _, 0];
(* "SetOfSupport" -> True: bias CP-queue priority toward CPs whose
   terms share symbols with the goal.  Sound -- the heap ordering
   shifts but no CP is dropped, so completeness is preserved.  Mirrors
   Vampire's --sos / E-prover's -S sos in spirit; tailored for the
   equational-completion engine where the "support set" is symbols
   rather than a separate clause set. *)
atpSOSOpt[o_Association] := Switch[Lookup[o, "SetOfSupport", Automatic],
    True, 1, False | Automatic, 0, _, 0];
(* "ForwardSubsume" -> True: when adding a new rule l'=r' to R, drop
   it if some already-stored rule l=r subsumes the new one (\E sigma:
   l*sigma = l' AND r*sigma = r', or the cross-orientation).  Sound +
   completeness-preserving: the new equation is a substitution
   instance of the existing rule, so it adds no deductive power that
   an instance-of-the-existing-rule rewrite step cannot produce.
   Vampire's --forward_subsumption analog, unit-only (every equation
   in UEQ is a unit clause).  Default off (engine byte-identical). *)
atpFwdSubsumeOpt[o_Association] :=
    Switch[Lookup[o, "ForwardSubsume", Automatic],
        True, 1, False | Automatic, 0, _, 0];
(* "BackwardSubsume" -> True: after adding a new rule, soft-delete
   any existing rule it subsumes.  Vampire's bs=unit_only analog.
   Soft-delete uses an out-of-range FVR sentinel (id=255 >=
   REWRITE_MAX_VAR=64) in the slot's lhs/rhs so thvm_match and
   thvm_unify return 0 naturally on the slot; originals are saved
   for proof reconstruction.  Sound + completeness-preserving for
   the same reason as ForwardSubsume (the soft-deleted rule is a
   substitution instance of the new one).  Default off. *)
atpBwdSubsumeOpt[o_Association] :=
    Switch[Lookup[o, "BackwardSubsume", Automatic],
        True, 1, False | Automatic, 0, _, 0];
(* "BackwardDemod" -> True: after each newly-added rule batch, also
   normalize each older rule's LHS against the new rule(s).  If the
   LHS reduces, drop the rule and re-queue (reduced_lhs, old_rhs)
   so orient_and_add can re-admit it under the now-canonical R.
   Vampire's bd=all analog (LHS half; the RHS half is the existing
   "RHSInterreduce" option).  Sound + completeness-preserving (the
   rewritten equation is a logical consequence of the original).
   Default off. *)
atpBwdDemodOpt[o_Association] :=
    Switch[Lookup[o, "BackwardDemod", Automatic],
        True, 1, False | Automatic, 0, _, 0];

(* === CLI-parity engine knobs ======================================
   The FindProof CLI's KNOBS[] rows that were env-only until 2026-07:
   each decodes TRI-STATE (-1 = Automatic = leave the engine default,
   which already honors the matching THVM_ATP_* env var; 0 = force
   off; positive = force on) so an unset suboption keeps the engine
   byte-identical AND env-driven CLI-parity runs keep working through
   the WL bridge.  args[58..64] of $atpRunProofFn. === *)

(* "SimplerJoin" -> True | 2 | False: Twee's simplerThan-gated CP join
   discipline (Twee Join.hs allSteps; CLI --simpler-join / env
   THVM_ATP_SIMPLER_JOIN).  True = generation-time treatment AND
   selection; 2 = selection-only (Twee's own placement -- consider
   runs at dequeue), skipping the per-generated-CP push tax.  Every
   unorientable-equation rewrite in the join verdict runs behind the
   simplerThan gate, so proof-critical lemmas a comm-heavy ungated
   doE join would delete stay live.  Compose with "PopRulesOnly" for
   the full Twee verdict. *)
atpSimplerJoinOpt[o_Association] := Switch[Lookup[o, "SimplerJoin", Automatic],
    True | 1, 1, 2, 2, False, 0, _, -1];
(* "EncompassDemod" -> True: Twee's reducesSkolem encompassment
   demodulation -- an unorientable skolem-ground equation may rewrite
   left-to-right at positions where the redex STRICTLY ENCOMPASSES the
   LHS (CLI --encompass-demod / env THVM_ATP_ENCOMPASS; thvm.h
   use_encompass_demod). *)
atpEncompassDemodOpt[o_Association] := Switch[Lookup[o, "EncompassDemod", Automatic],
    True, 1, False, 0, _, -1];
(* "GoalNarrow" -> True: ground-congruence-closure + goal-cone
   e-matching endgame (src/atp/goal_narrow.c; CLI --goal-narrow / env
   THVM_ATP_GOAL_NARROW).  Periodically builds an E-graph of the goal
   cone over the current R and e-matches rule instances into it -- the
   closer for goals whose join needs an instantiation completion's
   NF check never reaches.  The gn-* tuning caps (stride / iters /
   node caps) stay env-only; their defaults are the tuned CLI values. *)
atpGoalNarrowOpt[o_Association] := Switch[Lookup[o, "GoalNarrow", Automatic],
    True, 1, False, 0, _, -1];
(* "CPSetIRBudget" -> percent: Twee's renormalise task discipline for
   the CP-set interreduction sweep (freq 10s + budget% + 20%-dead
   sample trigger, Twee.hs:978 / Task.hs; Twee's default share is 5).
   Non-zero swaps the sweep's rule-count period gate for the time
   budget, measured in process CPU time like Twee's getCPUTime; inert
   unless "CPSetInterreduce" -> True arms the sweep.
   CLI --cp-set-ir-budget / env THVM_ATP_CP_SET_IR_BUDGET. *)
atpCPSetIRBudgetOpt[o_Association] := With[{n = Lookup[o, "CPSetIRBudget", 0]},
    If[ IntegerQ[n] && n > 0, n, 0]];
(* "PopRulesOnly" -> True: Twee pop-join base discipline -- the
   pop-time BASE normalize is oriented-rules-only (Twee Rule.hs
   simplify), never the ungated doR+doE join that deletes
   proof-critical unorientable lemmas on comm-heavy theories (the
   RNG021-6 L25 class); the unorientable tree participates only
   through the gated simpler-join pass.  CLI --pop-rules-only / env
   THVM_ATP_POP_RULES_ONLY. *)
atpPopRulesOnlyOpt[o_Association] := Switch[Lookup[o, "PopRulesOnly", Automatic],
    True, 1, False, 0, _, -1];
(* "GjDeleteRule" -> True: Twee interreduce1 rule-delete port -- a
   ground-joinable rule is DELETED rather than WM-sterilized (diverges
   from WM).  CLI --gj-delete-rule / env THVM_ATP_GJ_DELETE_RULE; the
   gj-budget / gj-index caps stay env-only. *)
atpGjDeleteRuleOpt[o_Association] := Switch[Lookup[o, "GjDeleteRule", Automatic],
    True, 1, False, 0, _, -1];
(* "FullInterreduce" -> True: Twee full-R interreduction port -- every
   rule re-reduced against the whole system after each addition
   (diverges from WM's incremental discipline).  CLI
   --full-interreduce / env THVM_ATP_FULL_INTERREDUCE. *)
atpFullInterreduceOpt[o_Association] := Switch[Lookup[o, "FullInterreduce", Automatic],
    True, 1, False, 0, _, -1];
atpParseMethod[Automatic] := atpParseCompletionOpts[{}, 0];
(* Accept the string form "Automatic" as a synonym for the symbol --
   users typing Method -> "Automatic" alongside the other string-named
   presets ("Waldmeister", "Twee", ...) shouldn't trip the badmethod
   message just because the canonical spec uses the symbol Automatic. *)
atpParseMethod["Automatic"] := atpParseMethod[Automatic];
atpScheduleFor["Automatic"] := atpScheduleFor[Automatic];
atpScheduleFor["Automatic", ax_, cj_] := atpScheduleFor[Automatic, ax, cj];
atpParseMethod["Completion"] := atpParseMethod[{"Completion"}];

(* Shared dispatch helper for the named-preset methods (Waldmeister,
   VampireUEQ, Twee, EProver, ...).  Each preset is just a defaults
   Association + a default GoalDirected toggle; this helper merges
   user subopts over the defaults, computes mnf, and forwards to
   atpParseCompletionOpts.  Subopts always override the preset's
   defaults; "GoalDirected" -> True/False in subopts overrides the
   preset default (post-merge).  Returns the option vector that
   atpParseCompletionOpts produces. *)
(* A schedule entry's "ScheduleShare" weighs its slice of the budget; it is no engine setting. *)
atpScheduleShare[{_String, subopts___}] := Replace[Lookup[Cases[{subopts}, _Rule], "ScheduleShare", 1.], Except[_ ? Positive] -> 1.]
atpScheduleShare[_] := 1.
atpDropScheduleShare[{name_String, subopts___}] := Prepend[DeleteCases[{subopts}, "ScheduleShare" -> _], name]
atpDropScheduleShare[m_] := m

(* The time limit of entry i of a schedule with the given weights: the time left in proportion to
   its weight among the entries left, or, with no time limit, 60 s per unit of weight, so the
   deep entry an Automatic schedule leads with keeps its shares. *)
atpScheduleSlice[Infinity, weights_List, i_Integer] := 60. * weights[[i]]
atpScheduleSlice[rem_ ? NumericQ, weights_List, i_Integer] := rem * weights[[i]] / Total[weights[[i ;;]]]

atpDispatchPreset[defaults_Association, defaultGD_, subopts_List] :=
    Block[{o = Association[subopts], merged, mnf},
        merged = Join[defaults, o];
        mnf = If[ TrueQ @ Lookup[merged, "GoalDirected", defaultGD], 1, 0];
        merged = KeyDrop[merged, {"GoalDirected", "ScheduleShare"}];
        atpParseCompletionOpts[Normal[merged], mnf]
    ];

(* Central registry of named-preset defaults.  TAtpDescribeMethod
   inspects this Association; each preset's atpParseMethod definition
   reads $AtpPresetDefaults[<name>] for its own merge.  Adding a new
   preset is one entry here + one atpParseMethod definition that
   forwards to atpDispatchPreset. *)
$AtpPresetDefaults = <|
    "Waldmeister" -> <|
        "CriticalPairWeight" -> "Mix",
        "Ordering" -> "KBO",
        "AutoPrecedence" -> True,
        "SkolemHighest" -> True,
        "SelectionRatio" -> 51,
        "RHSInterreduce" -> True,
        "UnfailingCP" -> True,
        (* WM CLI default: -ki ships with no period and no checkpoints
           (RUN/Parameter.c:378-387), so KPV_KPMengeInterreduzieren
           never fires (KPVerwaltung.c:1030-1043), and no Sinai
           strategy -- including the Orkus fallback StdS
           (Sinai.h:109,131) -- enables it.  The option stays
           available, mirroring -ki. *)
        "CPSetInterreduce" -> False,
        "DemoteOnLhsSimplify" -> True,
        "OrphanMurder" -> True,
        "PopSubsume" -> True,
        "ESetSubsume" -> True,
        (* thvm-native push-time queue-vs-queue subsumption has no WM
           counterpart (recentCPinsert queues every treated survivor;
           see atpQueueSubsumeOpt) -- OFF for WM-exact queue ages. *)
        "QueueSubsume" -> False,
        (* WM CP-emission ORDER: equal-weight CPs receive their FIFO
           ages (w2) in Waldmeister's emission order (see
           atpEmissionOrderOpt) -- selection-sequence identity. *)
        "EmissionOrder" -> True,
        (* WM loader-level axiom INTAKE: canonical sort of the initial
           axiom set + the initial=ultimate MIN_INT/FIFO stamp (see
           atpIntakeOrderOpt) -- axioms pop first in WM's order. *)
        "IntakeOrder" -> True,
        (* WM normal-form STRATEGY: -nf mixmost local-fixpoint walk +
           Regelbaum retrieval order (see atpMixmostNfOpt) --
           generation-time join-verdict identity. *)
        "MixmostNF" -> True,
        (* WM CP-generation filter knobs (KPFilterErgaenzen,
           INF/Unifikation1.c:1947-2014).  Every one defaults OFF in the
           unconfigured .pr Orkus run, so the faithful preset leaves them
           off -- byte-identical to the engine default.  Listed for full
           WM-knob coverage / TAtpDescribeMethod visibility. *)
        "Einsstern" -> False,
        "NoOverlapBelowSkolem" -> False,
        "Reclassify" -> False,
        "ReversedCompletion" -> False,
        "SUEManagement" -> False,
        "CriticalGoalInterreduce" -> False,
        "CriticalGoalWeight" -> False,
        "BackwardGoalArgue" -> False,
        (* Off-heap packed proof trace: kills the proof-trace GC tax on
           deep completions (6.6s / 25% of the OrAssociativity bench
           wall), trajectory byte-identical; the bridge materializes the
           trace post-run so the WL lift is unaffected.  Matches the C
           bench default (see atpTracePackOpt). *)
        "TracePack" -> True,
        (* Fast-trajectory default: skip the per-step normalize-trace
           recorder and run the search through the indexed/flatterm
           normalize at the C-bench rate; the post-PROVED proof-cone
           re-derivation (thvm_atp_record_goal_cone) splices the
           NORM_STEP chains the WL lift walks, so the ProofObject comes
           out identical (the recorder trajectory RSS-aborts on the
           deep WolframAxioms class, e.g. OrAssociativity ~107k steps).
           Opt back in with "RecordNorm" -> True. *)
        "RecordNorm" -> False,
        (* Stays opt-in: the measured flip costs 2.8x steps, +55%
           wall, +17% peak RSS on mccune and 2.13x peak RSS on
           AndAssoc -- see atpImplicitCpOpt. *)
        "UseImplicitCp" -> False,
        (* WM CP-SELECTION-FAITHFUL stack.  CP formation emits natively
           in WM's U1 order (the single-walk former), so the selection
           sequence needs no per-band corrections; the two base
           side/subsumption knobs (CPSide / FlatSubsume) are set here and
           FormationFifo arms the shared drain-order keys (drain_chainpos
           / drain_revface, not WL-exposed) plus EsetDistdir.  Explicit
           True on EsetDistdir pins it independent of FormationFifo's
           C-level auto-on.  See atpFormationFifoOpt + the AtpMethods /
           Waldmeister tutorials. *)
        "CPSide" -> True,
        "FlatSubsume" -> True,
        "FormationFifo" -> True,
        "EsetDistdir" -> True,
        (* WM -auto orients a variable-duplicating combinator definition
           (S x y z = (xz)(yz)) as a directed rule (orient(7,x)) and applies
           it unconditionally during goal normalization, closing BCKWToSKI__c2
           et al. to byte-parity (thvm = wmcli -auto).  The src/atp/_.c
           criterion detects the redex on either side (the WL wire flips the
           .pr's redex-on-LHS to redex-on-RHS) and fires ONLY on combinator
           definitions -- symmetric/nand axioms and Y fixpoints are excluded
           -- so every non-combinator theorem is byte-identical (see
           atpForceCombinatorOrientOpt). *)
        "ForceCombinatorOrient" -> True|>,
    "WaldmeisterLazy" -> <|
        "Ordering" -> "LPO",
        "AutoPrecedence" -> True,
        "SkolemHighest" -> True,
        "LazyNormalize" -> True,
        "CPSetInterreduce" -> True,
        "AutoMaxWeight" -> 30,
        "DemoteOnLhsSimplify" -> True,
        "OrphanMurder" -> True,
        "PopSubsume" -> True,
        "ESetSubsume" -> True,
        "QueueSubsume" -> False,
        (* WM CP-emission ORDER: equal-weight CPs receive their FIFO
           ages (w2) in Waldmeister's emission order (see
           atpEmissionOrderOpt) -- selection-sequence identity. *)
        "EmissionOrder" -> True,
        (* WM loader-level axiom INTAKE: canonical sort of the initial
           axiom set + the initial=ultimate MIN_INT/FIFO stamp (see
           atpIntakeOrderOpt) -- axioms pop first in WM's order. *)
        "IntakeOrder" -> True,
        (* WM normal-form STRATEGY: -nf mixmost local-fixpoint walk +
           Regelbaum retrieval order (see atpMixmostNfOpt) --
           generation-time join-verdict identity. *)
        "MixmostNF" -> True,
        (* WM CP-generation filter knobs -- all default OFF (see the
           "Waldmeister" entry). *)
        "Einsstern" -> False,
        "NoOverlapBelowSkolem" -> False,
        "Reclassify" -> False,
        "ReversedCompletion" -> False,
        "SUEManagement" -> False,
        "CriticalGoalInterreduce" -> False,
        "CriticalGoalWeight" -> False,
        "BackwardGoalArgue" -> False,
        (* Off-heap packed proof trace (see the "Waldmeister" entry). *)
        "TracePack" -> True,
        (* Fast-trajectory default (see the "Waldmeister" entry). *)
        "RecordNorm" -> False,
        "UnfailingCP" -> True,
        "RHSInterreduce" -> True|>,
    "VampireUEQ" -> <|
        "Ordering" -> "LPO",
        "AutoPrecedence" -> True,
        "SelectionRatio" -> 10,
        "UnfailingCP" -> True,
        "AutoMaxWeight" -> True,
        "BackwardSubsume" -> True,
        "BackwardDemod" -> True,
        "RHSInterreduce" -> True|>,
    (* "VampireUEQDefault": mirrors the FIRST slot of Vampire 5.0.1's
       UEQ portfolio schedule (CASC/Schedules.cpp:5224):
           lrs+10_1:1_sil=4000:st=3.0:i=102:sd=2:ss=axioms:sgt=8_0
       That slot is the one that actually cracks the easy abelian-
       group / boolean-ring cases in the comparator
       (compare_vampireueq_vs_vampire.tsv, ~5ms wall on CLI side).
       Key differences from "VampireUEQ" above (which was modeled on a
       later LPO-flavored slot): default KBO ordering, age:weight=1:1
       (thvm SR=2, i.e. 1 FIFO per 2 picks = full alternation), SInE
       axiom-relevance filter active.  See
       docs/ATP/vampire_port.md for the full mapping. *)
    "VampireUEQDefault" -> <|
        "Ordering" -> "KBO",
        "AutoPrecedence" -> True,
        "SelectionRatio" -> 2,
        "AxiomRelevance" -> {"SInE",
            "SineTolerance" -> 3.0,
            "SineDepth" -> 2,
            "SineGenerality" -> 8},
        "UnfailingCP" -> True,
        "RHSInterreduce" -> True,
        "LRS" -> True|>,
    "Twee" -> <|
        "CriticalPairWeight" -> "Twee",
        "GroundJoin" -> True,
        "Connectedness" -> True,
        "UnfailingCP" -> True,
        "BackwardSubsume" -> True,
        "BackwardDemod" -> True,
        "RHSInterreduce" -> True,
        "AutoMaxWeight" -> 20|>,
    "EProver" -> <|
        "CriticalPairWeight" -> "ConjSym",
        "Ordering" -> "KBO",
        "AutoPrecedence" -> "Occurrence",  (* E `-G InvFreqRank` CASC default *)
        "SelectionRatio" -> 10,
        "AutoMaxWeight" -> 20,
        "BackwardSubsume" -> True,
        "RHSInterreduce" -> True,
        "UnfailingCP" -> True|>,
    (* Vampire's `lrs+10_32:to=lpo:sp=arity:nwc=1:fgj=on:bd=all:
       random_seed=...` cracking config -- the third portfolio entry
       that proves McCuneAxioms/EqualityOfInverses in 2.45s
       (tools/baselines/vampire_raw/McCuneAxioms__EqualityOfInverses
       .out config 3).  Random selection alone is not the cracking
       ingredient at thvm's per-CP throughput (engine + bench
       experiments at 60s budget still don't close McCune), but the
       config is the experimentally-validated combination users
       should reach for first. *)
    "VampireRandom" -> <|
        "Ordering" -> "LPO",
        "AutoPrecedence" -> True,
        "SelectionRatio" -> 10,
        "UnfailingCP" -> True,
        "GroundJoin" -> True,
        "BackwardDemod" -> True,
        "RHSInterreduce" -> True,
        "RandomRatio" -> 32,
        "RandomSeed" -> 3681690318,
        "LRS" -> True|>,
    (* "ENIGMA": ML-guided critical-pair selection.  CriticalPairWeight
       -> "Learned" ranks CPs by the trained proof-relevance scorer
       (the baked-in logistic regression, or a model pushed via
       TAtpSetLearnedScorer) instead of a hand-tuned weight; the rest is
       a sound bounded-queue completion base (KBO + AutoPrecedence +
       UnfailingCP + RHSInterreduce + AutoMaxWeight 20) so the learned
       ranking operates on a tractable, reduced queue.  Completeness is
       preserved by the engine's periodic FIFO selection regardless of
       the learned score, so a cold/over-fit model only slows a proof,
       never loses one.  Coops by default ("CoopWeight" -> "Gt",
       "CoopRatio" -> 2): every 2nd selection uses the hand-tuned GT
       weight, the rest the learned scorer -- pure-learned selection is
       markedly slower (measured), so this mirrors real ENIGMA's
       cooperative selection.  Override with "CoopRatio" -> 0 for
       pure-learned.  See docs/ATP/ml_guidance.md. *)
    "ENIGMA" -> <|
        "CriticalPairWeight" -> "Learned",
        "Ordering" -> "KBO",
        "AutoPrecedence" -> True,
        "UnfailingCP" -> True,
        "RHSInterreduce" -> True,
        "AutoMaxWeight" -> 20,
        "CoopWeight" -> "Gt",
        "CoopRatio" -> 2|>
|>;

(* "WaldmeisterAuto": Waldmeister's automatic mode, `wmcli -auto`, where
   "Waldmeister" is the configuration FindEquationalProof runs.  It
   treats only the critical pairs under 50 symbols at push and queues
   the rest raw (LazyNormalize), keeps an unorientable equation's sides
   and the axioms as given (no CPSide swap, no FindEquationalProof
   loader canonicalization: "FEQIntake" -> False), takes none of the
   FEQ formation-order corrections, and runs the MNF goal search.  It is
   the selection the bench's Waldmeister mode is certified against
   (rule for rule to step 1000000 on the third conjunct of
   ImpliesShefferAxioms of "WolframAxioms", which it proves at step
   3068992 where "Waldmeister" does not within 4 million). *)
$AtpPresetDefaults["WaldmeisterAuto"] = Join[$AtpPresetDefaults["Waldmeister"], <|
    "LazyNormalize" -> True,
    "CPSide" -> False,
    "EsetDistdir" -> False,
    "FormationFifo" -> False,
    "ForceCombinatorOrient" -> False,
    "FEQIntake" -> False|>];

(* Per-preset default for the GoalDirected (MNF front) toggle.  Mostly
   False -- VampireUEQ is the lone True per Vampire's `tgt=full`. *)
$AtpPresetGoalDirected = <|
    "Waldmeister" -> False,
    "WaldmeisterLazy" -> False,
    "WaldmeisterAuto" -> True,
    "VampireUEQ" -> True,
    "VampireUEQDefault" -> False,  (* matches Vampire's UEQ portfolio default slot which doesn't enable goal-MNF *)
    "Twee" -> False,
    "EProver" -> False,
    "VampireRandom" -> True,
    "ENIGMA" -> False
|>;

(* Shared suboption decoder for the completion-family methods.  Returns
   {cpWeight, ordering, autoPrec, useMnf}; `mnf` is fixed by the head
   ("Completion" -> 0, "GoalDirected"/"MNF" -> 1) so every method takes
   the same CriticalPairWeight / Ordering / AutoPrecedence knobs. *)
atpParseCompletionOpts[subopts_List, mnf_] :=
    Block[{o = Association[subopts], cw, ord, ap, cwRaw},
        cwRaw = Lookup[o, "CriticalPairWeight", Automatic];
        cw = Lookup[$AtpCpWeightCodes, cwRaw, $Failed];
        If[ cw === $Failed,
            Message[TFindProof::badcpw, cwRaw]; cw = -1];
        ord = Switch[Lookup[o, "Ordering", Automatic],
            "LPO", 1, "KBO" | Automatic, 0, _, 0];
        ap = Switch[Lookup[o, "AutoPrecedence", Automatic],
            True, 1,
            "Occurrence", 2,
            "ReverseFrequency", 3,
            False | Automatic, 0,
            _, 0];
        {cw, ord, ap, mnf, atpMaxWeightOpt[o], atpGoalInterleaveOpt[o],
         atpGroundJoinOpt[o], atpSelectionRatioOpt[o], atpAutoMaxWeightOpt[o],
         atpRHSInterreduceOpt[o], atpUnfailingCPOpt[o],
         atpCPSetInterreduceOpt[o], atpConnectednessOpt[o],
         atpPrecedenceOpt[o], atpRecordNormOpt[o],
         atpLRSOpt[o], atpSOSOpt[o], atpFwdSubsumeOpt[o], atpBwdSubsumeOpt[o],
         atpBwdDemodOpt[o], atpSymbolWeightsOpt[o], atpVarWeightOpt[o],
         atpRandomRatioOpt[o], atpRandomSeedOpt[o], atpKboWeightSchemeOpt[o],
         atpLazyNormalizeOpt[o], atpCoopWeightOpt[o], atpCoopRatioOpt[o],
         atpFreeVarInstanceOpt[o], atpImplicitCpOpt[o], atpWmDemoteOpt[o],
         atpOrphanMurderOpt[o], atpPopSubsumeOpt[o], atpESetSubsumeOpt[o],
         atpBwdGroundJoinOpt[o], atpQueueSubsumeOpt[o],
         atpEmissionOrderOpt[o], atpIntakeOrderOpt[o],
         atpMixmostNfOpt[o], atpEinssternOpt[o],
         atpNoOverlapBelowSkolemOpt[o], atpReclassifyOpt[o],
         atpReversedCompletionOpt[o], atpSueManagementOpt[o],
         atpCriticalGoalInterreduceOpt[o], atpCriticalGoalWeightOpt[o],
         atpBackwardGoalArgueOpt[o], atpCpSideOpt[o],
         atpFlatSubsumeOpt[o], atpCommSubsumeOpt[o],
         atpFormationFifoOpt[o], atpEsetDistdirOpt[o],
         atpTracePackOpt[o], atpForceCombinatorOrientOpt[o],
         atpSimplerJoinOpt[o], atpEncompassDemodOpt[o],
         atpGoalNarrowOpt[o], atpCPSetIRBudgetOpt[o],
         atpPopRulesOnlyOpt[o], atpGjDeleteRuleOpt[o],
         atpFullInterreduceOpt[o]}
    ];
atpParseMethod[{"Completion", subopts___Rule}] :=
    atpParseCompletionOpts[{subopts}, 0];

(* "GoalDirected" / "MNF": enable the front search.  Bare form defaults
   to Mix2 weight (like Automatic) so completion still drives R forward
   while MNF watches for a front collision; the list form takes the same
   Ordering / AutoPrecedence / CriticalPairWeight knobs as "Completion"
   so the front search can run over an LPO-oriented, structure-precedence
   rule set -- the combination the hard Sheffer cross-axiom goals need. *)
atpParseMethod[m : ("GoalDirected" | "MNF")] := atpParseCompletionOpts[{}, 1];
atpParseMethod[{("GoalDirected" | "MNF"), subopts___Rule}] :=
    atpParseCompletionOpts[{subopts}, 1];

(* Method -> "Waldmeister": the faithful Waldmeister DEFAULT strategy for
   an unrecognized (single-operator nand / Sheffer / Wolfram) problem --
   the "Orkus" fallback StdS = kbo(std), itl(mi), zb(mnf) (Sinai.h:109,
   :131).  StdS carries no cph(...) clause, so the classification
   defaults to Heu_MixWeight (NewClassification.c:850); the itl(mi)
   token is the interleave RATIO (CPdimension fairness), NOT a weight.
   Decoded into thvm knobs:
     - CriticalPairWeight -> "Mix"  (default heuristic=mixweight, the
       CH_MixWeight formula, ClasHeuristics.c:130)
     - Ordering -> "KBO", AutoPrecedence -> True  (kbo(std) with the
       Praezedenzgenerator auto-precedence)
     - SkolemHighest -> True  (WM CLI's .pr files pin goal skolems above
       all operators in the ORDERING block; without this, AndCommutativity
       /OrCommutativity-class goals fail because skC1/skC2 sit at the
       bottom of the Fuchs arity ladder and instance-rewriting can't
       orient the goal's commutativity equation)
     - SelectionRatio -> 51  (itl(mi) = interleave fifo:heuristic 1:50,
       YFiles.c:114-122; CPdimension fairness, KPVerwaltung.c:582)
     - RHSInterreduce -> True  (IR_InterreduktionRechts -- the
       divergence that made the deep theorems unreachable)
     - UnfailingCP -> True  (faithful unfailing completion)
     - CPSetInterreduce -> False  (the -ki default carries no period
       and no checkpoints, RUN/Parameter.c:378-387, so
       KPV_KPMengeInterreduzieren never fires; StdS emits no -ki)
   List form takes the same suboptions, overriding any default.  Pass
   "GoalDirected" -> True to add the MNF bidirectional front on top of
   the completion path for a symmetric goal that never meets at one
   normal form. *)
(* Waldmeister's Orkus default for an unrecognized (single-operator
   nand) problem is StdS = kbo(std), itl(mi), zb(mnf) (Sinai.h:109,
   131): KBO ordering, the interleaved CPdimension (itl(mi) ->
   SelectionRatio 51), the MixWeight classification (no cph(...) ->
   Heu_MixWeight, NewClassification.c:850), and goal normalization
   (zb(mnf)).  With Mix the engine follows WM's exact selection
   trajectory; Add diverges at rule 10.  RHSInterreduce + UnfailingCP
   are part of faithful unfailing completion.  StdS has no gj(), so
   GroundJoin is off.

   WM's zb(mnf) is goal normalization, not a separate exhaustive
   bidirectional front; thvm's MNF front search re-expands its whole
   node table every time a rule is added (O(n_nodes) per selection),
   which dominates a deep completion.  The preset runs the completion
   path -- whose single-normal-form goal check closes every goal WM's
   StdS closes -- and only adds the MNF front when
   "GoalDirected" -> True is requested for a symmetric goal the
   single-NF check cannot reach. *)
(* Method -> "Waldmeister": Waldmeister's own default configuration --
   the config FindEquationalProof (and `wmcli -auto` on an Orkus-class
   problem) actually runs: kbo(std), MixWeight classification,
   itl(mi) = 1 FIFO per 50 heuristic picks (SelectionRatio 51), the
   loader-level SpezNormierung intake, no goal-direction.  This is the
   byte-parity selection stack validated against `wmcli -a 4`
   (tools/baselines/wm_align_matrix.tsv).  Subopts override any knob
   (e.g. CriticalPairWeight -> "Mix2" + GoalInterleave -> 10 gives a
   goal-directed fast variant). *)
atpParseMethod["Waldmeister"] := atpParseMethod[{"Waldmeister"}];
atpParseMethod[{"Waldmeister", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["Waldmeister"],
        $AtpPresetGoalDirected["Waldmeister"], {subopts}];

(* Method -> "WaldmeisterLazy": Waldmeister DISCOUNT-style preset
   bundling the spec-safe LazyNormalize combo.  LazyNormalize defers
   the full CP normalize to selection time; CPSetInterreduce is the WM
   KPV_KPMengeInterreduzieren periodic queue purge that drops
   joinable CPs as new rules land; AutoMaxWeight 30 caps the queue
   growth so the un-normalized stored forms can't blow memory.
   LPO + AutoPrecedence pair to give the lazy queue cheap ordering
   verdicts.  See [[project_lazy_normalize_memory_blowup]] for why
   the safety pairing is required.  Cracks 4 residuals that the
   default Automatic schedule's Mix2+Gt slot sequence CRASHes on
   (WolframAxioms/Implies{Hillman,Meredith,WolframAlternate,
   WolframCommutative}*Axioms c1/c2). *)
(* Lazy normalization without a CP-set sweep is this preset's definition
   (wmcli -auto), bounded by its slice of the time, so its own
   TFindProof::lazyunsafe warning would only be noise. *)
atpParseMethod["WaldmeisterAuto"] := atpParseMethod[{"WaldmeisterAuto"}];
atpParseMethod[{"WaldmeisterAuto", subopts___Rule}] := Quiet[
    atpDispatchPreset[$AtpPresetDefaults["WaldmeisterAuto"],
        $AtpPresetGoalDirected["WaldmeisterAuto"], {subopts}],
    TFindProof::lazyunsafe];

atpParseMethod["WaldmeisterLazy"] := atpParseMethod[{"WaldmeisterLazy"}];
atpParseMethod[{"WaldmeisterLazy", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["WaldmeisterLazy"],
        $AtpPresetGoalDirected["WaldmeisterLazy"], {subopts}];

(* Method -> "VampireUEQ": a preset modeled on the Vampire 5.0.1 UEQ
   portfolio entry that cracks ShefferAxioms/AndAssociativity --
       dis+10_6_to=lpo:tgt=full:fde=none:sp=arity:nwc=1.2:bs=unit_only:
       bd=all:av=off:gtg=exists_sym
   Decoded to thvm knobs (best-effort mapping; Vampire's
   gtg=exists_sym is not ported):
     - GoalDirected -> True            (Vampire's `tgt=full`: prefer
       goal-aimed expansion across the queue).
     - Ordering -> "LPO"               (`to=lpo`).
     - AutoPrecedence -> True          (`sp=arity`: our layered
       AutoPrecedence reduces to the arity ladder for single-operator
       Sheffer-shape problems; for multi-operator problems we add
       inverse/distributor structure on top, which Vampire's sp=arity
       does not -- a strict superset for the cases that need it).
     - SelectionRatio -> 10            (`dis+10` = age:weight 1:10
       in Vampire; our SelectionRatio is the inverse FIFO ratio).
     - UnfailingCP -> True             (necessary completeness for
       unorientable equations under LPO).
     - AutoMaxWeight -> True           (Vampire keeps its CP queue
       small via age-weight balance; the closest analog we have is the
       growing-bound weight stash).
     - BackwardSubsume -> True         (direct port of `bs=unit_only`:
       after adding a new rule, soft-delete any existing rule subsumed
       by it).
     - BackwardDemod -> True           (direct port of `bd=all` LHS
       half: after a new-rule batch, normalize each older rule's LHS
       with the new rule(s); if it reduces, drop and re-queue the
       simplified equation).
     - RHSInterreduce -> True          (the bd=all RHS half: the
       Waldmeister IR_InterreduktionRechts equivalent.  Pairs with
       BackwardDemod to give the full bd=all both-sides demodulation). *)
atpParseMethod["VampireUEQ"] := atpParseMethod[{"VampireUEQ"}];
atpParseMethod[{"VampireUEQ", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["VampireUEQ"],
        $AtpPresetGoalDirected["VampireUEQ"], {subopts}];

(* Method -> "VampireUEQDefault": the Vampire 5.0.1 UEQ portfolio
   first-slot mirror; see $AtpPresetDefaults comment + docs/ATP/
   vampire_port.md for the per-token decode of
   `lrs+10_1:1_sil=4000:st=3.0:i=102:sd=2:ss=axioms:sgt=8_0`. *)
atpParseMethod["VampireUEQDefault"] := atpParseMethod[{"VampireUEQDefault"}];
atpParseMethod[{"VampireUEQDefault", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["VampireUEQDefault"],
        $AtpPresetGoalDirected["VampireUEQDefault"], {subopts}];

(* Method -> "Twee": a preset modeled on Twee 2.x's defaults --
       cfg_lhsweight=4, cfg_rhsweight=1, cfg_depthweight=2,
       cfg_dupcost=1, cfg_ground_join=True,
       cfg_use_connectedness_standalone=True, and unfailing CP
       paramodulation always on.
   Best-effort mapping into thvm's existing knobs:
     - CriticalPairWeight -> "Twee"   (the shared-subterm-discounted
       asymmetric weight).
     - GroundJoin -> True             (Twee's cfg_ground_join: delete
       ground-joinable CPs).
     - Connectedness -> True          (Twee's
       cfg_use_connectedness_standalone: Bachmair-Dershowitz
       below-peak redundancy, Twee section 6.2).
     - UnfailingCP -> True            (Twee always superposes both
       faces of an unorientable equation).
     - BackwardSubsume -> True        (Twee's keepRules drops
       subsumed rules at add time).
     - BackwardDemod -> True          (Twee's interreduce normalizes
       older rule LHSs against newly-added rules).
     - RHSInterreduce -> True         (Twee's interreduce does the
       symmetric RHS sweep too).
     - AutoMaxWeight -> 20            (Twee's heap doesn't bound CP
       size explicitly, but the growing-bound stash keeps the queue
       budget-tractable on hard saturations -- same effect Twee gets
       from its tight join-loop runtime budget).
   Subopts override any default, mirroring the "Waldmeister" and
   "VampireUEQ" preset shape. *)
atpParseMethod["Twee"] := atpParseMethod[{"Twee"}];
atpParseMethod[{"Twee", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["Twee"],
        $AtpPresetGoalDirected["Twee"], {subopts}];

(* Method -> "EProver": a preset modeled on E's typical CASC run
   shape (Schulz, 2002+).  E's heuristic is much larger than a
   single config: it rotates dozens of weight + selection
   combinations under its DISCOUNT loop.  This preset bundles the
   combo most often selected at E's auto-mode classification for
   UEQ problems:
     - CriticalPairWeight -> "ConjSym"  (E's
       ConjectureSymbolWeight: conjecture-symbol nodes weight 1,
       off-conjecture nodes weight 4).
     - Ordering -> "KBO"               (E's default term ordering
       for UEQ).  AutoPrecedence intentionally OFF: thvm's Waldmeister-
       flavored precedence layer (inverse > distributor > arity > AC-
       demoted > ...) demotes AC operators in a way that stalls
       ConjSym on simple Boolean goals.  E uses a different precedence
       generator; leaving the default lexicographic order matches the
       cases this preset is designed for.
     - SelectionRatio -> 10 (E's `dis+10` age:weight 1:10 = our
       "1 FIFO pick per 10 selections").
     - AutoMaxWeight -> 20 (E manages CP queue size via PCL-side
       bounds; AutoMaxWeight is our analog).
     - BackwardSubsume + RHSInterreduce (E's standard simplification
       sweep across the active+passive sets at each loop iteration).
     - UnfailingCP -> True (E's unfailing completion mode is on by
       default for UEQ).
   Subopts override any default, mirroring the other preset shapes. *)
atpParseMethod["EProver"] := atpParseMethod[{"EProver"}];
atpParseMethod[{"EProver", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["EProver"],
        $AtpPresetGoalDirected["EProver"], {subopts}];

(* Method -> "VampireRandom": the Vampire 5.0.1 portfolio entry that
   cracks McCuneAxioms/EqualityOfInverses (`lrs+10_32:to=lpo:sp=arity:
   nwc=1:fgj=on:bd=all:random_seed=3681690318`).  Bundles
   LPO + AutoPrecedence + LRS + GroundJoin + BackwardDemod +
   RHSInterreduce + UnfailingCP + RandomRatio 32 + Vampire's exact
   seed.  Random clause selection alone is not the cracking
   ingredient at thvm's per-CP throughput (engine experiments at
   60s budget still don't close McCune), but this is the
   experimentally-validated combination users should reach for
   first when working on the hard targets. *)
atpParseMethod["VampireRandom"] := atpParseMethod[{"VampireRandom"}];
atpParseMethod[{"VampireRandom", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["VampireRandom"],
        $AtpPresetGoalDirected["VampireRandom"], {subopts}];

(* Method -> "ENIGMA": ML-guided critical-pair selection (the learned
   scorer of docs/ATP/ml_guidance.md) as a first-class preset, so
   `TFindProof[conj, ax, Method -> "ENIGMA"]` runs the trained model
   instead of requiring the explicit {"Completion", "CriticalPairWeight"
   -> "Learned"} spec.  Push a custom model with TAtpSetLearnedScorer
   first; with none pushed it uses the baked-in logistic regression.
   Subopts override any default (e.g. Method -> {"ENIGMA", "Ordering" ->
   "LPO"}). *)
atpParseMethod["ENIGMA"] := atpParseMethod[{"ENIGMA"}];
atpParseMethod[{"ENIGMA", subopts___Rule}] :=
    atpDispatchPreset[$AtpPresetDefaults["ENIGMA"],
        $AtpPresetGoalDirected["ENIGMA"], {subopts}];

(* Registry of the named Method presets `atpParseMethod` recognizes.
   "Portfolio" / "VampirePortfolio" expand to schedules (a list of
   configs); the rest are single-config presets.  Exposed as
   $AtpMethodPresets so a downstream tool (test sweep, doc generator,
   tuner) can enumerate them without re-encoding the set. *)
$AtpMethodPresets = {"Waldmeister", "WaldmeisterAuto",
    "VampireUEQ", "Twee", "EProver",
    "VampireRandom", "ENIGMA",
    "Portfolio", "VampirePortfolio", "VampirePortfolioCompact",
    "AllPresets",
    "Clausal", "CASC", "Superposition", "Resolution", "AVATAR",
    "FiniteModel", "SInE", "MePo", "GoalPredicates", "GoalWeightedCompletion",
    "SMT"};

(* Method -> "VampirePortfolio": a 12-entry rotation modeled on the
   portfolio-cycling shape Vampire 5.0.1 ships for UEQ -- many short
   strategy slices rather than one tuned config.  With TimeConstraint
   -> T, each entry runs at T / 12 wall time.  Designed to exercise
   the full knob surface (CP weight modes, orderings, redundancy
   criteria) on a single Method invocation.

   Each entry below picks a different combination of the CP-weight /
   ordering / redundancy levers shipped through iters 10-25, so a goal
   that walls on one slice has a chance to surface on the next.
   Returns a SCHEDULE (list of configs) rather than a single config,
   so the engine's existing portfolio dispatcher fairly divides
   TimeConstraint across the entries. *)
atpParseMethod["VampirePortfolio"] :=
    (* atpScheduleFor pattern-matches a list directly, but
       atpParseMethod's contract is "single config".  Return a sentinel
       that atpScheduleFor recognizes for the rotation. *)
    {-2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, None, 0, 1, 0, 0, 0, 0, 0, None, 0};

$VampirePortfolio = {
    (* 1: VampireUEQ-faithful single config (the flag-complete preset). *)
    "VampireUEQ",
    (* 2: Twee weight + GroundJoin + Connectedness + BS + BD + RHSI. *)
    {"Completion", "CriticalPairWeight" -> "Twee", "GroundJoin" -> True, "Connectedness" -> True, "BackwardSubsume" -> True, "BackwardDemod" -> True, "RHSInterreduce" -> True, "AutoMaxWeight" -> 20},
    (* 3: RelLevel weight + SInE relevance filter for cross-system. *)
    {"Completion", "CriticalPairWeight" -> "RelLevel", "AxiomRelevance" -> "SInE", "AutoMaxWeight" -> 20},
    (* 4: ConjSym weight + GoalDirected MNF front. *)
    {"GoalDirected", "CriticalPairWeight" -> "ConjSym", "AutoMaxWeight" -> 20},
    (* 5: Diversity weight + UnfailingCP for asymmetric saturation. *)
    {"Completion", "CriticalPairWeight" -> "Diversity", "UnfailingCP" -> True, "AutoMaxWeight" -> 20},
    (* 6: Mix2 + LRS + AutoMaxWeight: Vampire age:weight balance. *)
    {"Completion", "CriticalPairWeight" -> "Mix2", "LRS" -> True, "AutoMaxWeight" -> 20},
    (* 7: KBO Waldmeister default. *)
    {"Waldmeister"},
    (* 8: LPO + GoalInterleave for combinator-shape goals. *)
    {"Completion", "Ordering" -> "LPO", "AutoPrecedence" -> True, "GoalInterleave" -> 50, "AutoMaxWeight" -> 20},
    (* 9: GoalDirected + SInE for cross-system many-axiom goals. *)
    {"GoalDirected", "AxiomRelevance" -> "SInE"},
    (* 10: Add weight, the bare default for combinator / Sheffer-X. *)
    {"Completion", "CriticalPairWeight" -> "Add", "AutoMaxWeight" -> 20},
    (* 11: Vampire's McCune-cracking config (LPO + arity + LRS +
       RandomRatio 32 + Vampire's exact seed + GroundJoin +
       BackwardDemod + RHSInterreduce + UnfailingCP).  The
       experimentally-validated entry for McCuneAxioms /
       EqualityOfInverses; random selection samples paths the
       weight-greedy entries miss. *)
    "VampireRandom",
    (* 12: LPO + Occurrence-frequency precedence (Vampire `sp=occurrence`
       / E `-G InvFreqRank`).  Rarer symbols outrank common ones; on
       cross-system goals where a symbol appears in few axioms the
       trajectory differs from the AutoPrecedence Fuchs-arity entry. *)
    {"Completion", "Ordering" -> "LPO", "AutoPrecedence" -> "Occurrence", "SelectionRatio" -> 10, "AutoMaxWeight" -> 20}
};

(* Hook VampirePortfolio into atpScheduleFor so the rotation expands
   into the schedule.  Anything else passes through atpParseMethod. *)
atpScheduleFor["VampirePortfolio"] := $VampirePortfolio;
atpScheduleFor["VampirePortfolio", _, _] := $VampirePortfolio;

(* Method -> "VampirePortfolioCompact": a 3-entry rotation suitable
   for small TimeConstraints where the 10-entry $VampirePortfolio
   would give each slice a sliver (TC=5 -> 0.5s/entry, not enough
   to crack much).  At TC=5 each entry gets ~1.67s; at TC=15 ~5s.
   Picks one entry from each of the three lever families exercised
   by the full portfolio: Vampire flagship, Twee redundancy, and a
   weight-tuned completion fallback. *)
$VampirePortfolioCompact = {
    "VampireUEQ",
    "Twee",
    {"Completion", "CriticalPairWeight" -> "Mix2", "AutoPrecedence" -> True, "AutoMaxWeight" -> 20}
};
atpParseMethod["VampirePortfolioCompact"] :=
    {-2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, None, 0, 1, 0, 0, 0, 0, 0, None, 0};
atpScheduleFor["VampirePortfolioCompact"] := $VampirePortfolioCompact;
atpScheduleFor["VampirePortfolioCompact", _, _] := $VampirePortfolioCompact;

(* Method -> "AllPresets": a 4-entry rotation through every named
   single-config preset (Waldmeister, VampireUEQ, Twee, EProver).
   For users who want a "try every approach" sweep without spelling
   out each preset.  At TC=20 each entry gets ~5s; at TC=60 each
   gets ~15s.  Useful as a portfolio when the autotuner's structure
   guess might be wrong. *)
$AtpAllPresets = {"Waldmeister", "VampireUEQ", "Twee", "EProver"};
atpParseMethod["AllPresets"] :=
    {-2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, None, 0, 1, 0, 0, 0, 0, 0, None, 0};
atpScheduleFor["AllPresets"] := $AtpAllPresets;
atpScheduleFor["AllPresets", _, _] := $AtpAllPresets;

atpParseMethod[m_] := (
    Message[TFindProof::badmethod, m]; atpParseMethod[Automatic]);

(* Strategy schedule (Waldmeister-style portfolio).  Automatic and
   "Portfolio" expand to an ORDERED list of concrete Method configs
   tried in turn until one proves+verifies; a concrete Method is its
   own one-element schedule (no portfolio).  Ordering matters: cheap,
   broadly-effective configs first so easy goals close immediately and
   only hard goals pay for the later ordering/weight variants.
     1. Mix2 weight   -- the single best general weight (default).
     2. LPO + auto-precedence -- structural / combinator reductions
        KBO cannot orient (variable-duplicating rules).
     3. GT weight     -- the engine's bare default; occasionally
        reaches a proof the others' CP order misses.
     4. GoalDirected  -- the MNF bidirectional front search, the only
        config that closes a symmetric goal whose two sides never meet
        at a single normal form (Boolean Noncontradiction /
        ExcludedMiddle / DoubleNegation, Sheffer Commutativity).  Last
        because it runs the front search alongside completion on every
        step, so a goal the cheaper completion configs already close
        never pays for it.

   THE ZOO IS REACHED THROUGH STRUCTURE-AWARE FRONT-LOADING by
   atpTunedSchedule (Method -> Automatic), not by extending this
   sequential schedule -- a 4-entry default keeps Method -> Automatic
   fast on the easy 95% of inputs and only the matched structure case
   pays for the specialized preset (Waldmeister / SInE / deep MNF). *)
$AtpSchedule = {
    {"Completion", "CriticalPairWeight" -> "Mix2"},
    {"Completion", "Ordering" -> "LPO", "AutoPrecedence" -> True},
    {"Completion", "CriticalPairWeight" -> "Gt"},
    "GoalDirected"
};
(* "Portfolio" is the FIXED schedule above.  Automatic is PROBLEM-AWARE:
   it front-loads a tailored config for the detected algebraic structure,
   then APPENDS $AtpSchedule as a fallback tail so it can never prove less
   than the fixed portfolio (see atpAutoTune).  atpScheduleFor's two-arg
   form threads the axioms+conjecture so Automatic can analyze them. *)
atpScheduleFor["Portfolio"] := $AtpSchedule;
atpScheduleFor["Portfolio", _, _] := $AtpSchedule;
atpScheduleFor[Automatic, axioms_, conjecture_] :=
    atpTunedSchedule[axioms, conjecture];
atpScheduleFor[Automatic] := $AtpSchedule;          (* no problem in hand *)
atpScheduleFor[m_, _, _] := {m};
atpScheduleFor[m_] := {m};

(* === Introspective return-type machinery =========================

   TFindProof's optional LAST positional argument selects what
   the call returns instead of (or alongside) the heavy ProofObject.  A
   single String returns that one value bare; a list of Strings returns
   an Association keyed by the requested names; All returns an
   Association of every spec.  The default ("ProofObject") returns the
   bare ProofObject, so existing call shapes are unchanged. *)
$AtpReturnSpecs = {"ProofObject", "TProofObject", "Lemmas", "PreprocessedAxioms",
    "RelevantAxioms", "UsedAxioms", "RawTrace", "Statistics", "Status", "Path",
    "AppliedMethod", "WallTime", "PortfolioTrace", "Counterexample", "TPTP", "ProofSteps"};

atpReturnSpecQ[All] := True;
atpReturnSpecQ[x_String] := MemberQ[$AtpReturnSpecs, x];
atpReturnSpecQ[x_List] :=
    x =!= {} && AllTrue[x, StringQ[#] && MemberQ[$AtpReturnSpecs, #] &];
atpReturnSpecQ[_] := False;

(* A terminal-status code -> a human "Proved"/"Saturated"/"TimedOut"/
   "Failed" tag.  PROVED(1) -> Proved; QUEUE_EMPTY(4) -> Saturated (a
   finite complete system; the natural completion-mode terminal state);
   TIMEOUT(3) -> TimedOut; everything else -> Failed. *)
atpReturnStatus[code_] := Switch[code,
    1, "Proved", 4, "Saturated", 3, "TimedOut", "Aborted", "Aborted", _, "Failed"];

(* The completion rule set (cRes["MainRules"], a list of decoded
   {lhs, rhs} expression pairs) rendered as inert equations.  Inactive
   blocks evaluation so an oriented `a -> a`-style rule renders as a
   real Equal rather than collapsing to True. *)
atpMainRulesLemmas[cRes_] := Block[{mr = cRes["MainRules"]},
    If[ ListQ[mr],
        Inactive[Equal][#[[1]], #[[2]]] & /@ mr,
        {}]
];

(* A small run-stats Association derived purely from cRes. *)
atpStatisticsAssoc[cRes_] := <|
    "Status" -> atpReturnStatus[cRes["Status"]],
    "Steps" -> If[ ListQ[cRes["MainSteps"]], Length[cRes["MainSteps"]], 0],
    "Rules" -> If[ ListQ[cRes["MainRules"]], Length[cRes["MainRules"]], 0],
    "Trace" -> If[ IntegerQ[cRes["NTrace"]], cRes["NTrace"], 0],
    "QueueSize" -> Replace[cRes["NCps"], Except[_Integer] -> 0]
|>;

(* ----- countermodel from a saturated completion -----
   When the C engine SATURATES (Status 4 / QUEUE_EMPTY) without proving the
   goal, it has produced a finite ground-convergent rewrite system.  The
   equational dual of FindEquationalProof's countermodel-bearing Failure:
   normalize the (skolemized, hence ground) two sides of the goal against the
   completed rules; distinct normal forms witness that the goal is NOT a
   consequence, and the convergent system is the deciding model (the initial
   term algebra).  A real disproof, not a timeout.

   Soundness gate.  Unfailing completion can saturate with UNORIENTABLE
   equations (e.g. commutativity `x*y == y*x`), which it stores in MainRules
   with an arbitrary orientation and applies only via ordered rewriting.
   Reusing the engine's order here would mean re-deriving its KBO/LPO
   precedence; instead we restrict to the case that needs no ordered
   rewriting: every MainRule must be strictly size-reducing under all
   substitutions (atpRuleSizeReducingQ).  That guarantees (a) `//.`
   terminates and (b) the saturated set contains no unorientable equation
   (those have equal size on both sides), so the rules form an ordinary
   terminating TRS whose joinable critical pairs (saturation) make it
   convergent for the FULL theory -- and NF comparison decides ground
   equality soundly and completely.  If any rule fails the gate (AC /
   commutative-saturated theories) we decline rather than risk an unsound
   verdict. *)

(* A {lhs, rhs} rule is strictly size-reducing under every substitution iff
   LeafCount[lhs] > LeafCount[rhs] AND no variable occurs more often in rhs
   than in lhs (so no instantiation can flip the size).  Both conditions
   together make the rule -- and hence any set of such rules -- terminating
   under `//.`. *)
atpRuleSizeReducingQ[{l_, r_}, varSyms_List] :=
    LeafCount[l] > LeafCount[r] && AllTrue[varSyms, Count[l, #, {0, Infinity}] >= Count[r, #, {0, Infinity}] &];
atpRuleSizeReducingQ[_, _] := False;

(* ===== CounterexampleObject: a summary-boxed disproof artifact =====
   The equational dual of ProofObject, mirroring the Wolfram Function
   Repository's FindEquationalCounterexample result shape:
       CounterexampleObject[method, proposition, axioms,
           <|"Setup" -> model, "Counterexample" -> witness, ...|>]
   `co["Setup"]` follows FindFiniteModels' structure for a finite model and
   carries the convergent rules for an infinite initial term algebra. *)

$atpCeProps = {"Status", "Method", "Proposition", "Goal", "Axioms",
    "Hypotheses", "Setup", "Model", "Counterexample", "Witness",
    "NormalForms", "Domain", "FalsificationFunction",
    "VerificationFunction", "Data", "Properties"};

(* ----- self-certifying functions -----
   The equational dual of ProofObject's GenerateFalsificationFunction /
   GenerateVerificationFunction, mirroring the WFR FindEquationalCounterexample's
   FalsificationFunction / VerificationFunction: a nullary Function that
   evaluates the goal in the refuting model -- co["FalsificationFunction"][]
   returns False (the goal fails there) -- or the axioms --
   co["VerificationFunction"][] returns True (they hold there). *)

atpCeKind[d_Association] := Which[
    IntegerQ[d["Domain"]] && AssociationQ[d["Setup"]], "Finite",
    ListQ[d["Setup"]],                                 "Rules",
    AssociationQ[d["Setup"]],                          "Boolean",
    True,                                              "Unknown"];

(* Operator/constant interpretation rules from a finite-algebra Setup.
   FindFiniteModels tables are 0-indexed; shift to 1-indexed so the
   Part-indexing `table[[##]]&` and integer constants line up (the WFR form). *)
atpCeFiniteRules[setup_Association] := Join[
    Cases[Normal[setup],
        (op_ -> t_List) :> (op -> With[{t1 = t + 1}, (t1[[##]] &)])],
    Cases[Normal[setup],
        (cn_ -> v_Integer) :> (cn -> v + 1)]];

(* The universally-quantified axioms instantiated over the finite domain
   {1, ..., k}: each ForAll body substituted at every assignment of its
   variables to a domain element, ground axioms kept as-is.  Pre-expanded at
   construction so the verification function's body is a literal conjunction of
   ground formulas rather than a deferred Map. *)
atpCeAxiomInstances[axioms_List, k_Integer] := Flatten @ Map[
    ax |-> If[ MatchQ[ax, _ForAll],
        With[{vars = Flatten[{ax[[1]]}], body = ax[[2]]},
            Map[t |-> (body /. Thread[vars -> t]),
                Tuples[Range[k], Length[vars]]]],
        {ax}],
    axioms];

(* {lhs, rhs} of each axiom (ForAll stripped) -- the rewrite-rule case checks
   both sides normalize to the same term. *)
atpCeAxiomPairs[axioms_List] := Map[
    ax |-> With[{body = If[ MatchQ[ax, _ForAll], ax[[2]], ax]},
        {body[[1]], body[[2]]}],
    axioms];

(* The produced functions are self-contained and built only from System`
   heads (ReplaceAll, ReplaceRepeated, And, SameQ, Apply) over the model
   interpretation -- no private-context symbols, Slot `##` (as in the WFR's
   `table[[##]]&`) carries operator arities. *)
atpCeFalsificationFunction[CounterexampleObject[_, p_, _, d_Association]] :=
    Switch[atpCeKind[d],
        "Finite",
            With[{prop = p, r = atpCeFiniteRules[d["Setup"]]},
                Function[{}, prop /. r]],
        "Boolean",
            With[{prop = p, r = Normal[d["Setup"]]},
                Function[{}, prop /. r]],
        (* Initial term algebra: two ground terms are equal iff they share a
           normal form, so the goal's Equal / Unequal evaluates as SameQ /
           UnsameQ of the normalized sides (a symbolic `==` would not reduce). *)
        "Rules",
            With[{cmp = If[ MatchQ[p, _Equal], SameQ, UnsameQ],
                  l = p[[1]], r = p[[2]], rl = d["RewriteRules"]},
                Function[{}, cmp[l //. rl, r //. rl]]],
        _, Missing["NotAvailable"]];

atpCeVerificationFunction[CounterexampleObject[_, _, ax_, d_Association]] :=
    Switch[atpCeKind[d],
        "Finite",
            With[{inst = atpCeAxiomInstances[ax, d["Domain"]],
                  r = atpCeFiniteRules[d["Setup"]]},
                Function[{}, And @@ (inst /. r)]],
        "Boolean",
            With[{hyps = ax, r = Normal[d["Setup"]]},
                Function[{}, And @@ (hyps /. r)]],
        "Rules",
            With[{pairs = atpCeAxiomPairs[ax], rl = d["RewriteRules"]},
                Function[{}, And @@ (((#1 //. rl) === (#2 //. rl) &) @@@ pairs)]],
        _, Missing["NotAvailable"]];

(co : CounterexampleObject[m_, p_, ax_, d_Association])[key_String] :=
    Switch[key,
        "Status",                    "Refuted",
        "Method",                    m,
        "Proposition" | "Goal",      p,
        "Axioms" | "Hypotheses",     ax,
        "Setup" | "Model",           Lookup[d, "Setup", Missing["NotAvailable"]],
        "Counterexample" | "Witness", Lookup[d, "Counterexample", Missing["NotAvailable"]],
        "NormalForms",               Lookup[d, "NormalForms", Missing["NotAvailable"]],
        "Domain",                    Lookup[d, "Domain", Missing["NotAvailable"]],
        "FalsificationFunction",     atpCeFalsificationFunction[co],
        "VerificationFunction",      atpCeVerificationFunction[co],
        "Data",                      d,
        "Properties",                $atpCeProps,
        _,                           Lookup[d, key, Missing["UnknownProperty", key]]];
(CounterexampleObject[m_, p_, ax_, d_Association])[All] := d;

(* A small static icon (a 3x3 operation-table grid with the falsifying cell
   highlighted) -- self-contained boxes, no front end / Graph layout needed,
   so it renders in a headless documentation build. *)
$atpCeIcon := $atpCeIcon = With[{red = RGBColor[0.86, 0.21, 0.27]},
    Graphics[
        {EdgeForm[GrayLevel[0.6]], FaceForm[GrayLevel[0.93]],
         Table[Rectangle[{i, j}, {i + 1, j + 1}], {i, 0, 2}, {j, 0, 2}],
         FaceForm[red], Rectangle[{2, 0}, {3, 1}]},
        ImageSize -> 22, PlotRangePadding -> 0]];

CounterexampleObject /: MakeBoxes[
        co : CounterexampleObject[m_, p_, ax_, d_Association], fmt_] :=
    BoxForm`ArrangeSummaryBox[
        CounterexampleObject,
        co,
        $atpCeIcon,
        {BoxForm`SummaryItem[{"Method: ", m}],
         BoxForm`SummaryItem[{"Goal: ", Short[p, 1]}]},
        {BoxForm`SummaryItem[{"Domain: ",
            Replace[Lookup[d, "Domain", Missing[]],
                k_Integer :> Row[{k, " element", If[k == 1, "", "s"]}]]}],
         BoxForm`SummaryItem[{"Model: ", Short[Lookup[d, "Setup", Missing[]], 2]}],
         BoxForm`SummaryItem[{"Counterexample: ",
            Short[Lookup[d, "Counterexample", Missing[]], 1]}]},
        fmt,
        "Interpretable" -> Automatic];

(* ----- finite model from a congruence-closure quotient -----
   Render the SAT quotient TSatEUF returns (a list of equivalence classes of
   ground subterms) as a finite algebra in FindFiniteModels' structure: a
   domain {0, ..., k-1} (one element per class), each n-ary operator as a
   k^n Cayley table, each constant as its domain element.  The quotient is a
   PARTIAL model (only the seen input combinations are determined); unseen
   cells are completed with element 0, which is sound because the asserted
   (dis)equalities mention only seen terms, so no completion can violate
   them.  The result is a total finite model refuting the goal. *)

(* term -> 0-based class index, as an Association for O(1) lookup. *)
atpClassIndex[classes_List] :=
    Association @ Flatten @ MapIndexed[
        {cls, pos} |-> ((# -> pos[[1]] - 1) & /@ cls),
        classes];

(* The k^n Cayley table for operator f of arity n: entry [i1, ..., in]
   (0-based domain elements) is the class of the seen compound f[t1, ..., tn]
   whose argument classes are i1, ..., in, or 0 when no such compound was
   seen.  Built flat over Tuples then reshaped row-major, matching
   FindFiniteModels' `table[[i1 + 1, ..., in + 1]]` indexing. *)
atpCayleyTable[f_, n_Integer, k_Integer, terms_List, idx_Association] :=
    Module[{seen, dom = Range[0, k - 1]},
        seen = Association @ Cases[terms,
            c_ /; Head[c] === f && Length[c] === n :>
                ((idx /@ (List @@ c)) -> idx[c])];
        ArrayReshape[
            Lookup[seen, Tuples[dom, n], 0],
            ConstantArray[k, n]]];

atpFiniteModelFromClasses[classes_List] :=
    Module[{idx = atpClassIndex[classes], terms = Flatten[classes],
            compounds, sig, model = <||>},
        compounds = Select[terms, ! AtomQ[#] &];
        sig = DeleteDuplicates[{Head[#], Length[#]} & /@ compounds];
        Scan[(model[#[[1]]] = atpCayleyTable[#[[1]], #[[2]], Length[classes],
            terms, idx]) &, sig];
        Scan[(model[#] = idx[#]) &,
            DeleteDuplicates @ Select[terms, AtomQ]];
        <|"Model" -> model, "Domain" -> Length[classes], "Index" -> idx|>];

(* A problem is ground when neither goal nor axioms carry a quantifier or a
   pattern variable -- the precondition for the congruence-closure route. *)
atpGroundProblemQ[goal_, axioms_] :=
    FreeQ[{goal, axioms},
        ForAll | Exists | _Pattern | _Blank | _BlankSequence | _BlankNullSequence];

(* Ground entailment refutation via congruence closure: assert the hypotheses
   together with the negated goal and run TSatEUF.  SAT means the goal is not
   entailed and the quotient is a finite refuting model, returned as a
   CounterexampleObject whose Setup is the FindFiniteModels-style algebra.
   $Failed when the problem is non-ground or the entailment actually holds
   (UNSAT). *)
atpGroundCounterexample[goalIn_, hypsIn_List] :=
    Module[{strip, goal, hyps, eqs, diseqs, res, fm, sides},
        strip = # /. {Inactive[Equal][a_, b_] :> Equal[a, b],
            Inactive[Unequal][a_, b_] :> Unequal[a, b]} &;
        goal = strip[goalIn];
        hyps = strip /@ hypsIn;
        If[ ! atpGroundProblemQ[goal, hyps] || ! MatchQ[goal, _Equal | _Unequal], Return[$Failed]];
        {eqs, diseqs} = collectLiterals[Append[hyps, negate[goal]]];
        If[ eqs === $Failed, Return[$Failed]];
        res = TSatEUF[eqs, diseqs];
        If[ res["Status"] =!= "SAT", Return[$Failed]];
        fm = atpFiniteModelFromClasses[res["Classes"]];
        sides = List @@ goal;
        CounterexampleObject["CongruenceClosure", Activate[goalIn],
            Activate /@ hypsIn,
            <|"Setup" -> fm["Model"], "Domain" -> fm["Domain"],
              "Counterexample" ->
                  AssociationThread[sides, Lookup[fm["Index"], sides, 0]]|>]];

$atpFiniteModelCap = 64;

(* Best-effort finite model for the saturated-TRS case: enumerate the initial
   term algebra's carrier by closing the goal's ground constants under the
   operators, normalizing at each step, until a fixpoint (finite model) or the
   cap (treat as infinite -> decline, fall back to the rule presentation).
   When it closes, the carrier IS the initial algebra and the operation tables
   are exact, so the model is in FindFiniteModels structure -- the saturated
   analog of the congruence-closure quotient. *)
atpFiniteModelFromRules[rules_List, varSyms_List, seedTerms_List] :=
    Module[{rl, normalize, ops, consts, dom, idxOf, model = <||>, changed = True, elt},
        rl = cplAsRule[#, varSyms] & /@ rules;
        normalize = Function[t, t //. rl];
        ops = DeleteDuplicates @ Cases[
            Join[First /@ rules, Last /@ rules, seedTerms],
            c_ /; (! AtomQ[c] && ! MatchQ[Head[c], List | Inactive]) :>
                {Head[c], Length[c]}, {0, Infinity}];
        consts = DeleteDuplicates @ Cases[seedTerms, a_ /; AtomQ[a], {0, Infinity}];
        dom = DeleteDuplicates[normalize /@ consts];
        If[ dom === {} || ops === {}, Return[$Failed]];
        While[ changed && Length[dom] <= $atpFiniteModelCap,
            changed = False;
            Do[ Do[ elt = normalize[op[[1]] @@ tup];
                    If[ ! MemberQ[dom, elt], AppendTo[dom, elt]; changed = True],
                   {tup, Tuples[dom, op[[2]]]}],
               {op, ops}]];
        If[ Length[dom] > $atpFiniteModelCap, Return[$Failed]];
        idxOf = Association @ MapIndexed[# -> (#2[[1]] - 1) &, dom];
        Scan[ Function[op,
            model[op[[1]]] = ArrayReshape[
                (idxOf[normalize[op[[1]] @@ #]] &) /@ Tuples[dom, op[[2]]],
                ConstantArray[Length[dom], op[[2]]]]], ops];
        Scan[ (model[#] = idxOf[normalize[#]]) &, consts];
        <|"Model" -> model, "Domain" -> Length[dom], "Index" -> idxOf|>];

atpSaturationCountermodel[bundle_] := Block[
    {cRes = bundle["cRes"], enc = bundle["enc"], rules, varSyms, conjPair,
     normalize, nfL, nfR, goal, axioms, fm, data},
    If[ !AssociationQ[cRes] || cRes["Status"] =!= 4, Return[$Failed]];
    rules = cRes["MainRules"];
    conjPair = enc["ConjPair"];
    varSyms = Replace[cRes["VarSyms"], Except[_List] -> {}];
    If[ !ListQ[rules] || !ListQ[conjPair] || Length[conjPair] =!= 2,
        Return[$Failed]];
    (* Sound-gate: bail unless the whole saturated set is a terminating TRS
       (no unorientable equations). *)
    If[ !AllTrue[rules, atpRuleSizeReducingQ[#, varSyms] &], Return[$Failed]];
    normalize = Function[t, t //. (cplAsRule[#, varSyms] & /@ rules)];
    {nfL, nfR} = normalize /@ conjPair;
    If[ nfL === nfR, Return[$Failed]];  (* joinable => goal holds; decline *)
    goal = Activate @ holdToInactive[enc["ConjHCRaw"]];
    axioms = Activate /@ holdToInactive /@ enc["AxHCsRaw"];
    (* "when possible" build a finite model in FindFiniteModels structure;
       else carry the convergent rules as the (infinite initial algebra). *)
    fm = atpFiniteModelFromRules[rules, varSyms,
        DeleteDuplicates @ Cases[conjPair, _ ? AtomQ, {0, Infinity}]];
    data = If[ AssociationQ[fm],
        <|"Setup" -> fm["Model"], "Domain" -> fm["Domain"],
          "NormalForms" -> {nfL, nfR},
          "Counterexample" -> AssociationThread[conjPair,
              Lookup[fm["Index"], {nfL, nfR}]]|>,
        <|"Setup" -> atpMainRulesLemmas[cRes],
          "NormalForms" -> {nfL, nfR},
          (* the patternized rewrite rules drive the Falsification /
             Verification functions for the infinite initial-algebra case. *)
          "RewriteRules" -> (cplAsRule[#, varSyms] & /@ rules),
          "Counterexample" -> AssociationThread[conjPair, {nfL, nfR}]|>];
    CounterexampleObject["SaturationNormalForm", goal, axioms, data]
];

(* Project a finished run (the prove/completion bundle) onto a return
   spec.  `bundle` carries "enc", "cRes", "ProofObject", and the lazily
   computed "RelevantAxioms" thunk.  A single String returns its value
   bare; a list returns an Association of just those keys; All returns
   every spec. *)
(* Emit the requested proof form: the built-in ProofObject (default) or
   the native TProofObject (TProofObject.wl).  A non-ProofObject value
   ($Failed, a CounterexampleObject) passes through unchanged.  The form
   is dynamically scoped from the TFindProof entry ($atpEmitForm, set in
   the entry Block) rather than threaded through the bundle, so it survives
   the portfolio's recursive atpProveBundle calls. *)
$atpEmitForm = "ProofObject";
atpEmitProof[po_ProofObject, "TProofObject"] := atpProofObjectToTProofObject[po];
atpEmitProof[po_, _] := po;

(* Problem name for the "TPTP" spec's SZS header; the File / string entries
   Block-scope it to the input's basename. *)
$atpProblemName = "problem";

(* SZS + TPTP CNFRefutation exporter for the "TPTP" return spec.  Walks the
   ProofObject's dataset and emits one cnf() per step: inputs as `axiom`, the
   goal negated as `negated_conjecture`, each critical-pair / substitution
   lemma as a `plain` step whose inference() cites its parents, closing with
   $false.  Every derived step is a genuine status(thm) consequence of its
   cited parents (the ProofObject's own ProofFunction verifies the proof), so
   the derivation is GDV-checkable.  The ProofObject's variables (and any
   pattern x_) are TPTP variables (atpTptpVarNames); every other symbol is a
   functor or constant under its own name, single-quoted when that is no TPTP
   lower word (atpTptpWord), as is a String head TPTPImport gave. *)
atpProofObjectToTPTP[po : ProofObject[_, _, _, data_Association], problem_String] := Module[
    {tp, ds, axName, pname, lines, vname},
    ds = Normal[po["ProofDataset"]];
    vname = atpTptpVarNames[DeleteDuplicates @ Join[
        Cases[Lookup[data, "Variables", {}], _Symbol],
        Cases[ds, Verbatim[Pattern][s_Symbol, _] :> s, {0, Infinity}, Heads -> True]]];
    tp[HoldForm[e_]] := tp[e];
    tp[Equal[l_, r_]] := tp[l] <> " = " <> tp[r];
    tp[Verbatim[Pattern][s_Symbol, _]] := tp[s];
    tp[s_Symbol] := Lookup[vname, s, atpTptpWord[SymbolName[s]]];
    tp[n_Integer | n_Rational] := ToString[n, InputForm];
    tp[h_String[]] := atpTptpWord[h];
    tp[h_[a__]] := Replace[h, {f_Symbol :> atpTptpWord[SymbolName[f]], f_String :> atpTptpWord[f], f_ :> atpTptpWord[ToString[f, InputForm]]}] <>
        "(" <> StringRiffle[tp /@ {a}, ","] <> ")";
    tp[e_] := atpTptpWord[ToString[e, InputForm]];
    axName = Association @ Cases[Normal[Keys[ds]], k : {"Axiom", n_} :> (k -> "ax" <> ToString[n])];
    pname[k : {"Axiom", _}] := axName[k];
    pname[{"CriticalPairLemma", n_}] := "cpl" <> ToString[n];
    pname[{"SubstitutionLemma", n_}] := "sl" <> ToString[n];
    pname[{"Hypothesis", _}] := "negated_conjecture";
    lines = Flatten @ Last @ Reap @ KeyValueMap[
        Function[{key, rec},
            With[{tag = key[[1]], st = rec["Statement"], pf = rec["Proof"]},
                Switch[tag,
                    "Axiom",
                        Sow["cnf(" <> pname[key] <> ", axiom, " <> tp[st] <> ")."],
                    (* the goal's variables are Skolem constants in its negation *)
                    "Hypothesis",
                        Block[{vname = ("sk_" <> #) & /@ vname},
                            With[{s = st /. HoldForm[Equal[l_, r_]] :> {tp[l], tp[r]}},
                                Sow["cnf(negated_conjecture, negated_conjecture, " <> s[[1]] <> " != " <> s[[2]] <> ")."]]],
                    "CriticalPairLemma",
                        Sow["cnf(cpl" <> ToString[key[[2]]] <> ", plain, " <> tp[st] <> ", inference(sup, [status(thm)], [" <> pname[pf["Construct"]] <> ", " <> pname[pf["MatchingConstruct"]] <> "]))."],
                    "SubstitutionLemma",
                        Sow["cnf(sl" <> ToString[key[[2]]] <> ", plain, " <> tp[st] <> ", inference(rw, [status(thm)], [" <> pname[pf["Input"]] <> ", " <> pname[pf["Construct"]] <> "]))."],
                    "Conclusion",
                        Sow["cnf(contradiction, plain, $false, inference(rw, [status(thm)], [negated_conjecture, " <> pname[pf["Construct"]] <> "]))."]
                ]
            ]], ds];
    StringRiffle[
        Join[
            {"% SZS status Unsatisfiable for " <> problem, "% SZS output start CNFRefutation for " <> problem},
            lines,
            {"% SZS output end CNFRefutation for " <> problem}],
        "\n"]
]
atpProofObjectToTPTP[_, problem_String] := $Failed;

(* A Wolfram name as a TPTP word: itself when it is one (a lower-case letter, then letters, digits
   and underscores), else single-quoted, a character outside printable ASCII written as its \[Name]
   or \:xxxx form. *)
atpTptpWord[w_String] := If[ StringMatchQ[w, RegularExpression["[a-z][A-Za-z0-9_]*"]], w,
    "'" <> StringReplace[atpTptpAscii[w], {"\\" -> "\\\\", "'" -> "\\'"}] <> "'"]
atpTptpAscii[w_String] := StringJoin[
    If[ 32 <= # <= 126, FromCharacterCode[#],
        StringTake[ToString[FromCharacterCode[#], InputForm, CharacterEncoding -> "PrintableASCII"], {2, -2}]] & /@
    ToCharacterCode[w]]

(* Variables as TPTP variables: the Wolfram name with an upper-case first letter when it is a word,
   else X1, X2, ... by position; a name taken already gets _ and the position. *)
atpTptpVarNames[vars_List] := Module[{seen = <||>},
    Association @ MapIndexed[
        Function[{v, i}, Module[{c = SymbolName[v]},
            c = If[ StringMatchQ[c, RegularExpression["[A-Za-z][A-Za-z0-9_]*"]], Capitalize[c], "X" <> ToString[First[i]]];
            If[ KeyExistsQ[seen, c], c = c <> "_" <> ToString[First[i]]];
            seen[c] = True;
            v -> c]],
        vars]]

atpReturnValue[bundle_, "ProofObject"] := atpEmitProof[bundle["ProofObject"], $atpEmitForm];
atpReturnValue[bundle_, "TProofObject"] := atpProofObjectToTProofObject[bundle["ProofObject"]];
atpReturnValue[bundle_, "TPTP"] := atpProofObjectToTPTP[bundle["ProofObject"], $atpProblemName];
(* "ProofSteps": the "TPTP" derivation read into steps (Clausal.wl), as on the clausal route. *)
atpReturnValue[bundle_, "ProofSteps"] := Replace[atpReturnValue[bundle, "TPTP"], s_String :> atpProofSteps[s]];
atpReturnValue[bundle_, "Lemmas"] := atpMainRulesLemmas[bundle["cRes"]];
atpReturnValue[bundle_, "PreprocessedAxioms"] :=
    holdToInactive /@ bundle["enc"]["AxHCsRaw"];
atpReturnValue[bundle_, "RelevantAxioms"] := bundle["RelevantAxioms"];

(* "UsedAxioms": the axioms as given that the proof cites, in their given order.  The proof keeps
   only the axioms it cites, renumbered, and may state one turned around with its variables
   renamed, so each given axiom is matched to the proof's Axiom rows up to both. *)
atpReturnValue[bundle_, "UsedAxioms"] := atpUsedAxioms[bundle["ProofObject"]];

atpUsedAxioms[ProofObject[_, _, axioms_, data_Association]] := With[{
    cited = Union @@ Cases[Lookup[data, "Proof", {}],
        HoldPattern[{"Axiom", _} -> row_Association] :>
            atpAlphaForms[Replace[row["Statement"], HoldForm[e_] :> Hold[e]], Lookup[data, "Variables", {}]]]
},
    Select[Flatten[{axioms}], IntersectingQ[atpAlphaForms[Hold[#], {}], cited] &]
];
atpUsedAxioms[_] := $Failed;

(* The forms of a held statement up to renaming its variables (the given ones, its ForAll's and
   its patterns') and, for an equation, the order of its sides. *)
atpAlphaForms[h_Hold, vars_List] := With[{
    vs = Union[vars, Flatten[Cases[h, HoldPattern[ForAll][v_, __] :> {v}, {0, Infinity}]],
        Cases[h, Verbatim[Pattern][s_Symbol, _] :> s, {0, Infinity}]]
},
    atpAlphaCanon[#, vs] & /@ atpHeldSides[h /. Verbatim[Pattern][s_Symbol, _] :> s]
];

atpHeldSides[Hold[ForAll[_, b_]]] := atpHeldSides[Hold[b]];
atpHeldSides[Hold[ForAll[_, _, b_]]] := atpHeldSides[Hold[b]];
atpHeldSides[Hold[(Equal | Rule | TwoWayRule | Inactive[Equal])[l_, r_]]] := {Hold[l, r], Hold[r, l]};
atpHeldSides[h_Hold] := {h};

atpAlphaCanon[h_Hold, vars_List] := With[{names = DeleteDuplicates @ Cases[h, s_Symbol /; MemberQ[vars, s], {-1}, Heads -> True]},
    h /. Thread[names -> Array[atpAlphaVar, Length[names]]]
];
atpReturnValue[bundle_, "RawTrace"] := With[{cR = bundle["cRes"]},
    Module[{rw = cR["TraceRaw"], offs = cR["TraceOffsets"]},
        If[ ! ListQ[offs], Return[$Failed]];
        Table[
            Block[{c = offs[[k]], reason, posLen, pos},
                reason = rw[[c + 1]]; posLen = rw[[c + 6]];
                pos = If[ posLen === 0, {}, rw[[c + 7 ;; c + 6 + posLen]]];
                <|
                    "Reason" -> reason,
                    "ParentA" -> rw[[c + 2]],
                    "ParentB" -> rw[[c + 3]],
                    "LhsRaw" -> rw[[c + 4]],
                    "RhsRaw" -> rw[[c + 5]],
                    "Pos" -> (pos + 1),
                    "Side" -> If[ reason === $TraceNormStep, rw[[c + 6 + posLen + 1]], 0],
                    "Fwd" -> If[ reason === $TraceNormStep, rw[[c + 6 + posLen + 2]], 1]
                |>
            ]
            ,
            {k, Length[offs]}
        ]
    ]
];
atpReturnValue[bundle_, "Statistics"] := atpStatisticsAssoc[bundle["cRes"]];
atpReturnValue[bundle_, "Status"] :=
    atpReturnStatus[bundle["cRes"]["Status"]];
(* "Path" -> the witnessing rewrite path of a proved goal: the list of
   terms from the conjecture's lhs to its rhs, assembled from the goal
   chain the C engine recorded (MnfSteps when the bidirectional MNF
   search closed the goal, MainSteps otherwise).  Side-0 steps rewrite
   the running lhs and side-1 steps the running rhs (a multi-goal step
   is tagged 2*g + side), so each conjunct's path is its lhs chain
   forward, then its rhs chain reversed through the shared normal
   form.  A multi-goal conjunction returns one path per conjunct.
   $Failed when the run did not prove, no goal chain was recorded, or
   the recorded chain does not connect. *)
atpChainPath[start_, steps_List] := Block[{afters = #["After"] & /@ steps},
    If[ (#["Before"] & /@ steps) === Most @ Prepend[afters, start],
        Prepend[afters, start],
        $Failed]
]

atpGoalPaths[bundle_] := Block[{cRes, steps, cjps, paths},
    cRes = bundle["cRes"];
    If[ ! AssociationQ[cRes] || cRes["Status"] =!= 1, Return[$Failed]];
    (* MNF steps exist only for a goal with no single-NF chain (one
       conjunct of a conjunction, goal-tagged like MainSteps), so the
       two blocks together hold every conjunct's chain once. *)
    steps = Join[Replace[cRes["MainSteps"], Except[_List] -> {}],
        Replace[cRes["MnfSteps"], Except[_List] -> {}]];
    If[ steps === {} && ! ListQ[cRes["MainSteps"]], Return[$Failed]];
    cjps = bundle["enc"]["ConjPairs"] /.
        Verbatim[Pattern][s_Symbol, _] :> s;
    If[ cjps === {}, Return[$Failed]];
    paths = Table[
        Block[{gSteps, fwd, bwd},
            gSteps = Select[steps, Quotient[#["Side"], 2] === g - 1 &];
            fwd = atpChainPath[cjps[[g, 1]], Select[gSteps, EvenQ[#["Side"]] &]];
            bwd = atpChainPath[cjps[[g, 2]], Select[gSteps, OddQ[#["Side"]] &]];
            If[ fwd === $Failed || bwd === $Failed || Last[fwd] =!= Last[bwd],
                $Failed,
                Join[fwd, Rest @ Reverse @ bwd]]
        ],
        {g, Length[cjps]}];
    Which[
        MemberQ[paths, $Failed], $Failed,
        Length[paths] === 1, First[paths],
        True, paths]
]

atpReturnValue[bundle_, "Path"] := atpGoalPaths[bundle]
(* "Counterexample" -> a CounterexampleObject disproving the goal, else
   $Failed.  The equational dual of "ProofObject": where "ProofObject" answers
   "is the goal derivable?", "Counterexample" answers "is the goal refutable?"
   off the same run.  A fully GROUND problem is decided by congruence closure
   (a complete decision procedure, and the quotient is a clean finite model in
   FindFiniteModels structure); a quantified problem falls to the saturated-
   completion route. *)
atpReturnValue[bundle_, "Counterexample"] :=
    Module[{enc, goal, axioms, gc},
        enc = bundle["enc"];
        goal = holdToInactive[enc["ConjHCRaw"]];
        axioms = holdToInactive /@ enc["AxHCsRaw"];
        gc = If[ atpGroundProblemQ[goal, axioms],
            atpGroundCounterexample[goal, axioms], $Failed];
        If[ gc =!= $Failed, gc, atpSaturationCountermodel[bundle]]];
(* "AppliedMethod" -> the Method config that produced this bundle.
   For a portfolio run, this is the winning schedule entry; for a
   single-config or completion run, the only entry tried.  Useful for
   debugging "what did Automatic actually try?". *)
atpReturnValue[bundle_, "AppliedMethod"] :=
    Replace[Lookup[bundle, "AppliedMethod", Missing["NotAvailable"]],
        Missing[___] :> Automatic];
(* "WallTime" -> seconds (AbsoluteTiming) the C-engine cEngineProof
   call took for the SINGLE config that produced this bundle.  For a
   portfolio run this is the WINNING config's slice only -- earlier
   non-proving slices are not summed in. *)
atpReturnValue[bundle_, "WallTime"] :=
    Replace[Lookup[bundle, "WallTime", Missing["NotAvailable"]],
        Missing[___] :> Missing["NotAvailable"]];
(* "PortfolioTrace" -> the full list of {Method, WallTime, Proved}
   records for every schedule entry the portfolio dispatcher tried,
   in order.  The last entry is the WINNING slice (Proved -> True);
   any earlier entries are non-proving slices.  For a single-config
   call, returns a single-element list with that one config. *)
atpReturnValue[bundle_, "PortfolioTrace"] :=
    Replace[Lookup[bundle, "PortfolioTrace", Missing["NotAvailable"]],
        Missing[___] :> {<|
            "Method" -> atpReturnValue[bundle, "AppliedMethod"],
            "WallTime" -> atpReturnValue[bundle, "WallTime"],
            "Proved" -> MatchQ[bundle["ProofObject"], _ProofObject]|>}];

(* A problem the encoder refused comes back as its Failure, which says why; "Status" stays a tag. *)
atpProjectReturn[f_Failure, spec_String] /; spec =!= "Status" := f;
atpProjectReturn[bundle_, spec_String] := atpNoResult[bundle, spec, atpReturnValue[bundle, spec]];
atpProjectReturn[bundle_, All] :=
    Association[# -> atpNoResult[bundle, #, atpReturnValue[bundle, #]] & /@ $AtpReturnSpecs];
atpProjectReturn[bundle_, spec_List] :=
    Association[# -> atpNoResult[bundle, #, atpReturnValue[bundle, #]] & /@ spec];

(* A spec the run has no value for (no proof, no path, no counterexample) is a Failure that says
   what the run did instead. *)
atpNoResult[bundle_, spec_, $Failed] := With[{reason = atpRunReason[bundle, spec]},
    Switch[spec,
        "Counterexample", atpOutcome[TFindProof::nocex, reason],
        "Path", atpOutcome[TFindProof::nopath, reason],
        _, atpOutcome[TFindProof::noproof, reason]]];
atpNoResult[_, _, value_] := value;

atpRunReason[bundle_, spec_] := Switch[
    Lookup[Replace[Quiet[bundle["cRes"]], Except[_Association] -> <||>], "Status", None],
    1, Switch[spec,
        "Counterexample", "the conjecture is proved",
        "Path", "the proof recorded no rewrite chain for the goal",
        _, "the proof could not be turned into a proof object"],
    2, "the conjecture is refuted",
    3, "the time limit was reached",
    4, "the completion saturated without joining the two sides of the conjecture",
    5 | "Aborted", "the prover stopped before it finished: its memory filled up or the evaluation was aborted",
    0, "the step limit MaxSteps was reached",
    _, "the prover did not finish"];

Options[TFindProof] = {
    (* Automatic resolves per-Method at run time (atpResolveMaxSteps):
       500000 under the "Waldmeister"/"WaldmeisterLazy" presets -- the
       validated deep-proof path, sized so the WolframAxioms class fits
       (OrAssociativity needs 263,551 selections) -- and the historical
       200000 for every other method.  An explicit number always wins. *)
    MaxSteps -> Automatic,
    Method -> Automatic,
    TimeConstraint -> Infinity,
    PortfolioFrontLoad -> 1,
    (* Forwarded to the Process-method builders ({Vampire,Twee,
       Waldmeister,Eprover}ProofObject) when Method is one of the
       *Process names; ignored by the internal-engine path. *)
    "Binary" -> Automatic,
    "ParseFormulas" -> False,
    "LiftToProofObject" -> Automatic,
    (* "ProofObject" (default) returns the built-in ProofObject; "TProofObject"
       returns the native, extensible thvm proof object (see TProofObject.wl). *)
    "ProofForm" -> "ProofObject"
};

(* String form: resolve theorem + theory names through
   AxiomaticTheory, then run the expression form.  The conjecture
   is the named NotableTheorem; the axioms are the theory's axiom
   list.  unquantifyFormula / CanonicalizePatterns normalize the
   quantified formulas (ForAll -> Pattern, Exists -> Skolem, then
   canonical variable names). *)
(* Normalize a conjecture argument to a flat list of equation formulas.
   A NotableTheorem value is a list of conjuncts; an Association (e.g.
   the whole NotableTheorems table) contributes its Values; nesting is
   flattened down to single ForAll / Equal formulas.  A multi-element
   result is proved as ONE multi-goal conjunction off a single
   saturation (FindEquationalProof parity). *)
atpConjList[cj_List] := Catenate[atpConjList /@ cj];
atpConjList[cj_] := {cj};

(* === AxiomaticTheory snapshot cache ================================ *)
(* The kernel's FIRST AxiomaticTheory call pays a ~0.4s one-time data
   load (measured: 0.40s first call, ~1ms every call after, any theory,
   offline) -- the single largest fixed cost of the bare named-theorem
   TFindProof call, and one FindEquationalProof never pays (it takes
   explicit axioms, so its callers resolve the theory before timing).
   Snapshot every theory's axiom list + NotableTheorems table into a
   per-machine, per-WL-version cache file under ~/.cache/thvm the first
   time any named theory resolves on this machine, and serve later
   kernels from that file (a ~ms MX Import).  Values are identical to
   the built-in's by construction (the snapshot IS the built-in's
   output, taken in-session); the file name carries $VersionNumber so a
   WL upgrade re-snapshots.  Any cache failure (unwritable directory,
   corrupt file, unknown theory name) falls through to the built-in
   unchanged.  Kill switch: THVM_ATP_NO_THEORY_CACHE=1 bypasses the
   cache entirely. *)
$atpTheoryCacheFile := FileNameJoin[{$HomeDirectory, ".cache", "thvm",
    "axiomatic_theory_" <> StringDelete[ToString[$VersionNumber],
        "." ~~ EndOfString] <> ".mx"}];
$atpTheoryCache = None;
atpTheoryCacheLoad[] := Block[{f, v},
    If[ AssociationQ[$atpTheoryCache], Return[$atpTheoryCache]];
    If[ Environment["THVM_ATP_NO_THEORY_CACHE"] =!= $Failed,
        Return[$atpTheoryCache = <||>]];
    f = $atpTheoryCacheFile;
    v = Quiet @ Check[If[ FileExistsQ[f], Import[f], $Failed], $Failed];
    If[ AssociationQ[v], Return[$atpTheoryCache = v]];
    (* First use on this machine / WL version: snapshot the built-in. *)
    v = Quiet @ Check[
        Association @ Map[
            th |-> th -> <|
                "Axioms" -> AxiomaticTheory[th],
                "NotableTheorems" -> AxiomaticTheory[th, "NotableTheorems"]
            |>,
            AxiomaticTheory[]],
        $Failed];
    If[ ! AssociationQ[v], Return[$atpTheoryCache = <||>]];
    Quiet @ Check[
        Block[{dir = DirectoryName[f], tmp},
            If[ ! DirectoryQ[dir],
                CreateDirectory[dir, CreateIntermediateDirectories -> True]];
            (* temp-write + rename so a concurrent kernel never reads a
               half-written file; the loser of a rename race just
               re-snapshots next session. *)
            tmp = f <> "." <> ToString[$ProcessID] <> ".tmp";
            Export[tmp, v, "MX"];
            Quiet[DeleteFile[f]];
            RenameFile[tmp, f]],
        Null];
    $atpTheoryCache = v
]
(* Cache-first resolution of the two AxiomaticTheory forms TFindProof
   uses; a miss (unknown name, cache off) is the built-in verbatim. *)
atpAxiomaticTheory[theory_String] := Block[{c = atpTheoryCacheLoad[]},
    If[ KeyExistsQ[c, theory], c[theory]["Axioms"], AxiomaticTheory[theory]]]
atpAxiomaticTheory[theory_String, "NotableTheorems"] :=
    Block[{c = atpTheoryCacheLoad[]},
        If[ KeyExistsQ[c, theory], c[theory]["NotableTheorems"],
            AxiomaticTheory[theory, "NotableTheorems"]]]

(* Shared core for the theory-resolved forms: resolve the named theory's
   axioms, drop the ones irrelevant to the conjecture, and prove the
   conjecture via the expression form.  One conjunct returns a single
   ProofObject; a multi-conjunct theorem is ONE multi-goal conjunction,
   returning ONE ProofObject with a {Hypothesis, g} / {Conclusion, g}
   row pair per conjunct ($Failed unless every conjunct is proved). *)
atpProveFromTheory[cjArg_, theory_String,
        opts : OptionsPattern[TFindProof]] :=
    atpProveFromTheory[cjArg, theory, "ProofObject", opts];
(* The names a conjecture uses, which the theory's variables must not take: the decoder rebuilds
   symbols by name, so a goal's constant a in any context (a documentation page's private context
   too) collides with a variable named a. *)
atpGoalNames[cj_] := DeleteDuplicates @ Cases[cj, s_Symbol /; Context[s] =!= "System`" :> SymbolName[s], {0, Infinity}, Heads -> True]
(* The returnSpec threads through to the expression-form call; a
   multi-conjunct theorem returns ONE projection for the whole
   conjunction (e.g. "Status" is a single tag). *)
atpProveFromTheory[cjArg_, theory_String, returnSpec_,
        opts : OptionsPattern[TFindProof]] := Catch[
    Block[{axRaw, axioms, cjList = atpConjList[cjArg]},
        axRaw = atpAxiomaticTheory[theory];
        If[ ! ListQ[axRaw],
            Throw[Failure["TATPParseError",
                <|"Reason" -> "AxiomaticTheory[\"" <> theory <> "\"] did not resolve to an axiom list"|>],
                "TATPError"]
        ];
        axRaw = atpApplyRelevance[axRaw, cjList,
            atpRelevanceSpec[
                OptionValue[TFindProof, {opts}, Method]]];
        axioms = CanonicalizePatterns[#, atpGoalNames[cjList]] & /@ (unquantifyFormula /@ axRaw);
        If[ Length[cjList] === 1,
            TFindProof[
                CanonicalizePatterns @ unquantifyFormula @ First[cjList],
                axioms, returnSpec, opts],
            (* Multi-conjunct theorem (e.g. BooleanAxioms DeMorgan):
               one multi-goal conjunction proved off a single engine
               saturation, returning ONE ProofObject with a
               {Hypothesis, g} / {Conclusion, g} row pair per conjunct
               (FindEquationalProof parity). *)
            TFindProof[
                CanonicalizePatterns /@ (unquantifyFormula /@ cjList),
                axioms, returnSpec, opts]
        ]
    ],
    "TATPError"
]

(* "TPTP" -> text: the native solver or an explicitly selected process reads the input. *)
TFindProof["TPTP" -> text_String, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    atpClausalText[text, returnSpec, opts];
TFindProof["TPTP" -> text_String, opts : OptionsPattern[]] :=
    atpClausalText[text, "TProofObject", opts];

(* Named NotableTheorem of a named theory.  DISAMBIGUATION: a 2-string
   call whose SECOND string is a return spec (e.g.
   TFindProof["AbelianGroupAxioms", "Lemmas"]) is the named-
   theory COMPLETION form, NOT a (theorem, theory) prove -- the prove
   form would otherwise read the spec as a theorem name.  The /; guard
   on the prove form (theory =!= a return spec) sends it to the
   completion form below. *)
TFindProof[theory_String, returnSpec_String, opts : OptionsPattern[]] /; atpReturnSpecQ[returnSpec] && ! FileExistsQ[theory] && ! atpTptpTextQ[theory] :=
    atpTheoryCompletion[theory, returnSpec, opts];
TFindProof[thm_String, theory_String, opts : OptionsPattern[]] /; ! atpReturnSpecQ[theory] := Catch[
    Block[{cjRaw, methodOpt = OptionValue[TFindProof, {opts}, Method],
            methodName, methodSubs, processDefaults},
        (* A list Method -> {"WaldmeisterProcess", "WMCLI" -> path, ...}
           carries the external-tool name as the head and its per-tool
           suboptions (the binary path, TimeConstraint, ...) as the rest;
           a bare-string Method has no suboptions.  The suboptions ride
           alongside the call options (and, listed first, take
           precedence over a same-named top-level option). *)
        methodName = If[ ListQ[methodOpt], First[methodOpt], methodOpt];
        methodSubs = If[ ListQ[methodOpt], Rest[methodOpt], {}];
        (* TFindProof's own defaults for the builder options, listed after the caller's so an
           explicit option wins and the builders' different defaults do not apply.  Automatic
           lifts Waldmeister's proof, whose protocol parses quickly into a ProofObject that
           verifies; the TPTP provers' lifts parse every formula with TPTPImport, seconds each. *)
        processDefaults = {
            "LiftToProofObject" -> Replace[OptionValue[TFindProof, {opts}, "LiftToProofObject"],
                Automatic :> methodName === "WaldmeisterProcess"],
            "ParseFormulas" -> OptionValue[TFindProof, {opts}, "ParseFormulas"]};
        (* Method -> "VampireProcess" / "TweeProcess" / etc. route
           through the external CLI wrappers and return a thvm-shaped
           ProofObject, so the same downstream consumers (proof
           comparator, ProofFunction verifier, dataset accessors) see
           the same shape across internal preset vs external CLI. *)
        If[ methodName === "VampireProcess",
            (* Fully-qualified path: ATP.wl loads before
               ProcessProofObject.wl in the alphabetical autoloader
               order, so the symbol is unresolved when this RHS is
               first parsed.  Without qualification it would land in
               WolframInstitute`THVMLink`ATP`Private`.  Filter against the BUILDER's
               option list (TVampireProofObject etc.), which
               includes the CLI wrapper's options PLUS the
               builder-only ParseFormulas. *)
            Throw[WolframInstitute`THVMLink`ATP`TVampireProofObject[theory, thm,
                FilterRules[Join[methodSubs, {opts}, processDefaults],
                    Options[WolframInstitute`THVMLink`ATP`TVampireProofObject]]],
                "TATPError"]
        ];
        If[ methodName === "TweeProcess",
            Throw[WolframInstitute`THVMLink`ATP`TTweeProofObject[theory, thm,
                FilterRules[Join[methodSubs, {opts}, processDefaults],
                    Options[WolframInstitute`THVMLink`ATP`TTweeProofObject]]],
                "TATPError"]
        ];
        If[ methodName === "WaldmeisterProcess",
            Throw[WolframInstitute`THVMLink`ATP`TWaldmeisterProofObject[theory, thm,
                FilterRules[Join[methodSubs, {opts}, processDefaults],
                    Options[WolframInstitute`THVMLink`ATP`TWaldmeisterProofObject]]],
                "TATPError"]
        ];
        If[ methodName === "EproverProcess",
            Throw[WolframInstitute`THVMLink`ATP`TEproverProofObject[theory, thm,
                FilterRules[Join[methodSubs, {opts}, processDefaults],
                    Options[WolframInstitute`THVMLink`ATP`TEproverProofObject]]],
                "TATPError"]
        ];
        cjRaw = atpAxiomaticTheory[theory, "NotableTheorems"][thm];
        If[ MissingQ[cjRaw],
            Throw[Failure["TATPParseError",
                <|"Reason" -> "theorem \"" <> thm <> "\" not in AxiomaticTheory[\"" <> theory <> "\", \"NotableTheorems\"]"|>],
                "TATPError"]
        ];
        atpProveFromTheory[cjRaw, theory, opts]
    ],
    "TATPError"
]
(* (theorem, theory, returnSpec): prove the named theorem, projected. *)
TFindProof[thm_String, theory_String, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] := Catch[
    Block[{cjRaw = atpAxiomaticTheory[theory, "NotableTheorems"][thm]},
        If[ MissingQ[cjRaw],
            Throw[Failure["TATPParseError",
                <|"Reason" -> "theorem \"" <> thm <> "\" not in AxiomaticTheory[\"" <> theory <> "\", \"NotableTheorems\"]"|>],
                "TATPError"]
        ];
        atpProveFromTheory[cjRaw, theory, returnSpec, opts]
    ],
    "TATPError"
]

(* A conjecture against a NAMED theory's axioms.  conjecture may be a
   single equation, a list of equations, or an Association whose Values
   are taken (e.g. the NotableTheorems table) -- so both
     TFindProof[#, "WolframAxioms"] & /@
       AxiomaticTheory["WolframAxioms", "NotableTheorems"]
   and
     TFindProof[
       AxiomaticTheory["WolframAxioms", "NotableTheorems"], "WolframAxioms"]
   work.  The /; guard keeps a (axioms, returnSpec) COMPLETION call --
   whose 2nd arg is a return-spec String, not a theory name -- from
   matching here. *)
TFindProof[cj : (_List | _ForAll | _Equal | _Unequal | Inactive[Equal][_, _] | Inactive[Unequal][_, _]), theory_String, opts : OptionsPattern[]] /; ! atpReturnSpecQ[theory] :=
    atpProveFromTheory[cj, theory, opts];
TFindProof[cj : (_List | _ForAll | _Equal | _Unequal | Inactive[Equal][_, _] | Inactive[Unequal][_, _]), theory_String, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    atpProveFromTheory[cj, theory, returnSpec, opts];
(* An Association (e.g. the whole NotableTheorems table) "just does
   Values": each value is proved on its own, so a theorem that fails to
   prove is $Failed in its slot rather than failing the whole call. *)
TFindProof[thms_Association, theory_String, opts : OptionsPattern[]] /; ! atpReturnSpecQ[theory] :=
    atpProveFromTheory[#, theory, opts] & /@ Values[thms];
TFindProof[thms_Association, theory_String, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    atpProveFromTheory[#, theory, returnSpec, opts] & /@ Values[thms];(* Expression form: run thvm's C ATP completion engine on the
   conjecture + axioms, decode the equational rewrite chain, and
   wrap it in a verifier-shaped WL ProofObject.  Returns $Failed
   when the goal is not proved (or the proof is not expressible in
   the axiom-citing dataset -- a completion-derived chain).

   atpEncodeProblem validates axiom/conjecture shape and surfaces
   the encoder state (the Variables list + the Term decoder maps). *)
(* TPTP source -> conjecture + axioms, then prove.  Accepts:
     - File["foo.p"]: read + parse, then prove the Conjecture against
       the Axioms.
     - a string containing "cnf(": parse inline, then prove.
   If the file has no conjecture (axioms only), dispatch to the
   single-arg completion form -- saturate the axioms and return the
   completed rule set as the default "Lemmas" projection.
   The parser handles the TPTP UEQ fragment (one equational literal
   per cnf clause).  fof / tff / thf clauses + include directives are
   skipped with a console warning.  See Kernel/ATP/TPTPImport.wl. *)
atpTptpTextQ[s_String] := StringContainsQ[s, "cnf(" | "fof("]

(* Wolfram`Parser`'s TPTPImport, loading the paclet on the first TPTP parse.  ATP.wl, the process
   provers and ProcessProofObject.wl all parse through here. *)
tptpImport[args___] := (Needs["Wolfram`Parser`"]; Wolfram`Parser`TPTPImport[args])

TFindProof[File[path_String], opts : OptionsPattern[]] :=
    tptpDispatch[tptpImport[File[path]], opts]
TFindProof[s_String ? atpTptpTextQ, opts : OptionsPattern[]] :=
    tptpDispatch[tptpImport[s], opts]
(* A bare filename string is accepted as the TPTP file -- no File[...] wrapper
   needed.  The FileExistsQ pattern test makes this more specific than the
   theory-name string form, so an existing path is read as a file, not resolved
   through AxiomaticTheory. *)
TFindProof[path_String ? FileExistsQ, opts : OptionsPattern[]] :=
    tptpDispatch[tptpImport[File[path]], opts]

(* TPTP input + a return spec (e.g. "TPTP" for the SZS+TPTP CNFRefutation
   string): scope the SZS problem name to the file's basename, then thread the
   spec through the dispatcher. *)
TFindProof[File[path_String], returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    Block[{$atpProblemName = FileNameTake[path]},
        tptpDispatch[tptpImport[File[path]], returnSpec, opts]]
TFindProof[s_String ? atpTptpTextQ, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    tptpDispatch[tptpImport[s], returnSpec, opts]
TFindProof[path_String ? FileExistsQ, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    Block[{$atpProblemName = FileNameTake[path]},
        tptpDispatch[tptpImport[File[path]], returnSpec, opts]]

(* A problem TPTPImport already parsed. *)
atpTptpImportedQ[a_Association] := MatchQ[Keys[a], {"Axioms", "Conjecture"}]
atpTptpImportedQ[_] := False
TFindProof[imported_Association ? atpTptpImportedQ, opts : OptionsPattern[]] :=
    tptpDispatch[imported, opts]
TFindProof[imported_Association ? atpTptpImportedQ, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    tptpDispatch[imported, returnSpec, opts]

tptpDispatch[imported_Association, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[TFindProof]] := If[
    "SMT" === OptionValue[TFindProof, {opts}, Method],
    atpSmtProject[tptpDispatchSMT[imported], returnSpec],
    If[ imported["Conjecture"] === None,
        TFindProof[tptpInternalize /@ imported["Axioms"], returnSpec, opts],
        TFindProof[tptpInternalize @ imported["Conjecture"],
            tptpInternalize /@ imported["Axioms"], returnSpec, opts]]
]

(* Convert TPTP's String-headed terms ("and"[X, Y], "a"[]) into
   Symbol-headed terms so atpEncodeProblem and the WL ProofObject verifier
   (which expect Symbol heads) work as usual.  The symbols land in Global`
   with their plain TPTP names -- so a parsed problem reads and prints as
   ordinary WL (inverse[inverse[a]], not a qualified private symbol).  Each
   is force-cleared on internalization so a pre-existing Global definition
   (a user's `a`, or a previous parse) cannot evaluate it; it stays inert.
   The conversion is one-way at dispatch time -- TPTPImport's user-visible
   output stays String-headed for clean InputForm display. *)
(* CamelCase-fold underscored names so Symbol[] accepts them.
   sk_c1 -> skC1, op_overtilde -> opOvertilde, $true -> Dollar$true.
   Symbol[] rejects identifier strings with `_` (parsed as Blank) or
   leading `$` (parsed as $-prefix); this fold side-steps both. *)
(* A name that is still no identifier (a space, a leading digit) keeps only its letters and digits,
   with an "s" in front when it would start with a digit; otherwise Symbol[] fails, leaves its
   string argument behind, and tptpInternalize's //. converts that string again forever. *)
tptpIdentifier[t_String] := If[ StringMatchQ[t, RegularExpression["[A-Za-z$][A-Za-z0-9$]*"]], t,
    With[{u = StringReplace[t, RegularExpression["[^A-Za-z0-9]"] -> ""]},
        If[ u === "" || DigitQ[StringTake[u, 1]], "s" <> u, u]]]
tptpStringToSymbol[s_String] := With[
    {name = "Global`" <> tptpIdentifier @ Which[
        StringStartsQ[s, "$"], "Dollar" <> StringDrop[s, 1],
        StringContainsQ[s, "_"], With[{parts = StringSplit[s, "_"]},
            StringJoin[First[parts, ""], Capitalize /@ Rest[parts]]],
        True, s
    ]},
    (* a short name the prove entry's Block localizes is already inert, and ClearAll refuses it *)
    Quiet[ClearAll[name], ClearAll::clloc];
    Symbol[name]
];
(* Internalize: convert "h"[args...] -> Tptp$h[args...].  Nullary
   "a"[] (with empty args) collapses to bare Symbol Tptp$a so it
   matches the WL ProofObject decoder's `Symbol[name]` shape for
   0-arity constants (line ~780 -- the decoder returns
   `Symbol[name]` rather than `Symbol[name][]` for arity 0, so the
   verifier sees consistent shapes on round-trip). *)
tptpInternalize[expr_] :=
    expr //. {
        h_String[] :> tptpStringToSymbol[h],
        h_String[args__] :> tptpStringToSymbol[h][args],
        (* Bare string atom (`"a"` inside `f["a"] == "b"`, not a
           String head with args): convert to the same Tptp$ symbol
           the head-form gets, so the encoder's symbol table sees one
           label for "a" / Tptp$a / both, and the decoder's reverse
           map (Symbol[name]) round-trips back to the same symbol.
           Without this rule the verifier sees `Symbol["a"]` (a bare
           Global`a) where the goal had the literal `"a"`, and the
           ProofObject reconstruction fails the verify check. *)
        s_String /; StringLength[s] > 0 :> tptpStringToSymbol[s]
    };

tptpDispatch[imported_Association, opts : OptionsPattern[TFindProof]] := If[
    "SMT" === OptionValue[TFindProof, {opts}, Method],
    (* Ground SMT path: the congruence-closure dispatcher checks groundness
       (rejecting variable-bearing clauses with TFindProof::nonground) and
       decides over the raw TPTP terms, no Symbol internalization. *)
    tptpDispatchSMT[imported],
    If[ imported["Conjecture"] === None,
        TFindProof[tptpInternalize /@ imported["Axioms"], opts],
        TFindProof[tptpInternalize @ imported["Conjecture"],
            tptpInternalize /@ imported["Axioms"], opts]]
]

(* The proving entry: optional LAST positional returnSpec.  Without it,
   the bare ProofObject is returned (backward compatible); with it, the
   run is projected onto the requested introspectives. *)
(* Method -> "SMT" short-circuit: route ground equational inputs to the
   QF_UF congruence-closure decider (atpSmtEntail, Kernel/ATP/SMT.wl).
   Returns the SMT decision Association on a proved entailment and a
   CounterexampleObject on a refuted one.  The guard form --
   OptionValue[TFindProof, {opts}, Method] -- is the reliable WL idiom for
   option-keyed dispatch: a bare OptionValue inside `/;` does not always see
   the supplied opts. *)
TFindProof[conjecture_, axioms_List, opts : OptionsPattern[]] /; ("SMT" === OptionValue[TFindProof, {opts}, Method]) :=
    atpSmtEntail[conjecture, atpFlattenAxioms[axioms]];
TFindProof[conjecture_, axioms_List, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] /; ("SMT" === OptionValue[TFindProof, {opts}, Method]) :=
    atpSmtProject[atpSmtEntail[conjecture, atpFlattenAxioms[axioms]], returnSpec];

(* Project an atpSmtEntail result (a "Proved" decision Association or a
   refuting CounterexampleObject) onto a TFindProof return spec. *)
atpSmtProject[r_, "Counterexample"] :=
    Which[
        MatchQ[r, _CounterexampleObject | _Failure], r,
        True, atpOutcome[TFindProof::nocex, "the conjecture is proved"]];
atpSmtProject[r_, "Status"] := Which[
    MatchQ[r, _CounterexampleObject], "Refuted",
    AssociationQ[r] && KeyExistsQ[r, "Status"], r["Status"],
    True, "Failed"];
atpSmtProject[r_, _] := r;

(* A ground Boolean combination of (in)equality atoms (And / Or / Implies /
   ...) is not unit-equational, so the completion engine cannot consume it.
   Route it to the lazy DPLL(T) decider automatically -- so the unified
   surface TFindProof[goal, hyps, "Counterexample"] works for Boolean goals
   without an explicit Method -> "SMT". *)
atpBooleanGoalQ[goal_] :=
    MatchQ[Head[goal], And | Or | Not | Implies | Equivalent | Xor | Nand | Nor | Xnor] && FreeQ[goal, _Pattern | _Blank | _BlankSequence | _BlankNullSequence | ForAll | Exists];
(* SMT (DPLL(T)+CongruenceClosure) is a GROUND decision procedure: it
   applies only when the whole problem is quantifier-free -- a Boolean
   goal AND ground axioms.  With universally-quantified axioms (e.g. the
   Knights-and-Knaves puzzle, whose goal is a ground `And` but whose
   axioms are ForAll-quantified) the FindEquationalProof-faithful route
   is equationalization below, which yields a verifiable ProofObject. *)
atpGroundBooleanProblemQ[goal_, axioms_List] :=
    atpBooleanGoalQ[goal] && FreeQ[axioms, ForAll | Exists];
TFindProof[goal_, axioms_List, opts : OptionsPattern[]] /; atpGroundBooleanProblemQ[goal, axioms] :=
    atpSmtEntail[goal, atpFlattenAxioms[axioms]];
TFindProof[goal_, axioms_List, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] /; atpGroundBooleanProblemQ[goal, axioms] :=
    atpSmtProject[atpSmtEntail[goal, atpFlattenAxioms[axioms]], returnSpec];

(* A first-order / predicate-logic problem (predicate atoms, logical
   connectives, or quantifiers -- e.g. the Socrates syllogism, or
   {ForAll[x, p[x] => p[f[x]]], p[a]} |- p[f[f[a]]]) is NOT unit-
   equational, so the completion engine cannot consume it directly.
   Equationalize it exactly as FindEquationalProof does -- encode each
   proposition as `<boolean-form> == or[a, not[a]]` over the boolean-
   algebra base axioms -- then prove the resulting equational problem
   with the same engine.  Purely GROUND Boolean problems
   (atpGroundBooleanProblemQ) still go to the SMT decider above; only
   genuinely quantified / predicate input lands here.  See
   ATP_Equationalize.wl. *)
atpPredicateProblemQ[conjecture_, axioms_List] :=
    ! eqzEquationalProblemQ[conjecture, axioms] && ! atpGroundBooleanProblemQ[conjecture, axioms];
TFindProof::noneq = "The problem is not equational after equationalization; `1` is left.";
(* A problem that is still not equational would come back to the predicate path forever. *)
atpEquationalizeGoal[conjecture_, axioms_List] :=
    With[{eq = atpEquationalizeProblem[conjecture, axioms]},
        With[{goal = If[Length[eq[[1]]] === 1, First[eq[[1]]], eq[[1]]]},
            If[ eqzEquationalProblemQ[goal, eq[[2]]],
                {goal, eq[[2]]},
                atpFailure[TFindProof::noneq, First[Select[Flatten[{goal, eq[[2]]}], ! eqzIsEquationQ[#] &], goal]]
            ]
        ]
    ];
(* "UsedAxioms" of a predicate problem names the propositions as given, not the equations the
   prover saw: a proposition is used when its own equationalization shares an equation with the
   proof's, the Boolean algebra's base equations, which every proposition brings, left out. *)
atpPredicateUsed[res_, "UsedAxioms", conjecture_, axioms_] := atpPredicateUsedAxioms[res, conjecture, axioms];
atpPredicateUsed[res_Association, spec_, conjecture_, axioms_] /; KeyExistsQ[res, "UsedAxioms"] :=
    MapAt[atpPredicateUsedAxioms[#, conjecture, axioms] &, res, Key["UsedAxioms"]];
atpPredicateUsed[res_, _, _, _] := res;

atpPredicateUsedAxioms[used_List, conjecture_, axioms_] := Module[{forms, cited, base},
    forms[props_] := Union @@ (atpAlphaForms[Hold[#], {}] & /@
        Replace[Quiet[atpEquationalizeGoal[conjecture, props]], {{_, e_List} :> e, _ -> {}}]);
    cited = Union @@ (atpAlphaForms[Hold[#], {}] & /@ used);
    base = forms[{}];
    Select[Flatten[{axioms}], IntersectingQ[Complement[forms[{#}], base], cited] &]
];
atpPredicateUsedAxioms[other_, _, _] := other;

(* Method -> "WaldmeisterProcess" (bare or a {"WaldmeisterProcess", ...}
   suboption list) routes to the real Waldmeister binary instead of the
   internal completion engine. *)
atpMethodName[optsList_List] := Replace[OptionValue[TFindProof, optsList, Method], {name_, ___} :> name];
atpWaldmeisterProcessQ[optsList_List] := atpMethodName[optsList] === "WaldmeisterProcess";
(* Prove the equationalized problem, then rebuild the equational
   ProofObject into a "Predicate/EquationalLogic" ProofObject displaying
   the ORIGINAL predicate goal/axioms (FindEquationalProof parity); it
   verifies through the System ProofObject's predicate ProofFunction.
   Method -> "WaldmeisterProcess" discharges the equationalized problem
   with the real Waldmeister binary (atpWaldmeisterPredicateProof); the
   default uses thvm's completion engine.  Only the ProofObject-returning
   specs reconstruct; internal specs ("Lemmas", "RawTrace", ...) project
   from the equational result unchanged. *)
(* External TPTP process methods ("VampireProcess", "EproverProcess", "TweeProcess")
   on explicit Wolfram Language expressions: render to TPTP fof, run the chosen binary,
   and return the standard clausal specs or TProofObject. *)
TFindProof[conjecture_, axioms_List, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] /;
        atpProcessMethodQ[OptionValue[TFindProof, {opts}, Method]] :=
    atpClausalProcessExpression[conjecture, axioms, returnSpec, opts];
TFindProof[conjecture_, axioms_List, opts : OptionsPattern[]] /;
        atpProcessMethodQ[OptionValue[TFindProof, {opts}, Method]] :=
    atpClausalProcessExpression[conjecture, axioms, "TProofObject", opts];
(* Clausal / first-order methods ("Clausal", "CASC", "Superposition", "Resolution",
   "AVATAR", "FiniteModel", "SInE", "MePo", "GoalPredicates", "GoalWeightedCompletion"). *)
TFindProof[conjecture_, axioms_List, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] /;
        atpClausalMethodQ[OptionValue[TFindProof, {opts}, Method]] :=
    atpClausal[conjecture, axioms, returnSpec, opts];
TFindProof[conjecture_, axioms_List, opts : OptionsPattern[]] /;
        atpClausalMethodQ[OptionValue[TFindProof, {opts}, Method]] :=
    atpClausal[conjecture, axioms,
        If[ OptionValue[TFindProof, {opts}, "ProofForm"] === "TProofObject", "TProofObject", "ProofObject"],
        opts];
TFindProof[conjecture_, axioms_List, opts : OptionsPattern[]] /;
        atpPredicateProblemQ[conjecture, axioms] :=
    If[ atpWaldmeisterProcessQ[{opts}],
        atpWaldmeisterPredicateProof[conjecture, axioms, opts],
        With[{eq = atpEquationalizeGoal[conjecture, axioms]},
            If[ FailureQ[eq], eq,
                atpReconstructPredicateProof[TFindProof[eq[[1]], eq[[2]], opts], conjecture, axioms]]
        ]
    ];
TFindProof[conjecture_, axioms_List, returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] /;
        atpPredicateProblemQ[conjecture, axioms] :=
    Which[
        returnSpec === "TProofObject",
            With[{eq = atpEquationalizeGoal[conjecture, axioms]},
                If[ FailureQ[eq], eq,
                    atpProofObjectToTProofObject @ atpReconstructPredicateProof[TFindProof[eq[[1]], eq[[2]], opts], conjecture, axioms]]
            ],
        ! MatchQ[returnSpec, "ProofObject"],
            With[{eq = atpEquationalizeGoal[conjecture, axioms]},
                If[ FailureQ[eq], eq,
                    atpPredicateUsed[TFindProof[eq[[1]], eq[[2]], returnSpec, opts], returnSpec, conjecture, axioms]]
            ],
        atpWaldmeisterProcessQ[{opts}],
            atpWaldmeisterPredicateProof[conjecture, axioms, opts],
        True,
            With[{eq = atpEquationalizeGoal[conjecture, axioms]},
                If[ FailureQ[eq], eq,
                    atpReconstructPredicateProof[TFindProof[eq[[1]], eq[[2]], opts], conjecture, axioms]]
            ]
    ];
(* Already-equational problem under Method -> "WaldmeisterProcess" (the
   `(conjecture, axioms_List)` form the named-theory string clause above
   never reached): generate the .pr and lift the real binary's proof. *)
TFindProof[conjecture_, axioms_List, opts : OptionsPattern[]] /;
        atpWaldmeisterProcessQ[{opts}] && ! atpPredicateProblemQ[conjecture, axioms] :=
    atpWaldmeisterEquationalProof[conjecture, axioms, opts];

(* Pass Inactive[Equal] / Inactive[Unequal] THROUGH unchanged --
   stripping them here with `Inactive[Equal][a_, b_] :> a == b`
   evaluates `Equal[a, b]` at match time on the rule RHS, which
   collapses a reflexive form (`Inactive[Equal]["a", "a"]` --
   a user's escape hatch around WL's parser short-circuiting
   `"a" == "a"` to True) into True before encodeEquation can see
   it.  Let `forAllToPattern` strip the wrapper later under
   HoldComplete protection (via `HoldComplete @@ Hold[Equal[a, b]]`),
   which preserves the held Equal. *)
atpStripInactive[expr_] := expr;

(* Flatten one level of nesting in the axiom list.  Users
   concatenating axiom subsets via `{theory_axioms, extra_lemmas}`
   without an explicit Flatten get a List-of-Lists that the encoder
   silently rejects -- this auto-flattens that case.
   `Flatten[ax, 1]` is a no-op if ax is already a flat list of
   Equal / ForAll / Inactive[Equal] heads. *)
atpFlattenAxioms[ax_List] := Flatten[ax, 1];

(* If the expression contains a String-headed compound (the shape
   TPTPImport produces -- e.g. "f"[X_] for the TPTP atom f(X)),
   internalize it to Symbol-headed.  No-op if nothing matches.
   Lets users pipe TPTPImport["..."] output directly into
   TFindProof[conj, ax] without the manual tptpInternalize step. *)
atpMaybeInternalizeTPTP[expr_] := If[
    (* Trigger on either: a String-headed compound (`"f"[X]`, the
       TPTPImport shape), OR a bare String atom inside a term tree
       (`f["a"]`, `"a" == "b"`).  Both forms need tptpInternalize to
       rename strings to private Tptp$ Symbols so the encoder and
       the ProofObject decoder agree on the round-trip. *)
    !FreeQ[expr, _String[___]] || !FreeQ[expr, _String],
    tptpInternalize[expr], expr];

(* Composed normalizers used by every user-facing entry (TFindProof,
   TRelevantAxioms).

   HoldFirst + `Inactivate[c, Equal]`: a user who needs the WL parser
   to NOT collapse a reflexive `a == a` (or `"a" == "a"`) conjecture
   can wrap with `Unevaluated[...]` at the call site --
   `TFindProof[Unevaluated[a == a], {}]`.  The chain that protects it:
   TFindProof's HoldFirst (below) holds the conjecture in its scope;
   TFindProof's body passes `Unevaluated[conjecture]` to
   atpNormalizeConj so the held form survives the function boundary;
   atpNormalizeConj's HoldFirst here pins it inside the body; and
   Inactivate (its own HoldFirst) sees the still-held `Equal[a, a]`,
   replaces the head with `Inactive[Equal]`.  Downstream
   forAllToPattern strips the `Inactive[Equal]` under HoldComplete
   protection.  No Unevaluated needed inside the Inactivate call --
   c is already held by atpNormalizeConj's attribute. *)
SetAttributes[atpNormalizeConj, HoldFirst];
atpNormalizeConj[c_] :=
    atpMaybeInternalizeTPTP[
        atpStripInactive[Inactivate[c, Equal]]];
SetAttributes[atpNormalizeAxioms, HoldFirst];
atpNormalizeAxioms[ax_List] :=
    atpMaybeInternalizeTPTP[
        atpStripInactive[
            atpFlattenAxioms[Inactivate[ax, Equal]]]];
(* A single Equal / Inactive[Equal] / ForAll axiom (no enclosing
   List) is a common shape -- the user pastes one ax directly.
   Wrap in a 1-element List and re-dispatch.  A pre-oriented Rule
   axiom's lhs is a TERM (a symbol or compound), never one of
   TFindProof's option keys -- exclude those (plus String-keyed
   options) so an options-only call like `TFindProof[axioms,
   TimeConstraint -> 10]` (the completion form) does not match here
   with the option read as a Rule axiom. *)
TFindProof[conjecture_, axiom : (_Equal | _Unequal | _ForAll | _TwoWayRule | Inactive[Equal][_, _] | Inactive[Unequal][_, _] | Inactive[Rule][_, _] | Inactive[TwoWayRule][_, _] | Rule[Except[MaxSteps | Method | TimeConstraint | PortfolioFrontLoad | _String], _]), opts : OptionsPattern[]] :=
    TFindProof[conjecture, {axiom}, opts];
TFindProof[conjecture_, axiom : (_Equal | _Unequal | _ForAll | _TwoWayRule | Inactive[Equal][_, _] | Inactive[Unequal][_, _] | Inactive[Rule][_, _] | Inactive[TwoWayRule][_, _] | Rule[Except[MaxSteps | Method | TimeConstraint | PortfolioFrontLoad | _String], _]), returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    TFindProof[conjecture, {axiom}, returnSpec, opts];

(* Block-localize the common short variable names a caller's outer
   scope might have bound (e.g. `Do[..., {c, ...}]`).  The C engine's
   term decoder reconstructs symbols via bare `Symbol[name]` from the
   encoder's idToName label table -- if Global`c is set to a list when
   the decode runs, the decoded `c` collapses into that list and the
   verifier sees the wrong shape.  CanonicalizePatterns escapes the
   axiom-side NAMES upstream (atpFreshGlobalSymbol -> name$Atp1) but
   the decode + verify path reads bare names downstream where this
   Block is the cleanest guard.  The full lowercase alphabet covers
   the FuchsPraezedenz / CanonicalizePatterns name table; xN/yN/zN
   cover the engine's "x<id>" FVR-fallback names.  See
   [[project_atp_tfindproof_iter_leak]]. *)

(* A LIST of conjectures is a multi-goal CONJUNCTION: the generic
   expression form below threads it whole into atpProveBundle, where
   the encoder packs every conjunct onto one wire and the C engine
   proves all of them off ONE saturation (goals_joined_mask latches
   per-conjunct joins; PROVED only when every bit is set).  The result
   is ONE ProofObject whose Proof dataset carries a {Hypothesis, g} /
   {Conclusion, g} row pair per conjunct -- FindEquationalProof's
   multi-goal shape -- or $Failed unless EVERY conjunct is proved.
   "Status" likewise returns a single tag for the whole conjunction. *)
TFindProof[conjecture_, axioms_List, OptionsPattern[]] :=
    Quiet[Block[{
            Global`a, Global`b, Global`c, Global`d, Global`e,
            Global`f, Global`g, Global`h, Global`i, Global`j,
            Global`k, Global`l, Global`m, Global`n, Global`o,
            Global`p, Global`q, Global`r, Global`s, Global`t,
            Global`u, Global`v, Global`w, Global`x, Global`y, Global`z,
            Global`x1, Global`x2, Global`x3, Global`x4, Global`x5,
            Global`x6, Global`x7, Global`x8, Global`x9, Global`x10,
            Global`x11, Global`x12,
            Global`y1, Global`y2, Global`y3,
            Global`z1, Global`z2, Global`z3,
            $atpEmitForm = OptionValue["ProofForm"]},
        atpReleasingHeap[atpProjectReturn[
            atpProveBundle[
                atpNormalizeConj[conjecture],
                atpNormalizeAxioms[axioms],
                MaxSteps -> OptionValue[MaxSteps],
                Method -> OptionValue[Method],
                TimeConstraint -> OptionValue[TimeConstraint],
                PortfolioFrontLoad -> OptionValue[PortfolioFrontLoad]],
            "ProofObject"]]], {General::shdw}];
TFindProof[conjecture_, axioms_List, returnSpec_ ? atpReturnSpecQ, OptionsPattern[]] :=
    Quiet[Block[{
            Global`a, Global`b, Global`c, Global`d, Global`e,
            Global`f, Global`g, Global`h, Global`i, Global`j,
            Global`k, Global`l, Global`m, Global`n, Global`o,
            Global`p, Global`q, Global`r, Global`s, Global`t,
            Global`u, Global`v, Global`w, Global`x, Global`y, Global`z,
            Global`x1, Global`x2, Global`x3, Global`x4, Global`x5,
            Global`x6, Global`x7, Global`x8, Global`x9, Global`x10,
            Global`x11, Global`x12,
            Global`y1, Global`y2, Global`y3,
            Global`z1, Global`z2, Global`z3,
            $atpEmitForm = OptionValue["ProofForm"]},
        atpReleasingHeap[atpProjectReturn[
            atpProveBundle[
                atpNormalizeConj[conjecture],
                atpNormalizeAxioms[axioms],
                MaxSteps -> OptionValue[MaxSteps],
                Method -> OptionValue[Method],
                TimeConstraint -> OptionValue[TimeConstraint],
                PortfolioFrontLoad -> OptionValue[PortfolioFrontLoad]],
            returnSpec], returnSpec]], {General::shdw}];

(* Run a goal-directed proof and return a bundle:
     <|"enc", "cRes", "ProofObject", "RelevantAxioms"|>
   "ProofObject" is $Failed when the goal is not proved (or the proof
   is not expressible over the axioms).  "RelevantAxioms" is computed
   eagerly off the same conjecture+axioms+Method as TRelevantAxioms.
   atpEncodeProblem validates axiom/conjecture shape and surfaces the
   encoder state (the Variables list + the Term decoder maps). *)
(* Reclaim the PREVIOUS ATP run's leaked dynamic heap before a fresh run
   allocates its first axiom/goal Term.  A completed proof leaves all its
   Terms resident in the shared context heap: the WL ProofObject builder
   decodes them by raw heap loc (decodeAtpTerm -> $heapReadFn) AFTER the C
   call returns, so a run cannot pop its own Terms.  Without this HEAP_NEXT
   climbs monotonically across proofs (~2M cells per DeMorgan) until a
   heavy run trips the Cheney semi-space limit -- a GC then relocates ATP
   cells out from under the raw locs a persistent KBO/LPO/FV index still
   holds -> SIGSEGV.  The $atpInRun dynamic guard makes only the OUTERMOST
   run recycle: a portfolio (recursive atpProveBundle) or multi-goal run
   keeps a sibling/parent encode's still-live Terms intact.  By the time
   the next outermost run reaches here, the prior run's ProofObject and
   every projected return-spec are fully decoded into loc-free WL
   expressions, so popping its heap is safe.  See thvm_wl_atp_heap_recycle. *)
atpHeapRecycleOuter[] := If[ ! TrueQ[$atpInRun], $atpHeapRecycleFn[]];

(* Evaluate expr, an outermost engine run with the decoding of its results, and give the run's
   cells back.  Left for the next run to reclaim, a long proof's hundreds of megabytes of dead terms
   are indexed cell by cell by the next TNf.  A "RawTrace" row names its terms by heap location, so
   a run that returns one keeps its cells until the next run. *)
SetAttributes[atpReleasingHeap, HoldFirst];
atpReleasingHeap[expr_, returnSpec_ : None] := If[ TrueQ[$atpInRun] || ! FreeQ[returnSpec, All | "RawTrace"],
    expr,
    WithCleanup[expr, $atpHeapRecycleFn[]]
];

(* True iff the Method spec resolves to a preset with the WM loader
   intake ("IntakeOrder" -> True after subopt merge) that also takes
   FindEquationalProof's axiom order and sides ("FEQIntake", default
   True).  Gates the loader-level axiom canonicalization in the
   encoder; the engine's intake ordering follows "IntakeOrder" alone. *)
atpWmIntakeOrderQ[m_] := Block[{name, subs, o},
    {name, subs} = Replace[m, {
        {n_String, s___Rule} :> {n, {s}},
        n_String :> {n, {}},
        _ :> {None, {}}}];
    name =!= None && KeyExistsQ[$AtpPresetDefaults, name] &&
        (o = Join[$AtpPresetDefaults[name], Association[subs]];
         TrueQ[Lookup[o, "IntakeOrder", False]] && Lookup[o, "FEQIntake", True] =!= False)
]

(* True iff the Method spec names one of the "Waldmeister"* presets
   (bare name or {name, subopts...}). *)
atpWmPresetNameQ[m_] := MatchQ[Replace[m, {n_String, ___} :> n],
    "Waldmeister" | "WaldmeisterLazy" | "WaldmeisterAuto"];

(* MaxSteps -> Automatic resolution (see Options[TFindProof]): the
   "WaldmeisterAuto" preset under a wall runs until the wall, since its
   deep proofs take millions of steps (the third conjunct of
   ImpliesShefferAxioms of "WolframAxioms" 3068992); the other
   Waldmeister presets stop at 500000, which bounds the memory of the
   eager queue; every other method keeps the historical 200000.  A
   portfolio schedule forwards Automatic into each slice's recursive
   atpProveBundle with the slice's wall, so the budget resolves per
   slice. *)
atpResolveMaxSteps[Automatic, m_, wall_ : 0.] := Which[
    ! atpWmPresetNameQ[m], 200000,
    MatchQ[Replace[m, {n_String, ___} :> n], "WaldmeisterAuto"] && TrueQ[wall > 0], 2^31 - 1,
    True, 500000];
atpResolveMaxSteps[n_, _, ___] := n;

(* Deep "Waldmeister"* completions materialize a multi-million-entry
   proof trace on the dyn heap; the compile-time default heap (HEAP_CAP
   = 2^28 cells = 2 GiB, 1 GiB per Cheney semi-space) exhausts
   mid-materialization on the WolframAxioms class.  The heap size is
   resolved ONCE per process from THVM_HEAP_CELLS at the first
   heap-touching call (thvm_heap_cells, src/heap/collect.c) -- the
   bridge has no run-scoped resize -- so seed the env var BEFORE this
   run triggers ensureInit[] (atpEncodeProblem), and only when
     (a) the Method is a Waldmeister preset (tensor-only THVMLink
         sessions keep the compile-time default),
     (b) the user has not set THVM_HEAP_CELLS (an explicit env wins),
     (c) no WL context has initialized the library yet (once a heap is
         mapped the process value is fixed; a late seed would be dead --
         such a run proceeds on the existing heap and relies on the
         heap-exhaust longjmp recovery in thvm_wl_atp_run_proof).
   536870912 cells = 4 GiB of mmap MAP_ANON, lazily zero-faulted: RSS
   grows only with cells actually touched.  Known constraint: a kernel
   that proves under a Waldmeister preset FIRST gives later tensor work
   in the same kernel the 4 GiB heap too (same lazy-fault economics,
   but the Cheney semi-space -- the GC trigger horizon -- doubles). *)
atpEnsureWmHeap[m_] := If[ atpWmPresetNameQ[m] &&
        ! AnyTrue[Values @ WolframInstitute`THVMLink`Private`$initializedContexts, TrueQ] &&
        MatchQ[Environment["THVM_HEAP_CELLS"], $Failed | None | ""],
    SetEnvironment["THVM_HEAP_CELLS" -> "536870912"]];

(* === "FlattenGoal" problem transform ==============================
   Twee --flatten-goal (default ON there) / Vampire function-definition
   naming; the WL port of pr_flatten_goal in
   tests/atp/test_atp_wolfram_bench.c (the FindProof CLI's --flatten-goal /
   env THVM_ATP_FLATTEN_GOAL).  Name every distinct COMPOUND subterm of
   the (skolemized) goal sides with a fresh minimal constant, appending
   `fresh == subterm` as a definitional axiom.  KBO orients each as
   subterm -> fresh (the fresh constant keeps the uniform weight 1,
   below any compound's weight), so the deep goal reduces to shallow
   named pieces and the completion derives relations between the
   SHALLOW definitions -- the technique that cracks deep-goal UEQ
   problems (distributivity, the Sheffer entailments) plain completion
   stalls on.  SOUND: each fresh constant is a new symbol, so the
   extension is definitional (conservative); the goal holds in E iff it
   holds in E + definitions.  The returned ProofObject cites the
   definitional axioms explicitly -- the proof is over the extended
   axiom list.  The C bridge opens a strictly-minimal precedence band
   for the fresh constants (inner subterms lowest, mutually distinct;
   see args[65] in thvmlink_atp.c), mirroring the CLI's band shift.
   Default off; enable with Method -> {..., "FlattenGoal" -> True}. *)

(* One Method suboption looked up across the Method spec shapes: a
   {name, subopts...} list merges the user subopts over the preset
   defaults (when the name is a preset); a bare preset name reads the
   preset defaults; anything else (Automatic, schedule specs) yields
   the default. *)
atpMethodSubopt[{name_String, subopts___Rule}, key_, def_] :=
    Lookup[Join[Lookup[$AtpPresetDefaults, name, <||>],
        Association[{subopts}]], key, def]
atpMethodSubopt[name_String, key_, def_] :=
    Lookup[Lookup[$AtpPresetDefaults, name, <||>], key, def]
atpMethodSubopt[_, key_, def_] := def

(* Distinct compound subterms of t, INNER-FIRST (arguments before the
   enclosing application, so an inner definition's fresh constant ranks
   below its enclosers in the precedence band), deduplicated into acc.
   Compound = a Symbol-headed application with >= 1 argument; atoms
   (constants, skolemized goal variables) are not named.  Capped at 128
   like the CLI's pr_flatten_collect. *)
atpFlattenCollect[t_, acc_List] := Block[{a = acc},
    If[ ! MatchQ[t, _Symbol[__]], Return[a]];
    Do[ a = atpFlattenCollect[t[[i]], a], {i, Length[t]}];
    If[ Length[a] < 128 && ! MemberQ[a, t], AppendTo[a, t]];
    a
]

(* The transform: {axioms + definitional axioms, fresh names}.  A
   Method without "FlattenGoal" -> True, a multi-goal List conjecture,
   an Unequal, or an atomic-sided goal all pass through untransformed
   ({axioms, {}}), matching the CLI (pr_flatten_goal names the single
   goal pair).  The goal sides are collected over the SKOLEMIZED view
   (Pattern wrappers stripped to bare constants, exactly what
   atpEncodeHeld's skolemize pass does) so the definitional axioms cite
   the same constants the goal encodes to. *)
atpFlattenGoalTransform[axioms_List, conjecture_, method_] := Block[
    {eq, l, r, subs, taken, base, fresh, defs},
    If[ ! TrueQ @ atpMethodSubopt[method, "FlattenGoal", False],
        Return[{axioms, {}}]];
    eq = Replace[conjecture, ForAll[_, e_] :> e];
    If[ ! MatchQ[eq, (Equal | Inactive[Equal])[_, _]],
        Return[{axioms, {}}]];
    {l, r} = {eq[[1]], eq[[2]]} /. Verbatim[Pattern][s_Symbol, _] :> s;
    subs = atpFlattenCollect[r, atpFlattenCollect[l, {}]];
    If[ subs === {}, Return[{axioms, {}}]];
    (* Fresh constant names sFlat0.. (CLI parity), the whole family
       bumped past any collision with a symbol already in the problem. *)
    taken = Union[SymbolName /@ DeleteDuplicates @
        Cases[{axioms, l, r}, s_Symbol, {0, Infinity}, Heads -> True]];
    base = NestWhile[# <> "s" &, "sFlat",
        b |-> AnyTrue[Range[0, Length[subs] - 1],
            MemberQ[taken, b <> ToString[#]] &]];
    fresh = Table[
        With[{nm = "Global`" <> base <> ToString[i]},
            ClearAll[nm]; Symbol[nm]],
        {i, 0, Length[subs] - 1}];
    defs = MapThread[Inactive[Equal][#1, #2] &, {fresh, subs}];
    {Join[axioms, defs], SymbolName /@ fresh}
]

atpProveBundle[conjecture_, axioms_List, OptionsPattern[TFindProof]] :=
    Catch[
    (* Raise $RecursionLimit for the whole bundle: a deep Sheffer/Wolfram
       proof (~300+ steps) walks long trace DAGs in buildCEngineChain /
       buildCplDataset and the WL verifier, any of which can trip the
       default 1024 limit and abort the run (and, in a portfolio sweep,
       terminate the enclosing evaluation). *)
    (atpEnsureWmHeap[OptionValue[Method]];
    atpHeapRecycleOuter[];
    Block[{$RecursionLimit = Max[$RecursionLimit, 16384], $atpInRun = True},
    Module[{atpSched = atpScheduleFor[OptionValue[Method], axioms, conjecture],
        atpWall = If[ OptionValue[TimeConstraint] =!= Infinity,
            N[OptionValue[TimeConstraint]], 0.]},
    If[ Length[atpSched] > 1,
    (* Portfolio: try each scheduled config under a per-config wall
       budget; return the first bundle whose ProofObject verifies.  Each
       config is a concrete Method (one-element schedule), so the
       recursive call takes the single-config path below -- no further
       nesting.  When nothing proves, the last bundle is returned so the
       introspectives ("Lemmas"/"RawTrace"/...) still reflect a real run. *)
    Module[{atpSub, atpR = $Failed, atpEnd, atpTrace = {}},
        (* TimeConstraint is a TOTAL budget across the schedule (like the
           built-in FindEquationalProof).  Each step divides the REMAINING
           time among the REMAINING configs by weight, w_i / Total[w_i ;; n],
           so a late-but-winning strategy -- typically GoalDirected/MNF,
           which closes goal-shaped theorems plain completion misses -- is
           never starved by an earlier config that fails slowly.  The weight
           is 1, doubled for the first PortfolioFrontLoad entries and
           multiplied by an entry's own "ScheduleShare" (a class schedule's
           deep preset that needs most of the budget).  A config that
           returns early rolls its unused time forward to the rest.
           With no TimeConstraint an entry gets 60 s per unit of weight
           (atpScheduleSlice). *)
        atpEnd = If[ OptionValue[TimeConstraint] =!= Infinity,
            AbsoluteTime[] + N[OptionValue[TimeConstraint]], Infinity];
        Module[{n = Length[atpSched],
                fl = Min[Max[OptionValue[PortfolioFrontLoad], 0],
                         Length[atpSched]], weights},
        weights = MapIndexed[If[ First[#2] <= fl, 2., 1.] * atpScheduleShare[#1] &, atpSched];
        Do[ atpSub = atpScheduleSlice[
                If[ atpEnd === Infinity, Infinity, atpEnd - AbsoluteTime[]], weights, i];
            If[ atpSub <= 0., Break[]];
            atpR = atpProveBundle[conjecture, axioms,
                Method -> atpDropScheduleShare[atpSched[[i]]], TimeConstraint -> atpSub,
                MaxSteps -> OptionValue[MaxSteps]];
            (* Record this slice's outcome for the "PortfolioTrace"
               return spec: which Method, how long the C-engine call
               took, whether it produced a verifying ProofObject. *)
            (* A problem the encoder refuses is refused by every config. *)
            If[ FailureQ[atpR], Break[]];
            AppendTo[atpTrace, <|
                "Method" -> atpSched[[i]],
                "WallTime" -> Lookup[atpR, "WallTime", Missing["NotAvailable"]],
                "Proved" -> MatchQ[atpR["ProofObject"], _ProofObject]
            |>];
            If[ MatchQ[atpR["ProofObject"], _ProofObject], Break[]],
            {i, n}]];
        (* Stamp the cumulative trace on the returned bundle.  When only
           one slice ran (proved immediately), the trace has one entry. *)
        If[ AssociationQ[atpR],
            atpR = Append[atpR, "PortfolioTrace" -> atpTrace]];
        atpR],
    (* Single config.  atpFlattenGoalTransform first: under
       "FlattenGoal" -> True it appends the goal-subterm definitional
       axioms (fresh names in atpFg[[2]], inner-first); otherwise it is
       the identity ({axioms, {}}).  Two-level With so atpAxFlat
       substitutes the LITERAL axiom list into the HoldAll
       atpEncodeProblem below. *)
    With[{atpFg = atpFlattenGoalTransform[axioms, conjecture, OptionValue[Method]]},
    With[{atpAxFlat = atpFg[[1]], atpFgFresh = atpFg[[2]]},
    Block[{
        enc, conjPair, nGoals, axiomKeys, ruleList, cRes, extSteps,
        chain, dataset, varNames, axEq, conjStmt, po, relAx, atpWallTime
    },
        (* WM loader canonicalization: under an IntakeOrder preset the
           encoder permutes + LR-swaps the axiom list into WM's
           canonical intake form (see $atpWmIntakeApply in
           atpEncodeHeld), so trace ids, Axiom keys, and rendered
           statements all match FEQ / the wmcli protocol.  (The
           engine-level hook reorders the QUEUE identically either
           way; this aligns the WL-visible presentation with it.) *)
        Module[{$et},
            {$et, enc} = AbsoluteTiming @ Block[
                {$atpWmIntakeApply = atpWmIntakeOrderQ[OptionValue[Method]]},
                atpEncodeProblem[atpAxFlat, conjecture, True]];
            If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
                Print["[recon] encode-problem = ", $et, " s"]]];
        (* "FlattenGoal": stamp the fresh constants' labels (inner-first)
           on the enc so cEngineProof hands the C bridge the minimal
           precedence band (args[65]). *)
        If[ atpFgFresh =!= {},
            enc["FlattenFreshLabels"] = DeleteCases[
                Lookup[enc["State"]["sym"], atpFgFresh], _Missing]];
        conjPair = enc["ConjPair"];
        nGoals = Length[enc["ConjPairs"]];
        Module[{$et},
            {$et, relAx} = AbsoluteTiming @ TRelevantAxioms[conjecture, atpAxFlat,
                Method -> OptionValue[Method]];
            If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
                Print["[recon] relevant-axioms = ", $et, " s"]]];
        axiomKeys = Table[{$AxiomSym, k}, {k, Length[enc["AxPairs"]]}];
        ruleList = buildRuleList[enc["AxPairs"], axiomKeys];
        Block[{atpMethodCfg = atpParseMethod[OptionValue[Method]]},
            {atpWallTime, cRes} = AbsoluteTiming @ cEngineProof[
                enc, atpResolveMaxSteps[OptionValue[MaxSteps], OptionValue[Method], atpWall],
                atpWall, Sequence @@ atpMethodCfg]];
        (* status 1 == PROVED.  A non-PROVED run still returns a bundle
           (the ProofObject is $Failed) so the introspectives reflect it;
           a run the engine stopped on a full heap or its memory guard
           gives $Aborted with a message. *)
        If[ cRes["Status"] =!= 1,
            Return[
                <|
                    "enc" -> enc,
                    "cRes" -> cRes,
                    "ProofObject" -> If[ cRes["Status"] === "Aborted",
                        Message[TFindProof::heap, Round[atpWallTime, 0.1]]; $Aborted,
                        $Failed],
                    "RelevantAxioms" -> relAx,
                    "AppliedMethod" -> OptionValue[Method],
                    "WallTime" -> atpWallTime
                |>
            ]
        ];
        extSteps = cRes["ExtSteps"];
        (* Preferred path: the no-completion EXT chain cites the
           input axioms directly, so assembleDataset's axiom-cited
           SubstitutionLemma / Conclusion entries verify. *)
        dataset = $Failed;
        If[ extSteps =!= $Failed,
            If[ nGoals > 1,
                (* Multi-goal conjunction: one axiom-cited chain per
                   conjunct off the shared run (the bridge goal-tags
                   each step's Side); buildCEngineChains is $Failed
                   when any conjunct's chain is missing or not
                   expressible over the axioms, and an all-reflexive
                   conjunction yields all-empty chains, which
                   assembleGoalsDataset closes trivially. *)
                chain = buildCEngineChains[extSteps,
                    enc["ConjPairs"], ruleList];
                If[ chain =!= $Failed,
                    dataset = assembleGoalsDataset[enc["AxPairs"],
                        enc["ConjPairs"], chain, ruleList]
                ],
                Which[
                    extSteps === {},
                        If[ conjPair[[1]] === conjPair[[2]],
                            dataset = assembleDataset[enc["AxPairs"],
                                conjPair, {}, ruleList]
                        ],
                    True,
                        chain = buildCEngineChain[extSteps, conjPair, ruleList];
                        If[ chain =!= $Failed,
                            dataset = assembleDataset[enc["AxPairs"],
                                conjPair, chain, ruleList]
                        ]
                ]
            ]
        ];
        (* Fallback: the EXT chain could not close (or could not be
           expressed over the axioms) -- assemble the critical-pair
           lemma DAG from the completion trace.  Two-phase extraction:
             1. chain ON (TRACE_NORM_STEP entries become Substitution-
                Lemmas directly).
             2. chain OFF (NORM_STEP transparent, emitNorm BFS bridges
                the chain) -- recovers cases the chain-extracted
                Statement misses the verifier on (the Boolean XOR
                Orderless interaction on DeMorgan, etc).
           Each attempt is built into a ProofObject and run through
           WL's verifier; only a verifying proof is returned. *)
        varNames = cRes["VarSyms"];
        axEq = holdToProofStmt /@ enc["AxHCsRaw"];
        (* Multi-goal "ConjHCRaw" is the LIST of held conjuncts; the
           ProofObject statement is then the list of goal equations,
           matching FindEquationalProof's Theorems for a conjunction. *)
        conjStmt = If[ nGoals > 1,
            holdToProofStmt /@ enc["ConjHCRaw"],
            holdToProofStmt[enc["ConjHCRaw"]]];
        Module[{tryBuild, hasChain, poA, poB, poFinal},
            (* Raise $RecursionLimit: a long completion proof (the deep
               Sheffer/Wolfram theorems run to ~300+ steps) walks a deep
               trace DAG in buildCplDataset and the WL verifier, which can
               trip the default 1024 recursion limit and abort the whole
               attempt.  Guard it locally. *)
            tryBuild[chainOn_, baseDataset_] := Block[{
                    $RecursionLimit = Max[$RecursionLimit, 16384]},
                Module[{ds, p, v, hasFvi},
                ds = If[ baseDataset =!= $Failed, baseDataset,
                    Block[{$AtpUseChain = chainOn},
                        Module[{$bt, $bd},
                        {$bt, $bd} = AbsoluteTiming @ Check[
                            If[ Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed,
                                buildCplDataset[enc, conjPair, cRes],
                                Quiet[buildCplDataset[enc, conjPair, cRes],
                                    {General::newsym, RuleDelayed::rhs}]],
                            (If[ Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed,
                                WriteString["stderr", "BUILDERR msgs=",
                                    ToString[$MessageList, InputForm], "\n"]];
                             $Failed)];
                        If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
                            Print["[recon] buildCplDataset = ", $bt, " s"]];
                        $bd]]];
                If[ ds === $Failed, $Failed,
                    (* The engine-reserved grounding constants (cAtp1 /
                       cAtp2, WM SO_minimaleKonstante) go in "Constants":
                       the verifier patterns every symbol in Variables
                       union Constants, and its extension-variable
                       resolution wraps a solved binding as a pattern --
                       so a binding solved to cAtp1 only compares equal
                       to the recorded statement when cAtp1 is patterned
                       there too.  Sound: cAtp1 is fresh w.r.t. the
                       signature, so its universal generalization is
                       equivalent. *)
                    Module[{$pt},
                        {$pt, p} = AbsoluteTiming @
                            ProofObject["EquationalLogic", conjStmt, axEq,
                                <|"Variables" -> Union[varNames,
                                    Cases[ds, s_Symbol /; atpXVarQ[s], {0, Infinity}],
                                    (* the goal constants' own symbols, which the
                                       verifier generalizes as FindEquationalProof
                                       does its goal's formal symbols *)
                                    Values[atpSkolemSymbols[enc]]],
                                  "Constants" -> Union @ Cases[ds,
                                    s_Symbol /; MemberQ[{"cAtp1", "cAtp2"},
                                        SymbolName[s]], {0, Infinity}],
                                  "Proof" -> ds|>];
                        If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
                            Print["[recon] proofobject-build = ", $pt, " s"]]];
                    (* the ProofObject's own ProofFunction where the kernel
                       gives one, else the replay of ProofCheck.wl *)
                    {$atpVerifyT, v} = AbsoluteTiming @ Quiet @ Check[
                        atpProofVerify[p], $Failed];
                    If[ Environment["THVM_ATP_TIME_SPLIT"] =!= $Failed,
                        Print["[recon] verify-replay = ", $atpVerifyT, " s"]];
                    If[ (TrueQ[$AtpDebugDataset] ||
                            Environment["THVM_ATP_BUILD_DEBUG"] =!= $Failed) &&
                            ! MatchQ[v, _Success],
                        WriteString["stderr", "atp-verify-fail chain=",
                            ToString[chainOn], " v=",
                            ToString[Short[v, 12], InputForm], "\n"]];
                    (* FVI-gated proofs cite a SubstitutionLemma whose
                       Proof shape (Source -> "fvi") the FindEquational-
                       Proof verifier does not yet teach.  The C engine's
                       KBO_GT post-grounding gate (src/atp/_.c:12547)
                       already validated each emission, so the dataset
                       is sound; accept the ProofObject without the
                       _Success guarantee.  Other proofs keep the
                       strict gate. *)
                    hasFvi = AnyTrue[Lookup[cRes, "Trace", {}],
                        Lookup[#, "Reason", 0] === $TraceFvi &];
                    Which[
                        ! MatchQ[p, _ProofObject], $Failed,
                        (* the ProofObject verifier replays every step but
                           accepts a lemma that rests on a goal hypothesis *)
                        ! atpProofWellFoundedQ[ds],
                            atpDbgFail["tryBuild.goal-premise chain=" <> ToString[chainOn]];
                            $Failed,
                        MatchQ[v, _Success], p,
                        hasFvi, p,
                        True, $Failed
                    ]
                ]]
            ];
            (* When the trace carries no TRACE_NORM_STEP entries, the
               chain-ON extraction has nothing to walk: go straight to
               the chain-OFF emitNorm BFS, which bridges the CP/ORIENT/
               SIMPLIFY trace DAG.  A pre-built axiom-cited EXT dataset
               (when present) still wins regardless.  RecordNorm -> False
               alone no longer implies an unchained trace: the C wrapper's
               post-PROVED proof-cone re-derivation
               (thvm_atp_record_goal_cone) splices NORM_STEP chains behind
               the goal-run ORIENT / SIMPLIFY bridges, so probe the trace
               reasons directly (vectorized Part over the offset column,
               same access buildCplDataset's orientFviIdx uses). *)
            hasChain = Lookup[cRes, "RecordNorm", 1] =!= 0 ||
                Block[{offs = Lookup[cRes, "TraceOffsets", {}]},
                    Length[offs] > 0 &&
                        MemberQ[Normal[cRes["TraceRaw"][[offs + 1]]], $TraceNormStep]];
            poA = If[ ! hasChain && dataset === $Failed,
                tryBuild[False, $Failed],
                tryBuild[True, dataset]];
            poFinal = If[ MatchQ[poA, _ProofObject],
                poA,
                poB = tryBuild[False, $Failed];
                If[ MatchQ[poB, _ProofObject], poB, $Failed]
            ];
            <|
                "enc" -> enc,
                "cRes" -> cRes,
                "ProofObject" -> poFinal,
                "RelevantAxioms" -> relAx,
                "AppliedMethod" -> OptionValue[Method],
                "WallTime" -> atpWallTime
            |>
        ]
    ]]]]]]),
    "TATPError"
]

(* === Single-argument completion mode =============================

   TFindProof[axioms] (no conjecture) runs a time-constrained
   completion of the axiom equations and returns the derived lemmas (the
   completed rule set).  Implementation: encode with a None conjecture,
   so the packed array carries n_goals == 0 -- the C runner reads that
   as "no goal" and saturates until the CP queue
   empties (a finite complete system) or the step/wall budget is hit.
   The default return for completion mode is "ProofObject" with
   Theorems -> None (the no-goal path is unified with the goal-directed
   forms); "Lemmas" is still available as an explicit return spec for the
   saturated rule set as Inactive[Equal] pairs. *)
atpCompletionBundle[axioms_List, OptionsPattern[TFindProof]] :=
    Catch[
    Module[{enc, cRes, atpWall, atpMethodCfg, atpWallTime, deadline, tStart = AbsoluteTime[]},
        atpEnsureWmHeap[OptionValue[Method]];
        atpWall = If[ OptionValue[TimeConstraint] =!= Infinity,
            N[OptionValue[TimeConstraint]], 0.];
        (* Encode with a None conjecture: the packed array carries
           n_goals == 0, which the C runner reads as "no goal ->
           saturate the axioms".  Under an IntakeOrder preset the
           encoder loader-canonicalizes the axiom list (see
           $atpWmIntakeApply in atpEncodeHeld) so the presentation
           matches WM's. *)
        enc = Block[{$atpWmIntakeApply = atpWmIntakeOrderQ[OptionValue[Method]]},
            atpEncodeProblem[axioms, None, False]];
        atpMethodCfg = atpParseMethod[OptionValue[Method]];
        {atpWallTime, cRes} = AbsoluteTiming @ cEngineProof[
            enc, atpResolveMaxSteps[OptionValue[MaxSteps], OptionValue[Method], atpWall],
            atpWall, Sequence @@ atpMethodCfg];
        deadline = If[ atpWall > 0., tStart + atpWall, Infinity];
        (* The ProofObject's dataset walks every critical pair of the saturation, minutes for a
           large one, so it is built only when a return spec reads it ("ProofObject", "TPTP"), in
           what is left of the TimeConstraint. *)
        With[{e = enc, c = cRes, d = deadline},
            <|
                "enc" -> enc,
                "cRes" -> cRes,
                "ProofObject" :> atpCompletionProofObject[e, c, d],
                "RelevantAxioms" -> <|"Mode" -> None, "Kept" -> axioms, "Dropped" -> {}|>,
                "AppliedMethod" -> OptionValue[Method],
                "WallTime" -> atpWallTime
            |>]
    ],
    "TATPError"
];

TFindProof::heap = "The prover filled its memory after `1` seconds; the attempt stops.";
TFindProof::noproof = "No proof was found: `1`.";
TFindProof::notheory = "AxiomaticTheory[\"`1`\"] does not give a list of axioms.";
TFindProof::nothm = "\"`1`\" is not a notable theorem of AxiomaticTheory[\"`2`\"].";
TFindProof::eqonly = "The problem `1` has an axiom or a goal that is not an equation, and the external provers take equations only.";
TFindProof::nopath = "No rewrite path was found: `1`.";
TFindProof::nocex = "No counterexample was found: `1`.";
TFindProof::cpgeom ="Critical pair `1` of the completion trace is not the overlap of its parents at its recorded position; the proof is not built.";
TFindProof::cplpo ="The completed rule set has `1` rules; building their derivations exceeds the TimeConstraint, so the ProofObject lists the axioms only. \"Lemmas\" gives the rules.";

(* Construct a ProofObject with "Theorems" -> None.  Use the same buildCplDataset path the
   goal-directed bundle uses, which recognises the (conjPair == {0, 0}, no main steps) no-goal
   mode and enumerates every TRACE_CP entry so the dataset surfaces the saturated rule set with
   full Construct / Position / Rule / Orientation provenance - same shape as the goal-directed
   case, minus Hypothesis and Conclusion (no goal). *)
atpCompletionProofObject[enc_, cRes_, deadline_] := Module[{axEq, varNames, ds, build},
    axEq = holdToProofStmt /@ enc["AxHCsRaw"];
    varNames = cRes["VarSyms"];
    build = Function[Block[{$RecursionLimit = Max[$RecursionLimit, 16384]},
        Check[
            Quiet[buildCplDataset[enc, enc["ConjPair"], cRes],
                {General::newsym, RuleDelayed::rhs}],
            $Failed]]];
    ds = If[ deadline === Infinity, build[],
        TimeConstrained[build[], Max[deadline - AbsoluteTime[], 0.01], $Aborted]];
    If[ ds === $Aborted,
        Message[TFindProof::cplpo, Length[atpMainRulesLemmas[cRes]]]];
    If[ ds === $Failed || ds === $Aborted || ! ListQ[ds],
        (* Fallback: minimal axioms-only dataset so the
           ProofObject is still ProofObjectQ-valid. *)
        ProofObject["EquationalLogic", None, axEq,
            <|"Variables" -> varNames, "Constants" -> {},
              "Proof" -> MapIndexed[
                {eq, idx} |-> ({"Axiom", First[idx]} ->
                    <|"Statement" -> (eq /. Inactive[Equal] -> Equal),
                      "Proof" -> <||>|>),
                axEq]|>],
        ProofObject["EquationalLogic", None, axEq,
            <|"Variables" -> Union[varNames,
                Cases[ds, s_Symbol /; atpXVarQ[s], {0, Infinity}]],
              "Constants" -> {}, "Proof" -> ds|>]]
]

(* Single non-list axiom: auto-wrap and re-dispatch.  Same shape as
   the (conj, single_ax) wrap, at the completion entry. *)
TFindProof[axiom : (_Equal | _Unequal | _ForAll | Inactive[Equal][_, _] | Inactive[Unequal][_, _]), opts : OptionsPattern[]] :=
    TFindProof[{axiom}, opts];
TFindProof[axiom : (_Equal | _Unequal | _ForAll | Inactive[Equal][_, _] | Inactive[Unequal][_, _]), returnSpec_ ? atpReturnSpecQ, opts : OptionsPattern[]] :=
    TFindProof[{axiom}, returnSpec, opts];

(* Completion of an explicit axiom list.  Default return is
   "ProofObject" (matching the goal-directed form); the ProofObject's
   Theorems slot is None to signal no goal.  Use TFindProof[axioms,
   "Lemmas"] for the saturated rule set. *)
TFindProof[axioms_List, OptionsPattern[]] :=
    Block[{$atpEmitForm = OptionValue["ProofForm"]},
        atpReleasingHeap[atpProjectReturn[
            atpCompletionBundle[atpNormalizeAxioms[axioms],
                MaxSteps -> OptionValue[MaxSteps],
                Method -> OptionValue[Method],
                TimeConstraint -> OptionValue[TimeConstraint]],
            "ProofObject"]]];
TFindProof[axioms_List, returnSpec_ ? atpReturnSpecQ, OptionsPattern[]] :=
    Block[{$atpEmitForm = OptionValue["ProofForm"]},
        atpReleasingHeap[atpProjectReturn[
            atpCompletionBundle[atpNormalizeAxioms[axioms],
                MaxSteps -> OptionValue[MaxSteps],
                Method -> OptionValue[Method],
                TimeConstraint -> OptionValue[TimeConstraint]],
            returnSpec], returnSpec]];

(* Completion of a named theory: resolve its axioms the same way the
   theory-prove forms do (unquantify + canonicalize), then complete. *)
atpTheoryCompletion[theory_String, returnSpec_,
        opts : OptionsPattern[TFindProof]] := Catch[
    Block[{axRaw, axioms},
        axRaw = atpAxiomaticTheory[theory];
        If[ ! ListQ[axRaw],
            Throw[Failure["TATPParseError",
                <|"Reason" -> "AxiomaticTheory[\"" <> theory <> "\"] did not resolve to an axiom list"|>],
                "TATPError"]
        ];
        axioms = CanonicalizePatterns /@ (unquantifyFormula /@ axRaw);
        Block[{$atpEmitForm = OptionValue["ProofForm"]},
            atpReleasingHeap[atpProjectReturn[
                atpCompletionBundle[axioms,
                    MaxSteps -> OptionValue[MaxSteps],
                    Method -> OptionValue[Method],
                    TimeConstraint -> OptionValue[TimeConstraint]],
                returnSpec], returnSpec]]
    ],
    "TATPError"
];
(* Single-argument named-theory completion.  (The 2-string completion
   form -- theory + return spec -- lives with the other String forms
   above, guarded by atpReturnSpecQ to disambiguate from a
   (theorem, theory) prove.) *)
TFindProof[theory_String, OptionsPattern[]] :=
    atpTheoryCompletion[theory, "ProofObject",
        MaxSteps -> OptionValue[MaxSteps],
        Method -> OptionValue[Method],
        TimeConstraint -> OptionValue[TimeConstraint]];

(* === Back-compat alias =============================================
   TFindEquationalProof is the legacy name; every call forwards to
   TFindProof.  Mirror the Options + Messages so OptionsPattern[
   TFindEquationalProof] and Quiet[..., TFindEquationalProof::badmethod]
   in user code keep working byte-identically. *)
Options[TFindEquationalProof] = Options[TFindProof];
TFindEquationalProof::badmethod = TFindProof::badmethod;
TFindEquationalProof::badcpw = TFindProof::badcpw;
TFindEquationalProof::dropax = TFindProof::dropax;
TFindEquationalProof::badorient = TFindProof::badorient;
TFindEquationalProof::badrel = TFindProof::badrel;
TFindEquationalProof[args___] := TFindProof[args];

On[General::shdw];
End[];
EndPackage[];

(* Sub-modules live under Kernel/ATP/ and are picked up by the
   recursive autoloader in Kernel/THVMLink.wl -- no explicit Get
   here.  Files load alphabetically by full path, so Kernel/ATP/
   children load AFTER Kernel/ATP.wl. *)
