# Element reference

Generated from `vocabs/valis.ttl` by `valis-render --elements`.
Do not edit by hand; run `scripts/generate-docs.sh` instead.

The Filter/Transfer split is memory versus no memory. Linearity is a
separate property: a ladder filter has memory and is nonlinear.

## val:AsymClip

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `drive` | Drive | 1 | 0.1 to 100 |  |
| `posVf` | Positive Vf | 0.3 | 0.01 to 2 | V |
| `negVf` | Negative Vf | 0.6 | 0.01 to 2 | V |

## val:AudioSelect

Linear.

**Audio in**: `a`, `b`, `c`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `select` | Select | 0 | 0 to 2 |  |

## val:Biquad

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `mode` | Mode | 1 | 0 to 5 |  |
| `frequency` | Frequency | 1000 | 20 to 20000 | Hz |
| `gain` | Gain | 0 | -24 to 24 | dB |
| `q` | Q | 0.7071 | 0.1 to 20 |  |

## val:Bow

Nonlinear.

**Audio in**: `drive`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 220 | 20 to 4000 | Hz |
| `pressure` | Pressure | 0.5 | 0 to 1 |  |
| `velocity` | Velocity | 0.4 | 0 to 1 |  |
| `position` | Position | 0.12 | 0.02 to 0.5 |  |
| `damping` | Damping | 0.3 | 0 to 1 |  |

## val:Brass

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 262 | 40 to 3000 | Hz |
| `pressure` | Pressure | 0.5 | 0 to 1 |  |
| `lip` | Lip tension | 0.5 | 0 to 1 |  |
| `breath` | Breath | 0.02 | 0 to 1 |  |
| `damping` | Damping | 0.2 | 0 to 1 |  |

## val:BucketBrigade

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `time` | Time | 300 | 5 to 800 | ms |
| `feedback` | Feedback | 0.3 | 0 to 1.1 |  |
| `bandwidth` | Bandwidth | 0.35 | 0.05 to 1 |  |
| `noise` | Noise | -75 | -120 to -30 | dB |
| `compander` | Compander | 1 | 0 to 1 |  |
| `seed` | Seed | 1 | 0 to 65535 |  |

## val:BurstVCA

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `trigger` | Trigger | 0 | 0 to 1 |  |
| `count` | Strikes | 3 | 1 to 8 |  |
| `spacing` | Spacing | 10 | 1 to 50 | ms |
| `curve` | Curve | 3 | 0 to 10 |  |
| `tail` | Tail | 0.45 | 0 to 1 |  |
| `decay` | Decay | 43 | 1 to 5000 | ms |

