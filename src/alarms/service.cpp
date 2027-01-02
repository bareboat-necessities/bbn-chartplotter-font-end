/*
  Copyright (c) 2026 Mikhail Grushinskiy
*/
#include "service.hpp"
#include "app/units.hpp"
#include <algorithm>
#include <format>
#include <tuple>

namespace helm::alarms {
namespace {
bool before(const Entry& a, const Entry& b) {
    auto rank = [](const Entry& e) {
        return std::tuple{e.event.severity, !e.acknowledged, e.changed};
    };
    return rank(a) > rank(b);
}
}
Service::Service(Sound audio, std::function<Clock::time_point()> now)
    : audio(std::move(audio)), now(std::move(now)) {}

void Service::record(Entry& entry) {
    entry.changed = now();
    if (past.size() == 128) past.pop_front();
    past.push_back(entry);
    ++changes;
}

void Service::report(Event e) {
    if (e.status == Status::resolved) return resolve(e.key);
    auto [it, inserted] = open.try_emplace(e.key, Entry{e, now()});
    auto& entry = it->second;
    if (!inserted && e.status == entry.event.status && e.severity == entry.event.severity) {
        if (e.message != entry.event.message) {
            entry.event.message = std::move(e.message);
            ++changes;
        }
        return;
    }
    if (inserted || e.severity > entry.event.severity ||
        (e.status == Status::active && entry.event.status == Status::unavailable)) {
        entry.acknowledged = entry.silenced = false;
        if (e.severity >= Severity::warning) next = now();
    }
    entry.event = std::move(e);
    record(entry);
}

void Service::resolve(const Key& key) {
    auto it = open.find(key);
    if (it == open.end()) return;
    it->second.event.status = Status::resolved;
    record(it->second);
    open.erase(it);
}

void Service::acknowledge(const Key& key) {
    auto it = open.find(key);
    if (it == open.end() || it->second.acknowledged) return;
    it->second.acknowledged = true;
    record(it->second);
    if (std::ranges::none_of(open, [](auto& pair) { return pair.second.audible(); })) audio(false);
}

void Service::silence() {
    for (auto& [key, entry] : open) {
        if (!entry.audible()) continue;
        entry.silenced = true;
        record(entry);
    }
    audio(false);
}

void Service::gnss(bool enabled, bool fix) {
    const Key key{Condition::gnss, "ownship"};
    if (!fix) {
        recovered.reset();
        report({key, enabled ? Severity::warning : Severity::notice,
                enabled ? "GNSS fix lost" : "GNSS off", Status::unavailable});
    } else if (open.contains(key)) {
        if (!recovered) recovered = now();
        if (now() - *recovered >= std::chrono::seconds(2)) resolve(key);
        else report({key, open.at(key).event.severity, "GNSS recovering", Status::unavailable});
    }
}

void Service::play() {
    bool ok = audio(true);
    if (failed != !ok) ++changes;
    failed = !ok;
}

void Service::test() { play(); }

void Service::tick() {
    if (now() < next) return;
    for (auto& [key, entry] : open)
        if (entry.audible()) {
            play();
            next = now() + std::chrono::seconds(12);
            break;
        }
}

const Entry* Service::first() const {
    const Entry* best = nullptr;
    for (auto& [key, entry] : open)
        if (!best || before(entry, *best)) best = &entry;
    return best;
}

std::vector<Entry> Service::list() const {
    std::vector<Entry> result;
    result.reserve(open.size());
    for (auto& [key, entry] : open) result.push_back(entry);
    std::stable_sort(result.begin(), result.end(), before);
    return result;
}

std::string depthReference(double limit, int offsetCm) {
    const auto scale = depthScale();
    return std::format("{} · transducer {:+.2f} {}", scale.limit(limit), scale.show(offsetCm / 100.), scale.symbol);
}

void Depth::sample(Service& alarms, double limit, std::optional<double> metres, int offsetCm) {
    const Key key{Condition::depth, "depth"};
    if (limit <= 0) {
        shallow = false;
        return alarms.resolve(key);
    }
    const auto reference = depthReference(limit, offsetCm);
    if (!metres) {
        alarms.report({key, shallow ? Severity::danger : Severity::warning,
                       shallow ? "Shallow · depth lost" : "Depth unavailable", Status::unavailable});
        return;
    }
    if (*metres <= limit) shallow = true;
    if (*metres >= limit + 0.3) shallow = false;
    if (shallow) alarms.report({key, Severity::danger, "Shallow · " + reference});
    else alarms.resolve(key);
}
} // namespace helm::alarms
