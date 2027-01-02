# From a prompt to a rendered mix

This is the process an agent follows after being asked to make a song with Valis, from reading the request to
delivering a mixed file. It is the process used for the tracks in [valis-artifacts](https://github.com/danja/valis-artifacts), including
"Street Hammer", "All Fall Down" and "Cumbia Cuántica". It is written as a working order, with the check that
ends each step.

The detail behind each step is elsewhere:

* [Making a track, from circuits to Reaper](making-a-track.md) is the reference route, with every command and the
  faults met on the way.
* [Songs as data](songs.md) is the vocabulary of the song and score files.
* [Measuring a sound](measuring.md) and [valis-shot](shot.md) cover the measurements.
* The `write-a-song`, `model-a-machine`, `generate-circuit`, `test-an-instrument` and `hear-a-sound` skills are
  the short forms of the same work.

Everything here is **measured, not heard**. Say so in the reply, and say what is still waiting for a listener.

## The route

1. Read the prompt and fix the brief.
2. Research the reference, if there is one.
3. Plan the piece as numbers.
4. Find or make the circuits.
5. Write the score and the song.
6. Play the score into MIDI.
7. Render one stem for each part.
8. Check every stem.
9. Mix, and check the balance.
10. Keep the result and deliver it.
11. Hand it to Reaper, if asked.

## 1. Read the prompt and fix the brief

Write down what the request fixes and what it leaves open: the title, genre or reference, length, tempo, key,
form, instrumentation, whether there is a vocal, and what the deliverable is (a mix, stems, a Reaper project, a
release pack). Ask the user only about a choice that would change the work. Do not stop to ask about things you
can decide and state.

Decide the intended result in one sentence, then keep it visible. Every later choice should be checkable against
it: "a three minute dub techno track at 140 bpm with a live bass, a sparse kit and one long delay return".

If the request names a recording or an artist, the brief also needs the limits: what is borrowed (method,
instrumentation, production style, form) and what is not (melodies, patterns as written, samples, names and
logos). See step 2.

## 2. Research the reference, if there is one

When the prompt names a machine, a record or a style, research it before writing anything. The `model-a-machine`
skill has the method: read the maker's or band's own account first, then reference pages, then retrospectives,
and record each claim with its source. Keep the sources when they disagree. Tempo and key databases are estimates
and often wrong; do not use them to fix a key.

Turn the research into requirements: the piece (length, tempo, form, mix) and a table of circuits. For each
circuit, say what it models, what Valis already has to build it from, and what is missing. A missing element gets
a short specification and a `TODO.md` entry. Do not build it unless the user asked for it; make the sound from
what exists instead.

An original piece in a style is the normal answer. A copy of a recording is not: samples of someone else's record
are not used, and a synthesised stand-in is made instead.

## 3. Plan the piece as numbers

Fix these before writing code or Turtle:

* tempo, key and metre;
* the sections and their lengths in bars, for example intro 16, build 8, drop 16, break 16, build 8, drop 24,
  outro 16;
* the chord loop and the tunes;
* the parts, and which part plays in which section;
* the instrumental ranges, so no note falls outside the range of the circuit that plays it.

Keep the plan as one table in the generator script or score file, so a changed arrangement is a changed table and
not a rewrite. A conventional dance track is a useful default, but the form should follow the brief.

If a tune is quoted, check that it is out of copyright and say so in the README. Traditional tunes such as
nursery rhymes are. Write a melody on the scale of the key, so that a tune from a major key becomes minor by
moving every note to the same degree of the minor scale ("Twinkle, Twinkle" is degrees 1 1 5 5 6 6 5 and so on).

## 4. Find or make the circuits

Look in `circuits/` first. Most tracks need a kit, a bass, one or two chord or lead voices and a reverb return,
and an existing circuit is usually closer than an empty file. [Examples](examples.md) describes every circuit,
and the `generate-circuit` skill covers writing one from a short Python description.

A new or changed circuit has to pass these checks before it is used in a song:

* It is silent until played. Render with no note and look at the peak.
* It lints clean. A control arc **replaces** the value of the port it drives, so a fixed value on a port that an
  arc reaches is unreachable; put the resting value in the control source.
* It has a DC-blocking high-pass, a `val:Gain` and a `val:Limiter` where the signal leaves.
* Pitched instruments are in tune across their range, not only at the note used for the test.
* It passes `check_stability`, and an engine test covers the thing it is for.
* It declares a `trn:PluginProfile` with a role, what it accepts and what it produces.

After changing anything under `circuits/`, run the whole suite. Tests pin counts and lint results of shipped
files that have nothing to do with the circuit changed, and a targeted build can leave a tool linked against old
code. Build everything with `cmake --build build` before measuring.

### Recorded sounds from Freesound

A part can play recordings: a field recording under the intro, a hit for a cue, a loop, or a one-shot instrument
that no circuit models well. Take them from [Freesound](https://freesound.org), never from someone else's record.
Two sets of tools fetch them, and both write the same credit beside each file:

* Valis's own `freesound_search` and `freesound_download` MCP tools, when a Valis instance is running
  (`docs/manual/mcp.md`). They keep the Ogg preview.
* The `freesound` MCP server ([freesound-mcp-server](https://github.com/danja/freesound-mcp-server)), which runs
  without Valis. Its `search_sounds` can return Freesound's analysis (tempo, note, key, loudness, whether the sound
  loops), and its `fetch_sound` writes a 16-bit WAV, which the Downspout samplers need.

Both need `FREESOUND_API_KEY`, in the environment or in the tool's `.env`. Never print or copy the key.

1. **Search with the brief in hand.** Keep to the licences a release can use: CC0, which needs nothing, and CC BY,
   which needs a credit. Both tools default to these. Do not use a CC BY-NC sound unless the user says the track will
   never be sold. Filter by length, and for a pitched or rhythmic sound by the song's key and tempo, for example
   `filter: "note_name:A"`, `"bpm:[118 TO 122]"`, `"single_event:true"` or `"loopable:true"`. The analysis is an
   estimate: measure the fetched file before trusting its pitch or tempo.
2. **Fetch into the track.** Pass the track's `samples/` folder as the directory: `artifacts/<track>/samples/`. Each
   sound arrives as `<name>-<id>.wav` (or `.ogg`) with `<name>-<id>.json` beside it naming the sound, its author, its
   licence and page, and, from `fetch_sound`, the file's SHA-256 and a credit line ready to copy. Commit both: the
   samples are small, and the record is what the licence asks to be kept.
3. **Measure it** like a stem: `valis-shot measure samples/<file>` for length, pitch, loudness and clipping. A
   preview is a 128 to 192 kbps lossy file. For a sound that carries the top of the spectrum, download the original
   from its page by hand.
4. **Play it from a part**, in one of three ways:
   * a `val:Sampler` in the part's circuit, with `file=samples/<file>` and `sha256=<hash>` in its `val:samples` table
     (`circuits/sampler-percussion.ttl` is the pattern). A file that has changed since then fails the load and names
     both hashes;
   * a Mosaic part (`val:plugin "mosaic"`), with `val:pluginSetting "sample_1=<absolute path>"`. Mosaic needs a WAV and an
     absolute path; it is silent if the file does not load;
   * a whole recording as a `val:recorded` part: put it in `wavs/<part>.wav`, the length of the song.
5. **Check the credits.** `valis-song check song.ttl` (or `read_song`) lists every sound in `samples/` with its credit
   and warns about one with no `.json`, with no licence, with CC BY and no author, or under CC BY-NC or Sampling+.
   Clear every warning before a release.

A relative path in a circuit is looked for in the circuit file's folder, then the song's folder, then the working
directory, then Valis's own `circuits/` and repository root. So `samples/<file>` in a circuit under the track's
`circuits/` is found by `valis-song` from any directory. `valis_render` on one circuit alone does not know the song: run
it from the track's folder, set `VALIS_FILE_DIRS=<track folder>`, or name the file `../samples/<file>`.

### Genie, a bred neural instrument

The Downspout plugin Genie plays a part as one of eleven instruments learnt from real players (violin, flute,
trumpet, saxophone, voice, bassoon, clarinet, trombone, tuba, melodica, sitar), or as a sound bred from them in its
panel. Its sound is a `.genie` preset, which a part loads into the plugin's `sound` state:

```turtle
:lead a val:Part ; val:plugin "genie" ; val:midi "midi/lead.mid" ;
    val:pluginSettingFile "sound=genie/lead.genie" ; val:pluginSetting "voices=1" .
```

The smallest preset names only the model: `{"format":"downspout.genie","version":1,"base":{"model":"flute"}}`. To
breed one without a host, use Downspout's `genie_breed` (built in Downspout's `build/plugins/genie/`):

```sh
genie_breed starter flute --out genie/                       # genie/flute.genie and a WAV of a short phrase
genie_breed breed genie/flute.genie --out genie/ --seed 5 --distance 0.6
```

`breed` writes four variants, each a preset with a WAV of the same phrase, and prints how far each is from the parent,
its brightness and noisiness, and what changed. Listen or measure (`valis-shot is genie/<variant>.wav "a breathy
flute"`), keep one, and breed again from it with another seed. The same seed gives the same variants. A sound bred in
the plugin's panel comes from the user's Save. Keep presets in the track's `genie/` folder. `valis-song
transmission` renders the part (step 7). The envelope drives the network's loudness, so velocity changes the timbre
as well as the level, and a held note needs a gate shorter than its slot, as for any mono part. Genie takes about a
quarter of a core for eight voices.

## 5. Write the score and the song

Put the track in the artifacts repository, not in the Valis repository. Its `docs/dir-layout.md` fixes the shape:
`scripts/<track>/make.py` writes `artifacts/<track>/` with `circuits/`, `midi/`, `wavs/` (ignored by git),
`mixes/` and a `README.md`. Copy `scripts/all-fall-down/make.py` or `scripts/dub-metal/track.py`.

A song has two halves.

**The score** decides which notes each part plays. Fixed patterns, chords, feels and the plan of who plays when
can be written as data in `score.ttl`, with `val:Pattern`, `val:Chord`, `val:Feel` and `val:Play`; then
`valis-song score` writes the MIDI. Generated parts, such as a walking bass, a seeded solo or a rain of random
hits, stay in the Python script and write their own MIDI file. A song can use both.

**A guide vocal** is a part with `val:singer "gecko"` and no circuit. Its plays carry `val:words`, one syllable to a note, and `score` refuses
a line that does not fit its tune. Mix one version with it, then give the part `val:silent true` so that later mixes leave room
for the singer. See [words](songs.md#words).

Points that have caught real mistakes:

* Seed every random choice, so a run gives the same MIDI.
* A pattern restarts at the first bar of each play. Use this to give a promise of a hook before it arrives.
* A play can carry its own `val:progression`, to change the chords under one section.
* A mono instrument needs a gap between notes. Give each note a gate of about 0.9 of its length, or a note that
  touches the next will not retrigger an envelope.
* Anything at a point in time is placed by stream position, never by the block index.

**The song** fixes the tempo, the sections and their levels, the parts (circuit, level, pan, high-pass) and the
returns. `val:level` on a part is the RMS in dB the stem is levelled to over the windows where it plays. On a
part with `val:follows`, the level is instead an offset in dB added to the leader's gain, which is the right
shape for sparse percussion that must keep the balance it was played at. A mix target is `val:loudness`.

## 6. Play the score into MIDI

```sh
valis-song score artifacts/<track>/song.ttl
```

This writes one MIDI file for each part the score plays. A part the score does not play keeps its own file, so a
generated part is not lost. Use `--only a,b` to redo named parts.

## 7. Render one stem for each part

```sh
valis-song render artifacts/<track>/song.ttl
```

This writes `wavs/<part>.wav` for each part and return. Each stem is a private copy of its circuit, so several
render at once and the live circuit in a running Valis is not touched. A stem that will not load, or that holds
a NaN, is named and not written; the others still are.

A file the circuits name from the song's folder (`samples/<file>`) is found wherever the command runs (step 4).

Use the Release tool for the long render, and rebuild it after a code change or it is stale:

```sh
cmake --build build-release --target valis_song valis_render valis_shot
```

The render needs the whole song plus its tail, so it takes minutes. Run it in the background from a small shell
script and poll the log, so the session stays free. Read the log: `nan`, `exceeds full scale` and `arc joins`
mean a failed stem.

## 8. Check every stem

```sh
valis-song stems artifacts/<track>/song.ttl
valis-shot measure artifacts/<track>/wavs/<part>.wav
```

`stems` compares each stem with its MIDI file bar by bar and reports silence where the score has notes, clipping,
non-finite samples and an empty MIDI file. The JSON goes to stderr when it reports problems.

Then judge each part on its own, because other parts hide a fault:

* `measure` for silence, clipping, DC offset, pitch, loudness, attack and decay;
* `is` for each pitched or struck part, for example `valis-shot is wavs/guitar.wav "a plucked nylon string
  guitar"`. Read `closest`, not only the verdict. A synthetic-sounding instrument shows up as a synthesizer
  preset, which is a reason to change the excitation or the physical model, not the level;
* pitch across the instrument's range for any pitched part, with a measurement window that excludes echoes and
  tails.

A number that does not move when the inputs move means the wrong binary is running. Fix stems before mixing them.

### Check it as music

```sh
valis-song quality artifacts/<track>/song.ttl --arc
```

This is `check_song` over MCP. It measures what a listener notices before any detail of the sound: whether each section differs from
the one before, how busy the rhythm is, which parts cover which, what goes round unchanged, and loudness. `hints` says in words where a
limit was passed. Do it now, while a change is a line in the score:

* a join between sections that is **flat**: bring a part in or out, or change the pattern or the section's level;
* sections that are all **as busy** as each other: thin one out, usually the verse or the break;
* a part that is **covered**: move it in pitch, thin out the part named in `by`, or let the two take turns, before turning it up;
* **nothing changes** for many bars, or **nothing comes back**: vary every second time round, or bring back an earlier section.

A hint is a reason to listen and not a fault. Some music does each of these on purpose, so change what the brief asks for and note the
hints you left alone, with the reason. Change one thing at a time, render the parts it touches, and check again.

The brief itself can be tested. Write what the song sets out to do as three to five `val:Promise` statements in `song.ttl` before the notes
([songs.md](songs.md#promises)), and `promises` says which are kept, with the figure. Add `--save before` to the check ahead of a revision and `--compare before` to
the one after it, and `comparison` lists what moved.

## 9. Mix, and check the balance

```sh
valis-song mix artifacts/<track>/song.ttl --version v1 --arc
```

The mix high-passes each stem, levels it to its `val:level`, pans it with a constant-power law, applies the
section levels (`--arc`), adds a fade and a synthetic room, soft-clips, sets the peak to -1 dBFS and brings the
mix to the song's loudness while holding the true peak at or under -1 dBTP. The reply gives the loudness, the
loudness range, each section's level and each stem's gain.

**A mix is never replaced.** Use a new version number each time and keep the old one, so the listener can compare.

The report does not say whether the parts balance. Check it by applying each stem's gain and printing its RMS
over a drop. The WAVs are 32-bit integer, so divide by 2^31. This is how the first "All Fall Down" mix showed
the snare 25 dB and the hat 45 dB under the kick. A loudness range above about 12 LU for a dance track usually
means the intro and break are too low: raise their section levels.

Then check the finished mix as music too: `valis-song quality artifacts/<track>/song.ttl --mix artifacts/<track>/mixes/<title>-v1.wav`.
With a finished mix the loudness, the range and the change between sections are the mix's own, and a true peak above -1 dBTP is named.

Listen to the result if you can, and report what you measured if you cannot.

## 10. Keep the result and deliver it

* A FLAC of the final mix in `mixes/`:
  `ffmpeg -i mixes/<track>-v3.wav -compression_level 8 mixes/<track>-v3.flac`. The WAV mixes and all stems are
  ignored by git.
* A `README.md` for the track: what it is, its structure, the tunes and their sources, the mix numbers, what was
  measured and not heard, what to listen for, and the notes from making it.
* A **Credits** section in that README for every recorded sound, copied from the `.json` beside each file in
  `samples/`: the sound, its author, its page and its licence. CC BY requires it; give it for CC0 sounds too.
  `valis-song check song.ttl` lists them (`samples`) and must report no `warnings`.
* A row in the artifacts repository's `README.md`.
* Anything that went wrong in `MISTAKES.md`, and a `TODO.md` entry for what needs a listener.

The reply to the prompt should point at the mix, give the measured numbers and name the parts that are still
unheard. A confident description of an unheard balance is the one thing not to deliver.

## 11. Hand it to Reaper, if asked

```sh
valis-song reaper artifacts/<track>/song.ttl --midi --output <track>-midi.rpp --overwrite
```

`--midi` writes a track for each part holding its MIDI file, with the volume and pan from the mix. Each track
also holds a Valis instrument with the part's circuit and the MCP server switched on. The first track is on port
7677 and the rest follow in track order. A part with `val:plugin` gets that Downspout plugin, set up from the downspout
catalog, with its circuit after it as an effect (see [songs.md](songs.md)).

With the user's confirmation that an empty project is open in a running Reaper:

1. Load the project with `reaper-mcp`, passing `project_path`.
2. Check each instrument on `localhost:<port>/health`, and check the parameters with `list_params`.
3. Ask the user to press play. Say that Reaper plays the raw instruments and not the normalised stems, so the
   balance can differ from the mix, and that a reverb return is not a track in the project.

Two things to warn about. If the user saves the project in Reaper, Reaper writes the instruments' current state
back, including any wrong parameters, so regenerate the `.rpp` rather than saving over it. And `reaper-mcp` can
drop its connection; retry once, then ask the user to open the file by hand.

## When something fails

| Symptom | Likely cause | What to do |
|---|---|---|
| A stem is missing from `wavs/` | it failed to load, or its MIDI file is absent | read the render log, run `valis-song check`, render that part alone |
| A bar is silent where the score has notes | a gate that overlaps, too few `--seconds`, a part that played once | check the gate, the pattern restart and the stem with `stems` |
| A stem sits at the limiter on every note | gain staging in the circuit | lower a gain before the limiter, render again |
| A part is inaudible in the mix | its level, a follower set to a target, or parts that cover it | print the per-stem RMS over a drop, and read `masking` in `quality` |
| "has the same name as a section" | a part and a section share an IRI, so each reads the other's `val:level` | rename one, for example `:rain-bed` |
| "built without the singing voice" | Valis was built without Gecko | run `./build.sh` with a Downspout checkout in place ([building](manual/building.md)) |
| A sung word is hard to make out | the voice guessed it from its letters, or the tune is above D4 | read the `warnings` of `score`; divide the word (`grave-shift`) or lower the tune |
| A measured number does not move | the wrong binary is running | rebuild everything, then measure again |
| The mix is too quiet or too loud | the loudness target, or the true peak ceiling | read the reply: it says when the ceiling set the gain |
| `is` calls the instrument a synthesizer preset | the model, not the level | change the excitation or physical model, measure again |

## Checklist

* Brief fixed, references researched, what is borrowed and what is not written down.
* Recorded sounds: CC0 or CC BY, fetched into `samples/` with their `.json`, hashed in the circuit, credited in the README.
* The plan is one table: tempo, key, sections, chords, parts and who plays when.
* Circuits: lint and stability pass, silent with no note, tuned across the range, engine tests added.
* Score and song: one generator, seeded, gates under the note length, levels and followers set on purpose.
* Stems: no `nan`, no silent bars, nothing at the limiter on every note, each stem measured and named.
* Music: `valis-song quality` run on the stems and on the mix, each hint acted on or answered in the README.
* Mix: a new version, reasonable loudness range, per-stem balance printed, FLAC kept, README written.
* Reaper: project regenerated after any change, ports checked, and the user told it is measured and not heard.
