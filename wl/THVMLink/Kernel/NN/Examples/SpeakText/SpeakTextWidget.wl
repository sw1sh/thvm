(* SpeakTextWidget.wl -- the player SpeakText gives: the text with the spoken word highlighted, a waveform
   to seek in, and the controls the Appearance asks for.

   Playback is an AudioStream of the speech (time-stretched for another speed, AudioTimeStretch), which the
   player reads 25 times a second while it plays: the position moves the playhead, and the word whose start
   was passed last is the highlighted one.  The text is redrawn only when that word changes.

   The player's state lives in a DynamicModule; the functions that change it get its variables held,
   as one Hold of them that every part of the player passes on (spkState).  The stream itself is not saved
   with the notebook and is made again on the next play. *)

BeginPackage["WolframInstitute`THVMLink`Examples`", {"WolframInstitute`THVMLink`"}];

Begin["`Private`"];

(* === appearance ========================================================== *)

$spkElements = {"Header", "Text", "Subtitles", "Waveform", "ProgressBar", "Transport", "Skip", "Time", "Speed", "Volume",
    "Loop", "Follow", "Export", "Settings"};

$spkAppearances = <|
    "Minimal" -> {"Text", "Transport"},
    "Basic" -> {"Text", "Waveform", "Transport", "Time"},
    "Full" -> {"Header", "Text", "Waveform", "Transport", "Skip", "Time", "Speed", "Volume", "Loop", "Follow", "Export", "Settings"},
    "Player" -> {"Header", "Waveform", "Transport", "Skip", "Time", "Speed", "Volume", "Loop", "Export"},
    "Reader" -> {"Text", "ProgressBar", "Transport", "Time", "Speed"},
    "Subtitles" -> {"Subtitles", "ProgressBar", "Transport", "Time"}
|>;

