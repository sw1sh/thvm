# SpeakText: reading along with the speech

`SpeakText` gives a player that reads a text aloud with a thvm voice and
highlights each word as it is spoken. It is two pieces: the speech with the
time of every written word
([SpeakText.wl](../../wl/THVMLink/Kernel/NN/Examples/SpeakText/SpeakText.wl)),
and the player
([SpeakTextWidget.wl](../../wl/THVMLink/Kernel/NN/Examples/SpeakText/SpeakTextWidget.wl)).
The word times come from Whisper's forced alignment
([WhisperAlign.wl](../../wl/THVMLink/Kernel/NN/Examples/Whisper/WhisperAlign.wl),
described in [whisper.md](whisper.md)).

## The speech and its word times

1. The text becomes lines: its paragraphs, or the lines of a dialogue, each
   with its voice (`spkLines`).
2. Each line is spoken by the synthesizer's chunked form (`"Chunks"` in the
   registry of `SpeechSynthesize.wl`; `phSynthesizeChunks` for Phonon), which
   gives each chunk the model reads with its samples. Where a chunk starts is
   therefore exact.
3. The chunks of a line are gathered into windows of at most 28 seconds
   (`spkWindows`), and the words of each window are placed by Whisper
   (`whAlignWords`). Whisper gives a pause to the word before it, so each span
   is trimmed to the sound around it, and a word the alignment passed over
   takes the end of the word before it (`spkTrim`).
4. The words as spoken are matched to the words as written by aligning their
   letters and digits (`spkMatch`, `SequenceAlignment`). A run that differs,
   such as `$3.50` read as `3 dollars and 50 cents`, gives its written words
   the span of its spoken ones; a written word that is not spoken, such as a
   dash, gets an empty span.
5. The lines follow one another with a pause between them
   (`"LinePause"`), and every word records its line and its sentence.

Without a model, `"WordAlignment" -> "Estimate"` shares the span of a chunk
that has sound among its words by their syllables, with a pause after
punctuation (`spkEstimate`). A recording given with its transcript
(`SpeakText[audio, text]`) has no chunks: it is aligned 30 seconds at a time,
each window given more words than it holds so that the surplus gathers at its
end, and the words that end in its first 25 seconds are kept (`spkAlignLong`).

## The player

The player is a `DynamicModule` whose variables are its state: the data, the
`AudioStream`, whether it plays, the position, the spoken word, the speed,
the volume and the settings. The functions that change the state take these
variables held, as one `Hold` that every part of the player passes on
(`$spkStatePattern`); anything a `Dynamic` or a button uses is put in with
`With`, because a `Module` variable is gone by the time the front end
evaluates it.

- Playing creates the stream (time-stretched with `AudioTimeStretch` for
  another speed, so the pitch stays), sets its position and plays it. While it
  plays, a `Refresh` inside the play button reads the position 25 times a
  second (`spkTick`); the spoken word is the last whose start was passed
  (`spkWordAt`).
- The text is redrawn only when the spoken word changes, the waveform's
  played part and playhead when the position does.
- Seeking sets the stream's position while it plays or is paused; the next
  play starts from the position otherwise. A change of speed makes the stream
  again at the position it had.
- The stream is not saved with the notebook (`UnsavedVariables`) and is
  removed when the player is (`Deinitialization`).

Its colors are pairs the front end picks between by the notebook's light or
dark mode (`LightDarkSwitched`), so the player follows a notebook that changes
mode. `"Theme"`, or a background of its own, puts the player in one mode with
`Style[..., LightDark -> mode]`, which native controls (checkboxes, sliders,
buttons) follow too. A color computed from another (a lighter highlight, a
darker icon under the pointer) is computed for each mode first.

`spkLayout` draws the player for any held state. The tests and the pictures
of the player use it with a state set by hand, since a script's `Rasterize`
does not evaluate `Dynamic`.

## Checks

[speak_text.wlt](../../wl/THVMLink/Tests/speak_text.wlt): the lines, the
matching of written to spoken words, the estimate, the windows, the dynamic
time warping, the median filter, the duration limits, the data of a
recording and of a dialogue, the player in every Appearance, and, with the
models' files, the tokenizer against Whisper's ids and a sentence Phonon
speaks placed by Whisper.

On an Apple M3 Max (CPU backend, warm): a paragraph of 17.9 s of speech is
spoken and aligned in 4.1 s, a three-line dialogue of 8.6 s in 2.8 s. The
first call loads both models, about 5 s more.
