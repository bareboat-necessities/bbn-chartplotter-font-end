/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/

#pragma once
#include "client.hpp"
#include "traffic/contact.hpp"
#include <chart_api/chart/engine.hpp>
#include <uwd/ui.hpp>
#include <filesystem>

namespace helm::radar {
enum class ViewMode { scope, overlay, split };
enum class Sheet { main, tune, source, measure, targets, zone, confirm };
enum class Orientation { head, north, course };

// Fixed, metadata-only consumer. No authority, command or spoke interface.
class TargetStream {
    Client client;
    Selection channel;
    traffic::Reports reports;
public:
    TargetStream(Selection selected, bool compass) : client(compass), channel(std::move(selected)) {
        client.display(channel, Client::settings);
    }
    const traffic::Reports& tracks() const { return reports; }
    Monitoring poll();
};
Monitoring monitorTargets(const State&, const Selection&, traffic::Reports&, RadarTime, int64_t wall);

struct Display {
    explicit Display(bool useCompass = true) : client(useCompass) {}

    Selection selection, search;
    std::string splitChannel;
    std::unique_ptr<Display> secondary;
    bool companion{};
    Client client;
    State data;
    std::vector<Observation> rows;
    traffic::Reports tracks;
    bool monitored{};
    void updateTracks();
    ViewMode view = ViewMode::scope;
    Sheet sheet = Sheet::main;
    Orientation orientation = Orientation::north;
    float opacity = .65f, ebl = 45, vrm = .5f;
    bool rings = true, markers{}, showControls{}, rebuild{}, ack{};
    unsigned controlIndex{}, targetIndex{}, sourceIndex{};
    Intent zoneDraft;
    std::optional<Intent> confirmation;
    std::string draft = "http://localhost:6502", reason, registeredId;
    std::uint64_t generation{};
    RadarTime latest{}, nextTick{}, noticeUntil{};
    std::string resetNotice;
    std::optional<GeoPosition> chartOrigin(RadarTime now, bool live) const;
    unsigned latestSlot{};
    std::optional<GeoPosition> origin;
    std::optional<unsigned> heading;
    bool relative{}, north{};
    uwd::Rect chart, scope, side, footer;
    std::filesystem::path prefs;
    std::vector<OverlayId> symbols;

    void load(std::filesystem::path);
    void save() const;
    void layout(uwd::Rect);
    void visibility(Engine &, bool active);
    void tick(Engine &, int mode);
    void consume(Engine &, int mode, Update, RadarTime now);
    std::optional<uwd::Point> point(const traffic::Report&) const;
    void draw(uwd::Painter &, uwd::Rect, const uwd::Theme &, int mode, const traffic::Contacts* = nullptr) const;
    bool simulated() const;
    std::string status() const;
    void clear(Engine &);
};
} // namespace helm::radar
