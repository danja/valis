---
name: write-a-song
description: Write, render and mix a song from Valis circuits. Use when asked to make a track, an arrangement or an alternate edit, or to change a part of one that exists. Covers the score script, one MIDI file per part, offline stems with valis-song (or valis-render), and the reference mix.
---

# Write a song from Valis circuits

The full route, including the Reaper project, is `docs/making-a-track.md`; read it first.

A song is a `song.ttl` (see `docs/songs.md`) plus a score script that writes the MIDI. Copy
`scripts/dub-metal/track.py` and its `song.ttl` in the artifacts repo. The first two songs, `scripts/archive/halloween/`
("Dead at Midnight", `docs/halloween-process.md`) and `scripts/archive/electro83/` ("Tenement Lights",
`docs/new-order-track.md`), mixed in Python and are kept only as a record.

## Method

The tempo, sections, parts, returns and mix table can be written once as a `val:Song` file (`docs/songs.md`) and
checked with the `read_song` tool; `valis-song render` and `valis-song mix` (or the MCP tools `render_song` and `mix_song`) render and mix from it, and
`valis-artifacts/scripts/interstate-rain/track.py` keeps only the score. Prefer that to a new table in each script. A mix is
written to a new version each time and never replaces one.

1. **Fix the plan in numbers first.** Tempo, key, bars per section, the eight-bar harmony, and which part plays in
   which section. A section table in the script (`SECTIONS`) and one function that answers "what plays in this
   bar" keep an alternate arrangement a change of table, not a rewrite. `track.py --short` is the example.
