// src/ops/PluginState.cpp
#include "valis/PluginState.h"

#include <algorithm>
#include <cstdint>

namespace valis {

namespace {

std::string xmlAttribute(const std::string& text)
{
    std::string out;
    for (const char c : text)
    {
        switch (c)
        {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\n': out += "&#10;"; break;
            case '\r': out += "&#13;"; break;
            case '\t': out += "&#9;"; break;
            default: out += c;
        }
    }
    return out;
}

void putU32(std::string& out, std::uint32_t v)
{
    for (int k = 0; k < 4; ++k)
        out += static_cast<char>((v >> (8 * k)) & 0xff);
}

} // namespace

std::string valisComponentState(const std::string& turtle, int mcpPort)
{
    // JUCE's private data after the XML: the bypass state (copied from a state the plugin saved).
    static constexpr unsigned char kPrivate[61] = {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4a, 0x55, 0x43, 0x45, 0x50, 0x72, 0x69,
        0x76, 0x61, 0x74, 0x65, 0x44, 0x61, 0x74, 0x61, 0x00, 0x01, 0x01, 0x42, 0x79, 0x70, 0x61, 0x73,
        0x73, 0x00, 0x01, 0x01, 0x03, 0x00, 0x1d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4a, 0x55,
        0x43, 0x45, 0x50, 0x72, 0x69, 0x76, 0x61, 0x74, 0x65, 0x44, 0x61, 0x74, 0x61 };

    const std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?> <VALIS turtle=\"" + xmlAttribute(turtle)
        + "\" mcpEnabled=\"" + (mcpPort > 0 ? "1" : "0") + "\" mcpPort=\"" + std::to_string(mcpPort > 0 ? mcpPort : 0)
        + "\" samples=\"\"></VALIS>";

    std::string out = "VC2!";
    putU32(out, static_cast<std::uint32_t>(xml.size()));
    out += xml;
    out.append(reinterpret_cast<const char*>(kPrivate), sizeof kPrivate);
    return out;
}

std::string base64(const std::string& data)
{
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t at = 0; at < data.size(); at += 3)
    {
        const auto left = std::min<std::size_t>(3, data.size() - at);
        std::uint32_t group = 0;
        for (std::size_t k = 0; k < 3; ++k)
            group = group << 8 | (k < left ? static_cast<unsigned char>(data[at + k]) : 0u);
        for (std::size_t k = 0; k < 4; ++k)
            out += k <= left ? kAlphabet[(group >> (18 - 6 * k)) & 63] : '=';
    }
    return out;
}

} // namespace valis
