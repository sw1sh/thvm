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
2. Each line is planned into the chunks the model reads (`"Plan"` in the
   registry of `SpeechSynthesize.wl`; `phPlanChunks` for Phonon), and each
   chunk is spoken on its own (`"Speak"`; `phSpeakChunk`), with the seed
   `{seed, line, chunk}` when `RandomSeeding` gives one (`spkSeeded`). Where a
   chunk starts is therefore exact, and a streamed text is the same speech.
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

## Streaming

With `"Streaming" -> True` the player shows before any speech is made and
the speech grows while it plays.

1. `spkStreamPlan` asks the synthesizer for the chunks of every line without
   speaking them (`"Plan"` in the registry; `phPlanChunks` for Phonon) and
   maps each written word to the spoken words of its line (`spkMatchMap`, the
   same matching as above, kept as indices). Every word starts at
   `Infinity`; the data has no audio and is marked incomplete.
2. `spkStreamStep` does one step: it speaks the next chunk (`"Speak"`;
   `phSpeakChunk`), appends its samples (and the pause after a line), places
   its words by the estimate, and leaves the chunk pending; the next step
   aligns the pending chunk with Whisper and places its words again. A
   written word whose spoken words are not all placed stays at `Infinity`
   (`spkMapSpans`). After the last chunk, the data is complete. The chunks
   are seeded as above, so a streamed text and the same text spoken whole
   have the same audio; their word times can differ, since Whisper places a
   streamed text one chunk at a time.
3. The player runs the steps in an asynchronous `Dynamic` that tracks the
   data (`spkProduce`): each step changes the data, which brings the next. An
   asynchronous `Dynamic` is evaluated in the kernel's main queue, where the
   clock's synchronous ticks still interrupt it, so the highlight keeps moving
   while a chunk is spoken; it runs only while the player is on screen and
   the kernel is free.
4. The stream plays the audio there was when it was made (`send` is how far
   it goes). When more has come and the position is within 0.15 seconds of
   the stream's end, `spkTick` makes a new stream of all of it at the
   position; when the position reaches the end of what is spoken, the player
   waits, playing, and starts again when the next chunk comes.

Unplaced words show faint in the text and have no marks on the waveform; the
header says the speech is still being made. `spkStreamAll` runs the steps to the end,
which the tests use.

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
- The text is drawn whole at each change of the spoken word: the kernel takes
  about 0.04 seconds for 300 words, 0.2 seconds for 3000 and 0.8 seconds for
  10000, so the player suits texts of up to a few thousand words.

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
recording and of a dialogue, the player in every Appearance, a streamed
text step by step with a synthesizer of noise (its plan, its words placed as
the chunks come, the same words as `spkStreamAll`), and, with the models'
files, the tokenizer against Whisper's ids, a sentence Phonon speaks placed by
Whisper, and a text Phonon streams.

On an Apple M3 Max (CPU backend, warm): a paragraph of 17.9 s of speech is
spoken and aligned in 4.1 s, a three-line dialogue of 8.6 s in 2.8 s. The
first call loads both models, about 5 s more.
