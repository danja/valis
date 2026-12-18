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
};

struct TransmissionResult
{
    bool ok = false;
    std::string error;
    std::vector<TransmissionPart> parts;
};

/// Writes `<songDirectory>/transmission/<part>.json` for each plugin part and renders it to `<wavDirectory>/<part>.wav`,
/// the length of the song (its tail included). Stops at the first part that fails.
TransmissionResult renderPluginParts(const Song& song, const std::string& songDirectory, const std::string& wavDirectory,
                                     const TransmissionOptions& options);

} // namespace valis
