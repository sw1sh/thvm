(* SpeakText.wl -- SpeakText: a text read aloud by a thvm voice in a player that highlights each word as
   it is spoken.  This file makes the speech and its word times; SpeakTextWidget.wl is the player.

   The text is spoken by the chosen synthesizer chunk by chunk (its "Chunks" form, SpeechSynthesize.wl), so
   the time where each chunk begins is known exactly.  Within the chunks, each spoken word is placed by
   Whisper's forced alignment (WhisperAlign.wl) over windows of whole chunks of at most 28 seconds, or by an
   estimate from the words' syllables over the span where the chunk has sound.  The words as spoken (money
   written out, symbols named) are then matched to the words as written by aligning their letters
   (SequenceAlignment), so the highlight follows the text the reader sees.  Part of the
   WolframInstitute`THVMLink`Examples` package. *)

BeginPackage["WolframInstitute`THVMLink`Examples`", {"WolframInstitute`THVMLink`"}];

SpeakText::usage = "SpeakText[text$] gives a player that reads the string text$ aloud with a thvm voice and highlights each word as it is spoken, with play and pause, a waveform to seek in and the other controls Appearance chooses.\nSpeakText[text$, voice$] reads it in the voice named voice$ (see TVoiceStyleData).\nSpeakText[{voice$1 -> text$1, voice$2 -> text$2, $$}] reads a dialogue, each line in its own voice; a plain string among the lines is a paragraph in the default voice.\nSpeakText[audio$, text$] plays the Audio object audio$ with text$ as its transcript.\nSpeakText[$$, prop$] gives the property prop$ instead of the player: \"Audio\", \"WordTimings\" (each word with its start and end in seconds), \"Data\" or \"Player\".";

SpeakText::appearance = "`1` is not a known Appearance; use one of `2` or a list of the elements `3`.";
SpeakText::prop = "`1` is not a property; use one of `2`.";
SpeakText::align = "The words could not be aligned by Whisper (`1`); their times are estimated from the sound instead.";
SpeakText::empty = "There is no text to speak.";
SpeakText::audio = "Cannot read the audio: `1`.";

Begin["`Private`"];

(* === options ============================================================ *)

Options[SpeakText] = {
    (* the speech *)
    Method -> "Phonon", "Voice" -> Automatic, "Temperature" -> 0.3, "Normalize" -> True, RandomSeeding -> Automatic,
    "ModelDirectory" -> Automatic, "LinePause" -> 0.4, "WordAlignment" -> Automatic, ProgressReporting -> Automatic,
    (* the playback *)
    SoundVolume -> 1, "Speed" -> 1, Looping -> False, "AutoPlay" -> False, AudioOutputDevice -> Automatic,
    "SkipInterval" -> 5,
    (* the look *)
    Appearance -> Automatic, ImageSize -> Automatic, BaseStyle -> {}, Background -> Automatic, "Theme" -> Automatic,
    "AccentColor" -> Automatic, "HighlightStyle" -> Automatic, "SentenceStyle" -> Automatic, "SpokenStyle" -> Automatic,
    "UnspokenStyle" -> Automatic, "WaveformStyle" -> Automatic, "WaveformColors" -> Automatic, "WaveformHeight" -> Automatic,
    "WordMarkers" -> Automatic, "ClickToSeek" -> True, "FollowText" -> True, "TextHeight" -> Automatic, "Title" -> Automatic,
    "SpeakerColors" -> Automatic, FrameStyle -> Automatic, RoundingRadius -> Automatic, FrameMargins -> Automatic
};

$spkProperties = {"Player", "Audio", "WordTimings", "Data"};

