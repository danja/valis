#!/usr/bin/env python3
# scripts/tr808/tr808.py: writes circuits/808.ttl, the TR-808 drum voices, after linux-808's src/synth.rs and
# MECHANICS.md (~/github/linux-808), which take their numbers from the TR-808 service manual.
#
#   python3 scripts/tr808/tr808.py [out.ttl]      (default circuits/808.ttl)
#
# The circuit is generated: change it here and run this again, then run tests/engine/Tr808Test.cpp, which holds
# every voice to the manual's frequency, decay time and level. LEVELS below are the output gains (dB) that put
# each voice's peak at full velocity at 0.6 x (its accented Vpp / 12) of full scale, the loudest voice at 0.6.
# They were found by rendering each voice once; a change to a voice's sound needs its level found again
# (the test prints the peak it measures against the one it wants).
import math, os, sys

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                                                         "circuits", "808.ttl")

LN10 = math.log(10.0)
def tau(t_ms):            # service-manual decay time (to 1/10) -> time constant in ms
    return round(t_ms / LN10, 1)

elements = []   # (section, name, type, props(dict), comment)
arcs = []       # (name, from, fport, to, tport, control)
params = []     # (section, name, label, symbol, target, prop, unit, lo, hi)
sections = []   # (title, banner lines)
arc_names = set()

def cap(s): return s[0].upper() + s[1:]

def el(name, typ, comment=None, **props):
    elements.append((sections[-1][0], name, typ, props, comment))
    return name

def arc(src, sport, dst, dport, control=False, suffix=""):
    base = "a" + cap(src) + cap(dst) + (cap(dport) if dport != "in" and not suffix else "") + suffix
    name, k = base, 2
    while name in arc_names:
        name = f"{base}{k}"; k += 1
    arc_names.add(name)
    arcs.append((sections[-1][0], name, src, sport, dst, dport, control))

def param(label, symbol, target, prop, unit, lo, hi):
    params.append((sections[-1][0], label, symbol, target, prop, unit, lo, hi))

def section(title, *banner):
    sections.append((title, banner))

def gate(p, note):
    el(p + "Gate", "NoteGate", note=note)

def vel_hold(p, src, dst_level, src_port="out"):
    """velocity of the last hit -> VCA after `src`; returns the VCA name."""
    el(p + "VelHold", "SampleHold", "the velocity of the last hit, kept while it rings")
    el(p + "VelVca", "VCA")
    arc(p + "Gate", "velocity", p + "VelHold", "in", True)
    arc(p + "Gate", "gate", p + "VelHold", "trigger", True)
    arc(p + "VelHold", "out", p + "VelVca", "cv", True)
    arc(src, src_port, p + "VelVca", "in")
    return p + "VelVca"

def finish(p, src, src_port, level_db, pan, label):
    el(p + "Level", "Gain", gain=level_db)
    el(p + "Pan", "Pan", pan=pan)
    arc(src, src_port, p + "Level", "in")
    arc(p + "Level", "out", p + "Pan", "in")
    arc(p + "Pan", "left", "mix", "left", suffix="L")
    arc(p + "Pan", "right", "mix", "right", suffix="R")
    param("Level", p + "_level", p + "Level", "gain", "db", -60.0, 12.0)
    param("Pan", p + "_pan", p + "Pan", "pan", None, -1.0, 1.0)

def perc_env(name, t, attack=0.1, comment=None):
    """sustain 0 and release equal to decay, so the shape does not depend on the note's length."""
    el(name, "Envelope", comment, attack=attack, decay=t, sustain=0.0, release=t)

