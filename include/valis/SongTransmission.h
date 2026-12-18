// include/valis/SongTransmission.h
//
// Renders the song's parts that a Downspout plugin plays (val:plugin) with Transmission
// (https://github.com/danja/transmission), a VST3 host that renders offline. Each part becomes a Transmission project:
// the plugin with its settings, playing the part's MIDI file if it names one, then the part's circuit, if it names one,
// as an effect after it (the Valis plugin, loaded with the circuit in its saved state). The project is kept beside the
// song, so it can be opened in Transmission to listen or change it, and rendered to the part's stem, where render,
// stems and mix find it. A generator plugin (catalog role MidiGenerator) plays the part's circuit by MIDI instead, and
// the notes it played are written to the part's val:midi file (midi/<part>.mid if it names none).

#pragma once

#include "valis/Song.h"

#include <string>
#include <vector>

namespace valis {

struct TransmissionOptions
{
    std::vector<std::string> only;  ///< parts to render; all plugin parts when empty
    std::string transmission;       ///< Transmission's checkout; $TRANSMISSION_DIR, else ~/github/transmission
    std::string nativeAddon;        ///< its native addon; $TRANSMISSION_NATIVE_ADDON, else the renderer looks for one
    std::string vst3Directory;      ///< where the plugins are installed; ~/.vst3
    std::string catalogPath;        ///< Downspout's catalog; defaultDownspoutCatalog() when empty
    bool render = true;             ///< false writes the projects only
    int takes = 1;                  ///< more than 1: render that many versions of each part, each with another seed
};

/// What a take played, so takes can be compared without listening.
struct TakeMeasures
{
    int notes = 0;
    double notesPerBar = 0.0;
    int lowest = -1, highest = -1;  ///< MIDI note numbers; -1 with no notes
    double meanVelocity = 0.0;
    double sharedOnsets = 0.0;      ///< of its onsets (to the nearest 16th), the fraction another part also plays
};

struct TransmissionPart
{
    std::string name;
    std::string projectPath;
    std::string wavPath;            ///< empty when not rendered
    double peak = 0.0;
    int notes = 0;                  ///< notes played into the plugin from the part's MIDI file
    std::string midiPath;           ///< a generator's: where its notes are written when rendered
    int midiEvents = 0;             ///< the MIDI events written there
    int take = 0;                   ///< 1 to TransmissionOptions::takes when taking several, else 0
    std::string setting;            ///< a take's seed, as `symbol=value`: add it as the part's val:pluginSetting to keep it
    TakeMeasures measures;          ///< a take's, from its notes
    std::string key;                ///< the settings that put it in the song's key (val:tonality), as `symbol=value ...`
    std::string keyMissing;         ///< what of the key could not be set, and why; empty if all was or the song has none
};

struct TransmissionResult
{
    bool ok = false;
    std::string error;
    std::vector<TransmissionPart> parts;
};

/// Writes `<songDirectory>/transmission/<part>.json` for each plugin part and renders it to `<wavDirectory>/<part>.wav`,
/// the length of the song (its tail included). Stops at the first part that fails.
///
/// With `takes` above 1, each part is rendered that many times instead, to `<songDirectory>/takes/<part>-<n>.wav`
/// (and `.json`, and `.mid` for a generator), and nothing the song uses is replaced. Take 1 is the part as written;
/// take n uses the plugin's seed plus n - 1. Each take is measured against the notes of the song's other parts.
TransmissionResult renderPluginParts(const Song& song, const std::string& songDirectory, const std::string& wavDirectory,
                                     const TransmissionOptions& options);

} // namespace valis