2. **One part, one circuit, one MIDI file.** Patterns, chords and the plan of who plays when can be data: a `val:score` file
   and `valis-song score` (see `docs/songs.md`). Generated parts stay in the script. The score script writes `midi/<part>.mid` for each part with
   `scripts/song/midiw.py`. Put sparse or very different sounds in their own part (the wood block and the
   tambourine are not in the kit's file) so each can be levelled and sent to effects alone.
3. **Seed every random choice** (`random.Random(seed)`), so a run gives the same MIDI.
4. **Gates.** A note shorter than its slot, by about a fifth, so the gate drops before the next note. Notes that
   touch play legato, and a plucked string or any envelope with sustain 0 will not start again. See MISTAKES.md,
   "A part that played once".
5. **Shuffle** is applied in the score: the second sixteenth of each pair moves to 54% of the pair, for drum parts
   only. Triplets are written in beats and are not shifted.
6. **Build everything, then render.** `cmake --build build` with no target (CLAUDE.md, step 6), then per part:
   `valis_render <circuit> --midi midi/<part>.mid --tempo <bpm> --rolling --seconds <song + 8> -o <part>.wav`.
   `valis_render` on one circuit alone finds the song's `samples/` only from the track's folder (or with `VALIS_FILE_DIRS=<track folder>`); `valis-song` finds them from anywhere. Valis's `audio/` and `circuits/` are found from anywhere. Four renders in parallel is fine. A Debug build takes
   about a quarter of the song's length per part for a polyphonic circuit; the Release build is about five times
   faster and renders the same samples (checked with `cmp` on a violins note), so the song scripts prefer
   `build-release/valis_render_artefacts/Release/valis_render`. Rebuild it with
   `cmake --build build-release --target valis_render valis_shot` after any change to the code, or it is stale.
7. **Recorded sounds and Genie.** Take recordings from Freesound with the `freesound` MCP server (`search_sounds`,
   `fetch_sound`) or Valis's `freesound_search` and `freesound_download`; CC0 or CC BY only, unless the user says otherwise.
   `find_sounds` searches the files already on this machine by a sentence or by another sound; look there first.
   Fetch into `artifacts/<track>/samples/`, keep the `.json` beside each file, put `sha256=` on the sampler zone, credit every
   sound in the track's README, and run `valis-song check song.ttl` until it gives no `warnings`. For a bred or played-sounding lead, a Genie part
   (`val:plugin "genie"`, `val:pluginSettingFile "sound=genie/<name>.genie"`) is rendered by `valis-song transmission`;
   breed its preset with Downspout's `genie_breed` (`starter`, then `breed --seed N --distance D`).
   Details: `docs/song-workflow.md`, step 4.
   A filter that opens or a reverb that grows over a section is a `val:Move` in `song.ttl` (`docs/songs.md`, Moves), not notes or controllers.
   For drums, bass and chords in a known style, add a file from `scripts/song/styles/` to the end of the score (`docs/songs.md`, Patterns by style) before writing your own.
   Ghost notes, and a busier bar at the end of a phrase, are a `val:Fill` in the score (`docs/songs.md`, Fills), not another pattern.
8. **Effects on a stem** are circuits fed with `-i`: `speaker-room.ttl`, `reverb-return.ttl`. Mix the send at
   half level before writing the file, so the sum cannot clip.
9. **Check every stem before mixing.** `valis-song build` (`build_song`) scores, renders what changed, and does the checks of this step in one. Separately: run `check_stems` (`valis-song stems`), which reports silence where the score has notes, clipping and NaN, bar by bar.
   Give each part that imitates an instrument a `val:soundsLike "a harp"` in `song.ttl`, and the build says under `sounds` whether its stem is
   taken for that (`docs/songs.md`, Listening to the stems). One that comes out as a synthesizer preset, or as the wrong instrument, is worth
   fixing before the mix. `valis_shot is stem.wav "a harp"` (the `hear-a-sound` skill) asks the same of a whole file.
   Check tuning of any pitched part (see the `test-an-instrument` skill). Check `isnan`.
   Then check it as music: `valis-song quality song.ttl --arc` (or `check_song`) says which joins between sections are flat, which parts are
   covered and by what, and what never changes. Act on each hint in the score or the arrangement, or say why it is meant. Run it
   again on the mix with `--mix`. Write three to five promises (`val:Promise`, `docs/songs.md`) before the notes and this tests them. Save a check before a
   revision with `--save` and use `--compare` after it, not your own reading of two replies. Details: `docs/song-workflow.md`, step 8.
10. **Mix with `valis-song mix` (or `mix_song`), not by ear.** It normalises each stem to a target rms measured over the
   stretches where it plays (windows above -60 dB), so a part that rarely plays sits as loud as one that always does,
   pans with a constant-power law, high-passes, applies the sections' levels with `--arc`, adds a fade and a room, soft-clips
   with `tanh`, sets the peak to -1 dB and aims at the song's loudness. The levels, pans, high-passes, fade, room and drive
   are in `song.ttl`. Sparse effect stems (percussion, reverb returns) take an offset from the kit's level, to keep the balance
   they were played at. Each mix is a new version; one is never replaced. If the mix is muddy, harsh or dark, `tune_mix` (`valis-song tune`) finds
   the levels for one aim; write them in `song.ttl` and mix the next version.
11. **Trim and fade** a short edit to its exact length, with the last seconds faded.

## Notes

- Do not stop a render with `pkill -f <script name>`: it matches the shell that runs the command. Use
  `pkill -x valis_render` or a process id.
- Render in the background from a small shell script and poll its log, so the session is not blocked.
- Levelling every stem by its own playing rms makes every section about as loud as the others. Give the mix a gain per
  section (`scripts/dub-metal/track.py mix --arc`, `ARC_DB`) and print each section's level, so a breakdown is quieter and a
  peak louder by a number you can read.
- To aim a mix at a loudness, give the song `val:loudness` or pass `--lufs N` to `valis-song mix`; it holds the true peak at -1 dBTP.
- The mix is a reference. Vocals and mastering are done in Reaper (`reaper-from-stems`). A guide vocal can be a part: `val:singer "gecko"` with
  `val:words` on its plays (`docs/songs.md`, Words).
- Report honestly that a song has been measured and not heard.
- Save each mix under a new version number (`name-v3.flac`) and keep the previous one, so the listener can compare.
  Do not overwrite.
- Add small random timing and velocity variations per part (a fixed seed), clamping every start at 0, and put a
  synthetic room on the mix. Physically modelled instruments (`val:Brass`, `val:Bow`, `val:Pluck` with
  `val:StiffString`, `val:ModalBank`, `val:Shaker`) sound far less like a preset than filtered oscillators.
- Keep a guide voice out of the listening mix: it is deliberately synthetic and reads as a cheap keyboard.
- The stems are large. Gitignore the WAVs and keep a FLAC of the mix (GitHub refuses files over 100 MB).