def resonator_drum(p, note, label, lo, mid, hi, t_ms, noise, level, pan):
    gate(p, note)
    perc_env(p + "GlideEnv", tau(t_ms), comment="follows the ring, for the diode pitch glide")
    el(p + "Glide", "Scale", "pitch ratio: 8 % sharp at the strike, falling with the ring", min=1.0, max=1.08)
    el(p + "Pitch", "ControlMultiply", "b is the tuning", b=mid)
    el(p + "Osc", "TwinTBridge", decay=tau(t_ms))
    arc(p + "Gate", "gate", p + "GlideEnv", "gate", True)
    arc(p + "GlideEnv", "out", p + "Glide", "in", True)
    arc(p + "Glide", "out", p + "Pitch", "a", True)
    arc(p + "Pitch", "out", p + "Osc", "frequency", True)
    arc(p + "Gate", "gate", p + "Osc", "trigger", True)
    arc(p + "Gate", "velocity", p + "Osc", "velocity", True)
    src = p + "Osc"
    if noise:
        perc_env(p + "SkinEnv", round(tau(t_ms) * 1.3, 1))
        el(p + "SkinVca", "VCA")
        el(p + "Skin", "Gain", "pink-ish noise, a little longer than the ring", gain=-24.0)
        el(p + "Sum", "Mixer")
        arc("tomNoise", "lp", p + "SkinVca", "in")
        arc(p + "Gate", "gate", p + "SkinEnv", "gate", True)
        arc(p + "SkinEnv", "out", p + "SkinVca", "cv", True)
        arc(p + "SkinVca", "out", p + "Skin", "in")
        # the skin noise takes its level from the velocity too
        vel = vel_hold(p, p + "Skin", None)
        arc(p + "Osc", "out", p + "Sum", "in")
        arc(vel, "out", p + "Sum", "in")
        src = p + "Sum"
    finish(p, src, "out", level, pan, label)
    param("Tune", p + "_tune", p + "Pitch", "b", "hz", lo, hi)

# ---------------------------------------------------------------- shared sources
section("Shared sources",
        "The 808 has one white-noise transistor and one bank of six square",
        "oscillators, shared by every voice that uses them. So does this:",
        "two voices that sound together take the same noise.",
        "Metal frequencies 205.3, 304.4, 369.6, 522.7, 540 and 800 Hz;",
        "the cowbell takes the last two alone.")
el("noise", "Noise", colour=0.0)
el("tomNoise", "StateVariable", "low-passed noise for the toms' skin", cutoff=1500.0, resonance=0.6)
arc("noise", "out", "tomNoise", "in")
for i, f in enumerate([205.3, 304.4, 369.6, 522.7, 540.0, 800.0], 1):
    el(f"metal{i}", "Oscillator", "square" if i == 1 else None, shape=2, frequency=f)
el("metalMix", "Mixer")
for i in range(1, 7):
    arc(f"metal{i}", "out", "metalMix", "in")
el("metal", "Gain", "the sum of six squares, back to the level of one", gain=-15.6)
arc("metalMix", "out", "metal", "in")
el("hiBand", "StateVariable", "the high range of the metal, for the hats and the cymbal",
   cutoff=7100.0, resonance=2.0)
arc("metal", "out", "hiBand", "in")

# ---------------------------------------------------------------- bass drum
section("Bass Drum  (MIDI note 36)",
        "A 56 Hz bridged-T. For about a quarter of a cycle after the",
        "trigger its time constant is halved, so it starts at twice the",
        "pitch: a fast pitch envelope from 2x down to 1x. TONE is a",
        "low-pass on the output, from a dull thump to a click; a little",
        "saturation follows. Decay is the ring's time constant: the",
        "manual's 50 / 300 / 800 ms to a tenth is 2.3 times it.")
