// include/valis/Song.h
//
// A song as data: its tempo, its sections in order, the parts that play it and the effect returns that follow some
// of them. Read from a Turtle file (see val:Song in vocabs/valis.ttl and docs/songs.md). It holds no notes; those
// stay in the MIDI files each part names.
#pragma once

#include "valis/CircuitModel.h"
#include "valis/KnobMoves.h"
#include "valis/TurtleStore.h"

#include <optional>
#include <string>
#include <vector>

namespace valis {

struct SongSection
{
    std::string id, name;       ///< the IRI and its local name
    std::string label;          ///< rdfs:label, else the name
    int    index = 0;           ///< 1-based position
    int    bars = 0;
    double level = 0.0;         ///< dB applied to the mix while it plays
    int    firstBar = 0;        ///< 0-based bar the section starts on
};

/// A part or a return. Both are mixed as a stem called `name`.
/// A setting of a part's Downspout plugin: a state key or parameter symbol and its value. With `fromFile` the value is a
/// file, relative to the song file, whose text is the value; the writer that needs it reads it.
struct PluginSetting
{
    std::string name, value;
    bool fromFile = false;
};

struct SongStem
{
    std::string id, name;
    bool        isReturn = false;
    std::string circuit;        ///< relative to the song file's directory, or absolute
    std::string midi;           ///< a part's MIDI file (midi/NAME.mid if none given); a return's only if it names one
    std::string source;         ///< a return's source part, by name
    std::string follows;        ///< a part whose gain this takes; `level` is then an offset from it, in dB
    bool        silent = false; ///< rendered, but left out of the mix: a part that only feeds a return
    bool        recorded = false; ///< a part whose wavs/NAME.wav is made elsewhere (a voice rendered in a host): no circuit, no MIDI, not rendered
    std::string plugin;         ///< a Downspout plugin's catalog id that plays the part in Reaper; the part is then recorded too
    std::string singer;         ///< "gecko" for a part sung by that voice from the words in its MIDI file; its circuit, if any, is an effect on the voice
    std::vector<PluginSetting> pluginSettings;     ///< val:pluginSetting, then val:pluginSettingFile, each in the file's order
    std::string soundsLike;     ///< what the stem should be taken for, in a few words ("a flute"); empty if it does not say
    double level = -20.0;       ///< dB of the stem's playing rms
    double pan = 0.0;           ///< -1 to 1
    double highpass = 0.0;      ///< Hz, 0 for none
};

/// What the song sets out to do, as a figure the song check tests (see val:Promise). An empty part, section or than is none.
struct SongPromise
{
    std::string part, section, than, measure;
    std::optional<double> atLeast, atMost;
};

/// A knob of a part's or return's circuit that moves over one section, or from the start of one to the end of a later one (see val:Move).
struct SongMove
{
    std::string stem, knob, section, toSection;     ///< toSection is the same as section when the file names none
    double fromValue = 0.0, toValue = 0.0;
};

/// A scale's canonical name (docs/songs.md: "major", "minor", "dorian", "pentMinor", ...) for that name or one of
/// the spellings plugins show ("Nat Min", "Pent Minor", "minor pentatonic", "Phryg Dom"); empty if it is none.
std::string canonicalScale(const std::string& name);

/// Reads a key such as "D minor", "F# dorian" or "Bb harmonic minor": a note name, then a scale. False, with a
/// message, if either part is not one.
bool parseTonality(const std::string& text, int& tonic, std::string& scale, std::string& error);

struct Song
{
    std::string id, title;
    std::string score;          ///< the score file (val:score), relative to the song file; empty if the notes are written elsewhere
    double tempo = 120.0;
    int    beatsPerBar = 4;
    std::optional<double> loudness;     ///< LUFS the mix is aimed at
    double tailSeconds = 10.0;
    double fadeSeconds = 4.0;           ///< fade out at the end of the mix
    double roomAmount = 0.10;           ///< synthetic room added to the mix, as a fraction of it
    double drive = 1.3;                 ///< gain into the final tanh soft clip
    double roomDecay = 0.4;             ///< time constant of the synthetic room, seconds
    double roomLowpass = 4500.0;        ///< Hz above which the room is rolled off
    int tonic = -1;                     ///< the key's pitch class, 0 (C) to 11, from val:tonality; -1 with none
    std::string scale;                  ///< the key's scale, as canonicalScale() names it; empty with no val:tonality
    std::vector<SongSection> sections;  ///< in order
    std::vector<SongStem> stems;        ///< parts first, then returns; each group in index order, then by name

    std::vector<SongPromise> promises;  ///< in the file's order

    std::vector<SongMove> moves;        ///< in the file's order

    /// The moves of one stem, in seconds.
    std::vector<KnobMove> movesOf(const std::string& stem) const;

    int    totalBars() const;
    /// The title as a file name: lower-case words joined by hyphens, "song" if nothing is left.
    std::string slug() const;
    double barSeconds() const { return beatsPerBar * 60.0 / tempo; }
    double seconds() const { return totalBars() * barSeconds(); }              ///< without the tail
    double renderSeconds() const { return seconds() + tailSeconds; }

    /// The section a 0-based bar is in, and how far into it, or nullopt past the end.
    struct Place { int section; int barInSection; };
    std::optional<Place> locate(int bar) const;

    const SongStem* findStem(const std::string& name) const;

    /// Reads the one val:Song in `store`. Returns false, with a located message for each problem, if the file is
    /// not a usable song: no song or more than one, a tempo out of range, no sections, a gap in the section
    /// numbers, a part with no circuit, a pan out of range, a return that names no part, two stems of one name, a promise about
    /// something the song does not have.
    static bool read(const rdf::TurtleStore& store, Song& song, std::vector<Diagnostic>& diagnostics);
};

} // namespace valis
