(* WhisperAlign.wl -- where each word of a known transcript is spoken in audio, by Whisper: OpenAI
   whisper's word timestamps (timing.py: find_alignment, median_filter, dtw_cpu, and the duration limits
   of add_word_timestamps).

   The encoder reads the audio as for recognition.  The decoder is then fed the transcript's own tokens one
   by one after the start tokens, and each step gives back the cross-attention queries of every layer
   (whAlignStep); the host multiplies those of the model's alignment heads by the cross keys.  The softmax
   of those scores over the audio's frames, normalised per frame across the tokens, median-filtered along
   time and averaged over the heads, scores each token against each frame; dynamic time warping finds the
   cheapest monotonic path through it, and the frame where each token's row starts is its time, at 50
   frames a second.  Row i is the step fed token i, which predicts token i + 1, so a word starts where the
   row of the token before its first starts, as in OpenAI's.

   The alignment heads of each model are those of its generation_config.json on HuggingFace, at the
   revision of its weights.  The transcript is split by GPT-2's pre-tokenizer and each piece by the model's
   byte-level BPE (its merges.txt, fetched on first use), as OpenAI's tiktoken encodings do; the BPE is that
   of DeepSeekV2/Tokenizer.wl. *)

BeginPackage["WolframInstitute`THVMLink`Examples`", {"WolframInstitute`THVMLink`"}];

Begin["`Private`"];

(* === tokenizing the transcript ========================================= *)

(* merges.txt, one for the English-only models and one for the multilingual ones, like vocab.json. *)
$whMergesFiles = <|
    True -> <|"Bytes" -> 456318, "SHA256" -> "1ce1664773c50f3e0cc8842619a93edc4624525b728b188a9e0be33b7726adc5"|>,
    False -> <|"Bytes" -> 493869, "SHA256" -> "2df2990a395e35e8dfbc7511e08c12d56018d8d04691e0133e5d63b21e154dc6"|>
|>;

whMergesSource[name_String] := <|"Repository" -> "openai/whisper-" <> name, "Revision" -> $whModels[name]["Revision"],
    "Files" -> <|"merges.txt" -> $whMergesFiles[StringEndsQ[name, ".en"]]|>|>

(* GPT-2's pre-tokenizer, which OpenAI's whisper encodings keep. *)
$whPreTokens = RegularExpression["'s|'t|'re|'ve|'m|'ll|'d| ?\\p{L}+| ?\\p{N}+| ?[^\\s\\p{L}\\p{N}]+|\\s+(?!\\S)|\\s+"];

(* The tokenizer of a model directory: token -> id (0-based) and "a b" -> the rank of that merge, in the
   order of merges.txt after its version line. *)
