#include "mailbox.hpp"
#include <utility>

namespace helm::vessel {
void Mailbox::event(const Event& item) {
    events[(item.sequence - 1) % events.size()] = item;
    if (item.kind == signalk_mini::NavigationEventKind::Loss ||
        item.kind == signalk_mini::NavigationEventKind::Expired)
        history[signalk_mini::index_of(item.quantity)].interrupt();
}

bool Mailbox::publish(Model& model, Time time) {
    auto next = model.snapshot(time);
    if (inspect.load() && next.mode == Mode::live) {
        // Run Mini's normal fix, motion, pairing and expiry rules on copies.
        // This never emits into the live event ring or resets recovery timers.
        for (const auto& link : next.connections) {
            if (!link.connected) continue;
            auto trial = model.selection;
            trial.set_recovery(0);
            const bool remote = link.id == 200;
            for (unsigned id = link.id; id < (remote ? 212u : unsigned(link.id) + 1); ++id)
                trial.set_priority(static_cast<signalk_mini::SourceId>(id), 1001);
            auto ranked = trial.snapshot(next.data.now_us);
            Candidate candidate{link.id};
            for (size_t k = 0; k < signalk_mini::quantity_count; ++k) {
                const auto& m = ranked.selected[k];
                if (m.valid && (remote ? m.source >= 200 && m.source < 212 : m.source == link.id))
                    candidate.quantities.set(k);
            }
            next.candidates.push_back(candidate);
        }
    }
    model.traffic.tick(model.store, next.data.now_us);
    std::lock_guard lock(mutex);
    if (model.traffic.dirty.empty() && current && current->connections == next.connections &&
        current->candidates == next.candidates && current->gpsStatus == next.gpsStatus &&
        current->status == next.status && current->endpoint == next.endpoint &&
        current->device == next.device && next.data.event_sequence == cursor &&
        next.data.source_overflows == current->data.source_overflows &&
        next.data.queue_overflows == current->data.queue_overflows) {
        size_t i = 0;
        while (i < signalk_mini::quantity_count && !next.data.changed(static_cast<Q>(i), current->data))
            ++i;
        if (i == signalk_mini::quantity_count) return false;
    }
    traffic.flush(model.traffic, model.store.model().ais.targets);
    auto missed = model.selection.events_since(cursor, [&](const Event& item) { event(item); });
    if (missed)
        for (auto& series : history)
            series.interrupt();
    return commit(std::move(next), time);
}

// Caller owns the mailbox lock.
bool Mailbox::commit(Snapshot next, Time time) {
    using namespace std::chrono;
    for (size_t i = 0; i < history.size(); ++i) {
        auto q = static_cast<Q>(i);
        if (current && !next.data.changed(q, current->data)) continue;
        const auto& m = next.data[q];
        if (!m.valid) {
            history[i].interrupt();
            continue;
        }
        auto stamp = m.utc_us >= 0 ? microseconds(m.utc_us)
                                   : duration_cast<microseconds>(time.utc.time_since_epoch()) -
                                         microseconds(m.age_us(next.data.now_us));
        auto retention = 30min;
        if (q == Q::Position || q == Q::SpeedOverGroundKn || q == Q::CourseTrueDeg) retention = 10min;
        if (q == Q::HeadingTrueDeg || q == Q::HeadingMagneticDeg || q == Q::RollDeg || q == Q::PitchDeg)
            retention = 2min;
        history[i].add({stamp, m.value, m.longitude_deg, m.receiver()}, retention,
                       duration_cast<microseconds>(retention) / 4000);
    }
    current = std::make_shared<const Snapshot>(std::move(next));
    ++generation;
    return !std::exchange(pending, true);
}

std::optional<Sample> Subscription::sample(Q q, Utc::time_point time, std::chrono::milliseconds gap) const {
    auto box = mailbox.lock();
    if (!box || q >= Q::Count) return {};
    std::lock_guard lock(box->mutex);
    return box->history[signalk_mini::index_of(q)].at(
        std::chrono::duration_cast<std::chrono::microseconds>(time.time_since_epoch()), gap, q);
}

std::optional<Update> Subscription::take() {
    auto box = mailbox.lock();
    if (!box) return {};
    std::lock_guard lock(box->mutex);
    if (generation == box->generation) return {};
    generation = box->generation;
    box->pending = false;
    Update result{box->current};
    if (epoch != box->epoch) {
        epoch = box->epoch;
        cursor = trafficCursor = 0;
        result.traffic.reset = true;
    }
    result.traffic = box->traffic.since(trafficCursor, result.traffic.reset);
    if (box->cursor - cursor > box->events.size()) {
        result.missed = box->cursor - cursor - box->events.size();
        cursor += result.missed;
    }
    while (cursor < box->cursor)
        result.events.push_back(box->events[cursor++ % box->events.size()]);
    return result;
}
} // namespace helm::vessel