## val:Choke

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gate` | Gate | 0 | 0 to 1 |  |
| `choke` | Choke | 0 | 0 to 1 |  |

## val:Chorus

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `rate` | Rate | 0.5 | 0.01 to 10 | Hz |
| `depth` | Depth | 2 | 0 to 3.5 | ms |
| `mix` | Mix | 0.5 | 0 to 1 |  |

## val:Codec

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `bandwidth` | Bandwidth | 12000 | 500 to 24000 | Hz |
| `step` | Step | 3 | 0 to 24 | dB |
| `floor` | Floor | 30 | 0 to 90 | dB |
| `mix` | Mix | 1 | 0 to 1 |  |

## val:CombFilter

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 220 | 10 to 20000 | Hz |
| `feedback` | Feedback | 0.95 | 0 to 0.99 |  |
| `damping` | Damping | 0.1 | 0 to 1 |  |

## val:Compressor

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `threshold` | Threshold | -6 | -60 to 0 | dB |
| `ratio` | Ratio | 4 | 1 to 40 |  |
| `knee` | Knee | 6 | 0 to 24 | dB |
| `attack` | Attack | 5 | 0.01 to 500 | ms |
| `release` | Release | 100 | 1 to 5000 | ms |
| `upward` | Upward | 0 | 0 to 1 |  |
| `boost` | Max boost | 18 | 0 to 60 | dB |
| `liftThreshold` | Lift threshold | -90 | -90 to 0 | dB |

## val:ControlAdd

Linear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `a` | A | 0 | -1e+06 to 1e+06 |  |
| `b` | B | 0 | -1e+06 to 1e+06 |  |
| `c` | C | 0 | -1e+06 to 1e+06 |  |

## val:ControlMax

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `a` | A | -1e+06 | -1e+06 to 1e+06 |  |
| `b` | B | -1e+06 | -1e+06 to 1e+06 |  |
| `c` | C | -1e+06 | -1e+06 to 1e+06 |  |

## val:ControlMultiply

Linear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `a` | A | 0 | -1e+06 to 1e+06 |  |
| `b` | B | 0 | -1e+06 to 1e+06 |  |

## val:Convolver

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `mix` | Mix | 1 | 0 to 1 |  |
| `gain` | Gain | 0 | -48 to 24 | dB |

## val:Crossover

Linear.

**Audio in**: `in`

**Audio out**: `low`, `high`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 1000 | 20 to 20000 | Hz |

## val:Delay

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `time` | Time | 250 | 0 to 5000 | ms |
| `feedback` | Feedback | 0 | 0 to 0.99 |  |

## val:Diode

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `saturationCurrent` | Is | 2.52e-09 | 1e-15 to 0.001 | A |
| `emissionCoefficient` | n | 1.752 | 1 to 2 |  |
| `thermalVoltage` | Vt | 0.02585 | 0.02 to 0.03 | V |

## val:DiodePair

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `saturationCurrent` | Is | 2.52e-09 | 1e-15 to 0.001 |  |
| `emissionCoefficient` | n | 1.752 | 1 to 2 |  |
| `seriesResistance` | Rs | 1000 | 1 to 1e+06 | ohm |

## val:Drift

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `speed` | Speed | 1.5 | 0.01 to 100 |  |
| `amount` | Amount | 1 | 0 to 3000 |  |
| `centre` | Centre | 0 | -1e+06 to 1e+06 |  |
| `seed` | Seed | 1 | 0 to 65535 |  |

## val:DryWet

Linear.

**Audio in**: `dry`, `wet`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `mix` | Mix | 1 | 0 to 1 |  |

## val:Envelope

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `attack` | Attack | 10 | 0.1 to 5000 | ms |
| `decay` | Decay | 200 | 0.1 to 10000 | ms |
| `sustain` | Sustain | 0.7 | 0 to 1 |  |
| `release` | Release | 300 | 0.1 to 10000 | ms |
| `gate` | Gate | -1 | -1 to 1 |  |

## val:EnvelopeFollower

Nonlinear.

**Audio in**: `in`

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `attack` | Attack | 1 | 0.01 to 1000 | ms |
| `release` | Release | 100 | 0.1 to 5000 | ms |
| `mode` | Mode | 0 | 0 to 1 |  |

## val:Expander

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `amount` | Amount | 0 | 0 to 1 |  |
| `threshold` | Threshold | -60 | -140 to 0 | dB |
| `ratio` | Ratio | 2 | 1 to 20 |  |

## val:FMMatrix

FM matrix. Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `detune2` | Detune 2 | 0 | -100 to 100 | ct |
| `level2` | Level 2 | 99 | 0 to 99 |  |
| `amp2` | Amp 2 | 1 | 0 to 1 |  |
| `carrier2` | Carrier 2 | 0 | 0 to 1 |  |
| `ratio3` | Ratio 3 | 1 | 0 to 32 |  |
| `detune3` | Detune 3 | 0 | -100 to 100 | ct |
| `level3` | Level 3 | 99 | 0 to 99 |  |
| `amp3` | Amp 3 | 1 | 0 to 1 |  |
| `carrier3` | Carrier 3 | 0 | 0 to 1 |  |
| `ratio4` | Ratio 4 | 1 | 0 to 32 |  |
| `detune4` | Detune 4 | 0 | -100 to 100 | ct |
| `level4` | Level 4 | 99 | 0 to 99 |  |
| `amp4` | Amp 4 | 1 | 0 to 1 |  |
| `carrier4` | Carrier 4 | 0 | 0 to 1 |  |
| `ratio5` | Ratio 5 | 1 | 0 to 32 |  |
| `detune5` | Detune 5 | 0 | -100 to 100 | ct |
| `level5` | Level 5 | 99 | 0 to 99 |  |
| `amp5` | Amp 5 | 1 | 0 to 1 |  |
| `carrier5` | Carrier 5 | 0 | 0 to 1 |  |
| `ratio6` | Ratio 6 | 1 | 0 to 32 |  |
| `detune6` | Detune 6 | 0 | -100 to 100 | ct |
| `level6` | Level 6 | 99 | 0 to 99 |  |
| `amp6` | Amp 6 | 1 | 0 to 1 |  |
| `carrier6` | Carrier 6 | 0 | 0 to 1 |  |
| `m11` | Feedback 1 | 0 | 0 to 7 |  |
| `m12` | 2 to 1 | 0 | 0 to 1 |  |
| `m13` | 3 to 1 | 0 | 0 to 1 |  |
| `m14` | 4 to 1 | 0 | 0 to 1 |  |
| `m15` | 5 to 1 | 0 | 0 to 1 |  |
| `m16` | 6 to 1 | 0 | 0 to 1 |  |
| `m21` | 1 to 2 | 0 | 0 to 1 |  |
| `m22` | Feedback 2 | 0 | 0 to 7 |  |
| `m23` | 3 to 2 | 0 | 0 to 1 |  |
| `m24` | 4 to 2 | 0 | 0 to 1 |  |
| `m25` | 5 to 2 | 0 | 0 to 1 |  |
| `m26` | 6 to 2 | 0 | 0 to 1 |  |
| `m31` | 1 to 3 | 0 | 0 to 1 |  |
| `m32` | 2 to 3 | 0 | 0 to 1 |  |
| `m33` | Feedback 3 | 0 | 0 to 7 |  |
| `m34` | 4 to 3 | 0 | 0 to 1 |  |
| `m35` | 5 to 3 | 0 | 0 to 1 |  |
| `m36` | 6 to 3 | 0 | 0 to 1 |  |
| `m41` | 1 to 4 | 0 | 0 to 1 |  |
| `m42` | 2 to 4 | 0 | 0 to 1 |  |
| `m43` | 3 to 4 | 0 | 0 to 1 |  |
| `m44` | Feedback 4 | 0 | 0 to 7 |  |
| `m45` | 5 to 4 | 0 | 0 to 1 |  |
| `m46` | 6 to 4 | 0 | 0 to 1 |  |
| `m51` | 1 to 5 | 0 | 0 to 1 |  |
| `m52` | 2 to 5 | 0 | 0 to 1 |  |
| `m53` | 3 to 5 | 0 | 0 to 1 |  |
| `m54` | 4 to 5 | 0 | 0 to 1 |  |
| `m55` | Feedback 5 | 0 | 0 to 7 |  |
| `m56` | 6 to 5 | 0 | 0 to 1 |  |
| `m61` | 1 to 6 | 0 | 0 to 1 |  |
| `m62` | 2 to 6 | 0 | 0 to 1 |  |
| `m63` | 3 to 6 | 0 | 0 to 1 |  |
| `m64` | 4 to 6 | 0 | 0 to 1 |  |
| `m65` | 5 to 6 | 0 | 0 to 1 |  |
| `m66` | Feedback 6 | 0 | 0 to 7 |  |
| `frequency` | Frequency | 440 | 0.01 to 20000 | Hz |
| `depth` | Depth | 12.5664 | 0 to 50 |  |
| `algorithm` | Algorithm | 0 | 0 to 32 |  |
| `feedback` | Feedback | 0 | 0 to 7 |  |
| `ratio1` | Ratio 1 | 1 | 0 to 32 |  |
| `detune1` | Detune 1 | 0 | -100 to 100 | ct |
| `level1` | Level 1 | 99 | 0 to 99 |  |
| `amp1` | Amp 1 | 1 | 0 to 1 |  |
| `carrier1` | Carrier 1 | 0 | 0 to 1 |  |
| `ratio2` | Ratio 2 | 1 | 0 to 32 |  |

## val:FMOperator

FM operator. Nonlinear.

**Audio in**: `pm`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 440 | 0.01 to 20000 | Hz |
| `ratio` | Ratio | 1 | 0 to 32 |  |
| `fixed` | Fixed | 0 | 0 to 10000 | Hz |
| `detune` | Detune | 0 | -100 to 100 | ct |
| `level` | Level | 99 | 0 to 99 |  |
| `amp` | Amp | 1 | 0 to 1 |  |
| `depth` | Depth | 12.5664 | 0 to 50 |  |
| `feedback` | Feedback | 0 | 0 to 7 |  |

## val:Flanger

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `rate` | Rate | 0.5 | 0.01 to 10 | Hz |
| `depth` | Depth | 2 | 0 to 4 | ms |
| `feedback` | Feedback | 0.5 | -0.95 to 0.95 |  |
| `mix` | Mix | 0.5 | 0 to 1 |  |

## val:Flute

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 440 | 20 to 5000 | Hz |
| `pressure` | Pressure | 0 | 0 to 1 |  |
| `offset` | Offset | 0.65 | 0 to 1 |  |
| `breath` | Breath | 0.05 | 0 to 1 |  |
| `jet` | Jet | 0.5 | 0.35 to 0.65 |  |
| `damping` | Damping | 0.3 | 0 to 1 |  |

## val:Fold

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gain` | Gain | 1 | 0.1 to 20 |  |

