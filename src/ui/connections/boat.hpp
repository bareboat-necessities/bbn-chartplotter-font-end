#pragma once
#include "ui/drawing.hpp"
#include "labels.hpp"
#include <uwd/controls/button.hpp>
#include <algorithm>
#include <cstdio>

namespace helm::boat {
using namespace vessel;
using namespace uwd;
using Style = Button::Style;
using Tab = ConnectionEditor::Page;
constexpr const char* protocols[]{"NMEA 0183", "SeaTalk 1", "UBX", "AIS only"};
constexpr const char* transports[]{"Serial", "TCP", "UDP"};
inline unsigned id(const Preferences& p, size_t i) {
    return i < 2 ? (i == 0 ? gpsSource : 200) : p.inputs[i - 2].input.id;
}
inline bool matches(unsigned configured, unsigned source) {
    return configured == source || (configured == 200 && source >= 200 && source < 212);
}
inline std::string endpoint(const Preferences& p, size_t i) {
    if (!i) return p.gpsd.empty() ? "Automatic discovery" : p.gpsd;
    if (i == 1) return "Signal K";
    auto& c = p.inputs[i - 2].input;
    return std::string(transports[int(c.transport)]) + " · " + c.address +
           (c.transport == Transport::serial ? " · " : ":") + std::to_string(c.portOrBaud);
}
inline std::string name(const Preferences& p, size_t i) { return p.receiverName(i); }
inline std::string number(double value, const char* format = "%.1f") {
    char text[64];
    std::snprintf(text, sizeof text, format, value);
    return text;
}
inline std::string peerName(uint64_t peer) { return peer ? " · peer " + std::to_string(peer) : ""; }
inline std::string deviceName(const std::string& path) {
    // A GPSD device can be a network URI. Never show its authority or query.
    return path.find_first_of("@?#") != std::string::npos || path.find("://") != std::string::npos
               ? "Network device"
               : path;
}
inline std::string sourceName(const Preferences& p, const Snapshot& s, unsigned source, uint64_t peer) {
    if (s.mode == vessel::Mode::demo) return "Demo";
    if (s.mode == vessel::Mode::replay) return "Recorded input " + std::to_string(source) + peerName(peer);
    for (size_t i = 0; i < p.inputs.size() + 2; ++i)
        if (matches(id(p, i), source))
            return name(p, i) + (i == 1 ? " · feed " + std::to_string(source - 199) : "") +
                   (!i && !s.device.empty() ? " · " + deviceName(s.device) : peerName(peer));
    return "Unknown receiver";
}
inline void line(Painter& p, Rect b, const Theme& t, std::string_view title, std::string_view note,
                 bool warn = false) {
    auto y = middle(b).y;
    p.text(title, {b.x + 14, y - (note.empty() ? 0 : 10.f)}, 18, warn ? t.amber : t.text, Align::left, true,
           b.width - 28);
    if (!note.empty()) p.text(note, {b.x + 14, y + 12}, 15, t.muted, Align::left, false, b.width - 28);
}
inline Button& action(Container& parent, std::string title, std::function<void()> fn,
                      Style style = Style::plain) {
    auto& button = parent.add<Button>(label(title, parent.ui()->language()), style);
    button.on_tap = std::move(fn);
    return button;
}
inline void info(Stack& parent, Artwork draw, float height = 60) {
    parent.set_size(parent.add<Illustration>(std::move(draw)), height);
}
inline void note(Stack& parent, std::string title, std::string text = {}) {
    info(
        parent, [title, text](Painter& p, Rect b, const Theme& t) { line(p, b, t, title, text); },
        text.empty() ? 48 : 60);
}
} // namespace helm::boat