(* The preset and the elements of an Appearance value. *)
spkAppearance[Automatic] := {"Basic", $spkAppearances["Basic"]}
spkAppearance[name_String /; KeyExistsQ[$spkAppearances, name]] := {name, $spkAppearances[name]}
spkAppearance[elems : {___String} /; SubsetQ[$spkElements, elems]] := {"Custom", Union[elems, {"Transport"}]}
spkAppearance[other_] := (Message[WolframInstitute`THVMLink`Examples`SpeakText::appearance, other, Keys[$spkAppearances], $spkElements]; spkAppearance[Automatic])

spkDarkQ[c_] := ColorQ[c] && First[ColorConvert[c, "Grayscale"]] < 0.5

(* A style option as {background, other directives}.  A color is a background for the highlight and the
   sentence, and a font color for the spoken and the unspoken words. *)
spkStyleSpec[Automatic, default_, _] := default
spkStyleSpec[None, _, _] := {None, {}}
spkStyleSpec[c_?ColorQ, _, "Background"] := {c, {}}
spkStyleSpec[c_?ColorQ, _, "Font"] := {None, {FontColor -> c}}
spkStyleSpec[spec_List, _, _] := {Lookup[Cases[spec, _Rule], Background, None], DeleteCases[spec, Background -> _]}
spkStyleSpec[spec_, _, _] := {None, {spec}}

(* The colors of the light (False) or the dark (True) look. *)
spkPalette[dark_, o_] := With[{accent = Replace[o["AccentColor"], Automatic -> If[dark, RGBColor[0.42, 0.62, 1.], RGBColor[0.15, 0.4, 0.9]]]},
    <|"Background" -> Replace[o[Background], Automatic -> If[dark, GrayLevel[0.13], White]], "Accent" -> accent,
      "Foreground" -> If[dark, GrayLevel[0.94], GrayLevel[0.1]], "Muted" -> If[dark, GrayLevel[0.62], GrayLevel[0.47]],
      "Track" -> If[dark, GrayLevel[0.33], GrayLevel[0.84]], "Frame" -> If[dark, GrayLevel[0.27], GrayLevel[0.87]],
      "Mark" -> If[dark, Darker[accent, 0.45], Lighter[accent, 0.72]]|>]

(* Two values as one the front end picks by the light or dark mode of the notebook (LightDarkSwitched). *)
spkSwitch[a_, a_] := a
spkSwitch[a_, b_] := LightDarkSwitched[a, b]

(* A color a little further from the background, for an icon under the pointer. *)
spkShade[LightDarkSwitched[a_, b_]] := LightDarkSwitched[Darker[a, 0.3], Lighter[b, 0.3]]
spkShade[c_] := Darker[c, 0.3]

(* Everything the look of the player depends on, from the options o.  Its colors follow the notebook's light
   or dark mode; "Theme" (or a background of its own) puts the player in one mode, native controls too. *)
spkLook[o_Association] := Module[{preset, elems, pal, theme, w, fs, base, played, unplayed},
    {preset, elems} = spkAppearance[o[Appearance]];
    theme = Switch[o["Theme"],
        "Light" | "Dark", o["Theme"],
        _, If[ColorQ[o[Background]], If[spkDarkQ[o[Background]], "Dark", "Light"], Automatic]];
    pal = Merge[{spkPalette[False, o], spkPalette[True, o]}, spkSwitch @@ # &];
    w = Replace[o[ImageSize], {
        Automatic -> Switch[preset, "Minimal", 440, "Full" | "Reader", 620, "Subtitles", 560, _, 540],
        {x_?NumericQ, _} :> x, x_?NumericQ :> x, _ -> 540}];
    base = Flatten[{o[BaseStyle]}];
    fs = Lookup[Cases[base, _Rule], FontSize, Switch[preset, "Reader", 21, "Subtitles", 25, "Minimal", 14, _, 15]];
    {played, unplayed} = Replace[o["WaveformColors"], {
        Automatic -> {pal["Accent"], pal["Track"]},
        {p_, u_} :> {p, u},
        c_ :> {c, pal["Track"]}}];
    <|"Preset" -> preset, "Elements" -> elems, "LightDark" -> theme, "Background" -> pal["Background"], "Accent" -> pal["Accent"],
      "Foreground" -> pal["Foreground"], "Muted" -> pal["Muted"], "Track" -> pal["Track"], "Width" -> w, "FontSize" -> fs,
      "BaseStyle" -> DeleteCases[base, (FontSize | FontFamily) -> _],
      "FontFamily" -> Lookup[Cases[base, _Rule], FontFamily, "Source Sans Pro"],
      "Highlight" -> spkStyleSpec[o["HighlightStyle"],
          If[preset === "Subtitles", {None, {FontColor -> pal["Accent"], Bold}}, {pal["Mark"], {FontColor -> pal["Foreground"]}}],
          "Background"],
      "Sentence" -> spkStyleSpec[o["SentenceStyle"], {None, {}}, "Background"],
      "Spoken" -> spkStyleSpec[o["SpokenStyle"], {None, {}}, "Font"],
      "Unspoken" -> spkStyleSpec[o["UnspokenStyle"],
          If[MemberQ[{"Reader", "Subtitles"}, preset], {None, {FontColor -> pal["Muted"]}}, {None, {}}], "Font"],
      "WaveStyle" -> Replace[o["WaveformStyle"], Except["Bars" | "Columns" | "Area" | "Line"] -> "Bars"],
      "Played" -> played, "Unplayed" -> unplayed,
      "WaveHeight" -> Replace[o["WaveformHeight"], Except[_?NumericQ] -> Switch[preset, "Full", 60, "Player", 72, _, 44]],
      "Markers" -> Replace[o["WordMarkers"], Automatic -> MemberQ[{"Full", "Player"}, preset]],
      "Click" -> TrueQ[o["ClickToSeek"]],
      "TextHeight" -> o["TextHeight"],
      "Frame" -> Replace[o[FrameStyle], Automatic -> pal["Frame"]],
      "Radius" -> Replace[o[RoundingRadius], Automatic -> 12],
      "Margins" -> Replace[o[FrameMargins], Automatic -> If[preset === "Minimal", {{10, 12}, {8, 8}}, 16]],
      "SpeakerColors" -> o["SpeakerColors"], "Title" -> o["Title"]|>
]

(* === the data the player shows ============================================ *)

(* SpeakText's data with what the player draws from it: the words' starts, the waveform's peaks, the
   sentences, each word's estimated height in the text (for following it), the speakers. *)
spkPrepare[data_, L_Association] := Module[{samples, n, bins, peaks, words = data["Words"], starts, of, voices, lineVoices},
    samples = If[data["Audio"] === None, {}, Mean[N @ AudioData[data["Audio"]]]];
    n = Max[24, Floor[L["Width"] / If[MemberQ[{"Area", "Line"}, L["WaveStyle"]], 2, 4]]];
    bins = If[samples === {}, {}, Max /@ Partition[Abs[samples], Ceiling[Length[samples] / n], Ceiling[Length[samples] / n], 1, {}]];
    peaks = Which[bins === {}, {}, Max[bins] > 0, Clip[(bins / Max[bins])^0.65, {0.05, 1.}], True, ConstantArray[0.05, Length[bins]]];
    starts = If[words === {}, {}, N[words[[All, "Start"]]]];
    (* Sentences numbered 1, 2, ... in order, whatever numbers the data gives them. *)
    of = If[words === {}, {}, With[{ids = words[[All, "Sentence"]]},
        Lookup[AssociationThread[DeleteDuplicates[ids] -> Range[Length[DeleteDuplicates[ids]]]], ids]]];
    lineVoices = data["Lines"][[All, "Voice"]];
    voices = DeleteDuplicates[DeleteCases[lineVoices, Automatic]];
    Join[data, <|
        "Starts" -> starts, "Peaks" -> peaks,
        "SentenceFirst" -> (First /@ Values[PositionIndex[of]]), "SentenceOf" -> of,
        "WordY" -> spkWordHeights[data, L],
        "Dialogue" -> MatchQ[voices, {__}] && (Length[voices] > 1 || Length[DeleteDuplicates[lineVoices]] > 1),
        "SpeakerColors" -> spkSpeakerColors[voices, L["SpeakerColors"]]|>]
]

spkSpeakerColors[voices_, Automatic] := AssociationThread[voices -> (ColorData[97] /@ Range[Length[voices]])]
spkSpeakerColors[voices_, colors_List] := AssociationThread[voices -> PadRight[colors, Length[voices], colors]]
spkSpeakerColors[voices_, a_Association] := Join[spkSpeakerColors[voices, Automatic], a]
spkSpeakerColors[voices_, _] := spkSpeakerColors[voices, Automatic]

(* The height in the text where each word's line is, estimated from the width of a character. *)
spkWordHeights[data_, L_] := Module[{perLine = Max[8., L["Width"] / (0.5 L["FontSize"])], lineHeight = 1.55 L["FontSize"], y = 0., col = 0., prev = 0, out = {}},
    Do[
        If[w["Line"] =!= prev, If[prev =!= 0, y += lineHeight + 0.9 L["FontSize"]]; col = 0.; prev = w["Line"]];
        If[col + StringLength[w["Word"]] > perLine, y += lineHeight; col = 0.];
        AppendTo[out, y];
        col += StringLength[w["Word"]] + 1,
        {w, data["Words"]}];
    out
]

(* The index of the word whose start was passed last at time t; 0 before the first. *)
spkWordAt[dat_, t_] := If[dat["Starts"] === {}, 0, Total[UnitStep[t - dat["Starts"]]]]

spkSpeedLabel[s_] := StringReplace[StringReplace[ToString[NumberForm[N[s], {4, 2}]], RegularExpression["0+$"] -> ""],
    RegularExpression["\\.$"] -> ""] <> "\[Times]"

$spkSpeeds = {0.5, 0.75, 1., 1.25, 1.5, 1.75, 2.};

spkClock[t_] := With[{s = Max[0, Floor[t]]}, ToString[Quotient[s, 60]] <> ":" <> IntegerString[Mod[s, 60], 10, 2]]

(* === playback ============================================================= *)

(* The player's variables, held, as every function that changes them takes them.  send is how far the
   stream's audio goes (a streamed text grows past it). *)
$spkStatePattern = Hold[dat_, stream_, sspeed_, send_, playing_, pos_, cur_, speed_, volume_, loop_, follow_, scroll_,
    hover_, busy_, note_, svoice_, stemp_, snorm_, sseed_];

spkStreamQ[s_] := Head[s] === AudioStream && StringQ[Quiet[s["Status"]]]

spkRelease[s_] := If[spkStreamQ[s], Quiet[AudioStop[s]; RemoveAudioStream[s]]]

spkStretch[a_, s_] := If[s == 1, a, AudioTimeStretch[a, 1. / s]]

(* Whether all of the speech is there: a streamed text is not until its last chunk is spoken and placed. *)
spkCompleteQ[dat_] := TrueQ[Lookup[dat, "Complete", True]]

With[{H = $spkStatePattern},

    (* Play from the position.  A stream holds the speech there is when it is made; one made before more
       arrived, or at another speed, is made again.  With nothing yet to play at the position (a streamed
       text not spoken that far), the player stops the stream and waits: spkTick plays when it comes. *)
    spkPlay[h : H, o_] := (
        If[spkCompleteQ[dat] && pos >= dat["Duration"] - 0.02, pos = 0.];
        playing = True;
        If[dat["Audio"] =!= None && pos < dat["Duration"] - 0.02,
            If[! spkStreamQ[stream] || sspeed =!= speed || send < dat["Duration"] - 10.^-6,
                spkRelease[stream];
                stream = AudioStream[spkStretch[dat["Audio"], speed], SoundVolume -> volume,
                    Looping -> (loop && spkCompleteQ[dat]), AudioOutputDevice -> o[AudioOutputDevice]];
                sspeed = speed; send = dat["Duration"]];
            stream["Position"] = Quantity[pos / speed, "Seconds"];
            AudioPlay[stream],
            If[spkStreamQ[stream] && stream["Status"] === "Playing", AudioStop[stream]]]);

    spkPause[h : H, o_] := (
        If[spkStreamQ[stream] && stream["Status"] === "Playing",
            AudioPause[stream];
            pos = Min[send, speed QuantityMagnitude[stream["Position"]]]];
        playing = False);

    spkToggle[h : H, o_] := If[playing, spkPause[h, o], spkPlay[h, o]];

    spkStop[h : H, o_] := (
        If[spkStreamQ[stream], AudioStop[stream]];
        playing = False; pos = 0.; spkFollow[h, o]);

    (* The highlighted word follows the position, and the text pane follows the word. *)
    spkFollow[h : H, o_] := With[{c = spkWordAt[dat, pos]},
        If[c =!= cur,
            cur = c;
            If[TrueQ[follow] && c > 0, scroll = {0, Max[0, dat["WordY"][[c]] - 0.3 Replace[o["TextHeightValue"], Except[_?NumericQ] -> 200]]}]]];

    spkSeek[t_?NumericQ, h : H, o_] := (
        pos = Clip[N[t], {0., dat["Duration"]}];
        spkFollow[h, o];
        If[playing, spkPlay[h, o]]);
    spkSeek[_, h : H, o_] := Null;

    spkSkip[d_, h : H, o_] := spkSeek[pos + d, h, o];

    (* To the start of the sentence d sentences from the current one: going back from inside a sentence
       first returns to its own start. *)
    spkSentence[d_, h : H, o_] := Module[{firsts = dat["SentenceFirst"], s, now},
        If[firsts === {}, Return[Null]];
        now = If[cur == 0, 0, dat["SentenceOf"][[cur]]];
        s = Which[
            d < 0 && cur > 0 && pos - dat["Starts"][[firsts[[now]]]] > 1., now,
            True, Clip[now + d, {1, Length[firsts]}]];
        spkSeek[dat["Starts"][[firsts[[s]]]], h, o]];

    spkSetSpeed[s_, h : H, o_] := With[{was = playing},
        If[was, spkPause[h, o]];
        speed = s;
        If[was, spkPlay[h, o]]];

    spkSetVolume[v_, h : H, o_] := (volume = v; If[spkStreamQ[stream], stream["SoundVolume"] = v]);

    spkSetLoop[l_, h : H, o_] := (loop = l; If[spkStreamQ[stream], Quiet[stream["Looping"] = l]]);

    (* What the player does 25 times a second while it plays.  A streamed text that has grown past the
       stream goes on in a new stream just before the old one ends; one the stream has caught up with waits
       at its end until more is spoken. *)
    spkTick[h : H, o_] := Module[{st = If[spkStreamQ[stream], stream["Status"], "Gone"]},
        Which[
            st === "Playing",
                pos = Min[send, speed QuantityMagnitude[stream["Position"]]];
                If[send < dat["Duration"] - 10.^-6 && send - pos < 0.15 speed, spkPlay[h, o]],
            st === "Paused",
                playing = False,
            ! spkCompleteQ[dat],
                If[spkStreamQ[stream], pos = Max[pos, send]];
                If[dat["Duration"] > pos + 0.05, spkPlay[h, o]],
            TrueQ[loop],
                pos = 0.; spkPlay[h, o],
            True,
                playing = False; pos = 0.];
        spkFollow[h, o]];

    (* One step of a streamed text (spkStreamStep).  The player runs it in an asynchronous Dynamic that
       tracks dat, so each step that changes dat brings the next, in the kernel's main queue, where the
       clock's synchronous ticks still interrupt it; the steps stop with the text. *)
    spkProduce[h : H, o_] := If[! spkCompleteQ[dat],
        dat = spkPrepare[spkStreamStep[dat, o["SpeechOptions"]], o["Look"]];
        If[KeyExistsQ[dat, "Error"], note = Replace[dat["Error"]["Message"], Except[_String] -> "The speech stopped."]]];

    (* The speech made again with the settings of the panel, streamed when the player streams. *)
    spkRegenerate[h : H, o_] := Module[{new, lines, opts},
        busy = True; note = "Speaking\[Ellipsis]";
        spkStop[h, o]; spkRelease[stream]; stream = None; send = 0.;
        lines = {#Voice, #Text} & /@ dat["Lines"];
        opts = Join[{"Voice" -> svoice, "Temperature" -> stemp, "Normalize" -> snorm,
            RandomSeeding -> Replace[sseed, Except[_Integer] -> Automatic], ProgressReporting -> False}, o["SpeechOptions"]];
        new = If[TrueQ[o["Streaming"]], spkStreamPlan[lines, opts], spkSynthesize[lines, opts]];
        If[FailureQ[new],
            note = Replace[new["Message"], Except[_String] -> "The speech could not be made."],
            dat = spkPrepare[new, o["Look"]]; note = ""];
        pos = 0.; cur = 0; busy = False;
        If[TrueQ[o["Streaming"]] && ! FailureQ[new], spkPlay[h, o]]];
]

(* === drawing ============================================================== *)

(* Icons, drawn in a square of side 2 around the origin. *)
spkIcon[name_, c_, size_] := Graphics[spkGlyph[name, c], ImageSize -> size, PlotRange -> {{-1.05, 1.05}, {-1.05, 1.05}},
    ImagePadding -> 0, PlotRangePadding -> None, Background -> None, BaselinePosition -> Scaled[0.2]]

spkGlyph["Play", c_] := {c, Disk[{0, 0}, 1], White, Polygon[{{-0.28, -0.46}, {-0.28, 0.46}, {0.5, 0}}]}
spkGlyph["Pause", c_] := {c, Disk[{0, 0}, 1], White, Rectangle[{-0.36, -0.42}, {-0.1, 0.42}], Rectangle[{0.1, -0.42}, {0.36, 0.42}]}
spkGlyph["Back", c_] := {c, Polygon[{{0.05, -0.6}, {0.05, 0.6}, {-0.8, 0}}], Polygon[{{0.85, -0.6}, {0.85, 0.6}, {0., 0}}]}
spkGlyph["Forward", c_] := {c, Polygon[{{-0.05, -0.6}, {-0.05, 0.6}, {0.8, 0}}], Polygon[{{-0.85, -0.6}, {-0.85, 0.6}, {0., 0}}]}
spkGlyph["Previous", c_] := {c, Rectangle[{-0.82, -0.6}, {-0.6, 0.6}], Polygon[{{0.75, -0.6}, {0.75, 0.6}, {-0.5, 0}}]}
spkGlyph["Next", c_] := {c, Rectangle[{0.6, -0.6}, {0.82, 0.6}], Polygon[{{-0.75, -0.6}, {-0.75, 0.6}, {0.5, 0}}]}
spkGlyph["Restart", c_] := {c, AbsoluteThickness[2], CapForm["Round"], Circle[{0, 0}, 0.62, {0.9, 2 Pi - 0.35}],
    Polygon[{{0.38, 0.86}, {0.72, 0.3}, {0.06, 0.32}}]}
spkGlyph["Loop", c_] := {c, AbsoluteThickness[1.8], CapForm["Round"], JoinForm["Round"],
    Line[{{-0.78, 0.05}, {-0.78, 0.5}, {0.55, 0.5}}], Polygon[{{0.5, 0.82}, {0.92, 0.5}, {0.5, 0.18}}],
    Line[{{0.78, -0.05}, {0.78, -0.5}, {-0.55, -0.5}}], Polygon[{{-0.5, -0.82}, {-0.92, -0.5}, {-0.5, -0.18}}]}
spkGlyph["Volume", c_] := {c, Polygon[{{-0.85, -0.28}, {-0.45, -0.28}, {0., -0.68}, {0., 0.68}, {-0.45, 0.28}, {-0.85, 0.28}}],
    AbsoluteThickness[1.6], CapForm["Round"], Circle[{0.02, 0}, 0.42, {-0.8, 0.8}], Circle[{0.02, 0}, 0.78, {-0.8, 0.8}]}
spkGlyph["More", c_] := {c, Disk[{-0.62, 0}, 0.17], Disk[{0, 0}, 0.17], Disk[{0.62, 0}, 0.17]}
spkGlyph["Speaker", c_] := {c, Disk[{0, 0.42}, 0.36], Disk[{0, -0.75}, {0.66, 0.5}]}

(* A button of an icon, darker under the pointer, with a tip.  Held: the action stays unevaluated. *)
SetAttributes[spkButton, HoldAll];
spkButton[icon_, c_, size_, action_, tip_] := With[{i = icon, col = c, s = size, t = tip},
    Tooltip[Button[Mouseover[spkIcon[i, col, s], spkIcon[i, spkShade[col], s]], action, Appearance -> None],
        t, TooltipDelay -> 0.4]]

spkLabel[L_, s_] := Style[s, FontSize -> 11, FontColor -> L["Muted"]]

(* A word of the text, styled for where it stands to the spoken one. *)
spkWordBox[word_String, {bg_, dirs_}] := Framed[Style[word, Sequence @@ dirs], FrameStyle -> None, Background -> bg,
    RoundingRadius -> 4, FrameMargins -> {{1, 1}, {0, 1}}, ContentPadding -> False, BaselinePosition -> Baseline]

(* The style of word i when word c is the spoken one. *)
spkWordStyle[i_, c_, dat_, L_] := Which[
    dat["Starts"][[i]] === Infinity, {None, Append[L["Unspoken"][[2]], FontOpacity -> 0.45]},
    i == c, L["Highlight"],
    c > 0 && dat["SentenceOf"][[i]] == dat["SentenceOf"][[c]] && L["Sentence"] =!= {None, {}},
        {L["Sentence"][[1]], Join[L["Sentence"][[2]], If[i < c, L["Spoken"][[2]], L["Unspoken"][[2]]]]},
    i < c, L["Spoken"],
    True, L["Unspoken"]]

spkSpeakerChip[voice_, dat_, L_] := Framed[Style[ToString[voice], FontSize -> 0.72 L["FontSize"], Bold, White],
    Background -> Lookup[dat["SpeakerColors"], voice, L["Accent"]], RoundingRadius -> 7, FrameStyle -> None,
    FrameMargins -> {{6, 6}, {1, 1}}, BaselinePosition -> Baseline]

(* The waveform's shapes over the times x, from the bottoms b to the tops t. *)
spkShapes["Bars" | "Columns", x_, t_, b_] := Line[Transpose[{Transpose[{x, b}], Transpose[{x, t}]}]]
spkShapes["Area", x_, t_, b_] := Polygon[Join[Transpose[{x, t}], Reverse[Transpose[{x, b}]]]]
spkShapes["Line", x_, t_, b_] := Line[{Transpose[{x, t}], Transpose[{x, b}]}]

(* Where the pointer is in a graphic, in its coordinates, or None. *)
spkPointerX[] := Replace[MousePosition["Graphics"], {{x_, _} :> x, _ -> None}]

spkVoiceLabel[voices_, dat_] := StringRiffle[Replace[voices, Automatic -> Replace[Lookup[dat["Settings"], "Voice", Automatic],
    Automatic -> "Default voice"], {1}], ", "]

(* The parts of the player.  Each takes the held state h and the options o; what a Dynamic or an action
   in them uses is put in with With, never a Module's variable, which is gone by the time the front end
   evaluates it. *)
With[{H = $spkStatePattern},

    (* The text with word c spoken: a paragraph per line, a speaker's name before each line of a dialogue,
       each word a button to its start when ClickToSeek is on. *)
    spkTextBoxes[h : H, o_, range_ : All] := Module[{L = o["Look"], words = dat["Words"], c = cur, byLine},
        byLine = GroupBy[If[range === All, Range[Length[words]], range], words[[#, "Line"]] &];
        Style[
            Column[KeyValueMap[
                Function[{li, idx}, Row[Flatten[{
                    If[TrueQ[dat["Dialogue"]] && range === All && dat["Lines"][[li, "Voice"]] =!= Automatic,
                        {spkSpeakerChip[dat["Lines"][[li, "Voice"]], dat, L], " "}, {}],
                    Riffle[
                        Table[With[{t = words[[i, "Start"]], box = spkWordBox[words[[i, "Word"]], spkWordStyle[i, c, dat, L]]},
                            If[L["Click"], EventHandler[MouseAppearance[box, "LinkHand"], {"MouseClicked" :> spkSeek[t, h, o]}], box]],
                            {i, idx}],
                        Table[Style[" ", Background -> If[c > 0 && dat["SentenceOf"][[i]] == dat["SentenceOf"][[c]] &&
                                dat["SentenceOf"][[i + 1]] == dat["SentenceOf"][[c]], L["Sentence"][[1]], None]], {i, Most[idx]}]]}]]],
                byLine], Spacings -> 0.9, Alignment -> If[range === All, Left, Center]],
            Sequence @@ L["BaseStyle"], FontSize -> L["FontSize"], FontColor -> L["Foreground"], LineSpacing -> {1.25, 2}]
    ];

    (* The words of the spoken sentence, large and centered, as captions are. *)
    spkSubtitleBoxes[h : H, o_] := spkTextBoxes[h, o,
        Flatten @ Position[dat["SentenceOf"], If[cur == 0, 1, dat["SentenceOf"][[cur]]]]];

    (* The waveform: its bars in the unplayed color, those before the position in the played one, the span
       of the spoken word shaded, the playhead, and where the pointer is with its time and word. *)
    spkWaveform[h : H, o_] := With[{L = o["Look"], d = Max[dat["Duration"], 0.1], p = dat["Peaks"], style = o["Look"]["WaveStyle"]},
        With[{n = Length[p], xs = (Range[Length[p]] - 0.5) d / Max[1, Length[p]], bw = Max[1.2, 0.55 L["Width"] / Max[1, Length[p]]],
              tb = If[style === "Columns", {-1 + 2 p, ConstantArray[-1., Length[p]]}, {p, -p}]},
            EventHandler[
                Graphics[{
                    CapForm["Round"], AbsoluteThickness[If[MemberQ[{"Bars", "Columns"}, style], bw, 1.5]],
                    If[TrueQ[L["Markers"]] && Select[dat["Starts"], # < Infinity &] =!= {},
                        {L["Muted"], Opacity[0.45], AbsoluteThickness[1], Line[{{#, -1.22}, {#, -1.1}} & /@ Select[dat["Starts"], # < Infinity &]]}, {}],
                    L["Unplayed"], If[p === {}, {}, spkShapes[style, xs, tb[[1]], tb[[2]]]],
                    Dynamic[With[{k = Total[UnitStep[pos - xs]]},
                        If[k > 0, {L["Played"], spkShapes[style, Take[xs, k], Take[tb[[1]], k], Take[tb[[2]], k]]}, {}]]],
                    Dynamic[If[cur > 0,
                        {L["Accent"], Opacity[0.16], Rectangle[{dat["Words"][[cur, "Start"]], -1.12},
                            {Max[dat["Words"][[cur, "End"]], dat["Words"][[cur, "Start"]] + 0.05], 1.08}]},
                        {}]],
                    Dynamic[If[pos > 0 || playing, {L["Accent"], AbsoluteThickness[1.6], Line[{{pos, -1.22}, {pos, 1.12}}]}, {}]],
                    Dynamic[If[NumericQ[hover],
                        {L["Muted"], AbsoluteThickness[1], AbsoluteDashing[{2, 2}], Line[{{hover, -1.22}, {hover, 1.12}}],
                         Inset[Framed[Style[spkClock[hover] <> With[{k = spkWordAt[dat, hover]}, If[k > 0, "  " <> dat["Words"][[k, "Word"]], ""]],
                                 FontSize -> 10, FontColor -> L["Foreground"]],
                             Background -> L["Background"], FrameStyle -> L["Frame"], RoundingRadius -> 4, FrameMargins -> {{4, 4}, {1, 1}}],
                             {hover, 1.12}, If[hover > d / 2, {Right, Top}, {Left, Top}]]},
                        {}]]
                    },
                    PlotRange -> {{0, d}, {-1.25, 1.15}}, AspectRatio -> Full, ImageSize -> {L["Width"], L["WaveHeight"]},
                    ImagePadding -> {{bw / 2 + 1, bw / 2 + 1}, {1, 1}}, PlotRangePadding -> None, Background -> None,
                    PlotRangeClipping -> True],
                {"MouseDown" :> spkSeek[spkPointerX[], h, o], "MouseDragged" :> spkSeek[spkPointerX[], h, o],
                 "MouseMoved" :> (hover = spkPointerX[]), "MouseExited" :> (hover = None)},
                PassEventsDown -> True]]
    ];

    (* A thin bar of the time played, with a knob, to seek in. *)
    spkProgressBar[h : H, o_] := With[{L = o["Look"], d = Max[dat["Duration"], 0.1]},
        EventHandler[
            Graphics[{CapForm["Round"], AbsoluteThickness[5], L["Track"], Line[{{0, 0}, {d, 0}}],
                Dynamic[{L["Accent"], Line[{{0, 0}, {Max[pos, 10.^-6], 0}}], AbsolutePointSize[11], Point[{pos, 0}]}]},
                PlotRange -> {{0, d}, {-1, 1}}, AspectRatio -> Full, ImageSize -> {L["Width"], 16}, ImagePadding -> {{7, 7}, {1, 1}},
                PlotRangePadding -> None, Background -> None],
            {"MouseDown" :> spkSeek[spkPointerX[], h, o], "MouseDragged" :> spkSeek[spkPointerX[], h, o]},
            PassEventsDown -> True]
    ];

    spkHeader[h : H, o_] := With[{L = o["Look"], voices = DeleteDuplicates[dat["Lines"][[All, "Voice"]]]},
        Pane[Grid[{{
            Row[{spkIcon["Speaker", L["Accent"], 14], Spacer[6],
                Style[Replace[L["Title"], Automatic | None -> spkVoiceLabel[voices, dat]], FontSize -> 13, Bold, FontColor -> L["Foreground"]]}],
            Item[Style[spkClock[dat["Duration"]] <> If[spkCompleteQ[dat], "", "  \[CenterDot]  speaking\[Ellipsis]"] <>
                If[dat["Alignment"] === "Estimate", "  \[CenterDot]  estimated word times", ""],
                FontSize -> 11, FontColor -> L["Muted"]], Alignment -> Right]}},
            ItemSize -> {{Fit, Automatic}}, Alignment -> {Left, Center}, Spacings -> 0], ImageSize -> {L["Width"], Automatic}]
    ];

    (* The play and pause button, with the clock that moves the player while it plays and, for a streamed
       text, the producer of its speech: both run only while the button is on screen, so every look shows
       the button.  The producer's first value is hidden in a pane of one point. *)
    spkPlayButton[h : H, o_, size_] := With[{a = o["Look"]["Accent"]},
        Row[{
            Tooltip[Button[Dynamic[If[playing, spkIcon["Pause", a, size], spkIcon["Play", a, size]]],
                spkToggle[h, o], Appearance -> None], "Play or pause", TooltipDelay -> 0.4],
            Dynamic[If[playing, Refresh[spkTick[h, o]; Spacer[0], UpdateInterval -> 0.04, TrackedSymbols :> {}], Spacer[0]],
                TrackedSymbols :> {playing}],
            If[TrueQ[o["Streaming"]],
                Pane[Dynamic[spkProduce[h, o]; Spacer[0], SynchronousUpdating -> False, TrackedSymbols :> {dat}],
                    ImageSize -> {1, 1}, ImageSizeAction -> "Clip"],
                Nothing]}]];

    (* The controls of one row: transport on the left, the rest on the right. *)
    spkControls[h : H, o_] := With[{L = o["Look"], e = o["Look"]["Elements"], m = o["Look"]["Muted"], a = o["Look"]["Accent"],
            skip = o["SkipInterval"]},
        Pane[Grid[{{
            Row[Flatten[{
                If[MemberQ[e, "Skip"], {spkButton["Previous", m, 15, spkSentence[-1, h, o], "Previous sentence"],
                    spkButton["Back", m, 15, spkSkip[-skip, h, o], "Back " <> ToString[skip] <> " seconds"]}, {}],
                If[MemberQ[e, "Transport"], spkPlayButton[h, o, 36], {}],
                If[MemberQ[e, "Skip"], {spkButton["Forward", m, 15, spkSkip[skip, h, o], "Forward " <> ToString[skip] <> " seconds"],
                    spkButton["Next", m, 15, spkSentence[1, h, o], "Next sentence"]}, {}],
                If[MemberQ[e, "Transport"], spkButton["Restart", m, 15, spkStop[h, o], "Back to the start"], {}],
                If[MemberQ[e, "Time"],
                    Dynamic[Style[spkClock[pos] <> " / " <> spkClock[dat["Duration"]], FontSize -> 11, FontColor -> m,
                        FontFamily -> "Menlo"]], {}],
                Dynamic[If[busy, Style[note, FontSize -> 11, FontColor -> m], Spacer[0]]]}], Spacer[9]],
            Item[Row[Flatten[{
                If[MemberQ[e, "Speed"], Tooltip[ActionMenu[
                    Framed[Dynamic[Style[spkSpeedLabel[speed], FontSize -> 11, FontColor -> L["Foreground"]]],
                        FrameStyle -> L["Frame"], RoundingRadius -> 5, FrameMargins -> {{6, 6}, {1, 1}}, Background -> L["Background"]],
                    Table[With[{s = s}, spkSpeedLabel[s] :> spkSetSpeed[s, h, o]], {s, Union[$spkSpeeds, {N[speed]}]}],
                    Appearance -> None], "Speed", TooltipDelay -> 0.4], {}],
                If[MemberQ[e, "Volume"], Row[{spkIcon["Volume", m, 14], Spacer[3],
                    Slider[Dynamic[volume, spkSetVolume[#, h, o] &], {0, 1}, ImageSize -> {64, 16}]}], {}],
                If[MemberQ[e, "Loop"], Tooltip[Button[Dynamic[spkIcon["Loop", If[TrueQ[loop], a, m], 15]],
                    spkSetLoop[! TrueQ[loop], h, o], Appearance -> None], "Repeat", TooltipDelay -> 0.4], {}],
                If[MemberQ[e, "Follow"], Row[{Checkbox[Dynamic[follow]], Style[" Follow", FontSize -> 11, FontColor -> m]}], {}],
                If[MemberQ[e, "Export"], ActionMenu[spkIcon["More", m, 16], {
                    "Copy the audio" :> CopyToClipboard[dat["Audio"]],
                    "Save the audio\[Ellipsis]" :> With[{file = SystemDialogInput["FileSave", "speech.wav"]},
                        If[StringQ[file], Export[file, dat["Audio"]]]],
                    "Copy the word timings" :> CopyToClipboard[Dataset[KeyTake[#, {"Word", "Start", "End"}] & /@ dat["Words"]]],
                    "Copy the text" :> CopyToClipboard[StringRiffle[dat["Lines"][[All, "Text"]], "\n\n"]]},
                    Appearance -> None], {}]}], Spacer[12]], Alignment -> Right]}},
            ItemSize -> {{Fit, Automatic}}, Alignment -> {Left, Center}, Spacings -> {1, 0}], ImageSize -> {L["Width"], Automatic}]
    ];

    (* The panel of the speech's settings, to make it again in another voice or way. *)
    spkSettings[h : H, o_] := With[{L = o["Look"]},
        OpenerView[{spkLabel[L, "Voice and synthesis"],
            Grid[{
                {spkLabel[L, "Voice"], ActionMenu[
                    Framed[Dynamic[Style[Replace[svoice, Automatic -> "Default"], FontSize -> 11, FontColor -> L["Foreground"]]],
                        FrameStyle -> L["Frame"], RoundingRadius -> 5, FrameMargins -> {{6, 6}, {1, 1}}, Background -> L["Background"],
                        ImageSize -> {170, Automatic}],
                    Prepend[(With[{n = #Name}, n :> (svoice = n)] &) /@ Quiet[WolframInstitute`THVMLink`Examples`TVoiceStyleData[]],
                        "Default" :> (svoice = Automatic)],
                    Appearance -> None]},
                {spkLabel[L, "Temperature"], Row[{Slider[Dynamic[stemp], {0, 1, 0.05}, ImageSize -> {140, 16}], Spacer[6],
                    Dynamic[spkLabel[L, ToString[NumberForm[stemp, {3, 2}]]]]}]},
                {spkLabel[L, "Normalize"], Checkbox[Dynamic[snorm]]},
                {spkLabel[L, "Seed"], Framed[InputField[Dynamic[sseed], Expression, FieldSize -> 6, Appearance -> "Frameless",
                    BaseStyle -> {FontSize -> 11, FontColor -> L["Foreground"]}], FrameStyle -> L["Frame"], RoundingRadius -> 5,
                    FrameMargins -> {{4, 4}, {1, 1}}, Background -> L["Background"]]},
                {"", Row[{Button[Style["Speak again", FontSize -> 11], spkRegenerate[h, o], Method -> "Queued",
                    Enabled -> Dynamic[! busy], ImageSize -> Automatic], Spacer[8], Dynamic[spkLabel[L, note]]}]}},
                Alignment -> {Left, Center}, Spacings -> {1.2, 0.6}]}, False]
    ];

    (* The text, in a pane that scrolls to follow the spoken word when the text is long. *)
    spkTextPane[h : H, o_] := With[{w = o["Look"]["Width"], th = o["TextHeightValue"]},
        If[NumericQ[th],
            Pane[Dynamic[spkTextBoxes[h, o], TrackedSymbols :> {cur, dat}], ImageSize -> {w, th},
                Scrollbars -> {False, Automatic}, AppearanceElements -> None, ScrollPosition -> Dynamic[scroll]],
            Pane[Dynamic[spkTextBoxes[h, o], TrackedSymbols :> {cur, dat}], ImageSize -> {w, Automatic}]]
    ];
]

