---
Template: Symbol
Name: SpeakText
Context: WolframInstitute`THVMLink`Examples`
Paclet: WolframInstitute/THVMLink
URI: WolframInstitute/THVMLink/ref/SpeakText
Keywords: [text-to-speech, read along, word highlighting, audio player, waveform, speech synthesis, forced alignment]
SeeAlso: [TSpeechSynthesize, TSpeak, TVoiceStyleData, PhononSynthesize, WhisperRecognize, SpeechSynthesize, Audio]
RelatedGuides: [THVMLink]
---

## Usage

<code>[SpeakText]()["*text*"]</code> gives a player that reads *text* aloud with a thvm voice and highlights each word as it is spoken.

<code>[SpeakText]()["*text*", "*voice*"]</code> reads *text* in the voice named *voice*.

<code>[SpeakText]()[{*voice*<sub>1</sub> -> "*text*<sub>1</sub>", *voice*<sub>2</sub> -> "*text*<sub>2</sub>", ...}]</code> reads a dialogue, each line in its own voice.

<code>[SpeakText]()[*audio*, "*text*"]</code> plays the [Audio]() object *audio* with *text* as its transcript.

<code>[SpeakText]()[..., "*prop*"]</code> gives the property *prop* instead of the player.

<!-- #| annotation: 26.12.02: the speech is made by the synthesizer of the Method option (Phonon 31M) chunk by chunk, so where each chunk starts is known exactly; the words within the chunks are placed by Whisper's forced alignment (WhisperAlign.wl, OpenAI whisper's word timestamps: cross attention of the alignment heads, dynamic time warping) over windows of whole chunks of at most 28 seconds, then trimmed to the sound.  The spoken words (money written out, symbols named) are matched to the written ones by SequenceAlignment.  The player is a DynamicModule around an AudioStream; while it plays, a Refresh reads the stream's position 25 times a second.  Checked on Wolfram 16.0 (kernel and front end): Phonon's 17.9 s reading of a paragraph and its word times in 9.3 s, 4.1 s when the models are loaded; the playback functions against a real stream at volume 0; every Appearance drawn by the front end.  Streamed (an asynchronous Dynamic speaks one chunk a step while the player plays): 32 s of the Gettysburg Address in 4 chunks, the first audio after 5.8 s from a cold kernel (3.6 s of it loading Phonon), all of it after 14 s, playback never catching up, and the same audio as the text spoken whole for the same seed.  The player needs a notebook front end. -->

## Details & Options

- The player shows the text with the spoken word highlighted, a play and pause button and, depending on the Appearance, a waveform, a progress bar, the time, the speed, the volume and the other controls below.
- Click a word of the text, or a point of the waveform or the progress bar, to play from there. Drag on the waveform to scrub. Under the pointer, the waveform shows the time and the word there.
- A string is read paragraph by paragraph, a paragraph ending at a blank line. A list of strings is read as paragraphs. In a list of rules *voice* -> "*text*", each line is read in its voice and the player shows the speaker's name before it; a plain string in the list is read in the default voice.
- The speech is made once, when [SpeakText]() is evaluated; the player then plays it without the kernel doing more than reading the position. The first call in a session loads the speech model and the alignment model, fetching their files when they are missing.
- With `"Streaming" -> True`, the player shows at once, before any of the text is spoken, and starts to play: the text is spoken a chunk of sentences at a time while it plays, each chunk's words first placed by an estimate and then by Whisper. When playback reaches the end of what is spoken so far, it waits for the next chunk. The words not yet spoken show faint in the text and are not on the waveform, and the header says the speech is still being made. The speech is made while the player is on screen and the kernel is free; it pauses while another evaluation runs.
- The words are placed in time by the base Whisper model, which recognizes the speech with the text given and places each token where its attention says it is heard. `"WordAlignment" -> "Estimate"` places them instead in proportion to their syllables over the span that has sound, with no model.
- [SpeakText]() takes these properties:

| | |
| --- | --- |
| `"Player"` | the player (the default) |
| `"Audio"` | the speech as an [Audio]() object |
| `"WordTimings"` | each written word with its start and end, in seconds |
| `"Data"` | the speech, the words with their lines and sentences, the lines and the settings |

- [SpeakText]() takes these options for the speech:

| | | |
| --- | --- | --- |
| [Method]() | `"Phonon"` | the synthesizer |
| `"Voice"` | [Automatic]() | the voice, a name of [TVoiceStyleData]() |
| `"Temperature"` | 0.3 | how much the delivery varies; 0 gives the same speech every time |
| `"Normalize"` | [True]() | whether money, times and symbols are read as words |
| [RandomSeeding]() | [Automatic]() | a seed that makes the speech repeatable |
| `"LinePause"` | 0.4 | the seconds of silence between paragraphs and between the lines of a dialogue |
| `"WordAlignment"` | [Automatic]() | `"Whisper"`, `{"Whisper", "Model" -> *name*}` or `"Estimate"` |
| `"ModelDirectory"` | [Automatic]() | where the speech model's files are |
| `"Streaming"` | [False]() | whether the player plays the speech while it is made, chunk by chunk |
| [ProgressReporting]() | [Automatic]() | whether the speech and the alignment show their progress |

- These options set the playback:

| | | |
| --- | --- | --- |
| [SoundVolume]() | 1 | the volume, from 0 to 1 |
| `"Speed"` | 1 | the speed, from 0.5 to 2; the pitch stays the same |
| [Looping]() | [False]() | whether the speech starts again at its end |
| `"AutoPlay"` | [Automatic]() | whether it plays as soon as the player shows; [Automatic]() plays a streamed text |
| [AudioOutputDevice]() | [Automatic]() | the device it plays on |
| `"SkipInterval"` | 5 | the seconds the back and forward buttons skip |

- These options set the look:

| | | |
| --- | --- | --- |
| [Appearance]() | [Automatic]() | `"Minimal"`, `"Basic"`, `"Full"`, `"Player"`, `"Reader"`, `"Subtitles"` or a list of elements |
| [ImageSize]() | [Automatic]() | the width |
| [BaseStyle]() | `{}` | the style of the text, such as [FontSize]() and [FontFamily]() |
| `"Theme"` | [Automatic]() | `"Light"` or `"Dark"`; [Automatic]() follows the notebook's light or dark mode, or the [Background]() when one is given |
| [Background]() | [Automatic]() | the background of the player |
| `"AccentColor"` | [Automatic]() | the color of the buttons, the highlight and the played part |
| `"HighlightStyle"` | [Automatic]() | the style of the spoken word; a color is its background |
| `"SentenceStyle"` | [Automatic]() | the style of the spoken sentence; a color is its background |
| `"SpokenStyle"` | [Automatic]() | the style of the words already spoken; a color is their font color |
| `"UnspokenStyle"` | [Automatic]() | the style of the words still to come; a color is their font color |
| `"WaveformStyle"` | `"Bars"` | `"Bars"`, `"Columns"`, `"Area"` or `"Line"` |
| `"WaveformColors"` | [Automatic]() | a color, or `{*played*, *unplayed*}` |
| `"WaveformHeight"` | [Automatic]() | the height of the waveform |
| `"WordMarkers"` | [Automatic]() | whether the waveform marks where each word starts |
| `"ClickToSeek"` | [True]() | whether a click on a word plays from it |
| `"FollowText"` | [True]() | whether a long text scrolls to the spoken word |
| `"TextHeight"` | [Automatic]() | the height of the text, which scrolls beyond it |
| `"Title"` | [Automatic]() | the title of the header; [Automatic]() names the voices |
| `"SpeakerColors"` | [Automatic]() | the colors of the speakers of a dialogue |
| [FrameStyle](), [RoundingRadius](), [FrameMargins]() | [Automatic]() | the frame of the player |

- The elements of an [Appearance]() list are `"Header"`, `"Text"`, `"Subtitles"`, `"Waveform"`, `"ProgressBar"`, `"Transport"`, `"Skip"`, `"Time"`, `"Speed"`, `"Volume"`, `"Loop"`, `"Follow"`, `"Export"` and `"Settings"`. `"Transport"`, the play and pause button, is always shown. `"Settings"` is a panel to speak the text again in another voice, temperature or seed; `"Export"` is a menu to copy or save the audio and copy the word timings or the text.

## Basic Examples

Read a sentence aloud, with each word highlighted as it is spoken:

```wl
#| eval: false
SpeakText["The old lighthouse keeper climbed the spiral stairs at dusk."]
```

<!-- => a player with the sentence, a waveform, a play button and the time; playing it highlights each word as it is heard -->

Read it in another voice:

```wl
#| eval: false
SpeakText["The old lighthouse keeper climbed the spiral stairs at dusk.", "Harper"]
```

<!-- => the player of the same sentence, spoken by Harper -->

## Scope

### Dialogues

Read a dialogue, each line in its voice:

```wl
#| eval: false
SpeakText[{"Harper" -> "Good evening, and welcome to the archive.",
  "Trevor" -> "Thank you. Where do we begin?",
  "Harper" -> "With the oldest letters, of course."}]
