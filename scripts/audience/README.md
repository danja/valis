# Audience

`audience.py` writes `circuits/audience.ttl`. Run it from anywhere:

    python3 scripts/audience/audience.py

Edit the script and regenerate the Turtle rather than editing the generated
circuit. The circuit has eight MIDI voices, each built from three glottal
oscillators, three formants and an envelope.

Play notes from C3 to C5. Velocity raises the shout and the level. CC1 adds
vibrato, CC2 lifts pitch and raises shout and formant brightness, CC3 moves the vowel toward
an open "ah", and CC4 blends in filtered pink noise for a crowd roar. Each
controller's range is set by its matching control-panel knob. The `Voice`
section also has knobs for vowel, voice spread, breath, scoop and body; the
`Envelope` section sets attack, sustain and release.

CC4 at zero gives a more focused "hey"; increasing it moves toward a larger,
rougher crowd. The built-in chorus and room are always on.
