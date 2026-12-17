// include/valis/PluginState.h
//
// The saved state of the Valis plugin, built without running it, so a host project can be written with Valis already
// loaded. JUCE's VST3 wrapper saves a "VC2!" block: the length of an XML text, the text (the circuit, the MCP setting),
// then JUCE's private data. A host keeps these bytes as the component state; Reaper wraps them in a header of its own
// (SongReaper), Transmission stores them in base64 (SongTransmission).

#pragma once

#include <string>

namespace valis {

/// The component state of a Valis instance holding `turtle`, with its MCP server on at `mcpPort`, or off if it is 0.
std::string valisComponentState(const std::string& turtle, int mcpPort);

/// Standard base64, which hosts read. juce::Base64 uses an alphabet of its own.
std::string base64(const std::string& data);

} // namespace valis