(* The synthesizer's own options among opts, with the voice of a line. *)
spkSynthOptions[m_, voice_, opts_List] := FilterRules[Join[{"Voice" -> voice}, FilterRules[opts, Except["Voice"]]],
    Options[m["Synthesize"]]]

(* === the lines of a text =============================================== *)

(* A text as lines {voice, text}: its paragraphs (split at blank lines), a list of strings, or of rules
   voice -> text; Automatic is the "Voice" option's voice. *)
spkLines[text_String] := {Automatic, #} & /@ Select[StringTrim /@ StringSplit[text, RegularExpression["\\n\\s*\\n"]], # =!= "" &]
spkLines[lines_List] := Flatten[Replace[lines, {
    (voice_ -> s_String) :> {{voice, StringTrim[s]}},
    s_String :> spkLines[s],
    _ -> {}}, {1}], 1]

(* The words of a line as written, split at white space. *)
spkWords[text_String] := StringSplit[text]

(* What two words are matched by: their letters and digits, in lower case. *)
spkKey[word_String] := ToLowerCase[StringDelete[word, Except[LetterCharacter | DigitCharacter]]]

(* === word times ========================================================= *)

(* Syllables of a word as written, for the estimate: groups of vowels, a digit counting as one and a half
   (a number is read as words), at least one. *)
spkSyllables[word_String] := Max[1,
    StringCount[ToLowerCase[word], RegularExpression["[aeiouy]+"]] + 1.5 StringCount[word, DigitCharacter]]

(* The pause a word's punctuation asks for after it, in syllables. *)
spkPause[word_String] := Which[
    whSentenceEndQ[word], 2.,
    StringMatchQ[word, RegularExpression[".*[,;:\[Dash]\[LongDash]][\"'\[CloseCurlyDoubleQuote]\[CloseCurlyQuote])\\]]*"]], 1.,
    True, 0.]

(* {start, end} seconds of each word over the span of samples (at `rate` Hz) that has sound: the span is
   shared in proportion to the words' syllables, a word's punctuation adding a pause after it. *)
spkEstimate[samples_List, rate_, {}] := {}
spkEstimate[samples_List, rate_, words_List] := Module[{hop = Max[1, Round[rate / 100]], env, top, loud, t0, t1, syl, gaps, total, cum},
    env = Sqrt[Mean[#^2]] & /@ Partition[N[samples], hop, hop, 1, {}];
    top = Max[Append[env, 0.]];
    loud = If[top > 0, Flatten @ Position[env, e_ /; e > top 10^(-35 / 20.)], {}];
    {t0, t1} = If[loud === {}, {0., Length[samples] / rate}, {(First[loud] - 1) hop / rate, Last[loud] hop / rate}];
    syl = spkSyllables /@ words;
    gaps = Append[Most[spkPause /@ words], 0.];
    total = Total[syl] + Total[gaps];
    cum = FoldList[Plus, 0., Riffle[syl, gaps]];
    Table[t0 + (t1 - t0) / total {cum[[2 k - 1]], cum[[2 k]]}, {k, Length[words]}]
]

(* The alignment a "WordAlignment" value asks for: {"Whisper", model, directory} or {"Estimate"}. *)
spkAlignment[Automatic | "Whisper"] := {"Whisper", "base", Automatic}
spkAlignment[{"Whisper", rules___Rule}] := {"Whisper", Lookup[{rules}, "Model", "base"], Lookup[{rules}, "ModelDirectory", Automatic]}
spkAlignment["Estimate" | None] := {"Estimate"}
spkAlignment[_] := {"Whisper", "base", Automatic}

(* Aligned spans trimmed to the sound: Whisper's alignment gives a pause to the word before it, so each span
   loses the silent 10 ms frames at its ends (35 dB below the loudest frame).  A word left with almost no
   span (one the alignment passed over) takes the last part of the word before it, up to 150 ms or two
   fifths of it.  The starts stay in order. *)
spkTrim[samples_List, rate_, spans_List] := Module[{hop = Max[1, Round[rate / 100]], env, loud, n, out},
    env = Sqrt[Mean[#^2]] & /@ Partition[N[samples], hop, hop, 1, {}];
    If[env === {} || Max[env] == 0, Return[spans]];
    loud = UnitStep[env - Max[env] 10^(-35 / 20.)];
    n = Length[env];
    out = Map[
        Function[span, Module[{a = Clip[Round[span[[1]] 100] + 1, {1, n}], b = Clip[Round[span[[2]] 100], {1, n}], on},
            on = Flatten @ Position[loud[[a ;; Max[a, b]]], 1];
            If[on === {}, span, {(a + First[on] - 2) / 100., Max[(a + Last[on] - 1) / 100., (a + First[on] - 2) / 100. + 0.03]}]]],
        spans];
    Do[
        If[out[[k, 2]] - out[[k, 1]] < 0.06,
            With[{take = Min[0.15, 0.4 (out[[k - 1, 2]] - out[[k - 1, 1]])]},
                out[[k, 1]] = Min[out[[k, 1]], out[[k - 1, 2]]] - take;
                out[[k - 1, 2]] = Min[out[[k - 1, 2]], out[[k, 1]]]]],
        {k, 2, Length[out]}];
    Transpose[{FoldList[Max, out[[All, 1]]], out[[All, 2]]}] // Map[{#[[1]], Max[#]} &]
]

(* {start, end} seconds of each of words in samples at `rate` Hz, by the alignment al; the Whisper
   alignment falls back to the estimate, with a message, when it cannot be had. *)
spkAlignSpans[samples_List, rate_, words_List, al_] := If[First[al] === "Whisper",
    With[{spans = Quiet @ whAlignWords[al[[2]], whModelDirectory[al[[2]], al[[3]]],
            speechResample[N[samples], rate, $whRate], words, "en"]},
        If[MatrixQ[spans, NumericQ] && Length[spans] == Length[words],
            spkTrim[samples, rate, spans],
            Message[SpeakText::align, If[FailureQ[spans], spans["Message"], "the text is too long for one window"]];
            spkEstimate[samples, rate, words]]],
    spkEstimate[samples, rate, words]]

(* Consecutive chunks {text, samples} gathered into windows of at most `seconds` of sound each (a longer
   chunk is a window of its own). *)
spkWindows[chunks_List, rate_, seconds_] := Module[{out = {}, cur = {}, len = 0},
    Do[
        With[{n = Length[c[[2]]]},
            If[cur =!= {} && len + n > seconds rate, AppendTo[out, cur]; cur = {}; len = 0];
            AppendTo[cur, c]; len += n],
        {c, chunks}];
    If[cur =!= {}, AppendTo[out, cur]];
    out
]

(* The words of a recording (16 kHz samples are aligned at most 30 seconds at a time) that is longer than
   one window: each window is aligned with more words than it can hold, so the surplus gathers at its end,
   and the words that end in its first 25 seconds are kept; the next window starts where they end. *)
spkAlignLong[samples_List, rate_, words_List, al_] := Module[{n = Length[words], out = {}, i = 1, t0 = 0., spans, keep, w},
    While[i <= n,
        w = Take[samples, {Floor[t0 rate] + 1, Min[Length[samples], Floor[(t0 + 30) rate]]}];
        If[Length[samples] - Floor[t0 rate] <= 30 rate,
            spans = spkAlignSpans[w, rate, words[[i ;;]], al];
            out = Join[out, spans + t0]; Break[]];
        spans = spkAlignSpans[w, rate, words[[i ;; Min[n, i + 134]]], al];
        keep = Max[1, LengthWhile[spans, #[[2]] <= 25 &]];
        out = Join[out, spans[[;; keep]] + t0];
        i += keep;
        t0 += spans[[keep, 2]]];
    out
]

(* The written words of a line matched to its spoken ones: the {start, end} of each written word.  The
   keys of the two lists are aligned; a run that differs (money written out, a symbol named) gives its
   written words the span of its spoken ones, shared by their lengths; a written word that is not spoken
   gets an empty span where the one before it ends. *)
spkMatch[written_List, spoken_List, spans_List] := Module[{out = ConstantArray[None, Length[written]], wi = 0, si = 0, blocks},
    blocks = If[spoken === {} || written === {}, {{spkKey /@ written, spkKey /@ spoken}},
        SequenceAlignment[spkKey /@ written, spkKey /@ spoken]];
    Do[
        If[Length[b] == 2 && ListQ[First[b]] && ListQ[Last[b]],
            With[{la = Length[First[b]], lb = Length[Last[b]]},
                If[la > 0 && lb > 0,
                    With[{t0 = spans[[si + 1, 1]], t1 = spans[[si + lb, 2]],
                          w = N[Max[1, StringLength[#]] & /@ written[[wi + 1 ;; wi + la]]]},
                        With[{c = FoldList[Plus, 0., w] / Total[w]},
                            Do[out[[wi + k]] = t0 + (t1 - t0) {c[[k]], c[[k + 1]]}, {k, la}]]]];
                wi += la; si += lb],
            Do[out[[wi + k]] = spans[[si + k]], {k, Length[b]}];
            wi += Length[b]; si += Length[b]],
        {b, blocks}];
    Module[{prev = With[{s = First[FirstCase[out, {_?NumericQ, _}, {0., 0.}]]}, {s, s}]},
        Table[If[out[[k]] === None, {prev[[2]], prev[[2]]}, prev = out[[k]]], {k, Length[out]}]]
]

(* === the speech of a text ============================================== *)

(* The speech of lines {voice, text} and its word times, as SpeakText's data:
   <|"Audio", "Duration", "SampleRate", "Words" -> {<|"Word", "Start", "End", "Line", "Sentence"|>, ...},
     "Lines" -> {<|"Voice", "Text", "Start", "End"|>, ...}, "Alignment", "Settings"|>.
   chunksOf[i, voice, text] gives the chunks {text, samples} of line i, or a Failure; report[i, w, n] is
   called before window w of n of line i. *)
spkAssemble[lines_List, chunksOf_, rate_, al_, pause_, report_] := Catch[Module[
    {all = {}, words = {}, lineData = {}, t = 0., sentence = 1, used = First[al], gap = ConstantArray[0., Round[pause rate]]},
    Do[
        Module[{voice = lines[[li, 1]], text = lines[[li, 2]], chunks, windows, spoken = {}, spans = {}, written, matched, off},
            chunks = chunksOf[li, voice, text];
            If[FailureQ[chunks], Throw[chunks, spkAssemble]];
            windows = spkWindows[chunks, rate, 28];
            off = 0.;
            Do[
                report[li, wi, Length[windows]];
                With[{ws = Flatten[spkWords[#[[1]]] & /@ windows[[wi]]], samples = Join @@ windows[[wi, All, 2]]},
                    spoken = Join[spoken, ws];
                    spans = Join[spans, spkAlignSpans[samples, rate, ws, al] + off];
                    off += Length[samples] / rate],
                {wi, Length[windows]}];
            written = spkWords[text];
            matched = spkMatch[written, spoken, spans];
            Do[
                AppendTo[words, <|"Word" -> written[[k]], "Start" -> t + matched[[k, 1]], "End" -> t + matched[[k, 2]],
                    "Line" -> li, "Sentence" -> sentence|>];
                If[whSentenceEndQ[written[[k]]] && k < Length[written], sentence++],
                {k, Length[written]}];
            sentence++;
            AppendTo[lineData, <|"Voice" -> voice, "Text" -> text, "Start" -> t, "End" -> t + off|>];
            all = Join[all, Join @@ chunks[[All, 2]], If[li < Length[lines], gap, {}]];
            t += off + If[li < Length[lines], pause, 0.]],
        {li, Length[lines]}];
    <|"Audio" -> Audio[all, SampleRate -> rate], "Duration" -> Length[all] / rate, "SampleRate" -> rate,
      "Words" -> words, "Lines" -> lineData, "Alignment" -> used|>
], spkAssemble]

(* The data of SpeakText for lines {voice, text}, spoken by the Method's synthesizer. *)
spkSynthesize[lines_List, opts_List] := Module[{m = speechMethod[opts], al, rate, data, seed, voiceOpt, run},
    If[FailureQ[m], Return[m]];
    If[! KeyExistsQ[m, "Chunks"], Return[WolframInstitute`THVMLink`Private`thvmFailure[WolframInstitute`THVMLink`Examples`TSpeechSynthesize::badmethod,
        OptionValue[SpeakText, opts, Method], Keys[Select[$speechSynthesizers, KeyExistsQ[#, "Chunks"] &]]]]];
    rate = m["SampleRate"];
    al = spkAlignment[OptionValue[SpeakText, opts, "WordAlignment"]];
    voiceOpt = OptionValue[SpeakText, opts, "Voice"];
    seed = OptionValue[SpeakText, opts, RandomSeeding];
    run := spkAssemble[lines,
        Function[{li, voice, text}, m["Chunks"][text,
            Function[{i, n}, hubReport["Speaking " <> spkPart[li, Length[lines]] <> "chunk " <> ToString[i] <> " of " <> ToString[n],
                (li - 1 + (i - 1) / n) / Length[lines]]],
            Sequence @@ spkSynthOptions[m, Replace[voice, Automatic -> voiceOpt], Prepend[opts, ProgressReporting -> False]]]],
        rate, al, OptionValue[SpeakText, opts, "LinePause"],
        Function[{li, wi, n}, If[First[al] === "Whisper",
            hubReport["Placing the words of " <> spkPart[li, Length[lines]] <> "window " <> ToString[wi] <> " of " <> ToString[n],
                (li - 1 + (wi - 1) / n) / Length[lines]]]]];
    data = hubWithProgress[{OptionValue[SpeakText, opts, ProgressReporting] =!= False, "SpeakText"},
        If[seed === Automatic, run, BlockRandom[run, RandomSeeding -> seed]]];
    If[FailureQ[data], data,
        Append[data, "Settings" -> <|"Method" -> OptionValue[SpeakText, opts, Method], "Voice" -> voiceOpt,
            "Temperature" -> OptionValue[SpeakText, opts, "Temperature"], "Normalize" -> OptionValue[SpeakText, opts, "Normalize"]|>]]
]

spkPart[li_, n_] := If[n > 1, "part " <> ToString[li] <> " of " <> ToString[n] <> ", ", ""]

(* The data of SpeakText for a recording and its transcript: the recording is not split by line, so its words
   are aligned over the whole of it, window by window (spkAlignLong). *)
spkFromAudio[audio_, lines_List, opts_List] := Module[{read = speechRead[audio, 16000], samples, rate, al, words, spans, t},
    If[! MatchQ[read, {_List, _}], Return[WolframInstitute`THVMLink`Private`thvmFailure[SpeakText::audio, First[read]]]];
    {samples, rate} = read;
    al = spkAlignment[OptionValue[SpeakText, opts, "WordAlignment"]];
    words = Flatten[spkWords /@ lines[[All, 2]]];
    spans = hubWithProgress[{OptionValue[SpeakText, opts, ProgressReporting] =!= False, "SpeakText"},
        hubReport["Placing the words", Indeterminate];
        spkAlignLong[N[samples], rate, words, al]];
    t = 0;
    <|"Audio" -> Audio[samples, SampleRate -> rate], "Duration" -> Length[samples] / rate, "SampleRate" -> rate,
      "Words" -> Flatten[MapIndexed[
          Function[{line, li}, Table[
              t++; <|"Word" -> w, "Start" -> spans[[t, 1]], "End" -> spans[[t, 2]], "Line" -> First[li]|>, {w, spkWords[line[[2]]]}]],
          lines]],
      "Lines" -> MapIndexed[<|"Voice" -> #1[[1]], "Text" -> #1[[2]], "Start" -> 0., "End" -> Length[samples] / rate|> &, lines],
      "Alignment" -> First[al], "Settings" -> <||>|> // spkNumberSentences
]

(* Sentence numbers for words that have none: a new sentence after a word that ends one, and with each line. *)
spkNumberSentences[data_] := Module[{s = 1, prevLine = None, ended = False},
    Append[data, "Words" -> (Function[w,
        If[prevLine =!= None && w["Line"] =!= prevLine && ! ended, s++];
        prevLine = w["Line"];
        With[{out = Append[w, "Sentence" -> s]}, ended = whSentenceEndQ[w["Word"]]; If[ended, s++]; out]] /@ data["Words"])]
]

(* === the entry point =================================================== *)

SpeakText[spec : (_String | _List), opts : OptionsPattern[]] := SpeakText[spec, "Player", opts]

SpeakText[spec : (_String | _List), voice : Except[_Rule | _?(MemberQ[$spkProperties, #] &)], opts : OptionsPattern[]] :=
    SpeakText[spec, "Player", "Voice" -> voice, opts]

SpeakText[spec : (_String | _List), voice : Except[_Rule | _?(MemberQ[$spkProperties, #] &)], prop_String, opts : OptionsPattern[]] :=
    SpeakText[spec, prop, "Voice" -> voice, opts]

SpeakText[audio_Audio, text : (_String | _List), opts : OptionsPattern[]] := SpeakText[audio, text, "Player", opts]

SpeakText[audio_Audio, text : (_String | _List), prop_String, opts : OptionsPattern[]] :=
    spkOutput[spkFromAudio[audio, spkLines[text], Flatten[{opts}]], prop, Flatten[{opts}]]

SpeakText[spec : (_String | _List), prop_String, opts : OptionsPattern[]] := Module[{lines = spkLines[spec]},
    Which[
        ! MemberQ[$spkProperties, prop],
            WolframInstitute`THVMLink`Private`thvmFailure[SpeakText::prop, prop, $spkProperties],
        lines === {},
            WolframInstitute`THVMLink`Private`thvmFailure[SpeakText::empty],
        True,
            spkOutput[spkSynthesize[lines, Flatten[{opts}]], prop, Flatten[{opts}]]]]

(* A property of SpeakText's data. *)
spkOutput[data_?FailureQ, _, _] := data
spkOutput[data_, prop_, opts_] := Switch[prop,
    "Player", spkPlayer[data, opts],
    "Audio", data["Audio"],
    "WordTimings", KeyTake[#, {"Word", "Start", "End"}] & /@ data["Words"],
    "Data", data,
    _, WolframInstitute`THVMLink`Private`thvmFailure[SpeakText::prop, prop, $spkProperties]]

End[];

EndPackage[];
