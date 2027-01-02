// src/model/Song.cpp
#include "valis/Song.h"

#include "valis/Vocabulary.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace valis {

namespace {

std::string localName(const std::string& iri)
{
    const auto at = iri.find_last_of("#/");
    return at == std::string::npos ? iri : iri.substr(at + 1);
}

bool isWhole(double v)
{
    return std::fabs(v - std::round(v)) < 1.0e-9;
}

struct Reader
{
    const rdf::TurtleStore& store;
    std::vector<Diagnostic>& diagnostics;
    bool ok = true;

    void fail(const std::string& message, const std::string& subject)
    {
        diagnostics.push_back({message, subject});
        ok = false;
    }

    std::optional<double> number(const rdf::Node& subject, const std::string& predicate, const std::string& what)
    {
        const auto value = store.object(subject, predicate);
        if (! value)
            return std::nullopt;
        if (const auto v = value.asDouble())
            return v;
        fail(what + " must be a number, not '" + std::string(value.string()) + "'", std::string(subject.string()));
        return std::nullopt;
    }

    std::string text(const rdf::Node& subject, const std::string& predicate)
    {
        const auto value = store.object(subject, predicate);
        return value ? std::string(value.string()) : std::string();
    }
};

} // namespace

namespace {

// Spellings, with no spaces, punctuation or case and with '#' as "sharp", for each canonical scale name. The canonical
// names and their order are Downspout's (docs/scales.md there).
const std::vector<std::pair<std::string, std::vector<std::string>>>& scaleSpellings()
{
    static const std::vector<std::pair<std::string, std::vector<std::string>>> table = {
        { "chromatic",           { "chromatic", "chrom" } },
        { "major",               { "major", "ionian", "maj" } },
        { "ionianSharp5",        { "ioniansharp5" } },
        { "minor",               { "minor", "naturalminor", "natminor", "natmin", "aeolian", "min" } },
        { "harmonicMinor",       { "harmonicminor", "harmminor", "harmmin" } },
        { "melodicMinor",        { "melodicminor", "melminor", "melmin" } },
        { "dorian",              { "dorian" } },
        { "phrygian",            { "phrygian", "phryg" } },
        { "lydian",              { "lydian" } },
        { "mixolydian",          { "mixolydian", "mixolyd" } },
        { "locrian",             { "locrian" } },
        { "phrygianDominant",    { "phrygiandominant", "phrygdom" } },
        { "neapolitanMajor",     { "neapolitanmajor", "neapolitanmaj", "neomajor", "neomaj" } },
        { "neapolitanMinor",     { "neapolitanminor", "neapolitanmin", "neominor", "neomin" } },
        { "pentMajor",           { "pentmajor", "pentmaj", "pentamaj", "pentatonicmajor", "pentatonicmaj", "majorpentatonic" } },
        { "pentMinor",           { "pentminor", "pentmin", "pentamin", "pentatonicminor", "pentatonicmin", "minorpentatonic" } },
        { "pentatonic",          { "pentatonic" } },
        { "blues",               { "blues" } },
        { "wholeTone",           { "wholetone", "whole" } },
        { "altered",             { "altered" } },
        { "halfWholeDiminished", { "halfwholediminished", "halfwholedim", "halfwhdim", "hwdim" } },
        { "wholeHalfDiminished", { "wholehalfdiminished", "wholehalfdim", "whhalfdim", "whdim" } },
        { "bebopDominant",       { "bebopdominant", "bebopdom" } },
        { "bebopMajor",          { "bebopmajor", "bebopmaj" } },
        { "bebopMinor",          { "bebopminor", "bebopmin" } },
        { "hirajoshi",           { "hirajoshi" } },
        { "insen",               { "insen" } },
        { "iwato",               { "iwato" } },
        { "minyo",               { "minyo" } },
        { "triadMajor",          { "triadmajor", "triadmaj", "majortriad" } },
        { "triadMinor",          { "triadminor", "triadmin", "minortriad" } },
        { "fifths",              { "fifths" } },
        { "romanian",            { "romanian" } },
    };
    return table;
}

std::string squeeze(const std::string& name)
{
    std::string out;
    for (const char c : name)
        if (c == '#')
            out += "sharp";
        else if (std::isalnum(static_cast<unsigned char>(c)))
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

} // namespace

std::string canonicalScale(const std::string& name)
{
    const auto wanted = squeeze(name);
    for (const auto& [canonical, spellings] : scaleSpellings())
        if (squeeze(canonical) == wanted || std::find(spellings.begin(), spellings.end(), wanted) != spellings.end())
            return canonical;
    return {};
}

bool parseTonality(const std::string& text, int& tonic, std::string& scale, std::string& error)
{
    std::size_t at = text.find_first_not_of(' ');
    static const int letters[] = { 9, 11, 0, 2, 4, 5, 7 };     // A to G
    if (at == std::string::npos || std::toupper(static_cast<unsigned char>(text[at])) < 'A'
        || std::toupper(static_cast<unsigned char>(text[at])) > 'G')
    {
        error = "val:tonality \"" + text + "\" must start with a note name, as in \"D minor\" or \"F# dorian\"";
        return false;
    }
    int pc = letters[std::toupper(static_cast<unsigned char>(text[at])) - 'A'];
    ++at;
    if (at < text.size() && text[at] == '#') { pc += 1; ++at; }
    else if (at < text.size() && text[at] == 'b') { pc += 11; ++at; }
    if (at < text.size() && text[at] != ' ')
    {
        error = "val:tonality \"" + text + "\" needs a space between the note and the scale";
        return false;
    }
    const auto rest = text.substr(at);
    scale = canonicalScale(rest);
    if (scale.empty())
    {
        std::string known;
        for (const auto& [canonical, spellings] : scaleSpellings())
            known += (known.empty() ? "" : ", ") + canonical;
        error = "val:tonality \"" + text + "\": \"" + rest.substr(rest.find_first_not_of(' ') == std::string::npos ? 0 : rest.find_first_not_of(' '))
              + "\" is not a scale; the scales are " + known;
        return false;
    }
    tonic = pc % 12;
    return true;
}

int Song::totalBars() const
{
    int total = 0;
    for (const auto& s : sections) total += s.bars;
    return total;
}

std::optional<Song::Place> Song::locate(int bar) const
{
    if (bar < 0)
        return std::nullopt;
    for (std::size_t i = 0; i < sections.size(); ++i)
        if (bar < sections[i].firstBar + sections[i].bars)
            return Place{static_cast<int>(i), bar - sections[i].firstBar};
    return std::nullopt;
}

std::string Song::slug() const
{
    std::string out;
    bool dash = false;
    for (const char ch : title)
    {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c))
        {
            if (dash && ! out.empty()) out += '-';
            out += static_cast<char>(std::tolower(c));
            dash = false;
        }
        else
            dash = true;
    }
    return out.empty() ? "song" : out;
}