## val:FreeModalBank

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `tune` | Tune | 1 | 0.25 to 4 |  |
| `decay` | Decay | 1 | 0.1 to 10 |  |
| `size` | Size | 0 | 0 to 1 |  |

## val:FreqAnalyzer

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Control out**: `low`, `mid`, `high`, `centroid`

## val:FreqShifter

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `shift` | Shift | 0 | -2000 to 2000 | Hz |
| `feedback` | Feedback | 0 | 0 to 0.95 |  |
| `mix` | Mix | 1 | 0 to 1 |  |

## val:Gain

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gain` | Gain | 0 | -60 to 24 | dB |

## val:Glottal

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `shape` | Shape | 0 | 0 to 6 |  |
| `open` | Open quotient | 0.6 | 0.05 to 1 |  |
| `skew` | Speed quotient | 2 | 0.5 to 6 |  |
| `rd` | Rd | 1 | 0.3 to 2.7 |  |
| `breath` | Breath | 0 | 0 to 1 |  |
| `jitter` | Jitter | 0 | 0 to 0.2 |  |
| `shimmer` | Shimmer | 0 | 0 to 1 |  |
| `tilt` | Tilt | 0 | 0 to 1 |  |
| `frequency` | Frequency | 220 | 0.01 to 20000 | Hz |

## val:GrainBuffer

Nonlinear.

**Audio in**: `in`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `freeze` | Freeze | 0 | 0 to 1 |  |

## val:GrainCloud

Nonlinear.

**Audio out**: `out`, `left`, `right`

**Control out**: `grains`, `onset`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `position` | Position | 0 | 0 to 1 |  |
| `size` | Size | 120 | 1 to 2000 | ms |
| `density` | Density | 20 | 0.01 to 200 | Hz |
| `pitch` | Pitch | 0 | -48 to 48 |  |
| `spray` | Spray | 0 | 0 to 1 |  |
| `jitter` | Jitter | 0 | 0 to 1 |  |
| `pitchJitter` | Pitch Jitter | 0 | 0 to 24 |  |
| `shape` | Shape | 0.5 | 0 to 1 |  |
| `spread` | Spread | 0.5 | 0 to 1 |  |
| `reverse` | Reverse | 0 | 0 to 1 |  |
| `scan` | Scan | 0 | -4 to 4 |  |
| `trigger` | Trigger | -1 | -1 to 1 |  |
| `sizeJitter` | Size jitter | 0 | 0 to 1 |  |
| `curve` | Curve | 0 | 0 to 1 |  |
| `range` | Range | 0 | 0 to 24 |  |
| `direction` | Direction | 2 | 0 to 2 |  |
| `scale` | Scale | 1 | 0 to 6 |  |
| `seed` | Seed | 0 | 0 to 65535 |  |

## val:Granulator

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`, `left`, `right`

