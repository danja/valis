# tests/CMakeLists.txt
#
# One executable per test file, bare main() + <cassert>. Add a file here and to
# the list below; no framework, no registration boilerplate.

set(VALIS_TESTS
  rdf/VocabularyTest.cpp
  rdf/TurtleStoreTest.cpp
  model/OntologyTest.cpp
  model/SubcircuitTest.cpp
  model/SongTest.cpp
  model/ScoreTest.cpp
  compiler/CircuitCompilerTest.cpp
  dsp/ElementRegistryTest.cpp
  dsp/ElementConformanceTest.cpp
  dsp/ElementBehaviourTest.cpp
  dsp/GranulatorTest.cpp
  dsp/GristFeaturesTest.cpp
  dsp/SpectralTest.cpp
  dsp/SpectralExtrasTest.cpp
  dsp/FluteTest.cpp
  dsp/StiffStringTest.cpp
  dsp/AdaaTest.cpp
  dsp/HardClipTest.cpp
  dsp/FreeModalBankTest.cpp
  dsp/ControlMathTest.cpp
  dsp/ClarinetTest.cpp
  dsp/BrassTest.cpp
  dsp/ShakerTest.cpp
  dsp/MalletTest.cpp
  dsp/PluckTest.cpp
  dsp/CelloTest.cpp
  dsp/FMTest.cpp
  dsp/NamModelTest.cpp
  dsp/ReverbTest.cpp
  dsp/SpringTankTest.cpp
  dsp/LimiterTest.cpp
  dsp/BiquadTest.cpp
  dsp/CrossoverTest.cpp
  dsp/ReduxTest.cpp
  dsp/DriftTest.cpp
  dsp/PitchShiftTest.cpp
  dsp/FreqShifterTest.cpp
  dsp/RingModulatorTest.cpp
  dsp/VocoderTest.cpp
  dsp/ToneStackTest.cpp
  dsp/SamplerTest.cpp
  dsp/SampleTableTest.cpp
  dsp/TuningTest.cpp
  dsp/VaryTest.cpp
  dsp/TapeTest.cpp
  dsp/BucketBrigadeTest.cpp
  dsp/SampleLoadChokeTest.cpp
  dsp/LfoTest.cpp
  dsp/TimeStretchTest.cpp
  dsp/ConvolverTest.cpp
  dsp/PitchTrackerTest.cpp
  dsp/OctaveDividerTest.cpp
  dsp/MidiCCTest.cpp
  dsp/GlottalTest.cpp
  dsp/SampleHoldTest.cpp
  dsp/PartialsTest.cpp
  dsp/BurstVCATest.cpp
  dsp/StepSequencerTest.cpp
  dsp/WavetableTest.cpp
  dsp/StateVariableDriveTest.cpp
  dsp/CompressorTest.cpp
  engine/ValisEngineTest.cpp
  engine/MidiOutTest.cpp
  engine/DistortionBenchTest.cpp
  engine/BassmanAmpTest.cpp
  engine/LofiCodecTest.cpp
  engine/GuacharacaTest.cpp
  engine/ArpQuantiserTest.cpp
  engine/VocoderSpeakTest.cpp
  engine/Tr909VelocityTest.cpp
  engine/CircuitHeadroomTest.cpp
  engine/Tr808Test.cpp
  engine/UnitDelayLoopTest.cpp
  engine/FmExamplesTest.cpp
  engine/SampledStringsTest.cpp
  engine/MagpieTest.cpp
  engine/FreeBellTest.cpp
  engine/OrganPipeTest.cpp
  engine/BowedInstrumentsTest.cpp
  engine/ElectroInstrumentsTest.cpp
  engine/NurseryInstrumentsTest.cpp
  engine/InfernoChoirTest.cpp
  engine/AudienceTest.cpp
  engine/GristExampleTest.cpp
  engine/DemoEffectsTest.cpp
  engine/MetalBashTest.cpp
  engine/SequencedSketchTest.cpp
  engine/FileSlotTest.cpp
  engine/GrainSplitTest.cpp
  ops/AnalysisTest.cpp
  ops/StereoImageTest.cpp
  ops/SectionMapTest.cpp
  ops/TempoEstimateTest.cpp
  shot/LoudnessTest.cpp
  shot/EnvelopeTimesTest.cpp
  shot/SpectralDistanceTest.cpp
  shot/FrontendTest.cpp
  shot/ShotReportTest.cpp
  shot/SoundIndexTest.cpp
  shot/SectionCompareTest.cpp
  shot/ModalFitTest.cpp
  shot/SoundTraceTest.cpp
  ops/ContextWiringTest.cpp
  net/FreesoundTest.cpp
  ops/CircuitHistoryTest.cpp
  ops/CircuitFileTest.cpp
  ops/PlayKeysTest.cpp
  ops/EffectTestTest.cpp
  ops/KeyPitchTest.cpp
  ops/KnobReloadTest.cpp
  ops/CircuitDiffTest.cpp
  ops/AgentResourcesTest.cpp
  ops/LintTest.cpp
  ops/SongMixTest.cpp
  ops/SongTuneTest.cpp
  ops/BalanceTest.cpp
  ops/TuneTest.cpp
  ops/CircuitTuneTest.cpp
  ops/SongCheckTest.cpp
  ops/SongQualityTest.cpp
  ops/ScoreWriteTest.cpp
  ops/ScoreFillTest.cpp
  ops/ScoreCheckTest.cpp
  ops/SongReaperTest.cpp
  ops/SongTransmissionTest.cpp
  ops/SongRenderTest.cpp
  ops/SongVoiceTest.cpp
  ops/OpDispatcherTest.cpp
  docs/GuideTest.cpp
  console/ConsoleTest.cpp)