```

<!-- => a player with a colored name chip before each line; the lines are read one after another -->

### Properties

The words with their times, in seconds:

```wl
#| eval: false
SpeakText["The old lighthouse keeper climbed the stairs.", "WordTimings"]
```

<!-- => {<|"Word" -> "The", "Start" -> 0.13, "End" -> 0.24|>, <|"Word" -> "old", "Start" -> 0.24, "End" -> 0.5|>, ...} -->

The speech alone:

```wl
#| eval: false
SpeakText["The old lighthouse keeper climbed the stairs.", "Audio"]
```

<!-- => an Audio object of 24 kHz -->

### Recordings

Play a recording with its transcript, the words placed in it by Whisper:

```wl
#| eval: false
SpeakText[Import["speech.wav"], "The words that are spoken in the recording."]
```

<!-- => the player of the recording, highlighting the words of the transcript -->

## Options

### Appearance

A play button beside the text:

```wl
#| eval: false
SpeakText["A short note.", Appearance -> "Minimal"]
```

<!-- => the text with a small play button before it -->

Every control, with the panel to speak again:

```wl
#| eval: false
SpeakText["A longer passage to listen to.", Appearance -> "Full"]
```

<!-- => header, text, waveform, transport, time, speed, volume, repeat, follow, the export menu and the settings panel -->

Large text that turns from gray to black as it is read:

```wl
#| eval: false
SpeakText["A passage to follow while it is read.", Appearance -> "Reader"]
```

<!-- => the text large, the spoken words dark and the coming ones gray, with a progress bar -->

The spoken sentence alone, as captions are:

```wl
#| eval: false
SpeakText["The first sentence. The second sentence.", Appearance -> "Subtitles"]
```

<!-- => the current sentence large and centered, its spoken word in the accent color -->

Choose the elements:

```wl
#| eval: false
SpeakText["Choose what the player shows.", Appearance -> {"Text", "ProgressBar", "Transport", "Speed"}]
```

<!-- => the text, a progress bar, the play button and the speed menu -->

### Styles

The player follows the notebook's light or dark mode. Keep it dark in either:

```wl
#| eval: false
SpeakText["Read in the dark.", "Theme" -> "Dark", "WaveformStyle" -> "Area"]
```

<!-- => the player on a dark background with a filled waveform -->

A yellow highlight, the spoken sentence shaded and the coming words gray:

```wl
#| eval: false
SpeakText["Highlight it your way. Sentence by sentence.", "HighlightStyle" -> {Background -> Yellow, Bold},
  "SentenceStyle" -> LightYellow, "UnspokenStyle" -> Gray, BaseStyle -> {FontFamily -> "Georgia", FontSize -> 18}]