**Control out**: `grains`, `onset`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `position` | Position | 0 | 0 to 1 |  |
| `size` | Size | 120 | 1 to 2000 | ms |
| `density` | Density | 20 | 0.01 to 200 | Hz |
| `pitch` | Pitch | 0 | -48 to 48 |  |
| `spray` | Spray | 0 | 0 to 1 |  |
| `jitter` | Jitter | 0 | 0 to 1 |  |
| `pitchJitter` | Pitch Jitter | 0 | 0 to 24 |  |
| `shape` | Shape | 0.5 | 0 to 1 |  |
| `spread` | Spread | 0.5 | 0 to 1 |  |
| `reverse` | Reverse | 0 | 0 to 1 |  |
| `scan` | Scan | 0 | -4 to 4 |  |
| `freeze` | Freeze | 0 | 0 to 1 |  |
| `trigger` | Trigger | -1 | -1 to 1 |  |
| `sizeJitter` | Size jitter | 0 | 0 to 1 |  |
| `curve` | Curve | 0 | 0 to 1 |  |
| `range` | Range | 0 | 0 to 24 |  |
| `direction` | Direction | 2 | 0 to 2 |  |
| `scale` | Scale | 1 | 0 to 6 |  |
| `seed` | Seed | 0 | 0 to 65535 |  |