gate("bd", 36)
perc_env("bdPitchEnv", 3.0)
el("bdSweep", "Scale", "pitch ratio: 2 at the strike, 1 once it settles", min=1.0, max=2.0)
el("bdPitch", "ControlMultiply", "b is the tuning", b=56.0)
el("bdOsc", "TwinTBridge", "0.84 of the manual's time: the tone filter and saturation lengthen the tail", decay=round(tau(300) * 0.84, 1))
el("bdTone", "Biquad", "TONE", mode=5, frequency=1000.0, q=0.6)
el("bdSat", "Tanh", gain=1.4)
arc("bdGate", "gate", "bdPitchEnv", "gate", True)
arc("bdPitchEnv", "out", "bdSweep", "in", True)
arc("bdSweep", "out", "bdPitch", "a", True)
arc("bdPitch", "out", "bdOsc", "frequency", True)
arc("bdGate", "gate", "bdOsc", "trigger", True)
arc("bdGate", "velocity", "bdOsc", "velocity", True)
arc("bdOsc", "out", "bdTone", "in")
arc("bdTone", "out", "bdSat", "in")
finish("bd", "bdSat", "out", 0.0, 0.0, "Bass Drum")
param("Decay", "bd_decay", "bdOsc", "decay", "ms", 22.0, 350.0)
param("Tune", "bd_tune", "bdPitch", "b", "hz", 45.0, 70.0)
param("Tone", "bd_tone", "bdTone", "frequency", "hz", 200.0, 5000.0)

# ---------------------------------------------------------------- snare
section("Snare Drum  (MIDI note 38)",
        "Two bridged-T networks, 238 Hz and 476 Hz, 60 ms to a tenth.",
        "TONE (VR8) is the level of the upper one against the lower.",
        "SNAPPY (VR9) is the snare wires: noise, high-passed at 1.8 kHz,",
        "through an envelope that falls in three stages.")
gate("sd", 38)
el("sdLow", "TwinTBridge", frequency=238.0, decay=tau(60))
el("sdHigh", "TwinTBridge", frequency=476.0, decay=round(tau(60) * 0.8, 1))
el("sdTone", "Gain", "TONE: the upper head against the lower", gain=-2.0)
el("sdHeads", "Mixer")
for h in ("sdLow", "sdHigh"):
    arc("sdGate", "gate", h, "trigger", True)
    arc("sdGate", "velocity", h, "velocity", True)
el("sdLowLevel", "Gain", gain=-3.0)
arc("sdLow", "out", "sdLowLevel", "in")
arc("sdLowLevel", "out", "sdHeads", "in")
arc("sdHigh", "out", "sdTone", "in")
arc("sdTone", "out", "sdHeads", "in")
el("sdWireHp", "StateVariable", cutoff=1800.0, resonance=0.7)
el("sdWireLp", "StateVariable", cutoff=8000.0, resonance=0.6)
arc("noise", "out", "sdWireHp", "in")
arc("sdWireHp", "hp", "sdWireLp", "in")
for k, (t, w) in enumerate([(6.0, 0.55), (35.0, 0.3), (130.0, 0.15)], 1):
    perc_env(f"sdFall{k}", t)
    el(f"sdFall{k}Level", "Scale", min=0.0, max=w)
    arc("sdGate", "gate", f"sdFall{k}", "gate", True)
    arc(f"sdFall{k}", "out", f"sdFall{k}Level", "in", True)
el("sdFall", "ControlAdd", "the three stages of the snappy envelope")
for k, port in zip((1, 2, 3), "abc"):
    arc(f"sdFall{k}Level", "out", "sdFall", port, True)
el("sdWireVca", "VCA")
el("sdSnappy", "Gain", "SNAPPY", gain=-2.0)
arc("sdWireLp", "lp", "sdWireVca", "in")
arc("sdFall", "out", "sdWireVca", "cv", True)
arc("sdWireVca", "out", "sdSnappy", "in")
vel = vel_hold("sd", "sdSnappy", None)
arc(vel, "out", "sdHeads", "in")
finish("sd", "sdHeads", "out", 0.0, 0.0, "Snare Drum")
param("Tone", "sd_tone", "sdTone", "gain", "db", -18.0, 6.0)
param("Snappy", "sd_snappy", "sdSnappy", "gain", "db", -60.0, 6.0)

