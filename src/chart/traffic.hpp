/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once

#include "traffic/contact.hpp"
#include <chart_api/chart/overlays.hpp>
#include <unordered_map>

namespace helm {
class TrafficLayer {
    using Graphics = chart_api::chart::Overlays;
    using Id = chart_api::chart::OverlayId;
    struct Symbol {
        Id id{};
        traffic::Observation last;
        int style{};
        std::vector<Id> details;
    };
    std::optional<chart_api::chart::GroupId> group;
    std::map<traffic::Identity, Symbol> symbols;
    std::unordered_map<Id, traffic::Identity> identities;

public:
    traffic::Contacts contacts;
    std::optional<Id> symbol(int32_t mmsi) const;
    std::optional<int32_t> mmsi(Id id) const;
    std::optional<traffic::Identity> identity(Id) const;
    void ingest(const vessel::TrafficUpdate&);
    bool sync(Graphics&, double metresPerPixel = 0);
    bool apply(Graphics& g, const vessel::TrafficUpdate& u) { ingest(u); return sync(g); }
};
}
