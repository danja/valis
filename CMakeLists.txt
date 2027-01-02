# CMakeLists.txt
cmake_minimum_required(VERSION 3.22)

# JUCE fatal-errors unless C is among the project languages.
project(valis VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

option(VALIS_BUILD_TESTS  "Build unit tests"                 ON)
option(VALIS_BUILD_PLUGIN "Build the JUCE plugin targets"    ON)
option(VALIS_WITH_MCP     "Build the in-process MCP server"  ON)
option(VALIS_WITH_CLAP    "Also build the CLAP format"       OFF)
option(VALIS_WITH_NAM     "Build val:NamModel against NeuralAmpModelerCore" ON)
option(VALIS_WITH_FREESOUND "Search and fetch sounds from freesound.org (needs OpenSSL)" ON)
option(VALIS_WITH_GECKO   "Build the singing voice of a song (val:singer) from a Downspout checkout" OFF)
option(VALIS_WITH_ONNX    "Build the neural ears (CLAP, AST) of valis-shot against ONNX Runtime" OFF)
set(VALIS_JUCE_DIR "/home/danny/github/JUCE" CACHE PATH "Path to the JUCE checkout")

include(FindOrFetchSerd)

if(VALIS_WITH_FREESOUND)
  find_package(OpenSSL)
  if(NOT OpenSSL_FOUND)
    message(WARNING "OpenSSL not found: building without Freesound")
    set(VALIS_WITH_FREESOUND OFF)
  endif()
endif()

if(VALIS_WITH_MCP OR VALIS_WITH_FREESOUND)
  include(FindOrFetchHttplib)
endif()

if(NOT TARGET juce::juce_core)
  add_subdirectory(${VALIS_JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
endif()

# --------------------------------------------------------------------------
# valis_core - RDF, model, compiler, DSP, engine, ops.
# Links juce_dsp but no GUI module, so every test is a plain console binary.
# --------------------------------------------------------------------------
add_library(valis_core STATIC
  src/rdf/Vocabulary.cpp
  src/rdf/TurtleStore.cpp
  src/model/Ontology.cpp
  src/model/CircuitModel.cpp
  src/model/Subcircuit.cpp
  src/model/Song.cpp
  src/compiler/CircuitCompiler.cpp
  src/dsp/ElementRegistry.cpp
  src/net/Freesound.cpp
  src/dsp/elements/Sources.cpp
  src/dsp/elements/Filters.cpp
  src/dsp/elements/Transfers.cpp
  src/dsp/elements/Dynamics.cpp
  src/dsp/elements/FM.cpp
  src/dsp/elements/Granular.cpp
  src/dsp/elements/Spectral.cpp
  src/dsp/elements/NamModel.cpp
  src/dsp/elements/Reverb.cpp
  src/dsp/elements/SpringTank.cpp
  src/dsp/elements/TapeEcho.cpp
  src/dsp/elements/Vocoder.cpp
  src/dsp/elements/ToneStack.cpp
  src/dsp/elements/Sampler.cpp
  src/dsp/SampleTable.cpp
  src/dsp/elements/Wavetable.cpp
  src/dsp/elements/TimeStretch.cpp
  src/dsp/elements/Convolver.cpp
  src/dsp/elements/Glottal.cpp
  src/dsp/elements/PitchTracker.cpp
  src/dsp/elements/OctaveDivider.cpp
  src/dsp/elements/SampleHold.cpp
  src/dsp/elements/Partials.cpp
  src/dsp/elements/BurstVCA.cpp
  src/dsp/elements/Utility.cpp
  src/engine/ValisEngine.cpp
  src/ops/OpDispatcher.cpp
  src/ops/Analysis.cpp
  src/ops/StereoImage.cpp
  src/ops/SectionMap.cpp
  src/ops/TempoEstimate.cpp
  src/shot/Loudness.cpp
  src/shot/ShotReport.cpp
  src/shot/SoundIndex.cpp
  src/shot/ModalFit.cpp
  src/shot/SoundTrace.cpp
  src/shot/EnvelopeTimes.cpp
  src/shot/SpectralDistance.cpp
  src/shot/SectionCompare.cpp
  src/shot/ClapFrontend.cpp
  src/shot/AstFrontend.cpp
  src/shot/BpeTokenizer.cpp
  src/ops/Lint.cpp
  src/ops/MidiScore.cpp
  src/ops/AudioFile.cpp
  src/ops/OfflineRender.cpp
  src/ops/EffectTest.cpp
  src/ops/KeyPitch.cpp
  src/ops/KnobMoves.cpp
  src/ops/SongMix.cpp
  src/ops/SongTune.cpp
  src/ops/Balance.cpp
  src/ops/Search.cpp
  src/ops/Tune.cpp
  src/model/Score.cpp
  src/ops/ScoreWrite.cpp
  src/ops/ScoreFill.cpp
  src/ops/ScoreCheck.cpp
  src/ops/SongCheck.cpp
  src/ops/SongHearing.cpp
  src/ops/SongQuality.cpp
  src/ops/SongBuild.cpp
  src/ops/SongReaper.cpp
  src/ops/DownspoutPlugin.cpp
  src/ops/PluginState.cpp
  src/ops/SongTransmission.cpp
  src/ops/SongRender.cpp
  src/ops/SongVoice.cpp
  src/ops/CircuitDiff.cpp
  src/ops/AgentResources.cpp
  src/console/Console.cpp
  src/console/AiPrompt.cpp
  # Pure rate-limit arithmetic, no JUCE and no I/O. It lives here rather than
  # in the plugin because the console sizes its prompts with it.
  src/ai/RateLimits.cpp)

target_include_directories(valis_core
  PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(valis_core
  PUBLIC
    valis::sord
    juce::juce_dsp
  PRIVATE
    # val:Granulator reads sound files from disk on the message thread, and a
    # circuit may declare the val:sha256 of the file it expects, which is
    # checked there too. Both modules are console-safe, open no window, and stay
    # PRIVATE so nothing downstream inherits them.
    juce::juce_audio_formats
    juce::juce_cryptography
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

target_compile_definitions(valis_core PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  # JUCE bundles its own serd/sord/lilv to *host* LV2 plugins. Enabling that
  # would link two copies of serd into one binary. Valis hosts nothing, so keep
  # it off; if it is ever needed, drop our serd and use JUCE's.
  JUCE_PLUGINHOST_LV2=0
  VALIS_VOCABS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/vocabs"
  VALIS_CIRCUITS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/circuits"
  VALIS_ROOT_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

if(VALIS_WITH_FREESOUND)
  target_sources(valis_core PRIVATE src/net/HttpsFetch.cpp)
  target_link_libraries(valis_core PRIVATE valis_httplib)
  target_compile_definitions(valis_core PUBLIC VALIS_WITH_FREESOUND=1)
endif()

if(VALIS_WITH_NAM)
  include(FindOrFetchNam)
  # PRIVATE: only NamModel.cpp includes NAM headers, so nothing downstream does.
  # Whole archive, because NAM registers each architecture from a static
  # initialiser; the linker would otherwise drop every one as unreferenced and
  # no model would load.
  target_link_libraries(valis_core PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,valis_nam>")
  target_compile_definitions(valis_core PUBLIC VALIS_WITH_NAM=1)
endif()

if(VALIS_WITH_GECKO)
  include(FindGecko)
  target_link_libraries(valis_core PRIVATE downspout_gecko)
  # One file uses it, so turning it on or off rebuilds no other.
  set_source_files_properties(src/ops/SongVoice.cpp PROPERTIES COMPILE_DEFINITIONS VALIS_WITH_GECKO=1)
endif()

if(VALIS_WITH_ONNX)
  include(FindOrFetchOnnxRuntime)
  target_sources(valis_core PRIVATE src/shot/NeuralEars.cpp)
  target_link_libraries(valis_core PRIVATE valis::onnxruntime)
  target_compile_definitions(valis_core PUBLIC VALIS_WITH_ONNX=1)
endif()

# --------------------------------------------------------------------------
# valis-render - headless offline renderer. No GUI, no audio device.
# --------------------------------------------------------------------------
juce_add_console_app(valis_render PRODUCT_NAME "valis-render")
target_sources(valis_render PRIVATE src/tools/RenderMain.cpp)
target_link_libraries(valis_render
  PRIVATE valis_core juce::juce_audio_formats
  PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# valis-song - renders and mixes a song file (see docs/songs.md) through the same ops as the MCP tools.
juce_add_console_app(valis_song PRODUCT_NAME "valis-song")
target_sources(valis_song PRIVATE src/tools/SongMain.cpp)
target_link_libraries(valis_song
  PRIVATE valis_core juce::juce_audio_formats
  PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# valis-shot - measurements for a caller that cannot hear (ideas from earshot).
juce_add_console_app(valis_shot PRODUCT_NAME "valis-shot")
target_sources(valis_shot PRIVATE src/shot/ShotMain.cpp)
target_link_libraries(valis_shot
  PRIVATE valis_core juce::juce_audio_formats
  PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# --------------------------------------------------------------------------
# The plugin
# --------------------------------------------------------------------------
if(VALIS_BUILD_PLUGIN)
  set(VALIS_FORMATS Standalone VST3 LV2)

  juce_add_plugin(valis_plugin
    PRODUCT_NAME                "Valis"
    PLUGIN_NAME                 "Valis"
    COMPANY_NAME                "danja"
    COMPANY_WEBSITE             "https://github.com/danja/valis"
    BUNDLE_ID                   "org.purl.stuff.valis"
    # Both codes must be set explicitly: JUCE randomises PLUGIN_CODE on every
    # configure otherwise, and hosts then lose track of the plugin.
    PLUGIN_MANUFACTURER_CODE    Dnja
    PLUGIN_CODE                 Vals
    # Must match https?://.* or urn:.* or configure fatal-errors. Never change it.
    LV2URI                      "urn:valis:valis"
    LV2_PLUGIN_CLASS            lv2:Plugin
    VST3_CATEGORIES             Fx Filter Distortion
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    IS_MIDI_EFFECT              FALSE
    # Without this, hosts swallow every keystroke aimed at the Turtle editor.
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    NEEDS_WEB_BROWSER           FALSE
    NEEDS_CURL                  FALSE
    FORMATS                     ${VALIS_FORMATS})

  if(VALIS_WITH_MCP)
    target_sources(valis_plugin PRIVATE src/mcp/McpServer.cpp)
    target_link_libraries(valis_plugin PRIVATE valis_httplib)
    target_compile_definitions(valis_plugin PRIVATE VALIS_WITH_MCP=1)
  endif()

  target_sources(valis_plugin PRIVATE
    src/plugin/ValisProcessor.cpp
    src/ai/ChatClient.cpp
    src/ai/AiProviders.cpp
    src/ai/ProviderBudgets.cpp
    src/ai/AiRouter.cpp
    src/ui/ValisEditor.cpp
    src/ui/ConsoleView.cpp
    src/ui/EquipmentLookAndFeel.cpp
    src/ui/TurtleCodeTokeniser.cpp
    src/ui/TurtleView.cpp
    src/ui/ControlsView.cpp
    src/ui/SampleBox.cpp
    src/ui/PadStrip.cpp
    src/ui/SamplerBox.cpp
    src/ui/ScopeBox.cpp
    src/ui/SelectorStrip.cpp
    src/ui/SpectrumBox.cpp
    src/ui/ToggleSwitch.cpp
    src/ui/GraphView.cpp)

  target_include_directories(valis_plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

  target_compile_definitions(valis_plugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0)

  target_link_libraries(valis_plugin
    PRIVATE
      valis_core
      juce::juce_audio_utils
    PUBLIC
      juce::juce_recommended_config_flags
      juce::juce_recommended_warning_flags)

  if(VALIS_WITH_CLAP)
    include(FindOrFetchClap)
    clap_juce_extensions_plugin(TARGET valis_plugin
      CLAP_ID "org.purl.stuff.valis"
      CLAP_FEATURES audio-effect filter distortion
      CLAP_MANUAL_URL "https://danja.github.io/valis/"
      CLAP_SUPPORT_URL "https://github.com/danja/valis/issues")
  endif()
endif()

# --------------------------------------------------------------------------
# Tests - one bare-main() executable per file, registered with CTest.
# --------------------------------------------------------------------------
if(VALIS_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