# ---------------------------------------------------------------- toms and congas
section("Low, Mid and High Tom  (MIDI notes 41, 43, 50)",
        "Bridged-T networks with diodes: the pitch is about 8 % higher",
        "while the drum is loud and falls as it dies away. A little",
        "low-passed noise, a little longer than the ring, is mixed in.",
        "Tunings are the service manual's low / mid / high; the knob",
        "spans them. Decay to a tenth: 200, 130 and 100 ms.")
resonator_drum("lt", 41, "Low Tom", 80.0, 90.0, 100.0, 200, True, 0.0, -0.4)
resonator_drum("mt", 43, "Mid Tom", 120.0, 135.0, 160.0, 130, True, 0.0, 0.0)
resonator_drum("ht", 50, "High Tom", 165.0, 185.0, 220.0, 100, True, 0.0, 0.4)

section("Low, Mid and High Conga  (MIDI notes 64, 63, 62)",
        "The toms' circuit with no noise, tuned higher and shorter:",
        "decay to a tenth 180, 100 and 80 ms. On the 808 they replace",
        "the toms by a switch; here each has its own note.")
resonator_drum("lc", 64, "Low Conga", 165.0, 185.0, 220.0, 180, False, 0.0, -0.3)
resonator_drum("mc", 63, "Mid Conga", 250.0, 280.0, 310.0, 100, False, 0.0, 0.1)
resonator_drum("hc", 62, "High Conga", 370.0, 400.0, 455.0, 80, False, 0.0, 0.35)

# ---------------------------------------------------------------- rim shot, claves
section("Rim Shot  (MIDI note 37)",
        "Two networks, 455 Hz and 1667 Hz, through the swing-type VCA",
        "(R107/C24), which passes mostly one side of the wave and so",
        "adds many high harmonics. 10 ms to a tenth, high-passed.")
gate("rs", 37)
el("rsLow", "TwinTBridge", frequency=455.0, decay=3.9)
el("rsHigh", "TwinTBridge", frequency=1667.0, decay=3.7)
el("rsLowLevel", "Gain", gain=-3.0)
el("rsSum", "Mixer")
for r in ("rsLow", "rsHigh"):
    arc("rsGate", "gate", r, "trigger", True)
    arc("rsGate", "velocity", r, "velocity", True)
arc("rsLow", "out", "rsLowLevel", "in")
arc("rsLowLevel", "out", "rsSum", "in")
arc("rsHigh", "out", "rsSum", "in")
el("rsSwing", "AsymClip", "one-sided: the negative half is cut almost to nothing",
   drive=1.0, posVf=2.0, negVf=0.05)
el("rsHpf", "StateVariable", cutoff=200.0, resonance=0.7)
arc("rsSum", "out", "rsSwing", "in")
arc("rsSwing", "out", "rsHpf", "in")
finish("rs", "rsHpf", "hp", 0.0, -0.2, "Rim Shot")

section("Claves  (MIDI note 75)",
        "One high-Q bridged-T at 2.5 kHz, 25 ms to a tenth.")
gate("cl", 75)
el("clOsc", "TwinTBridge", frequency=2500.0, decay=tau(25))
arc("clGate", "gate", "clOsc", "trigger", True)
arc("clGate", "velocity", "clOsc", "velocity", True)
finish("cl", "clOsc", "out", 0.0, 0.3, "Claves")

# ---------------------------------------------------------------- clap, maracas
section("Hand Clap  (MIDI note 39)",
        "Noise through the band-pass IC21 into two VCAs: one opened by",
        "a sawtooth that repeats three times in 30 ms (the hands), one",
        "by a 100 ms envelope (the reverb). val:BurstVCA does both at",
        "audio rate.")