## val:HardClip

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `threshold` | Threshold | 1 | 0.01 to 2 |  |

## val:Input

Linear.

**Audio out**: `out`, `left`, `right`

## val:LFO

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `rate` | Rate | 2 | 0.01 to 100 | Hz |
| `shape` | Shape | 0 | 0 to 5 |  |
| `retrigger` | Retrigger | 0 | 0 to 1 |  |
| `sync` | Sync | 0 | 0 to 64 |  |

## val:LPC

Nonlinear.

**Audio in**: `in`, `carrier`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `order` | Order | 16 | 2 to 32 |  |
| `mix` | Mix | 1 | 0 to 1 |  |

## val:Ladder

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `cutoff` | Cutoff | 1000 | 20 to 20000 | Hz |
| `resonance` | Resonance | 0 | 0 to 1 |  |
| `drive` | Drive | 1 | 1 to 20 |  |

## val:Limiter

Nonlinear.

**Audio in**: `in`, `link`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `ceiling` | Ceiling | -0.3 | -24 to 0 | dB |
| `release` | Release | 60 | 1 to 1000 | ms |

## val:Mallet

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `trigger` | Trigger | -1 | -1 to 1 |  |
| `velocity` | Velocity | -1 | -1 to 1 |  |
| `contact` | Contact | 0.1 | 0.02 to 20 | ms |
| `touch` | Touch | 0.5 | 0 to 1 |  |

## val:MidiCC

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `controller` | Controller | 1 | 0 to 127 |  |
| `initial` | Initial | 0 | 0 to 1 |  |

## val:MidiInterval

Nonlinear.

**Control out**: `semitones`, `ratio`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `root` | Root | 60 | 0 to 127 |  |

## val:MidiPitch

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `reference` | Reference A | 440 | 400 to 480 | Hz |
| `root` | Root | 69 | 0 to 127 |  |

## val:MidiVelocity

Nonlinear.

**Control out**: `out`

## val:Mixer

Linear.

**Audio in**: `in`, `left`, `right`

**Audio out**: `out`, `left`, `right`

## val:ModalBank

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 220 | 20 to 5000 | Hz |
| `decay` | Decay | 1 | 0.05 to 10 | s |
| `brightness` | Brightness | 0.5 | 0 to 1 |  |
| `mode` | Mode | 0 | 0 to 3 |  |

## val:NamModel

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `input` | Input | 0 | -24 to 24 | dB |
| `output` | Output | 0 | -24 to 24 | dB |
| `bypass` | Bypass | 0 | 0 to 1 |  |

## val:Noise

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `colour` | Colour | 0 | 0 to 1 |  |

## val:NoteGate

Nonlinear.

**Control out**: `gate`, `velocity`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `note` | Note | 60 | 0 to 127 |  |

## val:NoteOut