```

<!-- => the spoken word bold on yellow, its sentence on light yellow, the words to come gray, in Georgia -->

### Speech

The same speech every time:

```wl
#| eval: false
SpeakText["Exactly the same, every time.", "Temperature" -> 0]
```

<!-- => a player whose speech does not change from one evaluation to the next -->

Word times estimated from the sound, with no alignment model:

```wl
#| eval: false
SpeakText["Placed by an estimate.", "WordAlignment" -> "Estimate"]
```

<!-- => the player, its header saying that the word times are estimated -->

Start reading a longer text before all of it is spoken:

```wl
#| eval: false
SpeakText[ExampleData[{"Text", "GettysburgAddress"}], "Streaming" -> True]
```

<!-- => a player that starts to read once its first sentences are spoken, its waveform growing as each chunk is spoken -->

## Possible Issues

The player needs a notebook front end: in a kernel without one, ask for a property instead.

```wl
#| eval: false
SpeakText["No front end here.", "WordTimings"]
```

<!-- => the words with their times -->

An unknown property issues a message:

```wl
#| eval: false
SpeakText[Import["speech.wav"], "Some words.", "Duration"]
```

<!-- => the message SpeakText::prop is issued and the result is a Failure -->

The player draws its whole text again at each word, which takes the kernel about 0.2 seconds for a text of 3000 words. Read a book some pages at a time:

```wl
#| eval: false
SpeakText[StringRiffle[TextSentences[ExampleData[{"Text", "AliceInWonderland"}]][[;; 40]], " "], "Streaming" -> True]
```

<!-- => a streamed player of the book's first 40 sentences -->