gate("cp", 39)
el("cpBpf", "StateVariable", cutoff=1000.0, resonance=1.8)
el("cpBurst", "BurstVCA", count=3, spacing=10.0, curve=3.0, tail=0.45, decay=tau(100))
el("cpLpf", "StateVariable", cutoff=5000.0, resonance=0.7)
arc("noise", "out", "cpBpf", "in")
arc("cpBpf", "bp", "cpBurst", "in")
arc("cpGate", "gate", "cpBurst", "trigger", True)
arc("cpBurst", "out", "cpLpf", "in")
vel = vel_hold("cp", "cpLpf", None, "lp")
finish("cp", vel, "out", 0.0, 0.15, "Hand Clap")

section("Maracas  (MIDI note 70)",
        "Gated noise through the high-pass Q68, 30 ms to a tenth.")
gate("ma", 70)
el("maHpf", "StateVariable", cutoff=5000.0, resonance=0.9)
perc_env("maEnv", tau(30), attack=2.0)
el("maVca", "VCA")
arc("noise", "out", "maHpf", "in")
arc("maHpf", "hp", "maVca", "in")
arc("maGate", "gate", "maEnv", "gate", True)
arc("maEnv", "out", "maVca", "cv", True)
vel = vel_hold("ma", "maVca", None)
finish("ma", vel, "out", 0.0, 0.4, "Maracas")

# ---------------------------------------------------------------- cowbell
section("Cowbell  (MIDI note 56)",
        "The 540 Hz and 800 Hz squares, mixed by the filter IC2. The",
        "envelope drops abruptly just after the attack (R82/C34 with",
        "C9), then falls 50 ms to a tenth.")
gate("cb", 56)
el("cbMix", "Mixer")
arc("metal5", "out", "cbMix", "in")
arc("metal6", "out", "cbMix", "in")
el("cbBpf", "StateVariable", cutoff=2640.0, resonance=1.4)
el("cbLpf", "StateVariable", cutoff=5000.0, resonance=0.7)
arc("cbMix", "out", "cbBpf", "in")
arc("cbBpf", "bp", "cbLpf", "in")
perc_env("cbDrop", 4.0)
perc_env("cbRing", 36.0, comment="0.4 of the strike falls to a tenth of the peak in 50 ms")
el("cbDropLevel", "Scale", min=0.0, max=0.6)
el("cbRingLevel", "Scale", min=0.0, max=0.4)
el("cbEnv", "ControlAdd")
for e in ("cbDrop", "cbRing"):
    arc("cbGate", "gate", e, "gate", True)
    arc(e, "out", e + "Level", "in", True)
arc("cbDropLevel", "out", "cbEnv", "a", True)
arc("cbRingLevel", "out", "cbEnv", "b", True)
el("cbVca", "VCA")
arc("cbLpf", "lp", "cbVca", "in")
arc("cbEnv", "out", "cbVca", "cv", True)
vel = vel_hold("cb", "cbVca", None)
finish("cb", vel, "out", 0.0, -0.3, "Cowbell")

# ---------------------------------------------------------------- cymbal
section("Cymbal  (MIDI note 49)",
        "IC3 splits the metal into a low range (band-pass 3.44 kHz) and",
        "a high range (7.1 kHz). The high range splits again: Q16, the",
        "highest, is short; Q17, lower, has the controllable decay",
        "(350 / 800 / 1200 ms to a tenth). TONE (VR4) is the level of",
        "the low range against the rest.")
