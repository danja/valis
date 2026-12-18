// include/valis/DownspoutPlugin.h
//
// A Downspout plugin (https://github.com/danja/downspout) on a Reaper track, already set up. The downspout repository
// generates a catalog of its plugins, docs/catalog.json, that gives each one's Reaper name, VST3 class id, the id
// Reaper gave it on this machine, its parameters and its state keys (see docs/catalog.md there). From that and a
// part's settings this builds the plugin's state as Reaper keeps it in a project: Reaper's header of channel pins
// and sizes, around the state DPF (the plugins' framework) saves, which is text: NUL-separated keys and values
// between markers. Reads files only.

#pragma once

#include "valis/Song.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace valis {

/// The catalog to read: $DOWNSPOUT_CATALOG if set, else ~/github/downspout/docs/catalog.json.
std::string defaultDownspoutCatalog();

struct DownspoutFx
{
    bool ok = false;
    std::string error;
    std::string fxName;         ///< Reaper's name, e.g. `VST3i: Sam (danja)`
    std::string bundle;         ///< e.g. `sam.vst3`
    std::string reaperId;       ///< the number before the class id in a <VST> line
    std::string classId;        ///< 32 hex digits
    std::string chunk;          ///< the state as Reaper keeps it (its header around `state`), before base64
    std::string state;          ///< the plugin's own state, as a host hands it to the plugin (DPF's text)
    int audioInputs = 0, audioOutputs = 0;  ///< main and sidechain inputs together
    bool midiInput = false;
    bool generator = false;     ///< plays MIDI, not sound: its roles include MidiGenerator and not Instrument
    std::string seedParameter;  ///< its random seed's symbol (`seed`, `random_seed`), empty when it has none
    double seedDefault = 0.0, seedMaximum = 0.0;
    std::string rootParameter;  ///< its key's root (`root_note`, `root`, `key`), empty when it has none
    double rootMinimum = 0.0, rootMaximum = 0.0, rootDefault = 0.0;
    std::string scaleParameter; ///< its `scale`, when the catalog names each value
    std::vector<std::pair<double, std::string>> scaleValues;   ///< each value of it and its label
    std::string quantizeParameter;  ///< an on/off `quantize` (Worms) without which its scale does nothing; else empty
};

/// The settings that put `fx` in a key (Song::tonic and Song::scale): its root, a pitch class when its range is 0 to
/// 11, else the MIDI note of that pitch class nearest its default (the lower when two are as near), and its scale,
/// the value whose label canonicalScale() reads as `scale`, and its quantize switch on if it has one (a scale it does
/// not snap to does nothing). What cannot be set is said in `missing`, empty if all was.
std::vector<PluginSetting> keySettings(const DownspoutFx& fx, int tonic, const std::string& scale, std::string& missing);

/// Builds plugin `id` from the catalog at `catalogPath` with `settings`, each a state key or a parameter symbol of
/// the plugin. A parameter's value is a number in its range, one of its value labels, or true/false; it is written
/// as the plugin saves it. A state key's value is written as it is. Settings from files must already be read.
/// What the settings do not name keeps the plugin's own default when Reaper loads it.
DownspoutFx downspoutFx(const std::string& catalogPath, const std::string& id, const std::vector<PluginSetting>& settings);

} // namespace valis