Nonlinear.

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gate` | Gate | 0 | 0 to 1 |  |
| `pitch` | Pitch | 440 | 8 to 12544 | Hz |
| `velocity` | Velocity | 0.8 | 0 to 1 |  |
| `channel` | Channel | 1 | 1 to 16 |  |

## val:OctaveDivider

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `division` | Octaves down | 0 | 0 to 1 |  |
| `hysteresis` | Hysteresis | 0.25 | 0.02 to 0.9 |  |
| `dry` | Dry | 0 | 0 to 1 |  |
| `wet` | Wet | 1 | 0 to 1 |  |

## val:OnePole

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `cutoff` | Cutoff | 1000 | 20 to 20000 | Hz |
| `mode` | Mode | 0 | 0 to 2 |  |

## val:Oscillator

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 440 | 0.01 to 20000 | Hz |
| `shape` | Shape | 0 | 0 to 3 |  |

## val:Oscilloscope

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Control out**: `peak`, `rms`, `frequency`

## val:Output

Linear.

**Audio in**: `in`, `left`, `right`

## val:Pan

Linear.

**Audio in**: `in`

**Audio out**: `out`, `left`, `right`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `pan` | Pan | 0 | -1 to 1 |  |

## val:Partials

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `tune` | Tune | 0 | -24 to 24 |  |
| `speed` | Speed | 1 | 0.1 to 8 |  |
| `brightness` | Brightness | 0 | -12 to 12 |  |
| `noise` | Noise | 1 | 0 to 4 |  |
| `vary` | Vary | 0.3 | 0 to 1 |  |
| `velocity` | Velocity | 1 | 0 to 1 |  |
| `keytrack` | Key track | 1 | 0 to 1 |  |
| `mono` | Mono | 0 | 0 to 1 |  |
| `oneshot` | One shot | 1 | 0 to 1 |  |
| `release` | Release | 60 | 1 to 5000 | ms |
| `repeat` | Repeat | 0 | 0 to 1 |  |
| `gap` | Gap | 300 | 0 to 10000 | ms |
| `seed` | Seed | 1 | 0 to 65535 |  |

## val:Phaser

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `rate` | Rate | 0.5 | 0.01 to 10 | Hz |
| `depth` | Depth | 0.7 | 0 to 1 |  |
| `feedback` | Feedback | 0.5 | 0 to 0.9 |  |
| `mix` | Mix | 0.5 | 0 to 1 |  |

## val:PitchShift

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `pitch` | Pitch | 0 | -24 to 24 |  |
| `mix` | Mix | 1 | 0 to 1 |  |
| `align` | Align | 0 | 0 to 1 |  |

## val:PitchTracker

Nonlinear.

**Audio in**: `in`

**Control out**: `frequency`, `note`, `voiced`, `clarity`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `low` | Lowest | 50 | 40 to 2000 | Hz |
| `high` | Highest | 1500 | 100 to 4000 | Hz |
| `threshold` | Threshold | 0.15 | 0.02 to 0.6 |  |
| `floor` | Floor | -60 | -120 to 0 | dB |

## val:Pluck

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `trigger` | Trigger | -1 | -1 to 1 |  |
| `velocity` | Velocity | -1 | -1 to 1 |  |
| `frequency` | Frequency | 220 | 40 to 5000 | Hz |
| `position` | Position | 0.2 | 0.04 to 0.5 |  |
| `hardness` | Hardness | 0.5 | 0 to 1 |  |

## val:Quantise

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `in` | In | 0 | -96 to 96 |  |
| `root` | Root | 0 | 0 to 11 |  |
| `scale` | Scale | 4 | 0 to 7 |  |

## val:RateLevelEnvelope

Rate and level envelope. Nonlinear.

**Control out**: `out`, `ratio`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `ratescale` | Rate scaling | 0 | 0 to 7 |  |
| `breakpoint` | Level breakpoint | 60 | 0 to 127 |  |
| `leftdepth` | Left depth | 0 | -99 to 99 |  |
| `rightdepth` | Right depth | 0 | -99 to 99 |  |
| `pitchrange` | Pitch range | 0 | 0 to 4 | oct |
| `r1` | Rate 1 | 99 | 0 to 99 |  |
| `r2` | Rate 2 | 99 | 0 to 99 |  |
| `r3` | Rate 3 | 99 | 0 to 99 |  |
| `r4` | Rate 4 | 99 | 0 to 99 |  |
| `l1` | Level 1 | 99 | 0 to 99 |  |
| `l2` | Level 2 | 99 | 0 to 99 |  |
| `l3` | Level 3 | 99 | 0 to 99 |  |
| `l4` | Level 4 | 0 | 0 to 99 |  |
| `velocity` | Velocity | 1 | 0 to 1 |  |
| `velsens` | Velocity sensitivity | 0 | 0 to 7 |  |
| `gate` | Gate | -1 | -1 to 1 |  |

## val:Redux

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `bits` | Bits | 8 | 1 to 24 |  |
| `downsample` | Downsample | 4 | 1 to 64 |  |
| `jitter` | Jitter | 0 | 0 to 1 |  |

## val:Reed

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 220 | 20 to 5000 | Hz |
| `pressure` | Pressure | 0.5 | 0 to 1 |  |
| `stiffness` | Stiffness | 0.5 | 0 to 1 |  |
| `breath` | Breath | 0.02 | 0 to 1 |  |
| `damping` | Damping | 0.2 | 0 to 1 |  |

## val:Reverb

Linear.

**Audio in**: `in`

**Audio out**: `out`, `right`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `size` | Size | 1 | 0.1 to 2 |  |
| `decay` | Decay | 2 | 0.1 to 20 | s |
| `damping` | Damping | 0.3 | 0 to 1 |  |
| `mix` | Mix | 0.3 | 0 to 1 |  |
| `movement` | Movement | 0 | 0 to 2 | ms |

## val:RingModulator

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 440 | 0.1 to 10000 | Hz |
| `mix` | Mix | 1 | 0 to 1 |  |

## val:SampleHold

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `in` | In | 0 | -1e+06 to 1e+06 |  |
| `trigger` | Trigger | 0 | 0 to 1 |  |

## val:SampleLoad

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `speed` | Speed | 1 | -4 to 4 |  |
| `start` | Start | 0 | 0 to 1 |  |
| `loop` | Loop | 1 | 0 to 1 |  |
| `trigger` | Trigger | -1 | -1 to 1 |  |
| `choke` | Choke | 0 | 0 to 1 |  |

## val:Sampler

Nonlinear.

**Audio out**: `out`, `left`, `right`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gain` | Gain | 0 | -60 to 24 | dB |
| `tune` | Tune | 0 | -24 to 24 |  |
| `attack` | Attack | 0 | 0 to 2000 | ms |
| `release` | Release | 30 | 0 to 5000 | ms |
| `velocity` | Velocity | 1 | 0 to 1 |  |
| `loop` | Loop | 1 | 0 to 1 |  |
| `keytrack` | Key track | 1 | 0 to 1 |  |
| `oneshot` | One shot | 0 | 0 to 1 |  |
| `choke` | Choke | 0 | 0 to 1 |  |

