(* speak_text.wlt - SpeakText (NN/Examples/SpeakText) and the word alignment it uses
   (NN/Examples/Whisper/WhisperAlign.wl).  The lines of a text, the matching of written to spoken words, the
   estimate of word times, the windows of chunks, the dynamic time warping, the median filter, and the
   player in every Appearance, built from a synthetic recording, need no model.  With the base Whisper
   model's files and its merges.txt in place (~/.cache/thvm/whisper-base): the tokenizer against the tokens
   Whisper decodes, and the alignment of a sentence Phonon speaks, when Phonon's files are in place too. *)

Get["WolframInstitute`THVMLink`Examples`"]

$speakPrivate = "WolframInstitute`THVMLink`Examples`Private`";
speakFn[name_String] := Symbol[$speakPrivate <> name];

$speakWhisperDir = FileNameJoin[{$HomeDirectory, ".cache", "thvm", "whisper-base"}];
$speakWhisperFiles = AllTrue[{"model.safetensors", "vocab.json", "merges.txt"}, FileExistsQ[FileNameJoin[{$speakWhisperDir, #}]] &];
$speakPhononFiles = AllTrue[{"model.q8.gguf", "tokenizer.json", "default-voice.safetensors"},
    FileExistsQ[FileNameJoin[{$HomeDirectory, ".cache", "thvm", "phonon-31m-en", #}]] &];

(* A recording of bursts of noise shaped like words, one a word, with a pause after punctuation. *)
speakSynthetic[text_String, rate_ : 16000] := BlockRandom[
    Audio[Flatten[{ConstantArray[0., 4000],
        With[{n = Round[rate (0.12 + 0.05 StringLength[#])]},
            {RandomReal[{-0.5, 0.5}, n] Sin[Pi Range[n] / n]^2,
             ConstantArray[0., Round[rate If[StringMatchQ[#, ___ ~~ ("," | "." | "?")], 0.3, 0.06]]]}] & /@ StringSplit[text],
        ConstantArray[0., 4000]}], SampleRate -> rate],
    RandomSeeding -> 7]

speakSamples[text_String, rate_] := First @ speakFn["speechAudio"][speakSynthetic[text, rate]]

(* === the text ========================================================== *)

VerificationTest[
    {speakFn["spkLines"]["One two.\n\nThree four.\n  \n"],
     speakFn["spkLines"][{"Harper" -> " Hello. ", "plain line", "Trevor" -> "Hi."}],
     speakFn["spkKey"] /@ {"\"Wolfram", "Studio,\"", "7:45", "\[LongDash]"}},
    {{{Automatic, "One two."}, {Automatic, "Three four."}},
     {{"Harper", "Hello."}, {Automatic, "plain line"}, {"Trevor", "Hi."}},
     {"wolfram", "studio", "745", ""}},
    TestID -> "speaktext/lines-and-keys"
]

(* The written words take the spans of the spoken ones they stand for: money written out shares its
   span, a dash that is not spoken gets an empty span where the word before it ends. *)
VerificationTest[
    {speakFn["spkMatch"][{"It", "costs", "$12.50", "today."}, {"It", "costs", "12", "dollars", "and", "50", "cents", "today."},
        {{0., .2}, {.2, .5}, {.5, .7}, {.7, 1.}, {1., 1.1}, {1.1, 1.3}, {1.3, 1.6}, {1.6, 2.}}],
     speakFn["spkMatch"][{"A", "\[LongDash]", "b."}, {"A", "b."}, {{0., .3}, {.4, .8}}]},
    {{{0., .2}, {.2, .5}, {.5, 1.6}, {1.6, 2.}}, {{0., .3}, {.3, .3}, {.4, .8}}},
    SameTest -> (Max[Abs[Flatten[#1] - Flatten[#2]]] < 1.*^-9 &),
    TestID -> "speaktext/written-words-take-the-spoken-spans"
]

(* The estimate places the words, in order, inside the span that has sound. *)
VerificationTest[
    With[{spans = speakFn["spkEstimate"][Join[ConstantArray[0., 16000], 0.3 Sin[Range[32000] / 5.], ConstantArray[0., 16000]], 16000,
            {"Hello,", "wonderful", "world."}]},
        {Length[spans], First[spans][[1]], Last[spans][[2]], OrderedQ[Flatten[spans]],
         spans[[2, 2]] - spans[[2, 1]] > spans[[1, 2]] - spans[[1, 1]], spans[[2, 1]] > spans[[1, 2]]}],
    {3, 1., 3., True, True, True},
    TestID -> "speaktext/estimate-within-the-sound"
]

VerificationTest[
    Map[Length, speakFn["spkWindows"][{{"a", ConstantArray[0., 10]}, {"b", ConstantArray[0., 15]}, {"c", ConstantArray[0., 30]},
        {"d", ConstantArray[0., 5]}}, 1, 25], {1}],
    {2, 1, 1},
    TestID -> "speaktext/chunks-gather-into-windows"
]

(* === the alignment's steps ============================================== *)

(* OpenAI's dtw_cpu: diagonal only when strictly cheapest; the path covers every row in order. *)
VerificationTest[
    With[{x = Table[If[i == Ceiling[j / 2], 0., 1.], {i, 3}, {j, 6}]},
        {speakFn["whDTW"][x], speakFn["whRowTimes"][-x]}],
    {{{0, 0}, {0, 1}, {1, 2}, {1, 3}, {2, 4}, {2, 5}}, {0., 0.04, 0.08}},
    TestID -> "speaktext/dynamic-time-warping"
]

VerificationTest[
    speakFn["whMedianFilter"][{{1., 9., 2., 3., 8., 4., 5., 7., 6.}, {1., 2.}}[[{1}]], 7],
    {{3., 3., 4., 4., 5., 5., 6., 6., 5.}},
    TestID -> "speaktext/median-filter-with-reflected-edges"
]

(* A word longer than twice the median, where it meets a pause, is held to that. *)
VerificationTest[
    speakFn["whLimitDurations"][{"Go", "now.", "Then", "stop."}, {{0., 0.2}, {0.2, 2.}, {2., 2.3}, {2.3, 2.5}}],
    {{0., 0.2}, {0.2, 0.7}, {2., 2.3}, {2.3, 2.5}},
    SameTest -> (Max[Abs[Flatten[#1] - Flatten[#2]]] < 1.*^-9 &),
    TestID -> "speaktext/durations-held-at-pauses"
]

(* === SpeakText on a recording ============================================ *)

VerificationTest[
    With[{t = SpeakText[speakSynthetic["Hello, wonderful world. A second sentence."], "Hello, wonderful world. A second sentence.",
            "WordTimings", "WordAlignment" -> "Estimate", ProgressReporting -> False]},
        {Length[t], t[[All, "Word"]], OrderedQ[t[[All, "Start"]]], AllTrue[t, #End >= #Start &]}],
    {6, {"Hello,", "wonderful", "world.", "A", "second", "sentence."}, True, True},
    TestID -> "speaktext/word-timings-of-a-recording"
]

VerificationTest[
    With[{d = SpeakText[speakSynthetic["One. Two three."], {"Harper" -> "One.", "Trevor" -> "Two three."}, "Data",
            "WordAlignment" -> "Estimate", ProgressReporting -> False]},
        {Sort[Keys[d]], d["Words"][[All, "Line"]], d["Words"][[All, "Sentence"]], d["Lines"][[All, "Voice"]], d["Alignment"]}],
    {Sort[{"Audio", "Duration", "SampleRate", "Words", "Lines", "Alignment", "Settings"}], {1, 2, 2}, {1, 2, 2}, {"Harper", "Trevor"}, "Estimate"},
    TestID -> "speaktext/data-of-a-dialogue"
]

(* The written words of spoken chunks: what the synthesizer said ("3 dollars and 50 cents") is matched to
   what is written ("$3.50"), and a second line starts after the first and the pause between them. *)
VerificationTest[
    With[{d = speakFn["spkAssemble"][{{Automatic, "It costs $3.50 today."}, {Automatic, "Yes."}},
            Function[{li, voice, text}, If[li == 1,
                {{"It costs 3 dollars and 50 cents today.", speakSamples["It costs 3 dollars and 50 cents today.", 8000]}},
                {{"Yes.", speakSamples["Yes.", 8000]}}]],
            8000, {"Estimate"}, 0.5, Null &]},
        {d["Words"][[All, "Word"]], OrderedQ[d["Words"][[All, "Start"]]], d["Lines"][[2, "Start"]] - d["Lines"][[1, "End"]],
         d["Words"][[5, "Start"]] >= d["Lines"][[1, "End"]] + 0.5}],
    {{"It", "costs", "$3.50", "today.", "Yes."}, True, 0.5, True},
    SameTest -> (#1[[{1, 2, 4}]] === #2[[{1, 2, 4}]] && Abs[#1[[3]] - #2[[3]]] < 1.*^-9 &),
    TestID -> "speaktext/chunks-of-spoken-words-match-the-written-text"
]

VerificationTest[
    SpeakText[speakSynthetic["Hi."], "Hi.", "Nope", "WordAlignment" -> "Estimate", ProgressReporting -> False]["Tag"],
    "prop",
    {SpeakText::prop},
    TestID -> "speaktext/unknown-property"
]

(* === the player ========================================================= *)

(* Every look builds a player, with no message. *)
VerificationTest[
    With[{a = speakSynthetic["One two three. Four five."]},
        Table[Head[SpeakText[a, "One two three. Four five.", Appearance -> app, "WordAlignment" -> "Estimate", ProgressReporting -> False]],
            {app, {Automatic, "Minimal", "Basic", "Full", "Player", "Reader", "Subtitles", {"Text", "Waveform", "Transport", "Time"}}}]],
    ConstantArray[Deploy, 8],
    TestID -> "speaktext/every-appearance-builds-a-player"
]

VerificationTest[
    Head[SpeakText[speakSynthetic["Hi."], "Hi.", Appearance -> "Nope", "WordAlignment" -> "Estimate", ProgressReporting -> False]],
    Deploy,
    {SpeakText::appearance},
    TestID -> "speaktext/unknown-appearance-falls-back"
]

(* The player's look: its colors follow the notebook's light or dark mode, "Theme" or a background of its own
   puts it in one mode, the styles are given as colors or directives, the waveform has its colors. *)
VerificationTest[
    With[{dark = speakFn["spkLook"][Association[Options[SpeakText], "Theme" -> "Dark"]],
          custom = speakFn["spkLook"][Association[Options[SpeakText], Appearance -> "Reader", "HighlightStyle" -> Yellow,
              "SpokenStyle" -> Red, "WaveformColors" -> {Blue, Gray}, BaseStyle -> {FontSize -> 30, FontFamily -> "Georgia"}]]},
        {dark["LightDark"], dark["Background"], custom["LightDark"], custom["Preset"], custom["Highlight"], custom["Spoken"],
         custom["Unspoken"], Lookup[custom, {"Played", "Unplayed"}], custom["FontSize"], custom["FontFamily"],
         speakFn["spkLook"][Association[Options[SpeakText], Background -> Black]]["LightDark"]}],
    {"Dark", LightDarkSwitched[GrayLevel[1], GrayLevel[0.13]], Automatic, "Reader", {Yellow, {}}, {None, {FontColor -> Red}},
     {None, {FontColor -> LightDarkSwitched[GrayLevel[0.47], GrayLevel[0.62]]}}, {Blue, Gray}, 30, "Georgia", "Dark"},
    TestID -> "speaktext/look-from-the-options"
]

(* The word under a time: the last one whose start was passed, 0 before the first. *)
VerificationTest[
    With[{d = speakFn["spkPrepare"][SpeakText[speakSynthetic["One two three."], "One two three.", "Data", "WordAlignment" -> "Estimate",
            ProgressReporting -> False], speakFn["spkLook"][Association[Options[SpeakText]]]]},
        {speakFn["spkWordAt"][d, #] & /@ {0., d["Words"][[2, "Start"]], d["Words"][[2, "Start"]] - 0.001, d["Duration"]},
         d["SentenceFirst"], Length[d["Peaks"]] > 24, AllTrue[d["Peaks"], 0.05 <= # <= 1 &]}],
    {{0, 2, 1, 3}, {1}, True, True},
    TestID -> "speaktext/word-at-a-time-and-waveform-peaks"
]

(* === with the models ===================================================== *)

If[$speakWhisperFiles,

    (* The tokenizer gives the ids of the multilingual vocabulary, and back. *)
    VerificationTest[
        With[{tok = speakFn["whTokenizer"][$speakWhisperDir],
              voc = speakFn["whVocabulary"][FileNameJoin[{$speakWhisperDir, "vocab.json"}]]},
            With[{ids = speakFn["whTokenize"][tok, " The physician read the schedule aloud, at 7:45 on Tuesday."]},
                {ids, speakFn["whText"][voc, ids]}]],
        {{440, 16456, 1401, 264, 7567, 43888, 11, 412, 1614, 25, 8465, 322, 10017, 13},
         "The physician read the schedule aloud, at 7:45 on Tuesday."},
        TestID -> "speaktext/whisper-tokenizer"
    ];

    If[$speakPhononFiles,

        (* A sentence Phonon speaks, its words placed by Whisper: in order, inside the speech, and the
           tokenizer gives the tokens Whisper itself decodes for it. *)
        VerificationTest[
            With[{d = SpeakText["The physician read the schedule aloud.", "Data", "Temperature" -> 0, ProgressReporting -> False]},
                With[{t = d["Words"]},
                    {d["Alignment"], t[[All, "Word"]], OrderedQ[t[[All, "Start"]]], First[t]["Start"] < 0.5,
                     Last[t]["End"] <= d["Duration"], Last[t]["End"] > d["Duration"] - 1.}]],
            {"Whisper", {"The", "physician", "read", "the", "schedule", "aloud."}, True, True, True, True},
            TestID -> "speaktext/phonon-speech-aligned-by-whisper"
        ];

        PhononUnload[]
    ];

    WhisperUnload[]
]
