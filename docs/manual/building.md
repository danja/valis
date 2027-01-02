# Building

## Prerequisites

CMake 3.22 or newer, and a C and C++20 compiler. JUCE refuses to configure
unless C is among the project languages, so a C compiler is not optional.

JUCE 9.0.1 is added by `add_subdirectory`; `VALIS_JUCE_DIR` sets the path.

On Debian or Ubuntu, with `JUCE_WEB_BROWSER=0` and `JUCE_USE_CURL=0` set by the
build so neither WebKit nor libcurl is needed:

```sh
sudo apt install \
  build-essential cmake ninja-build pkg-config \
  libasound2-dev libjack-jackd2-dev \
  libfreetype-dev libfontconfig1-dev \
  libx11-dev libxcomposite-dev libxcursor-dev libxext-dev \
  libxinerama-dev libxrandr-dev libxrender-dev libxi-dev \
  libssl-dev
```

`libssl-dev` is optional. Without it CMake warns `OpenSSL not found: building without Freesound` and leaves out
Freesound search and download.

serd and sord are used through `libserd-dev` and `libsord-dev` when pkg-config
finds them, and otherwise fetched and compiled from source. Either way the
build works with no action.

The singing voice for guide vocals ([words](../songs.md#words)) is built from a checkout of
[Downspout](https://github.com/danja/downspout), looked for in `~/github/downspout` or
`VALIS_DOWNSPOUT_DIR`. `./build.sh` stops if there is none, unless the voice is left out:

```sh
git clone https://github.com/danja/downspout ~/github/downspout
```

Dependencies that are fetched (serd, sord, cpp-httplib, ONNX Runtime and the CLAP extensions) are fetched once and kept in `deps/` in the
repository, which git ignores. Every build directory, Debug or Release, then
uses that copy and needs no network. To fetch one again, for instance after
changing its pinned version in `cmake/`, delete its directory in `deps/`. Set
`VALIS_DEPS_DIR` to keep the copies somewhere else, such as a directory shared
between checkouts.

## Building

```sh
./build.sh                     # the Release plugin and tools, with every optional part
VALIS_TESTS=quick ./build.sh   # Debug build and tests without the slow one, then Release
VALIS_TESTS=1 ./build.sh       # every test, then Release
```

To leave a part out, set its variable to `0`, as in `VALIS_WITH_GECKO=0 ./build.sh`:

| Variable | What it builds | What it needs |
|---|---|---|
| `VALIS_WITH_ONNX` | the neural ears of [`valis-shot`](../shot.md) | a download; the models are fetched separately |
| `VALIS_WITH_GECKO` | the singing voice | a Downspout checkout |
| `VALIS_WITH_CLAP` | the [CLAP](https://cleveraudio.org/) plugin | a download |

With CMake alone those three are OFF. Its other options are `VALIS_BUILD_TESTS`, `VALIS_BUILD_PLUGIN`, `VALIS_WITH_MCP`,
`VALIS_WITH_NAM` and `VALIS_WITH_FREESOUND` (all ON), and the paths `VALIS_JUCE_DIR`, `VALIS_NAM_DIR` and `VALIS_DOWNSPOUT_DIR`.

## Running

```sh
./valis                                   # the standalone (see standalone.md)
ctest --test-dir build --output-on-failure
./build/valis_render_artefacts/Debug/valis_render circuits/skream.ttl \
    -o out.wav --tone 100
```

`valis-render` needs no host, no GUI and no audio device, which makes it the
fastest way to hear a change.

## Verifying the plugin formats

```sh
LV2_PATH="$PWD/build/valis_plugin_artefacts/Debug/LV2" lv2ls
LV2_PATH="$PWD/build/valis_plugin_artefacts/Debug/LV2" lv2info urn:valis:valis
```

`lv2info` reports ports but not parameters: JUCE 9 exposes plugin parameters
through the LV2 patch extension rather than as control ports. To see the slots,
read the generated manifest:

```sh
grep -A5 'plug:p00' build/valis_plugin_artefacts/Debug/LV2/Valis.lv2/dsp.ttl
```

### VST3 conformance check

`build.sh` runs the Steinberg [VST3 SDK](https://github.com/steinberg/vst3sdk) validator on the
Release plugin when it finds one. If it cannot, it prints the path it tried and skips the check.
To build the validator once:

```sh
cmake -S ~/VST_SDK/vst3sdk -B ~/VST_SDK/build -DCMAKE_BUILD_TYPE=Release \
      -DSMTG_ENABLE_VSTGUI_SUPPORT=OFF -DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF \
      -DSMTG_ENABLE_VST3_HOSTING_EXAMPLES=OFF -DSMTG_RUN_VST_VALIDATOR=OFF
cmake --build ~/VST_SDK/build --target validator
```

`build.sh` looks for `~/VST_SDK/build/bin/Release/validator`; set `VALIDATOR=/path/to/validator`
to use another copy. To run it by hand:

```sh
~/VST_SDK/build/bin/Release/validator build-release/valis_plugin_artefacts/Release/VST3/Valis.vst3
```

The plugin passes all 47 tests. The "64bit Audio Processing not supported" lines are
informational: Valis processes 32-bit audio only.

## Regenerating the docs

`docs/manual/elements.md` is generated from `vocabs/valis.ttl`, so it cannot
drift from what the plugin offers:

```sh
./scripts/generate-docs.sh
```