## val:Scale

Linear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `in` | In | 0 | 0 to 1 |  |
| `min` | Min | 0 | -1e+06 to 1e+06 |  |
| `max` | Max | 1 | -1e+06 to 1e+06 |  |

## val:Select

Linear.

**Control out**: `out`, `thru`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `a` | A | 0 | -1e+06 to 1e+06 |  |
| `b` | B | 1 | -1e+06 to 1e+06 |  |
| `select` | Select | 0 | 0 to 1 |  |

## val:Shaker

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `trigger` | Trigger | -1 | -1 to 1 |  |
| `velocity` | Velocity | -1 | -1 to 1 |  |
| `particles` | Particles | 40 | 1 to 400 |  |
| `shake` | Shake decay | 120 | 5 to 4000 | ms |
| `sound` | Grain decay | 4 | 0.2 to 200 | ms |
| `frequency` | Shell frequency | 3200 | 200 to 12000 | Hz |
| `resonance` | Shell resonance | 3 | 0.5 to 30 |  |
| `regularity` | Regularity | 0 | 0 to 1 |  |
| `scrape` | Scrape rate | 40 | 1 to 400 | Hz |

## val:SignalGenerator

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 440 | 1 to 20000 | Hz |
| `amplitude` | Amplitude | 0.5 | 0 to 1 |  |
| `shape` | Shape | 0 | 0 to 5 |  |

## val:SinArcTan

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gain` | Gain | 1 | 0.1 to 100 |  |

## val:Slew

Linear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `in` | In | 0 | -1e+06 to 1e+06 |  |
| `rise` | Rise | 50 | 0 to 10000 | ms |
| `fall` | Fall | 50 | 0 to 10000 | ms |

## val:SoftSine

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gain` | Gain | 1 | 0.1 to 100 |  |

## val:SpectralDelay

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `time` | Time | 200 | 0 to 1000 | ms |
| `spread` | Spread | 0.5 | -1 to 1 |  |
| `feedback` | Feedback | 0.3 | 0 to 0.95 |  |
| `mix` | Mix | 0.5 | 0 to 1 |  |

## val:SpectralGate

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `threshold` | Threshold | -60 | -120 to 0 | dB |

## val:SpringTank

Spring tank. Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `size` | Tank size | 1 | 0.5 to 1.6 |  |
| `feedback` | Feedback | 0.82 | 0 to 0.94 |  |
| `damping` | Damping | 0.4 | 0 to 1 |  |

## val:StateVariable

Linear.

**Audio in**: `in`

**Audio out**: `lp`, `bp`, `hp`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `cutoff` | Cutoff | 1000 | 20 to 20000 | Hz |
| `resonance` | Resonance | 0.7071 | 0.05 to 20 |  |
| `drive` | Drive | 1 | 1 to 20 |  |

## val:StepSequencer

Nonlinear.

**Control out**: `gate`, `note`, `pitch`, `step`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `division` | Division | 0.25 | 0.015625 to 16 |  |
| `gatelength` | Gate length | 0.5 | 0.01 to 1 |  |
| `transpose` | Transpose | 0 | -48 to 48 | semi |