gate("cy", 49)
el("cyLowBand", "StateVariable", cutoff=3440.0, resonance=2.0)
el("cyMidHp", "StateVariable", cutoff=5000.0, resonance=0.7)
el("cyTopHp", "StateVariable", cutoff=9000.0, resonance=0.7)
arc("metal", "out", "cyLowBand", "in")
arc("hiBand", "bp", "cyMidHp", "in")
arc("hiBand", "bp", "cyTopHp", "in")
el("cyTone", "Gain", "TONE", gain=-3.0)
arc("cyLowBand", "bp", "cyTone", "in")
el("cyBody", "Mixer", "the low range and Q17 share the long envelope")
arc("cyTone", "out", "cyBody", "in")
arc("cyMidHp", "hp", "cyBody", "in")
perc_env("cyEnv", round(tau(800) * 1.1, 1), attack=0.5)
el("cyBodyVca", "VCA")
arc("cyBody", "out", "cyBodyVca", "in")
arc("cyGate", "gate", "cyEnv", "gate", True)
arc("cyEnv", "out", "cyBodyVca", "cv", True)
perc_env("cyTopEnv", tau(150), attack=0.5)
el("cyTopVca", "VCA")
el("cyTopLevel", "Gain", gain=-4.0)
arc("cyTopHp", "hp", "cyTopVca", "in")
arc("cyGate", "gate", "cyTopEnv", "gate", True)
arc("cyTopEnv", "out", "cyTopVca", "cv", True)
arc("cyTopVca", "out", "cyTopLevel", "in")
el("cySum", "Mixer")
arc("cyBodyVca", "out", "cySum", "in")
arc("cyTopLevel", "out", "cySum", "in")
vel = vel_hold("cy", "cySum", None)
finish("cy", vel, "out", 0.0, 0.25, "Cymbal")
param("Decay", "cy_decay", "cyEnv", "decay", "ms", 150.0, 520.0)
param("Tone", "cy_tone", "cyTone", "gain", "db", -18.0, 6.0)

# ---------------------------------------------------------------- hats
section("Open and Closed Hi-Hat  (MIDI notes 46, 42)",
        "The metal's high range through one more high-pass, shared by",
        "both hats, then a gate each (Q27, Q30). Decay to a tenth: open",
        "90 / 450 / 600 ms, closed 50 ms. A closed hat ends the open hat",
        "(Q23 via R173): a latch holds 1 from the open hat's strike and",
        "drops to 0 at the next strike of either hat, unless the open hat",
        "is still held, and that latch fades the open hat out in 7 ms.")
el("hhHp", "StateVariable", cutoff=6500.0, resonance=0.7)
arc("hiBand", "bp", "hhHp", "in")
gate("ch", 42)
perc_env("chEnv", round(tau(50) * 1.25, 1), attack=0.5)
el("chVca", "VCA")
arc("hhHp", "hp", "chVca", "in")
arc("chGate", "gate", "chEnv", "gate", True)
arc("chEnv", "out", "chVca", "cv", True)
vel = vel_hold("ch", "chVca", None)
finish("ch", vel, "out", 0.0, -0.15, "Closed Hi-Hat")

gate("oh", 46)
perc_env("ohEnv", tau(450), attack=0.5)
el("ohVca", "VCA")
arc("hhHp", "hp", "ohVca", "in")
arc("ohGate", "gate", "ohEnv", "gate", True)
arc("ohEnv", "out", "ohVca", "cv", True)
el("ohStrike", "ControlMax", "a strike of either hat")
el("ohLatch", "SampleHold", "1 from an open strike, 0 from a closed one")
el("ohFade", "Slew", rise=0.0, fall=7.0)
el("ohChoke", "VCA")
arc("ohGate", "gate", "ohStrike", "a", True)
arc("chGate", "gate", "ohStrike", "b", True)
arc("ohStrike", "out", "ohLatch", "trigger", True)
arc("ohGate", "gate", "ohLatch", "in", True)
arc("ohLatch", "out", "ohFade", "in", True)
arc("ohFade", "out", "ohChoke", "cv", True)
arc("ohVca", "out", "ohChoke", "in")
vel = vel_hold("oh", "ohChoke", None)
finish("oh", vel, "out", 0.0, 0.2, "Open Hi-Hat")
param("Decay", "oh_decay", "ohEnv", "decay", "ms", 39.0, 260.0)

