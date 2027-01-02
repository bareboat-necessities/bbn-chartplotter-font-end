/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "contact.hpp"
#include "alarms/service.hpp"
#include "app/units.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <set>

namespace helm::traffic {
using vessel::Kind;
std::string Identity::label() const {
    if (mmsi) return std::format("AIS {:09}", mmsi);
    return std::format("{} R{}", channel, track);
}
std::string Identity::source() const {
    if (mmsi) return label();
    return std::format("{}/{}/{}/{}/{}/{}", provider, scanner, channel, generation, track, acquisition);
}
std::string_view label(State s) {
    switch (s) {
    case State::tracking: return "Tracking";
    case State::acquiring: return "Acquiring";
    case State::unregistered: return "No chart fix";
    case State::lost: return "LOST";
    case State::expired: return "Expired";
    }
    return "Unknown";
}
std::string_view label(Beacon b) {
    switch (b) {
    case Beacon::active: return "ACTIVE";
    case Beacon::test: return "TEST";
    case Beacon::uncertain: return "Check activation";
    default: return "";
    }
}
std::string Report::type() const {
    if (!ais) return "Radar";
    switch (ais->details.kind) {
    case Kind::classA: return "Class A";
    case Kind::classB: return "Class B";
    case Kind::base: return "Base station";
    case Kind::aid: return "AtoN";
    case Kind::physicalAid: return "Physical AtoN";
    case Kind::virtualAid: return "Virtual AtoN";
    case Kind::aircraft: return "SAR aircraft";
    case Kind::sart: return "AIS-SART";
    case Kind::mob: return "AIS-MOB";
    case Kind::epirb: return "EPIRB-AIS";
    default: return "Unknown class";
    }
}
std::string providerSummary(const Report& r) {
    if (!r.providerCpaM && !r.providerTcpaS) return "Provider CPA unavailable";
    return std::format("Provider CPA {} · {}",
        r.providerCpaM ? distanceScale().text(*r.providerCpaM / 1852, 2) : "—",
        r.providerTcpaS ? std::format("{:.1f} min", *r.providerTcpaS / 60) : "—");
}

namespace {
double age(uint64_t now, uint64_t then) {
    return then && now >= then ? (now - then) / 1e6 : std::numeric_limits<double>::infinity();
}
}
Observation fromAis(std::shared_ptr<const vessel::Target> t) {
    auto r = std::make_shared<Report>();
    r->id.mmsi = t->mmsi;
    r->state = t->stale ? State::lost : t->position ? State::tracking : State::unregistered;
    if (const auto& p = t->position) {
        r->position = GeoPoint{p->longitude, p->latitude};
        r->observedUs = p->timeUs;
    }
    if (!r->observedUs) r->observedUs = t->details.seenUs;
    r->speedKn = t->speedKn;
    r->courseDeg = t->courseDeg;
    r->headingDeg = t->headingDeg;
    r->speedUs = t->details.speedUs;
    r->courseUs = t->details.courseUs;
    r->headingUs = t->details.headingUs;
    const auto evidence = t->details.activation();
    r->beacon = evidence.state;
    r->activationUs = evidence.timeUs;
    for (const auto& p : t->trail) r->trail.push_back({p.longitude, p.latitude});
    r->ais = std::move(t);
    return r;
}

int Track::danger() const {
    if (report->beacon == Beacon::active) return 5;
    if (report->beacon == Beacon::uncertain) return 4;
    if (risk.nearNow) return 3;
    if (risk.approaching) return 2;
    return report->beacon == Beacon::test ? 1 : 0;
}
std::string Track::summary() const {
    const auto& r = *report;
    if (r.beacon != Beacon::none) return std::format("{} · {}", r.type(), label(r.beacon));
    const auto warning = risk.nearNow && !risk.rangeLost ? "CLOSE · " : risk.uncertain() ? "CHECK · " :
                         risk.approaching ? "CPA · " : "";
    return std::format("{}{}", warning, label(state));
}
void Contacts::receive(Observation r) {
    auto& t = tracks[r->id];
    // Older journals carry only the current text and status. Keep stronger
    // temporal evidence from an earlier report within this replay interval.
    if (t.report && r->beacon != Beacon::none && t.report->activationUs > r->activationUs) {
        auto retained = std::make_shared<Report>(*r);
        retained->beacon = t.report->beacon;
        retained->activationUs = t.report->activationUs;
        r = std::move(retained);
    }
    // A delayed partial report must not replace a newer field. Replay seeks
    // discard tracks before ingesting the new interval.
    if (t.report && !r->id.radar()) {
        const auto& old = *t.report;
        bool olderHeading = r->headingUs && r->headingUs < old.headingUs;
        bool olderCourse = r->courseUs && r->courseUs < old.courseUs;
        if (olderHeading || olderCourse) {
            auto merged = std::make_shared<Report>(*r);
            if (olderHeading) {
                merged->headingUs = old.headingUs;
                merged->headingDeg = old.headingDeg;
            }
            if (olderCourse) {
                merged->courseUs = old.courseUs;
                merged->courseDeg = old.courseDeg;
            }
            r = std::move(merged);
        }
    }
    t.state = r->state;
    t.heading.reset();
    t.course.reset();
    t.report = std::move(r);
}
void Contacts::remove(const Identity& id) {
    auto it = tracks.find(id);
    if (it == tracks.end()) return;
    if (it->second.danger()) removed.push_back(id);
    tracks.erase(it);
}
void Contacts::resetAis(const vessel::TrafficUpdate& snapshot) {
    // A reader can miss a full log of changes while a threat stays present.
    // Preserve its hysteresis, acknowledgement and selection on resync.
    std::set<int32_t> present;
    for (const auto& change : snapshot.changes)
        if (change.target) present.insert(change.mmsi);
    for (auto it = tracks.begin(); it != tracks.end();) {
        auto old = it++;
        if (!old->first.radar() && !present.contains(old->first.mmsi)) remove(old->first);
    }
}

void Contacts::resetReplay(alarms::Service& service) {
    // A different interval of a recording has no continuity of threat.
    // In particular a future beacon must not leak into an earlier interval.
    using alarms::Condition;
    for (const auto& entry : service.list()) {
        const auto& key = entry.event.key;
        if (key.condition == Condition::encounter || key.condition == Condition::proximity ||
            key.condition == Condition::distress) service.resolve(key);
    }
    selected.reset();
    tracks.clear();
    removed.clear();
    expiredWarnings.clear();
}
void Contacts::replaceRadar(const Reports& first, const Reports& second) {
    std::set<Identity> seen;
    for (auto* source : {&first, &second}) {
        for (auto& r : *source) {
            seen.insert(r->id);
            receive(r);
        }
    }
    for (auto it = tracks.begin(); it != tracks.end();) {
        auto old = it++;
        if (old->first.radar() && !seen.contains(old->first)) remove(old->first);
    }
}

void Contacts::evaluate(alarms::Service& alarms, const Motion& boat, uint64_t nowUs) {
    using namespace alarms;
    // Disappearance is not evidence of safe separation. Retain the existing
    // alarms as unavailable while dropping the plot and track immediately.
    auto release = [&](const Identity& id) {
        for (auto condition : {Condition::encounter, Condition::proximity, Condition::distress})
            alarms.resolve({condition, id.source()});
    };
    if (!removed.empty()) {
        std::map<std::string, Identity> bySource;
        for (const auto& id : removed) bySource.emplace(id.source(), id);
        for (const auto& entry : alarms.list()) {
            auto e = entry.event;
            if (e.key.condition != Condition::encounter && e.key.condition != Condition::proximity &&
                e.key.condition != Condition::distress) continue;
            if (auto it = bySource.find(e.key.source); it != bySource.end()) {
                const auto& id = it->second;
                e.status = Status::unavailable;
                e.message = id.label() + " · expired";
                alarms.report(std::move(e));
                expiredWarnings[id] = nowUs;
            }
        }
        removed.clear();
    }
    for (auto it = expiredWarnings.begin(); it != expiredWarnings.end();) {
        auto current = it++;
        if (nowUs < current->second || nowUs - current->second > 600000000 ||
            tracks.contains(current->first) || expiredWarnings.size() > 5120) {
            release(current->first);
            expiredWarnings.erase(current);
        }
    }
    for (auto& [id, t] : tracks) {
        const auto& r = *t.report;
        t.age = age(nowUs, r.observedUs);
        t.state = r.state;
        if (id.radar() && t.age > 180) t.state = State::expired;
        else if (id.radar() && t.age > 30) t.state = State::lost;
        const bool eligible = t.state == State::tracking;
        Motion motion{r.position, r.speedKn, r.courseDeg, t.age, age(nowUs, r.speedUs), age(nowUs, r.courseUs)};
        auto bearing = [&](std::optional<double> degrees, uint64_t stamp) -> std::optional<double> {
            if (degrees && *degrees >= 0 && *degrees < 360 && age(nowUs, stamp) <= maximumAge) return degrees;
            return {};
        };
        t.heading = bearing(r.headingDeg, r.headingUs);
        t.course = bearing(r.courseDeg, r.courseUs);
        t.vectorAvailable = eligible && t.age <= maximumAge && motion.speedAge <= maximumAge &&
                            r.speedKn && *r.speedKn > 0 && *r.speedKn <= 150 && t.course;
        const bool previouslyDangerous = t.danger();
        t.estimate = eligible ? calculate(boat, motion) : Encounter{};
        if (t.state == State::lost || t.state == State::expired) t.estimate.approach.reason = Reason::stale;
        if (r.beacon != Beacon::none) {
            // Keep a last-known range visible even for a stale beacon, with age.
            motion.positionAge = 0;
            motion.knots.reset();
            t.estimate = calculate(boat, motion);
            t.risk = {};
            alarms.resolve({Condition::encounter, id.source()});
            alarms.resolve({Condition::proximity, id.source()});
            alarms.report({{Condition::distress, id.source()},
                           r.beacon == Beacon::active ? Severity::emergency :
                           r.beacon == Beacon::test ? Severity::notice : Severity::warning,
                           t.summary() + " " + id.label(), eligible ? Status::active : Status::unavailable});
            continue;
        }
        t.risk.update(t.estimate, limits);
        if (!previouslyDangerous && !t.danger()) continue;
        auto alert = [&](Condition condition, bool active, bool unavailable, Severity level, std::string_view text) {
            Key key{condition, id.source()};
            if (!active) return alarms.resolve(key);
            auto message = std::format("{} · {}", text, id.label());
            if (unavailable) message += condition == Condition::proximity ? " · fix lost" : " · prediction lost";
            alarms.report({key, level, std::move(message), unavailable ? Status::unavailable : Status::active});
        };
        alert(Condition::proximity, t.risk.nearNow, t.risk.rangeLost, Severity::danger, "Close");
        alert(Condition::encounter, t.risk.approaching, t.risk.predictionLost, Severity::warning, "Approach");
    }
}
const Track* Contacts::selection() const {
    if (!selected) return nullptr;
    auto it = tracks.find(*selected);
    return it == tracks.end() ? nullptr : &it->second;
}
std::vector<const Track*> Contacts::list(Filter filter, Order order) const {
    std::vector<const Track*> result;
    for (const auto& [id, t] : tracks)
        if (filter == Filter::all || (filter == Filter::radar) == id.radar()) result.push_back(&t);
    std::stable_sort(result.begin(), result.end(), [order](auto a, auto b) {
        if (order == Order::danger && a->danger() != b->danger()) return a->danger() > b->danger();
        auto value = [&](const Track* t) {
            auto v = order == Order::tcpa ? t->estimate.approach.seconds : t->estimate.range;
            if (!v && order != Order::tcpa) v = t->report->rangeM;
            return v.value_or(std::numeric_limits<double>::infinity());
        };
        return value(a) < value(b);
    });
    return result;
}
}
