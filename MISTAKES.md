# Mistakes log

Short entries: what happened, why, and what prevents it. Rules that came out of
an entry live in `CLAUDE.md`, which is where they get read.

## An object made before the checks that can refuse

**What happened.** `score_song` leaked an object each time it refused the words of a sung part. `SongVoiceTest` printed JUCE's leak message and still passed.

**Root cause.** The reply, a bare `new juce::DynamicObject()`, was made near the top of the function and owned by nothing until its last line. New checks between the two returned early.

**Prevention.** Make the reply after the last check that can return. Read a test's output for "Leaked objects", since the exit code does not show it.

## An example that broke its own rule

**What happened.** The first `/lyrics` command for Peasant showed a pattern of 6 notes with lines of 11 syllables, in the text that says the two must match.

**Root cause.** The pattern and the words were written apart and never run.

**Prevention.** Put the examples of a command or a document through the tool they are for: `valis-song score` refuses this one.

## Timing a repeat by its first audible sample

**What happened.** The tape echo test reported a repeat one sample early when the tempo halved.

**Root cause.** The test timed the first sample above a threshold. At half speed,
[linear interpolation](https://en.wikipedia.org/wiki/Linear_interpolation) put half
the peak at sample 35999 and the full peak at the expected sample 36000.

**Prevention.** Count the individual echoes and check the position of each peak in the impulse response.

## A spectrum of 64 frames, whatever the length

**What happened.** The spectrum in `measure` came from about 64 frames spread over the file. For a stem that plays now and then it described whichever hits the frames fell on: the centroid of one read 2,439 Hz, and is
5,242 Hz over every frame. A dense mix came out nearly right, so nothing looked wrong.

**Root cause.** The sampling saved time and nobody wrote down what it assumed: that a sound is much the same all through. The tests used steady tones.

**Prevention.** Every frame is read. `BalanceTest` measures a sound that is there for a twentieth of the time.

## The wrong rule copied for a knob's range

**What happened.** `tune_circuit` held every knob to 1000, so a cutoff that goes to 18000 could not be tuned. The new test on `subsynth` caught it.

**Root cause.** The rule for an unbounded port exists twice, in `fitParams` (only a bound of 100,000 or more is cut) and in `checkStability` (everything is). The second was copied, with a comment that named the first.

**Prevention.** The test asks for the knob's own range. `checkStability` still has it: see `TODO.md`.

## An octave out, and reported as a loud note

**What happened.** Most notes of the violins leaned towards the octave above: on 72 of 116 the even harmonics were more than 6 dB over the odd ones, and A3 sounded as A4. It was written down as "A3 is 5 LU
louder than its neighbours", with the bow model to blame. The cello did it more mildly, on 40 of 164.

**Root cause.** The bow settings let the string settle into its second mode. `play_keys` had said so for A3, in its pitch column; only the loudness column was read. The bow's own tests use one pressure
and position, which are not the ones the instruments used.

**Prevention.** `BowedInstrumentsTest` weighs odd against even harmonics for each key. `play_keys` now says "wrong note" when a key breaks the pattern of the others. A pitch reading alone is not enough: it still names the right note while the fundamental is 10 dB down, and passed the
old cello.

## A correction that outlived its fault

**What happened.** `violins.ttl` raised its level by 40 dB from the bottom of its range to the top, to make up for a `val:Bow` that faded as it climbed. The bow was mended later. The high notes then ran
into the limiter at -2 LUFS, and the limiter hid how uneven the instrument was.

**Prevention.** Measure an instrument one stage at a time, with the limiter out of reach. When an element is mended, look for the circuits that correct for it.

## The growl under the brass

**What happened.** About half the notes of `val:Brass` from E flat 4 up carried a tone near 58 Hz under the note, and every test passed.

**Root cause.** The lip valve opened until it hit a stop, inside the loop, and the lips' swing then grew and collapsed some tens of times a second. The tests looked for the strongest peak near the
note. The first cure, a rounded valve, was judged on a brightness figure that breath noise dominated; without the breath the eighth harmonic had dropped 35 dB.

**Prevention.** The loop has a rounded valve and the bell is heard through a stopped one outside it. `BrassTest` measures what lies under the note over the range, lips and pressures. Measure
brightness with the noise turned off, harmonic by harmonic.

## An option that was accepted and did nothing

**What happened.** `val:Oversample2x` and `val:Oversample4x` were in the vocabulary and in `docs/skream.md` as done, and ran the bare curve. One was then measured as flat in the treble, written
into the manual as the cure for a dull `val:Tanh`, and nearly made its default, which would have removed its anti-aliasing.

**Root cause.** `parseStrategy` returned "none" for any name it did not know. The measurement looked at one property, the treble, and not at the one the option is for.

**Prevention.** An unknown strategy fails the load, and `ValisEngineTest` requires every strategy to differ from `val:None`. Before recommending an option, measure what it is meant to do.

## The file said one thing and the plugin played another

**What happened.** With the editor or MCP, a circuit whose value was changed in the text and loaded again went on playing the old value wherever a knob was bound to it. An agent
revising an echo saw 0.586 where its file said 0.5 and made up an explanation.

**Root cause.** `rebindParameters` kept the position of every knob whose target was unchanged, so that a new sample rate would not lose what a player had dialled in. It could not
tell that from a changed file. Keeping the position rather than the value also moved the setting when the range changed.

**Prevention.** The rule is `include/valis/KnobReload.h`, with a test: a knob keeps its value unless the text gives it a new one.

## A test that skipped what it was for

**What happened.** `LintTest` reads every shipped example, and dropped without a word any that did not parse or build, or that loaded with a warning. `clarinet.ttl` had warned about
a missing label for as long as it had been there.

**Prevention.** All three count as failures. A loop over files has no quiet `continue` for a file it was meant to check.

## The flute had no bottom octave

**What happened.** `val:Flute` was silent at C2, 38 cents sharp at E2 and right from C4 up. An agent that made an organ pipe of it found the key dead, tried the damping
three times and wrote a shorter range into the comment.

**Root cause.** The DC blocker in its loop had a fixed corner of 38 Hz. Near the corner it advances the phase and takes the gain that keeps the note going. The test for
pitch covered "a bass flute's bottom note to the top of a piccolo's", and the port says 20 Hz.

**Prevention.** The corner follows the note below middle C, and `tests/dsp/FluteTest.cpp` plays 65 to 147 Hz at three rates. Test an element over the range its port declares,
or declare the range that works.

## Bells struck by luck

**What happened.** Neighbouring keys of a bell differed by up to 8 LU, and every remedy that worked on the level or the ring time only moved the holes about.
The circuits strike a modal bank with a few milliseconds of noise.

**Root cause.** The spectrum of a noise burst that short is random, with holes many decibels deep, and the burst is the same on every render. Each key puts its modes at
other frequencies, so each key meets other holes. Tests played one key or a few, an octave apart, where it looked like a slope.

**Prevention.** `val:Mallet` strikes with one smooth push, and `tests/engine/FreeBellTest.cpp` compares keys that are neighbours. `play_keys` with `from` and `to` and no
`step` shows such a fault in one call.

## Save wrote one circuit over another

**What happened.** With `a.ttl` open in the editor, an agent loaded `b.ttl` over MCP. The editor still held `a.ttl` as its file, so Save would have written b's text over
a's, and Reload would have dropped b. Found by reading the code, before it was known to have happened to anyone.

**Root cause.** The file was kept twice, by the editor and by the processor, and MCP's `load_file` told neither: it was a `set_turtle` of the file's text.

**Prevention.** `OpDispatcher::loadFile` sets the file with the circuit, undo and redo bring it back with the version, a refused load leaves both the text and the file as they
were (`tests/ops/CircuitFileTest.cpp`), and the editor follows the processor. No test reaches the editor's part.

## A fixture at 48 kHz hid a fault at every other rate

**What happened.** `val:Partials` agreed with a recording to 0.92 at 48 kHz and to 0.36 at 44.1 kHz. A partial that began inside a slice of 32 samples started at the
beginning of the slice, up to 32 samples early, so its phase was wrong against the others.

**Root cause.** The trace has a point every 4 ms, which is 192 samples at 48 kHz: six whole slices. There, nothing ever begins inside one.

**Prevention.** `tests/shot/SoundTraceTest.cpp` checks the phases at 44.1 kHz too. When a test has a rate or a block size in it, use a second one that does not divide evenly.

## A pointer into a value that was already gone

**What happened.** `build_song` was to pass on the warnings of the score. It read them with `if (const auto* list = JSON::parse(...)["warnings"].getArray())` and
always found none.

**Root cause.** `getArray` returns a pointer into the parsed value, and that value was a temporary destroyed at the end of the condition. It compiled without a warning.

**Prevention.** Name the parsed value first, as the rest of `OpDispatcher.cpp` does. The test of the build's own reply caught it
(`testASlipInTheScoreIsWarnedOfAndStopsNothing`); the test of the function that finds the slips could not have.

It came back the same day in a test, as `for (const auto& p : traceSound(...)[0].call.partials)`: in C++20 a range `for` keeps only the last temporary alive.

The fix then went into the test build alone, and the release build an agent was using still held the fault. It crashed twenty minutes into writing a song, at the first score with
something to warn of. Rebuild `build-release` after every fix, before anything uses it.

## A password that was documented and never read

**What happened.** The manual, the standalone page and the README said `VALIS_MCP_TOKEN` made the MCP server ask for a token. No code read it. The server also
took requests from any web page open in a browser on the same machine, and its tools write files.

**Root cause.** The server could take a token and nothing gave it one. Its safety rested on "loopback only", which keeps out other machines and not
the pages this one shows. It came to light when the server was made to start by itself.

**Prevention.** `startMcp` reads the variable, and `/mcp` refuses an `Origin` or `Host` that is not this machine. `tests/mcp/McpServerPortTest.cpp` tests both sides
of the token and the refusal. The variable itself was checked on the running app only: no test starts the processor.

## Hints past the end of what an agent could read

**What happened.** The `check_song` reply for "Slow Gel" was 8,362 characters. Peasant keeps the first 8,000 of a tool's reply, and the hints came
last. A model on a longer song would have been told to act on hints it never received.

**Root cause.** The reply was only ever measured on a short song, and what matters most was put at the end.

**Prevention.** `brief` puts promises, changes and hints first and is about 4,000 characters for that song. Figures are written with two decimals.
A new tool reply is measured on the longest song there is, and what the caller must act on goes first.

## Clipping that the stem check could not see

**What happened.** The 909 in "Slow Gel" went 4 dB over full scale and four seconds of its stem were flat at the limit.
`check_stems` said it was fine.

**Root cause.** The check asked whether the peak was above 1.0. Stems are written as 24-bit wavs, which cannot hold more than 1.0, so
the answer was always no. The render reply said `clipped`, and nobody read it.

**Prevention.** The check counts time spent flat at full scale. `tests/ops/SongCheckTest.cpp` writes a stem at three times full scale
and reads it back. `circuits/909.ttl` could still go over with a busy pattern; that song has a master gain in its own copy.

The circuit was put right on 27 December 2026, and six others with it (`808`, `cello`, `dx7-bass`, `dx7-bells`, `dx7-brass`, `dx7-epiano`), each by a plain gain at the end so that the
balance inside it is the same. `tests/engine/CircuitHeadroomTest.cpp` walks `circuits/` and plays every one at full velocity.

## A loose downbeat reported as a silent bar

**What happened.** `check_stems` failed a correct flute part: "is silent in bars that have notes: 8". An agent spent several minutes
looking for a fault in the score.

**Root cause.** The part is played loosely (`val:timing`), so the first note of bar 9 started 13 ms before the bar line. The check gave it
to bar 8 and listened until 100 ms after the line, when a flute has hardly begun to sound.

**Prevention.** A note up to 40 ms before a bar line belongs to the bar after it. `tests/ops/SongCheckTest.cpp` plays a note 15 ms and
100 ms early into an instrument that speaks late.

## Two full builds at once ran the machine out of memory

**What happened.** The Debug and Release trees were built at the same moment, each with ninja's default of a job per core. Memory ran out
and the kernel stopped an unrelated local model server that other programs were using.

**Root cause.** A JUCE translation unit takes over a gigabyte to compile, so forty jobs need more than the 30 GB there is.

**Prevention.** Build one tree at a time, and with `-j4` when a model or a DAW is loaded. Nothing checks this.

## A part and a section of one name

**What happened.** "Skylight" had a section `:rain` and a part `:rain`. The part was meant to sit at -33 dB and was mixed at the section's
-2, so the released mix was mostly rain. Nothing complained: the file parses, and the mix report gives the stem's gain without saying it is
wrong. It was found when a new check said the rain covered everything.

**Root cause.** The two are one IRI, so one subject with two `val:level` and two `val:index`. Which of two values is read is chance.

**Prevention.** `Song::read` refuses a part or return that is also a section, tested in `tests/model/SongTest.cpp`.

## A follower set to a target level

**What happened.** In "All Fall Down" the snare and hat were set to `val:follows :kick` with levels of -19 and -27, read as
target levels (or as the difference between two levels, which is what `docs/songs.md` said). The first mix had them 25 and
45 dB under the kick and nearly inaudible. The numbers were in the mix report; the balance was only checked after a
per-stem measurement of each part's level in the drop.

**Root cause.** `songmix` sets a follower's gain to its leader's gain plus the follower's own `val:level`, so the level is
an offset in dB and cannot be above 0. The documentation described something else.

**Prevention.** The sentence in `docs/songs.md` now says what the code does. After a mix, print each stem's rms in a drop
with its gain applied, as was done here, before trusting the balance.

## A part that played once

**What happened.** The bass-guitar stem of "Tenement Lights" rendered with a normal peak and an rms that looked
low but plausible. Only the first note of each section sounded; the rest of the part was exact digital silence.
The mix went ahead, and the fault showed only when the stem's rms was printed for each bar.

**Root cause.** The score wrote each note to end at the instant the next began. The engine's gate stays high
across touching notes, so an envelope with sustain 0 (a pluck) was never started again. The monophonic Source
bass hid the same fault because its envelope sustains.

**Prevention.** The score shortens every note in a sequenced part by a fifth of a step so the gate drops, and
`tests/engine/ElectroInstrumentsTest.cpp` plays a second note after a short gap on every instrument. Before mixing,
print the rms of each bar of each stem and compare it with the score (`.claude/skills/test-an-instrument`).

## Plucked notes cut off at note-off

**What happened.** The first acoustic guitar, harp and guitarron for "Lights On, Nobody Home" measured in tune and
in range, but sounded like chiptunes. Every pluck stopped about 0.3 s after its note ended, and every harmonic faded
together.

**Root cause.** The amplitude envelope had a release of 90 to 140 ms and the string's own loop was left almost
undamped, so the envelope, not the string, set the decay. Tests played one long note, so the gate stayed on for
longer than the ring and the truncation never showed. The song's notes are short.

**Prevention.** Give a plucked or struck instrument a release at least as long as its ring time, and let the string's
damping, not the envelope, shape the decay (high harmonics should fade first). Test it with a note much shorter than
the ring and check the level one second after note-off (`test-an-instrument` skill).

## A test that returned before testing anything

**What happened.** `tests/dsp/FluteTest.cpp` began its `main` with `probeReed(); return 0;`, a debugging probe for the clarinet that
printed some figures to stderr and exited with success. It was committed in `db43ed6` and stayed for many commits: the flute's tests
(pitch, harmonics, tuning across the controls, damping, breath noise) ran in none of them, yet CTest reported the test as passed.
It was found only by reading the file while adding a sample-rate test to it. With the probe removed all seven tests pass, so the
flute was sound; the test had simply stopped saying so.

**Root cause.** A probe was added to `main` for a quick look and the line that ran it was not taken out. Nothing checks that a test
runs what it names: the harness only sees an exit code, and `return 0` early is a pass.

**Prevention.** A probe goes in a scratch program, not in a test's `main`. When adding to a test file, read its `main` first. The
recurring checks in `TODO.md` now include looking for an early `return 0;` or a probe called first. A stronger check would have each
test print its name at the end and CTest require it with `PASS_REGULAR_EXPRESSION`; not done.

## Instruments tuned at 48 kHz and played at other rates

**What happened.** The multi-rate conformance report (`ElementConformanceTest`) showed that most waveguide and resonator elements
sounded different at 44.1, 88.2, 96 and 192 kHz: `val:Brass` fell silent at 88.2 kHz, `val:Bow` was twice as bright, `val:Reed` was
55% brighter and 14 cents flat, `val:StiffString`'s partials were 18% off, `val:Shaker` and `val:ModalBank` were 5 dB louder, the
reverb's highs lasted 32 dB longer, and the flute was 44 cents sharp at 110 Hz. The report had existed for some time and was read as
noise; two of its alarms were its own artefacts (a window of fixed samples, not seconds).

**Root cause.** Filter poles, DC-blocker coefficients, allpass coefficients, a fixed "one sample" of loop delay and the level of
per-sample noise were all written as numbers for 48 kHz. Each is a time or a frequency that a number per sample does not hold across
rates. The worst case hid behind `Loss::setPole`, which clamped a pole to 0.98: a pole carried to a higher rate, or a corner set low
against the rate, is near one, and the clamp quietly moved the filter's corner several times higher. Nothing reported the clamp.

**Prevention.** A design value is a design value for `waveguide::kDesignRate`; carry it with `poleAtRate`, `poleKeepingLowLoss`,
`DcBlocker::prepare(rate)` or an allpass scaled by the rate ratio. A fixed loop delay is `rate / kDesignRate` samples. Noise into a
resonator needs its level scaled for the rate. Give each element a test that plays it at 44.1, 48, 96 and 192 kHz and compares pitch
and level, and check that it fails on the old code. Before trusting a report, check that its own window measures the same seconds at
every rate. A clamp on a parameter that a caller can legitimately push past it needs a note saying who reaches it.

## MP3 listed as supported and never tried

**What happened.** `CLAUDE.md` and `audio/README.md` said sound files load in WAV, AIFF, FLAC, Ogg and MP3, and a TODO item said the MP3
reading in the app was "not tried". The first circuit to name an MP3 (`val:Sampler`'s example) failed to load with "unreadable audio
file". JUCE builds its MP3 decoder only with `JUCE_USE_MP3AUDIOFORMAT`, which is off by default, and Valis never sets it.

**Root cause.** A capability was written down from the name of the library's module, not from loading a file. Five MP3s were added to
`audio/` on that basis.

**Prevention.** A format a document promises has a test that loads one file of it. The sampler's tests write WAV files; `audio/` now
carries FLAC copies and the docs say MP3 does not load. Turning the decoder on is a decision for the owner, because JUCE ships it
with a warning about third-party patents and code.


## A note on a bar line counted in the bar before it

**What happened.** `valis-song stems` reported "silent in bars that have notes" for a new track at 170 bpm: bars 4 to 8 of the kit, and
the same shape elsewhere. The MIDI was right and the kit really was silent there, but the report named the wrong bars, and a bar that
had no kick showed one note in it. Every earlier song had humanised timing or a tempo whose bar is a whole number of samples (85 and 120 bpm), so the check had never seen a note exactly on a bar line.

**Root cause.** The check placed a note in `floor(sample / barSamples)`. At 170 bpm a bar is 67764.7 samples, and a note on the line is rounded
to a whole sample, which can fall just before the line, so it was counted in the bar before. This is the stream-position rule in
`CLAUDE.md` again, from the other side: a position compared against a boundary without allowing for the rounding of the position.

**Prevention.** `SongCheckTest` now has a 24-bar song at 170 bpm with a note on every bar line and asserts one note in each bar. The
check adds two samples before dividing. A test of anything placed by bar uses a tempo whose bar is not a whole number of samples.

## A drum that fires on velocity, and is silent below half

**What happened.** The first render of a new track had no closed hi-hats: `circuits/909.ttl` closed hat, and the rest of the kit, are
gated by the note's `velocity` output, and an envelope fires only when its gate passes 0.5, so any note under velocity 64 makes no sound.
Hats written at velocity 52 and 60 were silent, with no message.

**Root cause.** Not looked at beyond the wiring: `NoteGate.velocity` feeds each `val:Envelope`'s `gate`, which was a way to get a level
and a gate from one signal. It was never tried with a soft hit.

**Prevention.** Fixed 1 November 2026: every drum gates from `gate`, the toms take velocity through the resonator's `velocity` port, and
`tests/engine/Tr909VelocityTest.cpp` plays each drum from velocity 0.05 to 1. `NoteGate.velocity` is a level that is 0 after the note-off,
never a gate. All other examples were searched for a velocity arc into a gate, trigger or choke port; none had one.

## val:HardClip's threshold was a gain

**What happened.** Building `circuits/distortion-bench.ttl` (3 November 2026), a hard-clipped sine had rounded, sloping edges and
peaked at about 1.2 times what the threshold said. Setting `threshold` to 0.05 made the output louder, not clipped lower. The ontology
says the element "cuts the signal flat at plus and minus `val:threshold`".

**Root cause.** `ShapedTransfer` takes its one control from `gain`, or from `threshold` if there is no `gain`, and always multiplies the
input by it before a shape that clips at 1. For `val:HardClip` that made the threshold a drive: smaller meant more gain, and the top was
always at 1. No circuit or test used the element, so nothing noticed.

**Prevention.** Fixed: a shape that declares `kControlIsThreshold` divides the input by the control and multiplies the output by it.
`tests/dsp/HardClipTest.cpp` checks the flat top and the unit level below it at four thresholds. An element no circuit uses has never
been heard, which is why the element catalogue lists them and `TODO.md` asks for a circuit for each; measure the first circuit's
waveform, not only that it makes sound.

## "Sits at its limiter" written from a peak value

**What happened.** The All Fall Down README and TODO.md said the lead stem "sits at its limiter on the loudest notes", because its peak
was -1.0 dBFS, the limiter's ceiling. On 2 November 2026 the stem was counted: 3 samples in 10 million are above 0.85, and 0.5% of the
sounding samples are above 0.5. The lead is not leaning on the limiter; the ceiling is only where the loudest transient lands.

**Root cause.** A peak equal to a ceiling was read as a limiter at work, without looking at how many samples were near it.

**Prevention.** Say a stem is limited only after counting the samples above, say, 0.85 of full scale. Both notes were corrected.

## A pattern declared longer than its notes

**What happened.** The lead of "Big Pickle" (4 November 2026) was written as an eight-bar hook, but the notes only filled four bars.
The pattern declared `val:bars 8`, so it restarted every eight bars and the last four bars of every phrase were rests: the lead played
a four-bar tune, stopped for four bars, and played it again a fifth higher each time the progression turned. It was not silent, so
nothing in the render failed.

**Root cause.** The melodic table was written for a four-bar phrase and the pattern was still declared as eight. `valis-song stems`
printed the per-bar rms, which showed bars 53 to 56 silent while the pattern was playing, and the MIDI ticks confirmed the gaps.

**Prevention.** A pattern's `val:bars` must be the length of the material it holds, not the length of the section phrase it is played
in; a long phrase is made by a longer table, or by `val:every` with a shorter pattern. After scoring, read the per-bar rms of every
part across one cycle of its longest pattern: a bar with notes and no sound is a fault (`stems` reports it, and prints the bars).

## The neural ears heard treble that had been folded down

**What happened.** On 1 January 2027 `valis-shot listen` was compared with the same files low-passed before they were brought to 16 kHz for AST. Of
37 sounds, 6 had a label that moved by more than 0.1. A stem of radio static scored 0.04 for "Static".

**Root cause.** `resampleLinear` went down to 16 kHz by linear interpolation with no low-pass, so everything above 8 kHz folded into the band the
model hears. Its test used one 100 Hz tone and checked only the length of the result.

**Prevention.** `resample` low-passes on the way down (windowed sinc). `tests/shot/FrontendTest.cpp` checks that tones below the new Nyquist
frequency keep their level and tones above it are at least 50 dB down, from 44.1, 48 and 96 kHz. Test a rate change with a tone it must remove.