# ---------------------------------------------------------------- output
section("Output stage")
el("mix", "Mixer")
el("out", "Output")
arc("mix", "left", "out", "left")
arc("mix", "right", "out", "right")

# ================================================================ levels
LEVELS = {
    "bdLevel": -1.9,
    "sdLevel": -7.5,
    "ltLevel": -3.2,
    "mtLevel": -2.0,
    "htLevel": -3.3,
    "lcLevel": -2.9,
    "mcLevel": -3.5,
    "hcLevel": -3.1,
    "rsLevel": -3.5,
    "clLevel": -6.5,
    "cpLevel": 4.0,
    "maLevel": -12.5,
    "cbLevel": -5.7,
    "cyLevel": -2.5,
    "ohLevel": 2.8,
    "chLevel": 1.7,
}
def fmt(v):
    if isinstance(v, float):
        s = f"{v:.4f}".rstrip("0")
        return s + "0" if s.endswith(".") else s
    return str(v)

VOICES = dict(bd="Bass Drum", sd="Snare", lt="Low Tom", mt="Mid Tom", ht="High Tom", lc="Low Conga",
              mc="Mid Conga", hc="High Conga", rs="Rim Shot", cl="Claves", cp="Hand Clap", ma="Maracas",
              cb="Cowbell", cy="Cymbal", ch="Closed Hi-Hat", oh="Open Hi-Hat")
# ================================================================ write
out = []
w = out.append
w("""# circuits/808.ttl
#
# TR-808 drum voices: bass drum, snare, three toms, three congas, rim shot,
# claves, hand clap, maracas, cowbell, cymbal and open and closed hi-hats, each
# on its own MIDI note, panned into one stereo mix. The analogue rhythm
# machine of early hip hop, electro, Miami bass and trap: a long sine kick,
# a thin ringing snare, a hissing clap and a cowbell of two square waves.
#
# Built from the structure and numbers in ~/github/linux-808 (MECHANICS.md
# and src/synth.rs), which take frequencies, amplitudes and decay times from
# the TR-808 service manual (page 14, "Checking voices") and the voice
# circuits from pages 5 and 6 (https://en.wikipedia.org/wiki/Roland_TR-808).
#
# What the 808 shares, this circuit shares: one white-noise source for the
# snare, toms, clap and maracas, and one bank of six square oscillators for
# the cymbal, the hats and the cowbell. The tuned drums are val:TwinTBridge
# resonators; the clap's three strikes are a val:BurstVCA.
#
# A decay time is given as the service manual gives it, the time for the
# sound to fall to a tenth, and written in the circuit as the time constant
# (2.3 times shorter) that val:Envelope and val:TwinTBridge take.
#
# Velocity scales every voice; the 808's accent is a louder hit. Each drum
# holds the velocity of its strike, so it rings on after a short note.
# Envelopes release as slowly as they decay, so a note's length changes
# nothing.
#
# MIDI note map (General MIDI where the 808 has the sound; the toms on the
# same notes as 909.ttl, so one pattern plays both):
#   36  Bass Drum      41  Low Tom        64  Low Conga      49  Cymbal
#   37  Rim Shot       43  Mid Tom        63  Mid Conga      46  Open Hi-Hat
#   38  Snare Drum     50  High Tom       62  High Conga     42  Closed Hi-Hat
#   39  Hand Clap      75  Claves         70  Maracas        56  Cowbell

@prefix val:   <http://purl.org/stuff/valis/> .
@prefix lv2:   <http://lv2plug.in/ns/lv2core#> .
@prefix units: <http://lv2plug.in/ns/extensions/units#> .
@prefix rdfs:  <http://www.w3.org/2000/01/rdf-schema#> .
@prefix trn:   <http://purl.org/stuff/transmissions/> .
@prefix :      <urn:valis:808#> .

:tr808 a val:Circuit , trn:PluginProfile ;
    trn:role trn:DrumInstrument ;
    trn:accepts trn:Midi ;
    trn:produces trn:Audio ;
    trn:genre "Hip Hop", "Electro", "Trap", "Miami Bass" ;
    rdfs:label "TR-808" ;
    val:element
""")
order = [s[0] for s in sections]
def group(items, key):
    return [(t, [i for i in items if key(i) == t]) for t in order]
