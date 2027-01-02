#!/usr/bin/env bash
# build.sh - the one-command build. Each stage echoes a heading before it runs.
# By default it builds the Release plugin and tools; set VALIS_TESTS to build and run the Debug tests as well.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT_DIR"

JOBS="${JOBS:-$(nproc)}"

# Everything is built unless it is turned off: 0 leaves a part out, for a machine that lacks what it needs.
#   VALIS_WITH_ONNX   the neural ears of valis-shot (listen, sounds_like). The first configure downloads ONNX Runtime, pinned and
#                     checksummed. The model weights are not part of the build: scripts/shot/fetch-models.sh
#   VALIS_WITH_GECKO  the singing voice of a song (val:singer), from a Downspout checkout: ~/github/downspout or VALIS_DOWNSPOUT_DIR
#   VALIS_WITH_CLAP   the CLAP plugin. The first configure downloads clap-juce-extensions
# CMake's own defaults for these stay OFF.
flag() {
  case "${!1:-1}" in
    0) echo OFF ;;
    1) echo ON ;;
    *) echo "$1 must be 0 or 1 (got '${!1}')" >&2; return 2 ;;
  esac
}
ONNX_FLAG=$(flag VALIS_WITH_ONNX)
GECKO_FLAG=$(flag VALIS_WITH_GECKO)
CLAP_FLAG=$(flag VALIS_WITH_CLAP)

DOWNSPOUT="${VALIS_DOWNSPOUT_DIR:-$HOME/github/downspout}"
if [[ "$GECKO_FLAG" == ON && ! -f "$DOWNSPOUT/plugins/sam/cmake/Gecko.cmake" ]]; then
  echo "The singing voice needs a Downspout checkout with plugins/sam/cmake/Gecko.cmake, and $DOWNSPOUT has none." >&2
  echo "Clone or update https://github.com/danja/downspout there, set VALIS_DOWNSPOUT_DIR, or leave the voice out with VALIS_WITH_GECKO=0." >&2
  exit 2
fi
OPTIONS=(-DVALIS_WITH_ONNX=$ONNX_FLAG -DVALIS_WITH_GECKO=$GECKO_FLAG "-DVALIS_DOWNSPOUT_DIR=$DOWNSPOUT")

# Tests are opt-in: the full Debug suite takes about five minutes, most of it one test (label "slow").
#   VALIS_TESTS=1 ./build.sh       Debug build with tests, all tests, then the Release build
#   VALIS_TESTS=quick ./build.sh   the same, without the tests labelled "slow"
case "${VALIS_TESTS:-0}" in
  0) ;;
  1|quick)
    echo
    echo "==> Default build (core + plugin + tests)"
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DVALIS_BUILD_TESTS=ON \
          "${OPTIONS[@]}"
    cmake --build build --parallel "$JOBS"

    echo
    echo "==> Unit tests"
    if [[ "$VALIS_TESTS" == "quick" ]]; then
      ctest --test-dir build --output-on-failure --parallel "$JOBS" -LE slow
    else
      ctest --test-dir build --output-on-failure --parallel "$JOBS"
    fi
    ;;
  *) echo "VALIS_TESTS must be 0, 1 or quick (got '$VALIS_TESTS')" >&2; exit 2 ;;
esac

echo
echo "==> Release plugin (Standalone, VST3, LV2, CLAP) and tools"
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DVALIS_BUILD_TESTS=OFF \
      -DVALIS_WITH_CLAP=$CLAP_FLAG "${OPTIONS[@]}"
cmake --build build-release --parallel "$JOBS"

VALIDATOR="${VALIDATOR:-$HOME/VST_SDK/build/bin/Release/validator}"
if [[ -x "$VALIDATOR" ]]; then
  echo
  echo "==> VST3 conformance check"
  "$VALIDATOR" build-release/valis_plugin_artefacts/Release/VST3/Valis.vst3
else
  echo
  if [[ -L "$VALIDATOR" && ! -e "$VALIDATOR" ]]; then
    why="a symlink that is broken (is the drive mounted?)"
  elif [[ -e "$VALIDATOR" ]]; then
    why="the file exists but is not executable"
  elif [[ ! -d "$(dirname "$VALIDATOR")" ]]; then
    why="directory $(dirname "$VALIDATOR") does not exist: the SDK is not built there"
  else
    why="no such file"
  fi
  echo "==> VST3 conformance check (skipped: tried $VALIDATOR, $why)"
  echo "    Build the SDK's validator and set VALIDATOR=/path/to/validator to enable it."
fi

echo
echo "Build complete. Launch with ./valis"