whTokenizer[dir_String] := whTokenizer[dir] = Module[{lines},
    lines = StringSplit[Import[FileNameJoin[{dir, "merges.txt"}], "Text", CharacterEncoding -> "UTF8"], "\n"];
    If[lines =!= {} && StringStartsQ[First[lines], "#version"], lines = Rest[lines]];
    lines = Select[lines, # =!= "" &];
    <|"Ids" -> Import[FileNameJoin[{dir, "vocab.json"}], "RawJSON"], "Ranks" -> AssociationThread[lines -> Range[0, Length[lines] - 1]]|>]

(* The token ids of text: each pre-token's UTF-8 bytes as the byte-level characters, merged by rank. *)
whTokenize[tok_, text_String] := Flatten[
    Lookup[tok["Ids"], dsvBpeWord[Lookup[First[dsvByteMaps[]], ToCharacterCode[#, "UTF-8"]], tok["Ranks"]]] & /@
        StringCases[text, $whPreTokens]]

(* === the alignment heads =============================================== *)

(* {layer, head}, 0-based, of each model: "alignment_heads" of its generation_config.json. *)
$whAlignmentHeads = <|
    "tiny" -> {{2, 2}, {3, 0}, {3, 2}, {3, 3}, {3, 4}, {3, 5}},
    "tiny.en" -> {{1, 0}, {2, 0}, {2, 5}, {3, 0}, {3, 1}, {3, 2}, {3, 3}, {3, 4}},
    "base" -> {{3, 1}, {4, 2}, {4, 3}, {4, 7}, {5, 1}, {5, 2}, {5, 4}, {5, 6}},
    "base.en" -> {{3, 3}, {4, 7}, {5, 1}, {5, 5}, {5, 7}},
    "small" -> {{5, 3}, {5, 9}, {8, 0}, {8, 4}, {8, 7}, {8, 8}, {9, 0}, {9, 7}, {9, 9}, {10, 5}},
    "small.en" -> {{6, 6}, {7, 0}, {7, 3}, {7, 8}, {8, 2}, {8, 5}, {8, 7}, {9, 0}, {9, 4}, {9, 8}, {9, 10}, {10, 0},
        {10, 1}, {10, 2}, {10, 3}, {10, 6}, {10, 11}, {11, 2}, {11, 4}}
|>;

(* === the steps of an alignment ========================================= *)

whSoftmax[v_List] := With[{e = Exp[v - Max[v]]}, e / Total[e]]

(* Each row of m less the mean of its column, over the column's spread (torch.std_mean over the tokens,
   unbiased = False). *)
whStandardize[m_?MatrixQ] := Module[{mean = Mean[m], d, sd},
    d = (# - mean) & /@ m;
    sd = Sqrt[Mean[d^2]] /. 0. -> 1.;
    (# / sd) & /@ d
]

(* The median over a window of `width` along each row, the edges reflected (timing.py median_filter). *)
whMedianFilter[m_?MatrixQ, width_Integer] := With[{pad = Quotient[width, 2]},
    If[Last[Dimensions[m]] <= pad, m, MovingMedian[ArrayPad[#, pad, "Reflected"], width] & /@ m]]

(* The cheapest monotonic path through the cost matrix x {n, m}, from its first cell to its last, by
   steps down, right or diagonal (timing.py dtw_cpu): {row, column} pairs, 0-based.  The rows are filled
   one after the other; within a row each cell takes its cost plus the least of the cells above, above
   left and left.  The path is traced back from the last cell by the same comparisons, ties going as
   OpenAI's do (diagonal only when strictly cheapest, then up, else left). *)
$whFar = 1.*^30;

whDTW[x_?MatrixQ] := Module[{n, m, d, i, j, path = {}, c0, c1, c2},
    {n, m} = Dimensions[x];
    d = ConstantArray[$whFar, {n + 1, m + 1}];
    d[[1, 1]] = 0.;
    Do[
        With[{above = d[[r]], row = x[[r]]},
            d[[r + 1, 2 ;;]] = Rest @ FoldList[#2[[1]] + Min[#2[[2]], #1] &, $whFar,
                Transpose[{row, MapThread[Min, {Most[above], Rest[above]}]}]]],
        {r, n}];
    i = n; j = m;
    While[i > 0 || j > 0,
        AppendTo[path, {i - 1, j - 1}];
        Which[
            i == 0, j--,
            j == 0, i--,
            True,
                c0 = d[[i, j]]; c1 = d[[i, j + 1]]; c2 = d[[i + 1, j]];
                Which[
                    c0 < c1 && c0 < c2, i--; j--,
                    c1 < c0 && c1 < c2, i--,
                    True, j--]]];
    Reverse @ Select[path, Min[#] >= 0 &]
]

(* The token-by-frame scores of one window: weights {heads, tokens, frames} of the steps, through the
   softmax over the frames, the standardizing per frame, the median filter and the mean over the heads. *)
whAlignMatrix[weights_] := Mean[whMedianFilter[whStandardize[Map[whSoftmax, #]], 7] & /@ weights]

(* The time of each row of the score matrix: where the path first reaches it, at 50 frames a second. *)
whRowTimes[matrix_?MatrixQ] := With[{path = whDTW[-matrix]},
    Pick[path[[All, 2]], Prepend[Unitize[Differences[path[[All, 1]]]], 1], 1] / 50.]

(* Word durations held to twice their median, the median at most 0.7 seconds, where a word runs into a
   pause: a word that ends a sentence ends no later, and the first word or one after a sentence's end
   starts no earlier (timing.py add_word_timestamps). *)
whSentenceEndQ[word_String] := StringMatchQ[word,
    RegularExpression[".*[.!?\[Ellipsis]][\"'\[CloseCurlyDoubleQuote]\[CloseCurlyQuote])\\]]*"]]

whLimitDurations[words_List, spans_List] := Module[{d = spans[[All, 2]] - spans[[All, 1]], longest, out = spans},
    d = Select[d, # > 0 &];
    If[d === {}, Return[spans]];
    longest = 2 Min[0.7, Median[d]];
    Do[
        If[out[[k, 2]] - out[[k, 1]] > longest,
            Which[
                whSentenceEndQ[words[[k]]], out[[k, 2]] = out[[k, 1]] + longest,
                k == 1 || whSentenceEndQ[words[[k - 1]]], out[[k, 1]] = out[[k, 2]] - longest]],
        {k, Length[out]}];
    out
]

(* === aligning ========================================================== *)

(* The {start, end} seconds of each word of words in samples at 16 kHz, at most 30 seconds of them, by a
   loaded model (whLoaded) and its tokenizer.  language is a code, for a multilingual model. *)
whAlignWindow[loaded_, tok_, name_String, samples_List, words_List, language_String] := Module[
    {S = loaded["Session"], M = loaded["Session"]["M"], n = loaded["Session"]["M"]["Context"], sp, start, wordTokens,
     tokens, heads = $whAlignmentHeads[name], layers, h, frames, keys, weights, rows},
    sp = whSpecials[M["Vocabulary"]];
    start = whStartTokens[sp, language];
    wordTokens = whTokenize[tok, " " <> #] & /@ words;
    tokens = Join[start, Flatten[wordTokens], {sp["EndOfText"]}];
    If[Length[tokens] > n, Return[$Failed]];
    layers = Length[M["DecoderLayers"]];
    h = M["Heads"];
    frames = Max[4, Min[1500, Floor[Length[samples] / 320]]];
    whEncode[S, whT[whSegmentSamples[samples, 1]]];
    (* The cross keys {frames, 64} of each alignment head, read once per window. *)
    keys = With[{cross = Association[(# -> whHost[S["Cross"][[# + 1, 1]]][[;; frames]]) & /@ DeleteDuplicates[heads[[All, 1]]]]},
        cross[#1][[All, #2 + 1]] & @@@ heads];
    weights = Transpose[Table[
        With[{q = ArrayReshape[First @ whHost[S["Align"][whT[{whEmbedding[M, tokens[[i]], i - 1]}],
                Sequence @@ whDecodeInputs[n, i - 1]]], {layers, h, 64}]},
            MapThread[0.125 #1 . q[[#2 + 1, #3 + 1]] &, {keys, heads[[All, 1]], heads[[All, 2]]}]],
        {i, Length[tokens]}], {2, 1, 3}];
    rows = whRowTimes[whAlignMatrix[weights][[Length[start] ;; -2]]];
    With[{bounds = Prepend[Accumulate[Length /@ wordTokens], 0]},
        whLimitDurations[words, Transpose[{rows[[Most[bounds] + 1]], rows[[Rest[bounds] + 1]]}]]]
]

(* The {start, end} seconds of each word of words, spoken in samples at 16 kHz (the first 30 seconds of
   them), by the Whisper model `name` of the model directory dir: its files and its merges.txt are fetched
   when missing.  A Failure when a file cannot be had; $Failed when the words take more tokens than the
   decoder's context. *)
whAlignWords[name_String, dir_String, samples_List, {}, _] := {}

whAlignWords[name_String, dir_String, samples_List, words_List, language_String] := Module[{loaded, merges},
    loaded = whLoaded[name, dir];
    If[FailureQ[loaded], Return[loaded]];
    merges = hubFetch[WolframInstitute`THVMLink`Examples`WhisperRecognize, whMergesSource[name], dir];
    If[merges =!= True, Return[merges]];
    whAlignWindow[loaded, whTokenizer[dir], name, Take[samples, UpTo[$whSegment]], words,
        If[StringEndsQ[name, ".en"], "en", language]]
]

End[];

EndPackage[];
