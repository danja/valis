---
name: reaper-from-stems
description: Set up the tools and build a Reaper project from rendered Valis stems or MIDI files. Use when asked to open a song in Reaper, mix or master it there, or to drive Reaper through reaper-mcp.
---

# Reaper from stems

The reasoning and the problems are in `docs/halloween-process.md`. Read it first.

## What Reaper holds

Reaper holds recordings of the instruments (stems from `valis-song render`), not live plug-ins, because an instance of
the plug-in cannot yet be given its circuit without opening its window (`TODO.md`). For a song file, `reaper_project` (or `valis-song reaper song.ttl`) writes the project: a track per stem with the song mix's
volume and pan, and the tempo and meter. It does not write the high-pass, and it never replaces a project that exists. A MIDI project is also possible:
`scripts/halloween/mkrpp.py` (older, for one song) writes a `.rpp` with one track per MIDI file, which makes no sound until a Valis
instance is added to each track by hand.

## Setting up (once)

1. Valis MCP server: on in the Standalone, off in a plug-in until Settings, MCP Server is chosen. Check with
   `curl -s localhost:7676/health`. Register it: `claude mcp add --transport http valis http://localhost:7676/mcp`,
   and start a new Claude Code session. Several instances take ports 7676, 7677 and so on.
2. `reaper-mcp` (`/chalet/github/reaper-mcp`): install in a virtualenv, with `mcp` below version 2. In Reaper,
   enable Python in Preferences, Plug-ins, ReaScript, and run `scripts/enable_reapy.py` once, then restart Reaper.
   Register it with `claude mcp add --scope user reaper -- /path/to/.venv/bin/reaper-mcp-server`. Reaper must be running.
3. Ask the user to confirm a running Reaper before using its tools (CLAUDE.md).

## Building the project

1. Stems and their levels: take them from the mix script's `LEVELS` table, so the project starts where the Python
   mix did. Set volume and pan per track with `set_track_volume` and `set_track_pan`; they are not in a `.rpp`
   written by script.
2. `import_audio_file` at 0:00, one track per stem. Keep the tempo equal to the song's.
3. A guide vocal (`val:singer`) is a stem like any other; `valis-song reaper --midi` puts its wav on its track, since no plugin sings it.
4. Leave room for the vocal: a track for it, and no master limiter until mastering.

## Known problems (reaper-mcp)

- `add_master_fx` and `apply_limiter` add the effect and then report an error. Do not retry; list the master chain.
- `render_project` can outrun the MCP timeout and write no file. Render from Reaper's own Render dialog instead.
- A changed file on disk is not noticed until the item is reloaded.