const SongStem* Song::findStem(const std::string& name) const
{
    for (const auto& s : stems)
        if (s.name == name) return &s;
    return nullptr;
}

std::vector<KnobMove> Song::movesOf(const std::string& stem) const
{
    const auto find = [&](const std::string& name)
    { return std::find_if(sections.begin(), sections.end(), [&](const SongSection& s) { return s.name == name; }); };
    std::vector<KnobMove> found;
    for (const auto& move : moves)
        if (move.stem == stem)
        {
            const auto last = find(move.toSection);
            found.push_back({move.knob, find(move.section)->firstBar * barSeconds(), (last->firstBar + last->bars) * barSeconds(),
                             move.fromValue, move.toValue});
        }
    return found;
}

bool Song::read(const rdf::TurtleStore& store, Song& out, std::vector<Diagnostic>& diagnostics)
{
    Reader r{store, diagnostics};
    Song song;

    const auto songs = store.subjectsOfType(vocab::song::Song);
    if (songs.empty())
    {
        diagnostics.push_back({"there is no val:Song in this file", {}});
        return false;
    }
    if (songs.size() > 1)
    {
        diagnostics.push_back({"a file holds one val:Song; this one holds " + std::to_string(songs.size()), {}});
        return false;
    }
    const auto node = songs.front();
    song.id = std::string(node.string());
    song.title = r.text(node, vocab::song::title);
    if (song.title.empty()) song.title = r.text(node, vocab::rdfs::label);
    if (song.title.empty()) song.title = localName(song.id);

    song.score = r.text(node, vocab::song::score);

    // -- the clock
    if (const auto tempo = r.number(node, vocab::song::tempo, "val:tempo"))
    {
        song.tempo = *tempo;
        if (*tempo < 20.0 || *tempo > 400.0)
            r.fail("val:tempo is " + std::to_string(*tempo) + "; it must be between 20 and 400 beats per minute", song.id);
    }
    else
        r.fail("the song has no val:tempo", song.id);

    if (const auto beats = r.number(node, vocab::song::beatsPerBar, "val:beatsPerBar"))
    {
        song.beatsPerBar = static_cast<int>(*beats);
        if (*beats < 1.0 || *beats > 32.0 || ! isWhole(*beats))
            r.fail("val:beatsPerBar must be a whole number from 1 to 32", song.id);
    }
    song.loudness = r.number(node, vocab::song::loudness, "val:loudness");
    if (song.loudness && (*song.loudness > 0.0 || *song.loudness < -60.0))
        r.fail("val:loudness is in LUFS and must be between -60 and 0", song.id);
    if (const auto tail = r.number(node, vocab::song::tailSeconds, "val:tailSeconds"))
    {
        song.tailSeconds = *tail;
        if (*tail < 0.0 || *tail > 120.0)
            r.fail("val:tailSeconds must be between 0 and 120", song.id);
    }
    if (const auto fade = r.number(node, vocab::song::fadeSeconds, "val:fadeSeconds"))
    {
        song.fadeSeconds = *fade;
        if (*fade < 0.0 || *fade > 60.0)
            r.fail("val:fadeSeconds must be between 0 and 60", song.id);
    }
    if (const auto room = r.number(node, vocab::song::roomAmount, "val:roomAmount"))
    {
        song.roomAmount = *room;
        if (*room < 0.0 || *room > 1.0)
            r.fail("val:roomAmount must be between 0 and 1", song.id);
    }
    if (const auto decay = r.number(node, vocab::song::roomDecay, "val:roomDecay"))
    {
        song.roomDecay = *decay;
        if (*decay < 0.02 || *decay > 5.0)
            r.fail("val:roomDecay must be between 0.02 and 5 seconds", song.id);
    }
    if (const auto lowpass = r.number(node, vocab::song::roomLowpass, "val:roomLowpass"))
    {
        song.roomLowpass = *lowpass;
        if (*lowpass < 200.0 || *lowpass > 20000.0)
            r.fail("val:roomLowpass must be between 200 and 20000 Hz", song.id);
    }
    if (const auto tonality = r.text(node, vocab::song::tonality); ! tonality.empty())
    {
        std::string error;
        if (! parseTonality(tonality, song.tonic, song.scale, error))
            r.fail(error, song.id);
    }
    if (const auto drive = r.number(node, vocab::song::drive, "val:drive"))
    {
        song.drive = *drive;
        if (*drive < 0.1 || *drive > 10.0)
            r.fail("val:drive must be between 0.1 and 10", song.id);
    }

    // -- sections, in index order with no gaps
    struct Indexed { int index; SongSection section; };
    std::vector<Indexed> found;
    for (const auto& s : store.objects(node, vocab::song::hasSection))
    {
        SongSection section;
        section.id = std::string(s.string());
        section.name = localName(section.id);
        section.label = r.text(s, vocab::rdfs::label);
        if (section.label.empty()) section.label = section.name;

        const auto index = r.number(s, vocab::song::index, "val:index");
        const auto bars = r.number(s, vocab::song::bars, "val:bars");
        if (! index) r.fail("section " + section.name + " has no val:index", section.id);
        if (! bars)  r.fail("section " + section.name + " has no val:bars", section.id);
        if (! index || ! bars)
            continue;
        if (*bars < 1.0 || ! isWhole(*bars))
            r.fail("section " + section.name + " has " + std::to_string(*bars) + " bars; it needs a whole number of at least 1", section.id);
        section.index = static_cast<int>(*index);
        section.bars = static_cast<int>(*bars);
        section.level = r.number(s, vocab::song::level, "val:level").value_or(0.0);
        if (section.level < -60.0 || section.level > 24.0)
            r.fail("section " + section.name + " has a level of " + std::to_string(section.level) + " dB; it must be between -60 and 24", section.id);
        found.push_back({section.index, section});
    }
    if (found.empty() && r.ok)
        r.fail("the song has no sections (val:hasSection)", song.id);
    std::sort(found.begin(), found.end(), [](const Indexed& a, const Indexed& b) { return a.index < b.index; });
    int bar = 0;
    for (std::size_t i = 0; i < found.size(); ++i)
    {
        if (found[i].index != static_cast<int>(i) + 1)
        {
            r.fail("section " + found[i].section.name + " is numbered " + std::to_string(found[i].index)
                       + " but should be " + std::to_string(i + 1) + ": numbers run from 1 with no gaps and none twice",
                   found[i].section.id);
            break;
        }
        found[i].section.firstBar = bar;
        bar += found[i].section.bars;
        song.sections.push_back(found[i].section);
    }

    // -- parts, then returns
    std::set<std::string> names;
    const auto readStems = [&](const std::string& predicate, bool isReturn)
    {
        struct Ordered { double order; SongStem stem; };
        std::vector<Ordered> list;
        for (const auto& p : store.objects(node, predicate))
        {
            SongStem stem;
            stem.id = std::string(p.string());
            stem.name = localName(stem.id);
            stem.isReturn = isReturn;
            const std::string kind = isReturn ? "return " : "part ";
            // One name for both is one thing with two of each setting, and which of the two is read is chance.
            for (const auto& section : song.sections)
                if (section.id == stem.id)
                    r.fail(kind + stem.name + " has the same name as a section, so their val:level and val:index are mixed up; rename one", stem.id);
            stem.circuit = r.text(p, vocab::song::circuit);
            stem.soundsLike = r.text(p, vocab::song::soundsLike);
            if (stem.soundsLike.find_first_not_of(" \t\r\n") == std::string::npos && store.object(p, vocab::song::soundsLike))
                r.fail(kind + stem.name + " has an empty val:soundsLike; say what it is in a few words, as in \"a flute\", or leave it out", stem.id);
            if (const auto recorded = store.object(p, vocab::song::recorded))
            {
                const std::string v(recorded.string());
                if (v != "true" && v != "false" && v != "1" && v != "0")
                    r.fail(kind + stem.name + " has val:recorded '" + v + "'; it must be true or false", stem.id);
                stem.recorded = (v == "true" || v == "1");
                if (isReturn && stem.recorded)
                    r.fail("return " + stem.name + " cannot be val:recorded; a return is rendered from its source", stem.id);
            }
            // A part a Downspout plugin plays is made in Reaper, so it is recorded. A circuit on it is an effect after the plugin.
            stem.plugin = r.text(p, vocab::song::plugin);
            if (! stem.plugin.empty())
            {
                if (isReturn)
                    r.fail("return " + stem.name + " cannot have a val:plugin; a return is rendered from its source", stem.id);
                stem.recorded = true;
            }
            stem.singer = r.text(p, vocab::song::singer);
            if (! stem.singer.empty())
            {
                if (isReturn)
                    r.fail("return " + stem.name + " cannot have a val:singer; a return is rendered from its source", stem.id);
                if (stem.singer != "gecko")
                    r.fail(kind + stem.name + " has val:singer '" + stem.singer + "'; the one voice there is is \"gecko\"", stem.id);
                if (stem.recorded)
                    r.fail(kind + stem.name + " has a val:singer and is also recorded or played by a plugin; give it one of them", stem.id);
            }
            const auto readSettings = [&](const std::string& predicate, bool fromFile)
            {
                for (const auto& s : store.objects(p, predicate))
                {
                    const std::string text(s.string());
                    const auto equals = text.find('=');
                    if (equals == std::string::npos || equals == 0)
                    {
                        r.fail(kind + stem.name + " has the setting '" + text + "'; it must be NAME=" + (fromFile ? "FILE" : "VALUE"), stem.id);
                        continue;
                    }
                    stem.pluginSettings.push_back({text.substr(0, equals), text.substr(equals + 1), fromFile});
                }
            };
            readSettings(vocab::song::pluginSetting, false);
            readSettings(vocab::song::pluginSettingFile, true);
            if (stem.plugin.empty() && ! stem.pluginSettings.empty())
                r.fail(kind + stem.name + " has plugin settings but no val:plugin", stem.id);
            if (stem.circuit.empty() && ! stem.recorded && stem.singer.empty())
                r.fail(kind + stem.name + " has no val:circuit (or val:recorded true, for a part made elsewhere)", stem.id);
            if (isReturn)
            {
                const auto source = store.object(p, vocab::song::source);
                if (! source)
                    r.fail("return " + stem.name + " has no val:source", stem.id);
                else
                    stem.source = localName(std::string(source.string()));
            }
            else
            {
                stem.midi = r.text(p, vocab::song::midi);
                if (stem.midi.empty() && ! stem.recorded) stem.midi = "midi/" + stem.name + ".mid";
            }
            if (isReturn)
                stem.midi = r.text(p, vocab::song::midi);       // only if it names one
            if (const auto follows = store.object(p, vocab::song::follows))
            {
                stem.follows = localName(std::string(follows.string()));
                if (isReturn)
                    r.fail("return " + stem.name + " cannot follow a part; only a part can", stem.id);
            }
            if (const auto silent = store.object(p, vocab::song::silent))
            {
                const std::string v(silent.string());
                if (v != "true" && v != "false" && v != "1" && v != "0")
                    r.fail(kind + stem.name + " has val:silent '" + v + "'; it must be true or false", stem.id);
                stem.silent = (v == "true" || v == "1");
                if (isReturn && stem.silent)
                    r.fail("return " + stem.name + " cannot be val:silent; it would not be heard at all", stem.id);
            }
            stem.level = r.number(p, vocab::song::level, "val:level").value_or(stem.level);
            if (stem.level < -80.0 || stem.level > 0.0)
                r.fail(kind + stem.name + " has a level of " + std::to_string(stem.level) + " dB; it must be between -80 and 0", stem.id);
            stem.pan = r.number(p, vocab::song::pan, "val:pan").value_or(0.0);
            if (stem.pan < -1.0 || stem.pan > 1.0)
                r.fail(kind + stem.name + " has a pan of " + std::to_string(stem.pan) + "; it must be between -1 (left) and 1 (right)", stem.id);
            stem.highpass = r.number(p, vocab::song::highpass, "val:highpass").value_or(0.0);
            if (stem.highpass < 0.0 || stem.highpass > 2000.0)
                r.fail(kind + stem.name + " has a high-pass of " + std::to_string(stem.highpass) + " Hz; it must be between 0 and 2000", stem.id);
            if (! names.insert(stem.name).second)
                r.fail("two stems are called " + stem.name + "; the name is the local name of the IRI and must be unique", stem.id);

            const double order = r.number(p, vocab::song::index, "val:index").value_or(1.0e9);
            list.push_back({order, std::move(stem)});
        }
        std::sort(list.begin(), list.end(), [](const Ordered& a, const Ordered& b)
                  { return a.order < b.order || (! (b.order < a.order) && a.stem.name < b.stem.name); });
        for (auto& item : list)
            song.stems.push_back(std::move(item.stem));
    };
    readStems(vocab::song::hasPart, false);
    readStems(vocab::song::hasReturn, true);

    if (song.stems.empty() && r.ok)
        r.fail("the song has no parts (val:hasPart)", song.id);
    for (const auto& s : song.stems)
        if (s.isReturn)
        {
            const auto* source = song.findStem(s.source);
            if (source == nullptr || source->isReturn)
                r.fail("return " + s.name + " takes its sound from '" + s.source + "', which is not a part of this song", s.id);
        }

    for (const auto& s : song.stems)
        if (! s.follows.empty())
        {
            const auto* followed = song.findStem(s.follows);
            if (followed == nullptr || followed->isReturn)
                r.fail("part " + s.name + " follows '" + s.follows + "', which is not a part of this song", s.id);
            else if (followed->name == s.name)
                r.fail("part " + s.name + " follows itself", s.id);
            else if (! followed->follows.empty())
                r.fail("part " + s.name + " follows " + followed->name + ", which itself follows " + followed->follows
                           + "; a part can only follow one that is levelled by its own rms", s.id);
            else if (followed->silent)
                r.fail("part " + s.name + " follows " + followed->name + ", which is val:silent and so not in the mix", s.id);
        }

    // -- promises
    std::set<std::string> listed;
    const auto isSection = [&](const std::string& name)
    { return std::any_of(song.sections.begin(), song.sections.end(), [&](const SongSection& s) { return s.name == name; }); };
    for (const auto& p : store.objects(node, vocab::song::hasPromise))
    {
        const std::string subject(p.string()), which = "promise " + localName(subject);
        listed.insert(subject);
        SongPromise promise;
        promise.part = r.text(p, vocab::song::part);
        promise.section = r.text(p, vocab::song::section);
        promise.than = r.text(p, vocab::song::than);
        promise.measure = r.text(p, vocab::song::measure);
        promise.atLeast = r.number(p, vocab::song::atLeast, "val:atLeast");
        promise.atMost = r.number(p, vocab::song::atMost, "val:atMost");
        if (promise.measure.empty())
            r.fail(which + " has no val:measure", subject);
        if (! store.object(p, vocab::song::atLeast) && ! store.object(p, vocab::song::atMost))
            r.fail(which + " has neither val:atLeast nor val:atMost, so nothing would break it", subject);
        if (! promise.part.empty() && song.findStem(promise.part) == nullptr)
            r.fail(which + " names the part '" + promise.part + "', which is not a part of this song", subject);
        for (const auto& section : { promise.section, promise.than })
            if (! section.empty() && ! isSection(section))
                r.fail(which + " names the section '" + section + "', which this song does not have", subject);
        song.promises.push_back(std::move(promise));
    }
    // One left out of the list would never be tested, and nothing else would say so.
    for (const auto& p : store.subjectsOfType(vocab::song::Promise))
        if (const std::string subject(p.string()); listed.count(subject) == 0)
            r.fail("promise " + localName(subject) + " is not named by the song's val:hasPromise", subject);

    // -- moves
    listed.clear();
    const auto indexOf = [&](const std::string& name)
    {
        for (const auto& s : song.sections)
            if (s.name == name)
                return s.index;
        return 0;
    };
    for (const auto& m : store.objects(node, vocab::song::hasMove))
    {
        const std::string subject(m.string()), which = "move " + localName(subject);
        listed.insert(subject);
        SongMove move;
        move.stem = r.text(m, vocab::song::part);
        move.knob = r.text(m, vocab::song::knob);
        move.section = r.text(m, vocab::song::section);
        move.toSection = r.text(m, vocab::song::toSection);
        if (move.toSection.empty())
            move.toSection = move.section;
        const auto from = r.number(m, vocab::song::fromValue, "val:fromValue"), to = r.number(m, vocab::song::toValue, "val:toValue");
        if (move.stem.empty() || move.knob.empty() || move.section.empty() || ! from || ! to)
        {
            r.fail(which + " needs val:part, val:knob, val:section, val:fromValue and val:toValue", subject);
            continue;
        }
        move.fromValue = *from;
        move.toValue = *to;
        const auto* stem = song.findStem(move.stem);
        if (stem == nullptr)
            r.fail(which + " names the part '" + move.stem + "', which is not a part or return of this song", subject);
        else if (stem->recorded)
            r.fail(which + " moves a knob of " + move.stem + ", which Valis does not render", subject);
        for (const auto& section : { move.section, move.toSection })
            if (! isSection(section))
                r.fail(which + " names the section '" + section + "', which this song does not have", subject);
        if (isSection(move.section) && isSection(move.toSection) && indexOf(move.toSection) < indexOf(move.section))
            r.fail(which + " ends in " + move.toSection + ", which comes before " + move.section, subject);
        song.moves.push_back(std::move(move));
    }
    for (const auto& m : store.subjectsOfType(vocab::song::Move))
        if (const std::string subject(m.string()); listed.count(subject) == 0)
            r.fail("move " + localName(subject) + " is not named by the song's val:hasMove", subject);

    if (! r.ok)
        return false;
    out = std::move(song);
    return true;
}

} // namespace valis