## val:StiffString

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 220 | 10 to 20000 | Hz |
| `feedback` | Feedback | 0.95 | 0 to 0.9999 |  |
| `damping` | Damping | 0.1 | 0 to 1 |  |
| `dispersion` | Dispersion | 0.1 | 0 to 1 |  |

## val:Tanh

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `gain` | Gain | 1 | 0.1 to 100 |  |

## val:Tape

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `drive` | Drive | 6 | 0 to 30 | dB |
| `bump` | Bump | 3 | 0 to 12 | dB |
| `wow` | Wow | 0.3 | 0 to 1 |  |
| `flutter` | Flutter | 0.2 | 0 to 1 |  |
| `hf` | High cut | 14000 | 1000 to 20000 | Hz |
| `hiss` | Hiss | -80 | -120 to -20 | dB |
| `seed` | Seed | 1 | 0 to 65535 |  |

## val:TapeEcho

Tape echo. Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `sync` | Sync | 1 | 0 to 1 |  |
| `division` | Division | 3 | 0 to 7 |  |
| `time` | Free time | 320 | 40 to 2000 | ms |
| `feedback` | Feedback | 0.52 | 0 to 1.08 |  |
| `drive` | Tape drive | 9 | 0 to 30 | dB |
| `wow` | Wow | 0.32 | 0 to 1 |  |
| `flutter` | Flutter | 0.18 | 0 to 1 |  |
| `lowCut` | Low cut | 95 | 20 to 600 | Hz |
| `hf` | High cut | 5200 | 1000 to 16000 | Hz |

## val:TimeStretch

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `speed` | Speed | 1 | 0 to 4 |  |
| `pitch` | Pitch | 0 | -24 to 24 | semi |
| `formant` | Keep formants | 0 | 0 to 1 |  |
| `loop` | Loop | 1 | 0 to 1 |  |
| `start` | Start | 0 | 0 to 1 |  |
| `trigger` | Trigger | -1 | -1 to 1 |  |

## val:ToneStack

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `treble` | Treble | 0.5 | 0 to 1 |  |
| `middle` | Middle | 0.5 | 0 to 1 |  |
| `bass` | Bass | 0.5 | 0 to 1 |  |

## val:Transport

Nonlinear.

**Control out**: `playing`, `tempo`, `phase`, `trigger`, `rate`, `period`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `division` | Division | 1 | 0.015625 to 64 |  |

## val:Triode

Nonlinear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `mu` | mu | 100 | 1 to 250 |  |
| `bias` | Bias | -1.5 | -10 to 0 | V |

## val:TwinTBridge

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 55 | 10 to 5000 | Hz |
| `decay` | Decay | 500 | 1 to 5000 | ms |
| `trigger` | Trigger | -1 | -1 to 1 |  |
| `velocity` | Velocity | -1 | -1 to 1 |  |

## val:UnitDelay

Linear.

**Audio in**: `in`

**Audio out**: `out`

## val:VCA

Linear.

**Audio in**: `in`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `cv` | CV | 1 | 0 to 1 |  |

## val:Vary

Nonlinear.

**Control out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `trigger` | Trigger | 0 | 0 to 1 |  |
| `min` | Min | 0 | -1e+06 to 1e+06 |  |
| `max` | Max | 1 | -1e+06 to 1e+06 |  |
| `probability` | Probability | 1 | 0 to 1 |  |
| `steps` | Steps | 0 | 0 to 64 |  |
| `seed` | Seed | 1 | 0 to 65535 |  |

## val:Vocoder

Nonlinear.

**Audio in**: `in`, `carrier`

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `bands` | Bands | 16 | 2 to 32 |  |
| `low` | Low | 100 | 20 to 2000 | Hz |
| `high` | High | 8000 | 500 to 20000 | Hz |
| `attack` | Attack | 5 | 0.1 to 100 | ms |
| `release` | Release | 30 | 1 to 500 | ms |
| `mix` | Mix | 1 | 0 to 1 |  |

## val:Wavetable

Nonlinear.

**Audio out**: `out`

**Controls**

| symbol | name | default | range | unit |
|---|---|---|---|---|
| `frequency` | Frequency | 220 | 0.01 to 20000 | Hz |
| `position` | Position | 0 | 0 to 1 |  |
| `set` | Set | 0 | 0 to 2 |  |

