# Peasant and Jiggy

Two sister projects work with Valis. Neither is needed to use it.

| Project | What it is | How it meets Valis |
|---|---|---|
| [Peasant](https://github.com/danja/peasant) | A terminal agent for language models, local or hosted | Drives Valis over [MCP](mcp.md) to make instruments, effects and songs |
| [Jiggy](https://github.com/danja/jiggy) | A digital audio workstation that runs in the browser | Supplies the musical check behind `check_song` and `build_song` |

## Peasant

[Peasant](https://github.com/danja/peasant) runs in a terminal on Node 22 or later, and has no other dependencies. It was first
written to run on a 2010 processor. Give it a request in plain English, and the model writes the circuit or song, has Valis
render and measure it, and revises it.

| Command | What it does |
|---|---|
| `/instrument` | makes a playable instrument and compares it with recordings of the real thing |
| `/instrument-revise` | makes one change to an instrument and reports what moved |
| `/effect` | makes or changes an effect, tested with clicks, noise, tones and silence by `test_effect` |
| `/song` | writes, renders, checks and mixes a song |
| `/song-revise` | makes one change to a song and compares before with after |
| `/lyrics` | writes words and a tune for a finished song, and has them [sung](../songs.md#words) as a guide for a singer |
| `/song-check` | reports on a song and changes nothing |

Start the Valis standalone, then follow
[Making instruments, effects and music](https://github.com/danja/peasant#making-instruments-effects-and-music) in Peasant's README.

These circuits were made with it: `australian-magpie.ttl`, `tape-echo.ttl`, `bass-compressor.ttl`, `drum-bus-compressor.ttl`
and `stereo-chorus.ttl`. The [examples](../examples.md) describe each one.

## Jiggy

[Jiggy](https://github.com/danja/jiggy) loads instruments and effects by URL, records and arranges in the browser, and saves
sessions as RDF. Agents can edit an open session through the same operations as the page.
[Try it](https://strandz.it/jiggy/) with nothing to install.

Valis uses a checkout of Jiggy for one job. `check_song`, and `build_song` which ends with it, run Jiggy's song check on the
rendered stems. It reports how the sections differ, how busy they are, what repeats, and whether the song keeps its promises.
That needs [Node](https://nodejs.org/) and Jiggy at `~/github/jiggy`, or wherever `JIGGY_DIR` points:

```sh
git clone https://github.com/danja/jiggy ~/github/jiggy
cd ~/github/jiggy && npm install
```

A Jiggy session and a Valis `val:Song` are different formats, though both are RDF. See [Songs as data](../songs.md) for the
Valis one.