eg = [(t, xs) for t, xs in group(elements, lambda e: e[0]) if xs]
for gi, (t, xs) in enumerate(eg):
    w(f"        # {t.split('  ')[0]}\n")
    names = [":" + x[1] for x in xs]
    lines, cur = [], "        "
    for n in names:
        if len(cur) + len(n) + 3 > 110:
            lines.append(cur.rstrip()); cur = "        "
        cur += n + " , "
    lines.append(cur.rstrip())
    body = "\n".join(lines)
    if gi == len(eg) - 1:
        body = body[:-2].rstrip() + " ;"
    w(body + "\n")
w("    val:arc\n")
ag = [(t, xs) for t, xs in group(arcs, lambda a: a[0]) if xs]
for gi, (t, xs) in enumerate(ag):
    w(f"        # {t.split('  ')[0]}\n")
    lines, cur = [], "        "
    for x in xs:
        n = ":" + x[1]
        if len(cur) + len(n) + 3 > 110:
            lines.append(cur.rstrip()); cur = "        "
        cur += n + " , "
    lines.append(cur.rstrip())
    body = "\n".join(lines)
    if gi == len(ag) - 1:
        body = body[:-2].rstrip() + " ."
    w(body + "\n")

bar = "#" * 64
for title, banner in sections:
    w(f"\n{bar}\n# {title:<61}#\n")
    if banner:
        w(f"#{'':<62}#\n")
        import textwrap
        for b in textwrap.wrap(" ".join(banner), 60):
            w(f"# {b:<61}#\n")
    w(f"{bar}\n\n")
    for sec, name, typ, props, comment in elements:
        if sec != title:
            continue
        if name.endswith("Level") and typ == "Gain" and name[:2] + "Level" == name and name in LEVELS:
            props = dict(props, gain=LEVELS[name])
        c = f"   # {comment}" if comment else ""
        if not props:
            w(f":{name} a val:{typ} .{c}\n")
        else:
            ps = " ; ".join(f"val:{k} {fmt(v)}" for k, v in props.items())
            w(f":{name} a val:{typ} ; {ps} .{c}\n")
    xs = [a for a in arcs if a[0] == title]
    if xs:
        w("\n")
    for _, name, s, sp, d, dp, ctl in xs:
        kind = "val:ControlArc" if ctl else "val:Arc"
        w(f"\n:{name} a {kind} ;\n    val:from [ val:node :{s} ; val:port \"{sp}\" ] ;\n"
          f"    val:to   [ val:node :{d} ; val:port \"{dp}\" ] .\n")

w(f"\n{bar}\n# {'Host parameters':<61}#\n{bar}\n")
names = {s[0]: s[0].split("  ")[0] for s in sections}
for slot, (sec, label, sym, target, prop, unit, lo, hi) in enumerate(params):
    u = f"\n    units:unit units:{unit} ;" if unit else ""
    w(f"\n:p{cap(sym.replace('_', ' ').title().replace(' ', ''))} a val:Param ; val:slot {slot} ;\n"
      f"    val:target :{target} ; val:property val:{prop} ;\n"
      f"    lv2:name \"{label}\" ; lv2:symbol \"{sym}\" ; val:section \"{VOICES[sym.split('_')[0]]}\" ;{u}\n"
      f"    lv2:minimum {fmt(float(lo))} ; lv2:maximum {fmt(float(hi))} .\n")
open(OUT, "w").write("".join(out))
print(len(elements), "elements", len(arcs), "arcs", len(params), "params", file=sys.stderr)
