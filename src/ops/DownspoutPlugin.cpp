// src/ops/DownspoutPlugin.cpp
#include "valis/DownspoutPlugin.h"

#include <juce_core/juce_core.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace valis {

namespace {

void putU32(std::string& out, std::uint32_t v)
{
    for (int k = 0; k < 4; ++k)
        out += static_cast<char>((v >> (8 * k)) & 0xff);
}

// A channel pin is a 64-bit mask of the channels it carries: pin k carries channel k.
void putPins(std::string& out, int count)
{
    putU32(out, static_cast<std::uint32_t>(count));
    for (int k = 0; k < count; ++k)
    {
        const std::uint64_t mask = k < 64 ? std::uint64_t{1} << k : 0;
        putU32(out, static_cast<std::uint32_t>(mask & 0xffffffffu));
        putU32(out, static_cast<std::uint32_t>(mask >> 32));
    }
}

std::string lower(std::string s)
{
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// A parameter's value as DPF saves it: a whole number for an integer parameter, otherwise a decimal.
bool parameterValue(const juce::var& p, const std::string& given, std::string& out, std::string& error)
{
    const auto symbol = p["symbol"].toString().toStdString();
    if (static_cast<bool>(p["output"]) || static_cast<bool>(p["trigger"]))
    {
        error = "parameter " + symbol + " is " + (static_cast<bool>(p["output"]) ? "an output" : "a trigger") + " and is not saved";
        return false;
    }
    double value = 0.0;
    bool found = false;
    if (const auto* labels = p["values"].getArray())
        for (const auto& v : *labels)
            if (lower(v["label"].toString().toStdString()) == lower(given))
            {
                value = static_cast<double>(v["value"]);
                found = true;
            }
    if (! found && (lower(given) == "true" || lower(given) == "false"))
    {
        value = lower(given) == "true" ? static_cast<double>(p["maximum"]) : static_cast<double>(p["minimum"]);
        found = true;
    }
    if (! found)
    {
        char* end = nullptr;
        value = std::strtod(given.c_str(), &end);
        found = ! given.empty() && end != nullptr && *end == '\0' && std::isfinite(value);
    }
    if (! found)
    {
        error = "parameter " + symbol + " cannot be '" + given + "': give a number";
        if (const auto* labels = p["values"].getArray(); labels != nullptr && ! labels->isEmpty())
        {
            error += " or one of";
            for (const auto& v : *labels)
                error += " '" + v["label"].toString().toStdString() + "'";
        }
        return false;
    }
    const double lo = p["minimum"], hi = p["maximum"];
    if (value < lo || value > hi)
    {
        char text[160];
        std::snprintf(text, sizeof text, "parameter %s is %g, outside its range %g to %g", symbol.c_str(), value, lo, hi);
        error = text;
        return false;
    }
    char text[40];
    if (static_cast<bool>(p["integer"]) || static_cast<bool>(p["toggle"]))
        std::snprintf(text, sizeof text, "%d", static_cast<int>(std::lround(value)));
    else
        std::snprintf(text, sizeof text, "%.9g", value);
    out = text;
    return true;
}

} // namespace

std::vector<PluginSetting> keySettings(const DownspoutFx& fx, int tonic, const std::string& scale, std::string& missing)
{
    std::vector<PluginSetting> out;
    std::vector<std::string> unset;
    const auto number = [](double v) { return std::to_string(static_cast<long>(std::lround(v))); };
    if (fx.rootParameter.empty())
        unset.push_back("it has no root parameter");
    else if (fx.rootMaximum <= 11.0)
        out.push_back({ fx.rootParameter, number(tonic), false });
    else
    {
        // The note of that pitch class at or below the default, and the one above; the nearer, the lower on a tie.
        const long def = std::lround(fx.rootDefault);
        const long below = def - ((def % 12 - tonic + 12) % 12);
        long root = (def - below <= below + 12 - def) ? below : below + 12;
        if (root < fx.rootMinimum) root += 12;
        if (root > fx.rootMaximum) root -= 12;
        out.push_back({ fx.rootParameter, std::to_string(root), false });
    }
    if (fx.scaleParameter.empty())
        unset.push_back("the catalog names none of its scales");
    else
    {
        bool found = false;
        for (const auto& [value, label] : fx.scaleValues)
            if (canonicalScale(label) == scale)
            {
                out.push_back({ fx.scaleParameter, number(value), false });
                found = true;
                break;
            }
        if (! found)
            unset.push_back("it has no " + scale + " scale");
        else if (! fx.quantizeParameter.empty())
            out.push_back({ fx.quantizeParameter, "1", false });
    }
    missing.clear();
    for (const auto& u : unset)
        missing += (missing.empty() ? "" : "; ") + u;
    return out;
}

std::string defaultDownspoutCatalog()
{
    if (const char* env = std::getenv("DOWNSPOUT_CATALOG"); env != nullptr && *env != '\0')
        return env;
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("github/downspout/docs/catalog.json").getFullPathName().toStdString();
}

DownspoutFx downspoutFx(const std::string& catalogPath, const std::string& id, const std::vector<PluginSetting>& settings)
{
    DownspoutFx fx;
    const juce::File file{juce::String(catalogPath)};
    if (! file.existsAsFile())
    {
        fx.error = "no Downspout catalog at " + catalogPath + " (run scripts/generate-catalog.sh in the downspout repository, or set DOWNSPOUT_CATALOG)";
        return fx;
    }
    juce::var catalog;
    if (const auto parsed = juce::JSON::parse(file.loadFileAsString(), catalog); parsed.failed())
    {
        fx.error = "the Downspout catalog " + catalogPath + " is not JSON: " + parsed.getErrorMessage().toStdString();
        return fx;
    }
    juce::var plugin;
    if (const auto* plugins = catalog["plugins"].getArray())
        for (const auto& p : *plugins)
            if (p["id"].toString().toStdString() == id || p["bundle"].toString().toStdString() == id + ".vst3")
                plugin = p;
    if (! plugin.isObject())
    {
        fx.error = "the Downspout catalog has no plugin '" + id + "'";
        return fx;
    }

    const auto& reaper = plugin["reaper"];
    fx.fxName = reaper["fx_name"].toString().toStdString();
    fx.bundle = plugin["bundle"].toString().toStdString();
    fx.classId = reaper["vst3_class_id"].toString().toStdString();
    fx.reaperId = reaper["reaper_plugin_id"].toString().toStdString();
    // Reaper's id for the plugin is its own; the catalog copies it from this machine's plugin cache.
    if (fx.reaperId.empty() || fx.reaperId.find_first_not_of("0123456789") != std::string::npos)
    {
        fx.error = "the Downspout catalog has no Reaper id for " + id + ": let Reaper scan " + fx.bundle
                 + ", then run scripts/generate-catalog.sh again";
        return fx;
    }
    if (fx.fxName.empty() || fx.classId.size() != 32)
    {
        fx.error = "the Downspout catalog's entry for " + id + " has no Reaper name or VST3 class id";
        return fx;
    }

    // Each setting is a state key or a saved parameter. State keys are written in key order, as DPF keeps them.
    std::map<std::string, std::string> state;
    std::map<int, std::pair<std::string, std::string>> parameters;    // by index, as DPF writes them
    for (const auto& s : settings)
    {
        if (plugin["state"].getDynamicObject() != nullptr && plugin["state"].hasProperty(juce::Identifier(juce::String(s.name))))
        {
            state[s.name] = s.value;
            continue;
        }
        bool known = false;
        if (const auto* list = plugin["parameters"].getArray())
            for (const auto& p : *list)
                if (p["symbol"].toString().toStdString() == s.name)
                {
                    known = true;
                    std::string value;
                    if (! parameterValue(p, s.value, value, fx.error))
                    {
                        fx.error = id + ": " + fx.error;
                        return fx;
                    }
                    parameters[static_cast<int>(p["index"])] = {s.name, value};
                }
        if (! known)
        {
            fx.error = id + " has no state key or parameter called '" + s.name + "'";
            return fx;
        }
    }
    for (const auto& [key, value] : state)
        if (value.find('\0') != std::string::npos || value.find('\xfe') != std::string::npos)
        {
            fx.error = id + ": the value of " + key + " holds a byte the plugin's state cannot carry";
            return fx;
        }

    std::string dpf;
    if (! state.empty())
    {
        dpf += std::string("__dpf_state_begin__") + '\0';
        for (const auto& [key, value] : state)
            dpf += key + '\0' + value + '\0';
        dpf += std::string("__dpf_state_end__") + '\0';
    }
    if (! parameters.empty())
    {
        dpf += std::string("__dpf_parameters_begin__") + '\0';
        for (const auto& [index, pair] : parameters)
            dpf += pair.first + '\0' + pair.second + '\0';
        dpf += std::string("__dpf_parameters_end__") + '\0';
    }
    dpf += "\xfe";
    dpf += '\0';

    // Reaper's wrapper, as it saves a Downspout plugin: its id, a magic number, the input and output pins, the sizes,
    // the plugin's state, then 14 bytes of zeros (copied from projects Reaper saved).
    const auto& ports = plugin["ports"];
    const int inputs = static_cast<int>(ports["audio_in"]) + static_cast<int>(ports["sidechain_in"]);
    const int outputs = static_cast<int>(ports["audio_out"]);
    fx.state = dpf;
    fx.audioInputs = inputs;
    fx.audioOutputs = outputs;
    fx.midiInput = static_cast<bool>(ports["midi_in"]);
    if (const auto* list = plugin["parameters"].getArray())
        for (const auto& p : *list)
        {
            const auto symbol = p["symbol"].toString().toStdString();
            if (static_cast<bool>(p["output"]))
                continue;
            if (symbol == "seed" || symbol == "random_seed")
            {
                fx.seedParameter = symbol;
                fx.seedDefault = static_cast<double>(p["default"]);
                fx.seedMaximum = static_cast<double>(p["maximum"]);
            }
            // The first of these names is the root; a plugin with `root_note` and `key` (none yet) keeps root_note.
            if ((symbol == "root_note" || symbol == "root" || symbol == "key") && static_cast<bool>(p["integer"])
                && (fx.rootParameter.empty() || symbol == "root_note"))
            {
                fx.rootParameter = symbol;
                fx.rootMinimum = static_cast<double>(p["minimum"]);
                fx.rootMaximum = static_cast<double>(p["maximum"]);
                fx.rootDefault = static_cast<double>(p["default"]);
            }
            if ((symbol == "quantize" || symbol == "quantise") && static_cast<bool>(p["integer"])
                && static_cast<double>(p["minimum"]) == 0.0 && static_cast<double>(p["maximum"]) == 1.0)
                fx.quantizeParameter = symbol;
            if (symbol == "scale")
                if (const auto* labels = p["values"].getArray(); labels != nullptr && ! labels->isEmpty())
                {
                    fx.scaleParameter = symbol;
                    for (const auto& v : *labels)
                        fx.scaleValues.emplace_back(static_cast<double>(v["value"]), v["label"].toString().toStdString());
                }
        }
    if (const auto* roles = plugin["roles"].getArray())
        fx.generator = roles->contains("MidiGenerator") && ! roles->contains("Instrument") && static_cast<bool>(ports["midi_out"]);
    putU32(fx.chunk, static_cast<std::uint32_t>(std::strtoul(fx.reaperId.c_str(), nullptr, 10)));
    putU32(fx.chunk, 0xfeed5eeeu);
    putPins(fx.chunk, inputs);
    putPins(fx.chunk, outputs);
    const auto size = static_cast<std::uint32_t>(dpf.size());
    putU32(fx.chunk, size + 16);
    putU32(fx.chunk, 1);
    putU32(fx.chunk, 0xffff);
    putU32(fx.chunk, size);
    putU32(fx.chunk, 1);
    fx.chunk += dpf;
    fx.chunk.append(14, '\0');
    fx.ok = true;
    return fx;
}

} // namespace valis