# The tokeniser lives in the plugin's UI layer, so its test needs the GUI
# module. It constructs no Component and opens no window, so it still runs
# headless.
add_executable(ui_TurtleCodeTokeniserTest ui/TurtleCodeTokeniserTest.cpp
                                          ${CMAKE_SOURCE_DIR}/src/ui/TurtleCodeTokeniser.cpp)
target_link_libraries(ui_TurtleCodeTokeniserTest PRIVATE valis_core juce::juce_gui_extra)
target_include_directories(ui_TurtleCodeTokeniserTest PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(ui_TurtleCodeTokeniserTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
add_test(NAME ui_TurtleCodeTokeniserTest COMMAND ui_TurtleCodeTokeniserTest)

# The equipment schemes are header-only pure data: no GUI needed.
add_executable(ui_UiThemeTest ui/UiThemeTest.cpp)
target_link_libraries(ui_UiThemeTest PRIVATE valis_core)
add_test(NAME ui_UiThemeTest COMMAND ui_UiThemeTest)

# Value formatting is a header-only rule over plain data, same as the themes.
add_executable(ui_ValueFormatTest ui/ValueFormatTest.cpp)
target_link_libraries(ui_ValueFormatTest PRIVATE valis_core)
add_test(NAME ui_ValueFormatTest COMMAND ui_ValueFormatTest)

# The neural ears run real models; the test skips itself when scripts/shot/fetch-models.sh has not been run.
if(VALIS_WITH_ONNX)
  list(APPEND VALIS_TESTS shot/NeuralEarsTest.cpp)
endif()

foreach(_src ${VALIS_TESTS})
  string(REPLACE "/" "_" _name ${_src})
  string(REPLACE ".cpp" "" _name ${_name})
  add_executable(${_name} ${_src})
  target_link_libraries(${_name} PRIVATE valis_core)
  target_include_directories(${_name} PRIVATE ${CMAKE_SOURCE_DIR}/src)
  add_test(NAME ${_name} COMMAND ${_name})
endforeach()

# About 230 s of the roughly 320 s suite in a Debug build. `ctest -LE slow` skips it.
set_tests_properties(ops_OpDispatcherTest PROPERTIES LABELS slow)

# valis-render --midi, run as the real program. It needs the tool built first.
add_executable(console_RenderMidiTest console/RenderMidiTest.cpp)
target_compile_definitions(console_RenderMidiTest PRIVATE VALIS_RENDER_EXE="$<TARGET_FILE:valis_render>"
                                                           VALIS_CIRCUITS_DIR="${CMAKE_SOURCE_DIR}/circuits")
add_dependencies(console_RenderMidiTest valis_render)
add_test(NAME console_RenderMidiTest COMMAND console_RenderMidiTest)

# The chat client lives in the plugin's AI layer and uses juce_core JSON and
# ChildProcess. It makes no network calls here: the transport is stubbed.
add_executable(ai_ChatClientTest ai/ChatClientTest.cpp
                                 ${CMAKE_SOURCE_DIR}/src/ai/ChatClient.cpp
                                 # The client reads the provider table to learn
                                 # which wire format an endpoint speaks.
                                 ${CMAKE_SOURCE_DIR}/src/ai/AiProviders.cpp)
target_link_libraries(ai_ChatClientTest PRIVATE valis_core juce::juce_core)
target_include_directories(ai_ChatClientTest PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(ai_ChatClientTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
add_test(NAME ai_ChatClientTest COMMAND ai_ChatClientTest)

# The provider presets are pure data with no JUCE dependency.
add_executable(ai_AiProvidersTest ai/AiProvidersTest.cpp
                                  ${CMAKE_SOURCE_DIR}/src/ai/AiProviders.cpp)
target_link_libraries(ai_AiProvidersTest PRIVATE valis_core)
target_include_directories(ai_AiProvidersTest PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME ai_AiProvidersTest COMMAND ai_AiProvidersTest)

# Rate-limit arithmetic is part of valis_core; the budget store that holds what
# each provider reported is not, so it is compiled in here.
add_executable(ai_RateLimitsTest ai/RateLimitsTest.cpp
                                 ${CMAKE_SOURCE_DIR}/src/ai/ProviderBudgets.cpp)
target_link_libraries(ai_RateLimitsTest PRIVATE valis_core)
target_include_directories(ai_RateLimitsTest PRIVATE ${CMAKE_SOURCE_DIR}/src)
add_test(NAME ai_RateLimitsTest COMMAND ai_RateLimitsTest)

# The router walks the provider order. Every endpoint is stubbed, so no test
# here reaches the network or waits for a real rate-limit window.
add_executable(ai_AiRouterTest ai/AiRouterTest.cpp
                               ${CMAKE_SOURCE_DIR}/src/ai/AiRouter.cpp
                               ${CMAKE_SOURCE_DIR}/src/ai/ChatClient.cpp
                               ${CMAKE_SOURCE_DIR}/src/ai/AiProviders.cpp
                               ${CMAKE_SOURCE_DIR}/src/ai/ProviderBudgets.cpp)
target_link_libraries(ai_AiRouterTest PRIVATE valis_core juce::juce_core)
target_include_directories(ai_AiRouterTest PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(ai_AiRouterTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
add_test(NAME ai_AiRouterTest COMMAND ai_AiRouterTest)

if(VALIS_WITH_NAM)
  target_compile_definitions(dsp_NamModelTest PRIVATE
    VALIS_NAM_MODELS_DIR="${VALIS_NAM_DIR}/example_models")
endif()

# Which elements have a file slot is a header-only rule, same as the themes.
add_executable(ui_FileOptionTest ui/FileOptionTest.cpp)
target_link_libraries(ui_FileOptionTest PRIVATE valis_core)
add_test(NAME ui_FileOptionTest COMMAND ui_FileOptionTest)

# The MCP server is part of the plug-in, not valis_core, so it is compiled in here. Only the port
# handling is exercised; no tool is called.
if(VALIS_WITH_MCP)
  add_executable(mcp_McpServerPortTest mcp/McpServerPortTest.cpp
                                       ${CMAKE_SOURCE_DIR}/src/mcp/McpServer.cpp)
  target_link_libraries(mcp_McpServerPortTest PRIVATE valis_core valis_httplib juce::juce_events)
  target_include_directories(mcp_McpServerPortTest PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_compile_definitions(mcp_McpServerPortTest PRIVATE VALIS_WITH_MCP=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  add_test(NAME mcp_McpServerPortTest COMMAND mcp_McpServerPortTest)
endif()