(* === the player =========================================================== *)

(* The options of SpeakText as an association (the first value given wins) with the look and what the
   player derives from them for data. *)
spkPlayerOptions[data_, opts_List] := Module[{o, L, d0},
    o = Association[Options[WolframInstitute`THVMLink`Examples`SpeakText],
        Reverse[FilterRules[opts, Options[WolframInstitute`THVMLink`Examples`SpeakText]]]];
    L = spkLook[o];
    d0 = spkPrepare[data, L];
    {Join[o, <|"Look" -> L,
        "TextHeightValue" -> Replace[o["TextHeight"], Automatic :> If[Last[Append[d0["WordY"], 0.]] > 260, 260, Automatic]],
        "SpeechOptions" -> FilterRules[opts, {Method, "Voice", "Temperature", "Normalize", RandomSeeding, "ModelDirectory",
            "LinePause", "WordAlignment"}]|>], d0}
]

(* The player's face for the held state h: the elements of its look in a frame. *)
With[{H = $spkStatePattern},
    spkLayout[h : H, o_, set_] := With[{L = o["Look"], e = o["Look"]["Elements"]},
        If[L["LightDark"] === Automatic, Identity, Style[#, LightDark -> L["LightDark"]] &] @ Framed[
            If[L["Preset"] === "Minimal",
                Grid[{{spkPlayButton[h, o, 26], spkTextPane[h, o]}}, Alignment -> {Left, Top}, Spacings -> {1, 0}],
                Column[Flatten[{
                    If[MemberQ[e, "Header"], Dynamic[spkHeader[h, o], TrackedSymbols :> {dat}], {}],
                    If[MemberQ[e, "Text"], spkTextPane[h, o], {}],
                    If[MemberQ[e, "Subtitles"], Pane[Dynamic[spkSubtitleBoxes[h, o], TrackedSymbols :> {cur, dat}],
                        ImageSize -> {L["Width"], 3.4 L["FontSize"]}, Alignment -> {Center, Center}], {}],
                    If[MemberQ[e, "Waveform"], Dynamic[spkWaveform[h, o], TrackedSymbols :> {dat}], {}],
                    If[MemberQ[e, "ProgressBar"], Dynamic[spkProgressBar[h, o], TrackedSymbols :> {dat}], {}],
                    If[ContainsAny[e, {"Transport", "Skip", "Time", "Speed", "Volume", "Loop", "Follow", "Export"}], spkControls[h, o], {}],
                    If[MemberQ[e, "Settings"] && set =!= <||>, spkSettings[h, o], {}]}],
                    Spacings -> 0.9, Alignment -> Left]],
            Background -> L["Background"], FrameStyle -> L["Frame"], RoundingRadius -> L["Radius"],
            FrameMargins -> L["Margins"], BaseStyle -> {FontFamily -> L["FontFamily"]}]
    ];
]

(* SpeakText's player for its data and the options opts. *)
spkPlayer[data_, opts_List] := Module[{o, d0},
    {o, d0} = spkPlayerOptions[data, opts];
    With[{H = Hold[dat, stream, sspeed, send, playing, pos, cur, speed, volume, loop, follow, scroll, hover, busy, note,
            svoice, stemp, snorm, sseed], d0 = d0, o = o, set = Lookup[data, "Settings", <||>],
            autoplay = TrueQ[Replace[o["AutoPlay"], Automatic :> (TrueQ[o["Streaming"]] && ! spkCompleteQ[d0])]]},
        Deploy @ DynamicModule[
            {dat = d0, stream = None, sspeed = None, send = 0., playing = False, pos = 0., cur = 0, speed = N[o["Speed"]],
             volume = N[o[SoundVolume]], loop = TrueQ[o[Looping]], follow = TrueQ[o["FollowText"]], scroll = {0, 0},
             hover = None, busy = False, note = "", svoice = Lookup[set, "Voice", Automatic],
             stemp = Lookup[set, "Temperature", 0.3], snorm = Lookup[set, "Normalize", True], sseed = Automatic},
            spkLayout[H, o, set],
            Initialization :> If[autoplay, spkPlay[H, o]],
            Deinitialization :> spkRelease[stream],
            UnsavedVariables :> {stream, sspeed, send, playing, hover, busy}
        ]
    ]
]

End[];

EndPackage[];
