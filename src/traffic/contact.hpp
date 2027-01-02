/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#pragma once
#include "traffic/encounter.hpp"
#include "vessel_data/api/traffic.hpp"

#include <map>
#include <memory>
#include <vector>

namespace helm::alarms { class Service; }
namespace helm::traffic {
// An MMSI never aliases a radar track, even if the printed numbers match.
// Radar identities are scoped to a provider's live scanner session.
struct Identity {
    int32_t mmsi{};
    std::string provider, scanner, channel, track;
    uint64_t generation{}, acquisition{};
    auto operator<=>(const Identity&) const = default;
    bool radar() const { return !mmsi; }
    std::string label() const;
    std::string source() const;
};
enum class State { acquiring, tracking, unregistered, lost, expired };
using vessel::Beacon;
enum class Filter { all, ais, radar };
enum class Order { danger, range, tcpa };

struct Report {
    Identity id;
    State state{};
    Beacon beacon{};
    uint64_t activationUs{};
    std::optional<GeoPoint> position;
    uint64_t observedUs{}, speedUs{}, courseUs{}, headingUs{};
    std::optional<double> speedKn, courseDeg, headingDeg;
    std::vector<GeoPoint> trail;
    std::shared_ptr<const vessel::Target> ais;
    // Values reported by the scanner are independent of local predictions.
    std::optional<double> rangeM, bearingDeg, providerCpaM, providerTcpaS;
    std::optional<int64_t> providerUtcMs;
    std::string type() const;
};
using Observation = std::shared_ptr<const Report>;
using Reports = std::vector<Observation>;
Observation fromAis(std::shared_ptr<const vessel::Target>);
std::string_view label(State);
std::string_view label(Beacon);
std::string providerSummary(const Report&);
struct Track {
    Observation report;
    Encounter estimate;
    Risk risk;
    double age{};
    bool vectorAvailable{};
    std::optional<double> heading, course; // Independently current at evaluation time.
    bool usingCourse() const { return !report->id.radar() && !heading && course; }
    State state{};
    int danger() const;
    std::string summary() const;
};
class Contacts {
  public:
    Limits limits;
    std::optional<Identity> selected;
    std::map<Identity, Track> tracks;
    void receive(Observation);
    void remove(const Identity&);
    void resetAis(const vessel::TrafficUpdate& snapshot = {});
    void resetReplay(alarms::Service&);
    void replaceRadar(const Reports& first, const Reports& second = {});
    void evaluate(alarms::Service&, const Motion& boat, uint64_t nowUs);
    std::vector<const Track*> list(Filter, Order) const;
    const Track* selection() const;

  private:
    std::vector<Identity> removed;
    std::map<Identity, uint64_t> expiredWarnings;
};
}
